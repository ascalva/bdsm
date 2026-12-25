// -- Tests / The job protocol in chosen orders -------------------------------------------------------------
// OBJECT:    the turns pool (turns.hpp) itself, and the job protocol (rt/job.hpp) under it on the synthetic
//            job: the "Deterministic interleaving" row of ADR-0003 7.4 (the P1 plan, P1.4).
// INVARIANT: EveryOrder goes through every order, each once, with every set of workers that stay away; a seed
//            gives the same run again; the synthetic job gives its serial twin's bits in every order looked
//            at, and no worker runs a unit of a job that has ended; the pool refuses what an executor must
//            refuse; a job that nobody can finish ends the program with a report.
// ENFORCED:  this file is the check; its own teeth are the protocol's mutants, run here too (the table of
//            scripts/mutants, its rows NAME_turns).
// SEE:       turns.hpp (where the turn can go to another, and what this cannot find); job_fixture.hpp (the
//            synthetic job); test_pool.cpp (the same job on threads that run at once);
//            t21/test_t21_turns.cpp (the cluster's jobs).
//
// Two ways to look at orders, for two kinds of mistake. A small job has few enough orders to go through all
// that take the turn away a few times: that finds a mistake that needs one or two unlucky moments, wherever
// they are, and shows that there is none of that kind. A long run has far too many, so a seed draws them:
// that finds a mistake that needs a state which only many jobs lead to.
//
// Sizes: BDSM_TURNS_SEEDS seeds a shape and count of participants (20; 4 under a sanitizer).

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#include "job_check.hpp"
#include "job_fixture.hpp"
#include "test_pool.hpp"
#include "turns.hpp"

#if defined(__unix__) || defined(__APPLE__)
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

using bdsm::Status;
using bdsmtest::job::Shape;
using bdsmtest::job::SynthJob;
using bdsmtest::job::Twin;
using bdsmtest::turns::EveryOrder;
using bdsmtest::turns::Order;
using bdsmtest::turns::SeededOrder;
using bdsmtest::turns::TurnPool;
using bdsmtest::turns::TurnWait;

constexpr bool kSanitized =
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
    true;
#else
    false;
#endif
#else
    false;
#endif

// ===========================================================================================================
// The orders themselves
// ===========================================================================================================

/// A job that is nothing but its switch points: participant p walks points[p] of them, claims and signals by
/// turns, and writes its number down for each stretch between two. Participant 0 waits at the end until every
/// worker has walked that does not stay away.
struct Walk {
  std::array<int, 3> points{};     ///< the switch points of each participant
  int people = 2;                  ///< the participants
  std::vector<int> stretches;      ///< whose each stretch was, in the order they ran
  std::array<bool, 3> ended{};     ///< who has walked to the end
  const TurnPool* pool = nullptr;  ///< the pool of the running job, which knows who stays away
  bdsm::rt::Progress progress;     ///< the policy's argument, for nothing here

  // It writes into a vector (made large enough), which a job function may not.
  BDSM_POOLS_ESCAPE_BEGIN
  static void fn(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
    Walk& w = *static_cast<Walk*>(call.ctx);
    const auto p = static_cast<std::size_t>(call.participant);
    TurnWait turn(call.wait_ctx);
    for (int i = 0; i < w.points[p]; ++i) {
      w.stretches.push_back(call.participant);
      if (i % 2 == 0)
        (void)turn.before_claim({});
      else
        turn.signal(w.progress);
    }
    w.stretches.push_back(call.participant);
    w.ended[p] = true;
    const auto all = [&w] {
      for (int q = 0; q < w.people; ++q)
        if (!w.ended[static_cast<std::size_t>(q)] && (w.pool->absent() >> static_cast<unsigned>(q) & 1U) == 0)
          return false;
      return true;
    };
    if (p == 0) turn.wait_for({}, all, w.progress);
  }
  BDSM_POOLS_ESCAPE_END

  /// The walk under `by`'s order: who stayed away, a bit each, and whose the stretches were.
  std::pair<std::uint32_t, std::vector<int>> go(TurnPool& by) {
    pool = &by;
    stretches.clear();
    stretches.reserve(64);
    ended = {};
    REQUIRE(by.begin_block(1, people) == Status::ok);
    REQUIRE(by.run({&Walk::fn, this, bdsm::rt::JobKind::step, bdsm::rt::fp_control_copy()}, people) ==
            Status::ok);
    by.end_block();
    return {by.absent(), stretches};
  }
};

/// Every order of the walk's stretches that takes the turn at most `most_taken` times from somebody who could
/// have kept it, for every set of workers that stay away, found without the pool: the arrangements of the
/// stretches of those who are there. The caller has the turn before any of them, and could keep it.
std::set<std::pair<std::uint32_t, std::vector<int>>> arrangements(const Walk& w, int most_taken) {
  std::set<std::pair<std::uint32_t, std::vector<int>>> out;
  for (std::uint32_t absent = 0; absent < 1U << static_cast<unsigned>(w.people); absent += 2) {
    std::vector<int> all;
    for (int p = 0; p < w.people; ++p)
      if ((absent >> static_cast<unsigned>(p) & 1U) == 0)
        all.insert(all.end(), static_cast<std::size_t>(w.points[static_cast<std::size_t>(p)] + 1), p);
    do {
      int taken = all[0] != 0 ? 1 : 0;
      for (std::size_t i = 0; i + 1 < all.size(); ++i)
        taken += all[i + 1] != all[i] &&
                 std::find(all.begin() + static_cast<std::ptrdiff_t>(i) + 1, all.end(), all[i]) != all.end();
      if (taken <= most_taken) out.insert({absent, all});
    } while (std::next_permutation(all.begin(), all.end()));
  }
  return out;
}

// Claim: EveryOrder goes through every order of a job, each once, with every set of workers that stay away
// from it, and with a bound through exactly those orders that keep it. Method: jobs that are nothing but
// switch points, whose orders can be written down without the pool (arrangements); the two sets are equal,
// and no order came twice.
TEST_CASE("turns: every order of a job, each once", "[turns][orders]") {
  struct Case {
    std::array<int, 3> points;  ///< Walk::points
    int people;                 ///< Walk::people
    /// Unbounded: with a, b and c stretches (a + b + c)! / (a! b! c!), and so on for each set of people.
    std::size_t orders;
  };
  for (const Case& k : {Case{{3, 2, 0}, 2, 36}, Case{{0, 4, 0}, 2, 7}, Case{{4, 4, 0}, 2, 253},
                        Case{{2, 1, 1}, 3, 231}, Case{{3, 1, 2}, 3, 1311}}) {
    for (const int bound : {0, 1, 2, 3, EveryOrder::kUnbounded}) {
      INFO("points " << k.points[0] << " " << k.points[1] << " " << k.points[2] << ", at most " << bound);
      EveryOrder order(bound);
      Walk w;
      w.points = k.points;
      w.people = k.people;
      std::set<std::pair<std::uint32_t, std::vector<int>>> seen;
      {
        TurnPool pool(k.people, order);
        do {
          CHECK(seen.insert(w.go(pool)).second);
        } while (order.next());
      }
      CHECK_FALSE(order.broken());
      CHECK(order.orders() == seen.size());
      CHECK(seen == arrangements(w, bound));
      if (bound == EveryOrder::kUnbounded) CHECK(seen.size() == k.orders);
    }
  }
}

// Claim: a run that is not the same from its start each time is not gone through as if it were. Method: a
// walk that has one switch point less in every second run; broken() says so, and next() ends.
TEST_CASE("turns: a job that differs from run to run is found out", "[turns][orders]") {
  EveryOrder order;
  Walk w;
  TurnPool pool(2, order);
  int runs = 0;
  do {
    w.points = {3 - runs % 2, 2, 0};
    (void)w.go(pool);
    ++runs;
  } while (order.next() && runs < 100);
  CHECK(order.broken());
  CHECK(runs < 100);
}

// ===========================================================================================================
// The protocol
// ===========================================================================================================

/// What a synthetic job's runs came to.
struct Seen {
  std::uint64_t orders = 0;        ///< the orders gone through
  std::uint64_t worker_units = 0;  ///< the units that workers ran in them
  std::uint64_t stragglers = 0;    ///< workers still inside a job when its run() returned
};

/// One job of `samples` samples of the synthetic job of `shape`, in every order with at most `most_taken`
/// turns taken: each must leave the serial twin's bits.
Seen every_order(const Shape& shape, int samples, int most_taken) {
  Twin twin(shape);
  twin.run(samples);
  const std::vector<std::uint64_t> want = twin.job.digest();
  EveryOrder order(most_taken);
  TurnPool pool(shape.max_participants, order);
  std::uint64_t wrong = 0;
  do {
    SynthJob job(shape);
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<TurnWait>(pool) == Status::ok);
    REQUIRE(pool.begin_block(1, shape.max_participants) == Status::ok);
    REQUIRE(job.run(samples, shape.max_participants) == Status::ok);
    pool.end_block();
    wrong += job.digest() != want ? 1 : 0;
    wrong += job.scope_violations() != 0 ? 1 : 0;
    pool.quiesce();
  } while (order.next());
  CHECK(wrong == 0);
  CHECK_FALSE(order.broken());
  CHECK(pool.straggler_units() == 0);
  Seen seen{order.orders(), 0, pool.stragglers()};
  for (int p = 1; p < shape.max_participants; ++p) seen.worker_units += pool.units(p);
  std::printf(
      "[turns] every order: %d clusters%s, %d samples, P = %d, at most %d taken: %llu orders, %llu "
      "units on workers, %llu stragglers\n",
      shape.clusters, shape.trailing ? " with trailing units" : "", samples, shape.max_participants,
      most_taken, static_cast<unsigned long long>(seen.orders),
      static_cast<unsigned long long>(seen.worker_units), static_cast<unsigned long long>(seen.stragglers));
  return seen;
}

// Claim: a job of the protocol gives its serial bits in every order in which the turn is taken a few times,
// whatever the moments, and whoever stays away from it. Method: the smallest synthetic jobs that have every
// kind of phase, each order from the same state: one cluster (its driver the caller), then two, the second's
// driver claimable, with trailing units.
TEST_CASE("turns: a small job in every order, its serial bits", "[turns][protocol]") {
  const int less = kSanitized ? 1 : 0;
  Seen all;
  const auto add = [&all](const Seen& s) {
    all.orders += s.orders;
    all.worker_units += s.worker_units;
    all.stragglers += s.stragglers;
  };
  add(every_order({1, false, false, 2, 1.0}, 1, 3 - less));
  add(every_order({1, false, false, 3, 1.0}, 1, 2 - less));
  add(every_order({1, true, true, 2, 1.0}, 2, 2 - less));
  add(every_order({2, true, false, 2, 1.0}, 1, 2 - less));
  add(every_order({2, true, false, 3, 1.0}, 1, 1));
  CHECK(all.worker_units > 0);
  CHECK(all.stragglers > 0);
}

// Claim: the same, over many jobs in orders drawn from seeds, at every count of participants up to eight,
// however few cores the machine has; and a seed gives the same run again. Method: the largest synthetic job,
// 24 jobs of every length at drawn caps, each against its twin; each seed twice, with equal traces.
TEST_CASE("turns: many jobs in drawn orders, their serial bits", "[turns][protocol]") {
  const int seeds = bdsmtest::pool::env_int("BDSM_TURNS_SEEDS", kSanitized ? 4 : 20);
  std::uint64_t jobs = 0;
  std::uint64_t worker_units = 0;
  std::uint64_t stragglers = 0;
  for (const int p : {1, 2, 3, 4, 6, 8}) {
    std::set<std::uint64_t> traces;
    for (int seed = 1; seed <= seeds; ++seed) {
      INFO("P = " << p << ", seed " << seed);
      std::uint64_t trace[2] = {};
      for (std::uint64_t& t : trace) {
        const Shape shape{3, true, true, p, 1.0};
        Twin twin(shape);
        TurnPool pool(p, std::make_unique<SeededOrder>(static_cast<std::uint64_t>(seed * 100 + p)));
        SynthJob job(shape);
        REQUIRE(job.init() == Status::ok);
        REQUIRE(job.bind<TurnWait>(pool) == Status::ok);
        for (int k = 0; k < 24; ++k) {
          const int n = std::min(1 + (k * 7) % 9, job.left_in_tick());
          const int cap = k % 3 == 0 ? 1 + k % p : p;
          REQUIRE(pool.begin_block(static_cast<std::uint64_t>(k), p) == Status::ok);
          REQUIRE(job.run(n, cap) == Status::ok);
          pool.end_block();
          twin.run(n);
          REQUIRE(job.digest() == twin.job.digest());
          if (k % 5 == 4) {
            job.cluster(k % 3).strike(0.25);
            twin.job.cluster(k % 3).strike(0.25);
          }
          ++jobs;
        }
        CHECK(job.scope_violations() == 0);
        CHECK(pool.straggler_units() == 0);
        for (int w = 1; w < p; ++w) worker_units += pool.units(w);
        stragglers += pool.stragglers();
        t = pool.trace();
      }
      CHECK(trace[0] == trace[1]);
      traces.insert(trace[0]);
    }
    if (p > 1) CHECK(traces.size() == static_cast<std::size_t>(seeds));  // and another seed another run
  }
  CHECK(worker_units > 0);
  CHECK(stragglers > 0);
  std::printf("[turns] drawn orders: %llu jobs, %llu units on workers, %llu stragglers\n",
              static_cast<unsigned long long>(jobs), static_cast<unsigned long long>(worker_units),
              static_cast<unsigned long long>(stragglers));
}

// ===========================================================================================================
// The pool as an executor
// ===========================================================================================================

// Claim: the pool keeps the executor's contract (rt/executor.hpp): what it must refuse it refuses, changing
// nothing, a job called from inside a job among it, and counts that pass 2^32 change nothing. Method: the job
// protocol's checks of any executor (job_check.hpp), on this one.
TEST_CASE("turns: the pool as an executor: misuse, nested runs, the counts' wrap", "[turns][misuse]") {
  for (const unsigned seed : {1U, 2U, 3U}) {
    TurnPool pool(4, std::make_unique<SeededOrder>(seed));
    bdsmtest::job::misuse_fuzz<TurnWait>(pool, seed, kSanitized ? 200 : 1000);
  }
  for (const int p : {1, 3}) {
    TurnPool pool(4, std::make_unique<SeededOrder>(static_cast<std::uint64_t>(p)));
    bdsmtest::job::nested_run_check<TurnWait>(pool, p, 5, 60);
    bdsmtest::job::wrap_check<TurnWait>(pool, p, 6, 60);
  }
}

#if (defined(__unix__) || defined(__APPLE__)) && !defined(BDSMTEST_POOL_TSAN)
// Claim: a job that nobody can finish ends the program and says where everybody stood, instead of hanging.
// Method: in a child process, a job whose caller waits for what never comes; the child's status and its
// report. (Not under ThreadSanitizer, which has no threads in a child of fork.)
TEST_CASE("turns: a job that nobody can finish is reported", "[turns][stuck]") {
  int ends[2] = {};
  REQUIRE(pipe(ends) == 0);
  std::fflush(nullptr);
  const pid_t child = fork();
  REQUIRE(child >= 0);
  if (child == 0) {
    dup2(ends[1], STDERR_FILENO);
    close(ends[0]);
    SeededOrder order(1);
    TurnPool pool(2, order);
    const auto fn = [](const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
      bdsm::rt::Progress progress;
      TurnWait turn(call.wait_ctx);
      if (call.participant == 0) turn.wait_for({}, [] { return false; }, progress);
    };
    (void)pool.begin_block(1, 2);
    (void)pool.run({fn, nullptr, bdsm::rt::JobKind::step, bdsm::rt::fp_control_copy()}, 2);
    _exit(0);
  }
  close(ends[1]);
  std::string said;
  char part[256];
  for (ssize_t n = 0; (n = read(ends[0], part, sizeof part)) > 0;)
    said.append(part, static_cast<std::size_t>(n));
  close(ends[0]);
  int status = 0;
  REQUIRE(waitpid(child, &status, 0) == child);
  INFO(said);
  CHECK(WIFEXITED(status));
  CHECK(WEXITSTATUS(status) == 3);
  CHECK(said.find("turns: nobody can go on") != std::string::npos);
  CHECK(said.find("0: waiting") != std::string::npos);
}
#endif

}  // namespace
