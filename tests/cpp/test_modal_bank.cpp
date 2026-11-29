// ModalBank: pole matching, T1 accuracy, port contract (Y0, flow_free), per-mode energy balance.
#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/mode_design.hpp"

#include "test_util.hpp"

using pmtest::kPi;

TEST_CASE("pole matching puts the discrete poles on the targets", "[mode][design]") {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  const double T = 1.0 / fs;
  for (double f : {1.0, 27.5, 440.0, 5000.0, 0.3 * fs, 0.45 * fs, 0.499 * fs}) {
    for (double sigma : {0.0, 0.1, 5.0, 300.0}) {
      pm::ModeCoeffs c;
      REQUIRE(pm::design_resonant_mode(f, sigma, 0.01, fs, c) == pm::Status::ok);
      const pm::PolePair pp = pm::discrete_poly(c, fs);
      const double r = std::exp(-sigma * T);
      const double th = 2.0 * kPi * f * T;
      CHECK(pp.a1 == Catch::Approx(-2.0 * r * std::cos(th)).margin(1e-13));
      CHECK(pp.a2 == Catch::Approx(r * r).margin(1e-13));
      CHECK(c.y0 > 0.0);
      CHECK(c.damping >= 0.0);
    }
  }
}

TEST_CASE("overdamped, physical and rigid-body modes match their poles", "[mode][design]") {
  const double fs = 48000.0;
  const double T = 1.0 / fs;
  pm::ModeCoeffs c;
  // Overdamped mass-spring-damper: poles of m s^2 + c s + k.
  const double m = 0.02, cd = 500.0, k = 2e5;
  REQUIRE(pm::design_physical_mode(m, cd, k, fs, c) == pm::Status::ok);
  const double disc = std::sqrt(cd * cd - 4 * m * k);
  const double s1 = (-cd + disc) / (2 * m), s2 = (-cd - disc) / (2 * m);
  pm::PolePair pp = pm::discrete_poly(c, fs);
  CHECK(pp.a1 == Catch::Approx(-(std::exp(s1 * T) + std::exp(s2 * T))).margin(1e-13));
  CHECK(pp.a2 == Catch::Approx(std::exp((s1 + s2) * T)).margin(1e-13));
  // Underdamped physical mode equals the resonant design.
  pm::ModeCoeffs c2, c3;
  REQUIRE(pm::design_physical_mode(0.01, 0.2, 4e4, fs, c2) == pm::Status::ok);
  const double sigma = 0.2 / 0.02, wd = std::sqrt(4e4 / 0.01 - sigma * sigma);
  REQUIRE(pm::design_resonant_mode(wd / (2 * kPi), sigma, 0.01, fs, c3) == pm::Status::ok);
  CHECK(c2.c_q == Catch::Approx(c3.c_q).epsilon(1e-12));
  CHECK(c2.c_v == Catch::Approx(c3.c_v).epsilon(1e-12));
  // Rigid body: v+ = v + (T/m) u.
  REQUIRE(pm::design_rigid_body(0.008, fs, c) == pm::Status::ok);
  CHECK(c.c_v == 0.0);
  CHECK(c.c_q == 0.0);
  CHECK(c.y0 == Catch::Approx(T / 0.008).epsilon(1e-15));
  // Out of range.
  CHECK(pm::design_resonant_mode(0.5 * fs, 0.0, 1.0, fs, c) == pm::Status::invalid_argument);
  CHECK(pm::design_resonant_mode(100.0, -1.0, 1.0, fs, c) == pm::Status::invalid_argument);
}

// T1: free-decay frequency within 0.1 cent and T60 within 1% for modes up to 0.45 fs.
template <class T>
static void run_t1(double fs) {
  std::vector<double> freqs;
  for (double f = 20.0; f < 0.45 * fs; f *= 1.35) freqs.push_back(f);
  freqs.push_back(0.45 * fs);
  const std::vector<double> t60s = {0.05, 0.5, 5.0, 30.0, 60.0};
  const int n_modes = static_cast<int>(freqs.size() * t60s.size());
  pmtest::OwnedBank<T> ob(n_modes, 1, fs);
  std::vector<pm::ModeCoeffs> coeffs;
  std::vector<double> target_f, target_t60;
  int idx = 0;
  for (double t60 : t60s) {
    for (double f : freqs) {
      pm::ModeCoeffs c;
      REQUIRE(pm::design_resonant_mode(f, pm::decay_from_t60(t60), 1.0, fs, c) == pm::Status::ok);
      ob.bank.set_mode(idx, c);
      ob.bank.set_weight(0, idx, 1.0);
      coeffs.push_back(c);
      target_f.push_back(f);
      target_t60.push_back(t60);
      ++idx;
    }
  }
  ob.bank.prepare();
  for (int n = 0; n < n_modes; ++n) ob.bank.set_state(n, 0.0, 1.0);
  std::vector<pmtest::ModeTracker> trackers;
  for (const auto& c : coeffs) trackers.emplace_back(c, fs);
  // Two seconds, or until a fast mode has decayed 120 dB (it is then excluded).
  const int steps = static_cast<int>(2.0 * fs);
  std::vector<int> stop(static_cast<std::size_t>(n_modes), steps);
  for (int n = 0; n < n_modes; ++n) {
    const double t_stop = 0.9 * target_t60[static_cast<std::size_t>(n)] * 2.0;  // 120 dB
    stop[static_cast<std::size_t>(n)] = std::min(steps, static_cast<int>(t_stop * fs));
  }
  for (int k = 0; k < steps; ++k) {
    for (int n = 0; n < n_modes; ++n)
      if (k < stop[static_cast<std::size_t>(n)])
        trackers[static_cast<std::size_t>(n)].observe(ob.bank.position(n), ob.bank.velocity(n));
    ob.bank.free_pass(nullptr);
    ob.bank.apply(nullptr);
  }
  double worst_cents = 0.0, worst_t60 = 0.0;
  for (int n = 0; n < n_modes; ++n) {
    const auto m = trackers[static_cast<std::size_t>(n)].result();
    const double ce = std::fabs(pmtest::cents(m.freq_hz, target_f[static_cast<std::size_t>(n)]));
    const double te =
        std::fabs(pm::t60_from_decay(m.decay_per_s) / target_t60[static_cast<std::size_t>(n)] - 1.0);
    worst_cents = std::fmax(worst_cents, ce);
    worst_t60 = std::fmax(worst_t60, te);
    INFO("f=" << target_f[static_cast<std::size_t>(n)] << " T60=" << target_t60[static_cast<std::size_t>(n)]
              << " cents=" << ce << " t60err=" << te);
    CHECK(ce < 0.1);
    CHECK(te < 0.01);
  }
  WARN("T1 fs=" << fs << " " << (sizeof(T) == 4 ? "float" : "double") << ": worst " << worst_cents
                << " cent, worst T60 error " << 100.0 * worst_t60 << " %");
}

TEST_CASE("T1 modal bank accuracy, float audio path", "[mode][T1]") {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  run_t1<float>(fs);
}

TEST_CASE("T1 modal bank accuracy, double", "[mode][T1]") { run_t1<double>(48000.0); }

TEST_CASE("port contract: flow_end = flow_free + Y0 e exactly", "[mode][port]") {
  const double fs = 48000.0;
  pmtest::OwnedBank<double> ob(12, 3, fs);
  for (int n = 0; n < 12; ++n) {
    pm::ModeCoeffs c;
    REQUIRE(pm::design_resonant_mode(100.0 * (n + 1), 2.0 + n, 0.01 * (1 + n % 3), fs, c) == pm::Status::ok);
    ob.bank.set_mode(n, c);
    for (int p = 0; p < 3; ++p) ob.bank.set_weight(p, n, std::sin((n + 1) * kPi * (0.13 + 0.29 * p)));
  }
  ob.bank.prepare();
  for (int n = 0; n < 12; ++n) ob.bank.set_state(n, 1e-4 * (n % 4), 0.01 * ((n * 7) % 5 - 2));
  const double e[3] = {0.3, -1.2, 0.7};
  for (int step = 0; step < 50; ++step) {
    ob.bank.free_pass(nullptr);
    double pred[3];
    for (int p = 0; p < 3; ++p) {
      pred[p] = ob.bank.flow_free(p);
      for (int q = 0; q < 3; ++q) pred[p] += ob.bank.Y0(p, q) * e[q];
    }
    ob.bank.apply(e);
    for (int p = 0; p < 3; ++p) CHECK(ob.bank.flow_end(p) == Catch::Approx(pred[p]).margin(1e-13));
  }
  // Y0 is symmetric positive semidefinite.
  for (int p = 0; p < 3; ++p) {
    CHECK(ob.bank.Y0(p, p) > 0.0);
    for (int q = 0; q < 3; ++q) CHECK(ob.bank.Y0(p, q) == ob.bank.Y0(q, p));
  }
}

TEST_CASE("bank energy balance is exact per step in double", "[mode][energy]") {
  const double fs = 48000.0;
  pmtest::OwnedBank<double> ob(20, 2, fs);
  for (int n = 0; n < 20; ++n) {
    pm::ModeCoeffs c;
    REQUIRE(pm::design_resonant_mode(60.0 * (n + 1) * (1.0 + 0.01 * n), 0.5 + 3.0 * n, 0.003, fs, c) ==
            pm::Status::ok);
    ob.bank.set_mode(n, c);
    ob.bank.set_weight(0, n, std::sin((n + 1) * kPi / 7.0));
    ob.bank.set_weight(1, n, std::sin((n + 1) * kPi * 0.61));
  }
  ob.bank.prepare();
  double worst = 0.0;
  for (int step = 0; step < 4000; ++step) {
    const double ext[2] = {step < 10 ? 1.0 : 0.0, 0.0};
    const double eff[2] = {0.0, 0.2 * std::sin(0.01 * step)};
    const double e0 = ob.bank.energy();
    ob.bank.free_pass(ext);
    ob.bank.apply<true>(eff);
    const double e1 = ob.bank.energy();
    const auto& au = ob.bank.last_audit();
    const double err = (e1 - e0) - (au.port_work - au.dissipated);
    const double denom = std::fmax(std::fmax(e0, e1), std::fabs(au.port_work) + au.dissipated);
    worst = std::fmax(worst, std::fabs(err) / denom);
  }
  CHECK(worst < 1e-12);
}

TEST_CASE("sleep after 50 ms below threshold, wake on effort, plan unchanged", "[mode][sleep]") {
  const double fs = 48000.0;
  pmtest::OwnedBank<float> ob(4, 1, fs);
  for (int n = 0; n < 4; ++n) {
    pm::ModeCoeffs c;
    REQUIRE(pm::design_resonant_mode(200.0 * (n + 1), 40.0, 0.01, fs, c) == pm::Status::ok);
    ob.bank.set_mode(n, c);
    ob.bank.set_weight(0, n, 1.0);
  }
  ob.bank.prepare();
  const double e_sleep = 1e-12;
  ob.bank.set_sleep(e_sleep, 1e-6);
  ob.bank.set_state(0, 0.0, 0.1);
  int asleep_at = -1, below_at = -1;
  for (int k = 0; k < static_cast<int>(2.0 * fs); ++k) {
    ob.bank.free_pass(nullptr);
    ob.bank.apply(nullptr);
    if (below_at < 0 && ob.bank.energy() < e_sleep) below_at = k;
    if ((k + 1) % pm::kControlPeriod == 0) ob.bank.control_tick();
    if (ob.bank.asleep()) {
      asleep_at = k;
      break;
    }
  }
  REQUIRE(below_at > 0);
  REQUIRE(asleep_at > below_at);
  const double held_s = (asleep_at - below_at) / fs;
  CHECK(held_s >= 0.050 - 2.0 * pm::kControlPeriod / fs);
  CHECK(held_s <= 0.050 + 2.0 * pm::kControlPeriod / fs);
  // Asleep: zero flows, Y0 unchanged.
  const double y00 = ob.bank.Y0(0, 0);
  ob.bank.free_pass(nullptr);
  CHECK(ob.bank.flow_free(0) == 0.0);
  ob.bank.apply(nullptr);
  CHECK(ob.bank.flow_end(0) == 0.0);
  CHECK(ob.bank.Y0(0, 0) == y00);
  // A small effort below the wake threshold is ignored; a larger one wakes it.
  const double tiny[1] = {1e-9};
  ob.bank.free_pass(tiny);
  ob.bank.apply(nullptr);
  CHECK(ob.bank.asleep());
  const double kick[1] = {0.5};
  ob.bank.free_pass(nullptr);
  ob.bank.apply(kick);
  CHECK_FALSE(ob.bank.asleep());
  CHECK(ob.bank.flow_end(0) == Catch::Approx(y00 * 0.5).epsilon(1e-6));
}
