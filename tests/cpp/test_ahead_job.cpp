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
    j.opened_ = j.closed_ = rounds;
    for (std::size_t g = 0; g < j.units_in_.size(); ++g)
      j.units_done_[g].count =
          static_cast<std::uint32_t>(rounds) * static_cast<std::uint32_t>(j.units_in_[g]);
    j.groups_done_[0].count = static_cast<std::uint32_t>(rounds) * static_cast<std::uint32_t>(j.spec_.groups);
    j.done_[0].ticket = rounds;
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
/// board, a round's output is used while the next two rounds are open, and their inputs are written while it
/// runs: so there are four places for the input and for the output, which the rounds use in turns.
struct Work {
  static constexpr int kPlaces = 4;
  std::vector<int> units, group_of, first;  ///< per group, per unit, per group
  std::vector<double> state, answer;        ///< per unit
  std::vector<double> push, sum;            ///< per group
  double in[kPlaces] = {}, out[kPlaces] = {};
  std::vector<int> prepared, ran, finished;  ///< how often each piece has run: once in every round
  int done = 0;                              ///< the rounds that are done: only the pieces read and write it
  int fed = 0;                               ///< the rounds that feed() has begun: the caller's
  std::atomic<int> wrong = 0;                ///< pieces that ran out of their order
  double small = 1.0;  ///< scales everything: near the smallest numbers a flush to zero shows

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
    expect(prepared[at(g)]++ == done);
    push[at(g)] = in[(done + 1) % kPlaces] * (0.3 + 0.1 * g);
  }
  void unit(int p) noexcept BDSM_NONBLOCKING {
    const std::size_t i = at(p);
    expect(ran[i]++ == done && prepared[at(group_of[i])] == done + 1);
    double x = state[i];
    for (int n = 0; n < 40; ++n) x = 0.97 * x + push[at(group_of[i])] * (0.1 + 0.01 * p);
    state[i] = x, answer[i] = 0.7 * x;
  }
  void finish(int g) noexcept BDSM_NONBLOCKING {
    expect(finished[at(g)]++ == done);
    double s = 0.0;
    for (int p = first[at(g)]; p < first[at(g)] + units[at(g)]; ++p)
      expect(ran[at(p)] == done + 1), s += answer[at(p)];
    sum[at(g)] = s;
  }
  void join() noexcept BDSM_NONBLOCKING {
    double s = 0.0;
    for (std::size_t g = 0; g < sum.size(); ++g) expect(finished[g] == done + 1), s += sum[g];
    out[++done % kPlaces] = s;
  }
  /// The input of the next round, from something new and the output of the last but one, which must be done:
  /// the last may still be under way.
  void feed(double x) {
    ++fed;
    in[fed % kPlaces] = small * x - 0.01 * out[(fed + kPlaces - 2) % kPlaces];
  }
  /// The next round, by one thread in plain order.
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
  /// All rounds that have been fed are done, and everything is as o has it.
  [[nodiscard]] bool same(const Work& o) const {
    return done == fed && o.done == done && state == o.state && out[done % kPlaces] == o.out[done % kPlaces];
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

/// `rounds` rounds on pool `ex`, against the same alone, up to two of them open at a time: at every step the
/// caller opens one or closes one, as chance will have it, and the pool's blocks end anywhere in between.
template <class Wait>
void two_at_a_time(TestPool<Wait>& ex, unsigned seed, int rounds) {
  Work work(seed, 4), twin(seed, 4);
  Job j(work, ex.max_participants());
  REQUIRE(j.job.template bind<Wait>(ex) == Status::ok);
  std::mt19937 rng(seed);
  std::uint64_t block = 0;
  bdsmtest::Watchdog dog("ahead job, two rounds", [&ex](std::FILE* f) { ex.dump(f); });
  REQUIRE(ex.begin_block(++block, ex.max_participants()) == Status::ok);
  const auto cap = [&] { return 1 + static_cast<int>(rng() % static_cast<unsigned>(ex.max_participants())); };
  int closed = 0;
  while (closed < rounds) {
    dog.tick();
    if (rng() % 7 == 0) {
      ex.end_block();
      REQUIRE(ex.begin_block(++block, ex.max_participants()) == Status::ok);
      if (j.job.is_open()) REQUIRE(j.job.ask(cap()) == Status::ok);
    }
    if (work.fed < rounds && j.job.open_rounds() < AheadJob::kDepth && (rng() % 3 != 0 || !j.job.is_open())) {
      const double x = 1e-3 * static_cast<double>(rng() % 1000);
      // The caller's part of the input: the last but one round is closed, so nobody writes its output.
      work.feed(x), twin.feed(x), twin.alone();
      REQUIRE(open_round(j.job, cap()) == Status::ok);
      if (j.job.open_rounds() == AheadJob::kDepth) REQUIRE(j.job.open(1) == Status::not_ready);
      continue;
    }
    close_round(j.job);
    ++closed;
    REQUIRE(work.wrong == 0);
    // Its output stays while the next round runs.
    REQUIRE(work.out[closed % Work::kPlaces] == twin.out[closed % Work::kPlaces]);
    if (!j.job.is_open()) REQUIRE((j.job.done() && work.same(twin)));
  }
  ex.end_block();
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

// Claim: two rounds may be open, whoever comes: the second begins when the first is done, the caller closes
// them in their order, a third is refused, and the numbers are those of one thread. Method: rounds opened and
// closed at random, with every disturbance, on waits that spin and on waits that park.
TEST_CASE("ahead job: two rounds at a time", "[ahead_job][tsan]") {
  for (int p = 1; p <= bdsmtest::pool::max_spin_p(); ++p) {
    CAPTURE(p);
    TestPool<HookedSpinWait> ex({.workers = p - 1, .controls = bdsmtest::pool::all_controls(100U + p)});
    two_at_a_time(ex, 11, kRounds);
  }
  for (const int p : {2, 4, 8}) {
    if (kTsan && p > 4) break;
    CAPTURE(p);
    TestPool<HookedParkWait> ex({.workers = p - 1, .controls = bdsmtest::pool::all_controls(120U + p)});
    two_at_a_time(ex, 12, kRounds / 2);
  }
}

// Claim: with two rounds open the workers do both by themselves, while the caller does something else.
// Method: open two, wait until everything is done, close both.
TEST_CASE("ahead job: the workers go over to the second round", "[ahead_job][tsan]") {
  if (bdsmtest::pool::max_spin_p() < 2) return;
  TestPool<HookedSpinWait> ex({.workers = std::min(2, bdsmtest::pool::max_spin_p() - 1)});
  Work work(13, 5), twin(13, 5);
  Job j(work, ex.max_participants());
  REQUIRE(j.job.bind<HookedSpinWait>(ex) == Status::ok);
  REQUIRE(ex.begin_block(1, ex.max_participants()) == Status::ok);
  bdsmtest::Watchdog dog("ahead job, over to the second round", [&ex](std::FILE* f) { ex.dump(f); });
  for (int r = 0; r < 100; ++r) {
    dog.tick();
    for (int i = 0; i < 2; ++i) {
      work.feed(0.2 + 0.1 * i), twin.feed(0.2 + 0.1 * i), twin.alone();
      REQUIRE(j.job.open(ex.max_participants()) == Status::ok);
    }
    while (!j.job.done()) std::this_thread::yield();
    for (int i = 0; i < 2; ++i) {
      j.job.close();
      CHECK(j.job.left_to_caller() == 0);
    }
    REQUIRE((work.wrong == 0 && work.same(twin)));
  }
  ex.end_block();
}

// Claim: a worker that was called for one round and wakes up in a later one takes nothing of the old one,
// and does no harm in the new one. Method: every other call holds the worker before its first unit until the
// next round is out; the pieces check that each of them runs once and in its order.
TEST_CASE("ahead job: a straggler takes nothing", "[ahead_job][tsan]") {
  Controls c;
  c.seed = 5;
  c.straggle = 0.5;
  TestPool<HookedSpinWait> ex({.workers = std::min(3, bdsmtest::pool::max_spin_p() - 1), .controls = c});
  against_alone(ex, 4, kRounds, false);
  ex.quiesce();
  std::uint64_t held = 0;
  for (int w = 1; w < ex.max_participants(); ++w) held += ex.counts(w).straggles;
  CHECK(held > 0);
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

// Claim (job.hpp's rule R9): every piece of a round runs under the floating-point control that the caller had
// when it opened the round, on the workers and on the caller itself, also if it closes the round under
// another one; and each thread has its own back afterwards. Method: numbers near the smallest double, which a
// guard flushes to zero; rounds are opened under one, and closed outside of it, by the worker, by the caller,
// or by both. The control: the same rounds without the guard give other numbers.
TEST_CASE("ahead job: a round's floating-point control on every thread", "[ahead_job]") {
  constexpr double kSmall = 3e-307;
  if (bdsmtest::pool::max_spin_p() >= 2) {
    const bdsm::DenormalGuard guard;
    TestPool<HookedSpinWait> ex({.workers = 1});
    against_alone(ex, 9, 200, false, kSmall);
  }
  for (const int workers : {0, std::min(1, bdsmtest::pool::max_spin_p() - 1)}) {
    CAPTURE(workers);
    TestPool<HookedSpinWait> ex({.workers = workers});
    Work work(9, 5), twin(9, 5), other(9, 5);
    work.small = twin.small = other.small = kSmall;
    Job j(work, 2);
    REQUIRE(j.job.bind<HookedSpinWait>(ex) == Status::ok);
    REQUIRE(ex.begin_block(1, ex.max_participants()) == Status::ok);
    bdsmtest::Watchdog dog("ahead job, floating-point control", [&ex](std::FILE* f) { ex.dump(f); });
    bool same = true, other_same = true;
    for (int r = 0; r < 200; ++r) {
      dog.tick();
      const double x = 1e-3 * (r * 37 % 1000);
      {
        const bdsm::DenormalGuard guard;
        work.feed(x), twin.feed(x), other.feed(x);
        REQUIRE(j.job.open(1 + workers) == Status::ok);
        twin.alone();
      }
      other.alone();
      while (workers > 0 && r % 2 == 0 && !j.job.done()) std::this_thread::yield();
      const std::uint64_t own = bdsm::rt::read_fp_control();
      j.job.close();
      REQUIRE(bdsm::rt::fp_control_copy() == (own & ~bdsm::rt::kFpStatusFlags));
      same = same && work.same(twin), other_same = other_same && work.same(other);
    }
    ex.end_block();
    CHECK(same);
    CHECK_FALSE(other_same);
  }
}

// Claim: a worker leaves after two rounds, whatever has been opened meanwhile, and what it leaves is offered
// to it again. Method: an executor without threads keeps the job that it is given, and the test plays its
// worker; inside the second round the caller closes the first one and opens a third.
TEST_CASE("ahead job: a worker stays for two rounds", "[ahead_job]") {
  /// The pieces: four units, which count themselves by who runs them; the sixth plays the caller.
  struct Pieces {
    AheadJob* job = nullptr;
    int ran = 0;
    Status third = Status::not_ready;
    static void nothing(void*, int, int) noexcept BDSM_NONBLOCKING {}
    static void unit(void* c, int, int who) noexcept BDSM_NONBLOCKING {
      auto& p = *static_cast<Pieces*>(c);
      p.ran += who;
      if (p.ran == 6 && p.job->open_rounds() == 2) p.job->close(), p.third = p.job->open(2);
    }
  } pieces;
  /// Keeps the last job.
  struct Keeper final : bdsm::rt::Executor {
    bdsm::rt::Job job;
    std::uint64_t jobs = 0;
    [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return 2; }
    [[nodiscard]] Status begin_block(std::uint64_t, int) noexcept BDSM_NONBLOCKING override {
      return Status::ok;
    }
    void end_block() noexcept BDSM_NONBLOCKING override {}
    [[nodiscard]] Status run(const bdsm::rt::Job& j, int) noexcept BDSM_NONBLOCKING override {
      job = j, ++jobs;
      return Status::ok;
    }
    void quiesce() noexcept override {}
    /// Its worker comes once.
    void worker() const noexcept {
      job.fn(bdsm::rt::JobCall{job.ctx, nullptr, jobs, job.fp_control, 1, 2, job.kind});
    }
  } keeper;
  AheadSpec s;
  s.ctx = &pieces;
  s.prepare = s.finish = s.join = Pieces::nothing;
  s.unit = Pieces::unit;
  s.groups = 1, s.max_participants = 2;
  s.units_of = [](const void*, int) noexcept { return 4; };
  s.cost_of = [](const void*, int) noexcept { return 1; };
  bdsm::HeapArena memory(AheadJob::required_bytes(s));
  AheadJob job;
  pieces.job = &job;
  REQUIRE((job.init(memory, s) == Status::ok && job.bind<bdsm::rt::SpinWait>(keeper) == Status::ok));
  bdsmtest::Watchdog dog("ahead job, two rounds and no more", [](std::FILE*) {});
  REQUIRE((job.open(2) == Status::ok && job.open(2) == Status::ok));
  keeper.worker();
  CHECK(pieces.third == Status::ok);
  CHECK(pieces.ran == 8);
  CHECK((job.open_rounds() == 2 && !job.done()));
  keeper.worker();
  CHECK((pieces.ran == 12 && job.done()));
  job.close(), job.close();
  CHECK(job.left_to_caller() == 0);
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
  CHECK((j.ask(0) == Status::invalid_argument && j.ask(5) == Status::invalid_argument));
  CHECK_FALSE(j.done());
  j.close();
  CHECK(j.done());
  CHECK((work.wrong == 0 && work.done == 1));
}
