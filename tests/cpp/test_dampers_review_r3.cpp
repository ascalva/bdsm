// ADR-0002 step A3 (dampers): review round 3's probes, kept in the suite because they catch
// mutants the main tests missed.
// Verification probes for ADR-0002 step A3 (bdd7ca2): what the suite
// does not exercise.
//   1. A layout run's unaudited step (the fused 2-port kernel for a string whose only interior
//      port is its damper, the two-pass 3-port form for hammer + damper) against the per-bank
//      path, bit for bit, while the commit hook engages and lifts the dashpots (RunSlot::engaged
//      going 0 -> k -> 0). The suite compares runs only with fixed c and only audited
//      (test_dampers [elimination]); MiniPiano and the block-size test use per-bank strings.
//   2. The solver's prediction (phi + Yc e) right after an engagement change, with a
//      spring-damper junction and with a Hunt-Crossley contact in compression on the damped
//      string's hammer port: the junction factor and the contact Schur blocks must follow the new
//      G' and Y'. T3 alone cannot see a stale block (the audit measures the actual motion).
//   3. The last two cases failed on the merged A3 code (fixed in the cost follow-up):
//      update_string_impedances staged a string's pre-hook Z as a value over a pending damper hook
//      (T3 broke at the update), and DamperDriver skipped every later frame with the engagement of
//      a staged change that Cluster::prepare() had dropped.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/denormal.hpp"

#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;

struct Key {
  bdsm::StringPhysics sp;
  bdsm::DamperKeySpec dk;
  double c_full = 0.0;
};
Key key(int note, int max_modes) {
  Key k;
  k.sp = bdsm::default_piano_key(note, kFs).strings[0];
  k.sp.max_modes = max_modes;
  k.dk = bdsm::default_piano_damper(note);
  k.c_full = bdsm::damper_c_for_t60(k.sp, k.dk.position, k.dk.width_m, k.dk.t60_s);
  return k;
}

void board_fill(bdsm::ModalBank<double>& b, int seed) {
  std::mt19937 rng(static_cast<unsigned>(seed));
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  for (int n = 0; n < b.modes(); ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(60.0 + 37.0 * n, 3.0 + 0.1 * n, 0.05 + 0.01 * n, kFs, c) ==
            bdsm::Status::ok);
    b.set_mode(n, c);
    for (int p = 0; p < b.ports(); ++p) b.set_weight(p, n, u(rng));
  }
  b.prepare();
}

enum class Link { none, spring, contact };

/// Strings 0..1: hammer + damper ports (3 bank ports), strings 2..3: the damper port only (2 bank
/// ports, the fused kernel in a run), each on its own board row; a hammer bank on each 3-port
/// string's hammer port through `link`. use_layout: the strings are carved from one StringLayout
/// in cluster order (two runs), else from their own arenas. The commit hook sets c = target[s].
struct Rig {
  static constexpr int kS = 4;
  static constexpr int kNotes[kS] = {43, 55, 48, 60};
  std::vector<Key> keys;
  std::unique_ptr<bdsmtest::OwnedBank<double>> board;
  std::vector<std::unique_ptr<bdsmtest::OwnedBank<double>>> hammers;
  std::unique_ptr<bdsm::HeapArena> sarena;
  bdsm::StringLayout<double> layout;
  std::vector<std::unique_ptr<bdsm::CBString<double>>> lstr;
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> ostr;
  std::unique_ptr<bdsmtest::OwnedCluster<double>> oc;
  double target[kS] = {};

  Rig(bool use_layout, Link link) {
    board = std::make_unique<bdsmtest::OwnedBank<double>>(8, kS, kFs);
    board_fill(board->bank, 3);
    int modes_total = 0;
    for (const int n : kNotes) {
      keys.push_back(key(n, 24));
      modes_total += bdsm::string_mode_count(keys.back().sp, kFs);
    }
    if (use_layout) {
      const bdsm::StringLayout<double>::Capacity lc{kS, modes_total, 3};
      sarena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<double>::required_bytes(lc));
      REQUIRE(layout.init(*sarena, lc) == bdsm::Status::ok);
    }
    const int nl = link == Link::none ? 0 : 2;
    bdsm::Cluster<double>::Capacity cap{.banks = 1 + nl,
                                        .strings = kS,
                                        .ports = 2 * nl,
                                        .junctions = link == Link::spring ? nl : 0,
                                        .contacts = link == Link::contact ? nl : 0,
                                        .terms = 2 * nl,
                                        .host_ports = kS};
    oc = std::make_unique<bdsmtest::OwnedCluster<double>>(cap, kFs);
    bdsm::Cluster<double>& c = oc->cluster;
    REQUIRE(c.add_bank(&board->bank) == 0);
    for (int s = 0; s < kS; ++s) {
      const Key& k = keys[static_cast<std::size_t>(s)];
      const int modes = bdsm::string_mode_count(k.sp, kFs);
      const bool hammer = s < 2;
      const int interior = hammer ? 2 : 1;
      bdsm::CBString<double>* str = nullptr;
      if (use_layout) {
        lstr.push_back(std::make_unique<bdsm::CBString<double>>());
        str = lstr.back().get();
        REQUIRE(str->init(layout, modes, interior, kFs) == bdsm::Status::ok);
      } else {
        ostr.push_back(std::make_unique<bdsmtest::OwnedString<double>>(modes, interior, kFs));
        str = &ostr.back()->str;
      }
      const double pos[2] = {hammer ? 0.125 : k.dk.position, k.dk.position};
      REQUIRE(bdsm::configure_cb_string(*str, k.sp,
                                        std::span<const double>(pos, static_cast<std::size_t>(interior))) ==
              bdsm::Status::ok);
      REQUIRE(bdsm::configure_damper(*str, k.sp, interior - 1, k.dk, k.c_full) == bdsm::Status::ok);
      target[s] = k.c_full;
      // Strings 1-3 are prepared with their dampers lifted (a key held, or the pedal down, when
      // the cluster is prepared again), so the second run starts with no engaged dashpot.
      if (s > 0) {
        REQUIRE(str->set_dashpot(0.0) == bdsm::Status::ok);
        target[s] = 0.0;
      }
      REQUIRE(c.add_string(str, 0, s, s % 2 == 0 ? 1.0 : 0.7) == s);
    }
    for (int s = 0; s < nl; ++s) {
      hammers.push_back(std::make_unique<bdsmtest::OwnedBank<double>>(1, 1, kFs));
      bdsm::ModeCoeffs hc;
      REQUIRE(bdsm::design_rigid_body(0.009, kFs, hc) == bdsm::Status::ok);
      hammers.back()->bank.set_mode(0, hc);
      hammers.back()->bank.set_weight(0, 0, 1.0);
      hammers.back()->bank.prepare();
      const int hb = c.add_bank(&hammers.back()->bank);
      const bdsm::Term row[2] = {{c.bank_port(hb, 0), 1.0}, {c.string_port(s, 0), -1.0}};
      if (link == Link::spring)
        REQUIRE(c.add_spring_damper(row, 4.0e4, 1.5) == s);
      else
        REQUIRE(c.add_contact(row, bdsm::default_piano_key(kNotes[s], kFs).hammer.felt_law()) == s);
    }
    REQUIRE(c.prepare() == bdsm::Status::ok);
    REQUIRE(c.string_runs() == (use_layout ? 2 : 0));
    c.set_string_commit_hook(&Rig::hook, this);
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    for (int n = 0; n < board->bank.modes(); ++n) board->bank.set_state(n, 1e-6 * u(rng), 0.02 * u(rng));
    for (int s = 0; s < kS; ++s)
      for (int n = 0; n < str(s).bank().modes(); ++n)
        str(s).bank().set_state(n, 5e-6 * u(rng), 0.05 * u(rng));
    c.sync_boundaries();
    for (int s = 0; s < nl; ++s) {
      if (link == Link::contact) {
        c.set_contact_compression(s, -2e-5);
        hammers[static_cast<std::size_t>(s)]->bank.set_state(0, 0.0, 3.0);  // toward the string
      } else {
        hammers[static_cast<std::size_t>(s)]->bank.set_state(0, 0.0, 0.5 * u(rng));
      }
    }
  }
  bdsm::Cluster<double>& cl() { return oc->cluster; }
  bdsm::CBString<double>& str(int s) {
    return lstr.empty() ? ostr[static_cast<std::size_t>(s)]->str : *lstr[static_cast<std::size_t>(s)];
  }
  static void hook(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<Rig*>(ctx);
    (void)self->str(s).set_dashpot(self->target[s]);
  }
  /// The engagement script: at step k, which strings change c (and to what), staged for the next
  /// tick; some steps apply at once (an event sample).
  void script(int k) {
    const int phase = k / 96;
    if (k % 96 != 5) return;
    for (int s = 0; s < kS; ++s) {
      const double e = ((phase + s) % 3 == 0) ? 0.0 : ((phase + s) % 3 == 1 ? 1.0 : 0.37);
      target[s] = e * keys[static_cast<std::size_t>(s)].c_full;
      REQUIRE(cl().stage_string_update(s) == bdsm::Status::ok);
    }
    if (phase % 2 == 1) REQUIRE(cl().apply_host_updates() == bdsm::Status::ok);  // at once
  }
};

}  // namespace

TEST_CASE("Dampers review: a layout run's unaudited step equals the per-bank path across engagement changes",
          "[dampers][A3][probe][layout]") {
  bdsm::DenormalGuard guard;
  for (const Link link : {Link::none, Link::spring}) {
    Rig a(true, link), b(false, link);
    int mismatches = 0, first = -1;
    double worst = 0.0;
    int engaged_runs_seen = 0;
    for (int k = 0; k < 1500; ++k) {
      a.script(k);
      b.script(k);
      const double e = 0.3 * std::sin(0.01 * k);
      if (link != Link::none) {
        a.cl().external_string_effort(0, 0, e);
        b.cl().external_string_effort(0, 0, e);
      }
      a.cl().step<false>();
      b.cl().step<false>();
      for (int s = 0; s < Rig::kS; ++s) {
        engaged_runs_seen += a.str(s).dashpot_engaged() ? 1 : 0;
        for (int n = 0; n < a.str(s).bank().modes(); ++n) {
          const double dv = std::fabs(a.str(s).bank().velocity(n) - b.str(s).bank().velocity(n));
          const double dq = std::fabs(a.str(s).bank().position(n) - b.str(s).bank().position(n));
          if (dv != 0.0 || dq != 0.0) {
            ++mismatches;
            if (first < 0) first = k;
            worst = std::max(worst, dv / (std::fabs(b.str(s).bank().velocity(n)) + 1e-12));
          }
        }
      }
    }
    std::printf(
        "[probe layout] link %d: %d mode mismatches (first at step %d, worst rel %.3g); engaged-string-steps "
        "%d\n",
        static_cast<int>(link), mismatches, first, worst, engaged_runs_seen);
    CHECK(engaged_runs_seen > 0);
    CHECK(mismatches == 0);
  }
}

TEST_CASE(
    "Dampers review: the service's incremental refresh after engagement changes equals a full prepare()",
    "[dampers][A3][probe][refresh]") {
  // A: the commit hook through the host update service (at the tick, or at once). B: the same c
  // set directly on the strings and the whole cluster re-prepared at the same sample (every host
  // block, the junction factor and the contact matrices built from scratch). A stale junction
  // factor or contact block in A shows as a difference; T3 alone would not see it.
  bdsm::DenormalGuard guard;
  for (const bool use_layout : {false, true}) {
    for (const Link link : {Link::spring, Link::contact}) {
      Rig a(use_layout, link), b(use_layout, link);
      b.cl().set_string_commit_hook(nullptr, nullptr);
      double worst = 0.0, worst_pred = 0.0, worst_t3 = 0.0, prev_gross = 0.0, min_diss = 0.0;
      int contact_steps = 0, updates_in_contact = 0, updates = 0;
      for (int k = 0; k < 1500; ++k) {
        a.script(k);  // stages, or applies at once on odd phases
        const bool applied_now = k % 96 == 5 && (k / 96) % 2 == 1;
        const bool tick = a.cl().sample_time() % bdsm::kControlPeriod == 0 && a.cl().staged_strings() > 0;
        if (applied_now || tick) {  // B takes the same c at the same sample, by a full prepare()
          ++updates;
          const bool in_contact = link == Link::contact && (a.cl().contact_state(0).force > 0.0 ||
                                                            a.cl().contact_state(1).force > 0.0);
          if (in_contact) ++updates_in_contact;
          for (int s = 0; s < Rig::kS; ++s) REQUIRE(b.str(s).set_dashpot(a.target[s]) == bdsm::Status::ok);
          REQUIRE(b.cl().prepare() == bdsm::Status::ok);
        }
        if (link == Link::spring) {
          a.cl().external_string_effort(0, 0, 0.3 * std::sin(0.01 * k));
          b.cl().external_string_effort(0, 0, 0.3 * std::sin(0.01 * k));
        }
        const double e0 = a.cl().energy();
        a.cl().step<true>();
        b.cl().step<true>();
        const double e1 = a.cl().energy();
        const bdsm::ClusterAudit& au = a.cl().last_audit();
        worst_pred = std::max(worst_pred, au.prediction_error);
        const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
        worst_t3 = std::max(worst_t3, std::fabs(err) / std::max({e0, e1, au.gross_work, prev_gross, 1e-30}));
        prev_gross = au.gross_work;
        min_diss = std::min(min_diss, au.damper_dissipated);
        if (link == Link::contact && a.cl().contact_state(0).force > 0.0) ++contact_steps;
        for (int s = 0; s < Rig::kS; ++s) {
          double sv = 1e-9;
          for (int n = 0; n < b.str(s).bank().modes(); ++n)
            sv = std::max(sv, std::fabs(b.str(s).bank().velocity(n)));
          for (int n = 0; n < b.str(s).bank().modes(); ++n)
            worst =
                std::max(worst, std::fabs(a.str(s).bank().velocity(n) - b.str(s).bank().velocity(n)) / sv);
        }
        if (link == Link::contact && k % 200 == 199) {  // throw again, both
          for (Rig* r : {&a, &b})
            for (int s = 0; s < 2; ++s) {
              r->cl().set_contact_compression(s, -2e-5);
              r->hammers[static_cast<std::size_t>(s)]->bank.set_state(0, 0.0, 3.0);
            }
        }
      }
      std::printf(
          "[probe refresh] layout %d link %d: service vs full prepare %.3g (relative); prediction %.3g; T3 "
          "%.3g; "
          "%d updates, %d in contact; %d contact steps\n",
          use_layout ? 1 : 0, static_cast<int>(link), worst, worst_pred, worst_t3, updates,
          updates_in_contact, contact_steps);
      CHECK(worst < 1e-9);
      // Rounding, taken relative to a port's own flow, which passes near zero while the felts push. So the
      // largest ratio of a run hangs on how near it comes, which differs from one machine to the
      // next: 1.5e-13 on an Apple M2 and 1.4e-11 with gcc on x86-64 for the same strings (2026-12-24). An
      // outdated factor shows in the check above.
      CHECK(worst_pred < 1e-9);
      CHECK(worst_t3 < 1e-13);
      CHECK(min_diss >= 0.0);
      if (link == Link::contact) CHECK(updates_in_contact > 0);
    }
  }
}

TEST_CASE("Dampers review: the placeholder table and damper_c_for_t60's contract are pinned",
          "[dampers][A3][probe][table]") {
  // The suite computes every expected c and T60 with these same functions, so a change of the
  // table or of the c formula passes it. ADR-0002 Q3, as amended on 2026-12-23: position 0.12-0.14 L, a felt
  // of 60 mm on the wound strings, to E2, and 48 to 34 mm above, T60 0.5 s at A0 to 0.1 s at F6 (geometric,
  // dampers.hpp), no damper from F#6 (B14).
  const bdsm::DamperKeySpec a0 = bdsm::default_piano_damper(21), f6 = bdsm::default_piano_damper(89);
  CHECK(a0.has_damper);
  CHECK(f6.has_damper);
  CHECK_FALSE(bdsm::default_piano_damper(90).has_damper);
  CHECK_FALSE(bdsm::default_piano_damper(108).has_damper);
  CHECK(std::fabs(a0.position - 0.12) < 1e-15);
  CHECK(std::fabs(f6.position - 0.14) < 1e-15);
  CHECK(a0.width_m == 0.060);
  CHECK(bdsm::default_piano_damper(40).width_m == 0.060);
  CHECK(bdsm::default_piano_damper(41).width_m == 0.048);
  CHECK(std::fabs(bdsm::default_piano_damper(65).width_m - 0.041) < 1e-15);
  CHECK(std::fabs(f6.width_m - 0.034) < 1e-15);
  CHECK(std::fabs(a0.t60_s - 0.5) < 1e-15);
  CHECK(std::fabs(f6.t60_s - 0.1) < 1e-15);
  const bdsm::DamperKeySpec c3 = bdsm::default_piano_damper(48);
  CHECK(std::fabs(c3.t60_s - 0.5 * std::pow(0.2, 27.0 / 68.0)) < 1e-15);
  CHECK(std::fabs(c3.position - (0.12 + 0.02 * 27.0 / 68.0)) < 1e-15);
  // damper_c_for_t60: partial 1's per-mode decay sigma_1 + c w_1^2 / (2 m) equals ln(1000) / T60.
  for (int note = 21; note <= 89; ++note) {
    const bdsm::StringPhysics sp = bdsm::default_piano_key(note, kFs).strings[0];
    const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(note);
    const double c = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
    const bdsm::StringPartial p = bdsm::string_partial(sp, 1);
    const double w1 = bdsm::span_rms_weight(p.wave, p.phase, dk.position, 0.5 * dk.width_m / sp.length_m);
    const double rate = p.decay_per_s + c * w1 * w1 / (2.0 * p.mass_kg);
    INFO("note " << note);
    CHECK(std::fabs(rate * dk.t60_s / std::log(1000.0) - 1.0) < 1e-12);
  }
}

TEST_CASE("Dampers review: CBString's own step (hybrid_free + apply) runs the dashpot as the cluster does",
          "[dampers][A3][probe][standalone]") {
  // The suite steps dashpots only through a Cluster (string_reaction_step + apply_modes);
  // CBString::apply's own dashpot branch is never run.
  const Key k = key(48, 24);
  const int modes = bdsm::string_mode_count(k.sp, kFs);
  bdsmtest::OwnedString<double> a(modes, 2, kFs), b(modes, 2, kFs);
  const double pos[2] = {0.125, k.dk.position};
  for (bdsm::CBString<double>* s : {&a.str, &b.str}) {
    REQUIRE(bdsm::configure_cb_string(*s, k.sp, pos) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_damper(*s, k.sp, 1, k.dk, k.c_full) == bdsm::Status::ok);
  }
  bdsmtest::OwnedCluster<double> oc(
      bdsm::Cluster<double>::Capacity{.banks = 1, .strings = 1, .ports = 1, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_string(&b.str) == 0);
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  std::mt19937 rng(4);
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  for (int n = 0; n < modes; ++n) {
    const double q = 1e-5 * u(rng), v = 0.05 * u(rng);
    a.str.bank().set_state(n, q, v);
    b.str.bank().set_state(n, q, v);
  }
  int diff = 0;
  for (int step = 0; step < 400; ++step) {
    const double e = 0.2 * std::sin(0.05 * step);
    const double ext[3] = {e, 0.0, 0.0};
    a.str.bank().free_pass(ext);
    a.str.hybrid_free();
    a.str.apply(nullptr, 0.0);  // fixed end: no host, delta = 0
    oc.cluster.external_string_effort(0, 0, e);
    oc.cluster.step();
    for (int n = 0; n < modes; ++n)
      if (a.str.bank().velocity(n) != b.str.bank().velocity(n)) ++diff;
  }
  CHECK(diff == 0);
}

TEST_CASE(
    "Dampers review: set_span_port puts psi at the span's centre; add_string takes the damper's engagement",
    "[dampers][A3][probe][config]") {
  const Key k = key(60, 16);
  bdsmtest::OwnedString<double> os(bdsm::string_mode_count(k.sp, kFs), 2, kFs);
  const double pos[2] = {0.125, 0.3};  // port 1 first configured elsewhere
  REQUIRE(bdsm::configure_cb_string(os.str, k.sp, pos) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_damper(os.str, k.sp, 1, k.dk, k.c_full) == bdsm::Status::ok);
  CHECK(os.str.psi(1) == k.dk.position);
  // A damper whose engagement was set before its string was added.
  bdsmtest::OwnedCluster<double> oc(
      bdsm::Cluster<double>::Capacity{.banks = 1, .strings = 1, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_string(&os.str) == 0);
  bdsm::HeapArena arena(bdsm::DamperDriver<double>::required_bytes(1, 1));
  bdsm::DamperDriver<double> drv;
  REQUIRE(drv.init(arena, oc.cluster, 1, 1) == bdsm::Status::ok);
  REQUIRE(drv.set_engagement(0, 0.25) == 0);
  REQUIRE(drv.add_string(0, 0, &os.str, k.c_full) == bdsm::Status::ok);
  CHECK(os.str.dashpot() == 0.25 * k.c_full);
}

TEST_CASE(
    "Dampers review: over 32 staged strings, one with hook and value: every hook runs once, the value "
    "decides its Z",
    "[dampers][A3][probe][staging]") {
  // order_staged reads the marks in string order above kSortedStaging (32): kStagedBoth must be
  // read too. The suite stages at most two strings.
  constexpr int kN = 40;
  const Key k = key(72, 8);
  const int modes = bdsm::string_mode_count(k.sp, kFs);
  bdsmtest::OwnedBank<double> board(6, 2, kFs);
  board_fill(board.bank, 5);
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strs;
  bdsmtest::OwnedCluster<double> oc(
      bdsm::Cluster<double>::Capacity{.banks = 1, .strings = kN, .host_ports = 2}, kFs);
  REQUIRE(oc.cluster.add_bank(&board.bank) == 0);
  const double pos[2] = {0.125, k.dk.position};
  for (int s = 0; s < kN; ++s) {
    strs.push_back(std::make_unique<bdsmtest::OwnedString<double>>(modes, 2, kFs));
    REQUIRE(bdsm::configure_cb_string(strs.back()->str, k.sp, pos) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_damper(strs.back()->str, k.sp, 1, k.dk, k.c_full) == bdsm::Status::ok);
    REQUIRE(oc.cluster.add_string(&strs.back()->str, 0, s % 2) == s);
  }
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  struct Ctx {
    std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>>* strs;
    int calls[kN] = {};
  } ctx{&strs};
  oc.cluster.set_string_commit_hook(
      [](void* p, int s) noexcept BDSM_NONBLOCKING {
        auto* c = static_cast<Ctx*>(p);
        (void)(*c->strs)[static_cast<std::size_t>(s)]->str.set_dashpot(0.0);
        ++c->calls[s];
      },
      &ctx);
  const double z_value = 1.01 * strs[7]->str.Z();
  for (int s = kN - 1; s >= 0; --s) REQUIRE(oc.cluster.stage_string_update(s) == bdsm::Status::ok);
  REQUIRE(oc.cluster.set_string_impedance(7, z_value) == bdsm::Status::ok);  // hook, then value
  REQUIRE(oc.cluster.apply_host_updates() == bdsm::Status::ok);
  int wrong = 0;
  for (int s = 0; s < kN; ++s) wrong += ctx.calls[s] == 1 ? 0 : 1;
  CHECK(wrong == 0);
  CHECK(strs[7]->str.dashpot() == 0.0);
  CHECK(strs[7]->str.Z() == z_value);
  CHECK(oc.cluster.staged_strings() == 0);
}

TEST_CASE(
    "Dampers review: a damper hook staged before update_string_impedances keeps T3 (the hook-then-value "
    "rule)",
    "[dampers][A3][probe][compat]") {
  // update_string_impedances stages each listed string's current Z as a value and applies every
  // staged change. Under A3's rule a value staged after a hook replaces the Z the hook left, so a
  // pending damper hook for the same string ends with the pre-hook Z beside the post-hook G' and Y'.
  bdsm::DenormalGuard guard;
  for (const int note : {21, 36, 48}) {
    for (const bool compat : {false, true}) {
      const Key k = key(note, 24);
      const int modes = bdsm::string_mode_count(k.sp, kFs);
      bdsmtest::OwnedBank<double> board(6, 1, kFs);
      board_fill(board.bank, 2);
      bdsmtest::OwnedString<double> os(modes, 2, kFs);
      const double pos[2] = {0.125, k.dk.position};
      REQUIRE(bdsm::configure_cb_string(os.str, k.sp, pos) == bdsm::Status::ok);
      REQUIRE(bdsm::configure_damper(os.str, k.sp, 1, k.dk, k.c_full) == bdsm::Status::ok);
      bdsmtest::OwnedCluster<double> oc(
          bdsm::Cluster<double>::Capacity{.banks = 1, .strings = 1, .host_ports = 1}, kFs);
      REQUIRE(oc.cluster.add_bank(&board.bank) == 0);
      REQUIRE(oc.cluster.add_string(&os.str, 0, 0) == 0);
      REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
      oc.cluster.set_string_commit_hook(
          [](void* p, int) noexcept BDSM_NONBLOCKING {
            (void)static_cast<bdsm::CBString<double>*>(p)->set_dashpot(0.0);
          },
          &os.str);
      std::mt19937 rng(9);
      std::uniform_real_distribution<double> u(-1.0, 1.0);
      for (int n = 0; n < board.bank.modes(); ++n) board.bank.set_state(n, 1e-6 * u(rng), 0.02 * u(rng));
      for (int n = 0; n < modes; ++n) os.str.bank().set_state(n, 5e-6 * u(rng), 0.05 * u(rng));
      oc.cluster.sync_boundaries();
      double worst = 0.0, prev_gross = 0.0, z_hook = 0.0;
      for (int step = 0; step < 300; ++step) {
        if (step == 40) {  // a pedal frame stages the lift; then the compat path at the same sample
          REQUIRE(oc.cluster.stage_string_update(0) == bdsm::Status::ok);
          if (compat) {
            const int list[1] = {0};
            REQUIRE(oc.cluster.update_string_impedances(list) == bdsm::Status::ok);
          } else {
            REQUIRE(oc.cluster.apply_host_updates() == bdsm::Status::ok);
          }
          z_hook = os.str.Z();
        }
        const double e0 = oc.cluster.energy();
        oc.cluster.step<true>();
        const double e1 = oc.cluster.energy();
        const bdsm::ClusterAudit& au = oc.cluster.last_audit();
        const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
        worst = std::max(worst, std::fabs(err) / std::max({e0, e1, au.gross_work, prev_gross, 1e-30}));
        prev_gross = au.gross_work;
      }
      // The string's own Z for c = 0, for comparison with the Z the update left.
      bdsmtest::OwnedString<double> ref(modes, 2, kFs);
      REQUIRE(bdsm::configure_cb_string(ref.str, k.sp, pos) == bdsm::Status::ok);
      REQUIRE(bdsm::configure_damper(ref.str, k.sp, 1, k.dk, 0.0) == bdsm::Status::ok);
      std::printf(
          "[probe compat] note %d, %s: c after %.3g, Z left %.9g, own Z at c=0 %.9g (rel %.2g), T3 %.3g\n",
          note, compat ? "hook + update_string_impedances" : "hook alone", os.str.dashpot(), z_hook,
          ref.str.Z(), std::fabs(z_hook / ref.str.Z() - 1.0), worst);
      CHECK(os.str.dashpot() == 0.0);
      CHECK(worst < 1e-13);
    }
  }
}

TEST_CASE("Dampers review: the driver re-stages a damper whose staged change was dropped by prepare()",
          "[dampers][A3][probe][driver]") {
  // Cluster::prepare() drops every staged change (clear_staged), hooks included. DamperDriver::
  // set_engagement returns early when a frame repeats the damper's engagement (e ==
  // engagement_[d]), even if its strings never took it (applied_ != target_).
  const Key k = key(48, 16);
  bdsmtest::OwnedString<double> os(bdsm::string_mode_count(k.sp, kFs), 2, kFs);
  const double pos[2] = {0.125, k.dk.position};
  REQUIRE(bdsm::configure_cb_string(os.str, k.sp, pos) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_damper(os.str, k.sp, 1, k.dk, k.c_full) == bdsm::Status::ok);
  bdsmtest::OwnedCluster<double> oc(
      bdsm::Cluster<double>::Capacity{.banks = 1, .strings = 1, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_string(&os.str) == 0);
  bdsm::HeapArena arena(bdsm::DamperDriver<double>::required_bytes(1, 1));
  bdsm::DamperDriver<double> drv;
  REQUIRE(drv.init(arena, oc.cluster, 1, 1) == bdsm::Status::ok);
  REQUIRE(drv.add_string(0, 0, &os.str, k.c_full) == bdsm::Status::ok);
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  drv.attach();
  REQUIRE(drv.set_engagement(0, 0.0) == 1);           // a frame lifts the damper: staged for the tick
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);  // e.g. a re-prepare before the tick
  for (int n = 0; n < 4 * bdsm::kControlPeriod; ++n) {
    if (n % bdsm::kControlPeriod == 0) (void)drv.set_engagement(0, 0.0);  // the next frames repeat it
    oc.cluster.step();
  }
  std::printf("[probe driver] engagement %.2f, applied c %.4g, string c %.4g (c_full %.4g)\n",
              drv.engagement(0), drv.applied(0), os.str.dashpot(), k.c_full);
  CHECK(os.str.dashpot() == 0.0);
}

TEST_CASE(
    "Dampers review: update_string_impedances after a hook and a value takes the string's Z after its hook",
    "[dampers][A3][probe][compat]") {
  // The last request decides Z: here update_string_impedances, which asks for the string's own Z. With
  // a hook pending that is the Z the hook's constants give, not the value staged in between and not
  // the Z from before the hook. Without a hook pending it stages the current Z, as before.
  const Key k = key(48, 16);
  const int modes = bdsm::string_mode_count(k.sp, kFs);
  bdsmtest::OwnedBank<double> board(6, 1, kFs);
  board_fill(board.bank, 2);
  bdsmtest::OwnedString<double> os(modes, 2, kFs);
  const double pos[2] = {0.125, k.dk.position};
  REQUIRE(bdsm::configure_cb_string(os.str, k.sp, pos) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_damper(os.str, k.sp, 1, k.dk, k.c_full) == bdsm::Status::ok);
  bdsmtest::OwnedCluster<double> oc(
      bdsm::Cluster<double>::Capacity{.banks = 1, .strings = 1, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_bank(&board.bank) == 0);
  REQUIRE(oc.cluster.add_string(&os.str, 0, 0) == 0);
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  struct Ctx {
    bdsm::CBString<double>* s;
    int calls = 0;
  } ctx{&os.str};
  oc.cluster.set_string_commit_hook(
      [](void* p, int) noexcept BDSM_NONBLOCKING {
        auto* c = static_cast<Ctx*>(p);
        (void)c->s->set_dashpot(0.0);
        ++c->calls;
      },
      &ctx);
  const double z_engaged = os.str.Z();
  REQUIRE(oc.cluster.stage_string_update(0) == bdsm::Status::ok);
  REQUIRE(oc.cluster.set_string_impedance(0, 1.5 * z_engaged) == bdsm::Status::ok);  // hook, then a value
  const int list[1] = {0};
  REQUIRE(oc.cluster.update_string_impedances(list) == bdsm::Status::ok);
  bdsmtest::OwnedString<double> ref(modes, 2, kFs);
  REQUIRE(bdsm::configure_cb_string(ref.str, k.sp, pos) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_damper(ref.str, k.sp, 1, k.dk, 0.0) == bdsm::Status::ok);
  CHECK(ctx.calls == 1);
  CHECK(os.str.dashpot() == 0.0);
  CHECK(os.str.Z() == ref.str.Z());
  CHECK(os.str.Z() != z_engaged);
  CHECK(oc.cluster.staged_strings() == 0);
  // No hook pending: a value staged before is replaced by the string's current Z.
  REQUIRE(oc.cluster.set_string_impedance(0, 2.0 * ref.str.Z()) == bdsm::Status::ok);
  REQUIRE(oc.cluster.update_string_impedances(list) == bdsm::Status::ok);
  CHECK(ctx.calls == 1);
  CHECK(os.str.Z() == ref.str.Z());
}

TEST_CASE("Dampers review: the driver re-stages a damper whose staging the unprepared cluster refused",
          "[dampers][A3][probe][driver]") {
  const Key k = key(48, 16);
  bdsmtest::OwnedString<double> os(bdsm::string_mode_count(k.sp, kFs), 2, kFs);
  const double pos[2] = {0.125, k.dk.position};
  REQUIRE(bdsm::configure_cb_string(os.str, k.sp, pos) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_damper(os.str, k.sp, 1, k.dk, k.c_full) == bdsm::Status::ok);
  bdsmtest::OwnedCluster<double> oc(
      bdsm::Cluster<double>::Capacity{.banks = 1, .strings = 1, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_string(&os.str) == 0);
  bdsm::HeapArena arena(bdsm::DamperDriver<double>::required_bytes(1, 1));
  bdsm::DamperDriver<double> drv;
  REQUIRE(drv.init(arena, oc.cluster, 1, 1) == bdsm::Status::ok);
  REQUIRE(drv.add_string(0, 0, &os.str, k.c_full) == bdsm::Status::ok);
  drv.attach();
  CHECK(drv.set_engagement(0, 0.0) == 0);  // not prepared: stage_string_update refuses (not_ready)
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  CHECK(drv.set_engagement(0, 0.0) == 1);  // the same engagement again: staged now
  for (int n = 0; n < 2 * bdsm::kControlPeriod; ++n) {
    if (n % bdsm::kControlPeriod == 0) (void)drv.set_engagement(0, 0.0);
    oc.cluster.step();
  }
  CHECK(os.str.dashpot() == 0.0);
  CHECK(drv.applied(0) == 0.0);
  CHECK(drv.set_engagement(0, 0.0) == 0);  // settled: an equal frame stages nothing
  CHECK(oc.cluster.staged_strings() == 0);
}
