// -- Resonators / String modes (implementation): the stiff string's closed forms ----------------------------
// OBJECT:    the closed forms string_modes.hpp declares: linear density, fundamental, inharmonicity,
//            bending term, partials, decay rates, mode count, the tuning helpers and the validity check.
// INVARIANT: each function is its header's formula as written, its multiply-adds the ones the source
//            names (pm::fmadd), so it rounds alike wherever it runs; string_detuned at 0 cents returns
//            the string unchanged, bit for bit; nothing here allocates.
// ENFORCED:  test: test_string_key.cpp's "stiff-string tuning helpers put the first partial exactly where
//            asked" (f_1 on its target to 1e-13; a detune within 1e-9 cent; 0 cents compared ==) and
//            "string_mode_count keeps no mode when the fundamental does not fit"; the header's other
//            tests.
// SEE:       string_modes.hpp (the model, the units and each function's contract); fp.hpp (fmadd).
//
// The model, its symbols and units are string_modes.hpp's overview: f_n = n f0 sqrt(1 + B n^2),
// f0 = sqrt(T/mu) / (2L), B = pi^3 E d^4 / (64 T L^2), K = B T, sigma_n = b1 + b2 omega_n^2 (or the law of
// what the string is made of), with T the tension. Each definition below says how it computes its formula,
// and why where the form matters.
// Plan time and control rate: none of them is a per-sample function (string_mode_freq recomputes f0 and
// B on each call).

#include "pm/resonators/string_modes.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "pm/fp.hpp"

namespace pm {
namespace {
constexpr double kPi = std::numbers::pi;  // pi in double, for the closed forms' powers of it

// What the loss law takes from the tables of nature, for a string of steel in a room at 20 C.
constexpr double kAirViscosityPaS = 1.81e-5;            // the air's viscosity
constexpr double kAirDensityKgM3 = 1.204;               // ... and its density
constexpr double kCopperKgM3 = 8930.0;                  // the winding's density
constexpr double kSteelExpansionPerK = 11.5e-6;         // how much steel lengthens per kelvin
constexpr double kSteelHeatJPerKgK = 470.0;             // its heat capacity
constexpr double kSteelHeatDiffusivityM2PerS = 1.2e-5;  // how fast heat spreads in it
constexpr double kRoomK = 293.0;                        // 20 C

/// The string's outer diameter [m], which the air meets: the core's d; on a wound string d + 2 w, with w the
/// diameter of a round copper wire laid around the core in one close layer. A meter of string then holds 1 /
/// w turns, each pi (d + w) long, so the winding's mass is rho_cu (pi^2 / 4) (d + w) w; solved for w > 0.
double outer_diameter_m(const StringPhysics& s) noexcept {
  if (!(s.winding_mass_kg_m > 0.0)) return s.core_diameter_m;
  const double a = kCopperKgM3 * kPi * kPi / 4.0;
  const double ad = a * s.core_diameter_m;
  return s.core_diameter_m + 2.0 * (std::sqrt(ad * ad + 4.0 * a * s.winding_mass_kg_m) - ad) / (2.0 * a);
}

/// The loss law [1/s] (string_modes.hpp's overview) for partial n, whose frequency is f_hz.
double physical_decay(const StringPhysics& s, int n, double f_hz) noexcept {
  const double w = 2.0 * kPi * f_hz;
  // The air: Stokes's drag on a slim cylinder, a part that friction alone makes and one that grows with the
  // layer of air the string shakes along, which is thinner the faster the shaking. Amplitudes fall at half
  // the drag over the mass.
  const double drag =
      2.0 * kPi * kAirViscosityPaS +
      2.0 * kPi * outer_diameter_m(s) * std::sqrt(kPi * kAirViscosityPaS * kAirDensityKgM3 * f_hz);
  // The bending's share of this partial's stiffness; the tension has the rest.
  const double bn = string_inharmonicity(s) * n * n;
  const double share = bn / (1.0 + bn);
  // Bent wire is warmer where it is pressed, and the heat that crosses it is lost. It needs the time tau
  // (13.56 for a round rod: Zener), and most is lost at omega tau = 1: at 10 Hz in the thickest core (1.6
  // mm) and 42 Hz in the thinnest wire (0.79 mm). Every partial lies above that, where the loss per cycle
  // falls as 1 / f.
  const double tau = s.core_diameter_m * s.core_diameter_m / (13.56 * kSteelHeatDiffusivityM2PerS);
  const double strength = s.youngs_pa * kSteelExpansionPerK * kSteelExpansionPerK * kRoomK /
                          (s.density_kg_m3 * kSteelHeatJPerKgK);
  const double heat = strength * w * tau / (1.0 + w * tau * (w * tau));
  const double winding = s.winding_mass_kg_m > 0.0 ? s.loss_winding * (1.0 - share) : 0.0;
  // What holds the ends takes power as a bridge does, with the conductance omega e of a lossy spring.
  const double ends = w * s.loss_ends_m_n * (s.tension_n / s.length_m) * (1.0 + bn);
  return drag / (2.0 * string_mu(s)) +
         0.5 * w * (share * (s.loss_bending + heat) + 1.0 / s.loss_q + winding) + ends;
}

}  // namespace

// -- Density, fundamental, stiffness ------------------------------------------------------------------------

/// mu = rho pi r^2 + winding [kg/m] with r = d / 2: the core's density times its cross-section, plus a
/// winding's mass per length, as one multiply-add (rho pi r) r + winding.
double string_mu(const StringPhysics& s) noexcept {
  const double r = 0.5 * s.core_diameter_m;
  return fmadd(s.density_kg_m3 * kPi * r, r, s.winding_mass_kg_m);
}

/// f0 = sqrt(T / mu) / (2 L) [Hz]: the wave speed sqrt(T / mu) over twice the speaking length, the
/// flexible string's fundamental.
double string_f0(const StringPhysics& s) noexcept {
  return std::sqrt(s.tension_n / string_mu(s)) / (2.0 * s.length_m);
}

/// B = pi^3 E d^4 / (64 T L^2), dimensionless, each power written as products (no pow), left to right.
double string_inharmonicity(const StringPhysics& s) noexcept {
  const double d = s.core_diameter_m;
  return kPi * kPi * kPi * s.youngs_pa * d * d * d * d / (64.0 * s.tension_n * s.length_m * s.length_m);
}

/// K = pi^3 E d^4 / (64 L^2) [N]: B's expression without the tension, so that K = B T is formed
/// directly, not as B times T (which would round B first, and depend on T).
double string_bending_term_n(const StringPhysics& s) noexcept {
  const double d = s.core_diameter_m;
  return kPi * kPi * kPi * s.youngs_pa * d * d * d * d / (64.0 * s.length_m * s.length_m);
}

// -- Partials, decay rates, the mode count ------------------------------------------------------------------

/// f_n = n f0 sqrt(1 + B n^2) [Hz], n >= 1; 1 + B n^2 as one multiply-add (B n) n + 1.
double string_mode_freq(const StringPhysics& s, int n) noexcept {
  const double B = string_inharmonicity(s);
  const double nn = static_cast<double>(n);
  return nn * string_f0(s) * std::sqrt(fmadd(B * nn, nn, 1.0));
}

/// sigma_n = b1 + b2 omega_n^2 [1/s], omega_n = 2 pi f_n, as one multiply-add (b2 omega) omega + b1; or the
/// loss law's sum (physical_decay).
double string_mode_decay(const StringPhysics& s, int n) noexcept {
  const double f = string_mode_freq(s, n);
  if (s.loss_law) return physical_decay(s, n, f);
  const double w = 2.0 * kPi * f;
  return fmadd(s.b2 * w, w, s.b1);
}

/// The n >= 1 with f_n < min(max_freq_hz, 0.45 fs), at most max_modes: counted up from n = 1 while the
/// next partial is below the limit. f_n rises with n (B >= 0), so the kept modes are 1 .. count. Cost:
/// up to max_modes + 1 evaluations of f_n.
int string_mode_count(const StringPhysics& s, double fs) noexcept {
  // A rate that is not finite and positive keeps no mode (written !(fs > 0), so a NaN fails too).
  if (!(fs > 0.0) || !std::isfinite(fs)) return 0;
  // A NaN max_freq_hz or mode frequency fails the comparison, so it keeps no mode.
  const double limit = std::min(s.max_freq_hz, 0.45 * fs);
  int n = 0;
  while (n < s.max_modes && string_mode_freq(s, n + 1) < limit) ++n;
  return n;
}

// -- Tuning helpers: f_1^2 = (T + K) / (mu (2L)^2), solved for T or mu --------------------------------------

/// T = mu c^2 [N], c = 2 L f0 the wave speed that puts the flexible string's fundamental at f0_hz.
double string_tension_for_f0(const StringPhysics& s, double f0_hz) noexcept {
  const double c = 2.0 * s.length_m * f0_hz;
  return string_mu(s) * c * c;
}

/// T = mu (2 L f1)^2 - K [N]: the flexible string's tension for f1_hz, less the bending's share, so
/// that T + K = mu (2 L f1)^2.
double string_tension_for_f1(const StringPhysics& s, double f1_hz) noexcept {
  return string_tension_for_f0(s, f1_hz) - string_bending_term_n(s);
}

/// mu = (T + K) / (2 L f1)^2 [kg/m]: the density that puts the stiff first partial at f1_hz at this
/// tension (a bass string's winding is the difference to the core's mu).
double string_mu_for_f1(const StringPhysics& s, double f1_hz) noexcept {
  const double c = 2.0 * s.length_m * f1_hz;
  return (s.tension_n + string_bending_term_n(s)) / (c * c);
}

/// T' = (T + K) 2^(cents / 600) - K [N], as one multiply-add; every other field is kept, so K is too and
/// B = K / T' follows the tension.
StringPhysics string_detuned(const StringPhysics& s, double cents) noexcept {
  StringPhysics out = s;
  if (cents == 0.0) return out;  // exact identity: no (T + K) - K rounding
  const double k = string_bending_term_n(s);
  out.tension_n = fmadd(s.tension_n + k, std::exp2(cents / 600.0), -k);
  return out;
}

// -- A felt's signs -----------------------------------------------------------------------------------------

/// The greedy choice string_modes.hpp describes: G with every sign as span_rms_weight gives it, then one free
/// sign after the other. A turn has to bring G down by a thousandth of itself, so rounding cannot keep the
/// loop going, and no partial is turned twice. Each pass costs the string's partials once.
SpanSigns span_rms_signs(const StringPhysics& s, double position, double h) noexcept {
  constexpr double kRateHz = 48000.0;
  SpanSigns signs;
  const int modes = string_mode_count(s, kRateHz);
  // What partial n's weight adds to G.
  const auto part = [&](int n) {
    const double x = kPi * string_mode_freq(s, n) / kRateHz;
    const double u = 2.0 / (n * kPi) * x / std::tan(x);
    return span_rms_weight(n, position, h) * (n % 2 == 1 ? u : -u);
  };
  double g = -position;
  for (int n = 1; n <= modes; ++n) g += part(n);
  while (signs.count < SpanSigns::kMax) {
    int best = 0;
    double best_g = g;
    for (int n = 1; n <= modes; ++n) {
      const bool free =
          std::fabs(span_averaged_weight(n, position, h)) < 0.5 * std::fabs(span_rms_weight(n, position, h));
      if (!free || signs.of(n) < 0.0) continue;
      const double turned = g - 2.0 * part(n);
      if (std::fabs(turned) < std::fabs(best_g)) {
        best = n;
        best_g = turned;
      }
    }
    if (best == 0 || !(std::fabs(best_g) < 0.999 * std::fabs(g))) break;
    signs.partial[signs.count++] = best;
    g = best_g;
  }
  return signs;
}

// -- Validity -----------------------------------------------------------------------------------------------

/// Every field finite and in its physical range, as the header lists; mu last, from the fields, since
/// it can be 0 (no core and no winding) or overflow where each field alone is fine. max_freq_hz > 0 is
/// written without isfinite: +inf passes (no cap), NaN fails.
bool string_physics_valid(const StringPhysics& s) noexcept {
  const auto finite_at_least = [](double x, double lo) { return std::isfinite(x) && x >= lo; };
  const auto finite_positive = [](double x) { return std::isfinite(x) && x > 0.0; };
  return finite_positive(s.length_m) && finite_at_least(s.core_diameter_m, 0.0) &&
         finite_at_least(s.density_kg_m3, 0.0) && finite_at_least(s.youngs_pa, 0.0) &&
         finite_positive(s.tension_n) && finite_at_least(s.winding_mass_kg_m, 0.0) &&
         finite_at_least(s.b1, 0.0) && finite_at_least(s.b2, 0.0) && s.max_freq_hz > 0.0 &&
         s.max_modes >= 1 && finite_positive(string_mu(s)) &&
         (!s.loss_law ||
          (s.density_kg_m3 > 0.0 && finite_positive(s.loss_q) && finite_at_least(s.loss_bending, 0.0) &&
           finite_at_least(s.loss_winding, 0.0) && finite_at_least(s.loss_ends_m_n, 0.0)));
}

}  // namespace pm
