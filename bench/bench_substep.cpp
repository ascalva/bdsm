// Top-octave sub-stepping (ADR-0002 section 6, step A6).
//
// BM_SubsteppedKey<float>/K/mode: the C7 key (MIDI 96, the table's unison 3) on the M2 lumped
//   board at 48 kHz, K = 0 the host rate (ADR-0001's step) or K sub-steps (ADR-0002 6.2).
//   mode 0, idle: no contact can close (the collapsed map, 6.6); one iteration = one 48-sample
//     block, core_share_48k = 48000 * time / 48.
//   mode 1, strike window: an ff throw (velocity 127) and the next 192 samples (the approach, the
//     contact of about 52 host samples, the release); one iteration = one window,
//     ns_per_sample = time / 192.
// BM_TopChordFF<float>/n/sel: the worst block (ADR-0002 6.9, Q8): n keys of the top octave (C8
//   down to D#7, unison 3) struck ff at the start of one 128-sample block of a KeyChord on the
//   board stand-in (227 modes and the 32 high-band elements), timed from the strikes to the end
//   of that block; between iterations the keys settle untimed (the hammers caught). sel 0: every
//   key at the host rate (the cost before this step); sel 1: each key at the selection table's K
//   (substep_count at 48 kHz, e_tol 1 dB). block_share = time / 2.667 ms, the block's share of
//   one core in real time; n = 0 is the idle chord.
#include <cstdint>
#include <memory>

#include <benchmark/benchmark.h>

#include "pm/assemblies/key_chord.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/assemblies/substep_table.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/denormal.hpp"

namespace {

benchmark::Counter per_sample(const benchmark::State& state, double samples_per_iteration) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

void BM_SubsteppedKey(benchmark::State& state) {
  pm::DenormalGuard guard;
  pm::StringKeySpec spec = pm::default_piano_key(96, 48000.0);
  spec.substeps = static_cast<int>(state.range(0));
  pm::HeapArena arena(pm::StringKey<float>::required_bytes(spec));
  auto key = std::make_unique<pm::StringKey<float>>();
  if (key->init(arena, spec) != pm::Status::ok) {
    state.SkipWithError("the key did not build");
    return;
  }
  float block[48];
  if (state.range(1) == 0) {
    for (auto _ : state) {
      key->process(block, 48);
      benchmark::DoNotOptimize(block[47]);
    }
    state.counters["core_share_48k"] =
        benchmark::Counter(static_cast<double>(state.iterations()) * 48.0 / 48000.0,
                           benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
  } else {
    for (auto _ : state) {
      key->strike_velocity(127.0);
      for (int b = 0; b < 4; ++b) key->process(block, 48);
      benchmark::DoNotOptimize(block[47]);
    }
    state.counters["ns_per_sample"] = per_sample(state, 192.0 * 1e-9);
  }
}
BENCHMARK(BM_SubsteppedKey)->ArgsProduct({{0, 1, 2, 3, 4, 8}, {0, 1}})->Unit(benchmark::kNanosecond);

constexpr int kChordBlock = 128;

void BM_TopChordFF(benchmark::State& state) {
  pm::DenormalGuard guard;
  const int n = static_cast<int>(state.range(0));
  const bool sel = state.range(1) != 0;
  pm::KeyChordSpec cs;
  cs.fs = 48000.0;
  cs.keys = n > 0 ? n : 1;
  for (int k = 0; k < cs.keys; ++k) {
    cs.key[k] = pm::default_piano_key(108 - k, cs.fs);
    cs.key[k].substeps = sel ? pm::substep_count(108 - k, cs.fs) : 0;
    if (cs.key[k].substeps < 2) cs.key[k].substeps = 0;
  }
  pm::HeapArena arena(pm::KeyChord<float>::required_bytes(cs));
  auto chord = std::make_unique<pm::KeyChord<float>>();
  if (chord->init(arena, cs) != pm::Status::ok) {
    state.SkipWithError("the chord did not build");
    return;
  }
  float block[kChordBlock];
  for (auto _ : state) {
    for (int k = 0; k < n; ++k) chord->strike_velocity(k, 127.0);
    chord->process(block, kChordBlock);
    benchmark::DoNotOptimize(block[kChordBlock - 1]);
    state.PauseTiming();
    for (int b = 0; b < 8; ++b) chord->process(block, kChordBlock);  // the hammers return and are caught
    state.ResumeTiming();
  }
  state.counters["block_share"] =
      benchmark::Counter(static_cast<double>(state.iterations()) * kChordBlock / 48000.0,
                         benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
  state.counters["failures"] = static_cast<double>(chord->newton_failures());
}
BENCHMARK(BM_TopChordFF)
    ->ArgsProduct({{0, 1, 2, 3, 5, 8, 10}, {0, 1}})
    ->Unit(benchmark::kMicrosecond)
    ->MinTime(0.2);

}  // namespace
