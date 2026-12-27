#pragma once
// -- Tests / Block pool fixture: the seams and shared checks of test_block_pool.cpp -------------------------
// OBJECT:    what test_block_pool.cpp needs beyond the job fixture (job_fixture.hpp, job_check.hpp): hold
//            points for the pool's Holds parameter (TestHolds) and for a worker's region (HoldPoint), and
//            what releases them where a check fails first (OnExit); an observer (Recorder) that counts each
//            worker's parks and regions and the caller's wakes per block id, checks the block's facts every
//            worker read, can hold a worker as its region opens, sets T5's allocation watch on each worker,
//            and measures, per worker, the processor time run between parks that blocked (the rest rule);
//            ParkWait's hooks with a straggler (StragglerHooks); raw job functions (arrivals with a
//            deadline, a hold inside fn, misuse from inside a job); a child process with a bound (in_child);
//            the process's context switches (process_switches); the pools' state for the watchdog; the
//            lifecycle fuzz and the start-stop cycles.
// INVARIANT: the seams add no ordering the pool relies on: every hold, count and record is a relaxed
//            atomic, written by one thread (a worker for its own row, the caller for the wakes) or by the
//            test, so ThreadSanitizer sees only the pool's own edges; every wait the tests make is bounded
//            (wait_until, the watchdog, a child's limit); a hold releases only when the test releases it,
//            at the latest as it leaves the pool's scope (OnExit); between fork and _exit a child runs no
//            Catch2 assertion.
// ENFORCED:  test: test_block_pool.cpp, whose cases fail when a seam misreports (each count is compared
//            with the pool's own: last_block()'s wakes, worker_counts()); static: the hooks a pool calls
//            from its nonblocking paths are BDSM_NONBLOCKING and compile under -Werror=function-effects, and
//            the two that read clocks are named escapes (BDSM_POOLS_ESCAPE_BEGIN/END, RealtimeOff), as
//            block_pool.hpp's PoolObserver asks of an adapter; convention: Recorder's per-block counts
//            hold block ids below kBlocks (the tests stay below it).
// SEE:       pools/include/bdsm/pools/block_pool.hpp (PoolObserver, PoolHolds, the pool under test);
//            tests/cpp/test_block_pool.cpp (the cases); tests/cpp/job_fixture.hpp, job_check.hpp (the
//            synthetic job and its twin); tests/cpp/rt_probe.hpp (T5's hook: g_watch, g_allocs);
//            tests/cpp/watchdog.hpp; the P6 plan's P6.1 "Tests" (artifacts/m3/p6/P6-plan.md, gitignored).
//
// What the block pool's tests need to see. The pool's guarantees are about when its threads block and
// wake, which no result shows: a worker that sleeps through a block, a wake made when nobody sleeps, a
// worker that never blocks in back-to-back blocks, a straggler that enters a job quiesce() retired. The
// pool gives tests two seams (block_pool.hpp): the observer, a runtime pointer each thread calls at its
// start, its regions, its parks and the caller's wakes; and the hold points, a template parameter whose
// calls inline to nothing in production. This file builds the tests' side of both.
//
// The hold points. A HoldPoint holds the thread that reaches it while the test has it armed, spinning on
// its own flag; the test sees `holding`, then releases it. TestHolds puts one at each of the pool's three
// points (a worker before and after it counts itself as a sleeper; the caller in begin_block between the
// word's store and the sleeper read), so a test can stop each side of the fence pairing between its
// steps and replay the orders that the review's planted defects D6a and D6b needed. Every flag is
// relaxed: a hold delays a thread and orders nothing.
//
// Why every test that holds a worker needs an OnExit. A REQUIRE that fails leaves the test by an exception,
// and the pool's destructor then stops the pool and joins its workers. A worker still held then never
// returns, and the join hangs until ctest's TIMEOUT (the watchdog, declared after the pool, is gone by
// then). An OnExit declared after the pool is destroyed before it and releases the hold. For a hold inside a
// job function, declare it after the job plans too: a plan's destructor quiesces the pool and waits for that
// worker.
//
// The observer (Recorder). Per worker, written by that worker only:
// - per block id, the regions it opened and the parks it noted (a park is noted once per block it
//   handled: block_pool.hpp's note_park), so a test can assert at most one park per block per worker on
//   a spin pool and two on a parking pool, and that no park is noted inside a region;
// - the block's facts as it read them, compared with what the test expected for that block (id,
//   participants, workers admitted, the last generation before the block, the block's seq, its kind,
//   the front end's stamps);
// - a hold as its region opens (after it has written its record for the block): a worker held past its
//   block's end, for the statistics' sequence;
// - the rest rule's measurement, below.
// And per block id, written by the caller, the wakes (note_wake, inside the pool's escape).
//
// The rest rule's measurement. A worker must not run for rest_after (100 ms) without blocking (ADR-0003
// 5.2's P6 note, item (i)). Between its events (a region opening, a park noted) each worker reads its own
// processor time (clock_gettime, CLOCK_THREAD_CPUTIME_ID) and the wall clock: a noted park that lasted
// rest_min (10 us) until the worker's next event blocked, by the pool's own definition. The longest
// stretch of processor time between two parks that blocked is the measure; processor time, not wall
// time, so that a worker the system preempted (on a loaded machine, or a CI virtual machine whose vCPU is
// descheduled) is not taken for one that ran. On Linux the worker also reads its voluntary context
// switches (getrusage, RUSAGE_THREAD), which count real sleeps only, and the longest stretch of
// processor time without one. Both are read inside the observer's calls, outside the in-block loop
// (before a region opens, and before a park), in two named escapes.
//
// The straggler (StragglerHooks). ParkWait's hooks that hold one worker at its first claim attempt in a
// job at or after a generation the test names, until the test releases it: between reading the job's
// descriptor and its first claim, as P3's straggler control does. The hooks are built from JobCall's
// wait_ctx, which a block pool points at the participant's own record (UnitCount still counts there),
// so the straggler's control is one object in the process (g_straggler).
//
// Not here: the synthetic job, its twin and the shared misuse, nesting and wrap checks (job_fixture.hpp,
// job_check.hpp); the cases themselves (test_block_pool.cpp).

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <memory>
#include <random>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

#if defined(__linux__)
#include <sys/resource.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#endif

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/park_wait.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "job_check.hpp"
#include "job_fixture.hpp"
#include "rt_probe.hpp"
#include "watchdog.hpp"

#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define BDSMTEST_BLOCK_POOL_TSAN 1
#endif
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(realtime_sanitizer)
#define BDSMTEST_BLOCK_POOL_SANITIZED 1
#endif
#endif
#if defined(__SANITIZE_THREAD__) && !defined(BDSMTEST_BLOCK_POOL_TSAN)
#define BDSMTEST_BLOCK_POOL_TSAN 1
#endif
#if (defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)) && !defined(BDSMTEST_BLOCK_POOL_SANITIZED)
#define BDSMTEST_BLOCK_POOL_SANITIZED 1
#endif

namespace bdsmtest::block_pool {

// ===========================================================================================================
// The run's settings
// ===========================================================================================================

#if defined(BDSMTEST_BLOCK_POOL_TSAN)
inline constexpr bool kTsan = true;  ///< ThreadSanitizer is on: fewer jobs, the plan's TSan cuts
#else
inline constexpr bool kTsan = false;  ///< ThreadSanitizer is off
#endif
#if defined(BDSMTEST_BLOCK_POOL_SANITIZED) || !defined(NDEBUG)
/// A sanitizer or a debug build: everything runs several times slower, so bounds and settles stretch by
/// kSlow (margins only: no result depends on them).
inline constexpr double kSlow = 5.0;
#else
inline constexpr double kSlow = 1.0;  ///< an optimized build without a sanitizer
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
/// The largest P the threaded checks run: BDSM_P3_MAX_P if it is set, else 4; 1 to 16 (the participants
/// Recorder keeps, as the test pool's probe does). Four, so that a suite which nobody told anything leaves a
/// Mac most of its cores: its threads spin, and some of them in real time (thread_class.hpp tells what too
/// many of those have done). CI sets 8, which adds counts above its runners' cores for the pools that park.
inline int max_p() { return std::clamp(env_int("BDSM_P3_MAX_P", 4), 1, 16); }
/// The largest P a spin pool runs: never above the cores, where a pure spin can stall.
inline int max_spin_p() { return std::min(max_p(), cores()); }

/// Nanoseconds on the steady clock (the wall clock tests time with).
inline std::int64_t steady_ns() noexcept {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
/// The calling thread's processor time in nanoseconds (CLOCK_THREAD_CPUTIME_ID: user and system time on
/// both systems); -1 if the system refuses. A system call on macOS: called only inside escapes.
inline std::int64_t thread_cpu_ns() noexcept {
  timespec ts{};
  if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) != 0) return -1;
  return static_cast<std::int64_t>(ts.tv_sec) * 1'000'000'000 + static_cast<std::int64_t>(ts.tv_nsec);
}
#if defined(__linux__)
/// The calling thread's voluntary context switches (its sleeps: a futex wait that slept counts, a yield
/// does not); -1 if the system refuses.
inline long thread_voluntary_switches() noexcept {
  rusage u{};
  if (getrusage(RUSAGE_THREAD, &u) != 0) return -1;
  return u.ru_nvcsw;
}
#endif

/// The process's context switches so far, every thread's: on Linux its voluntary ones (getrusage,
/// RUSAGE_SELF: each sleep, a wait that slept in the futex among them), on macOS all of them (the task's
/// TASK_EVENTS_INFO count, which takes in preemptions too: getrusage's voluntary count reads 0 there);
/// -1 if the system refuses or has neither. A sleep and its wake count once. A system call: the test's
/// thread reads it around a run, never inside one.
inline long process_switches() noexcept {
#if defined(__linux__)
  rusage u{};
  if (getrusage(RUSAGE_SELF, &u) != 0) return -1;
  return u.ru_nvcsw;
#elif defined(__APPLE__)
  task_events_info_data_t events{};
  mach_msg_type_number_t count = TASK_EVENTS_INFO_COUNT;
  if (task_info(mach_task_self(), TASK_EVENTS_INFO, reinterpret_cast<task_info_t>(&events), &count) !=
      KERN_SUCCESS) {
    return -1;
  }
  return static_cast<long>(events.csw);
#else
  return -1;
#endif
}

/// Waits until `pred()` holds, polling every 50 us, for at most `seconds`; returns whether it held. Every
/// wait a test makes for a thread is bounded so (the bound is a margin: a pass never waits it out).
template <class Pred>
bool wait_until(Pred&& pred, double seconds) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  while (!pred()) {
    if (std::chrono::steady_clock::now() > until) return pred();
    std::this_thread::sleep_for(std::chrono::microseconds(50));
  }
  return true;
}

/// The bound of a loop of blocks that runs on until something has happened on a worker (it joined one, ran a
/// unit, held one). It is a time, not a count of blocks: a few hundred short blocks last 10-40 ms, and on a
/// loaded machine, or on a runner's shared virtual CPU, a worker can be without a core for longer (a count
/// failed so on CI's 3-vCPU macOS runner in the fork, facts and handover cases). A margin, as wait_until's: a
/// pass never waits it out.
class TimeBound {
 public:
  /// Begins now and ends `seconds` later.
  explicit TimeBound(double seconds)
      : until_(std::chrono::steady_clock::now() +
               std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                   std::chrono::duration<double>(seconds))) {}
  /// Whether it has not ended yet.
  [[nodiscard]] bool left() const { return std::chrono::steady_clock::now() < until_; }

 private:
  std::chrono::steady_clock::time_point until_;  ///< its end
};

/// Busy for `seconds` on the calling thread (a block's own length: a caller that works, not one that
/// sleeps, so that blocks stay back to back).
inline void busy_for(double seconds) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  while (std::chrono::steady_clock::now() < until) bdsm::rt::cpu_relax();
}

/// One more in a count its owner alone writes (a relaxed load and store: no read-modify-write).
template <class T>
void bump(std::atomic<T>& n) noexcept BDSM_NONBLOCKING {
  n.store(static_cast<T>(n.load(std::memory_order_relaxed) + 1), std::memory_order_relaxed);
}
/// `n` raised to `v` if `v` is larger (its owner alone writes it).
inline void raise_to(std::atomic<std::int64_t>& n, std::int64_t v) noexcept BDSM_NONBLOCKING {
  if (v > n.load(std::memory_order_relaxed)) n.store(v, std::memory_order_relaxed);
}

// ===========================================================================================================
// Hold points
// ===========================================================================================================

/// One hold point: while the test has it armed, a thread that reaches it is held there, spinning on the
/// flag, until the test releases it. Relaxed throughout: a hold delays a thread and orders nothing. The
/// thread's call is nonblocking (a pool calls hold points from begin_block and from job code).
struct alignas(bdsm::rt::kSharingGranule) HoldPoint {
  std::atomic<bool> armed{false};      ///< the test's: threads that reach the point are held while set
  std::atomic<bool> holding{false};    ///< a thread is held there now
  std::atomic<std::uint32_t> held{0};  ///< times a thread was held there
  std::atomic<std::uint32_t> hits{0};  ///< times a thread reached it, armed or not

  /// The test: hold the next threads that reach it.
  void arm() noexcept { armed.store(true, std::memory_order_relaxed); }
  /// The test: let the held thread go, and the next ones pass.
  void release() noexcept { armed.store(false, std::memory_order_relaxed); }
  /// A thread is held there now.
  [[nodiscard]] bool is_holding() const noexcept { return holding.load(std::memory_order_relaxed); }
  /// The thread that reaches the point: held while armed.
  void pass() noexcept BDSM_NONBLOCKING {
    hits.fetch_add(1, std::memory_order_relaxed);
    if (!armed.load(std::memory_order_relaxed)) return;
    held.fetch_add(1, std::memory_order_relaxed);
    holding.store(true, std::memory_order_relaxed);
    while (armed.load(std::memory_order_relaxed)) bdsm::rt::cpu_relax();
    holding.store(false, std::memory_order_relaxed);
  }
};

/// The pool's three hold points (block_pool.hpp's PoolHolds), for the fence-pairing tests: worker w
/// before and after it counts itself as a sleeper, and the caller in begin_block between the word's
/// store and the sleeper read; and its fault point, a worker's class call made to fail (the class
/// tests and the lifecycle fuzz). A pool built with it (BlockPool<Wait, TestHolds>) is the production
/// pool with these calls in place of NoHolds' empty ones.
struct TestHolds {
  /// Worker w's point before it counts itself (before_count(w)), by participant index.
  std::array<HoldPoint, bdsm::rt::JobPlan::kMaxParticipants> before_count_at{};
  /// Worker w's point after it counted itself, before its fence (after_count(w)).
  std::array<HoldPoint, bdsm::rt::JobPlan::kMaxParticipants> after_count_at{};
  /// The caller's point in begin_block, after the word's store and before the sleeper read.
  HoldPoint sleeper_read{};
  /// Worker w's class calls fail while set (class_fault(w)): read at its start and by
  /// apply_caller_class, off the audio thread. The test's, relaxed.
  std::array<std::atomic<bool>, bdsm::rt::JobPlan::kMaxParticipants> fault_at{};

  /// A worker before it counts itself as a sleeper.
  void before_count(int w) noexcept BDSM_NONBLOCKING { before_count_at[index(w)].pass(); }
  /// A worker after it counted itself, before its seq_cst fence.
  void after_count(int w) noexcept BDSM_NONBLOCKING { after_count_at[index(w)].pass(); }
  /// The caller in begin_block, between the word's store and its fence and sleeper read.
  void before_sleeper_read(std::uint64_t /*block_id*/) noexcept BDSM_NONBLOCKING { sleeper_read.pass(); }
  /// Worker w's class call fails (the pool gives it a value the kernel refuses).
  [[nodiscard]] bool class_fault(int w) noexcept {
    return fault_at[index(w)].load(std::memory_order_relaxed);
  }
  /// Every worker's fault cleared.
  void clear_faults() noexcept {
    for (std::atomic<bool>& f : fault_at) f.store(false, std::memory_order_relaxed);
  }

 private:
  /// The slot of participant w (clamped: a pool never passes one outside its maximum).
  static std::size_t index(int w) noexcept BDSM_NONBLOCKING {
    return static_cast<std::size_t>(std::clamp(w, 0, bdsm::rt::JobPlan::kMaxParticipants - 1));
  }
};
static_assert(bdsm::pools::PoolHolds<TestHolds>);

/// Runs a function at scope exit, whether the test ends or a REQUIRE of it fails: declared after a pool, and
/// after the job plans if the hold is inside a job, it releases the holds before a destructor waits for the
/// workers (the file comment).
template <class F>
struct OnExit {
  F f;  ///< what runs
  ~OnExit() { f(); }
};
template <class F>
OnExit(F) -> OnExit<F>;

// ===========================================================================================================
// The observer: Recorder
// ===========================================================================================================

/// What a test expects a block's facts to be, as every worker that joins it must read them (Recorder
/// compares). Written by the test before begin_block of that block, never again: the worker reads it
/// after acquiring the block's word, so the word's release orders it.
struct ExpectedFacts {
  bool set = false;                   ///< the test filled this block's entry
  int participants = 1;               ///< begin_block's participants
  int admitted = 0;                   ///< min(participants - 1, workers started)
  std::uint64_t base = 0;             ///< the pool's last published generation before begin_block
  std::uint32_t seq = 0;              ///< the block's seq on the word (the pool's count of P > 1 blocks)
  bdsm::pools::BlockTiming timing{};  ///< set_block_timing's stamps for it, or none (0, 0)
};

/// The rest rule's measurement for one worker (the file comment): its own fields first, written and read
/// only on its thread, then its results, relaxed atomics the test reads once the window has closed.
struct alignas(bdsm::rt::kSharingGranule) RestTrack {
  int state = 0;                   ///< 0 before the window, 1 in it, 2 closed (the worker's own)
  std::int64_t pending_wall = -1;  ///< a noted park's start, steady ns; -1: no park pending
  std::int64_t pending_cpu = 0;    ///< the worker's processor time at that park's start, ns
  std::int64_t stretch_cpu0 = 0;   ///< processor time when the current stretch began (a blocking park ended)
  std::int64_t prev_cpu = 0;       ///< processor time at the previous event
  long last_switches = -1;         ///< Linux: voluntary switches at the previous event
  std::int64_t switch_cpu0 = 0;    ///< Linux: processor time when the current switchless stretch began
  /// The longest processor time run between two parks that blocked (ns); the open stretch at the
  /// window's end counts too.
  std::atomic<std::int64_t> max_stretch_cpu{0};
  /// Linux: the longest processor time run without a voluntary switch (ns, an upper bound: a switch is
  /// placed at the event after it); -1 where not measured (macOS has no per-thread count).
  std::atomic<std::int64_t> max_switchless_cpu{-1};
  std::atomic<std::uint32_t> noted_parks{0};     ///< parks noted in the window
  std::atomic<std::uint32_t> blocking_parks{0};  ///< of them, those that lasted rest_min
  std::atomic<long> switches{0};                 ///< Linux: voluntary switches seen in the window
  std::atomic<bool> closed{false};               ///< the worker has seen the window's end
};

/// The tests' observer (the file comment): counts per block id, the facts check, a hold per worker as
/// its region opens, T5's allocation watch, and the rest rule's measurement. Owned by the test, declared
/// before the pool (it outlives the workers), set with set_observer before start(). Its per-block counts
/// hold block ids below kBlocks (ids are reduced modulo kBlocks); workers 1 .. kWorkers - 1.
class Recorder final : public bdsm::pools::PoolObserver {
 public:
  static constexpr int kWorkers = 16;           ///< participants recorded (0 is the caller)
  static constexpr std::size_t kBlocks = 4096;  ///< per-block counts kept for ids below this

  /// What it does beyond counting.
  struct Options {
    bool watch_allocations = false;  ///< each worker sets T5's g_watch at its start (rt_probe.hpp)
    double rest_min_s = bdsm::pools::kRestMinS;  ///< a park that lasted this long blocked (the rest rule)
  };

  /// A recorder that only counts (the default options).
  Recorder() noexcept : Recorder(Options{}) {}
  /// A recorder with `options`.
  explicit Recorder(const Options& options) noexcept
      : watch_(options.watch_allocations),
        rest_min_ns_(static_cast<std::int64_t>(options.rest_min_s * 1e9)) {}

  // -- Set up by the test (before start, or between blocks) -------------------------------------------------

  /// The facts every worker must read, by block id (null: none checked). Before start().
  void expect(const ExpectedFacts* facts, std::size_t count) noexcept {
    expected_ = facts;
    expected_count_ = count;
  }
  /// Worker w's hold as its region opens (after its record for the block is written).
  [[nodiscard]] HoldPoint& region_hold(int w) noexcept { return region_hold_[slot(w)]; }
  /// The rest rule's window opens: each worker starts measuring at its next event.
  void begin_window() noexcept { window_.store(1, std::memory_order_relaxed); }
  /// The window closes: each worker closes its open stretch at its next event.
  void end_window() noexcept { window_.store(2, std::memory_order_relaxed); }

  // -- Results (relaxed reads: exact once the workers are stopped, snapshots before) ------------------------

  /// Worker w attached (its start ran the observer's attach).
  [[nodiscard]] bool attached(int w) const noexcept {
    return attached_[slot(w)].load(std::memory_order_relaxed);
  }
  /// Regions worker w opened in block `id`.
  [[nodiscard]] unsigned regions(int w, std::uint64_t id) const noexcept {
    return regions_[slot(w)][block(id)].load(std::memory_order_relaxed);
  }
  /// Parks worker w noted for block `id`.
  [[nodiscard]] unsigned parks(int w, std::uint64_t id) const noexcept {
    return parks_[slot(w)][block(id)].load(std::memory_order_relaxed);
  }
  /// Wakes the caller made in block `id` (note_wake, inside the pool's escape).
  [[nodiscard]] unsigned wakes(std::uint64_t id) const noexcept {
    return wakes_[block(id)].load(std::memory_order_relaxed);
  }
  /// Every region worker w opened, and every park it noted.
  [[nodiscard]] long total_regions(int w) const noexcept {
    return totals_[slot(w)].regions.load(std::memory_order_relaxed);
  }
  [[nodiscard]] long total_parks(int w) const noexcept {
    return totals_[slot(w)].parks.load(std::memory_order_relaxed);
  }
  /// Every wake the caller made.
  [[nodiscard]] long total_wakes() const noexcept { return total_wakes_.load(std::memory_order_relaxed); }
  /// Parks worker w noted while its region was open (none: a park is outside every region).
  [[nodiscard]] long parks_in_region(int w) const noexcept {
    return totals_[slot(w)].parks_in_region.load(std::memory_order_relaxed);
  }
  /// Regions in which worker w read facts other than the test's (expect()).
  [[nodiscard]] long fact_mismatches(int w) const noexcept {
    return totals_[slot(w)].mismatches.load(std::memory_order_relaxed);
  }
  /// Regions in which worker w read a kind other than step.
  [[nodiscard]] long kinds_not_step(int w) const noexcept {
    return totals_[slot(w)].not_step.load(std::memory_order_relaxed);
  }
  /// Regions in which worker w read the front end's stamps (non-zero), and none.
  [[nodiscard]] long stamped_regions(int w) const noexcept {
    return totals_[slot(w)].stamped.load(std::memory_order_relaxed);
  }
  [[nodiscard]] long unstamped_regions(int w) const noexcept {
    return totals_[slot(w)].unstamped.load(std::memory_order_relaxed);
  }
  /// Worker w's rest-rule measurement.
  [[nodiscard]] const RestTrack& rest(int w) const noexcept { return rest_[slot(w)]; }

  // -- What the pool calls (block_pool.hpp's PoolObserver) --------------------------------------------------

  /// On worker w, at its start: attached; with watch_allocations, T5's watch on for the rest of the
  /// thread's life (every operator new it makes from here is counted: rt_probe.hpp's g_allocs).
  void attach(int participant) noexcept override {
    if (watch_) bdsmtest::rt::g_watch = true;
    attached_[slot(participant)].store(true, std::memory_order_relaxed);
  }

  /// On worker w, as it enters a block's loop: the rest rule's event (before the region, in the escape),
  /// the region's counts, the facts checked against the test's, then the hold if the test armed it.
  void region_open(int participant, const bdsm::pools::BlockInfo& b) noexcept BDSM_NONBLOCKING override {
    const std::size_t w = slot(participant);
    if (window_.load(std::memory_order_relaxed) != 0) rest_event(w, false);
    Totals& t = totals_[w];
    bump(t.regions);
    bump8(regions_[w][block(b.id)]);
    in_region_[w].store(true, std::memory_order_relaxed);
    if (b.kind != bdsm::pools::BlockKind::step) bump(t.not_step);
    if (b.timing.start_abs != 0 || b.timing.deadline_abs != 0) {
      bump(t.stamped);
    } else {
      bump(t.unstamped);
    }
    if (expected_ != nullptr && b.id < expected_count_ && expected_[b.id].set) {
      const ExpectedFacts& e = expected_[b.id];
      if (b.participants != e.participants || b.admitted != e.admitted || b.base != e.base ||
          b.seq != e.seq || b.timing.start_abs != e.timing.start_abs ||
          b.timing.deadline_abs != e.timing.deadline_abs) {
        bump(t.mismatches);
      }
    }
    region_hold_[w].pass();
  }

  /// On worker w, as it leaves the block's loop: its region closes.
  void region_close(int participant,
                    const bdsm::pools::BlockInfo& /*block*/) noexcept BDSM_NONBLOCKING override {
    in_region_[slot(participant)].store(false, std::memory_order_relaxed);
  }

  /// On worker w, before its first wait after a block it handled: the block's park, counted (and
  /// counted again if its region is open, which must never be), then the rest rule's event.
  void note_park(int participant, std::uint64_t block_id) noexcept BDSM_NONBLOCKING override {
    const std::size_t w = slot(participant);
    Totals& t = totals_[w];
    bump(t.parks);
    bump8(parks_[w][block(block_id)]);
    if (in_region_[w].load(std::memory_order_relaxed)) bump(t.parks_in_region);
    if (window_.load(std::memory_order_relaxed) != 0) rest_event(w, true);
  }

  /// On the caller, inside a wake's escape, before the notify: the block's wake, counted.
  void note_wake(std::uint64_t block_id) noexcept BDSM_NONBLOCKING override {
    bump8(wakes_[block(block_id)]);
    bump(total_wakes_);
  }

 private:
  /// A worker's running totals (its own relaxed stores).
  struct alignas(bdsm::rt::kSharingGranule) Totals {
    std::atomic<long> regions{0};          ///< regions opened
    std::atomic<long> parks{0};            ///< parks noted
    std::atomic<long> parks_in_region{0};  ///< parks noted while its region was open
    std::atomic<long> mismatches{0};       ///< regions whose facts differed from the test's
    std::atomic<long> not_step{0};         ///< regions whose kind was not step
    std::atomic<long> stamped{0};          ///< regions that carried the front end's stamps
    std::atomic<long> unstamped{0};        ///< regions that carried none
  };

  /// The row of participant w (clamped into the rows kept).
  static std::size_t slot(int w) noexcept BDSM_NONBLOCKING {
    return static_cast<std::size_t>(std::clamp(w, 0, kWorkers - 1));
  }
  /// The per-block column of block id.
  static std::size_t block(std::uint64_t id) noexcept BDSM_NONBLOCKING {
    return static_cast<std::size_t>(id % kBlocks);
  }
  /// One more in a per-block count, saturating at 255 (its owner alone writes it).
  static void bump8(std::atomic<std::uint8_t>& n) noexcept BDSM_NONBLOCKING {
    const std::uint8_t v = n.load(std::memory_order_relaxed);
    if (v != 255) n.store(static_cast<std::uint8_t>(v + 1), std::memory_order_relaxed);
  }

  BDSM_POOLS_ESCAPE_BEGIN
  /// The rest rule's event on worker w (the file comment): a park pending since its note ends here, and
  /// blocked if it lasted rest_min; the stretch since the last park that blocked is measured in the
  /// worker's processor time. A named escape of the tests: it reads two clocks (and on Linux its
  /// voluntary switches), system calls, outside the in-block loop and with RealtimeSanitizer off.
  void rest_event(std::size_t w, bool park) noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    RestTrack& r = rest_[w];
    if (r.state == 2) return;
    const int window = window_.load(std::memory_order_relaxed);
    const std::int64_t wall = steady_ns();
    const std::int64_t cpu = thread_cpu_ns();
#if defined(__linux__)
    const long switches = thread_voluntary_switches();
#endif
    // 1. The first event in the window starts both stretches here.
    if (r.state == 0) {
      if (window == 2) {  // the window closed before this worker's first event: nothing measured
        r.state = 2;
        r.closed.store(true, std::memory_order_relaxed);
        return;
      }
      r.state = 1;
      r.stretch_cpu0 = cpu;
      r.prev_cpu = cpu;
#if defined(__linux__)
      r.last_switches = switches;
      r.switch_cpu0 = cpu;
      r.max_switchless_cpu.store(0, std::memory_order_relaxed);
#endif
      if (park) {
        r.pending_wall = wall;
        r.pending_cpu = cpu;
        bump(r.noted_parks);
      }
      return;
    }
    // 2. A park pending since its note ended at this event: it blocked if it lasted rest_min, and then
    //    the stretch before it ends at its start.
    if (r.pending_wall >= 0) {
      if (wall - r.pending_wall >= rest_min_ns_) {
        bump(r.blocking_parks);
        raise_to(r.max_stretch_cpu, r.pending_cpu - r.stretch_cpu0);
        r.stretch_cpu0 = cpu;
      }
      r.pending_wall = -1;
    }
#if defined(__linux__)
    // 3. Linux: a voluntary switch since the previous event ends the switchless stretch here (an upper
    //    bound: the switch came after the previous event), and the next one starts from that event.
    if (switches > r.last_switches && r.last_switches >= 0) {
      r.switches.store(r.switches.load(std::memory_order_relaxed) + (switches - r.last_switches),
                       std::memory_order_relaxed);
      raise_to(r.max_switchless_cpu, cpu - r.switch_cpu0);
      r.switch_cpu0 = r.prev_cpu;
    }
    r.last_switches = switches;
#endif
    r.prev_cpu = cpu;
    // 4. The window's end: the open stretches end here.
    if (window == 2) {
      raise_to(r.max_stretch_cpu, cpu - r.stretch_cpu0);
#if defined(__linux__)
      raise_to(r.max_switchless_cpu, cpu - r.switch_cpu0);
#endif
      r.state = 2;
      r.closed.store(true, std::memory_order_relaxed);
      return;
    }
    // 5. A park starts: pending until the next event says how long it lasted.
    if (park) {
      r.pending_wall = wall;
      r.pending_cpu = cpu;
      bump(r.noted_parks);
    }
  }
  BDSM_POOLS_ESCAPE_END

  const bool watch_;                         ///< Options::watch_allocations
  const std::int64_t rest_min_ns_;           ///< Options::rest_min_s in ns
  const ExpectedFacts* expected_ = nullptr;  ///< expect()'s facts, by block id
  std::size_t expected_count_ = 0;           ///< their count
  std::atomic<int> window_{0};               ///< the rest rule's window: 0 before, 1 open, 2 closed
  std::atomic<long> total_wakes_{0};         ///< every wake (the caller's)
  std::array<std::atomic<bool>, kWorkers> attached_{};   ///< worker w attached
  std::array<std::atomic<bool>, kWorkers> in_region_{};  ///< worker w's region is open now
  std::array<Totals, kWorkers> totals_{};                ///< worker w's totals
  std::array<RestTrack, kWorkers> rest_{};               ///< worker w's rest-rule measurement
  std::array<HoldPoint, kWorkers> region_hold_{};        ///< worker w's hold as its region opens
  /// Regions opened and parks noted, by worker and block id; wakes by block id.
  std::array<std::array<std::atomic<std::uint8_t>, kBlocks>, kWorkers> regions_{};
  std::array<std::array<std::atomic<std::uint8_t>, kBlocks>, kWorkers> parks_{};
  std::array<std::atomic<std::uint8_t>, kBlocks> wakes_{};
};

// ===========================================================================================================
// ParkWait with a straggler
// ===========================================================================================================

/// The straggler's control: the worker to hold, the generation from which, and the hold itself (the
/// test arms and releases it). One per process (the hooks are built from the pool's record pointer and
/// reach it here); relaxed throughout.
struct StragglerControl {
  std::atomic<int> participant{0};                ///< the worker to hold (0: none)
  std::atomic<std::uint64_t> from_generation{0};  ///< held in its first job at or after this generation
  std::atomic<std::uint64_t> held_generation{0};  ///< the job it was last held in
  HoldPoint hold{};                               ///< armed by the test: the straggler holds there
};
/// The process's straggler control (test_block_pool.cpp's quiesce case sets it; nothing else does).
inline StragglerControl g_straggler{};

/// ParkWait's hooks (park_wait.hpp's WaitHooks) for the quiesce case: UnitCount's units, plus a hold of
/// the control's worker at its first claim attempt in a job at or after from_generation, while the hold
/// is armed: between reading the job's descriptor and its first claim, holding nothing. Built per
/// participant and job from JobCall::wait_ctx (the participant's record).
class StragglerHooks {
 public:
  /// The participant's record (UnitCount counts its units there).
  explicit StragglerHooks(void* wait_ctx) noexcept : units_(wait_ctx) {}
  /// The first claim attempt of the control's worker holds it (once per job); then UnitCount's advice.
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) noexcept
      BDSM_NONBLOCKING {
    if (first_) {
      first_ = false;
      StragglerControl& c = g_straggler;
      if (at.participant != 0 && at.participant == c.participant.load(std::memory_order_relaxed) &&
          at.generation >= c.from_generation.load(std::memory_order_relaxed) &&
          c.hold.armed.load(std::memory_order_relaxed)) {
        c.held_generation.store(at.generation, std::memory_order_relaxed);
        c.hold.pass();
      }
    }
    return units_.before_claim(at);
  }
  void unit_boundary(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    units_.unit_boundary(at);
  }  ///< UnitCount's
  void wait_begin(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    units_.wait_begin(at);
  }  ///< nothing
  void wait_park(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    units_.wait_park(at);
  }  ///< nothing
  void wait_end(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    units_.wait_end(at);
  }  ///< nothing

 private:
  bdsm::pools::UnitCount units_;  ///< the units, as the offline pool counts them
  bool first_ = true;             ///< this participant's first claim attempt in this job is still to come
};
static_assert(bdsm::pools::WaitHooks<StragglerHooks>);
/// ParkWait with the straggler: a parking policy (kRealtime false), so its pool parks between jobs too.
using StragglerWait = bdsm::pools::ParkWait<StragglerHooks>;

// ===========================================================================================================
// Raw jobs
// ===========================================================================================================

/// A deadline the job functions can read without a clock: a thread of its own marks each armed deadline
/// expired once its time has passed. A deadline is named by its epoch, packed with its due time into one
/// word, so that a deadline armed earlier can never expire a later one.
class Deadline {
 public:
  /// Starts its thread.
  Deadline() : start_(Clock::now()), thread_([this] { loop(); }) {}
  /// Stops and joins its thread.
  ~Deadline() {
    done_.store(true, std::memory_order_relaxed);
    thread_.join();
  }
  Deadline(const Deadline&) = delete;
  Deadline& operator=(const Deadline&) = delete;
  /// A new deadline `seconds` from now (the test's thread only); returns its epoch.
  std::uint32_t arm(double seconds) {
    const std::uint32_t epoch = ++epoch_;
    const auto due_ms =
        static_cast<std::uint32_t>(elapsed_ms() + static_cast<std::uint64_t>(seconds * 1000.0));
    armed_.store((std::uint64_t{epoch} << 32U) | due_ms, std::memory_order_release);
    return epoch;
  }
  /// The deadline `epoch` has passed (a relaxed load: nonblocking, for job functions).
  [[nodiscard]] bool expired(std::uint32_t epoch) const noexcept BDSM_NONBLOCKING {
    return expired_.load(std::memory_order_relaxed) == epoch;
  }

 private:
  using Clock = std::chrono::steady_clock;
  /// Milliseconds since construction.
  [[nodiscard]] std::uint64_t elapsed_ms() const {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_).count());
  }
  /// The thread: every 5 ms, the armed deadline marked expired once due.
  void loop() {
    while (!done_.load(std::memory_order_relaxed)) {
      const std::uint64_t a = armed_.load(std::memory_order_acquire);
      if (a != 0 && elapsed_ms() >= (a & 0xFFFFFFFFU)) {
        expired_.store(static_cast<std::uint32_t>(a >> 32U), std::memory_order_relaxed);
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  }
  const Clock::time_point start_;          ///< when it was made
  std::uint32_t epoch_ = 0;                ///< the last epoch armed (the test's thread only)
  std::atomic<std::uint64_t> armed_{0};    ///< (epoch << 32) | due, in ms since start_
  std::atomic<std::uint32_t> expired_{0};  ///< the last epoch whose time has passed
  std::atomic<bool> done_{false};          ///< the destructor's: the thread ends
  std::thread thread_;                     ///< the deadline's thread
};

/// A raw job whose participants record what their JobCall carries and arrive: each worker counts its
/// arrival; participant 0 then waits until every worker of the cap has arrived, or until the test's
/// deadline passes (atomic loads only: the job function is nonblocking). The G1 check's job, and the
/// rejoin's.
struct ArrivalProbe {
  std::array<std::atomic<int>, bdsm::rt::JobPlan::kMaxParticipants> cap{};  ///< each one's JobCall cap
  std::array<std::atomic<std::uint64_t>, bdsm::rt::JobPlan::kMaxParticipants>
      generation{};                                                                ///< and generation
  std::array<std::atomic<void*>, bdsm::rt::JobPlan::kMaxParticipants> wait_ctx{};  ///< and wait_ctx
  std::atomic<int> arrived{0};         ///< workers that entered the job
  const Deadline* deadline = nullptr;  ///< read by participant 0 (the test's thread) only
  std::uint32_t epoch = 0;             ///< the job's deadline (set by the test before run())
  bool wait_for_workers = true;        ///< participant 0 waits for cap - 1 arrivals (false: it does not)

  /// Back to nothing recorded (between jobs, after quiesce()).
  void clear() noexcept {
    for (std::size_t p = 0; p < cap.size(); ++p) {
      cap[p].store(0, std::memory_order_relaxed);
      generation[p].store(0, std::memory_order_relaxed);
      wait_ctx[p].store(nullptr, std::memory_order_relaxed);
    }
    arrived.store(0, std::memory_order_relaxed);
  }
};
/// ArrivalProbe's job function.
inline void arrival_job(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
  auto* g = static_cast<ArrivalProbe*>(call.ctx);
  const auto p = static_cast<std::size_t>(call.participant);
  g->cap[p].store(call.participants, std::memory_order_relaxed);
  g->generation[p].store(call.generation, std::memory_order_relaxed);
  g->wait_ctx[p].store(call.wait_ctx, std::memory_order_relaxed);
  if (call.participant != 0) {
    g->arrived.fetch_add(1, std::memory_order_release);
    return;
  }
  if (!g->wait_for_workers) return;
  while (g->arrived.load(std::memory_order_acquire) < call.participants - 1 &&
         !g->deadline->expired(g->epoch)) {
    bdsm::rt::cpu_relax();
  }
}

/// A raw job that holds its workers inside fn while the test has `hold` armed: participant 0 returns at
/// once, each worker counts its entry, waits at the hold, and counts its exit.
struct HoldInFn {
  HoldPoint hold{};             ///< armed: every worker that enters is held inside fn
  std::atomic<int> entered{0};  ///< workers that entered fn
  std::atomic<int> left{0};     ///< workers that left it
};
/// HoldInFn's job function.
inline void hold_job(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
  auto* h = static_cast<HoldInFn*>(call.ctx);
  if (call.participant == 0) return;
  h->entered.fetch_add(1, std::memory_order_relaxed);
  h->hold.pass();
  h->left.fetch_add(1, std::memory_order_relaxed);
}

/// Misuse from inside a job, on participant 0: end_block (from inside a job it does nothing), begin_block
/// (refused: a block is open) and run (refused: R12), each result recorded.
struct MisuseInJob {
  bdsm::rt::Executor* executor = nullptr;  ///< the pool the job runs on
  bdsm::Status begin = bdsm::Status::ok;   ///< what begin_block returned inside the job
  bdsm::Status run = bdsm::Status::ok;     ///< what run returned inside the job
  int calls = 0;                           ///< jobs that made the calls
};
/// MisuseInJob's job function.
inline void misuse_job(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
  auto* m = static_cast<MisuseInJob*>(call.ctx);
  if (call.participant != 0) return;
  ++m->calls;
  m->executor->end_block();
  m->begin = m->executor->begin_block(1U << 30U, 1);
  m->run = m->executor->run(bdsm::rt::Job{&misuse_job, m}, 1);
}

// ===========================================================================================================
// The pool's state for the watchdog
// ===========================================================================================================

/// A pool's state for a watchdog's report: the word, the sleepers, and per worker its phase, the job it
/// announced and its counts.
template <class Pool>
void dump(const Pool& pool, std::FILE* f) {
  const std::uint32_t word = pool.block_word();
  std::fprintf(f,
               "block pool: %d workers; word seq %u %s%s; sleepers %u; early parked %u; published %llu; "
               "retired %llu; dead %d\n",
               pool.workers(), static_cast<unsigned>(bdsm::pools::block_word::seq(word)),
               bdsm::pools::block_word::is_open(word) ? "open" : "closed",
               bdsm::pools::block_word::rejoin(word) ? " (rejoin)" : "",
               static_cast<unsigned>(pool.sleepers()), static_cast<unsigned>(pool.early_parked()),
               static_cast<unsigned long long>(pool.published()),
               static_cast<unsigned long long>(pool.retired()), pool.dead() ? 1 : 0);
  for (int w = 1; w < pool.max_participants() && w < 16; ++w) {
    const bdsm::pools::WorkerCounts c = pool.worker_counts(w);
    std::fprintf(
        f,
        "  worker %d: phase %d, inside %llu, joins %llu, rejoins %llu, declines %llu, parks %llu, early "
        "parks %llu, rests %llu (retries %llu), jobs %llu, retired %llu\n",
        w, static_cast<int>(pool.phase(w)), static_cast<unsigned long long>(pool.inside(w)),
        static_cast<unsigned long long>(c.joins), static_cast<unsigned long long>(c.rejoins),
        static_cast<unsigned long long>(c.declines), static_cast<unsigned long long>(c.parks),
        static_cast<unsigned long long>(c.early_parks), static_cast<unsigned long long>(c.rests),
        static_cast<unsigned long long>(c.rest_retries), static_cast<unsigned long long>(c.jobs),
        static_cast<unsigned long long>(c.retired));
  }
}

/// A watchdog on `pool`, and on the job's protocol words when given.
template <class Pool>
bdsmtest::Watchdog guard(const char* what, const Pool& pool, const bdsmtest::job::SynthJob* job = nullptr) {
  return bdsmtest::Watchdog(what, [&pool, job](std::FILE* f) {
    dump(pool, f);
    if (job != nullptr) job->dump(f);
  });
}

/// The twin's job of n samples, without Catch2's assertions (for threads other than the test's, and for
/// a forked child): false if any call was refused.
inline bool twin_run(bdsmtest::job::Twin& twin, int n) noexcept {
  const bool begun = twin.ex.begin_block(1, 1) == bdsm::Status::ok;
  const bool ran = twin.job.run(n, 1) == bdsm::Status::ok;
  twin.ex.end_block();
  return begun && ran;
}

/// Every worker 1 .. workers is parked now (its phase), and the sleeper count holds them all.
template <class Pool>
bool all_parked(const Pool& pool, int workers) {
  for (int w = 1; w <= workers; ++w) {
    if (pool.phase(w) != bdsm::pools::WorkerPhase::parked) return false;
  }
  return pool.sleepers() >= static_cast<std::uint32_t>(workers);
}

// ===========================================================================================================
// A child process, with a bound
// ===========================================================================================================

/// Waits for child `pid` for at most `limit_s`: its exit status (0 .. 255), -1 if a signal ended it, -2
/// if it ran past the limit (it is then killed), -3 if the wait failed.
inline int wait_child(pid_t pid, double limit_s) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double>(limit_s);
  for (;;) {
    int status = 0;
    const pid_t r = waitpid(pid, &status, WNOHANG);
    if (r == pid) return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    if (r < 0 && errno != EINTR) return -3;
    if (std::chrono::steady_clock::now() > deadline) {
      kill(pid, SIGKILL);
      waitpid(pid, &status, 0);
      return -2;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

/// Forks; the child runs `body` (no Catch2 assertion: it returns a code) and _exits with what it returns;
/// the parent waits for it at most `limit_s` (wait_child's results; -4 if fork failed).
template <class Body>
int in_child(Body&& body, double limit_s) {
  std::fflush(nullptr);  // nothing buffered is written twice
  const pid_t pid = fork();
  if (pid < 0) return -4;
  if (pid == 0) _exit(body());
  return wait_child(pid, limit_s);
}

// ===========================================================================================================
// The lifecycle fuzz and the start-stop cycles
// ===========================================================================================================

/// What lifecycle_fuzz did, by operation, for its coverage checks.
struct FuzzCounts {
  int starts = 0, starts_refused = 0, stops = 0, begins = 0, begins_refused = 0, ends = 0;
  int jobs = 0, jobs_refused = 0, nested = 0, raw_refused = 0, misuse_in_job = 0;
  int quiesces = 0, rebinds = 0, stamps = 0, strikes = 0, applied = 0;
  int worker_starts = 0;  ///< starts that made a worker
  int faults = 0;         ///< workers' class calls made to fail, at a start or by apply_caller_class
  int admitted = 0;       ///< ended blocks that admitted a worker
  int joined = 0;         ///< of them, those a worker joined
};

/// The most real-time workers a block pool takes here (block_pool.hpp's start): on Linux the usable CPUs
/// less two, so that one CPU stays free of the pool's SCHED_FIFO threads; no limit of its own elsewhere.
inline int most_realtime_workers() {
#if defined(__linux__)
  return std::max(bdsm::pools::read_topology().usable_cpus - 2, 0);
#else
  return bdsm::rt::JobPlan::kMaxParticipants;
#endif
}

/// Whether the system grants this process the real-time class: macOS does; Linux refuses a SCHED_FIFO
/// thread (EPERM) unless its real-time limit is raised. Asked once, by making a thread in the class.
inline bool realtime_granted() {
  static const bool granted = [] {
    bdsm::pools::WorkerSetup setup;
    setup.cls = bdsm::pools::ThreadClass::realtime;
    bdsm::pools::ThreadHandle thread{};
    const bdsm::Status made =
        bdsm::pools::create_thread(setup, [](void*) -> void* { return nullptr; }, nullptr, thread);
    if (made == bdsm::Status::ok) bdsm::pools::join_thread(thread);
    return made == bdsm::Status::ok;
  }();
  return granted;
}

/// The workers' setup the fuzz draws from `kind`: the default six times in ten (the real-time class with
/// a random pending period of 0 .. 8,192 samples at 48 kHz if `realtime`, else the interactive class),
/// else one of the setups start() refuses, or the real-time class, which only a parking pool refuses
/// (`parking`); `refused` says whether start() must refuse it.
inline bdsm::pools::WorkerSetup fuzz_setup(unsigned kind, bool realtime, bool parking, std::uint64_t draw,
                                           bool& refused) {
  bdsm::pools::WorkerSetup s{};
  refused = true;
  const double period_s = static_cast<double>(draw % 8193) / 48000.0;
  switch (kind % 10) {
    case 6:
      s.cls = bdsm::pools::ThreadClass::realtime;  // a parking pool's own refusal
      s.period_s = period_s;
      refused = parking;
      return s;
    case 7:
      s.stack_bytes = 1024;  // below kMinStackBytes
      return s;
    case 8:
      s.touch_bytes = s.stack_bytes / 2 + 1;  // more than half the stack
      return s;
    case 9:
      s.stack_bytes = bdsm::pools::kMaxStackBytes + 1;  // above kMaxStackBytes
      return s;
    default:
      refused = parking && realtime;
      if (realtime) {
        s.cls = bdsm::pools::ThreadClass::realtime;
        s.period_s = period_s;
      }
      return s;
  }
}

/// A real-time caller's class, as the front end's monitor would read it (the lifecycle fuzz's
/// apply_caller_class): macOS, a time constraint of `period_s`; Linux, SCHED_FIFO at `priority`.
inline bdsm::pools::CallerClass realtime_caller(double period_s, int priority) {
  bdsm::pools::CallerClass c;
  c.cls = bdsm::pools::ThreadClass::realtime;
  const std::uint32_t ticks = bdsm::pools::mach_ticks(period_s, bdsm::pools::mach_timebase());
  c.constraint = bdsm::pools::TimeConstraint{ticks, ticks / 2, ticks};
#if defined(__linux__)
  c.policy = SCHED_FIFO;
#endif
  c.priority = priority;
  return c;
}

/// The lifecycle fuzz (the P6 plan's P6.1, and P6.2's real-time pool): from one caller, random start
/// (refused setups and counts among them), stop (inside blocks too), begin_block and end_block with caps in
/// and out of range, the synthetic job's jobs with lengths and caps in and out of range (every second one
/// calling run() from inside: R12), raw runs without a function, misuse from inside a job (end_block,
/// begin_block, run), quiesce, rebinding, the front end's stamps and strikes, and apply_caller_class, on a
/// pool of `max_participants` (at most 4 workers' worth: the job's shape is 4). Every other block that
/// admits a worker waits for one to join it. With `realtime`, most starts make real-time workers with a
/// random pending period; without it, interactive ones. With `faults`, on a pool built with TestHolds, each
/// start and apply_caller_class fails a random fifth of the workers' class calls (of an interactive worker,
/// its read-back). Each call's status is the one documented, from a model of the pool (block open, workers
/// running and ready, the class pending); every job that runs gives its serial twin's bits; after every
/// end_block the block's statistics are consistent with the model. Under its own watchdog (`what`).
template <class Pool>
FuzzCounts lifecycle_fuzz(const char* what, std::uint64_t seed, int steps, int max_participants,
                          const bdsm::pools::PoolTiming& timing, bool realtime = false, bool faults = false) {
  using bdsm::Status;
  using bdsmtest::job::Shape;
  using bdsmtest::job::SynthJob;
  using bdsmtest::job::Twin;
  const int max = std::clamp(max_participants, 1, 4);
  Pool pool(max, timing);
  const Shape shape{3, true, true, 4};
  SynthJob job(shape);  // after the pool: its plan quiesces the pool when it goes, first
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard(what, pool, &job);
  bdsmtest::job::NestedRun nest;
  nest.attach(job);
  MisuseInJob misuse;
  misuse.executor = &pool;
  std::mt19937_64 rng(seed);
  FuzzCounts n;
  bool open = false;              // the model: a block is open
  int running = 0;                // workers started and not stopped
  std::uint64_t ready = 0;        // of them, bit w: a block may admit worker w (its class matched, given)
  bool realtime_workers = false;  // the running workers are of the real-time class
  int block_p = 1;                // the open block's participants
  int block_admitted = 0;  // its workers admitted, fixed at begin_block (a stop inside it changes none)
  int ran_ok = 0;          // jobs that ran (every second one nests)
  // The class faults: on a pool built with TestHolds, a random fifth of the workers fail their next
  // class call (start's or apply_caller_class's). Returns the workers of 1 .. count whose call will
  // succeed, as bits.
  auto draw_faults = [&](int count) {
    std::uint64_t good = 0;
    for (int w = 1; w < 4; ++w) {
      bool f = false;
      if constexpr (requires { pool.holds().fault_at; }) {
        f = faults && rng() % 5 == 0;
        pool.holds().fault_at[static_cast<std::size_t>(w)].store(f, std::memory_order_relaxed);
      }
      if (w > count) continue;
      if (f) {
        ++n.faults;
      } else {
        good |= std::uint64_t{1} << static_cast<unsigned>(w);
      }
    }
    return good;
  };
  auto pick_cap = [&rng] {
    static constexpr int kCaps[] = {-3, -1, 0, 1, 1, 2, 2, 3, 4, 4, 5, 9};
    return kCaps[rng() % std::size(kCaps)];
  };
  // apply_caller_class, inside a block too: a real-time caller's class (the monitor's), its period random;
  // refused with no worker (not_ready) or with workers that are not real time (invalid_argument); else each
  // worker whose call succeeded is ready from the next block, and if none did, not_ready with
  // class_unmatched: none is ready, and the workers sleep on.
  auto apply = [&] {
    const double period_s = static_cast<double>(1 + rng() % 4096) / 48000.0;
    const bdsm::pools::CallerClass caller = realtime_caller(period_s, 1 + static_cast<int>(rng() % 3));
    Status want = running == 0        ? Status::not_ready
                  : !realtime_workers ? Status::invalid_argument
                                      : Status::ok;
    const bool given = want == Status::ok;
    const std::uint64_t good = given ? draw_faults(running) : 0;
    if (given && good == 0) want = Status::not_ready;  // every call failed
    REQUIRE(pool.apply_caller_class(caller) == want);
    if (!given) return;
    ready = good;
    REQUIRE_FALSE(pool.class_pending());
    REQUIRE(pool.class_unmatched() == (good == 0));
    ++n.applied;
  };
  // The workers' joins since their start, summed.
  auto joins = [&pool, max] {
    std::uint64_t sum = 0;
    for (int w = 1; w < max; ++w) sum += pool.worker_counts(w).joins;
    return sum;
  };
  for (int i = 0; i < steps; ++i) {
    INFO("lifecycle fuzz seed " << seed << ", step " << i << ": block open " << open << ", workers "
                                << running);
    wd.tick();
    const auto before = job.digest();
    const unsigned op = static_cast<unsigned>(rng() % 100);
    if (op < 8) {
      // start: refused while workers run or a block is open (not_ready, first), then a count outside
      // 0 .. max - 1, a refused setup or, on Linux, too many real-time workers (invalid_argument); else
      // every worker reported. Real-time workers: pending (none ready) with their own class calls'
      // failures counted, or, where the class cannot be matched at all (Linux without privilege, or every
      // call failed), not_ready with class_unmatched and no worker.
      const int want_workers = static_cast<int>(rng() % static_cast<std::uint64_t>(max + 2)) - 1;
      bool bad_setup = false;
      const bdsm::pools::WorkerSetup setup =
          fuzz_setup(static_cast<unsigned>(rng() % 10), realtime, Pool::kParking, rng(), bad_setup);
      const bool rt = setup.cls == bdsm::pools::ThreadClass::realtime;
      Status want = Status::ok;
      if (running > 0 || open) {
        want = Status::not_ready;
      } else if (want_workers < 0 || want_workers > max - 1 || bad_setup ||
                 (rt && want_workers > most_realtime_workers())) {
        want = Status::invalid_argument;
      }
      const std::uint64_t good = want == Status::ok ? draw_faults(want_workers) : 0;
      const Status got = pool.start(setup, want_workers);
      if (want == Status::ok && rt && got == Status::not_ready) {
        REQUIRE(pool.class_unmatched());  // the class could not be matched: no worker runs
        ++n.starts_refused;
      } else {
        REQUIRE(got == want);
        if (want == Status::ok) {
          running = want_workers;
          realtime_workers = rt;
          ready = rt ? 0 : good;  // real time: pending until the caller's class
          ++n.starts;
          if (running > 0) ++n.worker_starts;
          REQUIRE(pool.class_matched() == std::popcount(good));
          REQUIRE(pool.class_pending() == (rt && running > 0));
          REQUIRE_FALSE(pool.class_unmatched());
        } else {
          ++n.starts_refused;
        }
      }
      REQUIRE(pool.workers() == running);
      REQUIRE(pool.ready_mask() == ready);
      // Every other pool of real-time workers is given the caller's class at once, as a front end's monitor
      // does within a few blocks; the others stay pending until one of the calls below.
      if (got == Status::ok && rt && running > 0 && n.starts % 2 == 0) apply();
    } else if (op < 12) {
      pool.stop();  // inside a block too: the block's later jobs run with every worker absent
      running = 0;
      ready = 0;
      ++n.stops;
      REQUIRE(pool.workers() == 0);
      REQUIRE(pool.ready_workers() == 0);
    } else if (op < 32) {
      const int p = pick_cap();
      if (rng() % 3 == 0) {
        pool.set_block_timing(bdsm::pools::BlockTiming{rng() | 1U, rng() | 1U});
        ++n.stamps;
      }
      const Status want = p < 1 || p > max ? Status::invalid_argument : open ? Status::not_ready : Status::ok;
      const std::uint64_t joins_before = joins();
      REQUIRE(pool.begin_block(static_cast<std::uint64_t>(i), p) == want);
      if (want == Status::ok) {
        open = true;
        block_p = p;
        // The ready workers the cap has a share for: 1 .. p - 1.
        block_admitted = std::popcount(ready & ((std::uint64_t{1} << static_cast<unsigned>(p)) - 1));
        ++n.begins;
        // Every other block waits for a worker it admitted to join it (one that rests never does: 5 ms at
        // most), so that the calls that follow meet workers inside the block, not only ones still waking.
        if (block_admitted > 0 && n.begins % 2 == 0)
          (void)wait_until([&] { return joins() > joins_before; }, 5e-3 * kSlow);
      } else {
        ++n.begins_refused;
      }
    } else if (op < 50) {
      pool.end_block();
      if (open) {
        // The block's statistics, against the model: its facts as begun, its records consistent.
        const bdsm::pools::BlockStats& s = pool.last_block();
        REQUIRE(s.participants == block_p);
        REQUIRE(s.kind == bdsm::pools::BlockKind::step);
        REQUIRE(s.admitted == block_admitted);
        REQUIRE(s.wanted == block_admitted);  // no budget attached: every wanted worker is admitted
        REQUIRE((s.seq != 0) == (block_admitted > 0));
        REQUIRE(s.joined >= 0);
        REQUIRE(s.rested >= 0);
        REQUIRE(s.absent >= 0);
        REQUIRE(s.joined + s.rested + s.absent == s.admitted);
        REQUIRE(s.wakes <= (Pool::kParking ? 2 : 1));
        if (block_p == 1) REQUIRE(s.wakes == 0);
        ++n.ends;
        if (s.admitted > 0) ++n.admitted;
        if (s.joined > 0) ++n.joined;
      }
      open = false;
    } else if (op < 80) {
      // The synthetic job, as job_check.hpp's misuse_fuzz: its length first (R10), then its cap, then
      // the block; every second job that runs calls run() from inside, refused as documented.
      const int left = job.left_in_tick();
      const int len =
          rng() % 3 == 0 ? left + static_cast<int>(rng() % 3) - 1 : static_cast<int>(rng() % 36) - 2;
      const int p = pick_cap();
      Status want = Status::ok;
      if (len < 1 || len > left) {
        want = Status::invalid_argument;
      } else if (p < 1 || p > shape.max_participants || p > max) {
        want = Status::invalid_argument;
      } else if (!open) {
        want = Status::not_ready;
      }
      Status want_nested = Status::not_ready;
      const bool nest_now = want == Status::ok && ran_ok % 2 == 1;
      if (nest_now) {
        nest.at_sample = static_cast<int>(rng() % static_cast<std::uint64_t>(len));
        nest.samples = rng() % 3 == 0 ? left + 1 : static_cast<int>(rng() % 4);
        nest.participants = pick_cap();
        if (nest.samples < 1 || nest.samples > left || nest.participants < 1 ||
            nest.participants > shape.max_participants || nest.participants > max) {
          want_nested = Status::invalid_argument;
        }
        nest.armed = true;
      }
      const int calls = nest.calls;
      REQUIRE(job.run(len, p) == want);
      nest.armed = false;
      if (nest_now) {
        ++n.nested;
        REQUIRE(nest.calls == calls + 1);
        REQUIRE(nest.status == want_nested);
      } else {
        REQUIRE(nest.calls == calls);
      }
      if (want == Status::ok) {
        ++ran_ok;
        ++n.jobs;
        twin.run(len);
        REQUIRE(job.digest() == twin.job.digest());
      } else {
        ++n.jobs_refused;
        REQUIRE(job.digest() == before);
      }
    } else if (op < 83) {
      // A raw job without a function: not_ready outside a block (the gate's first check), else
      // invalid_argument; nothing runs.
      const int p = pick_cap();
      Status want = !open ? Status::not_ready : Status::invalid_argument;
      REQUIRE(pool.run(bdsm::rt::Job{nullptr, nullptr}, p) == want);
      ++n.raw_refused;
    } else if (op < 87) {
      // Misuse from inside a job: refused inside, and the block still open after.
      const int p = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(max));
      const int calls = misuse.calls;
      const Status want = open ? Status::ok : Status::not_ready;
      REQUIRE(pool.run(bdsm::rt::Job{&misuse_job, &misuse}, p) == want);
      if (want == Status::ok) {
        REQUIRE(misuse.calls == calls + 1);
        REQUIRE(misuse.begin == Status::not_ready);
        REQUIRE(misuse.run == Status::not_ready);
        REQUIRE(pool.begin_block(static_cast<std::uint64_t>(i), 1) == Status::not_ready);  // still open
        ++n.misuse_in_job;
      }
      pool.quiesce();  // the raw job's workers out of fn before `misuse` is touched again
    } else if (op < 91) {
      pool.quiesce();
      ++n.quiesces;
    } else if (op < 94) {
      REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);  // a rebinding: quiesce, words zeroed
      REQUIRE(job.digest() == before);
      ++n.rebinds;
    } else if (op < 97) {
      apply();
    } else {
      const int c = static_cast<int>(rng() % 3);
      const double amount = 0.125 * static_cast<double>(static_cast<int>(rng() % 9) - 4);
      job.cluster(c).strike(amount);
      twin.job.cluster(c).strike(amount);
      ++n.strikes;
    }
    REQUIRE(pool.workers() == running);
    REQUIRE(pool.ready_mask() == ready);
  }
  if (open) pool.end_block();
  pool.stop();
  CHECK(job.scope_violations() == 0);
  return n;
}

}  // namespace bdsmtest::block_pool
