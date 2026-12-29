// -- Tests / all strings in the closed loop: a small piano on a board that is solved exactly ----------------
// OBJECT:    the tests of junctions/loop_strings.hpp without hammers: eleven strings of five keys, played
//            in blocks as the loop's contract has it, on the tests' own board (dense_board.hpp).
// INVARIANT: the reference is the same strings and the same board solved together in every sample. It
//            knows nothing of blocks, loops or lists (loop_rig.hpp, Stepped).
// ENFORCED:  by construction.
// SEE:       junctions/loop_strings.hpp (its overview says who is asked and which loop is closed);
//            loop_rig.hpp (the small piano, the reference, a block's order); test_loop_string.cpp (one
//            string by itself); test_loop_key.cpp (the same with hammers).
//
// What could go wrong, and which case would show it.
//
//   a row mixed up with another one, a list that     "on an exact board they are the strings solved
//   leaves somebody out, an event that comes a       sample by sample"
//   block late, a word that does not hold any more
//   a unit that reads what another one writes        "whoever runs the units"
//   the wrong loop, the wrong ones asked             "which loop, and who is asked"
//   energy out of nothing when nobody is asked,      "nobody is asked"
//   a felt that hears of the bridge too late
//   what the bridge does not hear adding up while    "a long time with nobody asked"
//   strings ring
//   all strings changing their partials in one       "a pedal goes down"
//   block
//   something left over after clear()                "clear"
//   a piano made of nonsense; an allocation while    "refusals, memory, and nothing allocates"
//   playing

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>
#include <numeric>
#include <random>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/junctions/loop_string.hpp"
#include "bdsm/junctions/loop_strings.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/rt/arena.hpp"

#include "block_rig.hpp"
#include "dense_board.hpp"
#include "loop_rig.hpp"
#include "rt_probe.hpp"

namespace {

using namespace looprig;

// ===========================================================================================================
// The small piano, and what is played on it
// ===========================================================================================================

/// Five keys: the bass, where no move reaches a damper within a block, up to the treble, which has none.
/// `along`: they hold the board along themselves as well, in the bass each string for itself; one key does
/// not, as if the board had a row there that nobody uses. The two in the treble have no partial there.
const Keys& small_piano(bool along = false) {
  using enum Keys::Along;
  static const Keys two({{{33, 34}}, {{57, 58, 59}}, {{76, 77, 78}}, {{84}, 2, 5}, {{93, 94}, 0}});
  static const Keys three({{{33, 34}, 2, 0, false, each},
                           {{57, 58, 59}, 2, 0, false, one},
                           {{76, 77, 78}},
                           {{84}, 2, 5, false, one},
                           {{93, 94}, 0, 0, false, one}});
  return along ? three : two;
}

/// The share of its full strength with which each of the four dampers presses, block by block: a pedal
/// that is half down for a while; before, a key that is held and one that is let go slowly.
double share_of(int key, int block) {
  if (block < 20) return 1.0;
  if (block < 30) return key == 1 ? 0.0 : 1.0;                                  // the second key is held,
  if (block < 40) return key == 1 ? 0.1 * (block - 30) : key == 2 ? 0.0 : 1.0;  // let go; the third one held
  if (block < 48) return 1.0;                                                   // all at rest: a warning
  if (block < 52) return 1.0 - 0.25 * (block - 47);                             // the pedal goes down,
  if (block < 60) return 0.0;                                                   // stays there,
  if (block < 70) return 0.3 + 0.02 * key;                                      // comes half up,
  return key == 3 ? 0.0 : 1.0;  // and up; the fourth key is held
}
constexpr int kBlocks = 100;
/// What the pedal's control layer knows of it.
Lift lift_of(int block) {
  if (block < 40 || block >= 52) return Lift::none;
  return block < 43 ? Lift::coming : Lift::soon;
}

/// Tells the strings what holds in the block after `block`: before its finish or after it.
void tell(LoopStrings& strings, int block) {
  for (int k = 0; k < 4; ++k) strings.set_damper(k, share_of(k, block + 1));
}
/// And the reference what holds in this one: before its first sample.
void press(Stepped& stepped, int block) {
  for (int k = 0; k < 4; ++k) stepped.share[at(k)] = share_of(k, block);
}

}  // namespace

// ===========================================================================================================
// Against the reference
// ===========================================================================================================

// Claim: with all asked, the strings on an exact board are the strings that are solved with it in every
// sample: their rows' moves, their forces, and at the end their motions and their energy. Method: 100
// blocks of eleven struck strings, their dampers as share_of() has them; now they are told before the
// block's finish, now after it. Once on a board with two directions, and once with three, which some of
// them hold along themselves; a row there that nobody holds gets no force.
TEST_CASE("loop strings: on an exact board they are the strings solved sample by sample", "[loop][strings]") {
  const bool along = GENERATE(false, true);
  CAPTURE(along);
  const Keys& keys = small_piano(along);
  const std::vector<Motion> start = struck(keys, 31);
  Loop loop(keys);
  Stepped stepped(keys, start);
  loop.start(start);
  double most_d = 0.0, most_e = 0.0, off_d = 0.0, off_e = 0.0;
  int most_asks = 0, asked = 0, down = 0;
  LoopStrings::Census seen;
  for (int k = 0; k < kBlocks; ++k) {
    loop.play();
    most_asks = std::max(most_asks, loop.asks);
    asked += loop.strings.irregular() > 0;
    down += loop.strings.choose_loop() == LoopDampers::down;
    press(stepped, k);
    for (int m = 0; m < kB; ++m) {
      stepped.sample();
      for (int r = 0; r < stepped.n; ++r) {
        most_d = std::max(most_d, std::fabs(stepped.d[at(r)]));
        most_e = std::max(most_e, std::fabs(stepped.e[at(r)]));
        off_d = std::max(off_d, std::fabs(loop.board.moves()[at(r, m)] - stepped.d[at(r)]));
        off_e = std::max(off_e, std::fabs(loop.board.forces()[at(r, m)] - stepped.e[at(r)]));
      }
    }
    loop.strings.expect_dampers(lift_of(k));
    if (k % 3 != 0) tell(loop.strings, k);
    loop.finish();
    const LoopStrings::Census c = loop.strings.census();
    CHECK(c.asleep + c.free + c.pressed + c.own == keys.strings());
    seen.free = std::max(seen.free, c.free);
    seen.pressed = std::max(seen.pressed, c.pressed);
    seen.own = std::max(seen.own, c.own);
    if (k % 3 == 0) tell(loop.strings, k);
  }
  CHECK(off_d < 1e-11 * most_d);
  CHECK(off_e < 1e-11 * most_e);
  CHECK(std::fabs(loop.energy() - stepped.energy()) < 1e-11 * stepped.energy());
  const double off_state = motions_apart(loop.strings, stepped);
  CHECK(off_state < 1e-10);
  CHECK(loop.strings.rows() == LoopRows{keys.strings(), along ? 3 : 2});
  for (int s = 0; along && s < keys.strings(); ++s) {
    const double* const e = loop.board.forces() + at(loop.strings.rows().row(s, 2), 0);
    const bool still = std::all_of(e, e + kB, [](double x) { return x == 0.0; });
    CHECK(still == (loop.strings.along(s) == nullptr));
  }
  // All ways were gone.
  CHECK((seen.free >= 9 && seen.pressed >= 9 && seen.own >= 8));
  CHECK(asked == 10 + 10 + 3 + 10 + 30);  // held, let go, the pedal's way down, half up, held
  CHECK(down == 48 + 30);
  std::printf(
      "[loop] a small piano in the loop%s: moves off by %.1e, forces by %.1e, motions by %.1e; asked %d "
      "times at the most\n",
      along ? ", along as well" : "", off_d / most_d, off_e / most_e, off_state, most_asks);
}

// Claim: if nobody is asked, no energy comes from nowhere for that, and what is left out is small. Method:
// the same playing beside the reference. By the way: energy_at_most() is never below what the strings hold,
// and it stops as soon as it has enough.
TEST_CASE("loop strings: nobody is asked", "[loop][strings]") {
  const Keys& keys = small_piano(GENERATE(false, true));
  const std::vector<Motion> start = struck(keys, 32);
  Loop loop(keys);
  Stepped stepped(keys, start);
  loop.strings.ask(Asks::struck);
  loop.start(start);
  double all = 0.0, off = 0.0, before = 1e300, grown = 0.0, most = 0.0;
  for (int k = 0; k < kBlocks; ++k) {
    loop.play(1);
    CHECK((loop.asks == 0 && loop.strings.irregular() == 0));
    press(stepped, k);
    for (int m = 0; m < kB; ++m) {
      stepped.sample();
      for (int r = 0; r < stepped.n; ++r) {
        all += stepped.d[at(r)] * stepped.d[at(r)];
        off += std::pow(loop.board.moves()[at(r, m)] - stepped.d[at(r)], 2);
      }
    }
    loop.strings.expect_dampers(lift_of(k));
    tell(loop.strings, k);
    loop.finish();
    const double now = loop.energy();
    grown = std::max(grown, now / before - 1.0);
    before = now;
    const double holds = loop.strings.energy();
    const double at_most = loop.strings.energy_at_most(std::numeric_limits<double>::infinity());
    CHECK(at_most > holds * (1.0 - 1e-12));
    most = std::max(most, at_most / holds);
    // It may stop early, but never below what was asked for: then the piano would sleep while it sounds.
    for (const double share : {1e-3, 0.3, 0.6, 0.9, 0.999}) {
      const double early = loop.strings.energy_at_most(share * at_most);
      CHECK((early > share * at_most && early <= at_most));
    }
    CHECK(loop.strings.energy_at_most(1e-3 * at_most) < at_most);
    CHECK(loop.strings.energy_at_most(at_most) == at_most);
  }
  CHECK(grown < 1e-12);
  CHECK(std::sqrt(off / all) < 0.05);
  CHECK(most < 4.0);
  std::printf(
      "[loop] nobody asked: the moves are off by %.1e in the mean of squares; the strings say at most %.2f "
      "times what they hold\n",
      std::sqrt(off / all), most);
}

// Claim: what the bridge does not hear when nobody is asked adds up to nothing while strings ring for a long
// time: each of them holds as much at the end as if everybody had been asked until nobody had anything new
// to say, to a ten thousandth. Method: the same motions by both rules for a second, in which one key is held
// among damped ones, or in which a felt barely lies on every string.
TEST_CASE("loop strings: a long time with nobody asked", "[loop][strings]") {
  const Keys& keys = small_piano();
  const std::vector<Motion> start = struck(keys, 38);
  constexpr double kBarely = 0.01;  // of a damper's full strength
  for (const bool held : {true, false}) {
    std::array<std::vector<double>, 2> holds;  // [everybody asked][string]
    for (const Asks who : {Asks::struck, Asks::all}) {
      Loop loop(keys);
      loop.strings.ask(who);
      loop.start(start);
      int asked = 0;
      for (int k = 0; k < 1500; ++k) {
        for (int key = 0; key < 4; ++key)
          loop.strings.set_damper(key, !held ? kBarely : key == 2 ? 0.0 : 1.0);
        loop.play();
        asked += loop.asks;
        loop.finish();
      }
      CHECK((asked > 0) == (who == Asks::all));
      for (int s = 0; s < keys.strings(); ++s)
        holds[who == Asks::all ? 1 : 0].push_back(loop.strings.string(s).energy(0) +
                                                  loop.strings.string(s).energy(1));
    }
    double most = 0.0;
    for (std::size_t s = 0; s < holds[0].size(); ++s)
      most = std::max(most, std::fabs(holds[0][s] / holds[1][s] - 1.0));
    CHECK(most < 1e-4);
    std::printf("[loop] a second with nobody asked, %s: what a string holds is off by %.1e at the most\n",
                held ? "a key held among damped ones" : "a felt barely on every string", most);
  }
}

// ===========================================================================================================
// The lists
// ===========================================================================================================

// Claim: the order of the units leaves every bit as it is. Method: the same playing twice, once with the
// units of every list of the strings shuffled.
TEST_CASE("loop strings: whoever runs the units", "[loop][strings]") {
  const Keys& keys = small_piano(GENERATE(false, true));
  const std::vector<Motion> start = struck(keys, 33);
  Loop a(keys), b(keys);
  b.shuffled = true;
  int differ = 0;
  for (Loop* x : {&a, &b}) x->start(start);
  for (int k = 0; k < kBlocks; ++k) {
    for (Loop* x : {&a, &b}) x->play(2);
    differ += !std::equal(a.board.moves(), a.board.moves() + a.strings.rows().numbers(), b.board.moves());
    for (Loop* x : {&a, &b}) {
      x->strings.expect_dampers(lift_of(k));
      tell(x->strings, k);
      x->finish();
    }
    differ +=
        !std::equal(a.strings.pulls(), a.strings.pulls() + a.strings.rows().numbers(), b.strings.pulls());
  }
  CHECK(differ == 0);
  CHECK_FALSE(a.energy() != b.energy());
}

// Claim: which loop is chosen, and who is asked, are as the overview of loop_strings.hpp says. Method:
// shares set by hand, and the lists that come of them.
TEST_CASE("loop strings: which loop, and who is asked", "[loop][strings]") {
  Loop loop(small_piano());
  LoopStrings& s = loop.strings;
  const auto rows = [&](std::array<double, 5> shares, Asks who) {
    s.ask(who);
    for (int k = 0; k < 5; ++k) s.set_damper(k, shares[at(k)]);
    s.use_loop(s.choose_loop());
    (void)s.begin(LoopPhase::pulls);
    std::vector<int> list(s.irregular_rows(), s.irregular_rows() + s.irregular());
    return list;
  };
  std::array<int, bdsm::kLoopKeyRows> row{};
  CHECK(s.rows_of(0, row.data()) == 4);
  CHECK((row[0] == 0 && row[1] == 11 && row[2] == 1 && row[3] == 12));
  CHECK(s.rows_of(1, row.data()) == 6);
  CHECK((row[0] == 2 && row[5] == 11 + 4));

  // 1. At rest, and all up: nobody.
  CHECK(rows({1, 1, 1, 1, 1}, Asks::all).empty());
  CHECK(s.choose_loop() == LoopDampers::down);
  CHECK(rows({0, 0, 0, 0, 0}, Asks::all).empty());
  CHECK(s.choose_loop() == LoopDampers::up);
  // 2. One still rests: that is "down", and the others are irregular.
  CHECK(rows({0, 0.5, 0, 1, 0}, Asks::all).size() == 2 * (2 + 3 + 3));
  CHECK(s.choose_loop() == LoopDampers::down);
  CHECK(rows({0, 1, 1, 1, 0}, Asks::all) == std::vector<int>{0, 11, 1, 12});
  // 3. None rests and some press: "up".
  CHECK(rows({0, 0.5, 0, 0.99, 0}, Asks::all).size() == 2 * (3 + 1));
  CHECK(s.choose_loop() == LoopDampers::up);
  // 4. By the other rule nobody is asked, for no key here has a hammer.
  CHECK(rows({0, 0.5, 0, 1, 0}, Asks::struck).empty());
  CHECK(rows({0, 0.5, 0, 0.99, 0}, Asks::struck).empty());
  // 5. The stretches of the units.
  (void)rows({0, 0, 0, 0.5, 0}, Asks::all);
  CHECK(s.begin(LoopPhase::deviation) == 1);
  (void)rows({0.5, 0.5, 0.5, 0.5, 0}, Asks::all);
  REQUIRE(s.irregular() == 18);
  CHECK(s.begin(LoopPhase::deviation) == 2);
  int first = 0, count = 0;
  s.rows_of_unit(0, first, count);
  CHECK((first == 0 && count == 16));
  s.rows_of_unit(1, first, count);
  CHECK((first == 16 && count == 2));
}

// Claim: when a pedal goes down with a warning, and when it has come up, the strings change their
// partials a few at a time: no block has much more of this work than an even share, and none is left at
// the end. Method: the first strings of all 88 keys; the work is the square of the number of partials,
// for every string whose form changes.
TEST_CASE("loop strings: a pedal goes down", "[loop][strings]") {
  std::vector<Keys::Key> all;
  for (int note = 21; note <= 108; ++note) all.push_back({{note}, note < 89 ? 2 : 0});
  const Keys keys(all);
  bdsm::HeapArena arena(LoopStrings::required_bytes(keys.sources));
  std::vector<bdsm::la::Dd> scratch(LoopStrings::scratch(keys.sources));
  LoopStrings s;
  REQUIRE(s.init(arena, keys.sources) == Status::ok);
  REQUIRE(s.build(keys.sources, kT, scratch) == Status::ok);
  const std::vector<Motion> start = struck(keys, 34);
  for (int i = 0; i < s.strings(); ++i) s.set_state(i, start[at(i)].state.data(), {}, {});
  const std::vector<double> still(s.rows().numbers(), 0.0);
  s.give_moves(still.data());
  double whole = 0.0;
  for (int i = 0; i < s.strings(); ++i)
    if (s.string(i).damped()) whole += std::pow(s.string(i).partials(), 2);
  // A block without a board: the rows stand still. Returns the share of all changes that it had.
  const auto block = [&](Lift lift) {
    std::vector<LoopString::Form> before;
    for (int i = 0; i < s.strings(); ++i) before.push_back(s.string(i).form());
    s.use_loop(s.choose_loop());
    for (const LoopPhase phase : {LoopPhase::pulls, LoopPhase::finish}) {
      if (phase == LoopPhase::finish) s.expect_dampers(lift);
      const int units = s.begin(phase);
      CHECK(units <= LoopStrings::kMostUnits);
      for (int u = 0; u < units; ++u) s.run_unit(phase, u);
    }
    double work = 0.0;
    for (int i = 0; i < s.strings(); ++i)
      if ((s.string(i).form() == LoopString::Form::own) != (before[at(i)] == LoopString::Form::own))
        work += std::pow(s.string(i).partials(), 2);
    return work / whole;
  };
  // 1. Over to their own partials.
  double most = 0.0, sum = 0.0;
  for (int k = 0; k < LoopString::kWait; ++k) CHECK(block(Lift::none) == 0.0);
  for (int k = 0; k < LoopString::kSpread; ++k) {
    const double work = block(Lift::none);
    CHECK(work > 0.0);
    most = std::max(most, work), sum += work;
  }
  CHECK(std::fabs(sum - 1.0) < 1e-12);
  CHECK(most < 0.27);  // an even tenth, and as the blocks go more and more: 0.23 in the last one
  CHECK(s.census().own == 68);
  // 2. And back, before the dampers lift.
  double back = 0.0;
  sum = 0.0;
  for (int k = 0; k < LoopStrings::kWayBack; ++k) {
    const double work = block(Lift::soon);
    CHECK(work > 0.0);
    back = std::max(back, work), sum += work;
  }
  CHECK(std::fabs(sum - 1.0) < 1e-12);
  CHECK(back < 0.31);  // 0.28 in the first one
  CHECK(s.census().own == 0);
  // 3. While it is on its way nobody goes over.
  for (int k = 0; k < 20; ++k) CHECK(block(Lift::coming) == 0.0);
  std::printf("[loop] a pedal: %.0f %% of the changes over in one block at the most, %.0f %% of those back\n",
              100.0 * most, 100.0 * back);
}

// ===========================================================================================================
// Clear, refusals, memory
// ===========================================================================================================

// Claim: after clear() the strings play as new, bit for bit, whatever they did before, even if that was
// no number any more. Method: a playing on new strings, and the same after another one and clear().
TEST_CASE("loop strings: clear", "[loop][strings]") {
  const Keys& keys = small_piano(GENERATE(false, true));
  const std::vector<Motion> start = struck(keys, 35);
  const auto playing = [&](Loop& loop) {
    std::vector<double> all;
    loop.start(start);
    for (int k = 0; k < kBlocks; ++k) {
      loop.play(1);
      all.insert(all.end(), loop.board.forces(), loop.board.forces() + loop.strings.rows().numbers());
      loop.strings.expect_dampers(lift_of(k));
      tell(loop.strings, k);
      loop.finish();
    }
    return all;
  };
  Loop loop(keys);
  const std::vector<double> first = playing(loop);
  std::vector<Motion> broken = start;
  broken[3].state[0] = std::nan("");
  loop.start(broken);
  loop.play(1);
  loop.finish();
  CHECK_FALSE(loop.strings.energy_at_most(1e300) <= 1e300);  // such a piano is never sent to sleep
  loop.strings.clear();
  CHECK(loop.strings.energy_at_most(0.0) == 0.0);
  loop.board.clear();
  loop.run_all(DenseBoard::kFar);
  CHECK(loop.strings.census().asleep == keys.strings());
  CHECK(loop.energy() == 0.0);
  for (int k = 0; k < 4; ++k) loop.strings.set_damper(k, 1.0);
  CHECK(playing(loop) == first);
}

// Claim: init() and build() refuse what loop_strings.hpp says they do, and the audio path does not
// allocate.
TEST_CASE("loop strings: refusals, memory, and nothing allocates", "[loop][strings][rt]") {
  const bool along = GENERATE(false, true);
  const Keys& keys = small_piano(along);
  const std::vector<LoopKeySource>& good = keys.sources;
  const std::size_t bytes = LoopStrings::required_bytes(good, keys.axes);
  REQUIRE(bytes > 0);
  bdsm::HeapArena arena(bytes), short_by_one(bytes - 1);
  std::vector<bdsm::la::Dd> scratch(LoopStrings::scratch(good));
  LoopStrings s;

  // 1. Keys that are none.
  const auto refused = [&](auto&& change) {
    std::vector<LoopKeySource> bad = good;
    change(bad);
    CHECK(LoopStrings::required_bytes(bad, keys.axes) == 0);
    CHECK(LoopStrings::scratch(bad) == 0);
    CHECK(s.init(arena, bad, keys.axes) == Status::invalid_argument);
    CHECK((arena.used() == 0 && s.strings() == 0));
  };
  refused([](auto& k) { k.clear(); });
  refused([](auto& k) { k[1].unisons = 0; });
  refused([](auto& k) { k[1].unisons = 4; });
  refused([](auto& k) { k[1].steps = 0; });
  refused([](auto& k) { k[1].string[2].direction[1] = nullptr; });
  refused([](auto& k) { k[1].string[2].damper = 0.0; });
  // A board with other directions, and with two for strings that need the third.
  for (const int axes : {1, 4, along ? 2 : 0}) {
    CHECK(LoopStrings::required_bytes(good, axes) == 0);
    CHECK(s.init(arena, good, axes) == Status::invalid_argument);
  }
  CHECK(s.init(short_by_one, good, keys.axes) == Status::out_of_memory);
  CHECK((s.strings() == 0 && s.rows().count() == 0));
  CHECK(s.build(good, kT, scratch) == Status::invalid_argument);

  // 2. The right ones, and then others to build from.
  REQUIRE(s.init(arena, good, keys.axes) == Status::ok);
  CHECK(arena.used() == bytes);
  CHECK((s.strings() == 11 && s.keys() == 5 && s.rows() == LoopRows{11, along ? 3 : 2}));
  std::vector<LoopKeySource> other = good;
  std::swap(other[0], other[1]);
  CHECK(s.build(other, kT, scratch) == Status::invalid_argument);
  if (along) {
    other = good;
    other[0].string[1].along = nullptr;  // one fewer than there is room for, and one more
    CHECK(s.build(other, kT, scratch) == Status::invalid_argument);
    other = good;
    other[1].string[0].along = other[1].string[1].along;
    CHECK(s.build(other, kT, scratch) == Status::invalid_argument);
  }
  CHECK(s.build(good, 0.0, scratch) == Status::invalid_argument);
  CHECK(s.build(good, kT, {scratch.data(), 1}) == Status::invalid_argument);
  REQUIRE(s.build(good, kT, scratch) == Status::ok);

  // 3. The audio path, watched.
  const std::vector<Motion> start = struck(keys, 36);
  std::mt19937_64 rng(37);
  std::vector<double> d(s.rows().numbers());
  for (int r = 0; r < s.rows().count(); ++r) {
    const auto moves = blockrig::bridge_moves(rng, kB);
    std::copy(moves.begin(), moves.end(), d.begin() + r * kB);
  }
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  s.ask(Asks::all);
  for (int i = 0; i < s.strings(); ++i) s.set_state(i, start[at(i)].state.data(), {}, {});
  s.give_moves(d.data());
  for (int k = 0; k < kBlocks; ++k) {
    s.use_loop(s.choose_loop());
    for (const LoopPhase phase : {LoopPhase::pulls, LoopPhase::deviation, LoopPhase::finish}) {
      const int units = s.begin(phase);
      for (int u = 0; u < units; ++u) s.run_unit(phase, u);
    }
    s.expect_dampers(lift_of(k));
    tell(s, k);
  }
  s.clear();
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
}
