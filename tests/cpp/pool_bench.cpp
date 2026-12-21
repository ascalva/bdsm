// -- Tests / pm_pool_bench: the block pool's report-only numbers, in interleaved rounds ---------------------
// OBJECT:    pm_pool_bench, a tool that times BlockPool<SpinWait> and OfflinePool (block_pool.hpp) on this
//            machine and prints, per pool and worker count, the minimum and the median of: start() and
//            stop(); begin_block's cost on the caller when it wakes parked workers, and in back-to-back
//            blocks with and without its notify_all; how long after begin_block began the first and the
//            last worker enter the block's job; the offline pool's
//            second wake (run()'s rejoin), on the caller and until its workers enter the job it wakes
//            them for; and, in back-to-back blocks, the rest rule's rests per second and the share of
//            the workers' blocks they cost. "--smoke" runs one tiny round (ctest's pool_bench_smoke).
// INVARIANT: it reports and judges nothing: it exits 0 after its rounds (1 for a bad argument, 2 if a pool
//            refuses to start); every wait it makes for a worker is bounded, so a worker that never
//            comes is counted as missing, never waited for; each round runs every configuration once,
//            in the same order, and its 1-minute load is printed with it.
// ENFORCED:  test: ctest's pool_bench_smoke runs "--smoke" in every C++ test run (in the tsan label: it
//            makes threads), so the tool keeps building and running in every configuration; static: its
//            job functions are PM_NONBLOCKING and compile under -Werror=function-effects, their clock
//            read the one escape of the tool's own (stamp_ns); review: the numbers are report-only.
// SEE:       pools/include/pm/pools/block_pool.hpp (the pools: the wake, the rejoin bit, the rest rule);
//            the P6 plan's P6.1 "Benchmarks" (report-only at normal load) and "Measurements on a quiet
//            machine" (interleaved rounds, minimum and median, each round's load); PROGRESS.md's P6.1
//            entry (the numbers measured); tests/cpp/pool_facts.cpp (the facts tool beside it).
//
// What is measured, and why. A block pool costs the audio thread three things the job code does not
// show: making and stopping its workers (off the audio thread, at prepare and release), waking them at
// a block's start (begin_block's one notify_all, made only if a worker counted itself as a sleeper),
// and, in an offline pool, a second wake per block for workers that parked between jobs. The rest rule
// (a worker that has not blocked for 100 ms sits a block out) costs back-to-back blocks some of their
// workers. None of these is a number of record before the pools' own measurement session (the P6
// plan's P6.7); here they are measured at the machine's normal load, so that a later change can be
// compared with them.
//
// A wake, and a system call. begin_block calls notify_all when the sleeper count is above 0, which
// covers a worker in its wait and one that has just counted itself and will find the block open
// without waiting (the fence pairing lets both happen). The library makes the system call
// (__ulock_wake on macOS, FUTEX_WAKE on Linux) only if a thread is in the wait: it counts its waiters.
// So begin_block costs a system call when its workers have parked (idle time between blocks, the usual
// case) and almost nothing in back-to-back blocks, where its workers are between two blocks; the
// report keeps the two apart.
//
// The measurements, per pool (BlockPool<SpinWait>, OfflinePool) and worker count W (participants W + 1;
// the spin pool only where W + 1 fits the usable CPUs, where a pure spin cannot stall):
//
//   name         what one sample is                                            blocks per round
//   lifecycle    start(W workers), and stop() after three blocks and a park    --cycles pools
//   wake         a block after every worker has parked: begin_block's time,    --blocks
//                then each worker's entry into the block's one job, from the
//                moment begin_block began
//   rejoin       OfflinePool: a block's second job after every worker has      --blocks / 2
//                parked early (its 2 ms spin passed): run() until fn starts
//                on the caller, and each worker's entry into that job
//   back to back blocks of 500 us, each begun as the last ends, for --seconds:     as many as fit
//                begin_block's time with and without notify_all; rests
//                per second per worker; the workers' blocks lost to rests
//
// The clock. Every time is std::chrono::steady_clock's (mach_absolute_time on macOS, the vDSO's
// CLOCK_MONOTONIC on Linux: no system call), in microseconds. A worker stamps its entry into a job
// inside the job function, so "the last worker in the job" includes the wake, its trip out of the
// kernel's wait, its read of the block's facts and its first look at the job's slots.
//
// Interleaved rounds. Load on a shared machine drifts. Each round runs every configuration once, in
// one fixed order, so that a drift moves every configuration alike; the report gives each number's
// minimum and median over all rounds, with the range of the rounds' own medians, and each round's
// 1-minute load. --csv writes every sample.
//
// Not here: the job code's own cost (P3's benchmarks); the real-time pool's timed spin and its records
// (the P6 plan's P6.2); workgroups (P6.3); numbers of record (P6.7's session).

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdlib.h>  // getloadavg (BSD and glibc)
#include <string>
#include <thread>
#include <vector>

#include "pm/config.hpp"
#include "pm/pools/block_pool.hpp"
#include "pm/pools/escape.hpp"
#include "pm/pools/thread_class.hpp"
#include "pm/pools/topology.hpp"
#include "pm/rt/executor.hpp"
#include "pm/rt/job.hpp"
#include "pm/rt/sync.hpp"

namespace {

using pm::Status;
using pm::pools::OfflinePool;
using SpinPool = pm::pools::BlockPool<pm::rt::SpinWait>;

// ===========================================================================================================
// The clock, and the jobs the measurements run
// ===========================================================================================================

PM_POOLS_ESCAPE_BEGIN
/// Nanoseconds on the steady clock. Nonblocking in fact (the commpage on macOS, the vDSO on Linux), but
/// not declared so by the standard library, so the job functions call it through this escape of the
/// tool's own (escape.hpp), with RealtimeSanitizer off for its body.
std::int64_t stamp_ns() noexcept PM_NONBLOCKING {
  [[maybe_unused]] const pm::pools::RealtimeOff off{};
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
PM_POOLS_ESCAPE_END

/// The most participants a measurement uses (a pool's own bound).
constexpr int kMaxP = pm::rt::JobPlan::kMaxParticipants;

/// One job's arrivals: each participant stamps its entry into the job function; participant 0 then waits,
/// for at most limit_ns, until `expect` workers have arrived. Cleared by the tool's thread between jobs,
/// after quiesce() (no worker is in the function then).
struct Arrivals {
  std::array<std::atomic<std::int64_t>, kMaxP> at{};  ///< participant p's entry, steady ns; 0: not entered
  std::atomic<int> arrived{0};                        ///< workers that entered
  int expect = 0;                                     ///< workers participant 0 waits for (0: none)
  std::int64_t limit_ns = 0;                          ///< the longest participant 0 waits

  /// Nothing arrived; participant 0 will wait for `workers`, at most `limit` ns.
  void clear(int workers, std::int64_t limit) noexcept {
    for (auto& a : at) a.store(0, std::memory_order_relaxed);
    arrived.store(0, std::memory_order_relaxed);
    expect = workers;
    limit_ns = limit;
  }
};

/// Arrivals' job function: the stamp first (it is the measurement), then a worker counts itself, and
/// participant 0 waits for the workers expected or for its limit (atomic loads and the clock only).
void arrival_fn(const pm::rt::JobCall& call) noexcept PM_NONBLOCKING {
  const std::int64_t now = stamp_ns();
  auto* a = static_cast<Arrivals*>(call.ctx);
  a->at[static_cast<std::size_t>(call.participant)].store(now, std::memory_order_relaxed);
  if (call.participant != 0) {
    a->arrived.fetch_add(1, std::memory_order_release);
    return;
  }
  while (a->arrived.load(std::memory_order_acquire) < a->expect && stamp_ns() - now < a->limit_ns) {
    pm::rt::cpu_relax();
  }
}

/// A job that does nothing: the back-to-back blocks' job, so that every block publishes one.
void nop_fn(const pm::rt::JobCall& /*call*/) noexcept PM_NONBLOCKING {}

// ===========================================================================================================
// Settings, samples and the report
// ===========================================================================================================

/// How a run measures (the command line's).
struct Settings {
  int rounds = 7;                     ///< interleaved rounds
  int cycles = 20;                    ///< pools started and stopped per configuration and round
  int blocks = 200;                   ///< wake blocks per configuration and round (rejoin: half)
  double seconds = 2.0;               ///< back-to-back time per configuration and round
  std::vector<int> workers{1, 3, 7};  ///< the worker counts W (participants W + 1)
  const char* csv = nullptr;          ///< every sample to this file (null: none)
  bool smoke = false;                 ///< one tiny round (ctest)
};

// A sanitized build (clang's spelling, then GCC's), which runs several times slower.
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define PM_POOL_BENCH_SANITIZED 1
#endif
#endif
#if (defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)) && !defined(PM_POOL_BENCH_SANITIZED)
#define PM_POOL_BENCH_SANITIZED 1
#endif
#if defined(PM_POOL_BENCH_SANITIZED) || !defined(NDEBUG)
/// A sanitizer or a debug build: every wait for a worker is bounded kSlow times longer.
constexpr double kSlow = 5.0;
#else
constexpr double kSlow = 1.0;  ///< an optimized build without a sanitizer
#endif
/// The bounds of every wait for a worker: long enough for a loaded machine, short enough that a worker
/// that never comes costs little. Every worker parked between blocks, in seconds:
constexpr double kParkLimitS = 0.05 * kSlow;
/// Every worker in a job (participant 0's wait), in nanoseconds.
constexpr auto kArrivalLimitNs = static_cast<std::int64_t>(50e6 * kSlow);
/// After a worker's phase reads "parked", the time it is given to enter the kernel's wait, which no
/// report shows (block_pool.hpp's WorkerPhase::parked).
constexpr auto kSettle = std::chrono::microseconds(200);

/// One measured quantity of one configuration: its samples by round.
struct Series {
  std::string metric;                       ///< what (the report's row group)
  std::string config;                       ///< which pool and W
  std::vector<std::vector<double>> rounds;  ///< the samples of each round
};

/// An event counted, not timed: a block that could not be timed cleanly (a worker not parked in time on
/// a loaded machine), or a worker that missed a job.
struct Count {
  std::string what;    ///< the event
  std::string config;  ///< which pool and W
  int n = 0;           ///< how many times, over every round
};

/// Every series and count, in the order they were first added (the report's order), and the rounds'
/// loads.
class Report {
 public:
  /// One more `what` for `config`.
  void count(const std::string& what, const std::string& config) {
    for (Count& c : counts_) {
      if (c.what == what && c.config == config) {
        ++c.n;
        return;
      }
    }
    counts_.push_back(Count{what, config, 1});
  }
  /// A sample of `metric` for `config` in round `round` (0 ..).
  void add(const std::string& metric, const std::string& config, int round, double value) {
    Series& s = find(metric, config);
    if (s.rounds.size() <= static_cast<std::size_t>(round))
      s.rounds.resize(static_cast<std::size_t>(round) + 1);
    s.rounds[static_cast<std::size_t>(round)].push_back(value);
  }
  /// The 1-minute load at round `round`'s start.
  void set_load(int round, double load) {
    if (loads_.size() <= static_cast<std::size_t>(round)) loads_.resize(static_cast<std::size_t>(round) + 1);
    loads_[static_cast<std::size_t>(round)] = load;
  }
  /// The report: per metric, per configuration, the samples' count, minimum and median over every round,
  /// and the range of the rounds' medians.
  void print() const {
    std::printf("1-minute load at each round's start:");
    for (std::size_t r = 0; r < loads_.size(); ++r) std::printf(" r%zu %.2f", r + 1, loads_[r]);
    std::printf("\n");
    std::string last;
    for (const Series& s : series_) {
      if (s.metric != last) {
        std::printf("\n%s\n  %-34s %7s %12s %12s   %s\n", s.metric.c_str(), "configuration", "n", "min",
                    "median", "the rounds' medians");
        last = s.metric;
      }
      std::vector<double> all;
      std::vector<double> medians;
      for (const auto& r : s.rounds) {
        all.insert(all.end(), r.begin(), r.end());
        if (!r.empty()) medians.push_back(median(r));
      }
      if (all.empty()) continue;
      const auto [lo, hi] = std::minmax_element(medians.begin(), medians.end());
      std::printf("  %-34s %7zu %12.3f %12.3f   %.3f - %.3f\n", s.config.c_str(), all.size(),
                  *std::min_element(all.begin(), all.end()), median(all), *lo, *hi);
    }
    std::printf("\nCounted, not timed (over every round):%s\n", counts_.empty() ? " none" : "");
    for (const Count& c : counts_) std::printf("  %s, %s: %d\n", c.what.c_str(), c.config.c_str(), c.n);
  }
  /// Every sample, one line each: round, metric, configuration, value. False if the file cannot be
  /// written.
  bool write_csv(const char* path) const {
    std::FILE* f = std::fopen(path, "w");
    if (f == nullptr) return false;
    std::fprintf(f, "round,metric,configuration,value\n");
    for (const Series& s : series_) {
      for (std::size_t r = 0; r < s.rounds.size(); ++r) {
        for (const double v : s.rounds[r]) {
          std::fprintf(f, "%zu,\"%s\",\"%s\",%.6f\n", r + 1, s.metric.c_str(), s.config.c_str(), v);
        }
      }
    }
    return std::fclose(f) == 0;
  }

 private:
  /// The series of `metric` and `config`, made if new.
  Series& find(const std::string& metric, const std::string& config) {
    for (Series& s : series_) {
      if (s.metric == metric && s.config == config) return s;
    }
    series_.push_back(Series{metric, config, {}});
    return series_.back();
  }
  /// The median (the mean of the two middle values for an even count). `v` is not empty.
  static double median(std::vector<double> v) {
    const std::size_t n = v.size();
    std::sort(v.begin(), v.end());
    return n % 2 == 1 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
  }
  std::vector<Series> series_;  ///< every series, in the order first added
  std::vector<Count> counts_;   ///< every count, in the order first added
  std::vector<double> loads_;   ///< each round's 1-minute load (-1: unknown)
};

// ===========================================================================================================
// Helpers on a pool
// ===========================================================================================================

/// Microseconds between two steady-clock stamps.
double us(std::int64_t from_ns, std::int64_t to_ns) { return 1e-3 * static_cast<double>(to_ns - from_ns); }

/// Every worker 1 .. workers parked (its phase, and the sleeper count holds them all), within `limit_s`;
/// then kSettle, so that each has entered its wait. False if they did not all park in time.
template <class Pool>
bool wait_parked(const Pool& pool, int workers, double limit_s) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(limit_s);
  auto all = [&pool, workers] {
    for (int w = 1; w <= workers; ++w) {
      if (pool.phase(w) != pm::pools::WorkerPhase::parked) return false;
    }
    return pool.sleepers() >= static_cast<std::uint32_t>(workers);
  };
  while (!all()) {
    if (std::chrono::steady_clock::now() > until) return false;
    std::this_thread::sleep_for(std::chrono::microseconds(20));
  }
  std::this_thread::sleep_for(kSettle);
  return true;
}

/// Each worker's entry into the job `a` recorded, relative to `from_ns`: the first and the last in
/// microseconds; false if a worker never entered.
bool first_and_last(const Arrivals& a, int workers, std::int64_t from_ns, double& first, double& last) {
  std::int64_t lo = 0;
  std::int64_t hi = 0;
  for (int w = 1; w <= workers; ++w) {
    const std::int64_t t = a.at[static_cast<std::size_t>(w)].load(std::memory_order_relaxed);
    if (t == 0) return false;
    lo = w == 1 ? t : std::min(lo, t);
    hi = w == 1 ? t : std::max(hi, t);
  }
  first = us(from_ns, lo);
  last = us(from_ns, hi);
  return true;
}

/// A pool's name in the report.
template <class Pool>
const char* pool_name() {
  return Pool::kParking ? "OfflinePool" : "BlockPool<SpinWait>";
}
/// A configuration's label: the pool and its workers.
template <class Pool>
std::string config(int workers) {
  return std::string(pool_name<Pool>()) + ", W = " + std::to_string(workers);
}

// ===========================================================================================================
// The measurements (each one configuration, one round)
// ===========================================================================================================

/// start() and stop(), `cycles` times: a fresh pool each time; three blocks between (every worker joins
/// one and parks after it, as between a front end's prepare and release); stop() once all have parked.
/// False if a pool refused to start.
template <class Pool>
bool lifecycle(int workers, int cycles, int round, Report& report) {
  const std::string c = config<Pool>(workers);
  Arrivals a;
  for (int k = 0; k < cycles; ++k) {
    auto pool = std::make_unique<Pool>(workers + 1);
    const std::int64_t t0 = stamp_ns();
    const Status started = pool->start(pm::pools::WorkerSetup{}, workers);
    const std::int64_t t1 = stamp_ns();
    if (started != Status::ok) return false;
    for (std::uint64_t b = 0; b < 3; ++b) {
      if (pool->begin_block(b, workers + 1) != Status::ok) continue;
      a.clear(workers, kArrivalLimitNs);
      (void)pool->run(pm::rt::Job{&arrival_fn, &a}, workers + 1);
      pool->end_block();
      pool->quiesce();
    }
    if (!wait_parked(*pool, workers, kParkLimitS)) report.count("stop() before every worker parked", c);
    const std::int64_t t2 = stamp_ns();
    pool->stop();
    const std::int64_t t3 = stamp_ns();
    report.add("start(W workers), us", c, round, us(t0, t1));
    report.add("stop() of W parked workers, us", c, round, us(t2, t3));
  }
  return true;
}

/// The wake per block, `blocks` times on one pool: wait until every worker has parked; begin_block
/// (timed), one job at P = W + 1 whose participant 0 waits for every worker; the block's end. A block
/// whose workers had all parked makes one wake (its statistics say so); its begin_block's time is the
/// caller's cost of a wake, and its workers' entries into the job, from begin_block's start, the time
/// the wake takes to bring them in. False if the pool refused to start.
template <class Pool>
bool wake(int workers, int blocks, int round, Report& report) {
  const std::string c = config<Pool>(workers);
  auto pool = std::make_unique<Pool>(workers + 1);
  if (pool->start(pm::pools::WorkerSetup{}, workers) != Status::ok) return false;
  Arrivals a;
  for (int b = 0; b < blocks; ++b) {
    const bool parked = wait_parked(*pool, workers, kParkLimitS);
    a.clear(workers, kArrivalLimitNs);
    const std::int64_t t0 = stamp_ns();
    const Status begun = pool->begin_block(static_cast<std::uint64_t>(b), workers + 1);
    const std::int64_t t1 = stamp_ns();
    if (begun != Status::ok) continue;
    (void)pool->run(pm::rt::Job{&arrival_fn, &a}, workers + 1);
    pool->end_block();
    pool->quiesce();  // every worker out of fn: `a` is final
    const int wakes = pool->last_block().wakes;
    if (!parked || wakes != 1) {
      // A worker had not parked (a loaded machine): no clean wake to time. Counted, not timed.
      report.count("wake blocks not timed (a worker not parked in time, or no wake)", c);
      continue;
    }
    report.add("begin_block with a wake (every worker parked), us", c, round, us(t0, t1));
    double first = 0;
    double last = 0;
    if (first_and_last(a, workers, t0, first, last)) {
      report.add("the first worker in the job, from begin_block's start, us", c, round, first);
      report.add("the last worker in the job, from begin_block's start, us", c, round, last);
    } else {
      report.count("wake blocks with a worker that missed the job (its 50 ms)", c);
    }
  }
  pool->stop();
  return true;
}

/// The offline pool's second wake, `blocks` times: in each block, a first job that every worker joins;
/// then a wait until every worker has passed its 2 ms spin and parked early; then a second job, for which
/// run() sets the rejoin bit and wakes them (the block's second wake). Timed: each run() from its call
/// until fn starts on the caller (the first job's makes no wake: the comparison), and each worker's entry
/// into the second job from that run()'s call. False if the pool refused to start.
bool rejoin(int workers, int blocks, int round, Report& report) {
  const std::string c = config<OfflinePool>(workers);
  auto pool = std::make_unique<OfflinePool>(workers + 1);
  if (pool->start(pm::pools::WorkerSetup{}, workers) != Status::ok) return false;
  Arrivals first_job;
  Arrivals second_job;
  for (int b = 0; b < blocks; ++b) {
    (void)wait_parked(*pool, workers, kParkLimitS);
    if (pool->begin_block(static_cast<std::uint64_t>(b), workers + 1) != Status::ok) continue;
    first_job.clear(workers, kArrivalLimitNs);
    const std::int64_t t0 = stamp_ns();
    (void)pool->run(pm::rt::Job{&arrival_fn, &first_job}, workers + 1);
    // Every worker out of its spin (2 ms) and into an early park, then given time to enter the wait.
    const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(kParkLimitS);
    bool early = true;
    while (pool->early_parked() < static_cast<std::uint32_t>(workers)) {
      if (std::chrono::steady_clock::now() > until) {
        early = false;
        break;
      }
      std::this_thread::sleep_for(std::chrono::microseconds(20));
    }
    std::this_thread::sleep_for(kSettle);
    second_job.clear(workers, kArrivalLimitNs);
    const std::int64_t t2 = stamp_ns();
    (void)pool->run(pm::rt::Job{&arrival_fn, &second_job}, workers + 1);
    pool->end_block();
    pool->quiesce();
    const std::int64_t entered0 = first_job.at[0].load(std::memory_order_relaxed);
    if (entered0 != 0)
      report.add("run() without a wake (the block's first job), until fn, us", c, round, us(t0, entered0));
    if (!early || pool->last_block().wakes != 2) {
      report.count("rejoin blocks not timed (a worker not parked early in time, or no second wake)", c);
      continue;
    }
    report.add("run() with the rejoin wake (the second job), until fn, us", c, round,
               us(t2, second_job.at[0].load(std::memory_order_relaxed)));
    double first = 0;
    double last = 0;
    if (first_and_last(second_job, workers, t2, first, last)) {
      report.add("the first worker in the rejoined job, from run()'s call, us", c, round, first);
      report.add("the last worker in the rejoined job, from run()'s call, us", c, round, last);
    } else {
      report.count("rejoin blocks with a worker that missed the job (its 50 ms)", c);
    }
  }
  pool->stop();
  return true;
}

/// Back-to-back blocks for `seconds` on a pool with the default timing (rest_after 100 ms): each block
/// begun as the last ends, a job that does nothing, and the caller busy until 500 us after the block's
/// start, so that a worker that joins never parks unless it rests. Timed: every begin_block, apart by
/// whether it called notify_all (its statistics' wakes) or not. Counted: the rests (those that blocked,
/// and those retried, from the workers' counts), the blocks the workers sat out (the statistics'
/// rested), and the notify_all calls. False if the pool refused to start.
template <class Pool>
bool back_to_back(int workers, double seconds, int round, Report& report) {
  const std::string c = config<Pool>(workers);
  auto pool = std::make_unique<Pool>(workers + 1);
  if (pool->start(pm::pools::WorkerSetup{}, workers) != Status::ok) return false;
  std::uint64_t blocks = 0;
  std::uint64_t rested = 0;
  std::uint64_t wakes = 0;
  const std::int64_t start = stamp_ns();
  const auto span = static_cast<std::int64_t>(seconds * 1e9);
  while (stamp_ns() - start < span) {
    const std::int64_t t0 = stamp_ns();
    const Status begun = pool->begin_block(blocks, workers + 1);
    const std::int64_t t1 = stamp_ns();
    if (begun != Status::ok) break;
    (void)pool->run(pm::rt::Job{&nop_fn, nullptr}, workers + 1);
    while (stamp_ns() - t0 < 500'000) pm::rt::cpu_relax();
    pool->end_block();
    const pm::pools::BlockStats& s = pool->last_block();
    rested += static_cast<std::uint64_t>(s.rested);
    wakes += static_cast<std::uint64_t>(s.wakes);
    ++blocks;
    // A block's wake here means its begin_block found the sleeper count above 0 and called notify_all:
    // a worker that rests is asleep, but one that has just counted itself (it then finds this block open
    // and does not wait) is counted too. A notify that finds no thread in the wait makes no system call
    // (the library counts its waiters), so the two costs differ.
    report.add(s.wakes > 0 ? "begin_block with notify_all, back to back (a worker counted as a sleeper), us"
                           : "begin_block without notify_all, back to back, us",
               c, round, us(t0, t1));
  }
  const double elapsed = 1e-9 * static_cast<double>(stamp_ns() - start);
  std::uint64_t rests = 0;
  std::uint64_t retries = 0;
  for (int w = 1; w <= workers; ++w) {
    const pm::pools::WorkerCounts k = pool->worker_counts(w);
    rests += k.rests;
    retries += k.rest_retries;
  }
  pool->stop();
  const double w = static_cast<double>(workers);
  report.add("back to back: rests that blocked, per second per worker", c, round,
             static_cast<double>(rests) / elapsed / w);
  report.add("back to back: rests that did not block (retried), per second per worker", c, round,
             static_cast<double>(retries) / elapsed / w);
  report.add("back to back: the workers' blocks sat out to rest, %", c, round,
             blocks == 0 ? 0.0 : 100.0 * static_cast<double>(rested) / (static_cast<double>(blocks) * w));
  report.add("back to back: begin_block's notify_all calls per second", c, round,
             static_cast<double>(wakes) / elapsed);
  report.add("back to back: blocks per second", c, round, static_cast<double>(blocks) / elapsed);
  return true;
}

/// One configuration's measurements in one round, in a fixed order. False if a pool refused to start.
template <class Pool>
bool one_configuration(const Settings& s, int workers, int round, Report& report) {
  if (!lifecycle<Pool>(workers, s.cycles, round, report)) return false;
  if (!wake<Pool>(workers, s.blocks, round, report)) return false;
  if constexpr (Pool::kParking) {
    if (!rejoin(workers, std::max(1, s.blocks / 2), round, report)) return false;
  }
  return back_to_back<Pool>(workers, s.seconds, round, report);
}

// ===========================================================================================================
// The command line
// ===========================================================================================================

/// The usage line.
void usage() {
  std::fprintf(stderr,
               "usage: pm_pool_bench [--smoke] [--rounds N] [--cycles N] [--blocks N] [--seconds S]\n"
               "                     [--workers W,W,...] [--csv FILE]\n");
}

/// A positive integer from `text`, or 0 if it is not one.
int positive(const char* text) {
  char* end = nullptr;
  const long v = std::strtol(text, &end, 10);
  return end != text && *end == '\0' && v > 0 && v <= 1'000'000 ? static_cast<int>(v) : 0;
}

/// The settings from the command line; false (and the usage) for a bad argument.
bool parse(int argc, char** argv, Settings& s) {
  for (int i = 1; i < argc; ++i) {
    const char* arg = argv[i];
    const char* value = i + 1 < argc ? argv[i + 1] : nullptr;
    if (std::strcmp(arg, "--smoke") == 0) {
      s.smoke = true;
      s.rounds = 1;
      s.cycles = 2;
      s.blocks = 6;
      s.seconds = 0.05;
      s.workers = {1};
      continue;
    }
    if (value == nullptr) return false;
    ++i;
    if (std::strcmp(arg, "--rounds") == 0) {
      s.rounds = positive(value);
      if (s.rounds == 0) return false;
    } else if (std::strcmp(arg, "--cycles") == 0) {
      s.cycles = positive(value);
      if (s.cycles == 0) return false;
    } else if (std::strcmp(arg, "--blocks") == 0) {
      s.blocks = positive(value);
      if (s.blocks == 0) return false;
    } else if (std::strcmp(arg, "--seconds") == 0) {
      char* end = nullptr;
      s.seconds = std::strtod(value, &end);
      if (end == value || *end != '\0' || !(s.seconds > 0.0 && s.seconds <= 600.0)) return false;
    } else if (std::strcmp(arg, "--workers") == 0) {
      s.workers.clear();
      std::string list(value);
      std::size_t from = 0;
      while (from <= list.size()) {
        const std::size_t comma = std::min(list.find(',', from), list.size());
        const int w = positive(list.substr(from, comma - from).c_str());
        if (w == 0 || w >= kMaxP) return false;
        s.workers.push_back(w);
        from = comma + 1;
      }
    } else if (std::strcmp(arg, "--csv") == 0) {
      s.csv = value;
    } else {
      return false;
    }
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  Settings s;
  if (!parse(argc, argv, s)) {
    usage();
    return 1;
  }
  const pm::pools::Topology t = pm::pools::read_topology();
  std::printf("pm_pool_bench: the block pool's report-only numbers (the P6 plan, P6.1)%s\n",
              s.smoke ? ", smoke run" : "");
  std::printf("machine: %d usable CPUs, %d tier(s), %d performance cores in clusters of %d (%s)\n",
              t.usable_cpus, t.levels, t.performance_cores, t.cluster_cores,
              t.from_sysctl ? "from sysctl" : "fallbacks");
  std::printf(
      "rounds %d (interleaved: each runs every configuration once, in this order), %d start-stop "
      "cycles, %d wake blocks (rejoin %d), %.2f s back to back, per configuration and round\n",
      s.rounds, s.cycles, s.blocks, std::max(1, s.blocks / 2), s.seconds);
  Report report;
  for (int round = 0; round < s.rounds; ++round) {
    double load[1] = {-1.0};
    if (getloadavg(load, 1) != 1) load[0] = -1.0;
    report.set_load(round, load[0]);
    for (const int w : s.workers) {
      // A spin pool only where every participant has a CPU of its own (a pure spin cannot stall).
      if (w + 1 <= t.usable_cpus && !one_configuration<SpinPool>(s, w, round, report)) {
        std::fprintf(stderr, "pm_pool_bench: BlockPool<SpinWait> refused to start %d workers\n", w);
        return 2;
      }
      if (!one_configuration<OfflinePool>(s, w, round, report)) {
        std::fprintf(stderr, "pm_pool_bench: OfflinePool refused to start %d workers\n", w);
        return 2;
      }
    }
    std::printf("round %d of %d done (load at its start %.2f)\n", round + 1, s.rounds, load[0]);
    std::fflush(stdout);
  }
  report.print();
  if (s.csv != nullptr && !report.write_csv(s.csv)) {
    std::fprintf(stderr, "pm_pool_bench: cannot write %s\n", s.csv);
  }
  std::fflush(stdout);
  return 0;
}
