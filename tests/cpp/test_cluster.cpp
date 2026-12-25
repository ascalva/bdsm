// Cluster: Craig-Bampton strings on hosts, rigid and spring-damper junctions, T2 energy drift,
// topology validation, boundary synchronization, sleep and wake under the T3 audit.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <span>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/fp.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "test_util.hpp"

using bdsmtest::kPi;

namespace {

// Log-magnitude spectrum (Hann window, 4x zero padding) with peak lookup by
// parabolic interpolation.
struct Spectrum {
  std::vector<double> mag;
  double df = 1.0;

  Spectrum(const std::vector<double>& x, double fs) {
    std::size_t n = 1;
    while (n < 4 * x.size()) n <<= 1;
    std::vector<std::complex<double>> buf(n);
    for (std::size_t i = 0; i < x.size(); ++i) {
      const double w =
          0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(x.size() - 1));
      buf[i] = x[i] * w;
    }
    for (std::size_t i = 1, j = 0; i < n; ++i) {
      std::size_t bit = n >> 1;
      for (; j & bit; bit >>= 1) j ^= bit;
      j ^= bit;
      if (i < j) std::swap(buf[i], buf[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
      const double ang = -2.0 * kPi / static_cast<double>(len);
      const std::complex<double> wl(std::cos(ang), std::sin(ang));
      for (std::size_t i = 0; i < n; i += len) {
        std::complex<double> w(1.0, 0.0);
        for (std::size_t k = 0; k < len / 2; ++k) {
          const auto u = buf[i + k];
          const auto v = buf[i + k + len / 2] * w;
          buf[i + k] = u + v;
          buf[i + k + len / 2] = u - v;
          w *= wl;
        }
      }
    }
    mag.resize(n / 2);
    for (std::size_t i = 0; i < n / 2; ++i) mag[i] = std::log(std::abs(buf[i]) + 1e-300);
    df = fs / static_cast<double>(n);
  }

  /// Frequency of the strongest peak within f_expect * (1 +/- rel).
  [[nodiscard]] double peak_near(double f_expect, double rel) const {
    const auto lo = static_cast<std::size_t>(std::max(2.0, f_expect * (1.0 - rel) / df));
    const auto hi = std::min(mag.size() - 3, static_cast<std::size_t>(f_expect * (1.0 + rel) / df));
    std::size_t best = lo;
    for (std::size_t i = lo; i <= hi; ++i)
      if (mag[i] > mag[best]) best = i;
    const double a = mag[best - 1], b = mag[best], c = mag[best + 1];
    const double p = 0.5 * (a - c) / (a - 2.0 * b + c);
    return (static_cast<double>(best) + p) * df;
  }
};

// Roots of tan z = beta / z (string fixed at 0, free mass at L).
std::vector<double> mass_loaded_roots(double beta, int count) {
  std::vector<double> roots;
  for (int k = 0; k < count; ++k) {
    double lo = k * kPi + 1e-12, hi = k * kPi + 0.5 * kPi - 1e-12;
    for (int it = 0; it < 200; ++it) {
      const double mid = 0.5 * (lo + hi);
      const double g = std::tan(mid) - beta / mid;
      (g > 0.0 ? hi : lo) = mid;
    }
    roots.push_back(0.5 * (lo + hi));
  }
  return roots;
}

bdsm::StringPhysics ideal_string(double f0, double length) {
  bdsm::StringPhysics s;
  s.length_m = length;
  s.core_diameter_m = 1.0e-3;
  s.youngs_pa = 0.0;  // B = 0: ideal string
  s.b1 = 0.0;
  s.b2 = 0.0;
  s.tension_n = bdsm::string_tension_for_f0(s, f0);
  return s;
}

void set_physical_mode(bdsm::ModalBank<double>& bank, double mass, double damping, double stiffness,
                       double fs) {
  bdsm::ModeCoeffs c;
  REQUIRE(bdsm::design_physical_mode(mass, damping, stiffness, fs, c) == bdsm::Status::ok);
  bank.set_mode(0, c);
  for (int p = 0; p < bank.ports(); ++p) bank.set_weight(p, 0, 1.0);
  bank.prepare();
}

void set_resonant_modes(bdsm::ModalBank<double>& bank, std::initializer_list<double> freqs,
                        std::initializer_list<double> weights, double sigma, double mass, double fs) {
  int n = 0;
  auto w = weights.begin();
  for (double f : freqs) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(f, sigma, mass, fs, c) == bdsm::Status::ok);
    bank.set_mode(n, c);
    for (int p = 0; p < bank.ports(); ++p)
      bank.set_weight(p, n, *w * (p == 0 ? 1.0 : std::cos(1.3 * (n + p))));
    ++n;
    ++w;
  }
  bank.prepare();
}

// Largest deviation of G_i from the analytic Craig-Bampton value of a string with
// M_qb,n = mu L (-1)^(n+1) / (n pi), interior weights sin(n pi x_i) and psi_i = x_i:
//   G_i = sum_n 2 (-1)^(n+1) sin(n pi x_i) / (n pi Delta_n) - x_i,
// with the bank's own warping factors 1 / Delta_n = y0_n m_n / T.
double g_deviation(const bdsm::CBString<double>& s, const double* pos, double fs) {
  double worst = 0.0;
  for (int i = 0; i < s.interior_ports(); ++i) {
    const double x = pos[i];
    double series = 0.0;
    for (int k = 0; k < s.bank().modes(); ++k) {
      const int n = k + 1;
      const double inv_delta = s.bank().y0(k) * s.bank().mass(k) * fs;
      series += 2.0 * (n % 2 == 1 ? 1.0 : -1.0) * std::sin(n * kPi * x) / (n * kPi) * inv_delta;
    }
    worst = std::fmax(worst, std::fabs(s.G(i) - (series - x)));
  }
  return worst;
}

// The two coupling mutants of the review (conf08): M_qb > 0 for every n (the sign of the
// even modes lost), or psi = 0. Both keep M_qb^2, so the boundary constants, the free-mass
// eigenfrequencies and every energy audit stay unchanged.
enum class CbMutant { none, mqb_sign, psi_zero };
void apply_mutant(bdsm::CBString<double>& s, const bdsm::StringPhysics& sp, CbMutant m) {
  if (m == CbMutant::mqb_sign)
    for (int k = 0; k < s.bank().modes(); ++k)
      s.bank().set_weight(s.beta_port(), k, bdsm::string_mu(sp) * sp.length_m / ((k + 1) * kPi));
  if (m == CbMutant::psi_zero)
    for (int i = 0; i < s.interior_ports(); ++i) s.set_psi(i, 0.0);
  REQUIRE(s.prepare() == bdsm::Status::ok);
}

// A unit force impulse at interior port i of a string with a fixed bridge end: the largest
// bridge force before the wave can have travelled half way to the bridge, relative to the
// largest bridge force once it arrives. A causal coupling keeps it near zero.
double bridge_precursor(const bdsm::StringPhysics& sp, const double* pos, int n_pos, int i, CbMutant m,
                        double fs) {
  const int N = bdsm::string_mode_count(sp, fs);
  bdsmtest::OwnedString<double> os(N, n_pos, fs);
  REQUIRE(bdsm::configure_cb_string(
              os.str, sp, std::span<const double>(pos, static_cast<std::size_t>(n_pos))) == bdsm::Status::ok);
  apply_mutant(os.str, sp, m);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 1, .strings = 1, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 1}, fs);
  REQUIRE(oc.cluster.add_string(&os.str) == 0);
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  const double c = 2.0 * sp.length_m * bdsm::string_f0(sp);  // wave speed of the ideal string
  const int arrival = static_cast<int>((1.0 - pos[i]) * sp.length_m / c * fs);
  double before = 0.0, after = 0.0;
  for (int k = 0; k < 2 * arrival; ++k) {
    if (k == 0) oc.cluster.external_string_effort(0, i, 1.0);
    oc.cluster.step();
    const double r = std::fabs(oc.cluster.string_reaction(0));
    if (k < arrival / 2) before = std::fmax(before, r);
    if (k >= (4 * arrival) / 5) after = std::fmax(after, r);
  }
  return before / after;
}

}  // namespace

TEST_CASE("Craig-Bampton boundary constants are passive and match the residual mass", "[cb]") {
  const double fs = 48000.0;
  bdsm::StringPhysics s = ideal_string(262.0, 0.62);
  const int N = 40;
  bdsmtest::OwnedString<double> os(N, 1, fs);
  const double pos[1] = {0.125};
  REQUIRE(bdsm::configure_cb_string(os.str, s, pos) == bdsm::Status::ok);
  const double mu = bdsm::string_mu(s);
  // Exact: configure_cb_string passes set_boundary these very expressions (string_modes.hpp).
  CHECK(os.str.boundary_mass() == mu * s.length_m / 3.0);
  CHECK(os.str.boundary_stiffness() == s.tension_n / s.length_m);
  // The mass matrix's Schur complement is the continuous-time truncation
  // 2 mu L / pi^2 sum_{n>N} 1/n^2; the discrete residual mass exceeds it.
  double tail = 0.0;
  for (int n = N + 1; n < 2000000; ++n) tail += 1.0 / (static_cast<double>(n) * n);
  const double trunc = 2.0 * mu * s.length_m / (kPi * kPi) * tail;
  CHECK(os.str.schur_mass() == Catch::Approx(trunc).epsilon(1e-4));  // the tail sum stops at 2e6
  CHECK(os.str.residual_mass() > trunc);
  CHECK(os.str.residual_mass() < 4.0 * trunc);  // warping (Delta_n > 1) adds a little
  CHECK(os.str.Z() > 0.0);
  // Z is of the order of the characteristic impedance sqrt(T mu).
  const double zc = std::sqrt(s.tension_n * mu);
  CHECK(os.str.Z() > 0.1 * zc);
  CHECK(os.str.Z() < 10.0 * zc);
}

// conf06: passivity needs the Craig-Bampton mass matrix positive definite,
// S = M_bb - sum M_qb^2 / m_n > 0. The discrete residual mass M_bb - Y_bb / T exceeds S by
// the warping slack D = sum M_qb^2 / m_n (1 - 1 / Delta_n), so a residual-mass check alone
// admits indefinite components (which diverge on a light host).
TEST_CASE("CBString::prepare refuses an indefinite Craig-Bampton mass matrix", "[cb]") {
  const double fs = 48000.0;
  const bdsm::StringPhysics s = ideal_string(220.0, 0.6);
  const int N = bdsm::string_mode_count(s, fs);
  REQUIRE(N == 72);
  bdsmtest::OwnedString<double> os(N, 1, fs);
  const double pos[1] = {0.3};
  REQUIRE(bdsm::configure_cb_string(os.str, s, pos) == bdsm::Status::ok);
  const bdsm::ModalBank<double>& bank = os.str.bank();
  double coupled = 0.0;
  for (int k = 0; k < N; ++k)
    coupled += bank.weight(os.str.beta_port(), k) * bank.weight(os.str.beta_port(), k) / bank.mass(k);
  const double m_bb = os.str.boundary_mass(), k_bb = os.str.boundary_stiffness();
  CHECK(os.str.schur_mass() == Catch::Approx(m_bb - coupled).epsilon(1e-12));
  const double slack = os.str.residual_mass() - os.str.schur_mass();
  CHECK(slack > 0.5 * os.str.schur_mass());  // the slack is as large as S itself here
  // M_bb lowered so that S = -D/2 < 0 while the residual mass stays at D/2 > 0.
  os.str.set_boundary(coupled - 0.5 * slack, k_bb);
  CHECK(os.str.prepare() == bdsm::Status::unstable);
  CHECK(os.str.schur_mass() < 0.0);
  CHECK(os.str.residual_mass() > 0.0);  // what the old guard checked: it passed
  CHECK(os.str.Z() > 0.0);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 1, .strings = 1, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 1}, fs);
  REQUIRE(oc.cluster.add_string(&os.str) == 0);
  CHECK(oc.cluster.prepare() == bdsm::Status::unstable);
  // A negative static stiffness is refused too, even with Z > 0.
  os.str.set_boundary(m_bb, -100.0);
  CHECK(os.str.prepare() == bdsm::Status::unstable);
  CHECK(os.str.Z() > 0.0);
  os.str.set_boundary(m_bb, k_bb);
  CHECK(os.str.prepare() == bdsm::Status::ok);
  CHECK(oc.cluster.prepare() == bdsm::Status::ok);
  // sleep-cb D5: every modal mass must be positive. Mode 0 with its mass negated (y0, and so
  // Y0, the residual mass and Z, unchanged) lowers sum M_qb,n^2 / m_n, so the Schur test
  // passes it: only the mass check refuses it. A zero mass is refused as well.
  bdsm::ModeCoeffs c0;
  REQUIRE(bdsm::design_resonant_mode(bdsm::string_mode_freq(s, 1), bdsm::string_mode_decay(s, 1),
                                     0.5 * bdsm::string_mu(s) * s.length_m, fs, c0) == bdsm::Status::ok);
  REQUIRE(c0.mass == bank.mass(0));  // the mode configure_cb_string set
  bdsm::ModeCoeffs bad = c0;
  bad.mass = -c0.mass;
  os.str.bank().set_mode(0, bad);
  CHECK(os.str.prepare() == bdsm::Status::unstable);
  CHECK(os.str.schur_mass() > bdsm::CBString<double>::kSchurTolerance * m_bb);  // the Schur test passes it
  CHECK(os.str.residual_mass() > 0.0);
  CHECK(os.str.Z() > 0.0);
  CHECK(oc.cluster.prepare() == bdsm::Status::unstable);
  CHECK_FALSE(oc.cluster.prepared());
  bad.mass = 0.0;
  os.str.bank().set_mode(0, bad);
  CHECK(os.str.prepare() == bdsm::Status::unstable);
  os.str.bank().set_mode(0, c0);
  CHECK(os.str.prepare() == bdsm::Status::ok);
  CHECK(oc.cluster.prepare() == bdsm::Status::ok);
}

// conf04, conf09, conf20: an exactly sized arena must be enough, including for a string
// coupled only through its bridge (no interior port).
TEST_CASE("CBString::required_bytes is exact, also for a bridge-only string", "[cb][arena]") {
  for (int interior : {0, 1, 2, 3}) {
    for (int modes : {1, 40, 96}) {
      bdsm::HeapArena af(bdsm::CBString<float>::required_bytes(modes, interior));
      bdsm::CBString<float> sf;
      REQUIRE(sf.init(af, modes, interior, 44100.0) == bdsm::Status::ok);
      CHECK(af.used() == bdsm::CBString<float>::required_bytes(modes, interior));
      bdsm::HeapArena ad(bdsm::CBString<double>::required_bytes(modes, interior));
      bdsm::CBString<double> sd;
      REQUIRE(sd.init(ad, modes, interior, 96000.0) == bdsm::Status::ok);
      CHECK(ad.used() == bdsm::CBString<double>::required_bytes(modes, interior));
    }
  }
  // A bridge-only string on a lossless host: it picks up energy through the bridge alone,
  // and the balance stays exact.
  const double fs = 96000.0;
  const bdsm::StringPhysics s = ideal_string(220.0, 0.6);
  bdsmtest::OwnedString<double> os(bdsm::string_mode_count(s, fs), 0, fs);
  REQUIRE(bdsm::configure_cb_string(os.str, s, std::span<const double>()) == bdsm::Status::ok);
  bdsmtest::OwnedBank<double> host(1, 1, fs);
  set_physical_mode(host.bank, 0.02, 0.0, 2e5, fs);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 1, .strings = 1, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 1}, fs);
  REQUIRE(oc.cluster.add_bank(&host.bank) == 0);
  REQUIRE(oc.cluster.add_string(&os.str, 0, 0, 1.0) == 0);
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  bdsmtest::AuditRun<double> audit;
  for (int k = 0; k < static_cast<int>(0.2 * fs); ++k) {
    if (k == 0) oc.cluster.external_bank_effort(0, 0, 1.0);
    audit.step(oc.cluster, 1e-30);
  }
  CHECK(os.str.energy() > 1e-3 * oc.cluster.energy());
  CHECK(audit.max_rel_error < 1e-12);
}

// conf08: the interior half of the hybrid relation (psi, G, the sign of M_qb) decides how
// much of a hammer force reaches the bridge in the same step, yet the boundary constants,
// the free-mass eigenfrequencies and the energy audits depend only on M_qb^2.
TEST_CASE("Craig-Bampton coupling G matches the analytic constraint-mode series", "[cb]") {
  const double fs = 48000.0;
  const bdsm::StringPhysics s = ideal_string(262.0, 0.62);
  const int N = bdsm::string_mode_count(s, fs);
  const double pos[3] = {0.125, 0.37, 0.8};
  for (CbMutant m : {CbMutant::none, CbMutant::mqb_sign, CbMutant::psi_zero}) {
    bdsmtest::OwnedString<double> os(N, 3, fs);
    REQUIRE(bdsm::configure_cb_string(os.str, s, pos) == bdsm::Status::ok);
    apply_mutant(os.str, s, m);
    const double dev = g_deviation(os.str, pos, fs);
    bool small = true;  // the truncation residual: |G_i| < 2 / (pi N (1 - x_i))
    for (int i = 0; i < 3; ++i) small = small && std::fabs(os.str.G(i)) < 2.0 / (kPi * N * (1.0 - pos[i]));
    INFO("mutant " << static_cast<int>(m) << ": max |G - series| = " << dev << ", G = " << os.str.G(0) << ", "
                   << os.str.G(1) << ", " << os.str.G(2));
    if (m == CbMutant::none) {
      CHECK(dev < 1e-12);
      CHECK(small);
    } else {  // the test must reject both review mutants
      CHECK(dev > 0.1);
      CHECK_FALSE(small);
    }
  }
}

TEST_CASE("an interior impulse reaches the bridge no earlier than the wave travel time", "[cb]") {
  const double fs = 48000.0;
  const bdsm::StringPhysics s = ideal_string(262.0, 0.62);
  const double pos[2] = {0.125, 0.37};
  for (int i = 0; i < 2; ++i) {
    const double ok = bridge_precursor(s, pos, 2, i, CbMutant::none, fs);
    const double sign = bridge_precursor(s, pos, 2, i, CbMutant::mqb_sign, fs);
    const double psi0 = bridge_precursor(s, pos, 2, i, CbMutant::psi_zero, fs);
    INFO("port at x = " << pos[i] << ": precursor/arrival " << ok << " (M_qb sign mutant " << sign
                        << ", psi = 0 mutant " << psi0 << ")");
    CHECK(ok < 0.02);
    CHECK(sign > 0.1);
    CHECK(psi0 > 0.1);
  }
}

TEST_CASE("string on a free mass rings at the roots of tan z = beta / z", "[cb]") {
  const double fs = 48000.0;
  const double f0 = 100.0, L = 0.8;
  bdsm::StringPhysics s = ideal_string(f0, L);
  s.max_modes = 80;
  const double mu = bdsm::string_mu(s);
  const double beta = 0.5;  // mu L / M
  const double M = mu * L / beta;
  const int N = bdsm::string_mode_count(s, fs);

  bdsmtest::OwnedString<double> os(N, 1, fs);
  const double pos[1] = {0.37};
  REQUIRE(bdsm::configure_cb_string(os.str, s, pos) == bdsm::Status::ok);
  bdsmtest::OwnedBank<double> mass(1, 1, fs);
  bdsm::ModeCoeffs c;
  REQUIRE(bdsm::design_rigid_body(M, fs, c) == bdsm::Status::ok);
  mass.bank.set_mode(0, c);
  mass.bank.set_weight(0, 0, 1.0);
  mass.bank.prepare();

  bdsmtest::OwnedCluster<double> oc(
      {.banks = 1, .strings = 1, .ports = 2, .junctions = 1, .contacts = 0, .terms = 4, .host_ports = 2}, fs);
  auto& cl = oc.cluster;
  const int b = cl.add_bank(&mass.bank);
  const int st = cl.add_string(&os.str, b, 0, 1.0);
  REQUIRE(st == 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);

  std::vector<double> y;
  const int steps = static_cast<int>(4.0 * fs);
  bdsmtest::AuditRun<double> audit;
  for (int k = 0; k < steps; ++k) {
    if (k == 0) cl.external_string_effort(st, 0, 1.0);
    audit.step(cl, 1e-30);
    y.push_back(os.str.flow_end(0));
  }
  const auto roots = mass_loaded_roots(beta, 7);
  const Spectrum spec(y, fs);
  for (int k = 0; k < 7; ++k) {
    const double expect = roots[static_cast<std::size_t>(k)] / kPi * f0;
    const double got = spec.peak_near(expect, 0.02);
    INFO("mode " << k << ": expect " << expect << " Hz, got " << got);
    CHECK(std::fabs(bdsmtest::cents(got, expect)) < 1.0);
    // The coupling matters: the measured frequency is far closer to the coupled root
    // than to the fixed-end value k f0.
    if (k > 0) CHECK(std::fabs(got - expect) < 0.1 * std::fabs(expect - k * f0));
  }
  CHECK(audit.max_rel_error < 1e-10);
}

TEST_CASE("rigid junction makes two oscillators one", "[junction]") {
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> a(1, 1, fs), b(1, 1, fs);
  bdsm::ModeCoeffs ca, cb;
  const double m1 = 0.01, k1 = 4e3, m2 = 0.03, k2 = 2e4;
  REQUIRE(bdsm::design_physical_mode(m1, 0.0, k1, fs, ca) == bdsm::Status::ok);
  REQUIRE(bdsm::design_physical_mode(m2, 0.0, k2, fs, cb) == bdsm::Status::ok);
  a.bank.set_mode(0, ca);
  a.bank.set_weight(0, 0, 1.0);
  b.bank.set_mode(0, cb);
  b.bank.set_weight(0, 0, 1.0);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 2, .strings = 0, .ports = 2, .junctions = 1, .contacts = 0, .terms = 4, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ia = cl.add_bank(&a.bank), ib = cl.add_bank(&b.bank);
  const int pa = cl.bank_port(ia, 0), pb = cl.bank_port(ib, 0);
  const bdsm::Term row[2] = {{pa, 1.0}, {pb, -1.0}};
  REQUIRE(cl.add_rigid(row) == 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  std::vector<double> y;
  bdsmtest::AuditRun<double> audit;
  for (int k = 0; k < static_cast<int>(2.0 * fs); ++k) {
    if (k == 0) cl.external_bank_effort(ia, 0, 1.0);
    audit.step(cl, 1e-30);
    CHECK(std::fabs(cl.port_flow(pa) - cl.port_flow(pb)) < 1e-14);
    y.push_back(cl.port_flow(pa));
  }
  // Mapped stiffness and mass add: frequency of the warped combined oscillator.
  const double omega_mapped = std::sqrt((ca.stiffness + cb.stiffness) / (m1 + m2));
  const double f_expect = std::atan(omega_mapped / (2.0 * fs)) * 2.0 * fs / (2.0 * kPi);
  CHECK(std::fabs(bdsmtest::cents(Spectrum(y, fs).peak_near(f_expect, 0.05), f_expect)) < 0.5);
  CHECK(audit.max_rel_error < 1e-12);
  CHECK(audit.max_constraint_work < 1e-20);
}

TEST_CASE("spring junction between two masses oscillates at the warped frequency", "[junction]") {
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> a(1, 1, fs), b(1, 1, fs);
  bdsm::ModeCoeffs ca, cb;
  const double m1 = 0.02, m2 = 0.05, k = 3e5, damping = 0.0;
  REQUIRE(bdsm::design_rigid_body(m1, fs, ca) == bdsm::Status::ok);
  REQUIRE(bdsm::design_rigid_body(m2, fs, cb) == bdsm::Status::ok);
  a.bank.set_mode(0, ca);
  a.bank.set_weight(0, 0, 1.0);
  b.bank.set_mode(0, cb);
  b.bank.set_weight(0, 0, 1.0);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 2, .strings = 0, .ports = 2, .junctions = 1, .contacts = 0, .terms = 4, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ia = cl.add_bank(&a.bank), ib = cl.add_bank(&b.bank);
  const bdsm::Term row[2] = {{cl.bank_port(ia, 0), 1.0}, {cl.bank_port(ib, 0), -1.0}};
  REQUIRE(cl.add_spring_damper(row, k, damping) == 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  std::vector<double> ext;
  bdsmtest::AuditRun<double> audit;
  for (int n = 0; n < static_cast<int>(1.0 * fs); ++n) {
    if (n == 0) cl.external_bank_effort(ia, 0, 5.0);
    audit.step(cl, 1e-30);
    ext.push_back(cl.junction_extension(0));
  }
  const double w = std::sqrt(k * (1.0 / m1 + 1.0 / m2));
  const double f_expect = std::atan(w / (2.0 * fs)) * 2.0 * fs / (2.0 * kPi);  // trapezoidal warping
  CHECK(std::fabs(bdsmtest::cents(Spectrum(ext, fs).peak_near(f_expect, 0.05), f_expect)) < 0.5);
  CHECK(audit.max_rel_error < 1e-12);
}

TEST_CASE("damper junction dissipates exactly what the audit reports", "[junction][energy]") {
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> a(3, 1, fs), b(2, 1, fs);
  for (int n = 0; n < 3; ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(150.0 * (n + 1), 0.0, 0.01, fs, c) == bdsm::Status::ok);
    a.bank.set_mode(n, c);
    a.bank.set_weight(0, n, 1.0 - 0.2 * n);
  }
  for (int n = 0; n < 2; ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(410.0 * (n + 1), 0.0, 0.02, fs, c) == bdsm::Status::ok);
    b.bank.set_mode(n, c);
    b.bank.set_weight(0, n, 0.7 + 0.2 * n);
  }
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 2, .strings = 0, .ports = 2, .junctions = 1, .contacts = 0, .terms = 4, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ia = cl.add_bank(&a.bank), ib = cl.add_bank(&b.bank);
  const bdsm::Term row[2] = {{cl.bank_port(ia, 0), 1.0}, {cl.bank_port(ib, 0), -1.0}};
  REQUIRE(cl.add_spring_damper(row, 1e4, 3.0) == 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  bdsmtest::AuditRun<double> audit;
  cl.external_bank_effort(ia, 0, 2.0);
  const double e_after_kick = [&] {
    audit.step(cl, 1e-30);
    return cl.energy();
  }();
  for (int n = 0; n < static_cast<int>(0.5 * fs); ++n) audit.step(cl, 1e-30);
  CHECK(audit.max_rel_error < 1e-12);
  CHECK(cl.energy() < 0.5 * e_after_kick);  // the damper did real work
}

// T2: lossless network, no input after the first step: drift < 1e-7 over 10 s (double).
TEST_CASE("T2 lossless network conserves energy over 10 s", "[energy][T2]") {
  const double fs = 48000.0;
  // Host board (3 lossless modes, 2 segment ports), two lossless CB strings, a plain bank
  // joined rigidly to the board and a second plain bank joined by a lossless spring.
  bdsmtest::OwnedBank<double> board(3, 3, fs), plate(4, 1, fs), bar(2, 1, fs);
  auto lossless = [&](bdsm::ModalBank<double>& bk, double f1, double m) {
    for (int n = 0; n < bk.modes(); ++n) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(f1 * (1.0 + 1.37 * n), 0.0, m, fs, c) == bdsm::Status::ok);
      bk.set_mode(n, c);
      for (int p = 0; p < bk.ports(); ++p) bk.set_weight(p, n, std::cos(0.7 * n + 1.1 * p));
    }
  };
  lossless(board.bank, 90.0, 0.5);
  lossless(plate.bank, 230.0, 0.2);
  lossless(bar.bank, 510.0, 0.05);
  bdsm::StringPhysics s1 = ideal_string(196.0, 0.7);
  bdsm::StringPhysics s2 = ideal_string(261.6, 0.6);
  s2.youngs_pa = 2e11;  // stiff
  bdsmtest::OwnedString<double> str1(bdsm::string_mode_count(s1, fs), 1, fs),
      str2(bdsm::string_mode_count(s2, fs), 2, fs);
  const double p1[1] = {0.11}, p2[2] = {0.125, 0.4};
  REQUIRE(bdsm::configure_cb_string(str1.str, s1, p1) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_cb_string(str2.str, s2, p2) == bdsm::Status::ok);

  bdsmtest::OwnedCluster<double> oc(
      {.banks = 3, .strings = 2, .ports = 6, .junctions = 3, .contacts = 0, .terms = 8, .host_ports = 4}, fs);
  auto& cl = oc.cluster;
  const int ib = cl.add_bank(&board.bank), ip = cl.add_bank(&plate.bank), ir = cl.add_bank(&bar.bank);
  const int is1 = cl.add_string(&str1.str, ib, 0, 1.0);
  const int is2 = cl.add_string(&str2.str, ib, 1, std::sqrt(0.1));
  const bdsm::Term rigid[2] = {{cl.bank_port(ib, 2), 1.0}, {cl.bank_port(ip, 0), -1.0}};
  const bdsm::Term spring[2] = {{cl.bank_port(ir, 0), 1.0}, {cl.string_port(is2, 1), -1.0}};
  REQUIRE(cl.add_rigid(rigid) >= 0);
  REQUIRE(cl.add_spring_damper(spring, 2e3, 0.0) >= 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);

  bdsmtest::AuditRun<double> audit;
  cl.external_string_effort(is1, 0, 2.0);
  cl.external_string_effort(is2, 0, -1.0);
  audit.step(cl, 1e-30);
  const double e_ref = cl.energy();
  REQUIRE(e_ref > 0.0);
  double max_drift = 0.0;
  const int steps = static_cast<int>(10.0 * fs);
  for (int k = 1; k < steps; ++k) {
    audit.step(cl, 1e-30);
    if (k % 64 == 0) max_drift = std::fmax(max_drift, std::fabs(cl.energy() - e_ref) / e_ref);
  }
  max_drift = std::fmax(max_drift, std::fabs(cl.energy() - e_ref) / e_ref);
  WARN("T2: max relative energy drift over 10 s = " << max_drift << ", max per-step balance error = "
                                                    << audit.max_rel_error);
  CHECK(max_drift < 1e-7);
  CHECK(audit.max_rel_error < 1e-9);
}

TEST_CASE("redundant rigid constraints are rejected at prepare", "[junction]") {
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> a(1, 1, fs), b(1, 1, fs);
  bdsm::ModeCoeffs c;
  REQUIRE(bdsm::design_resonant_mode(100.0, 0.0, 0.1, fs, c) == bdsm::Status::ok);
  a.bank.set_mode(0, c);
  a.bank.set_weight(0, 0, 1.0);
  b.bank.set_mode(0, c);
  b.bank.set_weight(0, 0, 1.0);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 2, .strings = 0, .ports = 2, .junctions = 2, .contacts = 0, .terms = 4, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ia = cl.add_bank(&a.bank), ib = cl.add_bank(&b.bank);
  const bdsm::Term row[2] = {{cl.bank_port(ia, 0), 1.0}, {cl.bank_port(ib, 0), -1.0}};
  REQUIRE(cl.add_rigid(row) >= 0);
  REQUIRE(cl.add_rigid(row) >= 0);
  CHECK(cl.prepare() == bdsm::Status::invalid_argument);
}

// conf07: a negative host port used to enter the host-port list (out-of-bounds Y0 read and
// effort write), and a string added after prepare() was half attached while step() ran on.
TEST_CASE("add_string validates its arguments and step() does nothing until prepare()", "[cluster]") {
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> host(1, 1, fs);
  set_physical_mode(host.bank, 0.02, 0.0, 2e5, fs);
  const bdsm::StringPhysics s = ideal_string(220.0, 0.6);
  const int N = bdsm::string_mode_count(s, fs);
  bdsmtest::OwnedString<double> s1(N, 1, fs), s2(N, 1, fs);
  const double pos[1] = {0.3};
  REQUIRE(bdsm::configure_cb_string(s1.str, s, pos) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_cb_string(s2.str, s, pos) == bdsm::Status::ok);
  bdsm::ModalBank<double> raw_bank;  // never initialized
  bdsm::CBString<double> raw_string;
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 2, .strings = 2, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  CHECK(cl.add_bank(&raw_bank) == -1);
  const int ib = cl.add_bank(&host.bank);
  REQUIRE(ib == 0);
  CHECK(cl.add_string(&raw_string, ib, 0, 1.0) == -1);
  CHECK(cl.add_string(&s1.str, ib, -1, 1.0) == -1);  // negative host port
  CHECK(cl.add_string(&s1.str, ib, 1, 1.0) == -1);   // past the host's ports
  CHECK(cl.add_string(&s1.str, 1, 0, 1.0) == -1);    // no such bank
  CHECK(cl.add_string(&s1.str, -2, 0, 1.0) == -1);
  CHECK(cl.add_string(&s1.str, ib, 0, std::numeric_limits<double>::quiet_NaN()) == -1);
  CHECK(cl.add_string(&s1.str, ib, 0, std::numeric_limits<double>::infinity()) == -1);
  REQUIRE(cl.add_string(&s1.str, ib, 0, 1.0) == 0);
  CHECK_FALSE(cl.prepared());
  cl.step<true>();  // unprepared: nothing runs
  CHECK(cl.energy() == 0.0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  bdsmtest::AuditRun<double> audit;
  for (int k = 0; k < 2400; ++k) {
    if (k == 0) cl.external_string_effort(0, 0, 1.0);
    audit.step(cl, 1e-30);
  }
  // A second string added mid-run leaves the cluster unprepared: step() must not run
  // (before the fix it ran half attached, with a 4e-3 balance error).
  REQUIRE(cl.add_string(&s2.str, ib, 0, 1.0) == 1);
  CHECK_FALSE(cl.prepared());
  const double e_before = cl.energy();
  const double host_v = host.bank.velocity(0), s1_v = s1.str.bank().velocity(0);
  cl.external_string_effort(1, 0, 0.5);  // queued for the next step that runs
  for (int k = 0; k < 10; ++k) {
    cl.step<true>();
    CHECK(cl.energy() == e_before);
    CHECK(cl.last_audit().ext_work == 0.0);
    CHECK(cl.last_audit().dissipated == 0.0);
  }
  CHECK(host.bank.velocity(0) == host_v);
  CHECK(s1.str.bank().velocity(0) == s1_v);
  // Re-prepared, it attaches the new string to the ringing host (boundary synchronized)
  // and the balance is exact from the first step, queued effort included.
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  CHECK(s2.str.v_b() == host.bank.flow_end(0));
  bdsmtest::AuditRun<double> audit2;
  for (int k = 0; k < 4800; ++k) audit2.step(cl, 1e-30);
  CHECK(audit2.cumulative_input != 0.0);
  CHECK(audit.max_rel_error < 1e-12);
  CHECK(audit2.max_rel_error < 1e-12);
}

// sleep-cb D1: prepare() clears prepared() before anything else, so a re-prepare that fails
// leaves step() a no-op even after an earlier prepare succeeded. Component changes
// (CBString::set_boundary, ModalBank::set_mode) do not reach the cluster, so that is the
// only guard: without it a string made indefinite kept stepping on the half-rebuilt plan,
// with a per-step error of 0.9996 and its energy rising from 3e-12 to 1.9e-8 J in 0.1 s.
TEST_CASE("a failed re-prepare leaves the cluster unprepared, and step() does nothing", "[cluster][cb]") {
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> host(1, 1, fs);
  bdsm::ModeCoeffs hc;
  REQUIRE(bdsm::design_rigid_body(1e-6, fs, hc) == bdsm::Status::ok);  // a light free mass
  host.bank.set_mode(0, hc);
  host.bank.set_weight(0, 0, 1.0);
  host.bank.prepare();
  const bdsm::StringPhysics s = ideal_string(220.0, 0.6);
  bdsmtest::OwnedString<double> os(bdsm::string_mode_count(s, fs), 1, fs);
  const double pos[1] = {0.3};
  REQUIRE(bdsm::configure_cb_string(os.str, s, pos) == bdsm::Status::ok);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 1, .strings = 1, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  REQUIRE(cl.add_bank(&host.bank) == 0);
  REQUIRE(cl.add_string(&os.str, 0, 0, 1.0) == 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  bdsmtest::AuditRun<double> audit;
  for (int k = 0; k < 480; ++k) {
    if (k == 0) cl.external_string_effort(0, 0, 1e-3);
    audit.step(cl, 1e-30);
  }
  REQUIRE(audit.max_rel_error < 1e-12);
  // Make the string indefinite (S = -D/2 < 0, as in the CBString::prepare test): the
  // re-prepare fails in CBString::prepare, after the cluster's plan was built once.
  const double m_bb = os.str.boundary_mass(), k_bb = os.str.boundary_stiffness();
  const double slack = os.str.residual_mass() - os.str.schur_mass();
  os.str.set_boundary(m_bb - os.str.schur_mass() - 0.5 * slack, k_bb);
  CHECK(cl.prepare() == bdsm::Status::unstable);
  CHECK_FALSE(cl.prepared());
  const double e_frozen = cl.energy();
  const double host_v = host.bank.velocity(0), mode_v = os.str.bank().velocity(0), v_b = os.str.v_b();
  for (int k = 0; k < 480; ++k) {
    cl.step<true>();
    CHECK(cl.last_audit().gross_work == 0.0);
    CHECK(cl.last_audit().dissipated == 0.0);
  }
  CHECK(cl.energy() == e_frozen);
  CHECK(host.bank.velocity(0) == host_v);
  CHECK(os.str.bank().velocity(0) == mode_v);
  CHECK(os.str.v_b() == v_b);
  // Restored, it prepares again and runs on exactly.
  os.str.set_boundary(m_bb, k_bb);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  bdsmtest::AuditRun<double> audit2;
  for (int k = 0; k < 480; ++k) audit2.step(cl, 1e-30);
  CHECK(host.bank.velocity(0) != host_v);
  CHECK(audit2.max_rel_error < 1e-12);
}

// sleep-cb D3, integration D2: components whose init failed (an arena too small) reported
// ports() >= 1, so add_bank and add_string accepted them and prepare() dereferenced their
// empty storage (SEGV in ModalBank::prepare). They are uninitialized now; and a component
// whose re-init fails after it was added makes prepare() return not_ready.
TEST_CASE("a bank or string whose init failed is refused, also after it was added", "[cluster][arena]") {
  const double fs = 48000.0;
  const bdsm::StringPhysics s = ideal_string(220.0, 0.6);
  const int N = bdsm::string_mode_count(s, fs);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 1, .strings = 1, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  // One cache line short: the bank's last array fails.
  bdsm::HeapArena bank_arena(bdsm::ModalBank<double>::required_bytes(8, 2) - bdsm::Arena::kAlign);
  bdsm::ModalBank<double> failed_bank;
  REQUIRE(failed_bank.init(bank_arena, 8, 2, fs) == bdsm::Status::out_of_memory);
  CHECK(cl.add_bank(&failed_bank) == -1);
  // A string one cache line short fails in its boundary arrays (after its bank fitted); one
  // short of the boundary arrays plus a line fails in its bank. Either way the string and
  // its bank are left uninitialized, also when the failed init follows a successful one.
  const std::size_t need = bdsm::CBString<double>::required_bytes(N, 1);
  const std::size_t boundary = need - bdsm::ModalBank<double>::required_bytes(N, 2);
  for (const bool reinit : {false, true}) {
    for (const std::size_t shortfall : {bdsm::Arena::kAlign, boundary + bdsm::Arena::kAlign}) {
      INFO("arena " << shortfall << " bytes short" << (reinit ? ", after a successful init" : ""));
      bdsm::HeapArena full(need), arena(need - shortfall);
      bdsm::CBString<double> failed;
      if (reinit) REQUIRE(failed.init(full, N, 1, fs) == bdsm::Status::ok);
      REQUIRE(failed.init(arena, N, 1, fs) == bdsm::Status::out_of_memory);
      CHECK_FALSE(failed.initialized());
      CHECK_FALSE(failed.bank().initialized());
      CHECK(failed.interior_ports() == 0);
      CHECK(failed.prepare() == bdsm::Status::not_ready);
      CHECK(cl.add_string(&failed) == -1);
    }
  }
  // An invalid argument leaves the string and its bank uninitialized, also after an
  // earlier successful init, and touches no arena memory (INT_MAX interior ports must
  // not overflow on the way to the bank's port count).
  struct Bad {
    int modes, interior;
    double fs;
  };
  bdsm::HeapArena arena(need);
  bdsm::CBString<double> str;
  for (const Bad b : {Bad{N, -1, fs}, Bad{N, bdsm::CBString<double>::kMaxInterior + 1, fs},
                      Bad{N, std::numeric_limits<int>::max(), fs}, Bad{0, 1, fs}, Bad{N, 1, 0.0},
                      Bad{N, 1, std::numeric_limits<double>::infinity()}}) {
    INFO("modes " << b.modes << ", interior ports " << b.interior << ", fs " << b.fs);
    arena.reset();
    REQUIRE(str.init(arena, N, 1, fs) == bdsm::Status::ok);
    REQUIRE(str.initialized());
    const std::size_t used = arena.used();
    CHECK(str.init(arena, b.modes, b.interior, b.fs) == bdsm::Status::invalid_argument);
    CHECK_FALSE(str.initialized());
    CHECK_FALSE(str.bank().initialized());
    CHECK(str.interior_ports() == 0);
    CHECK(arena.used() == used);
    CHECK(cl.add_string(&str) == -1);
  }
  // Initializing a string's bank on its own does not initialize the string, fresh or after
  // a failed string init (whose flag is set only when the string's own init succeeds).
  bdsm::HeapArena bank_only(bdsm::ModalBank<double>::required_bytes(N, 2));
  for (const bool after_failed_init : {false, true}) {
    INFO((after_failed_init ? "after a failed string init" : "fresh string"));
    bdsm::HeapArena full(need), short_arena(need - bdsm::Arena::kAlign);
    bdsm::CBString<double> half;
    if (after_failed_init) {
      REQUIRE(half.init(full, N, 1, fs) == bdsm::Status::ok);
      REQUIRE(half.init(short_arena, N, 1, fs) == bdsm::Status::out_of_memory);
    }
    bank_only.reset();
    REQUIRE(half.bank().init(bank_only, N, 2, fs) == bdsm::Status::ok);
    CHECK_FALSE(half.initialized());
    CHECK(half.prepare() == bdsm::Status::not_ready);
    CHECK(cl.add_string(&half) == -1);
  }
  CHECK_FALSE(cl.prepared());
  // Valid components, added and prepared, then re-initialized from an arena that is too
  // small: the next prepare() refuses the cluster, and step() stays a no-op.
  bdsmtest::OwnedBank<double> host(1, 1, fs);
  set_physical_mode(host.bank, 0.02, 0.0, 2e5, fs);
  bdsmtest::OwnedString<double> os(N, 1, fs);
  const double pos[1] = {0.3};
  REQUIRE(bdsm::configure_cb_string(os.str, s, pos) == bdsm::Status::ok);
  REQUIRE(cl.add_bank(&host.bank) == 0);
  REQUIRE(cl.add_string(&os.str, 0, 0, 1.0) == 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  bdsm::HeapArena tiny(bdsm::Arena::kAlign);
  REQUIRE(host.bank.init(tiny, 1, 1, fs) == bdsm::Status::out_of_memory);
  CHECK(cl.prepare() == bdsm::Status::not_ready);
  CHECK_FALSE(cl.prepared());
  cl.step<true>();
  CHECK(cl.last_audit().gross_work == 0.0);
  // Re-initialized properly, the host prepares again; then the string's re-init fails.
  host.arena->reset();
  REQUIRE(host.bank.init(*host.arena, 1, 1, fs) == bdsm::Status::ok);
  set_physical_mode(host.bank, 0.02, 0.0, 2e5, fs);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  REQUIRE(os.str.init(tiny, N, 1, fs) == bdsm::Status::out_of_memory);
  CHECK_FALSE(os.str.initialized());
  CHECK(cl.prepare() == bdsm::Status::not_ready);
  CHECK_FALSE(cl.prepared());
  // Re-initialized properly, the string prepares again; then a re-init of its bank alone
  // fails, and the string reports that too (its prepare would read the bank's empty Y0).
  os.arena->reset();
  REQUIRE(os.str.init(*os.arena, N, 1, fs) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_cb_string(os.str, s, pos) == bdsm::Status::ok);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  REQUIRE(os.str.bank().init(tiny, N, 2, fs) == bdsm::Status::out_of_memory);
  CHECK_FALSE(os.str.initialized());
  CHECK(os.str.prepare() == bdsm::Status::not_ready);
  CHECK(cl.prepare() == bdsm::Status::not_ready);
  CHECK_FALSE(cl.prepared());
}

// disp01, disp02: v_b = w f_h holds only step to step. Moving a host directly (set_state,
// clear) or resetting a boundary breaks it, and the next step snapped the boundary with
// energy no audit reported; sync_boundaries (also run by prepare) re-establishes it.
TEST_CASE("sync_boundaries puts string boundaries on a host moved directly", "[cb][cluster]") {
  const double fs = 48000.0;
  enum class Change { set_state_after_prepare, host_moving_at_prepare, clear_ringing_host, reset_boundary };
  const Change change = GENERATE(Change::set_state_after_prepare, Change::host_moving_at_prepare,
                                 Change::clear_ringing_host, Change::reset_boundary);
  bdsmtest::OwnedBank<double> host(1, 1, fs);
  set_physical_mode(host.bank, 0.05, 0.0, 2e4, fs);  // lossless, 100 Hz
  const bdsm::StringPhysics s = ideal_string(220.0, 0.6);
  const int N = bdsm::string_mode_count(s, fs);
  bdsmtest::OwnedString<double> sv(N, 1, fs), sh(N, 1, fs);
  const double pos[1] = {0.3};
  REQUIRE(bdsm::configure_cb_string(sv.str, s, pos) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_cb_string(sh.str, s, pos) == bdsm::Status::ok);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 1, .strings = 2, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  REQUIRE(cl.add_bank(&host.bank) == 0);
  const double wh = std::sqrt(0.1);
  REQUIRE(cl.add_string(&sv.str, 0, 0, 1.0) == 0);
  REQUIRE(cl.add_string(&sh.str, 0, 0, wh) == 1);
  if (change == Change::host_moving_at_prepare) host.bank.set_state(0, 2e-5, 0.05);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  if (change != Change::host_moving_at_prepare) {
    bdsmtest::AuditRun<double> warmup;
    for (int k = 0; k < 1000; ++k) {
      if (k == 0) cl.external_string_effort(0, 0, 1.0);
      warmup.step(cl, 1e-30);
    }
    REQUIRE(warmup.max_rel_error < 1e-12);
    if (change == Change::set_state_after_prepare) host.bank.set_state(0, 2e-5, 0.05);
    if (change == Change::clear_ringing_host) host.bank.clear();
    if (change == Change::reset_boundary) sv.str.reset_boundary();
    cl.sync_boundaries();
  }
  CHECK(sv.str.v_b() == host.bank.flow_end(0));
  CHECK(sh.str.v_b() == wh * host.bank.flow_end(0));
  // Exact: sync_boundaries() sets u_b = w x_h with this very product (cluster.hpp), as it sets v_b.
  CHECK(sv.str.u_b() == host.bank.port_displacement(0));
  CHECK(sh.str.u_b() == wh * host.bank.port_displacement(0));
  bdsmtest::AuditRun<double> audit;
  audit.step(cl, 1e-30);
  INFO("change " << static_cast<int>(change));
  CHECK(audit.max_rel_error < 1e-12);  // the first step after the change
  for (int k = 0; k < 12000; ++k) audit.step(cl, 1e-30);
  CHECK(audit.max_rel_error < 1e-12);
  CHECK(sv.str.v_b() == host.bank.flow_end(0));  // and the steps keep the invariant
}

// M2 sleep rule (ADR-0001 section 8). Sleeping a Craig-Bampton string's bank, a host of
// strings or a bank on a rigid junction made the audit inexact (conf00, conf05, conf24):
// prepare() refuses them, and once prepared they are locked.
TEST_CASE("sleep is refused on string banks, hosts and banks with a rigid port", "[cluster][sleep]") {
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> board(2, 2, fs), plate(2, 1, fs), bar(2, 1, fs);
  set_resonant_modes(board.bank, {120.0, 340.0}, {1.0, 0.7}, 30.0, 0.05, fs);
  set_resonant_modes(plate.bank, {260.0, 610.0}, {1.0, -0.5}, 30.0, 0.02, fs);
  set_resonant_modes(bar.bank, {410.0, 990.0}, {1.0, 0.6}, 30.0, 0.01, fs);
  bdsm::StringPhysics s = ideal_string(196.0, 0.7);
  s.b1 = 40.0;  // decays within the run
  bdsmtest::OwnedString<double> str(bdsm::string_mode_count(s, fs), 1, fs);
  const double pos[1] = {0.2};
  REQUIRE(bdsm::configure_cb_string(str.str, s, pos) == bdsm::Status::ok);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 3, .strings = 1, .ports = 4, .junctions = 2, .contacts = 0, .terms = 4, .host_ports = 2}, fs);
  auto& cl = oc.cluster;
  const int ib = cl.add_bank(&board.bank), ip = cl.add_bank(&plate.bank), ir = cl.add_bank(&bar.bank);
  const int is = cl.add_string(&str.str, ib, 0, 1.0);
  REQUIRE(is == 0);
  const bdsm::Term rigid[2] = {{cl.bank_port(ib, 1), 1.0}, {cl.bank_port(ip, 0), -1.0}};
  const bdsm::Term spring[2] = {{cl.bank_port(ir, 0), 1.0}, {cl.string_port(is, 0), -1.0}};
  REQUIRE(cl.add_rigid(rigid) >= 0);
  REQUIRE(cl.add_spring_damper(spring, 2e3, 0.1) >= 0);
  bdsm::ModalBank<double>* refused[3] = {&str.str.bank(), &board.bank, &plate.bank};
  for (bdsm::ModalBank<double>* b : refused) {
    REQUIRE(b->set_sleep(1e-10) == bdsm::Status::ok);  // not locked yet
    CHECK(cl.prepare() == bdsm::Status::invalid_argument);
    CHECK_FALSE(cl.prepared());
    REQUIRE(b->set_sleep(0.0) == bdsm::Status::ok);
  }
  REQUIRE(bar.bank.set_sleep(1e-10) == bdsm::Status::ok);  // spring-damper only: allowed
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  for (bdsm::ModalBank<double>* b : refused) {
    CHECK(b->sleep_locked());
    CHECK(b->set_sleep(1e-10) == bdsm::Status::invalid_argument);
    CHECK_FALSE(b->sleep_enabled());
  }
  CHECK_FALSE(bar.bank.sleep_locked());
  CHECK(bar.bank.sleep_enabled());
  // Strike the string and let everything ring down: the locked banks stay awake, the bar
  // sleeps (and is woken again by the spring), and the balance stays exact throughout.
  bdsmtest::AuditRun<double> audit;
  int bar_sleeps = 0;
  bool locked_slept = false;
  for (int k = 0; k < static_cast<int>(1.5 * fs); ++k) {
    if (k == 0) cl.external_string_effort(is, 0, 1.0);
    const bool was = bar.bank.asleep();
    audit.step(cl, 1e-30);
    if (!was && bar.bank.asleep()) ++bar_sleeps;
    for (bdsm::ModalBank<double>* b : refused) locked_slept = locked_slept || b->asleep();
  }
  CHECK_FALSE(locked_slept);
  CHECK(bar_sleeps >= 1);
  CHECK(audit.max_rel_error < 1e-12);
}

// sleep-cb D0: the host rule on its own. The board above is also on the rigid junction, so
// the rigid-port rule refused it whatever the host rule did. The M2 key (StringKey) has no
// rigid junction: a lumped board hosts both polarizations of a string, and a hammer reaches
// them through a felt contact. With the host rule removed, its board slept under ringing
// strings and the balance broke by 2.5e-3 per step. Here: the key's board refuses sleep
// before the first prepare (prepare() returns invalid_argument) and after it (set_sleep
// does), also while a later topology change leaves the cluster unprepared; a plain bank
// that becomes a host is refused at the next prepare; the hammer, on a contact only, may
// sleep and is woken by the set_state that throws it, as StringKey::strike does.
TEST_CASE("sleep is refused on a host with no rigid port, as in the M2 key", "[cluster][sleep]") {
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> board(1, 1, fs), hammer(1, 1, fs), spare(1, 1, fs);
  set_physical_mode(board.bank, 0.02, 500.0, 2.0e5, fs);  // StringKey's default lumped board
  set_physical_mode(spare.bank, 0.05, 2.0, 2.0e4, fs);    // a plain bank until it hosts a string
  bdsm::ModeCoeffs hc;
  REQUIRE(bdsm::design_rigid_body(8e-3, fs, hc) == bdsm::Status::ok);
  hammer.bank.set_mode(0, hc);
  hammer.bank.set_weight(0, 0, 1.0);
  hammer.bank.prepare();
  bdsm::StringPhysics sp = ideal_string(262.0, 0.62);
  sp.b1 = 3.0;
  const int modes = bdsm::string_mode_count(sp, fs);
  bdsmtest::OwnedString<double> vert(modes, 1, fs), horiz(modes, 1, fs), extra(modes, 1, fs);
  const double pos[1] = {0.125};
  for (bdsm::CBString<double>* str : {&vert.str, &horiz.str, &extra.str})
    REQUIRE(bdsm::configure_cb_string(*str, sp, pos) == bdsm::Status::ok);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 3, .strings = 3, .ports = 3, .junctions = 0, .contacts = 1, .terms = 3, .host_ports = 2}, fs);
  auto& cl = oc.cluster;
  const int ib = cl.add_bank(&board.bank), ih = cl.add_bank(&hammer.bank), ix = cl.add_bank(&spare.bank);
  const int iv = cl.add_string(&vert.str, ib, 0, 1.0);
  const int iz = cl.add_string(&horiz.str, ib, 0, std::sqrt(0.1));
  REQUIRE(iv == 0);
  REQUIRE(iz == 1);
  const double theta = std::atan2(0.05, 0.95);  // StringKey's 95/5 force split
  const bdsm::Term felt[3] = {{cl.bank_port(ih, 0), 1.0},
                              {cl.string_port(iv, 0), -std::cos(theta)},
                              {cl.string_port(iz, 0), -std::sin(theta)}};
  REQUIRE(cl.add_contact(felt, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1)) == 0);
  const double e_sleep = 1e-10;
  // Before the first prepare nothing is locked: set_sleep accepts, and prepare() refuses.
  REQUIRE(board.bank.set_sleep(e_sleep) == bdsm::Status::ok);
  CHECK(cl.prepare() == bdsm::Status::invalid_argument);
  CHECK_FALSE(cl.prepared());
  REQUIRE(board.bank.set_sleep(0.0) == bdsm::Status::ok);
  REQUIRE(hammer.bank.set_sleep(e_sleep) == bdsm::Status::ok);  // a contact port only: allowed
  REQUIRE(spare.bank.set_sleep(e_sleep) == bdsm::Status::ok);   // no string, no junction: allowed
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  CHECK(board.bank.sleep_locked());
  CHECK(board.bank.set_sleep(e_sleep) == bdsm::Status::invalid_argument);
  CHECK(board.bank.set_sleep(e_sleep, 0.0) == bdsm::Status::invalid_argument);
  CHECK_FALSE(board.bank.sleep_enabled());
  CHECK(vert.str.bank().sleep_locked());
  CHECK(horiz.str.bank().sleep_locked());
  CHECK_FALSE(hammer.bank.sleep_locked());
  CHECK_FALSE(spare.bank.sleep_locked());
  // A string attached to the plain bank makes it a host. The cluster is unprepared until the
  // next prepare(); the board stays locked meanwhile, and the new host, with sleep enabled,
  // makes that prepare() fail.
  REQUIRE(cl.add_string(&extra.str, ix, 0, 1.0) == 2);
  CHECK_FALSE(cl.prepared());
  CHECK(board.bank.set_sleep(e_sleep) == bdsm::Status::invalid_argument);
  CHECK(cl.prepare() == bdsm::Status::invalid_argument);
  CHECK_FALSE(cl.prepared());
  REQUIRE(spare.bank.set_sleep(0.0) == bdsm::Status::ok);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  CHECK(spare.bank.sleep_locked());
  CHECK(spare.bank.set_sleep(e_sleep) == bdsm::Status::invalid_argument);
  CHECK(board.bank.sleep_locked());
  CHECK(board.bank.set_sleep(e_sleep) == bdsm::Status::invalid_argument);
  // Play the key: the hammer falls asleep at rest, set_state throws it (and wakes it), it
  // strikes both polarizations and rebounds. The hosts never sleep, and every step balances.
  cl.set_contact_compression(0, -1e-3);
  const int throw_at = static_cast<int>(0.1 * fs);
  bdsmtest::AuditRun<double> audit;
  bool hammer_slept = false, host_slept = false;
  int first_contact = -1;
  for (int k = 0; k < static_cast<int>(0.4 * fs); ++k) {
    if (k == throw_at) {
      hammer_slept = hammer.bank.asleep();
      hammer.bank.set_state(0, 0.0, 2.0);
      CHECK_FALSE(hammer.bank.asleep());
    }
    audit.step(cl, 1e-30);
    if (first_contact < 0 && cl.contact_state(0).force > 0.0) first_contact = k;
    host_slept = host_slept || board.bank.asleep() || spare.bank.asleep();
  }
  CHECK(hammer_slept);
  CHECK(first_contact > throw_at);
  CHECK(first_contact < throw_at + 48);  // a 1 mm gap at 2 m/s: 0.5 ms
  CHECK(board.bank.energy() > 0.0);
  CHECK_FALSE(host_slept);
  CHECK(audit.max_rel_error < 1e-12);
  CHECK(cl.newton_failures() == 0);
}

// Decision 4 of the sleep fix: the T3 audit through sleep and wake. Allowed banks: a
// resonator on a spring-damper (the spring's force wakes it at the next step, so it cycles),
// a resonator behind an open contact that a thrown hammer later closes, and the hammer,
// which sleeps at rest and wakes on the known effort that throws it. Every step must
// balance to T3's 1e-9 (it does to rounding level), the transitions included.
TEST_CASE("T3 balance holds through sleep and wake in a cluster", "[cluster][sleep][T3]") {
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> source(2, 1, fs), r1(3, 1, fs), r2(3, 1, fs), hammer(1, 1, fs);
  set_resonant_modes(source.bank, {150.0, 410.0}, {1.0, 0.8}, 25.0, 0.02, fs);
  set_resonant_modes(r1.bank, {230.0, 520.0, 870.0}, {1.0, -0.7, 0.5}, 30.0, 0.01, fs);
  set_resonant_modes(r2.bank, {310.0, 640.0, 1130.0}, {1.0, 0.6, -0.4}, 30.0, 0.01, fs);
  bdsm::ModeCoeffs hc;
  REQUIRE(bdsm::design_rigid_body(0.008, fs, hc) == bdsm::Status::ok);
  hammer.bank.set_mode(0, hc);
  hammer.bank.set_weight(0, 0, 1.0);
  hammer.bank.prepare();
  const double e_sleep = 1e-10;
  bdsm::ModalBank<double>* sleepers[3] = {&r1.bank, &r2.bank, &hammer.bank};
  for (bdsm::ModalBank<double>* b : sleepers) REQUIRE(b->set_sleep(e_sleep) == bdsm::Status::ok);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 4, .strings = 0, .ports = 4, .junctions = 1, .contacts = 1, .terms = 4, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int is = cl.add_bank(&source.bank), i1 = cl.add_bank(&r1.bank), i2 = cl.add_bank(&r2.bank),
            ih = cl.add_bank(&hammer.bank);
  const bdsm::Term spring[2] = {{cl.bank_port(i1, 0), 1.0}, {cl.bank_port(is, 0), -1.0}};
  const bdsm::Term felt[2] = {{cl.bank_port(ih, 0), 1.0}, {cl.bank_port(i2, 0), -1.0}};
  REQUIRE(cl.add_spring_damper(spring, 3e3, 0.2) == 0);
  REQUIRE(cl.add_contact(felt, bdsm::ContactLaw::from_reference(50.0, 1e-3, 2.5, 0.1)) == 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  cl.set_contact_compression(0, -1e-3);  // 1 mm gap: open
  const int throw_at = static_cast<int>(1.0 * fs);
  bdsmtest::AuditRun<double> audit;
  double worst_transition = 0.0;
  int sleeps[3] = {0, 0, 0}, wakes[3] = {0, 0, 0};
  int first_contact = -1, r2_woke_at = -1, hammer_woke_at = -1;
  bool r2_asleep_before_contact = false, hammer_asleep_before_throw = false;
  for (int k = 0; k < static_cast<int>(1.6 * fs); ++k) {
    if (k == 0) {
      cl.external_bank_effort(i1, 0, 0.5);
      cl.external_bank_effort(i2, 0, 0.5);
    }
    if (k >= throw_at && k < throw_at + 48) cl.external_bank_effort(ih, 0, 4.0);  // throw the hammer
    if (k == throw_at) hammer_asleep_before_throw = hammer.bank.asleep();
    bool was[3];
    for (int b = 0; b < 3; ++b) was[b] = sleepers[b]->asleep();
    const double before = audit.max_rel_error;
    audit.max_rel_error = 0.0;
    audit.step(cl, 1e-30);
    const double rel = audit.max_rel_error;
    audit.max_rel_error = std::fmax(before, rel);
    bool transition = false;
    for (int b = 0; b < 3; ++b) {
      if (!was[b] && sleepers[b]->asleep()) {
        ++sleeps[b];
        transition = true;
        CHECK(sleepers[b]->last_audit().discarded < e_sleep);
      }
      if (was[b] && !sleepers[b]->asleep()) {
        ++wakes[b];
        transition = true;
        if (b == 1 && r2_woke_at < 0) r2_woke_at = k;
        if (b == 2 && hammer_woke_at < 0) hammer_woke_at = k;
      }
    }
    if (transition) worst_transition = std::fmax(worst_transition, rel);
    if (first_contact < 0 && cl.contact_state(0).force > 0.0) {
      first_contact = k;
      r2_asleep_before_contact = was[1];
    }
  }
  WARN("sleep/wake in a cluster: worst per-step balance "
       << audit.max_rel_error << ", at transitions " << worst_transition << "; sleeps " << sleeps[0] << "/"
       << sleeps[1] << "/" << sleeps[2] << ", wakes " << wakes[0] << "/" << wakes[1] << "/" << wakes[2]);
  CHECK(audit.max_rel_error < 1e-12);  // T3 asks for 1e-9
  CHECK(worst_transition < 1e-12);
  CHECK(sleeps[0] >= 2);  // the spring-coupled resonator cycles
  CHECK(wakes[0] >= 2);
  CHECK(hammer_asleep_before_throw);  // the hammer slept at rest ...
  CHECK(hammer_woke_at == throw_at);  // ... and woke on the known effort of its throw
  REQUIRE(first_contact > throw_at);
  CHECK(r2_asleep_before_contact);     // the struck resonator slept behind the open contact ...
  CHECK(r2_woke_at == first_contact);  // ... and woke on the contact's first solved force
  CHECK(sleeps[1] >= 2);               // and slept again after ringing down
  CHECK(cl.newton_failures() == 0);
}

// tools D0: Cluster::init checked only that each capacity was non-negative. Products of
// capacities (ports^2 doubles for the effective admittance, and as many for prepare's scratch)
// were formed in std::size_t before Arena::alloc saw them: where size_t has 32 bits (the
// Cortex-M7 target), 65536 ports wrapped to an empty block and 65537 to one of 1 MB, init
// returned ok, and prepare() wrote the effective admittance megabytes past it. And a solver port
// stores its owner in 16 bits: a port on bank 32768 got owner -32768, which prepare() used as an
// index. init now refuses both before it touches the arena, and required_bytes returns SIZE_MAX.
// Since ADR-0002 step A2 the effective admittance is evaluated on demand, not stored, so prepare's
// scratch (max(ports, ...)^2 doubles) is the one block quadratic in the ports.
TEST_CASE("Cluster capacities that its storage cannot count are refused (tools D0)", "[cluster][arena]") {
  using Cl = bdsm::Cluster<double>;
  constexpr std::size_t kSizeMax = std::numeric_limits<std::size_t>::max();
  constexpr std::size_t kSize32 = 0xFFFFFFFFu;  // SIZE_MAX of a 32-bit target
  const double fs = 48000.0;
  const Cl::Capacity small{
      .banks = 1, .strings = 1, .ports = 2, .junctions = 1, .contacts = 1, .terms = 4, .host_ports = 1};
  CHECK(Cl::capacity_fits(small));
  CHECK(Cl::capacity_fits(small, kSize32));
  CHECK(Cl::required_bytes(small) < 64 * 1024);
  // Ports: 65536 and 65537 need 2^32 doubles or more, which a 32-bit size_t cannot count (a
  // 64-bit one can); about 23 000 is the most it holds. On a 64-bit host, 1 518 500 250 ports
  // need 8 (2^61 + 3.6e7) bytes for prepare's scratch, which wrap past 2^64 to 291 MB, and
  // INT_MAX ports pass 2^64 bytes as well.
  constexpr int kWrapping64 = 1518500250;
  for (const int ports : {65536, 65537, 23200, kWrapping64, std::numeric_limits<int>::max()}) {
    INFO(ports << " ports");
    Cl::Capacity cap = small;
    cap.ports = ports;
    CHECK_FALSE(Cl::capacity_fits(cap, kSize32));
    if constexpr (sizeof(std::size_t) >= 8) {
      const bool counted = ports < kWrapping64;
      CHECK(Cl::capacity_fits(cap) == counted);
      if (counted)
        CHECK(Cl::required_bytes(cap) >
              8 * static_cast<std::size_t>(ports) * static_cast<std::size_t>(ports));
      else
        CHECK(Cl::required_bytes(cap) == kSizeMax);
    }
  }
  Cl::Capacity many_ports = small;
  many_ports.ports = 23000;
  CHECK(Cl::capacity_fits(many_ports, kSize32));
  // Banks and strings: at most 32767 each (kMaxOwners).
  for (const bool strings : {false, true}) {
    INFO((strings ? "strings" : "banks"));
    Cl::Capacity cap = small;
    (strings ? cap.strings : cap.banks) = Cl::kMaxOwners;
    CHECK(Cl::capacity_fits(cap));
    CHECK(Cl::capacity_fits(cap, kSize32));
    (strings ? cap.strings : cap.banks) = Cl::kMaxOwners + 1;
    CHECK_FALSE(Cl::capacity_fits(cap));
    CHECK(Cl::required_bytes(cap) == kSizeMax);
  }
  CHECK(Cl::kMaxOwners == 32767);
  // init refuses such a capacity before it touches the arena, and the cluster stays
  // uninitialized, also after an earlier successful init.
  bdsm::HeapArena arena(Cl::required_bytes(small) + 64 * 1024 * 1024);
  Cl cl;
  Cl::Capacity banks = small;
  banks.banks = 32768;
  Cl::Capacity ports = small;
  ports.ports = std::numeric_limits<int>::max();
  Cl::Capacity negative = small;
  negative.terms = -1;
  for (const Cl::Capacity& bad : {banks, ports, negative}) {
    arena.reset();
    REQUIRE(cl.init(arena, small, fs) == bdsm::Status::ok);
    const std::size_t used = arena.used();
    CHECK(cl.init(arena, bad, fs) == bdsm::Status::invalid_argument);
    CHECK(arena.used() == used);
    CHECK_FALSE(cl.initialized());
    CHECK(Cl::required_bytes(bad) == kSizeMax);
  }
  // The largest owner index works: 32767 banks (one bank added again and again), a solver port
  // on the last of them, whose effective admittance is that bank's.
  bdsmtest::OwnedBank<double> body(1, 1, fs);
  bdsm::ModeCoeffs mc;
  REQUIRE(bdsm::design_rigid_body(0.01, fs, mc) == bdsm::Status::ok);
  body.bank.set_mode(0, mc);
  body.bank.set_weight(0, 0, 1.0);
  Cl::Capacity widest = small;
  widest.banks = Cl::kMaxOwners;
  widest.strings = 0;
  bdsm::HeapArena wide(Cl::required_bytes(widest));
  REQUIRE(cl.init(wide, widest, fs) == bdsm::Status::ok);
  int added = 0;
  for (int b = 0; b < Cl::kMaxOwners; ++b) added += cl.add_bank(&body.bank) == b ? 1 : 0;
  CHECK(added == Cl::kMaxOwners);
  CHECK(cl.add_bank(&body.bank) == -1);
  const int port = cl.bank_port(Cl::kMaxOwners - 1, 0);
  REQUIRE(port == 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  CHECK(cl.effective_admittance(port, port) == body.bank.Y0(0, 0));
}

namespace {

// ------------------------------------------------------------------ host elimination

bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; }

/// A board with H host ports, each carrying one string (one interior port) of its own
/// physics and weight, so the strings' impedances differ and M = (I + Y_H Z_H)^-1 is not
/// symmetric; and a spring-damper on every host port, from the board port itself (even ports)
/// or from the string's interior port (odd ports, through G) to a 4-port bar, so the solver
/// efforts ge reach every row.
template <class T>
struct ElimRig {
  double fs = 48000.0;
  bdsmtest::OwnedBank<T> board, bar;
  std::vector<std::unique_ptr<bdsmtest::OwnedString<T>>> strings;
  std::unique_ptr<bdsmtest::OwnedCluster<T>> oc;

  explicit ElimRig(int H) : board(40, H, 48000.0), bar(6, 4, 48000.0) {
    auto fill = [&](bdsm::ModalBank<T>& bk, double f1, double m) {
      for (int n = 0; n < bk.modes(); ++n) {
        bdsm::ModeCoeffs c;
        REQUIRE(bdsm::design_resonant_mode(f1 * (1.0 + 0.83 * n), 3.0 + 0.4 * n, m, fs, c) ==
                bdsm::Status::ok);
        bk.set_mode(n, c);
        for (int p = 0; p < bk.ports(); ++p) bk.set_weight(p, n, std::cos(0.7 * n + 1.1 * p + 0.3 * n * p));
      }
      bk.prepare();
    };
    fill(board.bank, 60.0, 0.4);
    fill(bar.bank, 310.0, 0.05);
    oc = std::make_unique<bdsmtest::OwnedCluster<T>>(typename bdsm::Cluster<T>::Capacity{.banks = 2,
                                                                                         .strings = H,
                                                                                         .ports = 2 * H + 4,
                                                                                         .junctions = H,
                                                                                         .contacts = 0,
                                                                                         .terms = 2 * H,
                                                                                         .host_ports = H},
                                                     fs);
    bdsm::Cluster<T>& cl = oc->cluster;
    REQUIRE(cl.add_bank(&board.bank) == 0);
    REQUIRE(cl.add_bank(&bar.bank) == 1);
    for (int a = 0; a < H; ++a) {
      bdsm::StringPhysics sp = ideal_string(70.0 * (1.0 + 0.29 * a), 0.4 + 0.05 * (a % 7));
      sp.max_modes = 10 + a % 5;
      strings.push_back(std::make_unique<bdsmtest::OwnedString<T>>(bdsm::string_mode_count(sp, fs), 1, fs));
      const double pos[1] = {0.12 + 0.01 * a};
      REQUIRE(bdsm::configure_cb_string(strings.back()->str, sp, pos) == bdsm::Status::ok);
      REQUIRE(cl.add_string(&strings.back()->str, 0, a, 0.4 + 0.6 * std::fabs(std::cos(0.9 * a))) == a);
    }
    for (int a = 0; a < H; ++a) {
      const int from = a % 2 == 0 ? cl.bank_port(0, a) : cl.string_port(a, 0);
      const bdsm::Term row[2] = {{from, 1.0}, {cl.bank_port(1, (a + a / 4) % 4), -1.0}};
      REQUIRE(cl.add_spring_damper(row, 2e3 + 500.0 * a, 0.1 + 0.05 * a) >= 0);
    }
    REQUIRE(cl.prepare() == bdsm::Status::ok);
  }

  void step(int k) {
    bdsm::Cluster<T>& cl = oc->cluster;
    const int H = cl.host_ports();
    if (k % 23 == 1) cl.external_string_effort(k % H, 0, 0.3);
    if (k % 31 == 5) cl.external_bank_effort(0, k % H, 0.02);
    if (k % 17 == 3) cl.external_bank_effort(1, k % 4, -0.05);
    cl.step();
  }
};

/// Whether this build evaluates `d += a * r` as one fused multiply-add (one rounding) or as a
/// rounded product and a rounded sum. bdsm_fp_rules turns implicit contraction off, so it is the
/// second on every compiler; Cluster::column_update writes its terms as bdsm::fmadd, fused
/// exactly where bdsm::kFastFma<double>.
bool contracts_multiply_add() {
  volatile double vd = -1.0;
  volatile double va = 1.0 + 0x1p-27;
  double d = vd;
  const double a = va;
  d += a * a;  // (1 + 2^-27)^2 - 1 = 2^-26 + 2^-54: rounding the product first loses the 2^-54
  return d != 0x1p-26;
}

/// One term d + s a r (s = +1 or -1) evaluated as documented: fused, or the product rounded first.
double term(double d, double s, double a, double r, bool fused) {
  if (fused) return std::fma(s * a, r, d);
  const double p = a * r;
  return s > 0.0 ? d + p : d - p;
}

/// How the reference evaluates the elimination: the documented way, or a variant of it.
struct Arithmetic {
  bool fused = true;      ///< each term one fused multiply-add (else the product rounded first)
  bool reversed = false;  ///< j = loaded - 1, ..., 0 (and n - 1, ..., 0 in delta) instead of upward
  bool split = false;     ///< delta0 as rhs - MY (Z rhs) - MY R0H, two terms per j (the M form)
};

/// delta0 and delta of the last step, recomputed from the cluster's MY, Z and vectors for a
/// single host block: delta0_i starts at rhs_i and, for j = 0, 1, ... over the loaded rows
/// (Z_j > 0), subtracts MY_ij c_j with c_j = Z_j rhs_j + R0H_j (one multiply-add); delta_i
/// starts at the cluster's delta0_i and adds MY_ij ge_j for j = 0, 1, ... with ge_j != 0.
template <class T>
void eliminate(const bdsm::Cluster<T>& cl, const Arithmetic& ar, std::vector<double>& delta0,
               std::vector<double>& delta) {
  const int n = cl.host_ports();
  delta0.assign(static_cast<std::size_t>(n), 0.0);
  delta.assign(static_cast<std::size_t>(n), 0.0);
  for (int i = 0; i < n; ++i) {
    double d0 = cl.host_row(i).rhs;
    double d = cl.host_row(i).delta0;
    for (int jj = 0; jj < n; ++jj) {
      const int j = ar.reversed ? n - 1 - jj : jj;
      const auto r = cl.host_row(j);
      const double z = cl.host_Z(j);
      if (z > 0.0) {
        if (ar.split) {
          d0 = term(d0, -1.0, cl.host_MY(i, j), z * r.rhs, ar.fused);
          d0 = term(d0, -1.0, cl.host_MY(i, j), r.r0h, ar.fused);
        } else {
          const double c = ar.fused ? std::fma(z, r.rhs, r.r0h) : z * r.rhs + r.r0h;
          d0 = term(d0, -1.0, cl.host_MY(i, j), c, ar.fused);
        }
      }
      if (r.ge != 0.0) d = term(d, 1.0, cl.host_MY(i, j), r.ge, ar.fused);
    }
    delta0[static_cast<std::size_t>(i)] = d0;
    delta[static_cast<std::size_t>(i)] = d;
  }
}

/// Over 300 steps of an ElimRig, every row of delta0 and delta equals the documented sum bit
/// for bit; and each variant (j reversed, the M form's two terms per j, the other rounding)
/// differs from it somewhere, so the comparison would see a change of order or rounding.
template <class T>
void check_elimination(int H) {
  ElimRig<T> rig(H);
  const bdsm::Cluster<T>& cl = rig.oc->cluster;
  REQUIRE(cl.host_ports() == H);
  bool M_symmetric = true;  // then M and its transpose could not be told apart
  for (int i = 0; i < H; ++i) {
    CHECK(cl.host_Z(i) > 0.0);  // every row carries a string
    for (int j = 0; j < H; ++j) {
      CHECK(same_bits(cl.host_MY(i, j), cl.host_MY(j, i)));
      M_symmetric = M_symmetric && cl.host_M(i, j) == cl.host_M(j, i);
    }
  }
  CHECK_FALSE(M_symmetric);
  CHECK_FALSE(contracts_multiply_add());
  const bool fused = bdsm::kFastFma<double>;
  const Arithmetic documented{fused};
  const Arithmetic variants[] = {{fused, true, false}, {fused, false, true}, {!fused}};
  bool d0_seen[3] = {}, d_seen[3] = {};
  long d0_diff = -1, d_diff = -1;
  int nonzero_ge = 0;
  std::vector<double> d0, d, v0, v;
  for (int k = 0; k < 300; ++k) {
    rig.step(k);
    eliminate(cl, documented, d0, d);
    for (int i = 0; i < H; ++i) {
      if (d0_diff < 0 && !same_bits(cl.host_row(i).delta0, d0[static_cast<std::size_t>(i)])) d0_diff = k;
      if (d_diff < 0 && !same_bits(cl.host_row(i).delta, d[static_cast<std::size_t>(i)])) d_diff = k;
      nonzero_ge += cl.host_row(i).ge != 0.0 ? 1 : 0;
    }
    for (int m = 0; m < 3; ++m) {
      eliminate(cl, variants[m], v0, v);
      for (int i = 0; i < H; ++i) {
        d0_seen[m] =
            d0_seen[m] || !same_bits(v0[static_cast<std::size_t>(i)], d0[static_cast<std::size_t>(i)]);
        d_seen[m] = d_seen[m] || !same_bits(v[static_cast<std::size_t>(i)], d[static_cast<std::size_t>(i)]);
      }
    }
  }
  INFO((sizeof(T) == 4 ? "float" : "double")
       << ", H = " << H << ", terms " << (fused ? "fused" : "rounded product first")
       << ": first delta0 difference at step " << d0_diff << ", first delta difference at step " << d_diff);
  CHECK(d0_diff == -1);
  CHECK(d_diff == -1);
  CHECK(nonzero_ge > 100 * H);  // the solver efforts reached the rows on most steps
  // With a few terms per row the order may not matter; from 8 on it does, and the rounding
  // always does.
  if (H >= 8) {
    CHECK(d0_seen[0]);  // j reversed in delta0
    CHECK(d_seen[0]);   // and in delta
  }
  CHECK(d0_seen[1]);  // the M form's two terms per j
  CHECK(d0_seen[2]);  // the other rounding, in delta0
  CHECK(d_seen[2]);   // and in delta
}

}  // namespace

TEST_CASE("the host elimination adds each row's terms in the documented order and rounding",
          "[cluster][elim]") {
  // Cluster::host_free_phase and apply_phase: column by column, each row in the order
  // j = 0, 1, ..., each term one multiply-add (bdsm::fmadd: fused where the target has fast FMA).
  for (const int H : {3, 8, 16, 32}) {
    check_elimination<float>(H);
    check_elimination<double>(H);
  }
}
