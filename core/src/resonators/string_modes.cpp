// -- Resonators / String modes (implementation): the stiff string's closed forms, and the rod ---------------
// OBJECT:    the functions string_modes.hpp declares: linear density, fundamental, inharmonicity,
//            bending term, partials (by the formula, or a rod's), decay rates, mode count, the tuning helpers
//            and the validity check.
// INVARIANT: each function is its header's formula as written, its multiply-adds the ones the source
//            names (bdsm::fmadd), so it rounds alike wherever it runs; string_detuned at 0 cents returns
//            the string unchanged, bit for bit; a rod's partial is a root of its equations to 1e-14 or NaN,
//            never the formula's; nothing here allocates.
// ENFORCED:  test: test_string_key.cpp's "stiff-string tuning helpers put the first partial exactly where
//            asked" (f_1 on its target to 1e-13; a detune within 1e-9 cent; 0 cents compared ==) and
//            "string_mode_count keeps no mode when the fundamental does not fit"; test_string_rod.cpp and
//            test_bare_ends.py (the rod); the header's other tests.
// SEE:       string_modes.hpp (the model, the units and each function's contract); fp.hpp (fmadd); ADR-0006's
//            derivations, 12 (the rod with bare ends, checked there against finite elements and transfer
//            matrices).
//
// The model, its symbols and units are string_modes.hpp's overview: f_n = n f0 sqrt(1 + B n^2),
// f0 = sqrt(T/mu) / (2L), B = pi^3 E d^4 / (64 T L^2), K = B T, sigma_n = b1 + b2 omega_n^2 (or the law of
// what the string is made of), with T the tension. Each definition below says how it computes its formula,
// and why where the form matters.
// Plan time and control rate: none of them is a per-sample function (string_mode_freq recomputes f0 and
// B on each call).
//
// How a rod's partial is found
// ----------------------------
// At an angular frequency w each part of the rod (all of one mu, I_r and EI) carries four waves. Two travel,
// y = sin(k s) with theta = g cos(k s), and two die away, y = exp(-e s) with theta = -h exp(-e s). k^2 and
// -e^2 are the two roots x of
//
//   (T + kGA) EI x^2 + [kGA T - w^2 ((T + kGA) I_r + mu EI)] x - w^2 mu (kGA - w^2 I_r) = 0
//
// Along the wound part a partial is one travelling wave and, next to each joint, what dies away from it:
//
//   y = sin(k (s - a) + phi) + c exp(-e (s - a)),   s from the pin, a the bare end's length
//
// and on the bare end, which can only start at its pin with y = 0 and no moment,
//
//   y = A sin(k_c s) + b sinh(e_c s) / cosh(e_c a),   k_c and e_c of the bare core
//
// Where they meet, y, theta, the moment EI theta' and the force across the string go on evenly: four
// equations for phi, A, b and c (bare_end). So all that a bare end does to the rest is to shift its wave by
// the phase phi, and partial n lies where the phases add up to n half waves:
//
//   k (L - a_1 - a_2) + phi_1 + phi_2 = n pi
//
// The left side rises with w, from 0, so there is one root (rod_partial finds it). What is left out is the
// dying wave of one joint at the other, 1e-60 and less on a piano. All integrals over the shape (mass,
// stretch) are sums of products of the waves and stand below in closed form.

#include "bdsm/resonators/string_modes.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <numbers>

#include "bdsm/fp.hpp"

namespace bdsm {
namespace {
constexpr double kPi = std::numbers::pi;  // pi in double, for the closed forms' powers of it

// What the loss law takes from the tables of nature, for a string of steel in a room at 20 C.
constexpr double kAirViscosityPaS = 1.81e-5;            // the air's viscosity
constexpr double kAirDensityKgM3 = 1.204;               // ... and its density
constexpr double kSteelExpansionPerK = 11.5e-6;         // how much steel lengthens per kelvin
constexpr double kSteelHeatJPerKgK = 470.0;             // its heat capacity
constexpr double kSteelHeatDiffusivityM2PerS = 1.2e-5;  // how fast heat spreads in it
constexpr double kRoomK = 293.0;                        // 20 C

/// The string's outer diameter [m], which the air meets: the core's d; on a wound string d + 2 w, with w the
/// diameter of a round copper wire laid around the core in one close layer. A meter of string then holds 1 /
/// w turns, each pi (d + w) long, so the winding's mass is rho_cu (pi^2 / 4) (d + w) w; solved for w > 0.
double outer_diameter_m(const StringPhysics& s) noexcept {
  if (!(s.winding_mass_kg_m > 0.0)) return s.core_diameter_m;
  const double a = kWindingKgM3 * kPi * kPi / 4.0;
  const double ad = a * s.core_diameter_m;
  return s.core_diameter_m + 2.0 * (std::sqrt(ad * ad + 4.0 * a * s.winding_mass_kg_m) - ad) / (2.0 * a);
}

/// The loss law [1/s] (string_modes.hpp's overview) for a partial of frequency f_hz: `share` is the bending's
/// in its stiffness (s_n), `ends` the law's last term, what holds the string's ends [1/s].
double physical_decay(const StringPhysics& s, double f_hz, double share, double ends) noexcept {
  const double w = 2.0 * kPi * f_hz;
  // The air: Stokes's drag on a slim cylinder, a part that friction alone makes and one that grows with the
  // layer of air the string shakes along, which is thinner the faster the shaking. Amplitudes fall at half
  // the drag over the mass.
  const double drag =
      2.0 * kPi * kAirViscosityPaS +
      2.0 * kPi * outer_diameter_m(s) * std::sqrt(kPi * kAirViscosityPaS * kAirDensityKgM3 * f_hz);
  // Bent wire is warmer where it is pressed, and the heat that crosses it is lost. It needs the time tau
  // (13.56 for a round rod: Zener), and most is lost at omega tau = 1: at 10 Hz in the thickest core (1.6
  // mm) and 42 Hz in the thinnest wire (0.79 mm). Every partial lies above that, where the loss per cycle
  // falls as 1 / f.
  const double tau = s.core_diameter_m * s.core_diameter_m / (13.56 * kSteelHeatDiffusivityM2PerS);
  const double strength = s.youngs_pa * kSteelExpansionPerK * kSteelExpansionPerK * kRoomK /
                          (s.density_kg_m3 * kSteelHeatJPerKgK);
  const double heat = strength * w * tau / (1.0 + w * tau * (w * tau));
  // The tension has the rest of the stiffness, and with it the winding's turns rub.
  const double winding = s.winding_mass_kg_m > 0.0 ? s.loss_winding * (1.0 - share) : 0.0;
  return drag / (2.0 * string_mu(s)) +
         0.5 * w * (share * (s.loss_bending + heat) + 1.0 / s.loss_q + winding) + ends;
}

/// sigma_n by the formula, for a partial n whose frequency is f_hz: the two fitted numbers as one
/// multiply-add (b2 omega) omega + b1, or the loss law with s_n = B n^2 / (1 + B n^2).
double formula_decay(const StringPhysics& s, int n, double f_hz) noexcept {
  const double w = 2.0 * kPi * f_hz;
  if (!s.loss_law) return fmadd(s.b2 * w, w, s.b1);
  const double bn = string_inharmonicity(s) * n * n;
  // What holds the ends takes power as a bridge does, with the conductance omega e of a lossy spring.
  const double ends = w * s.loss_ends_m_n * (s.tension_n / s.length_m) * (1.0 + bn);
  return physical_decay(s, f_hz, bn / (1.0 + bn), ends);
}

// -- The rod: its parts, its waves, its bare ends -----------------------------------------------------------

/// What lies on a stretch of a rod, alike all along it.
struct Part {
  double mu = 0.0;       ///< mass per length [kg/m]
  double turning = 0.0;  ///< I_r, what its slices are heavy to turn, per length [kg m]
  double bending = 0.0;  ///< EI [N m^2]
};

/// A string as a rod: a wound part between two bare ends, tension and shear stiffness the same throughout.
struct Rod {
  double near_m = 0.0;     ///< a_1, the bare end at x = 0
  double wound_m = 0.0;    ///< L - a_1 - a_2
  double bridge_m = 0.0;   ///< a_2, the bare end at x = L
  double tension_n = 0.0;  ///< T
  double shear_n = 0.0;    ///< kGA
  Part bare;               ///< the core
  Part wound;              ///< the core and its winding, or on a string without one the core again
};

/// The rod that the inputs describe.
Rod rod_of(const StringPhysics& s) noexcept {
  const double d = s.core_diameter_m;
  const double area = 0.25 * kPi * d * d;
  Rod r;
  r.near_m = s.bare_near_m;
  r.wound_m = s.length_m - s.bare_near_m - s.bare_bridge_m;
  r.bridge_m = s.bare_bridge_m;
  r.tension_n = s.tension_n;
  // A force across a round section shears it as if nine tenths of it carried the force evenly.
  r.shear_n = 0.9 * s.shear_pa * area;
  // d^2 / 16 is the mean square distance of a round section from its diameter, which it bends and turns
  // about.
  const double square = d * d / 16.0;
  r.bare = {s.density_kg_m3 * area, s.density_kg_m3 * area * square, s.youngs_pa * area * square};
  // Of the copper, half its mean square distance from the string's axis: the other half lies along the
  // diameter. R^2 is the ring's that the wire's centre runs on, 3 w^2 / 16 the wire's own thickness.
  const double wire = 0.5 * (outer_diameter_m(s) - d);
  const double ring = 0.5 * (d + wire);
  r.wound = {string_mu(s),
             r.bare.turning + s.winding_mass_kg_m * (0.5 * ring * ring + 3.0 * wire * wire / 32.0),
             r.bare.bending * (1.0 + s.winding_stiffens)};
  return r;
}

/// The waves of a part at one frequency: sin(k s) that travels and exp(-e s) that dies away, and by how much
/// its slices turn with them, theta = g cos(k s) and -h exp(-e s).
struct Waves {
  double k = 0.0;  ///< [rad/m]
  double e = 0.0;  ///< [1/m]
  double g = 0.0;  ///< [1/m]
  double h = 0.0;  ///< [1/m]
};

/// The two roots of the overview's quadratic a x^2 + b x - c = 0 with a, c > 0, k^2 and -e^2.
Waves waves(const Rod& r, const Part& p, double w) noexcept {
  const double w2 = w * w;
  const double both = r.tension_n + r.shear_n;  // T + kGA
  const double a = both * p.bending;
  const double b = r.shear_n * r.tension_n - w2 * (both * p.turning + p.mu * p.bending);
  const double c = w2 * p.mu * (r.shear_n - w2 * p.turning);
  // Their product is -c / a. The larger one is a sum, the smaller follows from it, so that none is the
  // difference of two near numbers. b is positive up to some kHz (tension leads there) and negative above.
  const double sum = 0.5 * (std::fabs(b) + std::sqrt(b * b + 4.0 * a * c));
  const double larger = sum / a;
  const double smaller = c / sum;
  const double k = std::sqrt(b >= 0.0 ? smaller : larger);
  const double e = std::sqrt(b >= 0.0 ? larger : smaller);
  return {k, e, (both * k * k - p.mu * w2) / (r.shear_n * k), (both * e * e + p.mu * w2) / (r.shear_n * e)};
}

/// One end of the rod at one frequency, for a wave of amplitude 1 on the wound part.
struct End {
  double bare_m = 0.0;   ///< a, how much of it is bare
  double phase = 0.0;    ///< phi, the wound part's phase at the joint
  double sine = 0.0;     ///< A, how much of sin(k_c s) there is on the bare end
  double sinh = 0.0;     ///< b, and of sinh(e_c s) / cosh(e_c a)
  double dying = 0.0;    ///< c, and of exp(-e (s - a)) on the wound part
  double pull_kg = 0.0;  ///< the force on the pin, over omega^2
};

/// Solve an end of which `a` metres are bare, with the waves of the core and of the wound part.
///
/// y and theta even across the joint give the wound part's wave, R sin(phi) and R cos(phi); that wave put
/// into the even moment and the even force leaves two equations for b and c, with A = 1:
///
///   S (gk - q g_c k_c) + b H (gk + q h_c e_c) = c (gk + he)
///   C (mu g_c / (kg) - mu_c / k_c) + b (mu h_c / (kg) + mu_c / e_c) = -c (mu h / (kg) + mu / e)
///
/// S, C = sin, cos of k_c a, H = tanh(e_c a), q = the core's EI over the wound part's. (The force across a
/// part is the integral of mu omega^2 y: mu omega^2 cos(k s) / k and mu omega^2 exp(-e s) / e.) Then all is
/// divided by R.
End bare_end(const Rod& r, double a, const Waves& core, const Waves& wound) noexcept {
  End end;
  end.bare_m = a;
  const double mu = r.wound.mu;
  if (!(a > 0.0)) {  // wound up to the pin, where the wave starts: phase 0, nothing dies away
    end.pull_kg = mu / wound.k;
    return end;
  }
  const double S = std::sin(core.k * a);
  const double C = std::cos(core.k * a);
  const double H = std::tanh(core.e * a);
  const double q = r.bare.bending / r.wound.bending;
  const double gk = wound.g * wound.k;
  const double moment_s = S * (gk - q * core.g * core.k);
  const double moment_b = H * (gk + q * core.h * core.e);
  const double moment_c = gk + wound.h * wound.e;
  const double force_s = C * (mu * core.g / gk - r.bare.mu / core.k);
  const double force_b = mu * core.h / gk + r.bare.mu / core.e;
  const double force_c = -(mu * wound.h / gk + mu / wound.e);
  const double b = (moment_s * force_c - force_s * moment_c) / (force_b * moment_c - moment_b * force_c);
  const double c = (moment_s + b * moment_b) / moment_c;
  const double across = S + b * H - c;                                     // R sin(phi)
  const double along = (core.g * C + b * core.h + c * wound.h) / wound.g;  // R cos(phi)
  const double R = std::hypot(across, along);
  // The phase is the bare end's own k_c a, a little shifted: of all the angles that atan2 could mean, the one
  // nearest to it.
  const double angle = std::atan2(across, along);
  end.phase = angle + 2.0 * kPi * std::round((core.k * a - angle) / (2.0 * kPi));
  end.sine = 1.0 / R;
  end.sinh = b / R;
  end.dying = c / R;
  end.pull_kg = r.bare.mu * (1.0 / core.k - b / (core.e * std::cosh(core.e * a))) / R;
  return end;
}

/// The rod swinging at one frequency with both ends held. It is a partial where the phase is n pi.
struct Motion {
  Waves core, wound;   ///< the waves of its parts
  End near, bridge;    ///< its ends
  double phase = 0.0;  ///< k (L - a_1 - a_2) + phi_1 + phi_2
};

/// The rod at the angular frequency w [rad/s].
Motion motion(const Rod& r, double w) noexcept {
  Motion m;
  m.core = waves(r, r.bare, w);
  m.wound = waves(r, r.wound, w);
  m.near = bare_end(r, r.near_m, m.core, m.wound);
  m.bridge = r.bridge_m == r.near_m ? m.near : bare_end(r, r.bridge_m, m.core, m.wound);
  m.phase = m.wound.k * r.wound_m + m.near.phase + m.bridge.phase;
  return m;
}

// -- The rod: a partial and a tension -----------------------------------------------------------------------

/// How near a secant step must have come for its result to be taken: the step after it would be shorter by
/// far more than this again, below rounding.
constexpr double kLastStep = 1e-11;
/// More steps than any root needs: some 6 for a piano's strings.
constexpr int kMaxSteps = 100;

/// omega_n [rad/s], where the rod's phase is n pi: the secant through the last two points, kept between a
/// frequency that is too low and one that is too high. NaN if there is none.
double rod_omega(const Rod& r, int n) noexcept {
  const double target = n * kPi;
  // From here on the slices turn too fast for the shear to lead them, and a second pair of waves travels.
  double high = std::sqrt(r.shear_n / r.wound.turning);
  double low = 0.0;
  // The first point is rest, where no phase has gathered; the second the thin stiff string's partial, wound
  // from pin to pin.
  double w0 = 0.0;
  double f0 = -target;
  const double k = target / (r.near_m + r.wound_m + r.bridge_m);
  double w1 = k * std::sqrt((r.tension_n + r.wound.bending * k * k) / r.wound.mu);
  if (!(w1 < high)) w1 = 0.5 * high;
  for (int i = 0; i < kMaxSteps; ++i) {
    const double f1 = motion(r, w1).phase - target;
    (f1 < 0.0 ? low : high) = w1;
    const double step = f1 * (w1 - w0) / (f1 - f0);
    if (std::fabs(step) <= kLastStep * w1) return w1 - step;
    w0 = w1;
    f0 = f1;
    w1 -= step;
    if (!(w1 > low && w1 < high)) w1 = 0.5 * (low + high);  // also for a step that is no number
  }
  return std::numeric_limits<double>::quiet_NaN();
}

/// The tension [N] at which the rod's partial n is f_hz: the same phase, solved for T at a given frequency.
/// `thin_n` is the formula's tension, to start from. NaN if none is found.
double rod_tension(Rod r, int n, double f_hz, double thin_n) noexcept {
  const double target = n * kPi;
  const double w = 2.0 * kPi * f_hz;
  const auto too_far = [&](double tension_n) {
    r.tension_n = tension_n;
    return motion(r, w).phase - target;
  };
  double t0 = thin_n;
  double f0 = too_far(t0);
  // k goes nearly as 1 / sqrt(T), so the phase's square does the first step.
  double t1 = t0 * (1.0 + f0 / target) * (1.0 + f0 / target);
  for (int i = 0; i < kMaxSteps; ++i) {
    const double f1 = too_far(t1);
    if (f1 == 0.0 || f1 == f0) return t1;
    const double step = f1 * (t1 - t0) / (f1 - f0);
    if (std::fabs(step) <= kLastStep * t1) return t1 - step;
    t0 = t1;
    f0 = f1;
    t1 -= step;
    if (!(t1 > 0.0)) t1 = 0.5 * t0;
  }
  return std::numeric_limits<double>::quiet_NaN();
}

/// Two integrals over a rod's partial whose amplitude is 1 on the wound part.
struct Integrals {
  double mass_kg = 0.0;        ///< of mu y^2 + I_r theta^2: its modal mass
  double stretch_per_m = 0.0;  ///< of y'^2: kappa_n, how much longer the swinging string is
};

/// Add what one end of the rod has of both: its bare part, and the dying wave next to it on the wound part.
void add_end(const Rod& r, const Motion& m, const End& end, Integrals& sum) noexcept {
  // 1. The dying wave c exp(-e u) by itself and against the travelling one, sin(k u + phi), u from the joint
  //    on. Both integrals run to infinity: at the other joint nothing is left of it.
  const auto& [k, e, g, h] = m.wound;
  const double c = end.dying;
  const double alone = c * c / (2.0 * e);
  const double with_sin = c * (k * std::cos(end.phase) + e * std::sin(end.phase)) / (k * k + e * e);
  const double with_cos = c * (e * std::cos(end.phase) - k * std::sin(end.phase)) / (k * k + e * e);
  sum.mass_kg +=
      r.wound.mu * (2.0 * with_sin + alone) + r.wound.turning * (h * h * alone - 2.0 * g * h * with_cos);
  sum.stretch_per_m += e * e * alone - 2.0 * k * e * with_cos;
  // 2. The bare part, y = A sin(k_c s) + b sinh(e_c s) / cosh(e_c a). y' and theta are the same two waves as
  //    cos and cosh, with k_c and e_c, or g_c and h_c, before them. A name like sin_sinh is the integral of
  //    that product over the bare part, sinh and cosh always over cosh(e_c a).
  const double a = end.bare_m;
  if (!(a > 0.0)) return;
  const double S = std::sin(m.core.k * a);
  const double C = std::cos(m.core.k * a);
  const double H = std::tanh(m.core.e * a);
  const double part = 0.5 * a / (std::cosh(m.core.e * a) * std::cosh(m.core.e * a));
  const double both = m.core.k * m.core.k + m.core.e * m.core.e;
  const double sin_sin = 0.5 * a - 0.5 * S * C / m.core.k;
  const double cos_cos = 0.5 * a + 0.5 * S * C / m.core.k;
  const double sin_sinh = (m.core.e * S - m.core.k * H * C) / both;
  const double cos_cosh = (m.core.e * H * C + m.core.k * S) / both;
  const double sinh_sinh = 0.5 * H / m.core.e - part;
  const double cosh_cosh = 0.5 * H / m.core.e + part;
  // The integral of (travels cos(k_c s) + dies cosh(e_c s) / cosh(e_c a))^2.
  const auto squared = [&](double travels, double dies) {
    return travels * travels * cos_cos + 2.0 * travels * dies * cos_cosh + dies * dies * cosh_cosh;
  };
  const double A = end.sine;
  const double b = end.sinh;
  sum.mass_kg += r.bare.mu * (A * A * sin_sin + 2.0 * A * b * sin_sinh + b * b * sinh_sinh) +
                 r.bare.turning * squared(m.core.g * A, m.core.h * b);
  sum.stretch_per_m += squared(m.core.k * A, m.core.e * b);
}

/// Partial n of a rod (string_modes.hpp says what each number is).
StringPartial rod_partial(const StringPhysics& s, int n) noexcept {
  const Rod r = rod_of(s);
  const double w = rod_omega(r, n);
  const Motion m = motion(r, w);
  // 1. The travelling wave over the wound part, sin(k u + phi_1): half its length, and what the two ends are
  //    short of whole half waves.
  const double k = m.wound.k;
  const double half = 0.5 * r.wound_m;
  const double rest = 0.25 * (std::sin(2.0 * m.near.phase) + std::sin(2.0 * m.bridge.phase)) / k;
  Integrals sum;
  sum.mass_kg = r.wound.mu * (half + rest) + r.wound.turning * m.wound.g * m.wound.g * (half - rest);
  sum.stretch_per_m = k * k * (half - rest);
  // 2. What the ends add.
  add_end(r, m, m.near, sum);
  add_end(r, m, m.bridge, sum);

  StringPartial p;
  p.freq_hz = w / (2.0 * kPi);
  p.mass_kg = sum.mass_kg;
  // 3. It reaches the bridge's end with the sign of a string of n half waves.
  p.boundary_kg = n % 2 == 1 ? m.bridge.pull_kg : -m.bridge.pull_kg;
  p.wave = k * s.length_m;
  p.phase = m.near.phase - k * r.near_m;
  // 4. The loss. T kappa_n is the tension's share of the stiffness m_n omega_n^2. Either end has half of e,
  //    so a pull of amplitude F loses the power F^2 omega e / 4 there. The partial's energy is m_n omega_n^2
  //    / 2, and it falls at 2 sigma_n.
  if (s.loss_law) {
    const double share = 1.0 - s.tension_n * sum.stretch_per_m / (sum.mass_kg * w * w);
    const double pulls = m.near.pull_kg * m.near.pull_kg + m.bridge.pull_kg * m.bridge.pull_kg;
    p.decay_per_s =
        physical_decay(s, p.freq_hz, share, w * w * w * s.loss_ends_m_n * pulls / (4.0 * sum.mass_kg));
  } else {
    p.decay_per_s = fmadd(s.b2 * w, w, s.b1);
  }
  return p;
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

/// The formula's: a string that is alike from pin to pin swings in n half waves of amplitude 1, whose mass is
/// half the string's and whose pull on the end is the integral of mu sin(n pi x) x.
StringPartial string_partial(const StringPhysics& s, int n) noexcept {
  if (s.rod) return rod_partial(s, n);
  const double mu = string_mu(s);
  const double sign = n % 2 == 1 ? 1.0 : -1.0;  // odd partials pull the way they bulge, even ones back
  StringPartial p;
  p.freq_hz = string_mode_freq(s, n);
  p.decay_per_s = formula_decay(s, n, p.freq_hz);
  p.mass_kg = 0.5 * mu * s.length_m;
  p.boundary_kg = mu * s.length_m * sign / (n * kPi);
  p.wave = n * kPi;
  return p;
}

/// f_n = n f0 sqrt(1 + B n^2) [Hz], n >= 1; 1 + B n^2 as one multiply-add (B n) n + 1. Or the rod's root.
double string_mode_freq(const StringPhysics& s, int n) noexcept {
  if (s.rod) return rod_omega(rod_of(s), n) / (2.0 * kPi);
  const double B = string_inharmonicity(s);
  const double nn = static_cast<double>(n);
  return nn * string_f0(s) * std::sqrt(fmadd(B * nn, nn, 1.0));
}

/// sigma_n [1/s]: formula_decay's, or the rod's, which needs the whole partial.
double string_mode_decay(const StringPhysics& s, int n) noexcept {
  return s.rod ? rod_partial(s, n).decay_per_s : formula_decay(s, n, string_mode_freq(s, n));
}

/// mu L / 3 [kg]; of a rod the three parts one after the other, mu (x / L)^2 and I_r / L^2 (all its slices
/// turn by 1 / L when the bridge moves by 1).
double string_end_mass_kg(const StringPhysics& s) noexcept {
  const double L = s.length_m;
  if (!s.rod) return string_mu(s) * L / 3.0;
  const Rod r = rod_of(s);
  const double cube_1 = r.near_m * r.near_m * r.near_m;
  const double to_joint = L - r.bridge_m;
  const double cube_2 = to_joint * to_joint * to_joint;
  const double moves = r.bare.mu * (cube_1 + (L * L * L - cube_2)) + r.wound.mu * (cube_2 - cube_1);
  const double turns = r.wound.turning * r.wound_m + r.bare.turning * (r.near_m + r.bridge_m);
  return (moves / 3.0 + turns) / (L * L);
}

/// The n >= 1 with f_n < min(max_freq_hz, 0.45 fs), at most max_modes. f_n rises with n (B >= 0), so the kept
/// modes are 1 .. count: counted up from n = 1 while the next partial is below the limit, up to max_modes + 1
/// evaluations of the formula; for a rod, whose roots cost more, found by halving.
int string_mode_count(const StringPhysics& s, double fs) noexcept {
  // A rate that is not finite and positive keeps no mode (written !(fs > 0), so a NaN fails too).
  if (!(fs > 0.0) || !std::isfinite(fs)) return 0;
  // A NaN max_freq_hz or mode frequency fails the comparison, so it keeps no mode.
  const double limit = std::min(s.max_freq_hz, 0.45 * fs);
  if (s.rod) {
    int count = 0;  // the partials up to this one fit, and those above `most` do not
    for (int most = s.max_modes; count < most;) {
      const int middle = most - (most - count) / 2;
      if (string_mode_freq(s, middle) < limit)
        count = middle;
      else
        most = middle - 1;
    }
    return count;
  }
  int n = 0;
  while (n < s.max_modes && string_mode_freq(s, n + 1) < limit) ++n;
  return n;
}

/// The kept ones and one more.
int string_bank_modes(const StringPhysics& s, double fs) noexcept {
  const int n = string_mode_count(s, fs);
  return n > 0 ? n + 1 : 0;
}

/// The sum that CBString::prepare() makes, without its bank and without the added partial, which gives way
/// where there is no room for it.
double string_end_share_left(const StringPhysics& s, double bridge_fs) noexcept {
  double taken = 0.0;
  const int kept = string_mode_count(s, bridge_fs);
  for (int n = 1; n <= kept; ++n) {
    const StringPartial p = string_partial(s, n);
    const double pull = p.boundary_kg * bridge_end_level(p.freq_hz, bridge_fs);
    taken += pull * pull / p.mass_kg;
  }
  return 1.0 - taken / string_end_mass_kg(s);
}

/// The series, its terms falling as 1 / n^2 and, where the bending rules, as 1 / n^4. Of a rod the flexible
/// string's closed form: the mean over the felt, twice, of min(x, y) - x y; its bending takes 1 or 2% of that
/// off, and its partials would cost a root each.
double string_give(const StringPhysics& s, double x, double h) noexcept {
  if (s.rod) return (x * (1.0 - x) - h / 3.0) * s.length_m / s.tension_n;
  const double m_n = 0.5 * string_mu(s) * s.length_m;
  double g = 0.0;
  for (int n = 1; n <= 2000; ++n) {
    const double w = span_averaged_weight(n, x, h);
    const double omega = 2.0 * kPi * string_mode_freq(s, n);
    g += w * w / (m_n * omega * omega);
  }
  return g;
}

// -- Tuning helpers: f_1^2 = (T + K) / (mu (2L)^2), solved for T or mu --------------------------------------

/// T = mu c^2 [N], c = 2 L f0 the wave speed that puts the flexible string's fundamental at f0_hz.
double string_tension_for_f0(const StringPhysics& s, double f0_hz) noexcept {
  const double c = 2.0 * s.length_m * f0_hz;
  return string_mu(s) * c * c;
}

/// Partial 1's of the next one, whose divisions and products by 1 leave every bit alone.
double string_tension_for_f1(const StringPhysics& s, double f1_hz) noexcept {
  return string_tension_for_partial(s, 1, f1_hz);
}

/// T = mu (2 L f / n)^2 - K n^2 [N]: the tension of a flexible string whose partial n lies there, less the
/// bending's share, so that T + K n^2 = mu (2 L f / n)^2. The rod's is found from there.
double string_tension_for_partial(const StringPhysics& s, int n, double f_hz) noexcept {
  const auto nn = static_cast<double>(n);
  const double thin_n = string_tension_for_f0(s, f_hz / nn) - string_bending_term_n(s) * nn * nn;
  return s.rod && thin_n > 0.0 ? rod_tension(rod_of(s), n, f_hz, thin_n) : thin_n;
}

/// From the frequencies, for the formula and the rod alike.
double string_partial_cents(const StringPhysics& s, int n) noexcept {
  return 1200.0 * std::log2(string_mode_freq(s, n) / (n * string_mode_freq(s, 1)));
}

/// mu = (T + K) / (2 L f1)^2 [kg/m]: the density that puts the stiff first partial at f1_hz at this
/// tension (a bass string's winding is the difference to the core's mu).
double string_mu_for_f1(const StringPhysics& s, double f1_hz) noexcept {
  const double c = 2.0 * s.length_m * f1_hz;
  return (s.tension_n + string_bending_term_n(s)) / (c * c);
}

/// T' = (T + K) 2^(cents / 600) - K [N], as one multiply-add; every other field is kept, so K is too and
/// B = K / T' follows the tension. A rod has no K: the tension of its moved first partial.
StringPhysics string_detuned(const StringPhysics& s, double cents) noexcept {
  StringPhysics out = s;
  if (cents == 0.0) return out;  // exact identity: no (T + K) - K rounding
  if (s.rod) {
    out.tension_n = string_tension_for_f1(s, string_mode_freq(s, 1) * std::exp2(cents / 1200.0));
    return out;
  }
  const double k = string_bending_term_n(s);
  out.tension_n = fmadd(s.tension_n + k, std::exp2(cents / 600.0), -k);
  return out;
}

// -- How much a wire bears ----------------------------------------------------------------------------------

/// Straight lines through seven rows of the published tables.
double wire_strength_pa(double diameter_m) noexcept {
  /// One row of the tables.
  struct Row {
    double diameter_mm;   ///< the wire's diameter [mm]
    double strength_mpa;  ///< the least that its strength may be [MPa]
  };
  constexpr Row kRows[] = {{0.7, 2300.0}, {0.8, 2250.0}, {0.9, 2200.0}, {1.0, 2150.0},
                           {1.2, 2100.0}, {1.4, 2050.0}, {1.6, 2000.0}};
  constexpr int kLast = static_cast<int>(std::size(kRows)) - 1;
  const double mm = std::clamp(1e3 * diameter_m, kRows[0].diameter_mm, kRows[kLast].diameter_mm);
  int i = 0;
  while (i < kLast - 1 && mm > kRows[i + 1].diameter_mm) ++i;
  const Row& thin = kRows[i];
  const Row& thick = kRows[i + 1];
  const double along = (mm - thin.diameter_mm) / (thick.diameter_mm - thin.diameter_mm);
  return 1e6 * (thin.strength_mpa + along * (thick.strength_mpa - thin.strength_mpa));
}

/// The stress is the tension over the core's cross-section, pi d^2 / 4.
double string_strength_share(const StringPhysics& s) noexcept {
  const double d = s.core_diameter_m;
  return s.tension_n / (0.25 * kPi * d * d) / wire_strength_pa(d);
}

// -- A felt's signs -----------------------------------------------------------------------------------------

namespace {

/// The greedy choice string_modes.hpp describes: G = sum_n w_n u_n - lever with every sign as weigh() gives
/// it, then one free sign after the other. A turn has to bring G down by a thousandth of itself, so rounding
/// cannot keep the loop going, and no partial is turned twice. The string's partials are worked out once, and
/// the free ones among them kept: one in eight or so, near the felt's nodes. Beyond kFree of them the rest
/// stay as they are. weigh(partial, w) gives a partial's weight w and returns whether its sign is free.
template <class Weigh>
SpanSigns choose_signs(const StringPhysics& s, double lever, Weigh&& weigh) noexcept {
  constexpr double kRateHz = 48000.0;
  constexpr int kFree = 128;
  /// A partial whose sign is free, and what its weight adds to G.
  struct Free {
    int n;
    double part;
  };
  Free free[kFree];
  int frees = 0;
  double g = -lever;
  const int modes = string_mode_count(s, kRateHz);
  for (int n = 1; n <= modes; ++n) {
    const StringPartial p = string_partial(s, n);
    const double x = kPi * p.freq_hz / kRateHz;
    // |M_qb,n| / m_n, by the formula 2 / (n pi).
    const double end = s.rod ? std::fabs(p.boundary_kg) / p.mass_kg : 2.0 / (n * kPi);
    const double u = end * x / std::tan(x);
    double w = 0.0;
    const bool any_sign = weigh(p, w);
    const double part = w * (n % 2 == 1 ? u : -u);
    g += part;
    if (frees < kFree && any_sign) free[frees++] = {n, part};
  }
  SpanSigns signs;
  while (signs.count < SpanSigns::kMax) {
    int best = 0;
    double best_g = g;
    for (int i = 0; i < frees; ++i) {
      if (signs.of(free[i].n) < 0.0) continue;
      const double turned = g - 2.0 * free[i].part;
      if (std::fabs(turned) < std::fabs(best_g)) {
        best = free[i].n;
        best_g = turned;
      }
    }
    if (best == 0 || !(std::fabs(best_g) < 0.999 * std::fabs(g))) break;
    signs.partial[signs.count++] = best;
    g = best_g;
  }
  return signs;
}

}  // namespace

/// choose_signs() for the root mean squares over the felt, with the felt's place as the lever. Such a weight
/// has the sign of its average over the felt. The sign is free where that average is less than half of the
/// weight, which happens only where the shape crosses zero under the felt; at a point (h = 0) none is.
SpanSigns span_rms_signs(const StringPhysics& s, double position, double h) noexcept {
  return choose_signs(s, position, [=](const StringPartial& p, double& w) noexcept {
    w = span_rms_weight(p.wave, p.phase, position, h);
    return std::fabs(span_averaged_weight(p.wave, p.phase, position, h)) < 0.5 * std::fabs(w);
  });
}

/// The turning, normalized like the weight: the mean of phi (u - x) over the span less that of the span's own
/// h / sqrt 3, which is sqrt 3 cos(a x + phi) (sin(a h) - a h cos(a h)) / (a h)^2.
SpanSigns span_rest_signs(const StringPhysics& s, double position, double h) noexcept {
  if (!(h > 0.0)) return SpanSigns{};
  return choose_signs(s, h / std::numbers::sqrt3, [=](const StringPartial& p, double& w) noexcept {
    w = span_rest_weight(p.wave, p.phase, position, h);
    const double ah = p.wave * h;
    const double turning = std::numbers::sqrt3 * std::cos(p.wave * position + p.phase) *
                           (std::sin(ah) - ah * std::cos(ah)) / (ah * ah);
    return std::fabs(turning) < 0.5 * std::fabs(w);
  });
}

// -- Validity -----------------------------------------------------------------------------------------------

/// Both bounds are fractions of L, 0 and 1 without bare ends.
bool string_span_wound(const StringPhysics& s, double x, double h) noexcept {
  return x - h > s.bare_near_m / s.length_m && x + h < 1.0 - s.bare_bridge_m / s.length_m;
}

/// Every field finite and in its physical range, as the header lists; mu last, from the fields, since
/// it can be 0 (no core and no winding) or overflow where each field alone is fine. max_freq_hz > 0 is
/// written without isfinite: +inf passes (no cap), NaN fails.
bool string_physics_valid(const StringPhysics& s) noexcept {
  const auto finite_at_least = [](double x, double lo) { return std::isfinite(x) && x >= lo; };
  const auto finite_positive = [](double x) { return std::isfinite(x) && x > 0.0; };
  // What a rod is made of; and what the formula does not know must not be asked of it.
  const bool rod = s.rod ? s.core_diameter_m > 0.0 && s.density_kg_m3 > 0.0 && s.youngs_pa > 0.0 &&
                               finite_positive(s.shear_pa) && finite_at_least(s.winding_stiffens, 0.0) &&
                               finite_at_least(s.bare_near_m, 0.0) && finite_at_least(s.bare_bridge_m, 0.0) &&
                               s.bare_near_m + s.bare_bridge_m < s.length_m
                         : s.winding_stiffens == 0.0 && s.bare_near_m == 0.0 && s.bare_bridge_m == 0.0;
  return finite_positive(s.length_m) && finite_at_least(s.core_diameter_m, 0.0) &&
         finite_at_least(s.density_kg_m3, 0.0) && finite_at_least(s.youngs_pa, 0.0) &&
         finite_positive(s.tension_n) && finite_at_least(s.winding_mass_kg_m, 0.0) &&
         finite_at_least(s.b1, 0.0) && finite_at_least(s.b2, 0.0) && s.max_freq_hz > 0.0 &&
         s.max_modes >= 1 && finite_positive(string_mu(s)) && rod &&
         (!s.loss_law ||
          (s.density_kg_m3 > 0.0 && finite_positive(s.loss_q) && finite_at_least(s.loss_bending, 0.0) &&
           finite_at_least(s.loss_winding, 0.0) && finite_at_least(s.loss_ends_m_n, 0.0)));
}

}  // namespace bdsm
