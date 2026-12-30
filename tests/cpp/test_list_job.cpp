// -- Tests / ListJob: lists of units one after the other, whoever does them and however late they come ------
// OBJECT:    the tests of bdsm/rt/list_job.hpp: rounds of made-up work whose lists are as many and as long
//            as a seed says, in one row or in two, on the tests' pool, whose workers can be told to come
//            late, stay away, stop, hesitate or hold still (test_pool.hpp's Controls), and on the pool that
//            plays its threads in a chosen order (turns.hpp), held against the same rounds done in plain
//            order by one thread.
// INVARIANT: the work's data are plain numbers, not atomics: a unit that ran twice, too early, or beside a
//            step between two lists is a data race that ThreadSanitizer reports, and a wrong number
//            everywhere.
// ENFORCED:  by construction (Work checks at every unit and every step what must have run before it; the
//            watchdog ends a test that hangs, and the turns' pool one in which nobody can go on).
// SEE:       list_job.hpp (the protocol and its words); test_pool.hpp, turns.hpp (the two pools);
//            test_ahead_job.cpp (the same for its elder sister); ADR-0003 7.4 (tests with workers that come
//            and go).
//
// Why it matters. The caller is the audio thread, and the workers are threads that the system may stop at any
// moment. The job must give the same numbers when nobody helps, when everybody does, and when somebody comes
// back between two steps of the token's protocol after the others have played on without it. That last moment
// is some nanoseconds long. Threads that run at once hardly ever meet in it. So the turns' pool plays a few
// small jobs in every order in which the turn is taken no more than some 3 to 7 times, and the mistake that
// would lose a round, or play one twice, shows every time.

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/list_job.hpp"
#include "bdsm/rt/sync.hpp"

#include "test_pool.hpp"
#include "turns.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::Status;
using bdsm::rt::ListJob;
using bdsm::rt::ListSpec;
using bdsm::rt::NextList;
using bdsmtest::pool::Controls;
using bdsmtest::pool::HookedParkWait;
using bdsmtest::pool::HookedSpinWait;
using bdsmtest::pool::kTsan;
using bdsmtest::pool::TestPool;
using bdsmtest::turns::EveryOrder;
using bdsmtest::turns::SeededOrder;
using bdsmtest::turns::TurnPool;
using bdsmtest::turns::TurnWait;

/// i as an index.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

// ===========================================================================================================
// The work
// ===========================================================================================================

/// Rounds of made-up work. Every unit moves a state of its own with a push that is the same for all of its
/// list; the step behind a list adds up what the units have found, and makes the next list's push of it. So
/// every list needs all of the one before it. How many lists a round has, how long each is and behind which
/// of them the round's output is there are drawn from the seed: most rounds go on behind their output, some
/// have it only at their end, some before their first list, and some have no list at all.
///
/// Three rounds of four have a second row, if the work has two: it begins behind any list of the first one,
/// or before that, and has states of its own. It may have the output. The next round needs the last sums of
/// both rows.
///
/// Four rounds at the most are allowed and not heard yet. So the inputs and outputs have eight places, which
/// the rounds use in turns.
struct Work {
  static constexpr int kPlaces = 8, kUnder = 4;  ///< places; rounds that may be under way
  /// One of the two rows. Whoever runs a step or a unit of it reads and writes these, and nothing guards them
  /// but the job.
  struct Row {
    std::vector<double> state, answer;  ///< per unit
    std::vector<long> ran;              ///< per unit: the last list that it has run in
    std::vector<int> by;                ///< per unit: the participant who has done it then
    long lists = 0;                     ///< how many have been opened, over all rounds: the open one's number
    int list = 0, of = 0;               ///< the open one's number in its round; how many that has
    int output_at = 0;                  ///< behind which list the output is there; more than `of`: see step()
    int units = 0;                      ///< of the open list
    double push = 0.0, last = 0.0;      ///< the open list's push; the last round's last sum
    int over = 0;                       ///< rounds in which it is over
  };
  unsigned seed;
  int most_lists, most_units;  ///< of a row in a round, of a list
  int rows;                    ///< 1 or 2
  Row row[2];
  int begun = 0;       ///< rounds,
  int with_two = 0;    ///< and how many of them have had two rows
  int beside_at = -1;  ///< behind which list of the first row the second one begins; -1: it does not
  double in[kPlaces] = {}, out[kPlaces] = {};
  int fed = 0;                 ///< the rounds that feed() has made an input for: the caller's
  std::atomic<int> wrong = 0;  ///< units and steps that ran out of their order
  double small = 1.0;          ///< scales everything: near the smallest numbers a flush to zero shows

  explicit Work(unsigned s, int lists_of = 5, int units_of = 12, int rows_of = 2)
      : seed(s), most_lists(lists_of), most_units(units_of), rows(rows_of) {
    for (Row& w : row) {
      w.state.assign(at(most_units), 0.0), w.answer.assign(at(most_units), 0.0);
      w.ran.assign(at(most_units), 0), w.by.assign(at(most_units), 0);
    }
  }
  void expect(bool x) noexcept BDSM_NONBLOCKING { wrong.fetch_add(x ? 0 : 1, std::memory_order_relaxed); }
  /// A number in 0 .. n - 1 that belongs to round r and to `what` in it.
  [[nodiscard]] int pick(int r, int what, int n) const noexcept BDSM_NONBLOCKING {
    std::uint64_t z =
        (std::uint64_t{seed} << 40U) + static_cast<std::uint64_t>(r) * 64U + static_cast<std::uint64_t>(what);
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    return static_cast<int>((z ^ (z >> 31U)) % static_cast<std::uint64_t>(n));
  }
  /// How many rounds are done: for the caller, while nothing is under way.
  [[nodiscard]] int done() const { return std::min(row[0].over, row[1].over); }

  /// Behind list `list` of row `which` in the round under way (0: before the first): the output, if this is
  /// where it is there; then the row's next list, or its end.
  NextList step(int which, double sum) noexcept BDSM_NONBLOCKING {
    Row& w = row[which];
    const double x = in[begun % kPlaces];
    NextList n;
    // output_at = of + 1: nobody says so, and the round's end says it all.
    if (w.list == w.output_at || (w.list == w.of && w.output_at == w.of + 1))
      out[begun % kPlaces] = x + 0.5 * sum;
    n.result = w.list == w.output_at;
    if (which == 0 && w.list == beside_at) n.beside = open(1, 0.2 * x + 1e-2 * sum);
    if (w.list == w.of) {
      w.last = sum, w.units = 0, ++w.over;
      return n;
    }
    n.units = open(which, 0.3 * x + 1e-2 * sum);
    return n;
  }
  /// The next list of a row begins: how many units it has.
  int open(int which, double push) noexcept BDSM_NONBLOCKING {
    Row& w = row[which];
    ++w.list, ++w.lists;
    w.push = push;
    return w.units = 1 + pick(begun, 2 + 24 * which + w.list, most_units);
  }
  NextList begin() noexcept BDSM_NONBLOCKING {
    Row &first = row[0], &second = row[1];
    expect(first.units == 0 && second.units == 0 && first.over == begun && second.over == begun);
    const int r = ++begun;
    first.of = pick(r, 0, 8) == 0 ? 0 : 1 + pick(r, 1, most_lists);
    first.output_at = pick(r, 2, first.of + 2);
    first.list = second.list = 0;
    beside_at = -1, second.output_at = -1;
    if (rows == 2 && pick(r, 50, 4) != 0) {
      ++with_two;
      beside_at = pick(r, 51, first.of + 1);
      second.of = 1 + pick(r, 52, most_lists);
      if (pick(r, 53, 2) == 0) first.output_at = -1, second.output_at = 1 + pick(r, 54, second.of + 1);
    } else {
      ++second.over;
    }
    return step(0, first.last + second.last);
  }
  /// Behind an open list of the row.
  NextList next(int which) noexcept BDSM_NONBLOCKING {
    const Row& w = row[which];
    double sum = 0.0;
    for (int u = 0; u < w.units; ++u) expect(w.ran[at(u)] == w.lists), sum += w.answer[at(u)];
    // The even participants have taken their units from the beginning, the odd ones from the end: they met
    // somewhere. But before that each of these may have had one at the beginning, while the first was free.
    unsigned came_early = 0;
    int even = w.units - 1;
    while (even >= 0 && w.by[at(even)] % 2 != 0) --even;
    for (int u = 0; u < even; ++u) {
      if (w.by[at(u)] % 2 == 0) continue;
      expect((came_early >> w.by[at(u)] & 1U) == 0);
      came_early |= 1U << w.by[at(u)];
    }
    return step(which, sum);
  }
  /// Unit u of the row, on participant p. The pools say that every other one is on a second group of cores.
  void unit(int which, int u, int p) noexcept BDSM_NONBLOCKING {
    Row& w = row[which];
    expect(u < w.units && w.ran[at(u)] < w.lists);
    w.ran[at(u)] = w.lists, w.by[at(u)] = p;
    double x = w.state[at(u)];
    for (int n = 0; n < 30; ++n) x = 0.97 * x + w.push * (0.1 + 0.01 * u);
    w.state[at(u)] = x, w.answer[at(u)] = 0.7 * x;
  }

  /// The input of the next round, from something new and the output of round `heard`, which must be there.
  void feed(double x, int heard) {
    ++fed;
    in[fed % kPlaces] = small * x - 0.01 * out[heard % kPlaces];
  }
  /// The next n rounds, by one thread in plain order: the second row as soon as it begins.
  void alone(int n) {
    for (int i = 0; i < n; ++i)
      for (NextList l = begin();; l = next(0)) {
        for (int units = l.beside; units > 0; units = next(1).units)
          for (int u = 0; u < units; ++u) unit(1, u, 0);
        for (int u = 0; u < l.units; ++u) unit(0, u, 0);
        if (l.units == 0) break;
      }
  }
  /// As a job's spec.
  ListSpec spec(int participants) {
    ListSpec s;
    s.ctx = this;
    s.begin = [](void* w, int) noexcept BDSM_NONBLOCKING { return static_cast<Work*>(w)->begin(); };
    s.next = [](void* w, int) noexcept BDSM_NONBLOCKING { return static_cast<Work*>(w)->next(0); };
    s.unit = [](void* w, int u, int p) noexcept BDSM_NONBLOCKING { static_cast<Work*>(w)->unit(0, u, p); };
    s.next_beside = [](void* w, int) noexcept BDSM_NONBLOCKING { return static_cast<Work*>(w)->next(1); };
    s.unit_beside = [](void* w, int u, int p) noexcept BDSM_NONBLOCKING {
      static_cast<Work*>(w)->unit(1, u, p);
    };
    s.max_participants = participants;
    return s;
  }
  /// All rounds that have been fed are done, and everything is as o has it.
  [[nodiscard]] bool same(const Work& o) const {
    bool all = done() == fed && o.done() == fed && out[fed % kPlaces] == o.out[fed % kPlaces];
    for (const int r : {0, 1})
      all =
          all && row[r].state == o.row[r].state && row[r].ran == o.row[r].ran && row[r].last == o.row[r].last;
    return all;
  }
};

/// The caller's functions as the audio thread calls them: this compiles only if nothing in them can block.
Status allow(ListJob& j, int rounds, int participants) noexcept BDSM_NONBLOCKING {
  return j.allow(rounds, participants);
}
Status work_until(ListJob& j, std::uint64_t r) noexcept BDSM_NONBLOCKING { return j.work_until(r); }
Status see_in(ListJob& j, std::uint64_t r) noexcept BDSM_NONBLOCKING { return j.work_until_joined(r); }
void finish(ListJob& j) noexcept BDSM_NONBLOCKING { j.finish(); }

/// Some `rounds` rounds on pool `ex`, against the same alone. At every turn the caller allows up to three
/// more of them, for a number of participants that is drawn too, and then asks for the result of one of those
/// under way, or for the end of all, or for nothing yet, or sees in whom it has called. The pool's blocks
/// begin and end anywhere in between, and at times none is open: the pool refuses the job then, and the
/// caller has to do it.
template <class Wait, class Pool>
void against_alone(Pool& ex, unsigned seed, int rounds, double small = 1.0) {
  Work work(seed), twin(seed);
  work.small = twin.small = small;
  ListJob job;
  const int most = ex.max_participants();
  REQUIRE(job.init(work.spec(most)) == Status::ok);
  REQUIRE(job.template bind<Wait>(ex) == Status::ok);
  std::mt19937 rng(seed);
  const auto draw = [&rng](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
  std::uint64_t block = 0;
  bool in_block = false;
  int heard = 0;  // the last round whose result the caller has
  bdsmtest::Watchdog dog("list job", [&ex](std::FILE* f) { ex.dump(f); });
  while (work.fed < rounds) {
    dog.tick();
    if (draw(3) == 0) {
      if (in_block) ex.end_block();
      in_block = draw(8) != 0;
      if (in_block) REQUIRE(ex.begin_block(++block, 1 + draw(most)) == Status::ok);
    }
    if (const int free = Work::kUnder - (work.fed - heard); free > 0 && draw(4) != 0) {
      const int n = 1 + draw(std::min(3, free)), cap = 1 + draw(most);
      for (int i = 0; i < n; ++i) {
        const double x = 1e-3 * draw(1000);
        work.feed(x, heard), twin.feed(x, heard);
      }
      REQUIRE(allow(job, n, cap) == (in_block || cap == 1 ? Status::ok : Status::not_ready));
      twin.alone(n);  // meanwhile the caller has something else to do
    }
    switch (draw(5)) {
      case 0:
        finish(job);
        REQUIRE(job.done());
        REQUIRE(work.same(twin));
        heard = work.fed;
        break;
      case 1:
        break;
      case 2:
        REQUIRE(see_in(job, static_cast<std::uint64_t>(heard + draw(work.fed - heard + 1))) == Status::ok);
        break;
      default:
        heard += draw(work.fed - heard + 1);
        REQUIRE(work_until(job, static_cast<std::uint64_t>(heard)) == Status::ok);
        REQUIRE(work.out[heard % Work::kPlaces] == twin.out[heard % Work::kPlaces]);
    }
    REQUIRE(work.wrong == 0);
  }
  finish(job);
  REQUIRE((work.wrong == 0 && work.same(twin)));
  if (in_block) ex.end_block();
}

/// How many rounds a disturbed run has.
constexpr int kRounds = kTsan ? 200 : 2000;

/// An executor without threads: it keeps the last job that it was given, and the test plays its workers.
/// `inline_workers`: how many of them come inside run() already, one after the other, as with a host's own
/// pool that returns when its workers have left.
struct Keeper final : bdsm::rt::Executor {
  int inline_workers = 0;
  bool shut = false;  ///< it refuses every job, as a pool without an open block does
  int group[4] = {};  ///< the group of cores that each participant is on
  bdsm::rt::Job job;
  std::uint64_t jobs = 0;
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return 4; }
  [[nodiscard]] Status begin_block(std::uint64_t, int) noexcept BDSM_NONBLOCKING override {
    return Status::ok;
  }
  void end_block() noexcept BDSM_NONBLOCKING override {}
  [[nodiscard]] Status run(const bdsm::rt::Job& j, int) noexcept BDSM_NONBLOCKING override {
    if (shut) return Status::not_ready;
    job = j, ++jobs;
    for (int w = 0; w <= inline_workers; ++w) participant(w);
    return Status::ok;
  }
  void quiesce() noexcept override {}
  /// Participant w comes once.
  void participant(int w) const noexcept BDSM_NONBLOCKING {
    job.fn(bdsm::rt::JobCall{job.ctx, nullptr, jobs, job.fp_control, w, 4, job.kind, group[w]});
  }
};

/// Rounds of lists of given lengths, which only write down what runs when; and inside a unit the test does
/// what it likes. A round's result is behind its first list or, if it has a second row, behind that row's
/// first list.
struct Lists {
  std::vector<int> lengths;  ///< of every round's lists
  std::vector<int> aside;    ///< of those of its second row; none: it has no such row
  std::size_t from = 0;      ///< behind so many lists of the first row the second one begins
  /// b: a round begins; a digit: a unit; a comma behind each list. In the second row letters and semicolons.
  std::string log;
  std::function<void()> at_unit;         ///< called in each unit, after it is written down
  std::size_t open = 0, open_aside = 0;  ///< the open lists' places in lengths and in aside
  std::vector<int> by;                   ///< the participants of the units in their order
  std::mutex writing;                    ///< of these two, if several threads are at it

  /// As a job's spec, for four participants.
  ListSpec spec() {
    ListSpec s;
    s.ctx = this;
    s.begin = [](void* c, int) noexcept BDSM_NONBLOCKING { return static_cast<Lists*>(c)->begin(); };
    s.next = [](void* c, int) noexcept BDSM_NONBLOCKING { return static_cast<Lists*>(c)->next(); };
    s.unit = [](void* c, int u, int p) noexcept BDSM_NONBLOCKING { static_cast<Lists*>(c)->unit('0', u, p); };
    s.next_beside = [](void* c, int) noexcept BDSM_NONBLOCKING {
      return static_cast<Lists*>(c)->next_beside();
    };
    s.unit_beside = [](void* c, int u, int p) noexcept BDSM_NONBLOCKING {
      static_cast<Lists*>(c)->unit('A', u, p);
    };
    s.max_participants = 4;
    return s;
  }
  /// What is written down so far.
  std::string so_far() {
    const std::lock_guard<std::mutex> alone(writing);
    return log;
  }

 private:
  BDSM_POOLS_ESCAPE_BEGIN  // plays the caller and other workers, and may allocate: no audio thread is here
      void write(char c) noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    const std::lock_guard<std::mutex> alone(writing);
    log += c;
  }
  NextList begin() noexcept BDSM_NONBLOCKING {
    write('b');
    open = open_aside = 0;
    return step();
  }
  NextList next() noexcept BDSM_NONBLOCKING {
    write(',');
    ++open;
    return step();
  }
  /// The first row's next list, and with it the second row, if this is where it begins.
  NextList step() const noexcept BDSM_NONBLOCKING {
    return {.units = open < lengths.size() ? lengths[open] : 0,
            .result = open == 1 && aside.empty(),
            .beside = open == from && !aside.empty() ? aside[0] : 0};
  }
  NextList next_beside() noexcept BDSM_NONBLOCKING {
    write(';');
    ++open_aside;
    return {.units = open_aside < aside.size() ? aside[open_aside] : 0, .result = open_aside == 1};
  }
  void unit(char first, int u, int participant) noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    {
      const std::lock_guard<std::mutex> alone(writing);
      log += static_cast<char>(first + u % 10);
      by.push_back(participant);
    }
    if (at_unit) at_unit();
  }
  BDSM_POOLS_ESCAPE_END
};

}  // namespace

// ===========================================================================================================
// The same numbers, whoever comes
// ===========================================================================================================

// Claim: for 1 to max_spin_p() participants (never more than cores, for they spin) every unit and every step
// of every round runs once and in its order, and the numbers are those of one thread. Method: rounds of 0 to
// 5 lists of 1 to 12 units, most of them with a second row of 1 to 5 lists, on the tests' pool with every
// disturbance on.
TEST_CASE("list job: the numbers of one thread, with workers that come and go", "[list_job][tsan]") {
  for (int p = 1; p <= bdsmtest::pool::max_spin_p(); ++p) {
    for (const unsigned seed : {1U, 2U}) {
      CAPTURE(p, seed);
      TestPool<HookedSpinWait> ex(
          {.workers = p - 1,
           .controls = bdsmtest::pool::all_controls(seed + 10U * static_cast<unsigned>(p))});
      against_alone<HookedSpinWait>(ex, seed, kRounds);
    }
  }
}

// Claim: the same with waits that put a thread to sleep, also with more threads than cores: no wake is lost.
TEST_CASE("list job: the same with waits that park", "[list_job][tsan]") {
  for (const int p : {2, 4, 8, 12}) {
    if (kTsan && p > 4) break;
    CAPTURE(p);
    TestPool<HookedParkWait> ex(
        {.workers = p - 1, .controls = bdsmtest::pool::all_controls(30U + static_cast<unsigned>(p))});
    against_alone<HookedParkWait>(ex, 3, kRounds / 2);
  }
}

// Claim: a worker that was called for one round and wakes up in a later one takes nothing that is not to be
// taken. Method: every other call holds the worker before its first unit until the next rounds are out.
TEST_CASE("list job: a straggler does no harm", "[list_job][tsan]") {
  Controls c;
  c.seed = 5;
  c.straggle = 0.5;
  TestPool<HookedSpinWait> ex({.workers = std::min(3, bdsmtest::pool::max_spin_p() - 1), .controls = c});
  against_alone<HookedSpinWait>(ex, 4, kRounds);
  ex.quiesce();
  std::uint64_t held = 0;
  for (int w = 1; w < ex.max_participants(); ++w) held += ex.counts(w).straggles;
  CHECK(held > 0);
}

// ===========================================================================================================
// In chosen orders
// ===========================================================================================================

/// What the orders of a small job were.
struct Seen {
  std::uint64_t orders = 0;  ///< the orders gone through
  std::uint64_t units = 0;   ///< the units that workers ran in them
};

/// `buffers` buffers of a round each, in every order with at most `most_taken` turns taken: at each the
/// caller allows the round and works until its result is there, and at the end it waits for the rest. Every
/// order must leave the numbers of one thread. Seed `seed`, at most `lists` lists of `units` units in each of
/// `rows` rows.
Seen every_order(int participants, unsigned seed, int rows, int lists, int units, int buffers,
                 int most_taken) {
  Work twin(seed, lists, units, rows);
  std::vector<double> want;
  for (int b = 1; b <= buffers; ++b) {
    twin.feed(0.1 * b, b - 1), twin.alone(1);
    want.push_back(twin.out[b % Work::kPlaces]);
  }
  REQUIRE((rows == 1 ? twin.with_two == 0 : twin.with_two > 0));
  EveryOrder order(most_taken);
  TurnPool pool(participants, order);
  std::uint64_t wrong = 0;
  do {
    Work work(seed, lists, units, rows);
    ListJob job;
    REQUIRE((job.init(work.spec(participants)) == Status::ok && job.bind<TurnWait>(pool) == Status::ok));
    REQUIRE(pool.begin_block(1, participants) == Status::ok);
    for (int b = 1; b <= buffers; ++b) {
      work.feed(0.1 * b, b - 1);
      REQUIRE(allow(job, 1, participants) == Status::ok);
      REQUIRE(work_until(job, static_cast<std::uint64_t>(b)) == Status::ok);
      wrong += work.out[b % Work::kPlaces] == want[at(b - 1)] ? 0 : 1;
    }
    finish(job);
    wrong += work.wrong == 0 && work.same(twin) ? 0 : 1;
    pool.end_block();
  } while (order.next());  // the job goes first, and waits for its workers
  CHECK(wrong == 0);
  CHECK_FALSE(order.broken());
  Seen seen{order.orders(), 0};
  for (int p = 1; p < participants; ++p) seen.units += pool.units(p);
  std::printf(
      "[list job] every order: P = %d, seed %u, rows %d, lists <= %d, units <= %d, %d buffers, at most %d "
      "taken: %llu orders, %llu units on workers\n",
      participants, seed, rows, lists, units, buffers, most_taken,
      static_cast<unsigned long long>(seen.orders), static_cast<unsigned long long>(seen.units));
  return seen;
}

// Claim: small jobs give the numbers of one thread in every order in which the turn is taken a few times,
// whatever the moments, and whoever stays away: no round is lost, and none played twice, when one thread ends
// a round while the caller allows the next, or comes back to the token when the others have played on; nor
// when two threads end the two rows of a round, whichever is first, or one of them opens the second row while
// the other ends the first.
TEST_CASE("list job: small jobs in every order", "[list_job][turns]") {
  const int less = kTsan ? 1 : 0;
  std::uint64_t units = 0;
  for (const unsigned seed : {1U, 2U, 3U}) {
    units += every_order(2, seed, 1, 2, 1, 3, 5 - 2 * less).units;
    units += every_order(3, seed, 1, 2, 2, 2, 3 - less).units;
    units += every_order(2, seed, 2, 2, 1, 2, 4 - less).units;
    units += every_order(3, seed, 2, 2, 1, 2, 3 - less).units;
  }
  units += every_order(2, 1, 1, 1, 1, 3, 7 - 2 * less).units;
  CHECK(units > 0);
}

// Claim: the same over many rounds in orders drawn from seeds, with up to six participants on however few
// cores.
TEST_CASE("list job: many rounds in drawn orders", "[list_job][turns]") {
  const int seeds = bdsmtest::pool::env_int("BDSM_TURNS_SEEDS", kTsan ? 2 : 10);
  std::uint64_t units = 0;
  for (const int p : {2, 3, 4, 6}) {
    for (int seed = 1; seed <= seeds; ++seed) {
      CAPTURE(p, seed);
      TurnPool pool(p, std::make_unique<SeededOrder>(static_cast<std::uint64_t>(seed * 100 + p)));
      against_alone<TurnWait>(pool, static_cast<unsigned>(seed), 60);
      for (int w = 1; w < p; ++w) units += pool.units(w);
    }
  }
  CHECK(units > 0);
}

// ===========================================================================================================
// Who does what, and for how long
// ===========================================================================================================

// Claim: the caller does every round alone if there is no worker, or none is allowed to come, or the pool has
// no block open; and the workers do all of it if the caller gives them the time.
TEST_CASE("list job: all of it by the workers, or all of it by the caller", "[list_job][tsan]") {
  Work work(6), twin(6);
  ListJob job;
  REQUIRE(job.init(work.spec(3)) == Status::ok);
  bdsmtest::Watchdog dog("list job, all by one side", [](std::FILE*) {});
  const auto round = [&](int cap, bool wait) {
    dog.tick();
    work.feed(0.5, work.fed), twin.feed(0.5, twin.fed), twin.alone(1);
    const Status s = job.allow(1, cap);
    while (wait && !job.done()) std::this_thread::yield();
    job.finish();
    CHECK((work.wrong == 0 && work.same(twin)));
    return s;
  };
  for (int i = 0; i < 20; ++i) CHECK(round(3, false) == Status::ok);
  TestPool<HookedSpinWait> ex({.workers = std::min(2, bdsmtest::pool::max_spin_p() - 1)});
  REQUIRE(job.bind<HookedSpinWait>(ex) == Status::ok);
  CHECK(round(std::min(2, ex.max_participants()), false) ==
        (ex.max_participants() > 1 ? Status::not_ready : Status::ok));
  REQUIRE(ex.begin_block(1, ex.max_participants()) == Status::ok);
  for (int i = 0; i < 20; ++i) {
    CHECK(round(1, false) == Status::ok);
    if (ex.max_participants() > 1) CHECK(round(ex.max_participants(), true) == Status::ok);
  }
  ex.end_block();
  // Rounds under way when the executor goes: they are finished first, and the numbers go on.
  REQUIRE(ex.begin_block(2, ex.max_participants()) == Status::ok);
  for (int i = 0; i < 3; ++i) work.feed(0.1, work.fed - i), twin.feed(0.1, twin.fed - i);
  twin.alone(3);
  CHECK(job.allow(3, ex.max_participants()) == Status::ok);
  job.unbind();
  CHECK((job.done() && work.wrong == 0 && work.same(twin)));
  ex.end_block();
  CHECK(round(2, false) == Status::ok);
  CHECK(job.allowed() == static_cast<std::uint64_t>(work.fed));
}

// Claim: a round goes on from list to list with whoever is there; the caller leaves at the round's result,
// the workers do the rest, and go on with the next round if it is allowed. A worker leaves when the rounds
// are done that were allowed when it came, whatever has been allowed meanwhile; one that is called for a
// round which is over does nothing. Method: an executor without threads, whose workers the test plays.
TEST_CASE("list job: how long everybody stays", "[list_job]") {
  Keeper keeper;
  Lists w;
  w.lengths = {2, 3};
  ListJob job;
  REQUIRE((job.init(w.spec()) == Status::ok && job.bind<bdsm::rt::SpinWait>(keeper) == Status::ok));
  bdsmtest::Watchdog dog("list job, how long everybody stays", [](std::FILE*) {});
  REQUIRE(job.allow(1, 2) == Status::ok);
  CHECK((w.log == "b" && !job.has_result(1)));  // begun, and nobody has come yet
  REQUIRE(job.work_until(1) == Status::ok);
  CHECK((w.log == "b01," && job.has_result(1) && !job.done()));
  keeper.participant(1);
  CHECK((w.log == "b01,012," && job.done()));
  keeper.participant(1);
  CHECK(w.log == "b01,012,");
  CHECK((job.work_until(1) == Status::ok && w.log.size() == 8));
  // Two rounds at once: the worker goes over to the second by itself.
  w.log.clear(), w.by.clear();
  REQUIRE(job.allow(2, 2) == Status::ok);
  keeper.participant(3);
  CHECK((w.log == "b01,012,b01,012," && job.done()));
  CHECK(w.by == std::vector<int>(10, 3));
  // A round that is allowed while the worker is in the last one is begun, for nobody else would; but the
  // worker leaves.
  w.log.clear();
  bool allowed = false;
  w.at_unit = [&] {
    if (w.log.size() == 7 && !allowed) allowed = job.allow(1, 2) == Status::ok;
  };
  REQUIRE(job.allow(1, 2) == Status::ok);
  keeper.participant(1);
  CHECK((allowed && w.log == "b01,012,b" && job.allowed() == 5 && !job.done()));
  keeper.participant(1);
  CHECK((w.log == "b01,012,b01,012," && job.done()));
}

/// Waits that spin, and send every worker away as soon as it has taken one unit.
struct Impatient : bdsm::rt::SpinWait {
  using SpinWait::SpinWait;
  int claims = 0;  ///< asked for so far
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& /*at*/) noexcept {
    return ++claims > 1 ? bdsm::rt::ClaimAdvice::leave : bdsm::rt::ClaimAdvice::claim;
  }
};
static_assert(bdsm::rt::WaitPolicy<Impatient>);

// Claim: a worker that has done units which the list still waits for does not go, whatever its policy says;
// else the list would never end. Without any it goes at once, and the caller, who cannot be sent away, does
// the rest.
TEST_CASE("list job: nobody goes with units that it has not reported", "[list_job]") {
  Keeper keeper;
  Lists w;
  w.lengths = {3, 2};
  ListJob job;
  REQUIRE((job.init(w.spec()) == Status::ok && job.bind<Impatient>(keeper) == Status::ok));
  bdsmtest::Watchdog dog("list job, units not reported", [](std::FILE*) {});
  REQUIRE(job.allow(1, 2) == Status::ok);
  keeper.participant(1);
  CHECK((w.log == "b012," && w.by == std::vector<int>{1, 1, 1}));
  job.finish();
  CHECK((w.log == "b012,01," && w.by == std::vector<int>{1, 1, 1, 0, 0}));
}

/// Waits that spin, and send every worker away as soon as it has come, but never the caller.
struct Passing : bdsm::rt::SpinWait {
  using SpinWait::SpinWait;
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) const noexcept {
    return at.participant == 0 ? bdsm::rt::ClaimAdvice::claim : bdsm::rt::ClaimAdvice::leave;
  }
};
static_assert(bdsm::rt::WaitPolicy<Passing>);

// Claim: a caller that sees its workers in does units until as many have come as it has called, and leaves
// then, in the middle of a list. If they do not all come it leaves when the round is over, and the next one
// is there for whoever comes later. If nobody was called, or the executor has refused to, or all have come,
// it does nothing. Method: an executor without threads; the workers come while the caller is in a unit, and
// go at once.
TEST_CASE("list job: the caller sees the workers in", "[list_job]") {
  Keeper keeper;
  Lists w;
  w.lengths = {4, 3};
  ListJob job;
  REQUIRE((job.init(w.spec()) == Status::ok && job.bind<Passing>(keeper) == Status::ok));
  bdsmtest::Watchdog dog("list job, the caller sees the workers in", [](std::FILE*) {});
  // Two are called, and come in the caller's second and third unit.
  w.at_unit = [&] {
    if (w.log.size() == 3) keeper.participant(1);
    if (w.log.size() == 4) keeper.participant(2);
  };
  REQUIRE((job.allow(1, 3) == Status::ok && see_in(job, 1) == Status::ok));
  CHECK(w.log == "b012");
  CHECK((see_in(job, 1) == Status::ok && w.log == "b012"));  // they are here
  job.finish();
  CHECK(w.log == "b0123,012,");
  // One of the two comes; and two rounds are allowed, of which the caller does the first.
  w.log.clear();
  w.at_unit = [&] {
    if (w.log.size() == 3) keeper.participant(1);
  };
  REQUIRE((job.allow(2, 3) == Status::ok && see_in(job, 2) == Status::ok));
  CHECK((w.log == "b0123,012,b" && !job.done()));
  // Whoever comes too late for that call does not count for the next one.
  keeper.participant(2);
  w.log.clear(), w.at_unit = nullptr;
  REQUIRE((job.allow(1, 2) == Status::ok && see_in(job, 3) == Status::ok));
  CHECK(w.log == "0123,012,b");
  // Nobody is called.
  w.log.clear();
  REQUIRE((job.allow(1, 1) == Status::ok && see_in(job, 5) == Status::ok));
  CHECK(w.log.empty());
  job.finish();
  CHECK((w.log == "0123,012,b0123,012," && job.done()));
  // Two are called, but the executor lets nobody in.
  w.log.clear(), keeper.shut = true;
  REQUIRE((job.allow(1, 3) == Status::not_ready && see_in(job, 6) == Status::ok));
  CHECK(w.log == "b");
  job.finish();
  CHECK((w.log == "b0123,012," && job.done()));
}

/// Waits that spin; but whoever waits for work gives up after a thousand looks, and is to go.
struct HasPatience : bdsm::rt::SpinWait {
  using SpinWait::SpinWait;
  bool over = false;  ///< it has given up
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& /*at*/) const noexcept {
    return over ? bdsm::rt::ClaimAdvice::leave : bdsm::rt::ClaimAdvice::claim;
  }
  template <class Done>
  void wait_for(const bdsm::rt::SwitchPoint& at, Done&& done,
                bdsm::rt::Progress& progress) noexcept BDSM_NONBLOCKING {
    if (at.what != bdsm::rt::Switch::wait_work) return SpinWait::wait_for(at, done, progress);
    for (int looks = 0; looks < 1000; ++looks) {
      if (done()) return;
      relax();
    }
    over = true;
  }
};
static_assert(bdsm::rt::WaitPolicy<HasPatience>);

// Claim: a worker that its policy sends home while it waits leaves in the middle of a round, and nobody
// misses it: the others do what is left. Called again it takes part again. Method: two lists; the first has
// a unit for each of two threads, and the caller holds its own until the worker has gone, for which it would
// wait for ever if the worker stayed.
TEST_CASE("list job: a worker that has waited in vain goes home", "[list_job]") {
  struct Hold {
    int list = 0;
    std::atomic<int> taken{0};      ///< units of the round's first list that a thread has begun
    std::atomic<bool> gone{false};  ///< the worker has left the job
    int second[2] = {};             ///< units of the second list that each participant has done
  } w;
  ListSpec s;
  s.ctx = &w;
  s.max_participants = 2;
  s.begin = [](void* c, int) noexcept BDSM_NONBLOCKING {
    Hold& h = *static_cast<Hold*>(c);
    h.list = 0, h.taken = 0;
    return NextList{2, false};
  };
  s.next = [](void* c, int) noexcept BDSM_NONBLOCKING {
    return NextList{++static_cast<Hold*>(c)->list == 1 ? 5 : 0, false};
  };
  s.unit = [](void* c, int, int who) noexcept BDSM_NONBLOCKING {
    Hold& h = *static_cast<Hold*>(c);
    if (h.list == 1) {
      ++h.second[who];
      return;
    }
    ++h.taken;
    while (h.taken < 2) bdsm::rt::cpu_relax();  // the other thread has the other unit
    while (who == 0 && !h.gone) bdsm::rt::cpu_relax();
  };
  Keeper keeper;
  ListJob job;
  REQUIRE((job.init(s) == Status::ok && job.bind<HasPatience>(keeper) == Status::ok));
  bdsmtest::Watchdog dog("list job, a worker goes home", [](std::FILE*) {});
  for (int round = 0; round < 2; ++round) {  // in the second one the worker need not go
    w.second[0] = w.second[1] = 0;
    REQUIRE(job.allow(1, 2) == Status::ok);
    std::thread worker([&] {
      keeper.participant(1);
      w.gone = true;
    });
    job.finish();
    worker.join();
    CHECK((job.done() && w.list == 2 && w.taken == 2));
    CHECK(w.second[0] + w.second[1] == 5);
    if (round == 0) CHECK(w.second[1] == 0);
  }
}

// Claim: a caller that sees its workers in does not wait there for a thread that is stuck in a unit. When its
// policy sends it away it leaves, in the middle of the round; and when it needs the round's end it waits for
// that unit as long as it takes. Method: one list, with a unit for each of two threads, whose result is there
// from the beginning. The worker holds its unit until the caller has left, for which it would wait for ever
// if the caller stayed; and the second worker that is called never comes.
TEST_CASE("list job: the caller does not see workers in at any price", "[list_job]") {
  struct Hold {
    std::atomic<int> taken{0};      ///< units that a thread has begun
    std::atomic<bool> left{false};  ///< the caller has left the job
  } w;
  ListSpec s;
  s.ctx = &w;
  s.max_participants = 3;
  s.begin = [](void* c, int) noexcept BDSM_NONBLOCKING {
    static_cast<Hold*>(c)->taken = 0, static_cast<Hold*>(c)->left = false;
    return NextList{2, true};
  };
  s.next = [](void*, int) noexcept BDSM_NONBLOCKING { return NextList{0, false}; };
  s.unit = [](void* c, int, int who) noexcept BDSM_NONBLOCKING {
    Hold& h = *static_cast<Hold*>(c);
    ++h.taken;
    while (h.taken < 2) bdsm::rt::cpu_relax();  // the other thread has the other unit
    while (who != 0 && !h.left) bdsm::rt::cpu_relax();
  };
  Keeper keeper;
  ListJob job;
  REQUIRE((job.init(s) == Status::ok && job.bind<HasPatience>(keeper) == Status::ok));
  bdsmtest::Watchdog dog("list job, the caller leaves", [](std::FILE*) {});
  for (std::uint64_t round = 1; round <= 3; ++round) {
    REQUIRE(job.allow(1, 3) == Status::ok);
    std::thread worker([&keeper] { keeper.participant(1); });
    CHECK((job.has_result(round) && see_in(job, round) == Status::ok));
    CHECK((w.taken == 2 && !job.done()));
    w.left = true;
    job.finish();
    CHECK(job.done());
    worker.join();
  }
}

/// How often a thread has begun to wait, at wait_work and anywhere else.
struct Waits {
  std::atomic<int> work = 0, count = 0;
};
/// Waits that spin, and write down who waits where.
struct Noting : bdsm::rt::SpinWait {
  using SpinWait::SpinWait;
  inline static Waits caller, worker;
  template <class Done>
  void wait_for(const bdsm::rt::SwitchPoint& at, Done&& done,
                bdsm::rt::Progress& progress) noexcept BDSM_NONBLOCKING {
    Waits& who = at.participant == 0 ? caller : worker;
    ++(at.what == bdsm::rt::Switch::wait_work ? who.work : who.count);
    SpinWait::wait_for(at, done, progress);
  }
};
static_assert(bdsm::rt::WaitPolicy<Noting>);

// Claim: when nothing is left to take, a worker waits at wait_work; and so does the caller while it does no
// more than see its workers in. But the caller that needs a round's result or its end waits at wait_count,
// where a real-time pool sees how long it has to, and never sends it away (pools/timed_spin.hpp). Method: two
// lists of two units, one for each of two threads; in the first list the worker holds its unit until the
// caller has begun to wait for it, in the second one the caller holds its unit until the worker waits. A
// third participant is called and never comes, so that the caller has somebody to see in until the end.
TEST_CASE("list job: who waits where", "[list_job]") {
  struct Hold {
    int list = 0;
    std::atomic<int> taken{0};  ///< units of the open list that a thread has begun
  } w;
  ListSpec s;
  s.ctx = &w;
  s.max_participants = 3;
  s.begin = [](void* c, int) noexcept BDSM_NONBLOCKING {
    static_cast<Hold*>(c)->list = 0, static_cast<Hold*>(c)->taken = 0;
    return NextList{2, false};
  };
  s.next = [](void* c, int) noexcept BDSM_NONBLOCKING {
    Hold& h = *static_cast<Hold*>(c);
    h.taken = 0;
    return NextList{++h.list == 1 ? 2 : 0, false};
  };
  s.unit = [](void* c, int, int who) noexcept BDSM_NONBLOCKING {
    Hold& h = *static_cast<Hold*>(c);
    ++h.taken;
    while (h.taken < 2) bdsm::rt::cpu_relax();  // the other thread has the other unit
    if (h.list == 0 && who == 1)
      while (Noting::caller.work + Noting::caller.count == 0) bdsm::rt::cpu_relax();
    if (h.list == 1 && who == 0)
      while (Noting::worker.work + Noting::worker.count == 0) bdsm::rt::cpu_relax();
  };
  Keeper keeper;
  ListJob job;
  REQUIRE((job.init(s) == Status::ok && job.bind<Noting>(keeper) == Status::ok));
  bdsmtest::Watchdog dog("list job, who waits where", [](std::FILE*) {});
  for (int round = 1; round <= 3; ++round) {
    for (Waits* const n : {&Noting::caller, &Noting::worker}) n->work = 0, n->count = 0;
    REQUIRE(job.allow(1, 3) == Status::ok);
    std::thread worker([&keeper] { keeper.participant(1); });
    if (round == 1) job.finish();
    if (round == 2) CHECK(work_until(job, 2) == Status::ok);
    if (round == 3) CHECK(see_in(job, 3) == Status::ok);
    worker.join();
    CHECK((w.list == 2 && job.done()));
    CHECK((Noting::worker.work > 0 && Noting::worker.count == 0));
    if (round == 3)
      CHECK((Noting::caller.work > 0 && Noting::caller.count == 0));
    else
      CHECK((Noting::caller.count > 0 && Noting::caller.work == 0));
  }
}

// Claim: whoever is on the second group of cores takes a list's units from its end, whoever is on the first
// from its beginning, and so on by turns if there are more groups; but the first unit of all goes to whoever
// comes first. They meet where they meet, and each unit runs once. Method: an executor without threads. First
// one worker at a time; then a list of six on which the caller holds the first unit, a worker of the second
// group comes and has two from the end, and in the second of these another one of the first group comes and
// does what is left.
TEST_CASE("list job: two groups of cores work from the two ends", "[list_job]") {
  Keeper keeper;
  Lists w;
  w.lengths = {5};
  ListJob job;
  REQUIRE((job.init(w.spec()) == Status::ok && job.bind<HasPatience>(keeper) == Status::ok));
  bdsmtest::Watchdog dog("list job, two groups of cores", [](std::FILE*) {});
  for (int group = 0; group < 4; ++group) {
    CAPTURE(group);
    w.log.clear();
    keeper.group[1] = group;
    REQUIRE(job.allow(1, 2) == Status::ok);
    keeper.participant(1);
    CHECK((w.log == (group % 2 == 0 ? "b01234," : "b04321,") && job.done()));
  }
  // The caller's own group counts as well.
  w.log.clear();
  keeper.group[0] = 1;
  REQUIRE(job.allow(1, 2) == Status::ok);
  job.finish();
  CHECK(w.log == "b04321,");

  keeper.group[0] = 0, keeper.group[1] = 1, keeper.group[2] = 2;
  w.lengths = {6};
  w.log.clear(), w.by.clear();
  w.at_unit = [&] {
    if (w.log == "b0") keeper.participant(1);
    if (w.log == "b054") keeper.participant(2);
  };
  REQUIRE(job.allow(1, 3) == Status::ok);
  job.finish();
  CHECK((w.log == "b054123," && w.by == std::vector<int>{0, 1, 1, 2, 2, 2}));
}

// Claim: the caller and every third participant look into the second row first, the others into the first;
// who has nothing left in its own helps in the other. The round is over when both rows are, whichever ends
// last and wherever the second one begins, and either of them can have the result. Method: an executor
// without threads.
TEST_CASE("list job: who looks into which row", "[list_job]") {
  Keeper keeper;
  Lists w;
  w.lengths = {2, 1}, w.aside = {2, 1};
  ListJob job;
  REQUIRE((job.init(w.spec()) == Status::ok && job.bind<HasPatience>(keeper) == Status::ok));
  bdsmtest::Watchdog dog("list job, two rows", [](std::FILE*) {});
  const auto round = [&](std::size_t from, int worker) {
    w.log.clear(), w.from = from;
    REQUIRE(job.allow(1, 4) == Status::ok);
    worker == 0 ? job.finish() : keeper.participant(worker);
    CHECK(job.done());
    return w.log;
  };
  // 1. Everybody alone, the second row from the round's beginning on.
  CHECK((round(0, 0) == "bAB;A;01,0," && round(0, 3) == "bAB;A;01,0,"));
  CHECK((round(0, 1) == "b01,0,AB;A;" && round(0, 2) == "b01,0,AB;A;"));
  // 2. It begins behind the first list, or behind the last one, when the first row is over.
  CHECK((round(1, 0) == "b01,AB;A;0," && round(1, 1) == "b01,0,AB;A;"));
  CHECK((round(2, 0) == "b01,0,AB;A;" && round(2, 1) == "b01,0,AB;A;"));
  w.lengths = {0};  // there is no other
  CHECK((round(0, 0) == "bAB;A;" && round(0, 1) == "bAB;A;"));
  // 3. The caller leaves when the second row has the result; others do the rest.
  w.lengths = {2, 1}, w.from = 0;
  w.log.clear();
  REQUIRE((job.allow(1, 4) == Status::ok && job.work_until(job.allowed()) == Status::ok));
  CHECK((w.log == "bAB;" && job.has_result(job.allowed()) && !job.done()));
  keeper.participant(1);
  CHECK((w.log == "bAB;01,0,A;" && job.done()));
  // 4. A job without functions for it has no second row, whatever a step says; and there is no half of one.
  ListSpec s = w.spec();
  s.next_beside = nullptr;
  CHECK(job.init(s) == Status::invalid_argument);
  s.unit_beside = nullptr;
  REQUIRE((job.init(s) == Status::ok && job.bind<HasPatience>(keeper) == Status::ok));
  CHECK(round(0, 0) == "b01,0,");
  s.unit_beside = w.spec().unit_beside;
  CHECK(job.init(s) == Status::invalid_argument);
}

// Claim: whoever helps in the other row goes back as soon as its own has work again, and reports before it
// goes, although there is more to do where it is. Method: the caller on this thread and worker 3 on another,
// both at home in the second row. The caller has that row's only unit, so the worker goes to the first row.
// It is held in its first unit there until the caller has opened the second row's next list, of two units,
// and is in the first of these. The worker's next unit has to be the other one.
TEST_CASE("list job: whoever helps in the other row goes back", "[list_job][tsan]") {
  Keeper keeper;
  Lists w;
  w.lengths = {4}, w.aside = {1, 2};
  ListJob job;
  REQUIRE((job.init(w.spec()) == Status::ok && job.bind<bdsm::rt::SpinWait>(keeper) == Status::ok));
  bdsmtest::Watchdog dog("list job, back to its own row", [](std::FILE*) {});
  std::thread worker;
  const auto until = [&](const std::string& log) {
    while (!w.so_far().starts_with(log)) std::this_thread::yield();
  };
  w.at_unit = [&] {
    const std::string log = w.so_far();
    if (log == "bA") {
      worker = std::thread([&] { keeper.participant(3); });
      until("bA0");
    } else if (log == "bA0") {
      until("bA0;A");
    } else if (log == "bA0;A") {
      while (w.so_far() == "bA0;A") std::this_thread::yield();  // the worker's next unit, whichever it is
    }
  };
  REQUIRE(job.allow(1, 4) == Status::ok);
  job.finish();
  worker.join();
  CHECK((job.done() && w.log.starts_with("bA0;AB") && w.log.size() == std::string("bA;AB;0123,").size()));
}

// Claim: an executor may return from run() only when its workers have left: they find the round begun, do it,
// and go.
TEST_CASE("list job: a pool that comes back when its workers have left", "[list_job]") {
  Keeper keeper;
  keeper.inline_workers = 2;
  Lists w;
  w.lengths = {1, 1, 2};
  ListJob job;
  REQUIRE((job.init(w.spec()) == Status::ok && job.bind<bdsm::rt::SpinWait>(keeper) == Status::ok));
  bdsmtest::Watchdog dog("list job, workers inside run()", [](std::FILE*) {});
  REQUIRE(job.allow(2, 3) == Status::ok);
  CHECK((w.log == "b0,0,01,b0,0,01," && job.done()));
}

// Claim: a list may have as many units as the job says at the most: each of them runs once, whoever comes and
// from whichever end, and the next list is as long as it says, though every thread has added to the word in
// vain. If a step asks for more units than that, the list ends all the same, without those that are too many.
// Method: lists of that length and of one unit in turns; the second long one is asked for with one more.
TEST_CASE("list job: the longest list", "[list_job][tsan]") {
  static constexpr int kUnits = ListJob::kMaxUnits;
  struct Long {
    std::vector<int> ran = std::vector<int>(at(kUnits), 0);
    int list = 0;
    bool once = true;
    std::atomic<bool> beyond{false};  ///< a unit has run that is one too many
  } w;
  ListSpec s;
  s.ctx = &w;
  s.begin = [](void* c, int) noexcept BDSM_NONBLOCKING {
    static_cast<Long*>(c)->list = 0;
    return NextList{kUnits, false};
  };
  s.next = [](void* c, int) noexcept BDSM_NONBLOCKING {
    Long& l = *static_cast<Long*>(c);
    for (int& n : l.ran) l.once = l.once && n == (&n == l.ran.data() || l.list % 2 == 0 ? 1 : 0), n = 0;
    ++l.list;
    return NextList{l.list == 4 ? 0 : l.list % 2 == 1 ? 1 : kUnits + 1, false};
  };
  s.unit = [](void* c, int u, int) noexcept BDSM_NONBLOCKING {
    Long& l = *static_cast<Long*>(c);
    if (u < kUnits)
      ++l.ran[at(u)];
    else
      l.beyond = true;
  };
  s.max_participants = bdsmtest::pool::max_spin_p();
  TestPool<HookedSpinWait> ex({.workers = bdsmtest::pool::max_spin_p() - 1});
  ListJob job;
  REQUIRE((job.init(s) == Status::ok && job.bind<HookedSpinWait>(ex) == Status::ok));
  bdsmtest::Watchdog dog("list job, the longest list", [&ex](std::FILE* f) { ex.dump(f); });
  REQUIRE(ex.begin_block(1, ex.max_participants()) == Status::ok);
  for (int r = 0; r < (kTsan ? 1 : 3); ++r) {
    dog.tick();
    REQUIRE(job.allow(1, ex.max_participants()) == Status::ok);
    job.finish();
    REQUIRE((w.once && w.list == 4 && !w.beyond));
  }
  ex.end_block();
}

// Claim (job.hpp's rule R9): every unit and every step runs under the floating-point control that the caller
// had when it allowed the round, on the workers and on the caller itself, also if it asks for the result
// under another one; and each thread has its own back afterwards. Method: numbers near the smallest double,
// which a guard flushes to zero; rounds are allowed under one, and finished outside of it, by the worker, by
// the caller, or by both; then a round without the guard, while the last one may still be under way. The
// control: the same rounds without the guard give other numbers.
TEST_CASE("list job: a round's floating-point control on every thread", "[list_job]") {
  constexpr double kSmall = 3e-307;
  if (bdsmtest::pool::max_spin_p() >= 2) {
    const bdsm::DenormalGuard guard;
    TestPool<HookedSpinWait> ex({.workers = 1});
    against_alone<HookedSpinWait>(ex, 9, 300, kSmall);
  }
  for (const int workers : {0, std::min(1, bdsmtest::pool::max_spin_p() - 1)}) {
    CAPTURE(workers);
    TestPool<HookedSpinWait> ex({.workers = workers});
    Work work(9), twin(9), other(9);
    work.small = twin.small = other.small = kSmall;
    ListJob job;
    REQUIRE((job.init(work.spec(2)) == Status::ok && job.bind<HookedSpinWait>(ex) == Status::ok));
    REQUIRE(ex.begin_block(1, ex.max_participants()) == Status::ok);
    bdsmtest::Watchdog dog("list job, floating-point control", [&ex](std::FILE* f) { ex.dump(f); });
    const std::uint64_t own = bdsm::rt::fp_control_copy();
    bool same = true, other_same = true;
    for (int r = 0; r < 300; ++r) {
      dog.tick();
      const double x = 1e-3 * (r * 37 % 1000);
      const int last = work.fed;
      work.feed(x, last), twin.feed(x, last), other.feed(x, last);
      const bool guarded = r % 5 != 4;
      if (guarded) {
        const bdsm::DenormalGuard guard;
        REQUIRE(job.allow(1, 1 + workers) == Status::ok);
        twin.alone(1);
      } else {
        REQUIRE(job.allow(1, 1 + workers) == Status::ok);
        twin.alone(1);
      }
      other.alone(1);
      while (workers > 0 && r % 2 == 0 && !job.done()) std::this_thread::yield();
      REQUIRE(job.work_until(job.allowed()) == Status::ok);
      REQUIRE(bdsm::rt::fp_control_copy() == own);
      same = same && work.out[work.fed % Work::kPlaces] == twin.out[twin.fed % Work::kPlaces];
      other_same = other_same && work.out[work.fed % Work::kPlaces] == other.out[other.fed % Work::kPlaces];
    }
    job.finish();
    ex.end_block();
    CHECK(work.same(twin));
    CHECK(same);
    CHECK_FALSE(other_same);
  }
}

// Claim: a spec with something missing or out of range is refused, and a job in the wrong state refuses what
// it cannot do and changes nothing.
TEST_CASE("list job: what it refuses", "[list_job]") {
  Work work(11);
  const auto refused = [&](auto&& change) {
    ListSpec s = work.spec(4);
    change(s);
    ListJob j;
    return j.init(s) == Status::invalid_argument && !j.ready() && j.allow(1, 1) == Status::not_ready;
  };
  CHECK(refused([](ListSpec& s) { s.begin = nullptr; }));
  CHECK(refused([](ListSpec& s) { s.next = nullptr; }));
  CHECK(refused([](ListSpec& s) { s.unit = nullptr; }));
  CHECK(refused([](ListSpec& s) { s.max_participants = 0; }));
  CHECK(refused([](ListSpec& s) { s.max_participants = ListJob::kMaxParticipants + 1; }));

  Keeper keeper;  // outlives the job
  ListJob j;
  bdsmtest::Watchdog dog("list job, what it refuses", [](std::FILE*) {});
  CHECK((j.allow(1, 1) == Status::not_ready && j.bind<bdsm::rt::SpinWait>(keeper) == Status::not_ready));
  CHECK((j.work_until(0) == Status::ok && j.work_until(1) == Status::invalid_argument));
  CHECK((j.work_until_joined(0) == Status::ok && j.work_until_joined(1) == Status::invalid_argument));
  j.finish(), j.unbind();  // nothing is under way: nothing
  REQUIRE((j.init(work.spec(4)) == Status::ok && j.ready() && j.done()));
  REQUIRE(j.bind<bdsm::rt::SpinWait>(keeper) == Status::ok);
  CHECK((j.allow(0, 1) == Status::invalid_argument && j.allow(-1, 1) == Status::invalid_argument));
  CHECK((j.allow(1, 0) == Status::invalid_argument && j.allow(1, 5) == Status::invalid_argument));
  CHECK((j.allowed() == 0 && keeper.jobs == 0 && work.done() == 0));
  // A job function that is handed another kind of job, or none, does nothing.
  work.feed(1.0, 0);
  REQUIRE(j.allow(1, 2) == Status::ok);
  keeper.job.fn(bdsm::rt::JobCall{&j, nullptr, 1, 0, 1, 2, bdsm::rt::JobKind::step});
  keeper.job.fn(bdsm::rt::JobCall{nullptr, nullptr, 1, 0, 1, 2, bdsm::rt::JobKind::ahead});
  j.finish();
  CHECK((j.done() && work.wrong == 0 && work.done() == 1));
  // From the beginning again, with an earlier job's rounds under way: they are finished first.
  work.feed(1.0, 1);
  REQUIRE(j.allow(1, 2) == Status::ok);
  Work fresh(12);
  REQUIRE(j.init(fresh.spec(2)) == Status::ok);
  CHECK((work.done() == 2 && j.allowed() == 0 && j.done() && !j.has_result(1)));
  fresh.feed(1.0, 0);
  REQUIRE((j.allow(1, 2) == Status::ok && j.work_until(1) == Status::ok));
  j.finish();
  CHECK((fresh.wrong == 0 && fresh.done() == 1));
}
