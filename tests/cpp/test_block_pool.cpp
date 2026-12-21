// The block pool (pools/include/pm/pools/block_pool.hpp; the P6 plan, P6.1), its first checks: a pool
// never changes a result, it publishes exactly the cap it is given, and it starts, stops and restarts
// as documented. Level 0 without physics, on the synthetic job (job_fixture.hpp), whose units compute in
// floating point with fixed folds, so every job must give its serial twin's bits whoever joins it.
// - The timing a pool resolves: defaults, clamps, NaN (no threads).
// - start and stop: refusals as documented, the workers reported, restarts with blocks between them,
//   and a stopped pool that keeps its maximum: its jobs at caps above 1 run on the caller alone, with
//   the twin's bits.
// - Identity: BlockPool<SpinWait> at P up to the cores (a pure spin can stall above them) and
//   OfflinePool (ParkWait<UnitCount>) above them too; random caps per block and per job, blocks of one,
//   the jobs of some blocks run from a nonblocking block function as a plugin's are, and rests forced in
//   one configuration of each pool; every worker runs units where the pool spins (coverage: the identity
//   is not vacuous); each block's statistics consistent; UnitCount's units reported for every
//   participant that ran units, and none by the spin pool, which has no hooks.
// - The published cap (G1, the gap the P6 plan's reading of P3 found: executor.hpp's run() must publish
//   exactly the cap it is given): every participant's JobCall carries the cap run() was given, at every
//   cap, and its own record as wait_ctx; the workers outside the cap never enter.
// The rest of P6.1's tests (the fence pairing under the hold points, the rest rule, the rejoin, the
// lifecycle fuzz, the forks, the observer's counts) come with the rest of P6.1 (the P6 plan's list).
// Threaded cases are in the tsan label, RUN_SERIAL, with a TIMEOUT (tests/cpp/CMakeLists.txt); a case
// that runs jobs runs under the watchdog (watchdog.hpp). The participant range is PM_P3_MAX_P, as for the
// test pool: 4 under ThreadSanitizer and 8 elsewhere by default, the spin pool never above the cores.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "pm/config.hpp"
#include "pm/pools/block_pool.hpp"
#include "pm/pools/thread_class.hpp"
#include "pm/rt/executor.hpp"
#include "pm/rt/sync.hpp"

#include "job_check.hpp"
#include "job_fixture.hpp"
#include "watchdog.hpp"

#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define PMTEST_BLOCK_POOL_TSAN 1
#endif
#endif
#if defined(__SANITIZE_THREAD__) && !defined(PMTEST_BLOCK_POOL_TSAN)
#define PMTEST_BLOCK_POOL_TSAN 1
#endif

namespace {

using pm::Status;
using pm::pools::BlockKind;
using pm::pools::BlockPool;
using pm::pools::BlockStats;
using pm::pools::OfflinePool;
using pm::pools::PoolTiming;
using pm::pools::ThreadClass;
using pm::pools::WorkerPhase;
using pm::pools::WorkerSetup;
using pm::rt::SpinWait;
using pmtest::job::Shape;
using pmtest::job::SynthJob;
using pmtest::job::Twin;

#if defined(PMTEST_BLOCK_POOL_TSAN)
constexpr bool kTsan = true;
#else
constexpr bool kTsan = false;
#endif

/// The spin pool of these tests.
using SpinPool = BlockPool<SpinWait>;

/// An environment variable as an int, or `fallback` when unset or empty.
int env_int(const char* name, int fallback) {
  const char* v = std::getenv(name);
  return v != nullptr && *v != '\0' ? std::atoi(v) : fallback;
}
/// The machine's hardware threads (at least 1).
int cores() {
  const unsigned n = std::thread::hardware_concurrency();
  return n == 0 ? 1 : static_cast<int>(n);
}
/// The largest P these checks run: PM_P3_MAX_P, else 4 under ThreadSanitizer (CI's runner has 4 vCPUs)
/// and 8 elsewhere; 1 to 16 (the probe's bound, which the rest of P6.1's tests share).
int max_p() { return std::clamp(env_int("PM_P3_MAX_P", kTsan ? 4 : 8), 1, 16); }
/// The largest P the spin pool runs: never above the cores, where a pure spin can stall.
int max_spin_p() { return std::min(max_p(), cores()); }

/// The participant counts {1, 2, min(4, top), top} up to `top`, each once, in order.
std::vector<int> few_ps(int top) {
  std::vector<int> ps;
  for (const int p : {1, 2, std::min(4, top), top}) {
    if (p >= 1 && p <= top && std::find(ps.begin(), ps.end(), p) == ps.end()) ps.push_back(p);
  }
  return ps;
}

/// A pool's state for the watchdog's report: per worker its phase, the job it announced and its counts.
template <class Pool>
void dump(const Pool& pool, std::FILE* f) {
  const std::uint32_t word = pool.block_word();
  std::fprintf(f,
               "block pool: %d workers; word seq %u %s%s; sleepers %u; early parked %u; published %llu; "
               "retired %llu\n",
               pool.workers(), static_cast<unsigned>(pm::pools::block_word::seq(word)),
               pm::pools::block_word::is_open(word) ? "open" : "closed",
               pm::pools::block_word::rejoin(word) ? " (rejoin)" : "", static_cast<unsigned>(pool.sleepers()),
               static_cast<unsigned>(pool.early_parked()), static_cast<unsigned long long>(pool.published()),
               static_cast<unsigned long long>(pool.retired()));
  for (int w = 1; w <= pool.workers(); ++w) {
    const pm::pools::WorkerCounts c = pool.worker_counts(w);
    std::fprintf(f, "  worker %d: phase %d, inside %llu, joins %llu, parks %llu, rests %llu, jobs %llu\n", w,
                 static_cast<int>(pool.phase(w)), static_cast<unsigned long long>(pool.inside(w)),
                 static_cast<unsigned long long>(c.joins), static_cast<unsigned long long>(c.parks),
                 static_cast<unsigned long long>(c.rests), static_cast<unsigned long long>(c.jobs));
  }
}

/// A watchdog on `pool`, and on the job's protocol words when given.
template <class Pool>
pmtest::Watchdog guard(const char* what, const Pool& pool, const SynthJob* job = nullptr) {
  return pmtest::Watchdog(what, [&pool, job](std::FILE* f) {
    dump(pool, f);
    if (job != nullptr) job->dump(f);
  });
}

/// A block, one job and the block's end, from a nonblocking function, as a plugin's block function
/// calls a pool: test_block_pool.cpp compiles under -Werror=function-effects, so the pool's calls must
/// be nonblocking. Returns how many of the three calls succeeded (end_block counts as one).
template <class Pool>
int nonblocking_block(Pool& pool, SynthJob& job, std::uint64_t id, int block_p, int n,
                      int cap) noexcept PM_NONBLOCKING {
  int ok = pool.begin_block(id, block_p) == Status::ok ? 1 : 0;
  ok += job.run(n, cap) == Status::ok ? 1 : 0;
  pool.end_block();
  return ok + 1;
}

/// What a drive accumulated: per participant, the units its blocks' statistics reported (UnitCount).
struct Totals {
  std::array<std::uint64_t, pm::rt::JobPlan::kMaxParticipants> units{};
  std::uint64_t blocks = 0;
  std::uint64_t rested = 0;
};

/// How drive() runs a configuration.
struct Drive {
  int participants = 2;  ///< the blocks' participants, and the largest cap
  int jobs = 200;        ///< planned jobs (more until covered, at most 20 times as many)
  std::uint64_t seed = 1;
  bool coverage = true;  ///< run on until every worker below P has run units
};

/// The synthetic job's jobs on `pool` in blocks, each job against the serial twin right after it ran:
/// blocks at P = participants, a fifth of them at P = 1; one to four jobs each, a third of them at a
/// random cap of 1 .. participants; every seventh block run from a nonblocking block function (one
/// job); strikes between jobs. After each block its statistics are checked and their units added up.
/// Returns the jobs run.
template <class Pool>
int drive(Pool& pool, SynthJob& job, Twin& twin, const Drive& d, pmtest::Watchdog& wd, Totals& totals) {
  std::mt19937_64 rng(d.seed);
  auto draw = [&rng](int n) { return 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(n)); };
  auto covered = [&] {
    for (int w = 1; w < d.participants && w <= pool.workers(); ++w) {
      if (job.units_run(w) == 0) return false;
    }
    return true;
  };
  int k = 0;
  auto more = [&] { return k < d.jobs || (d.coverage && k < 20 * d.jobs && !covered()); };
  std::uint64_t block = 0;
  while (more()) {
    INFO("seed " << d.seed << ", P = " << d.participants << ", block " << block << ", job " << k);
    const int block_p = rng() % 5 == 0 ? 1 : d.participants;
    if (block % 7 == 3) {
      const int n = draw(job.left_in_tick());
      const int cap = draw(d.participants);
      REQUIRE(nonblocking_block(pool, job, block, block_p, n, cap) == 3);
      twin.run(n);
      REQUIRE(job.digest() == twin.job.digest());
      ++k;
      wd.tick();
    } else {
      REQUIRE(pool.begin_block(block, block_p) == Status::ok);
      const int in_block = draw(4);
      for (int j = 0; j < in_block && more(); ++j, ++k) {
        const int n = draw(job.left_in_tick());
        const int cap = rng() % 3 == 0 ? draw(d.participants) : d.participants;
        INFO("job " << k << ": " << n << " samples at a cap of " << cap);
        REQUIRE(job.run(n, cap) == Status::ok);
        twin.run(n);
        REQUIRE(job.digest() == twin.job.digest());
        if (k % 11 == 5) {
          job.cluster(k % 3).strike(0.25);
          twin.job.cluster(k % 3).strike(0.25);
        }
        wd.tick();
      }
      pool.end_block();
    }
    // The block's statistics: its facts as begun, and its workers' records consistent with them.
    const BlockStats& s = pool.last_block();
    REQUIRE(s.id == block);
    REQUIRE(s.participants == block_p);
    REQUIRE(s.kind == BlockKind::step);
    if (block_p == 1) {
      REQUIRE(s.seq == 0);  // a block of one changes no word
      REQUIRE(s.admitted == 0);
      REQUIRE(s.wakes == 0);
    } else {
      REQUIRE(s.seq != 0);
      REQUIRE(s.admitted == std::min(block_p - 1, pool.workers()));
    }
    REQUIRE(s.joined >= 0);
    REQUIRE(s.rested >= 0);
    REQUIRE(s.absent >= 0);
    REQUIRE(s.joined + s.rested + s.absent == s.admitted);
    REQUIRE(s.wakes <= (Pool::kParking ? 2 : 1));
    for (std::size_t p = 0; p < static_cast<std::size_t>(d.participants); ++p) totals.units[p] += s.units[p];
    ++totals.blocks;
    totals.rested += static_cast<std::uint64_t>(s.rested);
    ++block;
  }
  return k;
}

/// One configuration: a pool of `p` participants with p - 1 interactive workers, the three-cluster job
/// bound with the pool's policy, the twin and the watchdog; drive() it; then stop the pool and run more
/// blocks on it stopped (every worker absent: the twin's bits still). Checks coverage when asked, and
/// UnitCount's units: every participant that ran units reported some (OfflinePool), none (the spin
/// pool, whose policy has no hooks). Returns the drive's totals (before the stop).
template <class Pool>
Totals check_identity(const char* what, int p, const Drive& d, const PoolTiming& timing) {
  INFO(what << " at P = " << p);
  Pool pool(p, timing);
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  REQUIRE(pool.workers() == p - 1);
  const Shape shape{3, true, true, p};
  SynthJob job(shape);  // after the pool: its plan quiesces the pool when it goes, first
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  Totals totals;
  int jobs = 0;
  {
    pmtest::Watchdog wd = guard(what, pool, &job);
    jobs = drive(pool, job, twin, d, wd, totals);
    // Stopped: the pool keeps its maximum, and its jobs at the caps given run on the caller alone.
    pool.stop();
    REQUIRE(pool.workers() == 0);
    REQUIRE(pool.max_participants() == p);
    Drive after = d;
    after.jobs = 40;
    after.coverage = false;
    after.seed = d.seed + 1;
    Totals stopped;
    drive(pool, job, twin, after, wd, stopped);
    for (int w = 1; w < p; ++w) REQUIRE(stopped.units[static_cast<std::size_t>(w)] == 0);
  }
  if (jobs > d.jobs) WARN(what << " at P = " << p << ": " << jobs << " jobs to reach its coverage");
  CHECK(job.scope_violations() == 0);
  std::int64_t by_workers = 0;
  for (int w = 1; w < p; ++w) {
    INFO("worker " << w << " of P = " << p);
    by_workers += job.units_run(w);
    if (d.coverage) CHECK(job.units_run(w) > 0);  // coverage: the identity is not vacuous
    const std::uint64_t reported = totals.units[static_cast<std::size_t>(w)];
    if (Pool::kParking) {
      if (job.units_run(w) > 0) CHECK(reported > 0);  // UnitCount counted what it ran
    } else {
      CHECK(reported == 0);  // SpinWait has no hooks: nothing counts units
    }
  }
  if (Pool::kParking) CHECK(totals.units[0] > 0);  // the caller always runs units
  WARN(what << " P = " << p << ": " << jobs << " jobs in " << totals.blocks << " blocks, units by workers "
            << by_workers << " of " << by_workers + job.units_run(0) << ", rests " << totals.rested);
  return totals;
}

/// The G1 job's deadline: a thread of its own (the job function, nonblocking, reads no clock) marks
/// each armed deadline expired once its time has passed. A deadline is named by its epoch, packed with
/// its due time into one word, so that a deadline armed earlier can never expire a later one.
class Deadline {
 public:
  Deadline() : start_(Clock::now()), thread_([this] { loop(); }) {}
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
  /// The deadline `epoch` has passed (a relaxed load: nonblocking, for the job function).
  [[nodiscard]] bool expired(std::uint32_t epoch) const noexcept PM_NONBLOCKING {
    return expired_.load(std::memory_order_relaxed) == epoch;
  }

 private:
  using Clock = std::chrono::steady_clock;
  [[nodiscard]] std::uint64_t elapsed_ms() const {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_).count());
  }
  void loop() {
    while (!done_.load(std::memory_order_relaxed)) {
      const std::uint64_t a = armed_.load(std::memory_order_acquire);
      if (a != 0 && elapsed_ms() >= (a & 0xFFFFFFFFU)) {
        expired_.store(static_cast<std::uint32_t>(a >> 32U), std::memory_order_relaxed);
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  }
  const Clock::time_point start_;
  std::uint32_t epoch_ = 0;                ///< the last epoch armed (the test's thread only)
  std::atomic<std::uint64_t> armed_{0};    ///< (epoch << 32) | due, in ms since start_
  std::atomic<std::uint32_t> expired_{0};  ///< the last epoch whose time has passed
  std::atomic<bool> done_{false};
  std::thread thread_;
};

/// The G1 job: each participant records the cap, generation and wait_ctx its JobCall carries, and the
/// workers count their arrivals; participant 0 then waits until every worker of the cap has arrived, or
/// until the test's deadline passes (atomic loads only: the job function is nonblocking).
struct G1Probe {
  std::array<std::atomic<int>, pm::rt::JobPlan::kMaxParticipants> cap{};
  std::array<std::atomic<std::uint64_t>, pm::rt::JobPlan::kMaxParticipants> generation{};
  std::array<std::atomic<void*>, pm::rt::JobPlan::kMaxParticipants> wait_ctx{};
  std::atomic<int> arrived{0};
  const Deadline* deadline = nullptr;  ///< read by participant 0 (the test's thread) only
  std::uint32_t epoch = 0;             ///< the job's deadline (set by the test before run())
  bool wait_for_workers = true;        ///< participant 0 waits for cap - 1 arrivals (false: a block of one)
};
void g1_job(const pm::rt::JobCall& call) noexcept PM_NONBLOCKING {
  auto* g = static_cast<G1Probe*>(call.ctx);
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
    pm::rt::cpu_relax();
  }
}

/// G1 on `pool` (max_participants() participants, its workers started): for every cap c, in a block at
/// the maximum, every participant below c runs the job with call.participants == c, its own record as
/// wait_ctx, and the generation run() published; no worker at or above c enters it. Then a job at the
/// top cap in a block of one: only the caller runs it, and still with the cap given.
template <class Pool>
void check_g1(const char* what, Pool& pool) {
  const int top = pool.max_participants();
  Deadline deadline;
  G1Probe g;
  g.deadline = &deadline;
  const double limit_s = kTsan ? 60.0 : 10.0;
  pmtest::Watchdog wd = guard(what, pool);
  std::uint64_t block = 0;
  for (int round = 0; round < 3; ++round) {
    for (int c = 1; c <= top; ++c) {
      INFO(what << ": round " << round << ", cap " << c << " of " << top);
      for (std::size_t p = 0; p < g.cap.size(); ++p) {
        g.cap[p].store(0, std::memory_order_relaxed);
        g.generation[p].store(0, std::memory_order_relaxed);
        g.wait_ctx[p].store(nullptr, std::memory_order_relaxed);
      }
      g.arrived.store(0, std::memory_order_relaxed);
      g.wait_for_workers = true;
      REQUIRE(pool.begin_block(block++, top) == Status::ok);
      g.epoch = deadline.arm(limit_s);
      REQUIRE(pool.run(pm::rt::Job{&g1_job, &g}, c) == Status::ok);
      const std::uint64_t gen = pool.published();
      pool.end_block();
      pool.quiesce();  // every worker out of the job: its records are final
      REQUIRE(g.arrived.load(std::memory_order_relaxed) == c - 1);  // every worker of the cap, in time
      for (int p = 0; p < top; ++p) {
        INFO("participant " << p);
        const auto i = static_cast<std::size_t>(p);
        if (p < c) {
          REQUIRE(g.generation[i].load(std::memory_order_relaxed) == gen);
          REQUIRE(g.cap[i].load(std::memory_order_relaxed) == c);  // exactly the cap given
          REQUIRE(g.wait_ctx[i].load(std::memory_order_relaxed) == &pool.record(p));
        } else {
          REQUIRE(g.generation[i].load(std::memory_order_relaxed) == 0);  // outside the cap: never entered
        }
      }
      wd.tick();
    }
  }
  // A job's cap above its block's: the workers the block left out are absent, and the caller's call
  // still carries the cap given.
  g.arrived.store(0, std::memory_order_relaxed);
  g.wait_for_workers = false;
  for (std::size_t p = 0; p < g.cap.size(); ++p) g.generation[p].store(0, std::memory_order_relaxed);
  REQUIRE(pool.begin_block(block++, 1) == Status::ok);
  REQUIRE(pool.run(pm::rt::Job{&g1_job, &g}, top) == Status::ok);
  pool.end_block();
  pool.quiesce();
  REQUIRE(g.cap[0].load(std::memory_order_relaxed) == top);
  REQUIRE(g.arrived.load(std::memory_order_relaxed) == 0);
  for (int p = 1; p < top; ++p) REQUIRE(g.generation[static_cast<std::size_t>(p)].load() == 0);
}

}  // namespace

// The timing a pool resolves (resolved_timing): zeros, negatives and NaN take the defaults, a spin pool's
// and a parking pool's spin caps differ, and every value is clamped into its documented range.
TEST_CASE("block pool: the timing resolved: defaults by kind, clamps, NaN", "[pool][block_pool]") {
  using pm::pools::resolved_timing;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const PoolTiming spin = resolved_timing(PoolTiming{}, false);
  CHECK(spin.spin_cap_s == pm::pools::kSpinPoolSpinCapS);
  CHECK(spin.rest_after_s == pm::pools::kRestAfterS);
  CHECK(spin.rest_min_s == pm::pools::kRestMinS);
  CHECK(resolved_timing(PoolTiming{}, true).spin_cap_s == pm::pools::kParkingSpinCapS);
  const PoolTiming bad = resolved_timing(PoolTiming{nan, -1.0, nan}, true);
  CHECK(bad.spin_cap_s == pm::pools::kParkingSpinCapS);
  CHECK(bad.rest_after_s == pm::pools::kRestAfterS);
  CHECK(bad.rest_min_s == pm::pools::kRestMinS);
  const PoolTiming high = resolved_timing(PoolTiming{1e9, 1e9, 1e9}, false);
  CHECK(high.spin_cap_s == pm::pools::kMaxTimingS);
  CHECK(high.rest_after_s == pm::pools::kMaxTimingS);
  CHECK(high.rest_min_s == pm::pools::kMaxTimingS);  // at most rest_after
  const PoolTiming low = resolved_timing(PoolTiming{1e-12, 1e-12, 0.5}, false);
  CHECK(low.spin_cap_s == pm::pools::kMinSpinCapS);
  CHECK(low.rest_after_s == pm::pools::kMinRestAfterS);
  CHECK(low.rest_min_s == pm::pools::kMinRestAfterS);  // clamped below rest_after
  CHECK(resolved_timing(PoolTiming{0.01, 0.2, 0.0}, false).rest_min_s == 0.0);
  // A pool keeps what it resolved; its maximum is clamped into 1 .. 64.
  CHECK(OfflinePool(4, PoolTiming{nan, 0.5, 1e-3}).timing().rest_after_s == 0.5);
  CHECK(OfflinePool(0).max_participants() == 1);
  CHECK(OfflinePool(-3).max_participants() == 1);
  CHECK(SpinPool(1000).max_participants() == pm::rt::JobPlan::kMaxParticipants);
}

// start() and stop() as documented: every refusal makes nothing; the workers are reported, in the class
// asked; a second start, or one inside a block, is refused; stop() joins them and may be repeated; the
// pool restarts, with blocks and jobs between (each job against the twin), and stopped it keeps its
// maximum, its jobs at caps above 1 running on the caller alone.
TEST_CASE("block pool: start and stop, refused as documented, restarted; a stopped pool keeps its maximum",
          "[pool][block_pool][lifecycle][tsan]") {
  OfflinePool pool(4);
  const Shape shape{3, true, true, 4};
  SynthJob job(shape);  // after the pool: its plan quiesces the pool when it goes, first
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<OfflinePool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  pmtest::Watchdog wd = guard("start and stop", pool, &job);
  const WorkerSetup setup{};
  // 1. Refused, making nothing.
  CHECK(pool.workers() == 0);
  CHECK(pool.start(setup, 4) == Status::invalid_argument);  // above max_participants() - 1
  CHECK(pool.start(setup, -1) == Status::invalid_argument);
  WorkerSetup realtime = setup;
  realtime.cls = ThreadClass::realtime;
  CHECK(pool.start(realtime, 2) == Status::invalid_argument);  // a parking pool is never real time
  WorkerSetup tiny = setup;
  tiny.stack_bytes = 1024;
  CHECK(pool.start(tiny, 2) == Status::invalid_argument);  // check_setup's refusal
  REQUIRE(pool.begin_block(0, 2) == Status::ok);
  CHECK(pool.start(setup, 3) == Status::not_ready);  // a block open: workers are made between blocks
  pool.end_block();
  CHECK(pool.workers() == 0);
  for (int w = 1; w < 4; ++w) CHECK(pool.phase(w) == WorkerPhase::stopped);
  // 2. Started: every worker has reported, in its class.
  REQUIRE(pool.start(setup, 3) == Status::ok);
  CHECK(pool.workers() == 3);
  CHECK(pool.class_matched() == 3);
  for (int w = 1; w < 4; ++w) {
    const WorkerPhase phase = pool.phase(w);
    CHECK((phase == WorkerPhase::between || phase == WorkerPhase::parked));
  }
  CHECK(pool.start(setup, 1) == Status::not_ready);  // started already
  CHECK(pool.workers() == 3);
  // 3. Stopped, twice; then restarted with 1 to 3 workers, blocks between, 20 times.
  pool.stop();
  CHECK(pool.workers() == 0);
  for (int w = 1; w < 4; ++w) CHECK(pool.phase(w) == WorkerPhase::stopped);
  pool.stop();
  CHECK(pool.workers() == 0);
  std::mt19937_64 rng(77);
  std::uint64_t block = 1;
  for (int cycle = 0; cycle < 20; ++cycle) {
    INFO("cycle " << cycle);
    const int workers = 1 + cycle % 3;
    REQUIRE(pool.start(setup, workers) == Status::ok);
    REQUIRE(pool.workers() == workers);
    for (int b = 0; b < 3; ++b) {
      REQUIRE(pool.begin_block(block++, 4) == Status::ok);
      for (int j = 0; j < 2; ++j) {
        const int n = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(job.left_in_tick()));
        REQUIRE(job.run(n, 1 + static_cast<int>(rng() % 4)) == Status::ok);
        twin.run(n);
        REQUIRE(job.digest() == twin.job.digest());
      }
      pool.end_block();
      CHECK(pool.last_block().admitted == workers);
      wd.tick();
    }
    pool.stop();
    REQUIRE(pool.workers() == 0);
    // Stopped: the maximum kept; a block at 4 and jobs at caps up to 4 run on the caller alone.
    REQUIRE(pool.max_participants() == 4);
    REQUIRE(pool.begin_block(block++, 4) == Status::ok);
    const int n = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(job.left_in_tick()));
    REQUIRE(job.run(n, 4) == Status::ok);
    twin.run(n);
    REQUIRE(job.digest() == twin.job.digest());
    pool.end_block();
    CHECK(pool.last_block().admitted == 0);
    CHECK(pool.last_block().joined == 0);
    wd.tick();
  }
}

// Identity, the plan's Level 0 for the pools: SynthJob's jobs give the serial twin's bits through
// BlockPool<SpinWait> at a few P up to the cores and through OfflinePool at a few P, above the cores too
// where ThreadSanitizer is off (under it, P = 2 and 4, as for ParkWait in the test pool). Coverage below
// the cores: every worker runs units. Under ThreadSanitizer the spin pool's spin cap is 1 s, so that a
// caller slowed by the sanitizer does not send its workers into early parks. With the default timing the
// workers rarely rest here (every seventh block's twin check and the blocks of one leave them parked
// 100 us or more well within every 100 ms: 0 rests in 20,000 jobs per configuration, 2026-12-20), so
// one configuration of each pool forces them: a park counts as blocking only if it lasted 1 ms, and a
// worker that has not blocked for 1 ms rests, which here is nearly every other block.
TEST_CASE(
    "block pool: SynthJob's serial twin's bits through BlockPool<SpinWait> up to the cores and OfflinePool "
    "above them, every worker running units",
    "[pool][block_pool][identity][tsan]") {
  const int jobs = env_int("PM_P3_JOBS", kTsan ? 150 : 300);
  PoolTiming spin_timing;
  if (kTsan) spin_timing.spin_cap_s = 1.0;
  for (const int p : few_ps(max_spin_p())) {
    Drive d;
    d.participants = p;
    d.jobs = jobs;
    d.seed = 7000U + static_cast<unsigned>(p);
    check_identity<SpinPool>("BlockPool<SpinWait>", p, d, spin_timing);
  }
  std::vector<int> offline_ps;
  if (kTsan) {
    offline_ps = {2, 4};
  } else {
    offline_ps = few_ps(std::min(max_p(), cores()));
    offline_ps.push_back(std::min(cores() + 2, 16));  // above the cores: ParkWait's case
  }
  for (const int p : offline_ps) {
    Drive d;
    d.participants = p;
    d.jobs = jobs;
    d.seed = 8000U + static_cast<unsigned>(p);
    d.coverage = p <= cores();
    check_identity<OfflinePool>("OfflinePool", p, d, PoolTiming{});
  }
  PoolTiming resting = spin_timing;
  resting.rest_after_s = 1e-3;
  resting.rest_min_s = 1e-3;
  const int spin_p = std::min(4, max_spin_p());
  if (spin_p >= 2) {
    Drive d;
    d.participants = spin_p;
    d.jobs = jobs;
    d.seed = 9000U + static_cast<unsigned>(spin_p);
    CHECK(check_identity<SpinPool>("BlockPool<SpinWait>, rests forced", spin_p, d, resting).rested > 0);
  }
  const int offline_p = std::min(4, max_p());
  if (offline_p >= 2) {
    Drive d;
    d.participants = offline_p;
    d.jobs = jobs;
    d.seed = 9100U + static_cast<unsigned>(offline_p);
    d.coverage = offline_p <= cores();
    resting.spin_cap_s = 0.0;  // the offline pool's own
    CHECK(check_identity<OfflinePool>("OfflinePool, rests forced", offline_p, d, resting).rested > 0);
  }
}

// The published cap (G1; executor.hpp's run()): at every cap, every participant's JobCall carries the cap
// run() was given and its own record as wait_ctx, on both pools; the workers outside the cap never enter
// the job. A pool that published a smaller cap would leave a worker of the cap out (its arrival missing,
// the deadline passed) or hand it the smaller cap. The rest rule is held off (rest_after 60 s), so that
// every admitted worker joins each block, and each job waits up to 10 s (60 s under ThreadSanitizer) for
// its workers: margins, not measurements (here every worker arrives within the job's spin).
TEST_CASE("block pool: every participant's JobCall carries the cap run() was given, at every cap",
          "[pool][block_pool][g1][tsan]") {
  PoolTiming timing;
  timing.rest_after_s = 60.0;
  {
    SpinPool pool(max_spin_p(), timing);
    REQUIRE(pool.start(WorkerSetup{}, pool.max_participants() - 1) == Status::ok);
    check_g1("G1, BlockPool<SpinWait>", pool);
  }
  {
    OfflinePool pool(max_p(), timing);
    REQUIRE(pool.start(WorkerSetup{}, pool.max_participants() - 1) == Status::ok);
    check_g1("G1, OfflinePool", pool);
  }
}
