#pragma once
// -- Tests / Test pool: worker threads for the job protocol's tests, with seeded disturbances ---------------
// OBJECT:    TestPool<Wait>, an executor whose workers are threads that sleep between blocks, as the engine's
//            pools have them, and that a test can disturb on purpose: they miss jobs, come late, run one at a
//            time, stop, try units in another order, or hold still (Controls, all drawn from one seed). With
//            it, the wait policies that carry the disturbances into a job (HookedSpinWait, HookedParkWait),
//            and what a test reads of it: counts per participant, and each one's last step for the
//            watchdog's report.
// INVARIANT: the disturbances change who runs what, and when, never a job's results (but for drop_fp_copy,
//            which breaks rule R9 on purpose). No wake is lost: no worker sleeps through a block opened for
//            more than one participant. Once quiesce() returns, no worker is inside a job, and none enters
//            one published before it. Nothing here gives a job's data an order that the protocol lacks, so
//            ThreadSanitizer still sees what the protocol leaves out. Per block the caller wakes the workers
//            at most once, and each worker parks once at most, both outside the probe's region (rt_probe.hpp:
//            the stretch of a block in which a thread computes samples).
// ENFORCED:  test: test_pool.cpp ("the elastic controls and the straggler under the hooked spin policy: ...",
//            every job's bits against its serial twin's; "no lost wake: ..."; both under the watchdog; and
//            "the real-time check: ...", which counts the wakes and parks); test_mutants.cpp, where the
//            disturbances make a protocol with a planted defect fail; static: the static_asserts on the
//            hooks and the policies; begin_block and run compile as nonblocking under
//            -Werror=function-effects wherever the compiler has it, with one named escape, wake().
// SEE:       ADR-0003 5.2 (the protocol, and its note of 2026-12-19), 5.4 (late and absent workers), 5.8 (one
//            wake and one park per block) and 7.4 (the elastic-participation tests); job_fixture.hpp (the
//            jobs, the protocol's terms, and SpinHarness, a smaller executor); rt_probe.hpp; watchdog.hpp;
//            pools/include/bdsm/pools/park_wait.hpp (ParkWait and its hooks) and block_pool.hpp (the engine's
//            own pools); timed_policies.hpp (TimedSpin with these hooks).
//
// What it is for. The job protocol promises the serial order's bits however many workers come, and whenever
// they come. Left alone on an idle machine, the workers come almost at once, and the promise is tried for
// that case only. So this pool can make them behave as threads do on a loaded machine, or in a host's own
// pool that runs its tasks one after another: at given points, by chance, all from one seed, so that a
// failure can be run again.
//
// A block, from both sides:
//   the caller                                         each worker w
//   begin_block(id, P): writes the block's facts,      asleep on the block word; wakes, reads the facts, and
//   stores the block word, wakes the sleepers          if w < P opens its probe region
//   run(job, cap), any number of times: publishes      spins on the job slots; for each new job whose cap
//   the job, then calls its function as participant 0  includes it, calls the job's function (take())
//   end_block(): stores the block word closed          leaves the block, closes its region, notes its park,
//                                                      sleeps on the word again
//   quiesce(), off the audio thread: waits until no    -
//   worker is inside a job
// A worker also leaves the block when no job has come for spin_cap_s: it parks early, and that park is the
// block's. run() never wakes anyone, so such a worker is absent from the block's later jobs. With a probe
// (rt_probe.hpp) each worker attaches as participant w; the pool is declared after its probe and joined
// before the probe ends.
//
// Why no wake is lost. begin_block may skip the wake, a system call, when nobody sleeps. The danger is a
// worker that has just found the block closed and is about to sleep: the caller must not miss it. Each side
// writes, makes a seq_cst fence, and then reads what the other writes:
//   the caller (begin_block)                           a worker (worker_main)
//   1  stores the block word, the new block open       1  counts itself among the sleepers
//   2  a seq_cst fence                                 2  a seq_cst fence
//   3  reads the sleeper count; not zero: wake         3  loads the block word; sleeps only while the word
//                                                         still holds the value it loaded
// All seq_cst fences have one total order. If the caller's comes first, the worker loads the new word and
// does not sleep. If the worker's comes first, the caller reads its count and wakes it. The wake is one
// notify_all, the pool's one named escape (a blocking call allowed in a nonblocking function: escape.hpp):
// begin_block itself is nonblocking, and the RealtimeSanitizer tests call it so, as the engine's process()
// does with the executor it was given.
//
// quiesce(). It retires every job published so far, by raising a floor to the latest generation, then waits
// until no worker is inside a job. A worker announces the job it is about to enter and then reads the floor;
// quiesce raises the floor and then reads the announcements. All four are seq_cst, so at least one side sees
// the other: the worker passes the job over, or quiesce waits for it.
//
// The seeded controls (Controls). Those in the first four rows are the pool's own: they act as a worker
// enters a job, under any wait policy. The others act inside a job, at the switch points where the job code
// calls its wait policy (sync.hpp), so they need a policy with TestHooks: HookedSpinWait, HookedParkWait or
// timed_policies.hpp's HookedTimedSpin.
//   skip_job           a worker sits the job out: it is absent
//   late, late_sample  it enters after a delay, or once participant 0 has reached a given sample
//   serialize          the workers enter one at a time, or only once the caller has finished the job
//   drop_fp_copy       it runs under its own floating-point control instead of the caller's, so that a test
//                      can show that the copy is needed (rule R9)
//   delay_between,     any participant spins for a while between units, inside a claimed unit, or before a
//   _inside, _wait     wait
//   shuffle            any participant passes over a unit it could claim, and is offered it again later
//   stop               a worker leaves the job and sits out the rest of the block
//   straggle           a worker that has read a job's descriptor holds before its first claim until the next
//                      job is out. By then its own job is over, and it must claim nothing (rule R4)
//   pass_over_         a worker never takes the sub-block units named, so a test can choose who runs them
//   subblocks
//
// What ThreadSanitizer sees. It reports a missing release or acquire only if nothing else happens to order
// the same accesses, so the pool adds as little order as it can. The hooks' state is per participant, their
// records are relaxed atomics, they read the pool's words relaxed, and they make no acquire or release
// operation on a protocol word. What is left are the protocol's own edges (JobSlots, claims, release words,
// counts) and a few of the pool's, none of which can hide a missing one. The count of started workers and the
// stop flag matter only as the pool starts and ends. The block word is read with acquire as a worker joins a
// block, and quiesce's floor (seq_cst) just before it enters a job: both order only what the caller did
// before begin_block or quiesce(). What run() writes after that (the job's length, for one) reaches a worker
// that claims a sub-block unit by JobSlots alone, so a missing edge there still shows. And the release that
// ends a worker's job is read by quiesce, off the job path. Inside a job only a straggler's hold reads the
// pool's words (the latest generation, the floor, the stop flag), and it reads them relaxed.
//
// Not here: the jobs (job_fixture.hpp) and the checks that run them (job_check.hpp, test_pool.cpp).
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

// BDSMTEST_POOL_TSAN is defined when this is built with ThreadSanitizer (clang's __has_feature, GCC's macro).
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define BDSMTEST_POOL_TSAN 1
#endif
#endif
#if defined(__SANITIZE_THREAD__) && !defined(BDSMTEST_POOL_TSAN)
#define BDSMTEST_POOL_TSAN 1
#endif

namespace bdsmtest::pool {

// ===========================================================================================================
// The run's settings, and small tools
// ===========================================================================================================

#if defined(BDSMTEST_POOL_TSAN)
inline constexpr bool kTsan = true;  ///< ThreadSanitizer is on: the tests run fewer jobs and participants
#else
inline constexpr bool kTsan = false;  ///< ThreadSanitizer is off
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
/// The participant count the threaded sweeps go up to: BDSM_P3_MAX_P if it is set (CI sets 8, and 4 for its
/// ThreadSanitizer job, whose runner has 4 vCPUs; scripts/ci_local.sh tsan sets 8: P = 1-8 on a Mac's 8
/// performance cores), else 4, as block_pool_fixture.hpp's; 1 to 16. A few cases have a count of their own:
/// "no lost wake" goes past the cores, and the claim order runs 4.
inline int max_p() { return std::clamp(env_int("BDSM_P3_MAX_P", 4), 1, 16); }
/// The count the spin policies' sweeps go up to: max_p(), but never above the cores, where a pure spin can
/// stall (ParkWait is for that). The claim order's sections run both spin policies at 4 on any machine.
inline int max_spin_p() { return std::min(max_p(), cores()); }

/// A delay with no clock and no system call: `n` spin hints (inside regions and job code).
inline void spin(std::uint32_t n) noexcept BDSM_NONBLOCKING {
  for (std::uint32_t i = 0; i < n; ++i) bdsm::rt::cpu_relax();
}

/// A small seeded generator (splitmix64): nonblocking, one per participant, used on its thread only. It
/// decides the disturbances, so all it needs to be is varied, and the same again for the same seed.
struct Rng {
  std::uint64_t state = 1;  ///< advanced by a constant at each draw
  /// The next 64 bits: the state advanced, then mixed.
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

// ===========================================================================================================
// The seeded controls
// ===========================================================================================================

/// How workers run beside the caller. The last two are what a host's own thread pool may do when it is asked
/// to run a job's participants: run them one after another (ADR-0003 5.6, "Hosts' own pools"). A protocol
/// that waited for a participant to arrive would hang there.
enum class Serialize : std::uint8_t {
  none,          ///< every worker runs as it comes
  workers,       ///< one worker inside fn at a time, beside the running caller
  caller_first,  ///< a worker enters fn only once the caller's run() has returned: it finds the job closed
};

/// The seeded controls (the file comment has them in a table; ADR-0003 7.4, "Elastic participation").
/// Probabilities per decision; each participant draws from its own generator, seeded from `seed` and its
/// index. The defaults disturb nothing. Fixed once a pool is made with them.
struct Controls {
  std::uint64_t seed = 1;  ///< what every draw follows from
  // The pool's, under any policy: per worker and job.
  double skip_job = 0.0;                  ///< sit the job out (an absent participant)
  double late = 0.0;                      ///< enter after a delay of 1 .. late_spins spin hints
  std::uint32_t late_spins = 20000;       ///< late's longest delay, in spin hints
  double late_sample = 0.0;               ///< enter once participant 0 has reached sample late_sample_k (its
                                          ///< records: hooked policies; otherwise once the job is over)
  int late_sample_k = 4;                  ///< late_sample's sample
  Serialize serialize = Serialize::none;  ///< how the workers run beside the caller
  bool drop_fp_copy = false;  ///< R9's positive control: workers get their own floating-point control
  // In a job, at the switch points (hooked policies):
  double delay_between = 0.0;        ///< after a unit and before a claim attempt: 1 .. delay_spins
  double delay_inside = 0.0;         ///< as a claimed unit starts, holding its claim (bounded)
  double delay_wait = 0.0;           ///< as a wait starts
  std::uint32_t delay_spins = 4000;  ///< these three delays' longest, in spin hints
  double stop = 0.0;      ///< per claim attempt holding nothing (workers): leave, and sit out the block
  double shuffle = 0.0;   ///< per claim attempt: pass over the unit for now (a perturbed claim order)
  double straggle = 0.0;  ///< per worker and job: held at its first claim attempt until the next publish
  /// Sub-block units (bit j: unit j in plan order) a worker holding nothing passes over, every time: a
  /// claim order steered (test_mutants.cpp's case for the mutant M22b puts the drivers on the workers so, and
  /// the trailing units on the caller).
  std::uint64_t pass_over_subblocks = 0;
};

/// Every control that is drawn by chance on (the elastic tests), with seed `seed`, and `serialize` as given;
/// drop_fp_copy and pass_over_subblocks stay off.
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

// ===========================================================================================================
// What the pool keeps about each participant
// ===========================================================================================================

/// What a participant was last doing (the watchdog's records). idle: a unit or a wait of its own is over (or
/// nothing yet). claim: it was about to try a claim. unit: it was running a unit. wait: it was waiting.
/// parked: asleep in a wait (HookedParkWait). straggle: held as a straggler.
enum class Doing : std::uint8_t { idle, claim, unit, wait, parked, straggle };

/// A participant's last switch point (rt::SwitchPoint), written by it alone (relaxed) and read by the
/// watchdog: a torn read only blurs a diagnostic. late_sample reads participant 0's too. Written by the
/// hooks, so it stays empty under a policy without them.
struct alignas(bdsm::rt::kSharingGranule) Record {
  std::atomic<std::uint8_t> doing{0};        ///< a Doing
  std::atomic<std::uint8_t> what{0};         ///< which switch point (rt::Switch)
  std::atomic<std::uint8_t> holding{0};      ///< 1 while it holds a unit that waits, or sample units
  std::atomic<std::int32_t> cluster{-1};     ///< the cluster, or -1
  std::atomic<std::int32_t> unit{-1};        ///< the unit, or -1
  std::atomic<std::int32_t> sample{-1};      ///< the sample, or -1 where it does not know it
  std::atomic<bdsm::rt::Ticket> ticket{0};   ///< the claim's ticket, or the one waited for
  std::atomic<std::uint64_t> generation{0};  ///< the job
  std::atomic<std::uint64_t> beats{0};       ///< switch points passed
};

/// The phase kinds whose units are counted apart (Counts::phase_units): a cluster's job has eleven
/// (bdsm::kJobPhases).
inline constexpr std::uint32_t kCountedKinds = 16;

/// Per-participant counts, each written by its participant alone (relaxed: the test reads them between jobs
/// or after quiesce). They tell a test that what it is about did happen: that workers ran units, that a
/// control fired.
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
/// One more in `n`: a load and a store, no read-modify-write.
inline void bump(std::atomic<std::uint64_t>& n) noexcept BDSM_NONBLOCKING {
  n.store(n.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);  // its owner alone writes it
}

/// What the pool's controls and the participants' hooks share: the controls (immutable once the threads run)
/// and words that the hooks read relaxed (none orders a job's data).
struct Shared {
  Controls controls;                          ///< Options::controls
  std::atomic<std::uint64_t> published{0};    ///< the latest generation published (the straggler's release)
  std::atomic<std::uint64_t> caller_done{0};  ///< the latest generation whose run() has returned
  std::atomic<std::uint64_t> floor{0};  ///< generations quiesce retired (seq_cst with each worker's inside)
  std::atomic<bool> stop{false};        ///< the destructor's: a straggler's hold and the waits for the caller
                                        ///< end on it
};

/// One participant's state: its own (the generator, the straggler's marks, the stop it asked for),
/// written only on its thread, and its record and counts, which others may read at any time (stored relaxed,
/// so a read orders nothing). JobCall::wait_ctx points here, per participant.
struct alignas(bdsm::rt::kSharingGranule) ParticipantState {
  Shared* shared = nullptr;                  ///< the pool's
  int index = 0;                             ///< the participant (0: the caller)
  Rng rng{};                                 ///< its draws
  std::uint64_t first_claim_generation = 0;  ///< the job of its last first claim attempt
  std::uint64_t straggled_generation = 0;    ///< the job it was last held in as a straggler
  bool stop_requested = false;               ///< a stop: the pool sits it out for the rest of the block
  Record record;                             ///< its last switch point
  Counts counts;                             ///< its counts
};

// ===========================================================================================================
// The controls inside a job: the hooks, and the policies that call them
// ===========================================================================================================

/// The test pool's switch-point hooks (bdsm::pools::WaitHooks), for the hooked spin policy and for
/// ParkWait: the records, the seeded controls inside a job and the straggler. A null wait_ctx (an
/// executor without per-participant state) makes every hook a no-op.
///
/// A policy builds one per participant and job, and calls it on that participant's thread from inside the
/// job, so every member is nonblocking. What must outlive the job is in the ParticipantState.
class TestHooks {
 public:
  /// The hooks of the participant whose ParticipantState `wait_ctx` is (null: none).
  explicit TestHooks(void* wait_ctx) noexcept : me_(static_cast<ParticipantState*>(wait_ctx)) {}

  /// Before each claim attempt: records it, then says whether to try the claim, pass over the unit for now,
  /// or leave the job. The controls are asked in a fixed order, and each draw is the participant's own, so
  /// its decisions depend only on the seed and on what it has been asked before.
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) noexcept
      BDSM_NONBLOCKING {
    if (me_ == nullptr) return bdsm::rt::ClaimAdvice::claim;
    note(Doing::claim, at);
    const Controls& c = me_->shared->controls;
    // 1. The straggler: held at its first attempt in a job, once, when it has read the job's descriptor and
    //    claimed nothing. The attempt then goes on, with the ticket of a job that is over.
    if (at.participant != 0 && at.generation != me_->first_claim_generation) {
      me_->first_claim_generation = at.generation;  // its first claim attempt in this job
      if (me_->rng.chance(c.straggle)) straggle(at);
    }
    // 2. A stop. Never while the participant holds a claim: nobody else could finish that unit, and the job
    //    would hang by its own design (ADR-0003 5.2, "what the protocol cannot absorb").
    if (at.participant != 0 && !at.holding && me_->rng.chance(c.stop)) {
      me_->stop_requested = true;  // the job code honours a leave only where it holds nothing
      bump(me_->counts.stops);
      return bdsm::rt::ClaimAdvice::leave;
    }
    // 3. The sub-block units a test keeps from the workers; 4. a unit passed over by chance; 5. a delay.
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

  /// As a claimed unit starts and once it is counted: records and counts it, and may delay. A unit that
  /// starts in a job its participant was held in as a straggler is counted as one that must never be.
  void unit_boundary(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    if (me_ == nullptr) return;
    const Controls& c = me_->shared->controls;
    if (at.what == bdsm::rt::Switch::unit_begin) {
      note(Doing::unit, at);
      bump(me_->counts.units);
      // A published phase's unit carries its ticket. One of a phase the driver runs alone carries 0, and a
      // sub-block unit's kind lies above every phase kind.
      const std::uint32_t kind = bdsm::rt::ticket_kind(at.ticket);
      if (at.ticket != 0 && kind < kCountedKinds) bump(me_->counts.phase_units[kind]);
      if (at.generation == me_->straggled_generation) bump(me_->counts.straggler_units);
      if (me_->rng.chance(c.delay_inside)) delay(c);  // holding the claim: the others wait, bounded
    } else {
      note(Doing::idle, at);
      if (me_->rng.chance(c.delay_between)) delay(c);
    }
  }

  /// As a wait starts: records it, and may delay before the first look at what is waited for.
  void wait_begin(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    if (me_ == nullptr) return;
    note(Doing::wait, at);
    if (me_->rng.chance(me_->shared->controls.delay_wait)) delay(me_->shared->controls);
  }
  /// Just before a wait parks the thread (ParkWait only): recorded and counted.
  void wait_park(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    if (me_ == nullptr) return;
    note(Doing::parked, at);
    bump(me_->counts.parks);
  }
  /// Once the wait is met: recorded.
  void wait_end(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    if (me_ != nullptr) note(Doing::idle, at);
  }

 private:
  /// The participant's record: what it is doing, at which switch point. Relaxed throughout, as the file
  /// comment says: a record must not order anything.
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
  /// Spins for 1 to delay_spins hints: no clock and no system call, since the thread is inside a region.
  void delay(const Controls& c) noexcept BDSM_NONBLOCKING {
    bump(me_->counts.delays);
    spin(1 + me_->rng.below(c.delay_spins));
  }
  /// Held between reading the descriptor and its first claim until the next job is published (or
  /// quiesce retires this one, or the pool stops): relaxed loads only, so the hold orders nothing. The next
  /// job is published only once this one is complete, so from here on the participant is late for a job that
  /// is over. quiesce raises the floor before it waits for the workers inside, so a held one lets it finish.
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

  ParticipantState* me_;  ///< the participant's state, or null (every hook does nothing)
};
static_assert(bdsm::pools::WaitHooks<TestHooks>);

/// The hooked spin policy (with the test pool's hooks: HookedSpinWait, below): SpinWait's spin, plus Hooks at
/// the switch points. It never parks and makes no system call; it adds no synchronization (the
/// hooks' state is per participant, their records relaxed), so its ThreadSanitizer runs count as
/// SpinWait's. kRealtime is false: it is a test policy.
template <bdsm::pools::WaitHooks Hooks>
class HookedSpin {
 public:
  static constexpr bool kSerial = false;    ///< any number of participants
  static constexpr bool kRealtime = false;  ///< a test's: never a real-time pool's
  /// One participant's policy in one job; the hooks take wait_ctx.
  explicit HookedSpin(void* wait_ctx) noexcept : hooks_(wait_ctx) {}
  /// The hooks' advice.
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) noexcept {
    return hooks_.before_claim(at);
  }
  /// The hooks' call at a unit's start or end.
  void unit_boundary(const bdsm::rt::SwitchPoint& at) noexcept { hooks_.unit_boundary(at); }
  /// Spins until done() holds, between the hooks' marks. done() makes the acquire loads (rule R7).
  template <class Done>
  void wait_for(const bdsm::rt::SwitchPoint& at, Done&& done, bdsm::rt::Progress& /*progress*/) noexcept {
    hooks_.wait_begin(at);
    while (!done()) bdsm::rt::cpu_relax();
    hooks_.wait_end(at);
  }
  /// Nothing: a spinning waiter sees the store itself.
  void signal(bdsm::rt::Progress& /*progress*/) noexcept {}
  /// The spin hint.
  void relax() noexcept { bdsm::rt::cpu_relax(); }

 private:
  Hooks hooks_;  ///< the participant's hooks for this job
};

/// The hooked spin policy with the test pool's hooks: the one the elastic tests run, and the mutants' cases
/// that need a straggler or a steered claim order.
using HookedSpinWait = HookedSpin<TestHooks>;
/// ParkWait with the test hooks, parking after 16 checks: the lost-wake tests park often.
using HookedParkWait = bdsm::pools::ParkWait<TestHooks, 16>;
static_assert(bdsm::rt::WaitPolicy<HookedSpinWait> && bdsm::rt::WaitPolicy<HookedParkWait>);

/// A nonblocking call with nothing in it. RealtimeSanitizer makes a thread's state at its first
/// nonblocking call: each worker makes one as it starts, as attach() touches its stack (5.8's prepare()),
/// so that the sanitizer's own allocation does not fall in the worker's first region.
[[gnu::noinline]] inline void touch_realtime_state() noexcept BDSM_NONBLOCKING {}

// ===========================================================================================================
// The pool
// ===========================================================================================================

/// The test pool (the file comment). Wait is the policy its jobs run (`using Wait`): a test binds
/// its job plan with it.
///
/// It owns its threads from its constructor to its destructor. One thread, the caller, opens blocks and runs
/// jobs (rule R11), and quiesces between them. Declare it after its probe, if it has one, and before the jobs
/// bound to it. The functions for the tests may be called from any thread where they say so.
template <bdsm::rt::WaitPolicy W>
class TestPool final : public bdsm::rt::Executor {
 public:
  using Wait = W;  ///< the wait policy of its jobs
  /// What a pool is made with.
  struct Options {
    int workers = 0;                       ///< participants 1 .. workers
    Controls controls{};                   ///< the disturbances (none by default)
    bdsmtest::rt::Probe* probe = nullptr;  ///< workers attach as participants 1 .. workers
    /// Spinning for jobs inside a block stops after this long without one, and the worker parks
    /// (that park is its one of the block); large under ThreadSanitizer, which slows the caller.
    double spin_cap_s = kTsan ? 60.0 : 1.0;
  };

  // -- Construction and teardown ----------------------------------------------------------------------------

  /// Makes the participants' states, then the workers, and returns once every worker runs.
  explicit TestPool(const Options& o)
      : workers_(std::max(o.workers, 0)),
        probe_(o.probe),
        spin_cap_(std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(o.spin_cap_s))),
        parts_(new ParticipantState[static_cast<std::size_t>(workers_) + 1]),
        state_(new WorkerState[static_cast<std::size_t>(workers_) + 1]) {
    // 1. The states, plain: no thread runs yet, and starting one orders all this before it. (Participant p's
    //    generator starts p draws ahead of participant 0's in one sequence: the offset between two of them is
    //    splitmix64's own step.)
    shared_.controls = o.controls;
    for (int p = 0; p <= workers_; ++p) {
      ParticipantState& s = parts_[static_cast<std::size_t>(p)];
      s.shared = &shared_;
      s.index = p;
      s.rng.state =
          o.controls.seed * 0x2545F4914F6CDD1DULL + static_cast<std::uint64_t>(p) * 0x9E3779B97F4A7C15ULL;
    }
    // 2. The workers. The wait for all of them makes attached() final from here on, and puts each one's first
    //    steps (its attach, a sanitizer's own allocations) before the first block.
    threads_.reserve(static_cast<std::size_t>(workers_));
    for (int w = 1; w <= workers_; ++w) threads_.emplace_back([this, w] { worker_main(w); });
    while (started_.load(std::memory_order_acquire) < workers_) std::this_thread::yield();
  }
  /// Quiesces, then stops, wakes and joins the workers, whether or not a block is open.
  ~TestPool() {
    quiesce();
    // The stop flag, then a new block word (the next sequence number). A sleeper's wait ends on the change,
    // and a worker that acquires the new word sees the flag. The fence stands as in begin_block; the notify
    // does not look at the sleeper count.
    shared_.stop.store(true, std::memory_order_release);
    block_word_.fetch_add(2, std::memory_order_release);  // a change every sleeper's wait sees
    std::atomic_thread_fence(std::memory_order_seq_cst);
    block_word_.notify_all();
    for (std::thread& t : threads_) t.join();
  }
  TestPool(const TestPool&) = delete;
  TestPool& operator=(const TestPool&) = delete;

  // -- The executor's interface (executor.hpp's Executor): the caller's calls -------------------------------

  /// The caller and every worker.
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return workers_ + 1; }

  /// Opens a block for participants 0 to participants - 1 and wakes the workers if any of them sleeps, those
  /// beyond the cap too (they find that the block is not for them). A block of one participant leaves the
  /// workers asleep and the block word alone.
  [[nodiscard]] bdsm::Status begin_block(std::uint64_t block_id,
                                         int participants) noexcept BDSM_NONBLOCKING override {
    const bdsm::Status s = gate_.begin(participants, workers_ + 1);
    if (s != bdsm::Status::ok || participants == 1) return s;  // a block of one wakes nobody
    // 1. The block's facts, in the slot that block seq - 2 used. Block seq - 1 used the other one, so a
    //    worker still reading its facts finds them whole. The release fence before the stores is for a
    //    worker still reading block seq - 2's: if it reads one of these new values, its own fence makes it
    //    see that the word has moved on, and it discards what it read (worker_main, step 4). JobSlots does
    //    the same for a job's descriptor.
    const std::uint32_t seq = seq_ + 1;
    BlockSlot& b = blocks_[seq & 1U];
    std::atomic_thread_fence(std::memory_order_release);
    b.id.store(block_id, std::memory_order_relaxed);
    b.base.store(last_published_, std::memory_order_relaxed);
    b.participants.store(participants, std::memory_order_relaxed);
    seq_ = seq;
    // 2. Opened, and the sleepers woken (the file comment: why no wake is lost). The word's release store
    //    hands the facts to a worker that acquires it.
    block_word_.store(open_word(seq), std::memory_order_release);        // the block word advanced,
    std::atomic_thread_fence(std::memory_order_seq_cst);                 // a fence,
    if (sleepers_.load(std::memory_order_relaxed) != 0) wake(block_id);  // then the sleepers read
    return bdsm::Status::ok;
  }

  /// Closes the block: its workers leave it at their next look at the word, and go back to sleep.
  void end_block() noexcept BDSM_NONBLOCKING override {
    if (running_ || !gate_.open()) return;  // from inside a job, or outside a block: nothing
    const bool woke = gate_.participants() > 1;
    gate_.end();
    if (woke) block_word_.store(closed_word(seq_), std::memory_order_release);
  }

  /// Refuses as Executor::run documents; else publishes the job for the workers of the open block and runs it
  /// here as participant 0. It wakes nobody. A worker may still be inside the job when it returns.
  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job,
                                 int participants) noexcept BDSM_NONBLOCKING override {
    const bdsm::Status s = gate_.admit(job, participants, workers_ + 1);
    if (s != bdsm::Status::ok) return s;
    if (running_) return bdsm::Status::not_ready;  // R12: fn called run
    // Published with the whole array of states: each worker puts its own in its call (take()).
    const std::uint64_t g = slots_.publish(job, participants, parts_.get());
    if (g == 0) return bdsm::Status::not_ready;  // the generations are spent
    last_published_ = g;
    // Relaxed: this lets a straggler of an older job go on, and the store after fn the workers that wait for
    // the caller to finish. Neither may order any data.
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
    // The floor, then the announcements; a worker writes its announcement, then reads the floor (take()).
    // All seq_cst: with anything weaker both could miss each other.
    shared_.floor.store(slots_.generation(), std::memory_order_seq_cst);
    for (int w = 1; w <= workers_; ++w) {
      while (state_[static_cast<std::size_t>(w)].inside.load(std::memory_order_seq_cst) != 0) {
        std::this_thread::yield();
      }
    }
  }

  // -- For the tests ----------------------------------------------------------------------------------------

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
  /// The workers: participants 1 to workers().
  [[nodiscard]] int workers() const noexcept { return workers_; }
  /// Participant p's counts (0: the caller).
  [[nodiscard]] const Counts& counts(int p) const noexcept {
    return parts_[static_cast<std::size_t>(p)].counts;
  }
  /// Participant p's last switch point (0: the caller).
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

  /// Every participant's last switch point and the pool's state (the watchdog's report). Any time, any
  /// thread: atomics, read relaxed.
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

  /// Where a worker is, for the report. kStarting: not in its loop yet. kParked: asleep between blocks, or
  /// about to be. kInBlock: in a block, looking for jobs. kInFn: inside a job's function.
  enum Phase : std::uint8_t { kStarting = 0, kParked = 1, kInBlock = 2, kInFn = 3 };
  /// One worker's words, which it alone writes and others read: quiesce its announcement, the tests and the
  /// report the rest (relaxed, but for `attached`).
  struct alignas(bdsm::rt::kSharingGranule) WorkerState {
    std::atomic<std::uint64_t> inside{0};  ///< the job it is entering or in (0: none); quiesce's handshake
    std::atomic<std::uint8_t> phase{kStarting};  ///< a Phase
    std::atomic<bool> attached{false};           ///< attached()
    std::atomic<std::uint64_t> block{0};         ///< its last block's id
    std::atomic<std::uint64_t> joined{0};        ///< the blocks it took part in
    std::atomic<std::uint64_t> job{0};           ///< the last job it saw
  };
  /// A block's facts, in two slots by sequence number (as JobSlots' descriptor): begin_block writes
  /// the slot of the block before last, then publishes the block word.
  struct alignas(bdsm::rt::kSharingGranule) BlockSlot {
    std::atomic<std::uint64_t> id{0};    ///< begin_block's block_id, for the probe and the report
    std::atomic<std::uint64_t> base{0};  ///< the generation published before it: its jobs are newer
    std::atomic<int> participants{0};    ///< its cap: workers 1 .. participants - 1 take part
  };

  // The block word: (sequence << 1) | open. The sequence counts the blocks of more than one participant from
  // 1, so the word changes as one opens and as it closes. It is only ever compared for equality, so its wrap
  // does no harm.

  /// The word while block `seq` is open.
  static constexpr std::uint32_t open_word(std::uint32_t seq) noexcept { return (seq << 1U) | 1U; }
  /// The word once block `seq` has closed.
  static constexpr std::uint32_t closed_word(std::uint32_t seq) noexcept { return seq << 1U; }
  /// Whether a block is open.
  static constexpr bool is_open(std::uint32_t word) noexcept { return (word & 1U) != 0; }
  /// The block the word is about: the open one, or the last that closed.
  static constexpr std::uint32_t seq_of(std::uint32_t word) noexcept { return word >> 1U; }

  BDSM_POOLS_ESCAPE_BEGIN
  /// begin_block's wake: the pool's one escape (5.8; 5.2's protocol note): the probe's note_wake and
  /// one notify_all on the block word, under RealtimeSanitizer's ScopedDisabler.
  void wake(std::uint64_t block_id) noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    if (probe_ != nullptr) bdsmtest::rt::Probe::note_wake(static_cast<long>(block_id));
    block_word_.notify_all();
  }
  BDSM_POOLS_ESCAPE_END

  /// Worker w's thread, until the destructor: sleeps between blocks, takes part in those whose cap includes
  /// it, and goes back to sleep.
  void worker_main(int w) {
    WorkerState& me = state_[static_cast<std::size_t>(w)];
    // 1. What must come before its first region: the probe's attach, which touches the stack, and one empty
    //    nonblocking call.
    if (probe_ != nullptr) me.attached.store(probe_->attach(w), std::memory_order_release);
    touch_realtime_state();
    std::uint64_t done = 0;     // the last job it entered or passed over
    std::uint32_t handled = 0;  // the block word of the last block it joined or declined
    // Release: the constructor's acquire then sees `attached`.
    started_.fetch_add(1, std::memory_order_release);
    for (;;) {
      // 2. Park until a block it has not handled opens (the block's one park). This is the other half of
      //    begin_block's fence pairing. After an early park the block it handled is still open, and it
      //    sleeps on that open word.
      sleepers_.fetch_add(1, std::memory_order_relaxed);                 // counts itself as a sleeper,
      std::atomic_thread_fence(std::memory_order_seq_cst);               // fences,
      std::uint32_t word = block_word_.load(std::memory_order_acquire);  // reloads the block word,
      if (!shared_.stop.load(std::memory_order_acquire) && (word == handled || !is_open(word))) {
        me.phase.store(kParked, std::memory_order_relaxed);
        block_word_.wait(word, std::memory_order_relaxed);  // and waits only on the value it loaded
      }
      sleepers_.fetch_sub(1, std::memory_order_relaxed);
      // 3. Awake: leave if the pool stops, sleep again if there is nothing new (its own block has closed, or
      //    a new one opened and closed before it came).
      if (shared_.stop.load(std::memory_order_acquire)) break;
      word = block_word_.load(std::memory_order_acquire);
      if (!is_open(word) || word == handled) continue;  // nothing new: park again (no second note)
      // 4. The block's facts, checked against its word (two slots, as JobSlots reads its descriptor). The
      //    acquire fence pairs with begin_block's release fence: if any value read came from a later block,
      //    the word read again has moved, and the values are thrown away.
      const BlockSlot& b = blocks_[seq_of(word) & 1U];
      const std::uint64_t id = b.id.load(std::memory_order_relaxed);
      const std::uint64_t base = b.base.load(std::memory_order_relaxed);
      const int participants = b.participants.load(std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_acquire);
      if (seq_of(block_word_.load(std::memory_order_relaxed)) != seq_of(word)) continue;  // a later block
      // 5. The block, if it is for this worker; its park noted once, whether it took part or not.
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

  /// Participant w's jobs in the block whose word is `word`, until the block ends, the spin cap passes
  /// or the pool stops; one probe region around them. Returns the last job it entered or passed over.
  ///
  /// The whole loop is inside the region, the time between jobs included, so nothing in it may allocate or
  /// call the system. The clock does neither (Clock). It is read as a job ends and once in 1,024 spins.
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
      // Relaxed, both: they only end the loop, and an acquire here, between jobs, would add an order of the
      // pool's own.
      if (shared_.stop.load(std::memory_order_relaxed)) break;
      if (block_word_.load(std::memory_order_relaxed) != word) break;  // the block has ended
      // A new job: a look at the generation first, then the descriptor under the slots' sequence lock, whose
      // read gives this worker everything the caller did before run() (JobSlots).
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

  /// One published job: passed over, or fn run for it, under the pool's controls. True if the
  /// participant stopped in it (it sits out the rest of the block).
  bool take(int w, const bdsm::rt::PublishedJob& d) {
    const auto i = static_cast<std::size_t>(w);
    WorkerState& me = state_[i];
    ParticipantState& part = parts_[i];
    const Controls& c = shared_.controls;
    const std::uint64_t g = d.generation;
    if (w >= d.participants || d.fn == nullptr) return false;  // outside the job's cap
    // 1. The controls at the job's entry, in a fixed order: sit it out, come late, wait for the caller.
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
    // 2. One worker at a time, if asked: a lock.
    const bool token = c.serialize == Serialize::workers;
    if (token) {  // relaxed: mutual exclusion without an edge between the workers it serializes
      while (token_.exchange(true, std::memory_order_relaxed)) bdsm::rt::cpu_relax();
    }
    // 3. quiesce's handshake: either quiesce sees the announcement and waits for this worker, or the worker
    //    sees the floor and must not enter, since what the job reads may be going away.
    me.inside.store(g, std::memory_order_seq_cst);  // announce the job, then read quiesce's floor
    if (shared_.floor.load(std::memory_order_seq_cst) >= g) {
      me.inside.store(0, std::memory_order_release);
      if (token) token_.store(false, std::memory_order_relaxed);
      bump(part.counts.retired);
      return false;
    }
    // 4. The job.
    bdsm::rt::JobCall call = d.call(w);
    call.wait_ctx = &part;    // its own state: the hooks are per participant
    call.core_group = w % 2;  // as if every other worker were on a second group of cores
    if (c.drop_fp_copy) call.fp_control = bdsm::rt::fp_control_copy();  // R9 defeated: its own control
    bump(part.counts.jobs);
    me.phase.store(kInFn, std::memory_order_relaxed);
    d.fn(call);
    me.phase.store(kInBlock, std::memory_order_relaxed);
    // 5. Out of it. Release: quiesce's load then sees every access this worker made inside fn.
    me.inside.store(0, std::memory_order_release);
    if (token) token_.store(false, std::memory_order_relaxed);
    if (part.stop_requested) {
      part.stop_requested = false;
      return true;
    }
    return false;
  }

  /// The job is over for a waiting worker: run() returned, quiesce retired it, or the pool stops.
  [[nodiscard]] bool over(std::uint64_t g) const noexcept {
    return shared_.caller_done.load(std::memory_order_relaxed) >= g || retired(g);
  }
  /// quiesce has retired the job, or the pool stops: a worker that waits outside it must not wait on.
  [[nodiscard]] bool retired(std::uint64_t g) const noexcept {
    return shared_.floor.load(std::memory_order_relaxed) >= g || shared_.stop.load(std::memory_order_relaxed);
  }

  const int workers_;                          ///< Options::workers, at least 0
  bdsmtest::rt::Probe* const probe_;           ///< Options::probe
  const Clock::duration spin_cap_;             ///< Options::spin_cap_s
  std::unique_ptr<ParticipantState[]> parts_;  ///< participant p's state at [p]; the jobs' wait_ctx
  std::unique_ptr<WorkerState[]> state_;       ///< worker w's at [w] ([0] is unused)
  Shared shared_;                              ///< what the hooks read
  bdsm::rt::JobSlots slots_;                   ///< the latest job's descriptor: run() publishes, workers read
  // -- The caller's (R11): begin_block, run and end_block on one thread -------------------------------------
  bdsm::rt::BlockGate gate_;          ///< the refusals every executor makes
  std::uint32_t seq_ = 0;             ///< the last block of more than one participant
  std::uint64_t last_published_ = 0;  ///< the last generation run() published
  bool running_ = false;              ///< inside run()'s call of fn (rule R12)
  // -- Shared words, each in a cache granule of its own but started_, used only as the pool starts ----------
  /// The block word, which the workers sleep on: written by the caller (and the destructor) only.
  alignas(bdsm::rt::kSharingGranule) std::atomic<std::uint32_t> block_word_{0};
  /// The workers asleep, or about to be: each counts itself in before it looks at the word, and out after.
  alignas(bdsm::rt::kSharingGranule) std::atomic<std::uint32_t> sleepers_{0};
  alignas(bdsm::rt::kSharingGranule) std::atomic<bool> token_{false};           ///< Serialize::workers' lock
  alignas(bdsm::rt::kSharingGranule) std::atomic<std::uint64_t> completed_{0};  ///< completed(); the caller's
  std::array<BlockSlot, 2> blocks_{};  ///< block seq's facts at [seq & 1]
  std::atomic<int> started_{0};        ///< workers that have started
  std::vector<std::thread> threads_;   ///< the workers
};

/// The watchdog (watchdog.hpp), under the name the pool's tests use.
using bdsmtest::Watchdog;

}  // namespace bdsmtest::pool
