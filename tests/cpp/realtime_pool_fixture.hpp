#pragma once
// -- Tests / Real-time pool fixture: how the tests make a real-time pool, and the probe's run on one --------
// OBJECT:    what test_realtime_pool.cpp, test_worker_pool.cpp and, on macOS, test_workgroups.cpp share: the
//            pool under test (RtPool, RtTestPool), its timing, its workers' class and its caller's
//            (rt_timing, realtime_setup, rt_caller, rt_participants, start_workers); busy_counter, a unit's
//            work; HoldJob, a job whose units a worker can hold; and the per-thread probe on the pool:
//            ProbeObserver, which attaches each worker and opens its regions, run_rt_instance, one fresh
//            instance run from its block one, with RtHooks for what a test adds around the pool and
//            idle_before for the idle time between its blocks, and run_rt_instances, as many of them as the
//            windows need, each made again if the machine spoiled it.
// INVARIANT: every wait here is bounded; ProbeObserver's calls into the probe are named escapes of the
//            tests, outside what the probe measures; run_rt_instance opens its window and its region only
//            once every worker is in the block, and closes both before the block ends; no test judges an
//            instance in which a worker gave its class up.
// ENFORCED:  test: the cases that use it ("realtime pool: the probe from block one ...", "workgroups: the
//            probe ..."), which check what the probe counted, and "realtime pool: an instance ... made
//            again ...", two cases; static: the pool's calls from nonblocking functions, under
//            -Werror=function-effects.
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
// An instance that the machine spoils. A virtual machine, as GitHub's Macs are, may take a thread's core away
// for more than a tenth of a second. If it does so in the middle of a job, the real-time workers that wait
// there give their class up, and no block has them again until a front end gives it back (block_pool.hpp: a
// block that is far too late). The pool is right to do so, but the rest of that instance shows nothing, and
// whoever waits for its workers waits in vain. So the run ends at once and says so (RtRun::spoiled), and
// run_rt_instances makes the instance again, kMostSpoiled times at most: what the code does by itself, it
// does every time. (On GitHub's Mac both workers of block one had gone so, 2026-12-29. The test then waited
// for them for 5 s, and failed.)
//
// Judging the windows (run_rt_instances). macOS counts system calls and faults for the whole process, so
// another thread's can land in a window; one on the measured path recurs in its block in every fresh
// instance. The first instance in a process is reported, not judged here: it takes the faults of the code's
// first execution. (The plug-in's prepare reads the code's pages first, so its test judges them too, where
// they are counted by thread: tests/plugin/test_plugin_realtime.cpp.) The next one is judged, with up to two
// more if a window of it had a call or a fault: what counts is a block whose window had one in each of them.
//
// Two more are enough where a window is short. Where it is long, another thread that wakes at intervals is in
// some window of every instance, and on a busy machine, which makes every block longer, in most of them. So a
// test may ask for more, and beyond that instances are compared until chance alone would not have left a
// block any more (Recurring). Only a call of the measured code outlives that.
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
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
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
// HoldJob: a job whose units a worker can hold, for a set time or until the test lets it go
// ===========================================================================================================

/// A job of one cluster, driven by participant 0, of kRows row units per sample (one phase), and one plain
/// sub-block unit: the timed spin's and the rules' cases put a set time into one unit on a worker, so
/// participant 0 waits for it at a known site. The work is a fold of the unit indices into per-row
/// doubles, so the serial twin's bits check that the holds change nothing. Holds, in a job's samples
/// 0 .. hold_samples - 1: the first row unit a worker runs in the sample holds sample_hold_s (participant
/// 0 then waits for it at wait_count: a sample-scope site), and then for as long as the test has `point`
/// armed; a worker that runs the plain unit holds sub_hold_s (participant 0 waits at wait_subblock, the
/// job-scope site). main_busy_s and sub_busy_s are each unit's own work wherever it runs (participant 0's
/// step, the plain unit), for balanced blocks.
class HoldJob {
 public:
  static constexpr int kRows = 8;  ///< row units per sample
  /// The holds and the busy times (the class doc).
  struct Config {
    double sample_hold_s = 0.0;  ///< a worker's first row unit in each held sample holds this long
    int hold_samples = 0;        ///< the samples of a job, from 0, with a row unit held
    double sub_hold_s = 0.0;     ///< a worker that runs the plain unit holds it this long
    double main_busy_s = 0.0;    ///< participant 0's own work in each sample's step
    double sub_busy_s = 0.0;     ///< the plain unit's own work wherever it runs
    bdsmtest::block_pool::HoldPoint* point =
        nullptr;  ///< the held row unit passes this point too (held while it is armed)
  };

  /// A job for up to `max_participants`, its plan carved from its own arena (init() builds it).
  explicit HoldJob(int max_participants) : hz_(bdsm::pools::counter_info().hz) {
    for (int u = 0; u < kRows; ++u)
      units_[static_cast<std::size_t>(u)] = {static_cast<std::uint32_t>(u),
                                             static_cast<std::uint32_t>(u + 1)};
    tables_[0] = {bdsm::rt::ClaimScope::phase, units_};
    phases_[0] = {0, &HoldJob::row, this, bdsm::rt::PhaseRole::claims};
    cluster_[0] = {&HoldJob::step, this, kRows, 1, tables_, phases_};
    subblocks_[0] = {bdsm::rt::SubBlockKind::plain, 0, &HoldJob::sub, nullptr, this, nullptr};
    spec_ = {max_participants, cluster_, subblocks_};
    arena_ = std::make_unique<bdsm::HeapArena>(bdsm::rt::JobPlan::required_bytes(spec_));
  }
  HoldJob(const HoldJob&) = delete;
  HoldJob& operator=(const HoldJob&) = delete;

  /// The plan carved.
  Status init() { return plan_.init(*arena_, spec_); }
  /// The plan bound to `e` with policy Wait.
  template <class Wait>
  Status bind(bdsm::rt::Executor& e) {
    return plan_.bind<Wait>(e);
  }
  /// It is bound to an executor.
  [[nodiscard]] bool bound() const noexcept BDSM_NONBLOCKING { return plan_.bound(); }
  /// The holds and busy times of the next jobs (between jobs only).
  void set(const Config& c) noexcept { config_ = c; }
  /// One job of n samples at cap `participants` (nonblocking: a block function calls it).
  Status run(int n, int participants) noexcept BDSM_NONBLOCKING {
    held_in_.store(-1, std::memory_order_relaxed);
    const Status s = plan_.run(n, participants, sample_time_);
    if (s == Status::ok) sample_time_ += static_cast<std::uint64_t>(n);
    return s;
  }
  /// Row units a worker held, and plain units a worker held, since the job began counting.
  [[nodiscard]] int row_holds() const noexcept { return row_holds_.load(std::memory_order_relaxed); }
  [[nodiscard]] int sub_holds() const noexcept { return sub_holds_.load(std::memory_order_relaxed); }
  /// The rows' values, bit for bit (the twin's check).
  [[nodiscard]] std::array<std::uint64_t, kRows + 1> digest() const noexcept {
    std::array<std::uint64_t, kRows + 1> d{};
    for (int r = 0; r < kRows; ++r)
      d[static_cast<std::size_t>(r)] = std::bit_cast<std::uint64_t>(rows_[static_cast<std::size_t>(r)]);
    d[kRows] = std::bit_cast<std::uint64_t>(sub_value_);
    return d;
  }

 private:
  /// The driver's step: stage 0 is participant 0's own work and opens the row phase; stage 1 ends the
  /// sample.
  static int step(void* ctx, int sample, int stage, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& j = *static_cast<HoldJob*>(ctx);
    if (stage == 0) {
      busy_counter(j.config_.main_busy_s, j.hz_);
      j.sample_.store(sample, std::memory_order_relaxed);  // read by the units after their claims
      return 0;
    }
    return bdsm::rt::kSampleEnd;
  }
  /// One row unit: its fold, and the sample's hold on a worker (the first of its units in the sample).
  static void row(void* ctx, std::uint32_t unit, int participant) noexcept BDSM_NONBLOCKING {
    auto& j = *static_cast<HoldJob*>(ctx);
    const int sample = j.sample_.load(std::memory_order_relaxed);
    if (participant != 0 && sample < j.config_.hold_samples &&
        j.held_in_.exchange(sample, std::memory_order_relaxed) != sample) {
      busy_counter(j.config_.sample_hold_s, j.hz_);
      if (j.config_.point != nullptr) j.config_.point->pass();
      j.row_holds_.fetch_add(1, std::memory_order_relaxed);
    }
    double& r = j.rows_[unit];
    r = std::fma(r, 0.9921875, 0.0078125 * static_cast<double>(unit + 1) + 0.001953125 * sample);
  }
  /// The plain unit: its work, its hold on a worker, its fold.
  static void sub(void* ctx, int samples, int participant) noexcept BDSM_NONBLOCKING {
    auto& j = *static_cast<HoldJob*>(ctx);
    busy_counter(j.config_.sub_busy_s, j.hz_);
    if (participant != 0 && j.config_.sub_hold_s > 0.0) {
      busy_counter(j.config_.sub_hold_s, j.hz_);
      j.sub_holds_.fetch_add(1, std::memory_order_relaxed);
    }
    j.sub_value_ = std::fma(j.sub_value_, 0.75, 0.0625 * samples);
  }

  const double hz_;                                    ///< the counter's rate (busy_counter)
  Config config_{};                                    ///< the holds (between jobs)
  std::array<bdsm::rt::UnitSpec, kRows> units_{};      ///< one row each
  std::array<bdsm::rt::TableSpec, 1> tables_{};        ///< the row table
  std::array<bdsm::rt::PhaseSpec, 1> phases_{};        ///< the row phase
  std::array<bdsm::rt::ClusterSpec, 1> cluster_{};     ///< the one cluster
  std::array<bdsm::rt::SubBlockSpec, 1> subblocks_{};  ///< the plain unit
  bdsm::rt::JobSpec spec_{};                           ///< the whole job
  std::unique_ptr<bdsm::HeapArena> arena_;             ///< the plan's words
  bdsm::rt::JobPlan plan_;                             ///< the plan
  std::uint64_t sample_time_ = 0;                      ///< the job's samples so far
  std::array<double, kRows> rows_{};                   ///< each row unit's fold
  double sub_value_ = 0.0;                             ///< the plain unit's fold
  std::atomic<int> sample_{0};                         ///< the driver's sample (relaxed)
  std::atomic<int> held_in_{-1};                       ///< the sample whose row hold was taken
  std::atomic<int> row_holds_{0};                      ///< row holds made by workers
  std::atomic<int> sub_holds_{0};                      ///< plain holds made by workers
};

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
  /// A worker gave its class up, because the machine took a thread's core away in the middle of a job (the
  /// overview): the run ended there, after `blocks` blocks, and its counts say nothing.
  bool spoiled = false;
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
/// every block, this pool's only where they find none open. A run in which a worker gives its class up ends
/// with that block, spoiled (the overview). `hooks`: what the test adds around the pool; Wait: the job's
/// policy, the pool's own but for a test that has something happen in a job.
template <class Wait = bdsm::pools::TimedSpin>
RtRun run_rt_instance(int p, const RtHooks& hooks = RtHooks{}) {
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
    REQUIRE(job.bind<Wait>(pool) == Status::ok);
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
      // Who gave its class up joins no block any more: neither the next block nor a wait for it has a point.
      const auto spoiled = [&pool] { return pool.gave_up() > 0; };
      for (int b = 0; !spoiled() && (b < 48 || (b < 200 && !entered_all())); ++b) {
        if (late == 0 && !idle_before(pool, p - 1, b)) ++late;
        if (hooks.before_block) hooks.before_block(pool);
        if (pool.begin_block(static_cast<std::uint64_t>(b), p) != Status::ok) refused.fetch_add(1);
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(late == 0 ? 5 : 0);
        bool in = true;
        for (int w = 1; w < p; ++w) {
          while (!spoiled() && pool.worker_counts(w).joins < static_cast<std::uint64_t>(b) + 1) {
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
    out.spoiled = pool.gave_up() > 0;  // the last block's too; before the pool stops, which forgets it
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

/// A set of blocks: block b is bit b % 64 of word b / 64 (rt_probe.hpp's WindowCounts).
using BlockSet = std::array<std::uint64_t, 4>;

/// How many blocks are in `set`.
inline int size_of(const BlockSet& set) {
  int n = 0;
  for (const std::uint64_t word : set) n += std::popcount(word);
  return n;
}

/// Whether there is one.
inline bool any_window(const BlockSet& set) { return size_of(set) > 0; }

/// So few blocks left by chance count as none: one false alarm in a thousand judgments at most.
inline constexpr double kNoChance = 1e-3;
/// Where the comparing ends, whatever chance says [instances].
inline constexpr int kMostInstances = 40;

/// The blocks that had a call (or a fault) in every instance compared so far, and how many there would be if
/// all those calls were another thread's. Such a thread does not know which block is running. If it was in a
/// third of an instance's windows, a block is among them with chance 1/3, and among those of n instances with
/// the product of their n shares; times the number of blocks, that is what chance alone would have left. A
/// call of the measured code comes in its block every time, and is still there when chance has left nothing.
class Recurring {
 public:
  /// Nothing is compared yet: every one of the `blocks` blocks may be one of them.
  explicit Recurring(long blocks) : by_chance_(static_cast<double>(blocks)) { left_.fill(~std::uint64_t{0}); }

  /// One more instance, which had a call in the blocks `in` of its `windows` windows.
  void compare(const BlockSet& in, long windows) {
    for (std::size_t i = 0; i < left_.size(); ++i) left_[i] &= in[i];
    if (windows > 0) by_chance_ *= static_cast<double>(size_of(in)) / static_cast<double>(windows);
  }
  /// Whether a block is left.
  [[nodiscard]] bool any() const { return any_window(left_); }
  /// Whether one is left that chance alone could have left: one more instance will tell.
  [[nodiscard]] bool undecided() const { return any() && by_chance_ > kNoChance; }

 private:
  BlockSet left_{};   ///< any()'s blocks; before the first comparison all bits
  double by_chance_;  ///< how many blocks chance alone would have left
};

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

/// run_rt_instances where calls and faults are counted for the whole process: after the instance that is
/// judged at first `more` others while a block has a call or a fault in all of them, and then on, to
/// kMostInstances at most, while that may be chance.
template <class Instance>
RtRuns run_counted_by_process(Instance&& instance, int more) {
  RtRuns r;
  r.runs.push_back(instance());
  r.runs.push_back(instance());
  Recurring calls(r.fresh().window.windows), faults(r.fresh().window.windows);
  const auto compare = [&calls, &faults](const bdsmtest::rt::WindowCounts& w) {
    calls.compare(w.call_blocks, w.windows);
    faults.compare(w.fault_blocks, w.windows);
  };
  compare(r.fresh().window);
  const auto unsettled = [&](int again) {
    return again < more ? calls.any() || faults.any() : calls.undecided() || faults.undecided();
  };
  for (int again = 0; again < kMostInstances && unsettled(again); ++again) {
    r.runs.push_back(instance());
    compare(r.runs.back().window);
  }
  r.calls_recur = calls.any();
  r.faults_recur = faults.any();
  return r;
}

/// So often is an instance made again that the machine has spoiled.
inline constexpr int kMostSpoiled = 5;

/// `instance()`, made again as long as the machine spoils it (the overview). After kMostSpoiled more it comes
/// back spoiled: then it was not the machine.
template <class Instance>
RtRun unspoiled(Instance&& instance) {
  RtRun run = instance();
  for (int again = 0; run.spoiled && again < kMostSpoiled; ++again) run = instance();
  return run;
}

/// `instance()`, which runs run_rt_instance with the test's hooks and makes the test's own checks of it,
/// unless it is spoiled, run as often as this system's way of counting needs, with `more` as each of the two
/// says. None of those that it returns is spoiled, or the test has failed.
template <class Instance>
RtRuns run_rt_instances(Instance&& instance, int more = 2) {
  const auto whole = [&instance] {
    int made = 0;
    const RtRun run = unspoiled([&] {
      ++made;
      return instance();
    });
    if (made > 1) {
      WARN("a thread lost its core for so long that a worker gave its class up: "
           << made - 1 << " spoiled, another instance in its place");
    }
    CHECK_FALSE(run.spoiled);
    return run;
  };
  if (Probe::task_wide_counts()) return run_counted_by_process(whole, more);
  return run_counted_by_thread(whole, more, bdsmtest::rt::pages_moved);
}

}  // namespace bdsmtest::rt_pool
