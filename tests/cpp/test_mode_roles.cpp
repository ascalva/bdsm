// -- Tests / Mode roles: the level of a pole-matched mode, by mobility (T22) --------------------------------
// OBJECT:    ModeRole (mode_design.hpp) and what reads it: the designs, the board's description and its two
//            banks; and the factor for a port that drives its modes at resonance (warp_compensate_port).
// INVARIANT: a role changes no bit of a mode's poles; a quasistatic mode has the physical compliance at rest
//            and, away from it, an error under ADR-0005's bound; a port with the resonance factor has the
//            continuous mode's peak; a bank of any roles steps as its closed form says and closes its energy
//            balance; a board without roles is the board as it was, bit for bit.
// ENFORCED:  test: this file ([T22]); DESIGN.md's row T22 and ADR-0005 6 give the thresholds.
// SEE:       mode_design.hpp ("The level is chosen after the poles"); ADR-0005 3 (the anchors and their
//            bounds), 6 (these tests); test_modal_bank.cpp (T1: the poles); test_dampers.cpp (the resonance
//            factor on a real damper).
//
// Why by mobility. Nothing else can see a wrong level. The poles are the same with every role, so a test of
// frequencies and decays passes whatever the mass is; and the energy balance holds for the discrete system
// whatever its mass is, so the audit closes on a wrong one too (ADR-0005 3.5). What a role promises is how
// far a port moves for a given effort, so that is what is compared, with the closed form of the continuous
// mode:
//
//   Y_c(omega) = i omega / (k - m omega^2 + 2 i m sigma omega),    k = m (omega_d^2 + sigma^2)
//
// and, for the engine's own stepping, with the closed form of the discrete one (bdsm::discrete_mobility).

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

#include "test_util.hpp"

namespace {

using bdsm::ModeCoeffs;
using bdsm::ModeRole;
using bdsm::Status;
using Complex = std::complex<double>;
constexpr double kPi = bdsmtest::kPi;

/// |a - b| over the larger of the two.
double apart(double a, double b) { return std::fabs(a - b) / std::fmax(std::fabs(a), std::fabs(b)); }
bool same_bits(double a, double b) {
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

/// A mode as the tables give it.
struct Mode {
  double freq_hz = 0.0;      ///< its damped frequency
  double decay_per_s = 0.0;  ///< sigma
  double mass_kg = 0.0;      ///< its modal mass
  /// Its stiffness at rest [N/m].
  [[nodiscard]] double stiffness() const {
    const double wd = 2.0 * kPi * freq_hz;
    return mass_kg * (wd * wd + decay_per_s * decay_per_s);
  }
  /// Its continuous mobility at `hz` [m/(N s)].
  [[nodiscard]] Complex mobility(double hz) const {
    const double w = 2.0 * kPi * hz;
    return Complex(0.0, w) / Complex(stiffness() - mass_kg * w * w, 2.0 * mass_kg * decay_per_s * w);
  }
};
/// A loss factor's decay at a frequency: sigma = eta omega / 2.
double decay_of(double loss_factor, double freq_hz) { return loss_factor * kPi * freq_hz; }

/// ADR-0005 3.4's bound on the error of a quasistatic mode at drive frequency `hz`, relative to the modulus
/// of its continuous mobility: 1 - u / tan u + sigma T u (1 / sin^2 x - 1 / x^2), with u and x the half
/// angles per step of the drive and of the mode. Verified on grids for loss factors up to 1.5, not proven.
double bound(const Mode& m, double hz, double fs) {
  const double u = kPi * hz / fs;
  const double x = 0.5 * std::sqrt(m.stiffness() / m.mass_kg) / fs;
  const double sx = std::sin(x);
  return 1.0 - u / std::tan(u) + m.decay_per_s / fs * u * (1.0 / (sx * sx) - 1.0 / (x * x));
}

/// The rates of T22's rows.
double a_rate() { return GENERATE(44100.0, 48000.0, 96000.0); }

}  // namespace

// ===========================================================================================================
// One mode
// ===========================================================================================================

// Claim: a role leaves the poles alone, bit for bit, and quasistatic makes the compliance at rest the
// physical one: y0 / c_q = 1/k and the stored stiffness k, to 1e-12 (measured 2026-12-23: 5.0e-16 at most).
// Plain is the design without a role, every field. Method: 241 frequencies from 20 Hz to 0.45 fs, four decays
// up to one of 3000 1/s, three rates. The plain design's own error, (tan x / x)^2 for a mode without loss, is
// checked beside it, so that the case would notice if the two were one design.
TEST_CASE("a mode's role keeps its poles to the bit; quasistatic has the physical compliance at rest",
          "[T22][design]") {
  const double fs = a_rate();
  double worst = 0.0;
  double worst_plain = 0.0;
  for (int i = 0; i <= 240; ++i) {
    for (const double sigma : {0.0, 0.5, 30.0, 3000.0}) {
      const Mode m{20.0 * std::pow(0.4499 * fs / 20.0, i / 240.0), sigma, 0.37};
      ModeCoeffs bare;
      ModeCoeffs plain;
      ModeCoeffs quasi;
      REQUIRE(bdsm::design_resonant_mode(m.freq_hz, sigma, m.mass_kg, fs, bare) == Status::ok);
      REQUIRE(bdsm::design_resonant_mode(m.freq_hz, sigma, m.mass_kg, fs, ModeRole::plain, plain) ==
              Status::ok);
      REQUIRE(bdsm::design_resonant_mode(m.freq_hz, sigma, m.mass_kg, fs, ModeRole::quasistatic, quasi) ==
              Status::ok);
      INFO(m.freq_hz << " Hz, " << sigma << " 1/s at " << fs);
      REQUIRE((same_bits(plain.c_v, bare.c_v) && same_bits(plain.c_q, bare.c_q) &&
               same_bits(plain.delta, bare.delta) && same_bits(plain.y0, bare.y0) &&
               same_bits(plain.mass, bare.mass) && same_bits(plain.stiffness, bare.stiffness) &&
               same_bits(plain.damping, bare.damping)));
      REQUIRE((same_bits(quasi.c_v, bare.c_v) && same_bits(quasi.c_q, bare.c_q) &&
               same_bits(quasi.delta, bare.delta)));
      const double k = m.stiffness();
      worst = std::fmax(worst, apart(quasi.y0 / quasi.c_q, 1.0 / k));
      worst = std::fmax(worst, apart(quasi.stiffness, k));
      worst = std::fmax(worst, apart(bdsm::realized_physical_mode(quasi, fs).stiffness, k));
      if (sigma == 0.0) {
        const double x = kPi * m.freq_hz / fs;
        const double t = std::tan(x) / x;
        worst_plain = std::fmax(worst_plain, apart(plain.stiffness, t * t * k));
      }
    }
  }
  WARN("at " << fs << ": the compliance at rest within " << worst << "; the plain design's within "
             << worst_plain << " of its (x / tan x)^2");
  CHECK(worst < 1e-12);
  CHECK(worst_plain < 1e-12);
}

// Claim: an element given by mass, damping and stiffness keeps its poles and its own stiffness at rest, at
// any damping: a resonance, two real poles, and the boundary between them; and one without a stiffness is the
// plain design. For the two heavily damped elements that pole matching misses most (mode_design.hpp's
// design_physical_mode), the mobility up to 3 kHz comes within 3% of the physical one, where the plain design
// is 2% (the lumped board of the second milestone) and 10 times off. Method: the closed form at 48 kHz.
TEST_CASE("an element given by mass, damping and stiffness keeps its stiffness with the quasistatic role",
          "[T22][design]") {
  constexpr double kFs = 48000.0;
  struct Element {
    double m, c, k;
    double plain_worst;  ///< the plain design's largest error to 3 kHz, at least
  };
  for (const Element& e :
       {Element{0.02, 500.0, 2.0e5, 0.02}, Element{2.0e-3, 2000.0, 2.0e6, 8.0},
        Element{0.01, 2.0, 4.0e5, 0.0}, Element{0.01, 2.0 * std::sqrt(0.01 * 4.0e5), 4.0e5, 0.0}}) {
    INFO("m " << e.m << " kg, c " << e.c << " kg/s, k " << e.k << " N/m");
    ModeCoeffs plain;
    ModeCoeffs quasi;
    REQUIRE(bdsm::design_physical_mode(e.m, e.c, e.k, kFs, plain) == Status::ok);
    REQUIRE(bdsm::design_physical_mode(e.m, e.c, e.k, kFs, ModeRole::quasistatic, quasi) == Status::ok);
    CHECK((same_bits(quasi.c_v, plain.c_v) && same_bits(quasi.c_q, plain.c_q) &&
           same_bits(quasi.delta, plain.delta)));
    CHECK(apart(quasi.y0 / quasi.c_q, 1.0 / e.k) < 1e-12);
    CHECK(apart(quasi.stiffness, e.k) < 1e-12);
    if (e.plain_worst == 0.0) continue;
    double worst_plain = 0.0;
    double worst_quasi = 0.0;
    for (const double hz : {10.0, 30.0, 100.0, 300.0, 1000.0, 3000.0}) {
      const double w = 2.0 * kPi * hz;
      const double physical = 1.0 / std::abs(Complex(e.c, w * e.m - e.k / w));
      const auto off = [&](const ModeCoeffs& c) {
        const bdsm::Mobility y = bdsm::discrete_mobility(c, kFs, hz);
        return std::fabs(std::hypot(y.re, y.im) / physical - 1.0);
      };
      worst_plain = std::fmax(worst_plain, off(plain));
      worst_quasi = std::fmax(worst_quasi, off(quasi));
    }
    INFO("off by " << worst_quasi << ", plain by " << worst_plain);
    CHECK(worst_plain >= e.plain_worst);
    CHECK(worst_quasi < 0.03);
  }
  ModeCoeffs plain;
  ModeCoeffs quasi;
  REQUIRE(bdsm::design_physical_mode(0.01, 3.0, 0.0, kFs, plain) == Status::ok);
  REQUIRE(bdsm::design_physical_mode(0.01, 3.0, 0.0, kFs, ModeRole::quasistatic, quasi) == Status::ok);
  CHECK((same_bits(quasi.mass, plain.mass) && same_bits(quasi.y0, plain.y0) && quasi.c_q == 0.0));
}

// Claim: a port whose weights warp_compensate_port scaled drives each mode at its resonance with the
// continuous mode's peak conductance times sigma T / tanh(sigma T), to 1e-9 (measured 2026-12-23: 2.4e-12 at
// most), at every frequency to 0.45 fs; a mode without the factor has cos^2 x of it. Method: the closed form.
// Re Y of the discrete mode peaks where the drive's warped frequency is the mode's mapped one, Omega = (2/T)
// tan(pi f T), and the continuous one's peak is 1 / (2 m sigma). Loss factor 0.02, a board's, and 0.0002, a
// string's.
TEST_CASE("a port that drives its modes at resonance has their peak conductance", "[T22][resonance]") {
  const double fs = a_rate();
  double worst = 0.0;
  for (const double eta : {2.0e-2, 2.0e-4}) {
    for (int i = 0; i <= 200; ++i) {
      const double f = 20.0 * std::pow(0.4499 * fs / 20.0, i / 200.0);
      const Mode m{f, decay_of(eta, f), 0.1};
      bdsmtest::OwnedBank<double> b(1, 1, fs);
      ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(m.freq_hz, m.decay_per_s, m.mass_kg, fs, c) == Status::ok);
      b.bank.set_mode(0, c);
      b.bank.set_weight(0, 0, 0.8);
      bdsm::warp_compensate_port(b.bank, 0);
      b.bank.prepare();
      const double half_mapped = 0.5 * std::sqrt(c.stiffness / c.mass) / fs;  // T Omega / 2
      const double at = std::atan(half_mapped) * fs / kPi;
      const double w = b.bank.weight(0, 0);
      const double peak = w * w * bdsm::discrete_mobility(c, fs, at).re;
      const double want = 0.8 * 0.8 / (2.0 * m.mass_kg * m.decay_per_s);
      const double sT = m.decay_per_s / fs;
      worst = std::fmax(worst, apart(peak, want * sT / std::tanh(sT)));
    }
  }
  WARN("at " << fs << ": the peak conductance within " << worst << " of sigma T / tanh(sigma T)");
  CHECK(worst < 1e-9);
}

// Claim: a role that is none, and a target the plain design refuses, are refused, and the caller's
// coefficients stay as they were. Method: one fault at a time.
TEST_CASE("a mode design with a role refuses what is no target, writing nothing", "[T22][design]") {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const auto no_role = static_cast<ModeRole>(2);
  CHECK(bdsm::valid(ModeRole::plain));
  CHECK(bdsm::valid(ModeRole::quasistatic));
  CHECK_FALSE(bdsm::valid(no_role));
  ModeCoeffs out;
  out.y0 = 42.0;
  constexpr ModeRole kQuasi = ModeRole::quasistatic;
  const double inf = std::numeric_limits<double>::infinity();
  CHECK(bdsm::design_resonant_mode(100.0, 1.0, 1.0, 48000.0, no_role, out) == Status::invalid_argument);
  CHECK(bdsm::design_physical_mode(1.0, 1.0, 1.0, 48000.0, no_role, out) == Status::invalid_argument);
  CHECK(bdsm::design_physical_mode(1.0, 1.0, 0.0, 48000.0, no_role, out) == Status::invalid_argument);
  for (const double f : {0.0, -1.0, 24000.0, nan, 1.0e-170})
    CHECK(bdsm::design_resonant_mode(f, 1.0e-200, 1.0, 48000.0, kQuasi, out) == Status::invalid_argument);
  for (const double sigma : {-1.0, nan})
    CHECK(bdsm::design_resonant_mode(100.0, sigma, 1.0, 48000.0, kQuasi, out) == Status::invalid_argument);
  for (const double mass : {0.0, -1.0, nan, inf}) {
    CHECK(bdsm::design_resonant_mode(100.0, 1.0, mass, 48000.0, kQuasi, out) == Status::invalid_argument);
    if (mass != inf)
      CHECK(bdsm::design_physical_mode(mass, 1.0, 1.0, 48000.0, kQuasi, out) == Status::invalid_argument);
  }
  for (const double fs : {0.0, -1.0, nan})
    CHECK(bdsm::design_resonant_mode(100.0, 1.0, 1.0, fs, kQuasi, out) == Status::invalid_argument);
  CHECK(bdsm::design_physical_mode(1.0, -1.0, 1.0, 48000.0, kQuasi, out) == Status::invalid_argument);
  CHECK(bdsm::design_physical_mode(1.0, 1.0, -1.0, 48000.0, kQuasi, out) == Status::invalid_argument);
  CHECK(bdsm::design_physical_mode(1.0, 1.0, nan, 48000.0, kQuasi, out) == Status::invalid_argument);
  // An undamped resonance above half the rate.
  CHECK(bdsm::design_physical_mode(1.0e-6, 0.0, 1.0e6, 48000.0, kQuasi, out) == Status::invalid_argument);
  CHECK(out.y0 == 42.0);
}

// ===========================================================================================================
// A bank
// ===========================================================================================================

namespace {

/// A bank of N modes spread over 60 Hz to 0.449 fs, at random weights in P ports, of a board's loss.
struct RandomBank {
  double fs;
  std::vector<Mode> modes;
  std::vector<double> weight;  ///< [p N + n]
  bdsmtest::OwnedBank<double> own;

  RandomBank(int n_modes, int ports, double rate, std::uint64_t seed, double loss_factor, ModeRole even,
             ModeRole odd)
      : fs(rate), own(n_modes, ports, rate) {
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> unit(-1.0, 1.0);
    for (int n = 0; n < n_modes; ++n) {
      const double f = 60.0 * std::pow(0.449 * rate / 60.0, (n + 0.5 + 0.4 * unit(rng)) / n_modes);
      modes.push_back({f, decay_of(loss_factor, f), 0.02 * (1.5 + unit(rng))});
      ModeCoeffs c;
      const Mode& m = modes.back();
      REQUIRE(bdsm::design_resonant_mode(m.freq_hz, m.decay_per_s, m.mass_kg, rate, n % 2 == 0 ? even : odd,
                                         c) == Status::ok);
      own.bank.set_mode(n, c);
    }
    for (int p = 0; p < ports; ++p)
      for (int n = 0; n < n_modes; ++n) {
        weight.push_back(unit(rng));
        own.bank.set_weight(p, n, weight.back());
      }
    own.bank.prepare();
  }
  [[nodiscard]] double w(int p, std::size_t n) const {
    return weight[static_cast<std::size_t>(p) * modes.size() + n];
  }
  /// The discrete mobility between ports i and j at `hz`, from what the bank stores, in closed form.
  [[nodiscard]] Complex discrete(int i, int j, double hz) const {
    Complex y(0.0, 0.0);
    for (std::size_t n = 0; n < modes.size(); ++n) {
      ModeCoeffs c;
      const int k = static_cast<int>(n);
      c.c_q = own.bank.c_q(k);
      c.delta = own.bank.delta(k);
      c.y0 = own.bank.y0(k);
      const bdsm::Mobility m = bdsm::discrete_mobility(c, fs, hz);
      y += w(i, n) * w(j, n) * Complex(m.re, m.im);
    }
    return y;
  }
  /// The continuous one.
  [[nodiscard]] Complex continuous(int i, int j, double hz) const {
    Complex y(0.0, 0.0);
    for (std::size_t n = 0; n < modes.size(); ++n) y += w(i, n) * w(j, n) * modes[n].mobility(hz);
    return y;
  }
};

}  // namespace

// Claim: the mobility between any two ports of a quasistatic bank, up to 0.45 fs, is off the continuous one
// by no more than ADR-0005 3.4's bound: each mode's (bound(), above) times the modulus of its part, summed.
// At rest that is nothing. With plain modes the same bank breaks it, so the bound is one a wrong mass would
// not meet. Method: 64 modes to 0.449 fs, 5 ports, loss factor 0.02, 300 frequencies from 10 Hz; every pair.
// Measured 2026-12-23: the largest error is 0.968 of its bound at each of the three rates (0.924 on the ADR's
// boards), and with plain modes 1,050 to 1,300 times it.
TEST_CASE("a quasistatic bank's mobility is within its closed-form bound at every pair of ports",
          "[T22][bank]") {
  const double fs = a_rate();
  constexpr int kModes = 64;
  constexpr int kPorts = 5;
  const RandomBank quasi(kModes, kPorts, fs, 7, 0.02, ModeRole::quasistatic, ModeRole::quasistatic);
  const RandomBank plain(kModes, kPorts, fs, 7, 0.02, ModeRole::plain, ModeRole::plain);
  double worst = 0.0;
  double worst_plain = 0.0;
  for (int s = 0; s <= 300; ++s) {
    const double hz = 10.0 * std::pow(0.45 * fs / 10.0, s / 300.0);
    for (int i = 0; i < kPorts; ++i)
      for (int j = i; j < kPorts; ++j) {
        double limit = 0.0;
        for (std::size_t n = 0; n < quasi.modes.size(); ++n)
          limit += bound(quasi.modes[n], hz, fs) * std::fabs(quasi.w(i, n) * quasi.w(j, n)) *
                   std::abs(quasi.modes[n].mobility(hz));
        const Complex want = quasi.continuous(i, j, hz);
        worst = std::fmax(worst, std::abs(quasi.discrete(i, j, hz) - want) / limit);
        worst_plain = std::fmax(worst_plain, std::abs(plain.discrete(i, j, hz) - want) / limit);
      }
  }
  WARN("at " << fs << ": the largest error is " << worst << " of its bound; with plain modes "
             << worst_plain);
  CHECK(worst < 1.0);
  CHECK(worst_plain > 10.0);
}

// Claim: an effort held at one port of a quasistatic bank moves every port to the physical static deflection,
// to 1e-12, in the engine's own stepping; a plain bank stops short of it. Method: 5 modes from 700 Hz to 19.7
// kHz at 48 kHz, 400 1/s of decay, one second (what is left of the start: e^-400).
TEST_CASE("an effort held at a port settles at the physical static deflection", "[T22][bank]") {
  constexpr double kFs = 48000.0;
  constexpr int kModes = 5;
  constexpr double kHeldN = 2.0;
  const double freqs[kModes] = {700.0, 2500.0, 6100.0, 11800.0, 19700.0};
  const double w[2][kModes] = {{0.8, -0.6, 0.5, 0.9, -0.7}, {0.3, 0.7, -0.4, 0.2, 0.6}};
  bdsmtest::OwnedBank<double> quasi(kModes, 2, kFs);
  bdsmtest::OwnedBank<double> plain(kModes, 2, kFs);
  double want[2] = {0.0, 0.0};
  for (int n = 0; n < kModes; ++n) {
    const Mode m{freqs[n], 400.0, 0.05};
    ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(m.freq_hz, m.decay_per_s, m.mass_kg, kFs, ModeRole::quasistatic, c) ==
            Status::ok);
    quasi.bank.set_mode(n, c);
    REQUIRE(bdsm::design_resonant_mode(m.freq_hz, m.decay_per_s, m.mass_kg, kFs, c) == Status::ok);
    plain.bank.set_mode(n, c);
    for (int p = 0; p < 2; ++p) {
      quasi.bank.set_weight(p, n, w[p][n]);
      plain.bank.set_weight(p, n, w[p][n]);
      want[p] += w[p][n] * w[0][n] * kHeldN / m.stiffness();
    }
  }
  quasi.bank.prepare();
  plain.bank.prepare();
  const double held[2] = {kHeldN, 0.0};
  for (int s = 0; s < 48000; ++s)
    for (bdsm::ModalBank<double>* b : {&quasi.bank, &plain.bank}) {
      b->free_pass(held);
      b->apply(nullptr);
    }
  for (int p = 0; p < 2; ++p) {
    INFO("port " << p);
    CHECK(apart(quasi.bank.port_displacement(p), want[p]) < 1e-12);
    CHECK(apart(plain.bank.port_displacement(p), want[p]) > 1e-3);
  }
  CHECK(plain.bank.port_displacement(0) < want[0]);  // too stiff where it is driven
}

// Claim: the engine's bank steps as its closed form says, roles mixed: driven at one port by a noise that
// repeats, every port answers each of its frequencies with bdsm::discrete_mobility's, to 1e-9 (ADR-0005 6.3;
// measured 2026-12-23: 7.8e-14). This catches what the closed forms above cannot, a stored coefficient
// the step reads otherwise. Method: 24 modes, a period of 2,048 samples, the start gone after 60 periods
// (decays of 60 1/s and more), one period's Fourier sums at 64 of its frequencies.
TEST_CASE("a bank of mixed roles steps as its closed form, driven by noise", "[T22][bank]") {
  constexpr double kFs = 48000.0;
  constexpr int kPorts = 3;
  constexpr int kPeriod = 2048;
  constexpr int kWait = 60;
  RandomBank b(24, kPorts, kFs, 11, 0.02, ModeRole::quasistatic, ModeRole::plain);
  // The lowest modes would ring on for seconds with a board's loss: give the bank its own floor of decay.
  for (std::size_t n = 0; n < b.modes.size(); ++n) {
    Mode& m = b.modes[n];
    m.decay_per_s = std::fmax(m.decay_per_s, 60.0);
    ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(m.freq_hz, m.decay_per_s, m.mass_kg, kFs,
                                       n % 2 == 0 ? ModeRole::quasistatic : ModeRole::plain,
                                       c) == Status::ok);
    b.own.bank.set_mode(static_cast<int>(n), c);
  }
  b.own.bank.prepare();
  std::mt19937_64 rng(3);
  std::uniform_real_distribution<double> unit(-1.0, 1.0);
  std::vector<double> effort(kPeriod);
  for (double& e : effort) e = unit(rng);
  std::vector<double> mean(static_cast<std::size_t>(kPorts) * kPeriod);  // each step's mean velocity, by port
  for (int s = 0; s < (kWait + 1) * kPeriod; ++s) {
    const double e[kPorts] = {effort[static_cast<std::size_t>(s % kPeriod)], 0.0, 0.0};
    b.own.bank.free_pass(nullptr);
    b.own.bank.apply(e);
    if (s < kWait * kPeriod) continue;
    for (int p = 0; p < kPorts; ++p)
      mean[static_cast<std::size_t>(p * kPeriod + s - kWait * kPeriod)] =
          0.5 * (b.own.bank.flow_now(p) + b.own.bank.flow_end(p));
  }
  const auto sum_at = [&](const double* x, int bin) {
    Complex sum(0.0, 0.0);
    for (int s = 0; s < kPeriod; ++s)
      sum += x[s] *
             std::polar(1.0, -2.0 * kPi * static_cast<double>(static_cast<std::int64_t>(bin) * s % kPeriod) /
                                 kPeriod);
    return sum;
  };
  double worst = 0.0;
  for (int i = 1; i <= 64; ++i) {
    const int bin = i * 14;  // to 21 kHz
    const Complex e = sum_at(effort.data(), bin);
    for (int p = 0; p < kPorts; ++p) {
      const Complex got = sum_at(mean.data() + static_cast<std::ptrdiff_t>(p) * kPeriod, bin) / e;
      const Complex want = b.discrete(0, p, kFs * bin / kPeriod);
      worst = std::fmax(worst, std::abs(got - want) / std::abs(b.discrete(p, p, kFs * bin / kPeriod)));
    }
  }
  WARN("the stepped mobility is within " << worst << " of the closed form");
  CHECK(worst < 1e-9);
}

// Claim: a bank of mixed roles closes its energy balance at every step, to 1e-12 of the energy in play, and
// its energy is never negative: the mass that a role stores is the one the step uses. Method: 20 modes, 4
// ports, struck and driven for 4,000 steps, audited.
TEST_CASE("a bank of mixed roles closes its energy balance at every step", "[T22][T3][bank]") {
  constexpr int kPorts = 4;
  RandomBank b(20, kPorts, 48000.0, 5, 0.01, ModeRole::quasistatic, ModeRole::plain);
  bdsm::ModalBank<double>& bank = b.own.bank;
  double worst = 0.0;
  double lowest = 0.0;
  for (int s = 0; s < 4000; ++s) {
    const double struck[kPorts] = {s < 10 ? 1.0 : 0.0, 0.0, s < 10 ? 0.3 : 0.0, 0.0};
    const double driven[kPorts] = {0.0, 0.0, 0.0, s < 2500 ? 0.2 * std::sin(0.01 * s) : 0.0};
    const double before = bank.energy();
    bank.free_pass(struck);
    bank.apply<true>(driven);
    const double after = bank.energy();
    const bdsm::BankStepAudit& a = bank.last_audit();
    const double scale = std::fmax(std::fmax(before, after), std::fabs(a.port_work) + a.dissipated);
    worst = std::fmax(worst, std::fabs((after - before) - (a.port_work - a.dissipated)) / scale);
    lowest = std::fmin(lowest, after);
  }
  INFO("the worst step's balance " << worst);
  CHECK(worst < 1e-12);
  CHECK(lowest == 0.0);
}

// ===========================================================================================================
// The board
// ===========================================================================================================

namespace {

/// The default board stand-in and its description.
struct Standin {
  bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  std::unique_ptr<bdsm::HeapArena> arena =
      std::make_unique<bdsm::HeapArena>(bdsm::StandinBoard::required_bytes(spec));
  bdsm::StandinBoard board;
  Standin() { REQUIRE(board.init(*arena, spec) == Status::ok); }
};

/// The board bank of a description, built as the piano builds it.
struct BuiltBridge {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::TwoAxisBridge<double> bridge;
  explicit BuiltBridge(const bdsm::BoardDescription& d)
      : arena(std::make_unique<bdsm::HeapArena>(bdsm::TwoAxisBridge<double>::required_bytes(d))) {
    REQUIRE(bridge.init(*arena, d, 48000.0) == Status::ok);
  }
  [[nodiscard]] const bdsm::ModalBank<double>& bank() const { return bridge.board(); }
};

/// Every stored number of modes and weights of two banks, compared bit for bit.
long differences(const bdsm::ModalBank<double>& a, const bdsm::ModalBank<double>& b) {
  REQUIRE((a.modes() == b.modes() && a.ports() == b.ports()));
  long d = 0;
  for (int n = 0; n < a.modes(); ++n) {
    d += (same_bits(a.c_q(n), b.c_q(n)) && same_bits(a.delta(n), b.delta(n)) && same_bits(a.y0(n), b.y0(n)) &&
          same_bits(a.mass(n), b.mass(n)) && same_bits(a.stiffness(n), b.stiffness(n)))
             ? 0
             : 1;
    for (int p = 0; p < a.ports(); ++p) d += same_bits(a.weight(p, n), b.weight(p, n)) ? 0 : 1;
  }
  for (int p = 0; p < a.ports(); ++p)
    for (int q = 0; q < a.ports(); ++q) d += same_bits(a.Y0(p, q), b.Y0(p, q)) ? 0 : 1;
  return d;
}

}  // namespace

// Claim: a board's modes take their roles from its description. Without roles, or all plain, both ways of
// building the board's bank (TwoAxisBridge::init, init_board_bank) give the bank they gave before there were
// roles, bit for bit. With every other mode quasistatic, those modes get the physical stiffness (1e-12) and a
// smaller mass, and nothing else changes: not a pole, not a weight, not a plain mode. With all of them
// quasistatic, the compliance at rest between any two of the 32 ports is the physical one, to 1e-12 of the
// two ports' own. Method: the default stand-in, 81 modes to 1.5 kHz, at 48 kHz.
TEST_CASE("a board's modes take their roles from its description", "[T22][board]") {
  const Standin s;
  const bdsm::BoardDescription without = s.board.description();
  const auto n_modes = static_cast<std::size_t>(without.modes);
  REQUIRE(without.role.empty());
  const auto with = [&](const std::vector<ModeRole>& roles) {
    bdsm::BoardDescription d = without;
    d.role = roles;
    return d;
  };
  const std::vector<ModeRole> plain(n_modes, ModeRole::plain);
  std::vector<ModeRole> half = plain;
  for (std::size_t n = 0; n < n_modes; n += 2) half[n] = ModeRole::quasistatic;
  const std::vector<ModeRole> all(n_modes, ModeRole::quasistatic);
  const BuiltBridge b_without(without);
  const BuiltBridge b_plain(with(plain));
  const BuiltBridge b_half(with(half));
  const BuiltBridge b_all(with(all));
  CHECK(differences(b_without.bank(), b_plain.bank()) == 0);

  const auto standin_bank = [&](std::span<const ModeRole> roles) {
    auto own = std::make_unique<bdsmtest::OwnedBank<double>>(1, 1, 48000.0);
    const bdsm::BoardStandin& d = s.board.standin();
    own->arena =
        std::make_unique<bdsm::HeapArena>(bdsm::ModalBank<double>::required_bytes(d.modes, d.ports()));
    REQUIRE(bdsm::init_board_bank(own->bank, *own->arena, d, 48000.0, roles) == Status::ok);
    return own;
  };
  CHECK(differences(standin_bank({})->bank, b_without.bank()) == 0);
  CHECK(differences(standin_bank(plain)->bank, b_without.bank()) == 0);
  CHECK(differences(standin_bank(half)->bank, b_half.bank()) == 0);

  int lighter = 0;
  for (int n = 0; n < without.modes; ++n) {
    const auto i = static_cast<std::size_t>(n);
    INFO("mode " << n);
    const bdsm::ModalBank<double>& a = b_without.bank();
    const bdsm::ModalBank<double>& h = b_half.bank();
    REQUIRE((same_bits(h.c_q(n), a.c_q(n)) && same_bits(h.delta(n), a.delta(n))));
    for (int p = 0; p < a.ports(); ++p) REQUIRE(same_bits(h.weight(p, n), a.weight(p, n)));
    if (half[i] == ModeRole::plain) {
      REQUIRE((same_bits(h.mass(n), a.mass(n)) && same_bits(h.y0(n), a.y0(n)) &&
               same_bits(h.stiffness(n), a.stiffness(n))));
      continue;
    }
    const Mode m{without.freq_hz[i], without.decay_per_s[i], without.mass_kg[i]};
    REQUIRE(apart(h.stiffness(n), m.stiffness()) < 1e-12);
    lighter += h.mass(n) < a.mass(n) ? 1 : 0;
  }
  CHECK(lighter == (without.modes + 1) / 2);

  const bdsm::ModalBank<double>& q = b_all.bank();
  const auto compliance = [&](int i, int j, bool physical) {
    double c = 0.0;
    for (int n = 0; n < q.modes(); ++n) {
      const auto k = static_cast<std::size_t>(n);
      const Mode m{without.freq_hz[k], without.decay_per_s[k], without.mass_kg[k]};
      c += q.weight(i, n) * q.weight(j, n) * (physical ? 1.0 / m.stiffness() : q.y0(n) / q.c_q(n));
    }
    return c;
  };
  double worst = 0.0;
  for (int i = 0; i < q.ports(); ++i)
    for (int j = i; j < q.ports(); ++j)
      worst = std::fmax(worst, std::fabs(compliance(i, j, false) - compliance(i, j, true)) /
                                   std::sqrt(compliance(i, i, true) * compliance(j, j, true)));
  INFO("the worst pair of ports " << worst);
  CHECK(worst < 1e-12);
}

// Claim: roles that do not fit the board are refused by name, before anything is built. Method: too few, too
// many and a byte that is no role, in both builds.
TEST_CASE("a board refuses roles that are not its modes'", "[T22][board]") {
  const Standin s;
  bdsm::BoardDescription d = s.board.description();
  const auto n = static_cast<std::size_t>(d.modes);
  std::vector<ModeRole> wrong[3] = {std::vector<ModeRole>(n - 1, ModeRole::plain),
                                    std::vector<ModeRole>(n + 1, ModeRole::plain),
                                    std::vector<ModeRole>(n, ModeRole::plain)};
  wrong[2].back() = static_cast<ModeRole>(200);
  for (const std::vector<ModeRole>& roles : wrong) {
    d.role = roles;
    REQUIRE(bdsm::invalid_board_field(d, 48000.0) != nullptr);
    CHECK(std::string(bdsm::invalid_board_field(d, 48000.0)) == "role");
    bdsm::HeapArena arena(bdsm::TwoAxisBridge<double>::required_bytes(d));
    bdsm::TwoAxisBridge<double> bridge;
    CHECK(bridge.init(arena, d, 48000.0) == Status::invalid_argument);
    CHECK(arena.used() == 0);
    const bdsm::BoardStandin& t = s.board.standin();
    bdsm::HeapArena room(bdsm::ModalBank<double>::required_bytes(t.modes, t.ports()));
    bdsm::ModalBank<double> bank;
    CHECK(bdsm::init_board_bank(bank, room, t, 48000.0, roles) == Status::invalid_argument);
  }
}
