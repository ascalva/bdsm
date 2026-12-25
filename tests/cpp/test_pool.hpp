#pragma once
// The test pool (the P3 plan, P3.2, "Builds in the tests"; read-protocol.md 4): TestPool<Wait>, an
// Executor whose workers are threads made at construction, and the hooked spin policy.
//
// - Between blocks the workers park on a 32-bit block word. begin_block wakes them (one notify_all,
//   only when the block has more than one participant and a worker sleeps), with the fence pairing
//   of ParkWait: begin_block advances the block word, fences (seq_cst), then reads the sleeper count;
//   a worker counts itself as a sleeper, fences, reloads the block word, and waits only on the value
//   it loaded. Either the worker sees the new block or begin_block sees the sleeper. begin_block is
//   nonblocking (the RealtimeSanitizer runs call it from a nonblocking block function, as the plugin
//   will) and its wake, which also calls the probe's note_wake, is the one annotated escape of the
//   pool (BDSM_POOLS_ESCAPE_BEGIN/END and RealtimeOff, park_wait.hpp). run() never wakes anyone.
// - In a block a worker spins on the job slots (JobSlots, the one implementation every pool shares)
//   and calls fn for every job whose cap includes it, until the block ends or a spin cap passes
//   (large under ThreadSanitizer); then it parks, and that park is its one park of the block. With a
//   probe (rt_probe.hpp) each worker attaches as participant i, opens one region per block it takes
//   part in, and calls note_park before it parks. The pool is declared after its probe and joined
//   before the probe ends.
// - quiesce() retires every published job: a worker announces the job it is about to enter, then
//   reads the retired floor (a seq_cst pair with quiesce, which raises the floor, then waits until no
//   worker is inside fn). So no worker is in fn when quiesce returns, and none enters an older job.
//   Teardown: quiesce, then stop, wake and join.
// - The seeded controls (7.4's elastic row): skipping a job, entering late (after a delay, or once
//   participant 0 has reached a sample), and serializing (workers one at a time beside the running
//   caller, or the caller first) are the pool's and work under any policy. The controls inside a job
//   (delays, stops, a perturbed claim order, the straggler's hold) need switch points: TestHooks
//   gives them to the hooked spin policy (HookedSpinWait) and to ParkWait (HookedParkWait).
// - Per-participant coverage counts (units per phase kind among them: which phases a job opened), and
//   records of each participant's last switch point, which the watchdog (watchdog.hpp) prints, through
//   dump(), instead of hanging.
//
// Nothing the pool or the hooks add orders the job's data: the hooks' state is per participant, their
// records and every control word are relaxed atomics, and the hooks make no acquire or release
// operation on a protocol word. ThreadSanitizer therefore sees the protocol's own edges (JobSlots,
// claims, release words, counts) plus the pool's, none of which can hide one: the block word, read
// with acquire as a worker joins a block, outside any job; quiesce's floor, which a worker reads
// (seq_cst) just before it enters a job, where JobSlots' acquire of that job's generation already
// orders it after everything the caller did before; and the release that ends a worker's job, which
// quiesce reads, off the job path. Inside a job a worker, a straggler included, reads none of them.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/pools/park_wait.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#include "rt_probe.hpp"
#include "watchdog.hpp"

#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define BDSMTEST_POOL_TSAN 1
#endif
#endif
#if defined(__SANITIZE_THREAD__) && !defined(BDSMTEST_POOL_TSAN)
#define BDSMTEST_POOL_TSAN 1
#endif

namespace bdsmtest::pool {

#if defined(BDSMTEST_POOL_TSAN)
inline constexpr bool kTsan = true;
#else
inline constexpr bool kTsan = false;
#endif

/// An environment variable as an int, or `fallback` when unset or empty.
inline int env_int(const char* name, int fallback) {
  const char* v = std::getenv(name);
  return v != nullptr && *v != '\0' ? std::atoi(v) : fallback;
}
/// The machine's hardware threads (at least 1).
inline int cores() {
  const unsigned n = std::thread::hardware_concurrency();
  return n == 0 ? 1 : static_cast<int>(n);
}
/// The largest participant count the threaded checks run: BDSM_P3_MAX_P if set (scripts/ci_local.sh
/// tsan sets 8: P = 1-8 on the 8 performance cores), else 4 under ThreadSanitizer (CI's tsan runner
/// has 4 vCPUs) and 8 elsewhere; 1 to 16.
inline int max_p() { return std::clamp(env_int("BDSM_P3_MAX_P", kTsan ? 4 : 8), 1, 16); }
/// The largest count SpinWait and the hooked spin policy run: max_p(), but never above the cores,
/// where a pure spin can stall (ParkWait is for that).
inline int max_spin_p() { return std::min(max_p(), cores()); }

/// A delay with no clock and no system call: `n` spin hints (inside regions and job code).
inline void spin(std::uint32_t n) noexcept BDSM_NONBLOCKING {
  for (std::uint32_t i = 0; i < n; ++i) bdsm::rt::cpu_relax();
}

/// A small seeded generator (splitmix64): nonblocking, one per participant.
struct Rng {
  std::uint64_t state = 1;
  std::uint64_t next() noexcept BDSM_NONBLOCKING {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31U);
  }
  /// True with probability p (never for p <= 0, always for p >= 1).
  bool chance(double p) noexcept BDSM_NONBLOCKING {
    return p > 0.0 && static_cast<double>(next() >> 11U) * 0x1.0p-53 < p;
  }
  /// Uniform in 0 .. n - 1 (0 for n == 0).
  std::uint32_t below(std::uint32_t n) noexcept BDSM_NONBLOCKING {
    return n == 0 ? 0 : static_cast<std::uint32_t>(next() % n);
  }
};

/// How workers run beside the caller (read-protocol 3.11, serializing host pools).
enum class Serialize : std::uint8_t {
  none,          ///< every worker runs as it comes
  workers,       ///< one worker inside fn at a time, beside the running caller
  caller_first,  ///< a worker enters fn only once the caller's run() has returned: it finds the job closed
};

/// The seeded controls (7.4's elastic row). Probabilities per decision; each participant draws from
/// its own generator, seeded from `seed` and its index.
struct Controls {
  std::uint64_t seed = 1;
  // The pool's, under any policy: per worker and job.
  double skip_job = 0.0;  ///< sit the job out (an absent participant)
  double late = 0.0;      ///< enter after a delay of 1 .. late_spins spin hints
  std::uint32_t late_spins = 20000;
  double late_sample = 0.0;  ///< enter once participant 0 has reached sample late_sample_k (its
                             ///< records: hooked policies; otherwise once the job is over)
  int late_sample_k = 4;
  Serialize serialize = Serialize::none;
  bool drop_fp_copy = false;  ///< R9's positive control: workers get their own floating-point control
  // In a job, at the switch points (hooked policies):
  double delay_between = 0.0;  ///< after a unit and before a claim attempt: 1 .. delay_spins
  double delay_inside = 0.0;   ///< as a claimed unit starts, holding its claim (bounded)
  double delay_wait = 0.0;     ///< as a wait starts
  std::uint32_t delay_spins = 4000;
  double stop = 0.0;      ///< per claim attempt holding nothing (workers): leave, and sit out the block
  double shuffle = 0.0;   ///< per claim attempt: pass over the unit for now (a perturbed claim order)
  double straggle = 0.0;  ///< per worker and job: held at its first claim attempt until the next publish
  /// Sub-block units (bit j: unit j in plan order) a worker holding nothing passes over, every time: a
  /// claim order steered (M22b's check puts the drivers on the workers, the trailing units on the caller).
  std::uint64_t pass_over_subblocks = 0;
};

/// Every control of a job on (the elastic tests), with seed `seed`.
inline Controls all_controls(std::uint64_t seed, Serialize serialize = Serialize::none) {
  Controls c;
  c.seed = seed;
  c.skip_job = 0.05;
  c.late = 0.15;
  c.late_spins = 6000;
  c.late_sample = 0.05;
  c.late_sample_k = 3;
  c.serialize = serialize;
  c.delay_between = 0.05;
  c.delay_inside = 0.05;
  c.delay_wait = 0.03;
  c.delay_spins = 3000;
  c.stop = 0.01;
  c.shuffle = 0.1;
  c.straggle = 0.03;
  return c;
}

/// What a participant was last doing (the watchdog's records).
enum class Doing : std::uint8_t { idle, claim, unit, wait, parked, straggle };

/// A participant's last switch point, written by it alone (relaxed) and read by the watchdog: a
/// torn read only blurs a diagnostic.
struct alignas(bdsm::rt::kSharingGranule) Record {
  std::atomic<std::uint8_t> doing{0};
  std::atomic<std::uint8_t> what{0};
  std::atomic<std::uint8_t> holding{0};
  std::atomic<std::int32_t> cluster{-1};
  std::atomic<std::int32_t> unit{-1};
  std::atomic<std::int32_t> sample{-1};
  std::atomic<bdsm::rt::Ticket> ticket{0};
  std::atomic<std::uint64_t> generation{0};
  std::atomic<std::uint64_t> beats{0};  ///< switch points passed
};

/// The phase kinds whose units are counted apart (Counts::phase_units): a cluster's job has eleven
/// (bdsm::kJobPhases).
inline constexpr std::uint32_t kCountedKinds = 16;

/// Per-participant counts (relaxed: the test reads them between jobs or after quiesce).
struct Counts {
  std::atomic<std::uint64_t> jobs{0};   ///< fn entered (workers)
  std::atomic<std::uint64_t> units{0};  ///< units started (hooked policies)
  /// Units started in published phases of each kind below kCountedKinds, whichever the cluster (hooked
  /// policies): not a sub-block unit, nor one the driver runs alone after a refused phase.
  std::array<std::atomic<std::uint64_t>, kCountedKinds> phase_units{};
  std::atomic<std::uint64_t> parks{0};            ///< parks inside jobs (HookedParkWait)
  std::atomic<std::uint64_t> skips{0};            ///< jobs sat out (skip_job)
  std::atomic<std::uint64_t> lates{0};            ///< late entries
  std::atomic<std::uint64_t> delays{0};           ///< seeded delays in jobs
  std::atomic<std::uint64_t> stops{0};            ///< stops: left the job, sat out the block
  std::atomic<std::uint64_t> shuffles{0};         ///< claim attempts passed over
  std::atomic<std::uint64_t> straggles{0};        ///< straggler holds
  std::atomic<std::uint64_t> straggler_units{0};  ///< units started in a job after its hold: must stay 0
  std::atomic<std::uint64_t> retired{0};          ///< jobs not entered: quiesce had retired them
};
inline void bump(std::atomic<std::uint64_t>& n) noexcept BDSM_NONBLOCKING {
  n.store(n.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);  // its owner alone writes it
}

/// The pool's state every participant's hooks read: the controls (immutable once the threads run)
/// and relaxed words (none orders data).
struct Shared {
  Controls controls;
  std::atomic<std::uint64_t> published{0};    ///< the latest generation published (the straggler's release)
  std::atomic<std::uint64_t> caller_done{0};  ///< the latest generation whose run() has returned
  std::atomic<std::uint64_t> floor{0};  ///< generations quiesce retired (seq_cst with each worker's inside)
  std::atomic<bool> stop{false};
};

/// One participant's state: its own (the generator, the straggler's marks, the stop it asked for),
/// written only on its thread, and its record and counts, which others read relaxed. JobCall::wait_ctx
/// points here, per participant.
struct alignas(bdsm::rt::kSharingGranule) ParticipantState {
  Shared* shared = nullptr;
  int index = 0;
  Rng rng{};
  std::uint64_t first_claim_generation = 0;  // the job of its last first claim attempt
  std::uint64_t straggled_generation = 0;    // the job it was last held in as a straggler
  bool stop_requested = false;               // a stop: the pool sits it out for the rest of the block
  Record record;
  Counts counts;
};

/// The test pool's switch-point hooks (bdsm::pools::WaitHooks), for the hooked spin policy and for
/// ParkWait: the records, the seeded controls inside a job and the straggler. A null wait_ctx (an
/// executor without per-participant state) makes every hook a no-op.
class TestHooks {
 public:
  explicit TestHooks(void* wait_ctx) noexcept : me_(static_cast<ParticipantState*>(wait_ctx)) {}

  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) noexcept
      BDSM_NONBLOCKING {
    if (me_ == nullptr) return bdsm::rt::ClaimAdvice::claim;
    note(Doing::claim, at);
    const Controls& c = me_->shared->controls;
    if (at.participant != 0 && at.generation != me_->first_claim_generation) {
      me_->first_claim_generation = at.generation;  // its first claim attempt in this job
      if (me_->rng.chance(c.straggle)) straggle(at);
    }
    if (at.participant != 0 && !at.holding && me_->rng.chance(c.stop)) {
      me_->stop_requested = true;  // the job code honours a leave only where it holds nothing
      bump(me_->counts.stops);
      return bdsm::rt::ClaimAdvice::leave;
    }
    if (at.what == bdsm::rt::Switch::claim_subblock && at.participant != 0 && !at.holding && at.unit >= 0 &&
        at.unit < 64 && ((c.pass_over_subblocks >> static_cast<unsigned>(at.unit)) & 1U) != 0) {
      bump(me_->counts.shuffles);
      return bdsm::rt::ClaimAdvice::skip;  // steered: left for another participant
    }
    if (me_->rng.chance(c.shuffle)) {
      bump(me_->counts.shuffles);
      return bdsm::rt::ClaimAdvice::skip;
    }
    if (me_->rng.chance(c.delay_between)) delay(c);
    return bdsm::rt::ClaimAdvice::claim;
  }

  void unit_boundary(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    if (me_ == nullptr) return;
    const Controls& c = me_->shared->controls;
    if (at.what == bdsm::rt::Switch::unit_begin) {
      note(Doing::unit, at);
      bump(me_->counts.units);
      const std::uint32_t kind = bdsm::rt::ticket_kind(at.ticket);
      if (at.ticket != 0 && kind < kCountedKinds) bump(me_->counts.phase_units[kind]);
      if (at.generation == me_->straggled_generation) bump(me_->counts.straggler_units);
      if (me_->rng.chance(c.delay_inside)) delay(c);  // holding the claim: the others wait, bounded
    } else {
      note(Doing::idle, at);
      if (me_->rng.chance(c.delay_between)) delay(c);
    }
  }

  void wait_begin(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    if (me_ == nullptr) return;
    note(Doing::wait, at);
    if (me_->rng.chance(me_->shared->controls.delay_wait)) delay(me_->shared->controls);
  }
  void wait_park(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    if (me_ == nullptr) return;
    note(Doing::parked, at);
    bump(me_->counts.parks);
  }
  void wait_end(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    if (me_ != nullptr) note(Doing::idle, at);
  }

 private:
  void note(Doing doing, const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    Record& r = me_->record;
    r.doing.store(static_cast<std::uint8_t>(doing), std::memory_order_relaxed);
    r.what.store(static_cast<std::uint8_t>(at.what), std::memory_order_relaxed);
    r.holding.store(at.holding ? 1 : 0, std::memory_order_relaxed);
    r.cluster.store(at.cluster, std::memory_order_relaxed);
    r.unit.store(at.unit, std::memory_order_relaxed);
    r.sample.store(at.sample, std::memory_order_relaxed);
    r.ticket.store(at.ticket, std::memory_order_relaxed);
    r.generation.store(at.generation, std::memory_order_relaxed);
    r.beats.store(r.beats.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
  }
  void delay(const Controls& c) noexcept BDSM_NONBLOCKING {
    bump(me_->counts.delays);
    spin(1 + me_->rng.below(c.delay_spins));
  }
  // Held between reading the descriptor and its first claim until the next job is published (or
  // quiesce retires this one, or the pool stops): relaxed loads only, so the hold orders nothing.
  void straggle(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    bump(me_->counts.straggles);
    note(Doing::straggle, at);
    const Shared& s = *me_->shared;
    while (s.published.load(std::memory_order_relaxed) <= at.generation &&
           s.floor.load(std::memory_order_relaxed) < at.generation &&
           !s.stop.load(std::memory_order_relaxed)) {
      bdsm::rt::cpu_relax();
    }
    me_->straggled_generation = at.generation;
    note(Doing::claim, at);
  }

  ParticipantState* me_;
};
static_assert(bdsm::pools::WaitHooks<TestHooks>);

/// The hooked spin policy (the P3 plan's working name HookedSpinWait): SpinWait's spin, plus Hooks at
/// the switch points. It never parks and makes no system call; it adds no synchronization (the
/// hooks' state is per participant, their records relaxed), so its ThreadSanitizer runs count as
/// SpinWait's. kRealtime is false: it is a test policy.
template <bdsm::pools::WaitHooks Hooks>
class HookedSpin {
 public:
  static constexpr bool kSerial = false;
  static constexpr bool kRealtime = false;
  explicit HookedSpin(void* wait_ctx) noexcept : hooks_(wait_ctx) {}
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) noexcept {
    return hooks_.before_claim(at);
  }
  void unit_boundary(const bdsm::rt::SwitchPoint& at) noexcept { hooks_.unit_boundary(at); }
  template <class Done>
  void wait_for(const bdsm::rt::SwitchPoint& at, Done&& done, bdsm::rt::Progress& /*progress*/) noexcept {
    hooks_.wait_begin(at);
    while (!done()) bdsm::rt::cpu_relax();
    hooks_.wait_end(at);
  }
  void signal(bdsm::rt::Progress& /*progress*/) noexcept {}
  void relax() noexcept { bdsm::rt::cpu_relax(); }

 private:
  Hooks hooks_;
};

using HookedSpinWait = HookedSpin<TestHooks>;
/// ParkWait with the test hooks, parking after 16 checks: the lost-wake tests park often.
using HookedParkWait = bdsm::pools::ParkWait<TestHooks, 16>;
static_assert(bdsm::rt::WaitPolicy<HookedSpinWait> && bdsm::rt::WaitPolicy<HookedParkWait>);

/// A nonblocking call with nothing in it. RealtimeSanitizer makes a thread's state at its first
/// nonblocking call: each worker makes one as it starts, as attach() touches its stack (5.8's prepare()),
/// so that the sanitizer's own allocation does not fall in the worker's first region.
[[gnu::noinline]] inline void touch_realtime_state() noexcept BDSM_NONBLOCKING {}

/// The test pool (the file comment). Wait is the policy its jobs run (`using Wait`): a test binds
/// its job plan with it.
template <bdsm::rt::WaitPolicy W>
class TestPool final : public bdsm::rt::Executor {
 public:
  using Wait = W;
  struct Options {
    int workers = 0;  ///< participants 1 .. workers
    Controls controls{};
    bdsmtest::rt::Probe* probe = nullptr;  ///< workers attach as participants 1 .. workers
    /// Spinning for jobs inside a block stops after this long without one, and the worker parks
    /// (that park is its one of the block); large under ThreadSanitizer, which slows the caller.
    double spin_cap_s = kTsan ? 60.0 : 1.0;
  };

  explicit TestPool(const Options& o)
      : workers_(std::max(o.workers, 0)),
        probe_(o.probe),
        spin_cap_(std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(o.spin_cap_s))),
        parts_(new ParticipantState[static_cast<std::size_t>(workers_) + 1]),
        state_(new WorkerState[static_cast<std::size_t>(workers_) + 1]) {
    shared_.controls = o.controls;
    for (int p = 0; p <= workers_; ++p) {
      ParticipantState& s = parts_[static_cast<std::size_t>(p)];
      s.shared = &shared_;
      s.index = p;
      s.rng.state =
          o.controls.seed * 0x2545F4914F6CDD1DULL + static_cast<std::uint64_t>(p) * 0x9E3779B97F4A7C15ULL;
    }
    threads_.reserve(static_cast<std::size_t>(workers_));
    for (int w = 1; w <= workers_; ++w) threads_.emplace_back([this, w] { worker_main(w); });
    while (started_.load(std::memory_order_acquire) < workers_) std::this_thread::yield();
  }
  ~TestPool() {
    quiesce();
    shared_.stop.store(true, std::memory_order_release);
    block_word_.fetch_add(2, std::memory_order_release);  // a change every sleeper's wait sees
    std::atomic_thread_fence(std::memory_order_seq_cst);
    block_word_.notify_all();
    for (std::thread& t : threads_) t.join();
  }
  TestPool(const TestPool&) = delete;
  TestPool& operator=(const TestPool&) = delete;

  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return workers_ + 1; }

  [[nodiscard]] bdsm::Status begin_block(std::uint64_t block_id,
                                         int participants) noexcept BDSM_NONBLOCKING override {
    const bdsm::Status s = gate_.begin(participants, workers_ + 1);
    if (s != bdsm::Status::ok || participants == 1) return s;  // a block of one wakes nobody
    const std::uint32_t seq = seq_ + 1;
    BlockSlot& b = blocks_[seq & 1U];  // the slot of block seq - 1, which has ended
    std::atomic_thread_fence(std::memory_order_release);
    b.id.store(block_id, std::memory_order_relaxed);
    b.base.store(last_published_, std::memory_order_relaxed);
    b.participants.store(participants, std::memory_order_relaxed);
    seq_ = seq;
    block_word_.store(open_word(seq), std::memory_order_release);        // the block word advanced,
    std::atomic_thread_fence(std::memory_order_seq_cst);                 // a fence,
    if (sleepers_.load(std::memory_order_relaxed) != 0) wake(block_id);  // then the sleepers read
    return bdsm::Status::ok;
  }

  void end_block() noexcept BDSM_NONBLOCKING override {
    if (running_ || !gate_.open()) return;  // from inside a job, or outside a block: nothing
    const bool woke = gate_.participants() > 1;
    gate_.end();
    if (woke) block_word_.store(closed_word(seq_), std::memory_order_release);
  }

  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job,
                                 int participants) noexcept BDSM_NONBLOCKING override {
    const bdsm::Status s = gate_.admit(job, participants, workers_ + 1);
    if (s != bdsm::Status::ok) return s;
    if (running_) return bdsm::Status::not_ready;  // R12: fn called run
    const std::uint64_t g = slots_.publish(job, participants, parts_.get());
    if (g == 0) return bdsm::Status::not_ready;  // the generations are spent
    last_published_ = g;
    shared_.published.store(g, std::memory_order_relaxed);
    running_ = true;
    job.fn(bdsm::rt::JobCall{job.ctx, &parts_[0], g, job.fp_control, 0, participants, job.kind});
    running_ = false;
    shared_.caller_done.store(g, std::memory_order_relaxed);
    completed_.store(completed_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    return bdsm::Status::ok;
  }

  /// Off the audio thread, never during run(): retires every job published so far (raises the
  /// floor), then waits until no worker is inside fn. A worker announces the job it is about to
  /// enter (seq_cst) and then reads the floor (seq_cst), so either it sees the floor and passes over
  /// the job, or quiesce sees its announcement and waits for it; the release that clears it gives
  /// quiesce's caller every access the worker made inside fn.
  void quiesce() noexcept override {
    shared_.floor.store(slots_.generation(), std::memory_order_seq_cst);
    for (int w = 1; w <= workers_; ++w) {
      while (state_[static_cast<std::size_t>(w)].inside.load(std::memory_order_seq_cst) != 0) {
        std::this_thread::yield();
      }
    }
  }

  // ---- For the tests ----
  /// quiesce() has run since the last job: every job published so far is retired. A test's check that a call
  /// which rebuilds what the jobs read quiesced the pool. The floor alone says it: quiesce() alone raises it,
  /// and returns once no worker is inside. Whether one is inside now says less: a late worker may announce a
  /// retired job at any time, and then reads the floor and withdraws. Between jobs, on the caller's thread.
  [[nodiscard]] bool quiesced() const noexcept {
    return shared_.floor.load(std::memory_order_seq_cst) >= slots_.generation();
  }
  /// A worker has not come out of its last job yet, or is announcing one it is late for: what a call between
  /// two jobs may meet (a test counts how often one did). Any time, any thread.
  [[nodiscard]] bool worker_inside() const noexcept {
    for (int w = 1; w <= workers_; ++w)
      if (state_[static_cast<std::size_t>(w)].inside.load(std::memory_order_seq_cst) != 0) return true;
    return false;
  }
  [[nodiscard]] int workers() const noexcept { return workers_; }
  /// Participant p's counts and record (0: the caller).
  [[nodiscard]] const Counts& counts(int p) const noexcept {
    return parts_[static_cast<std::size_t>(p)].counts;
  }
  [[nodiscard]] const Record& record(int p) const noexcept {
    return parts_[static_cast<std::size_t>(p)].record;
  }
  /// The blocks worker w has taken part in (relaxed: any time).
  [[nodiscard]] std::uint64_t blocks_joined(int w) const noexcept {
    return state_[static_cast<std::size_t>(w)].joined.load(std::memory_order_relaxed);
  }
  /// Whether worker w attached to the probe.
  [[nodiscard]] bool attached(int w) const noexcept {
    return state_[static_cast<std::size_t>(w)].attached.load(std::memory_order_acquire);
  }
  /// Jobs run() has run.
  [[nodiscard]] std::uint64_t completed() const noexcept {
    return completed_.load(std::memory_order_relaxed);
  }
  /// The units every participant, the caller included, started in phases of kind `kind` (< kCountedKinds;
  /// hooked policies). Exact between jobs: a unit is counted before its completion count, which the caller
  /// has acquired when run() returns.
  [[nodiscard]] std::uint64_t phase_units(std::uint32_t kind) const noexcept {
    std::uint64_t n = 0;
    for (int p = 0; p <= workers_; ++p)
      n += parts_[static_cast<std::size_t>(p)].counts.phase_units[kind].load(std::memory_order_relaxed);
    return n;
  }
  /// A sum of a count over the workers (1 .. workers).
  [[nodiscard]] std::uint64_t workers_sum(std::atomic<std::uint64_t> Counts::* field) const noexcept {
    std::uint64_t n = 0;
    for (int w = 1; w <= workers_; ++w) n += (parts_[static_cast<std::size_t>(w)].counts.*field).load();
    return n;
  }

  /// Every participant's last switch point and the pool's state (the watchdog's report).
  void dump(std::FILE* f) const {
    static constexpr const char* kDoing[] = {"idle", "claim", "unit", "wait", "parked", "straggle"};
    static constexpr const char* kWhat[] = {"claim_unit", "claim_subblock", "unit_begin",    "unit_end",
                                            "wait_count", "wait_capture",   "wait_subblock", "wait_work"};
    static constexpr const char* kPhase[] = {"starting", "parked", "in a block", "in fn"};
    const std::uint32_t word = block_word_.load(std::memory_order_relaxed);
    std::fprintf(f,
                 "test pool: %d workers; block word %u (%s); published %llu; caller done %llu; floor %llu\n",
                 workers_, static_cast<unsigned>(word), is_open(word) ? "open" : "closed",
                 static_cast<unsigned long long>(shared_.published.load(std::memory_order_relaxed)),
                 static_cast<unsigned long long>(shared_.caller_done.load(std::memory_order_relaxed)),
                 static_cast<unsigned long long>(shared_.floor.load(std::memory_order_relaxed)));
    for (int p = 0; p <= workers_; ++p) {
      const auto i = static_cast<std::size_t>(p);
      const Record& r = parts_[i].record;
      const bdsm::rt::Ticket t = r.ticket.load(std::memory_order_relaxed);
      std::fprintf(f,
                   "  participant %d: %s at %s%s, cluster %d unit %d sample %d, ticket (%llu, %u, %u), job "
                   "%llu, %llu switch points",
                   p, kDoing[std::min<std::size_t>(r.doing.load(std::memory_order_relaxed), 5)],
                   kWhat[std::min<std::size_t>(r.what.load(std::memory_order_relaxed), 7)],
                   r.holding.load(std::memory_order_relaxed) != 0 ? " (holding)" : "",
                   static_cast<int>(r.cluster.load(std::memory_order_relaxed)),
                   static_cast<int>(r.unit.load(std::memory_order_relaxed)),
                   static_cast<int>(r.sample.load(std::memory_order_relaxed)),
                   static_cast<unsigned long long>(bdsm::rt::ticket_generation(t)),
                   bdsm::rt::ticket_instance(t), bdsm::rt::ticket_kind(t),
                   static_cast<unsigned long long>(r.generation.load(std::memory_order_relaxed)),
                   static_cast<unsigned long long>(r.beats.load(std::memory_order_relaxed)));
      if (p > 0) {
        const WorkerState& s = state_[i];
        std::fprintf(f, "; worker %s, block %llu, last job seen %llu, inside %llu",
                     kPhase[std::min<std::size_t>(s.phase.load(std::memory_order_relaxed), 3)],
                     static_cast<unsigned long long>(s.block.load(std::memory_order_relaxed)),
                     static_cast<unsigned long long>(s.job.load(std::memory_order_relaxed)),
                     static_cast<unsigned long long>(s.inside.load(std::memory_order_relaxed)));
      }
      std::fprintf(f, "\n");
    }
  }

 private:
  using Clock = std::chrono::steady_clock;  // no system call: the commpage (macOS), the vDSO (Linux)

  enum Phase : std::uint8_t { kStarting = 0, kParked = 1, kInBlock = 2, kInFn = 3 };
  struct alignas(bdsm::rt::kSharingGranule) WorkerState {
    std::atomic<std::uint64_t> inside{0};  // the job it is entering or in (0: none); quiesce's handshake
    std::atomic<std::uint8_t> phase{kStarting};
    std::atomic<bool> attached{false};
    std::atomic<std::uint64_t> block{0};   // its last block's id
    std::atomic<std::uint64_t> joined{0};  // the blocks it took part in
    std::atomic<std::uint64_t> job{0};     // the last job it saw
  };
  // A block's facts, in two slots by sequence number (as JobSlots' descriptor): begin_block writes
  // the slot of the block before last, then publishes the block word.
  struct alignas(bdsm::rt::kSharingGranule) BlockSlot {
    std::atomic<std::uint64_t> id{0};
    std::atomic<std::uint64_t> base{0};  // the generation published before it: its jobs are newer
    std::atomic<int> participants{0};
  };

  // The block word: (sequence << 1) | open.
  static constexpr std::uint32_t open_word(std::uint32_t seq) noexcept { return (seq << 1U) | 1U; }
  static constexpr std::uint32_t closed_word(std::uint32_t seq) noexcept { return seq << 1U; }
  static constexpr bool is_open(std::uint32_t word) noexcept { return (word & 1U) != 0; }
  static constexpr std::uint32_t seq_of(std::uint32_t word) noexcept { return word >> 1U; }

  BDSM_POOLS_ESCAPE_BEGIN
  // begin_block's wake: the pool's one escape (5.8; 5.2's protocol note): the probe's note_wake and
  // one notify_all on the block word, under RealtimeSanitizer's ScopedDisabler.
  void wake(std::uint64_t block_id) noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    if (probe_ != nullptr) bdsmtest::rt::Probe::note_wake(static_cast<long>(block_id));
    block_word_.notify_all();
  }
  BDSM_POOLS_ESCAPE_END

  void worker_main(int w) {
    WorkerState& me = state_[static_cast<std::size_t>(w)];
    if (probe_ != nullptr) me.attached.store(probe_->attach(w), std::memory_order_release);
    touch_realtime_state();
    std::uint64_t done = 0;     // the last job it entered or passed over
    std::uint32_t handled = 0;  // the block word of the last block it joined or declined
    started_.fetch_add(1, std::memory_order_release);
    for (;;) {
      // Park until a block it has not handled opens (the block's one park).
      sleepers_.fetch_add(1, std::memory_order_relaxed);                 // counts itself as a sleeper,
      std::atomic_thread_fence(std::memory_order_seq_cst);               // fences,
      std::uint32_t word = block_word_.load(std::memory_order_acquire);  // reloads the block word,
      if (!shared_.stop.load(std::memory_order_acquire) && (word == handled || !is_open(word))) {
        me.phase.store(kParked, std::memory_order_relaxed);
        block_word_.wait(word, std::memory_order_relaxed);  // and waits only on the value it loaded
      }
      sleepers_.fetch_sub(1, std::memory_order_relaxed);
      if (shared_.stop.load(std::memory_order_acquire)) break;
      word = block_word_.load(std::memory_order_acquire);
      if (!is_open(word) || word == handled) continue;  // nothing new: park again (no second note)
      // The block's facts, checked against its word (two slots, as JobSlots reads its descriptor).
      const BlockSlot& b = blocks_[seq_of(word) & 1U];
      const std::uint64_t id = b.id.load(std::memory_order_relaxed);
      const std::uint64_t base = b.base.load(std::memory_order_relaxed);
      const int participants = b.participants.load(std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_acquire);
      if (seq_of(block_word_.load(std::memory_order_relaxed)) != seq_of(word)) continue;  // it ended
      handled = word;
      me.block.store(id, std::memory_order_relaxed);
      done = std::max(done, base);  // never a job from before the block (quiesce may have retired it)
      if (w < participants) {
        me.joined.store(me.joined.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        done = in_block(w, word, id, done);
      }
      if (probe_ != nullptr) bdsmtest::rt::Probe::note_park(static_cast<long>(id));  // outside the region
    }
  }

  // Participant w's jobs in the block whose word is `word`, until the block ends, the spin cap passes
  // or the pool stops; one probe region around them. Returns the last job it entered or passed over.
  std::uint64_t in_block(int w, std::uint32_t word, std::uint64_t id, std::uint64_t done) {
    WorkerState& me = state_[static_cast<std::size_t>(w)];
    me.phase.store(kInBlock, std::memory_order_relaxed);
    std::optional<bdsmtest::rt::Probe::Region> region;
    if (probe_ != nullptr) region.emplace(static_cast<long>(id));
    bool sat_out = false;  // a stop: the rest of the block is sat out
    Clock::time_point last = Clock::now();
    std::uint32_t spins = 0;
    bdsm::rt::PublishedJob d;
    for (;;) {
      if (shared_.stop.load(std::memory_order_relaxed)) break;
      if (block_word_.load(std::memory_order_relaxed) != word) break;  // the block has ended
      if (slots_.generation() > done && slots_.read(d) && d.generation > done) {
        done = d.generation;
        me.job.store(done, std::memory_order_relaxed);
        if (!sat_out) sat_out = take(w, d);
        last = Clock::now();
        spins = 0;
        continue;
      }
      bdsm::rt::cpu_relax();
      if ((++spins & 1023U) == 0 && Clock::now() - last > spin_cap_) break;  // the spin cap: park early
    }
    return done;
  }

  // One published job: passed over, or fn run for it, under the pool's controls. True if the
  // participant stopped in it (it sits out the rest of the block).
  bool take(int w, const bdsm::rt::PublishedJob& d) {
    const auto i = static_cast<std::size_t>(w);
    WorkerState& me = state_[i];
    ParticipantState& part = parts_[i];
    const Controls& c = shared_.controls;
    const std::uint64_t g = d.generation;
    if (w >= d.participants || d.fn == nullptr) return false;  // outside the job's cap
    if (part.rng.chance(c.skip_job)) {
      bump(part.counts.skips);
      return false;
    }
    if (part.rng.chance(c.late)) {
      bump(part.counts.lates);
      spin(1 + part.rng.below(c.late_spins));
    }
    if (part.rng.chance(c.late_sample)) {  // once participant 0 has reached the sample, or the job is over
      bump(part.counts.lates);
      const Record& r0 = parts_[0].record;
      while (!(r0.generation.load(std::memory_order_relaxed) == g &&
               r0.sample.load(std::memory_order_relaxed) >= c.late_sample_k) &&
             !over(g)) {
        bdsm::rt::cpu_relax();
      }
    }
    if (c.serialize == Serialize::caller_first) {
      while (shared_.caller_done.load(std::memory_order_relaxed) < g && !retired(g)) bdsm::rt::cpu_relax();
    }
    const bool token = c.serialize == Serialize::workers;
    if (token) {  // relaxed: mutual exclusion without an edge between the workers it serializes
      while (token_.exchange(true, std::memory_order_relaxed)) bdsm::rt::cpu_relax();
    }
    me.inside.store(g, std::memory_order_seq_cst);  // announce the job, then read quiesce's floor
    if (shared_.floor.load(std::memory_order_seq_cst) >= g) {
      me.inside.store(0, std::memory_order_release);
      if (token) token_.store(false, std::memory_order_relaxed);
      bump(part.counts.retired);
      return false;
    }
    bdsm::rt::JobCall call = d.call(w);
    call.wait_ctx = &part;  // its own state: the hooks are per participant
    if (c.drop_fp_copy) call.fp_control = bdsm::rt::fp_control_copy();  // R9 defeated: its own control
    bump(part.counts.jobs);
    me.phase.store(kInFn, std::memory_order_relaxed);
    d.fn(call);
    me.phase.store(kInBlock, std::memory_order_relaxed);
    me.inside.store(0, std::memory_order_release);
    if (token) token_.store(false, std::memory_order_relaxed);
    if (part.stop_requested) {
      part.stop_requested = false;
      return true;
    }
    return false;
  }

  // The job is over for a waiting worker: run() returned, quiesce retired it, or the pool stops.
  [[nodiscard]] bool over(std::uint64_t g) const noexcept {
    return shared_.caller_done.load(std::memory_order_relaxed) >= g || retired(g);
  }
  [[nodiscard]] bool retired(std::uint64_t g) const noexcept {
    return shared_.floor.load(std::memory_order_relaxed) >= g || shared_.stop.load(std::memory_order_relaxed);
  }

  const int workers_;
  bdsmtest::rt::Probe* const probe_;
  const Clock::duration spin_cap_;
  std::unique_ptr<ParticipantState[]> parts_;
  std::unique_ptr<WorkerState[]> state_;
  Shared shared_;
  bdsm::rt::JobSlots slots_;
  // The caller's (R11): begin_block, run and end_block on one thread.
  bdsm::rt::BlockGate gate_;
  std::uint32_t seq_ = 0;
  std::uint64_t last_published_ = 0;
  bool running_ = false;
  // The blocks.
  alignas(bdsm::rt::kSharingGranule) std::atomic<std::uint32_t> block_word_{0};
  alignas(bdsm::rt::kSharingGranule) std::atomic<std::uint32_t> sleepers_{0};
  alignas(bdsm::rt::kSharingGranule) std::atomic<bool> token_{false};
  alignas(bdsm::rt::kSharingGranule) std::atomic<std::uint64_t> completed_{0};
  std::array<BlockSlot, 2> blocks_{};
  std::atomic<int> started_{0};
  std::vector<std::thread> threads_;
};

/// The watchdog (watchdog.hpp), under the name the pool's tests use.
using bdsmtest::Watchdog;

}  // namespace bdsmtest::pool
