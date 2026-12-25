#pragma once
// Catch2 checks the job protocol's tests share (test_protocol.cpp, test_pool.cpp): the serial twin, the
// misuse fuzz, R12's check through the plan and the counts' wrap, on job_fixture.hpp's synthetic job.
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

/// The synthetic job's serial twin: the same shape's jobs on a SerialExecutor with SerialSync, at
/// P = 1, one block per job.
struct Twin {
  bdsm::rt::SerialExecutor ex;
  SynthJob job;
  explicit Twin(const Shape& shape) : job(shape) {
    REQUIRE(job.init() == bdsm::Status::ok);
    REQUIRE(job.bind<bdsm::rt::SerialSync>(ex) == bdsm::Status::ok);
  }
  void run(int n) {
    REQUIRE(ex.begin_block(1, 1) == bdsm::Status::ok);
    REQUIRE(job.run(n, 1) == bdsm::Status::ok);
    ex.end_block();
  }
};

/// The misuse fuzz (the API tier): random begin_block, end_block and run with caps and lengths in and
/// out of range, every second job that runs calling run() from inside (R12, NestedRun: at a random
/// sample, random arguments, refused as documented), preference maps valid and broken, strikes between jobs,
/// rebinding (quiesce, words zeroed) and a re-init with a null hook, on executor `ex` with policy
/// Wait. Each step's expected status follows the documented rules; a refusal leaves the state as it
/// was, and every job that runs gives its serial twin's bits. `tick` (optional) is called after each
/// step: a watchdog's progress.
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
  int nested = 0;
  bool in_block = false;
  int jobs = 0;
  int refusals = 0;
  // A broken spec for the re-init: the main cluster's step a null hook.
  REQUIRE(job.spec().clusters.size() == 3);
  std::array<ClusterSpec, 3> broken{};
  std::copy(job.spec().clusters.begin(), job.spec().clusters.end(), broken.begin());
  broken[0].step = nullptr;
  const JobSpec broken_spec{job.spec().max_participants, broken, job.spec().subblocks};
  auto pick_cap = [&] {
    static constexpr int kCaps[] = {-3, -1, 0, 1, 1, 2, 2, 3, 4, 5, 9};
    return kCaps[rng() % std::size(kCaps)];
  };
  for (int i = 0; i < steps; ++i) {
    INFO("seed " << seed << ", step " << i);
    if (tick) tick();
    const auto before = job.digest();
    const unsigned op = rng() % 100;
    if (op < 12) {
      const int p = pick_cap();
      const Status want = p < 1 || p > max ? Status::invalid_argument
                          : in_block       ? Status::not_ready
                                           : Status::ok;
      REQUIRE(ex.begin_block(static_cast<std::uint64_t>(i), p) == want);
      if (want == Status::ok) in_block = true;
      if (want != Status::ok) ++refusals;
    } else if (op < 22) {
      ex.end_block();
      in_block = false;
    } else if (op < 70) {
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
      const int c = static_cast<int>(rng() % 3);
      const double amount = 0.125 * static_cast<double>(static_cast<int>(rng() % 9) - 4);
      job.cluster(c).strike(amount);
      twin.job.cluster(c).strike(amount);
    } else if (op < 96) {
      REQUIRE(job.bind<Wait>(ex) == Status::ok);  // a rebinding: quiesce, words zeroed
      REQUIRE(job.digest() == before);
    } else {
      REQUIRE(job.plan().init(*std::make_unique<bdsm::HeapArena>(1 << 16), broken_spec) ==
              Status::invalid_argument);
      ++refusals;
      REQUIRE(job.plan().ready());
      REQUIRE(job.digest() == before);
    }
  }
  if (in_block) ex.end_block();
  CHECK(jobs > 0);
  CHECK(refusals > 0);
  CHECK(nested == jobs / 2);
  CHECK(job.scope_violations() == 0);
}

/// R12 through the plan (the check's finding: Executor::run refused a nested call, but the plan had
/// already rewritten the running job's length, its faults and, threaded, its sub-block baseline).
/// Jobs at cap `participants` on `ex` (one block each, policy Wait) until, at a cap above 1, a worker
/// has completed a sub-block unit, so its sub-block count is not zero (at most 20,000 jobs); then
/// `nested` jobs, each calling run() from inside at a random sample after its first: refused
/// (not_ready), and nothing changed: the twin's bits, the same last_fault() as the twin's, and every
/// other job a fault recorded before the call that must be reported after it. `tick` per job.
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
  auto one = [&](int n) {
    REQUIRE(ex.begin_block(block++, participants) == Status::ok);
    REQUIRE(job.run(n, participants) == Status::ok);
    ex.end_block();
    if (tick) tick();
    twin.run(n);
  };
  auto same = [&] {
    REQUIRE(job.plan().last_fault() == twin.job.plan().last_fault());
    REQUIRE(job.digest() == twin.job.digest());
  };
  if (participants > 1) {
    for (int k = 0; k < 20000 && job.subblock_work_on_workers() == 0; ++k) {
      one(1 + static_cast<int>(rng() % static_cast<unsigned>(job.left_in_tick())));
      same();
    }
    REQUIRE(job.subblock_work_on_workers() > 0);
  }
  for (int k = 0; k < nested; ++k) {
    INFO("seed " << seed << ", P = " << participants << ", nested job " << k);
    if (job.left_in_tick() < 2) {  // to the tick: the next job has room for a call after sample 0
      one(job.left_in_tick());
      same();
    }
    const int left = job.left_in_tick();
    const int n = 2 + static_cast<int>(rng() % static_cast<unsigned>(left - 1));  // 2 .. left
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

/// Where wrap_check seeds the counts: 16 and 8 below 2^32, so that a participant's completion count
/// wraps within its 16th unit of a cluster and its sub-block count within its 8th sub-block unit.
inline constexpr std::uint32_t kWrapCounts = 0xFFFF'FFF0U;
inline constexpr std::uint32_t kWrapSubblock = 0xFFFF'FFF8U;

/// How many times its planned jobs wrap_check may run, at most, until every participant's count has
/// wrapped. A worker wraps only after it has completed 16 units of one cluster (or 8 sub-block
/// units), and a spinning worker on a machine with no core to spare can be descheduled for the whole
/// planned run: on macos-arm64 CI (3 vCPUs, P = 3, ctest running other tests beside it) participant 1
/// had not wrapped after 20 times the 60 planned jobs, about 0.2 s (2026-12-19). 1,000 times is at most
/// 60,000 jobs, about ten seconds here, and runs only while some participant has not wrapped; the identity
/// check runs on every one of them.
inline constexpr int kWrapMoreJobs = 1000;

/// The counts across their 2^32 wrap (the check's finding: a driver's wait without the modulo,
/// sum(c) == base + expected in 64 bits, passed every other test). The plan bound to `ex` with
/// policy Wait, its counts seeded near 2^32 (kWrapCounts, kWrapSubblock), then `jobs` jobs at caps 1 ..
/// `participants` (a third of them below the top), one block each, each against the twin; then
/// more, checked alike, until every participant 0 .. participants - 1 has taken one of its counts
/// across the wrap, at most kWrapMoreJobs times as many (a loaded machine: see there). The drivers' waits
/// (sum(c) - base == expected) and participant 0's (the sub-block counts' sum == base + count) are
/// compared modulo 2^32, so the job stays the twin's. `tick` per job.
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
