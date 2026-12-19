#pragma once
// Catch2 checks the job protocol's tests share (test_protocol.cpp, test_pool.cpp): the serial twin and
// the misuse fuzz, on job_fixture.hpp's synthetic job.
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

#include "pm/config.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/executor.hpp"
#include "pm/rt/job.hpp"
#include "pm/rt/sync.hpp"

#include "job_fixture.hpp"

namespace pmtest::job {

/// The synthetic job's serial twin: the same shape's jobs on a SerialExecutor with SerialSync, at
/// P = 1, one block per job.
struct Twin {
  pm::rt::SerialExecutor ex;
  SynthJob job;
  explicit Twin(const Shape& shape) : job(shape) {
    REQUIRE(job.init() == pm::Status::ok);
    REQUIRE(job.bind<pm::rt::SerialSync>(ex) == pm::Status::ok);
  }
  void run(int n) {
    REQUIRE(ex.begin_block(1, 1) == pm::Status::ok);
    REQUIRE(job.run(n, 1) == pm::Status::ok);
    ex.end_block();
  }
};

/// The misuse fuzz (the API tier): random begin_block, end_block and run with caps and lengths in and
/// out of range, preference maps valid and broken, strikes between jobs, rebinding (quiesce, words
/// zeroed) and a re-init with a null hook, on executor `ex` with policy Wait. Each step's expected
/// status follows the documented rules; a refusal leaves the state as it was, and every job that runs
/// gives its serial twin's bits. `tick` (optional) is called after each step: a watchdog's progress.
template <class Wait>
void misuse_fuzz(pm::rt::Executor& ex, unsigned seed, int steps, const std::function<void()>& tick = {}) {
  using pm::Status;
  using pm::rt::ClusterSpec;
  using pm::rt::JobSpec;
  const Shape shape{3, true, true, 4};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<Wait>(ex) == Status::ok);
  Twin twin(shape);
  std::mt19937 rng(seed);
  const int max = ex.max_participants();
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
      REQUIRE(job.run(n, p) == want);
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
      REQUIRE(job.plan().init(*std::make_unique<pm::HeapArena>(1 << 16), broken_spec) ==
              Status::invalid_argument);
      ++refusals;
      REQUIRE(job.plan().ready());
      REQUIRE(job.digest() == before);
    }
  }
  if (in_block) ex.end_block();
  CHECK(jobs > 0);
  CHECK(refusals > 0);
  CHECK(job.scope_violations() == 0);
}

}  // namespace pmtest::job
