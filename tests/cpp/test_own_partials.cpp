// -- Tests / a damped string by its own partials: all there, exact, to and fro -----------------------------
// OBJECT:    the tests of resonators/own_partials.hpp: a string under a resting damper that is kept by the
//            partials which string and felt have together.
// INVARIANT: the reference is never the code under test: the string's small steps under its felt, one partial
//            of the free string after the other, in 32 digits (block_rig.hpp, ExactDamped), and the engine's
//            strings, which step themselves.
// ENFORCED:  by construction (ExactDamped counts in the tests' own numbers of 32 digits, exact/dd.hpp, and
//            shares no line with the code that finds the partials).
// SEE:       own_partials.hpp (what is tested); test_block_dampers.cpp (the same strings by their free
//            partials, whose bounds and methods are used here); ADR-0017 A.2 and 9 (LV7: every damped string,
//            at strengths from 0 to 4 times its damper's, as close as LV1 asks; to and fro 100 times).
//
// What could go wrong, and which case would show it.
//
//   a partial missing or found twice, a sign, a power, the        "a block is the string's own small steps"
//   settled bend, the drag, the first small step's push
//   a string of the piano that is another case than those         "every damped string of the piano"
//   creeping partials paired with the wrong ones                  the same two (strengths above 1)
//   the motion of a partial that the felt does not touch, taken   "a felt that lies in the nodes of some
//   for that of another one                                       partials"
//   rounding worse than the engine's; a change of coordinates     "nearer to the exact step than the engine's
//   that adds an error each time                                  string"
//   a bound on the energy that some state exceeds                 "a bound on the energy"
//   a sum whose order depends on the vectors' width               "the same bits at width 1"
//   two strings that change over in one pass and mix their        "two strings in one pass"
//   sums, or take each other's end
//   states that lie otherwise in memory, put twice or never       "states that lie side by side"
//   a string taken for another one; a felt that cannot be         "refusals, memory, and nothing allocates"
//   worked with
//   a state that is no number, which never leaves a table         "a string is healed of a state that is no
//                                                                 number"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <numeric>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/junctions/block_damper.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/resonators/block_kernels.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/own_partials.hpp"
#include "bdsm/rt/arena.hpp"

#include "block_rig.hpp"
#include "rt_probe.hpp"

namespace {

using bdsm::block_answer;
using bdsm::BlockDampedString;
using bdsm::BlockOwnString;
using bdsm::CBString;
using bdsm::OwnPartials;
using bdsm::Status;

using blockrig::bridge_moves;
using blockrig::Dd;
using blockrig::Eight;
using blockrig::ExactDamped;
using blockrig::KeyString;
using blockrig::kFs;
using blockrig::kFull;
using blockrig::largest;
using blockrig::Sixteen;
using blockrig::state_error;
using blockrig::strike;
using blockrig::ThirtyTwo;

constexpr double kT = 1.0 / kFs;

/// A string under its damper at weight w in both forms, with their memory: by the free string's partials
/// (`damped`, which also holds the free partials' state whenever that is asked for) and by its own.
template <int B>
struct Both {
  Both(const CBString<double>& string, int steps, double w)
      : partials(string.bank().modes()),
        arena(BlockDampedString<B>::required_bytes(partials, steps, string.dashpot_points()) +
              OwnPartials::required_bytes(partials) + BlockOwnString<B>::required_bytes(partials)),
        scratch(OwnPartials::scratch(partials)),
        weight(w) {
    REQUIRE(damped.init(arena, partials, steps, string.dashpot_points()) == Status::ok);
    REQUIRE(damped.build(string, kT, w) == Status::ok);
    REQUIRE(shape.init(arena, partials) == Status::ok);
    REQUIRE(own.init(arena, partials) == Status::ok);
  }
  /// Finds the own partials for a felt of strength c and makes the string's table from them.
  Status find(double c) {
    const Status s = shape.build(damped.touch_source(), c, scratch);
    return s == Status::ok ? own.build(shape, weight) : s;
  }
  int partials;
  bdsm::HeapArena arena;
  BlockDampedString<B> damped;
  OwnPartials shape;
  BlockOwnString<B> own;
  std::vector<bdsm::la::Dd> scratch;
  double weight;
};

/// Sets the string and the exact one to a struck state over a row that moves already, so that a forgotten
/// bend or drag shows.
template <int B>
void begin(std::mt19937_64& rng, const CBString<double>& string, Both<B>& both, ExactDamped& exact) {
  std::vector<double> q, v;
  strike(rng, string, q, v);
  for (int n = 0; n < both.partials; ++n) {
    const auto i = static_cast<std::size_t>(n);
    both.damped.set_state(n, q[i], v[i]), exact.q[i] = q[i], exact.v[i] = v[i];
  }
  exact.speed = 1.5e-3;
  both.own.take(both.damped, 1.5e-3);
}

/// How far the free partials' state in `s` is from the exact one, relative.
double off_by(const ExactDamped& exact, const bdsm::BlockPartials& s) {
  return state_error(
             exact, [&](int n) { return s.position(n); }, [&](int n) { return s.velocity(n); }) /
         state_error(exact, [](int) { return 0.0; }, [](int) { return 0.0; });
}

/// The largest errors of a run, relative to the largest push and to the state.
struct Errors {
  double push = 0.0, state = 0.0;
  void take(const Errors& e) { push = std::max(push, e.push), state = std::max(state, e.state); }
};

/// Runs `blocks` blocks by the own partials beside the exact step, under a felt of strength c over a bridge
/// that moves, and compares every push, and at every block's end the state, given back to the free partials.
template <int B>
Errors run(std::mt19937_64& rng, Both<B>& both, ExactDamped& exact, double c, int blocks) {
  const std::vector<double> d = bridge_moves(rng, blocks * B);
  std::vector<double> want, off;
  Errors e;
  for (int k = 0; k < blocks; ++k) {
    double pushes[B] = {};
    both.own.head(exact.speed.hi, pushes);
    const double* moves = &d[static_cast<std::size_t>(k * B)];
    for (int m = 0; m < B; ++m) {
      const Dd y = exact.step(moves[m], c);
      want.push_back(y.hi);
      off.push_back((Dd(pushes[m]) + Dd(block_answer(both.own.answers().data(), moves, m)) - y).hi);
    }
    both.own.tail(moves);
    both.own.give(both.damped, exact.speed.hi);
    e.state = std::max(e.state, off_by(exact, both.damped));
  }
  e.push = largest(off) / largest(want);
  return e;
}

/// How many own partials of `shape` only creep: their two roots are real.
int creeping(const OwnPartials& shape) {
  int all = 0;
  for (int k = 0; k < shape.partials(); ++k) {
    const bdsm::la::Dd2x2& A = shape.own(k).map;
    const bdsm::la::Dd apart = A.qq - A.vv;
    all += (apart * apart + bdsm::la::Dd(4.0) * A.qv * A.vq).hi > 0.0 ? 1 : 0;
  }
  return all;
}

/// A string under a felt: which key, how many points, how many small steps (0: as the table says).
struct Which {
  int note, points, steps;
};
/// The bottom, the top and the middle of the damped keys, one point and two, one small step to five.
const std::vector<Which> kStrings = {{21, 2, 0}, {21, 1, 0}, {28, 2, 0}, {33, 2, 0}, {45, 2, 2}, {48, 2, 0},
                                     {57, 1, 3}, {60, 2, 0}, {64, 2, 0}, {69, 2, 4}, {76, 2, 0}, {81, 1, 2},
                                     {84, 2, 5}, {89, 2, 0}, {89, 2, 3}, {89, 1, 1}, {72, 2, 1}};

}  // namespace

// ===========================================================================================================
// Against the exact step
// ===========================================================================================================

// Claim: the own partials with their bend and their drag are the string's small steps under its felt, taken K
// B times: none is missing, and the change of coordinates is right in both directions. Method: strings from
// the bottom to the top of the damped keys, one and two points, one to five small steps a sample, at a
// hundredth of the damper's strength and at one, four and ten times it, where up to several partials only
// creep; 24 blocks from a struck state over a moving bridge; the push of every sample and the state at every
// block's end against the step in 32 digits.
TEMPLATE_TEST_CASE("own partials: a block is the string's own small steps", "[blocks][damper]", Eight,
                   Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(5);
  Errors worst;
  double growth = 0.0;
  int most_creeping = 0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    const double w = 0.7;  // not 1, so that a forgotten weight shows
    Both<B> both(key.string, key.steps, w);
    for (const double strength : {0.01, 1.0, 4.0, 10.0}) {
      INFO("note " << which.note << ", " << which.points << " points, " << key.steps
                   << " small steps, strength " << strength);
      REQUIRE(both.find(strength * key.full) == Status::ok);
      ExactDamped exact(key.string, key.steps, w);
      begin(rng, key.string, both, exact);
      const Errors e = run(rng, both, exact, strength * key.full, 24);
      CHECK(e.push < 1e-14);
      CHECK(e.state < 2e-14);
      worst.take(e);
      growth = std::max(growth, both.shape.growth());
      most_creeping = std::max(most_creeping, creeping(both.shape));
    }
  }
  std::printf(
      "[blocks] B = %d by own partials, against 32 digits: pushes off by %.1e of the largest, states by "
      "%.1e; "
      "growth at most %.1f, up to %d creeping partials in a string\n",
      B, worst.push, worst.state, growth, most_creeping);
  CHECK(growth < 30.0);
  CHECK(most_creeping > 1);
}

// Claim (ADR-0017's LV7): every damped string of the piano has all its own partials, at its damper's strength
// and from a twentieth to four times it, and its two directions of motion have the same. Method: the default
// piano's own strings; at the damper's strength four blocks of each beside the step in 32 digits. In short
// builds every ninth string.
TEST_CASE("own partials: every damped string of the piano", "[blocks][damper][piano]") {
  constexpr int B = 16;
  const bdsm::PianoSpec& spec = blockrig::keys();
  bdsm::HeapArena arena(bdsm::Piano<double>::required_bytes(spec));
  auto piano = std::make_unique<bdsm::Piano<double>>();
  REQUIRE(piano->init(arena, spec) == Status::ok);
  std::mt19937_64 rng(29);
  int strings = 0, found = 0, wanted = 0, shared = 0, rounds = 0;
  double growth = 0.0, growth_above = 0.0;
  Errors worst;
  std::size_t bytes = 0;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
    for (int i = 0; i < piano->unison(k); ++i) {
      const CBString<double>& string = piano->string(k, i, 0);
      if (string.dashpot_points() == 0 || (!kFull && (k + i) % 9 != 0)) continue;
      INFO("note " << k + bdsm::PianoSpec::kLowestNote << ", string " << i);
      ++strings;
      const int steps = std::max(spec.keys[k].key.substeps, 1);
      Both<B> both(string, steps, 1.0), across(piano->string(k, i, 1), steps, 1.0);
      shared += OwnPartials::same(both.damped.touch_source(), across.damped.touch_source()) ? 1 : 0;
      bytes += OwnPartials::required_bytes(both.partials);
      const double full = string.dashpot();
      REQUIRE(full > 0.0);
      for (const double strength : {0.05, 0.25, 0.5, 2.0, 3.0, 4.0}) {
        ++wanted;
        found += both.find(strength * full) == Status::ok ? 1 : 0;
        growth_above = std::max(growth_above, both.shape.growth());
        rounds = std::max(rounds, both.shape.rounds());
      }
      REQUIRE(both.find(full) == Status::ok);
      CHECK(creeping(both.shape) == 0);
      growth = std::max(growth, both.shape.growth());
      ExactDamped exact(string, steps, 1.0);
      begin(rng, string, both, exact);
      worst.take(run(rng, both, exact, full, 4));
    }
  std::printf(
      "[blocks] %d damped strings of the piano by own partials: %d of %d at other strengths found, in %d "
      "rounds at "
      "most; at their own pushes off by %.1e, states by %.1e; growth %.2f, at the others %.1f; %.1f MB\n",
      strings, found, wanted, rounds, worst.push, worst.state, growth, growth_above,
      static_cast<double>(bytes) * 1e-6);
  CHECK(found == wanted);
  CHECK(shared == strings);
  CHECK(worst.push < 1e-14);
  CHECK(worst.state < 2e-14);
  CHECK(growth < 4.0);
  CHECK(growth_above < OwnPartials::kMostGrowth);
}

// Claim: partials in whose nodes the felt lies go on as if it were not there, and their motion is taken for
// nobody else's: not that of a partial which only creeps, and may have its root nearer to theirs than to any
// other. Method: every second or fourth partial of the strings above given no weight under the felt, a
// weight 1e-25 as large, which counts as none, or one 1e-16 as large, as a point felt in a node has it; at
// one, three and ten times the damper's strength, against the step in 32 digits. And two felts at the end of
// that road: one that touches a single partial, and one that touches none, under which the string is a free
// one.
TEST_CASE("own partials: a felt that lies in the nodes of some partials", "[blocks][damper]") {
  constexpr int B = 16;
  std::mt19937_64 rng(13);
  Errors worst;
  int most_creeping = 0, tried = 0;
  /// The weights of `both`'s string under its felt with `left` of the n-th for which in_node(n), and the
  /// exact string with the same.
  std::array<std::vector<double>, 2> weight;
  const auto with_nodes = [&weight](const Both<B>& both, ExactDamped& exact, double left, auto&& in_node) {
    bdsm::TouchSource source = both.damped.touch_source();
    for (std::size_t p = 0; p < static_cast<std::size_t>(source.places); ++p) {
      weight[p].assign(source.weight[p].begin(), source.weight[p].end());
      for (std::size_t n = 0; n < weight[p].size(); ++n)
        weight[p][n] *= in_node(static_cast<int>(n)) ? left : 1.0;
      source.weight[p] = weight[p];
      exact.at[p] = weight[p], exact.give[p] = 0.0;
      for (std::size_t n = 0; n < weight[p].size(); ++n)
        exact.give[p] += Dd(weight[p][n]) * Dd(weight[p][n]) * Dd(exact.y0[n]);
    }
    return source;
  };
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    Both<B> both(key.string, key.steps, 0.7);
    const auto compare = [&](double left, double strength, auto&& in_node) {
      INFO("note " << which.note << ", " << which.points << " points, " << key.steps << " small steps, "
                   << left << " of the weight in a node, strength " << strength);
      ExactDamped exact(key.string, key.steps, 0.7);
      const bdsm::TouchSource source = with_nodes(both, exact, left, in_node);
      REQUIRE(both.shape.build(source, strength * key.full, both.scratch) == Status::ok);
      REQUIRE(both.own.build(both.shape, both.weight) == Status::ok);
      begin(rng, key.string, both, exact);
      const Errors e = run(rng, both, exact, strength * key.full, 6);
      CHECK(e.push < 1e-14);
      CHECK(e.state < 2e-14);
      worst.take(e);
      most_creeping = std::max(most_creeping, creeping(both.shape));
      ++tried;
    };
    for (const double strength : {1.0, 3.0, 10.0}) {
      for (const int every : {2, 4})
        for (const double left : {0.0, 1e-25, 1e-16})
          compare(left, strength, [every](int n) { return n % every == every - 1; });
      compare(0.0, strength, [](int n) { return n != 1; });
      compare(0.0, strength, [](int) { return true; });
    }
  }
  std::printf(
      "[blocks] felts in the nodes of some partials, %d strings: pushes off by %.1e of the largest, states "
      "by "
      "%.1e; up to %d creeping partials in a string\n",
      tried, worst.push, worst.state, most_creeping);
  CHECK(most_creeping > 1);
}

// Claim (ADR-0017's LV1 and LV7, on single strings): by its own partials a string is no further from the
// exact step than the engine's own string under its dashpot, over 1 ms, 20 ms and a tenth of a second, at a
// quarter of the damper's strength, at it and at four times it; also if it changes its coordinates to and fro
// a hundred times on the way or more. Method: strings at the host's rate, whose CBString runs by itself over
// the same bridge; the errors of the pushes and of the last state, each against 32 digits, and the mean of
// their ratios. (Strings in small steps: the whole piano's gate.)
TEMPLATE_TEST_CASE("own partials: nearer to the exact step than the engine's string", "[blocks][gate]",
                   Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  constexpr int kShort = B == 32 ? 64 : 48;  // whole blocks, some 1 ms
  /// So many samples, starts and strengths of the damper, and after how many blocks it goes to and fro (0:
  /// never).
  struct Runs {
    int samples, starts;
    double strength;
    int change;
  };
  const std::vector<Runs> all =
      kFull ? std::vector<Runs>{{kShort, 40, 1.0, 0}, {kShort, 40, 0.25, 0}, {kShort, 40, 4.0, 0},
                                {960, 40, 1.0, 0},    {960, 16, 0.25, 0},    {960, 16, 4.0, 0},
                                {4800, 8, 1.0, 0},    {4800, 8, 1.0, 48 / B}}
            : std::vector<Runs>{{kShort, 4, 1.0, 0}, {960, 2, 1.0, 1}};
  std::mt19937_64 rng(11);
  for (const Runs& runs : all) {
    double push_ratio = 0.0, state_ratio = 0.0;
    int changes = 0;
    for (int start = 0; start < runs.starts; ++start) {
      KeyString key(21 + start * 7 % 69, 2, 1);
      CBString<double>& engine = key.string;
      const double c = runs.strength * key.full;
      Both<B> both(engine, 1, 1.0);
      REQUIRE(both.find(c) == Status::ok);
      REQUIRE(engine.set_dashpot(c) == Status::ok);
      ExactDamped exact(engine, 1, 1.0);
      begin(rng, engine, both, exact);
      engine.set_boundary_state(0.0, exact.speed.hi);
      both.damped.store_state(engine, 0.0);
      const std::vector<double> d = bridge_moves(rng, runs.samples);
      double engine_off = 0.0, own_off = 0.0;
      double pushes[B] = {};
      both.own.head(exact.speed.hi, pushes);
      const int beta = engine.beta_port();
      for (int m = 0; m < runs.samples; ++m) {
        const int in_block = m % B;
        const double* moves = &d[static_cast<std::size_t>(m - in_block)];
        const Dd y = exact.step(d[static_cast<std::size_t>(m)], c);
        engine.bank().free_pass(nullptr);
        engine.hybrid_free();
        const double e = (engine.bank().flow_free(beta) - engine.bank().flow_now(beta)) * kFs;
        engine.apply(nullptr, d[static_cast<std::size_t>(m)]);
        engine_off += std::pow((Dd(e) - y).hi, 2.0);
        own_off += std::pow(
            (Dd(pushes[in_block]) + Dd(block_answer(both.own.answers().data(), moves, in_block)) - y).hi,
            2.0);
        if (in_block < B - 1) continue;
        both.own.tail(moves);
        if (runs.change > 0 && (m / B + 1) % runs.change == 0) {
          both.own.give(both.damped, engine.v_b());
          both.own.take(both.damped, engine.v_b());
          changes += start == 0 ? 1 : 0;
        }
        std::fill(std::begin(pushes), std::end(pushes), 0.0);
        both.own.head(engine.v_b(), pushes);
      }
      both.own.give(both.damped, engine.v_b());
      push_ratio += std::sqrt(own_off / engine_off);
      state_ratio +=
          off_by(exact, both.damped) / (state_error(
                                            exact, [&](int n) { return engine.bank().position(n); },
                                            [&](int n) { return engine.bank().velocity(n); }) /
                                        state_error(exact, [](int) { return 0.0; }, [](int) { return 0.0; }));
    }
    push_ratio /= runs.starts, state_ratio /= runs.starts;
    std::printf(
        "[blocks] own partials, B = %d, %d samples, %d starts, strength %g, to and fro %d times: error over "
        "the engine's %.2f in the pushes, %.2f in the state\n",
        B, runs.samples, runs.starts, runs.strength, changes, push_ratio, state_ratio);
    CHECK(push_ratio <= 1.1);
    CHECK(state_ratio <= 1.1);
    CHECK((runs.change == 0 || !kFull || changes >= 100));
  }
}

// ===========================================================================================================
// The bits and the rules
// ===========================================================================================================

// Claim: a build gives the same bits at every vector width. Method: every string of kStrings goes over to its
// own partials and back at the build's own width and at width 1, which is plain scalar code; compared bit by
// bit. (The blocks are a free string's: test_block_strings.cpp.)
TEST_CASE("own partials: the same bits at width 1", "[blocks][damper]") {
  constexpr int B = 16;
  std::mt19937_64 rng(31);
  int differ = 0, compared = 0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    Both<B> wide(key.string, key.steps, 0.9), narrow(key.string, key.steps, 0.9);
    REQUIRE(wide.find(key.full) == Status::ok);
    REQUIRE(narrow.find(key.full) == Status::ok);
    ExactDamped unused(key.string, key.steps, 0.9);
    begin(rng, key.string, wide, unused);
    const double speed = 0.3;
    wide.own.take(wide.damped, speed);
    narrow.own.take<1>(wide.damped, speed);
    double a[B] = {}, b[B] = {};
    wide.own.head(speed, a), narrow.own.head(speed, b);
    differ += std::memcmp(a, b, sizeof a) == 0 ? 0 : 1;
    wide.own.give(wide.damped, speed), narrow.own.give<1>(narrow.damped, speed);
    for (int n = 0; n < wide.partials; ++n, ++compared)
      differ += wide.damped.position(n) == narrow.damped.position(n) &&
                        wide.damped.velocity(n) == narrow.damped.velocity(n)
                    ? 0
                    : 1;
  }
  CHECK(differ == 0);
  CHECK(compared > 0);
}

// Claim: two strings that share a table have, when they change over in one pass, each the bits that it has by
// itself; at every vector width, with a weight and an end of its own each, and also if one of them or both
// are at rest over an end that stands. Method: every string of kStrings twice, struck in two ways or at rest,
// over and back one after the other, in one pass, and in one pass at width 1; each time from the same states,
// so that an error on the way over is not undone on the way back; the first block's pushes by their own
// partials, and the free partials' states, compared bit by bit.
TEST_CASE("own partials: two strings in one pass", "[blocks][damper]") {
  constexpr int B = 16;
  std::mt19937_64 rng(37);
  int differ = 0, compared = 0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    Both<B> first(key.string, key.steps, 0.9), second(key.string, key.steps, 0.6);
    REQUIRE(first.find(key.full) == Status::ok);
    REQUIRE(second.own.build(first.shape, second.weight) == Status::ok);  // the first one's partials
    const std::array<Both<B>*, 2> twin = {&first, &second};
    using Free = std::array<const bdsm::BlockPartials*, 2>;
    for (int still = 0; still < 4; ++still) {  // a bit for each string: it is at rest
      INFO("note " << which.note << ", at rest " << still);
      std::array<double, 2> speed = {0.3, -0.7};
      for (std::size_t d = 0; d < 2; ++d) {
        std::vector<double> q, v;
        strike(rng, key.string, q, v);
        const double size = (still >> d & 1) == 0 ? 1.0 : 0.0;
        speed[d] *= size;
        for (int n = 0; n < first.partials; ++n)
          twin[d]->damped.set_state(n, size * q[static_cast<std::size_t>(n)],
                                    size * v[static_cast<std::size_t>(n)]);
      }
      /// What the strings push in their next block, and then their states.
      const auto pushes = [&] {
        std::vector<double> all(2 * B);
        for (std::size_t d = 0; d < 2; ++d) twin[d]->own.head(speed[d], &all[d * B]);
        return all;
      };
      const auto states = [&] {
        std::vector<double> all;
        for (const Both<B>* const x : twin)
          for (int n = 0; n < x->partials; ++n)
            all.push_back(x->damped.position(n)), all.push_back(x->damped.velocity(n));
        return all;
      };
      const auto same = [&](const std::vector<double>& a, const std::vector<double>& b) {
        differ += std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0 ? 0 : 1;
        ++compared;
      };
      // 1. Over: by one pass, at both widths, and then each by itself, which is what they go back from.
      const Free from = {&first.damped, &second.damped};
      BlockOwnString<B>::take_both({&first.own, &second.own}, from, speed);
      const std::vector<double> over = pushes();
      BlockOwnString<B>::take_both<1>({&first.own, &second.own}, from, speed);
      const std::vector<double> narrow = pushes();
      for (std::size_t d = 0; d < 2; ++d) twin[d]->own.take(twin[d]->damped, speed[d]);
      const std::vector<double> alone = pushes();
      CHECK((std::any_of(alone.begin(), alone.end(), [](double x) { return x != 0.0; }) || still == 3));
      same(over, alone), same(narrow, alone);
      // 2. Back.
      const std::array<const BlockOwnString<B>*, 2> own = {&first.own, &second.own};
      for (std::size_t d = 0; d < 2; ++d) twin[d]->own.give(twin[d]->damped, speed[d]);
      const std::vector<double> by_itself = states();
      BlockOwnString<B>::give_both(own, {&first.damped, &second.damped}, speed);
      same(states(), by_itself);
      BlockOwnString<B>::give_both<1>(own, {&first.damped, &second.damped}, speed);
      same(states(), by_itself);
    }
  }
  CHECK(differ == 0);
  CHECK(compared > 0);
}

// Claim: how the states lie in memory is the caller's affair: two directions of a string that stand side by
// side in one array, as the full board's strings keep them (pair_body.hpp), change over and back to the bits
// of the strings in blocks, and every partial is put once each way. Method: each string of kStrings struck in
// two ways, over and back through functions that read and write such arrays, and by take_both() and
// give_both().
TEST_CASE("own partials: states that lie side by side", "[blocks][damper]") {
  constexpr int B = 16;
  std::mt19937_64 rng(41);
  int differ = 0, compared = 0;
  for (const Which& which : kStrings) {
    INFO("note " << which.note << ", " << which.points << " points");
    const KeyString key(which.note, which.points, which.steps);
    Both<B> first(key.string, key.steps, 0.9), second(key.string, key.steps, 0.6);
    REQUIRE(first.find(key.full) == Status::ok);
    REQUIRE(second.own.build(first.shape, second.weight) == Status::ok);
    const std::array<Both<B>*, 2> twin = {&first, &second};
    const std::array<double, 2> speed = {0.3, -0.7};
    const std::array<double, 2> end = {first.weight * speed[0], second.weight * speed[1]};
    /// Place and speed of partial n of string d, at [n][0][d] and [n][1][d].
    using Side = std::vector<std::array<std::array<double, 2>, 2>>;
    const auto N = static_cast<std::size_t>(first.partials);
    Side struck(N), own(N), back(N);
    std::vector<std::array<int, 2>> puts(N);
    const auto of = [](const Side& side, std::size_t what) {
      return
          [&side, what](std::size_t d, int n) noexcept { return side[static_cast<std::size_t>(n)][what][d]; };
    };
    const auto into = [&puts](Side& side) {
      return [&puts, &side](std::size_t d, int n, double q, double v) noexcept {
        const auto at = static_cast<std::size_t>(n);
        side[at][0][d] = q, side[at][1][d] = v;
        ++puts[at][d];
      };
    };
    for (std::size_t d = 0; d < 2; ++d) {
      std::vector<double> q, v;
      strike(rng, key.string, q, v);
      for (std::size_t n = 0; n < N; ++n) {
        struck[n][0][d] = q[n], struck[n][1][d] = v[n];
        twin[d]->damped.set_state(static_cast<int>(n), q[n], v[n]);
      }
    }
    std::vector<double> sums(16 * N);
    first.shape.to_own(of(struck, 0), of(struck, 1), end, std::array{sums.data(), sums.data() + 8 * N},
                       into(own));
    first.shape.to_free(of(own, 0), of(own, 1), end, into(back));
    CHECK(std::all_of(puts.begin(), puts.end(),
                      [](const std::array<int, 2>& n) { return n[0] == 2 && n[1] == 2; }));
    BlockOwnString<B>::take_both({&first.own, &second.own}, {&first.damped, &second.damped}, speed);
    BlockOwnString<B>::give_both({&first.own, &second.own}, {&first.damped, &second.damped}, speed);
    for (std::size_t d = 0; d < 2; ++d)
      for (std::size_t n = 0; n < N; ++n, ++compared) {
        const auto at = static_cast<int>(n);
        differ +=
            back[n][0][d] == twin[d]->damped.position(at) && back[n][1][d] == twin[d]->damped.velocity(at)
                ? 0
                : 1;
      }
  }
  CHECK(differ == 0);
  CHECK(compared > 0);
}

// Claim: energy_at_most() is above the energy of every state; and not far above when a string has rung for
// half a second under its damper, which is when somebody asks. (Right after a blow it can be thirty times
// the energy, and more over an end that moves, since the bound counts the end and the partials each by
// itself.) Method: for each string of kStrings the numbers most(k) against the rows' sums of |U' |M| U|, the
// energies between any two of the own partials' vectors, taken from the free partials' states that belong to
// them; the settled bend alone, for which the bound is the energy itself; forty struck states over an end
// that stands anywhere, and that moves at any speed; and a struck state, half a second later.
TEST_CASE("own partials: a bound on the energy", "[blocks][damper]") {
  constexpr int B = 16;
  std::mt19937_64 rng(17);
  std::uniform_real_distribution<double> any(-1.0, 1.0);
  double apart = 0.0, largest_weight = 0.0, farthest = 0.0;
  for (const Which& which : kStrings)
    for (const double strength : {1.0, 4.0}) {
      INFO("note " << which.note << ", " << which.points << " points, strength " << strength);
      const KeyString key(which.note, which.points, which.steps);
      const double w = 0.7;
      Both<B> both(key.string, key.steps, w);
      REQUIRE(both.find(strength * key.full) == Status::ok);
      const auto at = [](int k) noexcept { return static_cast<std::size_t>(k); };
      // 1. The weights. A vector's row holds sqrt(k_n) q_n and sqrt(m_n) v_n, so that the energy between two
      // is
      //    the sum of their products.
      const std::size_t two_N = 2 * at(both.partials);
      std::vector<std::vector<double>> U(two_N, std::vector<double>(two_N));
      for (int i = 0; i < 2 * both.partials; ++i) {
        both.shape.to_free(
            [i](std::size_t, int k) noexcept { return i == 2 * k ? 1.0 : 0.0; },
            [i](std::size_t, int k) noexcept { return i == 2 * k + 1 ? 1.0 : 0.0; }, std::array{0.0},
            [&both](std::size_t, int n, double q, double v) noexcept { both.damped.set_state(n, q, v); });
        for (int n = 0; n < both.partials; ++n) {
          const auto& bank = key.string.bank();
          U[at(i)][at(2 * n)] = std::sqrt(bank.c_q(n) / bank.y0(n)) * both.damped.position(n);
          U[at(i)][at(2 * n + 1)] = std::sqrt(bank.mass(n)) * both.damped.velocity(n);
        }
      }
      for (int k = 0; k < both.partials; ++k) {
        double most = 0.0;
        for (const int i : {2 * k, 2 * k + 1}) {
          double row = 0.0;
          for (const std::vector<double>& other : U)
            row += std::fabs(std::inner_product(other.begin(), other.end(), U[at(i)].begin(), 0.0));
          most = std::max(most, row);
        }
        apart = std::max(apart, std::fabs(both.shape.most(k) / most - 1.0));
        if (strength == 1.0) largest_weight = std::max(largest_weight, most);
      }
      // 2. The settled bend.
      both.damped.rest();
      both.own.take(both.damped, 0.0);
      both.own.give(both.damped, 0.3);
      const double bend = both.damped.energy(0.0, 0.0);
      CHECK(bend > 0.0);
      CHECK(std::fabs(both.own.energy_at_most(0.0, 0.3) / bend - 1.0) < 1e-12);
      // 3. Any state over any bridge.
      const auto check = [&](double u_b, double speed) {
        both.own.take(both.damped, speed);
        const double energy = both.damped.energy(u_b, w * speed);
        const double bound = both.own.energy_at_most(both.damped.end_energy(u_b, w * speed), speed);
        CHECK(energy > 0.0);
        CHECK(energy <= bound * (1.0 + 1e-12));
        return bound / energy;
      };
      std::vector<double> places, speeds;
      for (int start = 0; start < 40; ++start) {
        strike(rng, key.string, places, speeds);
        for (int n = 0; n < both.partials; ++n) both.damped.set_state(n, places[at(n)], speeds[at(n)]);
        (void)check(1e-4 * any(rng), start % 2 == 0 ? 0.0 : std::pow(10.0, 2.0 * any(rng) - 1.0));
      }
      // 4. Half a second later.
      if (strength != 1.0) continue;
      for (int n = 0; n < both.partials; ++n) both.damped.set_state(n, places[at(n)], speeds[at(n)]);
      both.own.take(both.damped, 0.0);
      for (int block = 0; block < static_cast<int>(0.5 * kFs) / B; ++block) {
        double pushes[B] = {};
        const double still[B] = {};
        both.own.head(0.0, pushes), both.own.tail(still);
      }
      both.own.give(both.damped, 0.0);
      farthest = std::max(farthest, check(0.0, 0.0));
    }
  std::printf(
      "[blocks] a bound on the energy: weights up to %.1f, off by %.1e at most; half a second after a blow "
      "the "
      "bound is up to %.2f times the energy\n",
      largest_weight, apart, farthest);
  CHECK(apart < 1e-12);
  CHECK(largest_weight < 40.0);
  CHECK(farthest < 8.0);
}

// Claim: a new state heals a string of one that is no number, the places behind its last partial included, on
// the way to its own partials and on the way back; at_rest() knows a string in which nothing moves, and one
// whose end alone moves is none. Method: a string whose partials do not fill their last chunk is given a move
// that is no number, and then a state; from there on it has the pushes of one that was never ill, bit by bit.
// Once the state is one at rest, which takes a way of its own, and once a struck one.
TEST_CASE("own partials: a string is healed of a state that is no number", "[blocks][damper]") {
  constexpr int B = 16;
  int note = 60;
  while (KeyString(note, 2, 2).string.bank().modes() % bdsm::kBlockLanes == 0) ++note;
  const KeyString key(note, 2, 2);
  Both<B> both(key.string, 2, 1.0);
  REQUIRE(both.find(key.full) == Status::ok);
  REQUIRE(both.damped.set_strength(key.full) == Status::ok);
  Both<B> well(key.string, 2, 1.0);
  REQUIRE(well.find(key.full) == Status::ok);
  REQUIRE(well.damped.set_strength(key.full) == Status::ok);
  CHECK(both.own.at_rest());
  CHECK(both.damped.at_rest());
  const double poison[B] = {std::numeric_limits<double>::quiet_NaN()}, moves[B] = {1e-3, 0.0, -2e-3};
  std::mt19937_64 rng(3);
  std::vector<double> q, v;
  strike(rng, key.string, q, v);
  for (const bool struck : {false, true}) {
    // 1. The string by its own partials, then its twin under the computed damper.
    double pushes[B] = {}, others[B] = {};
    both.own.head(0.0, pushes), both.own.tail(poison);
    both.damped.head(0.0, pushes), both.damped.tail(poison);
    CHECK_FALSE(both.own.at_rest());
    CHECK_FALSE(both.damped.at_rest());
    // 2. Each given the new state: the twin by its partials, and from it the string, and back.
    for (Both<B>* b : {&both, &well}) {
      for (int n = 0; n < b->partials; ++n) {
        const auto i = static_cast<std::size_t>(n);
        b->damped.set_state(n, struck ? q[i] : 0.0, struck ? v[i] : 0.0);
      }
      b->own.take(b->damped, 0.0);
      b->own.give(b->damped, 0.0);
    }
    CHECK(both.own.at_rest() == !struck);
    CHECK(both.damped.at_rest() == !struck);
    std::fill(std::begin(pushes), std::end(pushes), 0.0);
    for (int block = 0; block < 2; ++block) {
      both.own.head(0.0, pushes), both.own.tail(moves);
      well.own.head(0.0, others), well.own.tail(moves);
      both.damped.head(0.0, pushes), both.damped.tail(moves);
      well.damped.head(0.0, others), well.damped.tail(moves);
    }
    for (int m = 0; m < B; ++m) CHECK(pushes[m] == others[m]);
    CHECK((struck || pushes[0] != 0.0 || pushes[B - 1] != 0.0));
  }
  // 3. The end alone moves.
  both.damped.rest();
  both.own.take(both.damped, 0.1);
  CHECK_FALSE(both.own.at_rest());
}

// Claim: init takes exactly the bytes it says; init and build refuse what they cannot work with; same() tells
// two strings apart that differ in one number; and nothing on the audio path allocates (T5). Method: each by
// itself.
TEST_CASE("own partials: refusals, memory, and nothing allocates", "[blocks][damper][rt]") {
  constexpr int B = 16;
  constexpr double kInf = std::numeric_limits<double>::infinity();
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  const KeyString key(60, 2, 2);
  Both<B> both(key.string, 2, 1.0);
  const int partials = both.partials;

  // 1. Memory.
  for (const bool shape : {true, false}) {
    const std::size_t bytes =
        shape ? OwnPartials::required_bytes(partials) : BlockOwnString<B>::required_bytes(partials);
    bdsm::HeapArena arena(bytes), short_by_one(bytes - 1);
    OwnPartials p, homeless;
    BlockOwnString<B> s, nowhere;
    CHECK((shape ? p.init(arena, 0) : s.init(arena, 0)) == Status::invalid_argument);
    CHECK(arena.used() == 0);
    CHECK((shape ? p.init(arena, partials) : s.init(arena, partials)) == Status::ok);
    CHECK(arena.used() == bytes);
    CHECK((shape ? homeless.init(short_by_one, partials) : nowhere.init(short_by_one, partials)) ==
          Status::out_of_memory);
    CHECK(homeless.partials() == 0);
    CHECK(nowhere.partials() == 0);
  }
  CHECK(OwnPartials::required_bytes(0) == 0);
  CHECK(OwnPartials::scratch(0) == 0);
  CHECK(BlockOwnString<B>::required_bytes(0) == 0);

  // 2. Refusals.
  const bdsm::TouchSource source = both.damped.touch_source();
  const std::span<bdsm::la::Dd> work(both.scratch);
  CHECK(both.own.build(both.shape, 1.0) == Status::invalid_argument);  // nothing found yet
  CHECK(both.shape.build(source, key.full, work) == Status::ok);
  CHECK(both.shape.built());
  CHECK(both.shape.strength() == key.full);
  CHECK(both.own.build(both.shape, kNan) == Status::invalid_argument);
  CHECK(both.own.build(both.shape, 1.0) == Status::ok);
  for (const double c : {0.0, -1.0, kInf, kNan})
    CHECK(both.shape.build(source, c, work) == Status::invalid_argument);
  CHECK_FALSE(both.shape.built());
  CHECK(both.shape.build(source, key.full, work.first(work.size() - 1)) == Status::invalid_argument);
  bdsm::TouchSource other = source;
  other.places = 0;
  CHECK(both.shape.build(other, key.full, work) == Status::invalid_argument);
  other.places = 3;
  CHECK(both.shape.build(other, key.full, work) == Status::invalid_argument);
  const KeyString shorter(72, 2, 2);
  Both<B> fewer(shorter.string, 2, 1.0);
  CHECK(both.shape.build(fewer.damped.touch_source(), key.full, work) == Status::invalid_argument);

  // 3. The same string, whatever its weight, and others.
  Both<B> twin(key.string, 2, 0.5);
  CHECK(OwnPartials::same(source, twin.damped.touch_source()));
  CHECK_FALSE(OwnPartials::same(source, fewer.damped.touch_source()));
  const KeyString once(60, 2, 1), one_point(60, 1, 2);
  CHECK_FALSE(OwnPartials::same(source, Both<B>(once.string, 1, 1.0).damped.touch_source()));
  CHECK_FALSE(OwnPartials::same(source, Both<B>(one_point.string, 2, 1.0).damped.touch_source()));
  std::vector<double> moved(static_cast<std::size_t>(partials));
  std::copy(source.weight[1].begin(), source.weight[1].end(), moved.begin());
  moved[1] = std::nextafter(moved[1], 1.0);
  other = source;
  other.weight[1] = moved;
  CHECK_FALSE(OwnPartials::same(source, other));

  // 4. The audio path.
  REQUIRE(both.find(key.full) == Status::ok);
  REQUIRE(twin.own.build(both.shape, 0.5) == Status::ok);
  double pushes[B] = {};
  const double moves[B] = {1e-3};
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  both.own.take(both.damped, 1e-3);
  both.own.head(1e-3, pushes);
  both.own.tail(moves);
  both.own.give(both.damped, 2e-3);
  BlockOwnString<B>::take_both({&both.own, &twin.own}, {&both.damped, &twin.damped}, {1e-3, 2e-3});
  BlockOwnString<B>::give_both({&both.own, &twin.own}, {&both.damped, &twin.damped}, {1e-3, 2e-3});
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
  CHECK(std::isfinite(both.damped.position(0)));
}
