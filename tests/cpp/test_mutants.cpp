// The protocol mutants' checks (the P3 plan, P3.2, "Tests (protocol mutants on the synthetic job)"). Each
// case runs the synthetic job (job_fixture.hpp) in a configuration that the mutants its tags name fail,
// under SpinWait or the hooked spin policy, which counts as SpinWait (it adds no synchronization); never
// under ParkWait, whose park can add the very edge a mutant removes. On the real headers every case
// passes, and the real build registers them (the tsan label, RUN_SERIAL). A mutant is a patch the build
// applies to a copy of the core header it changes (scripts/mutants: apply_patch.py, no fuzz), first on the
// include path of a test binary built from this file (M6b's from test_executor.cpp), which must fail the
// cases named for it; scripts/mutants/run.sh builds and runs the table:
// - M5, a count stored relaxed: ThreadSanitizer, SpinWait at P = 2 to min(4, the cores) ([M5]);
// - M6a, a claim without its generation (the ticket's order unchecked): the straggler, held at every job
//   and worker until the next is published, claims a unit of a finished job (the hooked spin policy;
//   [M6]). It also runs in the tsan label as an expected failure: it fails on every run;
// - M7, counts shared across clusters; M8, a sub-block claim without its scope; M9, run() returning
//   before the sub-block units finish: Leg A (each job against the serial twin as run() returns), the
//   watchdog or ThreadSanitizer, SpinWait at P = 2 to min(4, the cores) ([M7], [M8], [M9]);
// - M14, a barrier that counts participants: the watchdog, every worker dropped, or the caller first
//   ([M14]);
// - M22a, a trailing unit claimable before its driver (the claim order without R8b and R8c's check): the
//   plan builder refuses the order; built anyway, Leg A under SerialSync at P = 1, and the watchdog under
//   SpinWait with every worker dropped ([M22a][serial], [M22a][spin]);
// - M22b, a driver that claims another cluster's trailing unit while it waits (R8a broken): the watchdog,
//   the drivers steered onto two workers through the hooked spin policy's switch points ([M22b]).
// PM_P3_JOBS sets the jobs per configuration, PM_P3_WATCHDOG_S the watchdog (the runner lowers it).
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "pm/config.hpp"
#include "pm/pools/park_wait.hpp"
#include "pm/rt/executor.hpp"
#include "pm/rt/job.hpp"
#include "pm/rt/sync.hpp"

#include "job_check.hpp"
#include "job_fixture.hpp"
#include "test_pool.hpp"

namespace {

using pm::Status;
using pm::rt::SerialExecutor;
using pm::rt::SerialSync;
using pm::rt::SpinWait;
using pmtest::job::Shape;
using pmtest::job::SynthJob;
using pmtest::job::Twin;
using pmtest::pool::Controls;
using pmtest::pool::Counts;
using pmtest::pool::env_int;
using pmtest::pool::HookedSpinWait;
using pmtest::pool::kTsan;
using pmtest::pool::max_spin_p;
using pmtest::pool::Serialize;
using pmtest::pool::TestPool;
using pmtest::pool::Watchdog;

/// A watchdog that outlives the pool it reports on: declared before the pool, it also ends a hang in
/// the pool's or the plan's teardown (a mutant can leave a worker inside fn for ever).
template <class Pool>
class Guard {
 public:
  explicit Guard(const char* what) : wd_(what, [this](std::FILE* f) { dump(f); }) {}
  void watch(const Pool* pool) noexcept { pool_.store(pool, std::memory_order_release); }
  void tick() noexcept { wd_.tick(); }

 private:
  void dump(std::FILE* f) const {
    if (const Pool* p = pool_.load(std::memory_order_acquire)) p->dump(f);
  }
  std::atomic<const Pool*> pool_{nullptr};
  Watchdog wd_;
};

/// How run_pool runs a configuration.
struct Run {
  int participants = 2;
  int jobs = 100;
  std::uint64_t seed = 1;
  bool random_caps = true;      ///< a third of the jobs at a cap of 1 .. participants
  bool trailing_first = false;  ///< the plan built with cluster 1's trailing unit before its driver
};

/// Every job's bits against the serial twin's, as run() returns (Leg A).
bool leg_a(const SynthJob& job, const Twin& twin) { return job.digest() == twin.job.digest(); }

/// The synthetic job's sub-block units with cluster 1's trailing unit moved before its driver.
std::vector<pm::rt::SubBlockSpec> trailing_first(const SynthJob& job) {
  std::vector<pm::rt::SubBlockSpec> order(job.spec().subblocks.begin(), job.spec().subblocks.end());
  REQUIRE(order.size() >= 2);
  REQUIRE(order[0].kind == pm::rt::SubBlockKind::driver);
  REQUIRE(order[1].kind == pm::rt::SubBlockKind::trailing);
  std::swap(order[0], order[1]);
  return order;
}

/// `run.jobs` jobs of the three-cluster job on a TestPool<Wait> of `run.participants` with `controls`, in
/// blocks of one to four jobs, each checked against the serial twin as run() returns (Leg A), then
/// `after(pool, job)`; then more, checked alike, until `covered(pool, job)` holds, at most 20 times as
/// many (a loaded machine gives the workers little time). A guard spans the run and the teardown.
/// False, with nothing run, if the plan builder refused the order (run.trailing_first).
template <class Wait, class Covered, class After>
bool run_pool(const char* what, const Run& run, const Controls& controls, Covered&& covered, After&& after) {
  INFO(what << " at P = " << run.participants << ", seed " << run.seed);
  Guard<TestPool<Wait>> guard(what);
  typename TestPool<Wait>::Options options;
  options.workers = run.participants - 1;
  options.controls = controls;
  TestPool<Wait> pool(options);
  guard.watch(&pool);
  const Shape shape{3, true, true, run.participants};
  SynthJob job(shape);  // after the pool: its plan quiesces the pool when it goes
  if (run.trailing_first) {
    const Status built = job.init(trailing_first(job));
    if (built == Status::invalid_argument) return false;  // R8c: refused
    REQUIRE(built == Status::ok);
  } else {
    REQUIRE(job.init() == Status::ok);
  }
  REQUIRE(job.bind<Wait>(pool) == Status::ok);
  Twin twin(shape);
  std::mt19937_64 rng(run.seed);
  auto draw = [&rng](int n) { return 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(n)); };
  int k = 0;
  auto more = [&] { return k < run.jobs || (k < 20 * run.jobs && !covered(pool, job)); };
  for (std::uint64_t block = 0; more(); ++block) {
    REQUIRE(pool.begin_block(block, run.participants) == Status::ok);
    const int in_block = draw(4);
    for (int j = 0; j < in_block && more(); ++j, ++k) {
      const int n = draw(job.left_in_tick());
      const int cap = run.random_caps && rng() % 3 == 0 ? draw(run.participants) : run.participants;
      INFO("job " << k << ": " << n << " samples at a cap of " << cap);
      REQUIRE(job.run(n, cap) == Status::ok);
      twin.run(n);
      REQUIRE(leg_a(job, twin));
      after(pool, job);
      guard.tick();
    }
    pool.end_block();
  }
  pool.quiesce();
  CHECK(covered(pool, job));  // the check was not vacuous
  return true;
}

constexpr auto kNothing = [](const auto& /*pool*/, const SynthJob& /*job*/) {};

}  // namespace

TEST_CASE(
    "mutants M5, M7, M8, M9: SpinWait at P = 2 to min(4, the cores), workers driving clusters and running "
    "trailing units: every job its serial twin's bits, no race",
    "[mutants][identity][M5][M7][M8][M9][tsan]") {
  const int top = std::min(4, max_spin_p());
  if (top < 2) SKIP("one core: no worker can run beside the caller");
  for (int p = 2; p <= top; ++p) {
    Run run;
    run.participants = p;
    run.jobs = env_int("PM_P3_JOBS", kTsan ? 60 : 150);
    run.seed = 500U + static_cast<unsigned>(p);
    // Workers drove a claimed cluster beside participant 0's (two drivers' counts at once: M7) and ran
    // trailing or plain units (the sub-block path: M8, M9).
    auto covered = [](const auto& /*pool*/, SynthJob& job) {
      const std::int64_t drove = job.cluster(1).driven_by_workers() + job.cluster(2).driven_by_workers();
      const std::int64_t trailed = job.trailer(0).by_workers + job.trailer(1).by_workers +
                                   job.trailer(2).by_workers + job.voice().by_workers;
      return drove > 0 && trailed > 0;
    };
    run_pool<SpinWait>("SpinWait", run, Controls{}, covered, kNothing);
  }
}

TEST_CASE(
    "mutant M6: the straggler, held at every job and worker until the next job is published, claims "
    "nothing; every job its serial twin's bits",
    "[mutants][straggler][M6][tsan]") {
  const int top = std::min(4, max_spin_p());
  if (top < 2) SKIP("one core: no worker can run beside the caller");
  for (int p = 2; p <= top; ++p) {
    Controls c;
    c.seed = 600U + static_cast<unsigned>(p);
    c.straggle = 1.0;  // every worker at every job: participant 0 runs each job alone
    Run run;
    run.participants = p;
    run.jobs = env_int("PM_P3_JOBS", 100);
    run.seed = 610U + static_cast<unsigned>(p);
    run.random_caps = false;
    run_pool<HookedSpinWait>(
        "the straggler", run, c,
        [](const auto& pool, const SynthJob&) { return pool.workers_sum(&Counts::straggles) > 0; },
        [](const auto& pool, const SynthJob&) {
          // A unit started after the hold: a straggler claimed in a job it should find closed.
          REQUIRE(pool.workers_sum(&Counts::straggler_units) == 0);
        });
  }
}

TEST_CASE(
    "mutant M14: SpinWait with every worker dropped, then with the caller first: no deadlock, every job "
    "its serial twin's bits",
    "[mutants][elastic][M14][tsan]") {
  const int p = std::min(4, max_spin_p());
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  Run run;
  run.participants = p;
  run.jobs = env_int("PM_P3_JOBS", 100);
  run.seed = 1400;
  Controls dropped;
  dropped.skip_job = 1.0;
  run_pool<SpinWait>(
      "every worker dropped", run, dropped,
      [](const auto& pool, const SynthJob&) { return pool.workers_sum(&Counts::skips) > 0; }, kNothing);
  Controls first;
  first.serialize = Serialize::caller_first;
  run_pool<SpinWait>(
      "caller first", run, first,
      [](const auto& pool, const SynthJob&) { return pool.workers_sum(&Counts::jobs) > 0; }, kNothing);
}

TEST_CASE(
    "mutant M22a: a trailing unit before its driver is refused at init (R8c); a plan built with that "
    "order anyway gives its serial twin's bits under SerialSync at P = 1",
    "[mutants][order][M22a][serial][tsan]") {
  const Shape shape{3, true, true, 4};
  const int jobs = env_int("PM_P3_JOBS", 100);
  // The serial executor with SerialSync, `order` the plan's sub-block units, against the twin.
  auto serial = [&](bool swapped) {
    SerialExecutor ex;  // before the job: the plan quiesces it when it goes
    SynthJob job(shape);
    const Status built = swapped ? job.init(trailing_first(job)) : job.init();
    if (built == Status::invalid_argument && swapped) return true;  // R8c: refused
    REQUIRE(built == Status::ok);
    REQUIRE(job.bind<SerialSync>(ex) == Status::ok);
    Twin twin(shape);
    std::mt19937 rng(71);
    for (int k = 0; k < jobs; ++k) {
      const int n = 1 + static_cast<int>(rng() % static_cast<unsigned>(job.left_in_tick()));
      REQUIRE(ex.begin_block(1, 1) == Status::ok);
      REQUIRE(job.run(n, 1) == Status::ok);
      ex.end_block();
      twin.run(n);
      INFO((swapped ? "trailing unit first" : "the plan's order") << ", job " << k);
      REQUIRE(leg_a(job, twin));
    }
    return true;
  };
  CHECK(serial(false));  // the control: the plan's own order through the same path
  CHECK(serial(true));
}

TEST_CASE(
    "mutant M22a: a plan built with a trailing unit before its driver does not hang under SpinWait with "
    "every worker dropped",
    "[mutants][order][M22a][spin][tsan]") {
  const int p = std::min(4, max_spin_p());
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  Run run;
  run.participants = p;
  run.jobs = env_int("PM_P3_JOBS", 100);
  run.seed = 2200;
  Controls dropped;
  dropped.skip_job = 1.0;  // participant 0 alone takes every sub-block unit, in its claim order
  auto skipped = [](const auto& pool, const SynthJob&) { return pool.workers_sum(&Counts::skips) > 0; };
  CHECK(run_pool<SpinWait>("every worker dropped, the plan's order", run, dropped, skipped, kNothing));
  run.trailing_first = true;
  if (!run_pool<SpinWait>("every worker dropped, trailing unit first", run, dropped, skipped, kNothing)) {
    SUCCEED("the plan builder refused the order (R8c)");
  }
}

TEST_CASE(
    "mutant M22b: the drivers steered onto two workers (free workers pass over the trailing units): each "
    "waits on its own count, never on another cluster's trailing unit; no hang",
    "[mutants][order][M22b][tsan]") {
  if (max_spin_p() < 3) SKIP("fewer than 3 cores: two workers cannot spin beside the caller");
  Controls c;
  c.seed = 2300;
  {
    const SynthJob probe_job(Shape{3, true, true, 3});
    const auto& subblocks = probe_job.spec().subblocks;
    for (std::size_t j = 0; j < subblocks.size() && j < 64; ++j) {
      if (subblocks[j].kind == pm::rt::SubBlockKind::trailing) c.pass_over_subblocks |= std::uint64_t{1} << j;
    }
  }
  REQUIRE(c.pass_over_subblocks != 0);
  Run run;
  run.participants = 3;
  run.jobs = env_int("PM_P3_JOBS", 100);
  run.seed = 2310;
  run.random_caps = false;
  run_pool<HookedSpinWait>(
      "drivers on the workers", run, c,
      [](const auto&, SynthJob& job) {
        return job.cluster(1).driven_by_workers() > 0 && job.cluster(2).driven_by_workers() > 0;
      },
      kNothing);
}
