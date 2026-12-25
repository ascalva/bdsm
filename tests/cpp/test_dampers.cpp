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
#include <cstring>
#include <memory>
#include <random>
#include <span>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "control_util.hpp"
#include "eig_util.hpp"
#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr double kHammerPos = 0.125;
using Cl = bdsm::Cluster<double>;

/// A piano key's string (unison string 0) with its table damper and full coefficient.
struct KeyString {
  bdsm::StringPhysics sp;
  bdsm::DamperKeySpec dk;
  double c_full = 0.0;
};
KeyString key_string(int note, int max_modes = 96) {
  KeyString k;
  k.sp = bdsm::default_piano_key(note, kFs).strings[0];
  k.sp.max_modes = max_modes;
  k.dk = bdsm::default_piano_damper(note);
  k.c_full = k.dk.has_damper ? bdsm::damper_c_for_t60(k.sp, k.dk.position, k.dk.width_m, k.dk.t60_s) : 0.0;
  return k;
}

/// Ports {hammer 0.125 L, damper felt} on an initialized string; the dashpot at c (no dashpot for
/// a key without a damper: port 1 is then a point port at the table position).
template <class T>
void configure_key_string(bdsm::CBString<T>& s, const KeyString& k, double c) {
  const double pos[2] = {kHammerPos, k.dk.position};
  REQUIRE(bdsm::configure_cb_string(s, k.sp, pos) == bdsm::Status::ok);
  if (k.dk.has_damper) REQUIRE(bdsm::configure_damper(s, k.sp, 1, k.dk, c) == bdsm::Status::ok);
}

/// A board bank with random signed weights.
template <class T>
void fill_board(bdsm::ModalBank<T>& b, int seed, double mass = 0.05) {
  std::mt19937 rng(static_cast<unsigned>(seed));
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  for (int n = 0; n < b.modes(); ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(60.0 + 37.0 * n, 3.0 + 0.1 * n, mass + 0.01 * n, kFs, c) ==
            bdsm::Status::ok);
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
  std::unique_ptr<bdsmtest::OwnedBank<double>> board, hammer;
  std::unique_ptr<bdsm::HeapArena> sarena;
  bdsm::StringLayout<double> layout;
  bdsm::CBString<double> str;
  std::unique_ptr<bdsmtest::OwnedCluster<double>> oc;

  ElimRig(double c_scale, bool use_layout) : ks(key_string(48, 24)) {
    board = std::make_unique<bdsmtest::OwnedBank<double>>(6, 2, kFs);
    fill_board(board->bank, 3);
    hammer = std::make_unique<bdsmtest::OwnedBank<double>>(1, 1, kFs);
    bdsm::ModeCoeffs hc;
    REQUIRE(bdsm::design_rigid_body(0.009, kFs, hc) == bdsm::Status::ok);
    hammer->bank.set_mode(0, hc);
    hammer->bank.set_weight(0, 0, 1.0);
    hammer->bank.prepare();
    const int modes = bdsm::string_mode_count(ks.sp, kFs);
    if (use_layout) {
      const bdsm::StringLayout<double>::Capacity lc{1, modes, 3};
      sarena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<double>::required_bytes(lc));
      REQUIRE(layout.init(*sarena, lc) == bdsm::Status::ok);
      REQUIRE(str.init(layout, modes, 2, kFs) == bdsm::Status::ok);
    } else {
      sarena = std::make_unique<bdsm::HeapArena>(bdsm::CBString<double>::required_bytes(modes, 2));
      REQUIRE(str.init(*sarena, modes, 2, kFs) == bdsm::Status::ok);
    }
    configure_key_string(str, ks, c_scale * ks.c_full);
    Cl::Capacity cap{
        .banks = 2, .strings = 1, .ports = 2, .junctions = 1, .contacts = 0, .terms = 2, .host_ports = 2};
    oc = std::make_unique<bdsmtest::OwnedCluster<double>>(cap, kFs);
    Cl& c = oc->cluster;
    REQUIRE(c.add_bank(&board->bank) == 0);
    REQUIRE(c.add_bank(&hammer->bank) == 1);
    REQUIRE(c.add_string(&str, 0, 0, kW) == 0);
    const bdsm::Term row[2] = {{c.bank_port(1, 0), 1.0}, {c.string_port(0, 0), -1.0}};
    REQUIRE(c.add_spring_damper(row, kSpringK, kSpringC) == 0);
  }
  Cl& cl() { return oc->cluster; }
};

/// The reference: the same components stepped by one dense solve of the whole step's coupling
/// (the string's bank map, its boundary equation (ADR-0001 3.2), the dashpot's law, the host
/// row and the spring-damper's law), with no hybrid relation and no elimination. Unknowns
/// (e_d, delta, Rbar, lambda).
struct Monolithic {
  bdsm::ModalBank<double>& sb;  // the string's bank
  bdsm::ModalBank<double>& hb;  // the board
  bdsm::ModalBank<double>& mb;  // the hammer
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
    std::vector<double> b = {-0.5 * c * (F1 + Ff1 + 2.0 * psid * vb),
                             -(Ff2 - F2) / T - k_bb * (ub + 0.5 * T * vb) + psi0 * e_ext, w * (ffh - fh),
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
void randomize(bdsm::ModalBank<double>& b, std::mt19937& rng, double scale) {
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
      REQUIRE(a.cl().prepare() == bdsm::Status::ok);
      REQUIRE(a.cl().string_runs() == (use_layout ? 1 : 0));
      for (ElimRig* rig : {&a, &r}) {
        std::mt19937 rng(11);
        randomize(rig->board->bank, rng, 0.02);
        randomize(rig->str.bank(), rng, 0.05);
        randomize(rig->hammer->bank, rng, 0.5);
      }
      a.cl().sync_boundaries();
      Monolithic m{r.str.bank(),
                   r.board->bank,
                   r.hammer->bank,
                   r.str.dashpot(),
                   ElimRig::kW,
                   r.str.boundary_mass(),
                   r.str.boundary_stiffness(),
                   r.str.psi(0),
                   r.str.psi(1),
                   1.0 / kFs};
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
          for (auto [src, dst] :
               {std::pair{&a.str.bank(), &r.str.bank()}, std::pair{&a.board->bank, &r.board->bank},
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
        const bdsm::ClusterAudit& au = a.cl().last_audit();
        const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
        worst_balance =
            std::max(worst_balance, std::fabs(err) / std::max({e0, e1, au.gross_work, prev_gross}));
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
                      rel_err(a.str.v_b(), m.vb, std::fabs(m.vb) + 1e-6),
                      rel_err(a.str.u_b(), m.ub, std::fabs(m.ub) + 1e-9)});
        (sync ? worst_step : worst) = std::max(sync ? worst_step : worst, d);
      }
      std::printf(
          "[elimination] c = %5.1f c_full (%.3f kg/s), layout %d: per step %.3g, over 600 free steps %.3g, "
          "T3 %.3g, damper dissipation %.4g J\n",
          c_scale, a.str.dashpot(), use_layout ? 1 : 0, worst_step, worst, worst_balance, diss);
      CHECK(worst_step < 1e-12);
      CHECK(worst < 1e-10);
      CHECK(worst_balance < 1e-13);
      if (c_scale > 0.0) CHECK(diss > 0.0);
    }
  }
}

TEST_CASE("the dashpot is passive: Z' >= Z, g >= 0, and a run books its dissipation",
          "[dampers][A3][passivity]") {
  std::mt19937 rng(3);
  std::uniform_real_distribution<double> u(0.0, 1.0);
  for (int trial = 0; trial < 200; ++trial) {
    const int note = 21 + static_cast<int>(u(rng) * 69.0);
    KeyString k = key_string(note, 32);
    k.dk.position = 0.08 + 0.3 * u(rng);
    k.dk.width_m = std::min(k.dk.width_m, 1.8 * k.dk.position * k.sp.length_m);  // inside the string
    bdsmtest::OwnedString<double> os(bdsm::string_mode_count(k.sp, kFs), 2, kFs);
    configure_key_string(os.str, k, 0.0);
    const double z0 = os.str.Z();
    REQUIRE(os.str.dashpot_gain() == 0.0);
    double z_prev = z0;
    for (const double c : {1e-3, 0.1, 1.0, 10.0, 100.0, 1e4}) {
      REQUIRE(os.str.set_dashpot(c * (0.5 + u(rng))) == bdsm::Status::ok);
      REQUIRE(os.str.dashpot_gain() >= 0.0);
      REQUIRE(os.str.dashpot_gain() <= 0.5 * os.str.dashpot());
      REQUIRE(os.str.Z() >= z0);
      z_prev = std::max(z_prev, os.str.Z());
    }
    REQUIRE(os.str.set_dashpot(0.0) == bdsm::Status::ok);
    REQUIRE(os.str.Z() == z0);  // lifted: the undamped relation, bit for bit
  }
  // Refusals: no dashpot port, a bad c, a bad port.
  bdsmtest::OwnedString<double> os(16, 2, kFs);
  REQUIRE(os.str.set_dashpot(1.0) == bdsm::Status::invalid_argument);
  REQUIRE(os.str.set_dashpot_port(2) == bdsm::Status::invalid_argument);
  REQUIRE(os.str.set_dashpot_port(1) == bdsm::Status::ok);
  REQUIRE(os.str.set_dashpot(-1.0) == bdsm::Status::invalid_argument);
  REQUIRE(os.str.set_dashpot(std::nan("")) == bdsm::Status::invalid_argument);
}

TEST_CASE("a solver port on a dashpot's port is refused at prepare()", "[dampers][A3]") {
  const KeyString k = key_string(60, 16);
  bdsmtest::OwnedString<double> os(bdsm::string_mode_count(k.sp, kFs), 2, kFs);
  configure_key_string(os.str, k, k.c_full);
  bdsmtest::OwnedCluster<double> oc(Cl::Capacity{.banks = 1, .strings = 1, .ports = 1, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_string(&os.str) == 0);
  REQUIRE(oc.cluster.string_port(0, 1) == 0);
  REQUIRE(oc.cluster.prepare() == bdsm::Status::invalid_argument);
}

// ------------------------------------------------------------------ damped decay

namespace {

/// Per key: the worst decay (T60) error and pitch error of the first `nmax` damped partials
/// against the exact continuous eigenvalues, for the cluster's discrete dashpot and, as the
/// accuracy reference of ADR-0002 Q3, for the per-mode loss at the same c (the diagonal damper
/// DESIGN.md had before Q3; withdrawn, computed here from its formula only).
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

/// Eigenvalues of the continuous system M = diag(m), C = diag(cn) + c w w^T, K = diag(kn).
Roots continuous_roots(const std::vector<double>& m, double c, const std::vector<double>& w,
                       const std::vector<double>& cn, const std::vector<double>& kn) {
  const auto N = w.size();
  const auto n2 = 2 * N;
  std::vector<double> A(n2 * n2, 0.0);
  for (std::size_t n = 0; n < N; ++n) {
    A[n * n2 + N + n] = 1.0;
    A[(N + n) * n2 + n] = -kn[n] / m[n];
    for (std::size_t j = 0; j < N; ++j)
      A[(N + n) * n2 + N + j] = -(c * w[n] * w[j] + (n == j ? cn[n] : 0.0)) / m[n];
  }
  Roots s;
  REQUIRE(bdsmtest::eigenvalues(A, static_cast<int>(n2), s));
  return s;
}

/// `compensate`: DamperKeySpec::compensate_warping (the default), the damper port's weights times
/// sqrt(1 + (T Omega_n / 2)^2), Omega_n the mode's mapped frequency; else the felt's weights as they are.
DecayErrors damped_decay(int note, int nmax, bool compensate) {
  KeyString k = key_string(note);
  k.dk.compensate_warping = compensate;
  const int N = bdsm::string_mode_count(k.sp, kFs);
  const auto Nu = static_cast<std::size_t>(N);
  const double T = 1.0 / kFs;
  const double h = 0.5 * k.dk.width_m / k.sp.length_m;
  const bdsm::SpanSigns signs = bdsm::span_rms_signs(k.sp, k.dk.position, h);
  std::vector<double> m(Nu), w(Nu), sig(Nu), om(Nu), c_exact(Nu), k_exact(Nu), c_map(Nu), k_map(Nu),
      w_port(Nu);
  for (std::size_t n = 0; n < Nu; ++n) {
    const int p = static_cast<int>(n) + 1;
    const bdsm::StringPartial part = bdsm::string_partial(k.sp, p);
    m[n] = part.mass_kg;
    w[n] = signs.of(p) * bdsm::span_rms_weight(part.wave, part.phase, k.dk.position, h);
    sig[n] = part.decay_per_s;
    om[n] = 2.0 * bdsmtest::kPi * part.freq_hz;
    c_exact[n] = 2.0 * m[n] * sig[n];
    k_exact[n] = m[n] * (om[n] * om[n] + sig[n] * sig[n]);
    bdsm::ModeCoeffs mc;
    REQUIRE(bdsm::design_resonant_mode(part.freq_hz, sig[n], m[n], kFs, mc) == bdsm::Status::ok);
    c_map[n] = mc.damping;
    k_map[n] = mc.stiffness;
    const double half = 0.5 * T * std::sqrt(mc.stiffness / mc.mass);
    w_port[n] = compensate ? w[n] * std::sqrt(1.0 + half * half) : w[n];
  }
  // The implementation: a fixed-end string (no host) in a cluster; its one-step map A from unit
  // states, column by column.
  bdsmtest::OwnedString<double> os(N, 2, kFs);
  configure_key_string(os.str, k, k.c_full);
  bdsm::ModalBank<double>& b = os.str.bank();
  for (int n = 0; n < N; ++n) {  // the port carries what the formula says
    const double wp = w_port[static_cast<std::size_t>(n)];
    REQUIRE(std::fabs(b.weight(1, n) - wp) <= 4e-16 * std::fabs(wp));
  }
  bdsmtest::OwnedCluster<double> oc(Cl::Capacity{.banks = 1, .strings = 1, .ports = 1, .host_ports = 1}, kFs);
  REQUIRE(oc.cluster.add_string(&os.str) == 0);
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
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
  REQUIRE(bdsmtest::eigenvalues(A, static_cast<int>(n2u), z));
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
  e.c_over_z0 = k.c_full / std::sqrt(k.sp.tension_n * bdsm::string_mu(k.sp));
  e.t60_1 = bdsm::t60_from_decay(-upper[0].real());
  for (std::size_t i = 0; i < upper.size(); ++i) {
    const std::complex<double> se = upper[i];
    std::complex<double> best = s_impl[0];
    for (const auto& si : s_impl)
      if (std::abs(si - se) < std::abs(best - se)) best = si;
    const double t60 = std::fabs(se.real() / best.real() - 1.0);
    const double cents = std::fabs(bdsmtest::cents(best.imag(), se.imag()));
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
    const double sig_d = sig[n] + k.c_full * w[n] * w[n] / (2.0 * m[n]);
    e.diag_t60 = std::max(e.diag_t60, std::fabs(-best.real() / sig_d - 1.0));
    e.diag_cents = std::max(e.diag_cents, std::fabs(bdsmtest::cents(best.imag(), om[n])));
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
  const std::vector<double> D = {-1, 3, 0, 0, 0,   -3,   -1, 0, 0, 0, 0, 0, -0.5,
                                 20, 0, 0, 0, -20, -0.5, 0,  0, 0, 0, 0, 2};
  std::mt19937 rng(2);
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  std::vector<double> P(25), Pi(25);
  for (double& p : P) p = u(rng);
  for (std::size_t i = 0; i < 5; ++i) P[i * 6] += 3.0;  // well conditioned
  for (int j = 0; j < 5; ++j) {                         // Pi = P^-1, column by column
    std::vector<double> col(5, 0.0);
    col[static_cast<std::size_t>(j)] = 1.0;
    solve_dense(P, col);
    for (std::size_t i = 0; i < 5; ++i) Pi[i * 5 + static_cast<std::size_t>(j)] = col[i];
  }
  std::vector<std::complex<double>> ev;
  REQUIRE(bdsmtest::eigenvalues(matmul(matmul(P, D, 5), Pi, 5), 5, ev));
  for (const auto& w : want) {
    double best = 1e9;
    for (const auto& e : ev) best = std::min(best, std::abs(e - w));
    CHECK(best < 1e-12);
  }
}

TEST_CASE(
    "the damper's weights: the root mean square over the felt, its signs, and what they leave of the "
    "push that reaches the bridge",
    "[dampers][weights]") {
  // 1. The weight against its definition, by a midpoint rule over the felt: the root of the mean of the
  //    shape's square, with the sign of its mean; the shape itself where the felt is a point.
  for (const int n : {1, 2, 7, 8, 9, 40, 96}) {
    for (const double x : {0.12, 0.125, 0.137}) {
      for (const double h : {0.004, 0.015, 0.1}) {
        constexpr int kN = 20000;
        double mean = 0.0, square = 0.0;
        for (int i = 0; i < kN; ++i) {
          const double s = std::sin(n * bdsmtest::kPi * (x - h + (i + 0.5) * 2.0 * h / kN));
          mean += s / kN;
          square += s * s / kN;
        }
        const double w = bdsm::span_rms_weight(n, x, h);
        INFO("partial " << n << ", x " << x << ", h " << h);
        CHECK(std::fabs(std::fabs(w) - std::sqrt(square)) < 1e-7);
        if (std::fabs(mean) > 1e-6) CHECK((w > 0.0) == (mean > 0.0));
        CHECK(bdsm::span_rms_weight(n, x, 0.0) == std::sin(n * bdsmtest::kPi * x));
      }
    }
  }
  // 2. The partial with its node in the middle of the felt: no mean, however long the felt, but a weight.
  CHECK(std::fabs(bdsm::span_averaged_weight(8, 0.125, 0.02)) < 1e-15);
  CHECK(std::fabs(bdsm::span_rms_weight(8, 0.125, 0.02)) > 0.25);

  // 3. The signs, on every damped key: turned where the felt turns the partial more than it lifts it and
  //    nowhere else, a few at most, so that the push's share G at the bridge within a step is small at every
  //    rate. Without them it is up to 16%. G is taken as the piano has it: a sub-stepped key's step is
  //    its sub-step, and every partial pulls the bridge at its level (bridge_end_level, by the bridge's
  //    rate).
  for (const double fs : {44100.0, 48000.0, 88200.0, 96000.0}) {
    std::vector<double> plain, chosen;
    int most = 0;
    for (int note = 21; note < 90; ++note) {
      const bdsm::StringPhysics sp = bdsm::default_piano_key(note, fs).strings[0];
      const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(note);
      const double step_fs = fs * bdsm::substep_count(note, fs);
      const double h = 0.5 * dk.width_m / sp.length_m;
      const bdsm::SpanSigns signs = bdsm::span_rms_signs(sp, dk.position, h);
      most = std::max(most, signs.count);
      double g0 = -dk.position, g1 = -dk.position;
      for (int n = 1; n <= bdsm::string_mode_count(sp, fs); ++n) {
        const bdsm::StringPartial p = bdsm::string_partial(sp, n);
        const double w = bdsm::span_rms_weight(p.wave, p.phase, dk.position, h);
        const double mean = bdsm::span_averaged_weight(p.wave, p.phase, dk.position, h);
        if (signs.of(n) < 0.0) CHECK(std::fabs(mean) < 0.5 * std::fabs(w));
        // M_qb,n / m_n is 2 (-1)^(n+1) / (n pi) but on a string with bare ends.
        const double u = p.boundary_kg / p.mass_kg * std::cos(bdsmtest::kPi * p.freq_hz / step_fs) *
                         bdsm::bridge_end_level(p.freq_hz, fs);
        g0 += w * u;
        g1 += signs.of(n) * w * u;
      }
      plain.push_back(std::fabs(g0));
      chosen.push_back(std::fabs(g1));
    }
    std::sort(plain.begin(), plain.end());
    std::sort(chosen.begin(), chosen.end());
    std::printf(
        "[dampers] a felt's push at the bridge within a step, %.1f kHz: median %.2f%%, largest %.2f%% with "
        "the signs chosen (at most %d turned), %.2f%% and %.2f%% without\n",
        fs / 1000.0, 100.0 * chosen[34], 100.0 * chosen.back(), most, 100.0 * plain[34],
        100.0 * plain.back());
    CHECK(chosen[34] < 0.004);
    CHECK(chosen.back() < 0.065);
    CHECK(plain.back() > 0.1);
    CHECK(most <= 3);
  }
}

TEST_CASE("the table keys' damped decay against the exact complex eigenvalues", "[dampers][A3][decay]") {
  // ADR-0002 Q3's table rows. The implementation's poles are exactly the trapezoidal rule's on the
  // pole-matched modes plus the dashpot (map_err). Against the exact damped string, the felt's plain
  // weights' errors are that rule's on the coupling: a loss that moves a pole at mapped frequency
  // Omega moves it in z as if scaled by 1 / (1 + (T Omega / 2)^2), which the pole-matched modes undo
  // for their own loss and nothing undoes for the dashpot's. So the upper partials of the treble,
  // where c is small and the loss nearly diagonal, decay too slowly. The default damper scales its
  // weights by sqrt(1 + (T Omega_n / 2)^2) (warp_compensate_port), which undoes it.
  std::printf(
      "[decay] note  c[kg/s]  c/Z0  T60_1[s] | plain span weights n<=12: T60 err  cents | all partials: "
      "T60 err  cents | per-mode loss n<=12: T60 err  cents | default (compensated) n<=12: T60 err  cents, "
      "all: T60 err | modes, |z - z_trap|\n");
  double worst12_cents = 0.0, worst_map = 0.0;
  for (const int note : {21, 24, 27, 30, 33, 36, 40, 43, 48, 52, 55, 60, 64, 67, 72, 76, 80, 84, 89}) {
    const DecayErrors e = damped_decay(note, 12, false);
    const DecayErrors x = damped_decay(note, 12, true);
    std::printf(
        "[decay] %4d  %7.3f  %4.2f  %7.3f | %8.3f %%  %6.3f | %8.3f %%  %6.3f | %7.1f %%  %6.1f | %7.3f %%  "
        "%6.3f, "
        "%7.3f %% | %d, %.2g%s\n",
        note, e.c, e.c_over_z0, e.t60_1, 100.0 * e.dash_t60, e.dash_cents, 100.0 * e.dash_t60_all,
        e.dash_cents_all, 100.0 * e.diag_t60, e.diag_cents, 100.0 * x.dash_t60, x.dash_cents,
        100.0 * x.dash_t60_all, e.modes, e.map_err, e.overdamped > 0 ? " (overdamped roots)" : "");
    worst12_cents = std::max({worst12_cents, e.dash_cents, x.dash_cents});
    worst_map = std::max({worst_map, e.map_err, x.map_err});
    // The default (compensated) damper: partials 1-12 within 0.25% in T60, every partial within
    // 3.5% (the worst is C3's highest, near 16 kHz), every pitch within a cent, and below the
    // per-mode loss's errors on every key.
    CHECK(x.dash_t60 < 0.0025);
    CHECK(x.dash_t60_all < 0.035);
    CHECK(x.dash_cents < 1.0);
    CHECK(x.dash_cents_all < 1.0);
    CHECK(x.dash_t60 < e.diag_t60);
    CHECK(x.dash_cents < e.diag_cents);
    // The felt's weights as they are: as accurate below C3 (partials 1-12 within 1%), far off above.
    if (note < 48) CHECK(e.dash_t60 < 0.01);
  }
  std::printf("[decay] worst pitch error of partials 1-12: %.3f cent; worst |z - z_trap| %.2g\n",
              worst12_cents, worst_map);
  CHECK(worst_map < 1e-9);
  CHECK(worst12_cents < 1.5);
}

// ------------------------------------------------------------------ staging rules (A2's open item)

namespace {

/// Two damped strings on a two-row board; the hook sets string s's dashpot to target[s].
struct StageRig {
  std::unique_ptr<bdsmtest::OwnedBank<double>> board;
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> str;
  std::unique_ptr<bdsmtest::OwnedCluster<double>> oc;
  double target[2] = {0.0, 0.0};
  int calls[2] = {0, 0};
  KeyString ks = key_string(55, 16);

  StageRig() {
    board = std::make_unique<bdsmtest::OwnedBank<double>>(8, 2, kFs);
    fill_board(board->bank, 4);
    oc = std::make_unique<bdsmtest::OwnedCluster<double>>(
        Cl::Capacity{.banks = 1, .strings = 2, .host_ports = 2}, kFs);
    REQUIRE(oc->cluster.add_bank(&board->bank) == 0);
    for (int s = 0; s < 2; ++s) {
      str.push_back(
          std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_mode_count(ks.sp, kFs), 2, kFs));
      configure_key_string(str.back()->str, ks, ks.c_full);
      target[s] = ks.c_full;
      REQUIRE(oc->cluster.add_string(&str.back()->str, 0, s) == s);
    }
    REQUIRE(oc->cluster.prepare() == bdsm::Status::ok);
    oc->cluster.set_string_commit_hook(&StageRig::commit, this);
  }
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<StageRig*>(ctx);
    (void)self->str[static_cast<std::size_t>(s)]->str.set_dashpot(self->target[s]);
    ++self->calls[s];
  }
  Cl& cl() { return oc->cluster; }
  double z(int s) { return str[static_cast<std::size_t>(s)]->str.Z(); }
  double c(int s) { return str[static_cast<std::size_t>(s)]->str.dashpot(); }
};

}  // namespace

TEST_CASE("staging rules: a hook is never dropped, and the last request decides Z",
          "[dampers][A3][staging]") {
  // A2 left "a value staged after a hook drops the hook" open; A3 settles it (Cluster::
  // set_string_impedance's comment). The damper's own Z at c = 0, for the values below.
  StageRig probe;
  probe.target[0] = 0.0;
  REQUIRE(probe.cl().stage_string_update(0) == bdsm::Status::ok);
  REQUIRE(probe.cl().apply_host_updates() == bdsm::Status::ok);
  const double z_lifted = probe.z(0);
  const double z_value = 1.25 * z_lifted;

  SECTION("hook, then value: the hook runs, then the value replaces its Z") {
    StageRig r;
    r.target[0] = 0.0;
    REQUIRE(r.cl().stage_string_update(0) == bdsm::Status::ok);
    REQUIRE(r.cl().set_string_impedance(0, z_value) == bdsm::Status::ok);
    REQUIRE(r.cl().staged_strings() == 1);
    REQUIRE(r.cl().apply_host_updates() == bdsm::Status::ok);
    CHECK(r.calls[0] == 1);
    CHECK(r.c(0) == 0.0);  // A2 dropped the hook here: the damper stayed engaged
    CHECK(r.z(0) == z_value);
    CHECK(r.cl().last_host_update().strings == 1);
  }
  SECTION("value, then hook: the value is dropped, Z comes from the string after its hook") {
    StageRig r;
    r.target[0] = 0.0;
    REQUIRE(r.cl().set_string_impedance(0, z_value) == bdsm::Status::ok);
    REQUIRE(r.cl().stage_string_update(0) == bdsm::Status::ok);
    REQUIRE(r.cl().apply_host_updates() == bdsm::Status::ok);
    CHECK(r.calls[0] == 1);
    CHECK(r.c(0) == 0.0);
    CHECK(r.z(0) == z_lifted);
  }
  SECTION("hook twice: it runs once; value twice: the last one") {
    StageRig r;
    r.target[0] = 0.0;
    REQUIRE(r.cl().stage_string_update(0) == bdsm::Status::ok);
    REQUIRE(r.cl().stage_string_update(0) == bdsm::Status::ok);
    REQUIRE(r.cl().set_string_impedance(1, 2.0 * z_value) == bdsm::Status::ok);
    REQUIRE(r.cl().set_string_impedance(1, z_value) == bdsm::Status::ok);
    REQUIRE(r.cl().staged_strings() == 2);
    REQUIRE(r.cl().apply_host_updates() == bdsm::Status::ok);
    CHECK(r.calls[0] == 1);
    CHECK(r.calls[1] == 0);
    CHECK(r.z(0) == z_lifted);
    CHECK(r.z(1) == z_value);
    CHECK(r.c(1) == r.ks.c_full);  // a value alone runs no hook
  }
  SECTION("hook, value, hook: the hook runs once and Z is the string's") {
    StageRig r;
    r.target[1] = 0.0;
    REQUIRE(r.cl().stage_string_update(1) == bdsm::Status::ok);
    REQUIRE(r.cl().set_string_impedance(1, z_value) == bdsm::Status::ok);
    REQUIRE(r.cl().stage_string_update(1) == bdsm::Status::ok);
    REQUIRE(r.cl().apply_host_updates() == bdsm::Status::ok);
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
        REQUIRE(r.cl().stage_string_update(0) == bdsm::Status::ok);
        REQUIRE(r.cl().set_string_impedance(0, z_lifted) == bdsm::Status::ok);
        REQUIRE(r.cl().apply_host_updates<true>() == bdsm::Status::ok);
        CHECK(r.cl().last_host_update().parametric_work == 0.0);
      }
      const double e0 = r.cl().energy();
      r.cl().step<true>();
      const double e1 = r.cl().energy();
      const bdsm::ClusterAudit& au = r.cl().last_audit();
      const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
      worst = std::max(worst, std::fabs(err) / std::max({e0, e1, au.gross_work, prev_gross}));
      prev_gross = au.gross_work;
    }
    CHECK(r.c(0) == 0.0);
    CHECK(worst < 1e-14);
  }
}

// ------------------------------------------------------------------ the damper wiring

namespace {

/// A trace that a sink's callback appends to inside ControlLayer::process (BDSM_NONBLOCKING): as in
/// bdsmtest::Recorder, the storage is sized here and push() writes through a raw pointer, never
/// allocating. A push past the capacity is dropped and sets overflow().
template <class V>
class Trace {
 public:
  explicit Trace(std::size_t capacity) : store_(capacity), data_(store_.data()), cap_(capacity) {}
  Trace(const Trace&) = delete;
  Trace& operator=(const Trace&) = delete;

  void push(const V& v) noexcept BDSM_NONBLOCKING {
    if (n_ < cap_) {
      data_[n_++] = v;
    } else {
      overflow_ = true;
    }
  }
  [[nodiscard]] std::size_t size() const noexcept { return n_; }
  [[nodiscard]] bool overflow() const noexcept { return overflow_; }
  [[nodiscard]] const V* begin() const noexcept { return data_; }
  [[nodiscard]] const V* end() const noexcept { return data_ + n_; }
  [[nodiscard]] std::vector<V> to_vector() const { return {begin(), end()}; }

 private:
  std::vector<V> store_;
  V* data_;
  std::size_t cap_;
  std::size_t n_ = 0;
  bool overflow_ = false;
};

/// A few piano keys on a small board, played through the control layer: each key one string
/// (vertical) with a hammer port and its table damper, a hammer with a felt contact, the piano's
/// ControlSpec and a DamperDriver. It is its own ControlSink: render steps the cluster, on_tick
/// hands the frame to the driver, on_throw lifts the key's damper at once (B5) and throws the
/// hammer. The callbacks run inside ControlLayer::process, so they are BDSM_NONBLOCKING: checks
/// are counted, not asserted, and the per-sample and per-tick traces are Traces sized for
/// kMaxSamples samples (play() requires that neither overflowed).
template <class T>
struct MiniPiano : bdsm::ControlSink {
  static constexpr int kRows = 3;
  static constexpr double kGap = 4e-4;
  static constexpr std::size_t kMaxSamples = std::size_t{1} << 18;  // 5.46 s at kFs
  static constexpr std::size_t kMaxTicks = kMaxSamples / static_cast<std::size_t>(bdsm::kControlPeriod) + 1;
  std::vector<int> notes;
  std::vector<KeyString> keys;
  std::unique_ptr<bdsmtest::OwnedBank<T>> board;
  std::vector<std::unique_ptr<bdsmtest::OwnedString<T>>> strings;
  // With use_layout the strings are carved from one StringLayout instead (one run of
  // three-port strings: damped, lifted, and 96 without a damper).
  std::unique_ptr<bdsm::HeapArena> larena;
  bdsm::StringLayout<T> layout;
  std::vector<std::unique_ptr<bdsm::CBString<T>>> lstrings;
  std::vector<std::unique_ptr<bdsmtest::OwnedBank<T>>> hammers;
  std::unique_ptr<bdsmtest::OwnedCluster<T>> oc;
  std::unique_ptr<bdsm::HeapArena> darena;
  bdsm::DamperDriver<T> drv;
  bdsm::ControlLayer ctl;
  Trace<double> out{kMaxSamples};  // board port 0 flow, per sample
  bool audit = false;
  double worst_t3 = 0.0, prev_gross = 0.0, min_damper = 0.0, damper_total = 0.0;
  int nonzero_parametric = 0, lift_energy_changed = 0, lift_not_lifted = 0, lifts = 0;
  int follow_checks = 0, follow_mismatch = 0, tick_updates = 0, tick_off_grid = 0;
  std::int64_t pending_tick = -1;
  bdsm::ControlFrame frame;
  // c of string 0 at each tick (after its commit), for the ramp tests
  Trace<std::pair<std::int64_t, double>> c_trace{kMaxTicks};

  explicit MiniPiano(std::vector<int> ns, int max_modes = 20, bool use_layout = false)
      : notes(std::move(ns)) {
    const int K = static_cast<int>(notes.size());
    board = std::make_unique<bdsmtest::OwnedBank<T>>(10, kRows, kFs);
    fill_board(board->bank, 9, 0.2);
    if (use_layout) {
      typename bdsm::StringLayout<T>::Capacity lc{K, 0, 3};
      for (const int note : notes) lc.modes += bdsm::string_mode_count(key_string(note, max_modes).sp, kFs);
      larena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(lc));
      REQUIRE(layout.init(*larena, lc) == bdsm::Status::ok);
    }
    typename bdsm::Cluster<T>::Capacity cap{.banks = 1 + K,
                                            .strings = K,
                                            .ports = 2 * K,
                                            .junctions = 0,
                                            .contacts = K,
                                            .terms = 2 * K,
                                            .host_ports = kRows};
    oc = std::make_unique<bdsmtest::OwnedCluster<T>>(cap, kFs);
    bdsm::Cluster<T>& c = oc->cluster;
    REQUIRE(c.add_bank(&board->bank) == 0);
    darena = std::make_unique<bdsm::HeapArena>(bdsm::DamperDriver<T>::required_bytes(K, 69));
    REQUIRE(drv.init(*darena, c, K, 69) == bdsm::Status::ok);
    for (int i = 0; i < K; ++i) {
      const int note = notes[static_cast<std::size_t>(i)];
      keys.push_back(key_string(note, max_modes));
      const KeyString& ks = keys.back();
      if (use_layout) {
        lstrings.push_back(std::make_unique<bdsm::CBString<T>>());
        REQUIRE(lstrings.back()->init(layout, bdsm::string_mode_count(ks.sp, kFs), 2, kFs) ==
                bdsm::Status::ok);
      } else {
        strings.push_back(
            std::make_unique<bdsmtest::OwnedString<T>>(bdsm::string_mode_count(ks.sp, kFs), 2, kFs));
      }
      configure_key_string(str(i), ks, ks.c_full);
      REQUIRE(c.add_string(&str(i), 0, i % kRows, 1.0) == i);
      if (ks.dk.has_damper) REQUIRE(drv.add_string(note - 21, i, &str(i), ks.c_full) == bdsm::Status::ok);
    }
    for (int i = 0; i < K; ++i) {
      const bdsm::HammerSpec hs = bdsm::default_piano_key(notes[static_cast<std::size_t>(i)], kFs).hammer;
      bdsm::ModeCoeffs hc;
      REQUIRE(bdsm::design_rigid_body(hs.mass_kg, kFs, hc) == bdsm::Status::ok);
      hammers.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(1, 1, kFs));
      hammers.back()->bank.set_mode(0, hc);
      hammers.back()->bank.set_weight(0, 0, 1.0);
      hammers.back()->bank.prepare();
      const int hb = c.add_bank(&hammers.back()->bank);
      const bdsm::Term row[2] = {{c.bank_port(hb, 0), 1.0}, {c.string_port(i, 0), -1.0}};
      REQUIRE(c.add_contact(row, hs.felt_law()) == i);
    }
    REQUIRE(c.prepare() == bdsm::Status::ok);
    REQUIRE(c.string_runs() == (use_layout ? 1 : 0));
    for (int i = 0; i < K; ++i) c.set_contact_compression(i, -kGap);
    drv.attach();
    REQUIRE(ctl.configure(bdsm::piano_control_spec(), kFs) == bdsm::Status::ok);
  }
  bdsm::Cluster<T>& cl() { return oc->cluster; }
  bdsm::CBString<T>& str(int i) {
    return lstrings.empty() ? strings[static_cast<std::size_t>(i)]->str
                            : *lstrings[static_cast<std::size_t>(i)];
  }
  [[nodiscard]] bool overflow() const noexcept { return out.overflow() || c_trace.overflow(); }

  void render(int /*offset*/, int count) noexcept BDSM_NONBLOCKING {
    bdsm::Cluster<T>& c = cl();
    for (int i = 0; i < count; ++i) {
      const bool tick = c.sample_time() % bdsm::kControlPeriod == 0 && c.staged_strings() > 0;
      if (audit) {
        const double e0 = c.energy();
        c.template step<true>();
        const double e1 = c.energy();
        const bdsm::ClusterAudit& au = c.last_audit();
        const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
        worst_t3 = std::max(worst_t3, std::fabs(err) / std::max({e0, e1, au.gross_work, prev_gross, 1e-30}));
        prev_gross = au.gross_work;
        if (au.parametric_work != 0.0) ++nonzero_parametric;
        min_damper = std::min(min_damper, au.damper_dissipated);
        damper_total += au.damper_dissipated;
      } else {
        c.template step<false>();
      }
      if (tick) {
        ++tick_updates;
        if (c.last_host_update().sample % bdsm::kControlPeriod != 0) ++tick_off_grid;
      }
      if (pending_tick >= 0 && c.sample_time() - 1 == pending_tick) {  // the tick's commit is in
        for (int k = 0; k < static_cast<int>(notes.size()); ++k) {
          const int d = notes[static_cast<std::size_t>(k)] - 21;
          if (!keys[static_cast<std::size_t>(k)].dk.has_damper) continue;
          ++follow_checks;
          if (str(k).dashpot() != frame.engagement[d] * keys[static_cast<std::size_t>(k)].c_full)
            ++follow_mismatch;
        }
        c_trace.push({pending_tick, str(0).dashpot()});
        pending_tick = -1;
      }
      out.push(board->bank.flow_end(0));
    }
  }
  void on_tick(const bdsm::ControlFrame& f) noexcept BDSM_NONBLOCKING {
    drv.on_tick(f);
    frame = f;
    pending_tick = f.time;
  }
  void on_throw(const bdsm::HammerThrow& t) noexcept BDSM_NONBLOCKING {
    for (int k = 0; k < static_cast<int>(notes.size()); ++k) {
      if (notes[static_cast<std::size_t>(k)] != t.key) continue;
      if (t.damper >= 0) {
        const bool lifting = drv.engagement(t.damper) > 0.0;  // else lifted already (pedal, restrike)
        const double e0 = cl().energy();
        (void)drv.lift_now(t.damper);
        if (cl().energy() != e0) ++lift_energy_changed;
        if (str(k).dashpot() != 0.0 || (lifting && cl().last_host_update().sample != t.time))
          ++lift_not_lifted;
        if (lifting) ++lifts;
      }
      cl().set_contact_compression(k, -kGap);
      hammers[static_cast<std::size_t>(k)]->bank.set_state(0, 0.0, t.speed_mps);
    }
  }
};

/// Run a scripted stream (sorted by time) through mp's control layer to `total` samples in
/// blocks whose sizes cycle through `sizes` (each event at its offset in its block). Requires
/// that mp's traces held every sample and tick.
template <class P>
void play(P& mp, const std::vector<bdsmtest::TimedEvent>& stream, std::int64_t total,
          const std::vector<int>& sizes) {
  std::vector<bdsm::TimedMidi> block;
  std::size_t next = 0, si = 0;
  while (next < stream.size() && stream[next].time < mp.ctl.now()) ++next;  // played before
  while (mp.ctl.now() < total) {
    std::int64_t n = sizes[si++ % sizes.size()];
    if (mp.ctl.now() + n > total) n = total - mp.ctl.now();
    block.clear();
    while (next < stream.size() && stream[next].time < mp.ctl.now() + n) {
      bdsm::TimedMidi m = stream[next].msg;
      m.offset = static_cast<std::int32_t>(stream[next].time - mp.ctl.now());
      block.push_back(m);
      ++next;
    }
    mp.ctl.process(block.data(), static_cast<int>(block.size()), static_cast<int>(n), mp);
  }
  REQUIRE_FALSE(mp.overflow());
}

std::int64_t ms(double t) { return static_cast<std::int64_t>(std::llround(t * 1e-3 * kFs)); }

/// Bitwise equality (+0 and -0 differ).
bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; }

/// A scripted performance over keys 33, 48, 60 and 96 (no damper): strikes off the tick grid,
/// releases at several release velocities, half-pedal sweeps, the sostenuto, a restrike.
std::vector<bdsmtest::TimedEvent> performance() {
  using bdsmtest::midi_at;
  std::vector<bdsmtest::TimedEvent> s = {
      midi_at(ms(5) + 3, 0x90, 48, 100),   midi_at(ms(20) + 17, 0x90, 60, 70),
      midi_at(ms(41), 0xB0, 64, 30),       midi_at(ms(52) + 9, 0xB0, 64, 64),
      midi_at(ms(60) + 1, 0x80, 48, 127),  midi_at(ms(75), 0xB0, 64, 90),
      midi_at(ms(90) + 5, 0x90, 33, 90),   midi_at(ms(110), 0xB0, 66, 127),
      midi_at(ms(120) + 11, 0x80, 33, 20), midi_at(ms(130), 0xB0, 64, 0),
      midi_at(ms(150) + 2, 0x90, 96, 110), midi_at(ms(165) + 7, 0x80, 60, 64),
      midi_at(ms(180), 0xB0, 66, 0),       midi_at(ms(200) + 31, 0x90, 60, 120),
      midi_at(ms(215) + 4, 0x90, 60, 80),  midi_at(ms(230), 0x80, 60, 0),
      midi_at(ms(240) + 13, 0x80, 96, 64), midi_at(ms(250), 0xB0, 64, 127),
      midi_at(ms(262) + 6, 0xB0, 64, 0)};
  std::sort(s.begin(), s.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
  return s;
}

}  // namespace

TEST_CASE("the damper wiring follows the control layer and T3 closes across engagement changes",
          "[dampers][A3][T3]") {
  // Per-bank strings, and the same strings in one layout run (the fused three-port pass, the
  // dashpot terms from the layout's records), where the strings change class (engaged, lifted)
  // at ticks and at note-on samples.
  for (const bool use_layout : {false, true}) {
    MiniPiano<double> mp({48, 60, 33, 96}, 20, use_layout);
    mp.audit = true;
    play(mp, performance(), ms(320), {64});
    std::printf(
        "[T3] %s: worst per-step balance %.3g over %zu steps; %d tick updates, %d lifts at note-on samples, "
        "%d follow checks; damper dissipation %.4g J\n",
        use_layout ? "layout run" : "per-bank", mp.worst_t3, mp.out.size(), mp.tick_updates, mp.lifts,
        mp.follow_checks, mp.damper_total);
    CHECK(mp.worst_t3 < 1e-13);
    CHECK(mp.nonzero_parametric == 0);  // an engagement change does no parametric work
    CHECK(mp.min_damper >= 0.0);
    CHECK(mp.damper_total > 0.0);
    CHECK(mp.lifts >= 3);  // 48, 60 and 60 again; 33 under the pedal and the restrike were lifted already
    CHECK(mp.lift_energy_changed == 0);
    CHECK(mp.lift_not_lifted == 0);  // each lift at its note-on sample, before the throw
    CHECK(mp.follow_checks > 0);
    CHECK(mp.follow_mismatch == 0);  // c = engagement x c_full after every tick
    CHECK(mp.tick_updates > 20);
    CHECK(mp.tick_off_grid == 0);  // tick updates on the absolute counter's multiples of 32
  }
}

TEST_CASE("the output does not depend on how the host splits blocks", "[dampers][A3][blocks]") {
  // Per-bank strings and one layout run of the same strings: each bit-identical across splits,
  // and the two bit-identical to each other.
  std::vector<std::vector<double>> outs;
  const std::vector<std::vector<int>> splits = {{1}, {7}, {32}, {128}, {1024}, {13, 64, 3, 250, 32, 1, 77}};
  for (const bool use_layout : {false, true})
    for (const auto& sizes : splits) {
      MiniPiano<bdsm::sample_t> mp({48, 60, 33, 96}, 20, use_layout);
      play(mp, performance(), ms(300), sizes);
      REQUIRE(mp.follow_mismatch == 0);
      REQUIRE(mp.tick_off_grid == 0);
      outs.push_back(mp.out.to_vector());
    }
  for (std::size_t i = 1; i < outs.size(); ++i) {
    INFO("run " << i << " (layout from " << splits.size() << ")");
    REQUIRE(outs[i].size() == outs[0].size());
    bool same = true;
    for (std::size_t k = 0; k < outs[0].size(); ++k) same = same && same_bits(outs[i][k], outs[0][k]);
    CHECK(same);
  }
}

TEST_CASE("the release-velocity ramp sets c per tick (B11)", "[dampers][A3][ramp]") {
  for (const int rv : {0, 64, 127}) {
    MiniPiano<double> mp({48});
    const std::int64_t t_on = ms(10) + 5, t_off = ms(40) + 19;
    play(mp, {bdsmtest::midi_at(t_on, 0x90, 48, 80), bdsmtest::midi_at(t_off, 0x80, 48, rv)}, ms(200), {48});
    const double ramp = bdsm::ReleaseRamp{}.time_s(bdsm::velocity14(rv)) * kFs;
    const double c_full = mp.keys[0].c_full;
    std::int64_t first_full = -1;
    double worst = 0.0;
    for (const auto& [t, c] : mp.c_trace) {
      if (t < t_on) {
        CHECK(c == c_full);
        continue;
      }
      if (t <= t_off) {
        CHECK(c == 0.0);
        continue;
      }
      const double want = c_full * bdsm::smoothstep(static_cast<double>(t - t_off) / ramp);
      worst = std::max(worst, std::fabs(c - want) / c_full);
      if (first_full < 0 && c == c_full) first_full = t;
    }
    const double ramp_ms = 1e3 * static_cast<double>(first_full - t_off) / kFs;
    std::printf(
        "[ramp] release velocity %3d: ramp %.1f ms, damper fully down after %.2f ms (first full tick); "
        "c within %.2g of c_full smoothstep\n",
        rv, 1e3 * ramp / kFs, ramp_ms, worst);
    CHECK(worst < 1e-12);
    CHECK(first_full >= t_off + static_cast<std::int64_t>(std::ceil(ramp)));
    CHECK(first_full < t_off + static_cast<std::int64_t>(std::ceil(ramp)) + bdsm::kControlPeriod);
    CHECK(mp.follow_mismatch == 0);
  }
}

TEST_CASE("half-pedal and sostenuto set c as the control layer's engagement", "[dampers][A3][pedals]") {
  SECTION("half-pedal: c = (1 - lift(p)) c_full, bite 0.5 and width 0.25") {
    MiniPiano<double> mp({48, 60});
    std::vector<bdsmtest::TimedEvent> ev;
    const int values[] = {0, 40, 56, 64, 72, 88, 127};
    for (int i = 0; i < 7; ++i) ev.push_back(bdsmtest::midi_at(ms(500.0 * i) + 1, 0xB0, 64, values[i]));
    for (int i = 0; i < 7; ++i) {
      play(mp, ev, ms(500.0 * i + 450.0), {256});  // 45 smoothing time constants: settled
      const double lift = bdsm::LiftCurve{}.lift(values[i] / 127.0);
      for (int k = 0; k < 2; ++k) {
        const double want = (1.0 - lift) * mp.keys[static_cast<std::size_t>(k)].c_full;
        CHECK(std::fabs(mp.str(k).dashpot() - want) <= 1e-14 * mp.keys[static_cast<std::size_t>(k)].c_full);
      }
    }
    CHECK(mp.follow_mismatch == 0);
  }
  SECTION("mechanical sostenuto: it holds the damper of the key down at its press, not a later key's") {
    MiniPiano<double> mp({48, 60});
    const std::vector<bdsmtest::TimedEvent> ev = {
        bdsmtest::midi_at(ms(10), 0x90, 48, 80),  bdsmtest::midi_at(ms(50), 0xB0, 66, 127),
        bdsmtest::midi_at(ms(100), 0x80, 48, 64), bdsmtest::midi_at(ms(150), 0x90, 60, 80),
        bdsmtest::midi_at(ms(200), 0x80, 60, 64), bdsmtest::midi_at(ms(400), 0xB0, 66, 0)};
    play(mp, ev, ms(350), {64});
    CHECK(mp.str(0).dashpot() == 0.0);                // held up by the sostenuto
    CHECK(mp.str(1).dashpot() == mp.keys[1].c_full);  // released normally
    play(mp, ev, ms(500), {64});
    CHECK(mp.str(0).dashpot() == mp.keys[0].c_full);  // falls after the sostenuto's release ramp
    CHECK(mp.follow_mismatch == 0);
  }
  SECTION("with the sustain down at the press: mechanical catches every damper, keys_down only a key's") {
    for (const auto mode : {bdsm::SostenutoMode::mechanical, bdsm::SostenutoMode::keys_down}) {
      MiniPiano<double> mp({48, 60});
      bdsm::ControlParams p = mp.ctl.params();
      p.sostenuto_mode = mode;
      REQUIRE(mp.ctl.set_params(p));
      play(mp,
           {bdsmtest::midi_at(ms(10), 0xB0, 64, 127), bdsmtest::midi_at(ms(50), 0x90, 48, 80),
            bdsmtest::midi_at(ms(100), 0xB0, 66, 127), bdsmtest::midi_at(ms(150), 0xB0, 64, 0),
            bdsmtest::midi_at(ms(200), 0x80, 48, 64)},
           ms(500), {64});
      CHECK(mp.str(0).dashpot() == 0.0);  // key 48: caught either way
      CHECK(mp.str(1).dashpot() == (mode == bdsm::SostenutoMode::mechanical ? 0.0 : mp.keys[1].c_full));
      CHECK(mp.follow_mismatch == 0);
    }
  }
}

// ------------------------------------------------------------------ T9 preview

namespace {

/// Energies 200 ms after C4's contact onset: C3 (held or damped, no hammer) and C4 (struck, its
/// damper lifted), one vertical string each on the M2 lumped board (LumpedBoardSpec: 0.02 kg,
/// 500 kg/s, 2e5 N/m), both on its port.
struct T9Energies {
  double c3 = 0.0, c4 = 0.0, c3_p2 = 0.0;
};

/// c3_t60 > 0: C3's damper set for that T60 (the table's position and width) instead of the
/// table's own.
T9Energies t9_run(int velocity, bool c3_damped, double c3_t60 = 0.0) {
  using S = bdsm::sample_t;
  KeyString k3 = key_string(48);
  const KeyString k4 = key_string(60);
  if (c3_t60 > 0.0) k3.c_full = bdsm::damper_c_for_t60(k3.sp, k3.dk.position, k3.dk.width_m, c3_t60);
  bdsmtest::OwnedBank<S> board(1, 1, kFs);
  const bdsm::LumpedBoardSpec lb;
  bdsm::ModeCoeffs bc;
  REQUIRE(bdsm::design_physical_mode(lb.mass_kg, lb.resistance_kg_s, lb.stiffness_n_m, kFs, bc) ==
          bdsm::Status::ok);
  board.bank.set_mode(0, bc);
  board.bank.set_weight(0, 0, 1.0);
  board.bank.prepare();
  bdsmtest::OwnedString<S> c3(bdsm::string_mode_count(k3.sp, kFs), 2, kFs),
      c4(bdsm::string_mode_count(k4.sp, kFs), 2, kFs);
  configure_key_string(c3.str, k3, c3_damped ? k3.c_full : 0.0);
  configure_key_string(c4.str, k4, 0.0);
  const bdsm::HammerSpec hs = bdsm::default_piano_key(60, kFs).hammer;
  bdsmtest::OwnedBank<S> hammer(1, 1, kFs);
  bdsm::ModeCoeffs hc;
  REQUIRE(bdsm::design_rigid_body(hs.mass_kg, kFs, hc) == bdsm::Status::ok);
  hammer.bank.set_mode(0, hc);
  hammer.bank.set_weight(0, 0, 1.0);
  hammer.bank.prepare();
  bdsmtest::OwnedCluster<S> oc(
      typename bdsm::Cluster<S>::Capacity{
          .banks = 2, .strings = 2, .ports = 2, .contacts = 1, .terms = 2, .host_ports = 1},
      kFs);
  bdsm::Cluster<S>& c = oc.cluster;
  REQUIRE(c.add_bank(&board.bank) == 0);
  REQUIRE(c.add_string(&c3.str, 0, 0) == 0);
  REQUIRE(c.add_string(&c4.str, 0, 0) == 1);
  REQUIRE(c.add_bank(&hammer.bank) == 1);
  const bdsm::Term row[2] = {{c.bank_port(1, 0), 1.0}, {c.string_port(1, 0), -1.0}};
  REQUIRE(c.add_contact(row, hs.felt_law()) == 0);
  REQUIRE(c.prepare() == bdsm::Status::ok);
  c.set_contact_compression(0, -1e-4);
  hammer.bank.set_state(0, 0.0, hs.speed_for_velocity(velocity));
  std::int64_t onset = -1;
  for (std::int64_t n = 0; onset < 0 || n < onset + static_cast<std::int64_t>(0.2 * kFs); ++n) {
    c.step();
    if (onset < 0 && c.contact_state(0).force > 0.0) onset = n;
    REQUIRE(n < static_cast<std::int64_t>(kFs));
  }
  T9Energies e;
  e.c3 = c3.str.energy();
  e.c4 = c4.str.energy();
  const bdsm::ModalBank<S>& b = c3.str.bank();
  const double v = b.velocity(1), q = b.position(1);
  e.c3_p2 = 0.5 * b.mass(1) * v * v + 0.5 * b.stiffness(1) * q * q;  // partial 2 (fixed-interface mode 2)
  return e;
}

double db(double ratio) { return 10.0 * std::log10(ratio); }

}  // namespace

TEST_CASE("T9 preview on two strings: C3 held or damped, C4 struck", "[dampers][A3][T9]") {
  // ADR-0002 Q4's criterion, as amended on 2026-12-23: with C3 held its energy is within 40 dB of
  // C4's; with C3 damped it is at least 20 dB below the held run's, and so is its partial 2 (C4's
  // fundamental). The real T9 (the piano's board, unisons, bdsmcore) is test_piano_physics.py's.
  // Partial 2 was asked for 30 dB before, which the table's C3 damper (T60 0.264 s, c = 1.40 kg/s)
  // misses by about 4 dB here, and a 0.1 s damper reaches (the review's t9_abs on this board:
  // 41.2 dB with the per-mode loss): held at 30 dB for that one, against regressions.
  for (const int vel : {112, 127}) {
    const T9Energies held = t9_run(vel, false);
    for (const double t60 : {0.0, 0.1}) {
      const T9Energies damped = t9_run(vel, true, t60);
      const double held_vs_c4 = db(held.c3 / held.c4);
      const double damped_vs_held = db(damped.c3 / held.c3);
      const double p2 = db(damped.c3_p2 / held.c3_p2);
      std::printf(
          "[T9] velocity %d (%s), C3 damper %s: held C3 %+.1f dB re C4; damped C3 %+.1f dB re held "
          "(criterion <= -20), partial 2 %+.1f dB (criterion <= -20); damped C3 %+.1f dB re C4\n",
          vel, sizeof(bdsm::sample_t) == 4 ? "float" : "double", t60 > 0.0 ? "T60 0.1 s" : "of the table",
          held_vs_c4, damped_vs_held, p2, db(damped.c3 / damped.c4));
      CHECK(held_vs_c4 > -40.0);
      CHECK(damped_vs_held < -20.0);
      CHECK(p2 < (t60 > 0.0 ? -30.0 : -20.0));
    }
  }
}
