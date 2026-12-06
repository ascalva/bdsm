// Dampers (ADR-0002 step A3, Q3): what the dashpot costs per sample and per pedal event, and the
// per-mode loss fallback measured on the same scenes (built here only, behind the benchmark's
// argument: no shipped option). One iteration = one sample unless stated.
//
//   BM_DamperStrings<float>/v: the string kernel, 230 strings x 2 polarizations of 48 modes in one
//     StringLayout on a 16-row, 300-mode board: v = 0 hammer port only (2 ports, the fused
//     one-pass kernel: no damper port, as before A3), 1 hammer and damper ports with the dashpot
//     disengaged (3 ports, two-pass, c = 0), 2 the dashpot engaged.
//   BM_DamperTypical<float>/v: a typical-playing scene on the real piano strings (88 keys, the
//     table's unisons, 2 polarizations, the table's mode counts, 18 300 modes at 48 kHz) on a
//     32-row, 300-mode board: pedal up, 8 keys held (their dampers lifted), every other damper
//     engaged, every string awake. v = 0 the dashpot; v = 1 the per-mode loss fallback (no damper
//     port; the loss in the engaged strings' mode coefficients, Delta Sigma_n = Delta sigma_n (1 +
//     (T Omega_n / 2)^2)); v = 2 the dashpot with every damper lifted (pedal down); v = 3 the
//     hybrid of Q3's decision: the dashpot below C4, the per-mode loss from C4 up.
//   BM_DamperRelease<float>/v: one pedal event on the typical scene's strings (every damped
//     string's c changes: 30 of the 32 rows), alternately up and down, under the default 64-update
//     refresh rule: v = 0 the dashpot (the commit hook sets c: set_dashpot), v = 1 the fallback (the
//     hook designs and sets each mode and re-prepares the string), v = 2 the hybrid (dashpot below
//     C4). One iteration = one event.

#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <benchmark/benchmark.h>

#include "pm/assemblies/dampers.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/resonators/mode_design.hpp"
#include "pm/resonators/string_layout.hpp"
#include "pm/resonators/string_modes.hpp"
#include "pm/rt/denormal.hpp"

namespace {

constexpr double kFs = 48000.0;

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
  int note = 0;
};

/// The per-mode loss fallback (Q3): mode n of a string at engagement e takes Delta Sigma_n = e c
/// w_n^2 / (2 m) (1 + (T Omega_n / 2)^2) of extra decay at fixed mass and mapped stiffness
/// (design_bilinear_mode on the pole-matched mode's mass, damping + 2 m Delta Sigma_n, stiffness).
struct LossFallback {
  std::vector<pm::CBString<float>*> str;
  std::vector<std::vector<pm::ModeCoeffs>> base;  // the undamped pole-matched modes
  std::vector<std::vector<double>> w2;            // c_full w_n^2 (1 + (T Omega_n / 2)^2)
  std::vector<double> target;                     // engagement per string
  static void commit(void* ctx, int s) noexcept PM_NONBLOCKING {
    auto* self = static_cast<LossFallback*>(ctx);
    const auto i = static_cast<std::size_t>(s);
    if (self->str[i] == nullptr) return;
    pm::CBString<float>& st = *self->str[i];
    const double e = self->target[i];
    for (int n = 0; n < st.bank().modes(); ++n) {
      const pm::ModeCoeffs& c0 = self->base[i][static_cast<std::size_t>(n)];
      pm::ModeCoeffs c = c0;
      if (e > 0.0) {  // design_bilinear_mode's closed form (mode_design.hpp), inline: nonblocking
        const double T = 1.0 / kFs;
        c.damping = c0.damping + e * self->w2[i][static_cast<std::size_t>(n)];
        const double D = c0.mass + 0.5 * c.damping * T + 0.25 * c0.stiffness * T * T;
        c.delta = c.damping * T / D;
        c.c_q = c0.stiffness * T / D;
        c.y0 = T / D;
        c.c_v = 0.5 * T * c.c_q + c.delta;
      }
      st.bank().set_mode(n, c);
    }
    (void)st.prepare();
  }
};

/// Strings of a scene in one StringLayout on a board, as a Cluster. A damped string with
/// `dashpot` (dashpot_below: its key below that note) takes hammer and damper ports with the
/// dashpot; any other damped string the hammer port only with the per-mode loss in its modes. The
/// layout's strings are ordered dashpot strings first, so each port count forms one run. The
/// commit hook dispatches: the fallback's strings to it, the others to the DamperDriver.
struct Scene {
  std::unique_ptr<pm::HeapArena> arena;
  pm::ModalBank<float> board;
  pm::StringLayout<float> layout;
  std::vector<std::unique_ptr<pm::CBString<float>>> strings;
  pm::Cluster<float> cluster;
  pm::DamperDriver<float> drv;
  LossFallback loss;
  std::vector<int> damped;  // cluster indices of strings with a damper
  bool ok = true;

  static void commit(void* ctx, int s) noexcept PM_NONBLOCKING {
    auto* self = static_cast<Scene*>(ctx);
    if (self->loss.str[static_cast<std::size_t>(s)] != nullptr)
      LossFallback::commit(&self->loss, s);
    else
      pm::DamperDriver<float>::commit(&self->drv, s);
  }

  Scene(const std::vector<Spec>& specs, int rows, bool two_axis, int dashpot_below,
        double engagement_held = 0.0) {
    std::vector<const Spec*> order;
    auto with_port = [dashpot_below](const Spec& s) { return s.dk.has_damper && s.note < dashpot_below; };
    for (const Spec& s : specs)
      if (with_port(s)) order.push_back(&s);
    for (const Spec& s : specs)
      if (!with_port(s)) order.push_back(&s);
    loss.str.assign(specs.size(), nullptr);
    loss.base.resize(specs.size());
    loss.w2.resize(specs.size());
    loss.target.assign(specs.size(), 0.0);
    pm::StringLayout<float>::Capacity lc{static_cast<int>(specs.size()), 0, 3};
    std::size_t bytes = pm::ModalBank<float>::required_bytes(300, rows);
    for (const Spec* s : order) lc.modes += pm::string_mode_count(s->sp, kFs);
    bytes += pm::StringLayout<float>::required_bytes(lc);
    pm::Cluster<float>::Capacity cap{.banks = 1,
                                     .strings = static_cast<int>(specs.size()),
                                     .ports = 1,
                                     .junctions = 0,
                                     .contacts = 0,
                                     .terms = 1,
                                     .host_ports = rows};
    bytes +=
        pm::Cluster<float>::required_bytes(cap) + pm::DamperDriver<float>::required_bytes(cap.strings, 128);
    arena = std::make_unique<pm::HeapArena>(bytes + 65536);
    ok = board.init(*arena, 300, rows, kFs) == pm::Status::ok && layout.init(*arena, lc) == pm::Status::ok &&
         cluster.init(*arena, cap, kFs) == pm::Status::ok &&
         drv.init(*arena, cluster, cap.strings, 128) == pm::Status::ok;
    if (!ok) return;
    make_board(board, 300, rows, two_axis);
    (void)cluster.add_bank(&board);
    for (const Spec* s : order) {
      auto str = std::make_unique<pm::CBString<float>>();
      const int m = pm::string_mode_count(s->sp, kFs);
      const bool port = with_port(*s);
      ok = ok && str->init(layout, m, port ? 2 : 1, kFs) == pm::Status::ok;
      const double pos[2] = {0.125, s->dk.position};
      ok = ok &&
           pm::configure_cb_string(*str, s->sp, std::span<const double>(pos, port ? 2 : 1)) == pm::Status::ok;
      const int idx = cluster.add_string(str.get(), 0, s->row, s->w);
      const double e = s->held ? engagement_held : 1.0;
      if (s->dk.has_damper) {
        damped.push_back(idx);
        if (port) {
          ok = ok && pm::configure_damper(*str, s->sp, 1, s->dk, s->c_full) == pm::Status::ok;
          ok = ok && drv.add_string(s->damper, idx, str.get(), s->c_full) == pm::Status::ok;
          ok = ok && str->set_dashpot(e * s->c_full) == pm::Status::ok;
        } else {
          add_loss(idx, *str, *s, e);
        }
      }
      strings.push_back(std::move(str));
    }
    cluster.set_string_commit_hook(&Scene::commit, this);
    ok = ok && cluster.prepare() == pm::Status::ok;
    for (auto& s : strings) s->bank().set_state(0, 0.0, 1e-3);
  }

  void add_loss(int idx, pm::CBString<float>& str, const Spec& s, double e) {
    const double m = 0.5 * pm::string_mu(s.sp) * s.sp.length_m;
    const double h = 0.5 * s.dk.width_m / s.sp.length_m;
    std::vector<pm::ModeCoeffs> base;
    std::vector<double> w2;
    for (int n = 0; n < str.bank().modes(); ++n) {
      pm::ModeCoeffs c;
      (void)pm::design_resonant_mode(pm::string_mode_freq(s.sp, n + 1), pm::string_mode_decay(s.sp, n + 1), m,
                                     kFs, c);
      base.push_back(c);
      const double wn = pm::span_averaged_weight(n + 1, s.dk.position, h);
      const double x = 0.5 * std::sqrt(c.stiffness / c.mass) / kFs;
      w2.push_back(s.c_full * wn * wn * (1.0 + x * x));
    }
    const auto i = static_cast<std::size_t>(idx);
    loss.str[i] = &str;
    loss.base[i] = base;
    loss.w2[i] = w2;
    loss.target[i] = e;
    LossFallback::commit(&loss, idx);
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
        s.note = note;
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
      s.dk.has_damper = v > 0;
      s.c_full = pm::damper_c_for_t60(s.sp, s.dk.position, s.dk.width_m, s.dk.t60_s);
      s.row = i % 16;
      s.w = pol == 0 ? 1.0 : std::sqrt(0.1);
      s.damper = i % 69;
      s.held = v == 1;  // engagement 0: the dashpot disengaged
      specs.push_back(s);
    }
  }
  Scene sc(specs, 16, false, 128, 0.0);
  if (!sc.ok || !sc.cluster.prepared() || sc.cluster.string_runs() != 1) {
    state.SkipWithError("the scene did not build, or its strings did not form one run");
    return;
  }
  std::int64_t modes = sc.board.modes();
  for (auto& s : sc.strings) modes += s->bank().modes();
  for (auto _ : state) {
    sc.cluster.step<false>();
    benchmark::DoNotOptimize(sc.board.flow_end(0));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * modes);
  state.counters["modes"] = static_cast<double>(modes);
  state.counters["engaged"] = static_cast<double>(v == 2 ? 460 : 0);
}
BENCHMARK(BM_DamperStrings)->Arg(0)->Arg(1)->Arg(2)->Unit(benchmark::kMicrosecond);

void BM_DamperTypical(benchmark::State& state) {
  pm::DenormalGuard guard;
  const int v = static_cast<int>(state.range(0));
  std::vector<Spec> specs = piano_strings(true);
  if (v == 2)
    for (Spec& s : specs) s.held = true;  // the pedal down: every damper lifted
  Scene sc(specs, 32, true, v == 1 ? 0 : (v == 3 ? 60 : 128), 0.0);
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
BENCHMARK(BM_DamperTypical)->Arg(0)->Arg(1)->Arg(2)->Arg(3)->Unit(benchmark::kMicrosecond);

void BM_DamperRelease(benchmark::State& state) {
  pm::DenormalGuard guard;
  const int v = static_cast<int>(state.range(0));
  Scene sc(piano_strings(true), 32, true, v == 1 ? 0 : (v == 2 ? 60 : 128), 1.0);
  if (!sc.ok || !sc.cluster.prepared()) {
    state.SkipWithError("the scene did not build");
    return;
  }
  bool up = false;  // every damper engaged now: the first event lifts them
  int refactors = 0, events = 0;
  for (auto _ : state) {
    up = !up;
    const double e = up ? 0.0 : 1.0;
    for (int d = 0; d < sc.drv.dampers(); ++d) (void)sc.drv.set_engagement(d, e);  // dashpot strings
    for (const int s : sc.damped)                                                  // per-mode loss strings
      if (sc.loss.str[static_cast<std::size_t>(s)] != nullptr) {
        sc.loss.target[static_cast<std::size_t>(s)] = e;
        (void)sc.cluster.stage_string_update(s);
      }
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
BENCHMARK(BM_DamperRelease)->Arg(0)->Arg(1)->Arg(2)->Unit(benchmark::kMicrosecond);

}  // namespace
