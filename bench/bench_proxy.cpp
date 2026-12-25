// The piano proxy's cost per sample on one thread (ADR-0003 3.1 and 3.2, their numbers in double; the P1
// plan's P1.5 list: the single-threaded entries of bench/baseline.json that no other benchmark gives). The
// scene is T21's (tests/cpp/t21/proxy.hpp: ProxyPiano): the piano's 472 detuned strings on the board
// stand-in's two-axis bridge with its high-band elements, in host-row order (as the piano's builder, A5, is
// to emit them, and as bench/bdsm_threads' loads stand), every damped string's dashpot engaged but the 8 held
// keys', and hammers with felt contacts either on the 8 held keys (23 contacts) or on all 88 (236). One
// iteration = one sample: the cluster's serial step, then the backcheck's catch.
//
//   BM_ProxyIdle/h     h = 8 or 88 keys with a hammer, every one at rest: what open contacts cost a sample
//                      (a resting hammer is out of the step's loops with them, but for the short tail that
//                      keeps their compressions: the live set, ADR-0003 4.4, cluster_live.hpp).
//   BM_ProxyChord/h/p  the contact samples of the ff chord: the 8 held keys struck together at velocity 127,
//                      and 128 samples timed from the first control tick that finds a contact closed, in four
//                      batches of 32. The throw, the flight, the contact's first samples up to that tick (the
//                      dearest of all) and the catch are untimed. h as above, so 23 or 236 contacts in the
//                      solver, up to 23 of them closed. p = 1: during a pedal release, the pedal down at the
//                      strike and up over the 16 control ticks from that one on, a host update of 30 rows at
//                      each (four in the timed samples), against p = 0's row, whose dampers stay down, for
//                      what the release adds. h = 88 against h = 8: what the other 80 hammers cost a chord.
//
// contact_share, BM_ProxyChord's counter: the timed batches of 32 samples that ended with a contact closed,
// per batch. The longest contacts, the bass keys', last about as long as the timed samples, so it reads 0.96
// to 1; a value much lower says that the benchmark no longer times contact samples.

#include <cstdint>
#include <memory>

#include <benchmark/benchmark.h>

#include "bdsm/config.hpp"
#include "bdsm/rt/denormal.hpp"

#include "t21/builders.hpp"
#include "t21/proxy.hpp"
#include "t21/scenes.hpp"

namespace {

using S = bdsm::sample_t;  // the audio path's sample type
using Proxy = bdsm::t21::ProxyPiano<S>;

/// The proxy with hammers on all 88 keys (h = 88) or the 8 held ones, its dampers on a pedal or not; null,
/// with the benchmark's error set, where it did not build.
std::unique_ptr<Proxy> make_proxy(benchmark::State& state, bool pedal) {
  auto p = std::make_unique<Proxy>(state.range(0) == 88, true, 1, bdsm::t21::StringOptions{}, pedal,
                                   bdsm::t21::StringOrder::by_row);
  if (p->ok) return p;
  state.SkipWithError("the proxy did not build");
  return nullptr;
}

/// One sample: the serial step, then every hammer that has left its strings caught.
void sample(Proxy& p) {
  p.cluster.template step<false>();
  p.catch_all();
}

/// A contact pushes its string now.
bool in_contact(const Proxy& p) {
  for (int k = 0; k < p.n_contacts; ++k)
    if (p.cluster.contact_state(k).force > 0.0) return true;
  return false;
}

/// Every hammer thrown has been caught.
bool all_caught(const Proxy& p) {
  for (const Proxy::Key& k : p.keys)
    if (k.has_hammer && !k.caught) return false;
  return true;
}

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
