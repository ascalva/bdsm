// The test pool (test_pool.hpp) and ParkWait (pools/), on the synthetic job (job_fixture.hpp): the P3
// plan, P3.2, "Tests (the synthetic job)". Level 0 without physics: the job's units compute in floating
// point with fixed folds, so the protocol must give its serial twin's bits at every participant count.
// (ParkWait alone, without a pool, is test_park_wait.cpp's.)
// - Identity at P = 1 to max_p() (below): SpinWait up to the cores, in plain builds and under
//   ThreadSanitizer; ParkWait
//   at every P in plain builds and at P = 2 and 4 under TSan; SerialSync at P = 1. Every worker claims
//   units at P up to the cores (coverage, so the identity is not vacuous).
// - No lost wake: ParkWait above the core count under the seeded controls, the watchdog on guard.
// - The elastic controls and the straggler under the hooked spin policy: the twin's bits, no
//   deadlock; a straggler claims nothing (and, under TSan, reads no mutable shared data).
// - The claim order (R8-R8c): the three-cluster job at P = 1 (SerialExecutor and the test pool), with
//   dropped workers, beside serialized workers and caller first: no hang, every trailing unit's output
//   its twin's; the plan builder refuses a trailing unit before its driver.
// - fp_control (R9): the caller under DenormalGuard, units in the subnormal range: the twin's bits;
//   with the copy defeated (a pool control) they differ.
// - The counts across their 2^32 wrap (seeded near it): the twin's bits with SpinWait at P = 1 up to
//   the cores, every participant's count across it.
// - The real-time checks: the probe from block one in a fresh instance at P = 2 and min(4, the cores),
//   SpinWait in jobs and parking between blocks: per thread nothing in a region (no allocation, free or
//   page fault; on Linux no system call), per block id at most one wake on the audio thread and one park
//   per worker, outside regions; the macOS windows from after begin_block's wake to before end_block.
//   RealtimeSanitizer at P = 1, 2 and 4 with SpinWait, the jobs run from a nonblocking block function
//   (and its canary: a worker's allocation in a job is reported).
// - Jobs of two kinds in one block (ADR-0003 15.4): the synthetic job's step jobs beside a tick-kind job
//   with a job function of its own, in random order, each with its own results; each job function refuses
//   a descriptor of the other's kind.
// - The misuse fuzz through the test pool, its seeded controls on; R12 refused by the executor, and
//   through the plan (a call to run() from inside a job at P = 1 and 2: refused before it writes).
// Every case runs threads: in the tsan label, RUN_SERIAL, with a TIMEOUT (tests/cpp/CMakeLists.txt).
// The participant range is BDSM_P3_MAX_P (test_pool.hpp, max_p()); job counts BDSM_P3_JOBS; the
// watchdog's timeout BDSM_P3_WATCHDOG_S. Seeds are printed with every failure.
#include "test_pool.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/pools/park_wait.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "coverage_loop.hpp"
#include "job_check.hpp"
#include "job_fixture.hpp"
#include "rt_probe.hpp"

namespace {

using bdsm::Status;
using bdsm::pools::ParkWait;
using bdsm::rt::SerialExecutor;
using bdsm::rt::SerialSync;
using bdsm::rt::SpinWait;
using bdsmtest::job::KindSwap;
using bdsmtest::job::Shape;
using bdsmtest::job::SynthJob;
using bdsmtest::job::TickJob;
using bdsmtest::job::Twin;
using bdsmtest::pool::Controls;
using bdsmtest::pool::cores;
using bdsmtest::pool::env_int;
using bdsmtest::pool::HookedParkWait;
using bdsmtest::pool::HookedSpinWait;
using bdsmtest::pool::kTsan;
using bdsmtest::pool::max_p;
using bdsmtest::pool::max_spin_p;
using bdsmtest::pool::Serialize;
using bdsmtest::pool::TestPool;
using bdsmtest::pool::Watchdog;

/// How drive() runs a configuration.
struct Drive {
  int participants = 1;  ///< the blocks' participants, and the largest cap
  int jobs = 100;
  std::uint64_t seed = 1;
  bool random_caps = true;    ///< a third of the jobs at a cap of 1 .. participants (else participants)
  bool single_blocks = true;  ///< a fifth of the blocks of one participant: the workers stay parked
  int max_jobs_per_block = 4;
  int rebind_every = 0;  ///< rebind the plan (quiesce, words zeroed) every this many blocks
  bool strikes = true;   ///< events between jobs
};

/// No coverage asked for.
struct AnyCoverage {
  template <class Pool>
  bool operator()(const Pool& /*pool*/, const SynthJob& /*job*/) const noexcept {
    return true;
  }
};

/// The synthetic job's jobs on `pool`, in blocks, each against the serial twin right after run()
/// returns (so an early return is a race TSan sees): lengths 1 .. the samples left in the tick. After
/// the planned jobs, more, checked alike, until covered(pool, job) holds (coverage_loop.hpp): on a
/// loaded machine the workers may get little time (Leg B runs the tests in parallel, RUN_SERIAL or
/// not). Returns the jobs run.
template <class Pool, class Covered>
int drive(Pool& pool, SynthJob& job, Twin& twin, const Drive& d, Watchdog& wd, Covered&& covered) {
  std::mt19937_64 rng(d.seed);
  auto draw = [&rng](int n) { return 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(n)); };
  int k = 0;
  const bdsmtest::CoverageLoop loop(d.jobs);
  auto more = [&] { return loop.more(k, [&] { return covered(pool, job); }); };
  std::uint64_t block = 0;
  while (more()) {
    INFO("seed " << d.seed << ", P = " << d.participants << ", block " << block << ", job " << k);
    const int block_p = d.single_blocks && rng() % 5 == 0 ? 1 : d.participants;
    REQUIRE(pool.begin_block(block, block_p) == Status::ok);
    const int in_block = draw(d.max_jobs_per_block);
    for (int j = 0; j < in_block && more(); ++j, ++k) {
      const int n = draw(job.left_in_tick());
      const int cap = d.random_caps && rng() % 3 == 0 ? draw(d.participants) : d.participants;
      INFO("job " << k << ": " << n << " samples at a cap of " << cap);
      REQUIRE(job.run(n, cap) == Status::ok);
      twin.run(n);
      REQUIRE(job.digest() == twin.job.digest());
      if (d.strikes && k % 11 == 5) {
        job.cluster(k % 3).strike(0.25);
        twin.job.cluster(k % 3).strike(0.25);
      }
      wd.tick();
    }
    pool.end_block();
    ++block;
    if (d.rebind_every > 0 && block % static_cast<std::uint64_t>(d.rebind_every) == 0) {
      REQUIRE(job.bind<typename Pool::Wait>(pool) == Status::ok);
    }
  }
  return k;
}

/// A watchdog on `pool`'s records, and on the job's protocol words when given.
template <class Pool>
Watchdog guard(const char* what, Pool& pool, const SynthJob* job = nullptr) {
  return Watchdog(what, [&pool, job](std::FILE* f) {
    pool.dump(f);
    if (job != nullptr) job->dump(f);
  });
}

/// One configuration: a pool of `participants` (spin cap `spin_cap_s`, 0: the pool's default), the
/// three-cluster job bound with its policy, the twin, the watchdog; drive() until `covered`; then
/// `inspect(pool, job)` once the pool is quiesced.
template <class Wait, class Covered, class Inspect>
void check_pool(const char* what, int participants, const Controls& controls, const Drive& d,
                Covered&& covered, Inspect&& inspect, double spin_cap_s = 0.0) {
  INFO(what << " at P = " << participants << ", seed " << controls.seed);
  typename TestPool<Wait>::Options options;
  options.workers = participants - 1;
  options.controls = controls;
  if (spin_cap_s > 0.0) options.spin_cap_s = spin_cap_s;  // else the pool's default
  TestPool<Wait> pool(options);
  const Shape shape{3, true, true, participants};
  SynthJob job(shape);  // after the pool: its plan quiesces the pool when it goes
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<Wait>(pool) == Status::ok);
  Twin twin(shape);
  int jobs = 0;
  {
    Watchdog wd = guard(what, pool, &job);
    jobs = drive(pool, job, twin, d, wd, covered);
  }
  pool.quiesce();
  if (jobs > d.jobs)
    WARN(what << " at P = " << participants << ": " << jobs << " jobs to reach its coverage");
  CHECK(job.scope_violations() == 0);
  inspect(pool, job);
}

/// Units that workers ran, by the kind of their job.
struct KindUnits {
  std::uint64_t step = 0;  ///< the synthetic job's
  std::uint64_t tick = 0;  ///< TickJob's
};

/// Jobs of two kinds on one executor `ex` with policy Wait, caps 1 .. `most`: `blocks` blocks of one to six
/// jobs in random order, the synthetic job's (JobKind::step), each its serial twin's bits right after run(),
/// and TickJob's (JobKind::tick), each unit once and the fold its own. One job in eight goes out under the
/// other's kind (KindSwap; TickJob's own argument): the plan's is refused (invalid_argument) and leaves the
/// synthetic job as it was, TickJob's runs nothing. Returns the units that workers ran.
template <class Wait>
KindUnits two_kinds(bdsm::rt::Executor& ex, int most, int blocks, std::uint64_t seed, Watchdog& wd) {
  std::mt19937_64 rng(seed);
  const auto draw = [&rng](int n) { return static_cast<int>(rng() % static_cast<std::uint64_t>(n)); };
  KindSwap swap(ex);
  const Shape shape{3, true, true, most};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<Wait>(swap) == Status::ok);
  Twin twin(shape);
  TickJob tick;
  std::uint64_t ticks = 0;
  std::uint64_t refusals = 0;  // the tick jobs published under the wrong kind: participant 0 refuses each
  int steps = 0;
  int swapped = 0;
  for (int b = 0; b < blocks; ++b) {
    INFO("seed " << seed << ", block " << b);
    REQUIRE(ex.begin_block(static_cast<std::uint64_t>(b), most) == Status::ok);
    for (int j = 0, n = 1 + draw(6); j < n; ++j) {
      const int cap = 1 + draw(most);
      const bool wrong = draw(8) == 0;
      INFO("job " << j << ", a cap of " << cap << ", the kind " << (wrong ? "wrong" : "right"));
      if (draw(2) == 0) {
        const int len = 1 + draw(job.left_in_tick());
        if (wrong) {
          swap.as = bdsm::rt::JobKind::tick;
          const auto before = job.digest();
          REQUIRE(job.run(len, cap) == Status::invalid_argument);
          REQUIRE(job.digest() == before);
          swap.as.reset();
          ++swapped;
        }
        REQUIRE(job.run(len, cap) == Status::ok);
        twin.run(len);
        REQUIRE(job.digest() == twin.job.digest());
        ++steps;
      } else {
        const int number = b + j;
        const double last = tick.result();
        if (wrong) {
          // Published (the executor knows nothing of kinds), and refused by the job function.
          REQUIRE(tick.run(ex, number, cap, bdsm::rt::JobKind::step) == Status::ok);
          REQUIRE(tick.result() == last);
          ++refusals;
        }
        REQUIRE(tick.run(ex, number, cap) == Status::ok);
        ++ticks;
        REQUIRE(tick.result() == TickJob::fold(number));
      }
      for (int u = 0; u < TickJob::kUnits; ++u) REQUIRE(tick.runs(u) == ticks);
      wd.tick();
    }
    ex.end_block();
  }
  ex.quiesce();
  CHECK(tick.refused() >= refusals);
  CHECK(refusals > 0);
  CHECK(swapped > 0);
  CHECK(steps > 0);
  CHECK(ticks > 0);
  KindUnits by_workers;
  for (int p = 1; p < most; ++p) by_workers.step += static_cast<std::uint64_t>(job.units_run(p));
  by_workers.tick = tick.by_workers();
  return by_workers;
}

std::uint64_t sum_all(const auto& pool, std::atomic<std::uint64_t> bdsmtest::pool::Counts::* field) {
  std::uint64_t n = (pool.counts(0).*field).load();
  return n + pool.workers_sum(field);
}

}  // namespace

TEST_CASE(
    "SpinWait in the test pool: the serial twin's bits at P = 1 up to the cores, every worker claiming units",
    "[pool][identity][tsan]") {
  const int jobs = env_int("BDSM_P3_JOBS", kTsan ? 300 : 400);
  for (int p = 1; p <= max_spin_p(); ++p) {
    Drive d;
    d.participants = p;
    d.jobs = jobs;
    d.seed = 1000U + static_cast<unsigned>(p);
    auto every_worker = [p](const auto& pool, const SynthJob& job) {
      for (int w = 1; w < p; ++w) {
        if (job.units_run(w) == 0 || pool.counts(w).jobs.load() == 0) return false;
      }
      return true;
    };
    check_pool<SpinWait>("SpinWait", p, Controls{}, d, every_worker,
                         [p](const auto& pool, const SynthJob& job) {
                           std::int64_t by_workers = 0;
                           for (int w = 1; w < p; ++w) {
                             INFO("worker " << w << " of P = " << p);
                             CHECK(job.units_run(w) > 0);  // coverage: the identity is not vacuous
                             CHECK(pool.counts(w).jobs.load() > 0);
                             by_workers += job.units_run(w);
                           }
                           WARN("SpinWait P = " << p << ": units run by workers " << by_workers << " of "
                                                << by_workers + job.units_run(0));
                         });
  }
}

TEST_CASE("ParkWait in the test pool: the serial twin's bits at every P (TSan: P = 2 and 4), parking in jobs",
          "[pool][identity][park][tsan]") {
  std::vector<int> ps;
  if (kTsan) {
    ps = {2, 4};
  } else {
    for (int p = 1; p <= max_p(); ++p) ps.push_back(p);
  }
  const int jobs = env_int("BDSM_P3_JOBS", 200);
  std::uint64_t parks = 0;
  for (const int p : ps) {
    Drive d;
    d.participants = p;
    d.jobs = jobs;
    d.seed = 2000U + static_cast<unsigned>(p);
    // ParkWait as P6's pools will run it: no hooks, kParkSpins checks before a park.
    check_pool<ParkWait<>>("ParkWait", p, Controls{}, d, AnyCoverage{}, [](const auto&, const SynthJob&) {});
    // With delays inside units, so that waits outlast HookedParkWait's 16 checks and park.
    Controls c;
    c.seed = 3000U + static_cast<unsigned>(p);
    c.delay_inside = 0.1;
    c.delay_wait = 0.05;
    c.delay_spins = 4000;
    d.seed = 4000U + static_cast<unsigned>(p);
    auto parked = [p](const auto& pool, const SynthJob&) {
      return p < 2 || sum_all(pool, &bdsmtest::pool::Counts::parks) > 0;
    };
    check_pool<HookedParkWait>("HookedParkWait", p, c, d, parked,
                               [&parks](const auto& pool, const SynthJob&) {
                                 parks += sum_all(pool, &bdsmtest::pool::Counts::parks);
                               });
  }
  WARN("ParkWait: parks inside jobs " << parks);
  if (ps.back() >= 2) CHECK(parks > 0);
}

// Claim: jobs of two kinds share a block and an executor (ADR-0003 15.4): whatever order they come in, a
// JobPlan's step jobs give their serial twin's bits and a tick-kind job, with a job function of its own, runs
// each of its units once and folds them in order; each takes the executor's next generation, so no claim of
// one job, or of a worker late to leave it, matches another's; and each job function refuses a descriptor of
// the other's kind, claiming nothing. Method: two_kinds() on the synthetic job and TickJob, at P = 1 through
// the serial executor (SerialSync and SpinWait) and at P = 1 .. max_p() through the test pool with SpinWait
// (up to the cores) and ParkWait, workers claiming units of both kinds.
TEST_CASE("jobs of two kinds in one block: each job's results, whatever runs beside it",
          "[pool][kinds][tsan]") {
  const int blocks = env_int("BDSM_P3_JOBS", kTsan ? 100 : 200);
  {
    SerialExecutor ex;
    Watchdog wd("two kinds, the serial executor", [](std::FILE* f) { std::fprintf(f, "one thread\n"); });
    CHECK(two_kinds<SerialSync>(ex, 1, blocks, 71, wd).tick == 0);
    CHECK(two_kinds<SpinWait>(ex, 1, blocks, 72, wd).tick == 0);
  }
  KindUnits units;
  for (int p = 1; p <= max_p(); ++p) {
    INFO("P = " << p);
    const auto check = [&]<class Wait>(std::uint64_t seed) {
      typename TestPool<Wait>::Options options;
      options.workers = p - 1;
      TestPool<Wait> pool(options);
      Watchdog wd = guard("two kinds in one block", pool);
      const KindUnits u = two_kinds<Wait>(pool, p, blocks, seed, wd);
      units.step += u.step;
      units.tick += u.tick;
    };
    if (p <= max_spin_p()) check.template operator()<SpinWait>(7100U + static_cast<unsigned>(p));
    if (!kTsan) check.template operator()<ParkWait<>>(7200U + static_cast<unsigned>(p));
  }
  WARN("two kinds in one block: units on workers, step kind " << units.step << ", tick kind " << units.tick);
  if (max_spin_p() >= 2) {
    CHECK(units.step > 0);
    CHECK(units.tick > 0);
  }
}

TEST_CASE("no lost wake: ParkWait above the core count under the seeded controls, the watchdog on guard",
          "[pool][park][wake][tsan]") {
  if (kTsan) SKIP("ParkWait's ThreadSanitizer runs are at P = 2 and 4 (the identity case)");
  const int c = cores();
  const int jobs = env_int("BDSM_P3_JOBS", 300);
  std::uint64_t parks = 0;
  std::uint64_t straggles = 0;
  for (const int p : {std::min(c + 1, 32), std::min(2 * c + 2, 48)}) {
    Drive d;
    d.participants = p;
    d.jobs = jobs;
    d.seed = 5000U + static_cast<unsigned>(p);
    d.max_jobs_per_block = 2;  // a wake per block or two: workers join jobs late, as they come
    // A short spin cap between jobs: above the cores, workers park soon rather than spin.
    check_pool<HookedParkWait>(
        "no lost wake", p, bdsmtest::pool::all_controls(6000U + static_cast<unsigned>(p)), d,
        [](const auto& pool, const SynthJob&) { return sum_all(pool, &bdsmtest::pool::Counts::parks) > 0; },
        [&](const auto& pool, const SynthJob&) {
          parks += sum_all(pool, &bdsmtest::pool::Counts::parks);
          straggles += pool.workers_sum(&bdsmtest::pool::Counts::straggles);
          CHECK(pool.workers_sum(&bdsmtest::pool::Counts::straggler_units) == 0);
        },
        200e-6);
  }
  WARN("above " << c << " cores: parks inside jobs " << parks << ", straggler holds " << straggles);
  CHECK(parks > 0);
}

TEST_CASE(
    "the elastic controls and the straggler under the hooked spin policy: the twin's bits, no deadlock, "
    "a straggler that claims nothing",
    "[pool][elastic][tsan]") {
  if (max_spin_p() < 2) SKIP("one core: no worker can run beside the caller");
  const int jobs = env_int("BDSM_P3_JOBS", kTsan ? 150 : 200);
  std::uint64_t straggles = 0, straggler_units = 0, stops = 0, shuffles = 0, delays = 0, skips = 0, lates = 0;
  std::uint64_t worker_units = 0, retired = 0;
  for (int p = 2; p <= max_spin_p(); ++p) {
    for (const Serialize mode : {Serialize::none, Serialize::workers, Serialize::caller_first}) {
      Drive d;
      d.participants = p;
      d.jobs = jobs;
      d.seed = 7000U + static_cast<unsigned>(p) * 10U + static_cast<unsigned>(mode);
      d.rebind_every = 7;  // quiesce with the workers live, stragglers included
      const Controls controls = bdsmtest::pool::all_controls(d.seed + 1, mode);
      // Workers took part: caller first, they entered jobs (and found them closed); else they ran units.
      auto took_part = [p, mode](const auto& pool, const SynthJob& job) {
        if (mode == Serialize::caller_first) return pool.workers_sum(&bdsmtest::pool::Counts::jobs) > 0;
        for (int w = 1; w < p; ++w) {
          if (job.units_run(w) > 0) return true;
        }
        return false;
      };
      check_pool<HookedSpinWait>(
          "elastic", p, controls, d, took_part, [&](const auto& pool, const SynthJob& job) {
            straggles += pool.workers_sum(&bdsmtest::pool::Counts::straggles);
            straggler_units += pool.workers_sum(&bdsmtest::pool::Counts::straggler_units);
            stops += pool.workers_sum(&bdsmtest::pool::Counts::stops);
            shuffles += sum_all(pool, &bdsmtest::pool::Counts::shuffles);
            delays += sum_all(pool, &bdsmtest::pool::Counts::delays);
            skips += pool.workers_sum(&bdsmtest::pool::Counts::skips);
            lates += pool.workers_sum(&bdsmtest::pool::Counts::lates);
            retired += pool.workers_sum(&bdsmtest::pool::Counts::retired);
            std::int64_t units = 0;
            for (int w = 1; w < p; ++w) units += job.units_run(w);
            if (mode == Serialize::caller_first) {
              CHECK(units == 0);  // the caller completes each job alone; the workers find it closed
              CHECK(pool.workers_sum(&bdsmtest::pool::Counts::jobs) > 0);
            } else {
              worker_units += static_cast<std::uint64_t>(units);
            }
          });
    }
  }
  WARN("elastic controls: straggler holds "
       << straggles << ", stops " << stops << ", shuffled claims " << shuffles << ", delays " << delays
       << ", jobs skipped " << skips << ", late entries " << lates << ", jobs retired by quiesce " << retired
       << ", units run by workers " << worker_units);
  CHECK(straggler_units == 0);  // a straggler claims nothing
  CHECK(straggles > 0);
  CHECK(stops > 0);
  CHECK(shuffles > 0);
  CHECK(delays > 0);
  CHECK(skips > 0);
  CHECK(lates > 0);
  CHECK(worker_units > 0);
}

TEST_CASE(
    "the claim order: at P = 1, with dropped workers, serialized and caller first, every trailing unit its "
    "twin's; a trailing unit before its driver is refused",
    "[pool][order][tsan]") {
  const int jobs = env_int("BDSM_P3_JOBS", 200);
  const Shape shape{3, true, true, 4};
  Drive d;
  d.participants = 4;
  d.jobs = jobs;
  d.seed = 9001;
  d.random_caps = false;
  SECTION("P = 1: the serial executor, SpinWait (SerialSync is the twin itself)") {
    SerialExecutor ex;
    SynthJob job(shape);
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<SpinWait>(ex) == Status::ok);
    Twin twin(shape);
    Watchdog wd("order, the serial executor", [&job](std::FILE* f) {
      std::fprintf(f, "the serial executor: participant 0 alone\n");
      job.dump(f);
    });
    std::mt19937 rng(17);
    for (int k = 0; k < jobs; ++k) {
      const int n = 1 + static_cast<int>(rng() % static_cast<unsigned>(job.left_in_tick()));
      REQUIRE(ex.begin_block(1, 1) == Status::ok);
      REQUIRE(job.run(n, 1) == Status::ok);
      ex.end_block();
      wd.tick();
      twin.run(n);
      REQUIRE(job.digest() == twin.job.digest());
    }
  }
  SECTION("P = 1: the test pool with no worker, SerialSync and SpinWait") {
    Drive one = d;
    one.participants = 1;
    check_pool<SerialSync>("order, SerialSync", 1, Controls{}, one, AnyCoverage{},
                           [](const auto&, const SynthJob&) {});
    check_pool<SpinWait>("order, SpinWait", 1, Controls{}, one, AnyCoverage{},
                         [](const auto&, const SynthJob&) {});
  }
  SECTION("jobs of cap 1 on a pool of 4: the workers take no part") {
    TestPool<SpinWait> pool({3});
    SynthJob job(shape);
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<SpinWait>(pool) == Status::ok);
    Twin twin(shape);
    {
      Watchdog wd = guard("order, cap 1", pool, &job);
      std::mt19937 rng(23);
      for (int k = 0; k < jobs; ++k) {
        REQUIRE(pool.begin_block(static_cast<std::uint64_t>(k), 4) == Status::ok);  // workers awake
        const int n = 1 + static_cast<int>(rng() % static_cast<unsigned>(job.left_in_tick()));
        REQUIRE(job.run(n, 1) == Status::ok);
        pool.end_block();
        twin.run(n);
        REQUIRE(job.digest() == twin.job.digest());
        wd.tick();
      }
    }
    pool.quiesce();
    for (int w = 1; w <= 3; ++w) CHECK(job.units_run(w) == 0);
  }
  SECTION("dropped workers: every worker sits out every job (SpinWait)") {
    Controls c;
    c.skip_job = 1.0;
    auto skipped = [](const auto& pool, const SynthJob&) {
      return pool.workers_sum(&bdsmtest::pool::Counts::skips) > 0;
    };
    check_pool<SpinWait>("order, dropped", 4, c, d, skipped, [](const auto& pool, const SynthJob& job) {
      for (int w = 1; w <= 3; ++w) CHECK(job.units_run(w) == 0);
      CHECK(pool.workers_sum(&bdsmtest::pool::Counts::skips) > 0);
    });
  }
  SECTION("dropped workers at random, stopped workers (the hooked spin policy)") {
    Controls c;
    c.seed = 31;
    c.skip_job = 0.5;
    c.stop = 0.2;
    check_pool<HookedSpinWait>("order, some dropped", 4, c, d, AnyCoverage{},
                               [](const auto&, const SynthJob&) {});
  }
  SECTION("caller first: the workers enter each job once run() has returned and find it closed") {
    Controls c;
    c.serialize = Serialize::caller_first;
    auto entered = [](const auto& pool, const SynthJob&) {
      return pool.workers_sum(&bdsmtest::pool::Counts::jobs) > 0;
    };
    check_pool<SpinWait>("order, caller first", 4, c, d, entered, [](const auto& pool, const SynthJob& job) {
      for (int w = 1; w <= 3; ++w) CHECK(job.units_run(w) == 0);
      CHECK(pool.workers_sum(&bdsmtest::pool::Counts::jobs) > 0);
    });
  }
  SECTION("workers serialized beside the running caller") {
    Controls c;
    c.serialize = Serialize::workers;
    check_pool<SpinWait>("order, serialized", 4, c, d, AnyCoverage{}, [](const auto&, const SynthJob&) {});
  }
  SECTION("the plan builder refuses a trailing unit before its driver (R8c)") {
    SynthJob job(shape);
    std::vector<bdsm::rt::SubBlockSpec> subblocks(job.spec().subblocks.begin(), job.spec().subblocks.end());
    REQUIRE(subblocks.size() >= 2);
    REQUIRE(subblocks[0].kind == bdsm::rt::SubBlockKind::driver);
    REQUIRE(subblocks[1].kind == bdsm::rt::SubBlockKind::trailing);
    std::swap(subblocks[0], subblocks[1]);  // cluster 1's trailing unit before its driver
    const bdsm::rt::JobSpec spec{shape.max_participants, job.spec().clusters, subblocks};
    bdsm::HeapArena arena(bdsm::rt::JobPlan::required_bytes(spec));
    bdsm::rt::JobPlan plan;
    CHECK(plan.init(arena, spec) == Status::invalid_argument);
    CHECK(!plan.ready());
    std::swap(subblocks[0], subblocks[1]);
    const bdsm::rt::JobSpec good{shape.max_participants, job.spec().clusters, subblocks};
    bdsm::HeapArena arena2(bdsm::rt::JobPlan::required_bytes(good));
    CHECK(plan.init(arena2, good) == Status::ok);
  }
}

TEST_CASE(
    "fp_control: the caller under DenormalGuard, units in the subnormal range, the twin's bits; without "
    "the copy they differ",
    "[pool][fp][tsan]") {
  const int p = std::min(4, max_spin_p());
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  Shape tiny{3, true, true, p};
  tiny.scale = 0x1p-1050;  // the clusters' values subnormal (doubles are normal from 0x1p-1022)
  const int jobs = env_int("BDSM_P3_JOBS", 300);
  std::vector<int> lengths;
  std::mt19937 rng(41);
  // The data reach the subnormal range: the same jobs unflushed and flushed give different bits.
  std::vector<std::uint64_t> unflushed;
  {
    Twin plain(tiny);
    for (int k = 0; k < 16; ++k) {
      lengths.push_back(1 + static_cast<int>(rng() % static_cast<unsigned>(plain.job.left_in_tick())));
      plain.run(lengths.back());
    }
    unflushed = plain.job.digest();
  }
  {
    bdsm::DenormalGuard flushing;  // flush-to-zero, for the flushed twin
    if (!bdsm::DenormalGuard::active()) SKIP("no flush-to-zero control on this target");
    Twin flushed(tiny);
    for (const int n : lengths) flushed.run(n);
    REQUIRE(flushed.job.digest() != unflushed);
  }
  auto run_pool = [&](bool drop_copy, int& mismatches, std::int64_t& worker_units) {
    Controls c;
    c.drop_fp_copy = drop_copy;
    // The pool's threads start before the caller turns flush-to-zero on, so they run under the
    // default control unless a job copies the caller's. On Linux a new thread inherits its creator's
    // floating-point environment (pthread_create), so workers started under the guard would flush
    // already, and the defeated copy below could show no difference (CI on 2026-12-19: 0 of 300).
    TestPool<SpinWait> pool({p - 1, c});
    bdsm::DenormalGuard flushing;  // the caller's control from here on: flush-to-zero
    SynthJob job(tiny);
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<SpinWait>(pool) == Status::ok);
    Twin twin(tiny);
    {
      Watchdog wd = guard("fp_control", pool, &job);
      std::mt19937 jr(43);
      // The planned jobs, then more (a loaded machine) until workers have run units, and with the
      // copy defeated until a job differs.
      auto enough = [&] {
        std::int64_t units = 0;
        for (int w = 1; w < p; ++w) units += job.units_run(w);
        return units > 0 && (!drop_copy || mismatches > 0);
      };
      const bdsmtest::CoverageLoop loop(jobs);
      for (int k = 0; loop.more(k, enough); ++k) {
        REQUIRE(pool.begin_block(static_cast<std::uint64_t>(k), p) == Status::ok);
        const int n = 1 + static_cast<int>(jr() % static_cast<unsigned>(job.left_in_tick()));
        REQUIRE(job.run(n, p) == Status::ok);
        pool.end_block();
        twin.run(n);
        if (job.digest() != twin.job.digest()) ++mismatches;
        wd.tick();
      }
    }
    pool.quiesce();
    for (int w = 1; w < p; ++w) worker_units += job.units_run(w);
  };
  int mismatches = 0;
  std::int64_t worker_units = 0;
  run_pool(false, mismatches, worker_units);
  CHECK(mismatches == 0);  // every unit, on any participant, ran under the caller's control
  CHECK(worker_units > 0);
  int defeated = 0;
  std::int64_t defeated_units = 0;
  run_pool(true, defeated, defeated_units);
  WARN("fp_control at P = " << p << ": worker units " << worker_units << "; with the copy defeated, "
                            << defeated << " of " << jobs << " jobs differ (worker units " << defeated_units
                            << ")");
  CHECK(defeated > 0);  // without the copy the workers' units flush nothing: the results differ
}

namespace {

// ---- The real-time checks (the P3 plan, P3.2, "Tests (real time)"; read-tests.md 3.8) ----------------

using bdsmtest::rt::Probe;
using bdsmtest::rt::ThreadCounts;
using bdsmtest::rt::WindowCounts;

/// The probe's own code, run once in this process before any measured region (the faults of its first
/// execution are its own).
void warm_probe() {
  Probe probe;
  REQUIRE(probe.spawn(0, [&probe] {
    for (long b = 0; b < 4; ++b) {
      Probe::note_wake(b);
      probe.begin_window();
      {
        Probe::Region region(b);
      }
      probe.end_window(b);
    }
  }));
  probe.join_all();
}

bool any_window(const std::array<std::uint64_t, 4>& set) { return (set[0] | set[1] | set[2] | set[3]) != 0; }

/// One instance's counts, read once its threads have exited.
struct RtRun {
  std::vector<ThreadCounts> threads;   // participant p
  std::vector<std::string> text;       // the probe's description of participant p
  WindowCounts window;                 // participant 0's windows (macOS)
  std::vector<std::int64_t> units;     // the job's units run by participant p
  std::vector<std::uint64_t> entered;  // jobs worker w entered (0 for participant 0)
  int blocks = 0;
  int refused = 0;
  int late = 0;  // blocks a worker had not joined within the deadline when the window opened
  bool identical = false;
};

constexpr int kRtBlocks = 48;  // from block one; more (up to kRtMostBlocks) until every worker entered a job
constexpr int kRtMostBlocks = 200;  // within the 256 blocks of the windows' sets
constexpr int kRtJobsPerBlock = 3;

/// One instance of the pool, the probe and the synthetic job at P participants, built here (off the
/// participants' threads, as prepare() builds them) and run from its block one. Participant 0, a probe
/// thread, opens each block (begin_block wakes the workers parked on the block word), waits until every
/// worker has joined it, then opens a macOS window and its region around the block's jobs, closes both,
/// and ends the block; every block has P participants. The workers spin in jobs (SpinWait), each in one
/// region per block, and park between blocks. The job's bits are its serial twin's.
///
/// The wait for the workers is the test's, outside the window and the region: a worker still on its way
/// to park after the block before (woken late, on a loaded machine) would put its park's system calls in
/// this block's window, which counts the task's (macOS); a worker in the block parks only after
/// end_block. So no worker parks inside a window, which closes before end_block.
RtRun run_rt_instance(int p) {
  RtRun out;
  Probe probe;
#if defined(__linux__)
  if (Probe::exact_syscalls()) REQUIRE(probe.supervisor_running());  // Linux counts must be live
#endif
  {
    TestPool<SpinWait> pool({p - 1, Controls{}, &probe});  // after the probe; joined before it ends
    for (int w = 1; w < p; ++w) REQUIRE(pool.attached(w));
    const Shape shape{3, true, true, p};
    SynthJob job(shape);  // after the pool: its plan quiesces the pool when it goes
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<SpinWait>(pool) == Status::ok);
    std::vector<int> lengths;
    lengths.reserve(static_cast<std::size_t>(kRtJobsPerBlock * kRtMostBlocks));  // no allocation in a region
    std::atomic<int> refused{0};
    int blocks = 0;
    int late = 0;
    // The workers park on the block word before block one, past the atomic wait's spinning and yielding
    // (system calls a macOS window would count): block one's begin_block wakes them.
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    REQUIRE(probe.spawn(0, [&] {
      bdsmtest::pool::Rng rng;
      rng.state = 0x5EED0000U + static_cast<std::uint64_t>(p);
      auto entered_all = [&] {
        for (int w = 1; w < p; ++w) {
          if (pool.counts(w).jobs.load(std::memory_order_relaxed) == 0) return false;
        }
        return true;
      };
      auto joined_all = [&](int b) {  // every worker in block b (its region open, or about to be)
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        for (int w = 1; w < p; ++w) {
          while (pool.blocks_joined(w) < static_cast<std::uint64_t>(b) + 1) {
            if (std::chrono::steady_clock::now() > until) return false;
            bdsm::rt::cpu_relax();
          }
        }
        return true;
      };
      for (int b = 0; b < kRtBlocks || (b < kRtMostBlocks && !entered_all()); ++b) {
        if (pool.begin_block(static_cast<std::uint64_t>(b), p) != Status::ok) refused.fetch_add(1);
        if (!joined_all(b)) ++late;
        probe.begin_window();  // after begin_block's wake, every worker in the block
        {
          Probe::Region region(b);
          for (int j = 0; j < kRtJobsPerBlock; ++j) {
            const int n = 1 + static_cast<int>(rng.below(static_cast<std::uint32_t>(job.left_in_tick())));
            if (job.run(n, p) != Status::ok) refused.fetch_add(1);
            lengths.push_back(n);  // reserved: no allocation
          }
        }
        probe.end_window(b);  // before end_block
        pool.end_block();
        blocks = b + 1;
      }
    }));
    probe.join_all();
    out.blocks = blocks;
    out.refused = refused.load();
    out.late = late;
    Twin twin(shape);
    for (const int n : lengths) twin.run(n);
    out.identical = job.digest() == twin.job.digest();
    for (int q = 0; q < p; ++q) {
      out.units.push_back(job.units_run(q));
      out.entered.push_back(q == 0 ? 0 : pool.counts(q).jobs.load());
    }
  }  // the job, then the pool: quiesced, and its workers joined, before the probe ends
  for (int q = 0; q < p; ++q) {
    out.threads.push_back(probe.counts(q));
    out.text.push_back(probe.describe(q));
  }
  out.window = probe.window();
  return out;
}

}  // namespace

TEST_CASE(
    "the real-time check: the probe from block one in a fresh instance at P = 2 and min(4, the cores), "
    "SpinWait in jobs, parking between blocks",
    "[pool][probe][rt][tsan]") {
  const int top = std::min(4, max_spin_p());
  if (top < 2) SKIP("one core: no worker can run beside the caller");
  warm_probe();
  std::vector<int> ps{2};
  if (top > 2) ps.push_back(top);
  for (const int p : ps) {
    INFO("P = " << p);
    const RtRun first = run_rt_instance(p);  // the first instance in the process
    const RtRun fresh = run_rt_instance(p);
    // macOS counts system calls and faults task-wide over participant 0's windows (rt_probe.hpp), so
    // another thread's call can land in one: as P1.1a's check_serial_step, up to two more fresh
    // instances, judging only blocks whose window had a call or a fault in every fresh instance (one on
    // the measured path recurs in its block; another thread's lands where its timing puts it). The first
    // instance's windows are reported, not judged: they take the first execution of the code's pages.
    bool calls_recur = true;  // Linux: every count is the thread's own
    bool faults_recur = true;
    if (Probe::task_wide_counts()) {
      std::array<std::uint64_t, 4> calls = fresh.window.call_blocks;
      std::array<std::uint64_t, 4> faults = fresh.window.fault_blocks;
      for (int again = 0; again < 2 && (any_window(calls) || any_window(faults)); ++again) {
        const RtRun rerun = run_rt_instance(p);
        for (std::size_t i = 0; i < calls.size(); ++i) {
          calls[i] &= rerun.window.call_blocks[i];
          faults[i] &= rerun.window.fault_blocks[i];
        }
      }
      calls_recur = any_window(calls);
      faults_recur = any_window(faults);
    }
    auto threads_text = [p](const RtRun& run) {
      std::string t;
      for (int q = 0; q < p; ++q) {
        const ThreadCounts& c = run.threads[static_cast<std::size_t>(q)];
        t += " [" + std::to_string(q) + ": regions " + std::to_string(c.regions) + ", units " +
             std::to_string(run.units[static_cast<std::size_t>(q)]) + ", wakes " + std::to_string(c.wakes) +
             ", parks " + std::to_string(c.parks) + ", system calls " + std::to_string(c.syscalls) +
             ", faults " + std::to_string(c.faults) + "]";
      }
      return t;
    };
    std::printf(
        "[P3.2 real time] P = %d: the first instance %d blocks,%s; windows %ld, %ld system calls, %ld faults "
        "(first in block %ld). A fresh instance %d blocks,%s; windows %ld, %ld system calls, %ld faults "
        "(first in "
        "block %ld; in a block of every fresh instance: calls %s, faults %s). -1: not measured in this "
        "build\n",
        p, first.blocks, threads_text(first).c_str(), first.window.windows, first.window.syscalls,
        first.window.faults, first.window.first_bad_block, fresh.blocks, threads_text(fresh).c_str(),
        fresh.window.windows, fresh.window.syscalls, fresh.window.faults, fresh.window.first_bad_block,
        calls_recur ? "yes" : "no", faults_recur ? "yes" : "no");
    for (const RtRun* run : {&first, &fresh}) {
      const bool is_fresh = run == &fresh;
      INFO((is_fresh ? "a fresh instance" : "the first instance") << ", " << run->blocks << " blocks");
      CHECK(run->refused == 0);
      CHECK(run->late == 0);
      CHECK(run->identical);  // the serial twin's bits
      for (int q = 0; q < p; ++q) {
        const auto i = static_cast<std::size_t>(q);
        const ThreadCounts& c = run->threads[i];
        INFO(run->text[i]);
        CHECK(c.attached);
        if (Probe::counts_allocations()) CHECK((c.allocations == 0 && c.frees == 0));
        CHECK(c.wakes_in_region == 0);  // per block id: the wake and the parks outside regions,
        CHECK(c.parks_in_region == 0);
        CHECK(c.extra_wakes == 0);  // at most one wake on the audio thread,
        CHECK(c.extra_parks == 0);  // at most one park per worker
        if (q == 0) {
          CHECK(c.regions == run->blocks);
          CHECK(c.parks == 0);
          CHECK(c.wakes >= 1);  // block one woke the parked workers: the escape ran
        } else {
          CHECK(c.regions == run->blocks);  // the worker took part in every block
          CHECK(c.wakes == 0);
          CHECK(c.parks > 0);
          CHECK(run->entered[i] > 0);
        }
        // Linux: system calls per thread, in both instances (none in a region; the probe's supervisor).
        if (Probe::exact_syscalls() && c.syscalls >= 0) CHECK(c.syscalls == 0);
        // Page faults per thread (Linux), in the fresh instance: the first takes the code's first execution.
        if (is_fresh && Probe::exact_faults() && c.faults >= 0) CHECK(c.faults == 0);
      }
    }
    // macOS: participant 0's windows, task-wide, from after begin_block's wake to before end_block (no
    // worker parks in one), in the fresh instance where a block recurred.
    if (Probe::task_wide_counts() && fresh.window.measured) {
      if (Probe::exact_syscalls() && calls_recur) CHECK(fresh.window.syscalls == 0);
      if (Probe::exact_faults() && faults_recur) CHECK(fresh.window.faults == 0);
    }
  }
}

namespace {

/// The plugin's call shape for a block: one nonblocking function that opens the block, runs its jobs and
/// ends it, as processBlock will. RealtimeSanitizer checks all it calls (begin_block's wake excepted, the
/// one escape, under ScopedDisabler) and, on the workers, every job function they run: JobPlan's entry is
/// nonblocking on every participant.
struct BlockCall {
  bdsm::rt::Executor* executor = nullptr;
  SynthJob* job = nullptr;
  const int* lengths = nullptr;  // the block's jobs, in samples
  int jobs = 0;
  int participants = 1;
};
Status process_block(const BlockCall& b, std::uint64_t id) noexcept BDSM_NONBLOCKING {
  const Status s = b.executor->begin_block(id, b.participants);
  if (s != Status::ok) return s;
  Status r = Status::ok;
  for (int j = 0; j < b.jobs && r == Status::ok; ++j) r = b.job->run(b.lengths[j], b.participants);
  b.executor->end_block();
  return r;
}

#if defined(__has_feature)
#if __has_feature(realtime_sanitizer)
#define BDSMTEST_POOL_RTSAN 1
#endif
#endif
#if defined(BDSMTEST_POOL_RTSAN)
constexpr bool kRtsan = true;
#else
constexpr bool kRtsan = false;
#endif

}  // namespace

TEST_CASE(
    "RealtimeSanitizer: the synthetic job from a nonblocking block function at P = 1, 2 and 4, SpinWait in "
    "jobs",
    "[pool][rtsan][tsan]") {
  // In the rtsan build every blocking call the block function makes, on the audio thread or in a
  // worker's job, aborts the test with RealtimeSanitizer's report (rtsan_pool_canary checks that a
  // worker's is reported); elsewhere this is the same call shape's identity check. P = 4 needs the cores
  // (the rtsan job's runner has 4 vCPUs): SpinWait never runs above them.
  std::vector<int> ps;
  for (const int p : {1, 2, 4}) {
    if (p <= max_spin_p()) ps.push_back(p);
  }
  if (ps.back() < 4 && max_spin_p() > 2) ps.push_back(max_spin_p());
  const int blocks = env_int("BDSM_P3_JOBS", 120);
  for (const int p : ps) {
    INFO("P = " << p);
    TestPool<SpinWait> pool({p - 1});
    const Shape shape{3, true, true, p};
    SynthJob job(shape);
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<SpinWait>(pool) == Status::ok);
    Twin twin(shape);
    std::mt19937 rng(static_cast<unsigned>(61 + p));
    std::array<int, 4> lengths{};
    int b = 0;
    auto workers_ran = [&] {
      for (int w = 1; w < p; ++w) {
        if (pool.counts(w).jobs.load() == 0) return false;
      }
      return true;
    };
    {
      Watchdog wd = guard("RealtimeSanitizer's check", pool, &job);
      const bdsmtest::CoverageLoop loop(blocks);
      for (; loop.more(b, workers_ran); ++b) {
        // The block's jobs, planned outside the block function: each within the samples left in its tick.
        const int jobs = 1 + static_cast<int>(rng() % 4U);
        int left = job.left_in_tick();
        for (int j = 0; j < jobs; ++j) {
          lengths[static_cast<std::size_t>(j)] = 1 + static_cast<int>(rng() % static_cast<unsigned>(left));
          left -= lengths[static_cast<std::size_t>(j)];
          if (left == 0) left = bdsm::kControlPeriod;
        }
        const BlockCall call{&pool, &job, lengths.data(), jobs, p};
        REQUIRE(process_block(call, static_cast<std::uint64_t>(b)) == Status::ok);
        for (int j = 0; j < jobs; ++j) twin.run(lengths[static_cast<std::size_t>(j)]);
        REQUIRE(job.digest() == twin.job.digest());
        wd.tick();
      }
    }
    pool.quiesce();
    std::int64_t by_workers = 0;
    for (int w = 1; w < p; ++w) {
      INFO("worker " << w);
      CHECK(pool.counts(w).jobs.load() > 0);
      by_workers += job.units_run(w);
    }
    WARN("RealtimeSanitizer " << (kRtsan ? "on" : "off") << ", P = " << p << ": " << b
                              << " blocks, units run by "
                              << "workers " << by_workers << " of " << by_workers + job.units_run(0));
  }
}

namespace {
// The canary's violation: a job function whose worker allocates. Only here is -Wfunction-effects off,
// for the compile-time check would refuse it; RealtimeSanitizer must catch it at run time.
#if defined(__clang__) && defined(__has_warning)
#if __has_warning("-Wfunction-effects")
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wfunction-effects"
#define BDSMTEST_POOL_EFFECTS_OFF 1
#endif
#endif
void* volatile g_canary_sink = nullptr;  // a direct operator new call cannot be elided
void allocating_job(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
  if (call.participant == 0) return;
  g_canary_sink = ::operator new(16);
  ::operator delete(g_canary_sink);
  static_cast<std::atomic<int>*>(call.ctx)->store(1, std::memory_order_release);
}
#if defined(BDSMTEST_POOL_EFFECTS_OFF)
#pragma clang diagnostic pop
#endif
}  // namespace

// Hidden (not run by default). In the rtsan build ctest's rtsan_pool_canary runs it and passes only if
// RealtimeSanitizer reports the allocation a worker makes inside a job function: proof that its checks
// reach the workers' jobs, not only the audio thread.
TEST_CASE("RTSan canary: an allocation in a worker's job function is reported", "[.rtsan-canary]") {
  TestPool<SpinWait> pool({1});
  std::atomic<int> done{0};
  REQUIRE(pool.begin_block(0, 2) == Status::ok);
  REQUIRE(pool.run(bdsm::rt::Job{&allocating_job, &done}, 2) == Status::ok);
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
  while (done.load(std::memory_order_acquire) == 0 && std::chrono::steady_clock::now() < until) {
    std::this_thread::yield();
  }
  pool.end_block();
  REQUIRE(done.load() == 1);  // the worker ran the job
  SUCCEED("not reported: RealtimeSanitizer is not active in this build");
}

TEST_CASE(
    "misuse fuzz through the test pool, its seeded controls on: refusals as documented, otherwise the "
    "twin's bits; R12 refused",
    "[pool][fuzz][tsan]") {
  const int seeds = env_int("BDSM_PROTOCOL_FUZZ_SEEDS", 2);
  const int steps = env_int("BDSM_PROTOCOL_FUZZ_STEPS", kTsan ? 300 : 600);
  for (int s = 0; s < seeds; ++s) {
    INFO("fuzz seed " << s);
    if (max_spin_p() >= 4) {
      TestPool<HookedSpinWait> pool({3, bdsmtest::pool::all_controls(800U + static_cast<unsigned>(s))});
      Watchdog wd = guard("misuse fuzz, hooked spin", pool);
      bdsmtest::job::misuse_fuzz<HookedSpinWait>(pool, 810U + static_cast<unsigned>(s), steps,
                                                 [&wd] { wd.tick(); });
    }
    {
      TestPool<HookedParkWait> pool({3, bdsmtest::pool::all_controls(820U + static_cast<unsigned>(s))});
      Watchdog wd = guard("misuse fuzz, park", pool);
      bdsmtest::job::misuse_fuzz<HookedParkWait>(pool, 830U + static_cast<unsigned>(s), steps,
                                                 [&wd] { wd.tick(); });
    }
  }
  // R12: a job function that calls run() on its own executor is refused and runs nothing.
  struct Nested {
    TestPool<SpinWait>* pool = nullptr;
    Status inner = Status::ok;
    int calls = 0;
    static void fn(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
      auto& n = *static_cast<Nested*>(call.ctx);
      if (call.participant != 0) return;
      ++n.calls;
      n.inner = n.pool->run(bdsm::rt::Job{&Nested::fn, &n}, 1);
    }
  };
  TestPool<SpinWait> pool({1});
  Nested nested;
  nested.pool = &pool;
  REQUIRE(pool.begin_block(1, 2) == Status::ok);
  REQUIRE(pool.run(bdsm::rt::Job{&Nested::fn, &nested}, 2) == Status::ok);
  pool.end_block();
  CHECK(nested.calls == 1);
  CHECK(nested.inner == Status::not_ready);
  CHECK(pool.max_participants() == 2);
  CHECK(pool.begin_block(2, 3) == Status::invalid_argument);
  CHECK(pool.begin_block(2, 0) == Status::invalid_argument);
  CHECK(pool.run(bdsm::rt::Job{&Nested::fn, &nested}, 1) == Status::not_ready);  // no block open
}

TEST_CASE(
    "R12 through the plan: run called from inside a job at P = 1 and 2 is refused before it writes anything",
    "[pool][r12][tsan]") {
  // The check's finding: the plan rewrote the running job (its length, faults and sub-block baseline)
  // before the executor refused the call; at P = 2, once the worker had run sub-block units,
  // participant 0's end-of-job wait then never ended. job_check.hpp's nested_run_check: the twin's
  // bits, last_fault() kept, the watchdog on guard.
  for (const int p : {1, 2}) {
    if (p > max_spin_p()) break;
    INFO("P = " << p);
    TestPool<SpinWait> pool({p - 1});
    Watchdog wd = guard("R12 through the plan", pool);
    bdsmtest::job::nested_run_check<SpinWait>(pool, p, 600U + static_cast<unsigned>(p), 24,
                                              [&wd] { wd.tick(); });
  }
}

TEST_CASE(
    "the counts across their 2^32 wrap in the test pool: the twin's bits with SpinWait at P = 1 up to the "
    "cores",
    "[pool][wrap][tsan]") {
  // The check's finding: no test took a count across 2^32 (job_check.hpp's wrap_check: the counts
  // seeded 16 and 8 below it, every participant's count taken across it).
  for (int p = 1; p <= max_spin_p(); ++p) {
    INFO("P = " << p);
    TestPool<SpinWait> pool({p - 1});
    Watchdog wd = guard("the counts across their wrap", pool);
    bdsmtest::job::wrap_check<SpinWait>(pool, p, 800U + static_cast<unsigned>(p), 60, [&wd] { wd.tick(); });
  }
}
