#pragma once
// -- Tests / Job checks: the serial twin, the misuse fuzz, run() from inside a job, the counts' wrap --------
// OBJECT:    checks of the job protocol that several test files run, each on the executor and with the wait
//            policy it is given: misuse_fuzz (calls in random order, valid and not), nested_run_check (run()
//            called from inside a job) and wrap_check (completion counts that pass 2^32). All three use
//            job_fixture.hpp's synthetic job and compare it with Twin, its serial copy.
// INVARIANT: after every job that runs, the job has its twin's bits; every refused call returns the Status
//            its documentation names and leaves the job as it was. No check can pass because nothing
//            happened: each also checks that what it is for has happened (refusals and nested calls; a
//            worker's count; every participant's wrap).
// ENFORCED:  test: the checks are Catch2 assertions, run by test_protocol.cpp (the serial executor and
//            SpinHarness), test_pool.cpp (the test pool) and test_block_pool.cpp (the engine's own pools);
//            nested_run_check and wrap_check each catch the defect they were written for (their comments).
// SEE:       job_fixture.hpp (the synthetic job and the terms); job.hpp (the protocol and its rules, R10 and
//            R12 above all); executor.hpp (Executor: what each call refuses, in which order); watchdog.hpp
//            (what a tick is for); ADR-0003 2.1 (bit for bit) and 5.2 (the protocol).
//
// The twin. A job shared by several threads must compute what one thread computes in order. So a check runs
// the synthetic job twice, side by side: once on the executor and policy under test, and once as a twin, on
// SerialExecutor with SerialSync, the policy under which the job code touches none of the protocol's words
// and never waits. After every job the two states are compared as bits (SynthJob::digest()). They are
// compared as soon as run() returns, with no quiesce() first: run() promises that every unit of the job is
// complete by then.
//
// What each check is for:
//   misuse_fuzz        The calls of an executor and of a plan have documented refusals. In a random mix of
//                      good and bad calls, each must be refused exactly when its documentation says so, and
//                      a refusal must change nothing.
//   nested_run_check   A job's function must not call run() (rule R12), and a plan refuses such a call. The
//                      refusal has to come before run() writes anything, because the job that is running
//                      reads what run() writes. It once came after.
//   wrap_check         A participant's completion count is 32 bits wide and never reset, so in use it passes
//                      2^32. The waits compare counts modulo 2^32. One that did not would work until the
//                      wrap, and then hang.
//
// `tick`, the last argument of each, is called at every step: as the step starts in misuse_fuzz, after each
// job in the other two. The tests pass a watchdog's tick: many defects of the protocol change no bit but
// leave a thread waiting for ever, and then the watchdog ends the test, with a report.
//
// Test files that need only the twin include this header for Twin (test_mutants.cpp, block_pool_fixture.hpp).
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <random>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "job_fixture.hpp"

namespace bdsmtest::job {

// ===========================================================================================================
// The serial twin
// ===========================================================================================================

/// The synthetic job's serial twin: the same shape's jobs on a SerialExecutor with SerialSync, at
/// P = 1, one block per job. A test gives it every job's length and every strike that the job under test
/// gets.
struct Twin {
  bdsm::rt::SerialExecutor ex;  ///< before the job, whose plan quiesces it as it goes
  SynthJob job;                 ///< the serial copy
  /// A twin for jobs of `shape`, built and bound.
  explicit Twin(const Shape& shape) : job(shape) {
    REQUIRE(job.init() == bdsm::Status::ok);
    REQUIRE(job.bind<bdsm::rt::SerialSync>(ex) == bdsm::Status::ok);
  }
  /// One job of n samples, in a block of its own.
  void run(int n) {
    REQUIRE(ex.begin_block(1, 1) == bdsm::Status::ok);
    REQUIRE(job.run(n, 1) == bdsm::Status::ok);
    ex.end_block();
  }
};

// ===========================================================================================================
// The misuse fuzz
// ===========================================================================================================

/// The misuse fuzz: random begin_block, end_block and run with caps and lengths in and
/// out of range, every second job that runs calling run() from inside (R12, NestedRun: at a random
/// sample, random arguments, refused as documented), preference maps valid and broken, strikes between jobs,
/// rebinding (quiesce, words zeroed) and a re-init with a null hook, on executor `ex` with policy
/// Wait. Each step's expected status follows the documented rules; a refusal leaves the state as it
/// was, and every job that runs gives its serial twin's bits. `tick` (optional) is called as each step
/// starts: a watchdog's progress.
///
/// `steps` calls, drawn from `seed`. In a hundred: 12 begin_block, 10 end_block, 48 run, 12 preference maps,
/// 10 strikes, 4 rebindings and 4 re-inits. `ex` may have more or fewer participants than the job's 4.
template <class Wait>
void misuse_fuzz(bdsm::rt::Executor& ex, unsigned seed, int steps, const std::function<void()>& tick = {}) {
  using bdsm::Status;
  using bdsm::rt::ClusterSpec;
  using bdsm::rt::JobSpec;
  const Shape shape{3, true, true, 4};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<Wait>(ex) == Status::ok);
  Twin twin(shape);
  NestedRun nest;
  nest.attach(job);
  std::mt19937 rng(seed);
  const int max = ex.max_participants();
  int nested = 0;         // calls to run() made from inside a job
  bool in_block = false;  // a block is open: what the expected statuses follow
  int jobs = 0;           // jobs that ran
  int refusals = 0;       // calls that were refused, as they had to be
  // A broken spec for the re-init: the main cluster's step a null hook.
  REQUIRE(job.spec().clusters.size() == 3);
  std::array<ClusterSpec, 3> broken{};
  std::copy(job.spec().clusters.begin(), job.spec().clusters.end(), broken.begin());
  broken[0].step = nullptr;
  const JobSpec broken_spec{job.spec().max_participants, broken, job.spec().subblocks};
  // Caps around the job's bound of 4 and the executors' maxima, with some out of range on both sides.
  auto pick_cap = [&] {
    static constexpr int kCaps[] = {-3, -1, 0, 1, 1, 2, 2, 3, 4, 5, 9};
    return kCaps[rng() % std::size(kCaps)];
  };
  for (int i = 0; i < steps; ++i) {
    INFO("seed " << seed << ", step " << i);
    if (tick) tick();
    const auto before = job.digest();  // what a refused call must leave as it is
    const unsigned op = rng() % 100;
    if (op < 12) {
      // Opening a block. A cap out of range is refused first, then a block already open.
      const int p = pick_cap();
      const Status want = p < 1 || p > max ? Status::invalid_argument
                          : in_block       ? Status::not_ready
                                           : Status::ok;
      REQUIRE(ex.begin_block(static_cast<std::uint64_t>(i), p) == want);
      if (want == Status::ok) in_block = true;
      if (want != Status::ok) ++refusals;
    } else if (op < 22) {
      // Closing it, or, outside a block, nothing.
      ex.end_block();
      in_block = false;
    } else if (op < 70) {
      // A job: a third of the lengths around the control tick, which a job may reach but not cross (left - 1
      // to left + 1), the others -2 to 33. The plan checks the length first, then the cap, and the executor
      // the block, so with several things wrong the first of them decides the status.
      const int left = job.left_in_tick();
      const int n = static_cast<int>(rng() % 3) == 0 ? left + static_cast<int>(rng() % 3) - 1
                                                     : static_cast<int>(rng() % 36) - 2;
      const int p = pick_cap();
      Status want = Status::ok;
      if (n < 1 || n > left) {
        want = Status::invalid_argument;  // R10
      } else if (p < 1 || p > shape.max_participants || p > max) {
        want = Status::invalid_argument;
      } else if (!in_block) {
        want = Status::not_ready;
      }
      // Every second job that runs calls run() from inside, at a random sample, with arguments in and
      // out of range: refused, the arguments first (R10 at the job's time, the cap), else R12.
      Status want_nested = Status::not_ready;
      const bool nest_now = want == Status::ok && jobs % 2 == 1;
      if (nest_now) {
        nest.at_sample = static_cast<int>(rng() % static_cast<unsigned>(n));
        nest.samples = static_cast<int>(rng() % 3) == 0 ? left + 1 : static_cast<int>(rng() % 4);
        nest.participants = pick_cap();
        if (nest.samples < 1 || nest.samples > left || nest.participants < 1 ||
            nest.participants > shape.max_participants || nest.participants > max) {
          want_nested = Status::invalid_argument;
        }
        nest.armed = true;
      }
      const int calls = nest.calls;
      REQUIRE(job.run(n, p) == want);
      nest.armed = false;
      if (nest_now) {
        ++nested;
        REQUIRE(nest.calls == calls + 1);
        REQUIRE(nest.status == want_nested);
      } else {
        REQUIRE(nest.calls == calls);  // armed only for a job that runs
      }
      // The job ran: the twin's bits. It was refused: not a bit changed.
      if (want == Status::ok) {
        ++jobs;
        twin.run(n);
        REQUIRE(job.digest() == twin.job.digest());
      } else {
        ++refusals;
        REQUIRE(job.digest() == before);
      }
    } else if (op < 82) {
      // A preference map, valid or broken (a unit missing or repeated, out of range, bad shares).
      // A valid one changes only the order in which participants try the units, so no bit of the later jobs.
      // The job has three clusters of three tables: cluster 3 and table 3 do not exist.
      const auto cluster = static_cast<std::uint32_t>(rng() % 4);
      const auto table = static_cast<std::uint32_t>(rng() % 4);
      const int cap = pick_cap();
      const std::uint32_t units =
          cluster < 3 && table < 3
              ? static_cast<std::uint32_t>(job.spec().clusters[cluster].tables[table].units.size())
              : 3;
      std::vector<std::uint32_t> order(units);
      for (std::uint32_t u = 0; u < units; ++u) order[u] = u;
      std::shuffle(order.begin(), order.end(), rng);
      std::vector<std::uint32_t> starts;
      const int shares = cap >= 1 && cap <= 8 ? cap : 1;
      for (int p = 0; p <= shares; ++p) starts.push_back(static_cast<std::uint32_t>(units * p / shares));
      const unsigned breakage = rng() % 4;
      if (breakage == 1 && units > 1) order[0] = order[1];   // repeated, so one missing
      if (breakage == 2 && units > 0) order.back() = units;  // out of range
      if (breakage == 3 && starts.size() > 2) std::swap(starts[1], starts[2]);
      const bool broken_map = (breakage == 1 && units > 1) || (breakage == 2 && units > 0) ||
                              (breakage == 3 && starts.size() > 2 && starts[1] > starts[2]);
      const bool valid = cluster < 3 && table < 3 && cap >= 1 && cap <= shape.max_participants && !broken_map;
      REQUIRE(job.plan().set_preference(cluster, table, cap, order, starts) ==
              (valid ? Status::ok : Status::invalid_argument));
      if (!valid) ++refusals;
      REQUIRE(job.digest() == before);
    } else if (op < 92) {
      // A strike between jobs, on both copies: a change of state that is the test's own.
      const int c = static_cast<int>(rng() % 3);
      const double amount = 0.125 * static_cast<double>(static_cast<int>(rng() % 9) - 4);
      job.cluster(c).strike(amount);
      twin.job.cluster(c).strike(amount);
    } else if (op < 96) {
      REQUIRE(job.bind<Wait>(ex) == Status::ok);  // a rebinding: quiesce, words zeroed
      REQUIRE(job.digest() == before);
    } else {
      // A re-init with the broken spec: refused before anything is carved, so the plan stays ready. The arena
      // is this call's own.
      REQUIRE(job.plan().init(*std::make_unique<bdsm::HeapArena>(1 << 16), broken_spec) ==
              Status::invalid_argument);
      ++refusals;
      REQUIRE(job.plan().ready());
      REQUIRE(job.digest() == before);
    }
  }
  if (in_block) ex.end_block();
  // Not vacuous: jobs ran, calls were refused, and every second job made its nested call.
  CHECK(jobs > 0);
  CHECK(refusals > 0);
  CHECK(nested == jobs / 2);
  CHECK(job.scope_violations() == 0);
}

// ===========================================================================================================
// run() called from inside a job
// ===========================================================================================================

/// R12 through the plan. (An independent check of the protocol found this: Executor::run refused a nested
/// call, but the plan had already rewritten the running job's length, its faults and, threaded, its sub-block
/// baseline.)
/// Jobs at cap `participants` on `ex` (one block each, policy Wait) until, at a cap above 1, a worker
/// has completed a sub-block unit, so its sub-block count is not zero (at most 20,000 jobs); then
/// `nested` jobs, each calling run() from inside at a random sample after its first: refused
/// (not_ready), and nothing changed: the twin's bits, the same last_fault() as the twin's, and every
/// other job a fault recorded before the call that must be reported after it. `tick` per job.
///
/// Why a worker's count comes first. The nested call asks for a cap of 1. A plan that took a new baseline for
/// it would sum the sub-block counts over participant 0 alone, leaving the worker's out. While that count is
/// zero, the sum is the same and nothing shows. Once it is not, participant 0's last wait in the running job
/// waits for a sum that has, as a rule, already gone by: the hang this check found at P = 2.
template <class Wait>
void nested_run_check(bdsm::rt::Executor& ex, int participants, unsigned seed, int nested,
                      const std::function<void()>& tick = {}) {
  using bdsm::Status;
  const Shape shape{3, true, true, 4};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<Wait>(ex) == Status::ok);
  Twin twin(shape);
  NestedRun nest;
  nest.attach(job);
  NestedRun twin_nest;  // the twin's: its overrun ends at the same sample; no call
  twin_nest.call = false;
  twin_nest.attach(twin.job);
  std::mt19937 rng(seed);
  std::uint64_t block = 0;
  // One job of n samples in a block of its own, and the twin's.
  auto one = [&](int n) {
    REQUIRE(ex.begin_block(block++, participants) == Status::ok);
    REQUIRE(job.run(n, participants) == Status::ok);
    ex.end_block();
    if (tick) tick();
    twin.run(n);
  };
  // The twin's bits, and the twin's report of what its drivers did wrong.
  auto same = [&] {
    REQUIRE(job.plan().last_fault() == twin.job.plan().last_fault());
    REQUIRE(job.digest() == twin.job.digest());
  };
  // 1. With workers: jobs until one of them has completed a sub-block unit.
  if (participants > 1) {
    for (int k = 0; k < 20000 && job.subblock_work_on_workers() == 0; ++k) {
      one(1 + static_cast<int>(rng() % static_cast<unsigned>(job.left_in_tick())));
      same();
    }
    REQUIRE(job.subblock_work_on_workers() > 0);
  }
  // 2. The jobs with a call from inside.
  for (int k = 0; k < nested; ++k) {
    INFO("seed " << seed << ", P = " << participants << ", nested job " << k);
    if (job.left_in_tick() < 2) {  // to the tick: the next job has room for a call after sample 0
      one(job.left_in_tick());
      same();
    }
    const int left = job.left_in_tick();
    const int n = 2 + static_cast<int>(rng() % static_cast<unsigned>(left - 1));  // 2 .. left
    // In every other job cluster 0 asks for too many passes (a fault) from sample 0 on, until the call ends
    // that. So the fault is recorded before the call, and nothing records it again after.
    const bool fault = k % 2 == 0;
    const int at = 1 + static_cast<int>(rng() % static_cast<unsigned>(n - 1));  // 1 .. n - 1
    for (NestedRun* s : {&nest, &twin_nest}) {
      s->at_sample = at;
      s->samples = 1;
      s->participants = 1;
      s->clear_overrun = fault;
      s->armed = true;
    }
    job.cluster(0).set_overrun(fault);
    twin.job.cluster(0).set_overrun(fault);
    const int calls = nest.calls;
    one(n);
    CHECK(nest.calls == calls + 1);
    CHECK(nest.status == Status::not_ready);  // R12, before anything was written
    if (fault) CHECK(job.plan().last_fault() == Status::invalid_argument);  // sample 0's fault, kept
    same();
  }
  CHECK(job.scope_violations() == 0);
}

// ===========================================================================================================
// The counts' wrap at 2^32
// ===========================================================================================================

/// Where wrap_check seeds the counts: 16 and 8 below 2^32, so that a participant's completion count
/// wraps within its 16th unit of a cluster and its sub-block count within its 8th sub-block unit.
inline constexpr std::uint32_t kWrapCounts = 0xFFFF'FFF0U;
inline constexpr std::uint32_t kWrapSubblock = 0xFFFF'FFF8U;  ///< the seed of the sub-block counts

/// How many times its planned jobs wrap_check may run, at most, until every participant's count has
/// wrapped. A worker wraps only after it has completed 16 units of one cluster (or 8 sub-block
/// units), and a spinning worker on a machine with no core to spare can be descheduled for the whole
/// planned run: on macos-arm64 CI (3 vCPUs, P = 3) participant 1 had not wrapped after 20 times the 60
/// planned jobs, about 0.2 s (2026-12-19). 1,000 times is at most 60,000 jobs, about ten seconds here, and
/// runs only while some participant has not wrapped; the identity check runs on every one of them.
inline constexpr int kWrapMoreJobs = 1000;

/// The counts across their 2^32 wrap. (Found by the same check: a driver's wait without the modulo,
/// sum(c) == base + expected in 64 bits, passed every other test.) The plan bound to `ex` with
/// policy Wait, its counts seeded near 2^32 (kWrapCounts, kWrapSubblock), then `jobs` jobs, a third of them
/// at a cap drawn from 1 .. `participants` and the others at `participants`, one block each, each against the
/// twin; then more, checked alike, until every participant 0 .. participants - 1 has taken one of its counts
/// across the wrap, at most kWrapMoreJobs times as many (a loaded machine: see there). The drivers' waits
/// (sum(c) - base == expected) and participant 0's (the sub-block counts' sum == base + count) are
/// compared modulo 2^32, so the job stays the twin's. `tick` per job.
///
/// (sum(c) is the sum of cluster c's counts over the job's participants, base the same sum before the
/// cluster's first phase in the job, and expected the units its driver has opened since. The counts are never
/// reset, so only differences mean anything.)
template <class Wait>
void wrap_check(bdsm::rt::Executor& ex, int participants, unsigned seed, int jobs,
                const std::function<void()>& tick = {}) {
  using bdsm::Status;
  const Shape shape{3, true, true, std::max(participants, 2)};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<Wait>(ex) == Status::ok);
  job.seed_counts(kWrapCounts, kWrapSubblock);
  Twin twin(shape);
  std::mt19937 rng(seed);
  // Every participant has one count past 2^32: the loop's coverage.
  auto all_wrapped = [&] {
    for (int p = 0; p < participants; ++p) {
      if (!job.wrapped(p, kWrapCounts, kWrapSubblock)) return false;
    }
    return true;
  };
  int k = 0;
  for (; k < jobs || (k < kWrapMoreJobs * jobs && !all_wrapped()); ++k) {
    INFO("seed " << seed << ", P = " << participants << ", job " << k);
    const int n = 1 + static_cast<int>(rng() % static_cast<unsigned>(job.left_in_tick()));
    const int cap = participants > 1 && rng() % 3 == 0
                        ? 1 + static_cast<int>(rng() % static_cast<unsigned>(participants))
                        : participants;
    REQUIRE(ex.begin_block(static_cast<std::uint64_t>(k), participants) == Status::ok);
    REQUIRE(job.run(n, cap) == Status::ok);
    ex.end_block();
    if (tick) tick();
    twin.run(n);
    REQUIRE(job.digest() == twin.job.digest());
    if (k % 11 == 5) {
      job.cluster(k % 3).strike(0.25);
      twin.job.cluster(k % 3).strike(0.25);
    }
  }
  for (int p = 0; p < participants; ++p) {
    INFO("participant " << p << " of P = " << participants << ", after " << k << " jobs");
    CHECK(job.wrapped(p, kWrapCounts, kWrapSubblock));  // not vacuous: every participant's count wrapped
  }
  WARN("the counts' wrap at P = " << participants << ": " << k
                                  << " jobs, every participant's count across 2^32");
  CHECK(job.scope_violations() == 0);
}

}  // namespace bdsmtest::job
