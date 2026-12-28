// -- Tests / a string in the closed loop: it goes by its own law, whatever its felt does --------------------
// OBJECT:    the tests of junctions/loop_string.hpp: one string on two rows that somebody moves, block
//            after block, while its damper goes up and down and the loop changes.
// INVARIANT: the reference shares no line with the passes under test. It is PairBody's walk, the string's
//            small steps one after the other with the felt's pull worked out in each (its books are
//            checked against the engine's string in test_pair_string.cpp), and it keeps a state of its
//            own from the first block to the last.
// ENFORCED:  by construction (Reference below has only the string's numbers, not its tables).
// SEE:       junctions/loop_string.hpp (its overview has the forms, the law and what the board does not
//            hear); junctions/loop_contract.hpp (the letters); resonators/pair_body.hpp (the walk).
//
// The reference walks through a block under the moves of the rows, with a felt as strong as the string's
// is in that block. It knows neither loops nor answers. If somebody asks the string about other moves, the
// reference makes a walk under those as well, from the same start, and forgets where it ended.
//
// What could go wrong, and which case would show it.
//
//   a form that moves or pulls otherwise than the      "it goes by its own law"
//   string, a change of form that loses something,
//   dr with the wrong lag or sign, moves taken in
//   twice or not at all, somebody's question that
//   leaves a trace, places that run away
//   more that the board does not hear than its         "what the board does not hear"
//   overview says
//   a string that sleeps though it should not, or      "sleep"
//   wakes with something missing; energy out of
//   nothing
//   a piano that is told to sleep while a string       "never less than it holds", "sleep"
//   still holds more than it said
//   the staggering of a pedal's strings                "over to its own partials, and back"
//   two strings in turn with other bits than one by    "two strings in turn"
//   one
//   a string made of nonsense; an allocation while     "refusals, memory, and nothing allocates"
//   playing

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/junctions/loop_string.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/resonators/pair_body.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/rt/arena.hpp"

#include "block_rig.hpp"
#include "rt_probe.hpp"

namespace {

using bdsm::kLoopBlock;
using bdsm::kPairDirections;
using bdsm::LoopDampers;
using bdsm::LoopLines;
using bdsm::LoopLinesIn;
using bdsm::LoopOutlook;
using bdsm::LoopString;
using bdsm::PairBody;
using bdsm::Status;
using blockrig::bridge_moves;
using blockrig::KeyString;
using blockrig::kFs;
using blockrig::strike;
using Form = LoopString::Form;

constexpr int kB = kLoopBlock;
constexpr int kD = kPairDirections;
constexpr double kT = 1.0 / kFs;

constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

/// A string's two lines of 32 numbers.
struct Lines {
  std::array<std::array<double, kB>, 2> x{};
  LoopLines out() { return {x[0].data(), x[1].data()}; }
  [[nodiscard]] LoopLinesIn in() const { return {x[0].data(), x[1].data()}; }
};

/// A string under test with its memory.
struct One {
  explicit One(const KeyString& key) {
    const int partials = key.string.bank().modes();
    const bool damped = key.full > 0.0;
    arena = std::make_unique<bdsm::HeapArena>(LoopString::required_bytes(partials, key.steps, damped));
    std::vector<bdsm::la::Dd> scratch(LoopString::scratch(partials));
    REQUIRE(string.init(*arena, partials, key.steps, damped) == Status::ok);
    REQUIRE(string.build(key.string, key.string, kT, key.full, scratch) == Status::ok);
    for (const LoopDampers which : {LoopDampers::up, LoopDampers::down})
      string.answers(which, z[at(static_cast<int>(which))].data());
  }
  std::unique_ptr<bdsm::HeapArena> arena;
  LoopString string;
  std::array<std::array<double, kB>, 2> z{};  ///< its answers, by loops
};

/// The same string by its small steps alone: the overview at the top of this file.
struct Reference {
  explicit Reference(const KeyString& key)
      : partials(key.string.bank().modes()), arena(PairBody::required_bytes(partials)) {
    REQUIRE(own.init(arena, partials) == Status::ok);
    REQUIRE(own.build(key.string, key.string, key.steps, kT) == Status::ok);
    state.resize(at(bdsm::pair_state_size(partials)));
  }
  /// What it pulls in a block under the moves d, its felt pressing with `strength`. If `stays`, the block is
  /// over then: it has moved. Else it was only a trial.
  Lines block(double strength, const Lines& d, bool stays = true) {
    Lines pull;
    for (int t = 0; t < kD; ++t) {
      own.begin_walk(state.data(), t);
      double u = place[at(t)], v = speed[at(t)];
      for (int m = 0; m < kB; ++m)
        pull.x[at(t)][at(m)] = own.walk(d.x[at(t)][at(m)], strength, u, v).reaction;
      if (!stays) continue;
      place[at(t)] = u, speed[at(t)] = v;
      for (int n = 0; n < partials; ++n) {
        state[at(bdsm::pair_place(n) + t)] = own.walk_position(n);
        state[at(bdsm::pair_speed(n) + t)] = own.walk_velocity(n);
      }
    }
    return pull;
  }
  /// The energy of the difference between a state and this one, over this one's: its root.
  [[nodiscard]] double off(const std::vector<double>& other) const {
    double difference = 0.0, all = 0.0;
    const auto energy = [&](int i, int n, double of) {
      return i % 32 < 16 ? own.stiffness(n) * of * of : own.source().mass[at(n)] * of * of;
    };
    for (int n = 0; n < partials; ++n)
      for (int t = 0; t < kD; ++t)
        for (const int i : {bdsm::pair_place(n) + t, bdsm::pair_speed(n) + t}) {
          difference += energy(i, n, other[at(i)] - state[at(i)]);
          all += energy(i, n, state[at(i)]);
        }
    return all > 0.0 ? std::sqrt(difference / all) : std::sqrt(difference);
  }
  int partials;
  bdsm::HeapArena arena;
  PairBody own;
  std::vector<double> state;
  std::array<double, 2> place{}, speed{};
};
static_assert(bdsm::kPairChunk == 32, "Reference::off() tells places from speeds by that");

/// What a pedal and a key ask of a damper, a share of its full strength for each block: at rest long
/// enough for the string to go over to its own partials, up, down again, half way, slowly up, a bounce.
double share_of(int block) {
  constexpr int kRest = 20;
  if (block < kRest) return 1.0;
  if (block < 30) return 0.0;
  if (block < 34) return 1.0;
  if (block < 44) return 0.35;
  if (block < 54) return 0.35 - 0.035 * (block - 44);
  if (block < 58) return 0.0;
  if (block == 60) return 0.4;
  return 1.0;
}
constexpr int kBlocks = 90;

/// The strings that the cases take: every kind of end, felt and step.
struct Which {
  int note, points, steps;  ///< no points: no damper; 0 steps: as the piano's table says
};
const std::vector<Which> kStrings = {{21, 2, 0}, {33, 2, 0}, {45, 2, 2}, {57, 1, 3}, {60, 2, 0}, {69, 2, 4},
                                     {76, 2, 0}, {84, 2, 5}, {89, 1, 1}, {45, 0, 0}, {93, 0, 0}, {108, 0, 0}};

/// Puts a string and its reference into the same motion.
void set_going(std::mt19937_64& rng, const KeyString& key, One& one, Reference& reference) {
  for (int t = 0; t < kD; ++t) {
    std::vector<double> q, v;
    strike(rng, key.string, q, v);
    for (int n = 0; n < reference.partials; ++n) {
      reference.state[at(bdsm::pair_place(n) + t)] = (t == 0 ? 1.0 : 0.3) * q[at(n)];
      reference.state[at(bdsm::pair_speed(n) + t)] = (t == 0 ? 1.0 : 0.3) * v[at(n)];
    }
  }
  reference.place = {1e-6, -3e-7};
  reference.speed = {2e-3, 1e-3};
  one.string.set_state(reference.state.data(), reference.place, reference.speed);
}

}  // namespace

// ===========================================================================================================
// The block
// ===========================================================================================================

/// The largest difference between what the string says, r + z * d + dr, and what the reference pulls.
double told_apart(const Lines& r, const std::array<double, kB>& z, const Lines& d, const Lines& dr,
                  const Lines& pull) {
  double most = 0.0;
  for (int t = 0; t < kD; ++t)
    for (int m = 0; m < kB; ++m) {
      double told = r.x[at(t)][at(m)] + dr.x[at(t)][at(m)];
      for (int l = 0; l <= m; ++l) told += z[at(l)] * d.x[at(t)][at(m - l)];
      most = std::max(most, std::fabs(told - pull.x[at(t)][at(m)]));
    }
  return most;
}
/// The largest of |x|.
double largest_of(const Lines& x) {
  double most = 0.0;
  for (const auto& line : x.x)
    for (const double one : line) most = std::max(most, std::fabs(one));
  return most;
}

// Claim: r is what the string pulls if its rows keep their speeds; r + z * d + dr is what it pulls under any
// moves d that it is asked with; and after the block its motion is that of a string whose rows have made the
// last moves: free, under its felt at any strength, by its own partials, with either loop, asked about these
// moves, about others, or not at all. A string that answers as the loop has it says dr = 0. Method: 90
// blocks of a struck string over moves of a bridge, its damper as share_of() has it, beside the reference.
// The loop is "down" while the damper rests, as in a piano that is played without the pedal, and drawn
// otherwise. So the forms and the changes between them come by themselves, and the case counts that all of
// them came.
TEST_CASE("loop string: it goes by its own law", "[loop][strings]") {
  std::mt19937_64 rng(11);
  std::uniform_real_distribution<double> draw(-1.0, 1.0);
  double pulls_off = 0.0, state_off = 0.0, place_off = 0.0;
  std::array<int, 3> forms{};
  int asked_blocks = 0, regular_blocks = 0, unasked_blocks = 0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    One one(key);
    Reference reference(key);
    LoopString& s = one.string;
    set_going(rng, key, one, reference);
    const std::array<std::vector<double>, 2> moves = {bridge_moves(rng, kBlocks * kB),
                                                      bridge_moves(rng, kBlocks * kB)};
    INFO("note " << which.note << ", points " << which.points << ", steps " << key.steps);
    const Lines still;
    Lines r;
    double largest = 0.0, off = 0.0;
    double beside = 0.0;  // the largest dr of a regular string, whose answer the loop has
    for (int k = 0; k < kBlocks; ++k) {
      const double strength = share_of(k) * key.full;
      const bool rests = share_of(k) == 1.0;
      const LoopDampers loop = rests || draw(rng) > 0.0 ? LoopDampers::down : LoopDampers::up;
      const std::array<double, kB>& z = one.z[at(static_cast<int>(loop))];
      // 1. What it said at the last block's end holds, or it says it anew.
      if (!s.stands(strength, loop)) {
        s.change(strength, loop, false);
        s.pull(r.out());
      }
      ++forms[static_cast<std::size_t>(s.form())];
      off = std::max(off, told_apart(r, z, still, still, reference.block(strength, still, false)));
      // 2. The block's moves, and who is asked about what: nobody; about the last moves; about others and
      //    then about these; about these and then about others.
      Lines d, other, dr;
      for (int t = 0; t < kD; ++t)
        for (int m = 0; m < kB; ++m) {
          d.x[at(t)][at(m)] = moves[at(t)][at(k * kB + m)];
          other.x[at(t)][at(m)] = d.x[at(t)][at(m)] * (1.0 + 0.1 * draw(rng));
        }
      const bool regular = !s.damped() || (loop == LoopDampers::down ? rests : strength == 0.0);
      const auto ask = [&](const Lines& about) {
        s.ask(loop, about.in(), r.in(), dr.out());
        off = std::max(off, told_apart(r, z, about, dr, reference.block(strength, about, false)));
        if (regular) beside = std::max(beside, largest_of(dr));
      };
      if (k % 4 == 2) ask(other);
      if (k % 4 != 0) ask(d);
      if (k % 4 == 3) ask(other);
      regular_blocks += regular, asked_blocks += !regular && k % 4 != 0;
      unasked_blocks += !regular && k % 4 == 0;
      // 3. The block into its motion, and on: with what is known of the next one, which may be wrong.
      largest = std::max(largest, largest_of(reference.block(strength, d)));
      s.take(d.in());
      s.turn(strength, LoopOutlook{.loop = loop, .lifting = false, .warned = 0, .look = true});
      s.pull(r.out());
      if (k % 10 == 9) {
        std::vector<double> state(reference.state.size());
        s.free_state(state.data());
        state_off = std::max(state_off, reference.off(state));
        for (int t = 0; t < kD; ++t) {
          place_off = std::max(place_off, std::fabs(s.place(t) - reference.place[at(t)]) / 1e-6);
          place_off = std::max(place_off, std::fabs(s.speed(t) - reference.speed[at(t)]) / 1e-3);
        }
      }
    }
    CHECK(off < 1e-11 * largest);
    CHECK(beside < 1e-11 * largest);
    pulls_off = std::max(pulls_off, off / largest);
  }
  CHECK(state_off < 1e-10);
  CHECK(place_off < 1e-10);
  for (const int n : forms) CHECK(n > 20);
  CHECK(std::min({asked_blocks, regular_blocks, unasked_blocks}) > 50);
  std::printf(
      "[loop] a string in the loop: pulls off by %.1e of the largest, the motion by %.1e, the ends by "
      "%.1e\n",
      pulls_off, state_off, place_off);
}

// Claim: the two answers that a board can reckon with are as near to each other as the overview of
// loop_string.hpp says ("What the board does not hear"): at any one lag less than 1 % of Z apart up to E4,
// less than 4 % up to C6, and a fifth at the last damper. Method: one string of each octave.
TEST_CASE("loop string: what the board does not hear", "[loop][strings]") {
  std::printf("[loop] up or down, an answer differs by");
  for (const int note : {21, 36, 48, 60, 64, 72, 84, 89}) {
    const KeyString key(note, 2);
    const One one(key);
    double most = 0.0;
    for (int l = 0; l < kB; ++l) most = std::max(most, std::fabs(one.z[0][at(l)] - one.z[1][at(l)]));
    most /= one.z[0][0];
    INFO("note " << note);
    CHECK(most > 0.0);
    CHECK(most < (note <= 64 ? 0.01 : note <= 84 ? 0.04 : 0.25));
    if (note == 89) CHECK(most > 0.15);
    std::printf(" %.2g %% (%d)", 100.0 * most, note);
  }
  std::printf("\n");
}

// Claim: energy_at_most() is what the string holds while it goes by its free partials, and by its own
// ones never less than that, nor more than some ten times as much. So much it is only for A0 right after
// a blow, whose felt mixes its partials most; a piano falls asleep a little later for it, that is all.
// Method: the playing of the first case with nobody asked, and between the blocks both numbers; then the
// string goes on by its own partials until it has rung out and only follows the bridge; and at last the
// bridge drifts at an even speed, and what the string holds is all in its end and in the bend that the
// felt gives it.
TEST_CASE("loop string: never less than it holds", "[loop][strings]") {
  std::mt19937_64 rng(15);
  double largest = 0.0;
  int own = 0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    One one(key);
    Reference reference(key);
    LoopString& s = one.string;
    set_going(rng, key, one, reference);
    INFO("note " << which.note);
    constexpr int kLong = 400;   // the string rings out, and the bridge goes on;
    constexpr int kDrift = 700;  // and then without a change of its speed
    auto moves = bridge_moves(rng, (kBlocks + kLong) * kB);
    moves.back() += 0.01;  // [m/s]
    moves.resize(at((kBlocks + kLong + kDrift) * kB));
    Lines d, r;
    for (int k = 0; k < kBlocks + kLong + kDrift; ++k) {
      const double share = k < kBlocks ? share_of(k) : 1.0;
      s.change(share * key.full, LoopDampers::down, false);
      s.pull(r.out());
      for (int t = 0; t < kD; ++t)
        for (int m = 0; m < kB; ++m) d.x[at(t)][at(m)] = (t == 0 ? 1.0 : 0.4) * moves[at(k * kB + m)];
      s.take(d.in());
      s.turn(share * key.full, LoopOutlook{});
      const double holds = s.energy(0) + s.energy(1), at_most = s.energy_at_most();
      REQUIRE(holds > 0.0);
      if (s.form() == Form::own) {
        ++own;
        CHECK_FALSE(at_most < holds);
        largest = std::max(largest, at_most / holds);
      } else {
        CHECK(std::fabs(at_most - holds) < 1e-12 * holds);
      }
    }
  }
  CHECK(own > 2000);
  CHECK(largest < 12.0);
  std::printf("[loop] a string by its own partials says at most %.2f times what it holds\n", largest);
}

// Claim: with a pedal's warning the strings go over to their own partials and back at the blocks that
// set_turns() gave them, never while the dampers are about to lift, and at once if nobody has warned.
// Method: a damper that rests, block by block, and the forms that come of it.
TEST_CASE("loop string: over to its own partials, and back", "[loop][strings]") {
  std::mt19937_64 rng(12);
  const KeyString key(45, 2);
  One one(key);
  Reference reference(key);
  LoopString& s = one.string;
  const LoopOutlook calm{};
  for (const int turn : {0, 3, 9}) {
    INFO("turn " << turn);
    s.clear();
    set_going(rng, key, one, reference);
    s.set_turns(turn, 2);
    int blocks = 0;
    for (; s.form() != Form::own && blocks < 40; ++blocks) s.turn(key.full, calm);
    CHECK(blocks == LoopString::kWait + turn + 1);
    // A warning: it stays for two blocks and is back in the third.
    s.turn(key.full, LoopOutlook{.lifting = true, .warned = 1});
    CHECK(s.form() == Form::own);
    s.turn(key.full, LoopOutlook{.lifting = true, .warned = 2});
    CHECK(s.form() == Form::own);
    s.turn(key.full, LoopOutlook{.lifting = true, .warned = 3});
    CHECK(s.form() == Form::pressed);
    // While the pedal is on its way nobody goes over, however long that takes.
    for (int i = 0; i < 40; ++i) s.turn(key.full, LoopOutlook{.lifting = true, .warned = 6});
    CHECK(s.form() == Form::pressed);
    // Without a warning: at once.
    for (int i = 0; i < 40; ++i) s.turn(key.full, calm);
    REQUIRE(s.form() == Form::own);
    CHECK_FALSE(s.stands(key.full, LoopDampers::down));  // it has said nothing yet
    Lines r;
    s.pull(r.out());
    CHECK(s.stands(key.full, LoopDampers::down));
    CHECK_FALSE(s.stands(key.full, LoopDampers::up));
    CHECK_FALSE(s.stands(0.5 * key.full, LoopDampers::down));
    s.change(0.0, LoopDampers::up, false);
    CHECK(s.form() == Form::free);
    // The motion is the one that it began with: no block has gone by, only changes of coordinates.
    std::vector<double> state(reference.state.size());
    s.free_state(state.data());
    CHECK(reference.off(state) < 1e-12);
  }
}

// Claim: pull(a, b) leaves the bits of pull(a) and pull(b), in the pulls and in the motions.
TEST_CASE("loop string: two strings in turn", "[loop][strings]") {
  std::mt19937_64 rng(13);
  const KeyString first(33, 2), second(76, 2);
  One a(first), b(second), a_alone(first), b_alone(second);
  Reference of_a(first), of_b(second);
  set_going(rng, first, a, of_a);
  set_going(rng, second, b, of_b);
  a_alone.string.set_state(of_a.state.data(), of_a.place, of_a.speed);
  b_alone.string.set_state(of_b.state.data(), of_b.place, of_b.speed);
  const auto moves = bridge_moves(rng, 20 * kB);
  int differ = 0;
  for (int k = 0; k < 20; ++k) {
    Lines d, r[4];
    for (int t = 0; t < kD; ++t)
      for (int m = 0; m < kB; ++m) d.x[at(t)][at(m)] = moves[at(k * kB + m)];
    for (LoopString* s : {&a.string, &b.string, &a_alone.string, &b_alone.string})
      s->change(0.4 * s->full(), LoopDampers::down, false);
    REQUIRE((a.string.steps_through() && b.string.steps_through()));
    LoopString::pull(a.string, r[0].out(), b.string, r[1].out());
    a_alone.string.pull(r[2].out());
    b_alone.string.pull(r[3].out());
    differ += r[0].x != r[2].x || r[1].x != r[3].x;
    for (LoopString* s : {&a.string, &b.string, &a_alone.string, &b_alone.string}) s->take(d.in());
  }
  std::vector<double> x(of_a.state.size()), y(of_a.state.size());
  a.string.free_state(x.data());
  a_alone.string.free_state(y.data());
  CHECK(differ == 0);
  CHECK(x == y);
}

// ===========================================================================================================
// Sleep
// ===========================================================================================================

// Claim: a string falls asleep when its motion holds less than kSilent beyond that of a string that
// stands still in the room, and not before; falling asleep never adds energy; asleep it goes on standing
// still under moves that cannot wake it, whatever its damper does; and moves that can wake it find it
// standing still, so that its motion after them is the reference's. Method: a string that rings out under
// its damper; then moves of 1e-13 m/s; then a bridge's.
TEST_CASE("loop string: sleep", "[loop][strings]") {
  std::mt19937_64 rng(14);
  double woken_off = 0.0;
  for (const Which& which : {Which{45, 2, 0}, Which{69, 2, 4}, Which{108, 0, 0}}) {
    const KeyString key(which.note, which.points, which.steps);
    INFO("note " << which.note);
    One one(key);
    Reference reference(key);
    LoopString& s = one.string;
    CHECK(s.asleep());
    CHECK(s.energy(0) == 0.0);
    set_going(rng, key, one, reference);
    CHECK_FALSE(s.asleep());
    // Its ends stand still from here on: what it holds beyond standing still is then all that it holds.
    s.set_state(reference.state.data(), {}, {});
    const Lines still;
    Lines r;
    const LoopOutlook look{.look = true};
    // 1. It rings out.
    int blocks = 0;
    double before = s.energy(0) + s.energy(1);
    for (; !s.asleep() && blocks < 400000; ++blocks) {
      s.pull(r.out());
      s.take(still.in());
      const double now = s.energy(0) + s.energy(1);
      CHECK_FALSE(now > before * (1.0 + 1e-13));
      before = now;
      s.turn(key.full, look);
      if (s.asleep()) {
        CHECK(now <= 1.001 * LoopString::kSilent);
      }
    }
    REQUIRE(s.asleep());
    CHECK(blocks > 100);
    CHECK(s.energy(0) + s.energy(1) == 0.0);

    // 2. It sleeps on under next to nothing, and its ends go along.
    Lines d, dr;
    for (int k = 0; k < 40; ++k) {
      for (int t = 0; t < kD; ++t)
        for (int m = 0; m < kB; ++m) d.x[at(t)][at(m)] = m % 2 == 0 ? 1e-13 : -1e-13;  // so it drifts
      if (s.damped()) s.change(share_of(20 + k) * key.full, LoopDampers::down, false);
      s.pull(r.out());
      s.take(d.in());
      REQUIRE(s.asleep());
    }
    CHECK(s.speed(0) == 0.0);
    CHECK(std::fabs(s.place(0) - 40 * (kB / 2) * 1e-13 * kT) < 1e-12 * s.place(0));
    // While its ends move it holds what they do, less what its partials spare by standing still in the
    // room.
    for (const double v : {1e-13, -1e-13}) {
      d = Lines{};
      d.x[0][kB - 1] = v, d.x[1][kB - 1] = -0.5 * v;
      s.pull(r.out());
      s.take(d.in());
      REQUIRE(s.asleep());
      const double holds = s.energy(0) + s.energy(1);
      CHECK((holds > 0.0 && std::fabs(s.energy_at_most() - holds) < 1e-9 * holds));
    }

    // 3. Moves of a bridge wake it, in every form: with its felt on it, half on it, off it; asked and
    // not.
    for (int k = 0; k < 6; ++k) {
      INFO("waking " << k);
      s.clear();
      REQUIRE(s.asleep());
      std::fill(reference.state.begin(), reference.state.end(), 0.0);
      reference.place = reference.speed = {};
      const double strength = (k / 2 == 0 ? 1.0 : k / 2 == 1 ? 0.5 : 0.0) * key.full;
      const bool ask = k % 2 == 1;
      const auto moves = bridge_moves(rng, 3 * kB);
      double largest = 0.0, off = 0.0;
      s.change(strength, LoopDampers::down, false);
      for (int b = 0; b < 3; ++b) {
        s.pull(r.out());
        for (int t = 0; t < kD; ++t)
          for (int m = 0; m < kB; ++m) d.x[at(t)][at(m)] = moves[at(b * kB + m)];
        dr = Lines{};
        if (ask) s.ask(LoopDampers::down, d.in(), r.in(), dr.out());
        const Lines pull = reference.block(strength, d);
        largest = std::max(largest, largest_of(pull));
        // What it says holds for a string that nobody has asked only if it answers as the loop has it.
        if (ask || !s.damped() || strength == key.full)
          off = std::max(off, told_apart(r, one.z[1], d, dr, pull));
        s.take(d.in());
        CHECK_FALSE(s.asleep());
      }
      std::vector<double> state(reference.state.size());
      s.free_state(state.data());
      CHECK(off < 1e-11 * largest);
      CHECK(reference.off(state) < 1e-11);
      woken_off = std::max({woken_off, off / largest, reference.off(state)});
    }
  }
  std::printf("[loop] a string that was woken is off by %.1e\n", woken_off);
}

// ===========================================================================================================
// Refusals, memory, the audio path
// ===========================================================================================================

// Claim: init() and build() refuse what loop_string.hpp says they do; required_bytes() is exact; clear()
// ends a motion that is no number; and no function of the audio path allocates.
TEST_CASE("loop string: refusals, memory, and nothing allocates", "[loop][strings][rt]") {
  const KeyString key(45, 2), other(47, 2), plain(45);
  const int partials = key.string.bank().modes();
  const std::size_t bytes = LoopString::required_bytes(partials, key.steps, true);
  std::vector<bdsm::la::Dd> scratch(LoopString::scratch(partials));

  // 1. Sizes.
  CHECK(LoopString::required_bytes(0, 1, true) == 0);
  CHECK(LoopString::required_bytes(LoopString::kMostPartials + 1, 1, true) == 0);
  CHECK(LoopString::required_bytes(partials, 0, true) == 0);
  CHECK(LoopString::required_bytes(partials, bdsm::kMaxTouchSteps + 1, true) == 0);
  CHECK(LoopString::required_bytes(partials, 1, false) < bytes);
  bdsm::HeapArena arena(bytes), short_by_one(bytes - 1);
  LoopString s, homeless;
  CHECK(s.init(arena, 0, 1, true) == Status::invalid_argument);
  CHECK(arena.used() == 0);
  CHECK(homeless.init(short_by_one, partials, key.steps, true) == Status::out_of_memory);
  CHECK(homeless.partials() == 0);
  CHECK(homeless.build(key.string, key.string, kT, key.full, scratch) == Status::invalid_argument);
  REQUIRE(s.init(arena, partials, key.steps, true) == Status::ok);
  CHECK(arena.used() == bytes);

  // 2. Strings and numbers that do not fit.
  CHECK(s.build(key.string, other.string, kT, key.full, scratch) == Status::invalid_argument);
  CHECK(s.build(plain.string, plain.string, kT, key.full, scratch) == Status::invalid_argument);
  CHECK(s.build(key.string, key.string, 0.0, key.full, scratch) == Status::invalid_argument);
  CHECK(s.build(key.string, key.string, kT, 0.0, scratch) == Status::invalid_argument);
  CHECK(s.build(key.string, key.string, kT, std::nan(""), scratch) == Status::invalid_argument);
  CHECK(s.build(key.string, key.string, kT, key.full, {scratch.data(), 1}) == Status::invalid_argument);
  REQUIRE(s.build(key.string, key.string, kT, key.full, scratch) == Status::ok);
  CHECK((s.damped() && s.asleep() && s.strength() == key.full && s.full() == key.full));

  // 3. A motion that is no number, and the end of it.
  std::vector<double> state(at(bdsm::pair_state_size(partials)), std::nan(""));
  Lines r, d, dr;
  s.set_state(state.data(), {std::nan(""), 0.0}, {0.0, std::nan("")});
  s.pull(r.out());
  s.take(d.in());
  s.turn(key.full, LoopOutlook{.look = true});
  CHECK_FALSE(s.asleep());
  s.clear();
  CHECK(s.asleep());
  s.pull(r.out());
  CHECK((r.x[0][0] == 0.0 && r.x[1][kB - 1] == 0.0 && s.energy(0) == 0.0));

  // 4. The whole audio path once, watched.
  Reference reference(key);
  std::mt19937_64 rng(15);
  for (int t = 0; t < kD; ++t) {
    const auto moves = bridge_moves(rng, kB);
    std::copy(moves.begin(), moves.end(), d.x[at(t)].begin());
  }
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  for (int k = 0; k < kBlocks; ++k) {
    s.change(share_of(k) * key.full, LoopDampers::down, false);
    s.fetch();
    s.pull(r.out());
    if (share_of(k) != 1.0) s.ask(LoopDampers::down, d.in(), r.in(), dr.out());
    s.take(d.in());
    s.turn(share_of(k) * key.full, LoopOutlook{.look = true});
  }
  s.free_state(state.data());
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
  CHECK(std::isfinite(s.energy(0)));
}
