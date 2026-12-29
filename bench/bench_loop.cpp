// -- Benchmarks / The strings of the full soundboard: 32 samples in one visit, both directions at once ------
// OBJECT:    what the piano's strings cost on one thread when they go 32 samples at a time with both of their
//            directions in one pass: free strings, strings under a felt at rest, and strings whose end has
//            not moved.
// INVARIANT: every partial of every string is in motion; the counters are taken over partials, directions and
//            samples, so the entries can be compared with those of bench_blocks.cpp, which takes one
//            direction after the other and blocks of 8 or 16.
// ENFORCED:  structural (one rig builds all entries' strings); the times are held by nothing: compare.py sets
//            them against baseline.json, and only reports unless BDSM_BENCH_STRICT=1.
// SEE:       resonators/pair_string.hpp (the passes); resonators/pair_body.hpp (what they are made from);
//            junctions/loop_contract.hpp (why 32 samples); bench_blocks.cpp (BM_BlockStrings and BM_BlockOwn,
//            the same strings one direction after the other).
//
//   BM_PairStrings/0/s    tail and next head of the strings by their free partials
//   BM_PairStrings/1/s    the same by the own partials of the strings that have a damper, with it on them
//   BM_PairStrings/2/s    free strings whose row has kept its speed: go and next head
//
//   s = 1    one string, C2, whose numbers stay in the processor's nearest memory
//   s = 0    every string of the piano, some 10,000 partials in two directions each
//
// One iteration is a block of 32 samples. items_per_second counts partials moved by a sample in one
// direction, ns_per_partial is the time that takes, and core_share_48k the share of a core that the entry
// needs in real time at 48 kHz.
//
// Not here: the row and the soundboard, the hammers, felts that move.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/resonators/own_partials.hpp"
#include "bdsm/resonators/pair_body.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/resonators/pair_string.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr int kB = bdsm::kLoopBlock;  ///< samples in a block
constexpr int kD = bdsm::kPairDirections;
constexpr int kOneString = 36;  ///< C2, alone

/// The strings of the default piano, or C2's first alone, each once for its two directions.
struct PairRig {
  /// One string: the engine's, which gives its numbers, and what is made of them.
  struct One {
    std::unique_ptr<bdsm::HeapArena> arena;
    bdsm::CBString<double> string;
    bdsm::PairBody body;
    bdsm::PairString<kB> free;
    bdsm::OwnPartials shape;
    bdsm::PairString<kB> own;
    std::vector<double> state;
  };
  PairRig(bool one, bool felts) {
    const auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(kFs));
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
      if (one && k != kOneString - bdsm::PianoSpec::kLowestNote) continue;
      const bdsm::StringKeySpec& key = spec->keys[k].key;
      if (felts && !key.damper.has_damper) continue;
      for (int i = 0; ok && i < (one ? 1 : key.unison); ++i) ok = add(key, i, felts);
    }
  }
  /// Builds unison string `unison` of a key as the key does, and its tables, every partial in motion.
  bool add(const bdsm::StringKeySpec& key, int unison, bool felts) {
    using bdsm::Status;
    strings.push_back(std::make_unique<One>());
    One& s = *strings.back();
    const int steps = std::max(key.substeps, 1);
    const bdsm::StringPhysics p = bdsm::StringKey<double>::polarized(key, unison, 0);
    const int modes = bdsm::string_bank_modes(p, kFs);
    const int ports = felts ? 3 : 1;
    s.arena = std::make_unique<bdsm::HeapArena>(
        bdsm::CBString<double>::required_bytes(modes, ports) + bdsm::PairBody::required_bytes(modes) +
        2 * bdsm::PairString<kB>::required_bytes(modes) + bdsm::OwnPartials::required_bytes(modes));
    const double x = key.damper.position;
    const double at[3] = {key.hammer.strike_position, x, x};
    if (s.string.init(*s.arena, modes, ports, steps * kFs) != Status::ok ||
        bdsm::configure_cb_string(s.string, p, std::span<const double>(at, static_cast<std::size_t>(ports)),
                                  kFs) != Status::ok)
      return false;
    const double full = felts ? bdsm::damper_c_for_t60(p, x, key.damper.width_m, key.damper.t60_s) : 0.0;
    if (felts && bdsm::configure_damper(s.string, p, 1, key.damper, full, true) != Status::ok) return false;
    if (s.body.init(*s.arena, modes) != Status::ok ||
        s.body.build(s.string, s.string, steps, 1.0 / kFs) != Status::ok ||
        s.free.init(*s.arena, modes) != Status::ok || s.free.build(s.body.source()) != Status::ok)
      return false;
    if (felts) {
      std::vector<bdsm::la::Dd> scratch(bdsm::OwnPartials::scratch(modes));
      if (s.shape.init(*s.arena, modes) != Status::ok ||
          s.shape.build(s.body.felt(), full, scratch) != Status::ok ||
          s.own.init(*s.arena, modes) != Status::ok || s.own.build(s.shape, 1.0) != Status::ok)
        return false;
    }
    s.state.resize(static_cast<std::size_t>(bdsm::pair_state_size(modes)));
    for (int n = 0; n < modes; ++n)
      for (int d = 0; d < kD; ++d) {
        s.state[static_cast<std::size_t>(bdsm::pair_place(n) + d)] = 1e-6 * std::cos(n + d);
        s.state[static_cast<std::size_t>(bdsm::pair_speed(n) + d)] = 1e-3 * std::sin(n + d);
      }
    partials += modes;
    return true;
  }
  std::vector<std::unique_ptr<One>> strings;
  int partials = 0;
  bool ok = true;  ///< everything was built
};

/// A block of every string: its state over the moves of its row, then what it will push in the next one.
void BM_PairStrings(benchmark::State& state) {
  const int kind = static_cast<int>(state.range(0));
  bdsm::DenormalGuard guard;
  PairRig rig(state.range(1) == 1, kind == 1);
  if (!rig.ok) {
    state.SkipWithError("the strings were not built");
    return;
  }
  // Moves small enough that nothing grows over the iterations: the partials ring on by themselves.
  std::array<double, static_cast<std::size_t>(kD * kB)> d{};
  for (std::size_t m = 0; m < d.size(); ++m) d[m] = 1e-6 * std::sin(0.7 * static_cast<double>(m));
  std::vector<double> pushes(rig.strings.size() * d.size());
  for (auto _ : state) {
    std::fill(pushes.begin(), pushes.end(), 0.0);
    for (std::size_t i = 0; i < rig.strings.size(); ++i) {
      PairRig::One& s = *rig.strings[i];
      double* const x = s.state.data();
      double* const p = &pushes[i * d.size()];
      if (kind == 1) {
        s.own.tail(d.data(), x, x);
        s.own.head(x, {1e-4, 1e-4}, p);
      } else {
        if (kind == 2)
          s.free.go(x, x);
        else
          s.free.tail(d.data(), x, x);
        s.free.head(x, {}, p);
      }
    }
    benchmark::DoNotOptimize(pushes.data());
    benchmark::ClobberMemory();
  }
  const double samples = static_cast<double>(state.iterations()) * kB;
  const double moved = samples * rig.partials * kD;
  state.SetItemsProcessed(static_cast<std::int64_t>(moved));
  state.counters["partials"] = rig.partials;
  state.counters["ns_per_partial"] =
      benchmark::Counter(moved * 1e-9, benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
  state.counters["core_share_48k"] =
      benchmark::Counter(samples / kFs, benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}
BENCHMARK(BM_PairStrings)->ArgsProduct({{0, 1, 2}, {1, 0}})->Unit(benchmark::kMicrosecond);

}  // namespace
