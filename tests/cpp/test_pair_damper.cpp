// -- Tests / a string under a moving felt, both directions at once: 32 digits, the engine, the piano --------
// OBJECT:    the tests of junctions/pair_damper.hpp, of the numbers that src/junctions/pair_damper.cpp makes
//            for it, and of resonators/pair_state.hpp.
// INVARIANT: the reference is never the code under test: ExactDamped (block_rig.hpp) steps the partials and
//            finds the pulls one small step after the other with 32 digits, one of it for each direction, and
//            the engine's strings step themselves.
// ENFORCED:  by construction (ExactDamped counts in the tests' own numbers of 32 digits, exact/dd.hpp, and
//            shares no line with the tables' maker).
// SEE:       pair_damper.hpp (what is tested, and the words used here); test_block_dampers.cpp (the same
//            string by sums over time, whose strings, bounds and methods are used here); exact/gate.hpp (the
//            accuracy gate); ADR-0003 2.1, ADR-0015 7.
//
// What could go wrong, and which case would show it.
//
//   the algebra: a sign, a power, a lever of the wrong small      "a block under the felt is the string's own
//   step, a point or a direction mixed up with the other          small steps"
//   the table for a felt at rest, or its answers                  "with the felt at rest a block is exact for
//                                                                 any moves"
//   the row's moves or given pulls taken in wrongly               "moves and pulls taken in by themselves"
//   a way out that divides by almost nothing                      "partials that do not swing"
//   a way out that leaves something of the rounding               "the way out undoes the rounding of a whole
//                                                                 block"
//   rounding worse than the engine's, or one that adds up         "no further from the exact step than the
//                                                                 engine's string", "the piano's dampers"
//   the two directions of a string differ in the piano            "the piano's dampers"
//   bits that depend on the vectors, on the other string, or      "the same bits by every way"
//   on where the results go; a push that overwrites another's
//   the felt's loss                                               "a block balances, and the felt only takes"
//   a table made again keeps something of the one before          "refusals change nothing, and the memory is
//                                                                 exact"
//   the motion laid out wrongly in memory; a block that           "there and back, nothing allocates"
//   allocates

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/junctions/block_damper.hpp"
#include "bdsm/junctions/pair_damper.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

#include "block_rig.hpp"
#include "rt_probe.hpp"

namespace {

using bdsm::BlockDampedString;
using bdsm::CBString;
using bdsm::pair_place;
using bdsm::pair_speed;
using bdsm::pair_state_size;
using bdsm::PairDamper;
using bdsm::PairPulls;
using bdsm::Status;
using blockrig::bridge_moves;
using blockrig::Dd;
using blockrig::ExactDamped;
using blockrig::keys;
using blockrig::KeyString;
using blockrig::kFs;
using blockrig::kFull;
using blockrig::Sixteen;
using blockrig::state_error;
using blockrig::strike;
using blockrig::ThirtyTwo;

constexpr double kT = 1.0 / kFs;
constexpr int kBoth = bdsm::kPairDirections;

/// An index as the vectors take it.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

/// A string under a felt: which key, how many points, how many small steps (0: as the table says).
struct Which {
  int note, points, steps;
};
/// The bottom, the top and the middle of the damped keys, one point and two, one small step to eight.
const std::vector<Which> kStrings = {{21, 2, 0}, {21, 1, 0}, {33, 2, 0}, {45, 2, 2}, {48, 2, 0}, {57, 1, 3},
                                     {60, 2, 0}, {64, 2, 0}, {69, 2, 4}, {76, 2, 0}, {81, 1, 2}, {84, 2, 5},
                                     {89, 2, 0}, {89, 2, 3}, {89, 1, 1}, {72, 2, 1}, {77, 2, 8}};

/// A string in both of its directions: places and speeds as pair_state.hpp lays them.
using Motion = std::vector<double>;

/// How far a motion's direction d is from the exact one, relative: the root of the energy of the difference
/// over that of the motion.
double off_by(const ExactDamped& exact, const Motion& x, int d) {
  return state_error(
             exact, [&](int n) { return x[at(pair_place(n) + d)]; },
             [&](int n) { return x[at(pair_speed(n) + d)]; }) /
         state_error(exact, [](int) { return 0.0; }, [](int) { return 0.0; });
}

/// The largest error of a run, over the largest value in it (if there is any: a lifted felt pulls nothing).
struct Off {
  void add(Dd got, Dd want) {
    most = std::max(most, std::fabs(want.hi));
    off = std::max(off, std::fabs((got - want).hi));
  }
  [[nodiscard]] double relative() const { return most > 0.0 ? off / most : off; }
  double off = 0.0, most = 0.0;
};

/// A key's string at weight w under its felt: the table of one direction by sums over time, which hands its
/// numbers on, and the pair, for whose felt the damper's own strength is the one at rest.
template <int B, class V = bdsm::simd::vec<double, kBoth>>
struct Felt {
  Felt(const KeyString& key, double w) : Felt(key.string, key.steps, key.full, w) {}
  Felt(const CBString<double>& string, int steps, double full, double w)
      : single_arena(
            BlockDampedString<16>::required_bytes(string.bank().modes(), steps, string.dashpot_points())),
        arena(PairDamper<B, V>::required_bytes(string.bank().modes(), steps)) {
    REQUIRE(single.init(single_arena, string.bank().modes(), steps, string.dashpot_points()) == Status::ok);
    REQUIRE(single.build(string, kT, w) == Status::ok);
    REQUIRE(pair.init(arena, single.partials(), steps) == Status::ok);
    REQUIRE(pair.build(single.touch_source(), full) == Status::ok);
  }
  bdsm::HeapArena single_arena, arena;
  BlockDampedString<16> single;
  PairDamper<B, V> pair;
};

/// The exact step in both directions beside a string that goes in blocks. Every direction has a motion, a row
/// and moves of its own, so that directions that are mixed up show.
template <int B>
struct Beside {
  Beside(std::mt19937_64& rng, const KeyString& key, double w, int blocks_)
      : felt(key, w), blocks(blocks_), steps(key.steps), points(key.string.dashpot_points()) {
    motion.assign(at(pair_state_size(felt.pair.partials())), 0.0);
    next = motion;
    moves.assign(at(kBoth * blocks * B), 0.0);
    numbers.assign(at(PairPulls::size(steps * B)), 0.0);
    want_pulls.assign(numbers.size(), Dd(0.0));
    for (int d = 0; d < kBoth; ++d) {
      ExactDamped& e = exact.emplace_back(key.string, steps, w);
      std::vector<double> q, v;
      strike(rng, key.string, q, v);
      for (int n = 0; n < felt.pair.partials(); ++n) {
        motion[at(pair_place(n) + d)] = q[at(n)], motion[at(pair_speed(n) + d)] = v[at(n)];
        e.q[at(n)] = q[at(n)], e.v[at(n)] = v[at(n)];
      }
      e.speed = d == 0 ? 1.5e-3 : -0.7e-3;  // rows that move already, so that a forgotten lever shows
      const std::vector<double> row = bridge_moves(rng, blocks * B);
      for (int m = 0; m < blocks * B; ++m) moves[at(kBoth * m + d)] = row[at(m)];
    }
  }
  /// The row moves only in the last sample of each block from now on.
  void move_only_last() {
    for (int m = 0; m < blocks * B; ++m)
      if (m % B != B - 1)
        for (int d = 0; d < kBoth; ++d) moves[at(kBoth * m + d)] = 0.0;
  }
  /// press() is told the row's moves from now on.
  void tell_moves() { told = true; }
  /// The moves of block k.
  [[nodiscard]] const double* moves_of(int k) const { return &moves[at(kBoth * k * B)]; }
  /// The pulls of the last block.
  [[nodiscard]] PairPulls pulls() { return {numbers.data(), steps * B}; }

  /// Block k under a felt of strength c: press() from `motion` to `next`, and the exact step through all of
  /// it, the moves too.
  void block(int k, double c) {
    typename PairDamper<B>::Block a;
    a.felt = &felt.pair, a.strength = c;
    for (int d = 0; d < kBoth; ++d) a.speed[at(d)] = exact[at(d)].speed.hi;
    a.from = motion.data(), a.to = next.data(), a.pulls = pulls(), a.pushes = pushes.data();
    if (told) a.moves = moves_of(k);
    pushes.fill(0.0);
    PairDamper<B>::press(a);
    for (int m = 0; m < B; ++m)
      for (int d = 0; d < kBoth; ++d) {
        ExactDamped& e = exact[at(d)];
        want_pushes[at(kBoth * m + d)] = e.step(moves_of(k)[kBoth * m + d], c);
        for (int p = 0; p < points; ++p)
          for (int j = 0; j < steps; ++j) want_pulls[place(p, m * steps + j) + at(d)] = e.pulls[at(p)][at(j)];
      }
  }
  /// Where the pulls have point p in small step i.
  [[nodiscard]] std::size_t place(int p, int i) {
    return static_cast<std::size_t>(pulls().at(p, i) - numbers.data());
  }
  /// The larger of the two directions' distances from the exact motion.
  [[nodiscard]] double state_off() const {
    return std::max(off_by(exact[0], motion, 0), off_by(exact[1], motion, 1));
  }

  Felt<B> felt;
  int blocks, steps, points;
  bool told = false;                          ///< whether press() hears of the row's moves
  std::vector<ExactDamped> exact;             ///< one for each direction
  Motion motion, next;                        ///< the string at a block's start, and what press() makes of it
  std::vector<double> moves;                  ///< of the row, up and across in turn [m/s]
  std::array<double, at(kBoth* B)> pushes{};  ///< of the last block [N]
  std::array<Dd, at(kBoth* B)> want_pushes{};
  std::vector<double> numbers;  ///< the pulls of the last block [N]
  std::vector<Dd> want_pulls;
};

/// Samples of a run against 32 digits.
constexpr int kSamples = kFull ? 768 : 192;

}  // namespace

// ===========================================================================================================
// Against the exact step
// ===========================================================================================================

// Claim: press() is the string's own small steps under its felt, K B of them, in each direction by itself;
// and take_answer() is exact for a move of the row in a block's last sample, which the felt does not hear
// before the next block. Method: strings from the bottom to the top of the damped keys, one and two points,
// one to eight small steps a sample, with the felt lifted, at a hundredth of the damper's strength, at its
// own and at a hundred times it, 16 ms from a struck state: the push of every sample, the pull of every small
// step and the motion at every block's end against 32 digits. The bounds are more than twice the worst that
// was measured: pushes 1.9e-14, pulls 4.9e-15, motions 3.8e-14 (with eight small steps a sample under a
// hundred times the strength; all others 1.1e-14).
TEMPLATE_TEST_CASE("pair damper: a block under the felt is the string's own small steps", "[blocks][damper]",
                   Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(5);
  double worst_push = 0.0, worst_pull = 0.0, worst_state = 0.0;
  int slow = 0, chunks = 0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    for (const double strength : {0.0, 0.01, 1.0, 100.0}) {
      INFO("note " << which.note << ", " << which.points << " points, " << key.steps
                   << " small steps, strength " << strength);
      Beside<B> run(rng, key, 0.7, kSamples / B);  // not 1, so that a forgotten weight shows
      run.move_only_last();
      Off push, pull;
      double state = 0.0;
      for (int k = 0; k < run.blocks; ++k) {
        run.block(k, strength * key.full);
        for (std::size_t i = 0; i < run.pushes.size(); ++i) push.add(run.pushes[i], run.want_pushes[i]);
        for (std::size_t i = 0; i < run.numbers.size(); ++i) pull.add(run.numbers[i], run.want_pulls[i]);
        run.felt.pair.take_answer(run.moves_of(k), run.next.data(), run.motion.data());
        state = std::max(state, run.state_off());
      }
      CHECK(push.relative() < 5e-14);
      CHECK(pull.relative() < 1.5e-14);
      CHECK(state < 1e-13);
      worst_push = std::max(worst_push, push.relative());
      worst_pull = std::max(worst_pull, pull.relative());
      worst_state = std::max(worst_state, state);
      slow += run.felt.pair.slow_chunks(), chunks += run.felt.pair.chunks();
    }
  }
  std::printf(
      "[pair] B = %d under a felt, against 32 digits: pushes off by %.1e of the largest, pulls by %.1e, "
      "motions by %.1e; %d of %d chunks careful\n",
      B, worst_push, worst_pull, worst_state, slow, chunks);
  CHECK(slow > 0);
  CHECK(slow < chunks);
}

// Claim: a block whose moves press() is told is the string's own small steps over a row that moves so, for
// any strength of the felt: pulls, pushes and the motion at the end need nothing after it. Moves of nothing
// give the bits of a row that keeps its speed. Method: the strings and strengths of the case above over
// bridges that move in every sample; the bounds are more than twice the worst that was measured: pushes
// 1.7e-14, pulls 7.0e-15, motions 3.7e-14.
TEMPLATE_TEST_CASE("pair damper: a block over a row that moves as it is told", "[blocks][damper]", Sixteen,
                   ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(11);
  double worst_push = 0.0, worst_pull = 0.0, worst_state = 0.0, untold = 0.0;
  int differ = 0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    for (const double strength : {0.0, 0.01, 1.0, 100.0}) {
      INFO("note " << which.note << ", " << which.points << " points, " << key.steps
                   << " small steps, strength " << strength);
      Beside<B> run(rng, key, 0.7, kSamples / B);
      run.tell_moves();
      Off push, pull;
      double state = 0.0;
      const std::array<double, at(kBoth * B)> none{};
      for (int k = 0; k < run.blocks; ++k) {
        // Moves of nothing beside no moves.
        typename PairDamper<B>::Block still;
        std::array<Motion, 2> end{run.next, run.next};
        std::array<std::array<double, at(kBoth * B)>, 2> pushes{};
        std::array<std::vector<double>, 2> pulls{run.numbers, run.numbers};
        still.felt = &run.felt.pair, still.strength = strength * key.full;
        still.speed = {2e-3, -1e-3}, still.from = run.motion.data();
        for (std::size_t i = 0; i < 2; ++i) {
          still.to = end[i].data(), still.pushes = pushes[i].data();
          still.pulls = {pulls[i].data(), key.steps * B}, still.moves = i == 0 ? nullptr : none.data();
          PairDamper<B>::press(still);
        }
        differ += end[0] == end[1] && pushes[0] == pushes[1] && pulls[0] == pulls[1] ? 0 : 1;

        run.block(k, strength * key.full);
        for (std::size_t i = 0; i < run.pushes.size(); ++i) push.add(run.pushes[i], run.want_pushes[i]);
        for (std::size_t i = 0; i < run.numbers.size(); ++i) pull.add(run.numbers[i], run.want_pulls[i]);
        run.motion.swap(run.next);
        state = std::max(state, run.state_off());
        if (k == 0 && strength == 100.0) {
          // What a block that is not told of them has left out, so that the case is seen to look at
          // something.
          std::fill(end[0].begin(), end[0].end(), 0.0);
          still.moves = nullptr, still.to = end[0].data(), still.from = run.next.data();
          for (int d = 0; d < kBoth; ++d) still.speed[at(d)] = d == 0 ? 1.5e-3 : -0.7e-3;
          PairDamper<B>::press(still);
          run.felt.pair.take_answer(run.moves_of(0), end[0].data(), end[1].data());
          untold = std::max({untold, off_by(run.exact[0], end[1], 0), off_by(run.exact[1], end[1], 1)});
        }
      }
      CHECK(push.relative() < 5e-14);
      CHECK(pull.relative() < 1.5e-14);
      CHECK(state < 1e-13);
      worst_push = std::max(worst_push, push.relative());
      worst_pull = std::max(worst_pull, pull.relative());
      worst_state = std::max(worst_state, state);
    }
  }
  std::printf(
      "[pair] B = %d over a row that moves as it is told: pushes off by %.1e of the largest, pulls by %.1e, "
      "motions by %.1e (%.1e with the moves taken in afterwards)\n",
      B, worst_push, worst_pull, worst_state, untold);
  CHECK(differ == 0);
  CHECK(untold > 1e-6);
}

// Claim: with the felt at its resting strength press() and take_rested() are the exact string for any moves
// of the row; answers() is what the string pushes because of them, and answer_moves() what the felt pulls.
// Method: the same strings over bridges that move in every sample; the bounds are more than twice the worst
// that was measured: pushes 1.6e-14, pulls 3.1e-15, motions 5.6e-15, and 1.03e-14 where a multiply-add rounds
// twice.
TEMPLATE_TEST_CASE("pair damper: with the felt at rest a block is exact for any moves", "[blocks][damper]",
                   Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(7);
  double worst_push = 0.0, worst_pull = 0.0, worst_state = 0.0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    INFO("note " << which.note << ", " << which.points << " points, " << key.steps << " small steps");
    Beside<B> run(rng, key, 0.7, kSamples / B);
    const PairDamper<B>& felt = run.felt.pair;
    std::vector<double> more(run.numbers.size());
    Off push, pull;
    double state = 0.0;
    for (int k = 0; k < run.blocks; ++k) {
      const double* d = run.moves_of(k);
      run.block(k, key.full);
      for (int m = 0; m < B; ++m)
        for (int i = kBoth * m; i < kBoth * m + kBoth; ++i) {
          Dd got = run.pushes[at(i)];
          for (int l = 0; l < m; ++l) got += Dd(felt.answers()[at(m - l)]) * Dd(d[i - kBoth * (m - l)]);
          push.add(got, run.want_pushes[at(i)]);
        }
      felt.answer_moves(d, {more.data(), felt.small_steps()});
      for (std::size_t i = 0; i < more.size(); ++i)
        pull.add(Dd(run.numbers[i]) + Dd(more[i]), run.want_pulls[i]);
      felt.take_rested(d, run.next.data(), run.motion.data());
      state = std::max(state, run.state_off());
    }
    CHECK(felt.answers()[0] == 0.0);
    CHECK(push.relative() < 4e-14);
    CHECK(pull.relative() < 1e-14);
    CHECK(state < 2.5e-14);
    worst_push = std::max(worst_push, push.relative());
    worst_pull = std::max(worst_pull, pull.relative());
    worst_state = std::max(worst_state, state);
  }
  std::printf(
      "[pair] B = %d with the felt at rest over a bridge that moves: pushes off by %.1e of the largest, "
      "pulls "
      "by %.1e, motions by %.1e\n",
      B, worst_push, worst_pull, worst_state);
}

// Claim: take_answer() is what the moves of a whole block leave in the string by themselves, and take_pulls()
// what given pulls leave in it. Method: a felt at another strength than at rest over a bridge that moves in
// every sample; the pulls that the exact felt has beyond those of press() are given back to the string, and
// then nothing is missing.
TEMPLATE_TEST_CASE("pair damper: moves and pulls taken in by themselves", "[blocks][damper]", Sixteen,
                   ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(13);
  double worst = 0.0, without = 0.0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    INFO("note " << which.note << ", " << which.points << " points, " << key.steps << " small steps");
    Beside<B> run(rng, key, 0.7, kSamples / B);
    std::vector<double> beyond(run.numbers.size());
    for (int k = 0; k < run.blocks; ++k) {
      run.block(k, 0.4 * key.full);
      for (std::size_t i = 0; i < beyond.size(); ++i) beyond[i] = (run.want_pulls[i] - Dd(run.numbers[i])).hi;
      run.felt.pair.take_answer(run.moves_of(k), run.next.data(), run.motion.data());
      without = std::max(without, run.state_off());
      run.felt.pair.take_pulls({beyond.data(), run.felt.pair.small_steps()}, run.motion.data());
      worst = std::max(worst, run.state_off());
    }
  }
  std::printf("[pair] B = %d, moves and pulls by themselves: motions off by %.1e (%.1e without the pulls)\n",
              B, worst, without);
  CHECK(worst < 4e-14);
  CHECK(without > 1e-6);  // the pulls that were given back are not nothing
}

// Claim: a partial that a small step stops at once (1 - delta = 0), one that it throws back, one that only
// creeps to its rest, and one that swings but of which a block leaves less than the smallest double are exact
// too, although nothing could undo a block of theirs. No string of the piano has such partials; build() takes
// them. Method: the numbers of a string with one of them of each kind among the slow partials and among the
// fast ones, changed for the felt and for the exact step alike.
TEMPLATE_TEST_CASE("pair damper: partials that do not swing", "[blocks][damper]", Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(17);
  double worst = 0.0;
  for (const int steps : {1, 3, 8}) {
    const KeyString key(45, 2, steps);
    Beside<B> run(rng, key, 0.7, kSamples / B);
    run.move_only_last();
    const bdsm::TouchSource right = run.felt.single.touch_source();
    bdsm::BlockSource numbers = *right.partials;
    std::vector<double> delta(numbers.delta.begin(), numbers.delta.end());
    std::vector<double> c_q(numbers.c_q.begin(), numbers.c_q.end());
    const std::size_t partials = delta.size();
    delta[1] = delta[partials - 2] = 1.0;    // stopped
    delta[4] = delta[partials - 5] = 1.5;    // thrown back
    delta[6] = delta[partials - 9] = 0.999;  // creeps, if it is slow
    // A quarter of a turn in a small step, with 0.002 of the energy left: after 128 of them 1e-346.
    delta[2] = delta[partials - 3] = 0.998;
    c_q[2] = c_q[partials - 3] = 0.5 / numbers.half;
    numbers.delta = delta, numbers.c_q = c_q;
    bdsm::TouchSource source = right;
    source.partials = &numbers;
    REQUIRE(run.felt.pair.build(source, key.full) == Status::ok);
    for (ExactDamped& e : run.exact) e.delta = delta, e.c_q = c_q;
    for (int k = 0; k < run.blocks; ++k) {
      run.block(k, 0.4 * key.full);
      run.felt.pair.take_answer(run.moves_of(k), run.next.data(), run.motion.data());
      worst = std::max(worst, run.state_off());
    }
  }
  std::printf("[pair] B = %d, with partials that do not swing: motions off by %.1e\n", B, worst);
  CHECK(worst < 4e-14);
}

// Claim: the way out makes good what the rounding of a partial's coefficients does to it in a whole block, to
// 27 digits, for any number of small steps. (The runs beside the engine's string, below, show it only at one
// small step a sample. With more of them the rounding of the steps themselves covers it for a long time.)
// Method: every partial of each string from a place of one and from a speed of one, the row and the felt at
// rest: into V and Z, through a block of small steps with the table's own numbers and out again, all of it in
// 32 digits, beside the exact step.
TEMPLATE_TEST_CASE("pair damper: the way out undoes the rounding of a whole block", "[blocks][damper]",
                   Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  double worst = 0.0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    INFO("note " << which.note << ", " << which.points << " points, " << key.steps << " small steps");
    const Felt<B> felt(key, 0.7);
    const int small_steps = key.steps * B;
    bdsm::PairTables<B> tables;
    std::vector<double> columns(at(felt.pair.chunks() * bdsm::kPairTableChunk));
    std::vector<double> back(bdsm::TimeRows::size(bdsm::kPairPoints, small_steps));
    std::vector<double> left(at(felt.pair.chunks() * B * 2 * bdsm::kBlockLanes));
    tables.columns = columns, tables.left = left;
    tables.back.data = back, tables.back.stride = bdsm::TimeRows::size(1, small_steps);
    bdsm::make_pair_tables<B>(felt.single.touch_source(), key.full, tables);
    for (const bool from_place : {true, false}) {
      ExactDamped exact(key.string, key.steps, 0.7);
      std::fill(exact.q.begin(), exact.q.end(), Dd(from_place ? 1.0 : 0.0));
      std::fill(exact.v.begin(), exact.v.end(), Dd(from_place ? 0.0 : 1.0));
      std::vector<Dd> q, v;
      for (int n = 0; n < felt.pair.partials(); ++n) {
        const int chunk = n / bdsm::kBlockLanes;
        const auto number = [&](bdsm::PairColumn column) {
          return Dd(columns[at(chunk * bdsm::kPairTableChunk + column * bdsm::kBlockLanes +
                               n % bdsm::kBlockLanes)]);
        };
        // A careful chunk takes 1 - delta by way of -delta if there is one small step a sample.
        const bool by_loss = chunk < tables.slow && key.steps == 1;
        const Dd keep = by_loss ? Dd(1.0) + number(bdsm::kPairLoss) : number(bdsm::kPairKeep);
        Dd speed = from_place ? Dd(0.0) : number(bdsm::kPairIn);
        Dd bend = number(from_place ? bdsm::kPairBendQ : bdsm::kPairBendV);
        for (int i = 0; i < small_steps; ++i) {
          speed = keep * speed + bend;
          bend += number(bdsm::kPairTurn) * speed;
        }
        q.push_back((number(bdsm::kPairPlaceV) + number(bdsm::kPairRestPlaceV)) * speed +
                    (number(bdsm::kPairPlaceZ) + number(bdsm::kPairRestPlaceZ)) * bend);
        v.push_back((number(bdsm::kPairSpeedV) + number(bdsm::kPairRestSpeedV)) * speed +
                    number(bdsm::kPairSpeedZ) * bend);
      }
      for (int m = 0; m < B; ++m) (void)exact.step(0.0, 0.0);
      const double off = state_error(
                             exact, [&](int n) { return q[at(n)]; }, [&](int n) { return v[at(n)]; }) /
                         state_error(exact, [](int) { return 0.0; }, [](int) { return 0.0; });
      CHECK(off < 1e-27);
      worst = std::max(worst, off);
    }
  }
  std::printf("[pair] B = %d, a block's small steps with rounded coefficients, in and out: off by %.1e\n", B,
              worst);
}

// ===========================================================================================================
// The rounding, beside the engine's
// ===========================================================================================================

// Claim (ADR-0003's accuracy gate, on single strings): press() is no further from the exact step than the
// engine's own string under its dashpot, over 1 ms, 20 ms and a tenth of a second. Method: seven keys at the
// host's rate, each from many starts in both directions; the errors of the pushes and of the last motion, for
// both against 32 digits. The row keeps its speed: how moves are taken in is judged in the piano, below.
//
// For the pushes the mean of the runs' ratios counts, as in the gate. For the motion that would be no fair
// measure. One string's error at one moment has hardly more than two numbers that count, the place and the
// speed of its loudest partial, and the ratio of two such errors is ten in one run and a tenth in another;
// for two steps of the very same accuracy its mean is pi / 2, not 1. So here a key's runs are taken together,
// by their mean squares, and the mean over the keys has the gate's limit, within twice its standard error as
// there. (With many more starts, once, in blocks of 32: 1.02 after 20 ms with 300 of each key, 1.01 after
// 100 ms with 100.)
TEMPLATE_TEST_CASE("pair damper: no further from the exact step than the engine's string", "[blocks][gate]",
                   Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(11);
  const std::vector<int> notes = {21, 33, 45, 57, 69, 81, 89};
  // The longest stretch for the longest blocks only, for the exact step takes its time.
  const std::vector<int> stretches =
      kFull && B == 32 ? std::vector<int>{64, 960, 4800} : std::vector<int>{64, 960};
  for (const int samples : stretches) {
    const int starts = !kFull ? 2 : samples > 960 ? 8 : 20;
    double pushes = 0.0, sum = 0.0, squares = 0.0;
    int runs = 0;
    for (const int note : notes) {
      const KeyString key(note, 2, 1);
      double mine = 0.0, engines = 0.0;  // the squares of the last motions' relative errors
      for (int start = 0; start < starts; ++start) {
        Beside<B> run(rng, key, 1.0, samples / B);
        std::fill(run.moves.begin(), run.moves.end(), 0.0);
        std::array<double, kBoth> push_mine{}, push_engine{};
        std::vector<std::unique_ptr<KeyString>> engine;
        for (int d = 0; d < kBoth; ++d) {
          CBString<double>& e = engine.emplace_back(std::make_unique<KeyString>(note, 2, 1))->string;
          REQUIRE(e.set_dashpot(key.full) == Status::ok);
          for (int n = 0; n < e.bank().modes(); ++n)
            e.bank().set_state(n, run.motion[at(pair_place(n) + d)], run.motion[at(pair_speed(n) + d)]);
          e.set_boundary_state(0.0, run.exact[at(d)].speed.hi);
        }
        for (int k = 0; k < run.blocks; ++k) {
          run.block(k, key.full);
          std::swap(run.motion, run.next);
          for (int m = 0; m < B; ++m)
            for (int d = 0; d < kBoth; ++d) {
              CBString<double>& e = engine[at(d)]->string;
              const int beta = e.beta_port();
              e.bank().free_pass(nullptr);
              e.hybrid_free();
              const double push = (e.bank().flow_free(beta) - e.bank().flow_now(beta)) * kFs;
              e.apply(nullptr, 0.0);
              const Dd want = run.want_pushes[at(kBoth * m + d)];
              push_engine[at(d)] += std::pow((Dd(push) - want).hi, 2.0);
              push_mine[at(d)] += std::pow((Dd(run.pushes[at(kBoth * m + d)]) - want).hi, 2.0);
            }
        }
        for (int d = 0; d < kBoth; ++d) {
          const auto& bank = engine[at(d)]->string.bank();
          const ExactDamped& exact = run.exact[at(d)];
          const double all = state_error(exact, [](int) { return 0.0; }, [](int) { return 0.0; });
          const double off = state_error(
              exact, [&](int n) { return bank.position(n); }, [&](int n) { return bank.velocity(n); });
          engines += std::pow(off / all, 2.0);
          mine += std::pow(off_by(exact, run.motion, d), 2.0);
          pushes += std::sqrt(push_mine[at(d)] / push_engine[at(d)]);
          ++runs;
        }
      }
      sum += std::sqrt(mine / engines), squares += mine / engines;
    }
    pushes /= runs;
    const double keys_judged = static_cast<double>(notes.size());
    const double mean = sum / keys_judged;
    const double uncertain = 2.0 * std::sqrt((squares / keys_judged - mean * mean) / (keys_judged - 1.0));
    std::printf(
        "[pair] B = %d under a felt, %d samples, %d runs: error over the engine's %.2f in the pushes, "
        "%.2f +- %.2f in the motion\n",
        B, samples, runs, pushes, mean, uncertain);
    CHECK(pushes <= 1.1);
    CHECK((mean - uncertain <= 1.1 || !kFull));  // two starts a key say nothing about a mean square
  }
}

// ===========================================================================================================
// Beside the engine's piano
// ===========================================================================================================

// Claim: every string of the whole piano that lies under its damper can go so, those of keys in small steps
// too: the two directions of a string do have the same numbers, which is what the pair rests on; over a fifth
// of a second places and speeds stay within 2e-12 of the largest, and the errors are no larger than the
// engine's. Method: as in test_block_dampers.cpp, "the piano's dampers in blocks": ten loud notes are held
// without the pedal; once the hammers are away every damped string is taken over and fed the motion of its
// ends as the engine's bridge makes it. Beside some of them runs the step in 32 digits, from the same state,
// over the same motion, and as above mean squares are compared.
TEST_CASE("pair damper: the piano's dampers", "[blocks][damper][piano]") {
  constexpr int B = 32;
  bdsm::PianoSpec spec = keys();
  spec.sleep = false;
  spec.blocks = false;  // the engine to compare with goes sample by sample
  bdsm::HeapArena arena(bdsm::Piano<double>::required_bytes(spec));
  auto piano = std::make_unique<bdsm::Piano<double>>();
  REQUIRE(piano->init(arena, spec) == Status::ok);
  const auto run = [&piano](int samples, std::span<const bdsm::TimedMidi> midi) {
    float l = 0.0F, r = 0.0F;
    for (int m = 0; m < samples; ++m)
      piano->process(midi.data(), m == 0 ? static_cast<int>(midi.size()) : 0, &l, &r, 1);
  };
  std::vector<bdsm::TimedMidi> chord;
  for (const int note : {28, 35, 40, 47, 52, 56, 59, 64, 76, 88}) {
    bdsm::TimedMidi m;
    m.size = 3;
    m.bytes[0] = 0x90, m.bytes[1] = static_cast<std::uint8_t>(note), m.bytes[2] = 110;
    chord.push_back(m);
  }
  run(9600, chord);

  /// One direction of a string where the engine has it.
  struct Engine {
    const CBString<double>* string = nullptr;
    const bdsm::SubstepString<double>* sub = nullptr;  ///< its record in a key of small steps, or nullptr
    std::unique_ptr<ExactDamped> exact;                ///< for some of them
    /// The speed of its end now.
    [[nodiscard]] double end() const { return sub != nullptr ? sub->slow.v_b : string->v_b(); }
    /// Partial n's speed as seen from there.
    [[nodiscard]] double speed(int n) const {
      const double held = sub != nullptr ? sub->slow.v_b - sub->vhat : 0.0;
      const auto& bank = string->bank();
      return bank.velocity(n) - bank.weight(string->beta_port(), n) / bank.mass(n) * held;
    }
  };
  /// A string, both ways.
  struct Taken {
    std::array<Engine, kBoth> engine;
    std::unique_ptr<Felt<B>> felt;
    Motion motion;
    double c = 0.0;  ///< the felt's strength
    std::array<double, kBoth> v{};
    std::array<double, at(kBoth* B)> moves{}, pushes{};
    std::vector<double> numbers;
  };
  std::vector<Taken> all;
  const bdsm::Cluster<double>& cluster = piano->cluster();
  int groups = 0, substepped = 0, unlike = 0;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
    const bool sub = piano->substepped(k);
    for (int i = 0; i < piano->unison(k); ++i) {
      Taken s;
      for (int d = 0; d < kBoth; ++d) {
        s.engine[at(d)].string = &piano->string(k, i, d);
        if (!sub) continue;
        const auto& g = cluster.substep_group(groups);
        for (int j = 0; j < g.strings(); ++j)
          if (g.string(j).fast == 2 * i + d) s.engine[at(d)].sub = &g.string(j);
        REQUIRE(s.engine[at(d)].sub != nullptr);
      }
      const CBString<double>& up = *s.engine[0].string;
      const CBString<double>& across = *s.engine[1].string;
      if (!up.dashpot_engaged()) continue;  // no damper, or one that a held key has lifted
      const int partials = up.bank().modes(), steps = std::max(spec.keys[k].key.substeps, 1);
      REQUIRE(across.bank().modes() == partials);
      unlike += up.dashpot() == across.dashpot() ? 0 : 1;
      for (int n = 0; n < partials; ++n) {
        const auto& a = up.bank();
        const auto& b = across.bank();
        bool same = a.c_q(n) == b.c_q(n) && a.delta(n) == b.delta(n) && a.y0(n) == b.y0(n) &&
                    a.mass(n) == b.mass(n) && a.weight(up.beta_port(), n) == b.weight(across.beta_port(), n);
        for (int p = 0; p < 2; ++p)
          same = same && a.weight(up.dashpot_port() + p, n) == b.weight(across.dashpot_port() + p, n);
        unlike += same ? 0 : 1;
      }
      s.c = up.dashpot();
      s.felt = std::make_unique<Felt<B>>(up, steps, s.c, 1.0);
      s.motion.assign(at(pair_state_size(partials)), 0.0);
      s.numbers.assign(at(PairPulls::size(steps * B)), 0.0);
      for (int d = 0; d < kBoth; ++d) {
        Engine& e = s.engine[at(d)];
        s.v[at(d)] = e.end();
        if (all.size() % 9 == 0) {
          e.exact = std::make_unique<ExactDamped>(*e.string, steps, 1.0);
          e.exact->speed = e.end();
        }
        for (int n = 0; n < partials; ++n) {
          s.motion[at(pair_place(n) + d)] = e.string->bank().position(n);
          s.motion[at(pair_speed(n) + d)] = e.speed(n);
          if (e.exact == nullptr) continue;
          e.exact->q[at(n)] = e.string->bank().position(n), e.exact->v[at(n)] = e.speed(n);
        }
      }
      substepped += sub ? 1 : 0;
      all.push_back(std::move(s));
    }
    groups += sub ? 1 : 0;
  }
  CHECK(unlike == 0);
  CHECK(all.size() > 140);
  CHECK(substepped > 50);

  const int blocks = kFull ? 300 : 30;
  for (int k = 0; k < blocks; ++k) {
    // The strings begin the block at the speeds that their ends have; two of them in turn, as in a piano.
    for (std::size_t i = 0; i < all.size(); i += 2) {
      std::array<PairDamper<B>::Block, 2> visit;
      const std::size_t count = std::min<std::size_t>(2, all.size() - i);
      for (std::size_t j = 0; j < count; ++j) {
        Taken& s = all[i + j];
        PairDamper<B>::Block& a = visit[j];
        a.felt = &s.felt->pair, a.strength = s.c, a.speed = s.v;
        a.from = a.to = s.motion.data();
        a.pulls = {s.numbers.data(), a.felt->small_steps()}, a.pushes = s.pushes.data();
      }
      if (count == 2)
        PairDamper<B>::press(visit[0], visit[1]);
      else
        PairDamper<B>::press(visit[0]);
    }
    for (int m = 0; m < B; ++m) {
      run(1, {});
      for (Taken& s : all)
        for (int d = 0; d < kBoth; ++d) {
          const double now = s.engine[at(d)].end();
          const double move = now - s.v[at(d)];
          s.v[at(d)] = now;
          s.moves[at(kBoth * m + d)] = move;
          if (s.engine[at(d)].exact != nullptr) (void)s.engine[at(d)].exact->step(move, s.c);
        }
    }
    for (Taken& s : all) s.felt->pair.take_rested(s.moves.data(), s.motion.data(), s.motion.data());
  }
  double off_q = 0.0, off_v = 0.0, top_q = 0.0, top_v = 0.0, mine = 0.0, engines = 0.0;
  int judged = 0;
  for (const Taken& s : all)
    for (int d = 0; d < kBoth; ++d) {
      const Engine& e = s.engine[at(d)];
      const auto& bank = e.string->bank();
      for (int n = 0; n < s.felt->pair.partials(); ++n) {
        const double q = s.motion[at(pair_place(n) + d)], v = s.motion[at(pair_speed(n) + d)];
        off_q = std::max(off_q, std::fabs(bank.position(n) - q)), top_q = std::max(top_q, std::fabs(q));
        off_v = std::max(off_v, std::fabs(e.speed(n) - v)), top_v = std::max(top_v, std::fabs(v));
      }
      if (e.exact == nullptr) continue;
      const double size = state_error(*e.exact, [](int) { return 0.0; }, [](int) { return 0.0; });
      const double engine =
          state_error(*e.exact, [&](int n) { return bank.position(n); }, [&](int n) { return e.speed(n); });
      engines += std::pow(engine / size, 2.0);
      mine += std::pow(off_by(*e.exact, s.motion, d), 2.0);
      ++judged;
    }
  std::printf(
      "[pair] %zu strings of the piano under their dampers, %d of them in small steps, %d samples: places "
      "off "
      "by %.1e of the largest, speeds by %.1e; against 32 digits, %d directions, error over the engine's "
      "%.2f\n",
      all.size(), substepped, blocks * B, off_q / top_q, off_v / top_v, judged, std::sqrt(mine / engines));
  CHECK(off_q < 2e-12 * top_q);
  CHECK(off_v < 2e-12 * top_v);
  CHECK((std::sqrt(mine / engines) <= 1.1 || !kFull));
}

// ===========================================================================================================
// The bits, the energy, the edges and the rules
// ===========================================================================================================

// Claim: every function gives the same bits with the build's registers and with plain scalar code
// (simd::ref), whether a string goes by itself or in turn with another one, and whether the results go to a
// place of their own or where the motion was; pushes are added to what the row holds, those of two strings in
// turn too; and the inert places that fill a string's last chunk stay at rest. Method: the strings in pairs
// of neighbors, 20 blocks with a felt that moves; one way sets the motions of the next block.
TEMPLATE_TEST_CASE("pair damper: the same bits by every way", "[blocks][damper]", Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  using Plain = bdsm::simd::ref<double, kBoth>;
  using Wide = PairDamper<B>;
  using Narrow = PairDamper<B, Plain>;
  std::mt19937_64 rng(31);
  int differ = 0, inert = 0, moving = 0, heard = 0;
  const auto same = [&differ](const std::vector<double>& a, const std::vector<double>& b) {
    differ += a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0 ? 0 : 1;
  };
  /// Everything that comes of a string's block.
  struct Results {
    explicit Results(const PairDamper<B>& felt)
        : motion(at(pair_state_size(felt.partials()))),
          pulls(at(PairPulls::size(felt.small_steps()))),
          pushes(at(kBoth * B)) {}
    Motion motion;
    std::vector<double> pulls, pushes;
  };
  for (std::size_t i = 0; i < kStrings.size(); ++i) {
    const Which& one = kStrings[i];
    const Which& two = kStrings[(i + 1) % kStrings.size()];
    const std::array<KeyString, 2> key = {KeyString(one.note, one.points, one.steps),
                                          KeyString(two.note, two.points, two.steps)};
    std::array<Beside<B>, 2> run = {Beside<B>(rng, key[0], 0.9, 20), Beside<B>(rng, key[1], 0.9, 20)};
    const Felt<B, Plain> narrow(key[0], 0.9);
    const Wide& wide = run[0].felt.pair;
    for (int k = 0; k < 20; ++k) {
      const double* d = run[0].moves_of(k);
      std::array<typename Wide::Block, 2> a;
      std::vector<Results> alone, turn;
      for (std::size_t s = 0; s < 2; ++s) {
        a[s].felt = &run[s].felt.pair, a[s].strength = key[s].full * std::fabs(std::cos(0.4 * k));
        a[s].speed = {1e-3, -2e-3}, a[s].from = run[s].motion.data();
        alone.emplace_back(run[s].felt.pair), turn.emplace_back(run[s].felt.pair);
      }
      const auto into = [](auto block, Results& r) {
        block.to = r.motion.data(), block.pulls = {r.pulls.data(), block.felt->small_steps()};
        block.pushes = r.pushes.data();
        return block;
      };
      // 1. Alone, each on a row that holds nothing yet; in turn, both on one row that others have pushed; and
      // by plain code, on such a row too, in the place of the motion itself.
      Wide::press(into(a[0], alone[0])), Wide::press(into(a[1], alone[1]));
      std::fill(turn[0].pushes.begin(), turn[0].pushes.end(), 3.0);
      typename Wide::Block second = into(a[1], turn[1]);
      second.pushes = turn[0].pushes.data();
      Wide::press(into(a[0], turn[0]), second);
      Results plain(wide);
      plain.motion = run[0].motion;
      std::fill(plain.pushes.begin(), plain.pushes.end(), 3.0);
      typename Narrow::Block b;
      b.felt = &narrow.pair, b.strength = a[0].strength, b.speed = a[0].speed, b.from = plain.motion.data();
      Narrow::press(into(b, plain));
      for (std::size_t s = 0; s < 2; ++s)
        same(alone[s].motion, turn[s].motion), same(alone[s].pulls, turn[s].pulls);
      same(alone[0].motion, plain.motion), same(alone[0].pulls, plain.pulls);
      for (std::size_t j = 0; j < plain.pushes.size(); ++j) {
        const double with_one = 3.0 + alone[0].pushes[j];
        differ += plain.pushes[j] == with_one ? 0 : 1;
        differ += turn[0].pushes[j] == with_one + alone[1].pushes[j] ? 0 : 1;
      }
      // The same over rows that move as they are told: alone, in turn, and by plain code.
      std::vector<Results> told, told_turn;
      for (std::size_t s = 0; s < 2; ++s) {
        told.emplace_back(run[s].felt.pair), told_turn.emplace_back(run[s].felt.pair);
        a[s].moves = run[s].moves_of(k);
      }
      Wide::press(into(a[0], told[0])), Wide::press(into(a[1], told[1]));
      Wide::press(into(a[0], told_turn[0]), into(a[1], told_turn[1]));
      Results told_plain(wide);
      told_plain.motion = run[0].motion;
      b.from = told_plain.motion.data(), b.moves = d;
      Narrow::press(into(b, told_plain));
      told_turn.push_back(told_plain);
      for (std::size_t s = 0; s < 3; ++s) {
        const Results& want = told[s % 2];
        same(want.motion, told_turn[s].motion), same(want.pulls, told_turn[s].pulls);
        same(want.pushes, told_turn[s].pushes);
      }
      for (std::size_t s = 0; s < 2; ++s) heard += told[s].motion == alone[s].motion ? 0 : 1;
      // One that is told beside one that is not, either way round.
      for (std::size_t s = 0; s < 2; ++s) {
        std::array<typename Wide::Block, 2> of = a;
        of[1 - s].moves = nullptr;
        std::vector<Results> mixed;
        for (const Beside<B>& either : run) mixed.emplace_back(either.felt.pair);
        Wide::press(into(of[0], mixed[0]), into(of[1], mixed[1]));
        for (std::size_t n = 0; n < 2; ++n) {
          const Results& want = n == s ? told[n] : alone[n];
          same(want.motion, mixed[n].motion), same(want.pulls, mixed[n].pulls);
          same(want.pushes, mixed[n].pushes);
        }
      }
      // 2. The moves and the pulls: into another place, and by plain code in place.
      const auto both_ways = [&](auto&& take) {
        Motion there(alone[0].motion.size()), here = alone[0].motion;
        take(wide, alone[0].motion.data(), there.data()), take(narrow.pair, here.data(), here.data());
        same(there, here);
      };
      both_ways([d](const auto& felt, const double* x, double* y) { felt.take_answer(d, x, y); });
      both_ways([d](const auto& felt, const double* x, double* y) { felt.take_rested(d, x, y); });
      both_ways([&](const auto& felt, const double* x, double* y) {
        if (x != y) std::copy_n(x, alone[0].motion.size(), y);
        felt.take_pulls({alone[0].pulls.data(), felt.small_steps()}, y);
      });
      std::vector<double> more(alone[0].pulls.size()), again(more.size());
      wide.answer_moves(d, {more.data(), wide.small_steps()});
      narrow.pair.answer_moves(d, {again.data(), narrow.pair.small_steps()});
      same(more, again);
      for (int m = 0; m < B; ++m) differ += wide.answers()[at(m)] == narrow.pair.answers()[at(m)] ? 0 : 1;
      for (std::size_t s = 0; s < 2; ++s) run[s].motion = alone[s].motion;
      for (int n = wide.partials(); n < wide.chunks() * bdsm::kBlockLanes; ++n, ++inert)
        for (const Motion* x : {&run[0].motion, &told[0].motion})
          for (int dir = 0; dir < kBoth; ++dir)
            moving += (*x)[at(pair_place(n) + dir)] == 0.0 && (*x)[at(pair_speed(n) + dir)] == 0.0 ? 0 : 1;
    }
  }
  CHECK(heard == static_cast<int>(2 * 20 * kStrings.size()));
  CHECK(differ == 0);
  CHECK(inert > 0);
  CHECK(moving == 0);
}

// Claim: what a string gains in a block is the bridge's work less what its partials and the felt lose, with
// the felt's loss as lost() reports it, and the felt only takes (ADR-0001 3.2, ADR-0002 Q3). Method: beside
// the pair, each direction goes sample by sample through the audit of its table by sums over time
// (BlockDampedString::audited_tail), which says what the bridge did and what the partials lost; the felt's
// strength changes at every tick. The row moves in a block's last sample, for which take_answer() is exact,
// and then once more in every sample, as press() is told.
TEMPLATE_TEST_CASE("pair damper: a block balances, and the felt only takes", "[blocks][damper][energy]",
                   Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(23);
  double worst = 0.0, worst_loss = 0.0, share = 0.0;
  for (std::size_t i = 0; i < 2 * kStrings.size(); ++i) {
    const Which& which = kStrings[i / 2];
    const bool told = i % 2 == 1;
    const KeyString key(which.note, which.points, which.steps);
    INFO("note " << which.note << ", " << which.points << " points, " << key.steps << " small steps"
                 << (told ? ", moves told" : ""));
    const double w = 0.8;
    Beside<B> run(rng, key, w, 20);
    told ? run.tell_moves() : run.move_only_last();
    Felt<B> table_up(key, w), table_across(key, w), twin_up(key, w), twin_across(key, w);
    const std::array<BlockDampedString<16>*, kBoth> table = {&table_up.single, &table_across.single};
    const std::array<BlockDampedString<16>*, kBoth> twin = {&twin_up.single, &twin_across.single};
    std::array<double, kBoth> u{1e-6, -2e-6}, v{};  // the end's place and speed
    for (int d = 0; d < kBoth; ++d) v[at(d)] = w * run.exact[at(d)].speed.hi;
    bdsm::scatter_pair(run.motion.data(), *twin[0], *twin[1]);
    double felt = 0.0, all = 0.0;
    for (int k = 0; k < 20; ++k) {
      const double c = key.full * std::fabs(std::cos(0.3 * k));
      run.block(k, c);
      std::array<double, kBoth> before{}, work{}, partials{}, taken{};
      bdsm::scatter_pair(run.motion.data(), *table[0], *table[1]);
      for (int d = 0; d < kBoth; ++d) {
        before[at(d)] = table[at(d)]->energy(u[at(d)], v[at(d)]);
        REQUIRE(twin[at(d)]->set_strength(c) == Status::ok);
        for (int m0 = 0; m0 < B; m0 += 16) {
          std::array<double, 16> moves{}, unused{};
          for (int m = 0; m < 16; ++m) moves[at(m)] = run.moves_of(k)[kBoth * (m0 + m) + d];
          twin[at(d)]->head(v[at(d)] / w, unused.data());
          bdsm::BlockAudit<16> audit;
          twin[at(d)]->audited_tail(moves.data(), u[at(d)], v[at(d)], audit);
          for (std::size_t m = 0; m < 16; ++m) {
            work[at(d)] += kT * audit.reaction[m] * audit.end_speed[m];
            partials[at(d)] += audit.dissipated[m], taken[at(d)] += audit.felt[m];
            u[at(d)] += 0.5 * kT * (2.0 * v[at(d)] + w * moves[m]), v[at(d)] += w * moves[m];
          }
        }
      }
      if (told)
        run.motion.swap(run.next);
      else
        run.felt.pair.take_answer(run.moves_of(k), run.next.data(), run.motion.data());
      bdsm::scatter_pair(run.motion.data(), *table[0], *table[1]);
      for (int d = 0; d < kBoth; ++d) {
        const double after = table[at(d)]->energy(u[at(d)], v[at(d)]);
        const double lost = run.felt.pair.lost(c, run.pulls(), d);
        const double scale = before[at(d)] + after + std::fabs(work[at(d)]) + partials[at(d)] + lost;
        worst =
            std::max(worst, std::fabs(after - before[at(d)] - work[at(d)] + partials[at(d)] + lost) / scale);
        worst_loss = std::max(worst_loss, std::fabs(lost - taken[at(d)]) / std::max(taken[at(d)], 1e-30));
        CHECK(lost >= 0.0);
        felt += lost, all += lost + partials[at(d)];
      }
    }
    share = std::max(share, felt / all);
  }
  std::printf(
      "[pair] B = %d: energy balance to %.1e, the felt's loss to %.1e; it takes up to %.0f%% of all losses\n",
      B, worst, worst_loss, 100.0 * share);
  CHECK(worst < 1e-13);
  CHECK(worst_loss < 1e-10);
  CHECK(share > 0.5);
}

// Claim: init takes exactly the bytes it says; init and build refuse what they cannot work with, and a
// refused call changes nothing (but for tables that turn out to hold a number that is not finite: then the
// string is not built any more); a table made again is as good as new, and after another init there is none.
// Method: each refusal by itself; the table's numbers are seen through what a block makes of them.
TEST_CASE("pair damper: refusals change nothing, and the memory is exact", "[blocks][damper]") {
  constexpr int B = 32;
  constexpr double kInf = std::numeric_limits<double>::infinity();
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  using P = PairDamper<B>;
  const KeyString key(60, 2, 2), other(60, 1, 2);
  Felt<B> good(key, 0.9), one_point(other, 0.9);
  const int partials = good.single.partials();
  const std::size_t bytes = P::required_bytes(partials, 2);
  CHECK(P::required_bytes(0, 2) == 0);
  CHECK(P::required_bytes(partials, 0) == 0);
  CHECK(P::required_bytes(partials, bdsm::kMaxTouchSteps + 1) == 0);

  bdsm::HeapArena arena(bytes), short_by_one(bytes - 1);
  P p, homeless;
  CHECK(p.init(arena, 0, 2) == Status::invalid_argument);
  CHECK(p.init(arena, partials, bdsm::kMaxTouchSteps + 1) == Status::invalid_argument);
  CHECK(arena.used() == 0);
  CHECK(homeless.init(short_by_one, partials, 2) == Status::out_of_memory);
  CHECK(homeless.partials() == 0);
  CHECK(homeless.build(good.single.touch_source(), key.full) == Status::invalid_argument);
  REQUIRE(p.init(arena, partials, 2) == Status::ok);
  CHECK(arena.used() == bytes);
  CHECK_FALSE(p.built());
  // First for another felt, with one point: what this leaves in the tables must be gone after the next build.
  REQUIRE(p.build(one_point.single.touch_source(), 3.0 * other.full) == Status::ok);
  CHECK(p.points() == 1);
  REQUIRE(p.build(good.single.touch_source(), key.full) == Status::ok);
  CHECK(p.built());
  CHECK(p.points() == 2);
  CHECK(p.resting() == key.full);

  // What a block makes of the tables: press(), and both ways to take moves in.
  std::mt19937_64 rng(3);
  const Beside<B> start(rng, key, 0.9, 1);
  const auto fingerprint = [&](const P& felt) {
    std::vector<double> out(start.motion.size() + at(kBoth * B));
    std::vector<double> pulls(at(PairPulls::size(felt.small_steps())));
    P::Block a;
    a.felt = &felt, a.strength = key.full, a.speed = {1e-3, 2e-3}, a.from = start.motion.data();
    a.to = out.data(), a.pulls = {pulls.data(), felt.small_steps()}, a.pushes = &out[start.motion.size()];
    P::press(a);
    felt.take_rested(start.moves.data(), out.data(), out.data());
    felt.take_answer(start.moves.data(), out.data(), out.data());
    out.insert(out.end(), pulls.begin(), pulls.end());
    felt.answer_moves(start.moves.data(), {pulls.data(), felt.small_steps()});
    out.insert(out.end(), pulls.begin(), pulls.end());
    out.insert(out.end(), felt.answers().begin(), felt.answers().end());
    return out;
  };
  const std::vector<double> as_new = fingerprint(good.pair);
  CHECK(fingerprint(p) == as_new);
  // And from two points back to one.
  REQUIRE(p.build(one_point.single.touch_source(), other.full) == Status::ok);
  CHECK(fingerprint(p) == fingerprint(one_point.pair));
  REQUIRE(p.build(good.single.touch_source(), key.full) == Status::ok);

  // Each refusal: a source that is right but for one thing.
  const bdsm::TouchSource right = good.single.touch_source();
  const auto refused = [&](const bdsm::TouchSource& source, double resting) {
    return p.build(source, resting) == Status::invalid_argument && p.built();
  };
  for (const double resting : {0.0, -1.0, kInf, kNan}) CHECK(refused(right, resting));
  bdsm::TouchSource wrong = right;
  wrong.partials = nullptr;
  CHECK(refused(wrong, key.full));
  for (const int places : {0, 3}) {
    wrong = right, wrong.places = places;
    CHECK(refused(wrong, key.full));
  }
  wrong = right, wrong.weight[1] = right.weight[1].first(right.weight[1].size() - 1);
  CHECK(refused(wrong, key.full));
  std::vector<double> no_number(right.weight[1].begin(), right.weight[1].end());
  no_number.at(2) = kNan;
  wrong = right, wrong.weight[1] = no_number;
  CHECK(refused(wrong, key.full));
  wrong = right, wrong.lever[1][1] = kNan;
  CHECK(refused(wrong, key.full));
  CHECK(refused(Felt<B>(KeyString(45, 2, 2), 1.0).single.touch_source(), key.full));  // other partials
  CHECK(refused(Felt<B>(KeyString(60, 2, 3), 1.0).single.touch_source(), key.full));  // other small steps
  // One number of the string at a time.
  const auto with = [&](auto&& change) {
    bdsm::BlockSource numbers = *right.partials;
    std::vector<std::vector<double>> own;
    for (std::span<double>* column :
         {&numbers.c_q, &numbers.delta, &numbers.y0, &numbers.mass, &numbers.end}) {
      own.emplace_back(column->begin(), column->end());
      *column = own.back();
    }
    change(numbers);
    bdsm::TouchSource source = right;
    source.partials = &numbers;
    return p.build(source, key.full) == Status::invalid_argument;
  };
  CHECK_FALSE(with([](bdsm::BlockSource&) {}));  // a copy of the right numbers is taken
  CHECK(with([](bdsm::BlockSource& s) { s.steps = 3; }));
  CHECK(with([](bdsm::BlockSource& s) { s.half = 0.0; }));
  CHECK(with([](bdsm::BlockSource& s) { s.sample = kInf; }));
  CHECK(with([](bdsm::BlockSource& s) { s.weight = kNan; }));
  CHECK(with([](bdsm::BlockSource& s) { s.c_q[2] = 0.0; }));
  CHECK(with([](bdsm::BlockSource& s) { s.y0[0] = -1.0; }));
  CHECK(with([](bdsm::BlockSource& s) { s.mass[1] = kNan; }));
  CHECK(with([](bdsm::BlockSource& s) { s.delta[3] = kInf; }));
  CHECK(with([](bdsm::BlockSource& s) { s.end[3] = kNan; }));
  CHECK(with([](bdsm::BlockSource& s) { s.end = s.end.first(3); }));
  CHECK(p.built());
  CHECK(fingerprint(p) == as_new);
  // Finite numbers, each allowed by itself, of which the table would make an infinite one.
  CHECK(with([](bdsm::BlockSource& s) { s.c_q[2] = 1e300, s.y0[2] = 1e-300; }));
  CHECK_FALSE(p.built());
  REQUIRE(p.build(right, key.full) == Status::ok);
  CHECK(fingerprint(p) == as_new);
  bdsm::HeapArena another(bytes);
  REQUIRE(p.init(another, partials, 2) == Status::ok);
  CHECK_FALSE(p.built());
  CHECK(p.points() == 0);
}

// Claim: a string that goes from two tables into one motion and back is the same string, to the last bit
// (pair_state.hpp); and nothing on the audio path allocates (T5). Method: states of a struck string in tables
// whose last chunk is not full, there and back; then each call once under the watch.
TEST_CASE("pair damper: there and back, nothing allocates", "[blocks][damper][rt]") {
  constexpr int B = 32;
  std::mt19937_64 rng(41);
  const KeyString key(76, 2, 2);
  Beside<B> run(rng, key, 1.0, 1);
  Felt<B> up(key, 1.0), across(key, 1.0);
  const int partials = up.single.partials();
  REQUIRE(partials % bdsm::kBlockLanes != 0);
  bdsm::scatter_pair(run.motion.data(), up.single, across.single);
  for (int n = 0; n < partials; ++n) {
    CHECK(up.single.position(n) == run.motion[at(pair_place(n))]);
    CHECK(up.single.velocity(n) == run.motion[at(pair_speed(n))]);
    CHECK(across.single.position(n) == run.motion[at(pair_place(n) + 1)]);
    CHECK(across.single.velocity(n) == run.motion[at(pair_speed(n) + 1)]);
  }
  Motion back(run.motion.size(), 1.0);  // what was there before must not show, in the inert places either
  bdsm::gather_pair(up.single, across.single, back.data());
  CHECK(back == run.motion);

  using P = PairDamper<B>;
  const P& felt = run.felt.pair;
  std::vector<double> pulls_b(run.numbers.size());
  P::Block a;
  a.felt = &felt, a.strength = key.full, a.from = run.motion.data(), a.to = run.next.data();
  a.pulls = run.pulls(), a.pushes = run.pushes.data();
  P::Block b = a;
  b.to = back.data(), b.pulls.numbers = pulls_b.data();
  double sum = 0.0;
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  P::press(a);
  P::press(a, b);
  felt.take_answer(run.moves.data(), run.next.data(), run.motion.data());
  felt.take_rested(run.moves.data(), run.next.data(), run.motion.data());
  felt.answer_moves(run.moves.data(), run.pulls());
  felt.take_pulls(run.pulls(), run.motion.data());
  sum += felt.lost(key.full, run.pulls(), 1) + felt.answers()[1];
  bdsm::scatter_pair(run.motion.data(), up.single, across.single);
  bdsm::gather_pair(up.single, across.single, back.data());
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
  CHECK(std::isfinite(sum));
  CHECK(felt.lost(0.0, run.pulls(), 0) == 0.0);  // a lifted felt takes nothing
}
