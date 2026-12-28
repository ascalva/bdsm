// -- Tests / dampers in blocks: against 32 digits, against the engine's strings, and in the piano ----------
// OBJECT:    the tests of junctions/block_damper.hpp and resonators/block_touch.hpp: a string under a
//            damper's felt that takes 8, 16 or 32 samples in one visit, beside the same string sample by
//            sample.
// INVARIANT: the reference is never the code under test: ExactDamped (block_rig.hpp) steps the partials and
//            finds the pulls one small step after the other with 32 digits, and the engine's strings step
//            themselves.
// ENFORCED:  by construction (ExactDamped counts in the tests' own numbers of 32 digits, exact/dd.hpp, and
//            shares no line with the tables' maker).
// SEE:       block_damper.hpp, block_touch.hpp (what is tested); test_block_strings.cpp (free strings in
//            blocks, whose bounds and methods are used here); test_damper_pair.cpp and
//            test_substep_dampers.cpp (the engine's own dampers); ADR-0017 3.2, 3.3, A.2.
//
// What could go wrong, and which case would show it.
//
//   the algebra: a sign, a power, a wrong distance in a short     "a damped block is the string's own small
//   sum, a lever of the wrong small step, a point mixed up with   steps"
//   the other
//   the pulls of the block before a tick made with the new        "a felt that moves"
//   strength, or the answers with the old
//   rounding worse than the engine's                              "nearer to the exact step", "the piano's
//                                                                 dampers in blocks"
//   a sum whose order depends on the vectors' width               "the same bits at width 1"
//   a number that a string does not take over from its twin       "a strength taken over from the twin"
//   the energy, the felt's loss, or the audit                     "an audited block balances"
//   pulls that somebody else has found, taken in or booked wrong  "pulls from outside"

#include <algorithm>
#include <array>
#include <cmath>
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
#include "bdsm/resonators/block_tables.hpp"
#include "bdsm/rt/arena.hpp"

#include "block_rig.hpp"
#include "rt_probe.hpp"

namespace {

using bdsm::block_answer;
using bdsm::BlockDampedString;
using bdsm::BlockString;
using bdsm::CBString;
using bdsm::Status;
using blockrig::bridge_moves;
using blockrig::Dd;
using blockrig::Eight;
using blockrig::ExactDamped;
using blockrig::impedance;
using blockrig::keys;
using blockrig::KeyString;
using blockrig::kFs;
using blockrig::kFull;
using blockrig::largest;
using blockrig::Sixteen;
using blockrig::state_error;
using blockrig::strike;
using blockrig::ThirtyTwo;

constexpr double kT = 1.0 / kFs;

/// A BlockDampedString of a key's string, at weight w, with its memory.
template <int B, int Lanes = bdsm::kBlockLanes>
struct Damped {
  Damped(const KeyString& key, double w)
      : arena(BlockDampedString<B>::required_bytes(key.string.bank().modes(), key.steps,
                                                   key.string.dashpot_points())) {
    REQUIRE(string.init(arena, key.string.bank().modes(), key.steps, key.string.dashpot_points()) ==
            Status::ok);
    REQUIRE(string.build(key.string, kT, w) == Status::ok);
  }
  bdsm::HeapArena arena;
  BlockDampedString<B, Lanes> string;
};

/// A string under a felt: which key, how many points, how many small steps (0: as the table says).
struct Which {
  int note, points, steps;
};
/// The bottom, the top and the middle of the damped keys, one point and two, one small step to five.
const std::vector<Which> kStrings = {{21, 2, 0}, {21, 1, 0}, {33, 2, 0}, {45, 2, 2}, {48, 2, 0}, {57, 1, 3},
                                     {60, 2, 0}, {64, 2, 0}, {69, 2, 4}, {76, 2, 0}, {81, 1, 2}, {84, 2, 5},
                                     {89, 2, 0}, {89, 2, 3}, {89, 1, 1}, {72, 2, 1}};

/// Sets block string and exact one to a struck state, and returns the row's speed they begin with.
template <class S>
double begin(std::mt19937_64& rng, const KeyString& key, S& s, ExactDamped& exact) {
  std::vector<double> q, v;
  strike(rng, key.string, q, v);
  for (int n = 0; n < s.partials(); ++n) {
    const auto i = static_cast<std::size_t>(n);
    s.set_state(n, q[i], v[i]), exact.q[i] = q[i], exact.v[i] = v[i];
  }
  const double speed = 1.5e-3;  // a row that moves already, so that a forgotten lever shows
  exact.speed = speed;
  return speed;
}

/// How far a block string's state is from the exact one, relative.
template <class S>
double off_by(const ExactDamped& exact, const S& s) {
  return state_error(
             exact, [&](int n) { return s.position(n); }, [&](int n) { return s.velocity(n); }) /
         state_error(exact, [](int) { return 0.0; }, [](int) { return 0.0; });
}

}  // namespace

// ===========================================================================================================
// Against the exact step
// ===========================================================================================================

// Claim: the head, the short sums, the felt's pulls and the tail together are the string's small steps under
// its felt, taken K B times. Method: strings from the bottom to the top of the damped keys, one and two
// points, one to five small steps a sample, at a hundredth of the damper's strength, at its own and at a
// hundred times it, 24 blocks from a struck state over a moving bridge: the push of every sample, the pull of
// every small step and the state at every block's end against the step in 32 digits. The pulls are as large
// as the felt is strong, so they are compared with the largest of the run.
TEMPLATE_TEST_CASE("dampers in blocks: a damped block is the string's own small steps", "[blocks][damper]",
                   Eight, Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(5);
  double worst_push = 0.0, worst_pull = 0.0, worst_state = 0.0;
  int slow = 0, chunks = 0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    const double w = 0.7;  // not 1, so that a forgotten weight shows
    Damped<B> blocks(key, w);
    BlockDampedString<B>& s = blocks.string;
    slow += s.slow_chunks(), chunks += s.chunks();
    for (const double strength : {0.01, 1.0, 100.0}) {
      INFO("note " << which.note << ", " << which.points << " points, " << key.steps
                   << " small steps, strength " << strength);
      const double c = strength * key.full;
      REQUIRE(s.set_strength(c) == Status::ok);
      ExactDamped exact(key.string, key.steps, w);
      const double speed = begin(rng, key, s, exact);
      const std::vector<double> d = bridge_moves(rng, 24 * B);
      std::vector<double> want, off, want_pull, off_pull;
      double pushes[B] = {};
      s.head(speed, pushes);
      double state = 0.0;
      for (int k = 0; k < 24; ++k) {
        const double* moves = &d[static_cast<std::size_t>(k * B)];
        std::vector<Dd> pulls;
        for (int m = 0; m < B; ++m) {
          const Dd y = exact.step(moves[m], c);
          want.push_back(y.hi);
          off.push_back((Dd(pushes[m]) + Dd(block_answer(s.answers().data(), moves, m)) - y).hi);
          for (int j = 0; j < key.steps; ++j)
            for (int p = 0; p < which.points; ++p)
              pulls.push_back(exact.pulls[static_cast<std::size_t>(p)][static_cast<std::size_t>(j)]);
        }
        s.settle(moves);
        for (int i = 0; i < B * key.steps; ++i)
          for (int p = 0; p < which.points; ++p) {
            const Dd e = pulls[static_cast<std::size_t>(i * which.points + p)];
            want_pull.push_back(e.hi), off_pull.push_back((Dd(s.pull(p, i)) - e).hi);
          }
        s.tail(moves);
        state = std::max(state, off_by(exact, s));
        std::fill(std::begin(pushes), std::end(pushes), 0.0);
        s.head(exact.speed.hi, pushes);
      }
      s.abandon();  // the last block, opened and not wanted
      CHECK(largest(off) / largest(want) < 2e-14);
      CHECK(largest(off_pull) / largest(want_pull) < 2e-14);
      CHECK(state < 1e-13);
      worst_push = std::max(worst_push, largest(off) / largest(want));
      worst_pull = std::max(worst_pull, largest(off_pull) / largest(want_pull));
      worst_state = std::max(worst_state, state);
    }
  }
  std::printf(
      "[blocks] B = %d under a felt, against 32 digits: pushes off by %.1e of the largest, pulls by %.1e, "
      "states by %.1e; %d of %d chunks by differences\n",
      B, worst_push, worst_pull, worst_state, slow, chunks);
  CHECK(slow > 0);
  CHECK(slow < chunks);
}

// Claim: the felt's strength may change at every control tick, and nothing before the tick notices: the block
// before it is finished with the old strength, the block after it begins with the new one, answers and all.
// Method: a pedal that lifts the damper, holds it half-way and drops it, a new strength every 32 samples,
// among them 0; blocks against the step in 32 digits. In between the string goes over to a free string's
// table and back while the damper is lifted, as it would in the piano.
TEMPLATE_TEST_CASE("dampers in blocks: a felt that moves", "[blocks][damper]", Eight, Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(17);
  const std::vector<double> pedal = {1.0, 0.7, 0.3, 0.05, 0.0, 0.0, 0.0, 0.02, 0.1, 0.1, 0.1, 0.6, 1.0, 1.0};
  double worst_push = 0.0, worst_state = 0.0;
  for (const Which& which : {Which{33, 2, 0}, Which{60, 2, 2}, Which{84, 2, 3}, Which{76, 1, 0}}) {
    const KeyString key(which.note, which.points, which.steps);
    INFO("note " << which.note);
    Damped<B> blocks(key, 1.0);
    BlockDampedString<B>& s = blocks.string;
    bdsm::HeapArena arena(BlockString<B>::required_bytes(s.partials()));
    BlockString<B> lifted;
    REQUIRE(lifted.init(arena, s.partials()) == Status::ok);
    REQUIRE(lifted.build(key.string, key.steps, kT, 1.0) == Status::ok);
    REQUIRE(s.set_strength(pedal[0] * key.full) == Status::ok);
    ExactDamped exact(key.string, key.steps, 1.0);
    const double speed = begin(rng, key, s, exact);
    const std::vector<double> d = bridge_moves(rng, 32 * static_cast<int>(pedal.size()));
    std::vector<double> want, off;
    double pushes[B] = {};
    s.head(speed, pushes);
    bool free = false;
    for (int m0 = 0; m0 < static_cast<int>(d.size()); m0 += B) {
      const double c = pedal[static_cast<std::size_t>(m0 / 32)] * key.full;
      const double* moves = &d[static_cast<std::size_t>(m0)];
      const std::array<double, B> answers = free ? lifted.answers() : s.answers();
      for (int m = 0; m < B; ++m) {
        const Dd y = exact.step(moves[m], c);
        want.push_back(y.hi);
        off.push_back((Dd(pushes[m]) + Dd(block_answer(answers.data(), moves, m)) - y).hi);
      }
      std::fill(std::begin(pushes), std::end(pushes), 0.0);
      const auto next = static_cast<std::size_t>((m0 + B) / 32);
      const bool tick = (m0 + B) % 32 == 0 && next < pedal.size();
      const double c1 = tick ? pedal[next] * key.full : c;
      // The end of the block, in the table that it was computed in; then the other one, if the damper has
      // left the string or come back.
      if (free) {
        lifted.tail(moves);
        worst_state = std::max(worst_state, off_by(exact, lifted));
        if (c1 > 0.0) {
          s.copy_state(lifted);
          REQUIRE(s.set_strength(c1) == Status::ok);
          free = false;
        }
      } else {
        if (tick) {
          CHECK(s.set_strength(c1) == Status::not_ready);
          s.settle(moves);
          REQUIRE(s.set_strength(c1) == Status::ok);
        }
        s.tail(moves);
        worst_state = std::max(worst_state, off_by(exact, s));
        if (c1 == 0.0) lifted.copy_state(s), free = true;
      }
      if (free)
        lifted.head(pushes);
      else
        s.head(exact.speed.hi, pushes);
    }
    worst_push = std::max(worst_push, largest(off) / largest(want));
  }
  std::printf("[blocks] B = %d, a pedal that moves: pushes off by %.1e of the largest, states by %.1e\n", B,
              worst_push, worst_state);
  CHECK(worst_push < 2e-14);
  CHECK(worst_state < 1e-13);
}

// Claim (ADR-0003's accuracy gate, on single strings): blocks are no further from the exact step than the
// engine's own string under its dashpot, over 1 ms (64 samples in blocks of 32), 20 ms and a tenth of a
// second. Method: strings at the
// host's rate, whose CBString runs by itself over the same bridge; 40 starts; the errors of the pushes and of
// the last state, each against 32 digits, and the mean of their ratio. (Strings in small steps: the whole
// piano, below.)
TEMPLATE_TEST_CASE("dampers in blocks: nearer to the exact step than the engine's string", "[blocks][gate]",
                   Eight, Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(11);
  const int starts = kFull ? 40 : 4;
  for (const int samples : {B == 32 ? 64 : 48, 960, kFull ? 4800 : 960}) {
    double push_ratio = 0.0, state_ratio = 0.0;
    int runs = 0;
    for (int start = 0; start < (samples > 960 ? starts / 5 : starts); ++start) {
      KeyString key(21 + start * 7 % 69, 2, 1);
      CBString<double>& engine = key.string;
      Damped<B> blocks(key, 1.0);
      BlockDampedString<B>& s = blocks.string;
      REQUIRE(s.set_strength(key.full) == Status::ok);
      REQUIRE(engine.set_dashpot(key.full) == Status::ok);
      ExactDamped exact(engine, 1, 1.0);
      const double speed = begin(rng, key, s, exact);
      engine.set_boundary_state(0.0, speed);
      s.store_state(engine, 0.0);
      const std::vector<double> d = bridge_moves(rng, samples);
      double engine_off = 0.0, blocks_off = 0.0;
      double pushes[B] = {};
      s.head(speed, pushes);
      const int beta = engine.beta_port();
      for (int m = 0; m < samples; ++m) {
        const int in_block = m % B;
        const double* moves = &d[static_cast<std::size_t>(m - in_block)];
        const Dd y = exact.step(d[static_cast<std::size_t>(m)], key.full);
        engine.bank().free_pass(nullptr);
        engine.hybrid_free();
        const double e = (engine.bank().flow_free(beta) - engine.bank().flow_now(beta)) * kFs;
        engine.apply(nullptr, d[static_cast<std::size_t>(m)]);
        engine_off += std::pow((Dd(e) - y).hi, 2.0);
        blocks_off += std::pow(
            (Dd(pushes[in_block]) + Dd(block_answer(s.answers().data(), moves, in_block)) - y).hi, 2.0);
        if (in_block == B - 1) {
          std::fill(std::begin(pushes), std::end(pushes), 0.0);
          s.tail_head(moves, engine.v_b(), pushes);
        }
      }
      push_ratio += std::sqrt(blocks_off / engine_off);
      state_ratio +=
          off_by(exact, s) / (state_error(
                                  exact, [&](int n) { return engine.bank().position(n); },
                                  [&](int n) { return engine.bank().velocity(n); }) /
                              state_error(exact, [](int) { return 0.0; }, [](int) { return 0.0; }));
      ++runs;
    }
    push_ratio /= runs, state_ratio /= runs;
    std::printf(
        "[blocks] B = %d under a felt, %d samples, %d starts: error over the engine's %.2f in the pushes, "
        "%.2f "
        "in the state\n",
        B, samples, runs, push_ratio, state_ratio);
    CHECK(push_ratio <= 1.1);
    CHECK(state_ratio <= 1.1);
  }
}

// Claim: pulls that somebody else has found go into the string as they are, by the tail and by the audit's
// walk, which finds what they took from the pull and the speed of its point: more than 0 for a felt's own,
// and less for one that pushes the string along; the string's own pulls handed back to it leave the state
// that it finds by itself, to the bit. It makes no difference in which order the pulls stand in memory, nor
// that the felt gets its strength for the next block before this one is over. Method: strings of kStrings,
// 12 blocks over a moving bridge, by turns with pulls that go half as far again beside the felt's, with pulls
// of any sign, and with the felt's own, in three orders and every other time with another strength in
// between; the state against the step in 32 digits under the same pulls; the balance of every sample.
TEMPLATE_TEST_CASE("dampers in blocks: pulls from outside", "[blocks][damper][energy]", Eight, Sixteen,
                   ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(53);
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  double worst_state = 0.0, worst_balance = 0.0, worst_loss = 0.0, least = 0.0;
  int differ = 0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    INFO("note " << which.note << ", " << which.points << " points, " << key.steps << " small steps");
    const double w = 0.7;
    Damped<B> blocks(key, w), beside(key, w);
    BlockDampedString<B>& s = blocks.string;
    BlockDampedString<B>& twin = beside.string;
    REQUIRE(s.set_strength(key.full) == Status::ok);
    REQUIRE(twin.set_strength(key.full) == Status::ok);
    ExactDamped exact(key.string, key.steps, w);
    double speed = begin(rng, key, s, exact);
    double u_b = 1e-6, v_b = w * speed;  // the end's place and speed
    const std::vector<double> d = bridge_moves(rng, 12 * B);
    const auto points = static_cast<std::size_t>(which.points);
    const int F = B * key.steps;
    const auto all = static_cast<std::size_t>(F);
    // Where the pulls stand: the points of a small step beside each other; a point's small steps beside each
    // other; and those with a gap, for the string's other direction of motion (pair_damper.hpp).
    struct Order {
      std::size_t apart, every;
    };
    const std::array<Order, 3> orders{{{1, points}, {all, 1}, {2 * all, 2}}};
    for (int k = 0; k < 12; ++k) {
      const double* moves = &d[static_cast<std::size_t>(k * B)];
      double pushes[B] = {};
      twin.copy_state(s);
      s.head(speed, pushes), twin.head(speed, pushes);
      // 1. The pulls.
      s.settle(moves);
      const double own = s.lost();
      double most = 0.0;
      for (int p = 0; p < which.points; ++p)
        for (int i = 0; i < F; ++i) most = std::max(most, std::fabs(s.pull(p, i)));
      const Order order = orders[static_cast<std::size_t>(k / 3 % 3)];
      const auto place = [order](std::size_t p, int i) {
        return p * order.apart + static_cast<std::size_t>(i) * order.every;
      };
      std::vector<double> e(2 * points * all, std::numeric_limits<double>::quiet_NaN());
      for (int p = 0; p < which.points; ++p)
        for (int i = 0; i < F; ++i)
          e[place(static_cast<std::size_t>(p), i)] = k % 3 == 0   ? s.pull(p, i) * (1.0 + 0.5 * u(rng))
                                                     : k % 3 == 1 ? most * u(rng)
                                                                  : s.pull(p, i);
      s.settle_as(e.data(), order.apart, order.every);
      CHECK(s.lost() == 0.0);
      CHECK(s.pull(which.points - 1, F - 1) == e[place(points - 1, F - 1)]);
      if (k % 2 == 1) REQUIRE(s.set_strength(0.3 * key.full) == Status::ok);
      // 2. The block, and the step in 32 digits under the same pulls.
      bdsm::BlockAudit<B> audit;
      s.audited_tail(moves, u_b, v_b, audit);
      double felt = 0.0;
      for (int m = 0; m < B; ++m) {
        ExactDamped::Pulls now{};
        for (int j = 0; j < key.steps; ++j)
          for (std::size_t p = 0; p < points; ++p)
            now[p][static_cast<std::size_t>(j)] = e[place(p, key.steps * m + j)];
        (void)exact.step_under(moves[m], now);
        const auto i = static_cast<std::size_t>(m);
        const double work = kT * audit.reaction[i] * audit.end_speed[i];
        const double lost = audit.dissipated[i] + audit.felt[i];
        const double scale = audit.energy[i] + audit.energy[i + 1] + std::fabs(work) + audit.dissipated[i] +
                             std::fabs(audit.felt[i]);
        worst_balance =
            std::max(worst_balance, std::fabs(audit.energy[i + 1] - audit.energy[i] - work + lost) / scale);
        least = std::min(least, audit.felt[i] / scale);
        felt += audit.felt[i];
        u_b += 0.5 * kT * (2.0 * v_b + w * moves[m]), v_b += w * moves[m];
      }
      speed = exact.speed.hi;
      worst_state = std::max({worst_state, off_by(exact, s), audit.apart});
      REQUIRE(s.set_strength(key.full) == Status::ok);
      // 3. The string's own pulls, handed back: the state that it finds by itself, and the felt's loss.
      if (k % 3 != 2) continue;
      twin.tail(moves);
      for (int n = 0; n < s.partials(); ++n)
        differ += s.position(n) == twin.position(n) && s.velocity(n) == twin.velocity(n) ? 0 : 1;
      worst_loss = std::max(worst_loss, std::fabs(felt - own) / own);
    }
  }
  std::printf(
      "[blocks] B = %d, pulls from outside: states off by %.1e, balance to %.1e, a felt's own loss to %.1e; "
      "a "
      "pull gives up to %.0e of what is there\n",
      B, worst_state, worst_balance, worst_loss, -least);
  CHECK(worst_state < 1e-13);
  CHECK(worst_balance < 1e-13);
  CHECK(worst_loss < 1e-11);
  CHECK(differ == 0);
  CHECK(least < 0.0);
}

// ===========================================================================================================
// Beside the engine's piano
// ===========================================================================================================

// Claim (ADR-0017 3.2): in the whole piano every string under its damper can go in blocks, those of keys in
// small steps too: after a second every partial's place and speed lie within 7e-12 of the largest, and the
// errors are no larger than the engine's. Method: ten loud notes are held without the pedal, so that their
// own dampers are up and all others lie on their strings, which the bridge moves; once the hammers are away
// every damped string is taken over and fed the motion of its end as the engine's bridge makes it, sample by
// sample. Beside some of them runs the step in 32 digits, from the same state, over the same motion.
TEST_CASE("dampers in blocks: the piano's dampers in blocks", "[blocks][damper][piano]") {
  constexpr int B = 16;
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
  run(kFull ? 24000 : 9600, chord);

  /// One polarization: where the engine has it, and the same in blocks.
  struct Pair {
    int k, i, pol;
    const bdsm::SubstepString<double>* sub;  ///< its group's record, or nullptr
    std::unique_ptr<bdsm::HeapArena> arena;
    std::unique_ptr<BlockDampedString<B>> string;
    std::unique_ptr<ExactDamped> exact;  ///< for some of them
    double c = 0.0;                      ///< the felt's strength
    double v = 0.0;                      ///< the end's speed at the last sample
    double moves[B] = {};
    double pushes[B] = {};
  };
  std::vector<Pair> all;
  const bdsm::Cluster<double>& cluster = piano->cluster();
  int groups = 0, substepped = 0;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
    const bool sub = piano->substepped(k);
    for (int i = 0; i < piano->unison(k); ++i)
      for (int pol = 0; pol < 2; ++pol) {
        const bdsm::SubstepString<double>* st = nullptr;
        if (sub) {
          const auto& g = cluster.substep_group(groups);
          for (int s = 0; s < g.strings(); ++s)
            if (g.string(s).fast == 2 * i + pol) st = &g.string(s);
          REQUIRE(st != nullptr);
        }
        const CBString<double>& e = piano->string(k, i, pol);
        if (!e.dashpot_engaged()) continue;  // no damper, or one that a held key has lifted
        REQUIRE(e.dashpot_points() == 2);
        const int steps = std::max(spec.keys[k].key.substeps, 1);
        Pair p{k, i, pol, st, nullptr, std::make_unique<BlockDampedString<B>>(), nullptr};
        const int partials = e.bank().modes();
        p.arena = std::make_unique<bdsm::HeapArena>(BlockDampedString<B>::required_bytes(partials, steps, 2));
        REQUIRE(p.string->init(*p.arena, partials, steps, 2) == Status::ok);
        REQUIRE(p.string->build(e, kT, 1.0) == Status::ok);
        p.c = e.dashpot();
        REQUIRE(p.string->set_strength(p.c) == Status::ok);
        p.v = st != nullptr ? st->slow.v_b : e.v_b();
        p.string->load_state(e, st != nullptr ? st->slow.v_b - st->vhat : 0.0);
        if (all.size() % 9 == 0) {
          p.exact = std::make_unique<ExactDamped>(e, steps, 1.0);
          p.exact->speed = p.v;
          for (int n = 0; n < partials; ++n) {
            const auto at = static_cast<std::size_t>(n);
            p.exact->q[at] = p.string->position(n), p.exact->v[at] = p.string->velocity(n);
          }
        }
        p.string->head(p.v, p.pushes);
        substepped += st != nullptr ? 1 : 0;
        all.push_back(std::move(p));
      }
    groups += sub ? 1 : 0;
  }
  CHECK(all.size() > 280);
  CHECK(substepped > 100);

  const int blocks = kFull ? 3000 : 60;
  double worst_q = 0.0, worst_v = 0.0, worst_energy = 0.0;
  for (int n = 0; n < blocks; ++n) {
    for (int m = 0; m < B; ++m) {
      run(1, {});
      for (Pair& p : all) {
        const double now = p.sub != nullptr ? p.sub->slow.v_b : piano->string(p.k, p.i, p.pol).v_b();
        p.moves[m] = now - p.v;
        p.v = now;
        if (p.exact != nullptr && n < 300) (void)p.exact->step(p.moves[m], p.c);
      }
    }
    // Every one of its 16 samples the damper lay as it did.
    for (Pair& p : all) {
      std::fill(std::begin(p.pushes), std::end(p.pushes), 0.0);
      p.string->tail_head(p.moves, p.v, p.pushes);
    }
    if (n == std::min(blocks, 300) - 1) {
      double ratio = 0.0, highest = 0.0;
      int runs = 0;
      for (const Pair& p : all) {
        if (p.exact == nullptr) continue;
        const CBString<double>& e = piano->string(p.k, p.i, p.pol);
        const double held = p.sub != nullptr ? p.sub->slow.v_b - p.sub->vhat : 0.0;
        const double engine = state_error(
            *p.exact, [&](int j) { return e.bank().position(j); },
            [&](int j) {
              return e.bank().velocity(j) - e.bank().weight(e.beta_port(), j) / e.bank().mass(j) * held;
            });
        const double mine = state_error(
            *p.exact, [&](int j) { return p.string->position(j); },
            [&](int j) { return p.string->velocity(j); });
        ratio += mine / engine, highest = std::max(highest, mine / engine), ++runs;
      }
      std::printf(
          "[blocks] %d of the piano's damped strings against 32 digits after %d samples: error over the "
          "engine's "
          "%.2f in the mean, %.2f at most\n",
          runs, (n + 1) * B, ratio / runs, highest);
      CHECK(ratio / runs <= 1.1);
    }
    if (n % 100 != 99 && n != blocks - 1) continue;
    double off_q = 0.0, off_v = 0.0, top_q = 0.0, top_v = 0.0;
    for (const Pair& p : all) {
      const CBString<double>& e = piano->string(p.k, p.i, p.pol);
      const BlockDampedString<B>& s = *p.string;
      const double held = p.sub != nullptr ? p.sub->slow.v_b - p.sub->vhat : 0.0;
      for (int j = 0; j < s.partials(); ++j) {
        const double v = e.bank().velocity(j) - e.bank().weight(e.beta_port(), j) / e.bank().mass(j) * held;
        off_q = std::max(off_q, std::fabs(e.bank().position(j) - s.position(j)));
        off_v = std::max(off_v, std::fabs(v - s.velocity(j)));
        top_q = std::max(top_q, std::fabs(s.position(j))), top_v = std::max(top_v, std::fabs(s.velocity(j)));
      }
      const double u = p.sub != nullptr ? p.sub->slow.u_b : e.u_b();
      const double engine = piano->string_energy(p.k, p.i, p.pol);
      worst_energy = std::max(worst_energy, std::fabs(s.energy(u, p.v) - engine) / std::max(engine, 1e-9));
    }
    worst_q = std::max(worst_q, off_q / top_q), worst_v = std::max(worst_v, off_v / top_v);
  }
  std::printf(
      "[blocks] %zu strings of the piano under their dampers, %d of them in small steps, %d samples: places "
      "off "
      "by %.1e of the largest, speeds by %.1e, energies by %.1e of their own\n",
      all.size(), substepped, blocks * B, worst_q, worst_v, worst_energy);
  CHECK(worst_q < 7e-12);
  CHECK(worst_v < 7e-12);
  CHECK(worst_energy < 1e-9);
}

// ===========================================================================================================
// The kernels' bits, the edges and the rules
// ===========================================================================================================

// Claim: a build gives the same bits at every vector width, and the inert places that fill a string's last
// chunk stay at rest. Method: the same strings twice, at the build's own width and at width 1, which is plain
// scalar code, through 40 blocks with a felt that moves at every tick: answers, pushes, pulls and tables
// compared bit by bit.
TEMPLATE_TEST_CASE("dampers in blocks: the same bits at width 1", "[blocks][damper]", Eight, Sixteen,
                   ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(31);
  int differ = 0, inert = 0, moving = 0;
  const auto same = [&differ](const void* a, const void* b, std::size_t bytes) {
    differ += std::memcmp(a, b, bytes) == 0 ? 0 : 1;
  };
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    Damped<B> wide(key, 0.9);
    Damped<B, 1> narrow(key, 0.9);
    BlockDampedString<B>& a = wide.string;
    BlockDampedString<B, 1>& b = narrow.string;
    ExactDamped unused(key.string, key.steps, 0.9);
    double speed = begin(rng, key, a, unused);
    b.copy_state(a);
    const std::vector<double> d = bridge_moves(rng, 40 * B);
    for (int k = 0; k < 40; ++k) {
      const double c = key.full * std::fabs(std::cos(0.4 * (k * B / 32)));
      REQUIRE(a.set_strength(c) == Status::ok);
      REQUIRE(b.set_strength(c) == Status::ok);
      same(a.answers().data(), b.answers().data(), sizeof a.answers());
      const double* moves = &d[static_cast<std::size_t>(k * B)];
      double push_a[B] = {}, push_b[B] = {};
      a.head(speed, push_a), b.head(speed, push_b);
      same(push_a, push_b, sizeof push_a);
      a.tail(moves), b.tail(moves);
      for (int p = 0; p < which.points; ++p)
        for (int i = 0; i < key.steps * B; ++i) differ += a.pull(p, i) == b.pull(p, i) ? 0 : 1;
      same(a.table().data(), b.table().data(), a.table().size_bytes());
      for (int m = 0; m < B; ++m) speed += moves[m];
    }
    for (int n = a.partials(); n < b.chunks() * bdsm::kBlockLanes; ++n, ++inert)
      moving += b.position(n) == 0.0 && b.velocity(n) == 0.0 ? 0 : 1;
  }
  CHECK(differ == 0);
  CHECK(inert > 0);
  CHECK(moving == 0);
}

// Claim: a string that takes a strength over from its twin (set_strength_as) has the bits of one that has
// worked it out: its answers, its pushes, its pulls and its state. Method: every string of kStrings three
// times, struck alike, 40 blocks over a moving bridge under a felt that moves at every other block: one works
// each strength out, one takes it over from the first, which has a block open by then, and one from the
// second, so that a number which is not passed on would show.
TEST_CASE("dampers in blocks: a strength taken over from the twin", "[blocks][damper]") {
  constexpr int B = 16;
  std::mt19937_64 rng(43);
  int differ = 0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    Damped<B> worked_out(key, 0.9), taken_over(key, 0.9), once_more(key, 0.9);
    const std::array<BlockDampedString<B>*, 3> string = {&worked_out.string, &taken_over.string,
                                                         &once_more.string};
    ExactDamped unused(key.string, key.steps, 0.9);
    double speed = begin(rng, key, *string[0], unused);
    for (std::size_t i = 1; i < 3; ++i) string[i]->copy_state(*string[0]);
    const std::vector<double> d = bridge_moves(rng, 40 * B);
    for (int k = 0; k < 40; ++k) {
      const double* moves = &d[static_cast<std::size_t>(k * B)];
      std::array<std::array<double, B>, 3> push{};
      for (std::size_t i = 0; i < 3; ++i) {
        if (i == 0)
          REQUIRE(string[0]->set_strength(key.full * std::fabs(std::cos(0.4 * (k / 2)))) == Status::ok);
        if (i > 0) REQUIRE(string[i]->set_strength_as(*string[i - 1]) == Status::ok);
        string[i]->head(speed, push[i].data());
      }
      for (std::size_t i = 0; i < 3; ++i) string[i]->tail(moves);
      for (std::size_t i = 1; i < 3; ++i) {
        differ += string[i]->strength() == string[0]->strength() ? 0 : 1;
        differ += string[i]->answers() == string[0]->answers() && push[i] == push[0] ? 0 : 1;
        for (int p = 0; p < which.points; ++p)
          for (int j = 0; j < key.steps * B; ++j)
            differ += string[i]->pull(p, j) == string[0]->pull(p, j) ? 0 : 1;
        differ += std::memcmp(string[i]->table().data(), string[0]->table().data(),
                              string[0]->table().size_bytes()) == 0
                      ? 0
                      : 1;
      }
      for (int m = 0; m < B; ++m) speed += moves[m];
    }
  }
  CHECK(differ == 0);
}

// Claim: init takes exactly the bytes it says; init, build, set_strength and set_strength_as refuse what they
// cannot work with, and a refused call changes nothing. Method: each refusal by itself.
TEST_CASE("dampers in blocks: refusals change nothing, and the memory is exact", "[blocks][damper]") {
  constexpr int B = 16;
  constexpr double kInf = std::numeric_limits<double>::infinity();
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  using S = BlockDampedString<B>;
  KeyString key(60, 2, 2);
  const int partials = key.string.bank().modes();
  const std::size_t bytes = S::required_bytes(partials, 2, 2);
  CHECK(S::required_bytes(0, 2, 2) == 0);
  CHECK(S::required_bytes(partials, 0, 2) == 0);
  CHECK(S::required_bytes(partials, bdsm::kMaxTouchSteps + 1, 2) == 0);
  CHECK(S::required_bytes(partials, 2, 3) == 0);

  bdsm::HeapArena arena(bytes), short_by_one(bytes - 1);
  S s, homeless;
  CHECK(s.init(arena, 0, 2, 2) == Status::invalid_argument);
  CHECK(s.init(arena, partials, bdsm::kMaxTouchSteps + 1, 2) == Status::invalid_argument);
  CHECK(s.init(arena, partials, 2, 0) == Status::invalid_argument);
  CHECK(arena.used() == 0);
  CHECK(homeless.init(short_by_one, partials, 2, 2) == Status::out_of_memory);
  CHECK(homeless.partials() == 0);
  CHECK(homeless.build(key.string, kT, 1.0) == Status::invalid_argument);
  CHECK(homeless.set_strength(1.0) == Status::not_ready);
  REQUIRE(s.init(arena, partials, 2, 2) == Status::ok);
  CHECK(arena.used() == bytes);
  CHECK_FALSE(s.built());
  CHECK(s.set_strength(1.0) == Status::not_ready);
  REQUIRE(s.build(key.string, kT, 1.0) == Status::ok);
  CHECK(s.built());
  CHECK(s.strength() == 0.0);

  const std::vector<double> before(s.table().begin(), s.table().end());
  const auto refused = [&](const CBString<double>& string, double sample, double weight) {
    return s.build(string, sample, weight) == Status::invalid_argument &&
           std::equal(before.begin(), before.end(), s.table().begin());
  };
  CHECK(refused(key.string, 0.0, 1.0));
  CHECK(refused(key.string, kInf, 1.0));
  CHECK(refused(key.string, kT, kNan));
  CHECK(refused(KeyString(45, 2, 2).string, kT, 1.0));  // another number of partials
  CHECK(refused(KeyString(60, 1, 2).string, kT, 1.0));  // a felt of one point
  CHECK(refused(KeyString(60, 0, 2).string, kT, 1.0));  // none at all
  // The points of a string without the added partial hand their pulls to the bridge at once (ADR-0016).
  KeyString plain(60, 2, 2);
  REQUIRE(plain.string.set_added_mode(0) == Status::ok);
  REQUIRE(plain.string.prepare() == Status::ok);
  CHECK(refused(plain.string, kT, 1.0));
  key.string.bank().set_weight(0, 0, 0.5);  // changed, and not prepared since
  CHECK(refused(key.string, kT, 1.0));

  REQUIRE(s.set_strength(0.7) == Status::ok);
  const std::array<double, B> answers = s.answers();
  CHECK(s.set_strength(-1.0) == Status::invalid_argument);
  CHECK(s.set_strength(kNan) == Status::invalid_argument);
  double pushes[B] = {};
  const double moves[B] = {};
  s.head(0.0, pushes);
  CHECK(s.set_strength(0.2) == Status::not_ready);  // the open block's pulls would be made of both
  CHECK(s.strength() == 0.7);
  CHECK(s.answers() == answers);
  s.settle(moves);
  CHECK(s.set_strength(0.2) == Status::ok);
  CHECK(s.answers() != answers);
  s.tail(moves);
  s.head(0.0, pushes);
  s.abandon();
  CHECK(s.set_strength(0.7) == Status::ok);
  CHECK(s.answers() == answers);

  // From another string: one of the same sizes that is built, and not while a block is open.
  Damped<B> longer(KeyString(45, 2, 2), 1.0), one_point(KeyString(60, 1, 2), 1.0),
      other_steps(KeyString(60, 2, 3), 1.0), twin(KeyString(60, 2, 2), 1.0);
  bdsm::HeapArena third(bytes);
  S not_built;
  REQUIRE(not_built.init(third, partials, 2, 2) == Status::ok);
  for (const S* const like : {&longer.string, &one_point.string, &other_steps.string, &not_built, &homeless})
    CHECK(s.set_strength_as(*like) == Status::invalid_argument);
  CHECK(not_built.set_strength_as(s) == Status::not_ready);
  REQUIRE(twin.string.set_strength(0.2) == Status::ok);
  s.head(0.0, pushes);
  CHECK(s.set_strength_as(twin.string) == Status::not_ready);
  CHECK(s.strength() == 0.7);
  CHECK(s.answers() == answers);
  s.abandon();
  CHECK(s.set_strength_as(twin.string) == Status::ok);
  CHECK(s.strength() == 0.2);
  CHECK(s.answers() == twin.string.answers());
}

// Claim: a lifted damper leaves the free string: the same answers, and the same pushes and states but for
// rounding. A head adds to what its row holds. Nothing on the audio path allocates (T5). Method: one string
// in small steps in both kinds of table, 20 blocks; then each call once under the watch.
TEST_CASE("dampers in blocks: a lifted damper is a free string, nothing allocates", "[blocks][damper][rt]") {
  constexpr int B = 16;
  std::mt19937_64 rng(41);
  KeyString key(72, 2, 2);
  Damped<B> damped(key, 1.0);
  BlockDampedString<B>& s = damped.string;
  bdsm::HeapArena arena(BlockString<B>::required_bytes(s.partials()));
  BlockString<B> free;
  REQUIRE(free.init(arena, s.partials()) == Status::ok);
  REQUIRE(free.build(key.string, 2, kT, 1.0) == Status::ok);
  CHECK(s.answers() == free.answers());
  ExactDamped unused(key.string, 2, 1.0);
  double speed = begin(rng, key, s, unused);
  free.copy_state(s);
  const std::vector<double> d = bridge_moves(rng, 20 * B);
  double off = 0.0, most = 0.0;
  for (int k = 0; k < 20; ++k) {
    double a[B] = {}, b[B];
    std::fill(std::begin(b), std::end(b), 3.0);
    s.head(speed, a), free.head(b);
    for (int m = 0; m < B; ++m)
      off = std::max(off, std::fabs(a[m] - (b[m] - 3.0))), most = std::max(most, std::fabs(a[m]));
    const double* moves = &d[static_cast<std::size_t>(k * B)];
    s.tail(moves), free.tail(moves);
    CHECK(s.lost() == 0.0);
    for (int m = 0; m < B; ++m) speed += moves[m];
  }
  CHECK(off < 1e-13 * most + 2e-15);

  Damped<B> twin(key, 1.0);
  bdsm::BlockAudit<B> audit;
  double pushes[B] = {}, sum = 0.0;
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  (void)s.set_strength(key.full);
  s.load_state(key.string, 0.1);
  s.head(speed, pushes);
  s.settle(d.data());
  sum += s.lost() + s.energy(0.0, 0.0) + s.pull(1, 3);
  (void)s.set_strength(0.5 * key.full);
  (void)s.set_strength_as(twin.string);
  s.tail(d.data());
  s.head(speed, pushes);
  s.tail_head(d.data(), speed, pushes);
  s.audited_tail(d.data(), 0.0, 0.0, audit);
  s.head(speed, pushes);
  s.settle_as(d.data(), 1, 2);
  s.tail(d.data());
  s.store_state(key.string, 0.1);
  s.copy_state(free);
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
  CHECK(std::isfinite(sum));
}

// ===========================================================================================================
// Energy
// ===========================================================================================================

// Claim: an audited block balances in every sample: what the string gains is the bridge's work less what the
// partials and the felt lose (ADR-0001 3.2, ADR-0002 Q3); the felt only takes; and what the short sums say it
// took in the block is what the walk finds. Method: every kind of string of kStrings, 40 blocks each, the
// strength changing at every tick; the balance relative to the step's scale; the state after an audited tail
// the same bits as after a plain one; the walked state, and the force on the end, within rounding of the
// block's.
TEMPLATE_TEST_CASE("dampers in blocks: an audited block balances and changes no bit",
                   "[blocks][damper][energy]", Eight, Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(23);
  double worst = 0.0, worst_apart = 0.0, worst_push = 0.0, worst_loss = 0.0, share = 0.0;
  for (const Which& which : kStrings) {
    const KeyString key(which.note, which.points, which.steps);
    INFO("note " << which.note << ", " << which.points << " points, " << key.steps << " small steps");
    const double w = 0.8;
    Damped<B> audited(key, w), plain(key, w);
    BlockDampedString<B>& s = audited.string;
    ExactDamped unused(key.string, key.steps, w);
    (void)begin(rng, key, s, unused);
    plain.string.copy_state(s);
    const std::vector<double> d = bridge_moves(rng, 40 * B);
    const double z = impedance(key);
    double u_b = 1e-6, v_b = 2e-4;  // the end's place and speed
    double off = 0.0, most = 0.0, felt = 0.0, all = 0.0;
    for (int k = 0; k < 40; ++k) {
      const double c = key.full * std::fabs(std::cos(0.3 * (k * B / 32)));
      REQUIRE(s.set_strength(c) == Status::ok);
      REQUIRE(plain.string.set_strength(c) == Status::ok);
      const double* moves = &d[static_cast<std::size_t>(k * B)];
      double pushes[B] = {}, again[B] = {};
      s.head(v_b / w, pushes);
      plain.string.head(v_b / w, again);
      const double before = s.energy(u_b, v_b);
      bdsm::BlockAudit<B> audit;
      s.audited_tail(moves, u_b, v_b, audit);
      plain.string.tail(moves);
      CHECK(audit.energy[0] == before);
      double taken = 0.0;
      for (int m = 0; m < B; ++m) {
        const auto i = static_cast<std::size_t>(m);
        const double work = kT * audit.reaction[i] * audit.end_speed[i];
        const double lost = audit.dissipated[i] + audit.felt[i];
        const double scale = audit.energy[i] + audit.energy[i + 1] + std::fabs(work) + lost;
        worst = std::max(worst, std::fabs(audit.energy[i + 1] - audit.energy[i] - work + lost) / scale);
        CHECK(audit.dissipated[i] > 0.0);
        CHECK(audit.felt[i] >= 0.0);
        taken += audit.felt[i], all += lost;
        // The same force by the block's own way: the immediate answer, the end's spring, the head and the
        // answers.
        const double delta = w * moves[m];
        const double force = z * delta + key.string.boundary_stiffness() * (u_b + 0.5 * kT * v_b) +
                             (pushes[m] + block_answer(s.answers().data(), moves, m)) / w;
        off = std::max(off, std::fabs(force - audit.reaction[i]));
        most = std::max(most, std::fabs(force));
        u_b += 0.5 * kT * (2.0 * v_b + delta), v_b += delta;
      }
      worst_loss = std::max(worst_loss, std::fabs(s.lost() - taken) / std::max(taken, 1e-30));
      felt += taken;
      worst_apart = std::max(worst_apart, audit.apart);
      int differ = 0;
      for (int n = 0; n < s.partials(); ++n)
        differ +=
            s.position(n) == plain.string.position(n) && s.velocity(n) == plain.string.velocity(n) ? 0 : 1;
      CHECK(differ == 0);
    }
    worst_push = std::max(worst_push, off / most);
    share = std::max(share, felt / all);
  }
  std::printf(
      "[blocks] B = %d audited under a felt: balance to %.1e, the walked state %.1e from the tail's, the "
      "force "
      "%.1e from the block's, the felt's loss %.1e; the felt takes up to %.0f%% of all losses\n",
      B, worst, worst_apart, worst_push, worst_loss, 100.0 * share);
  CHECK(worst < 1e-13);
  CHECK(worst_apart < 1e-13);
  CHECK(worst_push < 1e-12);
  CHECK(worst_loss < 1e-10);
  CHECK(share > 0.5);
}
