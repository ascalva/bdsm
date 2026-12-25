// ADR-0002 step A3 (dampers): review round 2's probes, kept in the suite because they catch
// mutants the main tests missed.
// Verification probes for ADR-0002 step A3 (dampers in the cluster): cases test_dampers.cpp does
// not exercise, each found by a mutant that survives the suite.
//  - CBString's own step (bank().free_pass, hybrid_free, apply) with an engaged dashpot: B15 makes
//    the dashpot a generic element, so a resonator stepped without a Cluster must apply its effort.
//    Survivor: CBString::apply setting the dashpot's effort to 0.
//  - A dashpot lifted (c = 0) when the Cluster is prepared and engaged later by the commit hook.
//    Every damper test prepares its clusters engaged, so the cluster's per-string dashpot slot and a
//    run's engaged count come from prepare() and the commit's sync_dashpot is never needed there.
//    Survivor: commit_staged without sync_dashpot.
//  - More than 32 strings staged with a hook and then a value (Cluster::order_staged reads the
//    staging marks instead of sorting the list, and must take the hook-and-value mark). The staging
//    test stages two strings. Survivor: order_staged taking only the value or the hook mark (A2's
//    form).
//  - The placeholder table's columns (ADR-0002 Q3, B14) at their ends: no test pins the felt width,
//    the T60 column or the last damped key. Survivors: width 0.02 m, T60 0.5 (0.21)^t, a damper
//    on F#6. And c_full's defining equation (damper_c_for_t60: partial 1's per-mode reading
//    sigma_1 + c w_1^2 / (2 m) = ln 1000 / T60), which the decay test does not pin (it compares the
//    damped string with itself at whatever c). Survivor: c without the string's own sigma_1.
//  - The felt port's constraint-mode shape psi_d (the span's mean of x / L) and so its G_d, the part
//    of the damper's force that reaches the bridge within the step (ADR-0001 3.3: the truncation
//    residual, |G| < 2 / (pi N (1 - x))). The elimination test takes psi_d from the string it
//    checks. Survivor: set_span_port setting psi_d = 0 (G_d then about x_d, 0.12-0.14).
//  - DamperDriver's documented rule that a frame is compared with the driver's state, not with
//    ControlFrame::changed, so that a lift between two equal frames is undone at the next tick.
//    Survivor: on_tick taking only the dampers the frame marks changed.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;
using Cl = bdsm::Cluster<double>;

void configure_damped(bdsm::CBString<double>& s, const bdsm::StringPhysics& sp, const bdsm::DamperKeySpec& dk,
                      double c) {
  const double pos[2] = {0.125, dk.position};
  REQUIRE(bdsm::configure_cb_string(s, sp, pos) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_damper(s, sp, 1, dk, c) == bdsm::Status::ok);
}

/// Two damped strings on a two-row board (one StringLayout, or two arenas), their dashpots at
/// c0_scale c_full when the cluster is prepared; the commit hook sets target[s].
struct EngageRig {
  bdsm::StringPhysics sp;
  bdsm::DamperKeySpec dk;
  double c_full = 0.0;
  std::unique_ptr<bdsmtest::OwnedBank<double>> board;
  std::unique_ptr<bdsm::HeapArena> sarena;
  bdsm::StringLayout<double> layout;
  bdsm::CBString<double> str[2];
  std::unique_ptr<bdsmtest::OwnedCluster<double>> oc;
  double target[2] = {0.0, 0.0};

  EngageRig(bool use_layout, double c0_scale) {
    sp = bdsm::default_piano_key(52, kFs).strings[0];
    sp.max_modes = 32;
    dk = bdsm::default_piano_damper(52);
    c_full = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
    board = std::make_unique<bdsmtest::OwnedBank<double>>(6, 2, kFs);
    std::mt19937 rng(3);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    for (int n = 0; n < board->bank.modes(); ++n) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(60.0 + 37.0 * n, 3.0 + 0.1 * n, 0.05 + 0.01 * n, kFs, c) ==
              bdsm::Status::ok);
      board->bank.set_mode(n, c);
      for (int p = 0; p < 2; ++p) board->bank.set_weight(p, n, u(rng));
    }
    board->bank.prepare();
    const int modes = bdsm::string_mode_count(sp, kFs);
    if (use_layout) {
      const bdsm::StringLayout<double>::Capacity lc{2, 2 * modes, 3};
      sarena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<double>::required_bytes(lc));
      REQUIRE(layout.init(*sarena, lc) == bdsm::Status::ok);
    } else {
      sarena = std::make_unique<bdsm::HeapArena>(2 * bdsm::CBString<double>::required_bytes(modes, 2) + 4096);
    }
    oc = std::make_unique<bdsmtest::OwnedCluster<double>>(
        Cl::Capacity{.banks = 1, .strings = 2, .host_ports = 2}, kFs);
    REQUIRE(oc->cluster.add_bank(&board->bank) == 0);
    for (int s = 0; s < 2; ++s) {
      if (use_layout)
        REQUIRE(str[s].init(layout, modes, 2, kFs) == bdsm::Status::ok);
      else
        REQUIRE(str[s].init(*sarena, modes, 2, kFs) == bdsm::Status::ok);
      configure_damped(str[s], sp, dk, c0_scale * c_full);
      target[s] = c0_scale * c_full;
      REQUIRE(oc->cluster.add_string(&str[s], 0, s, s == 0 ? 1.0 : 0.6) == s);
    }
    REQUIRE(oc->cluster.prepare() == bdsm::Status::ok);
    REQUIRE(oc->cluster.string_runs() == (use_layout ? 1 : 0));
    oc->cluster.set_string_commit_hook(&EngageRig::commit, this);
    std::mt19937 r2(9);
    for (int n = 0; n < board->bank.modes(); ++n) board->bank.set_state(n, 2e-6 * u(r2), 0.02 * u(r2));
    for (auto& s : str)
      for (int n = 0; n < s.bank().modes(); ++n) s.bank().set_state(n, 5e-6 * u(r2), 0.05 * u(r2));
    oc->cluster.sync_boundaries();
  }
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<EngageRig*>(ctx);
    (void)self->str[s].set_dashpot(self->target[s]);
  }
  Cl& cl() { return oc->cluster; }
};

}  // namespace

TEST_CASE("Dampers review: CBString's own step applies the dashpot (standalone against a Cluster)",
          "[dampers][A3][probe][standalone]") {
  bdsm::StringPhysics sp = bdsm::default_piano_key(48, kFs).strings[0];
  sp.max_modes = 32;
  const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(48);
  const double c = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
  const int modes = bdsm::string_mode_count(sp, kFs);
  bdsmtest::OwnedString<double> a(modes, 2, kFs), b(modes, 2, kFs);
  configure_damped(a.str, sp, dk, c);
  configure_damped(b.str, sp, dk, c);
  REQUIRE(a.str.dashpot_engaged());
  bdsmtest::OwnedCluster<double> oc(Cl::Capacity{.banks = 1, .strings = 1, .ports = 1, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_string(&b.str) == 0);  // unattached: delta = 0, as the standalone step
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  std::mt19937 rng(7);
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  for (int n = 0; n < modes; ++n) {
    const double q = 1e-5 * u(rng), v = 0.05 * u(rng);
    a.str.bank().set_state(n, q, v);
    b.str.bank().set_state(n, q, v);
  }
  oc.cluster.sync_boundaries();
  double worst_diff = 0.0, worst_balance = 0.0, diss = 0.0;
  for (int k = 0; k < 2000; ++k) {
    const double e = 0.5 * u(rng);
    const double ext[3] = {e, 0.0, 0.0};  // a known effort on port 0; no solver effort
    const double e0 = a.str.energy();
    a.str.bank().free_pass(ext);
    a.str.hybrid_free();
    a.str.apply<true>(nullptr, 0.0);
    const double e1 = a.str.energy();
    const double dd =
        bdsm::CBString<double>::dashpot_dissipation(a.str.dashpot_state(), 1.0 / kFs, a.str.flow_end(1));
    diss += dd;
    const bdsm::BankStepAudit& au = a.str.bank().last_audit();
    worst_balance = std::max(worst_balance, std::fabs((e1 - e0) - (au.ext_work - au.dissipated - dd)) /
                                                std::max({e0, e1, au.gross_work}));
    oc.cluster.external_string_effort(0, 0, e);
    oc.cluster.step();
    for (int n = 0; n < modes; ++n)
      worst_diff = std::max(worst_diff, std::fabs(a.str.bank().velocity(n) - b.str.bank().velocity(n)));
  }
  std::printf(
      "[probe standalone] standalone vs Cluster max |dv| %.3g; balance with the dashpot %.3g; %.4g J\n",
      worst_diff, worst_balance, diss);
  CHECK(worst_diff == 0.0);
  CHECK(worst_balance < 1e-13);
  CHECK(diss > 0.0);
}

TEST_CASE("Dampers review: a dashpot lifted at prepare() and engaged by the commit hook",
          "[dampers][A3][probe][engage]") {
  for (const bool lay : {false, true}) {
    EngageRig a(lay, 0.0);  // prepared lifted; the hook engages it at the first tick
    EngageRig b(lay, 1.0);  // prepared engaged
    for (int s = 0; s < 2; ++s) {
      a.target[s] = a.c_full;
      REQUIRE(a.cl().stage_string_update(s) == bdsm::Status::ok);
    }
    double worst_t3 = 0.0, prev_gross = 0.0, diss = 0.0, worst_dv = 0.0, vscale = 0.0;
    for (int n = 0; n < 1000; ++n) {
      const double e0 = a.cl().energy();
      a.cl().step<true>();  // the first step (a tick) commits the engagement
      const double e1 = a.cl().energy();
      const bdsm::ClusterAudit& au = a.cl().last_audit();
      worst_t3 =
          std::max(worst_t3, std::fabs((e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work)) /
                                 std::max({e0, e1, au.gross_work, prev_gross}));
      prev_gross = au.gross_work;
      diss += au.damper_dissipated;
      b.cl().step();
      for (int s = 0; s < 2; ++s)
        for (int k = 0; k < a.str[s].bank().modes(); ++k) {
          worst_dv = std::max(worst_dv, std::fabs(a.str[s].bank().velocity(k) - b.str[s].bank().velocity(k)));
          vscale = std::max(vscale, std::fabs(b.str[s].bank().velocity(k)));
        }
    }
    std::printf(
        "[probe engage] layout %d: c %.4g kg/s; against the cluster prepared engaged %.3g (relative); T3 "
        "%.3g; "
        "damper dissipation %.4g J\n",
        lay ? 1 : 0, a.str[0].dashpot(), worst_dv / vscale, worst_t3, diss);
    CHECK(a.str[0].dashpot() == b.str[0].dashpot());
    CHECK(worst_dv / vscale < 1e-12);  // M Y_H by a rank-one update against a factor: rounding only
    CHECK(worst_t3 < 1e-13);
    CHECK(diss > 0.0);
  }
}

TEST_CASE(
    "Dampers review: 40 strings staged, hooks and hooks then values (order_staged's mark-reading branch)",
    "[dampers][A3][probe][staging]") {
  constexpr int S = 40;
  bdsm::StringPhysics sp = bdsm::default_piano_key(55, kFs).strings[0];
  sp.max_modes = 12;
  const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(55);
  const double c_full = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
  bdsmtest::OwnedBank<double> board(8, 4, kFs);
  std::mt19937 rng(4);
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  for (int n = 0; n < board.bank.modes(); ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(60.0 + 37.0 * n, 3.0 + 0.1 * n, 0.05 + 0.01 * n, kFs, c) ==
            bdsm::Status::ok);
    board.bank.set_mode(n, c);
    for (int p = 0; p < 4; ++p) board.bank.set_weight(p, n, u(rng));
  }
  board.bank.prepare();
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> str;
  bdsmtest::OwnedCluster<double> oc(Cl::Capacity{.banks = 1, .strings = S, .host_ports = 4}, kFs);
  REQUIRE(oc.cluster.add_bank(&board.bank) == 0);
  for (int s = 0; s < S; ++s) {
    str.push_back(std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_mode_count(sp, kFs), 2, kFs));
    configure_damped(str.back()->str, sp, dk, c_full);
    REQUIRE(oc.cluster.add_string(&str.back()->str, 0, s % 4) == s);
  }
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  struct Ctx {
    std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>>* str;
    int calls[S] = {};
  } ctx{&str};
  oc.cluster.set_string_commit_hook(
      [](void* p, int s) noexcept BDSM_NONBLOCKING {
        auto* c = static_cast<Ctx*>(p);
        (void)(*c->str)[static_cast<std::size_t>(s)]->str.set_dashpot(0.0);
        ++c->calls[s];
      },
      &ctx);
  bdsmtest::OwnedString<double> lifted(bdsm::string_mode_count(sp, kFs), 2, kFs);
  configure_damped(lifted.str, sp, dk, 0.0);
  const double z_value = 1.25 * lifted.str.Z();
  // Every string a hook; the odd ones a value after it (the hook-and-value mark). The marks branch
  // must list both kinds: listing only one would leave stale entries of the request-order list.
  for (int s = 0; s < S; ++s) {
    REQUIRE(oc.cluster.stage_string_update(s) == bdsm::Status::ok);
    if (s % 2 == 1) REQUIRE(oc.cluster.set_string_impedance(s, z_value) == bdsm::Status::ok);
  }
  REQUIRE(oc.cluster.staged_strings() == S);
  REQUIRE(oc.cluster.apply_host_updates() == bdsm::Status::ok);
  int bad = 0;
  for (int s = 0; s < S; ++s) {
    const bdsm::CBString<double>& x = str[static_cast<std::size_t>(s)]->str;
    if (ctx.calls[s] != 1 || x.dashpot() != 0.0 || x.Z() != (s % 2 == 1 ? z_value : lifted.str.Z())) ++bad;
  }
  CHECK(bad == 0);  // each hook ran once; an odd string's value then replaced its Z
  CHECK(oc.cluster.last_host_update().strings == S);
  CHECK(oc.cluster.staged_strings() == 0);
  // Nothing is left marked: staging the strings again lists each of them again.
  for (int s = 0; s < S; ++s) REQUIRE(oc.cluster.stage_string_update(s) == bdsm::Status::ok);
  CHECK(oc.cluster.staged_strings() == S);
}

TEST_CASE("Dampers review: the placeholder damper table at its ends (Q3, B14)",
          "[dampers][A3][probe][table]") {
  const bdsm::DamperKeySpec a0 = bdsm::default_piano_damper(21), f6 = bdsm::default_piano_damper(89);
  CHECK(a0.has_damper);
  CHECK(f6.has_damper);
  CHECK(std::fabs(a0.position - 0.12) < 1e-12);
  CHECK(std::fabs(f6.position - 0.14) < 1e-12);
  CHECK(std::fabs(a0.t60_s - 0.5) < 1e-12);
  CHECK(std::fabs(f6.t60_s - 0.1) < 1e-12);
  for (int note = 21; note <= 108; ++note) {
    const bdsm::DamperKeySpec d = bdsm::default_piano_damper(note);
    INFO("note " << note);
    CHECK(d.has_damper == (note < 90));  // none from F#6 (MIDI 90-108)
    if (note <= 40) CHECK(d.width_m == 0.060);
    if (note == 41) CHECK(d.width_m == 0.048);
    if (note == 89) CHECK(std::fabs(d.width_m - 0.034) < 1e-15);
    // Every key's felt fits its string, also where the piano has no damper.
    CHECK(d.width_m < 2.0 * d.position * bdsm::default_piano_key(note, kFs).strings[0].length_m);
    if (note < 90 && note > 21) {
      const bdsm::DamperKeySpec prev = bdsm::default_piano_damper(note - 1);
      CHECK(d.position > prev.position);  // 0.12 L to 0.14 L
      CHECK(d.t60_s < prev.t60_s);        // 0.5 s to 0.1 s
      if (note > 40) CHECK(d.width_m < prev.width_m);
    }
    if (!d.has_damper) continue;
    const bdsm::StringPhysics sp = bdsm::default_piano_key(note, kFs).strings[0];
    const double c = bdsm::damper_c_for_t60(sp, d.position, d.width_m, d.t60_s);
    const bdsm::StringPartial p = bdsm::string_partial(sp, 1);
    const double w1 = bdsm::span_rms_weight(p.wave, p.phase, d.position, 0.5 * d.width_m / sp.length_m);
    const double sigma = p.decay_per_s + c * w1 * w1 / (2.0 * p.mass_kg);
    CHECK(std::fabs(sigma * d.t60_s / std::log(1000.0) - 1.0) < 1e-12);
  }
}

TEST_CASE("Dampers review: the felt port's psi and G at every damped key", "[dampers][A3][probe][psi]") {
  // The share of a push at the felt that reaches the bridge within the sample. With the shapes at a point, or
  // averaged, it is the rest of a series and below ADR-0001 3.3's bound, 2 / (pi N (1 - x)); with the root
  // mean squares of a real felt's length it is what span_rms_signs leaves (test_dampers.cpp, [weights]).
  int above_bound = 0;
  for (int note = 21; note < 90; ++note) {
    const bdsm::StringPhysics sp = bdsm::default_piano_key(note, kFs).strings[0];
    bdsm::DamperKeySpec dk = bdsm::default_piano_damper(note);
    const int N = bdsm::string_mode_count(sp, kFs);
    bdsmtest::OwnedString<double> os(N, 2, kFs);
    configure_damped(os.str, sp, dk, 1.0);
    const double bound = 2.0 / (std::numbers::pi * N * (1.0 - dk.position));
    INFO("note " << note << ": G_d " << os.str.dashpot_state().G_d << ", bound " << bound);
    CHECK(os.str.psi(1) == dk.position);
    CHECK(std::fabs(os.str.dashpot_state().G_d) < 0.05);
    above_bound += std::fabs(os.str.dashpot_state().G_d) > bound ? 1 : 0;
    dk.width_m = 0.0;  // a point felt
    bdsmtest::OwnedString<double> point(N, 2, kFs);
    configure_damped(point.str, sp, dk, 1.0);
    CHECK(std::fabs(point.str.dashpot_state().G_d) < bound);
  }
  CHECK(above_bound < 69);
}

TEST_CASE("Dampers review: a lift between two equal frames is undone at the next tick (DamperDriver)",
          "[dampers][A3][probe][driver]") {
  bdsm::StringPhysics sp = bdsm::default_piano_key(60, kFs).strings[0];
  sp.max_modes = 16;
  const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(60);
  const double c_full = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
  bdsmtest::OwnedString<double> os(bdsm::string_mode_count(sp, kFs), 2, kFs);
  configure_damped(os.str, sp, dk, c_full);
  bdsmtest::OwnedCluster<double> oc(Cl::Capacity{.banks = 1, .strings = 1, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_string(&os.str) == 0);
  bdsm::HeapArena arena(bdsm::DamperDriver<double>::required_bytes(1, 69));
  bdsm::DamperDriver<double> drv;
  REQUIRE(drv.init(arena, oc.cluster, 1, 69) == bdsm::Status::ok);
  REQUIRE(drv.add_string(39, 0, &os.str, c_full) == bdsm::Status::ok);  // C4's damper
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  drv.attach();
  bdsm::ControlFrame f;  // every damper engaged, nothing marked changed
  f.num_dampers = 69;
  for (int d = 0; d < 69; ++d) f.engagement[d] = 1.0;
  for (int n = 0; n < 96; ++n) {
    if (n % bdsm::kControlPeriod == 0) {
      f.time = n;
      drv.on_tick(f);
    }
    if (n == 40) {
      REQUIRE(drv.lift_now(39) == bdsm::Status::ok);  // a lift the frames do not show
      CHECK(os.str.dashpot() == 0.0);
    }
    oc.cluster.step();
    if (n == 63) CHECK(os.str.dashpot() == 0.0);  // held until the next tick
  }
  CHECK(os.str.dashpot() == c_full);  // the tick at 64 re-engaged it from the equal frame
}
