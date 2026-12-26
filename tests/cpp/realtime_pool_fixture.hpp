#pragma once
// -- Tests / Real-time pool fixture: how the tests make a real-time pool, and the probe's run on one --------
// OBJECT:    what test_realtime_pool.cpp and, on macOS, test_workgroups.cpp share: the pool under test
//            (RtPool, RtTestPool), its timing, its workers' class and its caller's (rt_timing,
//            realtime_setup, rt_caller, rt_participants, start_workers); busy_counter, a unit's work; and
//            the per-thread probe on the pool: ProbeObserver, which attaches each worker and opens its
//            regions, run_rt_instance, one fresh instance run from its block one, with RtHooks for what a
//            test adds around the pool and idle_before for the idle time between its blocks, and
//            run_rt_instances, as many of them as the windows need.
// INVARIANT: every wait here is bounded; ProbeObserver's calls into the probe are named escapes of the
//            tests, outside what the probe measures; run_rt_instance opens its window and its region only
//            once every worker is in the block, and closes both before the block ends.
// ENFORCED:  test: the cases that use it ("realtime pool: the probe from block one ...", "workgroups: the
//            probe ..."), which check what the probe counted; static: the pool's calls from nonblocking
//            functions, under -Werror=function-effects.
// SEE:       block_pool_fixture.hpp (the pools' seams and bounds); rt_probe.hpp (the probe);
//            job_fixture.hpp (the synthetic job and its twin); test_pool.cpp (the same run on the test pool).
//
// Workers of the real-time class need a system that grants it. macOS does, to any thread; Linux only with a
// real-time limit, so there start_workers falls back to interactive ones and says so. rt_participants says
// how many participants a test may ask for: the cores, and on Linux with the class granted one fewer, since
// a pool keeps one CPU free of its SCHED_FIFO threads (block_pool.hpp's start).
//
// The probe's run (run_rt_instance). A probe thread plays the audio thread and runs blocks of the synthetic
// job from the instance's first block on: nothing has run before, so a call or a page fault that only the
// first use makes is seen too. Each block waits until every worker has joined it, then opens the macOS
// window (task-wide counters, so no worker may be parking in it) and its own region around the jobs. Every
// second block begins once every worker is parked, as after a host's idle time, so that the probe has wakes
// and parks to count; the others follow the block before at once.
//
// Judging the windows (run_rt_instances). macOS counts system calls and faults for the whole process, so
// another thread's can land in a window; one on the measured path recurs in its block in every fresh
// instance. The first instance in a process is reported, not judged here: it takes the faults of the code's
// first execution. (The plug-in's prepare reads the code's pages first, so its test judges them too, where
// they are counted by thread: tests/plugin/test_plugin_realtime.cpp.) The next one is judged, with up to two
// more if a window of it had a call or a fault: what counts is a block whose window had one in each of them.
// (Two are enough where a window is short. Where it is long, another thread that wakes at intervals is in
// some window of every instance, and a test asks for more of them, begun at different moments.)
//
// Linux counts by thread, but a fault may still be the kernel's, which moves pages of memory now and then
// (rt_probe.hpp). So an instance with a fault, during which the kernel has moved some, is not judged: a fresh
// one is run in its place, up to `more` times. A fault of the measured code comes again in each of them, and
// the last is judged whatever the kernel did.
//
// Not here: the cases; the pools' own fixture (block_pool_fixture.hpp).
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "block_pool_fixture.hpp"
#include "job_fixture.hpp"
#include "rt_probe.hpp"
#include "run_guard.hpp"

namespace bdsmtest::rt_pool {

using bdsm::Status;
using bdsm::pools::CallerClass;
using bdsm::pools::PoolTiming;
using bdsm::pools::ThreadClass;
using bdsm::pools::WorkerSetup;

// ===========================================================================================================
// The pool under test, its workers and its caller
// ===========================================================================================================

/// The production real-time pool, and the same with the tests' hold and fault points.
using RtPool = bdsm::pools::RealtimePool<bdsm::pools::TimedSpin>;
using RtTestPool = bdsm::pools::RealtimePool<bdsm::pools::TimedSpin, bdsmtest::block_pool::TestHolds>;

/// A bound on a worker's arrival or park (a margin: a pass never waits it out).
inline constexpr double kBoundS = 2.0;

/// A pool's timing in these tests: no rest (rest_after 60 s) for the cases that hold workers or pace
/// their blocks, and under ThreadSanitizer a 1 s spin cap, so that a caller the sanitizer slows does not
/// send its workers into early parks between jobs.
inline PoolTiming rt_timing(bool rests = false) {
  PoolTiming t;
  if (!rests) t.rest_after_s = 60.0;
  if (bdsmtest::block_pool::kTsan) t.spin_cap_s = 1.0;
  return t;
}

/// The real-time setup at a pending period of `period_s` (max_block / the sample rate).
inline WorkerSetup realtime_setup(double period_s = 1156.0 / 48000.0) {
  WorkerSetup s;
  s.cls = ThreadClass::realtime;
  s.period_s = period_s;
  return s;
}

/// A real-time caller's class (block_pool_fixture.hpp's realtime_caller) at a period of 128 samples at
/// 48 kHz, priority 1 on Linux.
inline CallerClass rt_caller() { return bdsmtest::block_pool::realtime_caller(128.0 / 48000.0, 1); }

/// The participants, `most` at most, of a pool whose workers these cases make real time where they can: the
/// cores, on a Mac never more than any program of ours may have (run_guard.hpp), and on Linux with the class
/// granted one fewer (block_pool.hpp's start: one CPU stays free of the pool's SCHED_FIFO threads, the
/// caller's among them).
inline int rt_participants(int most) {
  const int p = std::min({most, bdsmtest::block_pool::max_spin_p(), kMostRealtimeThreads});
  return bdsmtest::block_pool::realtime_granted()
             ? std::min(p, bdsmtest::block_pool::most_realtime_workers() + 1)
             : p;
}

/// Starts `workers` workers on `pool`, of the real-time class where the system grants it (pending, then
/// given rt_caller()'s class), else interactive (the test mode realtime-normal): ok and whether they are
/// real time.
template <class Pool>
bool start_workers(Pool& pool, int workers, bool& realtime) {
  realtime = false;
  if (pool.start(realtime_setup(), workers) == Status::ok) {
    if (workers == 0) return true;
    if (pool.apply_caller_class(rt_caller()) == Status::ok) {
      realtime = true;
      return pool.ready_workers() == workers;
    }
  }
  REQUIRE((pool.class_unmatched() || pool.workers() == 0));  // refused: the class could not be matched
  return pool.start(WorkerSetup{}, workers) == Status::ok && pool.ready_workers() == workers;
}

/// Busy on the calling thread until `seconds` of the counter have passed (a unit's own work in the
/// tests' jobs): nonblocking, so a job function may call it. `hz` is the counter's rate.
inline void busy_counter(double seconds, double hz) noexcept BDSM_NONBLOCKING {
  if (seconds <= 0.0 || hz <= 0.0) return;
  const std::uint64_t until = bdsm::pools::counter_now() + static_cast<std::uint64_t>(seconds * hz);
  while (bdsm::pools::counter_now() < until) bdsm::rt::cpu_relax();
}

// ===========================================================================================================
// The probe on the pool
// ===========================================================================================================

using bdsmtest::rt::Probe;
using bdsmtest::rt::ThreadCounts;

/// The pool's observer as the probe's adapter (rt_probe.hpp): each worker attaches at its start, opens
/// one region per block it joins, and notes its park; the caller's wake is noted inside the pool's
/// escape. The probe's calls are not nonblocking (a region's own reads are system calls on Linux), so
/// each is made in an escape of the tests, under RealtimeOff, as test_pool.hpp's workers make them in a
/// loop RealtimeSanitizer does not police.
class ProbeObserver final : public bdsm::pools::PoolObserver {
 public:
  /// Workers attach to `probe`.
  explicit ProbeObserver(Probe& probe) noexcept : probe_(probe) {}
  /// Whether worker w attached.
  [[nodiscard]] bool attached(int w) const noexcept { return attached_[slot(w)].load(); }

  void attach(int participant) noexcept override {
    attached_[slot(participant)].store(probe_.attach(participant));
  }
  void region_open(int participant, const bdsm::pools::BlockInfo& b) noexcept BDSM_NONBLOCKING override {
    open(slot(participant), b.id);
  }
  void region_close(int participant, const bdsm::pools::BlockInfo& /*b*/) noexcept BDSM_NONBLOCKING override {
    close(slot(participant));
  }
  void note_park(int /*participant*/, std::uint64_t block_id) noexcept BDSM_NONBLOCKING override {
    park(block_id);
  }
  void note_wake(std::uint64_t block_id) noexcept BDSM_NONBLOCKING override { wake(block_id); }

 private:
  /// The row of participant w.
  static std::size_t slot(int w) noexcept BDSM_NONBLOCKING {
    return static_cast<std::size_t>(std::clamp(w, 0, 15));
  }
  BDSM_POOLS_ESCAPE_BEGIN
  /// The probe's region for worker w's block (an escape of the tests).
  void open(std::size_t w, std::uint64_t id) noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    regions_[w].emplace(static_cast<long>(id));
  }
  /// Its end.
  void close(std::size_t w) noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    regions_[w].reset();
  }
  /// The shim's park and wake.
  static void park(std::uint64_t id) noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    Probe::note_park(static_cast<long>(id));
  }
  static void wake(std::uint64_t id) noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    Probe::note_wake(static_cast<long>(id));
  }
  BDSM_POOLS_ESCAPE_END

  Probe& probe_;                                          ///< the probe
  std::array<std::optional<Probe::Region>, 16> regions_;  ///< each worker's open region
  std::array<std::atomic<bool>, 16> attached_{};          ///< each worker attached
};

/// The idle time between two of a host's callbacks, before block `b` of a probe's run: before every second
/// block the caller waits until each of the `workers` has parked since the block before, 5 s at most (false:
/// one has not). The blocks between follow at once.
///
/// Without it there may be no park to count. A worker parks only if it finds no block open on its way back to
/// the word, and in 48 blocks that all follow at once it need never find that, least of all on Linux, where
/// it polls the word for 4 us before it parks. (With that poll put into macOS's pool, each worker parked once
/// in 48 blocks, after the last, or not at all if the pool's stop came first; on CI's Linux one had not
/// parked, 2026-12-23.)
template <class Pool>
bool idle_before(const Pool& pool, int workers, int b) {
  return b % 2 != 0 || bdsmtest::block_pool::wait_until(
                           [&] { return bdsmtest::block_pool::all_parked(pool, workers); }, 5.0);
}

/// One instance's counts (as test_pool.cpp's RtRun).
struct RtRun {
  std::vector<ThreadCounts> threads;
  std::vector<std::string> text;
  bdsmtest::rt::WindowCounts window;
  std::vector<std::int64_t> units;
  std::vector<std::uint64_t> entered;
  int blocks = 0, refused = 0;
  /// Waits for a worker, to park before a block or to join it, that ran out after 5 s. After the first the
  /// run has failed and no later block waits: 200 such waits would outlast ctest's TIMEOUT.
  int late = 0;
  bool identical = false;
  std::uint64_t moved = 0;  ///< pages that the kernel moved or took back while it ran (rt::pages_moved)

  /// The page faults of all its threads, where they are counted by thread (Linux); else 0.
  [[nodiscard]] long faults() const noexcept {
    long all = 0;
    for (const ThreadCounts& t : threads) all += std::max(t.faults, 0L);
    return all;
  }
};

/// What a test adds around run_rt_instance's pool; each may be empty.
struct RtHooks {
  /// The observer the pool is given, around the probe's own (which it must call on).
  std::function<bdsm::pools::PoolObserver*(bdsm::pools::PoolObserver*)> observer;
  std::function<void(RtPool&)> before_start;  ///< before the workers start (its workgroups)
  std::function<void(RtPool&)> before_block;  ///< on the caller, before each begin_block (its stamps)
};

/// One fresh instance of the real-time pool, the probe and the synthetic job at P participants, run from
/// its block one by a probe thread as test_pool.cpp's run_rt_instance runs the test pool: each block waits
/// for every worker to join it, then opens the macOS window and its region around the jobs. Unlike there,
/// every second block begins after an idle time (idle_before): the test pool's workers note a park after
/// every block, this pool's only where they find none open. `hooks`: what the test adds around the pool.
inline RtRun run_rt_instance(int p, const RtHooks& hooks = RtHooks{}) {
  RtRun out;
  Probe probe;
#if defined(__linux__)
  if (Probe::exact_syscalls()) REQUIRE(probe.supervisor_running());
#endif
  {
    ProbeObserver obs(probe);
    RtPool pool(p, rt_timing());  // after the probe; joined before it ends
    pool.set_observer(hooks.observer ? hooks.observer(&obs) : &obs);
    if (hooks.before_start) hooks.before_start(pool);
    bool realtime = false;
    REQUIRE(start_workers(pool, p - 1, realtime));
    for (int w = 1; w < p; ++w) REQUIRE(obs.attached(w));
    const bdsmtest::job::Shape shape{3, true, true, p};
    bdsmtest::job::SynthJob job(shape);
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<bdsm::pools::TimedSpin>(pool) == Status::ok);
    std::vector<int> lengths;
    lengths.reserve(3 * 200);
    std::atomic<int> refused{0};
    int blocks = 0, late = 0;
    // The workers park before block one, past their wait's start (system calls a window would count).
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    REQUIRE(probe.spawn(0, [&] {
      std::mt19937_64 rng(0x5EED0000U + static_cast<std::uint64_t>(p));
      auto entered_all = [&] {
        for (int w = 1; w < p; ++w) {
          if (pool.worker_counts(w).jobs == 0) return false;
        }
        return true;
      };
      for (int b = 0; b < 48 || (b < 200 && !entered_all()); ++b) {
        if (late == 0 && !idle_before(pool, p - 1, b)) ++late;
        if (hooks.before_block) hooks.before_block(pool);
        if (pool.begin_block(static_cast<std::uint64_t>(b), p) != Status::ok) refused.fetch_add(1);
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(late == 0 ? 5 : 0);
        bool in = true;
        for (int w = 1; w < p; ++w) {
          while (pool.worker_counts(w).joins < static_cast<std::uint64_t>(b) + 1) {
            if (std::chrono::steady_clock::now() > until) {
              in = false;
              break;
            }
            bdsm::rt::cpu_relax();
          }
        }
        if (!in) ++late;
        probe.begin_window();
        {
          Probe::Region region(b);
          for (int j = 0; j < 3; ++j) {
            const int n = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(job.left_in_tick()));
            if (job.run(n, p) != Status::ok) refused.fetch_add(1);
            lengths.push_back(n);
          }
        }
        probe.end_window(b);
        pool.end_block();
        blocks = b + 1;
      }
    }));
    probe.join_all();
    out.blocks = blocks;
    out.refused = refused.load();
    out.late = late;
    bdsmtest::job::Twin twin(shape);
    for (const int n : lengths) twin.run(n);
    out.identical = job.digest() == twin.job.digest();
    for (int q = 0; q < p; ++q) {
      out.units.push_back(job.units_run(q));
      out.entered.push_back(q == 0 ? 0 : pool.worker_counts(q).jobs);
    }
  }
  for (int q = 0; q < p; ++q) {
    out.threads.push_back(probe.counts(q));
    out.text.push_back(probe.describe(q));
  }
  out.window = probe.window();
  return out;
}

inline bool any_window(const std::array<std::uint64_t, 4>& set) {
  return (set[0] | set[1] | set[2] | set[3]) != 0;
}

/// The instances of one probe case, and what their windows say together (the overview: judging them).
struct RtRuns {
  std::vector<RtRun> runs;   ///< the first, reported; the next, judged; then, on macOS, those it is compared
                             ///< with, and on Linux those that took its place
  std::size_t judged = 1;    ///< which of them is judged
  bool calls_recur = true;   ///< a block had a system call in its window in every instance after the first
  bool faults_recur = true;  ///< or a page fault (both true on Linux, where every count is the thread's own)

  /// The instance judged.
  [[nodiscard]] const RtRun& fresh() const { return runs[judged]; }
};

/// `instance()` run once more, and what the kernel did to the memory meanwhile, by `pages_moved()`'s books.
template <class Instance, class PagesMoved>
void run_one(RtRuns& r, Instance&& instance, PagesMoved&& pages_moved) {
  const std::uint64_t before = pages_moved();
  r.runs.push_back(instance());
  r.runs.back().moved = pages_moved() - before;
}

/// run_rt_instances where faults are counted by thread: an instance whose faults may be the kernel's gives
/// its place to a fresh one, at most `more` times (the overview: judging them).
template <class Instance, class PagesMoved>
RtRuns run_counted_by_thread(Instance&& instance, int more, PagesMoved&& pages_moved) {
  RtRuns r;
  run_one(r, instance, pages_moved);
  run_one(r, instance, pages_moved);
  for (int again = 0; again < more && r.fresh().faults() > 0 && r.fresh().moved > 0; ++again) {
    run_one(r, instance, pages_moved);
    ++r.judged;
  }
  return r;
}

/// `instance()`, which runs run_rt_instance with the test's hooks and makes the test's own checks of it, run
/// as often as the counts need: after the one that is judged at first at most `more` times.
template <class Instance>
RtRuns run_rt_instances(Instance&& instance, int more = 2) {
  if (!Probe::task_wide_counts()) return run_counted_by_thread(instance, more, bdsmtest::rt::pages_moved);
  RtRuns r;
  r.runs.push_back(instance());
  r.runs.push_back(instance());
  std::array<std::uint64_t, 4> calls = r.fresh().window.call_blocks;
  std::array<std::uint64_t, 4> faults = r.fresh().window.fault_blocks;
  for (int again = 0; again < more && (any_window(calls) || any_window(faults)); ++again) {
    r.runs.push_back(instance());
    const bdsmtest::rt::WindowCounts& w = r.runs.back().window;
    for (std::size_t i = 0; i < calls.size(); ++i) {
      calls[i] &= w.call_blocks[i];
      faults[i] &= w.fault_blocks[i];
    }
  }
  r.calls_recur = any_window(calls);
  r.faults_recur = any_window(faults);
  return r;
}

}  // namespace bdsmtest::rt_pool
