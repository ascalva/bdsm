// -- Tests / a string's two directions in one pass: the same bits, exact at 32 samples, and the books -------
// OBJECT:    the tests of resonators/pair_string.hpp (a string that nobody touches, both of its directions at
//            once) and resonators/pair_body.hpp (its numbers, its energy, the walk).
// INVARIANT: the reference is never the code under test: at blocks of 8 and 16 the tables of one direction
//            (BlockString, BlockOwnString), which have tests of their own; at blocks of 32 the string's small
//            steps, one partial after the other, in 32 digits (block_rig.hpp), and the engine's string, which
//            steps itself.
// ENFORCED:  by construction (ExactString and ExactDamped count in the tests' own numbers of 32 digits and
//            share no line with the tables' makers).
// SEE:       pair_string.hpp, pair_body.hpp, pair_state.hpp (what is tested); test_block_strings.cpp and
//            test_own_partials.cpp (the same claims for one direction, and where their bounds come from);
//            exact/gate.hpp (the rule by which two roundings are compared).
//
// What could go wrong, and which case would show it.
//
//   a wrong column, the two directions mixed up, a sum in          "each direction has the bits of a table of
//   another order, a chunk left out                                its own"
//   a block of 32 that is not the step taken 32 times: a           "a block of 32 is the string's own small
//   recursion that loses too many digits, a table made wrong       steps"
//   rounding that is worse than the engine's                       "nearer to the exact step than the
//   engine's
//                                                                  string"
//   bits that depend on the processor's registers                  "the bits of the scalar reference"
//   two strings taken for one, an energy that is not the           "one body for both directions"
//   engine's, a wrong first answer
//   losses with the wrong sign, a force at the string's end that   "the walk's books"
//   nobody accounts for
//   a table made of nonsense; memory; an allocation while playing  "refusals, memory, and nothing allocates"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "bdsm/junctions/block_damper.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/resonators/block_kernels.hpp"
#include "bdsm/resonators/block_tables.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/own_partials.hpp"
#include "bdsm/resonators/pair_body.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/resonators/pair_string.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

#include "block_rig.hpp"
#include "exact/gate.hpp"
#include "rt_probe.hpp"

namespace {

using bdsm::block_answer;
using bdsm::BlockDampedString;
using bdsm::BlockOwnString;
using bdsm::BlockString;
using bdsm::CBString;
using bdsm::kPairDirections;
using bdsm::OwnPartials;
using bdsm::PairBody;
using bdsm::PairString;
using bdsm::Status;

using blockrig::bridge_moves;
using blockrig::Dd;
using blockrig::Eight;
using blockrig::ExactDamped;
using blockrig::ExactString;
using blockrig::host_rate_notes;
using blockrig::impedance;
using blockrig::KeyString;
using blockrig::kFs;
using blockrig::kFull;
using blockrig::largest;
using blockrig::sample_notes;
using blockrig::Sixteen;
using blockrig::state_error;
using blockrig::strike;

constexpr double kT = 1.0 / kFs;
constexpr int kD = kPairDirections;

/// A string with everything that is made from it, and the memory: its body, its table by the free partials
/// and, if it has a damper, by those under the felt at rest (`shape`, of the strength key.full times
/// `strength`).
template <int B, class V = bdsm::simd::vec<double, kPairDirections>>
struct Pair {
  explicit Pair(const KeyString& key, double strength = 1.0)
      : partials(key.string.bank().modes()),
        arena(PairBody::required_bytes(partials) + 2 * PairString<B, V>::required_bytes(partials) +
              OwnPartials::required_bytes(partials)) {
    REQUIRE(body.init(arena, partials) == Status::ok);
    REQUIRE(body.build(key.string, key.string, key.steps, kT) == Status::ok);
    REQUIRE(free.init(arena, partials) == Status::ok);
    REQUIRE(free.build(body.source()) == Status::ok);
    if (body.points() == 0) return;
    std::vector<bdsm::la::Dd> scratch(OwnPartials::scratch(partials));
    REQUIRE(shape.init(arena, partials) == Status::ok);
    REQUIRE(shape.build(body.felt(), strength * key.full, scratch) == Status::ok);
    REQUIRE(own.init(arena, partials) == Status::ok);
    REQUIRE(own.build(shape, 1.0) == Status::ok);
  }
  /// A state at rest.
  [[nodiscard]] std::vector<double> state() const {
    return std::vector<double>(static_cast<std::size_t>(bdsm::pair_state_size(partials)));
  }
  int partials;
  bdsm::HeapArena arena;
  PairBody body;
  PairString<B, V> free;
  OwnPartials shape;
  PairString<B, V> own;
};

/// Moves of a string's end in both directions: each direction's by itself, and both side by side as the pairs
/// want them.
struct Moves {
  Moves(std::mt19937_64& rng, int samples)
      : of{bridge_moves(rng, samples), bridge_moves(rng, samples)},
        both(static_cast<std::size_t>(kD * samples)) {
    for (std::size_t m = 0; m < static_cast<std::size_t>(samples); ++m)
      for (std::size_t d = 0; d < 2; ++d) both[2 * m + d] = of[d][m];
  }
  std::array<std::vector<double>, 2> of;  ///< per direction [m/s]
  std::vector<double> both;               ///< up and across in turn
};

/// Sets one direction of `state` to (q, v), partial by partial.
void put(std::vector<double>& state, int direction, const std::vector<double>& q,
         const std::vector<double>& v) {
  for (std::size_t i = 0; i < q.size(); ++i) {
    const int n = static_cast<int>(i);
    state[static_cast<std::size_t>(bdsm::pair_place(n) + direction)] = q[i];
    state[static_cast<std::size_t>(bdsm::pair_speed(n) + direction)] = v[i];
  }
}

/// How far one direction of `state` is from the exact string's, relative.
double off_by(const ExactString& exact, const std::vector<double>& state, int direction) {
  const auto place = [&](int n) { return state[static_cast<std::size_t>(bdsm::pair_place(n) + direction)]; };
  const auto speed = [&](int n) { return state[static_cast<std::size_t>(bdsm::pair_speed(n) + direction)]; };
  return state_error(exact, place, speed) /
         state_error(exact, [](int) { return 0.0; }, [](int) { return 0.0; });
}

/// The strings with a damper that the cases take: the bottom, the middle and the top of the damped keys, one
/// point and two, one small step a sample to five.
struct Which {
  int note, points, steps;  ///< 0 steps: as the piano's table says
};
const std::vector<Which> kDamped = {{21, 2, 0}, {28, 2, 0}, {45, 2, 2}, {57, 1, 3}, {60, 2, 0},
                                    {69, 2, 4}, {76, 2, 0}, {84, 2, 5}, {89, 2, 0}, {89, 1, 1}};

}  // namespace

// ===========================================================================================================
// The passes
// ===========================================================================================================

// Claim: in both directions tail, head, answers and drag have the bits of a table that holds this direction
// alone, for the free string's partials and for the own ones under a resting felt; tail with moves of 0 and
// go are the same; from and to may be one array or two. Method: a struck string and another motion of it
// across, 20 blocks over two different moves of the end, beside two BlockStrings or two BlockOwnStrings.
TEMPLATE_TEST_CASE("pair strings: each direction has the bits of a table of its own", "[blocks][pair]", Eight,
                   Sixteen) {
  constexpr int B = TestType::B;
  constexpr int kBlocks = 20;
  std::mt19937_64 rng(7);
  int differ = 0, compared = 0;
  const auto same = [&](double a, double b) {
    ++compared;
    differ += std::memcmp(&a, &b, sizeof a) == 0 ? 0 : 1;
  };

  // 1. Free strings, from the bottom to the top and with one small step a sample to the table's most.
  for (const int note : sample_notes()) {
    const KeyString key(note);
    const Pair<B> pair(key);
    const auto partials = static_cast<std::size_t>(pair.partials);
    bdsm::HeapArena arena(2 * BlockString<B>::required_bytes(pair.partials));
    std::array<BlockString<B>, 2> one;
    std::vector<double> state = pair.state(), next = pair.state();
    for (int d = 0; d < kD; ++d) {
      BlockString<B>& s = one[static_cast<std::size_t>(d)];
      REQUIRE(s.init(arena, pair.partials) == Status::ok);
      REQUIRE(s.build(key.string, key.steps, kT, 1.0) == Status::ok);
      std::vector<double> q, v;
      strike(rng, key.string, q, v);
      put(state, d, q, v);
      for (std::size_t i = 0; i < partials; ++i) s.set_state(static_cast<int>(i), q[i], v[i]);
      for (std::size_t r = 0; r < static_cast<std::size_t>(B); ++r)
        same(pair.free.answers()[r], s.answers()[r]);
    }
    CHECK(pair.free.slow_chunks() == one[0].slow_chunks());
    const Moves moves(rng, kBlocks * B);
    for (int k = 0; k < kBlocks; ++k) {
      double pushes[kD * B];
      std::fill_n(pushes, kD * B, 0.25);  // a head adds to what is there
      pair.free.head(state.data(), {0.3, -0.2}, pushes);
      // Every other block into another array.
      std::vector<double>& to = k % 2 == 0 ? next : state;
      pair.free.tail(&moves.both[static_cast<std::size_t>(kD * k * B)], state.data(), to.data());
      state = to;
      for (int d = 0; d < kD; ++d) {
        BlockString<B>& s = one[static_cast<std::size_t>(d)];
        double alone[B];
        std::fill_n(alone, B, 0.25);
        s.head(alone);
        s.tail(&moves.of[static_cast<std::size_t>(d)][static_cast<std::size_t>(k * B)]);
        for (int m = 0; m < B; ++m) same(pushes[kD * m + d], alone[m]);
        for (int n = 0; n < pair.partials; ++n) {
          same(state[static_cast<std::size_t>(bdsm::pair_place(n) + d)], s.position(n));
          same(state[static_cast<std::size_t>(bdsm::pair_speed(n) + d)], s.velocity(n));
        }
      }
    }
    const std::vector<double> still(static_cast<std::size_t>(kD * B));
    std::vector<double> gone = pair.state();
    pair.free.go(state.data(), gone.data());
    pair.free.tail(still.data(), state.data(), state.data());
    CHECK(std::equal(gone.begin(), gone.end(), state.begin()));
  }

  // 2. Strings under a felt at rest. They begin at rest over a row that moves: what the felt then does shows
  //    in every push.
  for (const Which& which : kDamped) {
    const KeyString key(which.note, which.points, which.steps);
    const Pair<B> pair(key);
    bdsm::HeapArena arena(2 * BlockOwnString<B>::required_bytes(pair.partials));
    std::array<BlockOwnString<B>, 2> one;
    std::vector<double> state = pair.state();
    std::array<double, 2> speed = {2e-3, -1e-3};
    for (BlockOwnString<B>& s : one) {
      REQUIRE(s.init(arena, pair.partials) == Status::ok);
      REQUIRE(s.build(pair.shape, 1.0) == Status::ok);
      for (std::size_t r = 0; r < static_cast<std::size_t>(B); ++r)
        same(pair.own.answers()[r], s.answers()[r]);
    }
    const Moves moves(rng, kBlocks * B);
    for (int k = 0; k < kBlocks; ++k) {
      double pushes[kD * B] = {};
      pair.own.head(state.data(), speed, pushes);
      pair.own.tail(&moves.both[static_cast<std::size_t>(kD * k * B)], state.data(), state.data());
      for (int d = 0; d < kD; ++d) {
        const auto i = static_cast<std::size_t>(d);
        const double* const mine = &moves.of[i][static_cast<std::size_t>(k * B)];
        double alone[B] = {};
        one[i].head(speed[i], alone);
        one[i].tail(mine);
        for (int m = 0; m < B; ++m) same(pushes[kD * m + d], alone[m]);
        for (int m = 0; m < B; ++m) speed[i] += mine[m];
      }
    }
  }
  std::printf("[blocks] B = %d, both directions in one pass: %d of %d numbers differ from one by one\n", B,
              differ, compared);
  CHECK(differ == 0);
}

// Claim: a block of 32 is the string's own step taken 32 times, small steps and all, in both directions; with
// the felt at rest on it too. Method: every push and at every block's end the state against the step in 32
// digits, 24 blocks from a struck state over a moving end; a damped string from rest, at a twentieth of its
// damper's strength, at the full one and at four times it.
TEST_CASE("pair strings: a block of 32 is the string's own small steps", "[blocks][pair]") {
  constexpr int B = 32;
  constexpr int kBlocks = 24;
  std::mt19937_64 rng(5);
  double worst_push = 0.0, worst_state = 0.0, worst_damped = 0.0;
  int most_steps = 0, slow = 0, chunks = 0;
  for (const int note : sample_notes()) {
    INFO("note " << note);
    const KeyString key(note);
    const Pair<B> pair(key);
    most_steps = std::max(most_steps, key.steps);
    slow += pair.free.slow_chunks(), chunks += pair.free.chunks();
    std::vector<double> state = pair.state();
    std::vector<ExactString> exact(2, ExactString(key.string, key.steps, 1.0));
    for (int d = 0; d < kD; ++d) {
      std::vector<double> q, v;
      strike(rng, key.string, q, v);
      put(state, d, q, v);
      ExactString& x = exact[static_cast<std::size_t>(d)];
      for (std::size_t i = 0; i < q.size(); ++i) x.q[i] = q[i], x.v[i] = v[i];
    }
    const Moves moves(rng, kBlocks * B);
    std::vector<double> want, off;
    for (int k = 0; k < kBlocks; ++k) {
      double pushes[kD * B] = {};
      pair.free.head(state.data(), {}, pushes);
      pair.free.tail(&moves.both[static_cast<std::size_t>(kD * k * B)], state.data(), state.data());
      for (int d = 0; d < kD; ++d) {
        const auto i = static_cast<std::size_t>(d);
        const double* const mine = &moves.of[i][static_cast<std::size_t>(k * B)];
        for (int m = 0; m < B; ++m) {
          const Dd y = exact[i].step(mine[m]);
          want.push_back(y.hi);
          off.push_back(
              (Dd(pushes[kD * m + d]) + Dd(block_answer(pair.free.answers().data(), mine, m)) - y).hi);
        }
        worst_state = std::max(worst_state, off_by(exact[i], state, d));
      }
    }
    worst_push = std::max(worst_push, largest(off) / largest(want));
  }
  for (const Which& which : kDamped)
    for (const double strength : {0.05, 1.0, 4.0}) {
      INFO("note " << which.note << ", " << which.points << " points, strength " << strength);
      const KeyString key(which.note, which.points, which.steps);
      const Pair<B> pair(key, strength);
      std::vector<double> state = pair.state();
      std::vector<ExactDamped> exact(2, ExactDamped(key.string, key.steps, 1.0));
      // Own partials at rest are a string that has settled under the felt over an end that moves on evenly.
      // The free ones of the exact string at rest are not. So both begin over an end at rest.
      std::array<double, 2> speed = {};
      const Moves moves(rng, kBlocks * B);
      std::vector<double> want, off;
      for (int k = 0; k < kBlocks; ++k) {
        double pushes[kD * B] = {};
        pair.own.head(state.data(), speed, pushes);
        pair.own.tail(&moves.both[static_cast<std::size_t>(kD * k * B)], state.data(), state.data());
        for (int d = 0; d < kD; ++d) {
          const auto i = static_cast<std::size_t>(d);
          const double* const mine = &moves.of[i][static_cast<std::size_t>(k * B)];
          for (int m = 0; m < B; ++m) {
            const Dd y = exact[i].step(mine[m], strength * key.full);
            want.push_back(y.hi);
            off.push_back(
                (Dd(pushes[kD * m + d]) + Dd(block_answer(pair.own.answers().data(), mine, m)) - y).hi);
          }
          speed[i] = exact[i].speed.hi;
        }
      }
      worst_damped = std::max(worst_damped, largest(off) / largest(want));
    }
  std::printf(
      "[blocks] B = 32 in pairs against 32 digits, up to %d small steps: pushes off by %.1e of the largest, "
      "states by %.1e, pushes under a felt by %.1e; %d of %d chunks by differences\n",
      most_steps, worst_push, worst_state, worst_damped, slow, chunks);
  CHECK(worst_push < 3e-14);
  CHECK(worst_state < 2e-14);
  CHECK(worst_damped < 3e-14);
  CHECK(most_steps >= 3);
  CHECK(slow > 0);
  CHECK(slow < chunks);
}

// Claim (ADR-0003's accuracy gate, on single strings): blocks of 32 are no further from the exact step than
// the engine's own string, over 1.3 ms, 20 ms and a tenth of a second, and over a whole second too; whether
// the end moves or stands still. Method: strings at the host's rate, 40 starts; the engine's string and the
// pair, which has another motion of the string across, beside the step in 32 digits; the rule of
// exact/gate.hpp. In short builds 4 starts over 20 ms.
TEST_CASE("pair strings: nearer to the exact step than the engine's string", "[blocks][pair][gate]") {
  using bdsmtest::exact::Result;
  using bdsmtest::exact::Rule;
  using bdsmtest::exact::Tally;
  constexpr int B = 32;
  std::mt19937_64 rng(11);
  const std::vector<int> notes = host_rate_notes();
  Rule rule;
  if (!kFull) rule.starts = rule.most = 4;
  for (const bool still : {false, true}) {
    Tally tally(rule);
    double long_ratio = 0.0;  // the states' ratio over a second, summed over its runs
    int long_runs = 0;
    for (int start = 0; tally.wants_more(); ++start) {
      const bool second = kFull && start < 6;  // these go on for a second
      const int samples = second ? 48000 : kFull ? 4800 : 960;
      KeyString key(notes[static_cast<std::size_t>(start * 7) % notes.size()]);
      CBString<double>& engine = key.string;
      const int beta = engine.beta_port();
      const Pair<B> pair(key);
      ExactString exact(engine, 1, 1.0);
      std::vector<double> state = pair.state(), q, v;
      strike(rng, engine, q, v);
      put(state, 1, q, v);
      strike(rng, engine, q, v);
      put(state, 0, q, v);
      for (int n = 0; n < engine.bank().modes(); ++n) {
        const auto i = static_cast<std::size_t>(n);
        engine.bank().set_state(n, q[i], v[i]), exact.q[i] = q[i], exact.v[i] = v[i];
      }
      Moves moves(rng, samples);
      if (still) std::fill(moves.of[0].begin(), moves.of[0].end(), 0.0);
      if (still) std::fill(moves.both.begin(), moves.both.end(), 0.0);
      double pushes[kD * B] = {};
      pair.free.head(state.data(), {}, pushes);
      double engine_off = 0.0, pair_off = 0.0, loudest = 0.0;
      for (int m = 0; m < samples; ++m) {
        const double move = moves.of[0][static_cast<std::size_t>(m)];
        const Dd y = exact.step(move);
        engine.bank().free_pass(nullptr);
        engine.hybrid_free();
        const double push = (engine.bank().flow_free(beta) - engine.bank().flow_now(beta)) * kFs;
        engine.apply(nullptr, move);
        engine_off += std::pow((Dd(push) - y).hi, 2.0);
        loudest = std::max(loudest, std::fabs(y.hi));
        const int in = m % B;
        const double* const mine = &moves.of[0][static_cast<std::size_t>(m - in)];
        const Dd paired = Dd(pushes[kD * in]) + Dd(block_answer(pair.free.answers().data(), mine, in));
        pair_off += std::pow((paired - y).hi, 2.0);
        if (in == B - 1) {
          pair.free.tail(&moves.both[static_cast<std::size_t>(kD * (m - in))], state.data(), state.data());
          std::fill_n(pushes, kD * B, 0.0);
          pair.free.head(state.data(), {}, pushes);
        }
        // Blocks end every 32 samples: 64 samples are the first time to look, then 20 and 100 ms.
        const char* const over = m == 63     ? "over 1.3 ms"
                                 : m == 959  ? "over 20 ms"
                                 : m == 4799 ? "over 100 ms"
                                             : nullptr;
        if (over == nullptr && m != 47999) continue;
        const double engine_state = state_error(
            exact, [&](int n) { return engine.bank().position(n); },
            [&](int n) { return engine.bank().velocity(n); });
        const double all = state_error(exact, [](int) { return 0.0; }, [](int) { return 0.0; });
        const double pair_state = off_by(exact, state, 0) * all;
        if (over == nullptr) {
          long_ratio += pair_state / engine_state, ++long_runs;
          continue;
        }
        const double scale = loudest * std::sqrt(m + 1.0);
        tally.add("the push", over, std::sqrt(engine_off) / scale, std::sqrt(pair_off) / scale);
        tally.add("the state", over, engine_state / all, pair_state / all);
      }
      tally.close_run(0, 0);
    }
    const std::string found = tally.verdict().text();
    std::printf("[blocks] B = 32 in pairs, an end that %s, error over the engine's:\n%s",
                still ? "stands still" : "moves", found.c_str());
    INFO(found);
    CHECK((tally.result() == Result::passed || (!kFull && tally.result() == Result::open)));
    if (long_runs == 0) continue;
    std::printf("[blocks] the state over a second, %d runs: %.2f in blocks of 32\n", long_runs,
                long_ratio / long_runs);
    CHECK(long_ratio / long_runs <= rule.limit);
  }
}

// Claim: the bits do not depend on the processor's registers. Method: free and damped strings through 12
// blocks of 32 with the build's own vectors and with the plain C++ that says what these mean (simd::ref).
TEST_CASE("pair strings: the bits of the scalar reference", "[blocks][pair]") {
  constexpr int B = 32;
  using Plain = bdsm::simd::ref<double, kPairDirections>;
  std::mt19937_64 rng(31);
  int differ = 0;
  for (const Which& which : kDamped) {
    const KeyString key(which.note, which.points, which.steps);
    const Pair<B> wide(key);
    const Pair<B, Plain> plain(key);
    std::vector<double> state = wide.state(), q, v;
    for (int d = 0; d < kD; ++d) strike(rng, key.string, q, v), put(state, d, q, v);
    std::array<std::vector<double>, 4> x = {state, state, state, state};  // free and own, wide and plain
    const Moves moves(rng, 12 * B);
    for (int k = 0; k < 12; ++k) {
      const double* const d = &moves.both[static_cast<std::size_t>(kD * k * B)];
      std::array<std::array<double, static_cast<std::size_t>(kD * B)>, 4> pushes{};
      const std::array<double, 2> speed = {1e-3, 2e-3};
      wide.free.head(x[0].data(), speed, pushes[0].data()),
          plain.free.head(x[1].data(), speed, pushes[1].data());
      wide.own.head(x[2].data(), speed, pushes[2].data()),
          plain.own.head(x[3].data(), speed, pushes[3].data());
      wide.free.tail(d, x[0].data(), x[0].data()), plain.free.tail(d, x[1].data(), x[1].data());
      wide.own.tail(d, x[2].data(), x[2].data()), plain.own.tail(d, x[3].data(), x[3].data());
      if (k % 4 == 3) wide.free.go(x[0].data(), x[0].data()), plain.free.go(x[1].data(), x[1].data());
      for (const std::size_t i : {std::size_t{0}, std::size_t{2}}) {
        differ += std::memcmp(pushes[i].data(), pushes[i + 1].data(), sizeof pushes[i]) == 0 ? 0 : 1;
        differ += std::memcmp(x[i].data(), x[i + 1].data(), x[i].size() * sizeof(double)) == 0 ? 0 : 1;
      }
    }
  }
  CHECK(differ == 0);
}

// ===========================================================================================================
// The body
// ===========================================================================================================

// Claim: the body has the numbers of the engine's string, its first answer and its energy, in both
// directions; and it refuses two strings that differ in one number, or a felt that a block cannot take.
// Method: the strings of a dozen keys; numbers and energies compared; each refusal by itself.
TEST_CASE("pair strings: one body for both directions", "[blocks][pair][energy]") {
  std::mt19937_64 rng(3);
  double worst_answer = 0.0, worst_energy = 0.0;
  for (const int note : sample_notes()) {
    INFO("note " << note);
    KeyString key(note);
    const Pair<32> pair(key);
    CHECK(pair.body.points() == 0);
    CHECK(pair.body.spring() == key.string.boundary_stiffness());
    const double z = impedance(key);
    worst_answer = std::max(worst_answer, std::fabs(pair.body.first_answer() / z - 1.0));
    std::vector<double> state = pair.state(), q, v;
    for (int d = 0; d < kD; ++d) {
      strike(rng, key.string, q, v);
      put(state, d, q, v);
      for (int n = 0; n < pair.partials; ++n)
        key.string.bank().set_state(n, q[static_cast<std::size_t>(n)], v[static_cast<std::size_t>(n)]);
      const double u_b = 3e-6, v_b = -2e-3;
      key.string.set_boundary_state(u_b, v_b);
      const double engine = key.string.energy();
      worst_energy =
          std::max(worst_energy, std::fabs(pair.body.energy(state.data(), d, u_b, v_b) / engine - 1.0));
    }
  }
  std::printf("[blocks] the body of a pair: the first answer off by %.1e, the energy by %.1e\n", worst_answer,
              worst_energy);
  CHECK(worst_answer < 1e-13);
  CHECK(worst_energy < 1e-13);

  // The felt's points, as a damped string in blocks has them.
  const KeyString damped(60, 2);
  const Pair<32> pair(damped);
  bdsm::HeapArena arena(BlockDampedString<16>::required_bytes(pair.partials, damped.steps, 2));
  BlockDampedString<16> one;
  REQUIRE(one.init(arena, pair.partials, damped.steps, 2) == Status::ok);
  REQUIRE(one.build(damped.string, kT, 1.0) == Status::ok);
  CHECK(pair.body.points() == 2);
  CHECK(OwnPartials::same(pair.body.felt(), one.touch_source()));

  // What it refuses, and that a refusal changes nothing.
  bdsm::HeapArena room(PairBody::required_bytes(pair.partials)),
      none(PairBody::required_bytes(pair.partials) - 1);
  PairBody body;
  CHECK(body.init(room, 0) == Status::invalid_argument);
  CHECK(room.used() == 0);
  CHECK(body.init(none, pair.partials) == Status::out_of_memory);
  CHECK(body.partials() == 0);
  CHECK(body.build(damped.string, damped.string, damped.steps, kT) == Status::invalid_argument);
  REQUIRE(body.init(room, pair.partials) == Status::ok);
  CHECK(room.used() == PairBody::required_bytes(pair.partials));
  REQUIRE(body.build(damped.string, damped.string, damped.steps, kT) == Status::ok);
  const double z = body.first_answer();
  const auto refused = [&](const CBString<double>& up, const CBString<double>& across, int steps, double T) {
    return body.build(up, across, steps, T) == Status::invalid_argument && body.first_answer() == z &&
           body.points() == 2 && body.built();
  };
  CHECK(refused(damped.string, damped.string, 0, kT));
  CHECK(refused(damped.string, damped.string, bdsm::kMaxTouchSteps + 1, kT));
  CHECK(refused(damped.string, damped.string, damped.steps, 0.0));
  CHECK(refused(damped.string, damped.string, damped.steps, std::numeric_limits<double>::quiet_NaN()));
  KeyString other(60, 2);
  CHECK(body.build(damped.string, other.string, damped.steps, kT) == Status::ok);
  // One weight under the felt off by its last digit. (Not the last partial's: prepare() makes that one anew.)
  other.string.bank().set_weight(1, 0, std::nextafter(other.string.bank().weight(1, 0), 1.0));
  CHECK(refused(damped.string, other.string, damped.steps, kT));  // not prepared either
  REQUIRE(other.string.prepare() == Status::ok);
  CHECK(refused(damped.string, other.string, damped.steps, kT));
  CHECK(refused(damped.string, KeyString(61, 2).string, damped.steps, kT));
  CHECK(refused(damped.string, KeyString(60, 1).string, damped.steps, kT));
}

// Claim: in every sample of the walk the string gains what the end's row gives it less what the partials and
// the felt lose, both losses are never negative, and the walk ends where the block ends. The force on the end
// is the block's own: push, first answer and spring. Method: 12 blocks of 32 over moving ends, a struck
// string with the felt lifted and one from rest with the felt on it; what is missing in a sample's books
// against the largest energy or work of the run, the force against the largest. (The walk has it as the
// difference of two momenta, which are a thousand times larger: so it is good to 1e-12, not to 1e-15.)
TEST_CASE("pair strings: the walk's books", "[blocks][pair][energy]") {
  constexpr int B = 32;
  std::mt19937_64 rng(23);
  double worst = 0.0, worst_apart = 0.0, worst_force = 0.0, least = 0.0, by_felt = 0.0;
  for (const Which& which : kDamped)
    for (const bool pressed : {false, true}) {
      INFO("note " << which.note << ", " << which.points << " points, pressed " << pressed);
      const KeyString key(which.note, which.points, which.steps);
      Pair<B> pair(key);
      PairBody& body = pair.body;
      const PairString<B>& table = pressed ? pair.own : pair.free;
      std::vector<double> state = pair.state(), q, v;
      if (!pressed)
        for (int d = 0; d < kD; ++d) strike(rng, key.string, q, v), put(state, d, q, v);
      const Moves moves(rng, 12 * B);
      double pushes[12][kD * B] = {};
      std::array<double, 2> speed = {};
      std::vector<std::vector<double>> after;
      after.push_back(state);
      for (int k = 0; k < 12; ++k) {
        table.head(state.data(), speed, pushes[k]);
        table.tail(&moves.both[static_cast<std::size_t>(kD * k * B)], state.data(), state.data());
        after.push_back(state);
        for (std::size_t d = 0; d < 2; ++d)
          for (int m = 0; m < B; ++m) speed[d] += moves.of[d][static_cast<std::size_t>(k * B + m)];
      }
      // The walk goes through all of it, one direction after the other.
      for (int d = 0; d < kD; ++d) {
        double u_b = 0.0, v_b = 0.0, off = 0.0, most = 0.0, missing = 0.0, loudest = 0.0;
        body.begin_walk(after[0].data(), d);
        double before = body.walk_energy(u_b, v_b);
        if (!pressed) CHECK(before == body.energy(after[0].data(), d, u_b, v_b));
        for (int k = 0; k < 12; ++k) {
          const double* const mine = &moves.of[static_cast<std::size_t>(d)][static_cast<std::size_t>(k * B)];
          for (int m = 0; m < B; ++m) {
            const double force = body.first_answer() * mine[m] + body.spring() * (u_b + 0.5 * kT * v_b) +
                                 pushes[k][kD * m + d] + block_answer(table.answers().data(), mine, m);
            const bdsm::BlockWalk w = body.walk(mine[m], pressed ? key.full : 0.0, u_b, v_b);
            const double now = body.walk_energy(u_b, v_b);
            const double work = kT * w.reaction * w.end_speed;
            missing = std::max(missing, std::fabs(now - before - work + w.dissipated + w.felt));
            loudest = std::max({loudest, now, std::fabs(work)});
            least = std::min({least, w.dissipated, w.felt});
            by_felt += w.felt;
            off = std::max(off, std::fabs(force - w.reaction));
            most = std::max(most, std::fabs(w.reaction));
            before = now;
          }
          if (!pressed)
            worst_apart =
                std::max(worst_apart, body.walk_apart(after[static_cast<std::size_t>(k + 1)].data(), d));
        }
        worst = std::max(worst, missing / loudest);
        worst_force = std::max(worst_force, off / most);
      }
    }
  std::printf(
      "[blocks] the walk of a pair: balance to %.1e, %.1e from the block's state, the force on the end %.1e "
      "from the block's\n",
      worst, worst_apart, worst_force);
  CHECK(worst < 1e-13);
  CHECK(worst_apart < 1e-13);
  CHECK(worst_force < 1e-11);
  CHECK(least == 0.0);
  CHECK(by_felt > 0.0);
}

// ===========================================================================================================
// The rules
// ===========================================================================================================

// Claim: init takes exactly the bytes it says; init and build refuse what they cannot work with, and a
// refused build leaves the table as it was; a table can be made again in place; nothing on the audio path
// allocates (T5). Method: each by itself.
TEST_CASE("pair strings: refusals, memory, and nothing allocates", "[blocks][pair][rt]") {
  constexpr int B = 32;
  const KeyString key(45, 2);
  Pair<B> pair(key);
  const int partials = pair.partials;
  const std::size_t bytes = PairString<B>::required_bytes(partials);
  CHECK(PairString<B>::required_bytes(0) == 0);
  bdsm::HeapArena arena(bytes), short_by_one(bytes - 1);
  PairString<B> s, homeless;
  CHECK(s.init(arena, 0) == Status::invalid_argument);
  CHECK(arena.used() == 0);
  CHECK(homeless.init(short_by_one, partials) == Status::out_of_memory);
  CHECK(homeless.partials() == 0);
  CHECK(homeless.build(pair.body.source()) == Status::invalid_argument);
  CHECK(homeless.build(pair.shape, 1.0) == Status::invalid_argument);
  REQUIRE(s.init(arena, partials) == Status::ok);
  CHECK(arena.used() == bytes);
  CHECK_FALSE(s.built());
  REQUIRE(s.build(pair.body.source()) == Status::ok);
  CHECK(s.built());
  const std::vector<double> before(s.table().begin(), s.table().end());
  const auto refused = [&](const bdsm::BlockSource& source) {
    return s.build(source) == Status::invalid_argument &&
           std::equal(before.begin(), before.end(), s.table().begin());
  };
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  const bdsm::BlockSource good = pair.body.source();
  bdsm::BlockSource bad = good;
  bad.steps = 0;
  CHECK(refused(bad));
  bad = good, bad.steps = CBString<double>::kMaxSteps + 1;
  CHECK(refused(bad));
  bad = good, bad.sample = 0.0;
  CHECK(refused(bad));
  bad = good, bad.half = kNan;
  CHECK(refused(bad));
  bad = good, bad.weight = std::numeric_limits<double>::infinity();
  CHECK(refused(bad));
  bad = good, bad.end = good.end.first(good.end.size() - 1);
  CHECK(refused(bad));
  std::vector<double> mass(good.mass.begin(), good.mass.end());
  bad = good, bad.mass = mass;
  mass.back() = 0.0;
  CHECK(refused(bad));
  mass.back() = kNan;
  CHECK(refused(bad));
  CHECK(s.build(pair.shape, kNan) == Status::invalid_argument);
  const OwnPartials unbuilt;
  CHECK(s.build(unbuilt, 1.0) == Status::invalid_argument);
  CHECK(std::equal(before.begin(), before.end(), s.table().begin()));

  // The same table for the felt, and for the free string again: nothing is left of the one before.
  REQUIRE(s.build(pair.shape, 1.0) == Status::ok);
  CHECK(s.drag() > 0.0);
  CHECK(std::equal(s.table().begin(), s.table().end(), pair.own.table().begin()));
  REQUIRE(s.build(good) == Status::ok);
  CHECK(s.drag() == 0.0);
  CHECK(std::equal(before.begin(), before.end(), s.table().begin()));

  std::mt19937_64 rng(2);
  std::vector<double> state = pair.state(), q, v;
  for (int d = 0; d < kD; ++d) strike(rng, key.string, q, v), put(state, d, q, v);
  const Moves moves(rng, B);
  double pushes[kD * B] = {};
  double sum = 0.0, u_b = 0.0, v_b = 0.0;
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  s.head(state.data(), {}, pushes);
  s.tail(moves.both.data(), state.data(), state.data());
  s.go(state.data(), state.data());
  pair.own.head(state.data(), {1e-3, 0.0}, pushes);
  sum += pair.body.energy(state.data(), 0, 0.0, 0.0);
  pair.body.begin_walk(state.data(), 1);
  sum += pair.body.walk(1e-4, key.full, u_b, v_b).felt + pair.body.walk_apart(state.data(), 1);
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
  CHECK(std::isfinite(sum));
  // The places that fill up the last chunk are still at rest.
  for (int n = partials; n < pair.free.chunks() * bdsm::kBlockLanes; ++n)
    for (int d = 0; d < kD; ++d) {
      CHECK(state[static_cast<std::size_t>(bdsm::pair_place(n) + d)] == 0.0);
      CHECK(state[static_cast<std::size_t>(bdsm::pair_speed(n) + d)] == 0.0);
    }
}
