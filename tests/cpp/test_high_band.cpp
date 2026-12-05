// High-band loading (ADR-0002 section 5, step A1 part 2; the tests of 9.3): the bilinear
// Kelvin-Voigt element and one-port elements in a bank.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "pm/fp.hpp"
#include "pm/resonators/mode_design.hpp"

#include "test_util.hpp"

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kFN = 1500.0;

std::complex<double> kv_mobility(double R, double k, double m, double omega) {
  return 1.0 / std::complex<double>(R, omega * m - k / omega);
}

/// ADR-0002 5.3's element for R at fs: k_c = 2 pi f_N R, m_c = R / omega_w(16 kHz) with the
/// warped omega_w = 2 fs tan(pi 16 kHz / fs).
struct KV {
  double R = 0.0, k = 0.0, m = 0.0;
};
KV kv_defaults(double R, double fs) {
  return {R, 2.0 * kPi * kFN * R, R / (2.0 * fs * std::tan(kPi * 16000.0 / fs))};
}

/// The audit's sum for one bank: T * sum_i u_i^2, fused in element order.
double drive_energy(const pm::ModalBank<double>& b) {
  double s = 0.0;
  for (const double u : b.element_drive_row()) s = pm::fmadd(u, u, s);
  return b.step() * s;
}


}  // namespace

TEST_CASE("the bilinear Kelvin-Voigt element realizes R, k_c and m_c and the warped mobility",
          "[high_band][element]") {
  double worst_level = 0.0;
  double worst_mobility = 0.0;
  // ADR-0002 5.4: pole matching on the warped m_c realizes 0.497, 0.595, 0.925 R and 0.468,
  // 0.567, 0.917 k_c at 44.1, 48 and 96 kHz, whatever R.
  const double pole_matched_R[3] = {0.497, 0.595, 0.925};
  const double pole_matched_k[3] = {0.468, 0.567, 0.917};
  const double rates[3] = {44100.0, 48000.0, 96000.0};
  for (int r = 0; r < 3; ++r) {
    const double fs = rates[r];
    double min_resistive = 1e300;
    for (const double R : {377.0, 904.0, 265.0, 1.0, 5000.0}) {
      const KV e = kv_defaults(R, fs);
      const double k = e.k;
      const double m = e.m;
      pm::ModeCoeffs c;
      REQUIRE(pm::design_bilinear_mode(m, R, k, fs, c) == pm::Status::ok);
      const pm::PhysicalMode got = pm::realized_physical_mode(c, fs);
      worst_level = std::max({worst_level, std::fabs(got.damping / R - 1.0), std::fabs(got.stiffness / k - 1.0),
                              std::fabs(got.mass / m - 1.0)});
      for (int i = 0; i <= 400; ++i) {
        const double f = 20.0 * std::pow(0.49 * fs / 20.0, i / 400.0);
        const pm::Mobility y = pm::discrete_mobility(c, fs, f);
        const std::complex<double> yc = kv_mobility(R, k, m, 2.0 * fs * std::tan(kPi * f / fs));
        worst_mobility = std::max(worst_mobility, std::abs(std::complex<double>(y.re, y.im) - yc) / std::abs(yc));
      }
      for (double f = 1500.0; f <= 16000.0; f += 25.0)
        min_resistive = std::min(min_resistive, R * pm::discrete_mobility(c, fs, f).re);
      // Pole matching for comparison (why ADR-0002 Q6(c) chose the bilinear design).
      pm::ModeCoeffs pm_c;
      REQUIRE(pm::design_physical_mode(m, R, k, fs, pm_c) == pm::Status::ok);
      const pm::PhysicalMode pmr = pm::realized_physical_mode(pm_c, fs);
      CHECK(std::fabs(pmr.damping / R - pole_matched_R[r]) < 0.002);
      CHECK(std::fabs(pmr.stiffness / k - pole_matched_k[r]) < 0.002);
    }
    INFO("fs " << fs);
    CHECK(min_resistive >= 0.5);
    WARN("fs " << fs << ": min R Re Y_E over 1.5-16 kHz = " << min_resistive);
  }
  WARN("realized R, k_c, m_c: worst relative error " << worst_level << "; discrete against warped continuous mobility "
                                                     << worst_mobility);
  CHECK(worst_level <= 1e-12);
  CHECK(worst_mobility <= 1e-12);
  // A lossless element is exactly lossless: delta = 0.
  pm::ModeCoeffs c0;
  REQUIRE(pm::design_bilinear_mode(2e-3, 0.0, 3.5e6, 48000.0, c0) == pm::Status::ok);
  CHECK(c0.delta == 0.0);
  CHECK(c0.damping == 0.0);
  // The design refuses what is not a passive element.
  CHECK(pm::design_bilinear_mode(0.0, 1.0, 1.0, 48000.0, c0) == pm::Status::invalid_argument);
  CHECK(pm::design_bilinear_mode(1.0, -1.0, 1.0, 48000.0, c0) == pm::Status::invalid_argument);
  CHECK(pm::design_bilinear_mode(1.0, 1.0, -1.0, 48000.0, c0) == pm::Status::invalid_argument);
  CHECK(pm::design_bilinear_mode(1.0, 1.0, 1.0, 0.0, c0) == pm::Status::invalid_argument);
}

TEST_CASE("one-port elements in a bank: Y0, flows, displacement, the exact audit and sleep", "[high_band][bank]") {
  constexpr double fs = 48000.0;
  constexpr int kModes = 5;
  constexpr int kPorts = 6;  // the generic kernels (more than four ports)
  for (const int ports : {kPorts, 3}) {
    INFO("ports " << ports);
    pmtest::OwnedBank<double> plain(kModes, ports, fs);
    pmtest::OwnedBank<double> with(kModes, ports, fs, 3);
    std::mt19937_64 rng(7);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    for (int n = 0; n < kModes; ++n) {
      pm::ModeCoeffs c;
      REQUIRE(pm::design_resonant_mode(90.0 + 211.0 * n, 4.0 + n, 0.02 + 0.01 * n, fs, c) == pm::Status::ok);
      plain.bank.set_mode(n, c);
      with.bank.set_mode(n, c);
      for (int p = 0; p < ports; ++p) {
        const double w = u(rng);
        plain.bank.set_weight(p, n, w);
        with.bank.set_weight(p, n, w);
      }
    }
    // Two stacked elements on port 2, a lossless one on port 0.
    const int port_of[3] = {2, 2, 0};
    const double R_of[3] = {377.0, 120.0, 0.0};
    pm::ModeCoeffs ec[3];
    for (int i = 0; i < 3; ++i) {
      const KV e = kv_defaults(R_of[i] > 0.0 ? R_of[i] : 500.0, fs);
      REQUIRE(pm::design_bilinear_mode(e.m, R_of[i], e.k, fs, ec[i]) == pm::Status::ok);
      REQUIRE(with.bank.set_element(i, port_of[i], ec[i]) == pm::Status::ok);
    }
    CHECK(with.bank.set_element(3, 0, ec[0]) == pm::Status::invalid_argument);
    CHECK(with.bank.set_element(0, ports, ec[0]) == pm::Status::invalid_argument);
    plain.bank.prepare();
    with.bank.prepare();
    REQUIRE(with.bank.elements() == 3);
    // Y0: the dense sum, then y0_E on the element's diagonal, in element order; nothing else.
    for (int a = 0; a < ports; ++a)
      for (int b = 0; b < ports; ++b) {
        double want = plain.bank.Y0(a, b);
        if (a == b)
          for (int i = 0; i < 3; ++i)
            if (port_of[i] == a) want += with.bank.element_y0(i);
        CHECK(with.bank.Y0(a, b) == want);
      }
    // Random steps with external and solved efforts: f+ = f_free + Y0 e, the per-step balance,
    // the elements' part booked as T sum u^2 to the bit, the port displacement with q_E.
    double worst_balance = 0.0;
    double worst_prediction = 0.0;
    double ext[pm::ModalBank<double>::kMaxPorts] = {};
    double eff[pm::ModalBank<double>::kMaxPorts] = {};
    for (int step = 0; step < 3000; ++step) {
      for (int p = 0; p < ports; ++p) {
        ext[p] = (step % 7 == 0) ? u(rng) : 0.0;
        eff[p] = u(rng);
      }
      const double e0 = with.bank.energy();
      with.bank.free_pass(ext);
      with.bank.apply<true>(eff);
      const double e1 = with.bank.energy();
      const pm::BankStepAudit& au = with.bank.last_audit();
      const double scale = std::max({e0, e1, au.gross_work, 1e-30});
      worst_balance = std::max(worst_balance, std::fabs((e1 - e0) - (au.port_work - au.dissipated)) / scale);
      REQUIRE(au.element_dissipated == drive_energy(with.bank));
      REQUIRE(au.element_dissipated >= 0.0);
      REQUIRE(au.dissipated >= au.element_dissipated);
      for (int a = 0; a < ports; ++a) {
        double pred = with.bank.flow_free(a);
        double scale_a = std::fabs(pred);
        for (int b = 0; b < ports; ++b) {
          pred += with.bank.Y0(a, b) * eff[b];
          scale_a += std::fabs(with.bank.Y0(a, b) * eff[b]);
        }
        worst_prediction = std::max(worst_prediction, std::fabs(with.bank.flow_end(a) - pred) / scale_a);
      }
      if (step % 500 == 0) {
        double x = 0.0;
        for (int n = 0; n < kModes; ++n) x = pm::fmadd(with.bank.weight(2, n), with.bank.position(n), x);
        x += with.bank.element_position(0);
        x += with.bank.element_position(1);
        CHECK(with.bank.port_displacement(2) == x);
      }
    }
    WARN(ports << " ports: worst per-step balance " << worst_balance << ", worst |f+ - (f_free + Y0 e)| over "
               << "|f_free| + sum |Y0 e| " << worst_prediction);
    CHECK(worst_balance < 1e-13);
    CHECK(worst_prediction < 1e-13);
    // Sleep discards the elements with the modes.
    REQUIRE(with.bank.set_sleep(1e9, 0.0) == pm::Status::ok);
    with.bank.set_element_state(0, 1e-6, 2e-3);
    const double before = with.bank.energy();
    double el = 0.0;
    for (int i = 0; i < 3; ++i) el += with.bank.element_energy(i);
    REQUIRE(el > 0.0);
    const double discarded = with.bank.control_tick();
    CHECK(with.bank.asleep());
    CHECK(discarded == before);
    CHECK(with.bank.energy() == 0.0);
    for (int i = 0; i < 3; ++i) {
      CHECK(with.bank.element_velocity(i) == 0.0);
      CHECK(with.bank.element_position(i) == 0.0);
      CHECK(with.bank.element_drive(i) == 0.0);
    }
  }
}

TEST_CASE("an element in a bank has the designed discrete mobility, measured in time", "[high_band][bank]") {
  for (const double fs : {44100.0, 96000.0}) {
    pmtest::OwnedBank<double> ob(1, 1, fs, 1);
    pm::ModeCoeffs dummy;
    REQUIRE(pm::design_resonant_mode(100.0, 1.0, 1.0, fs, dummy) == pm::Status::ok);
    ob.bank.set_mode(0, dummy);  // weight 0 on the port: only the element moves it
    const KV e = kv_defaults(377.0, fs);
    pm::ModeCoeffs c;
    REQUIRE(pm::design_bilinear_mode(e.m, e.R, e.k, fs, c) == pm::Status::ok);
    REQUIRE(ob.bank.set_element(0, 0, c) == pm::Status::ok);
    ob.bank.prepare();
    for (const int cycles : {11, 60, 300, 1200}) {
      constexpr int kN = 4410;  // samples per window: an integer number of cycles
      const double f = fs * cycles / (kN * (fs / 44100.0));
      const int N = static_cast<int>(kN * (fs / 44100.0));
      ob.bank.clear();
      std::complex<double> acc(0.0, 0.0);
      for (int n = 0; n < 4 * N; ++n) {
        const double eff = std::cos(2.0 * kPi * f * n / fs);
        ob.bank.free_pass(nullptr);
        ob.bank.apply(&eff);
        const double vbar = 0.5 * (ob.bank.flow_now(0) + ob.bank.flow_end(0));
        if (n >= 3 * N) acc += vbar * std::polar(1.0, -2.0 * kPi * f * n / fs);
      }
      const std::complex<double> measured = 2.0 * acc / static_cast<double>(N);
      const pm::Mobility y = pm::discrete_mobility(c, fs, f);
      const std::complex<double> want(y.re, y.im);
      INFO("fs " << fs << ", f " << f);
      CHECK(std::abs(measured - want) / std::abs(want) < 1e-9);
      // ... and the drive is sqrt(R) vbar of the last step.
      CHECK(std::fabs(ob.bank.element_drive(0) -
                      std::sqrt(377.0) * 0.5 * (ob.bank.flow_now(0) + ob.bank.flow_end(0))) <=
            1e-15 * std::fabs(ob.bank.element_drive(0)) + 1e-300);
    }
  }
}
