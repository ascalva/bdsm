// Dampers (ADR-0002 step A3, Q3): what the physical dashpot costs per sample and per pedal event.
// One iteration = one sample unless stated. Physical dampers on every damped key, whatever they cost
// (decided 2026-12-06: ADR-0002 section 11, question 3); the per-mode-loss fallback and the hybrid
// that were measured against them here are withdrawn, so arguments 1 and 3 of BM_DamperTypical and
// 1 and 2 of BM_DamperRelease no longer exist (the other arguments keep their numbers and scenes).
//
//   BM_DamperStrings/v: the string kernel, 230 strings x 2 polarizations of 48 modes in one
//     StringLayout on a 16-row, 300-mode board: v = 0 hammer port only (2 ports, the fused
//     one-pass kernel: no damper port, as before A3), 1 hammer and damper ports with the dashpot
//     disengaged (3 ports, c = 0), 2 the dashpot engaged, 3 as 0 with a known effort on every
//     string's hammer port at every step (Cluster::external_string_effort: strings in hammer
//     contact, the two-port step with both effort kinds, the external and beta's; ADR-0003 P5a's
//     question 8).
//   BM_DamperTypical/v: a typical-playing scene on the real piano strings (88 keys, the table's
//     unisons, 2 polarizations, the table's mode counts) on a 32-row, 300-mode board, every string
//     awake. v = 0 pedal up: 8 keys held (their dampers lifted), every other damper engaged;
//     v = 2 pedal down: every damper lifted.
//   BM_DamperRelease/0: one pedal event on the typical scene's strings (every damped string's c
//     changes: 30 of the 32 rows), alternately up and down, under the default 64-update refresh
//     rule; the commit hook sets each string's dashpot (set_dashpot). One iteration = one event.

#include <cmath>
#include <cstdint>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/denormal.hpp"

#include "t21/builders.hpp"

namespace {

using S = bdsm::sample_t;  // the audio path's sample type

// The scenes' builders are T21's scene library's (tests/cpp/t21/builders.hpp: DampedStrings, the
// strings of a scene in one StringLayout on a board with the DamperDriver; piano_strings, the typical
// scene's strings), so that the benchmarks and T21's typical scenes build the same cluster.
using Spec = bdsm::t21::DampedStringSpec;
using Scene = bdsm::t21::DampedStrings<S>;

void BM_DamperStrings(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const int v = static_cast<int>(state.range(0));
  std::vector<Spec> specs;
  for (int i = 0; i < 230; ++i) {
    for (int pol = 0; pol < 2; ++pol) {
      Spec s;
      s.sp.max_modes = 48;
      s.sp.tension_n = bdsm::string_tension_for_f0(s.sp, 27.5 * std::pow(2.0, i / 30.0));
      s.dk = bdsm::default_piano_damper(48);
      s.dk.has_damper = v == 1 || v == 2;
      s.c_full = bdsm::damper_c_for_t60(s.sp, s.dk.position, s.dk.width_m, s.dk.t60_s);
      s.row = i % 16;
      s.w = pol == 0 ? 1.0 : std::sqrt(0.1);
      s.damper = i % 69;
      s.held = v == 1;  // engagement 0: the dashpot disengaged
      specs.push_back(s);
    }
  }
  Scene sc(specs, 16, false, 0.0);
  if (!sc.ok || !sc.cluster.prepared() || sc.cluster.string_runs() != 1) {
    state.SkipWithError("the scene did not build, or its strings did not form one run");
    return;
  }
  std::int64_t modes = sc.board.modes();
  for (auto& s : sc.strings) modes += s->bank().modes();
  const int struck = v == 3 ? static_cast<int>(sc.strings.size()) : 0;
  std::uint32_t k = 0;
  for (auto _ : state) {
    // A small force of alternating sign on each hammer port (string i: (1 + i % 7) mN).
    const double sign = (++k & 1u) != 0 ? 1.0 : -1.0;
    for (int i = 0; i < struck; ++i) sc.cluster.external_string_effort(i, 0, sign * 1e-3 * (1 + i % 7));
    sc.cluster.step<false>();
    benchmark::DoNotOptimize(sc.board.flow_end(0));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * modes);
  state.counters["modes"] = static_cast<double>(modes);
  state.counters["engaged"] = static_cast<double>(v == 2 ? 460 : 0);
}
BENCHMARK(BM_DamperStrings)->Arg(0)->Arg(1)->Arg(2)->Arg(3)->Unit(benchmark::kMicrosecond);

void BM_DamperTypical(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  std::vector<Spec> specs = bdsm::t21::piano_strings(true);
  if (state.range(0) == 2)
    for (Spec& s : specs) s.held = true;  // the pedal down: every damper lifted
  Scene sc(specs, 32, true, 0.0);
  if (!sc.ok || !sc.cluster.prepared()) {
    state.SkipWithError("the scene did not build");
    return;
  }
  std::int64_t modes = sc.board.modes();
  int engaged = 0;
  for (auto& s : sc.strings) {
    modes += s->bank().modes();
    engaged += s->dashpot_engaged() ? 1 : 0;
  }
  for (auto _ : state) {
    sc.cluster.step<false>();
    benchmark::DoNotOptimize(sc.board.flow_end(0));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * modes);
  state.counters["modes"] = static_cast<double>(modes);
  state.counters["strings"] = static_cast<double>(sc.strings.size());
  state.counters["engaged"] = static_cast<double>(engaged);
  state.counters["runs"] = static_cast<double>(sc.cluster.string_runs());
}
BENCHMARK(BM_DamperTypical)->Arg(0)->Arg(2)->Unit(benchmark::kMicrosecond);

void BM_DamperRelease(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  Scene sc(bdsm::t21::piano_strings(true), 32, true, 1.0);
  if (!sc.ok || !sc.cluster.prepared()) {
    state.SkipWithError("the scene did not build");
    return;
  }
  bool up = false;  // every damper engaged now: the first event lifts them
  int refactors = 0, events = 0;
  for (auto _ : state) {
    up = !up;
    const double e = up ? 0.0 : 1.0;
    for (int d = 0; d < sc.drv.dampers(); ++d) (void)sc.drv.set_engagement(d, e);
    (void)sc.cluster.apply_host_updates();
    refactors += sc.cluster.last_host_update().rebuilt_blocks;
    ++events;
    int rows = sc.cluster.last_host_update().rows;
    benchmark::DoNotOptimize(rows);
  }
  state.counters["rows"] = static_cast<double>(sc.cluster.last_host_update().rows);
  state.counters["strings"] = static_cast<double>(sc.cluster.last_host_update().strings);
  state.counters["refactor_share"] =
      static_cast<double>(refactors) / static_cast<double>(events > 0 ? events : 1);
}
BENCHMARK(BM_DamperRelease)->Arg(0)->Unit(benchmark::kMicrosecond);

}  // namespace
