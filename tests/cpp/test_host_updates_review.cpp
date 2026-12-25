// Review checks of the host update service (ADR-0002 step A2), from its second adversarial
// round: they catch mutants the main suite missed (Woodbury's pivot check, an unattached
// string's commit, a contact coupled to a changed block through a junction) and exercise
// extreme toggles, a whole-keyboard hook event, a failed update and damper moves in contact.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;
using Cl = bdsm::Cluster<double>;
using Method = bdsm::HostUpdateMethod;

void fill_board(bdsm::ModalBank<double>& b, int seed) {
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

bdsm::StringPhysics phys_of(int i, int max_modes) {
  bdsm::StringPhysics sp;
  sp.length_m = 1.1 - 0.01 * i;
  sp.core_diameter_m = 1.0e-3;
  sp.max_modes = max_modes;
  sp.tension_n = bdsm::string_tension_for_f0(sp, 65.0 * std::pow(2.0, i / 16.0));
  return sp;
}

// Hooks: a strike-point move (G and Y0 only) and a loss damper (Z, G, Y0), per string.
struct Hooks {
  std::vector<bdsm::CBString<double>*> str;
  std::vector<std::vector<double>> w;  // strike weights
  std::vector<double> x;
  std::vector<std::vector<bdsm::ModeCoeffs>> free, damped;
  std::vector<int> target;  // damper state
  std::vector<int> mode;    // 0: strike move, 1: damper, 2: invalid boundary (Z < 0)
  std::vector<double> mbb0;
  int commits = 0;
  void add(bdsm::CBString<double>& s, const bdsm::StringPhysics& sp) {
    str.push_back(&s);
    w.emplace_back(static_cast<std::size_t>(s.bank().modes()), 0.0);
    x.push_back(0.12);
    const double m = 0.5 * bdsm::string_mu(sp) * sp.length_m;
    std::vector<bdsm::ModeCoeffs> f, d;
    for (int k = 0; k < s.bank().modes(); ++k) {
      const int n = k + 1;
      bdsm::ModeCoeffs c0, c1;
      REQUIRE(bdsm::design_resonant_mode(bdsm::string_mode_freq(sp, n), bdsm::string_mode_decay(sp, n), m,
                                         kFs, c0) == bdsm::Status::ok);
      const double sn = std::sin(n * std::numbers::pi * 0.13);
      REQUIRE(bdsm::design_bilinear_mode(c0.mass, c0.damping + 2.0 * c0.mass * 60.0 * sn * sn, c0.stiffness,
                                         kFs, c1) == bdsm::Status::ok);
      f.push_back(c0);
      d.push_back(c1);
    }
    free.push_back(f);
    damped.push_back(d);
    target.push_back(0);
    mode.push_back(1);
    mbb0.push_back(s.boundary_mass());
  }
  void set_strike(int s, double xn) {
    const auto i = static_cast<std::size_t>(s);
    for (std::size_t k = 0; k < w[i].size(); ++k)
      w[i][k] = std::sin(static_cast<double>(k + 1) * std::numbers::pi * xn);
    x[i] = xn;
    mode[i] = 0;
  }
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<Hooks*>(ctx);
    const auto i = static_cast<std::size_t>(s);
    bdsm::CBString<double>& st = *self->str.data()[i];
    const int md = self->mode.data()[i];
    if (md == 0) {
      const double* wi = self->w.data()[i].data();
      for (int k = 0; k < st.bank().modes(); ++k) st.bank().set_weight(0, k, wi[k]);
      st.set_psi(0, self->x.data()[i]);
    } else if (md == 1) {
      const bdsm::ModeCoeffs* c =
          self->target.data()[i] != 0 ? self->damped.data()[i].data() : self->free.data()[i].data();
      for (int k = 0; k < st.bank().modes(); ++k) st.bank().set_mode(k, c[k]);
    } else {
      st.set_boundary(1e-9 * self->mbb0.data()[i], st.boundary_stiffness());  // M_bb far below Y_bb / T
    }
    (void)st.prepare();
    ++self->commits;
  }
};

double audited(Cl& c, double& prev_gross) {
  const double e0 = c.energy();
  c.step<true>();
  const double e1 = c.energy();
  const bdsm::ClusterAudit& au = c.last_audit();
  const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
  const double denom =
      std::max({e0, e1, std::fabs(au.ext_work) + au.dissipated, au.gross_work, prev_gross, 1e-30});
  prev_gross = au.gross_work;
  return std::fabs(err) / denom;
}

double my_rel(const Cl& c, const std::vector<double>& ref) {
  const int n = c.host_ports();
  double d = 0.0, s = 0.0;
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) {
      const double r = ref[static_cast<std::size_t>(i * n + j)];
      d = std::max(d, std::fabs(c.host_MY(i, j) - r));
      s = std::max(s, std::fabs(r));
    }
  return d / s;
}
std::vector<double> my_copy(const Cl& c) {
  const int n = c.host_ports();
  std::vector<double> m(static_cast<std::size_t>(n * n));
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) m[static_cast<std::size_t>(i * n + j)] = c.host_MY(i, j);
  return m;
}

bool same_state(const bdsm::ContactState& x, const bdsm::ContactState& y) {
  return x.force == y.force && x.compression == y.compression && x.rate == y.rate &&
         x.iterations == y.iterations && x.active == y.active && x.converged == y.converged &&
         x.start_compression == y.start_compression && x.free_increment == y.free_increment &&
         x.half_T_b == y.half_T_b && x.warm_start == y.warm_start;
}

// A flexible rig: board host (H rows, S attached strings, string i on row i % H), optionally
// U unattached strings after them, a plate joined to board row H - 1 by a spring-damper,
// hammers on strings (one contact each, string 2k) and a hammer on the plate port, and a
// junction between the first unattached string's port and the plate.
struct Rig {
  int H, S, U, keys;
  bool plate_on, plate_hammer, ujunction;
  std::unique_ptr<bdsmtest::OwnedBank<double>> board, plate;
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strings;
  std::vector<std::unique_ptr<bdsmtest::OwnedBank<double>>> hammers;
  std::unique_ptr<bdsmtest::OwnedCluster<double>> oc;
  std::vector<int> contact_string;  // string of contact k (-1: the plate)
  Hooks hooks;
  int plate_bank = -1;

  Rig(int h, int s, int u, int keys_, bool plate_, bool plate_hammer_, bool ujunc, int max_modes = 16)
      : H(h), S(s), U(u), keys(keys_), plate_on(plate_), plate_hammer(plate_hammer_), ujunction(ujunc) {
    board = std::make_unique<bdsmtest::OwnedBank<double>>(60, H, kFs);
    fill_board(board->bank, 7);
    const int nh = keys + (plate_hammer ? 1 : 0);
    const int ncontacts = keys + (plate_hammer ? 1 : 0);
    const int njunc = (plate_on ? 1 : 0) + (ujunction ? 1 : 0);
    Cl::Capacity cap{.banks = 1 + nh + (plate_on ? 1 : 0),
                     .strings = S + U,
                     .ports = 2 * ncontacts + 2 * njunc + 2,
                     .junctions = njunc,
                     .contacts = ncontacts,
                     .terms = 2 * ncontacts + 2 * njunc,
                     .host_ports = H};
    oc = std::make_unique<bdsmtest::OwnedCluster<double>>(cap, kFs);
    Cl& c = oc->cluster;
    REQUIRE(c.add_bank(&board->bank) == 0);
    for (int i = 0; i < S + U; ++i) {
      const bdsm::StringPhysics sp = phys_of(i, max_modes);
      strings.push_back(
          std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_mode_count(sp, kFs), 1, kFs));
      const double pos[1] = {0.12};
      REQUIRE(bdsm::configure_cb_string(strings.back()->str, sp, pos) == bdsm::Status::ok);
      if (i < S) {
        REQUIRE(c.add_string(&strings.back()->str, 0, i % H, i % 5 == 4 ? 0.3 : 1.0) == i);
      } else {
        REQUIRE(c.add_string(&strings.back()->str) == i);  // unattached
      }
      hooks.add(strings.back()->str, sp);
    }
    bdsm::ModeCoeffs hc;
    REQUIRE(bdsm::design_rigid_body(0.008, kFs, hc) == bdsm::Status::ok);
    if (plate_on) {
      plate = std::make_unique<bdsmtest::OwnedBank<double>>(6, 1, kFs);
      for (int n = 0; n < 6; ++n) {
        bdsm::ModeCoeffs pc;
        REQUIRE(bdsm::design_resonant_mode(300.0 * (n + 1), 10.0, 0.05, kFs, pc) == bdsm::Status::ok);
        plate->bank.set_mode(n, pc);
        plate->bank.set_weight(0, n, 1.0);
      }
      plate->bank.prepare();
      plate_bank = c.add_bank(&plate->bank);
      const bdsm::Term spring[2] = {{c.bank_port(0, H - 1), 1.0}, {c.bank_port(plate_bank, 0), -1.0}};
      REQUIRE(c.add_spring_damper(spring, 2.0e4, 5.0) >= 0);
    }
    for (int k = 0; k < nh; ++k) {
      hammers.push_back(std::make_unique<bdsmtest::OwnedBank<double>>(1, 1, kFs));
      hammers.back()->bank.set_mode(0, hc);
      hammers.back()->bank.set_weight(0, 0, 1.0);
      hammers.back()->bank.prepare();
      const int hb = c.add_bank(&hammers.back()->bank);
      const int ph = c.bank_port(hb, 0);
      if (k < keys) {
        const int target = k == 0 && U > 0 ? S : 2 * k;  // hammer 0 on the first unattached string
        const bdsm::Term row[2] = {{ph, 1.0}, {c.string_port(target, 0), -1.0}};
        REQUIRE(c.add_contact(row, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1)) == k);
        contact_string.push_back(target);
      } else {
        REQUIRE(plate_on);
        const bdsm::Term row[2] = {{ph, 1.0}, {c.bank_port(plate_bank, 0), -1.0}};
        REQUIRE(c.add_contact(row, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1)) == k);
        contact_string.push_back(-1);
      }
    }
    if (ujunction) {
      REQUIRE(U > 0);
      REQUIRE(plate_on);
      const bdsm::Term j2[2] = {{c.string_port(S, 0), 1.0}, {c.bank_port(plate_bank, 0), -1.0}};
      REQUIRE(c.add_spring_damper(j2, 5.0e3, 2.0) >= 0);
    }
    REQUIRE(c.prepare() == bdsm::Status::ok);
    for (int ct = 0; ct < c.contacts(); ++ct) c.set_contact_compression(ct, -4e-4);
    c.set_string_commit_hook(&Hooks::commit, &hooks);
  }
  Cl& cl() { return oc->cluster; }
  void strike(int k, double v) { hammers[static_cast<std::size_t>(k)]->bank.set_state(0, 0.0, v); }
};

// Two rigs a and b driven alike; compare after each step. Returns the first differing step (-1).
struct Compare {
  int first = -1;
  int state_diffs = 0;
  double df = 0.0;
  void check(Rig& a, Rig& b, int n) {
    bool same = a.cl().energy() == b.cl().energy();
    for (int ct = 0; ct < a.cl().contacts(); ++ct) {
      const double fa = a.cl().contact_state(ct).force, fb = b.cl().contact_state(ct).force;
      same = same && fa == fb;
      df = std::max(df, std::fabs(fa - fb));
      if (!same_state(a.cl().contact_state(ct), b.cl().contact_state(ct))) ++state_diffs;
    }
    if (!same && first < 0) first = n;
  }
};

}  // namespace

// 1. Accuracy of accepted incremental updates near the 1e-3 denominator threshold.
TEST_CASE("Host updates review: extreme toggles near the denominator threshold",
          "[host-updates][review][extreme]") {
  for (const double target : {0.5, 1e-2, 3e-3, 1.2e-3}) {
    Rig r(16, 32, 0, 0, false, false, false);
    Cl& c = r.cl();
    for (int s = 0; s < r.S; ++s) r.strings[static_cast<std::size_t>(s)]->str.bank().set_state(0, 0.0, 1e-3);
    REQUIRE(c.prepare() == bdsm::Status::ok);
    c.set_host_refresh_updates(1 << 30);
    const int s5 = 5;
    const int a = c.string_host_row(s5);
    const double z5 = r.strings[5]->str.Z();
    const double beta = c.host_MY(a, a);
    const double zh = c.host_Z(a);
    const double inv_gamma = 1.0 / beta - zh;
    const double zh_hi = (inv_gamma + zh) / target - inv_gamma;
    const double z5_hi = z5 + (zh_hi - zh);
    double min_den = 1.0;
    int rebuilt = 0;
    double worst_drift = 0.0;
    for (int cyc = 0; cyc < 32; ++cyc) {
      REQUIRE(c.set_string_impedance(s5, z5_hi) == bdsm::Status::ok);
      REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
      min_den = std::min(min_den, c.last_host_update().min_denominator);
      rebuilt += c.last_host_update().rebuilt_blocks;
      REQUIRE(c.set_string_impedance(s5, z5) == bdsm::Status::ok);
      REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
      min_den = std::min(min_den, c.last_host_update().min_denominator);
      rebuilt += c.last_host_update().rebuilt_blocks;
    }
    const std::vector<double> my = my_copy(c);
    // T3 with the drifted block (the physical system is back to its start: Z_s = z5 bit for bit).
    double g = 0.0, worst = 0.0;
    for (int n = 0; n < 3000; ++n) worst = std::max(worst, audited(c, g));
    REQUIRE(c.refresh_hosts() == bdsm::Status::ok);
    worst_drift = my_rel(c, my);
    double g2 = 0.0, worst2 = 0.0;
    for (int n = 0; n < 3000; ++n) worst2 = std::max(worst2, audited(c, g2));
    std::printf(
        "[host-updates][review] toggles to den %.1e (Z %.3g <-> %.3g): min den %.2e, refactors %d, drift "
        "%.2e; T3 drifted "
        "%.2e, rebuilt %.2e\n",
        target, z5, z5_hi, min_den, rebuilt, worst_drift, worst, worst2);
    CHECK(worst < 1e-9);
  }
}

// 3. An unattached string with a contact (and a junction): a strike-point move through the
// service against prepare().
TEST_CASE("Host updates review: an unattached string's G-only change equals prepare()",
          "[host-updates][review][unattached]") {
  const bool ujunc = GENERATE(false, true);
  Rig a(6, 12, 1, 2, ujunc, false, ujunc), p(6, 12, 1, 2, ujunc, false, ujunc);
  const int s = 12;  // the unattached string, hammer 0's
  for (Rig* r : {&a, &p}) r->hooks.set_strike(s, 0.37);
  REQUIRE(a.cl().stage_string_update(s) == bdsm::Status::ok);
  REQUIRE(a.cl().apply_host_updates() == bdsm::Status::ok);
  Hooks::commit(&p.hooks, s);
  REQUIRE(p.cl().prepare() == bdsm::Status::ok);
  for (Rig* r : {&a, &p}) {
    for (int ct = 0; ct < r->cl().contacts(); ++ct) r->cl().set_contact_compression(ct, -4e-4);
    r->strike(0, 4.0);
    r->strike(1, 3.0);
  }
  Compare cmp;
  double ga = 0, gp = 0, wa = 0, wp = 0;
  for (int n = 0; n < 4000; ++n) {
    wa = std::max(wa, audited(a.cl(), ga));
    wp = std::max(wp, audited(p.cl(), gp));
    cmp.check(a, p, n);
  }
  std::printf(
      "[host-updates][review] unattached string move (junction %d): first differing step %d, max |dF| %.2e, "
      "state diffs %d, "
      "T3 %.2e / %.2e\n",
      ujunc ? 1 : 0, cmp.first, cmp.df, cmp.state_diffs, wa, wp);
  CHECK(cmp.first < 0);
  CHECK(wa < 1e-9);
}

// 4. A contact on a plate port (a plain bank port) coupled to a host row by a junction: a damper
// move on another row refactors the junction and changes the plate contact's Schur entries.
TEST_CASE("Host updates review: a contact coupled through a junction refreshes with it",
          "[host-updates][review][plate]") {
  Rig a(6, 12, 0, 2, true, true, false), b(6, 12, 0, 2, true, true, false);
  const int plate_contact = 2;
  std::mt19937 rng(4);
  std::uniform_int_distribution<int> pick(0, 11);
  Compare cmp;
  double ga = 0, wa = 0;
  int updates = 0;
  for (int n = 0; n < 9000; ++n) {
    if (n % 600 == 17) {
      const int s = pick(rng);
      for (Rig* r : {&a, &b}) {
        r->hooks.target[static_cast<std::size_t>(s)] ^= 1;
        REQUIRE(r->cl().stage_string_update(s) == bdsm::Status::ok);
        REQUIRE(r->cl().apply_host_updates() == bdsm::Status::ok);
      }
      b.cl().refresh_contact_blocks();
      ++updates;
    }
    if (n % 1200 == 300) {
      for (Rig* r : {&a, &b}) {
        r->cl().set_contact_compression(plate_contact, -3e-4);
        r->strike(plate_contact, 2.0);
      }
    }
    if (n % 1800 == 900) {
      for (Rig* r : {&a, &b}) {
        r->cl().set_contact_compression(1, -3e-4);
        r->strike(1, 3.0);
      }
    }
    wa = std::max(wa, audited(a.cl(), ga));
    b.cl().step();
    cmp.check(a, b, n);
  }
  std::printf(
      "[host-updates][review] plate contact through a junction: %d updates, first differing step %d, max "
      "|dF| %.2e, state "
      "diffs %d, T3 %.2e\n",
      updates, cmp.first, cmp.df, cmp.state_diffs, wa);
  CHECK(cmp.first < 0);
  CHECK(cmp.state_diffs == 0);
  CHECK(wa < 1e-9);
}

// 5. A pedal event through the hook: more than 32 strings staged in one tick (the marks path).
TEST_CASE("Host updates review: a whole-keyboard hook event", "[host-updates][review][pedal]") {
  Rig a(16, 48, 0, 3, false, false, false), b(16, 48, 0, 3, false, false, false);
  for (Rig* r : {&a, &b})
    for (int s = 0; s < r->S; ++s)
      r->strings[static_cast<std::size_t>(s)]->str.bank().set_state(1, 0.0, 1e-3);
  double ga = 0, wa = 0;
  int lifted = 0;
  for (int n = 0; n < 6000; ++n) {
    if (n % 1000 == 50) {
      const int on = (n / 1000) % 2 == 0 ? 1 : 0;
      for (Rig* r : {&a, &b})
        for (int s = 0; s < r->S; ++s) {
          r->hooks.target[static_cast<std::size_t>(s)] = on;
          REQUIRE(r->cl().stage_string_update(s) == bdsm::Status::ok);
        }
      // a: at the next tick inside step(); b: at once, then eagerly
      REQUIRE(b.cl().apply_host_updates() == bdsm::Status::ok);
      b.cl().refresh_contact_blocks();
      ++lifted;
    }
    if (n % 1000 == 400) {
      for (Rig* r : {&a, &b}) {
        r->cl().set_contact_compression(1, -3e-4);
        r->strike(1, 3.0);
      }
    }
    wa = std::max(wa, audited(a.cl(), ga));
    b.cl().step();
  }
  std::printf(
      "[host-updates][review] pedal through the hook (%d strings, %d events): commits a %d b %d, T3 %.2e\n",
      a.S, lifted, a.hooks.commits, b.hooks.commits, wa);
  CHECK(a.hooks.commits == a.S * lifted);
  CHECK(b.hooks.commits == b.S * lifted);
  CHECK(wa < 1e-9);
}

// 6. Woodbury's small-pivot refactor (forced path).
TEST_CASE("Host updates review: Woodbury refactors below the smallest pivot",
          "[host-updates][review][wbpivot]") {
  Rig r(16, 32, 0, 0, false, false, false);
  Cl& c = r.cl();
  c.set_host_update_method(Method::woodbury);
  const double z5 = r.strings[5]->str.Z(), z6 = r.strings[6]->str.Z();
  REQUIRE(c.set_string_impedance(5, 1e7) == bdsm::Status::ok);
  REQUIRE(c.set_string_impedance(6, 1e7) == bdsm::Status::ok);
  REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
  CHECK(c.last_host_update().woodbury_rows == 2);
  REQUIRE(c.set_string_impedance(5, z5) == bdsm::Status::ok);
  REQUIRE(c.set_string_impedance(6, z6) == bdsm::Status::ok);
  REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
  const bdsm::HostUpdateReport rep = c.last_host_update();
  const std::vector<double> my = my_copy(c);
  REQUIRE(c.refresh_hosts() == bdsm::Status::ok);
  const double d = my_rel(c, my);
  std::printf(
      "[host-updates][review] forced Woodbury, Z 1e7 back down on 2 rows: min pivot %.2e, rebuilt %d, "
      "woodbury rows %d, "
      "drift %.2e\n",
      rep.min_denominator, rep.rebuilt_blocks, rep.woodbury_rows, d);
  CHECK(rep.min_denominator < Cl::kHostMinDenominator);
  CHECK(rep.rebuilt_blocks == 1);
  CHECK(d == 0.0);
}

// 7. A failed update (a hook leaves Z < 0) leaves the cluster unprepared; prepare() recovers.
TEST_CASE("Host updates review: a failed update and the recovery", "[host-updates][review][fail]") {
  Rig r(6, 12, 0, 1, false, false, false);
  Cl& c = r.cl();
  r.hooks.mode[3] = 2;
  REQUIRE(c.stage_string_update(1) == bdsm::Status::ok);
  REQUIRE(c.stage_string_update(3) == bdsm::Status::ok);
  REQUIRE(c.stage_string_update(7) == bdsm::Status::ok);
  const bdsm::Status st = c.apply_host_updates();
  std::printf("[host-updates][review] failed update: status %d, prepared %d, staged %d, Z3 %.3g\n",
              static_cast<int>(st), c.prepared() ? 1 : 0, c.staged_strings(), r.strings[3]->str.Z());
  CHECK(st != bdsm::Status::ok);
  CHECK_FALSE(c.prepared());
  CHECK(c.set_string_impedance(0, 1.0) == bdsm::Status::not_ready);
  // fix the string, prepare, and the service works again
  r.strings[3]->str.set_boundary(r.hooks.mbb0[3], r.strings[3]->str.boundary_stiffness());
  r.hooks.mode[3] = 1;
  REQUIRE(c.prepare() == bdsm::Status::ok);
  CHECK(c.staged_strings() == 0);
  REQUIRE(c.stage_string_update(3) == bdsm::Status::ok);
  REQUIRE(c.stage_string_update(7) == bdsm::Status::ok);
  const int before = r.hooks.commits;
  REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
  CHECK(r.hooks.commits - before == 2);
  CHECK(c.last_host_update().strings == 2);
  double g = 0, w = 0;
  r.strike(0, 3.0);
  for (int n = 0; n < 2000; ++n) w = std::max(w, audited(c, g));
  std::printf("[host-updates][review] after recovery: T3 %.2e\n", w);
  CHECK(w < 1e-9);
}

// 8. Updates while a hammer is in contact with the changed string: incremental against eager.
TEST_CASE("Host updates review: a damper move during contact", "[host-updates][review][incontact]") {
  Rig a(6, 12, 0, 3, true, false, false), b(6, 12, 0, 3, true, false, false);
  Compare cmp;
  double ga = 0, wa = 0;
  int during = 0;
  for (int n = 0; n < 6000; ++n) {
    if (n % 1500 == 100) {
      for (Rig* r : {&a, &b}) {
        r->cl().set_contact_compression(2, -1e-5);
        r->strike(2, 4.0);  // contact 2 on string 4
      }
    }
    // stage damper toggles of the struck string and its neighbours at many samples
    if (n % 7 == 3) {
      const int s = 3 + (n / 7) % 3;
      for (Rig* r : {&a, &b}) {
        r->hooks.target[static_cast<std::size_t>(s)] ^= 1;
        REQUIRE(r->cl().stage_string_update(s) == bdsm::Status::ok);
      }
    }
    const std::int64_t before = a.cl().last_host_update().sample;
    wa = std::max(wa, audited(a.cl(), ga));
    if (b.cl().staged_strings() > 0 && b.cl().sample_time() % bdsm::kControlPeriod == 0) {
      REQUIRE(b.cl().apply_host_updates() == bdsm::Status::ok);
      b.cl().refresh_contact_blocks();
    }
    b.cl().step();
    if (a.cl().last_host_update().sample != before && a.cl().contact_state(2).force > 0.0) ++during;
    cmp.check(a, b, n);
  }
  std::printf(
      "[host-updates][review] damper moves during contact: %d updates in contact, first differing step %d, "
      "max |dF| %.2e, "
      "state diffs %d, T3 %.2e\n",
      during, cmp.first, cmp.df, cmp.state_diffs, wa);
  CHECK(during > 0);
  CHECK(cmp.first < 0);
  CHECK(wa < 1e-9);
}
