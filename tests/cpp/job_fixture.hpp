#pragma once
// Test fixtures for the job protocol (core/include/bdsm/rt/{executor,sync,job}.hpp; the P3 plan, P3.2):
// - SpinHarness: a minimal threaded Executor, the caller and N workers that spin between jobs on
//   JobSlots (no parking, no blocks of their own), for the API tier's tests. The full test pool
//   (parking between blocks, the probe, the seeded controls) is TestPool's.
// - SynthJob: a synthetic job of one to three per-sample clusters, computing in floating point with
//   fixed folds, so the protocol must keep the serial order's bits at every participant count:
//   cluster 0 driven by participant 0, clusters 1 and 2 by claimed drivers; per cluster a row table
//   (phase scope), a data-dependent pass count (phase scope) and a sample-scope table opened and
//   continued every sample; a trailing unit per cluster and a plain sub-block unit (a voice). With
//   Shape::scale in the subnormal range its clusters compute there (the fp_control test: flushed
//   and unflushed results differ); every unit counts the participant that ran it (coverage).
// - LoneExecutor: an executor of up to N participants whose workers never come, run on the caller
//   alone (the threaded path on one thread), counting its quiesce() calls and, watching an arena,
//   recording the arena's used bytes at each.
// - HoldWait: SpinWait plus a hold at a worker's first claim attempt, for the rebinding test.
// - TickJob: a small job of the reserved kind JobKind::tick with a job function of its own, claimed and
//   counted as a JobPlan's units are, for the tests of two kinds in one block; and KindSwap, an executor
//   that hands a job on under another kind.
// - NestedRun: a call to the plan's run() from inside one of its jobs (R12), made by the main
//   cluster's step.
// - bdsm::rt::JobPlanTestAccess, the seam job.hpp declares: a plan's completion counts seeded and read
//   (their 2^32 wrap), and its protocol words printed in a watchdog's report.
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <span>
#include <thread>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsmtest::job {

// ---- SpinHarness ---------------------------------------------------------------------------------

/// The caller and `workers` threads. Each worker spins on the job slots and calls fn for every job
/// whose cap includes it (it may miss jobs published while it was busy: an absent participant). It
/// records its floating-point control before and after each fn (R9's restore).
class SpinHarness final : public bdsm::rt::Executor {
 public:
  struct Options {
    int workers = 1;
    std::uint64_t last_generation = 0;  ///< JobSlots' start (tests of the generation limit)
    void* wait_ctx = nullptr;           ///< passed to every participant's policy
  };

  explicit SpinHarness(const Options& o)
      : workers_(o.workers), wait_ctx_(o.wait_ctx), slots_(o.last_generation), done_(new Done[o.workers]) {
    for (int w = 0; w < workers_; ++w) {
      done_[w].generation.store(o.last_generation, std::memory_order_relaxed);
      done_[w].fp_restored.store(true, std::memory_order_relaxed);
    }
    threads_.reserve(static_cast<std::size_t>(workers_));
    for (int w = 0; w < workers_; ++w) threads_.emplace_back([this, w] { loop(w + 1); });
  }
  ~SpinHarness() {
    stop_.store(true, std::memory_order_release);
    for (std::thread& t : threads_) t.join();
  }
  SpinHarness(const SpinHarness&) = delete;
  SpinHarness& operator=(const SpinHarness&) = delete;

  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return workers_ + 1; }
  [[nodiscard]] bdsm::Status begin_block(std::uint64_t /*block_id*/,
                                         int participants) noexcept BDSM_NONBLOCKING override {
    return gate_.begin(participants, workers_ + 1);
  }
  void end_block() noexcept BDSM_NONBLOCKING override {
    if (!running_) gate_.end();
  }
  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job,
                                 int participants) noexcept BDSM_NONBLOCKING override {
    const bdsm::Status s = gate_.admit(job, participants, workers_ + 1);
    if (s != bdsm::Status::ok) return s;
    if (running_) return bdsm::Status::not_ready;  // R12
    const std::uint64_t g = slots_.publish(job, participants, wait_ctx_);
    if (g == 0) return bdsm::Status::not_ready;  // the generations are spent
    running_ = true;
    job.fn(bdsm::rt::JobCall{job.ctx, wait_ctx_, g, job.fp_control, 0, participants, job.kind});
    running_ = false;
    return bdsm::Status::ok;
  }
  /// Waits until every worker has finished the latest published job (left fn, or skipped it). The
  /// acquire loads give the caller every worker's accesses inside fn (TSan sees the edge). With
  /// set_quiesce_waits(false) it returns at once: a pool whose quiesce does not wait.
  void quiesce() noexcept override {
    if (!quiesce_waits_) return;
    const std::uint64_t target = slots_.generation();
    for (int w = 0; w < workers_; ++w) {
      while (done_[w].generation.load(std::memory_order_acquire) < target) bdsm::rt::cpu_relax();
    }
  }

  void set_quiesce_waits(bool waits) noexcept { quiesce_waits_ = waits; }
  /// Jobs worker w (1 .. workers) entered fn for.
  [[nodiscard]] std::uint64_t entered(int w) const noexcept {
    return done_[w - 1].entered.load(std::memory_order_acquire);
  }
  /// Whether worker w's floating-point control was its own again after each fn it ran.
  [[nodiscard]] bool fp_restored(int w) const noexcept {
    return done_[w - 1].fp_restored.load(std::memory_order_acquire);
  }
  /// The harness's state, for a watchdog's report: the latest generation published, and each
  /// worker's last job finished (left fn, or skipped) and jobs entered (relaxed: a diagnostic).
  void dump(std::FILE* f) const {
    std::fprintf(f, "spin harness: %d workers; published %llu\n", workers_,
                 static_cast<unsigned long long>(slots_.generation()));
    for (int w = 0; w < workers_; ++w) {
      std::fprintf(f, "  worker %d: last job finished %llu, jobs entered %llu\n", w + 1,
                   static_cast<unsigned long long>(done_[w].generation.load(std::memory_order_relaxed)),
                   static_cast<unsigned long long>(done_[w].entered.load(std::memory_order_relaxed)));
    }
  }

 private:
  struct alignas(bdsm::rt::kSharingGranule) Done {
    std::atomic<std::uint64_t> generation{0};
    std::atomic<std::uint64_t> entered{0};
    std::atomic<bool> fp_restored{true};
  };

  void loop(int participant) {
    Done& me = done_[participant - 1];
    std::uint64_t done = me.generation.load(std::memory_order_relaxed);
    // R9 restores the control state, not the sticky status flags. On x86-64 both live in MXCSR, and a
    // unit's arithmetic sets the inexact flag, which a job that needed no write leaves set (job.hpp
    // compares and restores the control state only), so both sides are read without the flags:
    // fp_control_copy(). On arm64 the flags are in FPSR, apart, and the mask is 0.
    const std::uint64_t own_fp = bdsm::rt::fp_control_copy();
    bdsm::rt::PublishedJob d;
    while (!stop_.load(std::memory_order_acquire)) {
      if (slots_.read(d) && d.generation > done) {
        if (participant < d.participants && d.fn != nullptr) {
          me.entered.store(me.entered.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
          d.fn(d.call(participant));
          if (bdsm::rt::fp_control_copy() != own_fp) me.fp_restored.store(false, std::memory_order_relaxed);
        }
        done = d.generation;
        me.generation.store(done, std::memory_order_release);
      } else {
        bdsm::rt::cpu_relax();
      }
    }
  }

  const int workers_;
  void* const wait_ctx_;
  bdsm::rt::JobSlots slots_;
  bdsm::rt::BlockGate gate_;
  std::unique_ptr<Done[]> done_;
  std::vector<std::thread> threads_;
  std::atomic<bool> stop_{false};
  bool running_ = false;
  bool quiesce_waits_ = true;
};

// ---- LoneExecutor ----------------------------------------------------------------------------------

/// An executor of up to `max` participants whose workers never come (all absent, ADR-0003 5.4): run()
/// calls fn on the caller alone, with the job's cap, so the job code takes its threaded path (claims,
/// counts, under SpinWait) on one thread, participant 0 claiming every unit. It refuses as BlockGate
/// does (and R12, from inside a job) and counts its quiesce() calls, so a test can see who quiesces
/// and when; watching an arena, it also records the arena's used bytes at each quiesce(), so a test
/// can see whether a quiesce came before anything was carved from it; and at_quiesce's function, called at
/// each, lets a test read what a call has changed by then. One thread: no worker is ever inside fn, so its
/// quiesce has nothing to wait for.
class LoneExecutor final : public bdsm::rt::Executor {
 public:
  explicit LoneExecutor(int max) noexcept : max_(max) {}
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return max_; }
  [[nodiscard]] bdsm::Status begin_block(std::uint64_t /*block_id*/,
                                         int participants) noexcept BDSM_NONBLOCKING override {
    return gate_.begin(participants, max_);
  }
  void end_block() noexcept BDSM_NONBLOCKING override {
    if (!running_) gate_.end();
  }
  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job,
                                 int participants) noexcept BDSM_NONBLOCKING override {
    const bdsm::Status s = gate_.admit(job, participants, max_);
    if (s != bdsm::Status::ok) return s;
    if (running_) return bdsm::Status::not_ready;  // R12
    ++generation_;
    running_ = true;
    job.fn(bdsm::rt::JobCall{job.ctx, nullptr, generation_, job.fp_control, 0, participants, job.kind});
    running_ = false;
    return bdsm::Status::ok;
  }
  void quiesce() noexcept override {
    if (watched_ != nullptr && used_n_ < kUsedRecords) used_[used_n_++] = watched_->used();
    if (at_quiesce_ != nullptr) at_quiesce_(at_quiesce_ctx_);
    ++quiesces_;
  }
  /// quiesce() calls so far.
  [[nodiscard]] int quiesces() const noexcept { return quiesces_; }
  /// Jobs run so far (the last generation).
  [[nodiscard]] std::uint64_t jobs() const noexcept { return generation_; }
  /// From here on, each quiesce() records `arena`'s used bytes (Arena::used()), the first 16 kept;
  /// the records so far are dropped. nullptr: none recorded (the records kept until the next watch).
  void watch(const bdsm::Arena* arena) noexcept {
    watched_ = arena;
    if (arena != nullptr) used_n_ = 0;
  }
  /// From here on, each quiesce() calls fn(ctx); nullptr: nothing.
  void at_quiesce(void (*fn)(void*) noexcept, void* ctx) noexcept {
    at_quiesce_ = fn;
    at_quiesce_ctx_ = ctx;
  }
  /// The quiesce() calls recorded since the last watch(arena).
  [[nodiscard]] int watched_quiesces() const noexcept { return used_n_; }
  /// The watched arena's used bytes at the i-th recorded quiesce() (0 <= i < watched_quiesces()).
  [[nodiscard]] std::size_t used_at_quiesce(int i) const noexcept { return used_[i]; }

 private:
  static constexpr int kUsedRecords = 16;  ///< the quiesce() calls a watch records
  const int max_;
  bdsm::rt::BlockGate gate_;
  std::uint64_t generation_ = 0;
  int quiesces_ = 0;
  bool running_ = false;
  const bdsm::Arena* watched_ = nullptr;          ///< the arena watch() names, or none
  std::size_t used_[kUsedRecords] = {};           ///< its used bytes at each recorded quiesce()
  int used_n_ = 0;                                ///< the quiesce() calls recorded
  void (*at_quiesce_)(void*) noexcept = nullptr;  ///< at_quiesce()'s function, or none
  void* at_quiesce_ctx_ = nullptr;                ///< its argument
};

// ---- Jobs of another kind ------------------------------------------------------------------------------

/// A synthetic job of the reserved kind JobKind::tick (executor.hpp), beside a JobPlan's step jobs on one
/// executor: kUnits units, each claimed once per job by a ticket of the job's generation (sync.hpp's
/// try_claim, as a JobPlan claims) and run on whoever claims it; participant 0 claims what is left, waits
/// for every unit's count and folds their values in unit order. A call of another kind claims nothing,
/// writes nothing of the job's and is counted. run() publishes it; the test reads it once run() has returned.
class TickJob {
 public:
  static constexpr int kUnits = 12;  ///< its units

  /// The job of number `number` (its units' values depend on it) on `ex` with `participants` at most, its
  /// descriptor saying `kind`. Inside a block of ex's.
  bdsm::Status run(bdsm::rt::Executor& ex, int number, int participants,
                   bdsm::rt::JobKind kind = bdsm::rt::JobKind::tick) noexcept BDSM_NONBLOCKING {
    number_ = number;
    return ex.run(bdsm::rt::Job{&TickJob::fn, this, kind, bdsm::rt::fp_control_copy()}, participants);
  }
  /// Unit u's value in job `number`.
  [[nodiscard]] static double value(int number, int u) noexcept BDSM_NONBLOCKING {
    return 1.0 / (3.0 + number) + 0.1 * u;
  }
  /// The fold of job `number`: its units' values added in unit order.
  [[nodiscard]] static double fold(int number) noexcept {
    double s = 0.0;
    for (int u = 0; u < kUnits; ++u) s += value(number, u);
    return s;
  }
  /// The last job's fold, and how often unit u has run over every job.
  [[nodiscard]] double result() const noexcept { return result_; }
  [[nodiscard]] std::uint64_t runs(int u) const noexcept { return runs_[static_cast<std::size_t>(u)]; }
  /// Units that workers ran, over every job.
  [[nodiscard]] std::uint64_t by_workers() const noexcept {
    std::uint64_t n = 0;
    for (std::size_t p = 1; p < counts_.size(); ++p) n += counts_[p].count.load(std::memory_order_relaxed);
    return n;
  }
  /// Calls of another kind, on every participant (read after a quiesce: a worker refuses at any time).
  [[nodiscard]] std::uint64_t refused() const noexcept { return refused_.load(std::memory_order_relaxed); }

 private:
  /// The job function (rt::JobFn): the class comment.
  static void fn(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
    TickJob& t = *static_cast<TickJob*>(call.ctx);
    if (call.kind != bdsm::rt::JobKind::tick) {
      t.refused_.fetch_add(1, std::memory_order_relaxed);
      return;
    }
    const bdsm::rt::Ticket ticket = bdsm::rt::make_ticket(call.generation, 0, 0);
    for (std::size_t u = 0; u < static_cast<std::size_t>(kUnits); ++u) {
      if (!bdsm::rt::try_claim(t.claims_[u], ticket)) continue;
      t.values_[u] = value(t.number_, static_cast<int>(u));
      ++t.runs_[u];
      bdsm::rt::advance(t.counts_[static_cast<std::size_t>(call.participant)]);
    }
    if (call.participant != 0) return;
    // Every unit is claimed: wait for the counts of this job's participants, then fold.
    t.done_ += static_cast<std::uint32_t>(kUnits);
    for (;;) {
      std::uint32_t n = 0;
      for (const bdsm::rt::CountWord& w : t.counts_) n += w.count.load(std::memory_order_acquire);
      if (n == t.done_) break;
      bdsm::rt::cpu_relax();
    }
    t.result_ = 0.0;
    for (const double v : t.values_) t.result_ += v;
  }

  std::array<bdsm::rt::TicketWord, kUnits>
      claims_{};                                  ///< per unit, its claim (a ticket of the job's generation)
  std::array<bdsm::rt::CountWord, 16> counts_{};  ///< per participant (the test pool's most: max_p())
  std::array<double, kUnits> values_{};           ///< the running job's values, each its claimer's
  std::array<std::uint64_t, kUnits> runs_{};      ///< runs()
  std::atomic<std::uint64_t> refused_{0};         ///< refused()
  std::uint32_t done_ = 0;                        ///< units over every job so far, participant 0's
  int number_ = 0;                                ///< the running job's, written before it is published
  double result_ = 0.0;                           ///< result()
};

/// `inner` with the kind of every job it is handed replaced while `as` is set: a descriptor whose kind is
/// not its function's.
class KindSwap final : public bdsm::rt::Executor {
 public:
  /// Around `inner`, which outlives it; no kind replaced.
  explicit KindSwap(bdsm::rt::Executor& inner) noexcept : inner_(inner) {}
  std::optional<bdsm::rt::JobKind> as;  ///< the kind written into each job, if any
  // Executor's members: the inner one's, run() with the kind replaced.
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override {
    return inner_.max_participants();
  }
  [[nodiscard]] bdsm::Status begin_block(std::uint64_t block_id,
                                         int participants) noexcept BDSM_NONBLOCKING override {
    return inner_.begin_block(block_id, participants);
  }
  void end_block() noexcept BDSM_NONBLOCKING override { inner_.end_block(); }
  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job,
                                 int participants) noexcept BDSM_NONBLOCKING override {
    bdsm::rt::Job j = job;
    if (as) j.kind = *as;
    return inner_.run(j, participants);
  }
  void quiesce() noexcept override { inner_.quiesce(); }

 private:
  bdsm::rt::Executor& inner_;  ///< the executor that runs the jobs
};

// ---- HoldWait --------------------------------------------------------------------------------------

/// The hold's controls: armed, a worker's next claim attempt holds there (holding no claim) until
/// release; held tells the test it is there.
struct HoldControl {
  std::atomic<bool> armed{false};
  std::atomic<bool> held{false};
  std::atomic<bool> release{false};
};

/// SpinWait with one hold (wait_ctx: a HoldControl, or null for none).
struct HoldWait {
  static constexpr bool kSerial = false;
  static constexpr bool kRealtime = false;
  explicit HoldWait(void* wait_ctx) noexcept : ctl_(static_cast<HoldControl*>(wait_ctx)) {}
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) noexcept {
    if (ctl_ != nullptr && at.participant != 0 && ctl_->armed.exchange(false, std::memory_order_acq_rel)) {
      ctl_->held.store(true, std::memory_order_release);
      while (!ctl_->release.load(std::memory_order_acquire)) bdsm::rt::cpu_relax();
    }
    return bdsm::rt::ClaimAdvice::claim;
  }
  void unit_boundary(const bdsm::rt::SwitchPoint& /*at*/) noexcept {}
  template <class Done>
  void wait_for(const bdsm::rt::SwitchPoint& /*at*/, Done&& done, bdsm::rt::Progress& /*progress*/) noexcept {
    while (!done()) bdsm::rt::cpu_relax();
  }
  void signal(bdsm::rt::Progress& /*progress*/) noexcept {}
  void relax() noexcept { bdsm::rt::cpu_relax(); }

 private:
  HoldControl* ctl_;
};
static_assert(bdsm::rt::WaitPolicy<HoldWait>);

// ---- The synthetic job -----------------------------------------------------------------------------

/// One per-sample cluster. Its driver's step: rows (phase 0), the sample-scope table opened (phase 2)
/// and continued (phase 3), then 1-3 passes (phase 1) as its data decide, each followed by a serial
/// reduction, then the capture. Every unit writes only its own entries; the step folds in index
/// order. `overrun`: the step asks for more passes than max_phases_per_sample allows (a fault).
class SynthCluster {
 public:
  enum Kind : int { kRows = 0, kPass = 1, kOpen = 2, kContinue = 3 };
  static constexpr int kPassUnits = 2;
  static constexpr int kSampleUnits = 3;
  static constexpr int kMaxPasses = 3;
  static constexpr int kMaxPhases = 3 + kMaxPasses;
  static constexpr int kRing = bdsm::kControlPeriod;

  /// `scale` multiplies the state and the step's offset (1: the values as they were; a subnormal
  /// scale keeps the cluster's values in the subnormal range). `ran`: per participant, the units
  /// and driver samples run (null: not counted).
  explicit SynthCluster(int index, double scale = 1.0, std::int64_t* ran = nullptr)
      : index_(index),
        rows_(4 + index),
        scale_(scale),
        ran_(ran),
        x_(static_cast<std::size_t>(rows_)),
        v_(static_cast<std::size_t>(rows_)),
        who_(static_cast<std::size_t>(rows_ + kPassUnits + 2 * kSampleUnits), -1),
        flushed_(who_.size(), -1),
        opener_(kSampleUnits, -1) {
    for (int r = 0; r < rows_; ++r) {
      x_[static_cast<std::size_t>(r)] = (0.25 * (r + 1) + 0.125 * index) * scale;  // exact at scale 1
      v_[static_cast<std::size_t>(r)] = -0.0625 * r * scale;
    }
    for (int u = 0; u < rows_; ++u)
      row_units_.push_back({static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u + 1)});
    for (int u = 0; u < kPassUnits; ++u)
      pass_units_.push_back({static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u + 1)});
    for (int u = 0; u < kSampleUnits; ++u)
      sample_units_.push_back({static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u + 1)});
    tables_[0] = {bdsm::rt::ClaimScope::phase, row_units_};
    tables_[1] = {bdsm::rt::ClaimScope::phase, pass_units_};
    tables_[2] = {bdsm::rt::ClaimScope::sample, sample_units_};
    phases_[kRows] = {0, &SynthCluster::rows, this, bdsm::rt::PhaseRole::claims};
    phases_[kPass] = {1, &SynthCluster::pass, this, bdsm::rt::PhaseRole::claims};
    phases_[kOpen] = {2, &SynthCluster::open, this, bdsm::rt::PhaseRole::claims};
    phases_[kContinue] = {2, &SynthCluster::cont, this, bdsm::rt::PhaseRole::continues};
  }
  SynthCluster(const SynthCluster&) = delete;
  SynthCluster& operator=(const SynthCluster&) = delete;

  [[nodiscard]] bdsm::rt::ClusterSpec spec() noexcept {
    return {&SynthCluster::step, this, static_cast<std::uint32_t>(rows_), kMaxPhases, tables_, phases_};
  }
  [[nodiscard]] int index() const noexcept { return index_; }
  [[nodiscard]] int rows() const noexcept { return rows_; }
  /// Participant 0's first row unit waits for `gate` (the rebinding test's hold), when set.
  void set_gate(std::atomic<bool>* gate) noexcept { gate_ = gate; }
  void set_overrun(bool overrun) noexcept { overrun_ = overrun; }
  /// Called by the driver's step as each stage starts, before its work, with (sample, stage,
  /// participant): the tests' hook for a call from inside a job (NestedRun). Null: none.
  using StepHook = void (*)(void* ctx, int sample, int stage, int participant) noexcept BDSM_NONBLOCKING;
  void set_hook(StepHook hook, void* ctx) noexcept {
    hook_ = hook;
    hook_ctx_ = ctx;
  }
  /// An event between jobs (a strike): changes the state the next job starts from.
  void strike(double amount) noexcept { x_[0] += amount; }
  /// Continuing parts run by a participant other than the unit's opener (the sample scope broken).
  [[nodiscard]] int scope_violations() const noexcept {
    int v = 0;
    for (const int n : violations_) v += n;
    return v;
  }
  /// The participant that last ran unit u of the row, pass, open and continue tables, in that order.
  [[nodiscard]] const std::vector<int>& who() const noexcept { return who_; }
  /// For the same units: 1 if the participant flushed denormals when it ran the unit, else 0 (R9).
  [[nodiscard]] const std::vector<int>& flushed() const noexcept { return flushed_; }
  [[nodiscard]] double capture(int s) const noexcept { return ring_[s]; }
  /// Coverage: samples this cluster's driver ran on a worker; sample-scope units a worker opened
  /// (and so continued: scope_violations() counts any other).
  [[nodiscard]] std::int64_t driven_by_workers() const noexcept { return driven_by_workers_; }
  [[nodiscard]] std::int64_t opened_by_workers() const noexcept {
    std::int64_t n = 0;
    for (const std::int64_t k : opened_by_workers_) n += k;
    return n;
  }

  /// Every double of the state, as bits (signed zeros and NaN payloads count).
  void digest(std::vector<std::uint64_t>& out) const {
    auto put = [&out](double d) { out.push_back(std::bit_cast<std::uint64_t>(d)); };
    for (const double d : x_) put(d);
    for (const double d : v_) put(d);
    for (const double d : w_) put(d);
    for (const double d : y_) put(d);
    for (const double d : z_) put(d);
    put(a_);
    put(b_);
    put(c_);
    put(d_);
    for (const double d : ring_) put(d);
    out.push_back(static_cast<std::uint64_t>(passes_seen_));
  }

 private:
  static double fold(const double* a, int n) noexcept {
    double s = 0.0;
    for (int i = 0; i < n; ++i) s += a[i];
    return s;
  }
  static int step(void* ctx, int sample, int stage, int participant) noexcept BDSM_NONBLOCKING {
    auto& c = *static_cast<SynthCluster*>(ctx);
    if (c.hook_ != nullptr) c.hook_(c.hook_ctx_, sample, stage, participant);
    double* x = c.x_.data();
    double* v = c.v_.data();
    switch (stage) {
      case 0:
        if (participant != 0) ++c.driven_by_workers_;
        c.count(participant);
        c.a_ = fold(x, c.rows_) * 1e-3 + 0.1 * c.scale_;
        return kRows;
      case 1:
        c.b_ = fold(v, c.rows_) * 0.5;
        return kOpen;
      case 2:
        c.c_ = fold(c.y_.data(), kSampleUnits) * 0.25;
        return kContinue;
      case 3: {
        c.d_ = fold(c.z_.data(), kSampleUnits) + fold(c.w_.data(), kPassUnits) * 0.125;
        const auto bits = std::bit_cast<std::uint64_t>(c.d_);
        c.passes_target_ = c.overrun_ ? kMaxPasses + 2 : 1 + static_cast<int>((bits >> 20) % kMaxPasses);
        c.passes_done_ = 0;
        break;
      }
      default:
        c.d_ = c.d_ * 0.5 + fold(c.w_.data(), kPassUnits) * 1e-2;  // the pass's serial reduction
        break;
    }
    if (c.passes_done_ < c.passes_target_) {
      ++c.passes_done_;
      ++c.passes_seen_;
      return kPass;
    }
    c.ring_[sample] = fold(x, c.rows_) + fold(v, c.rows_) * 0.5 + fold(c.y_.data(), kSampleUnits) * 0.25 +
                      fold(c.z_.data(), kSampleUnits) * 0.125 + fold(c.w_.data(), kPassUnits) * 0.0625;
    return bdsm::rt::kSampleEnd;
  }
  static void rows(void* ctx, std::uint32_t u, int participant) noexcept BDSM_NONBLOCKING {
    auto& c = *static_cast<SynthCluster*>(ctx);
    if (participant == 0 && c.gate_ != nullptr) {
      while (!c.gate_->load(std::memory_order_acquire)) bdsm::rt::cpu_relax();
    }
    double* x = c.x_.data();
    double* v = c.v_.data();
    x[u] = x[u] * 0.999 + c.a_ * (u + 1) * 1e-3;
    v[u] = v[u] * 0.5 + x[u] * c.a_;
    c.mark(u, participant);
  }
  // Unit i of the row, pass, open and continue tables, in that order: who ran it, and flushing?
  void mark(std::size_t i, int participant) noexcept {
    who_.data()[i] = participant;
    flushed_.data()[i] = bdsm::DenormalGuard::active() ? 1 : 0;
    count(participant);
  }
  // Each participant's element is written on its own thread only.
  void count(int participant) noexcept {
    if (ran_ != nullptr) ++ran_[participant];
  }
  static void pass(void* ctx, std::uint32_t u, int participant) noexcept BDSM_NONBLOCKING {
    auto& c = *static_cast<SynthCluster*>(ctx);
    c.w_[u] = c.w_[u] * 0.75 + c.d_ * (u + 1) * 1e-3;
    c.mark(static_cast<std::size_t>(c.rows_) + u, participant);
  }
  static void open(void* ctx, std::uint32_t u, int participant) noexcept BDSM_NONBLOCKING {
    auto& c = *static_cast<SynthCluster*>(ctx);
    c.y_[u] = c.b_ * (u + 1) + c.z_[u] * 0.25;
    c.opener_.data()[u] = participant;
    if (participant != 0) ++c.opened_by_workers_[u];
    c.mark(static_cast<std::size_t>(c.rows_ + kPassUnits) + u, participant);
  }
  static void cont(void* ctx, std::uint32_t u, int participant) noexcept BDSM_NONBLOCKING {
    auto& c = *static_cast<SynthCluster*>(ctx);
    c.z_[u] = c.y_[u] * 0.5 + c.c_ * 1e-2 * (u + 1);
    if (c.opener_.data()[u] != participant) ++c.violations_[u];  // per unit: its holder's alone
    c.mark(static_cast<std::size_t>(c.rows_ + kPassUnits + kSampleUnits) + u, participant);
  }

  const int index_;
  const int rows_;
  const double scale_;
  std::int64_t* const ran_;
  std::vector<double> x_, v_;
  std::array<double, kPassUnits> w_{};
  std::array<double, kSampleUnits> y_{}, z_{};
  double a_ = 0.0, b_ = 0.0, c_ = 0.0, d_ = 0.0;
  int passes_target_ = 0, passes_done_ = 0;
  std::int64_t passes_seen_ = 0;
  std::array<double, kRing> ring_{};
  std::vector<int> who_;
  std::vector<int> flushed_;
  std::vector<int> opener_;
  std::array<int, kSampleUnits> violations_{};
  std::array<std::int64_t, kSampleUnits> opened_by_workers_{};
  std::int64_t driven_by_workers_ = 0;
  std::atomic<bool>* gate_ = nullptr;
  bool overrun_ = false;
  StepHook hook_ = nullptr;
  void* hook_ctx_ = nullptr;
  std::vector<bdsm::rt::UnitSpec> row_units_, pass_units_, sample_units_;
  bdsm::rt::TableSpec tables_[3];
  bdsm::rt::PhaseSpec phases_[4];
};

/// The job's output, which participant 0 mixes the sub-block units' outputs into in plan order.
struct Mix {
  std::array<double, bdsm::kControlPeriod> out{};
};

/// A trailing unit: reads its cluster's captures in sample order.
struct Trailer {
  const SynthCluster* cluster = nullptr;
  Mix* mixed = nullptr;
  double state = 0.0;
  std::array<double, bdsm::kControlPeriod> out{};
  int last_participant = -1;
  std::int64_t by_workers = 0;  ///< samples read on a worker
  std::int64_t* ran = nullptr;  ///< per participant, samples read (SynthJob's counts)
  static void run(void* ctx, int sample, int participant) noexcept BDSM_NONBLOCKING {
    auto& t = *static_cast<Trailer*>(ctx);
    t.state = t.state * 0.5 + t.cluster->capture(sample);
    t.out[static_cast<std::size_t>(sample)] = t.state;
    t.last_participant = participant;
    if (participant != 0) ++t.by_workers;
    if (t.ran != nullptr) ++t.ran[participant];
  }
  static void mix(void* ctx, int samples, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& t = *static_cast<Trailer*>(ctx);
    for (int i = 0; i < samples; ++i) {
      t.mixed->out[static_cast<std::size_t>(i)] += t.out[static_cast<std::size_t>(i)];
    }
  }
};

/// A plain sub-block unit: a voice that synchronizes with no other cluster.
struct Voice {
  Mix* mixed = nullptr;
  double phase = 0.0;
  std::array<double, bdsm::kControlPeriod> out{};
  int last_participant = -1;
  std::int64_t by_workers = 0;  ///< jobs stepped on a worker
  std::int64_t* ran = nullptr;  ///< per participant, jobs stepped (SynthJob's counts)
  static void run(void* ctx, int samples, int participant) noexcept BDSM_NONBLOCKING {
    auto& v = *static_cast<Voice*>(ctx);
    for (int i = 0; i < samples; ++i) {
      v.phase = v.phase * 0.999 + 0.01;
      v.out[static_cast<std::size_t>(i)] = v.phase * 0.5;
    }
    v.last_participant = participant;
    if (participant != 0) ++v.by_workers;
    if (v.ran != nullptr) ++v.ran[participant];
  }
  static void mix(void* ctx, int samples, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& v = *static_cast<Voice*>(ctx);
    for (int i = 0; i < samples; ++i) {
      v.mixed->out[static_cast<std::size_t>(i)] += v.out[static_cast<std::size_t>(i)] * 0.5;
    }
  }
};

/// The synthetic job's shape.
struct Shape {
  int clusters = 3;          ///< 1-3: cluster 0 driven by participant 0, the others by claimed drivers
  bool trailing = true;      ///< a trailing unit per cluster
  bool voice = true;         ///< a plain sub-block unit
  int max_participants = 4;  ///< the plan's bound
  double scale = 1.0;        ///< the clusters' scale (SynthCluster): subnormal for the fp_control test
};

/// The synthetic job and its plan; sub-block units in plan order: per claimable cluster its driver
/// then its trailing unit, then the voice, then cluster 0's trailing unit.
class SynthJob {
 public:
  explicit SynthJob(const Shape& shape) : shape_(shape) {
    for (int c = 0; c < shape.clusters; ++c) {
      clusters_.push_back(std::make_unique<SynthCluster>(c, shape.scale, ran_.data()));
    }
    for (int c = 0; c < shape.clusters; ++c) {
      trailers_.push_back(std::make_unique<Trailer>());
      trailers_.back()->cluster = clusters_[static_cast<std::size_t>(c)].get();
      trailers_.back()->mixed = &mixed_;
      trailers_.back()->ran = ran_.data();
    }
    voice_.mixed = &mixed_;
    voice_.ran = ran_.data();
    for (auto& c : clusters_) cluster_specs_.push_back(c->spec());
    for (int c = 1; c < shape.clusters; ++c) {
      subblocks_.push_back(
          {bdsm::rt::SubBlockKind::driver, static_cast<std::uint32_t>(c), nullptr, nullptr, nullptr});
      if (shape.trailing) {
        subblocks_.push_back({bdsm::rt::SubBlockKind::trailing, static_cast<std::uint32_t>(c), nullptr,
                              &Trailer::run, trailers_[static_cast<std::size_t>(c)].get(), &Trailer::mix});
      }
    }
    if (shape.voice) {
      subblocks_.push_back({bdsm::rt::SubBlockKind::plain, 0, &Voice::run, nullptr, &voice_, &Voice::mix});
    }
    if (shape.trailing) {
      subblocks_.push_back(
          {bdsm::rt::SubBlockKind::trailing, 0, nullptr, &Trailer::run, trailers_[0].get(), &Trailer::mix});
    }
    spec_ = {shape.max_participants, cluster_specs_, subblocks_};
    arena_ = std::make_unique<bdsm::HeapArena>(bdsm::rt::JobPlan::required_bytes(spec_));
  }
  SynthJob(const SynthJob&) = delete;
  SynthJob& operator=(const SynthJob&) = delete;

  bdsm::Status init() { return plan_.init(*arena_, spec_); }
  /// The plan built with the sub-block units in `order`, a permutation of spec().subblocks (the claim
  /// order's checks), instead of the job's own order. The arena fits either: it depends on the counts.
  bdsm::Status init(std::span<const bdsm::rt::SubBlockSpec> order) {
    return plan_.init(*arena_, bdsm::rt::JobSpec{shape_.max_participants, cluster_specs_, order});
  }
  template <class Wait>
  bdsm::Status bind(bdsm::rt::Executor& e) {
    return plan_.bind<Wait>(e);
  }
  /// One job of n samples at this job's sample time (advanced when the job ran: ok). Nonblocking, as
  /// the plan's run is: a block function (the RealtimeSanitizer check's) calls it.
  bdsm::Status run(int n, int participants) noexcept BDSM_NONBLOCKING {
    const bdsm::Status s = plan_.run(n, participants, sample_time_);
    if (s == bdsm::Status::ok) sample_time_ += static_cast<std::uint64_t>(n);
    return s;
  }
  /// The samples left before the next control tick.
  [[nodiscard]] int left_in_tick() const noexcept {
    return bdsm::kControlPeriod - static_cast<int>(sample_time_ % bdsm::kControlPeriod);
  }

  [[nodiscard]] std::vector<std::uint64_t> digest() const {
    std::vector<std::uint64_t> out;
    for (const auto& c : clusters_) c->digest(out);
    for (const auto& t : trailers_) {
      out.push_back(std::bit_cast<std::uint64_t>(t->state));
      for (const double d : t->out) out.push_back(std::bit_cast<std::uint64_t>(d));
    }
    out.push_back(std::bit_cast<std::uint64_t>(voice_.phase));
    for (const double d : voice_.out) out.push_back(std::bit_cast<std::uint64_t>(d));
    for (const double d : mixed_.out) out.push_back(std::bit_cast<std::uint64_t>(d));
    out.push_back(sample_time_);
    return out;
  }

  bdsm::rt::JobPlan& plan() noexcept { return plan_; }
  const Shape& shape() const noexcept { return shape_; }
  const bdsm::rt::JobSpec& spec() const noexcept { return spec_; }
  SynthCluster& cluster(int c) noexcept { return *clusters_[static_cast<std::size_t>(c)]; }
  Trailer& trailer(int c) noexcept { return *trailers_[static_cast<std::size_t>(c)]; }
  Voice& voice() noexcept { return voice_; }
  [[nodiscard]] std::uint64_t sample_time() const noexcept { return sample_time_; }
  [[nodiscard]] int scope_violations() const noexcept {
    int v = 0;
    for (const auto& c : clusters_) v += c->scope_violations();
    return v;
  }
  /// Units, continuing parts, driver samples, trailing samples and voice jobs participant p has run
  /// (read once its jobs are over: each unit's writes reach participant 0 through its count).
  [[nodiscard]] std::int64_t units_run(int p) const noexcept { return ran_[static_cast<std::size_t>(p)]; }
  /// Sub-block units completed on workers: claimed drivers' samples, trailing samples and voice jobs
  /// (read between jobs). Nonzero: some worker's sub-block count has advanced.
  [[nodiscard]] std::int64_t subblock_work_on_workers() const noexcept {
    std::int64_t n = voice_.by_workers;
    for (const auto& c : clusters_) n += c->driven_by_workers();
    for (const auto& t : trailers_) n += t->by_workers;
    return n;
  }
  /// The plan's protocol words, for a watchdog's report (JobPlanTestAccess::dump).
  void dump(std::FILE* f) const;
  /// Between jobs: every completion count set to `counts` and every sub-block count to `subblock`
  /// (JobPlanTestAccess::seed_counts: the executor quiesced first), to take them across 2^32.
  void seed_counts(std::uint32_t counts, std::uint32_t subblock) noexcept;
  /// Whether participant p's counts have passed 2^32 since seed_counts(counts, subblock): one of its
  /// completion counts below `counts`, or its sub-block count below `subblock` (each only grows, by
  /// far less than 2^32 in a test, so a value below its seed has wrapped).
  [[nodiscard]] bool wrapped(int p, std::uint32_t counts, std::uint32_t subblock) const noexcept;

 private:
  Shape shape_;
  std::array<std::int64_t, bdsm::rt::JobPlan::kMaxParticipants> ran_{};  // units_run()
  std::vector<std::unique_ptr<SynthCluster>> clusters_;
  std::vector<std::unique_ptr<Trailer>> trailers_;
  Voice voice_;
  Mix mixed_;
  std::vector<bdsm::rt::ClusterSpec> cluster_specs_;
  std::vector<bdsm::rt::SubBlockSpec> subblocks_;
  bdsm::rt::JobSpec spec_;
  std::unique_ptr<bdsm::HeapArena> arena_;
  bdsm::rt::JobPlan plan_;
  std::uint64_t sample_time_ = 0;
};

// ---- NestedRun -------------------------------------------------------------------------------------

/// A call to the plan's run() from inside one of its jobs (R12), made by the main cluster's step:
/// armed, it is made once, on participant 0 as stage 0 of sample `at_sample` starts, with `samples`
/// and `participants` at the job's sample time, and what run() returned is recorded. With
/// `clear_overrun`, cluster 0's overrun (a fault in each sample that has it) ends there, just before
/// the call, so a fault recorded before the call must survive it. `call` false makes no call: the
/// twin's side, which ends its overrun at the same sample.
struct NestedRun {
  bdsm::rt::JobPlan* plan = nullptr;
  SynthCluster* main = nullptr;
  const SynthJob* job = nullptr;
  int at_sample = 1;
  int samples = 1;
  int participants = 1;
  bool armed = false;
  bool call = true;
  bool clear_overrun = false;
  int calls = 0;
  bdsm::Status status = bdsm::Status::ok;

  void attach(SynthJob& j) noexcept {
    plan = &j.plan();
    main = &j.cluster(0);
    job = &j;
    main->set_hook(&NestedRun::hook, this);
  }
  static void hook(void* ctx, int sample, int stage, int participant) noexcept BDSM_NONBLOCKING {
    auto& n = *static_cast<NestedRun*>(ctx);
    if (!n.armed || participant != 0 || sample != n.at_sample || stage != 0) return;
    n.armed = false;
    if (n.clear_overrun) n.main->set_overrun(false);
    if (!n.call) return;
    ++n.calls;
    n.status = n.plan->run(n.samples, n.participants, n.job->sample_time());
  }
};

}  // namespace bdsmtest::job

// ---- The seam job.hpp declares ---------------------------------------------------------------------

namespace bdsm::rt {

/// Tests' access to a JobPlan's protocol words (job.hpp declares it; defined here, for tests only).
struct JobPlanTestAccess {
  /// Off the audio thread, between jobs: quiesces the bound executor (no worker inside fn), then sets
  /// every (cluster, participant) completion count to `counts` and every participant's sub-block
  /// count to `subblock`. Participant 0 reads them after these stores; a worker, after it has read
  /// the next job's descriptor (JobSlots' release and acquire).
  static void seed_counts(JobPlan& plan, std::uint32_t counts, std::uint32_t subblock) noexcept {
    plan.quiesce();
    for (CountWord& w : plan.counts_) w.count.store(counts, std::memory_order_relaxed);
    for (CountWord& w : plan.subblock_counts_) w.count.store(subblock, std::memory_order_relaxed);
  }
  /// Participant p's completion count of cluster c (between jobs: every unit's store has been seen).
  [[nodiscard]] static std::uint32_t count(const JobPlan& plan, std::uint32_t c, int p) noexcept {
    return plan.counts_[c * static_cast<std::size_t>(plan.max_participants_) + static_cast<std::size_t>(p)]
        .count.load(std::memory_order_acquire);
  }
  [[nodiscard]] static std::uint32_t subblock_count(const JobPlan& plan, int p) noexcept {
    return plan.subblock_counts_[static_cast<std::size_t>(p)].count.load(std::memory_order_acquire);
  }
  /// How many of the plan's ticket words are not 0, of each kind.
  struct Tickets {
    std::size_t claims = 0;    ///< the units' and the sub-block units' claim words
    std::size_t release = 0;   ///< the clusters' release words
    std::size_t captured = 0;  ///< the clusters' captured words
  };
  /// Counts them (between jobs, or after a bind and before its first job: no worker inside fn).
  [[nodiscard]] static Tickets tickets(const JobPlan& plan) noexcept {
    const auto used = [](auto words) {
      std::size_t n = 0;
      for (const auto& w : words) n += w.ticket.load(std::memory_order_acquire) != 0 ? 1 : 0;
      return n;
    };
    return {used(plan.claims_), used(plan.release_), used(plan.captured_)};
  }
  /// The protocol's words (relaxed loads: a diagnostic, any time): per cluster its release and
  /// captured tickets as (generation, instance, kind) and its participants' counts; each sub-block
  /// unit's claim ticket; the participants' sub-block counts.
  static void dump(const JobPlan& plan, std::FILE* f) {
    auto ticket = [f](Ticket t) {
      std::fprintf(f, "(%llu, %u, %u)", static_cast<unsigned long long>(ticket_generation(t)),
                   ticket_instance(t), ticket_kind(t));
    };
    const auto bound = static_cast<std::size_t>(plan.max_participants_);
    std::fprintf(f, "job plan: %zu clusters, %zu sub-block units, %zu participants at most\n",
                 plan.clusters_.size(), plan.subblocks_.size(), bound);
    if (plan.release_.empty()) return;  // no words (the Cortex-M7)
    for (std::size_t c = 0; c < plan.clusters_.size(); ++c) {
      std::fprintf(f, "  cluster %zu: release ", c);
      ticket(plan.release_[c].ticket.load(std::memory_order_relaxed));
      std::fprintf(f, ", captured ");
      ticket(plan.captured_[c].ticket.load(std::memory_order_relaxed));
      std::fprintf(f, ", counts");
      for (std::size_t q = 0; q < bound; ++q) {
        std::fprintf(
            f, " %u",
            static_cast<unsigned>(plan.counts_[c * bound + q].count.load(std::memory_order_relaxed)));
      }
      std::fprintf(f, "\n");
    }
    static constexpr const char* kKind[] = {"plain", "driver", "trailing"};
    for (std::size_t j = 0; j < plan.subblocks_.size(); ++j) {
      const auto& sb = plan.subblocks_[j];
      std::fprintf(f, "  sub-block unit %zu (%s, cluster %u): claim ", j,
                   kKind[std::min<std::size_t>(static_cast<std::size_t>(sb.kind), 2)],
                   static_cast<unsigned>(sb.cluster));
      ticket(plan.claims_[plan.units_.size() + j].ticket.load(std::memory_order_relaxed));
      std::fprintf(f, "\n");
    }
    std::fprintf(f, "  sub-block counts");
    for (std::size_t q = 0; q < bound; ++q) {
      std::fprintf(f, " %u",
                   static_cast<unsigned>(plan.subblock_counts_[q].count.load(std::memory_order_relaxed)));
    }
    std::fprintf(f, "\n");
  }
};

}  // namespace bdsm::rt

inline void bdsmtest::job::SynthJob::dump(std::FILE* f) const { bdsm::rt::JobPlanTestAccess::dump(plan_, f); }
inline void bdsmtest::job::SynthJob::seed_counts(std::uint32_t counts, std::uint32_t subblock) noexcept {
  bdsm::rt::JobPlanTestAccess::seed_counts(plan_, counts, subblock);
}
inline bool bdsmtest::job::SynthJob::wrapped(int p, std::uint32_t counts,
                                             std::uint32_t subblock) const noexcept {
  if (bdsm::rt::JobPlanTestAccess::subblock_count(plan_, p) < subblock) return true;
  for (std::size_t c = 0; c < clusters_.size(); ++c) {
    if (bdsm::rt::JobPlanTestAccess::count(plan_, static_cast<std::uint32_t>(c), p) < counts) return true;
  }
  return false;
}
