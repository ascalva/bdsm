// -- Tests / strings in blocks: against the string's own step, against 32 digits, and in the piano ------
// OBJECT:    the tests of block_tables.hpp and block_kernels.hpp: a free string that takes 8, 16 or 32
//            samples in one visit, beside the same string sample by sample.
// INVARIANT: the reference is never the code under test: ExactString (block_rig.hpp) steps the partials one
//            by one with 32 digits from the bank's own coefficients, and the engine's strings step
//            themselves.
// ENFORCED:  by construction (ExactString counts in the tests' own numbers of 32 digits, exact/dd.hpp, and
//            shares no line with the tables' maker).
// SEE:       block_tables.hpp, block_kernels.hpp (what is tested); ADR-0017 3.2 (how far blocks may differ
//            from the engine: the bounds below), A.1, A.3; exact/gate.hpp (the gate's rule, used here on
//            single strings).
//
// What could go wrong, and which case would show it.
//
//   the algebra of a block: a sign, a power, a wrong column      "a block is the string's own step"
//   the order of small steps, or the frame of the speeds of a    the same, at up to 4 small steps, and
//   sub-stepped key's string                                     "the piano's strings in blocks"
//   a number formed in double where 32 digits were meant         "the tables are the exact numbers",
//                                                                "nearer to the exact step"
//   the map's low halves lost in the rounding, block by block    "nearer to the exact step", over a bridge
//                                                                that stands still
//   a sum whose order depends on the vectors' width              "the same bits at width 1"
//   the energy, or the audit                                     "an audited block balances"
//
// How close is close enough. Blocks round differently from the engine's own step, so the two part in the
// last digits, and drift. ADR-0017 3.2 gives the bounds: after a second every partial's place and speed
// within 7e-12 of the largest; and, more to the point, no further from the exact step than the engine is.
// The second is ADR-0003's accuracy gate, taken here on single strings whose bridge end moves as we say:
// the ratio of the two errors, in the mean over 40 starts, at most 1.1.
//
// Which rounding is tested depends on the processor. Where a multiply-add is one instruction with one
// rounding (Apple silicon) the kernels need less care than where it is two (x86-64 as we build it), so
// "nearer to the exact step" has to pass on both. CI runs it on both.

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
#include <string>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/resonators/block_tables.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

#include "block_rig.hpp"
#include "exact/gate.hpp"
#include "rt_probe.hpp"

namespace {

using bdsm::block_answer;
using bdsm::BlockString;
using bdsm::CBString;
using bdsm::Status;
using blockrig::bridge_moves;
using blockrig::Dd;
using blockrig::Eight;
using blockrig::ExactString;
using blockrig::host_rate_notes;
using blockrig::impedance;
using blockrig::keys;
using blockrig::KeyString;
using blockrig::kFs;
using blockrig::kFull;
using blockrig::largest;
using blockrig::sample_notes;
using blockrig::Sixteen;
using blockrig::state_error;
using blockrig::strike;
using blockrig::ThirtyTwo;

// ===========================================================================================================
// The strings
// ===========================================================================================================

/// A BlockString of `s`, at weight w, with its memory.
template <int B>
struct Blocks {
  Blocks(const CBString<double>& s, int steps, double w)
      : arena(BlockString<B>::required_bytes(s.bank().modes())) {
    REQUIRE(string.init(arena, s.bank().modes()) == Status::ok);
    REQUIRE(string.build(s, steps, 1.0 / kFs, w) == Status::ok);
  }
  bdsm::HeapArena arena;
  BlockString<B> string;
};

}  // namespace

// ===========================================================================================================
// Against the exact step
// ===========================================================================================================

// Claim: the head, the short sums and the tail together are the string's step taken B times. Method: strings
// of a dozen keys, from the bottom to the top and from one small step a sample to the table's most, 24 blocks
// from a struck state over a moving bridge: the push of every sample and the state at every block's end
// against the step in 32 digits.
TEMPLATE_TEST_CASE("strings in blocks: a block is the string's own step taken B times", "[blocks]", Eight,
                   Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(5);
  int most_steps = 0, slow = 0, chunks = 0;
  double worst_push = 0.0, worst_state = 0.0;
  for (const int note : sample_notes()) {
    const KeyString key(note);
    INFO("note " << note << ", " << key.steps << " small steps a sample");
    most_steps = std::max(most_steps, key.steps);
    const double w = 0.7;  // not 1, so that a forgotten weight shows
    Blocks<B> blocks(key.string, key.steps, w);
    BlockString<B>& s = blocks.string;
    slow += s.slow_chunks(), chunks += s.chunks();
    ExactString exact(key.string, key.steps, w);
    std::vector<double> q, v;
    strike(rng, key.string, q, v);
    for (int n = 0; n < s.partials(); ++n) {
      const auto i = static_cast<std::size_t>(n);
      s.set_state(n, q[i], v[i]), exact.q[i] = q[i], exact.v[i] = v[i];
    }
    const std::vector<double> d = bridge_moves(rng, 24 * B);
    std::vector<double> want, off;
    double pushes[B] = {};
    s.head(pushes);
    for (int k = 0; k < 24; ++k) {
      const double* moves = &d[static_cast<std::size_t>(k * B)];
      for (int m = 0; m < B; ++m) {
        const Dd y = exact.step(moves[m]);
        want.push_back(y.hi);
        off.push_back((Dd(pushes[m]) + Dd(block_answer(s.answers().data(), moves, m)) - y).hi);
      }
      std::fill(std::begin(pushes), std::end(pushes), 0.0);
      s.tail_head(moves, pushes);
      const double all = state_error(exact, [](int) { return 0.0; }, [](int) { return 0.0; });
      worst_state = std::max(worst_state, state_error(
                                              exact, [&](int n) { return s.position(n); },
                                              [&](int n) { return s.velocity(n); }) /
                                              all);
    }
    worst_push = std::max(worst_push, largest(off) / largest(want));
  }
  std::printf(
      "[blocks] B = %d against 32 digits, up to %d small steps: pushes off by %.1e of the largest, states by "
      "%.1e; %d of %d chunks by differences\n",
      B, most_steps, worst_push, worst_state, slow, chunks);
  CHECK(worst_push < 2e-14);
  CHECK(worst_state < 1e-14);
  CHECK(most_steps >= 3);
  CHECK(slow > 0);
  CHECK(slow < chunks);
}

/// A string in blocks of B samples that runs beside the engine's over the same bridge.
template <int B>
struct Beside {
  /// Takes over the state of `engine`, a string at the host's rate, at a run's start.
  explicit Beside(const CBString<double>& engine) : blocks(engine, 1, 1.0) {
    blocks.string.load_state(engine, 0.0);
    blocks.string.head(pushes);
  }
  /// Sample m of the run, in which the row's speed changes by d[m] and the exact push is y.
  void sample(int m, const double* d, Dd y) {
    const int in_block = m % B;
    const double* moves = d + (m - in_block);
    const Dd push = Dd(pushes[in_block]) + Dd(block_answer(blocks.string.answers().data(), moves, in_block));
    off += std::pow((push - y).hi, 2.0);
    if (in_block < B - 1) return;
    std::fill(std::begin(pushes), std::end(pushes), 0.0);
    blocks.string.tail_head(moves, pushes);
  }
  /// Its state's error at a block's end.
  [[nodiscard]] double error(const ExactString& exact) const {
    return state_error(
        exact, [&](int n) { return blocks.string.position(n); },
        [&](int n) { return blocks.string.velocity(n); });
  }
  Blocks<B> blocks;
  double pushes[B] = {};
  double off = 0.0;  ///< the sum of the squares of its pushes' errors so far
};

// Claim (ADR-0003's accuracy gate, on single strings): blocks are no further from the exact step than the
// engine's own string, over 64 samples, 20 ms and a tenth of a second, and over a second too; whether the
// bridge moves or stands still. (Over a still one nothing but the state itself is summed, and a rounding that
// always falls the same way shows; block_kernels.hpp, map_row.) Method: strings at the host's rate, 40
// starts; the engine's string and the three block lengths beside the step in 32 digits; the rule of
// exact/gate.hpp.
TEST_CASE("strings in blocks: nearer to the exact step than the engine's string", "[blocks][gate]") {
  using bdsmtest::exact::Result;
  using bdsmtest::exact::Rule;
  using bdsmtest::exact::Tally;
  std::mt19937_64 rng(11);
  const std::vector<int> notes = host_rate_notes();
  Rule rule;
  if (!kFull) rule.starts = rule.most = 4;
  for (const bool still : {false, true}) {
    std::array<Tally, 3> tally{Tally(rule), Tally(rule), Tally(rule)};  // one for each length
    std::array<double, 3> over_a_second{};  // the states' ratios then, summed over its runs
    int long_runs = 0;
    const auto wants_more = [&tally] {
      return std::any_of(tally.begin(), tally.end(), [](const Tally& t) { return t.wants_more(); });
    };
    for (int start = 0; wants_more(); ++start) {
      const bool second = kFull && start < 6;  // these go on for a second
      const int samples = second ? 48000 : kFull ? 4800 : 960;
      KeyString key(notes[static_cast<std::size_t>(start * 7) % notes.size()]);
      CBString<double>& engine = key.string;
      const int beta = engine.beta_port();
      ExactString exact(engine, 1, 1.0);
      std::vector<double> q, v;
      strike(rng, engine, q, v);
      for (int n = 0; n < engine.bank().modes(); ++n) {
        const auto i = static_cast<std::size_t>(n);
        engine.bank().set_state(n, q[i], v[i]), exact.q[i] = q[i], exact.v[i] = v[i];
      }
      Beside<8> b8(engine);
      Beside<16> b16(engine);
      Beside<32> b32(engine);
      std::vector<double> d = bridge_moves(rng, samples);
      if (still) std::fill(d.begin(), d.end(), 0.0);
      double engine_off = 0.0, loudest = 0.0;
      for (int m = 0; m < samples; ++m) {
        const double move = d[static_cast<std::size_t>(m)];
        const Dd y = exact.step(move);
        engine.bank().free_pass(nullptr);
        engine.hybrid_free();
        const double push = (engine.bank().flow_free(beta) - engine.bank().flow_now(beta)) * kFs;
        engine.apply(nullptr, move);
        engine_off += std::pow((Dd(push) - y).hi, 2.0);
        loudest = std::max(loudest, std::fabs(y.hi));
        b8.sample(m, d.data(), y), b16.sample(m, d.data(), y), b32.sample(m, d.data(), y);

        const char* over = m == 63     ? "over 64 samples"
                           : m == 959  ? "over 20 ms"
                           : m == 4799 ? "over 100 ms"
                                       : nullptr;
        if (over == nullptr && m != 47999) continue;
        const double engine_state = state_error(
            exact, [&](int n) { return engine.bank().position(n); },
            [&](int n) { return engine.bank().velocity(n); });
        const std::array<double, 3> states{b8.error(exact), b16.error(exact), b32.error(exact)};
        if (over == nullptr) {
          for (std::size_t i = 0; i < 3; ++i) over_a_second[i] += states[i] / engine_state;
          ++long_runs;
          continue;
        }
        const double all = state_error(exact, [](int) { return 0.0; }, [](int) { return 0.0; });
        const double scale = loudest * std::sqrt(m + 1.0);
        const std::array<double, 3> pushes{b8.off, b16.off, b32.off};
        for (std::size_t i = 0; i < 3; ++i) {
          tally[i].add("the push", over, std::sqrt(engine_off) / scale, std::sqrt(pushes[i]) / scale);
          tally[i].add("the state", over, engine_state / all, states[i] / all);
        }
      }
      for (Tally& t : tally) t.close_run(0, 0);
    }
    for (std::size_t i = 0; i < 3; ++i) {
      const std::string found = tally[i].verdict().text();
      std::printf("[blocks] B = %d, a bridge that %s, error over the engine's:\n%s", 8 << i,
                  still ? "stands still" : "moves", found.c_str());
      INFO(found);
      CHECK((tally[i].result() == Result::passed || (!kFull && tally[i].result() == Result::open)));
    }
    if (long_runs == 0) continue;
    std::printf("[blocks] the state over a second, %d runs: %.2f in blocks of 8, %.2f of 16, %.2f of 32\n",
                long_runs, over_a_second[0] / long_runs, over_a_second[1] / long_runs,
                over_a_second[2] / long_runs);
    for (const double sum : over_a_second) CHECK(sum / long_runs <= rule.limit);
  }
}

// Claim: the table's numbers are the exact ones rounded once, and the map over the block keeps what its
// rounding lost. Method: the columns of every partial of a slow and of a sub-stepped string against the step
// in 32 digits, applied to a unit place, a unit speed and a unit move; the push's columns against the first
// two pushes.
TEMPLATE_TEST_CASE("strings in blocks: the tables are the exact numbers rounded once", "[blocks]", Eight,
                   Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  for (const int note : {21, 60, 108}) {
    INFO("note " << note);
    const KeyString key(note);
    Blocks<B> blocks(key.string, key.steps, 1.0);
    BlockString<B>& s = blocks.string;
    const std::span<double> table = s.table();
    ExactString exact(key.string, key.steps, 1.0);
    const auto column = [&table](int c, int n) {
      return table[static_cast<std::size_t>(n / bdsm::kBlockLanes * bdsm::kBlockChunk +
                                            c * bdsm::kBlockLanes + n % bdsm::kBlockLanes)];
    };
    int wrong = 0, kept = 0;
    const auto pair = [&](int c, int rest, int n, Dd want) {
      // Together to 32 digits (a determinant's worth of cancellation less), the first the nearest double.
      const Dd got(column(c, n), column(rest, n));
      wrong += column(c, n) == want.hi ? 0 : 1;
      wrong += std::fabs((got - want).hi) <= 1e-28 * std::max(std::fabs(want.hi), 1e-6) ? 0 : 1;
      kept += column(rest, n) != 0.0 ? 1 : 0;
    };
    for (int n = 0; n < s.partials(); ++n) {
      const auto i = static_cast<std::size_t>(n);
      Dd q = 1.0, v = 0.0;
      for (int m = 0; m < B; ++m) exact.small_steps(i, q, v);
      pair(bdsm::kMapQQ, bdsm::kRestQQ, n, q), pair(bdsm::kMapVQ, bdsm::kRestVQ, n, v);
      q = 0.0, v = 1.0;
      for (int m = 0; m < B; ++m) exact.small_steps(i, q, v);
      pair(bdsm::kMapQV, bdsm::kRestQV, n, q), pair(bdsm::kMapVV, bdsm::kRestVV, n, v);
    }
    CHECK(wrong == 0);
    CHECK(kept > 3 * s.partials());
  }
}

// ===========================================================================================================
// Beside the engine's piano
// ===========================================================================================================

// Claim (ADR-0017 3.2): in the whole piano every free string can go in blocks: after a second every partial's
// place and speed lie within 7e-12 of the largest. Method: ten loud notes under the pedal; once the hammers
// are away all 468 string polarizations are taken over, those of sub-stepped keys with them, and fed the
// motion of their ends as the engine's bridge makes it, sample by sample.
TEST_CASE("strings in blocks: the piano's strings in blocks stay with the engine's", "[blocks][piano]") {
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
  const auto say = [&chord](int a, int b, int c) {
    bdsm::TimedMidi m;
    m.size = 3;
    m.bytes[0] = static_cast<std::uint8_t>(a), m.bytes[1] = static_cast<std::uint8_t>(b);
    m.bytes[2] = static_cast<std::uint8_t>(c);
    chord.push_back(m);
  };
  say(0xB0, 64, 127);
  for (const int note : {28, 35, 40, 47, 52, 56, 59, 64, 76, 88}) say(0x90, note, 110);
  run(kFull ? 24000 : 9600, chord);

  /// One polarization: where the engine has it, and the same in blocks.
  struct Pair {
    int k, i, pol;
    const bdsm::SubstepString<double>* sub;  ///< its group's record, or nullptr
    std::unique_ptr<Blocks<B>> blocks;
    double u = 0.0, v = 0.0;  ///< its end's speed at the last sample
    double moves[B] = {};
    double pushes[B] = {};
  };
  std::vector<Pair> all;
  const bdsm::Cluster<double>& cluster = piano->cluster();
  int groups = 0, substepped = 0;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
    const bool sub = piano->substepped(k);
    REQUIRE_FALSE(piano->in_flight(k));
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
        REQUIRE_FALSE(e.dashpot_engaged());
        Pair p{k, i, pol, st, std::make_unique<Blocks<B>>(e, std::max(spec.keys[k].key.substeps, 1), 1.0)};
        p.v = st != nullptr ? st->slow.v_b : e.v_b();
        p.blocks->string.load_state(e, st != nullptr ? st->slow.v_b - st->vhat : 0.0);
        p.blocks->string.head(p.pushes);
        substepped += st != nullptr ? 1 : 0;
        all.push_back(std::move(p));
      }
    groups += sub ? 1 : 0;
  }
  CHECK(all.size() > 400);
  CHECK(substepped > 60);

  const int blocks = kFull ? 3000 : 60;
  double worst_q = 0.0, worst_v = 0.0, worst_energy = 0.0;
  for (int n = 0; n < blocks; ++n) {
    for (int m = 0; m < B; ++m) {
      run(1, {});
      for (Pair& p : all) {
        const double now = p.sub != nullptr ? p.sub->slow.v_b : piano->string(p.k, p.i, p.pol).v_b();
        p.moves[m] = now - p.v;
        p.v = now;
      }
    }
    for (Pair& p : all) {
      std::fill(std::begin(p.pushes), std::end(p.pushes), 0.0);
      p.blocks->string.tail_head(p.moves, p.pushes);
    }
    if (n % 100 != 99 && n != blocks - 1) continue;
    double off_q = 0.0, off_v = 0.0, top_q = 0.0, top_v = 0.0;
    for (const Pair& p : all) {
      const CBString<double>& e = piano->string(p.k, p.i, p.pol);
      const BlockString<B>& s = p.blocks->string;
      const double held = p.sub != nullptr ? p.sub->slow.v_b - p.sub->vhat : 0.0;
      for (int j = 0; j < s.partials(); ++j) {
        const double v = e.bank().velocity(j) - e.bank().weight(e.beta_port(), j) / e.bank().mass(j) * held;
        off_q = std::max(off_q, std::fabs(e.bank().position(j) - s.position(j)));
        off_v = std::max(off_v, std::fabs(v - s.velocity(j)));
        top_q = std::max(top_q, std::fabs(s.position(j))), top_v = std::max(top_v, std::fabs(s.velocity(j)));
      }
      // The energy, at the end's own place and speed: the engine's books of the same string.
      const double u = p.sub != nullptr ? p.sub->slow.u_b : e.u_b();
      const double engine = piano->string_energy(p.k, p.i, p.pol);
      worst_energy = std::max(worst_energy, std::fabs(s.energy(u, p.v) - engine) / std::max(engine, 1e-9));
    }
    worst_q = std::max(worst_q, off_q / top_q), worst_v = std::max(worst_v, off_v / top_v);
  }
  std::printf(
      "[blocks] %zu strings of the piano, %d of them in small steps, %d samples: places off by %.1e of the "
      "largest, speeds by %.1e, energies by %.1e of their own\n",
      all.size(), substepped, blocks * B, worst_q, worst_v, worst_energy);
  CHECK(worst_q < 7e-12);
  CHECK(worst_v < 7e-12);
  CHECK(worst_energy < 1e-9);
}

// ===========================================================================================================
// The kernels' bits, the edges and the rules
// ===========================================================================================================

// Claim: a build gives the same bits at every vector width, and the inert places that fill a string's last
// chunk stay at rest. Method: two copies of the same strings, one moved by the kernels at the build's own
// width, one at width 1, which is plain scalar code, through 40 blocks: pushes and tables compared bit by
// bit after each.
TEMPLATE_TEST_CASE("strings in blocks: the same bits at width 1", "[blocks]", Eight, Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(31);
  int differ = 0, inert = 0, moving = 0;
  for (const int note : sample_notes()) {
    const KeyString key(note);
    Blocks<B> wide(key.string, key.steps, 0.9), narrow(key.string, key.steps, 0.9);
    std::vector<double> q, v;
    strike(rng, key.string, q, v);
    for (int n = 0; n < wide.string.partials(); ++n) {
      const auto i = static_cast<std::size_t>(n);
      wide.string.set_state(n, q[i], v[i]), narrow.string.set_state(n, q[i], v[i]);
    }
    const std::span<double> table = narrow.string.table();
    const int chunks = narrow.string.chunks(), slow = narrow.string.slow_chunks();
    const std::vector<double> d = bridge_moves(rng, 40 * B);
    double a[B] = {}, b[B] = {};
    wide.string.head(a);
    bdsm::block_head<B, 1>(table.data(), chunks, slow, b);
    for (int k = 0; k < 40; ++k) {
      const double* moves = &d[static_cast<std::size_t>(k * B)];
      wide.string.tail_head(moves, a);
      bdsm::block_tail<B, 1>(table.data(), chunks, slow, moves);
      bdsm::block_head<B, 1>(table.data(), chunks, slow, b);
      differ += std::memcmp(a, b, sizeof a) == 0 ? 0 : 1;
      differ += std::memcmp(wide.string.table().data(), table.data(), table.size_bytes()) == 0 ? 0 : 1;
    }
    for (int n = wide.string.partials(); n < chunks * bdsm::kBlockLanes; ++n, ++inert)
      moving += narrow.string.position(n) == 0.0 && narrow.string.velocity(n) == 0.0 ? 0 : 1;
  }
  CHECK(differ == 0);
  CHECK(inert > 0);
  CHECK(moving == 0);
}

// Claim: init takes exactly the bytes it says; init and build refuse what they cannot work with, and a
// refused build leaves the table as it was. Method: each refusal by itself.
TEST_CASE("strings in blocks: refusals change nothing, and the memory is exact", "[blocks]") {
  constexpr int B = 16;
  constexpr double T = 1.0 / kFs;
  KeyString key(45);
  const int partials = key.string.bank().modes();
  const std::size_t bytes = BlockString<B>::required_bytes(partials);
  CHECK(BlockString<B>::required_bytes(0) == 0);

  bdsm::HeapArena arena(bytes), short_by_one(bytes - 1);
  BlockString<B> s, homeless;
  CHECK(s.init(arena, 0) == Status::invalid_argument);
  CHECK(arena.used() == 0);
  CHECK(homeless.init(short_by_one, partials) == Status::out_of_memory);
  CHECK(homeless.partials() == 0);
  CHECK(homeless.build(key.string, 1, T, 1.0) == Status::invalid_argument);
  REQUIRE(s.init(arena, partials) == Status::ok);
  CHECK(arena.used() == bytes);
  CHECK_FALSE(s.built());
  REQUIRE(s.build(key.string, 1, T, 1.0) == Status::ok);
  CHECK(s.built());

  const std::vector<double> before(s.table().begin(), s.table().end());
  constexpr double kInf = std::numeric_limits<double>::infinity();
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  const auto refused = [&](const CBString<double>& string, int steps, double sample, double weight) {
    return s.build(string, steps, sample, weight) == Status::invalid_argument &&
           std::equal(before.begin(), before.end(), s.table().begin());
  };
  CHECK(refused(key.string, 0, T, 1.0));
  CHECK(refused(key.string, CBString<double>::kMaxSteps + 1, T, 1.0));
  CHECK(refused(key.string, 1, 0.0, 1.0));
  CHECK(refused(key.string, 1, kInf, 1.0));
  CHECK(refused(key.string, 1, kNan, 1.0));
  CHECK(refused(key.string, 1, T, kNan));
  const KeyString other(60);
  REQUIRE(other.string.bank().modes() != partials);
  CHECK(refused(other.string, 1, T, 1.0));  // another number of partials

  // A damper on the string: its dashpot joins the partials, so none of them is a map of its own any more.
  REQUIRE(key.string.set_dashpot_port(1) == Status::ok);
  REQUIRE(key.string.prepare() == Status::ok);
  REQUIRE(key.string.set_dashpot(0.3) == Status::ok);
  CHECK(refused(key.string, 1, T, 1.0));
  REQUIRE(key.string.set_dashpot(0.0) == Status::ok);
  CHECK(s.build(key.string, 1, T, 1.0) == Status::ok);
  // A string whose coefficients changed and that was not prepared since.
  key.string.bank().set_weight(0, 0, 0.5);
  CHECK(refused(key.string, 1, T, 1.0));
}

// Claim: a head adds to what its row holds already; the state comes back from the bank and goes there
// unchanged; nothing on the audio path allocates (T5). Method: one string, each call once.
TEST_CASE("strings in blocks: pushes add up, states go and come, nothing allocates", "[blocks][rt]") {
  constexpr int B = 16;
  std::mt19937_64 rng(41);
  KeyString key(45);
  CBString<double>& engine = key.string;
  Blocks<B> blocks(engine, key.steps, 1.0);
  BlockString<B>& s = blocks.string;
  std::vector<double> q, v;
  strike(rng, engine, q, v);
  for (int n = 0; n < s.partials(); ++n)
    engine.bank().set_state(n, q[static_cast<std::size_t>(n)], v[static_cast<std::size_t>(n)]);
  const std::vector<double> d = bridge_moves(rng, B);
  double once[B] = {}, twice[B];
  std::fill(std::begin(twice), std::end(twice), 3.0);
  bdsm::BlockAudit<B> audit;
  double sum = 0.0;

  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  s.load_state(engine, 0.0);
  s.head(once);
  s.head(twice);
  sum += block_answer(s.answers().data(), d.data(), B - 1) + s.energy(0.0, 0.0);
  s.store_state(engine, 0.0);
  s.tail(d.data());
  s.tail_head(d.data(), once);
  s.audited_tail(d.data(), 0.0, 0.0, audit);
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
  CHECK(std::isfinite(sum));

  int differ = 0;
  for (int n = 0; n < s.partials(); ++n) {
    const auto i = static_cast<std::size_t>(n);
    differ += engine.bank().position(n) == q[i] && engine.bank().velocity(n) == v[i] ? 0 : 1;
  }
  CHECK(differ == 0);

  // By way of another frame: speeds that count from 0.2 m/s below the end's come back but for rounding.
  constexpr double held = 0.2;
  s.load_state(engine, held);
  CHECK(s.velocity(0) != v[0]);
  double pushes[B] = {};
  s.load_state(engine, 0.0);
  s.head(pushes);
  for (int m = 0; m < B; ++m) CHECK(twice[m] == 3.0 + pushes[m]);
  s.load_state(engine, held);
  s.store_state(engine, held);
  double off = 0.0;
  for (int n = 0; n < s.partials(); ++n)
    off = std::max(off, std::fabs(engine.bank().velocity(n) - v[static_cast<std::size_t>(n)]));
  CHECK(off <= 4e-16);
}

// ===========================================================================================================
// Energy
// ===========================================================================================================

// Claim: at a block's edge the energy is the engine's string's, and an audited block balances in every
// sample: what the string gains is the bridge's work less what the partials lose (ADR-0001 3.2). Method: a
// dozen keys, 40 blocks each; the balance relative to the step's scale; the sum of the losses positive; the
// state after an audited tail the same bits as after a plain one, and the walked state within rounding of it.
TEMPLATE_TEST_CASE("strings in blocks: an audited block balances and changes no bit", "[blocks][energy]",
                   Eight, Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  std::mt19937_64 rng(23);
  double worst = 0.0, worst_apart = 0.0, worst_push = 0.0;
  for (const int note : sample_notes()) {
    const KeyString key(note);
    INFO("note " << note);
    const double w = 0.8;
    Blocks<B> audited(key.string, key.steps, w), plain(key.string, key.steps, w);
    BlockString<B>& s = audited.string;
    std::vector<double> q, v;
    strike(rng, key.string, q, v);
    for (int n = 0; n < s.partials(); ++n) {
      const auto i = static_cast<std::size_t>(n);
      s.set_state(n, q[i], v[i]), plain.string.set_state(n, q[i], v[i]);
    }
    const std::vector<double> d = bridge_moves(rng, 40 * B);
    const double z = impedance(key);
    const double T = 1.0 / kFs;
    double u_b = 1e-6, v_b = 2e-4;  // the end's place and speed
    double off = 0.0, most = 0.0;
    for (int k = 0; k < 40; ++k) {
      const double* moves = &d[static_cast<std::size_t>(k * B)];
      double pushes[B] = {};
      s.head(pushes);
      const double before = s.energy(u_b, v_b);
      bdsm::BlockAudit<B> audit;
      s.audited_tail(moves, u_b, v_b, audit);
      plain.string.tail(moves);
      CHECK(audit.energy[0] == before);
      for (int m = 0; m < B; ++m) {
        const auto i = static_cast<std::size_t>(m);
        const double work = T * audit.reaction[i] * audit.end_speed[i];
        const double scale = audit.energy[i] + audit.energy[i + 1] + std::fabs(work) + audit.dissipated[i];
        worst = std::max(
            worst, std::fabs(audit.energy[i + 1] - audit.energy[i] - work + audit.dissipated[i]) / scale);
        CHECK(audit.dissipated[i] > 0.0);
        // The same force by the block's own way: the immediate answer, the end's spring, the head and the
        // answers.
        const double delta = w * moves[m];
        const double force = z * delta + key.string.boundary_stiffness() * (u_b + 0.5 * T * v_b) +
                             (pushes[m] + block_answer(s.answers().data(), moves, m)) / w;
        off = std::max(off, std::fabs(force - audit.reaction[i]));
        most = std::max(most, std::fabs(force));
        u_b += 0.5 * T * (2.0 * v_b + delta), v_b += delta;
      }
      worst_apart = std::max(worst_apart, audit.apart);
      int differ = 0;
      for (int n = 0; n < s.partials(); ++n)
        differ +=
            s.position(n) == plain.string.position(n) && s.velocity(n) == plain.string.velocity(n) ? 0 : 1;
      CHECK(differ == 0);
    }
    worst_push = std::max(worst_push, off / most);
  }
  std::printf(
      "[blocks] B = %d audited: balance to %.1e, the walked state %.1e from the tail's, the force %.1e from "
      "the block's\n",
      B, worst, worst_apart, worst_push);
  CHECK(worst < 1e-13);
  CHECK(worst_apart < 1e-13);
  CHECK(worst_push < 1e-12);
}
