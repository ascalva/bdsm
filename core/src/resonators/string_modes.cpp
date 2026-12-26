// -- Resonators / String modes (implementation): the stiff string's closed forms, and the rod ---------------
// OBJECT:    the functions string_modes.hpp declares: what no string can be (invalid_field), linear
//            density, fundamental, inharmonicity, bending term, partials (by the formula, or a rod's), decay
//            rates, mode count, the tuning helpers, and the signs of a felt's weights.
// INVARIANT: each function is its header's formula as written, its multiply-adds the ones the source
//            names (bdsm::fmadd), so it rounds alike wherever it runs; string_detuned at 0 cents returns
//            the string unchanged, bit for bit; a rod's partial is a root of its equations to 1e-14 or NaN,
//            never the formula's; nothing here allocates.
// ENFORCED:  test: test_string_key.cpp's "stiff-string tuning helpers put the first partial exactly where
//            asked" (f_1 on its target to 1e-13; a detune within 1e-9 cent; 0 cents compared ==) and
//            "string_mode_count keeps no mode when the fundamental does not fit"; test_string_rod.cpp's "a
//            field that no string can have is refused by its name", and its other cases with
//            test_bare_ends.py (the rod); the header's other tests.
// SEE:       string_modes.hpp (the model, the units and each function's contract); fp.hpp (fmadd); ADR-0006's
//            derivations, 12 (the rod with bare ends, checked there against finite elements and transfer
//            matrices).
//
// Overview. A string is a wire of some length, thickness and tension, perhaps with copper wound round it
// (StringPhysics). What the instrument needs of it are its partials: at which pitches it swings, how fast
// each swing dies away, how heavy it is and how hard it pulls at the bridge. This file computes them, from
// top to bottom:
//
//   1. invalid_field names the first number that no string can have;
//   2. string_mu, string_f0, string_inharmonicity and string_bending_term_n are the four numbers of the
//      thin stiff wire, from which its partials follow by a formula;
//   3. formula_decay and physical_decay say how fast a partial dies away, and of what;
//   4. the rod (rod_of to rod_partial): the partials of a wire that is thick, wound, and bare at its ends.
//      They have no formula; each is the root of an equation;
//   5. string_partial gives a partial, by the formula or as the rod's. The functions after it answer one
//      question each: its pitch, its decay, how many are kept, what the string weighs to its bridge, how
//      far it gives way;
//   6. the tuning helpers go backwards, from a pitch to the tension or the weight that makes it;
//   7. span_rms_signs and span_rest_signs choose the signs of the weights under a damper's felt.
//
// The model, its symbols and units are string_modes.hpp's: f_n = n f0 sqrt(1 + B n^2), f0 = sqrt(T/mu) /
// (2L), B = pi^3 E d^4 / (64 T L^2), K = B T, sigma_n = b1 + b2 omega_n^2 (or the law of what the string is
// made of), with T the tension.
//
// When it runs: while an instrument is built, and at control rate; nothing here runs for every sample.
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
// The left side rises with w, from 0, so there is one root (rod_omega finds it). What is left out is the
// dying wave of one joint at the other, 1e-60 and less on a piano. All integrals over the shape (mass,
// stretch) are sums of products of the waves and stand below in closed form.

#include "bdsm/resonators/string_modes.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "bdsm/fp.hpp"

namespace bdsm {
namespace {

// ===========================================================================================================
// Constants and small helpers
// ===========================================================================================================

constexpr double kPi = std::numbers::pi;  ///< pi, to double's precision

/// Finite and above zero; false for a NaN.
bool finite_positive(double x) noexcept { return std::isfinite(x) && x > 0.0; }

/// Finite and not below zero; false for a NaN.
bool finite_not_negative(double x) noexcept { return std::isfinite(x) && x >= 0.0; }

/// The string's outer diameter [m], which the air meets: the core's d; on a wound string d + 2 w, with w the
/// diameter of a round copper wire laid around the core in one close layer. A meter of string then holds 1 /
/// w turns, each pi (d + w) long, so the winding's mass is rho_cu (pi^2 / 4) (d + w) w. That is a quadratic
/// in w, with one root above 0.
double outer_diameter_m(const StringPhysics& s) noexcept {
  if (!(s.winding_mass_kg_m > 0.0)) return s.core_diameter_m;
  const double a = kWindingKgM3 * kPi * kPi / 4.0;  // mass = a w^2 + a d w
  const double ad = a * s.core_diameter_m;
  return s.core_diameter_m + 2.0 * (std::sqrt(ad * ad + 4.0 * a * s.winding_mass_kg_m) - ad) / (2.0 * a);
}

// ===========================================================================================================
// What no string can be
// ===========================================================================================================

/// The first number that the loss law cannot take. The steel must weigh something, since the heat that
/// crosses a bent wire is counted by its mass.
const char* invalid_loss(const StringPhysics& s) noexcept {
  if (!(s.density_kg_m3 > 0.0)) return "density_kg_m3";
  if (!finite_positive(s.loss_q)) return "loss_q";
  if (!finite_not_negative(s.loss_bending)) return "loss_bending";
  if (!finite_not_negative(s.loss_winding)) return "loss_winding";
  if (!finite_not_negative(s.loss_ends_m_n)) return "loss_ends_m_n";
  return nullptr;
}

/// The first number that no rod can have. A rod bends, turns and gives way sideways, so it needs a core with
/// a weight and both of its stiffnesses; and between its two bare ends some of it must be wound.
const char* invalid_rod(const StringPhysics& s) noexcept {
  if (!(s.core_diameter_m > 0.0)) return "core_diameter_m";
  if (!(s.density_kg_m3 > 0.0)) return "density_kg_m3";
  if (!(s.youngs_pa > 0.0)) return "youngs_pa";
  if (!finite_positive(s.shear_pa)) return "shear_pa";
  if (!finite_not_negative(s.winding_stiffens)) return "winding_stiffens";
  if (!finite_not_negative(s.bare_near_m)) return "bare_near_m";
  if (!finite_not_negative(s.bare_bridge_m)) return "bare_bridge_m";
  if (!(s.bare_near_m + s.bare_bridge_m < s.length_m)) return "bare_bridge_m";
  return nullptr;
}

/// The first number that only a rod can have, on a string that is none: the formula would pass over it in
/// silence, so it must not be asked for.
const char* given_to_no_rod(const StringPhysics& s) noexcept {
  if (s.winding_stiffens != 0.0) return "winding_stiffens";
  if (s.bare_near_m != 0.0) return "bare_near_m";
  if (s.bare_bridge_m != 0.0) return "bare_bridge_m";
  return nullptr;
}

}  // namespace

/// One line for each field, in the order of the specification, each written so that a NaN fails it.
const char* invalid_field(const StringPhysics& s) noexcept {
  // 1. The wire, and how it is stretched.
  if (!finite_positive(s.length_m)) return "length_m";
  if (!finite_not_negative(s.core_diameter_m)) return "core_diameter_m";
  if (!finite_not_negative(s.density_kg_m3)) return "density_kg_m3";
  if (!finite_not_negative(s.youngs_pa)) return "youngs_pa";
  if (!finite_positive(s.tension_n)) return "tension_n";
  if (!finite_not_negative(s.winding_mass_kg_m)) return "winding_mass_kg_m";
  // Core and winding may each be missing, but not both, and their weight has to be a number.
  if (!finite_positive(string_mu(s))) return "mu";

  // 2. What it loses.
  if (!finite_not_negative(s.b1)) return "b1";
  if (!finite_not_negative(s.b2)) return "b2";
  if (s.loss_law)
    if (const char* field = invalid_loss(s)) return field;

  // 3. How its partials are found.
  if (const char* field = s.rod ? invalid_rod(s) : given_to_no_rod(s)) return field;

  // 4. How many of them are wanted: up to a frequency, which may be infinite, and at least one.
  if (!(s.max_freq_hz > 0.0)) return "max_freq_hz";
  if (s.max_modes < 1) return "max_modes";
  return nullptr;
}

/// invalid_field() as a yes or no, for callers that need no name.
bool string_physics_valid(const StringPhysics& s) noexcept { return invalid_field(s) == nullptr; }

/// Both bounds are fractions of L, 0 and 1 without bare ends.
bool string_span_wound(const StringPhysics& s, double x, double h) noexcept {
  return x - h > s.bare_near_m / s.length_m && x + h < 1.0 - s.bare_bridge_m / s.length_m;
}

// ===========================================================================================================
// The thin stiff wire: density, fundamental, stiffness
// ===========================================================================================================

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

// ===========================================================================================================
// How fast a partial dies away
// ===========================================================================================================

namespace {

// What the loss law takes from the tables of nature, for a string of steel in a room at 20 C.
constexpr double kAirViscosityPaS = 1.81e-5;            ///< the air's viscosity [Pa s]
constexpr double kAirDensityKgM3 = 1.204;               ///< ... and its density [kg/m^3]
constexpr double kSteelExpansionPerK = 11.5e-6;         ///< how much steel lengthens per kelvin [1/K]
constexpr double kSteelHeatJPerKgK = 470.0;             ///< its heat capacity [J/(kg K)]
constexpr double kSteelHeatDiffusivityM2PerS = 1.2e-5;  ///< how fast heat spreads in it [m^2/s]
constexpr double kRoomK = 293.0;                        ///< 20 C, in kelvin

/// How fast heat crosses a round wire from its pressed to its stretched side: in the time d^2 / (this number
/// times the diffusivity). Zener's, 4 x 1.8412^2 with 1.8412 the first maximum of the Bessel function J_1.
constexpr double kZenerRoundWire = 13.56;

/// What the air takes, as a resistance per length of string, R [N s/m^2]: Stokes's drag on a slim cylinder.
/// Its first part is friction alone; the second belongs to the layer of air that the string shakes along,
/// which is thinner the faster the shaking.
double air_drag(double outer_diameter, double f_hz) noexcept {
  return 2.0 * kPi * kAirViscosityPaS +
         2.0 * kPi * outer_diameter * std::sqrt(kPi * kAirViscosityPaS * kAirDensityKgM3 * f_hz);
}

/// The steel's loss factor by heat, delta_t, at the angular frequency w [rad/s]. Bent wire is warmer where it
/// is pressed, and the heat that crosses to the other side is lost. That takes the time tau, and most is lost
/// where w tau = 1: at 10 Hz in the thickest core (1.6 mm) and 42 Hz in the thinnest wire (0.79 mm). Every
/// partial lies above that, where the loss of one cycle falls as 1 / f.
double heat_loss(const StringPhysics& s, double w) noexcept {
  const double tau = s.core_diameter_m * s.core_diameter_m / (kZenerRoundWire * kSteelHeatDiffusivityM2PerS);
  const double strength = s.youngs_pa * kSteelExpansionPerK * kSteelExpansionPerK * kRoomK /
                          (s.density_kg_m3 * kSteelHeatJPerKgK);
  return strength * w * tau / (1.0 + w * tau * (w * tau));
}

/// The loss law [1/s] (string_modes.hpp's overview) for a partial of frequency f_hz. `share` is the bending's
/// part in its stiffness (s_n), `ends` the law's last term, what holds the string's ends [1/s].
double physical_decay(const StringPhysics& s, double f_hz, double share, double ends) noexcept {
  const double w = 2.0 * kPi * f_hz;
  const double drag = air_drag(outer_diameter_m(s), f_hz);
  const double heat = heat_loss(s, w);
  // The tension has the rest of the stiffness, and with it the winding's turns rub.
  const double winding = s.winding_mass_kg_m > 0.0 ? s.loss_winding * (1.0 - share) : 0.0;
  // Amplitudes fall at half the drag over the mass, and at half the frequency times a loss factor.
  return drag / (2.0 * string_mu(s)) +
         0.5 * w * (share * (s.loss_bending + heat) + 1.0 / s.loss_q + winding) + ends;
}

/// sigma_n by the formula, for a partial n whose frequency is f_hz: the two fitted numbers as one
/// multiply-add (b2 omega) omega + b1, or the loss law with s_n = B n^2 / (1 + B n^2).
double formula_decay(const StringPhysics& s, int n, double f_hz) noexcept {
  const double w = 2.0 * kPi * f_hz;
  if (!s.loss_law) return fmadd(s.b2 * w, w, s.b1);
  const double bn2 = string_inharmonicity(s) * n * n;  // B n^2
  // What holds the ends takes power as a bridge does, with the conductance omega e of a lossy spring.
  const double ends = w * s.loss_ends_m_n * (s.tension_n / s.length_m) * (1.0 + bn2);
  return physical_decay(s, f_hz, bn2 / (1.0 + bn2), ends);
}

// ===========================================================================================================
// The rod: its parts, its waves, its bare ends
// ===========================================================================================================

/// A force across a round section shears it as if nine tenths of it carried the force evenly: a circle's
/// shear coefficient in Timoshenko's equations.
constexpr double kShearCarries = 0.9;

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
  r.shear_n = kShearCarries * s.shear_pa * area;

  // 1. The core. d^2 / 16 is the mean square distance of a round section from its diameter, which it bends
  //    and turns about.
  const double mean_square = d * d / 16.0;
  r.bare = {s.density_kg_m3 * area, s.density_kg_m3 * area * mean_square, s.youngs_pa * area * mean_square};

  // 2. The copper on it. Of its mean square distance from the string's axis one half counts: the other half
  //    lies along the diameter that it turns about. R is the radius of the ring that the wire's centre runs
  //    on, and 3 w^2 / 16 comes from the wire's own thickness w.
  const double wire = 0.5 * (outer_diameter_m(s) - d);  // w
  const double ring = 0.5 * (d + wire);                 // R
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

  // 1. The two equations' coefficients: of the moment and of the force, before 1, b and c.
  const double S = std::sin(core.k * a);
  const double C = std::cos(core.k * a);
  const double H = std::tanh(core.e * a);
  const double q = r.bare.bending / r.wound.bending;
  const double gk = wound.g * wound.k;
  const double moment_1 = S * (gk - q * core.g * core.k);
  const double moment_b = H * (gk + q * core.h * core.e);
  const double moment_c = gk + wound.h * wound.e;
  const double force_1 = C * (mu * core.g / gk - r.bare.mu / core.k);
  const double force_b = mu * core.h / gk + r.bare.mu / core.e;
  const double force_c = -(mu * wound.h / gk + mu / wound.e);

  // 2. Their solution, and the wound part's wave that goes with it.
  const double b = (moment_1 * force_c - force_1 * moment_c) / (force_b * moment_c - moment_b * force_c);
  const double c = (moment_1 + b * moment_b) / moment_c;
  const double across = S + b * H - c;                                     // R sin(phi)
  const double along = (core.g * C + b * core.h + c * wound.h) / wound.g;  // R cos(phi)
  const double R = std::hypot(across, along);

  // 3. The phase is the bare end's own k_c a, a little shifted: of all the angles that atan2 could mean, the
  //    one nearest to it.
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

// ===========================================================================================================
// The rod: the frequency of a partial, the tension of a frequency
// ===========================================================================================================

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
  // from pin to pin. An `error` is how much more phase there is than there should be.
  double w0 = 0.0;
  double error_0 = -target;
  const double k = target / (r.near_m + r.wound_m + r.bridge_m);
  double w1 = k * std::sqrt((r.tension_n + r.wound.bending * k * k) / r.wound.mu);
  if (!(w1 < high)) w1 = 0.5 * high;
  for (int i = 0; i < kMaxSteps; ++i) {
    const double error_1 = motion(r, w1).phase - target;
    (error_1 < 0.0 ? low : high) = w1;
    const double step = error_1 * (w1 - w0) / (error_1 - error_0);
    if (std::fabs(step) <= kLastStep * w1) return w1 - step;
    w0 = w1;
    error_0 = error_1;
    w1 -= step;
    if (!(w1 > low && w1 < high)) w1 = 0.5 * (low + high);  // also for a step that is no number
  }
  return std::numeric_limits<double>::quiet_NaN();
}

/// The tension [N] at which the rod's first partial is f1_hz: the same phase, solved for T at a given
/// frequency. `thin_n` is the formula's tension, to start from. NaN if none is found.
double rod_tension(Rod r, double f1_hz, double thin_n) noexcept {
  const double w = 2.0 * kPi * f1_hz;
  // How much more phase than the first partial's the rod has at this tension: a slack string has too much.
  const auto error_at = [&](double tension_n) {
    r.tension_n = tension_n;
    return motion(r, w).phase - kPi;
  };
  double t0 = thin_n;
  double error_0 = error_at(t0);
  // k goes nearly as 1 / sqrt(T), so the phase's square does the first step.
  double t1 = t0 * (1.0 + error_0 / kPi) * (1.0 + error_0 / kPi);
  for (int i = 0; i < kMaxSteps; ++i) {
    const double error_1 = error_at(t1);
    if (error_1 == 0.0 || error_1 == error_0) return t1;
    const double step = error_1 * (t1 - t0) / (error_1 - error_0);
    if (std::fabs(step) <= kLastStep * t1) return t1 - step;
    t0 = t1;
    error_0 = error_1;
    t1 -= step;
    if (!(t1 > 0.0)) t1 = 0.5 * t0;
  }
  return std::numeric_limits<double>::quiet_NaN();
}

// ===========================================================================================================
// The rod: all that is asked of a partial
// ===========================================================================================================

/// Two integrals over a rod's partial whose amplitude is 1 on the wound part.
struct Integrals {
  double mass_kg = 0.0;        ///< of mu y^2 + I_r theta^2: its modal mass
  double stretch_per_m = 0.0;  ///< of y'^2: kappa_n, how much longer the swinging string is
};

/// Add what the dying wave next to one joint has of both, c exp(-e u) by itself and against the travelling
/// wave, sin(k u + phi), u from the joint on. Both integrals run to infinity: at the other joint nothing is
/// left of it.
void add_dying_wave(const Part& part, const Waves& wave, const End& end, Integrals& sum) noexcept {
  const auto& [k, e, g, h] = wave;
  const double c = end.dying;
  const double alone = c * c / (2.0 * e);
  const double with_sin = c * (k * std::cos(end.phase) + e * std::sin(end.phase)) / (k * k + e * e);
  const double with_cos = c * (e * std::cos(end.phase) - k * std::sin(end.phase)) / (k * k + e * e);
  sum.mass_kg += part.mu * (2.0 * with_sin + alone) + part.turning * (h * h * alone - 2.0 * g * h * with_cos);
  sum.stretch_per_m += e * e * alone - 2.0 * k * e * with_cos;
}

/// Add what a bare end has of both, where y = A sin(k_c s) + b sinh(e_c s) / cosh(e_c a). y' and theta are
/// the same two waves as cos and cosh, with k_c and e_c, or g_c and h_c, before them.
void add_bare_part(const Part& part, const Waves& wave, const End& end, Integrals& sum) noexcept {
  const double a = end.bare_m;
  if (!(a > 0.0)) return;
  // 1. The integrals of two waves' product over the bare part: sin_sinh is that of sin(k_c s) and
  //    sinh(e_c s), and so on, each sinh and cosh over cosh(e_c a).
  const auto& [k, e, g, h] = wave;
  const double S = std::sin(k * a);
  const double C = std::cos(k * a);
  const double H = std::tanh(e * a);
  const double half_over_cosh2 = 0.5 * a / (std::cosh(e * a) * std::cosh(e * a));
  const double both = k * k + e * e;
  const double sin_sin = 0.5 * a - 0.5 * S * C / k;
  const double cos_cos = 0.5 * a + 0.5 * S * C / k;
  const double sin_sinh = (e * S - k * H * C) / both;
  const double cos_cosh = (e * H * C + k * S) / both;
  const double sinh_sinh = 0.5 * H / e - half_over_cosh2;
  const double cosh_cosh = 0.5 * H / e + half_over_cosh2;
  // The integral of (travels cos(k_c s) + dies cosh(e_c s) / cosh(e_c a))^2.
  const auto squared = [&](double travels, double dies) {
    return travels * travels * cos_cos + 2.0 * travels * dies * cos_cosh + dies * dies * cosh_cosh;
  };

  // 2. y^2, theta^2 and y'^2 put together from them.
  const double A = end.sine;
  const double b = end.sinh;
  sum.mass_kg += part.mu * (A * A * sin_sin + 2.0 * A * b * sin_sinh + b * b * sinh_sinh) +
                 part.turning * squared(g * A, h * b);
  sum.stretch_per_m += squared(k * A, e * b);
}

/// Both integrals over the whole rod: the travelling wave between the joints, then at either end the dying
/// wave and the bare part.
Integrals integrals_of(const Rod& r, const Motion& m) noexcept {
  const double k = m.wound.k;
  const double g = m.wound.g;
  // sin^2 over the wound part is half its length, and what the two ends are short of whole half waves; cos^2
  // is the other half less that.
  const double half = 0.5 * r.wound_m;
  const double rest = 0.25 * (std::sin(2.0 * m.near.phase) + std::sin(2.0 * m.bridge.phase)) / k;
  Integrals sum;
  sum.mass_kg = r.wound.mu * (half + rest) + r.wound.turning * g * g * (half - rest);
  sum.stretch_per_m = k * k * (half - rest);
  for (const End* end : {&m.near, &m.bridge}) {
    add_dying_wave(r.wound, m.wound, *end, sum);
    add_bare_part(r.bare, m.core, *end, sum);
  }
  return sum;
}

/// A rod's decay rate [1/s] at its angular frequency w. By the loss law the bending's share of the stiffness
/// m_n omega_n^2 is what the tension's T kappa_n leaves of it. Either end has half of e, so a pull of
/// amplitude F loses the power F^2 omega e / 4 there; the partial's energy is m_n omega_n^2 / 2, and it falls
/// at 2 sigma_n.
double rod_decay(const StringPhysics& s, const Motion& m, const Integrals& whole, double w) noexcept {
  if (!s.loss_law) return fmadd(s.b2 * w, w, s.b1);
  const double share = 1.0 - s.tension_n * whole.stretch_per_m / (whole.mass_kg * w * w);
  const double pulls = m.near.pull_kg * m.near.pull_kg + m.bridge.pull_kg * m.bridge.pull_kg;
  const double ends = w * w * w * s.loss_ends_m_n * pulls / (4.0 * whole.mass_kg);
  return physical_decay(s, w / (2.0 * kPi), share, ends);
}

/// Partial n of a rod (string_modes.hpp says what each number is).
StringPartial rod_partial(const StringPhysics& s, int n) noexcept {
  const Rod r = rod_of(s);
  const double w = rod_omega(r, n);
  const Motion m = motion(r, w);
  const Integrals whole = integrals_of(r, m);

  StringPartial p;
  p.freq_hz = w / (2.0 * kPi);
  p.decay_per_s = rod_decay(s, m, whole, w);
  p.mass_kg = whole.mass_kg;
  // It reaches the bridge's end with the sign of a string of n half waves.
  p.boundary_kg = n % 2 == 1 ? m.bridge.pull_kg : -m.bridge.pull_kg;
  // The travelling wave, sin(k (x - a_1) + phi_1), counted from the pin and in fractions of the string.
  p.wave = m.wound.k * s.length_m;
  p.phase = m.near.phase - m.wound.k * r.near_m;
  return p;
}

}  // namespace

// ===========================================================================================================
// Partials, decay rates, the mode count
// ===========================================================================================================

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
  const double number = static_cast<double>(n);
  return number * string_f0(s) * std::sqrt(fmadd(B * number, number, 1.0));
}

/// sigma_n [1/s]: formula_decay's, or the rod's, which needs the whole partial.
double string_mode_decay(const StringPhysics& s, int n) noexcept {
  return s.rod ? rod_partial(s, n).decay_per_s : formula_decay(s, n, string_mode_freq(s, n));
}

namespace {

/// The highest frequency a kept partial may have, as a share of the sampling rate: up to here a bank keeps
/// pitch and decay to 0.1 cent and 1% (DESIGN.md; the accuracy test T1).
constexpr double kHighestShareOfRate = 0.45;

/// How many partials lie below the limit, counted one by one: the formula costs next to nothing.
int count_upwards(const StringPhysics& s, double limit_hz) noexcept {
  int count = 0;
  while (count < s.max_modes && string_mode_freq(s, count + 1) < limit_hz) ++count;
  return count;
}

/// The same found by halving, for a rod, whose every frequency is a root to find.
int count_by_halving(const StringPhysics& s, double limit_hz) noexcept {
  int count = 0;  // the partials up to this one fit, and those above `most` do not
  for (int most = s.max_modes; count < most;) {
    const int middle = most - (most - count) / 2;
    if (string_mode_freq(s, middle) < limit_hz)
      count = middle;
    else
      most = middle - 1;
  }
  return count;
}

}  // namespace

/// The n >= 1 with f_n < min(max_freq_hz, 0.45 fs), at most max_modes. f_n rises with n, so they are the
/// first ones without a gap.
int string_mode_count(const StringPhysics& s, double fs) noexcept {
  // A rate that is not finite and positive keeps no mode. Neither does a NaN max_freq_hz or mode frequency,
  // which fails the comparison.
  if (!finite_positive(fs)) return 0;
  const double limit_hz = std::min(s.max_freq_hz, kHighestShareOfRate * fs);
  return s.rod ? count_by_halving(s, limit_hz) : count_upwards(s, limit_hz);
}

/// The kept ones and one more.
int string_bank_modes(const StringPhysics& s, double fs) noexcept {
  const int kept = string_mode_count(s, fs);
  return kept > 0 ? kept + 1 : 0;
}

/// mu L / 3 [kg]; of a rod the three parts one after the other, mu (x / L)^2 and I_r / L^2 (all its slices
/// turn by 1 / L when the bridge moves by 1).
double string_end_mass_kg(const StringPhysics& s) noexcept {
  const double L = s.length_m;
  if (!s.rod) return string_mu(s) * L / 3.0;
  const Rod r = rod_of(s);
  // The integral of x^2 up to a joint is its x^3 / 3. The core lies before the first and behind the second,
  // the wound part between them.
  const double second_joint = L - r.bridge_m;
  const double cube_1 = r.near_m * r.near_m * r.near_m;
  const double cube_2 = second_joint * second_joint * second_joint;
  const double moves = r.bare.mu * (cube_1 + (L * L * L - cube_2)) + r.wound.mu * (cube_2 - cube_1);
  const double turns = r.wound.turning * r.wound_m + r.bare.turning * (r.near_m + r.bridge_m);
  return (moves / 3.0 + turns) / (L * L);
}

/// The series, its terms falling as 1 / n^2 and, where the bending rules, as 1 / n^4. Of a rod the flexible
/// string's closed form: the mean over the felt, twice, of min(x, y) - x y; its bending takes 1 or 2% of that
/// off, and its partials would cost a root each.
double string_give(const StringPhysics& s, double x, double h) noexcept {
  // Chosen: all that comes after it is less than 2 / (pi^2 kTerms) of L / T together, a ten-thousandth.
  constexpr int kTerms = 2000;
  if (s.rod) return (x * (1.0 - x) - h / 3.0) * s.length_m / s.tension_n;
  const double mass_kg = 0.5 * string_mu(s) * s.length_m;
  double give = 0.0;
  for (int n = 1; n <= kTerms; ++n) {
    const double weight = span_averaged_weight(n, x, h);
    const double omega = 2.0 * kPi * string_mode_freq(s, n);
    give += weight * weight / (mass_kg * omega * omega);
  }
  return give;
}

// ===========================================================================================================
// Tuning helpers: f_1^2 = (T + K) / (mu (2L)^2), solved for T or mu
// ===========================================================================================================

/// T = mu c^2 [N], c = 2 L f0 the wave speed that puts the flexible string's fundamental at f0_hz.
double string_tension_for_f0(const StringPhysics& s, double f0_hz) noexcept {
  const double c = 2.0 * s.length_m * f0_hz;
  return string_mu(s) * c * c;
}

/// T = mu (2 L f1)^2 - K [N]: the flexible string's tension for f1_hz, less the bending's share, so
/// that T + K = mu (2 L f1)^2. The rod's is found from there.
double string_tension_for_f1(const StringPhysics& s, double f1_hz) noexcept {
  const double thin_n = string_tension_for_f0(s, f1_hz) - string_bending_term_n(s);
  return s.rod && thin_n > 0.0 ? rod_tension(rod_of(s), f1_hz, thin_n) : thin_n;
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
  const double K = string_bending_term_n(s);
  out.tension_n = fmadd(s.tension_n + K, std::exp2(cents / 600.0), -K);
  return out;
}

// ===========================================================================================================
// A felt's signs
// ===========================================================================================================
//
// string_modes.hpp (span_rms_signs) says what the signs are for: of all the partials' signs under a felt some
// may be chosen, and they are chosen so that G, the part of a push that reaches the bridge at once, comes
// nearest to nothing. First push_through adds up G with every sign as the weights have it and notes which are
// free, then turn_free_signs turns one after the other.

namespace {

/// The rate at which the signs are chosen [Hz], whatever rate the string will be stepped at, so that a
/// string's numbers do not depend on it.
constexpr double kSignsRateHz = 48000.0;

/// A partial's sign is free where the one thing that has a sign, its average under the felt or its turning
/// there, is below this share of its weight. Chosen: a half.
constexpr double kFreeBelow = 0.5;

/// A turn has to leave less than this of |G|, or it is not made: a thousandth less, so that rounding cannot
/// keep the search going. Chosen.
constexpr double kWorthTurning = 0.999;

/// A partial's weight at a felt.
struct FeltWeight {
  double weight = 0.0;     ///< with the sign it has by itself
  bool free_sign = false;  ///< whether it may as well have the other
};

/// A partial whose sign is free.
struct FreePartial {
  int n = 0;          ///< its number
  double part = 0.0;  ///< what it adds to G as it stands; turned, it takes as much away
};

/// G with every sign as the weights have it, and the partials that may be turned.
struct PushThrough {
  /// Room for the free ones: one partial in eight or so, those near the felt's nodes. Beyond it the rest stay
  /// as they are.
  static constexpr int kMostFree = 128;

  double g = 0.0;               ///< G = sum_n w_n u_n - lever
  int count = 0;                ///< how many of the next hold
  FreePartial free[kMostFree];  ///< the free partials, from the lowest up
};

/// u_n without its sign: how much of a push on partial n is at the bridge's end within the same sample,
/// |M_qb,n| / m_n x_n / tan x_n with x_n = pi f_n / fs. By the formula |M_qb,n| / m_n is 2 / (n pi).
double share_at_bridge(const StringPhysics& s, const StringPartial& p, int n) noexcept {
  const double x = kPi * p.freq_hz / kSignsRateHz;
  const double pull = s.rod ? std::fabs(p.boundary_kg) / p.mass_kg : 2.0 / (n * kPi);
  return pull * x / std::tan(x);
}

/// Adds up G for a felt whose lever is `lever` and whose weights are weigh(partial). The string's partials
/// are worked out once each, here.
template <class Weigh>
PushThrough push_through(const StringPhysics& s, double lever, const Weigh& weigh) noexcept {
  PushThrough push;
  push.g = -lever;
  const int modes = string_mode_count(s, kSignsRateHz);
  for (int n = 1; n <= modes; ++n) {
    const StringPartial partial = string_partial(s, n);
    const FeltWeight felt = weigh(partial);
    const double u = share_at_bridge(s, partial, n);
    const double part = felt.weight * (n % 2 == 1 ? u : -u);  // the pull on the bridge alternates
    push.g += part;
    if (felt.free_sign && push.count < PushThrough::kMostFree) push.free[push.count++] = {n, part};
  }
  return push;
}

/// Turns the free sign that brings G nearest to zero, then the next, until none helps or kMax are turned.
/// None is turned twice.
SpanSigns turn_free_signs(const PushThrough& push) noexcept {
  SpanSigns signs;
  double g = push.g;
  while (signs.count < SpanSigns::kMax) {
    int best = 0;  // none yet
    double best_g = g;
    for (int i = 0; i < push.count; ++i) {
      const FreePartial& candidate = push.free[i];
      if (signs.of(candidate.n) < 0.0) continue;
      const double turned = g - 2.0 * candidate.part;
      if (std::fabs(turned) < std::fabs(best_g)) {
        best = candidate.n;
        best_g = turned;
      }
    }
    if (best == 0 || !(std::fabs(best_g) < kWorthTurning * std::fabs(g))) break;
    signs.partial[signs.count++] = best;
    g = best_g;
  }
  return signs;
}

}  // namespace

/// Its weights are the root mean squares over the felt, free where the average is small against them, and its
/// lever is the felt's place.
SpanSigns span_rms_signs(const StringPhysics& s, double position, double h) noexcept {
  return turn_free_signs(push_through(s, position, [=](const StringPartial& p) noexcept -> FeltWeight {
    const double weight = span_rms_weight(p.wave, p.phase, position, h);
    const double average = span_averaged_weight(p.wave, p.phase, position, h);
    return {weight, std::fabs(average) < kFreeBelow * std::fabs(weight)};
  }));
}

/// Its weights are what the average leaves, free where the turning is small against them: the mean of
/// phi (u - x) over the span less that of the span's own h / sqrt 3, which is
/// sqrt 3 cos(a x + phi) (sin(a h) - a h cos(a h)) / (a h)^2. A felt without length turns nothing.
SpanSigns span_rest_signs(const StringPhysics& s, double position, double h) noexcept {
  if (!(h > 0.0)) return SpanSigns{};
  const double lever = h / std::numbers::sqrt3;
  return turn_free_signs(push_through(s, lever, [=](const StringPartial& p) noexcept -> FeltWeight {
    const double weight = span_rest_weight(p.wave, p.phase, position, h);
    const double ah = p.wave * h;
    const double turning = std::numbers::sqrt3 * std::cos(p.wave * position + p.phase) *
                           (std::sin(ah) - ah * std::cos(ah)) / (ah * ah);
    return {weight, std::fabs(turning) < kFreeBelow * std::fabs(weight)};
  }));
}

}  // namespace bdsm
