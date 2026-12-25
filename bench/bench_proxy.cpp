// -- Benchmarks / Proxy: a piano's strings, bridge and hammers per sample, at rest and in a chord -----------
// OBJECT:    what one sample of a whole piano's strings, bridge and hammers costs on one thread: with every
//            hammer at rest (BM_ProxyIdle), and while the hammers of a loud chord of eight keys push their
//            strings (BM_ProxyChord). The scene is a stand-in for the piano, built for ADR-0003, the design
//            of the parallel engine, before there was one (hence "proxy").
// INVARIANT: one iteration is one sample: the cluster's step on this thread, then the catch of the hammers
//            that have left their strings. What BM_ProxyChord times is the 128 samples from the first control
//            tick (every 32nd sample) that finds a hammer on a string; everything else of a strike runs with
//            the timer paused.
// ENFORCED:  reported, not enforced: contact_share says whether the timed samples held a contact; a scene
//            that does not build, a hammer that is never caught or a strike without a contact is reported as
//            an error instead of a time. That the contacts are solved right is test_contact.cpp's; T21, the
//            thread-count test (tests/cpp/t21), shows that jobs give such a scene the samples of the serial
//            step, which is the step timed here.
// SEE:       tests/cpp/t21/proxy.hpp (the scene); ADR-0003 3.1 and 3.2 (its first measurements, in float,
//            phase by phase) and 4.4 (the live set); cluster_live.hpp; bench_piano.cpp (the piano itself);
//            bench/bdsm_threads (the same scene on several threads); bench_substep.cpp (a chord of the top
//            keys, whose contacts are too short for the host rate).
//
// The scene. The piano's 472 strings (88 keys, one to three strings a key, each in its two directions, with
// the table's small detunings between them) stand on the 32 rows of a two-axis bridge over the soundboard of
// 81 modes with its high-band elements. The strings lie in memory in the order of their rows, as the piano's
// builder lays them out. Every key up to F6 has a damper, which presses unless the key is one of the eight
// held ones (MIDI 36, 43, 48, 55, 60, 64, 67 and 72). A hammer is a rigid mass; a felt contact, a nonlinear
// spring with losses, joins it to each string of its key, in both of the string's directions. There is no
// reverberant tail, microphone or case, and every key steps at the host's rate, the treble's too: that is why
// it is a proxy.
//
// What a contact costs. The contacts of one hammer push the same mass, so their forces are solved together,
// three at most. Another hammer's do not enter: a push stays in its string for the sample in which it acts,
// and only then moves the bridge (cb_string.hpp, "The added partial"; ADR-0016). A contact that takes part
// costs the velocities at its three points (the hammer, and the string in each direction), a test whether it
// can close within the sample, its gap moved on and, once any hammer pushes, its place in the solve. A hammer
// that rests 1 cm below its strings is out of all that, for as long as a bound on the strings' motion shows
// that its contacts cannot close (the live set, cluster_live.hpp; ADR-0003 4.4). What is left for it is a
// short tail that keeps its contacts' gaps, since the strings go on swinging above it. So /88 against /8 is
// what 80 hammers cost that nobody plays: at rest in BM_ProxyIdle, and during a chord, although the same
// eight strike, in BM_ProxyChord.
//
// Why the entries exist. ADR-0003 3.2 measured such a scene in float, undetuned and with the tail and the
// microphones, with probes between the phases of a sample. These time the whole sample in double, the default
// of the audio path: the single-threaded numbers of that section which no other benchmark gives. They are
// meant for bench/baseline.json, which does not hold them yet (it is of 2026-12-19).
//
//   entry               one iteration  what the arguments choose
//   BM_ProxyIdle/8      one sample     hammers on the 8 held keys only, at rest: 23 contacts
//   BM_ProxyIdle/88     one sample     hammers on all 88 keys, at rest: 236 contacts
//   BM_ProxyChord/8/0   one sample     the 8 held keys struck together at velocity 127; no other key has a
//                                      hammer
//   BM_ProxyChord/8/1   one sample     the same while the pedal comes up: the other keys' dampers go down a
//                                      step at every control tick. On strings without the added partial:
//                                      the chord's 23 contacts are one system, and the bridge's matrix
//                                      follows every step of the dampers
//   BM_ProxyChord/88/0  one sample     as /8/0, with a hammer on every key: 236 contacts, at most 23 of them
//                                      closed; the 80 other hammers rest
//
//   counter        what it says
//   contacts       the felt contacts of the scene, one for each string of a key with a hammer: 23 or 236
//   contact_share  BM_ProxyChord: the share of the timed batches of 32 samples that ended with a hammer on a
//                  string. The longest contacts, the bass keys', last about as long as the timed samples, so
//                  it reads 0.96 to 1; a value much lower says that the entry no longer times contact
//                  samples.

#include <cstdint>
#include <memory>

#include <benchmark/benchmark.h>

#include "bdsm/config.hpp"
#include "bdsm/rt/denormal.hpp"

#include "t21/builders.hpp"
#include "t21/proxy.hpp"
#include "t21/scenes.hpp"

namespace {

using S = bdsm::sample_t;                ///< the audio path's sample type
using Proxy = bdsm::t21::ProxyPiano<S>;  ///< the scene: strings, bridge, hammers, contacts, dampers

// -- One sample of the scene, and what to ask of it ---------------------------------------------------------

/// The scene with hammers on all 88 keys (range(0) = 88) or on the 8 held ones, its strings detuned and in
/// the order of the bridge's rows. pedal: a driver holds the dampers, so that they can be moved; without it
/// they stay where they are. Null, with the benchmark's error set, where the scene did not build.
std::unique_ptr<Proxy> make_proxy(benchmark::State& state, bool pedal) {
  auto p = std::make_unique<Proxy>(state.range(0) == 88, true, 1, bdsm::t21::StringOptions{}, pedal,
                                   bdsm::t21::StringOrder::by_row);
  if (p->ok) return p;
  state.SkipWithError("the proxy did not build");
  return nullptr;
}

/// One sample: the cluster's step on this thread, then the backcheck: a hammer that flies away from its
/// strings and is 1 cm clear of them is set to rest.
void sample(Proxy& p) {
  p.cluster.template step<false>();
  p.catch_all();
}

/// Whether a hammer pushed a string in the last sample.
bool in_contact(const Proxy& p) {
  for (int k = 0; k < p.n_contacts; ++k)
    if (p.cluster.contact_state(k).force > 0.0) return true;
  return false;
}

/// Whether every hammer that was thrown is at rest again.
bool all_caught(const Proxy& p) {
  for (const Proxy::Key& k : p.keys)
    if (k.has_hammer && !k.caught) return false;
  return true;
}

// -- Every hammer at rest -----------------------------------------------------------------------------------

/// One sample while the strings ring and no hammer moves, with 23 or 236 open contacts (range(0) = 8 or 88
/// keys with a hammer). The difference between the two is the cost of 80 resting hammers and their 211 open
/// contacts. Not timed: the building.
void BM_ProxyIdle(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const std::unique_ptr<Proxy> p = make_proxy(state, false);
  if (p == nullptr) return;
  for (auto _ : state) {
    sample(*p);
    benchmark::ClobberMemory();
  }
  state.counters["contacts"] = static_cast<double>(p->n_contacts);
}
BENCHMARK(BM_ProxyIdle)->Arg(8)->Arg(88)->Unit(benchmark::kMicrosecond);

// -- A loud chord's contact samples -------------------------------------------------------------------------

/// One sample while hammers push: the 8 held keys thrown together at velocity 127, again and again, and four
/// batches of 32 samples timed after each throw (range(0) = keys with a hammer, range(1) = 1 with the pedal
/// coming up). Not timed: the throw, the hammers' flight, the first contact samples, up to the next control
/// tick, and the wait until every hammer is caught. So the time is the mean over a contact's length, not its
/// dearest sample: the first samples cost most, and the hammers leave their strings one after another.
///
/// With range(1) = 1 the pedal is down at the throw, which holds the other keys' dampers up. It comes up over
/// 16 control ticks (11 ms), and at each of them the dampers press a sixteenth more. This scene's strings go
/// without the added partial, so their impedances change and with them 30 of the bridge's 32 rows: four such
/// updates lie in the timed samples. With 0 those dampers press all the time, on strings with the partial, as
/// the piano's are. So the difference between the two is what a pedal's release adds to a contact sample
/// where touches reach the bridge at once, the solve of all contacts together included.
void BM_ProxyChord(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const bool pedal = state.range(1) == 1;
  const std::unique_ptr<Proxy> p = make_proxy(state, pedal);
  if (p == nullptr) return;
  constexpr int kBatches = 4;   // timed after each strike: 128 samples
  constexpr int kRamp = 16;     // the pedal's way up, in ticks
  constexpr int kLimit = 4096;  // samples to wait at most for a contact or a catch
  int left = 0;                 // batches of this strike still to time
  int step_of_ramp = kRamp;     // the pedal's ramp: its next tick (kRamp: up)
  std::int64_t batches = 0, closed = 0;
  // The pedal's next tick of its way up, before the batch that starts at one.
  const auto raise = [&] {
    if (pedal && step_of_ramp < kRamp)
      (void)bdsm::t21::pedal_to(p->drv, static_cast<double>(++step_of_ramp) / kRamp);
  };
  // A pass of this loop is 32 iterations: one batch, from one control tick to the next, so the time the
  // library prints is a sample's.
  while (state.KeepRunningBatch(bdsm::kControlPeriod)) {
    if (left == 0) {
      // Untimed: the last strike's ramp and catches, then the pedal down, the chord thrown, its flight, and
      // on to the first control tick with a contact closed.
      state.PauseTiming();
      int waited = 0;
      while ((!all_caught(*p) || step_of_ramp < kRamp) && waited < kLimit) {
        raise();
        for (int i = 0; i < bdsm::kControlPeriod; ++i, ++waited) sample(*p);
      }
      const bool settled = waited < kLimit;
      if (pedal) {
        (void)bdsm::t21::pedal_to(p->drv, 0.0);
        step_of_ramp = 0;
      }
      for (const int note : bdsm::t21::kHeldKeys)
        if (Proxy::Key* const k = p->key(note - Proxy::kFirstNote); k != nullptr)
          p->strike(*k, k->spec.speed_for_velocity(127.0));
      // To the first tick with a contact: the timed batches, and the pedal's steps, begin at control ticks.
      for (waited = 0; waited < kLimit && (!in_contact(*p) || waited % bdsm::kControlPeriod != 0); ++waited)
        sample(*p);
      left = kBatches;
      state.ResumeTiming();
      if (!settled || waited == kLimit) {
        state.SkipWithError("a hammer not caught, or no contact after a strike");
        break;
      }
    }
    raise();
    for (int i = 0; i < bdsm::kControlPeriod; ++i) sample(*p);
    --left;
    ++batches;
    closed += in_contact(*p) ? 1 : 0;
  }
  state.counters["contacts"] = static_cast<double>(p->n_contacts);
  state.counters["contact_share"] =
      batches > 0 ? static_cast<double>(closed) / static_cast<double>(batches) : 0.0;
}
BENCHMARK(BM_ProxyChord)->Args({8, 0})->Args({8, 1})->Args({88, 0})->Unit(benchmark::kMicrosecond);

}  // namespace
