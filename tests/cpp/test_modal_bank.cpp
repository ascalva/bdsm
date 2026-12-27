// ModalBank: pole matching, T1 accuracy, port contract (Y0, flow_free) for 1 to 16 ports and for
// the wide banks of up to 468, per-mode energy balance, sleep and wake.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <type_traits>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"

#include "approx_util.hpp"
#include "test_util.hpp"

using bdsmtest::kPi;

namespace {

// Lower Cholesky factor of a symmetric n x n matrix in place; false if a pivot is not
// positive (the matrix is not positive definite).
bool cholesky_in_place(std::vector<double>& a, int n) {
  for (int j = 0; j < n; ++j) {
    double d = a[static_cast<std::size_t>(j * n + j)];
    for (int k = 0; k < j; ++k)
      d -= a[static_cast<std::size_t>(j * n + k)] * a[static_cast<std::size_t>(j * n + k)];
    if (!(d > 0.0)) return false;
    const double l = std::sqrt(d);
    a[static_cast<std::size_t>(j * n + j)] = l;
    for (int i = j + 1; i < n; ++i) {
      double s = a[static_cast<std::size_t>(i * n + j)];
      for (int k = 0; k < j; ++k)
        s -= a[static_cast<std::size_t>(i * n + k)] * a[static_cast<std::size_t>(j * n + k)];
      a[static_cast<std::size_t>(i * n + j)] = s / l;
    }
  }
  return true;
}

// A bank of N lightly damped modes with P point ports (weights sin of distinct positions).
template <class T>
std::vector<bdsm::ModeCoeffs> configure_test_bank(bdsm::ModalBank<T>& bank, double fs) {
  std::vector<bdsm::ModeCoeffs> coeffs;
  for (int n = 0; n < bank.modes(); ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(97.0 * (n + 1) * (1.0 + 0.003 * n), 2.0 + 1.5 * n, 0.01 * (1 + n % 3),
                                       fs, c) == bdsm::Status::ok);
    bank.set_mode(n, c);
    for (int p = 0; p < bank.ports(); ++p)
      bank.set_weight(p, n, std::sin((n + 1) * kPi * (0.07 + 0.83 * (p + 0.5) / bank.ports())));
    coeffs.push_back(c);
  }
  bank.prepare();
  return coeffs;
}

// Port contract against a plain double reference of the per-mode update, from the bank's
// own state each step: flow_free (with ext folded in), flow_end, f+ = flow_free + Y0 e.
// Exercises the fused kernels (P <= 4) and the blocked generic path (P > 4).
template <class T>
void check_port_contract(int P, int N, double tol) {
  const double fs = 48000.0;
  const double h = 0.5 / fs;
  bdsmtest::OwnedBank<T> ob(N, P, fs);
  const std::vector<bdsm::ModeCoeffs> coeffs = configure_test_bank(ob.bank, fs);
  for (int n = 0; n < N; ++n) ob.bank.set_state(n, 1e-4 * ((n % 5) - 2), 0.1 * (((n * 7) % 5) - 2));
  std::vector<double> ext(static_cast<std::size_t>(P)), eff(static_cast<std::size_t>(P));
  std::vector<double> dv(static_cast<std::size_t>(N)), ref_free(static_cast<std::size_t>(P)),
      ref_end(static_cast<std::size_t>(P));
  std::vector<double> prev_end(static_cast<std::size_t>(P)), pred(static_cast<std::size_t>(P));
  for (int step = 0; step < 24; ++step) {
    // Known efforts on every third port in the first steps, solved efforts on the odd
    // ports and the last one; some steps have neither (the HasE = false kernels).
    for (int p = 0; p < P; ++p) {
      ext[static_cast<std::size_t>(p)] = (step < 6 && p % 3 == 0) ? 0.4 - 0.1 * p : 0.0;
      eff[static_cast<std::size_t>(p)] =
          (step % 4 != 3 && (p % 2 == 1 || p == P - 1)) ? 0.3 * std::sin(1.0 + p + step) : 0.0;
    }
    // Reference from the bank's current state.
    for (int p = 0; p < P; ++p)
      ref_free[static_cast<std::size_t>(p)] = ref_end[static_cast<std::size_t>(p)] = 0.0;
    for (int n = 0; n < N; ++n) {
      const auto& c = coeffs[static_cast<std::size_t>(n)];
      const double q = ob.bank.position(n), v = ob.bank.velocity(n);
      double u_ext = 0.0, u_eff = 0.0;
      for (int p = 0; p < P; ++p) {
        u_ext += ob.bank.weight(p, n) * ext[static_cast<std::size_t>(p)];
        u_eff += ob.bank.weight(p, n) * eff[static_cast<std::size_t>(p)];
      }
      dv[static_cast<std::size_t>(n)] = -(c.c_q * (q + h * v) + c.delta * v) + c.y0 * u_ext;
      const double v1 = v + dv[static_cast<std::size_t>(n)] + c.y0 * u_eff;
      for (int p = 0; p < P; ++p) {
        ref_free[static_cast<std::size_t>(p)] += ob.bank.weight(p, n) * (v + dv[static_cast<std::size_t>(n)]);
        ref_end[static_cast<std::size_t>(p)] += ob.bank.weight(p, n) * v1;
      }
    }
    ob.bank.free_pass(ext.data());
    for (int p = 0; p < P; ++p) {
      const auto pu = static_cast<std::size_t>(p);
      if (step > 0) CHECK(ob.bank.flow_now(p) == prev_end[pu]);
      CHECK(ob.bank.flow_free(p) == bdsmtest::within(ref_free[pu], tol));
      pred[pu] = ob.bank.flow_free(p);
      for (int q = 0; q < P; ++q) pred[pu] += ob.bank.Y0(p, q) * eff[static_cast<std::size_t>(q)];
    }
    ob.bank.apply(eff.data());
    for (int p = 0; p < P; ++p) {
      INFO("P=" << P << " N=" << N << " step " << step << " port " << p);
      CHECK(ob.bank.flow_end(p) == bdsmtest::within(ref_end[static_cast<std::size_t>(p)], tol));
      CHECK(ob.bank.flow_end(p) == bdsmtest::within(pred[static_cast<std::size_t>(p)], tol));
      prev_end[static_cast<std::size_t>(p)] = ob.bank.flow_end(p);
    }
  }
  // Y0 is symmetric positive semidefinite: positive definite (Cholesky succeeds) when the
  // ports are independent (P <= N), otherwise after a regularization far below its scale.
  double max_diag = 0.0;
  for (int p = 0; p < P; ++p) {
    CHECK(ob.bank.Y0(p, p) > 0.0);
    max_diag = std::fmax(max_diag, ob.bank.Y0(p, p));
    for (int q = 0; q < P; ++q) CHECK(ob.bank.Y0(p, q) == ob.bank.Y0(q, p));
  }
  std::vector<double> a(static_cast<std::size_t>(P * P));
  for (int p = 0; p < P; ++p)
    for (int q = 0; q < P; ++q)
      a[static_cast<std::size_t>(p * P + q)] = ob.bank.Y0(p, q) + (p == q && P > N ? 1e-12 * max_diag : 0.0);
  CHECK(cholesky_in_place(a, P));
}

// Run a bank at rest-or-decaying with control ticks every kControlPeriod steps; returns
// the step after whose tick the bank fell asleep (-1 if it never did within max_steps).
template <class T>
int run_until_asleep(bdsm::ModalBank<T>& bank, int max_steps, int& below_at, double e_sleep) {
  below_at = -1;
  for (int k = 0; k < max_steps; ++k) {
    bank.free_pass(nullptr);
    bank.apply(nullptr);
    if (below_at < 0 && bank.energy() < e_sleep) below_at = k;
    if ((k + 1) % bdsm::kControlPeriod == 0) bank.control_tick();
    if (bank.asleep()) return k;
  }
  return -1;
}

template <class T>
void configure_sleep_bank(bdsm::ModalBank<T>& bank, double fs, double sigma) {
  for (int n = 0; n < bank.modes(); ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(200.0 * (n + 1), sigma, 0.01, fs, c) == bdsm::Status::ok);
    bank.set_mode(n, c);
    for (int p = 0; p < bank.ports(); ++p) bank.set_weight(p, n, p == 0 ? 1.0 : std::sin(0.3 * (n + 1)));
  }
  bank.prepare();
}

}  // namespace

TEST_CASE("pole matching puts the discrete poles on the targets", "[mode][design]") {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  const double T = 1.0 / fs;
  for (double f : {1.0, 27.5, 440.0, 5000.0, 0.3 * fs, 0.45 * fs, 0.499 * fs}) {
    for (double sigma : {0.0, 0.1, 5.0, 300.0}) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(f, sigma, 0.01, fs, c) == bdsm::Status::ok);
      const bdsm::PolePair pp = bdsm::discrete_poly(c, fs);
      const double r = std::exp(-sigma * T);
      const double th = 2.0 * kPi * f * T;
      // a1 and a2 are of order 1; the worst errors measured over these cases: 1.3e-15 and 3.3e-16.
      CHECK(pp.a1 == bdsmtest::within(-2.0 * r * std::cos(th), 1e-13));
      CHECK(pp.a2 == bdsmtest::within(r * r, 1e-13));
      CHECK(c.y0 > 0.0);
      CHECK(c.damping >= 0.0);
    }
  }
}

TEST_CASE("overdamped, physical and rigid-body modes match their poles", "[mode][design]") {
  const double fs = 48000.0;
  const double T = 1.0 / fs;
  bdsm::ModeCoeffs c;
  // Overdamped mass-spring-damper: poles of m s^2 + c s + k.
  const double m = 0.02, cd = 500.0, k = 2e5;
  REQUIRE(bdsm::design_physical_mode(m, cd, k, fs, c) == bdsm::Status::ok);
  const double disc = std::sqrt(cd * cd - 4 * m * k);
  const double s1 = (-cd + disc) / (2 * m), s2 = (-cd - disc) / (2 * m);
  bdsm::PolePair pp = bdsm::discrete_poly(c, fs);
  // Measured: 0 for a1, 1.1e-16 for a2.
  CHECK(pp.a1 == bdsmtest::within(-(std::exp(s1 * T) + std::exp(s2 * T)), 1e-13));
  CHECK(pp.a2 == bdsmtest::within(std::exp((s1 + s2) * T), 1e-13));
  // Underdamped physical mode equals the resonant design.
  bdsm::ModeCoeffs c2, c3;
  REQUIRE(bdsm::design_physical_mode(0.01, 0.2, 4e4, fs, c2) == bdsm::Status::ok);
  const double sigma = 0.2 / 0.02, wd = std::sqrt(4e4 / 0.01 - sigma * sigma);
  REQUIRE(bdsm::design_resonant_mode(wd / (2 * kPi), sigma, 0.01, fs, c3) == bdsm::Status::ok);
  CHECK(c2.c_q == Catch::Approx(c3.c_q).epsilon(1e-12));
  CHECK(c2.c_v == Catch::Approx(c3.c_v).epsilon(1e-12));
  // Rigid body: v+ = v + (T/m) u.
  REQUIRE(bdsm::design_rigid_body(0.008, fs, c) == bdsm::Status::ok);
  CHECK(c.c_v == 0.0);
  CHECK(c.c_q == 0.0);
  CHECK(c.y0 == Catch::Approx(T / 0.008).epsilon(1e-15));
  // Out of range.
  CHECK(bdsm::design_resonant_mode(0.5 * fs, 0.0, 1.0, fs, c) == bdsm::Status::invalid_argument);
  CHECK(bdsm::design_resonant_mode(100.0, -1.0, 1.0, fs, c) == bdsm::Status::invalid_argument);
}

// T1: free-decay frequency within 0.1 cent and T60 within 1% for modes up to 0.45 fs.
template <class T>
static void run_t1(double fs) {
  std::vector<double> freqs;
  for (double f = 20.0; f < 0.45 * fs; f *= 1.35) freqs.push_back(f);
  freqs.push_back(0.45 * fs);
  const std::vector<double> t60s = {0.05, 0.5, 5.0, 30.0, 60.0};
  const int n_modes = static_cast<int>(freqs.size() * t60s.size());
  bdsmtest::OwnedBank<T> ob(n_modes, 1, fs);
  std::vector<bdsm::ModeCoeffs> coeffs;
  std::vector<double> target_f, target_t60;
  int idx = 0;
  for (double t60 : t60s) {
    for (double f : freqs) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(f, bdsm::decay_from_t60(t60), 1.0, fs, c) == bdsm::Status::ok);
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
  std::vector<bdsmtest::ModeTracker> trackers;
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
    const double ce = std::fabs(bdsmtest::cents(m.freq_hz, target_f[static_cast<std::size_t>(n)]));
    const double te =
        std::fabs(bdsm::t60_from_decay(m.decay_per_s) / target_t60[static_cast<std::size_t>(n)] - 1.0);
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

// Both sample types at each rate: double is the audio path, float the float configuration's.
TEST_CASE("T1 modal bank accuracy, float", "[mode][T1]") {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  run_t1<float>(fs);
}

TEST_CASE("T1 modal bank accuracy, double", "[mode][T1]") {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  run_t1<double>(fs);
}

TEST_CASE("port contract for 1 to 16 ports: flows match a reference, f+ = flow_free + Y0 e, Y0 PSD",
          "[mode][port]") {
  const int P = GENERATE(1, 2, 3, 4, 5, 8, 13, 16);
  const int N = GENERATE(12, 37);
  // Absolute tolerances (bdsmtest::within) on flows of up to 25 m/s here. The worst errors measured
  // over these P and N on 2026-12-19: 7.1e-15 in double (2 ulps of the largest flow), so 1e-13 leaves
  // a factor of 14; 3.0e-6 in float (about 1.5 float ulps), so 1e-5 leaves a factor of 3.4.
  check_port_contract<double>(P, N, 1e-13);
  check_port_contract<float>(P, N, 1e-5);
}

// Claim: a wide bank (more than kMaxPorts ports, whose columns the bank finds through views in its arena)
// keeps the same contract: 33 ports, the least; 64; and 468, a soundboard with a pair for each string.
// Method: check_port_contract. The flows go up to 57 m/s here; the worst errors measured on 2026-12-23
// are 1.3e-13 in double and 2.1e-5 in float, both at 468 ports, a few roundings of that flow.
TEST_CASE("a wide bank keeps the port contract: 33, 64 and 468 ports", "[mode][port][wide]") {
  const int P = GENERATE(33, 64, 468);
  check_port_contract<double>(P, 37, 1e-12);
  check_port_contract<float>(P, 37, 1e-4);
}

TEST_CASE("bank energy balance is exact per step in double, 1 to 16 ports and 468", "[mode][energy]") {
  const double fs = 48000.0;
  const int P = GENERATE(1, 2, 3, 4, 5, 8, 13, 16, 468);
  const int N = 20;
  bdsmtest::OwnedBank<double> ob(N, P, fs);
  for (int n = 0; n < N; ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(60.0 * (n + 1) * (1.0 + 0.01 * n), 0.5 + 3.0 * n, 0.003, fs, c) ==
            bdsm::Status::ok);
    ob.bank.set_mode(n, c);
    for (int p = 0; p < P; ++p)
      ob.bank.set_weight(p, n, std::sin((n + 1) * kPi * (1.0 / 7.0 + 0.61 * p / P)));
  }
  ob.bank.prepare();
  std::vector<double> ext(static_cast<std::size_t>(P)), eff(static_cast<std::size_t>(P));
  double worst = 0.0;
  for (int step = 0; step < 4000; ++step) {
    // External efforts on the even ports for 10 steps, solved efforts on the last port and
    // every third one, a quiet stretch in the middle.
    for (int p = 0; p < P; ++p) {
      ext[static_cast<std::size_t>(p)] = (step < 10 && p % 2 == 0) ? 1.0 / (1 + p) : 0.0;
      eff[static_cast<std::size_t>(p)] = ((p == P - 1 || p % 3 == 1) && (step < 1500 || step > 2500))
                                             ? 0.2 * std::sin(0.01 * step + p)
                                             : 0.0;
    }
    const double e0 = ob.bank.energy();
    ob.bank.free_pass(ext.data());
    ob.bank.apply<true>(eff.data());
    const double e1 = ob.bank.energy();
    const auto& au = ob.bank.last_audit();
    const double err = (e1 - e0) - (au.port_work - au.dissipated);
    const double denom = std::fmax(std::fmax(e0, e1), std::fabs(au.port_work) + au.dissipated);
    worst = std::fmax(worst, std::fabs(err) / denom);
  }
  INFO("P = " << P);
  CHECK(worst < 1e-12);
}

TEST_CASE("ModalBank::required_bytes is exactly what init uses", "[mode][arena]") {
  for (int n : {1, 7, 16, 40, 97}) {
    for (int p : {1, 2, 5, 16, 32, 33, 468}) {
      bdsm::HeapArena arena(bdsm::ModalBank<float>::required_bytes(n, p));
      bdsm::ModalBank<float> bank;
      REQUIRE(bank.init(arena, n, p, 48000.0) == bdsm::Status::ok);
      CHECK(arena.used() == bdsm::ModalBank<float>::required_bytes(n, p));
      bdsm::HeapArena arena_d(bdsm::ModalBank<double>::required_bytes(n, p));
      bdsm::ModalBank<double> bank_d;
      REQUIRE(bank_d.init(arena_d, n, p, 48000.0) == bdsm::Status::ok);
      CHECK(arena_d.used() == bdsm::ModalBank<double>::required_bytes(n, p));
    }
  }
}

namespace {

/// Caller storage for a bank of n modes and p ports, poisoned with NaN (init must zero it),
/// with `slack` more elements in every span than the bank needs.
template <class T>
struct OwnedStorage {
  std::vector<T> modes;      // 9 + p mode arrays
  std::vector<double> rows;  // Y0 and the six port arrays
  std::uint8_t fresh = 1;
  typename bdsm::ModalBank<T>::Storage s;
  OwnedStorage(int n, int p, int slack) {
    const auto nm = static_cast<std::size_t>(n + slack);
    const auto np = static_cast<std::size_t>(p + slack);
    modes.assign((9 + static_cast<std::size_t>(p)) * nm, std::numeric_limits<T>::quiet_NaN());
    rows.assign(np * np + 6 * np, std::numeric_limits<double>::quiet_NaN());
    std::span<T>* const m[] = {&s.q, &s.v, &s.dv, &s.ndk, &s.ncq, &s.y0, &s.mass, &s.stiff, &s.diss};
    std::size_t at = 0;
    for (std::span<T>* x : m) {
      *x = std::span<T>(modes).subspan(at, nm);
      at += nm;
    }
    for (int a = 0; a < p; ++a) {
      s.w[a] = std::span<T>(modes).subspan(at, nm);
      at += nm;
    }
    s.Y0 = std::span<double>(rows).first(np * np);
    std::span<double>* const r[] = {&s.flow_now, &s.flow_free, &s.flow_end, &s.ext, &s.eff, &s.quiet};
    std::size_t rat = np * np;
    for (std::span<double>* x : r) {
      *x = std::span<double>(rows).subspan(rat, np);
      rat += np;
    }
    s.fresh = &fresh;
  }
};

}  // namespace

TEST_CASE("a bank on caller storage runs bit for bit as an arena bank; short storage is refused",
          "[mode][arena]") {
  const double fs = 48000.0;
  auto run = [fs](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    for (const int p : {1, 3, 6}) {
      INFO(p << " ports");
      const int n = 13;
      bdsmtest::OwnedBank<T> arena_bank(n, p, fs);
      OwnedStorage<T> st(n, p, 3);
      bdsm::ModalBank<T> bound;
      REQUIRE(bound.init(st.s, n, p, fs) == bdsm::Status::ok);
      CHECK(st.fresh == 0);  // init touched it
      // init zeroed the storage it uses (an arena hands it out zeroed) and left the rest alone.
      CHECK(st.s.q[static_cast<std::size_t>(n - 1)] == T{0});
      CHECK(std::isnan(st.s.q[static_cast<std::size_t>(n)]));
      configure_test_bank(arena_bank.bank, fs);
      configure_test_bank(bound, fs);
      for (bdsm::ModalBank<T>* b : {&arena_bank.bank, &bound}) b->set_state(3, 1e-5, -2e-3);
      double ext[16] = {}, e[16] = {};
      bool same = true;
      for (int k = 0; k < 2000; ++k) {
        ext[0] = k == 10 ? 0.5 : 0.0;
        e[p - 1] = 1e-3 * std::sin(0.01 * k);
        st.fresh = 1;
        for (bdsm::ModalBank<T>* b : {&arena_bank.bank, &bound}) {
          b->free_pass(ext);
          if (k % 3 == 0)
            b->template apply<true>(e);
          else
            b->template apply<false>(e);
        }
        same = same && st.fresh == 0;  // every step through the bank touches it
        for (int m = 0; m < n; ++m)
          same = same && arena_bank.bank.position(m) == bound.position(m) &&
                 arena_bank.bank.velocity(m) == bound.velocity(m);
        for (int a = 0; a < p; ++a) same = same && arena_bank.bank.flow_end(a) == bound.flow_end(a);
        same = same && arena_bank.bank.last_audit().dissipated == bound.last_audit().dissipated;
      }
      CHECK(same);
    }
  };
  run(double{});
  run(float{});
  // A span shorter than the bank needs: refused, nothing touched, the bank uninitialized.
  OwnedStorage<double> st(8, 2, 0);
  st.s.w[1] = st.s.w[1].first(7);
  bdsm::ModalBank<double> bank;
  CHECK(bank.init(st.s, 8, 2, 48000.0) == bdsm::Status::invalid_argument);
  CHECK_FALSE(bank.initialized());
  CHECK(std::isnan(st.s.q[0]));
  CHECK(st.fresh == 1);
  st.s.w[1] = std::span<double>(st.modes).subspan(10 * 8, 8);
  st.s.flow_end = st.s.flow_end.first(1);
  CHECK(bank.init(st.s, 8, 2, 48000.0) == bdsm::Status::invalid_argument);
  st.s.flow_end = std::span<double>(st.rows).subspan(4 + 2 * 2, 2);
  REQUIRE(bank.init(st.s, 8, 2, 48000.0) == bdsm::Status::ok);
  CHECK(bank.initialized());
}

TEST_CASE("the decay coefficients are stored negated and read back as set", "[mode][arena]") {
  // ModalBank stores -c_q and -delta (mode_kernels.hpp, "Signs"): a mode's columns hold the
  // negations of its coefficients rounded to T, an unset mode's -0, and c_q() and delta() give the
  // coefficients back bit for bit (an unset mode's +0, as set_mode with zeros gives).
  auto run = [](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    const double fs = 48000.0;
    const int n = 5;
    OwnedStorage<T> st(n, 2, 0);
    bdsm::ModalBank<T> bank;
    REQUIRE(bank.init(st.s, n, 2, fs) == bdsm::Status::ok);
    for (int m = 0; m < n; ++m) {
      const auto k = static_cast<std::size_t>(m);
      CHECK((st.s.ncq[k] == T{0} && std::signbit(st.s.ncq[k])));
      CHECK((st.s.ndk[k] == T{0} && std::signbit(st.s.ndk[k])));
      CHECK((bank.c_q(m) == 0.0 && !std::signbit(bank.c_q(m))));
      CHECK((bank.delta(m) == 0.0 && !std::signbit(bank.delta(m))));
    }
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(440.0, 3.0, 0.01, fs, c) == bdsm::Status::ok);
    bank.set_mode(1, c);
    bdsm::ModeCoeffs zero = c;
    zero.c_q = 0.0;
    zero.delta = 0.0;
    bank.set_mode(2, zero);
    CHECK(st.s.ncq[1] == -static_cast<T>(c.c_q));
    CHECK(st.s.ndk[1] == -static_cast<T>(c.delta));
    CHECK(bank.c_q(1) == static_cast<double>(static_cast<T>(c.c_q)));
    CHECK(bank.delta(1) == static_cast<double>(static_cast<T>(c.delta)));
    CHECK((st.s.ncq[2] == T{0} && std::signbit(st.s.ncq[2])));
    CHECK((bank.c_q(2) == 0.0 && !std::signbit(bank.c_q(2))));
  };
  run(double{});
  run(float{});
}

namespace {

/// Caller storage in blocks (ModalBank::Storage::block_stride, ADR-0003 6.3): q, v, ndk, ncq, y0 and
/// the p weights of each chunk of block_modes(p) modes in one block of `stride` elements, the
/// elements no column holds (the gap past them) poisoned with NaN; dv, mass, stiff and diss
/// contiguous.
template <class T>
struct BlockedStorage {
  std::size_t chunk, stride;
  std::vector<T> blocks, cold;
  std::vector<double> rows;
  std::uint8_t fresh = 1;
  typename bdsm::ModalBank<T>::Storage s;
  BlockedStorage(int n, int p, std::size_t stride_)
      : chunk(bdsm::ModalBank<T>::block_modes(p)), stride(stride_) {
    const auto nm = static_cast<std::size_t>(n);
    const auto np = static_cast<std::size_t>(p);
    const std::size_t nblocks = (nm + chunk - 1) / chunk;
    blocks.assign(nblocks * stride, std::numeric_limits<T>::quiet_NaN());
    cold.assign(4 * nm, std::numeric_limits<T>::quiet_NaN());
    rows.assign(np * np + 6 * np, std::numeric_limits<double>::quiet_NaN());
    std::span<T>* const hot[] = {&s.q, &s.v, &s.ndk, &s.ncq, &s.y0};
    for (std::size_t c = 0; c < 5; ++c) *hot[c] = std::span<T>(blocks).subspan(chunk * c);
    for (std::size_t a = 0; a < np; ++a) s.w[a] = std::span<T>(blocks).subspan(chunk * (5 + a));
    std::span<T>* const cols[] = {&s.dv, &s.mass, &s.stiff, &s.diss};
    for (std::size_t c = 0; c < 4; ++c) *cols[c] = std::span<T>(cold).subspan(c * nm, nm);
    s.Y0 = std::span<double>(rows).first(np * np);
    std::span<double>* const r[] = {&s.flow_now, &s.flow_free, &s.flow_end, &s.ext, &s.eff, &s.quiet};
    std::size_t rat = np * np;
    for (std::span<double>* x : r) {
      *x = std::span<double>(rows).subspan(rat, np);
      rat += np;
    }
    s.fresh = &fresh;
    s.block_stride = stride;
  }
  /// Whether every block element outside the columns' modes is still NaN.
  bool gaps_poisoned(int n, int p) const {
    for (std::size_t i = 0; i < blocks.size(); ++i) {
      const std::size_t col = i % stride / chunk;
      const std::size_t mode = i / stride * chunk + i % stride % chunk;
      const bool used = col < 5 + static_cast<std::size_t>(p) && mode < static_cast<std::size_t>(n);
      if (!used && !std::isnan(blocks[i])) return false;
    }
    return true;
  }
};

template <class T>
bool same_bits(T a, T b) {
  return std::bit_cast<std::conditional_t<sizeof(T) == 8, std::uint64_t, std::uint32_t>>(a) ==
         std::bit_cast<std::conditional_t<sizeof(T) == 8, std::uint64_t, std::uint32_t>>(b);
}

}  // namespace

TEST_CASE("a bank on caller storage in blocks runs bit for bit as an arena bank; bad blocks are refused",
          "[mode][arena][blocks]") {
  const double fs = 48000.0;
  auto run = [fs](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    for (int p = 1; p <= bdsm::ModalBank<T>::kMaxBlockPorts; ++p) {
      const std::size_t chunk = bdsm::ModalBank<T>::block_modes(p);
      for (const int n : {1, 5, 13, 21}) {
        // StringLayout's block, and one with a gap of a chunk.
        for (const std::size_t stride : {chunk * (5 + p), chunk * (6 + p)}) {
          INFO(p << " ports, " << n << " modes, stride " << stride);
          bdsmtest::OwnedBank<T> arena_bank(n, p, fs);
          BlockedStorage<T> st(n, p, stride);
          bdsm::ModalBank<T> bound;
          REQUIRE(bound.init(st.s, n, p, fs) == bdsm::Status::ok);
          configure_test_bank(arena_bank.bank, fs);
          configure_test_bank(bound, fs);
          for (bdsm::ModalBank<T>* b : {&arena_bank.bank, &bound}) {
            b->set_state(0, 1e-5, -2e-3);
            b->set_state(n - 1, 0.0, -0.0);  // a mode whose free increment is an exact zero
          }
          double ext[4] = {}, e[4] = {};
          long differ = 0;
          for (int k = 0; k < 600; ++k) {
            ext[0] = k == 10 ? 0.5 : 0.0;
            e[p - 1] = k % 5 == 0 ? 0.0 : 1e-3 * std::sin(0.01 * k);
            for (bdsm::ModalBank<T>* b : {&arena_bank.bank, &bound}) {
              b->free_pass(k % 7 == 0 ? nullptr : ext);
              if (k % 3 == 0)
                b->template apply<true>(e);
              else
                b->template apply<false>(e);
            }
            for (int m = 0; m < n; ++m)
              differ += same_bits(arena_bank.bank.position(m), bound.position(m)) &&
                                same_bits(arena_bank.bank.velocity(m), bound.velocity(m))
                            ? 0
                            : 1;
            for (int a = 0; a < p; ++a)
              differ += same_bits(arena_bank.bank.flow_free(a), bound.flow_free(a)) &&
                                same_bits(arena_bank.bank.flow_end(a), bound.flow_end(a))
                            ? 0
                            : 1;
            differ +=
                same_bits(arena_bank.bank.last_audit().dissipated, bound.last_audit().dissipated) ? 0 : 1;
          }
          CHECK(differ == 0);
          CHECK(same_bits(arena_bank.bank.energy(), bound.energy()));
          CHECK(st.gaps_poisoned(n, p));  // the bank touched its own modes' elements only
        }
      }
    }
    // Refused, touching nothing: more ports than the fused kernels take, a block smaller than a
    // chunk, a gap a column cannot hold, a block column shorter than its modes' extent.
    {
      BlockedStorage<T> st(9, 4, 40);
      st.s.w[4] = st.s.w[3];
      bdsm::ModalBank<T> bank;
      CHECK(bank.init(st.s, 9, 5, fs) == bdsm::Status::invalid_argument);
      CHECK(st.fresh == 1);
    }
    {
      BlockedStorage<T> st(9, 3, 40);
      st.s.block_stride = 3;
      bdsm::ModalBank<T> bank;
      CHECK(bank.init(st.s, 9, 3, fs) == bdsm::Status::invalid_argument);
      CHECK_FALSE(bank.initialized());
      if constexpr (sizeof(std::size_t) == 8) {
        st.s.block_stride = std::size_t{4} + bdsm::ModeColumn<T>::kMaxGap + 1;
        CHECK(bank.init(st.s, 9, 3, fs) == bdsm::Status::invalid_argument);
      }
      st.s.block_stride = 40;
      st.s.y0 = st.s.y0.first(bdsm::ModeColumn<T>::extent(9, 40, 4) - 1);
      CHECK(bank.init(st.s, 9, 3, fs) == bdsm::Status::invalid_argument);
      CHECK(st.fresh == 1);
      CHECK(std::isnan(st.blocks[0]));
      st.s.y0 = std::span<T>(st.blocks).subspan(4 * 4);
      REQUIRE(bank.init(st.s, 9, 3, fs) == bdsm::Status::ok);
      CHECK(st.blocks[0] == T{0});
    }
  };
  run(double{});
  run(float{});
}

// ---------------------------------------------------------------- sleep and wake

// DESIGN.md: sleep after the energy has stayed below the threshold for 50 ms. The bank
// observes energy at control ticks, so it sleeps on the tick that ends at least 50 ms of
// quiet ticks, and at most one control period plus the tick phase later.
TEST_CASE("sleep only after at least 50 ms of observed quiet, within one control period", "[mode][sleep]") {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  auto run = [fs](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    bdsmtest::OwnedBank<T> ob(4, 1, fs);
    configure_sleep_bank(ob.bank, fs, 40.0);
    const double e_sleep = 1e-12;
    REQUIRE(ob.bank.set_sleep(e_sleep) == bdsm::Status::ok);
    const int hold_samples = ob.bank.sleep_hold_ticks() * bdsm::kControlPeriod;
    CHECK(hold_samples >= 0.050 * fs);                        // the hold follows the bank's own fs
    CHECK(hold_samples < 0.050 * fs + bdsm::kControlPeriod);  // and is no longer than needed
    ob.bank.set_state(0, 0.0, 0.1);
    int below_at = -1;
    const int asleep_at = run_until_asleep(ob.bank, static_cast<int>(2.0 * fs), below_at, e_sleep);
    REQUIRE(below_at > 0);
    REQUIRE(asleep_at > below_at);
    // The first tick that saw the energy below the threshold.
    const int first_quiet_tick = (below_at / bdsm::kControlPeriod + 1) * bdsm::kControlPeriod - 1;
    CHECK(asleep_at - first_quiet_tick == hold_samples);
    const double held_s = (asleep_at - below_at) / fs;
    INFO("fs " << fs << ": slept " << 1e3 * held_s << " ms after the energy fell below the threshold");
    CHECK(held_s >= 0.050);
    CHECK(asleep_at - below_at < hold_samples + bdsm::kControlPeriod);
    if (fs == 48000.0) CHECK(held_s < 0.050 + bdsm::kControlPeriod / fs);  // 50 ms is 75 periods here
    CHECK(ob.bank.last_audit().discarded > 0.0);
    CHECK(ob.bank.last_audit().discarded < e_sleep);
    // Asleep: zero flows and energy, Y0 unchanged.
    const double y00 = ob.bank.Y0(0, 0);
    ob.bank.free_pass(nullptr);
    CHECK(ob.bank.flow_free(0) == 0.0);
    ob.bank.apply(nullptr);
    CHECK(ob.bank.flow_end(0) == 0.0);
    CHECK(ob.bank.energy() == 0.0);
    CHECK(ob.bank.Y0(0, 0) == y00);
    CHECK(ob.bank.asleep());
  };
  run(double{});
  run(float{});
}

// ADR-0001 section 8: any nonzero effort wakes a sleeping bank, which integrates it from
// rest. The waking step must equal the same step of an awake bank at rest, and the audit
// must count exactly the efforts that acted (conf02: a sub-threshold injection pending in
// free_pass while a solved effort wakes the bank in apply).
TEST_CASE("a sleeping bank wakes on any nonzero effort and integrates it exactly", "[mode][sleep][energy]") {
  const double fs = 48000.0;
  enum class Wake { ext_in_free_pass, solved_in_apply, ext_and_solved };
  const Wake how = GENERATE(Wake::ext_in_free_pass, Wake::solved_in_apply, Wake::ext_and_solved);
  bdsmtest::OwnedBank<double> ob(4, 2, fs), twin(4, 2, fs);
  configure_sleep_bank(ob.bank, fs, 40.0);
  configure_sleep_bank(twin.bank, fs, 40.0);
  const double e_sleep = 1e-12;
  REQUIRE(ob.bank.set_sleep(e_sleep) == bdsm::Status::ok);
  ob.bank.set_state(0, 0.0, 1e-7);
  int below_at = -1;
  REQUIRE(run_until_asleep(ob.bank, 200000, below_at, e_sleep) > 0);
  // Asleep with no effort: stays asleep, reports an empty audit.
  ob.bank.free_pass(nullptr);
  ob.bank.apply<true>(nullptr);
  CHECK(ob.bank.asleep());
  CHECK(ob.bank.last_audit().port_work == 0.0);
  // A tiny injection (far below the quiet threshold) and/or a solved effort.
  const double tiny = 1e-6 * ob.bank.quiet_effort(0);
  const double ext[2] = {how == Wake::solved_in_apply ? 0.0 : tiny, 0.0};
  const double eff[2] = {0.0, how == Wake::ext_in_free_pass ? 0.0 : 0.5};
  for (int k = 0; k < 3; ++k) {
    const double e0 = ob.bank.energy();
    ob.bank.free_pass(k == 0 ? ext : nullptr);
    twin.bank.free_pass(k == 0 ? ext : nullptr);
    if (k == 0) CHECK(ob.bank.asleep() == (how == Wake::solved_in_apply));
    for (int p = 0; p < 2; ++p) CHECK(ob.bank.flow_free(p) == twin.bank.flow_free(p));
    ob.bank.apply<true>(k == 0 ? eff : nullptr);
    twin.bank.apply(k == 0 ? eff : nullptr);
    CHECK_FALSE(ob.bank.asleep());
    for (int p = 0; p < 2; ++p) CHECK(ob.bank.flow_end(p) == twin.bank.flow_end(p));
    const auto& au = ob.bank.last_audit();
    const double err = (ob.bank.energy() - e0) - (au.port_work - au.dissipated);
    const double denom = std::fmax(ob.bank.energy(), std::fabs(au.port_work) + au.dissipated);
    INFO("step " << k << ": dE " << ob.bank.energy() - e0 << ", port work " << au.port_work);
    CHECK(std::fabs(err) <= 1e-12 * denom);
  }
}

// sleep-cb D5: set_state also wakes a sleeping bank. StringKey::strike throws its hammer
// with set_state, and a hammer at rest behind an open contact is a bank that may sleep
// (ADR-0001 section 8). A set_state that left the bank asleep froze it with the new state:
// zero flow_free, no state update, so the thrown hammer never moved.
TEST_CASE("set_state wakes a sleeping bank, which then moves like an awake one", "[mode][sleep]") {
  const double fs = 48000.0;
  // A rigid-body hammer that fell asleep at rest, thrown at 3 m/s.
  bdsmtest::OwnedBank<double> hammer(1, 1, fs);
  bdsm::ModeCoeffs hc;
  REQUIRE(bdsm::design_rigid_body(8e-3, fs, hc) == bdsm::Status::ok);
  hammer.bank.set_mode(0, hc);
  hammer.bank.set_weight(0, 0, 1.0);
  hammer.bank.prepare();
  REQUIRE(hammer.bank.set_sleep(1e-10) == bdsm::Status::ok);
  int below_at = -1;
  REQUIRE(run_until_asleep(hammer.bank, static_cast<int>(0.2 * fs), below_at, 1e-10) > 0);
  hammer.bank.set_state(0, 0.0, 3.0);
  CHECK_FALSE(hammer.bank.asleep());
  CHECK(hammer.bank.flow_end(0) == 3.0);
  const int flight = 480;
  for (int k = 0; k < flight; ++k) {
    hammer.bank.free_pass(nullptr);
    hammer.bank.apply(nullptr);
    if ((k + 1) % bdsm::kControlPeriod == 0) CHECK(hammer.bank.control_tick() == 0.0);  // 36 mJ: awake
  }
  CHECK_FALSE(hammer.bank.asleep());
  CHECK(hammer.bank.flow_end(0) == Catch::Approx(3.0).epsilon(1e-12));
  CHECK(hammer.bank.position(0) == Catch::Approx(3.0 * flight / fs).epsilon(1e-12));
  // A resonant bank asleep, given a state: it evolves bit for bit like an awake twin given
  // the same state.
  bdsmtest::OwnedBank<double> ob(4, 2, fs), twin(4, 2, fs);
  configure_sleep_bank(ob.bank, fs, 40.0);
  configure_sleep_bank(twin.bank, fs, 40.0);
  REQUIRE(ob.bank.set_sleep(1e-12) == bdsm::Status::ok);
  REQUIRE(run_until_asleep(ob.bank, static_cast<int>(0.2 * fs), below_at, 1e-12) > 0);
  ob.bank.set_state(1, 2e-6, 0.03);
  twin.bank.set_state(1, 2e-6, 0.03);
  CHECK_FALSE(ob.bank.asleep());
  const double e_start = ob.bank.energy();
  CHECK(e_start == twin.bank.energy());
  for (int k = 0; k < 96; ++k) {
    ob.bank.free_pass(nullptr);
    twin.bank.free_pass(nullptr);
    for (int p = 0; p < 2; ++p) CHECK(ob.bank.flow_free(p) == twin.bank.flow_free(p));
    ob.bank.apply(nullptr);
    twin.bank.apply(nullptr);
    for (int p = 0; p < 2; ++p) CHECK(ob.bank.flow_end(p) == twin.bank.flow_end(p));
    if ((k + 1) % bdsm::kControlPeriod == 0) CHECK(ob.bank.control_tick() == 0.0);
  }
  CHECK_FALSE(ob.bank.asleep());
  CHECK(ob.bank.energy() == twin.bank.energy());
  CHECK(ob.bank.energy() < e_start);  // it rings down instead of staying frozen
  CHECK(ob.bank.position(1) != 2e-6);
}

// clear() writes the flows of a bank at rest and does not add them up. They are to the bit what the sum over
// the modes gives, 0 and not -0, with weights of either sign and with one-port elements: a bank that is given
// a state of zeros afterwards, which does add them up, has the same.
TEST_CASE("a cleared bank has the flows of nothing, to the bit", "[mode]") {
  constexpr int kModes = 21, kPorts = 5, kElements = 2;
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> ob(kModes, kPorts, fs, kElements);
  configure_sleep_bank(ob.bank, fs, 8.0);
  bdsm::ModeCoeffs spring;
  REQUIRE(bdsm::design_bilinear_mode(0.01, 300.0, 1e6, fs, spring) == bdsm::Status::ok);
  for (int i = 0; i < kElements; ++i) REQUIRE(ob.bank.set_element(i, 1 + i, spring) == bdsm::Status::ok);
  ob.bank.prepare();
  bool negative = false;
  for (int n = 0; n < kModes; ++n) {
    negative = negative || ob.bank.weight(1, n) < 0.0;
    ob.bank.set_state(n, 1e-6 * (n - 7), 0.02 * (11 - n));
  }
  for (int i = 0; i < kElements; ++i) ob.bank.set_element_state(i, -1e-6, 0.5);
  REQUIRE(negative);
  for (int p = 0; p < kPorts; ++p) REQUIRE(ob.bank.flow_end(p) != 0.0);
  const auto nothing = [&] {
    int others = 0;
    for (int p = 0; p < kPorts; ++p)
      for (const double f : {ob.bank.flow_now(p), ob.bank.flow_end(p)})
        others += f == 0.0 && !std::signbit(f) ? 0 : 1;
    return others == 0;
  };
  ob.bank.clear();
  CHECK(nothing());
  CHECK(ob.bank.energy() == 0.0);
  ob.bank.set_state(0, 0.0, 0.0);
  CHECK(nothing());
}

// ADR-0001 section 8 (corrected): the default quiet threshold of port p is the effort
// that puts the sleep energy into its driving point in one step from rest,
// sqrt(2 E_sleep / (T Y0_pp)); each port has its own.
TEST_CASE("per-port quiet thresholds: default value, one-step energy, effect on the hold", "[mode][sleep]") {
  const double fs = 48000.0;
  const double T = 1.0 / fs;
  const double e_sleep = 1e-10;
  auto make = [&](bdsmtest::OwnedBank<double>& ob, double sigma) {
    for (int n = 0; n < 6; ++n) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(300.0 * (n + 1), sigma, 0.02, fs, c) == bdsm::Status::ok);
      ob.bank.set_mode(n, c);
      ob.bank.set_weight(0, n, std::sin((n + 1) * kPi * 0.3));
      ob.bank.set_weight(1, n, 1e-3 * std::sin((n + 1) * kPi * 0.7));  // a weak port
    }
    ob.bank.prepare();
    REQUIRE(ob.bank.set_sleep(e_sleep, 0.01) == bdsm::Status::ok);
  };
  bdsmtest::OwnedBank<double> a(6, 2, fs);
  make(a, 2.0);
  for (int p = 0; p < 2; ++p) {
    const double expect = std::sqrt(2.0 * e_sleep / (T * a.bank.Y0(p, p)));
    CHECK(a.bank.quiet_effort(p) == Catch::Approx(expect).epsilon(1e-14));
  }
  CHECK(a.bank.quiet_effort(1) > 500.0 * a.bank.quiet_effort(0));
  // One step of exactly the threshold effort from rest stores E_sleep, minus the step's
  // own dissipation (the stored fraction per mode is 1 - T Sigma / Delta <= 1).
  for (int p = 0; p < 2; ++p) {
    bdsmtest::OwnedBank<double> fresh(6, 2, fs);
    make(fresh, 2.0);
    double e[2] = {0.0, 0.0};
    e[p] = fresh.bank.quiet_effort(p);
    fresh.bank.free_pass(e);
    fresh.bank.apply(nullptr);
    INFO("port " << p << ": stored " << fresh.bank.energy() / e_sleep << " E_sleep");
    CHECK(fresh.bank.energy() <= e_sleep * (1.0 + 1e-12));
    CHECK(fresh.bank.energy() > 0.999 * e_sleep);
  }
  // Effect on the hold, on heavily damped banks at rest: a kick of 1.5 x port 0's
  // threshold marks its control period active (the hold restarts) even though the
  // energy has decayed below E_sleep by the next tick; 0.9 x does not; 1.5 x port 0's
  // threshold is quiet on port 1, whose own threshold is far higher; and 1.5 x port 1's
  // own threshold restarts the hold too: every port is tested against its own threshold,
  // not only port 0 (sleep-cb D5).
  int slept[4] = {-1, -1, -1, -1};
  for (int which = 0; which < 4; ++which) {
    bdsmtest::OwnedBank<double> ob(6, 2, fs);
    make(ob, 2000.0);
    const double thr0 = ob.bank.quiet_effort(0);
    const double thr1 = ob.bank.quiet_effort(1);
    for (int k = 0; k < 4000 && slept[which] < 0; ++k) {
      double e[2] = {0.0, 0.0};
      if (k == 69) {
        if (which == 0) e[0] = 1.5 * thr0;
        if (which == 1) e[0] = 0.9 * thr0;
        if (which == 2) e[1] = 1.5 * thr0;
        if (which == 3) e[1] = 1.5 * thr1;
      }
      ob.bank.free_pass(e);
      ob.bank.apply(nullptr);
      if ((k + 1) % bdsm::kControlPeriod == 0) {
        if (k == 95) CHECK(ob.bank.energy() < e_sleep);  // the energy test alone would pass
        ob.bank.control_tick();
      }
      if (ob.bank.asleep()) slept[which] = k;
    }
  }
  REQUIRE(slept[1] > 0);
  CHECK(slept[0] == slept[1] + 3 * bdsm::kControlPeriod);  // hold restarted at the tick after the kick
  CHECK(slept[2] == slept[1]);
  CHECK(slept[3] == slept[1] + 3 * bdsm::kControlPeriod);
  // An explicit threshold overrides the default; a negative one restores it.
  const double def0 = a.bank.quiet_effort(0);
  REQUIRE(a.bank.set_quiet_effort(0, 0.25 * def0) == bdsm::Status::ok);
  CHECK(a.bank.quiet_effort(0) == 0.25 * def0);
  REQUIRE(a.bank.set_sleep(4.0 * e_sleep, 0.01) == bdsm::Status::ok);  // override survives
  CHECK(a.bank.quiet_effort(0) == 0.25 * def0);
  REQUIRE(a.bank.set_quiet_effort(0, -1.0) == bdsm::Status::ok);
  CHECK(a.bank.quiet_effort(0) == Catch::Approx(2.0 * def0).epsilon(1e-14));
  CHECK(a.bank.set_quiet_effort(2, 1.0) == bdsm::Status::invalid_argument);
  CHECK(a.bank.set_quiet_effort(0, std::nan("")) == bdsm::Status::invalid_argument);
}

TEST_CASE("sleep settings: init resets them, bad arguments and a lock are refused", "[mode][sleep]") {
  const double fs = 96000.0;
  auto arena = std::make_unique<bdsm::HeapArena>(bdsm::ModalBank<float>::required_bytes(4, 1));
  bdsm::ModalBank<float> bank;
  CHECK(bank.set_sleep(1e-12) == bdsm::Status::not_ready);  // before init: no fs, no ports
  REQUIRE(bank.init(*arena, 4, 1, fs) == bdsm::Status::ok);
  configure_sleep_bank(bank, fs, 40.0);
  CHECK(bank.set_sleep(1e-12, -0.01) == bdsm::Status::invalid_argument);
  CHECK(bank.set_sleep(std::nan(""), 0.05) == bdsm::Status::invalid_argument);
  CHECK_FALSE(bank.sleep_enabled());
  REQUIRE(bank.set_sleep(1e-12) == bdsm::Status::ok);
  CHECK(bank.sleep_hold_ticks() == 150);  // 50 ms at the bank's 96 kHz
  bank.set_state(0, 0.0, 1e-4);
  int below_at = -1;
  REQUIRE(run_until_asleep(bank, static_cast<int>(2.0 * fs), below_at, 1e-12) > 0);
  // Re-initializing makes a fresh bank: awake, sleep disabled, unlocked.
  arena = std::make_unique<bdsm::HeapArena>(bdsm::ModalBank<float>::required_bytes(4, 1));
  REQUIRE(bank.init(*arena, 4, 1, 48000.0) == bdsm::Status::ok);
  CHECK_FALSE(bank.asleep());
  CHECK_FALSE(bank.sleep_enabled());
  CHECK_FALSE(bank.sleep_locked());
  CHECK(bank.sleep_hold_ticks() == 75);
  // A locked bank never sleeps, even with sleep enabled before the lock, and refuses to
  // enable it afterwards.
  configure_sleep_bank(bank, 48000.0, 40.0);
  REQUIRE(bank.set_sleep(1e-12) == bdsm::Status::ok);
  bank.set_sleep_locked(true);
  CHECK(bank.sleep_locked());
  for (int k = 0; k < 20000; ++k) {  // at rest: an unlocked bank would sleep after 50 ms
    bank.free_pass(nullptr);
    bank.apply(nullptr);
    if ((k + 1) % bdsm::kControlPeriod == 0) CHECK(bank.control_tick() == 0.0);
  }
  CHECK_FALSE(bank.asleep());
  CHECK(bank.set_sleep(1e-12) == bdsm::Status::invalid_argument);
  CHECK(bank.set_sleep(0.0) == bdsm::Status::ok);  // disabling is always allowed
  CHECK_FALSE(bank.sleep_enabled());
  bank.set_sleep_locked(false);
  CHECK(bank.set_sleep(1e-12) == bdsm::Status::ok);
  // Disabling sleep wakes a sleeping bank (its state is zero, so nothing changes), and so
  // does locking it.
  REQUIRE(run_until_asleep(bank, 20000, below_at, 1e-12) > 0);
  REQUIRE(bank.set_sleep(0.0) == bdsm::Status::ok);
  CHECK_FALSE(bank.asleep());
  REQUIRE(bank.set_sleep(1e-12) == bdsm::Status::ok);
  REQUIRE(run_until_asleep(bank, 20000, below_at, 1e-12) > 0);
  bank.set_sleep_locked(true);
  CHECK_FALSE(bank.asleep());
}

// sleep-cb D2, numerics D4, integration D3, assembly D0: the hold in control ticks,
// ceil(hold_s fs / 32), was converted to int unchecked, which is undefined behaviour past
// INT_MAX (hold_s above 1.43e6 s at 48 kHz, or the default 50 ms at fs above 1.37e12 Hz).
// arm64 saturated; x86-64 gave INT_MIN, so a bank asked for a 1e9 s hold slept at its
// first quiet tick. set_sleep now refuses holds above kMaxHoldS, and the conversion caps
// at kMaxHoldTicks. Run under the asan preset, UBSan flags any remaining overflow.
TEST_CASE("sleep hold: long holds are refused and the tick count never overflows", "[mode][sleep]") {
  using Bank = bdsm::ModalBank<double>;
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> ob(4, 1, fs);
  REQUIRE(ob.bank.initialized());
  configure_sleep_bank(ob.bank, fs, 40.0);
  const double inf = std::numeric_limits<double>::infinity();
  for (const double hold : {1e9, 1.5e6, 1e300, std::nextafter(Bank::kMaxHoldS, inf), inf, std::nan("")}) {
    INFO("hold_s " << hold);
    CHECK(ob.bank.set_sleep(1e-12, hold) == bdsm::Status::invalid_argument);
    CHECK_FALSE(ob.bank.sleep_enabled());  // a refused call changes nothing
    CHECK(ob.bank.sleep_hold() == Bank::kDefaultHoldS);
    CHECK(ob.bank.sleep_hold_ticks() == 75);
  }
  // The longest accepted hold is counted exactly: one hour is 5.4e6 control periods here.
  REQUIRE(ob.bank.set_sleep(1e-12, Bank::kMaxHoldS) == bdsm::Status::ok);
  CHECK(ob.bank.sleep_hold_ticks() == 5400000);
  // Every accepted hold is exact below 19 MHz.
  CHECK(std::ceil(Bank::kMaxHoldS * 19.0e6 / bdsm::kControlPeriod) < Bank::kMaxHoldTicks);
  // A refused hold on a bank with sleep enabled leaves its hold in place: it still sleeps
  // after 50 ms of quiet, not at its first quiet tick and not never.
  REQUIRE(ob.bank.set_sleep(1e-12) == bdsm::Status::ok);
  CHECK(ob.bank.set_sleep(1e-12, 1e9) == bdsm::Status::invalid_argument);
  CHECK(ob.bank.sleep_enabled());
  ob.bank.set_state(0, 0.0, 0.1);
  int below_at = -1;
  const int asleep_at = run_until_asleep(ob.bank, static_cast<int>(2.0 * fs), below_at, 1e-12);
  REQUIRE(below_at > 0);
  CHECK(asleep_at - below_at >= 0.050 * fs);
  CHECK(asleep_at - below_at < 0.050 * fs + 2 * bdsm::kControlPeriod);

  // A sample rate at which even the default hold exceeds the int range: init and
  // set_sleep cap the tick count. At rest every tick is quiet, and the capped hold keeps
  // the bank awake (with INT_MIN it slept at the first tick); a zero hold still sleeps at
  // the first quiet tick.
  const double huge_fs = 2e12;
  bdsmtest::OwnedBank<double> huge(1, 1, huge_fs);
  REQUIRE(huge.bank.initialized());
  CHECK(huge.bank.sleep_hold_ticks() == Bank::kMaxHoldTicks);
  REQUIRE(huge.bank.set_sleep(1e-12) == bdsm::Status::ok);
  CHECK(huge.bank.sleep_hold_ticks() == Bank::kMaxHoldTicks);
  REQUIRE(huge.bank.set_sleep(1e-12, Bank::kMaxHoldS) == bdsm::Status::ok);
  CHECK(huge.bank.sleep_hold_ticks() == Bank::kMaxHoldTicks);
  for (int k = 0; k < 64 * bdsm::kControlPeriod; ++k) {
    huge.bank.free_pass(nullptr);
    huge.bank.apply(nullptr);
    if ((k + 1) % bdsm::kControlPeriod == 0) CHECK(huge.bank.control_tick() == 0.0);
  }
  CHECK_FALSE(huge.bank.asleep());
  REQUIRE(huge.bank.set_sleep(1e-12, 0.0) == bdsm::Status::ok);
  CHECK(huge.bank.sleep_hold_ticks() == 0);
  for (int k = 0; k < bdsm::kControlPeriod; ++k) {
    huge.bank.free_pass(nullptr);
    huge.bank.apply(nullptr);
  }
  huge.bank.control_tick();
  CHECK(huge.bank.asleep());
}

// sleep-cb D3, integration D2: init set the port count before allocating, so a bank whose
// arena was too small reported ports() >= 1: set_sleep and set_quiet_effort then wrote
// through its empty spans (UBSan: reference binding to null pointer), and Cluster::add_bank
// accepted it (test_cluster). A failed init now leaves the bank uninitialized.
TEST_CASE("a failed init leaves the bank uninitialized", "[mode][arena]") {
  for (int p : {1, 2, 5, 16}) {
    INFO(p << " ports");
    // One cache line short of what init needs: its last allocation fails.
    bdsm::HeapArena small(bdsm::ModalBank<double>::required_bytes(8, p) - bdsm::Arena::kAlign);
    bdsm::ModalBank<double> bank;
    CHECK(bank.init(small, 8, p, 48000.0) == bdsm::Status::out_of_memory);
    CHECK_FALSE(bank.initialized());
    CHECK(bank.ports() == 0);
    CHECK(bank.modes() == 0);
    CHECK(bank.set_sleep(1e-9) == bdsm::Status::not_ready);
    CHECK(bank.set_quiet_effort(0, 1.0) == bdsm::Status::not_ready);
    CHECK_FALSE(bank.sleep_enabled());
    bank.prepare();  // nothing to prepare
    CHECK_FALSE(bank.prepared());
    bank.free_pass(nullptr);  // no ports, no modes: these touch no memory
    bank.apply<true>(nullptr);
    CHECK(bank.control_tick() == 0.0);
    CHECK(bank.energy() == 0.0);
  }
  // A failed re-init forgets the earlier successful one, its sleep settings included ...
  auto arena = std::make_unique<bdsm::HeapArena>(bdsm::ModalBank<float>::required_bytes(4, 2));
  bdsm::ModalBank<float> bank;
  REQUIRE(bank.init(*arena, 4, 2, 48000.0) == bdsm::Status::ok);
  CHECK(bank.initialized());
  REQUIRE(bank.set_sleep(1e-9) == bdsm::Status::ok);
  bdsm::HeapArena tiny(bdsm::Arena::kAlign);
  CHECK(bank.init(tiny, 4, 2, 48000.0) == bdsm::Status::out_of_memory);
  CHECK_FALSE(bank.initialized());
  CHECK_FALSE(bank.sleep_enabled());
  CHECK(bank.set_sleep(1e-9) == bdsm::Status::not_ready);
  // ... and so does an init with an invalid argument, which leaves the arena untouched.
  struct Bad {
    int modes, ports;
    double fs;
  };
  for (const Bad b :
       {Bad{0, 2, 48000.0}, Bad{4, 0, 48000.0}, Bad{4, bdsm::ModalBank<float>::kMaxArenaPorts + 1, 48000.0},
        Bad{4, 2, -1.0}, Bad{4, 2, std::nan("")}, Bad{4, 2, std::numeric_limits<double>::infinity()}}) {
    INFO("modes " << b.modes << ", ports " << b.ports << ", fs " << b.fs);
    arena->reset();
    REQUIRE(bank.init(*arena, 4, 2, 48000.0) == bdsm::Status::ok);
    const std::size_t used = arena->used();
    CHECK(bank.init(*arena, b.modes, b.ports, b.fs) == bdsm::Status::invalid_argument);
    CHECK_FALSE(bank.initialized());
    CHECK(bank.ports() == 0);
    CHECK(arena->used() == used);
  }
}

// Claim: a wide bank's storage is its arena's, all of it: whatever the arena lacks, down to nothing, the init
// fails cleanly; a bank that was wide and is made again with few ports, or the other way round, finds its
// columns where the last init put them; and caller storage, which has room for kMaxPorts columns, takes no
// wide bank.
TEST_CASE("a wide bank takes its storage from the arena, or none", "[mode][arena][wide]") {
  using Bank = bdsm::ModalBank<double>;
  constexpr int kWide = 40, kModes = 3;
  const std::size_t need = Bank::required_bytes(kModes, kWide);
  for (std::size_t bytes = 0; bytes < need; bytes += bdsm::Arena::kAlign) {
    bdsm::HeapArena small(bytes);
    Bank bank;
    REQUIRE(bank.init(small, kModes, kWide, 48000.0) == bdsm::Status::out_of_memory);
    REQUIRE_FALSE(bank.initialized());
    bank.free_pass(nullptr);
    bank.apply(nullptr);
  }
  Bank bank;
  for (const int p : {kWide, 2, kWide, Bank::kMaxPorts, kWide}) {
    bdsm::HeapArena arena(Bank::required_bytes(kModes, p));
    REQUIRE(bank.init(arena, kModes, p, 48000.0) == bdsm::Status::ok);
    for (int a = 0; a < p; ++a)
      for (int n = 0; n < kModes; ++n) bank.set_weight(a, n, a + 0.25 * n);
    bool same = true;
    for (int a = 0; a < p; ++a)
      for (int n = 0; n < kModes; ++n) same = same && bank.weight(a, n) == a + 0.25 * n;
    CHECK(same);
  }
  // A bank that was wide and gets few ports looks at nothing in its old arena any more. That arena goes to
  // another wide bank, whose views then lie where the first one's lay: a weight written through a view left
  // over would land in the other's columns.
  bdsm::HeapArena handed_on(need), own(Bank::required_bytes(kModes, 2));
  REQUIRE(bank.init(handed_on, kModes, kWide, 48000.0) == bdsm::Status::ok);
  REQUIRE(bank.init(own, kModes, 2, 48000.0) == bdsm::Status::ok);
  handed_on.reset();
  Bank next;
  REQUIRE(next.init(handed_on, kModes, kWide, 48000.0) == bdsm::Status::ok);
  next.set_weight(1, 2, 7.0);
  bank.set_weight(1, 2, 3.0);
  CHECK(next.weight(1, 2) == 7.0);
  CHECK(bank.weight(1, 2) == 3.0);
  OwnedStorage<double> st(kModes, Bank::kMaxPorts, 1);  // a span more in every row than 32 ports need
  CHECK(bank.init(st.s, kModes, Bank::kMaxPorts + 1, 48000.0) == bdsm::Status::invalid_argument);
  CHECK_FALSE(bank.initialized());
}

// Claim: every port of a wide bank has a quiet threshold and an override mark of its own. A mark that went by
// the port's number within 32 would take port 5's threshold for port 37's. Method: the override of one port,
// set and taken back, read at every port each time.
TEST_CASE("a wide bank's quiet thresholds are overridden port by port", "[mode][sleep][wide]") {
  const int kPorts = 100;
  bdsmtest::OwnedBank<double> ob(4, kPorts, 48000.0);
  configure_test_bank(ob.bank, 48000.0);
  REQUIRE(ob.bank.set_sleep(1e-10) == bdsm::Status::ok);
  std::vector<double> plain;
  for (int p = 0; p < kPorts; ++p) plain.push_back(ob.bank.quiet_effort(p));
  for (const int port : {0, 5, 31, 32, 37, 63, 64, 99}) {
    INFO("port " << port);
    REQUIRE(ob.bank.set_quiet_effort(port, 0.125) == bdsm::Status::ok);
    REQUIRE(ob.bank.set_sleep(1e-10) == bdsm::Status::ok);  // the thresholds made anew: the override stays
    bool alone = true;
    for (int p = 0; p < kPorts; ++p)
      alone = alone && ob.bank.quiet_effort(p) == (p == port ? 0.125 : plain[static_cast<std::size_t>(p)]);
    CHECK(alone);
    REQUIRE(ob.bank.set_quiet_effort(port, -1.0) == bdsm::Status::ok);
    CHECK(ob.bank.quiet_effort(port) == plain[static_cast<std::size_t>(port)]);
  }
  CHECK(ob.bank.set_quiet_effort(kPorts, 1.0) == bdsm::Status::invalid_argument);
}
