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
// Each configuration runs under TimedSpin too (pools/include/pm/pools/timed_spin.hpp, the real-time pool's
// policy; the P6 plan's P6.2), hooked where the mutant needs the hooks, under the mutant's tag with a "t"
// ([M5t], [M6t], [M7t], [M8t], [M9t], [M14t], [M22at], [M22bt]): every mutant caught under SpinWait must be
// caught there as well, so participant 0's timing (its counter reads and its records) orders nothing and
// hides nothing. The cases that rely on it at work, workers driving and trailing beside participant 0 (M5t,
// M7t, M8t, M9t at P >= 3), run until one of its waits was timed, or they fail: were every wait met within
// the lazy checks, they would run SpinWait's loop alone and show nothing. In the others it seldom waits past
// them (it runs every job alone, or finishes last) unless a mutant hangs it, in such a wait. M22a's serial
// half and M6b (JobSlots alone) run no such policy.
// PM_P3_JOBS sets the jobs per configuration, PM_P3_WATCHDOG_S the watchdog (the runner lowers it).
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <type_traits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "pm/config.hpp"
#include "pm/pools/park_wait.hpp"
#include "pm/pools/timed_spin.hpp"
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
using pmtest::pool::TestHooks;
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

/// How long run_pool goes on for its coverage before it gives up [s]. A time, and not the count of jobs
/// alone: 1,200 of these jobs last under half a second, in which a loaded machine may give a worker no core,
/// or participant 0 no wait worth timing (CI's tsan job, PR #33's first run: TimedSpin at P = 3, not covered
/// after 1,200 jobs). A pass never waits it out.
constexpr double kCoverageS = kTsan ? 10.0 : 2.0;

/// `run.jobs` jobs of the three-cluster job on a TestPool<Wait> of `run.participants` with `controls`, in
/// blocks of one to four jobs, each checked against the serial twin as run() returns (Leg A), then
/// `after(pool, job)`; then more, checked alike, until `covered(pool, job)` holds, or 20 times as many have
/// run and kCoverageS has passed (a loaded machine gives the workers little time). A guard spans the run and
/// the teardown. False, with nothing run, if the plan builder refused the order (run.trailing_first).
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
  const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(kCoverageS);
  auto more = [&] {
    return k < run.jobs ||
           ((k < 20 * run.jobs || std::chrono::steady_clock::now() < until) && !covered(pool, job));
  };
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

/// The waits TimedWith's records have timed in this process, of every participant 0 and job so far. Relaxed:
/// a count, added to as each job's policy ends, which orders nothing.
std::atomic<std::uint64_t> g_timed_waits{0};

/// TimedSpin as the real-time pool's jobs run it, for TestPool, whose wait_ctx points at its own
/// per-participant state and not at a WaitClock: the record is a member, one per participant and job,
/// timed as the real-time pool times participant 0's (TimedSpin itself times that participant alone), with
/// Hooks at the switch points as HookedSpin has them (NoWaitHooks: none). Its waits, counter reads and
/// records are TimedSpin's own. Never copied: the timed spin points into it.
template <pm::pools::WaitHooks Hooks>
class TimedWith {
 public:
  static constexpr bool kSerial = false;   ///< any number of participants
  static constexpr bool kRealtime = true;  ///< TimedSpin's: it never blocks
  /// The hooks from wait_ctx, the timed spin on the member record.
  explicit TimedWith(void* wait_ctx) noexcept : hooks_(wait_ctx), spin_(armed(clock_)) {}
  /// The job's timed waits, added to the process's count.
  ~TimedWith() {
    g_timed_waits.fetch_add(clock_.waits.load(std::memory_order_relaxed), std::memory_order_relaxed);
  }
  TimedWith(const TimedWith&) = delete;
  TimedWith& operator=(const TimedWith&) = delete;
  /// The hooks' advice.
  [[nodiscard]] pm::rt::ClaimAdvice before_claim(const pm::rt::SwitchPoint& at) noexcept {
    return hooks_.before_claim(at);
  }
  /// The hooks, then the timed spin's unit count.
  void unit_boundary(const pm::rt::SwitchPoint& at) noexcept {
    hooks_.unit_boundary(at);
    spin_.unit_boundary(at);
  }
  /// The timed spin's wait, between the hooks' marks.
  template <class Done>
  void wait_for(const pm::rt::SwitchPoint& at, Done&& done, pm::rt::Progress& progress) noexcept {
    hooks_.wait_begin(at);
    spin_.wait_for(at, done, progress);
    hooks_.wait_end(at);
  }
  /// The timed spin's (nothing).
  void signal(pm::rt::Progress& progress) noexcept { spin_.signal(progress); }
  /// The timed spin's (a cpu_relax).
  void relax() noexcept { spin_.relax(); }

 private:
  /// `clock` with participant 0's waits timed, for TimedSpin's constructor.
  static void* armed(pm::pools::WaitClock& clock) noexcept {
    clock.timed = true;
    return &clock;
  }
  Hooks hooks_;                 ///< the switch points' hooks (NoWaitHooks, or the test pool's)
  pm::pools::WaitClock clock_;  ///< this participant's record in this job
  pm::pools::TimedSpin spin_;   ///< the real-time pool's policy, on clock_
};
/// TimedSpin alone, the counterpart of SpinWait here; and with the test pool's hooks, HookedSpinWait's.
using PoolTimedSpin = TimedWith<pm::pools::NoWaitHooks>;
using HookedTimedSpin = TimedWith<TestHooks>;
static_assert(pm::rt::WaitPolicy<PoolTimedSpin> && pm::rt::WaitPolicy<HookedTimedSpin>);

/// Wait times participant 0's waits (TimedSpin's counterpart).
template <class Wait>
inline constexpr bool kTimesWaits = std::is_same_v<Wait, PoolTimedSpin>;

// The configurations, each under a spin policy: SpinWait (or HookedSpinWait) and TimedSpin's counterpart.

/// M5, M7, M8 and M9's: P = 2 to min(4, the cores), workers driving clusters and running trailing units.
template <class Wait>
void workers_drive_and_trail(const char* what) {
  const int top = std::min(4, max_spin_p());
  if (top < 2) SKIP("one core: no worker can run beside the caller");
  for (int p = 2; p <= top; ++p) {
    Run run;
    run.participants = p;
    run.jobs = env_int("PM_P3_JOBS", kTsan ? 60 : 150);
    run.seed = 500U + static_cast<unsigned>(p);
    // Workers drove a claimed cluster beside participant 0's (two drivers' counts at once: M7) and ran
    // trailing or plain units (the sub-block path: M8, M9); under TimedSpin a wait was timed too, but at P =
    // 2, where participant 0 seldom waits past the lazy checks (once in 150 jobs here).
    const std::uint64_t timed_before = g_timed_waits.load(std::memory_order_relaxed);
    auto covered = [p, timed_before](const auto& /*pool*/, SynthJob& job) {
      const std::int64_t drove = job.cluster(1).driven_by_workers() + job.cluster(2).driven_by_workers();
      const std::int64_t trailed = job.trailer(0).by_workers + job.trailer(1).by_workers +
                                   job.trailer(2).by_workers + job.voice().by_workers;
      const bool timed =
          !kTimesWaits<Wait> || p == 2 || g_timed_waits.load(std::memory_order_relaxed) > timed_before;
      return drove > 0 && trailed > 0 && timed;
    };
    run_pool<Wait>(what, run, Controls{}, covered, kNothing);
  }
}

/// M6's: the straggler, held at every job and worker until the next job is published.
template <class Wait>
void straggle_everywhere(const char* what) {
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
    run_pool<Wait>(
        what, run, c,
        [](const auto& pool, const SynthJob&) { return pool.workers_sum(&Counts::straggles) > 0; },
        [](const auto& pool, const SynthJob&) {
          // A unit started after the hold: a straggler claimed in a job it should find closed.
          REQUIRE(pool.workers_sum(&Counts::straggler_units) == 0);
        });
  }
}

/// M14's: every worker dropped, then the caller first.
template <class Wait>
void dropped_then_caller_first(const char* what_dropped, const char* what_first) {
  const int p = std::min(4, max_spin_p());
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  Run run;
  run.participants = p;
  run.jobs = env_int("PM_P3_JOBS", 100);
  run.seed = 1400;
  Controls dropped;
  dropped.skip_job = 1.0;
  run_pool<Wait>(
      what_dropped, run, dropped,
      [](const auto& pool, const SynthJob&) { return pool.workers_sum(&Counts::skips) > 0; }, kNothing);
  Controls first;
  first.serialize = Serialize::caller_first;
  run_pool<Wait>(
      what_first, run, first,
      [](const auto& pool, const SynthJob&) { return pool.workers_sum(&Counts::jobs) > 0; }, kNothing);
}

/// M22a's parallel half: every worker dropped, the plan's order, then a trailing unit before its driver.
template <class Wait>
void trailing_first_dropped(const char* what_order, const char* what_trailing) {
  const int p = std::min(4, max_spin_p());
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  Run run;
  run.participants = p;
  run.jobs = env_int("PM_P3_JOBS", 100);
  run.seed = 2200;
  Controls dropped;
  dropped.skip_job = 1.0;  // participant 0 alone takes every sub-block unit, in its claim order
  auto skipped = [](const auto& pool, const SynthJob&) { return pool.workers_sum(&Counts::skips) > 0; };
  CHECK(run_pool<Wait>(what_order, run, dropped, skipped, kNothing));
  run.trailing_first = true;
  if (!run_pool<Wait>(what_trailing, run, dropped, skipped, kNothing)) {
    SUCCEED("the plan builder refused the order (R8c)");
  }
}

/// M22b's: the drivers steered onto two workers, free workers passing over the trailing units.
template <class Wait>
void drivers_on_workers(const char* what) {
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
  run_pool<Wait>(
      what, run, c,
      [](const auto&, SynthJob& job) {
        return job.cluster(1).driven_by_workers() > 0 && job.cluster(2).driven_by_workers() > 0;
      },
      kNothing);
}

}  // namespace

TEST_CASE(
    "mutants M5, M7, M8, M9: SpinWait at P = 2 to min(4, the cores), workers driving clusters and running "
    "trailing units: every job its serial twin's bits, no race",
    "[mutants][identity][M5][M7][M8][M9][tsan]") {
  workers_drive_and_trail<SpinWait>("SpinWait");
}

TEST_CASE(
    "mutants M5, M7, M8, M9 under TimedSpin: P = 2 to min(4, the cores), workers driving clusters and "
    "running trailing units: every job its serial twin's bits, no race",
    "[mutants][identity][timed_spin][M5t][M7t][M8t][M9t][tsan]") {
  workers_drive_and_trail<PoolTimedSpin>("TimedSpin");
}

TEST_CASE(
    "mutant M6: the straggler, held at every job and worker until the next job is published, claims "
    "nothing; every job its serial twin's bits",
    "[mutants][straggler][M6][tsan]") {
  straggle_everywhere<HookedSpinWait>("the straggler");
}

TEST_CASE(
    "mutant M6 under TimedSpin (hooked): the straggler, held at every job and worker until the next job is "
    "published, claims nothing; every job its serial twin's bits",
    "[mutants][straggler][timed_spin][M6t][tsan]") {
  straggle_everywhere<HookedTimedSpin>("the straggler, TimedSpin");
}

TEST_CASE(
    "mutant M14: SpinWait with every worker dropped, then with the caller first: no deadlock, every job "
    "its serial twin's bits",
    "[mutants][elastic][M14][tsan]") {
  dropped_then_caller_first<SpinWait>("every worker dropped", "caller first");
}

TEST_CASE(
    "mutant M14 under TimedSpin: every worker dropped, then the caller first: no deadlock, every job its "
    "serial twin's bits",
    "[mutants][elastic][timed_spin][M14t][tsan]") {
  dropped_then_caller_first<PoolTimedSpin>("every worker dropped, TimedSpin", "caller first, TimedSpin");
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
  trailing_first_dropped<SpinWait>("every worker dropped, the plan's order",
                                   "every worker dropped, trailing unit first");
}

TEST_CASE(
    "mutant M22a under TimedSpin: a plan built with a trailing unit before its driver does not hang with "
    "every worker dropped",
    "[mutants][order][timed_spin][M22at][tsan]") {
  trailing_first_dropped<PoolTimedSpin>("every worker dropped, the plan's order, TimedSpin",
                                        "every worker dropped, trailing unit first, TimedSpin");
}

TEST_CASE(
    "mutant M22b: the drivers steered onto two workers (free workers pass over the trailing units): each "
    "waits on its own count, never on another cluster's trailing unit; no hang",
    "[mutants][order][M22b][tsan]") {
  drivers_on_workers<HookedSpinWait>("drivers on the workers");
}

TEST_CASE(
    "mutant M22b under TimedSpin (hooked): the drivers steered onto two workers: each waits on its own "
    "count, never on another cluster's trailing unit; no hang",
    "[mutants][order][timed_spin][M22bt][tsan]") {
  drivers_on_workers<HookedTimedSpin>("drivers on the workers, TimedSpin");
}
