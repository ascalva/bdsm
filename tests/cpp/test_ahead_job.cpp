// -- Tests / AheadJob: work that is due later, whoever does it and however late they come -------------------
// OBJECT:    the tests of bdsm/rt/ahead_job.hpp: rounds of made-up work on the tests' pool, whose workers can
//            be told to come late, stay away, stop, hesitate or hold still (test_pool.hpp's Controls), held
//            against the same rounds done in plain order by one thread.
// INVARIANT: the work's data are plain numbers, not atomics: a piece that ran twice, too early, or beside
//            its caller is a data race that ThreadSanitizer reports, and a wrong number everywhere.
// ENFORCED:  by construction (Work checks at every piece what must have run before it; the watchdog ends a
//            test that hangs).
// SEE:       ahead_job.hpp (the protocol and its words); test_pool.hpp (the pool and its disturbances);
//            test_live_pass.cpp (the live board as the work); ADR-0003 7.4 (tests with workers that come and
//            go).
//
// Why it matters. The caller is the audio thread, and the workers are threads that the system may stop at any
// moment. The job must give the same numbers when nobody helps, when everybody does, and when somebody comes
// back in the middle of a later round with an old one in mind. The last is the dangerous one: it would take a
// unit twice, and be right most of the time.

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/config.hpp"
#include "bdsm/rt/ahead_job.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#include "test_pool.hpp"
#include "watchdog.hpp"

namespace bdsm::rt {
/// Lets a test begin near the end of the counts' 32 bits.
struct AheadJobTestAccess {
  /// As if `rounds` rounds had been done.
  static void begin_at(AheadJob& j, Ticket rounds) {
    j.round_ = rounds;
    for (std::size_t g = 0; g < j.units_in_.size(); ++g)
      j.units_done_[g].count =
          static_cast<std::uint32_t>(rounds) * static_cast<std::uint32_t>(j.units_in_[g]);
    j.groups_done_[0].count = static_cast<std::uint32_t>(rounds) * static_cast<std::uint32_t>(j.spec_.groups);
    j.word_[AheadJob::kClosed].ticket = rounds;
  }
};
}  // namespace bdsm::rt

namespace {

using bdsm::Status;
using bdsm::rt::AheadJob;
using bdsm::rt::AheadSpec;
using bdsmtest::pool::Controls;
using bdsmtest::pool::HookedParkWait;
using bdsmtest::pool::HookedSpinWait;
using bdsmtest::pool::kTsan;
using bdsmtest::pool::TestPool;

/// i as an index.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

// ===========================================================================================================
// The work
// ===========================================================================================================

/// Rounds of made-up work in the shape of the board's: every group takes the round's input in, every unit
/// moves a state of its own with it, and the units' answers are added up by groups and over them. As with the
/// board, a round's output is used while the next round is open: so there are two places for the input and
/// for the output, which the rounds use in turns.
struct Work {
  std::vector<int> units, group_of, first;  ///< per group, per unit, per group
  std::vector<double> state, answer;        ///< per unit
  std::vector<double> push, sum;            ///< per group
  double in[2] = {}, out[2] = {};
  std::vector<int> prepared, ran, finished;  ///< how often each piece has run: `round` times in every round
  int joined = 0;
  int round = 0;               ///< the round that is open: written by the caller before it opens it
  std::atomic<int> wrong = 0;  ///< pieces that ran out of their order
  double small = 1.0;          ///< scales everything: near the smallest numbers a flush to zero shows

  explicit Work(unsigned seed, int groups) {
    std::mt19937 rng(seed);
    for (int g = 0; g < groups; ++g) {
      first.push_back(static_cast<int>(group_of.size()));
      units.push_back(1 + static_cast<int>(rng() % 7));
      for (int u = 0; u < units.back(); ++u) group_of.push_back(g);
    }
    state.assign(group_of.size(), 0.0), answer.assign(group_of.size(), 0.0), ran.assign(group_of.size(), 0);
    push.assign(units.size(), 0.0), sum = push;
    prepared.assign(units.size(), 0), finished = prepared;
  }
  void expect(bool x) noexcept BDSM_NONBLOCKING { wrong.fetch_add(x ? 0 : 1, std::memory_order_relaxed); }

  void prepare(int g) noexcept BDSM_NONBLOCKING {
    expect(prepared[at(g)]++ == round - 1);
    push[at(g)] = in[round & 1] * (0.3 + 0.1 * g);
  }
  void unit(int p) noexcept BDSM_NONBLOCKING {
    const std::size_t i = at(p);
    expect(ran[i]++ == round - 1 && prepared[at(group_of[i])] == round);
    double x = state[i];
    for (int n = 0; n < 40; ++n) x = 0.97 * x + push[at(group_of[i])] * (0.1 + 0.01 * p);
    state[i] = x, answer[i] = 0.7 * x;
  }
  void finish(int g) noexcept BDSM_NONBLOCKING {
    expect(finished[at(g)]++ == round - 1);
    double s = 0.0;
    for (int p = first[at(g)]; p < first[at(g)] + units[at(g)]; ++p)
      expect(ran[at(p)] == round), s += answer[at(p)];
    sum[at(g)] = s;
  }
  void join() noexcept BDSM_NONBLOCKING {
    expect(joined++ == round - 1);
    double s = 0.0;
    for (std::size_t g = 0; g < sum.size(); ++g) expect(finished[g] == round), s += sum[g];
    out[round & 1] = s;
  }
  /// The input of the round to come, from the output of the last and something new.
  void feed(double x) {
    const double last = out[round & 1];
    ++round;
    in[round & 1] = small * x - 0.01 * last;
  }
  /// The round that feed() has begun, by one thread in plain order.
  void alone() {
    for (int g = 0; g < static_cast<int>(units.size()); ++g) prepare(g);
    for (int p = 0; p < static_cast<int>(ran.size()); ++p) unit(p);
    for (int g = 0; g < static_cast<int>(units.size()); ++g) finish(g);
    join();
  }
  /// As a job's spec.
  AheadSpec spec(int participants) {
    AheadSpec s;
    s.ctx = this;
    s.prepare = [](void* w, int g, int) noexcept BDSM_NONBLOCKING { static_cast<Work*>(w)->prepare(g); };
    s.unit = [](void* w, int p, int) noexcept BDSM_NONBLOCKING { static_cast<Work*>(w)->unit(p); };
    s.finish = [](void* w, int g, int) noexcept BDSM_NONBLOCKING { static_cast<Work*>(w)->finish(g); };
    s.join = [](void* w, int, int) noexcept BDSM_NONBLOCKING { static_cast<Work*>(w)->join(); };
    s.groups = static_cast<int>(units.size());
    s.units_of = [](const void* w, int g) noexcept { return static_cast<const Work*>(w)->units[at(g)]; };
    s.cost_of = [](const void*, int p) noexcept { return 10 + p % 4; };
    s.max_participants = participants;
    return s;
  }
  [[nodiscard]] bool same(const Work& o) const {
    return state == o.state && out[round & 1] == o.out[round & 1];
  }
};

/// A job for some work, with the memory it lies in.
struct Job {
  std::unique_ptr<bdsm::HeapArena> memory;
  AheadJob job;
  Job(Work& w, int participants)
      : memory(std::make_unique<bdsm::HeapArena>(AheadJob::required_bytes(w.spec(participants)))) {
    REQUIRE(job.init(*memory, w.spec(participants)) == Status::ok);
  }
};

/// open() and close() as the audio thread calls them: this compiles only if nothing in them can block.
Status open_round(AheadJob& j, int participants) noexcept BDSM_NONBLOCKING { return j.open(participants); }
void close_round(AheadJob& j) noexcept BDSM_NONBLOCKING { j.close(); }

/// `rounds` rounds on pool `ex`, with caps drawn from 1 to its size, against the same alone. The pool's
/// blocks begin and end anywhere between two rounds and, with `across`, in the middle of one, which is then
/// offered again.
template <class Wait>
void against_alone(TestPool<Wait>& ex, unsigned seed, int rounds, bool across, double small = 1.0) {
  Work work(seed, 5), twin(seed, 5);
  work.small = twin.small = small;
  Job j(work, ex.max_participants());
  REQUIRE(j.job.template bind<Wait>(ex) == Status::ok);
  std::mt19937 rng(seed);
  std::uint64_t block = 0;
  int left = 0;  // rounds until the pool's block ends
  bdsmtest::Watchdog dog("ahead job", [&ex](std::FILE* f) { ex.dump(f); });
  for (int r = 0; r < rounds; ++r) {
    dog.tick();
    const int cap = 1 + static_cast<int>(rng() % static_cast<unsigned>(ex.max_participants()));
    if (left-- == 0) {
      REQUIRE(ex.begin_block(++block, ex.max_participants()) == Status::ok);
      left = static_cast<int>(rng() % 6);
    }
    const double x = 1e-3 * static_cast<double>(rng() % 1000);
    work.feed(x), twin.feed(x);
    REQUIRE(open_round(j.job, cap) == Status::ok);
    REQUIRE(j.job.is_open());
    if (across && left == 0) {  // the block ends while the round is open, and the next one takes it on
      ex.end_block();
      REQUIRE(ex.begin_block(++block, ex.max_participants()) == Status::ok);
      left = 1 + static_cast<int>(rng() % 5);
      REQUIRE(j.job.ask(cap) == Status::ok);
    }
    twin.alone();  // meanwhile the caller has something else to do
    close_round(j.job);
    REQUIRE((j.job.done() && !j.job.is_open()));
    if (left == 0) ex.end_block();
    REQUIRE(work.wrong == 0);
    REQUIRE(work.same(twin));
  }
  if (left > 0) ex.end_block();
}

/// How many rounds a disturbed run has.
constexpr int kRounds = kTsan ? 150 : 1500;

}  // namespace

// ===========================================================================================================
// The same numbers, whoever comes
// ===========================================================================================================

// Claim: for 1 to 8 participants (never more than cores, for they spin) every piece of every round runs once
// and in its order, and the numbers are those of one thread. Method: rounds of 5 groups on the tests' pool
// with every disturbance on, the pool's blocks ending between and inside rounds.
TEST_CASE("ahead job: the numbers of one thread, with workers that come and go", "[ahead_job][tsan]") {
  for (int p = 1; p <= bdsmtest::pool::max_spin_p(); ++p) {
    for (const unsigned seed : {1U, 2U}) {
      CAPTURE(p, seed);
      TestPool<HookedSpinWait> ex(
          {.workers = p - 1, .controls = bdsmtest::pool::all_controls(seed + 10U * p)});
      against_alone(ex, seed, kRounds, true);
    }
  }
}

// Claim: the same with waits that put a thread to sleep, also with more threads than cores: no wake is lost.
TEST_CASE("ahead job: the same with waits that park", "[ahead_job][tsan]") {
  for (const int p : {2, 4, 8, 12}) {
    if (kTsan && p > 4) break;
    CAPTURE(p);
    TestPool<HookedParkWait> ex({.workers = p - 1, .controls = bdsmtest::pool::all_controls(30U + p)});
    against_alone(ex, 3, kRounds / 2, true);
  }
}

// Claim: a worker that was called for one round and wakes up in a later one takes nothing. Method: every
// other call holds the worker before its first unit until the next round is out; the pool counts the units
// that such a worker starts then.
TEST_CASE("ahead job: a straggler takes nothing", "[ahead_job][tsan]") {
  Controls c;
  c.seed = 5;
  c.straggle = 0.5;
  TestPool<HookedSpinWait> ex({.workers = std::min(3, bdsmtest::pool::max_spin_p() - 1), .controls = c});
  against_alone(ex, 4, kRounds, false);
  ex.quiesce();
  std::uint64_t held = 0, taken = 0;
  for (int w = 1; w < ex.max_participants(); ++w)
    held += ex.counts(w).straggles, taken += ex.counts(w).straggler_units;
  CAPTURE(held, taken);
  CHECK(held > 0);
  CHECK(taken == 0);
}

// Claim: the workers do the whole round if the caller gives them the time, and the caller does it if there
// is no worker, or none is allowed to come. Method: the caller waits for done() before it closes; then a job
// without an executor; a cap of one; an executor whose block is not open, which refuses the job.
TEST_CASE("ahead job: all of it by the workers, or all of it by the caller", "[ahead_job][tsan]") {
  Work work(6, 7), twin(6, 7);
  const int units = static_cast<int>(work.ran.size());
  Job j(work, 3);
  bdsmtest::Watchdog dog("ahead job, all by one side", [](std::FILE*) {});
  const auto round = [&](int cap, bool wait) {
    dog.tick();
    work.feed(0.5), twin.feed(0.5);
    const Status s = j.job.open(cap);
    while (wait && !j.job.done()) std::this_thread::yield();
    j.job.close();
    twin.alone();
    CHECK((work.wrong == 0 && work.same(twin)));
    return s;
  };
  CHECK(round(3, false) == Status::ok);
  CHECK(j.job.left_to_caller() == units);
  {
    TestPool<HookedSpinWait> ex({.workers = std::min(2, bdsmtest::pool::max_spin_p() - 1)});
    REQUIRE(j.job.bind<HookedSpinWait>(ex) == Status::ok);
    CHECK(round(3, false) == Status::not_ready);
    CHECK(j.job.left_to_caller() == units);
    REQUIRE(ex.begin_block(1, ex.max_participants()) == Status::ok);
    CHECK(round(1, false) == Status::ok);
    CHECK(j.job.left_to_caller() == units);
    for (int i = 0; i < 20 && ex.max_participants() > 1; ++i) {
      CHECK(round(ex.max_participants(), true) == Status::ok);
      CHECK(j.job.left_to_caller() == 0);
    }
    ex.end_block();
    j.job.unbind();
  }
  CHECK(round(2, false) == Status::ok);
  CHECK(j.job.left_to_caller() == units);
}

// Claim: the counts pass 2^32 without a wrong word. Method: a job that has done 2^32 / 7 - 20 rounds, or
// 2^32 - 20, by its own account, goes on for 60.
TEST_CASE("ahead job: counts that wrap", "[ahead_job][tsan]") {
  for (const bdsm::rt::Ticket before : {(std::uint64_t{1} << 32U) / 7 - 20, (std::uint64_t{1} << 32U) - 20}) {
    TestPool<HookedSpinWait> ex({.workers = std::min(2, bdsmtest::pool::max_spin_p() - 1)});
    Work work(8, 6), twin(8, 6);
    Job j(work, 3);
    REQUIRE(j.job.bind<HookedSpinWait>(ex) == Status::ok);
    bdsm::rt::AheadJobTestAccess::begin_at(j.job, before);
    bdsmtest::Watchdog dog("ahead job, counts that wrap", [&ex](std::FILE* f) { ex.dump(f); });
    REQUIRE(ex.begin_block(1, ex.max_participants()) == Status::ok);
    for (int r = 0; r < 60; ++r) {
      dog.tick();
      work.feed(0.1), twin.feed(0.1);
      REQUIRE(j.job.open(ex.max_participants()) == Status::ok);
      twin.alone();
      j.job.close();
      REQUIRE((work.wrong == 0 && work.same(twin)));
    }
    ex.end_block();
  }
}

// Claim (job.hpp's rule R9): the workers compute under the caller's floating-point control. Method: numbers
// near the smallest double, which the caller's guard flushes to zero. The control: workers that keep their
// own give other numbers.
TEST_CASE("ahead job: the caller's floating-point control on every thread", "[ahead_job]") {
  if (bdsmtest::pool::max_spin_p() < 2) return;
  constexpr double kSmall = 3e-307;
  const bdsm::DenormalGuard guard;
  {
    TestPool<HookedSpinWait> ex({.workers = 1});
    against_alone(ex, 9, 200, false, kSmall);
  }
  Controls c;
  c.drop_fp_copy = true;
  TestPool<HookedSpinWait> ex({.workers = 1, .controls = c});
  Work work(9, 5), twin(9, 5);
  work.small = twin.small = kSmall;
  Job j(work, 2);
  REQUIRE(j.job.bind<HookedSpinWait>(ex) == Status::ok);
  REQUIRE(ex.begin_block(1, 2) == Status::ok);
  bool same = true;
  bdsmtest::Watchdog dog("ahead job, floating-point control", [&ex](std::FILE* f) { ex.dump(f); });
  for (int r = 0; r < 200; ++r) {
    dog.tick();
    const double x = 1e-3 * (r * 37 % 1000);
    work.feed(x), twin.feed(x);
    REQUIRE(j.job.open(2) == Status::ok);
    while (!j.job.done()) std::this_thread::yield();
    j.job.close();
    twin.alone();
    same = same && work.same(twin);
  }
  ex.end_block();
  CHECK_FALSE(same);
}

// ===========================================================================================================
// The plan, and what is refused
// ===========================================================================================================

// Claim: for every number of shares, the shares follow each other, hold every unit, and none costs more than
// its part of the whole and one unit.
TEST_CASE("ahead job: shares of about the same cost", "[ahead_job]") {
  Work work(10, 30);
  Job j(work, 9);
  const AheadSpec s = work.spec(9);
  const int units = static_cast<int>(work.ran.size());
  int whole = 0, most = 0;
  for (int p = 0; p < units; ++p) whole += s.cost_of(s.ctx, p), most = std::max(most, s.cost_of(s.ctx, p));
  for (int n = 1; n <= 8; ++n) {
    CAPTURE(n);
    CHECK(j.job.share_begin(n, 0) == 0);
    CHECK(j.job.share_begin(n, n) == units);
    for (int k = 0; k < n; ++k) {
      int cost = 0;
      for (int p = j.job.share_begin(n, k); p < j.job.share_begin(n, k + 1); ++p) cost += s.cost_of(s.ctx, p);
      CHECK(cost <= whole / n + most + 1);
    }
  }
}

// Claim: a spec with something missing or out of range is refused, an arena one line too small too, and a
// job in the wrong state refuses what it cannot do and changes nothing.
TEST_CASE("ahead job: what it refuses", "[ahead_job]") {
  Work work(11, 4);
  const auto refused = [&](auto&& change) {
    AheadSpec s = work.spec(4);
    change(s);
    bdsm::HeapArena memory(1 << 16);
    AheadJob j;
    return AheadJob::required_bytes(s) == 0 && j.init(memory, s) == Status::invalid_argument && !j.ready();
  };
  CHECK(refused([](AheadSpec& s) { s.prepare = nullptr; }));
  CHECK(refused([](AheadSpec& s) { s.unit = nullptr; }));
  CHECK(refused([](AheadSpec& s) { s.finish = nullptr; }));
  CHECK(refused([](AheadSpec& s) { s.join = nullptr; }));
  CHECK(refused([](AheadSpec& s) { s.units_of = nullptr; }));
  CHECK(refused([](AheadSpec& s) { s.cost_of = nullptr; }));
  CHECK(refused([](AheadSpec& s) { s.groups = 0; }));
  CHECK(refused([](AheadSpec& s) { s.max_participants = 0; }));
  CHECK(refused([](AheadSpec& s) { s.max_participants = AheadJob::kMaxParticipants + 1; }));
  CHECK(
      refused([](AheadSpec& s) { s.units_of = [](const void*, int g) noexcept { return g == 2 ? 0 : 1; }; }));
  CHECK(refused([](AheadSpec& s) { s.units_of = [](const void*, int) noexcept { return 20000; }; }));
  CHECK(
      refused([](AheadSpec& s) { s.cost_of = [](const void*, int p) noexcept { return p == 3 ? 0 : 1; }; }));

  const AheadSpec s = work.spec(4);
  bdsm::HeapArena small(AheadJob::required_bytes(s) - 2 * bdsm::Arena::kAlign);
  AheadJob j;
  CHECK(j.open(1) == Status::not_ready);
  bdsm::rt::SerialExecutor serial;
  CHECK(j.bind<bdsm::rt::SpinWait>(serial) == Status::not_ready);
  CHECK(j.init(small, s) == Status::out_of_memory);
  CHECK_FALSE(j.ready());

  bdsm::HeapArena memory(AheadJob::required_bytes(s));
  REQUIRE(j.init(memory, s) == Status::ok);
  CHECK(j.ask(2) == Status::not_ready);
  j.close();  // no round: nothing
  CHECK(j.open(0) == Status::invalid_argument);
  CHECK(j.open(5) == Status::invalid_argument);
  CHECK_FALSE(j.is_open());
  work.feed(1.0);
  CHECK(j.open(4) == Status::ok);
  CHECK(j.open(4) == Status::not_ready);
  CHECK_FALSE(j.done());
  j.close();
  CHECK(j.done());
  CHECK((work.wrong == 0 && work.joined == 1));
}
