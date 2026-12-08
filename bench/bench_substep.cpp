// Top-octave sub-stepping (ADR-0002 section 6, step A6). Every benchmark runs the audio path's
// sample type, pm::sample_t (double unless PM_FLOAT); float stays only in the keys' output buffers,
// the host's format.
//
// BM_SubsteppedKey/K/mode: the C7 key (MIDI 96, the table's unison 3) on the M2 lumped
//   board at 48 kHz, K = 0 the host rate (ADR-0001's step) or K sub-steps (ADR-0002 6.2).
//   mode 0, idle: no contact can close (the collapsed map, 6.6); one iteration = one 48-sample
//     block, core_share_48k = 48000 * time / 48.
//   mode 1, strike window: an ff throw (velocity 127) and the next 192 samples (the approach, the
//     contact of about 52 host samples, the release); one iteration = one window,
//     ns_per_sample = time / 192.
// BM_TopChordFF/n/sel: the worst block (ADR-0002 6.9, Q8): n keys of the top octave (C8
//   down to D#7, unison 3) struck ff at the start of one 128-sample block of a KeyChord on the
//   board stand-in (227 modes and the 32 high-band elements), timed from the strikes to the end
//   of that block (manual time: the reported time is the mean over the timed blocks); between
//   timed blocks the keys settle for 8 untimed blocks (the hammers caught) while the strings ring
//   on, so the blocks are alike but not identical. sel 0: every key at the host rate (the cost
//   before this step); sel 1: each key at the selection table's K (substep_count at 48 kHz, e_tol
//   1 dB). Counters: block_share = the mean block's time / 2.667 ms, its share of one core in real
//   time; worst_block_us and worst_block_share = the slowest timed block of the run in wall-clock
//   time (a per-block maximum: preemption by other processes included); worst_block_cpu_us = the
//   largest CPU time of one timed block (std::clock: the process's CPU time, so time the thread
//   was not running is left out; on Windows std::clock is wall-clock time; both maxima grow under
//   load, when the thread can land on a slower core); block_runs_max = the most fast-side runs
//   (all keys) in one timed block, the worst block's work without the scheduler's noise;
//   failures = the Newton failures counted over the whole run, timed and untimed blocks (runs
//   that miss ADR-0001 5.4's tolerance after P_max runs count there: float's rounding can leave
//   some in the float configuration, PROGRESS.md). n = 0 is the idle chord.
// BM_DampedSubsteppedKey/note/K/mode: the M2 key of `note` (the table's unison, 6 strings
//   from G2 up) with the table's damper on every string (StringKeySpec::damper) at 48 kHz, at the
//   host rate (K = 0) or sub-stepped (ADR-0002 Q3 on step A6: the collapsed coupled map).
//   mode 0, idle with the dampers engaged: a note struck lifted, caught, then the dampers down;
//     one iteration = one 48-sample block, ns_per_key_step = time / 48.
//   mode 1, idle with the dampers lifted (the per-mode map, A6's path).
//   mode 2, the strike window with the damper resting on the strings (the coupled runs): an ff
//     throw and the next 192 samples; ns_per_key_step = time / 192.
//   mode 3, a lift's commit: one host update committing the key's 6 strings at c = 0 (a frame
//     stages an engaged c, then the note-on lift sets every target to 0 and applies them at once:
//     the hook, then for a sub-stepped string the group's c-dependent tables and G' rows, Z^(K),
//     its fast contact matrices once, and the host row); one iteration = one update.
//   mode 4, an engaged commit: the same update committing the frame's engaged c (0.5-0.8 c_full,
//     another at each iteration), applied at once by lift_now of a damper the key does not have
//     (DamperDriver::lift_now applies every staged change; the key's one damper keeps its frame):
//     for a sub-stepped string also the unit response's K efforts (O(K^2)), x_r and the predicate's
//     term, which a lift skips.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <memory>

#include <benchmark/benchmark.h>

#include "pm/assemblies/key_chord.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/assemblies/substep_table.hpp"
#include "pm/config.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/denormal.hpp"

namespace {

using S = pm::sample_t;  // the audio path's sample type

benchmark::Counter per_sample(const benchmark::State& state, double samples_per_iteration) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

void BM_SubsteppedKey(benchmark::State& state) {
  pm::DenormalGuard guard;
  pm::StringKeySpec spec = pm::default_piano_key(96, 48000.0);
  spec.substeps = static_cast<int>(state.range(0));
  pm::HeapArena arena(pm::StringKey<S>::required_bytes(spec));
  auto key = std::make_unique<pm::StringKey<S>>();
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
  pm::HeapArena arena(pm::KeyChord<S>::required_bytes(cs));
  auto chord = std::make_unique<pm::KeyChord<S>>();
  if (chord->init(arena, cs) != pm::Status::ok) {
    state.SkipWithError("the chord did not build");
    return;
  }
  float block[kChordBlock];
  constexpr double kBlockS = kChordBlock / 48000.0;
  double sum_s = 0.0;
  double worst_s = 0.0;
  std::clock_t worst_cpu = 0;
  std::uint64_t runs_max = 0;
  const auto runs = [&chord, &cs]() {
    std::uint64_t r = 0;
    for (int k = 0; k < cs.keys; ++k)
      if (cs.key[k].substeps > 0) r += chord->group(k).runs();
    return r;
  };
  for (auto _ : state) {
    const std::uint64_t r0 = runs();
    const std::clock_t c0 = std::clock();
    const auto t0 = std::chrono::steady_clock::now();
    for (int k = 0; k < n; ++k) chord->strike_velocity(k, 127.0);
    chord->process(block, kChordBlock);
    benchmark::DoNotOptimize(block[kChordBlock - 1]);
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    worst_cpu = std::max(worst_cpu, std::clock() - c0);
    runs_max = std::max(runs_max, runs() - r0);
    state.SetIterationTime(s);
    sum_s += s;
    worst_s = std::max(worst_s, s);
    for (int b = 0; b < 8; ++b) chord->process(block, kChordBlock);  // the hammers return and are caught
  }
  const double blocks = static_cast<double>(state.iterations());
  state.counters["block_share"] = blocks > 0.0 ? sum_s / blocks / kBlockS : 0.0;
  state.counters["worst_block_us"] = worst_s * 1e6;
  state.counters["worst_block_share"] = worst_s / kBlockS;
  state.counters["worst_block_cpu_us"] = 1e6 * static_cast<double>(worst_cpu) / CLOCKS_PER_SEC;
  state.counters["block_runs_max"] = static_cast<double>(runs_max);
  state.counters["failures"] = static_cast<double>(chord->newton_failures());
}
BENCHMARK(BM_TopChordFF)
    ->ArgsProduct({{0, 1, 2, 3, 5, 8, 10}, {0, 1}})
    ->Unit(benchmark::kMicrosecond)
    ->UseManualTime()
    ->MinTime(0.2);

void BM_DampedSubsteppedKey(benchmark::State& state) {
  pm::DenormalGuard guard;
  const int note = static_cast<int>(state.range(0));
  const int mode = static_cast<int>(state.range(2));
  pm::StringKeySpec spec = pm::default_piano_key(note, 48000.0);
  spec.substeps = static_cast<int>(state.range(1));
  spec.damper = pm::default_piano_damper(note);
  pm::HeapArena arena(pm::StringKey<S>::required_bytes(spec));
  auto key = std::make_unique<pm::StringKey<S>>();
  if (!spec.damper.has_damper || key->init(arena, spec) != pm::Status::ok) {
    state.SkipWithError("the key did not build");
    return;
  }
  float block[48];
  if (mode == 0 || mode == 1) {  // a note: lifted, struck, caught; then the dampers down (mode 0)
    (void)key->damper().lift_now(0);
    key->strike_velocity(100.0);
    for (int b = 0; b < 50; ++b) key->process(block, 48);
    if (mode == 0) (void)key->damper().set_engagement(0, 1.0);
    for (int b = 0; b < 2; ++b) key->process(block, 48);
    for (auto _ : state) {
      key->process(block, 48);
      benchmark::DoNotOptimize(block[47]);
    }
    state.counters["ns_per_key_step"] = per_sample(state, 48.0 * 1e-9);
  } else if (mode == 2) {
    for (auto _ : state) {
      key->strike_velocity(127.0);
      for (int b = 0; b < 4; ++b) key->process(block, 48);
      benchmark::DoNotOptimize(block[47]);
    }
    state.counters["ns_per_key_step"] = per_sample(state, 192.0 * 1e-9);
  } else {
    // Mode 3 lifts the key's damper (0); mode 4 names one it does not have (1), which applies the
    // frame's engaged c.
    const int lift = mode == 3 ? 0 : 1;
    int i = 0;
    for (auto _ : state) {
      (void)key->damper().set_engagement(0, 0.5 + 0.1 * (i++ % 4));  // stages the 6 strings
      benchmark::DoNotOptimize(key->damper().lift_now(lift));        // commits them at once
    }
    if (mode == 4 && !(key->damper().applied(0) > 0.0)) state.SkipWithError("the commit was not engaged");
  }
}
BENCHMARK(BM_DampedSubsteppedKey)
    ->ArgsProduct({{43, 60, 84, 89}, {0, 2, 4}, {0, 1, 2, 3, 4}})
    ->Unit(benchmark::kNanosecond);

}  // namespace
