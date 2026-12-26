#pragma once
// -- Tests / Two groups: an instrument with work for both groups of threads ---------------------------------
// OBJECT:    TwoGroups, a small engine::Engine: every sub-block of it is a job of a few units for the first
//            group and a round of units for the second one, whose result only the next sub-block needs; and
//            LoggedExecutor, an executor without threads that writes down what is asked of it, into a log
//            that several of them share.
// INVARIANT: the instrument's samples depend on the host's blocks and nothing else, never on who did a unit;
//            when a sub-block asks for the last round, that round is done, by the second group's workers or,
//            what they have left, by the caller.
// ENFORCED:  by the cases that use it, which hold it against itself without threads (test_engine_jobs.cpp,
//            test_worker_pool.cpp).
// SEE:       engine.hpp ("The second group of threads"); rt/executor.hpp (what a job function owes).
//
// The real instrument with two groups is the piano on the live soundboard. It takes seconds to build, and
// most of what these tests ask is not about pianos: who is woken, when, and with how many. So here is the
// least that has the shape of it.

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

#include "bdsm/config.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsmtest::two_groups {

// ===========================================================================================================
// Rounds of units
// ===========================================================================================================

/// Work in rounds of kUnits units, which whoever comes takes one by one. One caller opens and closes; the
/// cursor names the round beside the next unit, so a late worker finds nothing of an old one.
class Rounds {
 public:
  static constexpr int kUnits = 12;  ///< in a round

  /// The next round, for anybody to take from. The last one is closed.
  void open() noexcept BDSM_NONBLOCKING {
    ++round_;
    cursor_.store(round_ << kUnitBits, std::memory_order_release);
  }
  /// Units of the present round, until none is left to take.
  void take(int participant) noexcept BDSM_NONBLOCKING {
    std::uint64_t c = cursor_.load(std::memory_order_acquire);
    const std::uint64_t round = c >> kUnitBits;
    while (c >> kUnitBits == round && (c & kUnitMask) < kUnits) {
      if (!cursor_.compare_exchange_weak(c, c + 1, std::memory_order_acq_rel, std::memory_order_acquire))
        continue;
      const std::uint64_t u = c & kUnitMask;
      out_[u] = value(round, u);
      if (participant > 0) by_workers_.fetch_add(1, std::memory_order_relaxed);
      done_.fetch_add(1, std::memory_order_release);
      c = cursor_.load(std::memory_order_acquire);
    }
  }
  /// The present round's sum in the units' order: the caller does what nobody has taken, and waits for the
  /// rest.
  double close() noexcept BDSM_NONBLOCKING {
    take(0);
    while (done_.load(std::memory_order_acquire) != round_ * kUnits) bdsm::rt::cpu_relax();
    double sum = 0.0;
    for (const double x : out_) sum += x;
    return sum;
  }
  /// From round 1 again. No round is open and no worker is inside.
  void restart() noexcept {
    round_ = 0;
    cursor_ = 0;
    done_ = 0;
  }
  /// Units that workers did, ever.
  [[nodiscard]] std::uint64_t by_workers() const noexcept {
    return by_workers_.load(std::memory_order_relaxed);
  }

 private:
  static constexpr int kUnitBits = 8;
  static constexpr std::uint64_t kUnitMask = 0xFF;

  /// What unit u of a round computes: some microseconds of arithmetic.
  static double value(std::uint64_t round, std::uint64_t u) noexcept BDSM_NONBLOCKING {
    double x = 1.0 + static_cast<double>((round * kUnits + u) % 997);
    for (int k = 0; k < 400; ++k) x = 0.5 * (x + 2.0 / x) + 1e-3 * static_cast<double>(u);
    return x;
  }

  std::uint64_t round_ = 0;                   ///< the caller's: the last one opened
  std::atomic<std::uint64_t> cursor_{0};      ///< the open round, and its next unit
  std::atomic<std::uint64_t> done_{0};        ///< units done in all rounds
  std::array<double, kUnits> out_{};          ///< the round's results
  std::atomic<std::uint64_t> by_workers_{0};  ///< by_workers()
};

// ===========================================================================================================
// The instrument
// ===========================================================================================================

/// The instrument (the overview). `asleep` and `wants_ahead` are the test's to set.
class TwoGroups final : public bdsm::engine::Engine {
 public:
  TwoGroups() noexcept : Engine(bdsm::engine::piano::kParams) {}
  /// Its workers may still look at the last round.
  ~TwoGroups() { let_go(); }

  bool asleep = false;  ///< its blocks need nobody
  int wants_ahead = 2;  ///< threads_ahead()

  [[nodiscard]] int threads_ahead() const noexcept override { return wants_ahead; }
  /// As GrandPiano's and StubPiano's: only prepare()'s own executor.
  template <bdsm::rt::WaitPolicy Wait>
  bdsm::Status bind_executor(bdsm::rt::Executor& threads) noexcept {
    if (&threads != executor()) return bdsm::Status::invalid_argument;
    first_ = &threads;
    return bdsm::Status::ok;
  }
  /// The same for the second group's.
  template <bdsm::rt::WaitPolicy Wait>
  bdsm::Status bind_ahead(bdsm::rt::Executor& threads) noexcept {
    if (&threads != ahead()) return bdsm::Status::invalid_argument;
    second_ = &threads;
    return bdsm::Status::ok;
  }
  /// The units of both groups.
  [[nodiscard]] const Rounds& due() const noexcept { return due_; }
  [[nodiscard]] const Rounds& later() const noexcept { return later_; }

 protected:
  bdsm::Status on_prepare(double /*rate*/, int /*max_block*/) noexcept override {
    let_go();
    first_ = second_ = nullptr;
    due_.restart(), later_.restart();
    return bdsm::Status::ok;
  }
  void on_reset() noexcept BDSM_NONBLOCKING override {}
  void on_midi(const bdsm::engine::MidiMessage& /*m*/) noexcept BDSM_NONBLOCKING override {}
  void on_param(int /*index*/, float /*value*/) noexcept BDSM_NONBLOCKING override {}
  [[nodiscard]] bool has_jobs() const noexcept BDSM_NONBLOCKING override { return first_ != nullptr; }
  [[nodiscard]] bool has_work_ahead() const noexcept BDSM_NONBLOCKING override { return second_ != nullptr; }
  [[nodiscard]] int on_block_participants(int cap) noexcept BDSM_NONBLOCKING override {
    return asleep ? 1 : cap;
  }
  [[nodiscard]] int on_block_participants_ahead(int cap) noexcept BDSM_NONBLOCKING override {
    return asleep ? 1 : cap;
  }
  void render(const float* /*in_l*/, const float* /*in_r*/, float* out_l, float* out_r,
              int n) noexcept BDSM_NONBLOCKING override {
    // 1. What is due now, shared with the first group.
    due_.open();
    if (first_ != nullptr && block_participants() > 1)
      (void)first_->run({&TwoGroups::share, &due_}, block_participants());
    const double now = due_.close();
    // 2. What the second group has worked out since the last sub-block, and its next round.
    const double before = open_ ? later_.close() : 0.0;
    later_.open();
    open_ = true;
    if (second_ != nullptr && block_participants_ahead() > 1)
      (void)second_->run({&TwoGroups::work_ahead, &later_}, block_participants_ahead());
    for (int i = 0; i < n; ++i) {
      out_l[i] = static_cast<float>(1e-4 * now);
      out_r[i] = static_cast<float>(1e-4 * before);
    }
  }

 private:
  /// A participant's part of what is due; the caller leaves when all of it is done, in close().
  static void share(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
    static_cast<Rounds*>(call.ctx)->take(call.participant);
  }
  /// A worker's part of a round ahead. The caller has none: it goes on with the samples.
  static void work_ahead(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
    if (call.participant > 0) static_cast<Rounds*>(call.ctx)->take(call.participant);
  }
  /// The open round closed, and nobody inside a job of either group.
  void let_go() noexcept {
    if (open_) (void)later_.close();
    open_ = false;
    if (first_ != nullptr) first_->quiesce();
    if (second_ != nullptr) second_->quiesce();
  }

  Rounds due_;                            ///< the first group's work
  Rounds later_;                          ///< the second's
  bdsm::rt::Executor* first_ = nullptr;   ///< the executor bound; null: none
  bdsm::rt::Executor* second_ = nullptr;  ///< and the second one
  bool open_ = false;                     ///< a round of later_ is open
};

// ===========================================================================================================
// Executors that write down what is asked of them
// ===========================================================================================================

/// What several executors were asked, in order.
struct Log {
  /// One call.
  struct Entry {
    const char* who = "";  ///< the executor
    bool begins = false;   ///< begin_block; else end_block
    std::uint64_t id = 0;  ///< the block's
    int participants = 0;  ///< and its count
  };
  std::array<Entry, 64> entry{};  ///< the calls
  std::size_t used = 0;           ///< how many

  /// The calls since the last text(), as words: "now 3:4" for block 3 of 4 participants, "now ends".
  std::string text() {
    std::string s;
    for (std::size_t i = 0; i < used; ++i) {
      const Entry& e = entry[i];
      s += (i > 0 ? ", " : "") + std::string(e.who) +
           (e.begins ? " " + std::to_string(e.id) + ":" + std::to_string(e.participants) : " ends");
    }
    used = 0;
    return s;
  }
};

/// An executor of `max` participants without a thread: a job runs on the caller, and each block goes into
/// the log.
class LoggedExecutor final : public bdsm::rt::Executor {
 public:
  LoggedExecutor(const char* name, int max, Log& log) noexcept : name_(name), max_(max), log_(log) {}
  bool refuses = false;  ///< begin_block says no

  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return max_; }
  [[nodiscard]] bdsm::Status begin_block(std::uint64_t id,
                                         int participants) noexcept BDSM_NONBLOCKING override {
    if (refuses) return bdsm::Status::not_ready;
    if (log_.used < log_.entry.size()) log_.entry[log_.used++] = {name_, true, id, participants};
    return gate_.begin(participants, max_);
  }
  void end_block() noexcept BDSM_NONBLOCKING override {
    if (log_.used < log_.entry.size()) log_.entry[log_.used++] = {name_, false, 0, 0};
    gate_.end();
  }
  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job,
                                 int participants) noexcept BDSM_NONBLOCKING override {
    if (const bdsm::Status s = gate_.admit(job, participants, max_); s != bdsm::Status::ok) return s;
    job.fn(bdsm::rt::JobCall{job.ctx, nullptr, ++generation_, job.fp_control, 0, participants, job.kind});
    return bdsm::Status::ok;
  }
  void quiesce() noexcept override {}

 private:
  const char* name_;              ///< in the log
  int max_;                       ///< max_participants()
  Log& log_;                      ///< shared
  bdsm::rt::BlockGate gate_;      ///< the usual refusals
  std::uint64_t generation_ = 0;  ///< jobs so far
};

}  // namespace bdsmtest::two_groups
