// Cluster: Craig-Bampton strings on hosts, rigid and spring-damper junctions, T2 energy drift.
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "pm/junctions/cluster.hpp"
#include "pm/resonators/string_modes.hpp"

#include "test_util.hpp"

using pmtest::kPi;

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

pm::StringPhysics ideal_string(double f0, double length) {
  pm::StringPhysics s;
  s.length_m = length;
  s.core_diameter_m = 1.0e-3;
  s.youngs_pa = 0.0;  // B = 0: ideal string
  s.b1 = 0.0;
  s.b2 = 0.0;
  s.tension_n = pm::string_tension_for_f0(s, f0);
  return s;
}

}  // namespace

TEST_CASE("Craig-Bampton boundary constants are passive and match the residual mass", "[cb]") {
  const double fs = 48000.0;
  pm::StringPhysics s = ideal_string(262.0, 0.62);
  const int N = 40;
  pmtest::OwnedString<double> os(N, 1, fs);
  const double pos[1] = {0.125};
  REQUIRE(pm::configure_cb_string(os.str, s, pos) == pm::Status::ok);
  const double mu = pm::string_mu(s);
  CHECK(os.str.boundary_mass() == Catch::Approx(mu * s.length_m / 3.0));
  CHECK(os.str.boundary_stiffness() == Catch::Approx(s.tension_n / s.length_m));
  // Residual mass >= the continuous-time truncation 2 mu L / pi^2 sum_{n>N} 1/n^2.
  double tail = 0.0;
  for (int n = N + 1; n < 2000000; ++n) tail += 1.0 / (static_cast<double>(n) * n);
  const double trunc = 2.0 * mu * s.length_m / (kPi * kPi) * tail;
  CHECK(os.str.residual_mass() > trunc);
  CHECK(os.str.residual_mass() < 4.0 * trunc);  // warping (Delta_n > 1) adds a little
  CHECK(os.str.Z() > 0.0);
  // Z is of the order of the characteristic impedance sqrt(T mu).
  const double zc = std::sqrt(s.tension_n * mu);
  CHECK(os.str.Z() > 0.1 * zc);
  CHECK(os.str.Z() < 10.0 * zc);
}

TEST_CASE("string on a free mass rings at the roots of tan z = beta / z", "[cb]") {
  const double fs = 48000.0;
  const double f0 = 100.0, L = 0.8;
  pm::StringPhysics s = ideal_string(f0, L);
  s.max_modes = 80;
  const double mu = pm::string_mu(s);
  const double beta = 0.5;  // mu L / M
  const double M = mu * L / beta;
  const int N = pm::string_mode_count(s, fs);

  pmtest::OwnedString<double> os(N, 1, fs);
  const double pos[1] = {0.37};
  REQUIRE(pm::configure_cb_string(os.str, s, pos) == pm::Status::ok);
  pmtest::OwnedBank<double> mass(1, 1, fs);
  pm::ModeCoeffs c;
  REQUIRE(pm::design_rigid_body(M, fs, c) == pm::Status::ok);
  mass.bank.set_mode(0, c);
  mass.bank.set_weight(0, 0, 1.0);
  mass.bank.prepare();

  pmtest::OwnedCluster<double> oc(
      {.banks = 1, .strings = 1, .ports = 2, .junctions = 1, .contacts = 0, .terms = 4, .host_ports = 2}, fs);
  auto& cl = oc.cluster;
  const int b = cl.add_bank(&mass.bank);
  const int st = cl.add_string(&os.str, b, 0, 1.0);
  REQUIRE(st == 0);
  REQUIRE(cl.prepare() == pm::Status::ok);

  std::vector<double> y;
  const int steps = static_cast<int>(4.0 * fs);
  pmtest::AuditRun<double> audit;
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
    CHECK(std::fabs(pmtest::cents(got, expect)) < 1.0);
    // The coupling matters: the measured frequency is far closer to the coupled root
    // than to the fixed-end value k f0.
    if (k > 0) CHECK(std::fabs(got - expect) < 0.1 * std::fabs(expect - k * f0));
  }
  CHECK(audit.max_rel_error < 1e-10);
}

TEST_CASE("rigid junction makes two oscillators one", "[junction]") {
  const double fs = 48000.0;
  pmtest::OwnedBank<double> a(1, 1, fs), b(1, 1, fs);
  pm::ModeCoeffs ca, cb;
  const double m1 = 0.01, k1 = 4e3, m2 = 0.03, k2 = 2e4;
  REQUIRE(pm::design_physical_mode(m1, 0.0, k1, fs, ca) == pm::Status::ok);
  REQUIRE(pm::design_physical_mode(m2, 0.0, k2, fs, cb) == pm::Status::ok);
  a.bank.set_mode(0, ca);
  a.bank.set_weight(0, 0, 1.0);
  b.bank.set_mode(0, cb);
  b.bank.set_weight(0, 0, 1.0);
  pmtest::OwnedCluster<double> oc(
      {.banks = 2, .strings = 0, .ports = 2, .junctions = 1, .contacts = 0, .terms = 4, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ia = cl.add_bank(&a.bank), ib = cl.add_bank(&b.bank);
  const int pa = cl.bank_port(ia, 0), pb = cl.bank_port(ib, 0);
  const pm::Term row[2] = {{pa, 1.0}, {pb, -1.0}};
  REQUIRE(cl.add_rigid(row) == 0);
  REQUIRE(cl.prepare() == pm::Status::ok);
  std::vector<double> y;
  pmtest::AuditRun<double> audit;
  for (int k = 0; k < static_cast<int>(2.0 * fs); ++k) {
    if (k == 0) cl.external_bank_effort(ia, 0, 1.0);
    audit.step(cl, 1e-30);
    CHECK(std::fabs(cl.port_flow(pa) - cl.port_flow(pb)) < 1e-14);
    y.push_back(cl.port_flow(pa));
  }
  // Mapped stiffness and mass add: frequency of the warped combined oscillator.
  const double omega_mapped = std::sqrt((ca.stiffness + cb.stiffness) / (m1 + m2));
  const double f_expect = std::atan(omega_mapped / (2.0 * fs)) * 2.0 * fs / (2.0 * kPi);
  CHECK(std::fabs(pmtest::cents(Spectrum(y, fs).peak_near(f_expect, 0.05), f_expect)) < 0.5);
  CHECK(audit.max_rel_error < 1e-12);
  CHECK(audit.max_constraint_work < 1e-20);
}

TEST_CASE("spring junction between two masses oscillates at the warped frequency", "[junction]") {
  const double fs = 48000.0;
  pmtest::OwnedBank<double> a(1, 1, fs), b(1, 1, fs);
  pm::ModeCoeffs ca, cb;
  const double m1 = 0.02, m2 = 0.05, k = 3e5, damping = 0.0;
  REQUIRE(pm::design_rigid_body(m1, fs, ca) == pm::Status::ok);
  REQUIRE(pm::design_rigid_body(m2, fs, cb) == pm::Status::ok);
  a.bank.set_mode(0, ca);
  a.bank.set_weight(0, 0, 1.0);
  b.bank.set_mode(0, cb);
  b.bank.set_weight(0, 0, 1.0);
  pmtest::OwnedCluster<double> oc(
      {.banks = 2, .strings = 0, .ports = 2, .junctions = 1, .contacts = 0, .terms = 4, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ia = cl.add_bank(&a.bank), ib = cl.add_bank(&b.bank);
  const pm::Term row[2] = {{cl.bank_port(ia, 0), 1.0}, {cl.bank_port(ib, 0), -1.0}};
  REQUIRE(cl.add_spring_damper(row, k, damping) == 0);
  REQUIRE(cl.prepare() == pm::Status::ok);
  std::vector<double> ext;
  pmtest::AuditRun<double> audit;
  for (int n = 0; n < static_cast<int>(1.0 * fs); ++n) {
    if (n == 0) cl.external_bank_effort(ia, 0, 5.0);
    audit.step(cl, 1e-30);
    ext.push_back(cl.junction_extension(0));
  }
  const double w = std::sqrt(k * (1.0 / m1 + 1.0 / m2));
  const double f_expect = std::atan(w / (2.0 * fs)) * 2.0 * fs / (2.0 * kPi);  // trapezoidal warping
  CHECK(std::fabs(pmtest::cents(Spectrum(ext, fs).peak_near(f_expect, 0.05), f_expect)) < 0.5);
  CHECK(audit.max_rel_error < 1e-12);
}

TEST_CASE("damper junction dissipates exactly what the audit reports", "[junction][energy]") {
  const double fs = 48000.0;
  pmtest::OwnedBank<double> a(3, 1, fs), b(2, 1, fs);
  for (int n = 0; n < 3; ++n) {
    pm::ModeCoeffs c;
    REQUIRE(pm::design_resonant_mode(150.0 * (n + 1), 0.0, 0.01, fs, c) == pm::Status::ok);
    a.bank.set_mode(n, c);
    a.bank.set_weight(0, n, 1.0 - 0.2 * n);
  }
  for (int n = 0; n < 2; ++n) {
    pm::ModeCoeffs c;
    REQUIRE(pm::design_resonant_mode(410.0 * (n + 1), 0.0, 0.02, fs, c) == pm::Status::ok);
    b.bank.set_mode(n, c);
    b.bank.set_weight(0, n, 0.7 + 0.2 * n);
  }
  pmtest::OwnedCluster<double> oc(
      {.banks = 2, .strings = 0, .ports = 2, .junctions = 1, .contacts = 0, .terms = 4, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ia = cl.add_bank(&a.bank), ib = cl.add_bank(&b.bank);
  const pm::Term row[2] = {{cl.bank_port(ia, 0), 1.0}, {cl.bank_port(ib, 0), -1.0}};
  REQUIRE(cl.add_spring_damper(row, 1e4, 3.0) == 0);
  REQUIRE(cl.prepare() == pm::Status::ok);
  pmtest::AuditRun<double> audit;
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
  pmtest::OwnedBank<double> board(3, 3, fs), plate(4, 1, fs), bar(2, 1, fs);
  auto lossless = [&](pm::ModalBank<double>& bk, double f1, double m) {
    for (int n = 0; n < bk.modes(); ++n) {
      pm::ModeCoeffs c;
      REQUIRE(pm::design_resonant_mode(f1 * (1.0 + 1.37 * n), 0.0, m, fs, c) == pm::Status::ok);
      bk.set_mode(n, c);
      for (int p = 0; p < bk.ports(); ++p) bk.set_weight(p, n, std::cos(0.7 * n + 1.1 * p));
    }
  };
  lossless(board.bank, 90.0, 0.5);
  lossless(plate.bank, 230.0, 0.2);
  lossless(bar.bank, 510.0, 0.05);
  pm::StringPhysics s1 = ideal_string(196.0, 0.7);
  pm::StringPhysics s2 = ideal_string(261.6, 0.6);
  s2.youngs_pa = 2e11;  // stiff
  pmtest::OwnedString<double> str1(pm::string_mode_count(s1, fs), 1, fs),
      str2(pm::string_mode_count(s2, fs), 2, fs);
  const double p1[1] = {0.11}, p2[2] = {0.125, 0.4};
  REQUIRE(pm::configure_cb_string(str1.str, s1, p1) == pm::Status::ok);
  REQUIRE(pm::configure_cb_string(str2.str, s2, p2) == pm::Status::ok);

  pmtest::OwnedCluster<double> oc(
      {.banks = 3, .strings = 2, .ports = 6, .junctions = 3, .contacts = 0, .terms = 8, .host_ports = 4}, fs);
  auto& cl = oc.cluster;
  const int ib = cl.add_bank(&board.bank), ip = cl.add_bank(&plate.bank), ir = cl.add_bank(&bar.bank);
  const int is1 = cl.add_string(&str1.str, ib, 0, 1.0);
  const int is2 = cl.add_string(&str2.str, ib, 1, std::sqrt(0.1));
  const pm::Term rigid[2] = {{cl.bank_port(ib, 2), 1.0}, {cl.bank_port(ip, 0), -1.0}};
  const pm::Term spring[2] = {{cl.bank_port(ir, 0), 1.0}, {cl.string_port(is2, 1), -1.0}};
  REQUIRE(cl.add_rigid(rigid) >= 0);
  REQUIRE(cl.add_spring_damper(spring, 2e3, 0.0) >= 0);
  REQUIRE(cl.prepare() == pm::Status::ok);

  pmtest::AuditRun<double> audit;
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
  pmtest::OwnedBank<double> a(1, 1, fs), b(1, 1, fs);
  pm::ModeCoeffs c;
  REQUIRE(pm::design_resonant_mode(100.0, 0.0, 0.1, fs, c) == pm::Status::ok);
  a.bank.set_mode(0, c);
  a.bank.set_weight(0, 0, 1.0);
  b.bank.set_mode(0, c);
  b.bank.set_weight(0, 0, 1.0);
  pmtest::OwnedCluster<double> oc(
      {.banks = 2, .strings = 0, .ports = 2, .junctions = 2, .contacts = 0, .terms = 4, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ia = cl.add_bank(&a.bank), ib = cl.add_bank(&b.bank);
  const pm::Term row[2] = {{cl.bank_port(ia, 0), 1.0}, {cl.bank_port(ib, 0), -1.0}};
  REQUIRE(cl.add_rigid(row) >= 0);
  REQUIRE(cl.add_rigid(row) >= 0);
  CHECK(cl.prepare() == pm::Status::invalid_argument);
}
