// ADR-0002 step A3 (dampers): review round 1's probes, kept in the suite because they catch
// mutants the main tests missed.
// Probes from the A3 review (ADR-0002 step A3, dampers in the cluster): cases the step's own
// tests do not reach.
//   - A damper change on a string while its own hammer is in contact (a note-off within the
//     contact, or a pedal move under a short note): the contact's Schur entries must follow the
//     dashpot's Y' and G' at the update, or the contact force is solved against a stale
//     admittance and T3 breaks. Attached to a board row and unattached, per-bank and in a run;
//     the incremental refresh is compared with an eager one (refresh_contact_blocks).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <utility>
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

struct ContactRig {
  bdsm::StringPhysics sp;
  bdsm::DamperKeySpec dk;
  double c_full = 0.0;
  double target = 0.0;
  std::unique_ptr<bdsmtest::OwnedBank<double>> board, hammer;
  std::unique_ptr<bdsm::HeapArena> sarena;
  bdsm::StringLayout<double> layout;
  bdsm::CBString<double> str;
  std::unique_ptr<bdsmtest::OwnedCluster<double>> oc;

  ContactRig(int note, bool attached, bool use_layout, double c0, bool junction = false) {
    sp = bdsm::default_piano_key(note, kFs).strings[0];
    sp.max_modes = 40;
    dk = bdsm::default_piano_damper(note);
    c_full = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
    const int modes = bdsm::string_mode_count(sp, kFs);
    if (use_layout) {
      const bdsm::StringLayout<double>::Capacity lc{1, modes, 3};
      sarena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<double>::required_bytes(lc));
      REQUIRE(layout.init(*sarena, lc) == bdsm::Status::ok);
      REQUIRE(str.init(layout, modes, 2, kFs) == bdsm::Status::ok);
    } else {
      sarena = std::make_unique<bdsm::HeapArena>(bdsm::CBString<double>::required_bytes(modes, 2));
      REQUIRE(str.init(*sarena, modes, 2, kFs) == bdsm::Status::ok);
    }
    const double pos[2] = {0.125, dk.position};
    REQUIRE(bdsm::configure_cb_string(str, sp, pos) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_damper(str, sp, 1, dk, c0 * c_full) == bdsm::Status::ok);
    board = std::make_unique<bdsmtest::OwnedBank<double>>(6, 1, kFs);
    for (int n = 0; n < 6; ++n) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(80.0 + 53.0 * n, 6.0, 0.15, kFs, c) == bdsm::Status::ok);
      board->bank.set_mode(n, c);
      board->bank.set_weight(0, n, std::sin(0.9 * (n + 1)));
    }
    board->bank.prepare();
    const bdsm::HammerSpec hs = bdsm::default_piano_key(note, kFs).hammer;
    hammer = std::make_unique<bdsmtest::OwnedBank<double>>(1, 1, kFs);
    bdsm::ModeCoeffs hc;
    REQUIRE(bdsm::design_rigid_body(hs.mass_kg, kFs, hc) == bdsm::Status::ok);
    hammer->bank.set_mode(0, hc);
    hammer->bank.set_weight(0, 0, 1.0);
    hammer->bank.prepare();
    oc = std::make_unique<bdsmtest::OwnedCluster<double>>(
        Cl::Capacity{
            .banks = 2, .strings = 1, .ports = 2, .junctions = 1, .contacts = 1, .terms = 2, .host_ports = 1},
        kFs);
    Cl& c = oc->cluster;
    REQUIRE(c.add_bank(&board->bank) == 0);
    REQUIRE(c.add_bank(&hammer->bank) == 1);
    REQUIRE((attached ? c.add_string(&str, 0, 0, 1.0) : c.add_string(&str)) == 0);
    const bdsm::Term row[2] = {{c.bank_port(1, 0), 1.0}, {c.string_port(0, 0), -1.0}};
    if (junction)
      REQUIRE(c.add_spring_damper(row, 4.0e4, 1.5) == 0);
    else
      REQUIRE(c.add_contact(row, hs.felt_law()) == 0);
    REQUIRE(c.prepare() == bdsm::Status::ok);
    REQUIRE(c.string_runs() == (use_layout ? 1 : 0));
    if (!junction) {
      c.set_contact_compression(0, -2e-5);
      hammer->bank.set_state(0, 0.0, hs.speed_for_velocity(100));
    }
    target = c0 * c_full;
    c.set_string_commit_hook(&ContactRig::commit, this);
  }
  static void commit(void* ctx, int /*s*/) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<ContactRig*>(ctx);
    (void)self->str.set_dashpot(self->target);
  }
  Cl& cl() { return oc->cluster; }
};

struct ContactRun {
  double worst_t3 = 0.0;
  double worst_actual_neg = 0.0;  // most negative contact_actual_dissipated / scale
  int changed_in_contact = 0;
  std::vector<double> trace;
};

/// Throw the hammer, change c (c0 -> c1 x c_full) `after` steps into the contact, at once
/// (apply_host_updates, as lift_now does) or at the next tick; with `eager`, the contact blocks
/// are then refreshed from scratch as prepare() builds them.
ContactRun contact_run(int note, bool attached, bool use_layout, double c0, double c1, int after,
                       bool at_once, bool eager) {
  ContactRig r(note, attached, use_layout, c0);
  ContactRun out;
  double prev_gross = 0.0;
  int in_contact = 0;
  bool staged = false;
  for (int k = 0; k < 2400; ++k) {
    if (r.cl().contact_state(0).force > 0.0) ++in_contact;
    if (!staged && in_contact == after) {
      staged = true;
      r.target = c1 * r.c_full;
      REQUIRE(r.cl().stage_string_update(0) == bdsm::Status::ok);
      if (at_once) REQUIRE(r.cl().apply_host_updates() == bdsm::Status::ok);
      if (at_once && eager) r.cl().refresh_contact_blocks();
    }
    const bool tick_now =
        staged && !at_once && r.cl().staged_strings() > 0 && r.cl().sample_time() % bdsm::kControlPeriod == 0;
    if (tick_now && eager) {  // the tick's update by hand at the tick sample, then the eager refresh
      REQUIRE(r.cl().apply_host_updates() == bdsm::Status::ok);
      r.cl().refresh_contact_blocks();
    }
    const double e0 = r.cl().energy();
    r.cl().step<true>();
    if (tick_now && r.cl().contact_state(0).force > 0.0) ++out.changed_in_contact;
    if (at_once && staged && in_contact == after && r.cl().contact_state(0).force > 0.0)
      ++out.changed_in_contact;
    const double e1 = r.cl().energy();
    const bdsm::ClusterAudit& au = r.cl().last_audit();
    const double scale = std::max({e0, e1, au.gross_work, prev_gross, 1e-30});
    out.worst_t3 = std::max(
        out.worst_t3, std::fabs((e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work)) / scale);
    out.worst_actual_neg = std::min(out.worst_actual_neg, au.contact_actual_dissipated_min / scale);
    prev_gross = au.gross_work;
    out.trace.push_back(r.board->bank.flow_end(0));
    out.trace.push_back(r.hammer->bank.velocity(0));
  }
  return out;
}

/// A string with hammer and damper ports on a board row, a mass joined to its hammer port by a
/// spring-damper (a junction on the damped string), random state; c changes at sample 37 (at once)
/// and at the tick after sample 200. With `eager`, every host block, the junction factor and the
/// contact matrices are rebuilt after each update (refresh_hosts).
std::vector<double> junction_run(bool use_layout, bool eager, double& worst_t3) {
  ContactRig r(48, true, use_layout, 1.0, true);
  Cl& j = r.cl();
  std::mt19937 rng(21);
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  for (int n = 0; n < r.board->bank.modes(); ++n) r.board->bank.set_state(n, 1e-6 * u(rng), 0.02 * u(rng));
  for (int n = 0; n < r.str.bank().modes(); ++n) r.str.bank().set_state(n, 5e-6 * u(rng), 0.05 * u(rng));
  r.hammer->bank.set_state(0, 0.0, 0.5);
  j.sync_boundaries();
  std::vector<double> trace;
  worst_t3 = 0.0;
  double prev_gross = 0.0;
  bool second = false;
  for (int k = 0; k < 1200; ++k) {
    if (k == 37) {
      r.target = 0.0;
      REQUIRE(j.stage_string_update(0) == bdsm::Status::ok);
      REQUIRE(j.apply_host_updates() == bdsm::Status::ok);
      if (eager) REQUIRE(j.refresh_hosts() == bdsm::Status::ok);
    }
    if (k == 200) {
      r.target = 3.0 * r.c_full;
      REQUIRE(j.stage_string_update(0) == bdsm::Status::ok);
      second = true;
    }
    if (second && eager && j.staged_strings() > 0 && j.sample_time() % bdsm::kControlPeriod == 0) {
      REQUIRE(j.apply_host_updates() == bdsm::Status::ok);
      REQUIRE(j.refresh_hosts() == bdsm::Status::ok);
    }
    const double e0 = j.energy();
    j.step<true>();
    const double e1 = j.energy();
    const bdsm::ClusterAudit& au = j.last_audit();
    worst_t3 = std::max(worst_t3, std::fabs((e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work)) /
                                      std::max({e0, e1, au.gross_work, prev_gross, 1e-30}));
    prev_gross = au.gross_work;
    trace.push_back(r.board->bank.flow_end(0));
    trace.push_back(r.hammer->bank.velocity(0));
  }
  REQUIRE(r.str.dashpot() == 3.0 * r.c_full);
  return trace;
}

}  // namespace

TEST_CASE(
    "Dampers review: CBString's own step (hybrid_free, apply) with an engaged dashpot equals the cluster's",
    "[dampers][A3][probe]") {
  // The public per-string path (CBString::apply computes the dashpot's effort itself) on a fixed
  // end, against the same string unattached in a Cluster. No test of the step reaches it.
  const bdsm::StringPhysics sp = [] {
    bdsm::StringPhysics p = bdsm::default_piano_key(40, kFs).strings[0];
    p.max_modes = 30;
    return p;
  }();
  const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(40);
  const double c_full = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
  const int modes = bdsm::string_mode_count(sp, kFs);
  bdsmtest::OwnedString<double> a(modes, 2, kFs), b(modes, 2, kFs);
  for (auto* os : {&a, &b}) {
    const double pos[2] = {0.125, dk.position};
    REQUIRE(bdsm::configure_cb_string(os->str, sp, pos) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_damper(os->str, sp, 1, dk, c_full) == bdsm::Status::ok);
  }
  bdsmtest::OwnedCluster<double> oc(Cl::Capacity{.banks = 1, .strings = 1, .ports = 1, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_string(&a.str) == 0);
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  std::mt19937 rng(4);
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  for (int n = 0; n < modes; ++n) {
    const double q = 1e-5 * u(rng), v = 0.05 * u(rng);
    a.str.bank().set_state(n, q, v);
    b.str.bank().set_state(n, q, v);
  }
  double diff = 0.0, scale = 0.0, e_start = b.str.energy();
  for (int k = 0; k < 400; ++k) {
    oc.cluster.step();
    const double ext[3] = {0.0, 0.0, 0.0};
    b.str.bank().free_pass(ext);
    b.str.hybrid_free();
    b.str.apply(nullptr, 0.0);
    for (int n = 0; n < modes; ++n) {
      diff = std::max(diff, std::fabs(a.str.bank().velocity(n) - b.str.bank().velocity(n)));
      scale = std::max(scale, std::fabs(a.str.bank().velocity(n)));
    }
  }
  std::printf("[probe standalone] |CBString::apply - cluster| %.3g (relative), energy %.4g -> %.4g J\n",
              diff / scale, e_start, b.str.energy());
  CHECK(diff <= 1e-13 * scale);
  CHECK(b.str.energy() < 0.5 * e_start);  // the dashpot damped it
}

TEST_CASE("Dampers review: one damper drives every string added to it (unisons, polarizations)",
          "[dampers][A3][probe]") {
  // A piano damper sits on two or three unison strings in two polarizations; the suite's rigs
  // give each damper one string.
  constexpr int kS = 5;
  const bdsm::StringPhysics sp = [] {
    bdsm::StringPhysics p = bdsm::default_piano_key(50, kFs).strings[0];
    p.max_modes = 16;
    return p;
  }();
  const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(50);
  const double c_full = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
  const int modes = bdsm::string_mode_count(sp, kFs);
  bdsmtest::OwnedBank<double> board(6, 1, kFs);
  for (int n = 0; n < 6; ++n) {
    bdsm::ModeCoeffs mc;
    REQUIRE(bdsm::design_resonant_mode(90.0 + 61.0 * n, 5.0, 0.2, kFs, mc) == bdsm::Status::ok);
    board.bank.set_mode(n, mc);
    board.bank.set_weight(0, n, 1.0);
  }
  board.bank.prepare();
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strs;
  bdsmtest::OwnedCluster<double> oc(Cl::Capacity{.banks = 1, .strings = kS, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_bank(&board.bank) == 0);
  auto arena = std::make_unique<bdsm::HeapArena>(bdsm::DamperDriver<double>::required_bytes(kS, 69));
  bdsm::DamperDriver<double> drv;
  REQUIRE(drv.init(*arena, oc.cluster, kS, 69) == bdsm::Status::ok);
  const int d = 50 - 21;
  for (int s = 0; s < kS; ++s) {
    strs.push_back(std::make_unique<bdsmtest::OwnedString<double>>(modes, 2, kFs));
    const double pos[2] = {0.125, dk.position};
    REQUIRE(bdsm::configure_cb_string(strs.back()->str, sp, pos) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_damper(strs.back()->str, sp, 1, dk, c_full) == bdsm::Status::ok);
    REQUIRE(oc.cluster.add_string(&strs.back()->str, 0, 0, s % 2 == 0 ? 1.0 : std::sqrt(0.1)) == s);
    REQUIRE(drv.add_string(d, s, &strs.back()->str, c_full * (1.0 + 0.1 * s)) == bdsm::Status::ok);
  }
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  drv.attach();
  CHECK(drv.set_engagement(d, 0.25) == kS);
  for (int k = 0; k < bdsm::kControlPeriod; ++k) oc.cluster.step();
  int wrong = 0;
  for (int s = 0; s < kS; ++s)
    if (strs[static_cast<std::size_t>(s)]->str.dashpot() != 0.25 * c_full * (1.0 + 0.1 * s)) ++wrong;
  CHECK(wrong == 0);
  REQUIRE(drv.lift_now(d) == bdsm::Status::ok);
  for (int s = 0; s < kS; ++s) CHECK(strs[static_cast<std::size_t>(s)]->str.dashpot() == 0.0);
}

TEST_CASE("Dampers review: the placeholder damper table has ADR-0002 Q3's values", "[dampers][A3][probe]") {
  // The suite derives every check from default_piano_damper itself, so no test pins the table.
  for (int note = 21; note <= 108; ++note) {
    const bdsm::DamperKeySpec d = bdsm::default_piano_damper(note);
    INFO("note " << note);
    CHECK(d.has_damper == (note <= 89));  // none from F#6 (90) to C8 (108)
    if (!d.has_damper) continue;
    CHECK(d.width_m > 0.0339);  // two felts in line: 60 mm in the bass, 48 to 34 mm above
    CHECK(d.width_m < 0.0601);
    CHECK(d.position >= 0.12 - 1e-15);
    CHECK(d.position <= 0.14 + 1e-15);
    CHECK(d.t60_s <= 0.5 + 1e-15);
    CHECK(d.t60_s >= 0.1 - 1e-15);
  }
  CHECK(std::fabs(bdsm::default_piano_damper(21).position - 0.12) < 1e-15);
  CHECK(std::fabs(bdsm::default_piano_damper(89).position - 0.14) < 1e-15);
  CHECK(std::fabs(bdsm::default_piano_damper(21).t60_s - 0.5) < 1e-15);
  CHECK(std::fabs(bdsm::default_piano_damper(89).t60_s - 0.1) < 1e-15);
}

TEST_CASE("Dampers review: the felt's span weights, psi and c against their definitions",
          "[dampers][A3][probe]") {
  // The suite computes its expectations with the weights' functions and damper_c_for_t60
  // themselves, so a wrong formula in any of them is invisible to it. (The root mean square's own
  // definition: test_dampers.cpp, [weights].)
  for (const int n : {1, 2, 5, 13, 40}) {
    for (const double x : {0.12, 0.137, 0.3}) {
      const double h = 0.004;
      double avg = 0.0;  // the mode shape averaged over [x - h, x + h], midpoint rule
      constexpr int kN = 20000;
      for (int i = 0; i < kN; ++i) avg += std::sin(n * bdsmtest::kPi * (x - h + (i + 0.5) * 2.0 * h / kN));
      avg /= kN;
      CHECK(std::fabs(bdsm::span_averaged_weight(n, x, h) - avg) < 1e-9);
    }
  }
  for (const int note : {21, 48, 60, 89}) {
    bdsm::StringPhysics sp = bdsm::default_piano_key(note, kFs).strings[0];
    sp.max_modes = 24;
    const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(note);
    const double c = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
    // Q3's per-mode reading of partial 1: sigma_1 + c w_1^2 / (2 m) = ln(1000) / T60, with w_1^2
    // the mean of the shape's square over the felt and m its mass, mu L / 2 but for bare ends.
    const bdsm::StringPartial p = bdsm::string_partial(sp, 1);
    const double h = 0.5 * dk.width_m / sp.length_m, a = 2.0 * p.wave;
    const double square = 0.5 * (1.0 - std::cos(a * dk.position + 2.0 * p.phase) * std::sin(a * h) / (a * h));
    const double rate = p.decay_per_s + c * square / (2.0 * p.mass_kg);
    CHECK(std::fabs(rate * dk.t60_s / std::log(1000.0) - 1.0) < 1e-12);
    bdsmtest::OwnedString<double> os(bdsm::string_mode_count(sp, kFs), 2, kFs);
    const double pos[2] = {0.125, dk.position};
    REQUIRE(bdsm::configure_cb_string(os.str, sp, pos) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_damper(os.str, sp, 1, dk, c) == bdsm::Status::ok);
    CHECK(os.str.psi(1) == dk.position);  // the span's mean of x / L is its centre
  }
}

TEST_CASE("Dampers review: the driver takes every damper of a frame and clamps engagement",
          "[dampers][A3][probe]") {
  ContactRig r(89, true, false, 1.0);  // F6: the last damper (index 68)
  Cl& c = r.cl();
  auto arena = std::make_unique<bdsm::HeapArena>(bdsm::DamperDriver<double>::required_bytes(1, 69));
  bdsm::DamperDriver<double> drv;
  REQUIRE(drv.init(*arena, c, 1, 69) == bdsm::Status::ok);
  REQUIRE(drv.add_string(68, 0, &r.str, r.c_full) == bdsm::Status::ok);
  REQUIRE(c.prepare() == bdsm::Status::ok);
  drv.attach();
  bdsm::ControlFrame f;
  f.num_dampers = 69;
  for (int d = 0; d < 69; ++d) f.engagement[d] = 1.0;
  f.engagement[68] = 0.5;
  drv.on_tick(f);
  REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
  CHECK(r.str.dashpot() == 0.5 * r.c_full);
  CHECK(drv.set_engagement(68, 7.0) == 1);  // clamped to 1
  REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
  CHECK(r.str.dashpot() == r.c_full);
}

namespace {
struct ManyRig {
  static constexpr int kS = 40;  // more than Cluster's insertion-sort limit (32): the mark scan
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strs;
  std::unique_ptr<bdsmtest::OwnedBank<double>> board;
  std::unique_ptr<bdsmtest::OwnedCluster<double>> oc;
  int calls[kS] = {};
  double target = 0.0;
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<ManyRig*>(ctx);
    ++self->calls[s];
    (void)self->strs[static_cast<std::size_t>(s)]->str.set_dashpot(self->target);
  }
};
}  // namespace

TEST_CASE("Dampers review: hook-then-value staging with more than 32 staged strings",
          "[dampers][A3][probe]") {
  // A pedal event stages most strings; the staged list is then put in string order by a scan of
  // the staging marks, which must take the hook-and-value mark (kStagedBoth) too.
  ManyRig r;
  const bdsm::StringPhysics sp = [] {
    bdsm::StringPhysics p = bdsm::default_piano_key(55, kFs).strings[0];
    p.max_modes = 8;
    return p;
  }();
  const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(55);
  const double c_full = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
  r.board = std::make_unique<bdsmtest::OwnedBank<double>>(4, 2, kFs);
  for (int n = 0; n < 4; ++n) {
    bdsm::ModeCoeffs mc;
    REQUIRE(bdsm::design_resonant_mode(90.0 + 61.0 * n, 5.0, 0.2, kFs, mc) == bdsm::Status::ok);
    r.board->bank.set_mode(n, mc);
    r.board->bank.set_weight(0, n, 1.0);
    r.board->bank.set_weight(1, n, std::cos(0.7 * n));
  }
  r.board->bank.prepare();
  r.oc = std::make_unique<bdsmtest::OwnedCluster<double>>(
      Cl::Capacity{.banks = 1, .strings = ManyRig::kS, .host_ports = 2}, kFs);
  Cl& c = r.oc->cluster;
  REQUIRE(c.add_bank(&r.board->bank) == 0);
  const int modes = bdsm::string_mode_count(sp, kFs);
  for (int s = 0; s < ManyRig::kS; ++s) {
    r.strs.push_back(std::make_unique<bdsmtest::OwnedString<double>>(modes, 2, kFs));
    const double pos[2] = {0.125, dk.position};
    REQUIRE(bdsm::configure_cb_string(r.strs.back()->str, sp, pos) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_damper(r.strs.back()->str, sp, 1, dk, c_full) == bdsm::Status::ok);
    REQUIRE(c.add_string(&r.strs.back()->str, 0, s % 2) == s);
  }
  REQUIRE(c.prepare() == bdsm::Status::ok);
  c.set_string_commit_hook(&ManyRig::commit, &r);
  r.target = 0.0;
  const double z_lifted = [&] {  // the lifted Z, from a twin string
    bdsmtest::OwnedString<double> t(modes, 2, kFs);
    const double pos[2] = {0.125, dk.position};
    REQUIRE(bdsm::configure_cb_string(t.str, sp, pos) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_damper(t.str, sp, 1, dk, 0.0) == bdsm::Status::ok);
    return t.str.Z();
  }();
  // Stage in reverse order (so the scan has work to do); every fifth string a hook, then a value.
  for (int s = ManyRig::kS - 1; s >= 0; --s) {
    REQUIRE(c.stage_string_update(s) == bdsm::Status::ok);
    if (s % 5 == 0) REQUIRE(c.set_string_impedance(s, z_lifted) == bdsm::Status::ok);
  }
  REQUIRE(c.staged_strings() == ManyRig::kS);
  REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
  int missed = 0;
  for (int s = 0; s < ManyRig::kS; ++s)
    if (r.calls[s] != 1 || r.strs[static_cast<std::size_t>(s)]->str.dashpot() != 0.0) ++missed;
  CHECK(missed == 0);
  CHECK(c.last_host_update().strings == ManyRig::kS);
  CHECK(c.staged_strings() == 0);
  // Nothing stale: the next stage of a hook-and-value string commits again.
  r.target = c_full;
  REQUIRE(c.stage_string_update(5) == bdsm::Status::ok);
  REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
  CHECK(r.calls[5] == 2);
  CHECK(r.strs[5]->str.dashpot() == c_full);
}

// Hidden ([.]): documents a robustness gap, fails at fd40de0. A Cluster::prepare() between a
// DamperDriver's staging and the tick (a re-prepare, or the recovery after a failed host update,
// which leaves the cluster unprepared) clears the staged hooks; the driver has already taken the
// new engagement, so the next frames, equal to it, stage nothing and the string keeps its old c
// until that damper's engagement changes again.
TEST_CASE("Dampers review: the damper driver follows the frames after a cluster re-prepare",
          "[.][dampers][A3][probe]") {
  ContactRig r(48, true, false, 1.0);
  Cl& c = r.cl();
  auto arena = std::make_unique<bdsm::HeapArena>(bdsm::DamperDriver<double>::required_bytes(1, 69));
  bdsm::DamperDriver<double> drv;
  REQUIRE(drv.init(*arena, c, 1, 69) == bdsm::Status::ok);
  REQUIRE(drv.add_string(48 - 21, 0, &r.str, r.c_full) == bdsm::Status::ok);
  REQUIRE(c.prepare() == bdsm::Status::ok);
  drv.attach();
  const int d = 48 - 21;
  REQUIRE(drv.set_engagement(d, 0.0) == 1);  // a frame lifts the damper: staged for the tick
  REQUIRE(c.prepare() == bdsm::Status::ok);  // a re-prepare before the tick clears the staging
  for (int k = 0; k < 4 * bdsm::kControlPeriod; ++k) {
    if (c.sample_time() % bdsm::kControlPeriod == 0) (void)drv.set_engagement(d, 0.0);  // the frames say 0
    c.step();
  }
  std::printf("[probe desync] frames say engagement 0; driver engagement %.1f, string c %.3f (c_full %.3f)\n",
              drv.engagement(d), r.str.dashpot(), r.c_full);
  CHECK(r.str.dashpot() == 0.0);
}

TEST_CASE("Dampers review: a damper change on a string with a junction on its hammer port",
          "[dampers][A3][probe]") {
  for (const bool use_layout : {false, true}) {
    double t3_inc = 0.0, t3_eager = 0.0;
    const std::vector<double> inc = junction_run(use_layout, false, t3_inc);
    const std::vector<double> ref = junction_run(use_layout, true, t3_eager);
    double diff = 0.0, scale = 0.0;
    for (std::size_t i = 0; i < inc.size(); ++i) {
      diff = std::max(diff, std::fabs(inc[i] - ref[i]));
      scale = std::max(scale, std::fabs(ref[i]));
    }
    std::printf("[probe junction] layout %d: T3 %.3g (eager %.3g), |incremental - eager| %.3g\n",
                use_layout ? 1 : 0, t3_inc, t3_eager, diff / scale);
    CHECK(t3_inc < 1e-13);
    CHECK(t3_eager < 1e-13);
    CHECK(diff <= 1e-12 * scale);
  }
}

TEST_CASE("Dampers review: a damper change while the string's own hammer is in contact",
          "[dampers][A3][probe]") {
  for (const bool attached : {true, false}) {
    for (const bool use_layout : {false, true}) {
      for (const auto& [c0, c1] : {std::pair{0.0, 1.0}, std::pair{1.0, 0.0}, std::pair{0.3, 2.0}}) {
        for (const bool at_once : {true, false}) {
          INFO("attached " << attached << ", layout " << use_layout << ", c " << c0 << " -> " << c1
                           << " c_full, at once " << at_once);
          const ContactRun inc = contact_run(60, attached, use_layout, c0, c1, 3, at_once, false);
          const ContactRun ref = contact_run(60, attached, use_layout, c0, c1, 3, at_once, true);
          double diff = 0.0, scale = 0.0;
          for (std::size_t i = 0; i < inc.trace.size(); ++i) {
            diff = std::max(diff, std::fabs(inc.trace[i] - ref.trace[i]));
            scale = std::max(scale, std::fabs(ref.trace[i]));
          }
          std::printf(
              "[probe contact] attached %d layout %d c %.1f -> %.1f c_full at_once %d: changed in contact "
              "%d, "
              "T3 %.3g (eager %.3g), most negative actual contact dissipation %.3g, |incremental - eager| "
              "%.3g\n",
              attached ? 1 : 0, use_layout ? 1 : 0, c0, c1, at_once ? 1 : 0, inc.changed_in_contact,
              inc.worst_t3, ref.worst_t3, inc.worst_actual_neg, diff / scale);
          CHECK(inc.changed_in_contact > 0);
          CHECK(inc.worst_t3 < 1e-13);
          CHECK(ref.worst_t3 < 1e-13);
          CHECK(diff <= 1e-12 * scale);
        }
      }
    }
  }
}
