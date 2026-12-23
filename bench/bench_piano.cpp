// -- Benchmarks / Piano: what the whole instrument costs per sample, on one thread --------------------------
// OBJECT:    BM_Piano, the default piano of 88 keys (piano.hpp) rendering blocks of 32 samples, one control
//            period, at 48 kHz: at rest, while eight keys ring, and the same with the energy audit.
// INVARIANT: report only: no entry of baseline.json gates it, since the serial piano is known to be slower
//            than real time and what will make it fast (the parallel step, string sleep) is still to come.
// ENFORCED:  by nothing here; the piano's correctness is test_piano.cpp's.
// SEE:       piano.hpp; pm_threads/loads.hpp (PianoLoad: the piano on several threads); bench_core.cpp
//            (BM_BridgeKey, one key); bench_dampers.cpp (BM_DamperTypical, the strings and the board alone);
//            docs/PROGRESS.md (the measured numbers).
//
//   BM_Piano<T>/v, one iteration = one block of 32 samples:
//     v = 0  at rest: no key played. No string sleeps yet, so every string and the board step all the same;
//            the host-rate keys' hammers and contacts are out of the step (the live set, cluster_live.hpp).
//     v = 1  ringing: a chord of eight keys (C2 to E5) at velocity 100 with the sustain pedal down, struck
//            again every half second, as BM_BridgeKey strikes its key. The strikes, whose contacts cost
//            most, are a small part of that time: the worst block is not this number.
//     v = 2  as 1, every step audited (the stored energy before and after it, over every mode).
//
// core_share_48k is the time per sample over a sample's length at 48 kHz: above 1 it is slower than real
// time.

#include <cstdint>
#include <memory>

#include <benchmark/benchmark.h>

#include "pm/assemblies/piano.hpp"
#include "pm/assemblies/piano_spec.hpp"
#include "pm/config.hpp"
#include "pm/control/midi.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/denormal.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr int kBlock = pm::kControlPeriod;  ///< samples per iteration
constexpr int kStrikeBlocks = 750;          ///< blocks between two strikes of the chord: 0.5 s

/// A MIDI message at the block's first sample.
pm::TimedMidi message(int status, int data1, int data2) {
  pm::TimedMidi m;
  m.size = 3;
  m.bytes[0] = static_cast<std::uint8_t>(status);
  m.bytes[1] = static_cast<std::uint8_t>(data1);
  m.bytes[2] = static_cast<std::uint8_t>(data2);
  return m;
}

template <class T>
void BM_Piano(benchmark::State& state) {
  pm::DenormalGuard guard;
  const bool playing = state.range(0) > 0;
  const bool audit = state.range(0) == 2;
  const auto spec = std::make_unique<pm::PianoSpec>(pm::default_piano_spec(kFs));
  pm::HeapArena arena(pm::Piano<T>::required_bytes(*spec));
  auto piano = std::make_unique<pm::Piano<T>>();
  if (piano->init(arena, *spec) != pm::Status::ok) {
    state.SkipWithError("the piano did not build");
    return;
  }
  // The pedal, then the chord: C2 G2 E3 G3 C4 G4 C5 E5. Struck again, each key is a restrike under the pedal.
  constexpr int kNotes[8] = {36, 43, 52, 55, 60, 67, 72, 76};
  pm::TimedMidi strike[9] = {message(0xB0, 64, 127)};
  for (int i = 0; i < 8; ++i) strike[i + 1] = message(0x90, kNotes[i], 100);
  float out0[kBlock];
  float out1[kBlock];
  int block = 0;
  for (auto _ : state) {
    const int events = playing && block % kStrikeBlocks == 0 ? 9 : 0;
    if (audit)
      piano->template process<true>(strike, events, out0, out1, kBlock);
    else
      piano->template process<false>(strike, events, out0, out1, kBlock);
    ++block;
    benchmark::DoNotOptimize(out0[kBlock - 1] + out1[kBlock - 1]);
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * kBlock);
  state.counters["core_share_48k"] =
      benchmark::Counter(static_cast<double>(state.iterations()) * kBlock / kFs,
                         benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
  state.counters["strings"] = piano->strings();
  if (piano->solver_failures() != 0) state.SkipWithError("a contact solve failed");
}
BENCHMARK(BM_Piano<pm::sample_t>)->Arg(0)->Arg(1)->Arg(2)->Unit(benchmark::kMicrosecond);

}  // namespace
