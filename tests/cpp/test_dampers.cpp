// Dampers in the cluster (ADR-0002 step A3; Q3, B5, B8-B11, B14, B15): the dashpot's elimination
// inside the string's hybrid relation against a monolithic solve of the step, its passivity, the
// damped decay of the placeholder table's keys against the exact complex eigenvalues of the
// damped string, the host update service's staging rules (hook then value), the damper wiring
// following the control layer (release-velocity ramp, half-pedal, sostenuto), T3 across
// engagement changes, block-size invariance with ticks on the absolute counter, and a T9-style
// preview on two strings.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <span>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/dampers.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/control/control_layer.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/resonators/mode_design.hpp"
#include "pm/resonators/string_layout.hpp"
#include "pm/resonators/string_modes.hpp"

#include "control_util.hpp"
#include "eig_util.hpp"
#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr double kHammerPos = 0.125;
using Cl = pm::Cluster<double>;

/// A piano key's string (unison string 0) with its table damper and full coefficient.
struct KeyString {
  pm::StringPhysics sp;
  pm::DamperKeySpec dk;
  double c_full = 0.0;
};
KeyString key_string(int note, int max_modes = 96) {
  KeyString k;
  k.sp = pm::default_piano_key(note, kFs).strings[0];
  k.sp.max_modes = max_modes;
  k.dk = pm::default_piano_damper(note);
  k.c_full = k.dk.has_damper ? pm::damper_c_for_t60(k.sp, k.dk.position, k.dk.width_m, k.dk.t60_s) : 0.0;
  return k;
}

/// Ports {hammer 0.125 L, damper felt} on an initialized string; the dashpot at c (no dashpot for
/// a key without a damper: port 1 is then a point port at the table position).
template <class T>
void configure_key_string(pm::CBString<T>& s, const KeyString& k, double c) {
  const double pos[2] = {kHammerPos, k.dk.position};
  REQUIRE(pm::configure_cb_string(s, k.sp, pos) == pm::Status::ok);
  if (k.dk.has_damper) REQUIRE(pm::configure_damper(s, k.sp, 1, k.dk, c) == pm::Status::ok);
}

/// A board bank with random signed weights.
template <class T>
void fill_board(pm::ModalBank<T>& b, int seed, double mass = 0.05) {
  std::mt19937 rng(static_cast<unsigned>(seed));
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  for (int n = 0; n < b.modes(); ++n) {
    pm::ModeCoeffs c;
    REQUIRE(pm::design_resonant_mode(60.0 + 37.0 * n, 3.0 + 0.1 * n, mass + 0.01 * n, kFs, c) == pm::Status::ok);
    b.set_mode(n, c);
    for (int p = 0; p < b.ports(); ++p) b.set_weight(p, n, u(rng));
  }
  b.prepare();
}

double rel_err(double a, double b, double scale) { return std::fabs(a - b) / scale; }

// ------------------------------------------------------------------ elimination

/// Solve the dense system m x = b in place (Gaussian elimination with partial pivoting).
void solve_dense(std::vector<double> m, std::vector<double>& b) {
  const int n = static_cast<int>(b.size());
  auto M = [&m, n](int i, int j) -> double& { return m[static_cast<std::size_t>(i * n + j)]; };
  for (int k = 0; k < n; ++k) {
    int p = k;
    for (int i = k + 1; i < n; ++i)
      if (std::fabs(M(i, k)) > std::fabs(M(p, k))) p = i;
    for (int j = 0; j < n; ++j) std::swap(M(k, j), M(p, j));
    std::swap(b[static_cast<std::size_t>(k)], b[static_cast<std::size_t>(p)]);
    for (int i = k + 1; i < n; ++i) {
      const double f = M(i, k) / M(k, k);
      for (int j = k; j < n; ++j) M(i, j) -= f * M(k, j);
      b[static_cast<std::size_t>(i)] -= f * b[static_cast<std::size_t>(k)];
    }
  }
  for (int i = n - 1; i >= 0; --i) {
    double s = b[static_cast<std::size_t>(i)];
    for (int j = i + 1; j < n; ++j) s -= M(i, j) * b[static_cast<std::size_t>(j)];
    b[static_cast<std::size_t>(i)] = s / M(i, i);
  }
}

/// A string with a hammer port and a damper on a board row (weight w), a hammer bank joined to
/// the string's hammer port by a spring-damper, and a known effort on the hammer port each step.
/// `layout`: the string is carved from a StringLayout (the run path), else from an arena.
struct ElimRig {
  static constexpr double kW = 0.8;
  static constexpr double kSpringK = 4.0e4;
  static constexpr double kSpringC = 1.5;
  KeyString ks;
  std::unique_ptr<pmtest::OwnedBank<double>> board, hammer;
  std::unique_ptr<pm::HeapArena> sarena;
  pm::StringLayout<double> layout;
  pm::CBString<double> str;
  std::unique_ptr<pmtest::OwnedCluster<double>> oc;

  ElimRig(double c_scale, bool use_layout) : ks(key_string(48, 24)) {
    board = std::make_unique<pmtest::OwnedBank<double>>(6, 2, kFs);
    fill_board(board->bank, 3);
    hammer = std::make_unique<pmtest::OwnedBank<double>>(1, 1, kFs);
    pm::ModeCoeffs hc;
    REQUIRE(pm::design_rigid_body(0.009, kFs, hc) == pm::Status::ok);
    hammer->bank.set_mode(0, hc);
    hammer->bank.set_weight(0, 0, 1.0);
    hammer->bank.prepare();
    const int modes = pm::string_mode_count(ks.sp, kFs);
    if (use_layout) {
      const pm::StringLayout<double>::Capacity lc{1, modes, 3};
      sarena = std::make_unique<pm::HeapArena>(pm::StringLayout<double>::required_bytes(lc));
      REQUIRE(layout.init(*sarena, lc) == pm::Status::ok);
      REQUIRE(str.init(layout, modes, 2, kFs) == pm::Status::ok);
    } else {
      sarena = std::make_unique<pm::HeapArena>(pm::CBString<double>::required_bytes(modes, 2));
      REQUIRE(str.init(*sarena, modes, 2, kFs) == pm::Status::ok);
    }
    configure_key_string(str, ks, c_scale * ks.c_full);
    Cl::Capacity cap{.banks = 2, .strings = 1, .ports = 2, .junctions = 1, .contacts = 0, .terms = 2, .host_ports = 2};
    oc = std::make_unique<pmtest::OwnedCluster<double>>(cap, kFs);
    Cl& c = oc->cluster;
    REQUIRE(c.add_bank(&board->bank) == 0);
    REQUIRE(c.add_bank(&hammer->bank) == 1);
    REQUIRE(c.add_string(&str, 0, 0, kW) == 0);
    const pm::Term row[2] = {{c.bank_port(1, 0), 1.0}, {c.string_port(0, 0), -1.0}};
    REQUIRE(c.add_spring_damper(row, kSpringK, kSpringC) == 0);
  }
  Cl& cl() { return oc->cluster; }
};

/// The reference: the same components stepped by one dense solve of the whole step's coupling
/// (the string's bank map, its boundary equation (ADR-0001 3.2), the dashpot's law, the host
/// row and the spring-damper's law), with no hybrid relation and no elimination. Unknowns
/// (e_d, delta, Rbar, lambda).
struct Monolithic {
  pm::ModalBank<double>& sb;  // the string's bank
  pm::ModalBank<double>& hb;  // the board
  pm::ModalBank<double>& mb;  // the hammer
  double c, w, m_bb, k_bb, psi0, psid, T;
  double ub = 0.0, vb = 0.0, x = 0.0;  // boundary state, spring extension

  void step(double e_ext) {
    const double ext_s[3] = {e_ext, 0.0, 0.0};
    const double zero[2] = {0.0, 0.0};
    sb.free_pass(ext_s);
    hb.free_pass(zero);
    mb.free_pass(zero);
    const double F0 = sb.flow_now(0), Ff0 = sb.flow_free(0), F1 = sb.flow_now(1), Ff1 = sb.flow_free(1);
    const double F2 = sb.flow_now(2), Ff2 = sb.flow_free(2);
    const double fh = hb.flow_now(0), ffh = hb.flow_free(0), fp = mb.flow_now(0), ffp = mb.flow_free(0);
    auto Y = [this](int i, int j) { return sb.Y0(i, j); };
    const double YH = hb.Y0(0, 0), Yp = mb.Y0(0, 0);
    const double g = 0.25 * kSpringK_ * T + 0.5 * kSpringC_;
    // Rows: dashpot, boundary, host, spring-damper; columns e_d, delta, R, lambda. The string's
    // hammer port takes +lambda (the junction row's coefficient -1), the hammer bank -lambda.
    std::vector<double> M = {
        // e_d = -(c/2)(f_d + f_d+), f_d+ = Ff1 + Y11 e_d + Y10 lambda - Y12 delta / T + psid (vb + delta)
        1.0 + 0.5 * c * Y(1, 1), 0.5 * c * (psid - Y(1, 2) / T), 0.0, 0.5 * c * Y(1, 0),
        // M_bb delta/T + (P+ - P)/T + K_bb ubar - psi0 (e_ext + lambda) - psid e_d - R = 0
        Y(2, 1) / T - psid, m_bb / T - Y(2, 2) / (T * T) + 0.25 * k_bb * T, -1.0, Y(2, 0) / T - psi0,
        // delta = w (ffh - w YH R - fh)
        0.0, 1.0, w * w * YH, 0.0,
        // lambda = k x + g (f_rel + f_rel+), f_rel = f_p - f_q
        g * (Y(0, 1)), g * (psi0 - Y(0, 2) / T), 0.0, 1.0 + g * (Yp + Y(0, 0))};
    // Column order above is (e_d, delta, R, lambda); the spring row's terms: f_q+ = Ff0 + Y00
    // lambda + Y01 e_d - Y02 delta / T + psi0 (vb + delta), f_p+ = ffp - Yp lambda.
    std::vector<double> b = {
        -0.5 * c * (F1 + Ff1 + 2.0 * psid * vb),
        -(Ff2 - F2) / T - k_bb * (ub + 0.5 * T * vb) + psi0 * e_ext,
        w * (ffh - fh),
        kSpringK_ * x + g * ((fp - (F0 + psi0 * vb)) + (ffp - (Ff0 + psi0 * vb)))};
    solve_dense(M, b);
    const double e_d = b[0], delta = b[1], R = b[2], lambda = b[3];
    const double es[3] = {lambda, e_d, -delta / T};
    sb.apply(es);
    const double eh[2] = {-w * R, 0.0};
    hb.apply(eh);
    const double em[1] = {-lambda};
    mb.apply(em);
    const double vb1 = w * hb.flow_end(0);
    const double frel0 = fp - (F0 + psi0 * vb);
    const double frel1 = mb.flow_end(0) - (sb.flow_end(0) + psi0 * vb1);
    x += 0.5 * T * (frel0 + frel1);
    ub += 0.5 * T * (vb + vb1);
    vb = vb1;
  }
  double kSpringK_ = ElimRig::kSpringK;
  double kSpringC_ = ElimRig::kSpringC;
};

/// Random state on a bank's modes.
void randomize(pm::ModalBank<double>& b, std::mt19937& rng, double scale) {
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  for (int n = 0; n < b.modes(); ++n) b.set_state(n, scale * 1e-4 * u(rng), scale * u(rng));
}

}  // namespace

TEST_CASE("the dashpot's elimination equals a monolithic solve of the step", "[dampers][A3][elimination]") {
  for (const double c_scale : {0.0, 1.0, 12.0}) {
    for (const bool use_layout : {false, true}) {
      INFO("c = " << c_scale << " c_full, layout " << use_layout);
      ElimRig a(c_scale, use_layout);  // the cluster under test
      ElimRig r(c_scale, false);       // the reference's components
      REQUIRE(a.cl().prepare() == pm::Status::ok);
      REQUIRE(a.cl().string_runs() == (use_layout ? 1 : 0));
      for (ElimRig* rig : {&a, &r}) {
        std::mt19937 rng(11);
        randomize(rig->board->bank, rng, 0.02);
        randomize(rig->str.bank(), rng, 0.05);
        randomize(rig->hammer->bank, rng, 0.5);
      }
      a.cl().sync_boundaries();
      Monolithic m{r.str.bank(), r.board->bank, r.hammer->bank,  r.str.dashpot(),
                   ElimRig::kW,  r.str.boundary_mass(), r.str.boundary_stiffness(), r.str.psi(0),
                   r.str.psi(1), 1.0 / kFs};
      m.ub = ElimRig::kW * r.board->bank.port_displacement(0);
      m.vb = ElimRig::kW * r.board->bank.flow_end(0);
      REQUIRE(a.str.dashpot() == m.c);
      std::mt19937 erng(5);
      std::uniform_real_distribution<double> u(-1.0, 1.0);
      double worst = 0.0, worst_step = 0.0, diss = 0.0;
      double prev_gross = 0.0, worst_balance = 0.0;
      for (int k = 0; k < 1200; ++k) {
        // Steps 600-1199 start the reference from the cluster's state each step (the per-step
        // error); steps 0-599 run it free (the trajectories' divergence).
        const bool sync = k >= 600;
        if (sync) {
          for (auto [src, dst] : {std::pair{&a.str.bank(), &r.str.bank()}, std::pair{&a.board->bank, &r.board->bank},
                                  std::pair{&a.hammer->bank, &r.hammer->bank}})
            for (int n = 0; n < src->modes(); ++n) dst->set_state(n, src->position(n), src->velocity(n));
          m.ub = a.str.u_b();
          m.vb = a.str.v_b();
          m.x = a.cl().junction_extension(0);
        }
        const double e = 2.0 * u(erng);
        a.cl().external_string_effort(0, 0, e);
        const double e0 = a.cl().energy();
        a.cl().step<true>();
        const double e1 = a.cl().energy();
        const pm::ClusterAudit& au = a.cl().last_audit();
        const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
        worst_balance = std::max(worst_balance, std::fabs(err) / std::max({e0, e1, au.gross_work, prev_gross}));
        prev_gross = au.gross_work;
        diss += au.damper_dissipated;
        REQUIRE(au.damper_dissipated >= 0.0);
        REQUIRE(au.prediction_error < 1e-12);
        m.step(e);
        // Compare every state: string and board modes, the hammer, the boundary.
        double sq = 0.0, sv = 0.0, d = 0.0;
        for (int n = 0; n < a.str.bank().modes(); ++n) {
          sq = std::max(sq, std::fabs(r.str.bank().position(n)));
          sv = std::max(sv, std::fabs(r.str.bank().velocity(n)));
        }
        for (int n = 0; n < a.str.bank().modes(); ++n)
          d = std::max({d, rel_err(a.str.bank().position(n), r.str.bank().position(n), sq),
                        rel_err(a.str.bank().velocity(n), r.str.bank().velocity(n), sv)});
        for (int n = 0; n < a.board->bank.modes(); ++n)
          d = std::max(d, rel_err(a.board->bank.velocity(n), r.board->bank.velocity(n), 0.02));
        d = std::max({d, rel_err(a.hammer->bank.velocity(0), r.hammer->bank.velocity(0), 0.5),
                      rel_err(a.str.v_b(), m.vb, std::fabs(m.vb) + 1e-6), rel_err(a.str.u_b(), m.ub, std::fabs(m.ub) + 1e-9)});
        (sync ? worst_step : worst) = std::max(sync ? worst_step : worst, d);
      }
      std::printf("[elimination] c = %5.1f c_full (%.3f kg/s), layout %d: per step %.3g, over 600 free steps %.3g, "
                  "T3 %.3g, damper dissipation %.4g J\n",
                  c_scale, a.str.dashpot(), use_layout ? 1 : 0, worst_step, worst, worst_balance, diss);
      CHECK(worst_step < 1e-12);
      CHECK(worst < 1e-10);
      CHECK(worst_balance < 1e-13);
      if (c_scale > 0.0) CHECK(diss > 0.0);
    }
  }
}

TEST_CASE("the dashpot is passive: Z' >= Z, g >= 0, and a run books its dissipation", "[dampers][A3][passivity]") {
  std::mt19937 rng(3);
  std::uniform_real_distribution<double> u(0.0, 1.0);
  for (int trial = 0; trial < 200; ++trial) {
    const int note = 21 + static_cast<int>(u(rng) * 69.0);
    KeyString k = key_string(note, 32);
    k.dk.position = 0.08 + 0.3 * u(rng);
    pmtest::OwnedString<double> os(pm::string_mode_count(k.sp, kFs), 2, kFs);
    configure_key_string(os.str, k, 0.0);
    const double z0 = os.str.Z();
    REQUIRE(os.str.dashpot_gain() == 0.0);
    double z_prev = z0;
    for (const double c : {1e-3, 0.1, 1.0, 10.0, 100.0, 1e4}) {
      REQUIRE(os.str.set_dashpot(c * (0.5 + u(rng))) == pm::Status::ok);
      REQUIRE(os.str.dashpot_gain() >= 0.0);
      REQUIRE(os.str.dashpot_gain() <= 0.5 * os.str.dashpot());
      REQUIRE(os.str.Z() >= z0);
      z_prev = std::max(z_prev, os.str.Z());
    }
    REQUIRE(os.str.set_dashpot(0.0) == pm::Status::ok);
    REQUIRE(os.str.Z() == z0);  // lifted: the undamped relation, bit for bit
  }
  // Refusals: no dashpot port, a bad c, a bad port.
  pmtest::OwnedString<double> os(16, 2, kFs);
  REQUIRE(os.str.set_dashpot(1.0) == pm::Status::invalid_argument);
  REQUIRE(os.str.set_dashpot_port(2) == pm::Status::invalid_argument);
  REQUIRE(os.str.set_dashpot_port(1) == pm::Status::ok);
  REQUIRE(os.str.set_dashpot(-1.0) == pm::Status::invalid_argument);
  REQUIRE(os.str.set_dashpot(std::nan("")) == pm::Status::invalid_argument);
}

TEST_CASE("a solver port on a dashpot's port is refused at prepare()", "[dampers][A3]") {
  const KeyString k = key_string(60, 16);
  pmtest::OwnedString<double> os(pm::string_mode_count(k.sp, kFs), 2, kFs);
  configure_key_string(os.str, k, k.c_full);
  pmtest::OwnedCluster<double> oc(Cl::Capacity{.banks = 1, .strings = 1, .ports = 1, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_string(&os.str) == 0);
  REQUIRE(oc.cluster.string_port(0, 1) == 0);
  REQUIRE(oc.cluster.prepare() == pm::Status::invalid_argument);
}

// ------------------------------------------------------------------ damped decay

namespace {

/// Per key: the worst decay (T60) error and pitch error of the first `nmax` damped partials
/// against the exact continuous eigenvalues, for the cluster's discrete dashpot and for the
/// per-mode loss (DESIGN.md's diagonal damper at the same c).
struct DecayErrors {
  double c = 0.0, c_over_z0 = 0.0;
  double t60_1 = 0.0;         // exact damped T60 of partial 1 [s]
  double dash_t60 = 0.0;      // worst |T60_impl / T60_exact - 1|, n <= nmax
  double dash_cents = 0.0;    // worst |pitch error| [cent], n <= nmax
  double dash_t60_all = 0.0;  // the same over every partial
  double dash_cents_all = 0.0;
  double diag_t60 = 0.0;  // per-mode loss, n <= nmax
  double diag_cents = 0.0;
  double map_err = 0.0;  // worst |z_impl - z_trapezoidal| (the scheme's own poles)
  int modes = 0, overdamped = 0;
};

using Roots = std::vector<std::complex<double>>;

/// Eigenvalues of the continuous system M = m I, C = diag(cn) + c w w^T, K = diag(kn).
Roots continuous_roots(double m, double c, const std::vector<double>& w, const std::vector<double>& cn,
                       const std::vector<double>& kn) {
  const auto N = w.size();
  const auto n2 = 2 * N;
  std::vector<double> A(n2 * n2, 0.0);
  for (std::size_t n = 0; n < N; ++n) {
    A[n * n2 + N + n] = 1.0;
    A[(N + n) * n2 + n] = -kn[n] / m;
    for (std::size_t j = 0; j < N; ++j) A[(N + n) * n2 + N + j] = -(c * w[n] * w[j] + (n == j ? cn[n] : 0.0)) / m;
  }
  Roots s;
  REQUIRE(pmtest::eigenvalues(A, static_cast<int>(n2), s));
  return s;
}

/// `compensate`: DamperKeySpec::compensate_warping (the default), the damper port's weights times
/// sqrt(1 + (T Omega_n / 2)^2), Omega_n the mode's mapped frequency; else the plain span weights.
DecayErrors damped_decay(int note, int nmax, bool compensate) {
  KeyString k = key_string(note);
  k.dk.compensate_warping = compensate;
  const int N = pm::string_mode_count(k.sp, kFs);
  const auto Nu = static_cast<std::size_t>(N);
  const double T = 1.0 / kFs;
  const double m = 0.5 * pm::string_mu(k.sp) * k.sp.length_m;
  const double h = 0.5 * k.dk.width_m / k.sp.length_m;
  std::vector<double> w(Nu), sig(Nu), om(Nu), c_exact(Nu), k_exact(Nu), c_map(Nu), k_map(Nu), w_port(Nu);
  for (std::size_t n = 0; n < Nu; ++n) {
    const int p = static_cast<int>(n) + 1;
    w[n] = pm::span_averaged_weight(p, k.dk.position, h);
    sig[n] = pm::string_mode_decay(k.sp, p);
    om[n] = 2.0 * pmtest::kPi * pm::string_mode_freq(k.sp, p);
    c_exact[n] = 2.0 * m * sig[n];
    k_exact[n] = m * (om[n] * om[n] + sig[n] * sig[n]);
    pm::ModeCoeffs mc;
    REQUIRE(pm::design_resonant_mode(pm::string_mode_freq(k.sp, p), sig[n], m, kFs, mc) == pm::Status::ok);
    c_map[n] = mc.damping;
    k_map[n] = mc.stiffness;
    const double half = 0.5 * T * std::sqrt(mc.stiffness / mc.mass);
    w_port[n] = compensate ? w[n] * std::sqrt(1.0 + half * half) : w[n];
  }
  // The implementation: a fixed-end string (no host) in a cluster; its one-step map A from unit
  // states, column by column.
  pmtest::OwnedString<double> os(N, 2, kFs);
  configure_key_string(os.str, k, k.c_full);
  pm::ModalBank<double>& b = os.str.bank();
  for (int n = 0; n < N; ++n) {  // the port carries what the formula says
    const double wp = w_port[static_cast<std::size_t>(n)];
    REQUIRE(std::fabs(b.weight(1, n) - wp) <= 4e-16 * std::fabs(wp));
  }
  pmtest::OwnedCluster<double> oc(Cl::Capacity{.banks = 1, .strings = 1, .ports = 1, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_string(&os.str) == 0);
  REQUIRE(oc.cluster.prepare() == pm::Status::ok);
  const auto n2u = 2 * Nu;
  std::vector<double> A(n2u * n2u);
  for (std::size_t j = 0; j < n2u; ++j) {
    for (int n = 0; n < N; ++n) {
      const auto nu = static_cast<std::size_t>(n);
      b.set_state(n, j == nu ? 1.0 : 0.0, j == Nu + nu ? 1.0 : 0.0);
    }
    oc.cluster.sync_boundaries();
    oc.cluster.step();
    for (std::size_t n = 0; n < Nu; ++n) {
      A[n * n2u + j] = b.position(static_cast<int>(n));
      A[(Nu + n) * n2u + j] = b.velocity(static_cast<int>(n));
    }
  }
  Roots z;
  REQUIRE(pmtest::eigenvalues(A, static_cast<int>(n2u), z));
  DecayErrors e;
  // The scheme's own poles: the trapezoidal rule on the mapped modes plus the dashpot, z = (1 +
  // s T / 2) / (1 - s T / 2) of the mapped continuous system's roots.
  for (const auto& s : continuous_roots(m, k.c_full, w_port, c_map, k_map)) {
    const std::complex<double> zp = (1.0 + 0.5 * T * s) / (1.0 - 0.5 * T * s);
    double best = 1e9;
    for (const auto& zi : z) best = std::min(best, std::abs(zi - zp));
    e.map_err = std::max(e.map_err, best);
  }
  Roots s_impl;
  for (const auto& zi : z) s_impl.push_back(std::log(zi) / T);
  // The exact damped string: the span weights w (whatever the port carries).
  const Roots s_exact = continuous_roots(m, k.c_full, w, c_exact, k_exact);
  Roots upper;
  for (const auto& s : s_exact) {
    if (s.imag() > 0.0) upper.push_back(s);
    if (s.imag() == 0.0) ++e.overdamped;
  }
  std::sort(upper.begin(), upper.end(), [](auto a, auto b2) { return a.imag() < b2.imag(); });
  e.modes = N;
  e.c = k.c_full;
  e.c_over_z0 = k.c_full / std::sqrt(k.sp.tension_n * pm::string_mu(k.sp));
  e.t60_1 = pm::t60_from_decay(-upper[0].real());
  for (std::size_t i = 0; i < upper.size(); ++i) {
    const std::complex<double> se = upper[i];
    std::complex<double> best = s_impl[0];
    for (const auto& si : s_impl)
      if (std::abs(si - se) < std::abs(best - se)) best = si;
    const double t60 = std::fabs(se.real() / best.real() - 1.0);
    const double cents = std::fabs(pmtest::cents(best.imag(), se.imag()));
    e.dash_t60_all = std::max(e.dash_t60_all, t60);
    e.dash_cents_all = std::max(e.dash_cents_all, cents);
    if (static_cast<int>(i) < nmax) {
      e.dash_t60 = std::max(e.dash_t60, t60);
      e.dash_cents = std::max(e.dash_cents, cents);
    }
  }
  // The per-mode loss: partial n keeps om_n and decays at sigma_n + c w_n^2 / (2 m); against the
  // exact root nearest in frequency (spec-gaps/s3's comparison).
  for (std::size_t n = 0; n < std::min(Nu, static_cast<std::size_t>(nmax)); ++n) {
    std::complex<double> best = upper[0];
    for (const auto& s : upper)
      if (std::fabs(s.imag() - om[n]) < std::fabs(best.imag() - om[n])) best = s;
    const double sig_d = sig[n] + k.c_full * w[n] * w[n] / (2.0 * m);
    e.diag_t60 = std::max(e.diag_t60, std::fabs(-best.real() / sig_d - 1.0));
    e.diag_cents = std::max(e.diag_cents, std::fabs(pmtest::cents(best.imag(), om[n])));
  }
  return e;
}

/// C = A B for n x n row-major matrices.
std::vector<double> matmul(const std::vector<double>& a, const std::vector<double>& b, int n) {
  std::vector<double> c(a.size(), 0.0);
  const auto nu = static_cast<std::size_t>(n);
  for (std::size_t i = 0; i < nu; ++i)
    for (std::size_t l = 0; l < nu; ++l)
      for (std::size_t j = 0; j < nu; ++j) c[i * nu + j] += a[i * nu + l] * b[l * nu + j];
  return c;
}

}  // namespace

TEST_CASE("the eigen solver finds known eigenvalues", "[dampers][A3][eig]") {
  // A similarity transform of known 2 x 2 blocks and a real eigenvalue.
  const std::complex<double> want[] = {{-1.0, 3.0}, {-1.0, -3.0}, {-0.5, 20.0}, {-0.5, -20.0}, {2.0, 0.0}};
  const std::vector<double> D = {-1, 3, 0, 0, 0, -3, -1, 0, 0, 0, 0, 0, -0.5, 20, 0,
                                 0,  0, -20, -0.5, 0, 0, 0, 0, 0, 2};
  std::mt19937 rng(2);
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  std::vector<double> P(25), Pi(25);
  for (double& p : P) p = u(rng);
  for (std::size_t i = 0; i < 5; ++i) P[i * 6] += 3.0;  // well conditioned
  for (int j = 0; j < 5; ++j) {  // Pi = P^-1, column by column
    std::vector<double> col(5, 0.0);
    col[static_cast<std::size_t>(j)] = 1.0;
    solve_dense(P, col);
    for (std::size_t i = 0; i < 5; ++i) Pi[i * 5 + static_cast<std::size_t>(j)] = col[i];
  }
  std::vector<std::complex<double>> ev;
  REQUIRE(pmtest::eigenvalues(matmul(matmul(P, D, 5), Pi, 5), 5, ev));
  for (const auto& w : want) {
    double best = 1e9;
    for (const auto& e : ev) best = std::min(best, std::abs(e - w));
    CHECK(best < 1e-12);
  }
}

TEST_CASE("the table keys' damped decay against the exact complex eigenvalues", "[dampers][A3][decay]") {
  // ADR-0002 Q3's table rows. The implementation's poles are exactly the trapezoidal rule's on the
  // pole-matched modes plus the dashpot (map_err). Against the exact damped string, the plain span
  // weights' errors are that rule's on the coupling: a loss that moves a pole at mapped frequency
  // Omega moves it in z as if scaled by 1 / (1 + (T Omega / 2)^2), which the pole-matched modes undo
  // for their own loss and nothing undoes for the dashpot's. So the upper partials of the treble,
  // where c is small and the loss nearly diagonal, decay too slowly. The default damper scales its
  // weights by sqrt(1 + (T Omega_n / 2)^2) (warp_compensate_port), which undoes it.
  std::printf("[decay] note  c[kg/s]  c/Z0  T60_1[s] | plain span weights n<=12: T60 err  cents | all partials: "
              "T60 err  cents | per-mode loss n<=12: T60 err  cents | default (compensated) n<=12: T60 err  cents, "
              "all: T60 err | modes, |z - z_trap|\n");
  double worst12_cents = 0.0, worst_map = 0.0;
  for (const int note : {21, 24, 27, 30, 33, 36, 40, 43, 48, 52, 55, 60, 64, 67, 72, 76, 80, 84, 89}) {
    const DecayErrors e = damped_decay(note, 12, false);
    const DecayErrors x = damped_decay(note, 12, true);
    std::printf("[decay] %4d  %7.3f  %4.2f  %7.3f | %8.3f %%  %6.3f | %8.3f %%  %6.3f | %7.1f %%  %6.1f | %7.3f %%  %6.3f, "
                "%7.3f %% | %d, %.2g%s\n",
                note, e.c, e.c_over_z0, e.t60_1, 100.0 * e.dash_t60, e.dash_cents, 100.0 * e.dash_t60_all,
                e.dash_cents_all, 100.0 * e.diag_t60, e.diag_cents, 100.0 * x.dash_t60, x.dash_cents,
                100.0 * x.dash_t60_all, e.modes, e.map_err, e.overdamped > 0 ? " (overdamped roots)" : "");
    worst12_cents = std::max({worst12_cents, e.dash_cents, x.dash_cents});
    worst_map = std::max({worst_map, e.map_err, x.map_err});
    // The default (compensated) damper: partials 1-12 within 0.25% in T60, every partial within
    // 1.5%, every pitch within 0.7 cent, and below the per-mode loss's errors on every key.
    CHECK(x.dash_t60 < 0.0025);
    CHECK(x.dash_t60_all < 0.015);
    CHECK(x.dash_cents < 0.7);
    CHECK(x.dash_cents_all < 0.7);
    CHECK(x.dash_t60 < e.diag_t60);
    CHECK(x.dash_cents < e.diag_cents);
    // The plain span weights: as accurate below C3 (partials 1-12 within 1%), far off above.
    if (note < 48) CHECK(e.dash_t60 < 0.01);
  }
  std::printf("[decay] worst pitch error of partials 1-12: %.3f cent; worst |z - z_trap| %.2g\n", worst12_cents,
              worst_map);
  CHECK(worst_map < 1e-9);
  CHECK(worst12_cents < 1.1);
}

// ------------------------------------------------------------------ staging rules (A2's open item)

namespace {

/// Two damped strings on a two-row board; the hook sets string s's dashpot to target[s].
struct StageRig {
  std::unique_ptr<pmtest::OwnedBank<double>> board;
  std::vector<std::unique_ptr<pmtest::OwnedString<double>>> str;
  std::unique_ptr<pmtest::OwnedCluster<double>> oc;
  double target[2] = {0.0, 0.0};
  int calls[2] = {0, 0};
  KeyString ks = key_string(55, 16);

  StageRig() {
    board = std::make_unique<pmtest::OwnedBank<double>>(8, 2, kFs);
    fill_board(board->bank, 4);
    oc = std::make_unique<pmtest::OwnedCluster<double>>(Cl::Capacity{.banks = 1, .strings = 2, .host_ports = 2}, kFs);
    REQUIRE(oc->cluster.add_bank(&board->bank) == 0);
    for (int s = 0; s < 2; ++s) {
      str.push_back(std::make_unique<pmtest::OwnedString<double>>(pm::string_mode_count(ks.sp, kFs), 2, kFs));
      configure_key_string(str.back()->str, ks, ks.c_full);
      target[s] = ks.c_full;
      REQUIRE(oc->cluster.add_string(&str.back()->str, 0, s) == s);
    }
    REQUIRE(oc->cluster.prepare() == pm::Status::ok);
    oc->cluster.set_string_commit_hook(&StageRig::commit, this);
  }
  static void commit(void* ctx, int s) noexcept PM_NONBLOCKING {
    auto* self = static_cast<StageRig*>(ctx);
    (void)self->str[static_cast<std::size_t>(s)]->str.set_dashpot(self->target[s]);
    ++self->calls[s];
  }
  Cl& cl() { return oc->cluster; }
  double z(int s) { return str[static_cast<std::size_t>(s)]->str.Z(); }
  double c(int s) { return str[static_cast<std::size_t>(s)]->str.dashpot(); }
};

}  // namespace

TEST_CASE("staging rules: a hook is never dropped, and the last request decides Z", "[dampers][A3][staging]") {
  // A2 left "a value staged after a hook drops the hook" open; A3 settles it (Cluster::
  // set_string_impedance's comment). The damper's own Z at c = 0, for the values below.
  StageRig probe;
  probe.target[0] = 0.0;
  REQUIRE(probe.cl().stage_string_update(0) == pm::Status::ok);
  REQUIRE(probe.cl().apply_host_updates() == pm::Status::ok);
  const double z_lifted = probe.z(0);
  const double z_value = 1.25 * z_lifted;

  SECTION("hook, then value: the hook runs, then the value replaces its Z") {
    StageRig r;
    r.target[0] = 0.0;
    REQUIRE(r.cl().stage_string_update(0) == pm::Status::ok);
    REQUIRE(r.cl().set_string_impedance(0, z_value) == pm::Status::ok);
    REQUIRE(r.cl().staged_strings() == 1);
    REQUIRE(r.cl().apply_host_updates() == pm::Status::ok);
    CHECK(r.calls[0] == 1);
    CHECK(r.c(0) == 0.0);  // A2 dropped the hook here: the damper stayed engaged
    CHECK(r.z(0) == z_value);
    CHECK(r.cl().last_host_update().strings == 1);
  }
  SECTION("value, then hook: the value is dropped, Z comes from the string after its hook") {
    StageRig r;
    r.target[0] = 0.0;
    REQUIRE(r.cl().set_string_impedance(0, z_value) == pm::Status::ok);
    REQUIRE(r.cl().stage_string_update(0) == pm::Status::ok);
    REQUIRE(r.cl().apply_host_updates() == pm::Status::ok);
    CHECK(r.calls[0] == 1);
    CHECK(r.c(0) == 0.0);
    CHECK(r.z(0) == z_lifted);
  }
  SECTION("hook twice: it runs once; value twice: the last one") {
    StageRig r;
    r.target[0] = 0.0;
    REQUIRE(r.cl().stage_string_update(0) == pm::Status::ok);
    REQUIRE(r.cl().stage_string_update(0) == pm::Status::ok);
    REQUIRE(r.cl().set_string_impedance(1, 2.0 * z_value) == pm::Status::ok);
    REQUIRE(r.cl().set_string_impedance(1, z_value) == pm::Status::ok);
    REQUIRE(r.cl().staged_strings() == 2);
    REQUIRE(r.cl().apply_host_updates() == pm::Status::ok);
    CHECK(r.calls[0] == 1);
    CHECK(r.calls[1] == 0);
    CHECK(r.z(0) == z_lifted);
    CHECK(r.z(1) == z_value);
    CHECK(r.c(1) == r.ks.c_full);  // a value alone runs no hook
  }
  SECTION("hook, value, hook: the hook runs once and Z is the string's") {
    StageRig r;
    r.target[1] = 0.0;
    REQUIRE(r.cl().stage_string_update(1) == pm::Status::ok);
    REQUIRE(r.cl().set_string_impedance(1, z_value) == pm::Status::ok);
    REQUIRE(r.cl().stage_string_update(1) == pm::Status::ok);
    REQUIRE(r.cl().apply_host_updates() == pm::Status::ok);
    CHECK(r.calls[1] == 1);
    CHECK(r.z(1) == z_lifted);
  }
  SECTION("hook, then the hook's own Z as a value: T3 holds and the update books no work") {
    StageRig r;
    std::mt19937 rng(8);
    randomize(r.board->bank, rng, 0.02);
    for (auto& s : r.str) randomize(s->str.bank(), rng, 0.05);
    r.cl().sync_boundaries();
    double prev_gross = 0.0, worst = 0.0;
    for (int k = 0; k < 400; ++k) {
      if (k == 37) {  // not a tick: applied at once
        r.target[0] = 0.0;
        REQUIRE(r.cl().stage_string_update(0) == pm::Status::ok);
        REQUIRE(r.cl().set_string_impedance(0, z_lifted) == pm::Status::ok);
        REQUIRE(r.cl().apply_host_updates<true>() == pm::Status::ok);
        CHECK(r.cl().last_host_update().parametric_work == 0.0);
      }
      const double e0 = r.cl().energy();
      r.cl().step<true>();
      const double e1 = r.cl().energy();
      const pm::ClusterAudit& au = r.cl().last_audit();
      const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
      worst = std::max(worst, std::fabs(err) / std::max({e0, e1, au.gross_work, prev_gross}));
      prev_gross = au.gross_work;
    }
    CHECK(r.c(0) == 0.0);
    CHECK(worst < 1e-14);
  }
}
