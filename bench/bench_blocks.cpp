// -- Benchmarks / Strings in blocks: a free string's partials, one sample at a time and 8 or 16 ---------
// OBJECT:    what the piano's free strings cost on one thread: by the engine's present kernels, which visit
//            every partial in every sample, and by the block kernels, which visit it once in B samples.
// INVARIANT: both forms move the same partials of the same strings, all of them ringing; the counters are
//            taken over the samples moved, so entries of different block lengths can be compared.
// ENFORCED:  structural (one Strings builds both forms); the times are held by nothing: compare.py sets
//            them against baseline.json, and only reports unless BDSM_BENCH_STRICT=1.
// SEE:       resonators/block_kernels.hpp (the block kernels, and why the visits are what costs);
//            resonators/block_tables.hpp; resonators/string_layout.hpp (the present kernels' runs);
//            ADR-0017 2 and 5.2 (where the time goes, and what was expected).
//
//   BM_FreeStrings<sample_t>/s    the engine's present step: free_run and apply_run of a StringLayout,
//                                 whose strings have the piano's three ports (hammer, damper, bridge end)
//   BM_BlockStrings<B>/s          tail and head of a block of B samples in one visit, B = 8 and 16
//
//   s = 1    one string, C2, whose numbers stay in the processor's nearest memory
//   s = 0    every string of the piano in both directions, some 20,000 partials: more than fit there, as in
//            the piano
//
// One iteration is 16 samples. Every string runs at the host's rate here: a sub-stepped key that rests has
// a pass of its own today (BM_SubstepQuietLayout), somewhat cheaper than the one here.
//
// The counters. items_per_second counts partials moved by a sample. ns_per_partial is the time that a
// partial takes per sample. core_share_48k is the share of a core that the entry needs in real time at
// 48 kHz.
//
// Not here: the bridge, the board and the short sums that join the parts of a block (block_answer), which
// belong to whoever solves the bridge: 32 rows of at most 15 products a sample.

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/resonators/block_tables.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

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

/// The counters of an entry that moves `partials` partials by kSamples samples an iteration.
void count(benchmark::State& state, int partials) {
  const double samples = static_cast<double>(state.iterations()) * kSamples;
  state.SetItemsProcessed(static_cast<std::int64_t>(samples) * partials);
  state.counters["partials"] = partials;
  state.counters["ns_per_partial"] = benchmark::Counter(
      samples * partials * 1e-9, benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
  state.counters["core_share_48k"] =
      benchmark::Counter(samples / kFs, benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

/// The changes of the bridge's speed that drive the strings [m/s].
std::array<double, kSamples> moves() {
  std::array<double, kSamples> d{};
  for (int m = 0; m < kSamples; ++m) d[static_cast<std::size_t>(m)] = 1e-6 * std::sin(0.7 * m);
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
  const std::array<double, kSamples> d = moves();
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
  const std::array<double, kSamples> d = moves();
  std::vector<double> pushes(static_cast<std::size_t>(kRows * B), 0.0);
  for (auto _ : state) {
    for (int m = 0; m < kSamples; m += B)
      for (std::size_t s = 0; s < blocks.size(); ++s)
        blocks[s]->tail_head(&d[static_cast<std::size_t>(m)], &pushes[(s * kRows / blocks.size()) * B]);
    benchmark::DoNotOptimize(pushes.data());
    benchmark::ClobberMemory();
  }
  count(state, rig.partials);
}
BENCHMARK(BM_BlockStrings<8>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockStrings<16>)->Arg(1)->Arg(0)->Unit(benchmark::kMicrosecond);

}  // namespace
