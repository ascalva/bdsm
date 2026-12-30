// -- Tests / the block pool: a pool never changes a result, and blocks and wakes only as documented ---------
// OBJECT:    the tests of block_pool.hpp (the P6 plan, P6.1) on both of its pools, BlockPool<SpinWait> (the
//            real-time pool's mechanics, spinning in jobs) and OfflinePool (ParkWait<UnitCount>, parking
//            between jobs too), on the synthetic job (job_fixture.hpp): the serial twin's bits through every
//            participant count and every way a worker can be left out; the published cap, and where each
//            participant is; the fence pairing between begin_block and a worker about to park, stopped
//            between their steps; the rest
//            rule; the parks and wakes per block id, and the parking pool's second wake; quiesce() with a
//            straggler; the lifecycle from one caller, and from a caller handed between threads; forks;
//            the block's statistics and facts; no allocation after start().
// INVARIANT: every job either pool runs gives its serial twin's bits, whoever joins it; every refusal is
//            the documented one; every wait these tests make for a thread is bounded (the watchdog,
//            wait_until's limits, a child's limit), so a defect ends in a failure, never a hang.
// ENFORCED:  test (these cases); the threaded ones are in the tsan label, RUN_SERIAL, with a TIMEOUT
//            (tests/cpp/CMakeLists.txt), each under the watchdog where anything spins; static: this file
//            compiles under -Werror=function-effects, so the pool calls it makes from nonblocking functions
//            (a block function, job functions, the observer's hooks) must be nonblocking.
// SEE:       pools/include/bdsm/pools/block_pool.hpp (the pool); tests/cpp/block_pool_fixture.hpp (the hold
//            points, the observer, the straggler, the lifecycle fuzz); tests/cpp/job_fixture.hpp and
//            job_check.hpp (the synthetic job, its twin, the shared misuse, nesting and wrap checks); the P6
//            plan's P6.1 "Level 0", "Tests" and "Mutants" (artifacts/m3/p6/P6-plan.md, gitignored).
//
// Why these tests. A pool decides only who runs a job, never what it computes (the job code shares a
// job's units out through claims and counts), so the first property is Level 0: the serial twin's bits
// at every participant count, with workers absent, late, resting, parked early, stopped or dead (a pool
// from before a fork). The rest is about when threads block and wake, which no result shows and
// ThreadSanitizer cannot see (it models no fence): a worker that sleeps through a block, a wake made
// when nobody sleeps, a worker that never blocks in back-to-back blocks (macOS demotes a real-time thread
// that computes for about a second without blocking), a straggler that enters a job quiesce() retired, a
// dead pool that waits for threads it does not have.
//
// How. Each case drives a pool from the test's thread as a front end would (begin_block, run, end_block),
// with the synthetic job against its twin after every job. The seams (block_pool_fixture.hpp) let a case
// stop a thread between two steps (the hold points), count what each thread did per block id (the
// observer), and measure each worker's processor time between parks that blocked. Catch2's assertions
// run on the test's thread only: other threads record, the test asserts after.
//
// The P6 plan's mutants of the pool (W1-W6: checked patches of block_pool.hpp in scripts/mutants, each
// built from this file as mutant_NAME; scripts/mutants/run.sh runs the table) and the case that catches
// each, tagged with the mutant's name, so that the table runs exactly that case:
// - W1, begin_block waking without the sleeper check (D6a): "the fence pairing, D6a's case": a block
//   whose workers are held before they count themselves must see no wake;
// - W2, the sleeper count read before the word's store (D6b): "the fence pairing, D6b's order": the
//   worker parks on the old word, nobody wakes it, and it misses the block;
// - W3, quiesce() without the floor (W3a: quiesce() raises none; W3b: take() reads none): "quiesce() with
//   a straggler": the floor never reaches the last job, or the straggler enters a job quiesce() retired;
// - W4, no rest: "the rest rule, back to back": no worker rests, and its processor time between parks
//   that blocked runs to the whole 3 s (on Linux its voluntary switches too);
// - W5, a smaller cap published: "every participant's JobCall carries the cap run() was given";
// - W6, a dead pool that waits in quiesce() (W6a) or joins its threads (W6b): the fork cases, whose child
//   runs into its limit and is killed (a wait in quiesce(); a join, on Linux), or reports that stop()
//   moved the block word (a join, on macOS, where joining a parent's thread in the child returns at once);
// - W20, every worker that is due rests at once: "the rest rule, one worker after the other": a block with
//   three rests;
// - W21, nobody ever rests beside another: "the rest rule, whoever has waited too long": no such block.
// Two more, of the pool's own lines, were built only as throwaway copies of block_pool.hpp and caught on
// 2026-12-21: run()'s rejoin counting an early park from the block before (the defect the rejoin case
// found) fails "the parking pool's second wake"; end_block() taking a record whatever its seq fails "the
// block statistics' sequence".
#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/core_group.hpp"
#include "bdsm/pools/fork_guard.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/topology.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#include "block_pool_fixture.hpp"
#include "job_check.hpp"
#include "job_fixture.hpp"
#include "rt_probe.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::Status;
using bdsm::pools::BlockKind;
using bdsm::pools::BlockPool;
using bdsm::pools::BlockStats;
using bdsm::pools::OfflinePool;
using bdsm::pools::PoolTiming;
using bdsm::pools::ThreadClass;
using bdsm::pools::WorkerCounts;
using bdsm::pools::WorkerPhase;
using bdsm::pools::WorkerSetup;
using bdsm::rt::SpinWait;
using bdsmtest::block_pool::ArrivalProbe;
using bdsmtest::block_pool::cores;
using bdsmtest::block_pool::Deadline;
using bdsmtest::block_pool::env_int;
using bdsmtest::block_pool::ExpectedFacts;
using bdsmtest::block_pool::guard;
using bdsmtest::block_pool::HoldInFn;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::kTsan;
using bdsmtest::block_pool::max_p;
using bdsmtest::block_pool::max_spin_p;
using bdsmtest::block_pool::OnExit;
using bdsmtest::block_pool::Recorder;
using bdsmtest::block_pool::TestHolds;
using bdsmtest::block_pool::TimeBound;
using bdsmtest::block_pool::wait_until;
using bdsmtest::job::Shape;
using bdsmtest::job::SynthJob;
using bdsmtest::job::Twin;

/// The spin pool of these tests.
using SpinPool = BlockPool<SpinWait>;

/// The bound, stretched by kSlow under sanitizers, on what a worker does once it may: join a block, reach a
/// hold point, park, run a unit (the P6 plan's 2 s for a worker's join after the caller is released).
constexpr double kJoinBoundS = 2.0;

/// A spin pool's timing in these tests: under ThreadSanitizer a 1 s spin cap, so that a caller slowed by
/// the sanitizer does not send its workers into early parks between jobs (the default elsewhere).
PoolTiming spin_timing() {
  PoolTiming t;
  if (kTsan) t.spin_cap_s = 1.0;
  return t;
}
/// A timing that holds the rest rule off (rest_after 60 s): every admitted worker joins each block it
/// finds, for the cases that hold workers (a worker held for rest_after would rest at its next block).
PoolTiming no_rest(PoolTiming t = PoolTiming{}) {
  t.rest_after_s = 60.0;
  return t;
}

/// A thread joined at scope exit (a failed REQUIRE never leaves a joinable std::thread behind).
class Joined {
 public:
  /// Takes the thread.
  explicit Joined(std::thread thread) noexcept : t_(std::move(thread)) {}
  Joined(Joined&&) noexcept = default;  ///< movable (a vector of them)
  Joined& operator=(Joined&&) = delete;
  Joined(const Joined&) = delete;
  Joined& operator=(const Joined&) = delete;
  /// Joins it, if not joined yet.
  ~Joined() { join(); }
  /// Joins it now.
  void join() {
    if (t_.joinable()) t_.join();
  }

 private:
  std::thread t_;  ///< the thread
};

/// A job length the synthetic job accepts: 1 .. the samples left in its tick.
int draw_length(std::mt19937_64& rng, const SynthJob& job) {
  return 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(job.left_in_tick()));
}

/// One synthetic job of a random length at cap `cap`, then its twin's, the digests compared (the test's
/// thread only).
void job_and_twin(SynthJob& job, Twin& twin, std::mt19937_64& rng, int cap) {
  const int n = draw_length(rng, job);
  INFO(n << " samples at a cap of " << cap);
  REQUIRE(job.run(n, cap) == Status::ok);
  twin.run(n);
  REQUIRE(job.digest() == twin.job.digest());
}

/// A block, one job and the block's end, from a nonblocking function, as a plugin's block function
/// calls a pool: this file compiles under -Werror=function-effects, so the pool's calls must be
/// nonblocking. Returns how many of the three calls succeeded (end_block counts as one).
template <class Pool>
int nonblocking_block(Pool& pool, SynthJob& job, std::uint64_t id, int block_p, int n,
                      int cap) noexcept BDSM_NONBLOCKING {
  int ok = pool.begin_block(id, block_p) == Status::ok ? 1 : 0;
  ok += job.run(n, cap) == Status::ok ? 1 : 0;
  pool.end_block();
  return ok + 1;
}

// ===========================================================================================================
// Level 0: the drive, and one configuration
// ===========================================================================================================

/// What a drive accumulated: per participant, the units its blocks' statistics reported (UnitCount), and
/// the blocks, rests, early parks and rejoins.
struct Totals {
  std::array<std::uint64_t, bdsm::rt::JobPlan::kMaxParticipants> units{};  ///< by participant
  std::uint64_t blocks = 0;                                                ///< blocks run
  std::uint64_t rested = 0;       ///< workers that sat a block out to rest (last_block().rested)
  std::uint64_t early_parks = 0;  ///< the workers' leaves on the spin cap (worker_counts, before the stop)
  std::uint64_t rejoins = 0;      ///< their rejoins through run()'s second wake (parking pools)
};

/// How drive() runs a configuration.
struct Drive {
  int participants = 2;  ///< the blocks' participants, and the largest cap
  int jobs = 200;        ///< planned jobs (more until covered: drive())
  std::uint64_t seed = 1;
  /// Run on until every worker below P has run units, within 20 times as many jobs or kJoinBoundS (x kSlow)
  /// from the drive's start, whichever ends later.
  bool coverage = true;
  /// A pause this long between the jobs of every third block (0: none): a parking pool's workers then
  /// leave on their 2 ms spin cap and park early, and the next run() wakes them (the rejoin bit).
  double pause_s = 0.0;
  /// The caller's own work in every block run from the test (0: none): a block at least this long, so
  /// that a worker which joins it has run that long without blocking when the next block opens.
  double busy_s = 0.0;
};

/// The synthetic job's jobs on `pool` in blocks, each job against the serial twin right after it ran:
/// blocks at P = participants, a fifth of them at P = 1 and a fifth of the rest at a random P below it
/// (random caps per block); one to four jobs each, a third of them at a random cap of 1 .. participants
/// (random caps per job); every seventh block run from a nonblocking block function (one job); strikes
/// between jobs; with pause_s, a pause between the jobs of every third block. After each block its
/// statistics are checked and their units added up; with busy_s, every block run from the test lasts at
/// least that long. Returns the jobs run.
template <class Pool>
int drive(Pool& pool, SynthJob& job, Twin& twin, const Drive& d, bdsmtest::Watchdog& wd, Totals& totals) {
  std::mt19937_64 rng(d.seed);
  auto draw = [&rng](int n) { return 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(n)); };
  auto covered = [&] {
    for (int w = 1; w < d.participants && w <= pool.workers(); ++w) {
      if (job.units_run(w) == 0) return false;
    }
    return true;
  };
  int k = 0;
  const TimeBound on(kJoinBoundS * kSlow);
  auto more = [&] { return k < d.jobs || (d.coverage && (k < 20 * d.jobs || on.left()) && !covered()); };
  std::uint64_t block = 0;
  while (more()) {
    INFO("seed " << d.seed << ", P = " << d.participants << ", block " << block << ", job " << k);
    int block_p = d.participants;
    if (rng() % 5 == 0) {
      block_p = 1;
    } else if (d.participants > 2 && rng() % 4 == 0) {
      block_p = 1 + draw(d.participants - 1);  // any P from 2 to participants
    }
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
        if (d.pause_s > 0.0 && j > 0 && block % 3 == 1) {
          std::this_thread::sleep_for(std::chrono::duration<double>(d.pause_s));
        }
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
      if (d.busy_s > 0.0) bdsmtest::block_pool::busy_for(d.busy_s);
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
      REQUIRE(s.admitted == std::min(block_p - 1, pool.workers()));
      REQUIRE((s.seq != 0) == (s.admitted > 0));  // a block that admits no worker changes no word either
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
  REQUIRE(pool.ready_workers() == p - 1);  // or the coverage below would blame the machine
  const Shape shape{3, true, true, p};
  SynthJob job(shape);  // after the pool: its plan quiesces the pool when it goes, first
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  Totals totals;
  int jobs = 0;
  {
    bdsmtest::Watchdog wd = guard(what, pool, &job);
    jobs = drive(pool, job, twin, d, wd, totals);
    for (int w = 1; w < p; ++w) {
      const WorkerCounts c = pool.worker_counts(w);
      totals.early_parks += c.early_parks;
      totals.rejoins += c.rejoins;
    }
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
            << by_workers << " of " << by_workers + job.units_run(0) << ", rests " << totals.rested
            << ", early parks " << totals.early_parks << ", rejoins " << totals.rejoins);
  return totals;
}

/// How long a job of check_g1 waits for its workers [s].
constexpr double kG1LimitS = kTsan ? 60.0 : 10.0;

/// G1 on `pool` (max_participants() participants, its workers started): for every cap c, in a block at
/// the maximum, every participant below c runs the job with call.participants == c, its own record as
/// wait_ctx, and the generation run() published; no worker at or above c enters it. Then a job at the
/// top cap in a block of one: only the caller runs it, and still with the cap given.
template <class Pool>
void check_g1(const char* what, Pool& pool) {
  const int top = pool.max_participants();
  Deadline deadline;
  ArrivalProbe g;
  g.deadline = &deadline;
  bdsmtest::Watchdog wd = guard(what, pool);
  std::uint64_t block = 0;
  for (int round = 0; round < 3; ++round) {
    for (int c = 1; c <= top; ++c) {
      INFO(what << ": round " << round << ", cap " << c << " of " << top);
      g.clear();
      g.wait_for_workers = true;
      REQUIRE(pool.begin_block(block++, top) == Status::ok);
      g.epoch = deadline.arm(kG1LimitS);
      REQUIRE(pool.run(bdsm::rt::Job{&bdsmtest::block_pool::arrival_job, &g}, c) == Status::ok);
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
          REQUIRE(g.wait_ctx[i].load(std::memory_order_relaxed) == &pool.record(p).clock);
        } else {
          REQUIRE(g.generation[i].load(std::memory_order_relaxed) == 0);  // outside the cap: never entered
        }
      }
      wd.tick();
    }
  }
  // A job's cap above its block's: the workers the block left out are absent, and the caller's call
  // still carries the cap given.
  g.clear();
  g.wait_for_workers = false;
  REQUIRE(pool.begin_block(block++, 1) == Status::ok);
  REQUIRE(pool.run(bdsm::rt::Job{&bdsmtest::block_pool::arrival_job, &g}, top) == Status::ok);
  pool.end_block();
  pool.quiesce();
  REQUIRE(g.cap[0].load(std::memory_order_relaxed) == top);
  REQUIRE(g.arrived.load(std::memory_order_relaxed) == 0);
  for (int p = 1; p < top; ++p) REQUIRE(g.generation[static_cast<std::size_t>(p)].load() == 0);
}

/// A raw job whose participants hold the group of cores that their JobCall names against the one on which
/// they find themselves a moment later. The caller stays for a while, so that workers can come.
struct Where {
  /// Participants, by what they found.
  struct Count {
    std::atomic<int> same{0}, other{0};
  };
  bdsm::pools::CoreGroups groups{bdsm::pools::read_topology()};  ///< this machine's
  Count caller, workers;
  std::atomic<int> caller_away{0};  ///< how often the caller found itself on another group than the first
  std::atomic<int> none{0};         ///< participants whose group does not exist
};
/// Where's job function.
void where_job(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
  Where& w = *static_cast<Where*>(call.ctx);
  const auto one = [](std::atomic<int>& n) { n.fetch_add(1, std::memory_order_relaxed); };
  const int here = w.groups.here();
  Where::Count& mine = call.participant == 0 ? w.caller : w.workers;
  one(call.core_group == here ? mine.same : mine.other);
  if (call.core_group < 0 || call.core_group >= w.groups.count()) one(w.none);
  if (call.participant != 0) return;
  if (here != 0) one(w.caller_away);
  for (int i = 0; i < 1000; ++i) bdsm::rt::cpu_relax();
}
/// Such jobs through a pool, until its workers have taken part a thousand times and the caller has been on
/// another group than the first a hundred times. Nobody can send a thread there, but a new one may begin
/// anywhere. So one caller follows another: 40 of them at the most, for the system may keep all on one group.
template <class Pool>
void check_where(const char* what, Pool& pool) {
  Where w;
  bdsmtest::Watchdog wd = guard(what, pool);
  const int top = pool.max_participants(), enough = top > 1 ? 1000 : 0;
  std::uint64_t block = 0;
  bool ok = true;
  const auto seen = [&w, enough] {
    return w.workers.same.load() + w.workers.other.load() >= enough &&
           (w.groups.count() == 1 || w.caller_away.load() >= 100);
  };
  const auto some_blocks = [&] {
    for (const std::uint64_t end = block + 20; block < end; ++block) {
      ok = ok && pool.begin_block(block, top) == Status::ok;
      for (int i = 0; i < 50; ++i) ok = ok && pool.run(bdsm::rt::Job{&where_job, &w}, top) == Status::ok;
      pool.end_block();
    }
  };
  for (int caller = 0; caller < 40 && (caller == 0 || !seen()); ++caller) {
    std::thread(some_blocks).join();
    wd.tick();
  }
  pool.quiesce();
  INFO(what << ": " << w.groups.count() << " groups; the caller " << w.caller.same << " times as told and "
            << w.caller.other << " times elsewhere (" << w.caller_away
            << " times on another than the first), "
            << "the workers " << w.workers.same << " and " << w.workers.other);
  CHECK((ok && w.none.load() == 0));
  CHECK(9 * w.caller.other.load() < w.caller.same.load());
  CHECK((top == 1 || 9 * w.workers.other.load() < w.workers.same.load()));
}

}  // namespace

// ===========================================================================================================
// Construction, start and stop
// ===========================================================================================================

// The timing a pool resolves (resolved_timing): zeros, negatives and NaN take the defaults, a spin pool's
// and a parking pool's spin caps differ, and every value is clamped into its documented range.
TEST_CASE("block pool: the timing resolved: defaults by kind, clamps, NaN", "[pool][block_pool]") {
  using bdsm::pools::resolved_timing;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const PoolTiming spin = resolved_timing(PoolTiming{}, false);
  CHECK(spin.spin_cap_s == bdsm::pools::kSpinPoolSpinCapS);
  CHECK(spin.rest_after_s == bdsm::pools::kRestAfterS);
  CHECK(spin.rest_min_s == bdsm::pools::kRestMinS);
  CHECK(spin.give_up_s == bdsm::pools::kGiveUpS);
  CHECK(resolved_timing(PoolTiming{}, true).spin_cap_s == bdsm::pools::kParkingSpinCapS);
  const PoolTiming bad = resolved_timing(PoolTiming{nan, -1.0, nan, nan}, true);
  CHECK(bad.spin_cap_s == bdsm::pools::kParkingSpinCapS);
  CHECK(bad.rest_after_s == bdsm::pools::kRestAfterS);
  CHECK(bad.rest_min_s == bdsm::pools::kRestMinS);
  CHECK(bad.give_up_s == bdsm::pools::kGiveUpS);
  CHECK(resolved_timing(PoolTiming{0.0, 0.0, 0.0, 0.0}, false).give_up_s == bdsm::pools::kGiveUpS);
  const PoolTiming high = resolved_timing(PoolTiming{1e9, 1e9, 1e9, 1e9}, false);
  CHECK(high.spin_cap_s == bdsm::pools::kMaxTimingS);
  CHECK(high.rest_after_s == bdsm::pools::kMaxTimingS);
  CHECK(high.rest_min_s == bdsm::pools::kMaxTimingS);  // at most rest_after
  CHECK(high.give_up_s == bdsm::pools::kMaxTimingS);
  const PoolTiming low = resolved_timing(PoolTiming{1e-12, 1e-12, 0.5, 1e-12}, false);
  CHECK(low.spin_cap_s == bdsm::pools::kMinSpinCapS);
  CHECK(low.rest_after_s == bdsm::pools::kMinRestAfterS);
  CHECK(low.rest_min_s == bdsm::pools::kMinRestAfterS);  // clamped below rest_after
  CHECK(low.give_up_s == bdsm::pools::kMinGiveUpS);
  CHECK(resolved_timing(PoolTiming{0.01, 0.2, 0.0}, false).rest_min_s == 0.0);
  // A pool keeps what it resolved; its maximum is clamped into 1 .. 64.
  CHECK(OfflinePool(4, PoolTiming{nan, 0.5, 1e-3}).timing().rest_after_s == 0.5);
  CHECK(OfflinePool(0).max_participants() == 1);
  CHECK(OfflinePool(-3).max_participants() == 1);
  CHECK(SpinPool(1000).max_participants() == bdsm::rt::JobPlan::kMaxParticipants);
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
  bdsmtest::Watchdog wd = guard("start and stop", pool, &job);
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
      for (int j = 0; j < 2; ++j) job_and_twin(job, twin, rng, 1 + static_cast<int>(rng() % 4));
      pool.end_block();
      CHECK(pool.last_block().admitted == workers);
      wd.tick();
    }
    pool.stop();
    REQUIRE(pool.workers() == 0);
    // Stopped: the maximum kept; a block at 4 and jobs at caps up to 4 run on the caller alone.
    REQUIRE(pool.max_participants() == 4);
    REQUIRE(pool.begin_block(block++, 4) == Status::ok);
    job_and_twin(job, twin, rng, 4);
    pool.end_block();
    CHECK(pool.last_block().admitted == 0);
    CHECK(pool.last_block().joined == 0);
    wd.tick();
  }
}

namespace {

/// `cycles` start-stop cycles on a pool of `p`: each starts 1 .. p - 1 workers (every one reported in its
/// class), runs one or two blocks at a random P with a job each (against the twin), and stops (every
/// worker joined, its phase stopped). Returns the seconds the cycles took.
template <class Pool>
double start_stop_cycles(const char* what, int p, int cycles, std::uint64_t seed, const PoolTiming& timing) {
  INFO(what << " at P = " << p);
  Pool pool(p, timing);
  const Shape shape{3, true, true, p};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard(what, pool, &job);
  std::mt19937_64 rng(seed);
  std::uint64_t block = 0;
  const auto t0 = std::chrono::steady_clock::now();
  for (int c = 0; c < cycles; ++c) {
    INFO("cycle " << c);
    const int workers = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(p - 1));
    REQUIRE(pool.start(WorkerSetup{}, workers) == Status::ok);
    REQUIRE(pool.workers() == workers);
    REQUIRE(pool.class_matched() == workers);
    const int blocks = 1 + static_cast<int>(rng() % 2);
    for (int b = 0; b < blocks; ++b) {
      const int block_p = 2 + static_cast<int>(rng() % static_cast<std::uint64_t>(p - 1));
      REQUIRE(pool.begin_block(block++, block_p) == Status::ok);
      job_and_twin(job, twin, rng, 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(p)));
      pool.end_block();
      REQUIRE(pool.last_block().admitted == std::min(block_p - 1, workers));
    }
    pool.stop();
    REQUIRE(pool.workers() == 0);
    for (int w = 1; w <= workers; ++w) REQUIRE(pool.phase(w) == WorkerPhase::stopped);
    wd.tick();
  }
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

}  // namespace

// Claim: start() and stop() survive 1,000 cycles with blocks between them, on both pools: every start
// reports its workers, every stop joins them, every job keeps the twin's bits. Method: start_stop_cycles
// at P = min(4, the spin pool's range) and 4 (BDSM_P6_CYCLES cycles, 1,000 by default); the time per
// cycle is reported, not judged.
TEST_CASE("block pool: 1,000 start-stop cycles with blocks between them, on both pools",
          "[pool][block_pool][lifecycle][tsan]") {
  const int cycles = env_int("BDSM_P6_CYCLES", 1000);
  const int spin_p = std::min(4, max_spin_p());
  if (spin_p >= 2) {
    const double s = start_stop_cycles<SpinPool>("start-stop cycles, BlockPool<SpinWait>", spin_p, cycles,
                                                 501, spin_timing());
    WARN("BlockPool<SpinWait> at P = " << spin_p << ": " << cycles << " start-stop cycles in " << s << " s ("
                                       << 1e3 * s / cycles << " ms each)");
  }
  const double s =
      start_stop_cycles<OfflinePool>("start-stop cycles, OfflinePool", 4, cycles, 502, PoolTiming{});
  WARN("OfflinePool at P = 4: " << cycles << " start-stop cycles in " << s << " s (" << 1e3 * s / cycles
                                << " ms each)");
}

// Claim: the lifecycle fuzz (block_pool_fixture.hpp's lifecycle_fuzz): from one caller, random start
// (counts and setups refused among them), stop (inside blocks too), blocks, jobs, caps, raw and nested
// runs, misuse from inside a job, quiesce, rebinding and the front end's stamps; every status the
// documented one, no hang (the watchdog), every job that runs its twin's bits, every block's statistics
// consistent. Method: BDSM_P6_FUZZ_SEEDS seeds (3) of BDSM_P6_FUZZ_STEPS steps (2,000; 600 under
// ThreadSanitizer) on each pool, every operation covered.
TEST_CASE(
    "block pool: the lifecycle fuzz from one caller on both pools: refusals as documented, no hang, "
    "the twin's bits",
    "[pool][block_pool][lifecycle][fuzz][tsan]") {
  const int seeds = env_int("BDSM_P6_FUZZ_SEEDS", 3);
  const int steps = env_int("BDSM_P6_FUZZ_STEPS", kTsan ? 600 : 2000);
  bdsmtest::block_pool::FuzzCounts all;
  auto add = [&all](const bdsmtest::block_pool::FuzzCounts& n) {
    all.starts += n.starts;
    all.starts_refused += n.starts_refused;
    all.stops += n.stops;
    all.begins += n.begins;
    all.begins_refused += n.begins_refused;
    all.admitted += n.admitted;
    all.joined += n.joined;
    all.ends += n.ends;
    all.jobs += n.jobs;
    all.jobs_refused += n.jobs_refused;
    all.nested += n.nested;
    all.raw_refused += n.raw_refused;
    all.misuse_in_job += n.misuse_in_job;
    all.quiesces += n.quiesces;
    all.rebinds += n.rebinds;
    all.stamps += n.stamps;
    all.strikes += n.strikes;
    all.applied += n.applied;
  };
  for (int s = 0; s < seeds; ++s) {
    INFO("fuzz seed " << s);
    const int spin_max = std::min(4, max_spin_p());
    add(bdsmtest::block_pool::lifecycle_fuzz<SpinPool>("lifecycle fuzz, BlockPool<SpinWait>", 900U + s, steps,
                                                       spin_max, spin_timing()));
    add(bdsmtest::block_pool::lifecycle_fuzz<OfflinePool>("lifecycle fuzz, OfflinePool", 950U + s, steps, 4,
                                                          PoolTiming{}));
  }
  WARN("lifecycle fuzz: starts " << all.starts << " (refused " << all.starts_refused << "), stops "
                                 << all.stops << ", blocks " << all.begins << " (refused "
                                 << all.begins_refused << "), ends " << all.ends
                                 << " (of blocks that admitted "
                                 << "a worker " << all.admitted << ", that one joined " << all.joined
                                 << "), jobs " << all.jobs << " (refused " << all.jobs_refused << ", nested "
                                 << all.nested << "), raw refused " << all.raw_refused << ", misuse in a job "
                                 << all.misuse_in_job << ", quiesces " << all.quiesces << ", rebinds "
                                 << all.rebinds << ", stamps " << all.stamps);
  CHECK(all.starts > 0);
  CHECK(all.starts_refused > 0);
  CHECK(all.stops > 0);
  CHECK(all.begins > 0);
  CHECK(all.begins_refused > 0);
  CHECK(all.ends > 0);
  CHECK(all.admitted > 0);
  CHECK(all.joined > 0);
  CHECK(all.jobs > 0);
  CHECK(all.jobs_refused > 0);
  CHECK(all.nested > 0);
  CHECK(all.raw_refused > 0);
  CHECK(all.misuse_in_job > 0);
  CHECK(all.quiesces > 0);
  CHECK(all.rebinds > 0);
  CHECK(all.stamps > 0);
}

// ===========================================================================================================
// Level 0: identity, the published cap, and the shared checks
// ===========================================================================================================

// Identity, the plan's Level 0 for the pools: SynthJob's jobs give the serial twin's bits through
// BlockPool<SpinWait> at every P up to the cores and through OfflinePool at every P, above the cores too
// where ThreadSanitizer is off (under it, P = 2 and 4, as for ParkWait in the test pool); random caps per
// block and per job, blocks of one, a stopped pool. Coverage below the cores: every worker runs units.
// Two configurations force the paths a plain drive seldom takes:
// - early parks and second wakes: OfflinePool with a 3 ms pause between the jobs of every third block,
//   longer than its 2 ms spin cap, so its workers park early and run() wakes them through the rejoin bit
//   (both counted: the configuration fails if either is 0);
// - rests: with the default timing the workers rarely rest here (every seventh block's twin check and
//   the blocks of one leave them parked 100 us or more, longer than rest_min, well within every 100 ms:
//   0 rests in 20,000 jobs per configuration, 2026-12-20), so one configuration of each pool forces them:
//   a park counts as blocking only if it lasted 1 ms, a worker that has not blocked for 1 ms rests, and
//   every block lasts 2 ms at least (the caller's own work), so a worker that joins one block rests at
//   the next unless it blocked between them. Without the 2 ms the rests depended on the load: at a
//   1-minute load of 22 every park between blocks lasted 1 ms and the spin pool's configuration saw none
//   (2026-12-20).
// Under ThreadSanitizer the spin pool's spin cap is 1 s (spin_timing()).
TEST_CASE(
    "block pool: SynthJob's serial twin's bits through BlockPool<SpinWait> at every P up to the cores and "
    "OfflinePool at every P, above the cores too; early parks, second wakes and rests keep them",
    "[pool][block_pool][identity][tsan]") {
  const int jobs = env_int("BDSM_P3_JOBS", kTsan ? 150 : 300);
  for (int p = 1; p <= max_spin_p(); ++p) {
    Drive d;
    d.participants = p;
    d.jobs = jobs;
    d.seed = 7000U + static_cast<unsigned>(p);
    check_identity<SpinPool>("BlockPool<SpinWait>", p, d, spin_timing());
  }
  std::vector<int> offline_ps;
  if (kTsan) {
    offline_ps = {2, 4};
  } else {
    for (int p = 1; p <= max_p(); ++p) offline_ps.push_back(p);
    const int above = std::min(cores() + 2, 16);
    if (above > max_p()) offline_ps.push_back(above);  // above the cores: ParkWait's case
  }
  for (const int p : offline_ps) {
    Drive d;
    d.participants = p;
    d.jobs = jobs;
    d.seed = 8000U + static_cast<unsigned>(p);
    d.coverage = p <= cores();
    check_identity<OfflinePool>("OfflinePool", p, d, PoolTiming{});
  }
  const int offline_p = kTsan ? 4 : std::min(4, max_p());
  if (offline_p >= 2) {
    Drive d;
    d.participants = offline_p;
    d.jobs = jobs;
    d.seed = 8500U + static_cast<unsigned>(offline_p);
    d.coverage = offline_p <= cores();
    d.pause_s = 0.003;
    const Totals t =
        check_identity<OfflinePool>("OfflinePool, early parks and second wakes", offline_p, d, PoolTiming{});
    CHECK(t.early_parks > 0);
    CHECK(t.rejoins > 0);
  }
  PoolTiming resting = spin_timing();
  resting.rest_after_s = 1e-3;
  resting.rest_min_s = 1e-3;
  const int spin_p = std::min(4, max_spin_p());
  if (spin_p >= 2) {
    Drive d;
    d.participants = spin_p;
    d.jobs = jobs;
    d.seed = 9000U + static_cast<unsigned>(spin_p);
    d.busy_s = 0.002;
    CHECK(check_identity<SpinPool>("BlockPool<SpinWait>, rests forced", spin_p, d, resting).rested > 0);
  }
  if (offline_p >= 2) {
    Drive d;
    d.participants = offline_p;
    d.jobs = jobs;
    d.seed = 9100U + static_cast<unsigned>(offline_p);
    d.coverage = offline_p <= cores();
    d.busy_s = 0.002;
    resting.spin_cap_s = 0.0;  // the offline pool's own
    CHECK(check_identity<OfflinePool>("OfflinePool, rests forced", offline_p, d, resting).rested > 0);
  }
}

// The published cap (G1; executor.hpp's run()): at every cap, every participant's JobCall carries the cap
// run() was given and its own record as wait_ctx, on both pools; the workers outside the cap never enter
// the job. A pool that published a smaller cap (the mutant W5) would leave a worker of the cap out (its
// arrival missing, the deadline passed) or hand it the smaller cap. The rest rule is held off (rest_after
// 60 s), so that every admitted worker joins each block, and each job waits up to 10 s (60 s under
// ThreadSanitizer) for its workers: margins, not measurements (here every worker arrives within the
// job's spin). The workers spin in a block for as long as that, so that none has parked early when its job
// comes. With the pools' own spin caps, a caller that loses its core between begin_block and run() can come
// too late: the spin pool's workers have left for good, and one of the offline pool's that parks just as
// run() looks for parked ones sleeps through this job, as the pool documents (PR #33's float job on 4
// vCPUs: 5 of 6 came; with a caller 2 ms late on purpose, in 16 of 8,000 blocks on an M2 Pro, 2026-12-22).
TEST_CASE("block pool: every participant's JobCall carries the cap run() was given, at every cap",
          "[pool][block_pool][g1][W5][tsan]") {
  PoolTiming timing = no_rest();
  timing.spin_cap_s = kG1LimitS;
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

// Every participant's JobCall names the group of cores that its thread is on (core_group.hpp), the caller's
// too. The system may move a thread between the pool's look and the job's, so a few may find themselves
// elsewhere: fewer than one of ten here. On a machine with one group, as every virtual one is, all are told
// 0, and that is all this shows there; nor does it show more of the caller where the system keeps that on the
// first group all the time.
TEST_CASE("block pool: every participant is told on which group of cores it is", "[pool][block_pool][tsan]") {
  {
    SpinPool pool(max_spin_p(), spin_timing());
    REQUIRE(pool.start(WorkerSetup{}, pool.max_participants() - 1) == Status::ok);
    check_where("where, BlockPool<SpinWait>", pool);
  }
  {
    OfflinePool pool(max_p());
    REQUIRE(pool.start(WorkerSetup{}, pool.max_participants() - 1) == Status::ok);
    check_where("where, OfflinePool", pool);
  }
}

// The protocol's misuse fuzz (job_check.hpp's misuse_fuzz: begin_block, end_block and run with caps and
// lengths in and out of range, R12 from inside, preference maps, rebinding, a re-init refused) through
// both pools, with every worker started: refusals as documented, otherwise the twin's bits. The spin
// pool never runs more workers than the cores allow; caps above them find those workers absent.
TEST_CASE(
    "block pool: the protocol's misuse fuzz through both pools: refusals as documented, the twin's bits",
    "[pool][block_pool][fuzz][tsan]") {
  const int seeds = env_int("BDSM_PROTOCOL_FUZZ_SEEDS", 2);
  const int steps = env_int("BDSM_PROTOCOL_FUZZ_STEPS", kTsan ? 300 : 600);
  for (int s = 0; s < seeds; ++s) {
    INFO("fuzz seed " << s);
    {
      SpinPool pool(4, spin_timing());
      REQUIRE(pool.start(WorkerSetup{}, std::min(3, max_spin_p() - 1)) == Status::ok);
      bdsmtest::Watchdog wd = guard("misuse fuzz, BlockPool<SpinWait>", pool);
      bdsmtest::job::misuse_fuzz<SpinWait>(pool, 1810U + static_cast<unsigned>(s), steps,
                                           [&wd] { wd.tick(); });
    }
    {
      OfflinePool pool(4);
      REQUIRE(pool.start(WorkerSetup{}, 3) == Status::ok);
      bdsmtest::Watchdog wd = guard("misuse fuzz, OfflinePool", pool);
      bdsmtest::job::misuse_fuzz<OfflinePool::Wait>(pool, 1830U + static_cast<unsigned>(s), steps,
                                                    [&wd] { wd.tick(); });
    }
  }
}

// R12 through the plan (job_check.hpp's nested_run_check): run() called from inside a job at P = 1 and 2
// is refused before it writes anything, on both pools: the twin's bits, last_fault() kept.
TEST_CASE("block pool: R12 through the plan at P = 1 and 2 on both pools: refused before it writes anything",
          "[pool][block_pool][r12][tsan]") {
  for (const int p : {1, 2}) {
    INFO("P = " << p);
    if (p <= max_spin_p()) {
      SpinPool pool(p, spin_timing());
      REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
      bdsmtest::Watchdog wd = guard("R12 through the plan, BlockPool<SpinWait>", pool);
      bdsmtest::job::nested_run_check<SpinWait>(pool, p, 1600U + static_cast<unsigned>(p), 24,
                                                [&wd] { wd.tick(); });
    }
    OfflinePool pool(p);
    REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
    bdsmtest::Watchdog wd = guard("R12 through the plan, OfflinePool", pool);
    bdsmtest::job::nested_run_check<OfflinePool::Wait>(pool, p, 1620U + static_cast<unsigned>(p), 24,
                                                       [&wd] { wd.tick(); });
  }
}

// The counts across their 2^32 wrap (job_check.hpp's wrap_check: seeded 16 and 8 below it, every
// participant's count taken across it): the twin's bits through BlockPool<SpinWait> at every P up to the
// cores, and OfflinePool at P = 2 and min(4, the range).
TEST_CASE("block pool: the counts across their 2^32 wrap through both pools: the twin's bits",
          "[pool][block_pool][wrap][tsan]") {
  for (int p = 1; p <= max_spin_p(); ++p) {
    INFO("BlockPool<SpinWait>, P = " << p);
    SpinPool pool(p, spin_timing());
    REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
    bdsmtest::Watchdog wd = guard("the counts across their wrap, BlockPool<SpinWait>", pool);
    bdsmtest::job::wrap_check<SpinWait>(pool, p, 1800U + static_cast<unsigned>(p), 60, [&wd] { wd.tick(); });
  }
  for (const int p : {2, std::min(4, max_p())}) {
    if (p < 2) continue;
    INFO("OfflinePool, P = " << p);
    OfflinePool pool(p);
    REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
    bdsmtest::Watchdog wd = guard("the counts across their wrap, OfflinePool", pool);
    bdsmtest::job::wrap_check<OfflinePool::Wait>(pool, p, 1850U + static_cast<unsigned>(p), 60,
                                                 [&wd] { wd.tick(); });
  }
}

// ===========================================================================================================
// The fence pairing, stopped between its steps (the hold points)
// ===========================================================================================================

namespace {

/// The settle before a caller held at its hold point is released (the plan's 20 ms: a worker's entry into the
/// futex cannot be observed, so "deterministic" here means bounded), stretched by kSlow under sanitizers.
constexpr double kSettleS = 0.02;

/// D6b's order (the P6 plan; the mutant W2): the worker held before it counts itself as a sleeper; the
/// caller enters begin_block and stops at its hold point; the worker released. In the pool's order the
/// caller stored the word before its hold, so the worker's reload finds the block and it joins. In D6b's
/// order (the sleeper count read before the word's store) the caller has read no sleeper, the worker
/// loads the old word and parks: the test waits for its phase, then 20 ms more, releases the caller, and
/// the worker must join that block within 2 s. P = 2, one worker.
template <class Wait>
void check_d6b(const char* what) {
  INFO(what);
  using Pool = BlockPool<Wait, TestHolds>;
  Pool pool(2, no_rest());
  TestHolds& h = pool.holds();
  OnExit release_all{[&h] {
    h.before_count_at[1].release();
    h.sleeper_read.release();
  }};
  h.before_count_at[1].arm();
  REQUIRE(pool.start(WorkerSetup{}, 1) == Status::ok);
  bdsmtest::Watchdog wd = guard(what, pool);
  // 1. The worker held before it counts itself: no sleeper.
  REQUIRE(wait_until([&h] { return h.before_count_at[1].is_holding(); }, kJoinBoundS * kSlow));
  REQUIRE(pool.sleepers() == 0);
  // 2. The caller in begin_block, held at its point (after the word's store, in the pool's order).
  h.sleeper_read.arm();
  Status begun = Status::not_ready;
  Joined caller{std::thread([&pool, &begun] { begun = pool.begin_block(0, 2); })};
  const bool caller_held = wait_until([&h] { return h.sleeper_read.is_holding(); }, kJoinBoundS * kSlow);
  // 3. The worker released: it counts itself, fences and reloads the word; it joins (the pool's order)
  //    or parks on the old word (D6b's). Then 20 ms, so a worker that parks is in its wait.
  h.before_count_at[1].release();
  const bool moved = wait_until(
      [&pool] {
        const WorkerPhase phase = pool.phase(1);
        return phase == WorkerPhase::parked || phase == WorkerPhase::in_block ||
               phase == WorkerPhase::in_fn || pool.worker_counts(1).joins > 0;
      },
      kJoinBoundS * kSlow);
  std::this_thread::sleep_for(std::chrono::duration<double>(kSettleS * kSlow));
  // 4. The caller released: the worker must join the block within 2 s.
  h.sleeper_read.release();
  caller.join();
  REQUIRE(caller_held);
  REQUIRE(begun == Status::ok);
  CHECK(moved);
  const bool joined = wait_until([&pool] { return pool.worker_counts(1).joins >= 1; }, kJoinBoundS * kSlow);
  CHECK(joined);  // W2: the worker sleeps on the old word through the block
  pool.end_block();
  if (joined) CHECK(pool.last_block().joined == 1);
  wd.tick();
}

/// The worker's half of the pairing: a worker held after it counted itself as a sleeper (before its
/// fence and reload) while begin_block runs unheld: begin_block reads the sleeper and wakes once, and the
/// released worker's reload finds the block: it joins. P = 2, one worker.
template <class Wait>
void check_worker_half(const char* what) {
  INFO(what);
  using Pool = BlockPool<Wait, TestHolds>;
  auto rec = std::make_unique<Recorder>();
  Pool pool(2, no_rest());
  pool.set_observer(rec.get());
  TestHolds& h = pool.holds();
  OnExit release_all{[&h] { h.after_count_at[1].release(); }};
  h.after_count_at[1].arm();
  REQUIRE(pool.start(WorkerSetup{}, 1) == Status::ok);
  bdsmtest::Watchdog wd = guard(what, pool);
  // 1. The worker held after it counted itself.
  REQUIRE(wait_until([&h] { return h.after_count_at[1].is_holding(); }, kJoinBoundS * kSlow));
  REQUIRE(pool.sleepers() == 1);
  // 2. begin_block, unheld: it reads the sleeper and wakes, once.
  REQUIRE(pool.begin_block(0, 2) == Status::ok);
  CHECK(rec->wakes(0) == 1);
  // 3. The worker released: its fence, then its reload, finds the block open.
  h.after_count_at[1].release();
  CHECK(wait_until([&pool] { return pool.worker_counts(1).joins >= 1; }, kJoinBoundS * kSlow));
  pool.end_block();
  CHECK(pool.last_block().wakes == 1);
  CHECK(pool.last_block().joined == 1);
  wd.tick();
}

/// D6a's case (the mutant W1), by the shim's count (the observer's note_wake): begin_block wakes only in
/// blocks where a worker sleeps. Block 0: both workers held before they count themselves, so nothing
/// sleeps: no wake (they are released and join it anyway). Block 1: both parked: one wake. Block 2, of one
/// participant, both parked: no word change, no wake. Block 3, on the pool stopped: nothing sleeps, no
/// wake. P = 3, two workers.
template <class Wait>
void check_d6a(const char* what) {
  INFO(what);
  using Pool = BlockPool<Wait, TestHolds>;
  auto rec = std::make_unique<Recorder>();
  Pool pool(3, no_rest());
  pool.set_observer(rec.get());
  TestHolds& h = pool.holds();
  OnExit release_all{[&h] {
    h.before_count_at[1].release();
    h.before_count_at[2].release();
  }};
  h.before_count_at[1].arm();
  h.before_count_at[2].arm();
  REQUIRE(pool.start(WorkerSetup{}, 2) == Status::ok);
  bdsmtest::Watchdog wd = guard(what, pool);
  const double bound = kJoinBoundS * kSlow;
  // Block 0: nothing sleeps.
  REQUIRE(wait_until([&h] { return h.before_count_at[1].is_holding() && h.before_count_at[2].is_holding(); },
                     bound));
  REQUIRE(pool.sleepers() == 0);
  REQUIRE(pool.begin_block(0, 3) == Status::ok);
  CHECK(rec->wakes(0) == 0);  // W1: a wake with nobody asleep
  h.before_count_at[1].release();
  h.before_count_at[2].release();
  CHECK(wait_until([&pool] { return pool.worker_counts(1).joins >= 1 && pool.worker_counts(2).joins >= 1; },
                   bound));
  pool.end_block();
  CHECK(pool.last_block().wakes == 0);
  CHECK(pool.last_block().joined == 2);
  wd.tick();
  // Block 1: both asleep: one wake.
  REQUIRE(wait_until([&pool] { return bdsmtest::block_pool::all_parked(pool, 2); }, bound));
  std::this_thread::sleep_for(std::chrono::duration<double>(kSettleS * kSlow));
  REQUIRE(pool.begin_block(1, 3) == Status::ok);
  CHECK(rec->wakes(1) == 1);
  CHECK(wait_until([&pool] { return pool.worker_counts(1).joins >= 2 && pool.worker_counts(2).joins >= 2; },
                   bound));
  pool.end_block();
  CHECK(pool.last_block().wakes == 1);
  wd.tick();
  // Block 2: a block of one, both asleep: no word change, no wake.
  REQUIRE(wait_until([&pool] { return bdsmtest::block_pool::all_parked(pool, 2); }, bound));
  std::this_thread::sleep_for(std::chrono::duration<double>(kSettleS * kSlow));
  REQUIRE(pool.begin_block(2, 1) == Status::ok);
  pool.end_block();
  CHECK(rec->wakes(2) == 0);
  CHECK(pool.last_block().wakes == 0);
  // Block 3: the pool stopped, nothing sleeps: no wake.
  pool.stop();
  REQUIRE(pool.sleepers() == 0);
  REQUIRE(pool.begin_block(3, 3) == Status::ok);
  pool.end_block();
  CHECK(rec->wakes(3) == 0);  // W1 again
  CHECK(pool.last_block().wakes == 0);
}

}  // namespace

// Claim: D6b's order is caught, on both pools (check_d6b). TSan models no fence, so the pairing's order
// has no other test; the hold points replay the planted defect's interleaving, bounded by 20 ms and 2 s.
TEST_CASE(
    "block pool: the fence pairing, D6b's order: a worker that counts itself as begin_block stores "
    "the word joins the block",
    "[pool][block_pool][fence][W2][tsan]") {
  check_d6b<SpinWait>("D6b's order, BlockPool<SpinWait, TestHolds>");
  check_d6b<OfflinePool::Wait>("D6b's order, BlockPool<ParkWait<UnitCount>, TestHolds>");
}

// Claim: the worker's half of the pairing, on both pools (check_worker_half): counted as a sleeper, a
// worker held before its fence is woken once and joins.
TEST_CASE(
    "block pool: the fence pairing, the worker's half: a worker held after it counted itself joins "
    "the block begin_block opens, with one wake",
    "[pool][block_pool][fence][tsan]") {
  check_worker_half<SpinWait>("the worker's half, BlockPool<SpinWait, TestHolds>");
  check_worker_half<OfflinePool::Wait>("the worker's half, BlockPool<ParkWait<UnitCount>, TestHolds>");
}

// Claim: D6a's case, on both pools (check_d6a): a wake only in blocks where a worker was asleep, by the
// shim's count, and the pool's own count (last_block().wakes) agrees.
TEST_CASE("block pool: the fence pairing, D6a's case: begin_block wakes only in blocks where a worker sleeps",
          "[pool][block_pool][fence][W1][tsan]") {
  check_d6a<SpinWait>("D6a's case, BlockPool<SpinWait, TestHolds>");
  check_d6a<OfflinePool::Wait>("D6a's case, BlockPool<ParkWait<UnitCount>, TestHolds>");
}

// ===========================================================================================================
// The rest rule
// ===========================================================================================================

namespace {

/// The rest rule's bound on a worker's processor time between two parks that blocked: twice rest_after
/// (the rule's N, 100 ms), plus 50 ms for the block in which it notices and a rest retried. A margin, not
/// a measurement: the rule itself rests a worker once rest_after of wall time has passed, or half as long
/// again if others are due with it, and its processor time is at most that (the case reports the longest
/// measured). In CI (the CI variable set) it
/// is a second: a hosted machine is a guest whose cores can be taken from it, and what passes meanwhile
/// counts there as processor time of the thread that was running (262 ms once on a Mac runner, whose other
/// stretches were 100; PR #80, 2026-12-25). Without the rule the stretch is the whole run, three seconds.
double stretch_limit_s() {
  return std::getenv("CI") != nullptr ? 1.0 : 2.0 * bdsm::pools::kRestAfterS + 0.05;
}

/// The rest rule in `seconds` of back-to-back blocks on a pool of `p` (the default timing): each block a
/// synthetic job with its twin check and at least 500 us of the caller's own work (so a worker that rests
/// one block parks at least that long: its rest blocks), the next begin_block right after end_block. Then
/// idle blocks, so that every worker closes its measurement. Per worker: parks that blocked, and the
/// longest processor time between two (Recorder's measurement) within stretch_limit_s; on Linux the same
/// for its voluntary context switches, the kernel's own count of its sleeps (the pool's rule is exact
/// there since P6.2: a rest blocks only if the futex says the worker slept); the spin pool's rest count
/// at least 1 where the pool leaves a core free (macOS's measure: it has no per-thread switch count).
/// Under the mutant W4 (no rest) a worker in back-to-back blocks never blocks for long: its stretch is
/// the whole run.
template <class Pool>
void check_rest_back_to_back(const char* what, int p, double seconds) {
  INFO(what << " at P = " << p);
  auto rec = std::make_unique<Recorder>();
  Pool pool(p);  // rest_after 100 ms, rest_min 10 us
  pool.set_observer(rec.get());
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  const Shape shape{3, true, true, p};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard(what, pool, &job);
  std::mt19937_64 rng(4242U + static_cast<unsigned>(p));
  // 1. Back to back.
  rec->begin_window();
  std::uint64_t block = 0;
  std::uint64_t rested = 0;
  const auto t0 = std::chrono::steady_clock::now();
  while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < seconds) {
    const auto b0 = std::chrono::steady_clock::now();
    REQUIRE(pool.begin_block(block, p) == Status::ok);
    job_and_twin(job, twin, rng, p);
    bdsmtest::block_pool::busy_for(
        500e-6 - std::chrono::duration<double>(std::chrono::steady_clock::now() - b0).count());
    pool.end_block();
    rested += static_cast<std::uint64_t>(pool.last_block().rested);
    ++block;
    wd.tick();
  }
  rec->end_window();
  // 2. Idle blocks: every worker makes one more event, which closes its measurement.
  auto all_closed = [&] {
    for (int w = 1; w < p; ++w) {
      if (!rec->rest(w).closed.load(std::memory_order_relaxed)) return false;
    }
    return true;
  };
  const TimeBound closing(kJoinBoundS * kSlow);
  for (int k = 0; (k < 50 || closing.left()) && !all_closed(); ++k) {
    REQUIRE(pool.begin_block(block++, p) == Status::ok);
    job_and_twin(job, twin, rng, p);
    pool.end_block();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    wd.tick();
  }
  CHECK(all_closed());
  pool.stop();
  // 3. Per worker.
  const auto limit_ns = static_cast<std::int64_t>(stretch_limit_s() * 1e9);
  for (int w = 1; w < p; ++w) {
    const bdsmtest::block_pool::RestTrack& r = rec->rest(w);
    const WorkerCounts c = pool.worker_counts(w);
    const std::int64_t stretch = r.max_stretch_cpu.load();
    const std::int64_t switchless = r.max_switchless_cpu.load();
    const std::string switches = switchless >= 0
                                     ? ", without a voluntary switch " +
                                           std::to_string(1e-6 * static_cast<double>(switchless)) + " ms (" +
                                           std::to_string(r.switches.load()) + " switches)"
                                     : std::string{};
    INFO("worker " << w << ": joins " << c.joins << ", rests " << c.rests << " (retries " << c.rest_retries
                   << "), parks noted " << r.noted_parks.load() << ", blocking " << r.blocking_parks.load()
                   << ", longest stretch " << 1e-6 * static_cast<double>(stretch) << " ms of processor time"
                   << switches);
    CHECK(r.blocking_parks.load() >= 1);
    CHECK(stretch <= limit_ns);  // W4: the whole run
#if defined(__linux__)
    // The kernel's voluntary switches: some (the rests sleep), and their longest gap within the bound.
    // Until P6.2 this gap was reported, not checked: a park that yielded in libstdc++'s wait for rest_min
    // counted as blocking without a switch (PR #20's first CI run: 385 ms on a 4-vCPU runner, the pool's
    // own measure 100.4 ms). Now a park is the futex itself and blocks only if it slept, a voluntary
    // switch (block_pool.hpp's overview, "Why Linux parks on the futex itself"). Processor time, so a
    // worker that loses its core on full cores does not stretch it.
    CHECK(r.switches.load() >= 1);
    CHECK(switchless >= 0);
    CHECK(switchless <= limit_ns);
    CHECK(c.slept >= c.rests);  // every rest that blocked slept
#endif
    // The pool's rest count (W4: 0). Where its threads fill the cores a worker may sleep often enough
    // between blocks to need no rest (the caller loses its core, and the gap outlasts the poll before a
    // park): reported there, as in the short blocks' case; the stretches above hold the rule either way.
    if (!Pool::kParking && p < cores()) CHECK(c.rests >= 1);
    if (!Pool::kParking && c.rests == 0) WARN(what << " worker " << w << ": no rest");
    WARN(what << " worker " << w << ": " << c.joins << " blocks joined of " << block << ", rests " << c.rests
              << " (retries " << c.rest_retries << "), parks that blocked " << r.blocking_parks.load()
              << ", longest processor time between them " << 1e-6 * static_cast<double>(stretch) << " ms"
              << switches);
  }
  WARN(what << ": " << block << " blocks back to back in " << seconds << " s, " << rested << " rested");
}

/// With idle time between blocks (2 ms) every worker parks after every block it joined (a park noted
/// under that block's id: one on the spin pool, at most two on a parking pool, whose workers may also
/// park early) and never rests: each park blocked, so the rule's clock never runs out. P = p, `blocks`
/// blocks, each of which waits (50 ms at most) for every worker to join before its job and, after it,
/// for every worker to park, then 2 ms.
template <class Pool>
void check_rest_idle(const char* what, int p, int blocks) {
  INFO(what << " at P = " << p);
  auto rec = std::make_unique<Recorder>();
  Pool pool(p);
  pool.set_observer(rec.get());
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  const Shape shape{3, true, true, p};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard(what, pool, &job);
  std::mt19937_64 rng(4343U + static_cast<unsigned>(p));
  int late = 0;       // blocks a worker had not joined within 50 ms (a loaded machine)
  int unsettled = 0;  // blocks after which a worker had not parked within 50 ms
  for (int b = 0; b < blocks; ++b) {
    REQUIRE(pool.begin_block(static_cast<std::uint64_t>(b), p) == Status::ok);
    // Every worker in the block before its job (bounded: a worker woken late on a loaded machine is
    // absent, and parks after the block it does join), so that each joins nearly every block.
    const bool all_in = wait_until(
        [&pool, p, b] {
          for (int w = 1; w < p; ++w) {
            if (pool.worker_counts(w).joins < static_cast<std::uint64_t>(b) + 1) return false;
          }
          return true;
        },
        0.05 * kSlow);
    if (!all_in) ++late;
    job_and_twin(job, twin, rng, p);
    pool.end_block();
    // Idle time: until every worker has parked (bounded: a worker descheduled past the idle time on a
    // loaded machine finds the next block open and rightly joins it without a park), then 2 ms.
    if (!wait_until([&pool, p] { return bdsmtest::block_pool::all_parked(pool, p - 1); }, 0.05 * kSlow)) {
      ++unsettled;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    wd.tick();
  }
  if (late + unsettled > 0) {
    WARN(what << ": of " << blocks << " blocks, " << late << " with a worker not in within 50 ms, "
              << unsettled << " with one not parked within 50 ms after it");
  }
  CHECK(
      wait_until([&pool, p] { return bdsmtest::block_pool::all_parked(pool, p - 1); }, kJoinBoundS * kSlow));
  pool.stop();
  for (int w = 1; w < p; ++w) {
    const WorkerCounts c = pool.worker_counts(w);
    INFO("worker " << w << ": joins " << c.joins << ", rests " << c.rests << ", retries " << c.rest_retries);
    CHECK(c.rests == 0);
    CHECK(c.rest_retries == 0);
    CHECK(c.joins >= static_cast<std::uint64_t>(blocks / 2));  // coverage: it took part
    int unparked = 0;  // blocks it joined with no park noted after them
    int over = 0;      // blocks with more parks than the pool allows
    for (int b = 0; b < blocks; ++b) {
      const auto id = static_cast<std::uint64_t>(b);
      if (rec->regions(w, id) > 0 && rec->parks(w, id) == 0) ++unparked;
      if (rec->parks(w, id) > (Pool::kParking ? 2U : 1U)) ++over;
    }
    CHECK(unparked <= unsettled);  // 0 unless the machine was too loaded to settle
    CHECK(over == 0);
    CHECK(rec->parks_in_region(w) == 0);
  }
}

/// A job that does nothing: the short blocks' job (check_rest_short), so that a block lasts the caller's
/// own work and still publishes one job for its workers to take.
void nop_job(const bdsm::rt::JobCall& /*call*/) noexcept BDSM_NONBLOCKING {}

/// check_rest_short's bounds, as shares of the workers' blocks (each block's workers admitted, summed
/// over the run). Margins, not measurements. Measured on 2026-12-21 (2 s per pool at P = 4, the 1-minute
/// load 5-6): with the rule as documented 0.017-0.018% of the workers' blocks sat out to rest, no rest
/// retried, and context switches in 0.15-0.29% of them; with the 100 us rest_min the P6.1 check found
/// wrong, 43-45% of each (every retried rest a sleep the kernel counted).
constexpr double kShortRestedShare = 0.01;  ///< the workers' blocks sat out to rest: at most 1%
constexpr double kShortRetryShare = 0.01;   ///< the rests that did not block (retried): at most 1%
/// The workers' blocks missed (absent) above which the workers lose their cores: 5%. On a quiet machine they
/// miss well under 1%.
constexpr double kShortAbsentShare = 0.05;
/// The process's context switches: at most 10%. Checked in optimized builds without a sanitizer only: in
/// the others the caller's own code between two blocks can outlast the poll before a park (4 us), so that
/// workers sleep between blocks, as the pool means them to. And only where the workers keep their cores: a
/// worker that loses its core is a switch of the process's too, and says nothing of the rule. (GitHub's Mac
/// of 3 virtual cores, P = 3, 2026-12-26: absent from 43% of the blocks, switches in 10.2%, 13 rests.)
/// Nothing is lost by that. On a machine so busy the old mistake shows in none of these shares: at a load of
/// 55 it had 0.5% of the blocks rested at most, 0.5% retried and 2 to 8% with a switch, as the right rule
/// has.
constexpr double kShortSwitchShare = 0.10;

/// The rest rule in `seconds` of back-to-back blocks of `block_s` each, shorter than 100 us, on a pool of
/// `p` with the default timing: each block one job that does nothing and the caller's own work until
/// block_s has passed, the next begin_block right after end_block. With 100 us as rest_min, a rest that
/// sat out the rest of such a block slept in the kernel, yet was counted as not blocking and retried, so
/// each worker sat out every other block and begin_block woke a sleeping worker in nearly every block (the
/// P6.1 check's finding). Checks: per worker, rests that blocked, at least one where the worker must rest
/// (not in a slow build, nor where the pool's threads fill the cores, nor where the workers missed more than
/// kShortAbsentShare of their blocks, a loaded machine: there one with none is reported; the mutant W4, no
/// rest, is the back-to-back case's) and at most one per rest_after (a rest that blocked restarts the
/// rule's clock); on Linux, a sleep behind every rest that blocked; the workers' blocks sat out to rest and
/// the rests retried, each at most kShortRestedShare and kShortRetryShare of the workers' blocks; the
/// process's context switches over the run (process_switches: a worker's sleep and wake are one) at most
/// kShortSwitchShare of them, so most blocks wake no sleeping worker (not in a slow build, nor on a loaded
/// machine), and at least the rests that blocked, each a sleep the kernel saw. Reported: the shares joined,
/// absent and rested, the blocks with a rest, begin_block's median time, and the counts.
template <class Pool>
void check_rest_short(const char* what, int p, double seconds, double block_s) {
  INFO(what << " at P = " << p << ", blocks of " << 1e6 * block_s << " us back to back");
  Pool pool(p);  // the default timing: the rule's rest_after and rest_min as documented
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  bdsmtest::Watchdog wd = guard(what, pool);
  // begin_block's time on the caller, in a histogram of 50 ns bins up to 20 us (the last bin holds the
  // rest), so the loop allocates nothing and asserts nothing per block.
  constexpr std::size_t kBins = 400;
  std::array<std::uint32_t, kBins> begin_ns{};
  std::uint64_t blocks = 0;
  std::uint64_t refused = 0;
  std::uint64_t admitted = 0;
  std::uint64_t joined = 0;
  std::uint64_t rested = 0;
  std::uint64_t absent = 0;
  std::uint64_t with_rest = 0;
  std::uint64_t notified = 0;
  const long switches0 = bdsmtest::block_pool::process_switches();
  const auto t0 = std::chrono::steady_clock::now();
  const auto block =
      std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(block_s));
  while (std::chrono::steady_clock::now() - t0 < std::chrono::duration<double>(seconds)) {
    const auto b0 = std::chrono::steady_clock::now();
    if (pool.begin_block(blocks, p) != Status::ok) ++refused;
    const auto b1 = std::chrono::steady_clock::now();
    if (pool.run(bdsm::rt::Job{&nop_job, nullptr}, p) != Status::ok) ++refused;
    while (std::chrono::steady_clock::now() - b0 < block) bdsm::rt::cpu_relax();
    pool.end_block();
    const BlockStats& s = pool.last_block();
    admitted += static_cast<std::uint64_t>(s.admitted);
    joined += static_cast<std::uint64_t>(s.joined);
    rested += static_cast<std::uint64_t>(s.rested);
    absent += static_cast<std::uint64_t>(s.absent);
    with_rest += s.rested > 0 ? 1U : 0U;
    notified += s.wakes > 0 ? 1U : 0U;
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(b1 - b0).count();
    ++begin_ns[std::min(static_cast<std::size_t>(ns / 50), kBins - 1)];
    ++blocks;
    wd.tick();
  }
  const long switches1 = bdsmtest::block_pool::process_switches();
  pool.stop();
  std::uint64_t rests = 0;
  std::uint64_t retries = 0;
  const auto share = [admitted](std::uint64_t n) {
    return admitted == 0 ? 0.0 : static_cast<double>(n) / static_cast<double>(admitted);
  };
  // Where a worker may never need a rest here: wherever it loses its core often enough that its parks
  // block, as where the pool's threads fill the cores (main's CI run at 224bb9d, the 3-vCPU macOS runner at
  // P = 3: OfflinePool's workers absent from 24% of the blocks, worker 2 with 62,067 joins and no rest or
  // retry) or other programs do (P = 4 on 12 busy cores: absent from 22%, no rest), and in a slow build,
  // whose caller takes longer between two blocks than a park polls (kShortSwitchShare; ThreadSanitizer at
  // P = 4 on an M2 Pro: 5 to 29 rests of the three workers in 2 s, and in 2 runs of 10 a worker with none,
  // 2026-12-22). There a worker with none is reported, not failed; the bounds below still hold. The mutant
  // W4 (no rest) is the back-to-back case's, which checks the rule by its own measure. Linux was exempt too
  // until P6.2, when a park that yielded in libstdc++'s wait for rest_min counted as blocking (PR #20's
  // first CI run: two workers of three with none); now its parks block only if the futex says they slept
  // (block_pool.hpp's overview, "Why Linux parks on the futex itself").
  const bool cores_lost = share(absent) > kShortAbsentShare;
  const bool rest_optional = kSlow != 1.0 || p >= cores() || cores_lost;
  for (int w = 1; w < p; ++w) {
    const WorkerCounts c = pool.worker_counts(w);
    INFO("worker " << w << ": joins " << c.joins << ", rests " << c.rests << ", retries " << c.rest_retries
                   << ", parks that slept " << c.slept);
    if (rest_optional) {
      if (c.rests == 0) WARN(what << " worker " << w << ": no rest (its parks counted as blocking)");
    } else {
      CHECK(c.rests >= 1);
    }
#if defined(__linux__)
    CHECK(c.slept >= c.rests);  // every rest that blocked slept (the futex said so)
#endif
    CHECK(static_cast<double>(c.rests) <= seconds / bdsm::pools::kRestAfterS + 2.0);
    rests += c.rests;
    retries += c.rest_retries;
  }
  double median_us = 0.0;
  for (std::uint64_t k = 0, seen = 0; k < kBins; ++k) {
    seen += begin_ns[k];
    if (2 * seen >= blocks) {
      median_us = 0.05 * (static_cast<double>(k) + 0.5);
      break;
    }
  }
  const long switches = switches0 >= 0 && switches1 >= 0 ? switches1 - switches0 : -1;
  INFO(blocks << " blocks, " << admitted << " workers' blocks: joined " << 100.0 * share(joined)
              << "%, rested " << 100.0 * share(rested) << "%, absent " << 100.0 * share(absent) << "%; "
              << rests << " rests that blocked, " << retries << " retried; " << switches
              << " context switches ("
              << 100.0 * share(switches > 0 ? static_cast<std::uint64_t>(switches) : 0U)
              << "%); begin_block's median " << median_us << " us");
  CHECK(refused == 0);
  CHECK(blocks >= 1000);  // coverage: blocks back to back, at about block_s each
  CHECK(share(rested) <= kShortRestedShare);
  CHECK(share(retries) <= kShortRetryShare);
  if (switches >= 0) {
    if (kSlow == 1.0 && !cores_lost) CHECK(share(static_cast<std::uint64_t>(switches)) <= kShortSwitchShare);
    CHECK(static_cast<std::uint64_t>(switches) >= rests);
  }
  WARN(what << " at P = " << p << ", " << 1e6 * block_s << " us blocks back to back for " << seconds << " s: "
            << blocks << " blocks; the workers' blocks joined " << 100.0 * share(joined) << "%, rested "
            << 100.0 * share(rested) << "%, absent " << 100.0 * share(absent) << "%; blocks with a rest "
            << (blocks == 0 ? 0.0 : 100.0 * static_cast<double>(with_rest) / static_cast<double>(blocks))
            << "%; rests that blocked " << rests << ", retried " << retries << "; context switches "
            << switches << "; a wake in "
            << (blocks == 0 ? 0.0 : 100.0 * static_cast<double>(notified) / static_cast<double>(blocks))
            << "% of blocks; begin_block's median " << median_us << " us");
}

/// Block `id` of a pool at `p` participants, `seconds` long: a job that does nothing, then the caller's own
/// work until the time is over. Returns what the pool says of it (last_block()).
template <class Pool>
BlockStats plain_block(Pool& pool, std::uint64_t id, int p, double seconds) {
  const TimeBound end(seconds);
  REQUIRE(pool.begin_block(id, p) == Status::ok);
  REQUIRE(pool.run(bdsm::rt::Job{&nop_job, nullptr}, p) == Status::ok);
  while (end.left()) bdsm::rt::cpu_relax();
  pool.end_block();
  return pool.last_block();
}

/// Workers that are due together rest one after the other. Blocks of half a millisecond back to back, with
/// the pool's own timing, until each worker has rested some four times: in none of them two workers rest.
///
/// A crowded machine may break that rightly: a worker that has had no core for 50 ms comes back too late to
/// wait for its turn, and one that is a whole block late may take a turn that is over. So a block is judged
/// only if it is the seventh calm one in a row at least, calm meaning that every worker came and that it took
/// no longer than 5 ms. Then all that happened in it was decided in it, and nobody can have waited in vain
/// for 50 ms: it would have seen a rest given to somebody else in each of these blocks, and the others are no
/// more than two. With fewer cores than that the machine may have no calm at all; there the case only
/// reports.
template <class Pool>
void check_rests_in_a_row(const char* what, int p) {
  INFO(what << " at P = " << p);
  Pool pool(p);
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  bdsmtest::Watchdog wd = guard(what, pool);
  const std::uint64_t enough = 4U * static_cast<std::uint64_t>(p - 1);
  std::uint64_t blocks = 0;
  std::uint64_t alone = 0;     // blocks judged in which one worker rested
  std::uint64_t together = 0;  // and those in which more than one did
  std::uint64_t restless = 0;  // blocks with a rest that were not judged
  int calm = 0;                // calm blocks in a row
  const TimeBound on(5.0 * kSlow);
  while (alone < enough && together == 0 && on.left()) {
    const TimeBound short_enough(5e-3);
    const BlockStats s = plain_block(pool, blocks++, p, 0.5e-3);
    calm = s.absent == 0 && short_enough.left() ? calm + 1 : 0;
    if (s.rested > 0) ++(calm < 7 ? restless : s.rested == 1 ? alone : together);
    wd.tick();
  }
  pool.stop();
  INFO(blocks << " blocks; one worker rested in " << alone << ", more than one in " << together << "; "
              << restless << " more with a rest were not calm");
  CHECK(together == 0);  // W20: the first
  const bool room = kSlow == 1.0 && p < cores() && std::getenv("CI") == nullptr;
  if (room) CHECK(alone > 0);  // coverage
  if (alone < enough) WARN(what << ": only " << alone << " blocks to judge in " << blocks);
}

/// A worker that has waited too long for its turn rests beside another. In blocks of 3 ms with a rest due
/// every millisecond nobody has time for turns: whoever was in a block has been awake for three times as long
/// when the next one opens. So they all rest in every second block. Runs until a block shows two rests, in
/// which nobody was absent, nor in the one before it (a worker a whole block late may take a second turn).
template <class Pool>
void check_rests_together(const char* what, int p) {
  INFO(what << " at P = " << p);
  PoolTiming timing;
  timing.rest_after_s = 1e-3;
  timing.spin_cap_s = 1.0;  // nobody parks early, in the offline pool neither
  Pool pool(p, timing);
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  bdsmtest::Watchdog wd = guard(what, pool);
  bool together = false;
  int complete = 0;  // blocks in a row that every worker came to
  std::uint64_t blocks = 0;
  const TimeBound on(5.0 * kSlow);
  while (!together && on.left()) {
    const BlockStats s = plain_block(pool, blocks++, p, 3e-3);
    complete = s.absent == 0 ? complete + 1 : 0;
    together = complete >= 2 && s.rested >= 2;
    wd.tick();
  }
  pool.stop();
  INFO(blocks << " blocks");
  CHECK(together);  // W21: never
}

}  // namespace

// Claim: no worker runs rest_after (100 ms) of processor time without blocking in back-to-back blocks
// (the rest rule, ADR-0003 5.2's P6 note, item (i)), on both pools, by the pool's measure of a park that
// blocked; on Linux by the kernel's voluntary switches too (some, and their longest gap within the same
// bound: since P6.2 a park there blocks only if the futex says it slept). Method: check_rest_back_to_back
// for 3 s at P = min(4, the spin range) (BDSM_P6_REST_MS). The bound is a margin; the measured stretches are
// reported.
TEST_CASE(
    "block pool: the rest rule, back to back: each worker blocks at least every rest_after of its "
    "processor time, on both pools",
    "[pool][block_pool][rest][W4][tsan]") {
  const int p = std::min(4, max_spin_p());
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  const double seconds = static_cast<double>(env_int("BDSM_P6_REST_MS", 3000)) / 1000.0;
  check_rest_back_to_back<SpinPool>("the rest rule, BlockPool<SpinWait>", p, seconds);
  check_rest_back_to_back<OfflinePool>("the rest rule, OfflinePool", p, seconds);
}

// Claim: with idle time between blocks every worker parks after every block and never rests, on both
// pools. Method: check_rest_idle, 150 blocks at P = min(4, the spin range), 2 ms apart.
TEST_CASE(
    "block pool: the rest rule, idle time between blocks: every worker parks after every block and "
    "never rests",
    "[pool][block_pool][rest][tsan]") {
  const int p = std::min(4, max_spin_p());
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  check_rest_idle<SpinPool>("idle blocks, BlockPool<SpinWait>", p, 150);
  check_rest_idle<OfflinePool>("idle blocks, OfflinePool", p, 150);
}

// Claim: in back-to-back blocks shorter than 100 us each worker still sits out about one block per
// rest_after, each rest blocking, and few blocks wake a sleeping worker, on both pools (the P6.1 check's
// finding: with 100 us as rest_min every rest in such blocks was counted as not blocking, though it
// slept, and every other block was sat out). A worker may need no rest at all where the pool's threads
// fill the cores (CI's runners): it loses its core often enough that its parks block. There a worker with
// none is reported, and so are the switches, which are then the machine's; the other shares below hold (Linux
// was exempt too until P6.2 made its rule exact). Method: check_rest_short, 20 us blocks (shorter than that
// old rest_min, longer than the 4 us libc++ polls before its wait sleeps) for BDSM_P6_SHORT_MS (2,000) ms per
// pool at P = min(4, the spin range).
TEST_CASE(
    "block pool: the rest rule, back to back in blocks shorter than 100 us: one rest per worker per "
    "rest_after, each blocking, on both pools",
    "[pool][block_pool][rest][tsan]") {
  const int p = std::min(4, max_spin_p());
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  const double seconds = static_cast<double>(env_int("BDSM_P6_SHORT_MS", 2000)) / 1000.0;
  check_rest_short<SpinPool>("short blocks, BlockPool<SpinWait>", p, seconds, 20e-6);
  check_rest_short<OfflinePool>("short blocks, OfflinePool", p, seconds, 20e-6);
}

// Claim: a block has one rest to give, and gives it to one of those who ask, however many ask at once; the
// next block has one again, also where the seqs begin anew (RestTurn). Method: a few threads ask for the same
// blocks, all together for each; the seqs run past their end half way.
TEST_CASE("block pool: a block has one rest to give", "[pool][block_pool][rest][tsan]") {
  bdsm::pools::RestTurn turn;
  CHECK(turn.take(1));
  CHECK_FALSE(turn.take(1));
  CHECK(turn.take(2));
  CHECK_FALSE(turn.take(2));

  constexpr int kBlocks = kTsan ? 2'000 : 10'000;
  const int askers = std::clamp(max_spin_p(), 2, 4);
  std::barrier together(askers);
  std::atomic<int> given{0};
  int wrong = 0;  // blocks whose rest went to nobody or to several; the first thread's
  const auto ask = [&](bool counts) {
    std::uint32_t seq = bdsm::pools::block_word::kMaxSeq - static_cast<std::uint32_t>(kBlocks / 2);
    for (int b = 0; b < kBlocks; ++b) {
      together.arrive_and_wait();
      if (turn.take(seq)) given.fetch_add(1, std::memory_order_relaxed);
      together.arrive_and_wait();
      if (counts && given.exchange(0, std::memory_order_relaxed) != 1) ++wrong;
      seq = bdsm::pools::block_word::next_seq(seq);
    }
  };
  std::vector<std::thread> others;
  for (int i = 1; i < askers; ++i) others.emplace_back(ask, false);
  ask(true);
  for (std::thread& t : others) t.join();
  CHECK(wrong == 0);
}

// Claim: workers whose rests fall due in the same block take them in blocks of their own, one after the
// other, on both pools: a block played back to back never loses more than one of them. Method:
// check_rests_in_a_row at P = min(4, the spin range), three at least.
TEST_CASE("block pool: the rest rule, one worker after the other", "[pool][block_pool][rest][W20][tsan]") {
  const int p = std::min(4, max_spin_p());
  if (p < 3) SKIP("two cores: a single worker has nobody to wait for");
  check_rests_in_a_row<SpinPool>("rests in a row, BlockPool<SpinWait>", p);
  check_rests_in_a_row<OfflinePool>("rests in a row, OfflinePool", p);
}

// Claim: no worker waits for its turn longer than half of rest_after: then it rests in any case, beside
// another if need be, on both pools. Method: check_rests_together at P = min(4, the spin range), three at
// least.
TEST_CASE("block pool: the rest rule, whoever has waited too long rests beside another",
          "[pool][block_pool][rest][W21][tsan]") {
  const int p = std::min(4, max_spin_p());
  if (p < 3) SKIP("two cores: a single worker has nobody to wait for");
  check_rests_together<SpinPool>("rests together, BlockPool<SpinWait>", p);
  check_rests_together<OfflinePool>("rests together, OfflinePool", p);
}

// ===========================================================================================================
// Parks and wakes per block id; the parking pool's second wake
// ===========================================================================================================

namespace {

/// Per block id, on `blocks` blocks (more until the coverage below, at most the recorder's kBlocks) of a
/// random workload (random P per block, none to four jobs at random caps, a parking pool's 3 ms pauses
/// between jobs, back-to-back and idle blocks): each worker notes at most one park per block on a spin pool
/// and two on a parking pool (early, and at the block's end), none inside its region; the caller wakes at
/// most once per block on a spin pool and twice on a parking pool (begin_block, and run()'s rejoin), never
/// in a block of one, and the observer's count is the pool's own (last_block().wakes). Coverage: every
/// worker opened a region and the limits are reached (a parking pool's rejoin wakes and second parks happen).
template <class Pool>
void check_per_block(const char* what, int p, int blocks, std::uint64_t seed, const PoolTiming& timing) {
  INFO(what << " at P = " << p << ", seed " << seed);
  REQUIRE(static_cast<std::size_t>(blocks) <= Recorder::kBlocks);
  auto rec = std::make_unique<Recorder>();
  Pool pool(p, timing);
  pool.set_observer(rec.get());
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  REQUIRE(pool.ready_workers() == p - 1);  // or the coverage below would blame the machine
  const Shape shape{3, true, true, p};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard(what, pool, &job);
  std::mt19937_64 rng(seed);
  const unsigned wake_limit = Pool::kParking ? 2U : 1U;
  int full_wakes = 0;  // blocks whose wakes reached the limit
  // The coverage met: a worker that rejoined a block parks again at its end, its second park there.
  auto covered = [&] {
    std::uint64_t rejoined = 0;
    for (int w = 1; w < p; ++w) {
      if (rec->total_regions(w) == 0) return false;
      rejoined += pool.worker_counts(w).rejoins;
    }
    return full_wakes > 0 && (!Pool::kParking || rejoined > 0);
  };
  int ran = 0;  // the blocks run
  for (; ran < blocks || (ran < static_cast<int>(Recorder::kBlocks) && !covered()); ++ran) {
    const int b = ran;
    INFO("block " << b);
    const auto id = static_cast<std::uint64_t>(b);
    int block_p = p;
    if (rng() % 5 == 0) {
      block_p = 1;
    } else if (rng() % 4 == 0) {
      block_p = 2 + static_cast<int>(rng() % static_cast<std::uint64_t>(p - 1));
    }
    REQUIRE(pool.begin_block(id, block_p) == Status::ok);
    const int jobs = static_cast<int>(rng() % 5);
    for (int j = 0; j < jobs; ++j) {
      if (Pool::kParking && j > 0 && rng() % 3 == 0)
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
      job_and_twin(job, twin, rng, 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(p)));
    }
    pool.end_block();
    const BlockStats& s = pool.last_block();
    CHECK(static_cast<unsigned>(s.wakes) == rec->wakes(id));
    CHECK(rec->wakes(id) <= wake_limit);
    if (block_p == 1) CHECK(rec->wakes(id) == 0);
    if (rec->wakes(id) == wake_limit) ++full_wakes;
    if (rng() % 3 == 0) std::this_thread::sleep_for(std::chrono::microseconds(300));
    wd.tick();
  }
  CHECK(
      wait_until([&pool, p] { return bdsmtest::block_pool::all_parked(pool, p - 1); }, kJoinBoundS * kSlow));
  pool.stop();
  int over = 0;
  int two_parks = 0;
  std::uint64_t rejoins = 0;
  for (int w = 1; w < p; ++w) {
    for (int b = 0; b < ran; ++b) {
      const unsigned parks = rec->parks(w, static_cast<std::uint64_t>(b));
      if (parks > wake_limit) ++over;
      if (parks == 2) ++two_parks;
    }
    CHECK(rec->parks_in_region(w) == 0);
    CHECK(rec->total_regions(w) > 0);  // coverage: it took part
    rejoins += pool.worker_counts(w).rejoins;
  }
  CHECK(over == 0);
  CHECK(full_wakes > 0);  // coverage: a spin pool's one wake, a parking pool's two
  if (Pool::kParking) {
    CHECK(two_parks > 0);
    CHECK(rejoins > 0);
  } else {
    CHECK(two_parks == 0);
    CHECK(rejoins == 0);
  }
  WARN(what << " P = " << p << ": " << blocks << " blocks, " << rec->total_wakes() << " wakes, " << full_wakes
            << " blocks at the wake limit, " << two_parks << " (worker, block) pairs with two parks, "
            << rejoins << " rejoins");
}

}  // namespace

// Claim: per block id, at most one park per worker and one wake on a spin pool, two of each on a parking
// pool, counted by the shim (the observer) and agreeing with the pool's own counts. Method:
// check_per_block, 600 blocks at P = min(4, the range) per pool.
TEST_CASE(
    "block pool: per block id, at most one park per worker and one wake on a spin pool, two on a "
    "parking pool",
    "[pool][block_pool][shim][tsan]") {
  const int spin_p = std::min(4, max_spin_p());
  if (spin_p >= 2)
    check_per_block<SpinPool>("per block, BlockPool<SpinWait>", spin_p, 600, 3100, spin_timing());
  check_per_block<OfflinePool>("per block, OfflinePool", std::max(2, std::min(4, max_p())), 600, 3200,
                               PoolTiming{});
}

// Claim: the parking pool's second wake (5.2's P6 note, item (j)): a worker that parked early (its 2 ms
// spin cap passed without a job) rejoins the same block through the rejoin bit and runs a later job of
// it; and the wake is that block's own: a worker still in the previous block's early park when a block's
// first job runs does not spend it (run() counts only the open block's early parks). A spin pool's run()
// never wakes: its workers that left on their spin cap sit the rest of the block out.
// Method: the offline pool's policy with hold points, three blocks of two arrival jobs (participant 0
// waits for every worker, 10 s at most), a pause between them until every worker has parked early. The
// first two blocks end with the workers parked early again and held before they count themselves, so
// each is still in that block's early park when the next block's first job runs; a helper releases them
// 20 ms into that job, after its run() has decided on the rejoin. Spending the rejoin there (the defect
// this case found, 2026-12-20, when rounds ran block after block under load) leaves the second job with
// no worker. Then the spin pool, whose second job, run once every worker has parked early, nobody joins.
// Both run with a spin cap of 100 ms (x kSlow), so that no worker parks early before the case wants it.
TEST_CASE(
    "block pool: the parking pool's second wake: a worker parked early rejoins its block and runs a "
    "later job; a spin pool's sit the block out",
    "[pool][block_pool][rejoin][tsan]") {
  const double limit_s = 10.0 * kSlow;
  const double bound = kJoinBoundS * kSlow;
  {
    using Pool = BlockPool<OfflinePool::Wait, TestHolds>;  // the offline pool, with hold points
    // No more participants than cores, though the offline pool takes them: after job 2 the workers spin,
    // on macOS at a higher class than this thread (user-interactive QoS against the default), and with one
    // on every core this thread could not arm the hold points until one gave up its spin (P = 4 on CI's
    // 3-vCPU macOS runner: PR #20's first CI run, and PR #23's third, whatever the spin cap).
    const int p = std::max(2, std::min({4, max_p(), cores()}));
    auto rec = std::make_unique<Recorder>();
    // A spin cap of 100 ms, not the offline pool's 2 ms: after job 2 the workers spin for it before they
    // park early, and the hold points must be armed within it (they sit in the park's loop, which the
    // rejoin's wake also passes, so they cannot be armed before job 2).
    PoolTiming t;
    t.spin_cap_s = 0.1 * kSlow;
    Pool pool(p, no_rest(t));
    pool.set_observer(rec.get());
    TestHolds& h = pool.holds();
    OnExit release_all{[&h, p] {
      for (int w = 1; w < p; ++w) h.before_count_at[static_cast<std::size_t>(w)].release();
    }};
    REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
    Deadline deadline;
    ArrivalProbe a;
    a.deadline = &deadline;
    bdsmtest::Watchdog wd = guard("the rejoin, the offline pool with hold points", pool);
    auto arrivals = [&] {  // a job of every participant; the workers that arrived
      a.clear();
      a.wait_for_workers = true;
      a.epoch = deadline.arm(limit_s);
      REQUIRE(pool.run(bdsm::rt::Job{&bdsmtest::block_pool::arrival_job, &a}, p) == Status::ok);
      return a.arrived.load();
    };
    auto all_early = [&pool, p] {
      return pool.early_parked() == static_cast<std::uint32_t>(p - 1) &&
             bdsmtest::block_pool::all_parked(pool, p - 1);
    };
    bool held = false;  // the workers are held in the previous block's early park
    for (std::uint64_t round = 0; round < 3; ++round) {
      INFO("the offline pool at P = " << p << ", round " << round
                                      << (held ? ", workers held from the last" : ""));
      std::array<std::uint64_t, 16> rejoins{};
      for (int w = 1; w < p; ++w) rejoins[static_cast<std::size_t>(w)] = pool.worker_counts(w).rejoins;
      REQUIRE(pool.begin_block(round, p) == Status::ok);
      // Job 1: every worker arrives (held ones once released, 20 ms into the job).
      Joined releaser{std::thread([&h, p, held] {
        if (!held) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        for (int w = 1; w < p; ++w) h.before_count_at[static_cast<std::size_t>(w)].release();
      })};
      CHECK(arrivals() == p - 1);
      releaser.join();
      // The spin cap passes without a job: every worker parks early, in this block.
      CHECK(wait_until(all_early, bound));
      std::this_thread::sleep_for(std::chrono::duration<double>(kSettleS * kSlow));
      // Job 2: run() sets the rejoin bit and wakes them, once; every worker rejoins and runs it.
      CHECK(arrivals() == p - 1);
      for (int w = 1; w < p; ++w) {
        INFO("worker " << w);
        CHECK(pool.worker_counts(w).rejoins == rejoins[static_cast<std::size_t>(w)] + 1);
      }
      // Rounds 0 and 1 end with the workers parked early again, held before they count themselves.
      const bool was_held = held;
      held = round < 2;
      if (held) {
        for (int w = 1; w < p; ++w) h.before_count_at[static_cast<std::size_t>(w)].arm();
        CHECK(wait_until(
            [&] {
              for (int w = 1; w < p; ++w) {
                if (!h.before_count_at[static_cast<std::size_t>(w)].is_holding()) return false;
              }
              return pool.early_parked() == static_cast<std::uint32_t>(p - 1);
            },
            bound));
      }
      pool.end_block();
      // begin_block's wake (none when the workers were held, not asleep) and the rejoin's.
      const int wakes = was_held ? 1 : 2;
      CHECK(pool.last_block().wakes == wakes);
      CHECK(rec->wakes(round) == static_cast<unsigned>(wakes));
      if (!held)
        CHECK(wait_until([&pool, p] { return bdsmtest::block_pool::all_parked(pool, p - 1); }, bound));
      for (int w = 1; w < p; ++w) {
        INFO("worker " << w);
        // Its parks noted in the block: the early one, and after the rejoin the next (a held one never
        // reached its wait, so it is not noted).
        CHECK(rec->parks(w, round) == (held ? 1U : 2U));
      }
      wd.tick();
    }
  }
  const int p = std::min(4, max_spin_p());
  if (p < 2) return;
  // 100 ms, not 2 ms: a worker that joins and finds no job for the spin cap parks early, which a spin pool
  // never undoes. If the caller loses its core for that long between begin_block and run(), job 1 waits its
  // whole limit for workers that will not come (main's CI at 328b571, the float job on 4 vCPUs: 1 of 3 came).
  PoolTiming timing = no_rest();
  timing.spin_cap_s = 0.1 * kSlow;
  auto rec = std::make_unique<Recorder>();
  SpinPool pool(p, timing);
  pool.set_observer(rec.get());
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  Deadline deadline;
  ArrivalProbe a;
  a.deadline = &deadline;
  bdsmtest::Watchdog wd = guard("no rejoin, BlockPool<SpinWait>", pool);
  REQUIRE(pool.begin_block(0, p) == Status::ok);
  a.clear();
  a.wait_for_workers = true;
  a.epoch = deadline.arm(limit_s);
  REQUIRE(pool.run(bdsm::rt::Job{&bdsmtest::block_pool::arrival_job, &a}, p) == Status::ok);
  CHECK(a.arrived.load() == p - 1);
  CHECK(
      wait_until([&pool, p] { return bdsmtest::block_pool::all_parked(pool, p - 1); }, kJoinBoundS * kSlow));
  // Job 2: no wake; nobody joins it.
  a.clear();
  a.wait_for_workers = false;
  REQUIRE(pool.run(bdsm::rt::Job{&bdsmtest::block_pool::arrival_job, &a}, p) == Status::ok);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  pool.end_block();
  pool.quiesce();
  CHECK(a.arrived.load() == 0);
  CHECK(pool.last_block().wakes == 1);
  CHECK(rec->wakes(0) == 1);
  for (int w = 1; w < p; ++w) {
    CHECK(pool.worker_counts(w).rejoins == 0);
    CHECK(pool.worker_counts(w).early_parks >= 1);
    CHECK(rec->parks(w, 0) == 1);
  }
}

// ===========================================================================================================
// quiesce() with a straggler
// ===========================================================================================================

// Claim: quiesce() retires every job published before it, even for a straggler (a worker held between
// reading a job's descriptor and its first claim, inside fn): quiesce raises the retired floor to the last
// job, waits for the straggler, and the straggler, released, passes that job over instead of entering it.
// Method: BlockPool<ParkWait<StragglerHooks>> at P = 3, the synthetic job against its twin; worker 1 held
// at its first claim attempt in a job; a later job run while it is held; quiesce() on another thread;
// the test waits for the floor to reach the later job, checks that quiesce still waits, and releases the
// straggler. The mutant W3 (quiesce without the floor) fails either way: the floor never rises, or the
// straggler enters the retired job (its job count rises, its retired count does not).
TEST_CASE(
    "block pool: quiesce() with a straggler held between a job's descriptor and its first claim "
    "(ParkWait<StragglerHooks>): a retired job is never entered",
    "[pool][block_pool][quiesce][W3][tsan]") {
  using Pool = BlockPool<bdsmtest::block_pool::StragglerWait>;
  const int p = 3;
  bdsmtest::block_pool::StragglerControl& c = bdsmtest::block_pool::g_straggler;
  Pool pool(p, no_rest());
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  const Shape shape{3, true, true, p};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<bdsmtest::block_pool::StragglerWait>(pool) == Status::ok);
  Twin twin(shape);
  // After the job: its plan's destructor waits for a worker held inside it.
  OnExit release_all{[&] {
    c.hold.release();
    c.participant.store(0);
  }};
  bdsmtest::Watchdog wd = guard("quiesce with a straggler", pool, &job);
  std::mt19937_64 rng(5150);
  const double bound = kJoinBoundS * kSlow;
  std::uint64_t block = 0;
  REQUIRE(pool.begin_block(block++, p) == Status::ok);
  job_and_twin(job, twin, rng, p);
  pool.end_block();
  // 1. Worker 1 held at its first claim attempt in the next job it enters. Each attempt is a block of
  //    its own, whose begin_block wakes the workers: within one block a parking pool wakes workers that
  //    parked early only once (run()'s rejoin), and after it they sit the block out.
  c.participant.store(1);
  c.from_generation.store(pool.published() + 1);
  c.hold.arm();
  bool held = false;
  for (int k = 0; k < 200 && !held; ++k) {
    REQUIRE(pool.begin_block(block++, p) == Status::ok);
    job_and_twin(job, twin, rng, p);
    held = wait_until([&] { return c.hold.is_holding(); }, 0.02 * kSlow);
    if (!held) pool.end_block();  // the block that holds the straggler stays open
    wd.tick();
  }
  REQUIRE(held);
  const std::uint64_t held_in = c.held_generation.load();
  CHECK(pool.inside(1) == held_in);  // inside that job's fn
  // 2. A later job, which the straggler has not read.
  job_and_twin(job, twin, rng, p);
  const std::uint64_t last = pool.published();
  REQUIRE(last > held_in);
  const WorkerCounts before = pool.worker_counts(1);
  // 3. quiesce() on another thread: the floor rises to the last job, then it waits for the straggler.
  std::atomic<bool> quiesced{false};
  Joined q{std::thread([&pool, &quiesced] {
    pool.quiesce();
    quiesced.store(true);
  })};
  const bool floor_raised = wait_until([&pool, last] { return pool.retired() >= last; }, bound);
  std::this_thread::sleep_for(std::chrono::duration<double>(kSettleS * kSlow));
  const bool waited = !quiesced.load();
  // 4. The straggler released: it leaves its job (closed: it claims nothing), reads the last job's
  //    descriptor, announces it, reads the floor, and passes it over.
  c.hold.release();
  q.join();
  CHECK(floor_raised);  // W3: the floor never rises
  CHECK(waited);        // quiesce waited for the worker inside fn
  CHECK(quiesced.load());
  const bool passed_over =
      wait_until([&pool, &before] { return pool.worker_counts(1).retired > before.retired; }, bound);
  CHECK(passed_over);
  CHECK(pool.worker_counts(1).jobs == before.jobs);  // a retired job is never entered (W3: it is)
  // 5. Later blocks: the straggler takes part again; the twin's bits throughout.
  pool.end_block();
  for (const TimeBound on(bound); on.left() && pool.worker_counts(1).jobs == before.jobs;) {
    REQUIRE(pool.begin_block(block++, p) == Status::ok);
    job_and_twin(job, twin, rng, p);
    pool.end_block();
    wd.tick();
  }
  CHECK(pool.worker_counts(1).jobs > before.jobs);
  CHECK(job.scope_violations() == 0);
}

// ===========================================================================================================
// The caller handed over between threads
// ===========================================================================================================

namespace {

/// One block's plan (drawn on the test's thread) and what its caller saw.
struct HandedBlock {
  int participants = 1;         ///< begin_block's
  std::array<int, 3> length{};  ///< its jobs' lengths
  std::array<int, 3> cap{};     ///< and caps
  int jobs = 0;                 ///< jobs in it
  bool calls_ok = false;        ///< every pool and twin call succeeded
  bool same = false;            ///< the job's digest was the twin's after the block
};

/// Runs block `b` on the calling thread (no Catch2 assertion: it records).
void run_handed(bdsm::rt::Executor& pool, SynthJob& job, Twin& twin, HandedBlock& hb, std::uint64_t b) {
  bool ok = pool.begin_block(b, hb.participants) == Status::ok;
  for (int j = 0; j < hb.jobs; ++j) {
    const auto i = static_cast<std::size_t>(j);
    ok = job.run(hb.length[i], hb.cap[i]) == Status::ok && ok;
    ok = bdsmtest::block_pool::twin_run(twin, hb.length[i]) && ok;
  }
  pool.end_block();
  hb.calls_ok = ok;
  hb.same = job.digest() == twin.job.digest();
}

/// The caller on a different thread every block, handed over in order (ADR-0003's risk 18: R11 read as
/// "one caller at a time"): `blocks` blocks round three threads that pass a turn word (release, then
/// acquire), then 60 blocks each on a thread made for it and joined before the next. Every call succeeds
/// and every block ends with the twin's digest. Coverage where P fits the cores: every worker ran units, for
/// which the blocks on threads of their own go on, within kJoinBoundS (x kSlow).
template <class Pool>
void check_handover(const char* what, int p, int blocks, std::uint64_t seed, const PoolTiming& timing) {
  INFO(what << " at P = " << p);
  Pool pool(p, timing);
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  REQUIRE(pool.ready_workers() == p - 1);  // or the coverage below would blame the machine
  const Shape shape{3, true, true, p};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard(what, pool, &job);
  constexpr int kFresh = 60;
  std::mt19937_64 rng(seed);
  int tick = 0;  // the samples into the current control period, as the job will see them
  // The next block's plan.
  auto draw = [&rng, &tick, p] {
    HandedBlock hb;
    hb.participants = rng() % 5 == 0 ? 1 : p;
    hb.jobs = 1 + static_cast<int>(rng() % 3);
    for (int j = 0; j < hb.jobs; ++j) {
      const int left = bdsm::kControlPeriod - tick;
      const int n = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(left));
      hb.length[static_cast<std::size_t>(j)] = n;
      hb.cap[static_cast<std::size_t>(j)] = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(p));
      tick = (tick + n) % bdsm::kControlPeriod;
    }
    return hb;
  };
  std::vector<HandedBlock> plan(static_cast<std::size_t>(blocks + kFresh));
  for (HandedBlock& hb : plan) hb = draw();
  // 1. Three threads in turn.
  constexpr int kThreads = 3;
  std::atomic<int> turn{0};
  {
    std::vector<Joined> threads;
    threads.reserve(kThreads);
    for (int k = 0; k < kThreads; ++k) {
      threads.push_back(Joined{std::thread([&, k] {
        for (int b = k; b < blocks; b += kThreads) {
          while (turn.load(std::memory_order_acquire) != b) std::this_thread::yield();
          run_handed(pool, job, twin, plan[static_cast<std::size_t>(b)], static_cast<std::uint64_t>(b));
          wd.tick();
          turn.store(b + 1, std::memory_order_release);
        }
      })});
    }
  }
  // 2. A thread of its own for each block; more, where P fits the cores, until every worker has run a unit.
  auto covered = [&job, p] {
    for (int w = 1; w < p; ++w) {
      if (job.units_run(w) == 0) return false;
    }
    return true;
  };
  const TimeBound on(kJoinBoundS * kSlow);
  for (int b = blocks; b < blocks + kFresh || (p <= cores() && on.left() && !covered()); ++b) {
    if (static_cast<std::size_t>(b) == plan.size()) plan.push_back(draw());
    Joined t{std::thread([&, b] {
      run_handed(pool, job, twin, plan[static_cast<std::size_t>(b)], static_cast<std::uint64_t>(b));
    })};
    t.join();
    wd.tick();
  }
  pool.quiesce();
  int failed_calls = 0;
  int differed = 0;
  for (const HandedBlock& hb : plan) {
    if (!hb.calls_ok) ++failed_calls;
    if (!hb.same) ++differed;
  }
  CHECK(failed_calls == 0);
  CHECK(differed == 0);
  if (p <= cores()) {
    for (int w = 1; w < p; ++w) {
      const WorkerCounts c = pool.worker_counts(w);
      INFO("worker " << w << ": joins " << c.joins << ", declines " << c.declines << ", rests " << c.rests
                     << ", jobs " << c.jobs);
      CHECK(job.units_run(w) > 0);
    }
  }
  CHECK(job.scope_violations() == 0);
}

}  // namespace

// Claim: a pool's caller may move between threads, one at a time and handed over in order (R11 as "one
// caller at a time"), with the twin's bits and no race (ThreadSanitizer: the pool's caller-side fields are
// plain, ordered only by the handover). Method: check_handover, 300 blocks round three threads, then 60
// on fresh threads, on both pools.
TEST_CASE("block pool: the caller on a different thread every block, handed over in order",
          "[pool][block_pool][handover][tsan]") {
  const int spin_p = std::min(4, max_spin_p());
  if (spin_p >= 2)
    check_handover<SpinPool>("handover, BlockPool<SpinWait>", spin_p, 300, 6100, spin_timing());
  check_handover<OfflinePool>("handover, OfflinePool", 4, 300, 6200, PoolTiming{});
}

// ===========================================================================================================
// Forks
// ===========================================================================================================

namespace {

/// The child's checks of a pool from before the fork (no Catch2 assertion: it runs between fork and
/// _exit): the pool is dead; quiesce() returns at once (the threads that may be inside fn do not exist
/// here); with `block_open` the parent's open block's jobs run on the caller alone and it ends; eight
/// blocks at P = p run their jobs on the caller alone (no word, no wake, nobody joined), each job
/// against the twin's bits; start() is refused; stop() forgets the threads, touching neither them nor
/// the block word. Returns 0, or the first failed check's code: 10 alive, 11 quiesce slow, 12-14 the
/// open block's job, its twin or its digest, 15 begin_block, 16 a job, 17 the twin, 18 the digest, 19 a
/// block's statistics, 20 start, 21 stop's workers, 22 stop moved the word.
template <class Pool>
int dead_pool_child(Pool& pool, SynthJob& job, Twin& twin, bool block_open, int p) {
  if (!pool.dead()) return 10;
  const auto t0 = std::chrono::steady_clock::now();
  pool.quiesce();  // W6: waits for a thread that does not exist here
  if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(1)) return 11;
  int k = 0;
  auto one_job = [&](int cap) {
    const int n = 1 + (k++ * 7) % job.left_in_tick();
    if (job.run(n, cap) != Status::ok) return 1;
    if (!bdsmtest::block_pool::twin_run(twin, n)) return 2;
    if (job.digest() != twin.job.digest()) return 3;
    return 0;
  };
  if (block_open) {
    for (int j = 0; j < 3; ++j) {
      const int r = one_job(p);
      if (r != 0) return 11 + r;
    }
    pool.end_block();
  }
  for (std::uint64_t b = 0; b < 8; ++b) {
    if (pool.begin_block((1U << 20U) + b, p) != Status::ok) return 15;
    for (int j = 0; j < 2; ++j) {
      const int r = one_job(1 + (j + static_cast<int>(b)) % p);
      if (r != 0) return 15 + r;
    }
    pool.end_block();
    const BlockStats& s = pool.last_block();
    if (s.seq != 0 || s.wakes != 0 || s.joined != 0 || s.admitted != 0) return 19;
  }
  if (pool.start(WorkerSetup{}, 1) != Status::not_ready) return 20;
  const std::uint32_t word = pool.block_word();
  pool.stop();  // W6: joins threads that do not exist here (on Linux a join that never returns)
  if (pool.workers() != 0) return 21;
  if (pool.block_word() != word) return 22;  // a live pool's stop: it moves the word, wakes and joins
  pool.quiesce();
  return 0;
}

/// What a child's code says (dead_pool_child's list, and wait_child's).
constexpr const char* kChildCodes =
    "the child's code: 0 every check passed; 10 the pool alive; 11 quiesce took a second; 12-14 a job of "
    "the open block, its twin, its digest; 15 begin_block; 16-18 a job, its twin, its digest; 19 a block's "
    "statistics; 20 start not refused; 21 stop's workers; 22 stop moved the word (a live pool's stop: the "
    "mutant W6 on macOS, where joining a parent's thread in the child returns at once); -1 a signal; -2 past "
    "its limit (killed: the mutant W6 hangs there); -3 the wait; -4 fork";

/// The parent's pool after the child: alive, and in blocks run back to back, at least twenty and then
/// until every worker has joined one or kJoinBoundS (x kSlow) has passed, every worker joins again (each
/// joins at least one), every job the twin's.
template <class Pool>
void parent_after_fork(Pool& pool, SynthJob& job, Twin& twin, int p, std::uint64_t& block,
                       std::mt19937_64& rng, bdsmtest::Watchdog& wd) {
  CHECK_FALSE(pool.dead());
  std::array<std::uint64_t, 16> joins{};
  for (int w = 1; w < p; ++w) joins[static_cast<std::size_t>(w)] = pool.worker_counts(w).joins;
  auto all_joined = [&] {
    for (int w = 1; w < p; ++w) {
      if (pool.worker_counts(w).joins <= joins[static_cast<std::size_t>(w)]) return false;
    }
    return true;
  };
  // A time bound, like the file's other join bounds, not a count of blocks. At P = 3 on a runner of 3
  // vCPUs the caller and the workers want every core, so a worker off its core (woken from a park, or
  // preempted) can wait out a scheduler's time slice while the caller runs block after block alone: a
  // bound of 400 blocks failed once on CI (the macOS job of PR #19 at 5279a3f, the case run alone in
  // ctest, RUN_SERIAL; the whole case, its 400 blocks, both pools and six forks, took 0.14 s).
  const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(kJoinBoundS * kSlow);
  int k = 0;
  for (; k < 20 || (!all_joined() && std::chrono::steady_clock::now() < until); ++k) {
    REQUIRE(pool.begin_block(block++, p) == Status::ok);
    job_and_twin(job, twin, rng, p);
    pool.end_block();
    wd.tick();
  }
  // What a failure needs: the blocks run, and each worker's joins since the fork.
  std::string since;
  for (int w = 1; w < p; ++w)
    since += " w" + std::to_string(w) + ' ' +
             std::to_string(pool.worker_counts(w).joins - joins[static_cast<std::size_t>(w)]);
  INFO(k << " blocks; joins since the fork:" << since);
  CHECK(all_joined());
}

/// The three forks of the P6 plan on a pool of `p`: from a quiet pool, from a pool with a worker held
/// inside fn (a raw job's hold), and from a caller with a block open. Each child runs dead_pool_child
/// (its limit 30 s, kSlow times that under sanitizers); the parent's pool then runs on, unaffected.
template <class Pool>
void check_forks(const char* what, int p, const PoolTiming& timing) {
  INFO(what << " at P = " << p);
  REQUIRE(bdsm::pools::install_fork_guard() == Status::ok);
  const double limit_s = 30.0 * kSlow;
  HoldInFn hold;
  Pool pool(p, no_rest(timing));  // a worker held in fn for long would otherwise rest at its next block
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  const Shape shape{3, true, true, p};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  OnExit release_all{[&hold] { hold.hold.release(); }};  // after the job, as the straggler's
  bdsmtest::Watchdog wd = guard(what, pool, &job);
  std::mt19937_64 rng(7300U + static_cast<unsigned>(p));
  std::uint64_t block = 0;
  for (int k = 0; k < 10; ++k) {
    REQUIRE(pool.begin_block(block++, p) == Status::ok);
    job_and_twin(job, twin, rng, p);
    pool.end_block();
  }
  {
    // 1. From a quiet pool: every worker parked between blocks.
    INFO("a quiet pool");
    REQUIRE(wait_until([&pool, p] { return bdsmtest::block_pool::all_parked(pool, p - 1); },
                       kJoinBoundS * kSlow));
    const int code =
        bdsmtest::block_pool::in_child([&] { return dead_pool_child(pool, job, twin, false, p); }, limit_s);
    INFO(kChildCodes);
    CHECK(code == 0);
    parent_after_fork(pool, job, twin, p, block, rng, wd);
  }
  {
    // 2. From a pool with a worker held inside fn (its quiesce() in the child must not wait for it).
    INFO("a worker held inside fn");
    hold.hold.arm();
    REQUIRE(pool.begin_block(block++, p) == Status::ok);
    REQUIRE(pool.run(bdsm::rt::Job{&bdsmtest::block_pool::hold_job, &hold}, 2) == Status::ok);
    // The block stays open until worker 1 is inside fn: a worker takes no job once its block has ended.
    const bool inside =
        wait_until([&] { return hold.hold.is_holding() && pool.inside(1) != 0; }, kJoinBoundS * kSlow);
    pool.end_block();
    int code = -5;
    if (inside)
      code =
          bdsmtest::block_pool::in_child([&] { return dead_pool_child(pool, job, twin, false, p); }, limit_s);
    hold.hold.release();
    REQUIRE(inside);
    INFO(kChildCodes);
    CHECK(code == 0);
    CHECK(wait_until([&hold] { return hold.left.load() == hold.entered.load(); }, kJoinBoundS * kSlow));
    pool.quiesce();
    parent_after_fork(pool, job, twin, p, block, rng, wd);
  }
  {
    // 3. From a caller with a block open (its jobs then run in the child on the caller alone).
    INFO("a block open");
    REQUIRE(pool.begin_block(block++, p) == Status::ok);
    job_and_twin(job, twin, rng, p);
    const int code =
        bdsmtest::block_pool::in_child([&] { return dead_pool_child(pool, job, twin, true, p); }, limit_s);
    INFO(kChildCodes);
    CHECK(code == 0);
    job_and_twin(job, twin, rng, p);  // the parent's block goes on
    job_and_twin(job, twin, rng, p);
    pool.end_block();
    parent_after_fork(pool, job, twin, p, block, rng, wd);
  }
}

}  // namespace

// Claim: a pool from before a fork is dead in the child (fork_guard.hpp; ADR-0003 5.7): its quiesce()
// returns at once, its blocks and jobs run on the caller alone with the twin's bits, start() is refused
// and stop() forgets the threads; the parent's pool is unaffected. Method: check_forks on both pools,
// from a quiet pool, with a worker held inside fn, and with a block open; each child exits with a code
// (kChildCodes) and is killed past its limit, which is how the mutant W6 (a dead pool that joins or
// waits) fails.
TEST_CASE(
    "block pool: forks from a quiet pool, with a worker held inside fn, and with a block open: the "
    "child's pool is dead and renders alone; the parent's is unaffected",
    "[pool][block_pool][fork][W6][tsan]") {
  const int spin_p = std::min(4, max_spin_p());
  if (spin_p >= 2) check_forks<SpinPool>("forks, BlockPool<SpinWait>", spin_p, spin_timing());
  check_forks<OfflinePool>("forks, OfflinePool", 4, PoolTiming{});
}

// ===========================================================================================================
// The block's statistics and facts; no allocation after start
// ===========================================================================================================

namespace {

/// The statistics' sequence on a pool of 3: worker 1 held as its region of block 0 opens (its record for
/// block 0 written: joined, block 0's seq), so it runs nothing and stays in block 0 past its end. Block
/// 0's statistics count it joined; block 1's must not take its record (block 0's seq), so block 1 has it
/// absent and its units 0; once released it joins block 2 again.
template <class Pool>
void check_stats_sequence(const char* what) {
  INFO(what);
  auto rec = std::make_unique<Recorder>();
  Pool pool(3, no_rest());
  pool.set_observer(rec.get());
  OnExit release_all{[&rec] { rec->region_hold(1).release(); }};
  REQUIRE(pool.start(WorkerSetup{}, 2) == Status::ok);
  const Shape shape{3, true, true, 3};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard(what, pool, &job);
  std::mt19937_64 rng(8800);
  const double bound = kJoinBoundS * kSlow;
  // Block 0: worker 1 held as its region opens; worker 2 joins.
  rec->region_hold(1).arm();
  REQUIRE(pool.begin_block(0, 3) == Status::ok);
  REQUIRE(wait_until([&] { return rec->region_hold(1).is_holding() && pool.worker_counts(2).joins >= 1; },
                     bound));
  job_and_twin(job, twin, rng, 3);
  pool.end_block();
  const BlockStats s0 = pool.last_block();
  CHECK(s0.joined == 2);  // worker 1's record carries block 0's seq
  // Block 1: worker 1 still held in block 0's region; its record is block 0's.
  REQUIRE(pool.begin_block(1, 3) == Status::ok);
  REQUIRE(wait_until([&pool] { return pool.worker_counts(2).joins >= 2; }, bound));
  job_and_twin(job, twin, rng, 3);
  pool.end_block();
  const BlockStats s1 = pool.last_block();
  CHECK(s1.admitted == 2);
  CHECK(s1.joined == 1);  // only worker 2: a reader that took any record would count worker 1 too
  CHECK(s1.absent == 1);
  CHECK(s1.units[1] == 0);
  CHECK(pool.record(1).seq.load() == s0.seq);  // its record is block 0's still
  // Released: it leaves block 0's loop (the word has moved), and joins block 2.
  rec->region_hold(1).release();
  REQUIRE(wait_until([&pool] { return bdsmtest::block_pool::all_parked(pool, 2); }, bound));
  REQUIRE(pool.begin_block(2, 3) == Status::ok);
  REQUIRE(wait_until([&pool] { return pool.worker_counts(1).joins >= 2 && pool.worker_counts(2).joins >= 3; },
                     bound));
  job_and_twin(job, twin, rng, 3);
  pool.end_block();
  CHECK(pool.last_block().joined == 2);
  wd.tick();
}

/// The block's facts as every worker reads them (BlockInfo, through the observer's region_open), against
/// the test's for each block (Recorder::expect): its id, participants, workers admitted, the last
/// generation before it, its seq (one more for each block at P > 1), the front end's stamps (set for two
/// blocks in three; none otherwise, also right after a block of one that consumed a stamp) and its kind,
/// always step; the caller's statistics agree. `blocks` blocks at random P, with random jobs and idle; more
/// until every worker has read both a stamped block's facts and an unstamped one's, at most 20 times as many
/// (a loaded machine gives the workers little time).
template <class Pool>
void check_facts(const char* what, int p, int blocks, const PoolTiming& timing) {
  INFO(what << " at P = " << p);
  const int most = 20 * blocks;
  std::vector<ExpectedFacts> expected(static_cast<std::size_t>(most));
  auto rec = std::make_unique<Recorder>();
  rec->expect(expected.data(), expected.size());
  Pool pool(p, no_rest(timing));
  pool.set_observer(rec.get());
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  REQUIRE(pool.ready_workers() == p - 1);  // or the coverage below would blame the machine
  const Shape shape{3, true, true, p};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard(what, pool, &job);
  std::mt19937_64 rng(9900U + static_cast<unsigned>(p));
  std::uint32_t seq = 0;
  auto covered = [&rec, p] {
    for (int w = 1; w < p; ++w) {
      if (rec->stamped_regions(w) == 0 || rec->unstamped_regions(w) == 0) return false;
    }
    return true;
  };
  for (int b = 0; b < blocks || (b < most && !covered()); ++b) {
    INFO("block " << b);
    const auto id = static_cast<std::uint64_t>(b);
    const int block_p = rng() % 4 == 0 ? 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(p)) : p;
    const bool stamped = rng() % 3 != 0;
    const bdsm::pools::BlockTiming stamps{rng() | 1U, rng() | 1U};
    ExpectedFacts& e = expected[static_cast<std::size_t>(b)];
    e.participants = block_p;
    e.admitted = block_p > 1 ? std::min(block_p - 1, p - 1) : 0;
    e.base = pool.published();
    e.seq = block_p > 1 ? ++seq : 0;
    e.timing = stamped ? stamps : bdsm::pools::BlockTiming{};
    e.set = true;  // before begin_block: the word's release orders it for the workers
    if (stamped) pool.set_block_timing(stamps);
    REQUIRE(pool.begin_block(id, block_p) == Status::ok);
    const int jobs = static_cast<int>(rng() % 3);
    for (int j = 0; j < jobs; ++j) {
      job_and_twin(job, twin, rng, 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(p)));
    }
    pool.end_block();
    const BlockStats& s = pool.last_block();
    CHECK(s.id == id);
    CHECK(s.participants == block_p);
    CHECK(s.admitted == e.admitted);
    CHECK(s.seq == e.seq);
    CHECK(s.kind == BlockKind::step);
    if (rng() % 2 == 0) std::this_thread::sleep_for(std::chrono::microseconds(200));
    wd.tick();
  }
  CHECK(
      wait_until([&pool, p] { return bdsmtest::block_pool::all_parked(pool, p - 1); }, kJoinBoundS * kSlow));
  pool.stop();
  for (int w = 1; w < p; ++w) {
    INFO("worker " << w << ": " << rec->total_regions(w) << " regions, " << rec->stamped_regions(w)
                   << " stamped, " << rec->unstamped_regions(w) << " not");
    CHECK(rec->fact_mismatches(w) == 0);
    CHECK(rec->kinds_not_step(w) == 0);
    CHECK(rec->stamped_regions(w) > 0);  // coverage: both kinds of block read
    CHECK(rec->unstamped_regions(w) > 0);
  }
}

/// No allocation after start on any thread (T5's hook, rt_probe.hpp): each worker watches its own from
/// its start (Recorder's attach sets g_watch), the caller watches its pool calls (begin_block with the
/// front end's stamps, the jobs' run, end_block and last_block, quiesce, and stop at the end); `blocks`
/// blocks at random P and caps, a parking pool's pauses between jobs (early parks, run()'s rejoin wake).
/// Every job against the twin, outside the watch (the test's own allocations are not the pool's).
template <class Pool>
void check_no_allocation(const char* what, int p, int blocks, const PoolTiming& timing) {
  INFO(what << " at P = " << p);
  using bdsmtest::rt::g_allocs;
  using bdsmtest::rt::g_watch;
  Recorder::Options options;
  options.watch_allocations = true;
  auto rec = std::make_unique<Recorder>(options);
  Pool pool(p, timing);
  pool.set_observer(rec.get());
  REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
  for (int w = 1; w < p; ++w) REQUIRE(rec->attached(w));
  const Shape shape{3, true, true, p};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard(what, pool, &job);
  std::mt19937_64 rng(1300U + static_cast<unsigned>(p));
  const long base = g_allocs.load();
  for (int b = 0; b < blocks; ++b) {
    const int block_p = rng() % 5 == 0 ? 1 : p;
    const bdsm::pools::BlockTiming stamps{rng() | 1U, rng() | 1U};
    Status begun = Status::not_ready;
    g_watch = true;
    pool.set_block_timing(stamps);
    begun = pool.begin_block(static_cast<std::uint64_t>(b), block_p);
    g_watch = false;
    REQUIRE(begun == Status::ok);
    const int jobs = 1 + static_cast<int>(rng() % 3);
    for (int j = 0; j < jobs; ++j) {
      if (Pool::kParking && j > 0 && rng() % 3 == 0)
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
      const int n = draw_length(rng, job);
      const int cap = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(p));
      Status ran = Status::not_ready;
      g_watch = true;
      ran = job.run(n, cap);
      g_watch = false;
      REQUIRE(ran == Status::ok);
      twin.run(n);
      REQUIRE(job.digest() == twin.job.digest());
    }
    g_watch = true;
    pool.end_block();
    [[maybe_unused]] const int joined = pool.last_block().joined;
    if (b % 50 == 49) pool.quiesce();
    g_watch = false;
    wd.tick();
  }
  g_watch = true;
  pool.stop();
  g_watch = false;
  const long allocations = g_allocs.load() - base;
  INFO("operator new calls after start: " << allocations);
  CHECK(allocations == 0);
}

}  // namespace

// Claim: a block's statistics take only the records written for it (each tagged with its block's seq):
// a worker held past its block's end leaves no record the next block's end takes. Method:
// check_stats_sequence on both pools; a reader that ignored the tag would count the held worker in
// block 1.
TEST_CASE(
    "block pool: the block statistics' sequence: a worker held past its block's end leaves no record "
    "the next block's end takes",
    "[pool][block_pool][stats][tsan]") {
  check_stats_sequence<SpinPool>("the statistics' sequence, BlockPool<SpinWait>");
  check_stats_sequence<OfflinePool>("the statistics' sequence, OfflinePool");
}

// Claim: the block's facts reach every worker as begun, the kind always step (the reserved second
// protocol class is carried, not built), the front end's stamps only for the block they were set for.
// Method: check_facts, 300 blocks per pool, more until every worker has read both kinds.
TEST_CASE(
    "block pool: the block's facts as every worker reads them: id, participants, admitted, base, seq, "
    "the front end's stamps, and the kind, always step",
    "[pool][block_pool][facts][tsan]") {
  const int spin_p = std::min(4, max_spin_p());
  if (spin_p >= 2) check_facts<SpinPool>("facts, BlockPool<SpinWait>", spin_p, 300, spin_timing());
  check_facts<OfflinePool>("facts, OfflinePool", 4, 300, PoolTiming{});
}

// Claim: two blocks in a row never share a slot of the block's facts, across the seq's wrap too, so the
// two-slot check holds there (block_pool.hpp's overview: a reader of block seq finds its slot intact while
// the next block begins). With 2^30 - 1 as the largest seq (before P6.1's check), block 1 followed block
// 2^30 - 1, both odd, so both wrote slot 1: a worker still reading the older block's facts as block 1 began
// could take a mix of the two, and its re-check, which compares seqs only, saw the older block's closed
// word and kept it. Method: the encoding the pool uses (block_word::slot and next_seq), from no block
// (seq 0) and the first blocks, and around the wrap. A pool reaches the wrap only after 2^30 blocks at
// P > 1, too many for a test, and has no seam to start its seq near it. Before the fix this case failed
// at seq 2^30 - 1, then 1: both slot 1.
TEST_CASE(
    "block pool: two blocks in a row never share a slot of the block's facts, across the seq's wrap too",
    "[pool][block_pool][facts]") {
  namespace bw = bdsm::pools::block_word;
  for (const std::uint32_t s :
       {0U, 1U, 2U, 3U, bw::kMaxSeq - 3U, bw::kMaxSeq - 2U, bw::kMaxSeq - 1U, bw::kMaxSeq}) {
    const std::uint32_t next = bw::next_seq(s);
    INFO("seq " << s << ", then " << next);
    CHECK(next >= 1U);  // seq 0 is no block's
    CHECK(next <= bw::kMaxSeq);
    CHECK(bw::seq(bw::open(next)) == next);  // the word holds it whole
    if (s != 0U) CHECK(bw::slot(next) != bw::slot(s));
  }
  CHECK(bw::next_seq(bw::kMaxSeq) == 1U);
  CHECK(bw::slot(bw::kMaxSeq) == 0U);  // even: block 1 follows it in the other slot
}

// Claim: after start() no thread of the pool allocates, the caller's pool calls included, through stop()
// (T5's hook; DESIGN.md's audio-path rule for the real-time pool, and the offline pool's parks and wakes
// within a block too). Method: check_no_allocation, 300 blocks per pool. Where T5's hook cannot be linked
// (ThreadSanitizer on Linux) nothing is counted and the case is skipped.
TEST_CASE("block pool: no allocation after start on any thread, the caller's calls through stop() included",
          "[pool][block_pool][alloc][tsan]") {
  if (!bdsmtest::rt::Probe::counts_allocations()) SKIP("T5's allocation hook is not linked in this build");
  const int spin_p = std::min(4, max_spin_p());
  if (spin_p >= 2)
    check_no_allocation<SpinPool>("no allocation, BlockPool<SpinWait>", spin_p, 300, spin_timing());
  check_no_allocation<OfflinePool>("no allocation, OfflinePool", 4, 300, PoolTiming{});
}
