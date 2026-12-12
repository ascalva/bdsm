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
#include <memory>
#include <span>
#include <vector>

#include <benchmark/benchmark.h>

#include "pm/assemblies/dampers.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/config.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/resonators/mode_design.hpp"
#include "pm/resonators/string_layout.hpp"
#include "pm/resonators/string_modes.hpp"
#include "pm/rt/denormal.hpp"

namespace {

constexpr double kFs = 48000.0;
using S = pm::sample_t;  // the audio path's sample type

/// A board bank with `rows` ports (the first half vertical rows, the rest horizontal ones with
/// placeholder admittances, as bench_core's two-axis proxy).
template <class T>
void make_board(pm::ModalBank<T>& board, int modes, int rows, bool two_axis) {
  const int segments = two_axis ? rows / 2 : rows;
  for (int n = 0; n < modes; ++n) {
    pm::ModeCoeffs c;
    (void)pm::design_resonant_mode(50.0 + 5.0 * n, 20.0, 2.0, kFs, c);
    board.set_mode(n, c);
    for (int s = 0; s < segments; ++s) board.set_weight(s, n, std::sin((n + 1) * 0.37 * (s + 1)));
    for (int s = segments; s < rows; ++s)
      board.set_weight(s, n, std::sqrt(0.1) * std::sin((n + 1) * 0.53 * (s - segments + 1)));
  }
  board.prepare();
}

/// One string of the scene: its physics, damper and place.
struct Spec {
  pm::StringPhysics sp;
  pm::DamperKeySpec dk;
  double c_full = 0.0;
  int row = 0;
  double w = 1.0;
  bool held = false;
  int damper = -1;  // its key's damper (the control layer's index)
};

/// Strings of a scene in one StringLayout on a board, as a Cluster. A damped string takes hammer
/// and damper ports with the dashpot, driven by the DamperDriver (which owns the commit hook);
/// any other string the hammer port only. The layout's strings are ordered damped strings first,
/// so each port count forms one run. A held string's dashpot starts at engagement_held times its
/// c_full, every other damped string's at c_full.
struct Scene {
  std::unique_ptr<pm::HeapArena> arena;
  pm::ModalBank<S> board;
  pm::StringLayout<S> layout;
  std::vector<std::unique_ptr<pm::CBString<S>>> strings;
  pm::Cluster<S> cluster;
  pm::DamperDriver<S> drv;
  bool ok = true;

  Scene(const std::vector<Spec>& specs, int rows, bool two_axis, double engagement_held = 0.0) {
    std::vector<const Spec*> order;
    for (const Spec& s : specs)
      if (s.dk.has_damper) order.push_back(&s);
    for (const Spec& s : specs)
      if (!s.dk.has_damper) order.push_back(&s);
    pm::StringLayout<S>::Capacity lc{static_cast<int>(specs.size()), 0, 3};
    std::size_t bytes = pm::ModalBank<S>::required_bytes(300, rows);
    for (const Spec* s : order) lc.modes += pm::string_mode_count(s->sp, kFs);
    bytes += pm::StringLayout<S>::required_bytes(lc);
    pm::Cluster<S>::Capacity cap{.banks = 1,
                                 .strings = static_cast<int>(specs.size()),
                                 .ports = 1,
                                 .junctions = 0,
                                 .contacts = 0,
                                 .terms = 1,
                                 .host_ports = rows};
    bytes += pm::Cluster<S>::required_bytes(cap) + pm::DamperDriver<S>::required_bytes(cap.strings, 128);
    arena = std::make_unique<pm::HeapArena>(bytes + 65536);
    ok = board.init(*arena, 300, rows, kFs) == pm::Status::ok && layout.init(*arena, lc) == pm::Status::ok &&
         cluster.init(*arena, cap, kFs) == pm::Status::ok &&
         drv.init(*arena, cluster, cap.strings, 128) == pm::Status::ok;
    if (!ok) return;
    make_board(board, 300, rows, two_axis);
    (void)cluster.add_bank(&board);
    for (const Spec* s : order) {
      auto str = std::make_unique<pm::CBString<S>>();
      const int m = pm::string_mode_count(s->sp, kFs);
      const bool port = s->dk.has_damper;
      ok = ok && str->init(layout, m, port ? 2 : 1, kFs) == pm::Status::ok;
      const double pos[2] = {0.125, s->dk.position};
      ok = ok &&
           pm::configure_cb_string(*str, s->sp, std::span<const double>(pos, port ? 2 : 1)) == pm::Status::ok;
      const int idx = cluster.add_string(str.get(), 0, s->row, s->w);
      if (port) {
        const double e = s->held ? engagement_held : 1.0;
        ok = ok && pm::configure_damper(*str, s->sp, 1, s->dk, s->c_full) == pm::Status::ok;
        ok = ok && drv.add_string(s->damper, idx, str.get(), s->c_full) == pm::Status::ok;
        ok = ok && str->set_dashpot(e * s->c_full) == pm::Status::ok;
      }
      strings.push_back(std::move(str));
    }
    drv.attach();
    ok = ok && cluster.prepare() == pm::Status::ok;
    for (auto& s : strings) s->bank().set_state(0, 0.0, 1e-3);
  }
};

/// The piano's strings: 88 keys, the table's unisons, two polarizations (vertical on segment row,
/// horizontal on 16 + row when two_axis), 8 keys held across the keyboard.
std::vector<Spec> piano_strings(bool two_axis) {
  std::vector<Spec> out;
  const int held[] = {36, 43, 48, 55, 60, 64, 67, 72};
  for (int note = 21; note <= 108; ++note) {
    const pm::StringKeySpec ks = pm::default_piano_key(note, kFs);
    const pm::DamperKeySpec dk = pm::default_piano_damper(note);
    const int seg = (note - 21) * 16 / 88;
    bool h = false;
    for (const int k : held) h = h || k == note;
    for (int u = 0; u < ks.unison; ++u) {
      for (int pol = 0; pol < 2; ++pol) {
        Spec s;
        s.sp = ks.strings[u];
        s.dk = dk;
        s.c_full = dk.has_damper ? pm::damper_c_for_t60(s.sp, dk.position, dk.width_m, dk.t60_s) : 0.0;
        s.row = pol == 1 && two_axis ? 16 + seg : seg;
        s.w = pol == 1 && !two_axis ? std::sqrt(0.1) : 1.0;
        s.held = h;
        s.damper = dk.has_damper ? note - 21 : -1;
        out.push_back(s);
      }
    }
  }
  return out;
}

void BM_DamperStrings(benchmark::State& state) {
  pm::DenormalGuard guard;
  const int v = static_cast<int>(state.range(0));
  std::vector<Spec> specs;
  for (int i = 0; i < 230; ++i) {
    for (int pol = 0; pol < 2; ++pol) {
      Spec s;
      s.sp.max_modes = 48;
      s.sp.tension_n = pm::string_tension_for_f0(s.sp, 27.5 * std::pow(2.0, i / 30.0));
      s.dk = pm::default_piano_damper(48);
      s.dk.has_damper = v == 1 || v == 2;
      s.c_full = pm::damper_c_for_t60(s.sp, s.dk.position, s.dk.width_m, s.dk.t60_s);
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
  pm::DenormalGuard guard;
  std::vector<Spec> specs = piano_strings(true);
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
  pm::DenormalGuard guard;
  Scene sc(piano_strings(true), 32, true, 1.0);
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
