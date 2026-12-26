// -- Benchmarks / Piano: what the whole instrument costs per sample, on one thread --------------------------
// OBJECT:    BM_Piano, the default piano of 88 keys (piano.hpp) rendering blocks of 32 samples, one control
//            period, at 48 kHz: at rest, while eight keys ring, the same with the energy audit, with every
//            key ringing, in the first 8 ms of a fortissimo chord, and asleep; BM_PianoCalm, scenes in which
//            nothing strikes, and BM_PianoBlows, ten keys struck at full force, both sample by sample and
//            with the strings in blocks; and BM_PianoTolerance, three of BM_Piano's at other tolerances of
//            the sub-stepping's selection rule.
// INVARIANT: report only: no entry of baseline.json gates it, since the serial piano is known to be slower
//            than real time and what will make it fast (the parallel step) is still to come. Every case but
//            the last has the piano's sleep off: what is timed is the step.
// ENFORCED:  by nothing here; the piano's correctness is test_piano.cpp's.
// SEE:       piano.hpp; junctions/cluster_blocks.hpp (strings in blocks); bdsm_threads/loads.hpp (PianoLoad:
//            the piano on several threads); bench_core.cpp (BM_BridgeKey, one key); bench_dampers.cpp
//            (BM_DamperTypical, the strings and the board alone); substep_table.hpp (the selection rule);
//            docs/PROGRESS.md (the measured numbers).
//
//   BM_Piano<T>/v, one iteration = one block of 32 samples (v = 4: the 12 blocks of 8 ms):
//     v = 0  at rest: no key played, and the piano kept awake: every string and the board step all the same;
//            the host-rate keys' hammers and contacts are out of the step (the live set, cluster_live.hpp),
//            and the sub-stepped keys take their short path (cluster_quiet.hpp).
//     v = 1  ringing: a chord of eight keys (C2 to E5) at velocity 100 with the sustain pedal down, struck
//            again every half second, as BM_BridgeKey strikes its key. The strikes, whose contacts cost
//            most, are a small part of that time: the worst block is not this number.
//     v = 2  as 1, every step audited (the stored energy before and after it, over every mode).
//     v = 3  everything ringing: all 88 keys struck once at velocity 100 with the pedal down, timed from a
//            quarter of a second on.
//     v = 4  the first 8 ms of the chord at velocity 127 under the pedal, the hammers' flights and contacts;
//            the 142 ms up to the next chord are untimed.
//     v = 5  asleep: not stepped any more (piano.hpp, "Sleep"); the control layer, the case and zeros.
//   BM_PianoCalm/b/v: b = 0 sample by sample, b = 1 in blocks of 16 (PianoSpec::blocks), b = 2 in blocks with
//            every damper computed (PianoSpec::own_partials off), timed half a second after the last strike:
//     v = 0  at rest, as BM_Piano/0;
//     v = 1  all 88 keys ringing under the pedal, as BM_Piano/3;
//     v = 2  ten keys held (C2 to E5) without the pedal, the dampers on all other strings;
//     v = 3  the same ten while the pedal goes up and down without a rest, 43 ms a way: every damper presses
//            otherwise in every tick.
//   BM_PianoBlows/b/c/n/p: ten keys struck together at velocity 127, the first n samples after it (128 or
//            384), b as above, with the pedal down (p = 1) or up, when the dampers lie on all other strings;
//            the 50 ms up to the next blow are untimed. c, the keys: ten_keys.hpp, where BM_BlockKeys
//            (bench_blocks.cpp) has them too: the same blows by themselves, in blocks.
//   BM_PianoTolerance/d/v: v = 0, 1 or 4 as above, the sub-steps of every key chosen for a tolerance of d
//            tenths of a decibel (substep_count; the piano's own is 10, kSubstepDefaultTolDb).
//
// Each runs for two seconds, so that v = 1 holds the strikes in about the share they have in half a second.
//
// core_share_48k is the time per sample over a sample's length at 48 kHz: above 1 it is slower than real
// time. substepped counts the keys whose hammers run at a multiple of the rate.

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/midi.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

#include "ten_keys.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr int kBlock = bdsm::kControlPeriod;  ///< samples per iteration
constexpr int kStrikeBlocks = 750;            ///< blocks between two strikes of the chord: 0.5 s
constexpr int kFirstBlocks = 12;              ///< the blocks of a chord's first 8 ms

/// A MIDI message at the block's first sample.
bdsm::TimedMidi message(int status, int data1, int data2) {
  bdsm::TimedMidi m;
  m.size = 3;
  m.bytes[0] = static_cast<std::uint8_t>(status);
  m.bytes[1] = static_cast<std::uint8_t>(data1);
  m.bytes[2] = static_cast<std::uint8_t>(data2);
  return m;
}

/// The default piano, its sub-steps chosen for tolerance_db where that is above 0, with its arena; `piano` is
/// null, and the benchmark skipped, where it did not build.
template <class T>
struct Instrument {
  std::unique_ptr<bdsm::PianoSpec> spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(kFs));
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::Piano<T>> piano;
  int substepped = 0;
  float out0[kBlock] = {};
  float out1[kBlock] = {};

  /// `form`: 0 sample by sample, 1 in blocks, 2 in blocks with every damper computed.
  explicit Instrument(benchmark::State& state, double tolerance_db = 0.0, bool sleep = false, int form = 0) {
    spec->sleep = sleep;
    spec->blocks = form > 0;
    spec->own_partials = form == 1;
    for (int k = 0; k < bdsm::Piano<T>::kKeys; ++k) {
      int& substeps = spec->keys[k].key.substeps;
      if (tolerance_db > 0.0) {  // one step a sample is the host's rate, which a spec writes as 0
        const int steps = bdsm::substep_count(bdsm::kSubstepTableFirstNote + k, kFs, tolerance_db);
        substeps = steps > 1 ? steps : 0;
      }
      substepped += substeps > 0 ? 1 : 0;
    }
    arena = std::make_unique<bdsm::HeapArena>(bdsm::Piano<T>::required_bytes(*spec));
    piano = std::make_unique<bdsm::Piano<T>>();
    if (piano->init(*arena, *spec) == bdsm::Status::ok) return;
    state.SkipWithError("the piano did not build");
    piano.reset();
  }
  /// One block, the messages at its first sample.
  template <bool Audit = false>
  void block(const bdsm::TimedMidi* events = nullptr, int count = 0) {
    piano->template process<Audit>(events, count, out0, out1, kBlock);
    benchmark::DoNotOptimize(out0[kBlock - 1] + out1[kBlock - 1]);
  }
  /// The counters of a run that timed `blocks` blocks per iteration.
  void report(benchmark::State& state, int blocks = 1) const {
    const auto samples = static_cast<double>(state.iterations()) * blocks * kBlock;
    state.SetItemsProcessed(static_cast<std::int64_t>(samples));
    state.counters["core_share_48k"] =
        benchmark::Counter(samples / kFs, benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
    state.counters["strings"] = piano->strings();
    state.counters["substepped"] = substepped;
    if (piano->solver_failures() != 0) state.SkipWithError("a contact solve failed");
  }
};

/// The pedal, then the chord C2 G2 E3 G3 C4 G4 C5 E5 at `velocity`. Struck again, each key is a restrike
/// under the pedal.
struct Chord {
  static constexpr int kMessages = 9;
  bdsm::TimedMidi messages[kMessages] = {message(0xB0, 64, 127)};
  explicit Chord(int velocity) {
    constexpr int kNotes[8] = {36, 43, 52, 55, 60, 67, 72, 76};
    for (int i = 0; i < 8; ++i) messages[i + 1] = message(0x90, kNotes[i], velocity);
  }
};

/// Blocks timed one by one, the chord struck every half second where `playing`.
template <bool Audit, class T>
void time_blocks(benchmark::State& state, Instrument<T>& p, bool playing) {
  const Chord chord(100);
  int block = 0;
  for (auto _ : state)
    p.template block<Audit>(chord.messages, playing && block++ % kStrikeBlocks == 0 ? 9 : 0);
  p.report(state);
}

/// Blocks timed one by one, the pedal at another place in each: down in 64 of them, 43 ms, and up again.
template <class T>
void time_moving_pedal(benchmark::State& state, Instrument<T>& p) {
  int block = 0;
  for (auto _ : state) {
    const int at = block++ % 128;
    const bdsm::TimedMidi pedal = message(0xB0, 64, 2 * (at < 64 ? at : 127 - at));
    p.block(&pedal, 1);
  }
  p.report(state);
}

/// The first kFirstBlocks blocks of a fortissimo chord, timed together, struck again and again; the rest of
/// the 150 ms from one to the next is not timed.
template <class T>
void time_strikes(benchmark::State& state, Instrument<T>& p) {
  const Chord chord(127);
  for (auto _ : state) {
    for (int b = 0; b < kFirstBlocks; ++b) p.block(chord.messages, b == 0 ? Chord::kMessages : 0);
    state.PauseTiming();
    for (int b = kFirstBlocks; b < 225; ++b) p.block();
    state.ResumeTiming();
  }
  p.report(state, kFirstBlocks);
}

/// The pedal down, then every key struck at velocity 100, a block apart.
template <class T>
void strike_every_key(Instrument<T>& p) {
  const bdsm::TimedMidi pedal = message(0xB0, 64, 127);
  p.block(&pedal, 1);
  for (int k = 0; k < bdsm::Piano<T>::kKeys; ++k) {
    const bdsm::TimedMidi on = message(0x90, bdsm::kSubstepTableFirstNote + k, 100);
    p.block(&on, 1);
  }
}

template <class T>
void BM_Piano(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  Instrument<T> p(state, 0.0, state.range(0) == 5);
  if (p.piano == nullptr) return;
  switch (state.range(0)) {
    case 2:
      time_blocks<true>(state, p, true);
      return;
    case 3:
      strike_every_key(p);
      for (int b = 0; b < kStrikeBlocks / 2; ++b) p.block();
      time_blocks<false>(state, p, false);
      return;
    case 4:
      time_strikes(state, p);
      return;
    case 5:
      for (int b = 0; b < kStrikeBlocks; ++b) p.block();  // two looks 50 ms apart, and it sleeps
      if (!p.piano->asleep()) state.SkipWithError("the piano does not sleep");
      time_blocks<false>(state, p, false);
      return;
    default:
      time_blocks<false>(state, p, state.range(0) == 1);
  }
}
BENCHMARK(BM_Piano<bdsm::sample_t>)->DenseRange(0, 5)->MinTime(2.0)->Unit(benchmark::kMicrosecond);

void BM_PianoCalm(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const int form = static_cast<int>(state.range(0));
  Instrument<bdsm::sample_t> p(state, 0.0, false, form);
  if (p.piano == nullptr) return;
  if (state.range(1) == 1) strike_every_key(p);
  if (state.range(1) >= 2)
    for (const int note : {36, 43, 48, 52, 55, 60, 64, 67, 72, 76}) {
      const bdsm::TimedMidi on = message(0x90, note, 100);
      p.block(&on, 1);
    }
  for (int b = 0; b < kStrikeBlocks; ++b) p.block();
  if (p.piano->in_blocks() != (form > 0)) state.SkipWithError("the piano goes in the other form");
  if (state.range(1) == 3)
    time_moving_pedal(state, p);
  else
    time_blocks<false>(state, p, false);
}
BENCHMARK(BM_PianoCalm)->ArgsProduct({{0, 1, 2}, {0, 1, 2, 3}})->MinTime(2.0)->Unit(benchmark::kMicrosecond);

/// Ten hard blows in the whole piano, timed from the throw to n samples after it. Without the pedal the keys
/// are let go when that is over, so that every blow finds them as the first one did.
void BM_PianoBlows(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  Instrument<bdsm::sample_t> p(state, 0.0, false, static_cast<int>(state.range(0)));
  if (p.piano == nullptr) return;
  const auto& notes = bench::kTenKeys[static_cast<std::size_t>(state.range(1))];
  const int blocks = static_cast<int>(state.range(2)) / kBlock;
  std::array<bdsm::TimedMidi, 10> on{}, off{};
  for (std::size_t i = 0; i < notes.size(); ++i)
    on[i] = message(0x90, notes[i], 127), off[i] = message(0x80, notes[i], 64);
  const bdsm::TimedMidi pedal = message(0xB0, 64, state.range(3) != 0 ? 127 : 0);
  p.block(&pedal, 1);
  for (int b = 0; b < 100; ++b) p.block();
  for (auto _ : state) {
    for (int b = 0; b < blocks; ++b) p.block(on.data(), b == 0 ? 10 : 0);
    state.PauseTiming();
    p.block(off.data(), 10);
    for (int b = 0; b < 75; ++b) p.block();
    state.ResumeTiming();
  }
  p.report(state, blocks);
  state.counters["us_a_sample"] =
      benchmark::Counter(static_cast<double>(state.iterations()) * blocks * kBlock * 1e-6,
                         benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}
BENCHMARK(BM_PianoBlows)
    ->ArgsProduct({{0, 1, 2}, {0, 1}, {128, 384}, {0, 1}})
    ->MinTime(0.25)
    ->Unit(benchmark::kMicrosecond);

void BM_PianoTolerance(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  Instrument<bdsm::sample_t> p(state, 0.1 * static_cast<double>(state.range(0)));
  if (p.piano == nullptr) return;
  if (state.range(1) == 4)
    time_strikes(state, p);
  else
    time_blocks<false>(state, p, state.range(1) == 1);
}
BENCHMARK(BM_PianoTolerance)
    ->ArgsProduct({{5, 10, 20}, {0, 1, 4}})
    ->MinTime(2.0)
    ->Unit(benchmark::kMicrosecond);

}  // namespace
