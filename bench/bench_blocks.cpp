// -- Benchmarks / Strings in blocks: free ones, damped ones and struck ones, 8 to 32 samples in one visit ---
// OBJECT:    what the piano's free strings cost on one thread: by the engine's present kernels, which visit
//            every partial in every sample, and by the block kernels, which visit it once in B samples; what
//            its strings cost in blocks with their dampers on them, at rest, by the free string's partials
//            and by their own, and under a moving pedal, there also with both directions of a string and two
//            strings together; and what ten keys cost while their hammers are at the strings.
// INVARIANT: both forms move the same partials of the same strings, all of them ringing; the counters are
//            taken over the samples moved, so entries of different block lengths can be compared.
// ENFORCED:  structural (one Strings builds both forms, and PairStrings takes its numbers from
//            DampedStrings); the times are held by nothing: compare.py sets them against baseline.json, and
//            only reports unless BDSM_BENCH_STRICT=1.
// SEE:       resonators/block_kernels.hpp (the block kernels, and why the visits are what costs);
//            resonators/block_tables.hpp; resonators/string_layout.hpp (the present kernels' runs);
//            junctions/block_damper.hpp, resonators/block_touch.hpp (strings under a damper);
//            junctions/pair_damper.hpp (the same small step by small step, for dampers that move);
//            resonators/own_partials.hpp (the same by their own partials);
//            junctions/block_key.hpp (struck keys); bench_piano.cpp (BM_PianoBlows, the same blows by the
//            engine's present step in the whole piano); ADR-0017 2 and 5.2 (where the time goes, and what was
//            expected).
//
//   BM_FreeStrings<sample_t>/s    the engine's present step: free_run and apply_run of a StringLayout,
//                                 whose strings have the piano's three ports (hammer, damper, bridge end)
//   BM_BlockStrings<B>/s          tail and head of a block of B samples in one visit, B = 8, 16 and 32
//
//   BM_BlockDampers<B>/s          tail and head of a block of B samples of strings on which a damper's felt
//                                 rests with two points, its pulls and what they push
//   BM_BlockPedal<B>/s            the same while every damper changes its strength at each control tick
//   BM_BlockPedalTwins<B>/0       the same, each string's second direction taking its damper's numbers over
//                                 from the first
//   BM_PairPedal<B>/s             these strings by PairDamper, B = 16 and 32: last block's moves of the
//                                 bridge as the free string takes them, and the next block under the felt
//   BM_PairDampers<B>/s           likewise with the felts at rest, whose answer to the moves comes with them
//   BM_PairTables<B>              making PairDamper's tables of C2 under its damper, at plan time
//   BM_BlockOwn<B>/s              strings on which a felt rests, by the partials that string and felt have
//                                 together
//   BM_OwnChange/w                all strings of the piano that have a damper from the free string's partials
//                                 to their own (w = 0) and back (w = 1), once; and the same with a string's
//                                 two directions in one pass (w = 2 and 3)
//   BM_OwnPartials                finding the own partials of C2 under its damper, at plan time
//   BM_BlockKeys<B>/c/n           ten keys struck at full force, their dampers up, for the first n samples
//                                 after the throw: the hammers' small steps and their strings' visits
//   BM_BlockKeyAgain<B>/c         what it costs, beside the block itself, to take these keys through a
//                                 block once more: mark(), back() and realign(), once each
//
//   s = 1    one string, C2, whose numbers stay in the processor's nearest memory; by PairDamper in both
//            its directions, by all others in one
//   s = 0    every string of the piano in both directions, some 20,000 partials: more than fit there, as in
//            the piano
//
//   c = 0    C2 to C6; 1: G3 to E4, the dearest; 2: the ten highest; 3: the ten lowest (ten_keys.hpp)
//   n = 128  while the felts press; n = 384, 8 ms, holds the hammers' flights back as well
//
// One iteration is 16 samples, or with dampers and in blocks of 32 the 32 from one control tick to the next.
// The free strings all run at the host's rate here: a sub-stepped key that rests has a pass of its own today
// (BM_SubstepQuietLayout), somewhat cheaper than the one here. The damped strings take the small steps that
// the piano gives them; what they cost sample by sample is in BM_Piano/0 and BM_DamperTypical/0, together
// with their bridge.
//
// The counters. items_per_second counts partials moved by a sample. ns_per_partial is the time that a
// partial takes per sample. core_share_48k is the share of a core that the entry needs in real time at
// 48 kHz. Struck keys: us_a_sample, and laws, how often the felts' law is evaluated per felt that could press
// and small step.
//
// Not here: the bridge, the board and the short sums that join the parts of a block (block_answer), which
// belong to whoever solves the bridge: 32 rows of at most 15 products a sample. The struck keys' strings hang
// on a bridge that stands still, which costs them the same as one that moves.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/control/midi.hpp"
#include "bdsm/junctions/block_damper.hpp"
#include "bdsm/junctions/block_key.hpp"
#include "bdsm/junctions/pair_damper.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/resonators/block_tables.hpp"
#include "bdsm/resonators/own_partials.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

#include "ten_keys.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr int kSamples = 16;    ///< samples per iteration
constexpr int kPorts = 3;       ///< hammer, damper, bridge end
constexpr int kRows = 32;       ///< the bridge's rows, over which the strings are dealt out
constexpr int kOneString = 36;  ///< C2, alone

/// The strings of the default piano, or C2's first alone, in a StringLayout as the engine keeps them, every
/// partial in motion.
template <class T>
struct Strings {
  explicit Strings(bool one) {
    const auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(kFs));
    std::vector<bdsm::StringPhysics> physics;
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
      if (one && k != kOneString - bdsm::PianoSpec::kLowestNote) continue;
      const bdsm::StringKeySpec& key = spec->keys[k].key;
      for (int i = 0; i < (one ? 1 : key.unison); ++i)
        for (int pol = 0; pol < (one ? 1 : 2); ++pol)
          physics.push_back(bdsm::StringKey<T>::polarized(key, i, pol));
    }
    typename bdsm::StringLayout<T>::Capacity cap;
    cap.strings = static_cast<int>(physics.size());
    cap.ports = kPorts;
    for (const auto& p : physics) cap.modes += bdsm::string_bank_modes(p, kFs);
    partials = cap.modes;
    arena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(cap));
    ok = layout.init(*arena, cap) == bdsm::Status::ok;
    for (const auto& p : physics) {
      strings.push_back(std::make_unique<bdsm::CBString<T>>());
      bdsm::CBString<T>& s = *strings.back();
      const double at[2] = {0.12, 0.13};
      ok = ok && s.init(layout, bdsm::string_bank_modes(p, kFs), kPorts - 1, kFs) == bdsm::Status::ok &&
           bdsm::configure_cb_string(s, p, at, kFs) == bdsm::Status::ok;
      if (!ok) return;
      for (int n = 0; n < s.bank().modes(); ++n)
        s.bank().set_state(n, 1e-6 * std::cos(n), 1e-3 * std::sin(n));
    }
  }
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::StringLayout<T> layout;
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;
  int partials = 0;
  bool ok = false;  ///< everything was built
};

/// The counters of an entry that moves `partials` partials by `per_iteration` samples an iteration.
void count(benchmark::State& state, int partials, int per_iteration = kSamples) {
  const double samples = static_cast<double>(state.iterations()) * per_iteration;
  state.SetItemsProcessed(static_cast<std::int64_t>(samples) * partials);
  state.counters["partials"] = partials;
  state.counters["ns_per_partial"] = benchmark::Counter(
      samples * partials * 1e-9, benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
  state.counters["core_share_48k"] =
      benchmark::Counter(samples / kFs, benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

/// The changes of the bridge's speed that drive the strings, for a control period [m/s].
using Moves = std::array<double, bdsm::kControlPeriod>;
Moves moves() {
  Moves d{};
  for (std::size_t m = 0; m < d.size(); ++m) d[m] = 1e-6 * std::sin(0.7 * static_cast<double>(m));
  return d;
}

/// The present step, sample by sample: each string's free terms, then its partials moved by its end's change.
template <class T>
void BM_FreeStrings(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  Strings<T> rig(state.range(0) == 1);
  if (!rig.ok) {
    state.SkipWithError("the strings were not built");
    return;
  }
  const int count_of = static_cast<int>(rig.strings.size());
  const std::vector<double> none(rig.strings.size() * (kPorts - 1),
                                 0.0);  // no force on hammer or damper ports
  const Moves d = moves();
  for (auto _ : state) {
    for (int m = 0; m < kSamples; ++m) {
      const double delta = d[static_cast<std::size_t>(m)];
      rig.layout.template free_run<kPorts, false>(0, count_of, nullptr, 0, nullptr);
      rig.layout.template apply_run<kPorts, false>(
          0, count_of, none.data(), kPorts - 1, [delta](int) noexcept BDSM_NONBLOCKING { return delta; },
          nullptr);
    }
    benchmark::DoNotOptimize(rig.strings[0]->bank().flow_end(0));
    benchmark::ClobberMemory();
  }
  count(state, rig.partials);
}
BENCHMARK(BM_FreeStrings<bdsm::sample_t>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);

/// The same strings in blocks of B samples: each string's tail and next head in one visit, its pushes added
/// to one of 32 rows.
template <int B>
void BM_BlockStrings(benchmark::State& state) {
  constexpr int kRun = std::max(B, kSamples);  // samples an iteration
  bdsm::DenormalGuard guard;
  Strings<double> rig(state.range(0) == 1);
  std::size_t bytes = 0;
  for (const auto& s : rig.strings) bytes += bdsm::BlockString<B>::required_bytes(s->bank().modes());
  bdsm::HeapArena arena(bytes);
  std::vector<std::unique_ptr<bdsm::BlockString<B>>> blocks;
  for (const auto& s : rig.strings) {
    blocks.push_back(std::make_unique<bdsm::BlockString<B>>());
    rig.ok = rig.ok && blocks.back()->init(arena, s->bank().modes()) == bdsm::Status::ok &&
             blocks.back()->build(*s, 1, 1.0 / kFs, 1.0) == bdsm::Status::ok;
    if (rig.ok) blocks.back()->load_state(*s, 0.0);
  }
  if (!rig.ok) {
    state.SkipWithError("the strings were not built");
    return;
  }
  const Moves d = moves();
  std::vector<double> pushes(static_cast<std::size_t>(kRows * B), 0.0);
  for (auto _ : state) {
    for (int m = 0; m < kRun; m += B)
      for (std::size_t s = 0; s < blocks.size(); ++s)
        blocks[s]->tail_head(&d[static_cast<std::size_t>(m)], &pushes[(s * kRows / blocks.size()) * B]);
    benchmark::DoNotOptimize(pushes.data());
    benchmark::ClobberMemory();
  }
  count(state, rig.partials, kRun);
}
BENCHMARK(BM_BlockStrings<8>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockStrings<16>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockStrings<32>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);

/// Every string of the piano that has a damper, or C2's first alone, in blocks of B samples with the damper
/// at rest on it, every partial in motion.
template <int B>
struct DampedStrings {
  explicit DampedStrings(bool one) {
    const auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(kFs));
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
      if (one && k != kOneString - bdsm::PianoSpec::kLowestNote) continue;
      const bdsm::StringKeySpec& key = spec->keys[k].key;
      if (!key.damper.has_damper) continue;
      for (int i = 0; i < (one ? 1 : key.unison); ++i)
        for (int pol = 0; pol < (one ? 1 : 2); ++pol) add(key, i, pol);
    }
    std::size_t bytes = 0;
    for (const auto& s : strings)
      bytes += bdsm::BlockDampedString<B>::required_bytes(s->string.bank().modes(), s->steps, 2);
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    for (auto& s : strings) {
      ok = ok && s->block.init(*arena, s->string.bank().modes(), s->steps, 2) == bdsm::Status::ok &&
           s->block.build(s->string, 1.0 / kFs, 1.0) == bdsm::Status::ok &&
           s->block.set_strength(s->full) == bdsm::Status::ok;
      for (int n = 0; n < s->block.partials(); ++n)
        s->block.set_state(n, 1e-6 * std::cos(n), 1e-3 * std::sin(n));
      partials += s->block.partials();
    }
  }
  /// One string: the engine's, which gives its numbers, and the same in blocks.
  struct One {
    std::unique_ptr<bdsm::HeapArena> arena;
    bdsm::CBString<double> string;
    bdsm::BlockDampedString<B> block;
    int steps = 1;      ///< small steps in a sample
    double full = 0.0;  ///< the damper's strength at rest [kg/s]
  };
  /// Builds unison string `unison` of a key in one direction of its motion, as the key does.
  void add(const bdsm::StringKeySpec& key, int unison, int polarization) {
    auto s = std::make_unique<One>();
    s->steps = key.substeps > 1 ? key.substeps : 1;
    const bdsm::StringPhysics p = bdsm::StringKey<double>::polarized(key, unison, polarization);
    const int modes = bdsm::string_bank_modes(p, kFs);
    s->arena = std::make_unique<bdsm::HeapArena>(bdsm::CBString<double>::required_bytes(modes, 3));
    const double x = key.damper.position;
    const double at[3] = {key.hammer.strike_position, x, x};
    s->full = bdsm::damper_c_for_t60(p, x, key.damper.width_m, key.damper.t60_s);
    ok = ok && s->string.init(*s->arena, modes, 3, s->steps * kFs) == bdsm::Status::ok &&
         bdsm::configure_cb_string(s->string, p, at, kFs) == bdsm::Status::ok &&
         bdsm::configure_damper(s->string, p, 1, key.damper, s->full, true) == bdsm::Status::ok;
    strings.push_back(std::move(s));
  }
  std::vector<std::unique_ptr<One>> strings;
  std::unique_ptr<bdsm::HeapArena> arena;
  int partials = 0;
  bool ok = true;  ///< everything was built
};

/// What the dampers of damped_blocks() do: they rest; or every one gets another strength at the tick, which
/// each string works out by itself, or which a string's second direction takes over from the first.
enum class Pedal { rests, moves, moves_twins };
/// A control period of the damped strings, tail and next head block by block, each string's pushes added to
/// one of 32 rows.
template <int B, Pedal kPedal>
void damped_blocks(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  DampedStrings<B> rig(state.range(0) == 1);
  if (!rig.ok) {
    state.SkipWithError("the strings were not built");
    return;
  }
  const Moves d = moves();
  std::vector<double> pushes(static_cast<std::size_t>(kRows * B), 0.0);
  const std::size_t count_of = rig.strings.size();
  for (auto& s : rig.strings) s->block.head(0.0, pushes.data());
  bool up = false;
  for (auto _ : state) {
    for (int m = 0; m < bdsm::kControlPeriod; m += B)
      for (std::size_t i = 0; i < count_of; ++i) {
        auto& s = *rig.strings[i];
        const double* row_moves = &d[static_cast<std::size_t>(m)];
        if (kPedal != Pedal::rests && m == 0) {
          s.block.settle(row_moves);
          if (kPedal == Pedal::moves_twins && i % 2 == 1)  // add() has the two directions side by side
            (void)s.block.set_strength_as(rig.strings[i - 1]->block);
          else
            (void)s.block.set_strength(up ? s.full : 0.99 * s.full);
        }
        s.block.tail_head(row_moves, 0.0, &pushes[(i * kRows / count_of) * B]);
      }
    up = !up;
    benchmark::DoNotOptimize(pushes.data());
    benchmark::ClobberMemory();
  }
  count(state, rig.partials, bdsm::kControlPeriod);
}
/// Dampers at rest on their strings.
template <int B>
void BM_BlockDampers(benchmark::State& state) {
  damped_blocks<B, Pedal::rests>(state);
}
BENCHMARK(BM_BlockDampers<8>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockDampers<16>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockDampers<32>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
/// Dampers that move with the pedal, all of them at every tick.
template <int B>
void BM_BlockPedal(benchmark::State& state) {
  damped_blocks<B, Pedal::moves>(state);
}
BENCHMARK(BM_BlockPedal<8>)->Arg(0)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockPedal<16>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockPedal<32>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
/// The same with each damper's numbers worked out once for a string's two directions.
template <int B>
void BM_BlockPedalTwins(benchmark::State& state) {
  damped_blocks<B, Pedal::moves_twins>(state);
}
BENCHMARK(BM_BlockPedalTwins<16>)->Arg(0)->Unit(benchmark::kMicrosecond);

/// The damped strings with both directions of each together. The two share their numbers; of C2 alone the
/// second one is a copy of the first.
template <int B>
struct PairStrings : DampedStrings<16> {
  explicit PairStrings(bool one) : DampedStrings<16>(one) {
    const std::size_t each = one ? 1 : 2;  // a string's directions follow each other in `strings`
    std::size_t bytes = 0;
    for (std::size_t i = 0; i < strings.size(); i += each)
      bytes += bdsm::PairDamper<B>::required_bytes(strings[i]->block.partials(), strings[i]->steps);
    memory = std::make_unique<bdsm::HeapArena>(bytes);
    for (std::size_t i = 0; i < strings.size(); i += each) {
      const One& up = *strings[i];
      const One& across = *strings[i + each - 1];
      auto p = std::make_unique<Pair>();
      ok = ok && p->felt.init(*memory, up.block.partials(), up.steps) == bdsm::Status::ok &&
           p->felt.build(up.block.touch_source(), up.full) == bdsm::Status::ok;
      if (!ok) return;
      p->full = up.full;
      p->state.assign(static_cast<std::size_t>(bdsm::pair_state_size(up.block.partials())), 0.0);
      p->next = p->state;
      bdsm::gather_pair(up.block, across.block, p->next.data());
      pairs.push_back(std::move(p));
    }
    if (one) partials *= 2;
  }
  /// One string: its felt and the numbers of its motion, at a block's start and at its end.
  struct Pair {
    bdsm::PairDamper<B> felt;
    std::vector<double> state, next;
    double full = 0.0;  ///< the damper's strength at rest [kg/s]
  };
  std::unique_ptr<bdsm::HeapArena> memory;  ///< of the felts
  std::vector<std::unique_ptr<Pair>> pairs;
};

/// A control period of the damped strings, both directions of a string and two strings at once: the bridge's
/// moves of the last block, then the next block under the felt. `kMoves`: the felts move, and the moves go to
/// the free string; otherwise they rest, and it takes the moves together with their answer.
template <int B, bool kMoves>
void pair_blocks(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  PairStrings<B> rig(state.range(0) == 1);
  if (!rig.ok) {
    state.SkipWithError("the strings were not built");
    return;
  }
  const Moves d = moves();
  std::array<double, 2 * bdsm::kControlPeriod> both{};
  for (std::size_t m = 0; m < both.size() / 2; ++m) both[2 * m] = both[2 * m + 1] = d[m];
  std::vector<double> pushes(static_cast<std::size_t>(kRows * 2 * B), 0.0);
  std::vector<double> pulls(static_cast<std::size_t>(2 * bdsm::PairPulls::size(B * bdsm::kMaxTouchSteps)),
                            0.0);
  using Felt = bdsm::PairDamper<B>;
  const std::size_t count_of = rig.pairs.size();
  bool up = false;
  for (auto _ : state) {
    for (int m = 0; m < bdsm::kControlPeriod; m += B)
      for (std::size_t i = 0; i < count_of; i += 2) {
        typename Felt::Block visit[2];
        const std::size_t strings = std::min<std::size_t>(2, count_of - i);
        for (std::size_t k = 0; k < strings; ++k) {
          auto& s = *rig.pairs[i + k];
          const double* row_moves = &both[static_cast<std::size_t>(2 * m)];
          if (kMoves)
            s.felt.take_answer(row_moves, s.next.data(), s.state.data());
          else
            s.felt.take_rested(row_moves, s.next.data(), s.state.data());
          visit[k].felt = &s.felt;
          visit[k].strength = kMoves && up ? 0.99 * s.full : s.full;
          visit[k].from = s.state.data();
          visit[k].to = s.next.data();
          visit[k].pulls = {pulls.data() + k * pulls.size() / 2, s.felt.small_steps()};
          visit[k].pushes = &pushes[((i + k) * kRows / count_of) * 2 * B];
        }
        if (strings == 2)
          Felt::press(visit[0], visit[1]);
        else
          Felt::press(visit[0]);
      }
    up = !up;
    benchmark::DoNotOptimize(pushes.data());
    benchmark::ClobberMemory();
  }
  count(state, rig.partials, bdsm::kControlPeriod);
}
/// Dampers that move with the pedal, a string's two directions together.
template <int B>
void BM_PairPedal(benchmark::State& state) {
  pair_blocks<B, true>(state);
}
BENCHMARK(BM_PairPedal<16>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_PairPedal<32>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
/// Dampers at rest, likewise.
template <int B>
void BM_PairDampers(benchmark::State& state) {
  pair_blocks<B, false>(state);
}
BENCHMARK(BM_PairDampers<16>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_PairDampers<32>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
/// The plan-time work for one string, C2's.
template <int B>
void BM_PairTables(benchmark::State& state) {
  DampedStrings<16> rig(true);
  if (!rig.ok) {
    state.SkipWithError("the string was not built");
    return;
  }
  const auto& s = *rig.strings[0];
  bdsm::HeapArena arena(bdsm::PairDamper<B>::required_bytes(s.block.partials(), s.steps));
  bdsm::PairDamper<B> felt;
  bool ok = felt.init(arena, s.block.partials(), s.steps) == bdsm::Status::ok;
  for (auto _ : state) ok = felt.build(s.block.touch_source(), s.full) == bdsm::Status::ok && ok;
  if (!ok) state.SkipWithError("the tables were not made");
  state.counters["partials"] = s.block.partials();
}
BENCHMARK(BM_PairTables<16>)->Unit(benchmark::kMillisecond);
BENCHMARK(BM_PairTables<32>)->Unit(benchmark::kMillisecond);

/// The damped strings again, each by its own partials as well; the two directions of motion share theirs.
template <int B>
struct OwnStrings : DampedStrings<B> {
  explicit OwnStrings(bool one) : DampedStrings<B>(one) {
    std::size_t bytes = 0, work = 0;
    for (const auto& s : this->strings) {
      bytes += bdsm::OwnPartials::required_bytes(s->block.partials()) +
               bdsm::BlockOwnString<B>::required_bytes(s->block.partials());
      work = std::max(work, bdsm::OwnPartials::scratch(s->block.partials()));
    }
    memory = std::make_unique<bdsm::HeapArena>(bytes);
    std::vector<bdsm::la::Dd> scratch(work);
    for (const auto& s : this->strings) {
      const int n = s->block.partials();
      const bool shared =
          own.size() % 2 == 1 && bdsm::OwnPartials::same(this->strings[own.size() - 1]->block.touch_source(),
                                                         s->block.touch_source());
      if (!shared) {
        shapes.push_back(std::make_unique<bdsm::OwnPartials>());
        this->ok = this->ok && shapes.back()->init(*memory, n) == bdsm::Status::ok &&
                   shapes.back()->build(s->block.touch_source(), s->full, scratch) == bdsm::Status::ok;
      }
      own.push_back(std::make_unique<bdsm::BlockOwnString<B>>());
      this->ok = this->ok && own.back()->init(*memory, n) == bdsm::Status::ok &&
                 own.back()->build(*shapes.back(), 1.0) == bdsm::Status::ok;
      if (!this->ok) return;
      own.back()->take(s->block, 0.0);
    }
  }
  std::unique_ptr<bdsm::HeapArena> memory;                    ///< of the two below
  std::vector<std::unique_ptr<bdsm::OwnPartials>> shapes;     ///< the own partials, for one string or two
  std::vector<std::unique_ptr<bdsm::BlockOwnString<B>>> own;  ///< the strings by them
};
/// Dampers at rest on their strings, a control period of tails and next heads by the strings' own partials.
template <int B>
void BM_BlockOwn(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  OwnStrings<B> rig(state.range(0) == 1);
  if (!rig.ok) {
    state.SkipWithError("the strings were not built");
    return;
  }
  const Moves d = moves();
  std::vector<double> pushes(static_cast<std::size_t>(kRows * B), 0.0);
  const std::size_t count_of = rig.own.size();
  for (auto _ : state) {
    for (int m = 0; m < bdsm::kControlPeriod; m += B)
      for (std::size_t i = 0; i < count_of; ++i) {
        rig.own[i]->tail(&d[static_cast<std::size_t>(m)]);
        rig.own[i]->head(0.0, &pushes[(i * kRows / count_of) * B]);
      }
    benchmark::DoNotOptimize(pushes.data());
    benchmark::ClobberMemory();
  }
  count(state, rig.partials, bdsm::kControlPeriod);
}
BENCHMARK(BM_BlockOwn<8>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockOwn<16>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockOwn<32>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
/// Every damped string of the piano over to its own partials, or back; one after the other, or a string's two
/// directions in one pass.
void BM_OwnChange(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  OwnStrings<16> rig(false);
  if (!rig.ok) {
    state.SkipWithError("the strings were not built");
    return;
  }
  const bool back = state.range(0) % 2 == 1, together = state.range(0) >= 2;
  using Own = bdsm::BlockOwnString<16>;
  for (auto _ : state) {
    for (std::size_t i = 0; i < rig.own.size(); i += together ? 2 : 1) {
      Own& own = *rig.own[i];
      bdsm::BlockPartials& free = rig.strings[i]->block;
      if (together && back)
        Own::give_both({&own, rig.own[i + 1].get()}, {&free, &rig.strings[i + 1]->block}, {0.0, 0.0});
      else if (together)
        Own::take_both({&own, rig.own[i + 1].get()}, {&free, &rig.strings[i + 1]->block}, {0.0, 0.0});
      else if (back)
        own.give(free, 0.0);
      else
        own.take(free, 0.0);
    }
    benchmark::ClobberMemory();
  }
  state.counters["us_a_string"] =
      benchmark::Counter(static_cast<double>(state.iterations()) * static_cast<double>(rig.own.size()) * 1e-6,
                         benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}
BENCHMARK(BM_OwnChange)->DenseRange(0, 3)->Unit(benchmark::kMicrosecond);
/// The plan-time work for one string, C2's, of 97 partials.
void BM_OwnPartials(benchmark::State& state) {
  DampedStrings<16> rig(true);
  if (!rig.ok) {
    state.SkipWithError("the string was not built");
    return;
  }
  const auto& s = *rig.strings[0];
  bdsm::HeapArena arena(bdsm::OwnPartials::required_bytes(s.block.partials()));
  bdsm::OwnPartials shape;
  std::vector<bdsm::la::Dd> scratch(bdsm::OwnPartials::scratch(s.block.partials()));
  bool ok = shape.init(arena, s.block.partials()) == bdsm::Status::ok;
  for (auto _ : state) ok = shape.build(s.block.touch_source(), s.full, scratch) == bdsm::Status::ok && ok;
  if (!ok) state.SkipWithError("the own partials were not found");
  state.counters["partials"] = s.block.partials();
}
BENCHMARK(BM_OwnPartials)->Unit(benchmark::kMillisecond);

/// Ten keys of the piano whose strings and hammers go in blocks, each by itself, on rows that stand still.
template <int B>
struct StruckKeys {
  static constexpr std::size_t kKeys = 10;
  using Key = bdsm::BlockKey<B>;

  explicit StruckKeys(const std::array<int, kKeys>& notes) {
    // 1. A piano of these keys, which has their strings and hammers as the engine builds them.
    const auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(kFs));
    for (auto& key : spec->keys) key.present = false;
    for (const int note : notes) spec->keys[note - bdsm::PianoSpec::kLowestNote].present = true;
    speed = spec->control.params.touch.speed_mps(bdsm::velocity14(127));
    home = std::make_unique<bdsm::HeapArena>(bdsm::Piano<double>::required_bytes(*spec));
    piano = std::make_unique<bdsm::Piano<double>>();
    ok = piano->init(*home, *spec) == bdsm::Status::ok;
    // 2. Each in blocks.
    for (std::size_t i = 0; ok && i < kKeys; ++i)
      ok = build(keys[i], arenas[i], spec->keys[notes[i] - bdsm::PianoSpec::kLowestNote].key,
                 notes[i] - bdsm::PianoSpec::kLowestNote);
  }
  /// One key as the piano wires it: its two directions of motion on the rows 0 and 1.
  bool build(Key& key, std::unique_ptr<bdsm::HeapArena>& arena, const bdsm::StringKeySpec& spec, int k) {
    typename Key::Size size;
    size.felts = spec.unison;
    size.steps = spec.substeps > 1 ? spec.substeps : 1;
    size.points = piano->string(k, 0, 0).dashpot_points();
    const bdsm::HammerPush push = bdsm::hammer_push(spec.hammer.horizontal_fraction);
    std::vector<typename Key::template Unison<double>> strings;
    for (int c = 0; c < size.felts; ++c) {
      auto& u = strings.emplace_back();
      u.string = {&piano->string(k, c, 0), &piano->string(k, c, 1)};
      u.row = {0, 1};
      u.share = {-push.vertical, -push.horizontal};
      for (std::size_t t = 0; t < 2; ++t)
        partials += size.partials[2 * static_cast<std::size_t>(c) + t] = u.string[t]->bank().modes();
    }
    felts_and_steps += size.felts * size.steps;
    arena = std::make_unique<bdsm::HeapArena>(Key::required_bytes(size));
    key.follow(0, still.data()), key.follow(1, still.data());
    return key.init(*arena, size) == bdsm::Status::ok &&
           key.build(std::span<const typename Key::template Unison<double>>(strings), 0,
                     spec.hammer.felt_law(), piano->hammer(k).y0(0), 1.0 / kFs) == bdsm::Status::ok;
  }
  /// Strings at rest, a block open, the hammers a thirtieth of a millimeter and more away.
  void rest() {
    const std::array<double, bdsm::kMaxHammerFelts * 2> none{};
    for (Key& key : keys) {
      for (int s = 0; s < key.strings(); ++s) {
        auto& x = key.string(s / 2, s % 2);
        for (int n = 0; n < x.partials(); ++n) x.set_state(n, 0.0, 0.0);
      }
      key.enter(none.data(), none.data(), none.data());
    }
  }
  /// The throw and the `samples` after it. Returns something that depends on all of it.
  double blow(int samples) {
    double pushed = 0.0;
    for (Key& key : keys) key.strike(speed);
    for (int m = 0; m < samples; ++m) {
      const int at = m % B;
      for (Key& key : keys) key.before(at);
      for (Key& key : keys) pushed += key.push(0, at) + key.push(1, at);
      for (Key& key : keys) key.after(at);
      if (at < B - 1) continue;
      for (Key& key : keys) key.close(), key.open(still.data());
    }
    return pushed;
  }
  [[nodiscard]] std::uint64_t evaluations() const {
    std::uint64_t all = 0;
    for (const Key& key : keys) all += key.evaluations();
    return all;
  }

  std::unique_ptr<bdsm::HeapArena> home;
  std::unique_ptr<bdsm::Piano<double>> piano;
  std::array<std::unique_ptr<bdsm::HeapArena>, kKeys> arenas;
  std::array<Key, kKeys> keys;
  std::array<double, B> still{};  ///< the rows' moves: none
  double speed = 0.0;             ///< of the hammers at full force [m/s]
  int partials = 0;
  int felts_and_steps = 0;  ///< felts times small steps a sample, over the ten keys
  bool ok = false;          ///< everything was built
};
/// Ten hard blows, from the throw to n samples after it.
template <int B>
void BM_BlockKeys(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  StruckKeys<B> rig(bench::kTenKeys[static_cast<std::size_t>(state.range(0))]);
  if (!rig.ok) {
    state.SkipWithError("the keys were not built");
    return;
  }
  const int samples = static_cast<int>(state.range(1));
  std::uint64_t before = 0;
  for (auto _ : state) {
    state.PauseTiming();
    rig.rest();
    if (before == 0) before = rig.evaluations();
    state.ResumeTiming();
    double pushed = rig.blow(samples);
    benchmark::DoNotOptimize(pushed);
  }
  count(state, rig.partials, samples);
  const double all = static_cast<double>(state.iterations()) * samples;
  state.counters["us_a_sample"] =
      benchmark::Counter(all * 1e-6, benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
  state.counters["laws"] = static_cast<double>(rig.evaluations() - before) / all / rig.felts_and_steps;
  for (const auto& key : rig.keys)
    if (key.misses() != 0) state.SkipWithError("a hammer's forces were not found");
}
BENCHMARK(BM_BlockKeys<8>)->ArgsProduct({{0, 1, 2, 3}, {128}})->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockKeys<16>)->ArgsProduct({{0, 1, 2, 3}, {128, 384}})->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockKeys<32>)->ArgsProduct({{0, 1, 2, 3}, {128, 384}})->Unit(benchmark::kMicrosecond);

/// What a block more than once costs beside the block: ten keys keep its start, go back to it, and take the
/// bridge's last word.
template <int B>
void BM_BlockKeyAgain(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  StruckKeys<B> rig(bench::kTenKeys[static_cast<std::size_t>(state.range(0))]);
  if (!rig.ok) {
    state.SkipWithError("the keys were not built");
    return;
  }
  rig.rest();
  const double* const off[2] = {rig.still.data(), rig.still.data()};
  int strings = 0;
  for (const auto& key : rig.keys) strings += key.strings();
  for (auto _ : state) {
    for (auto& key : rig.keys) key.mark(), key.back(), key.realign(off);
    benchmark::ClobberMemory();
  }
  state.counters["ns_a_string"] =
      benchmark::Counter(static_cast<double>(state.iterations()) * strings * 1e-9,
                         benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}
BENCHMARK(BM_BlockKeyAgain<32>)->Arg(0)->Arg(3)->Unit(benchmark::kMicrosecond);

}  // namespace
