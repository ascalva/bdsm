// -- Resonators / Mode design (implementation): pole matching, the bilinear design, the readings back -------
// OBJECT:    the arithmetic of mode_design.hpp: from a mode's target (a pitch and a decay, two real poles,
//            or a mass, damping and stiffness) to the coefficients of its update, by matching the poles
//            (from_eps_sums, and from_eps_sums_static for a quasistatic mode) or by the bilinear rule
//            (design_bilinear_mode); and back, from the coefficients to what the update does.
// INVARIANT: every coefficient is formed in double from small numbers computed directly (eps_i by
//            expm1, or (1 - r)^2 + 4 r sin^2(theta/2)), so nothing cancels near z = 1; a design's two roles
//            take the same eps sums from the same function, so their poles are the same bits; an invalid
//            target is refused before out is written; nothing here allocates.
// ENFORCED:  test: mode_design.hpp's (test_modal_bank.cpp's "pole matching puts the discrete poles on
//            the targets" and "overdamped, physical and rigid-body modes match their poles";
//            test_high_band.cpp's "the bilinear Kelvin-Voigt element realizes R, k_c and m_c and the
//            warped mobility"; test_mode_roles.cpp).
// SEE:       mode_design.hpp (the update, the formulas, the units and each design's contract); ADR-0001
//            2.2 (pole matching); ADR-0002 5.4 (the bilinear design); ADR-0005 5.2 (the static anchor).
//
// Overview. The model and its symbols are mode_design.hpp's; two letters come back in every formula here:
// T = 1/fs is the time from one sample to the next, and h = T/2. A mode's motion dies away through two
// poles, z1 and z2, the factors by which its two free motions change from sample to sample. A slow mode has
// both close to 1, and what tells it from its neighbours is how far they are from 1. So a pole-matched
// design goes this way:
//
//   1. the request is checked, and a mode that cannot be is refused;
//   2. its poles become the two small numbers s = eps1 + eps2 and p = eps1 eps2, with eps_i = 1 - z_i
//      (resonant_sums for a mode that rings, real_sums for one that only creeps back);
//   3. s, p, the mass and T give the coefficients (from_eps_sums). A quasistatic mode first gets the mass
//      that makes it as stiff as it should be when it is pushed slowly (from_eps_sums_static).
//
// The bilinear design needs no poles: it puts the trapezoidal rule on the mass, the damping and the
// stiffness themselves. The last section goes the other way, from the coefficients to the mass, damping and
// stiffness they stand for, to the mobility at a frequency, and to the poles.
//
// When it runs: while an instrument is built, and at control rate; not for every sample.

#include "bdsm/resonators/mode_design.hpp"

#include <cmath>
#include <complex>
#include <numbers>

#include "bdsm/fp.hpp"

namespace bdsm {
namespace {

// ===========================================================================================================
// Constants, and what a request must be
// ===========================================================================================================

constexpr double kPi = std::numbers::pi;  ///< pi, to double's precision

/// How far below zero a damping may come out and still mean 0, as a part of m / T. Chosen, some thousand
/// times the last digit of a number near 1. A guard: the designs of this file do not come below 0 at all
/// (mode_design.hpp, "Pole-matched designs").
constexpr double kDampingRounding = 1e-12;

/// Finite and above zero; false for a NaN.
bool finite_positive(double x) noexcept { return std::isfinite(x) && x > 0.0; }

/// Finite and not below zero; false for a NaN.
bool finite_not_negative(double x) noexcept { return std::isfinite(x) && x >= 0.0; }

/// Whether a mode can ring at freq_hz and die away at decay_per_s, at this sampling rate: a pitch above 0 and
/// below half the rate, and a decay that does not grow. Each bound is written so that a NaN fails it.
bool resonant_target(double freq_hz, double decay_per_s, double fs) noexcept {
  if (!(fs > 0.0)) return false;
  if (!(freq_hz > 0.0 && freq_hz < 0.5 * fs)) return false;
  return decay_per_s >= 0.0;
}

/// Whether m s^2 + c s + k can be a mode: a mass and a rate above 0, a damping and a stiffness that may be 0
/// but not less. A NaN fails each.
bool physical_target(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs) noexcept {
  if (!(mass_kg > 0.0)) return false;
  if (!(damping_kg_per_s >= 0.0)) return false;
  if (!(stiffness_n_per_m >= 0.0)) return false;
  return fs > 0.0;
}

// ===========================================================================================================
// From the poles to two small numbers
// ===========================================================================================================

/// How far a mode's two poles are from 1, as a sum and a product: eps_i = 1 - z_i. The coefficients need no
/// more than these two (from_eps_sums).
struct EpsSums {
  double s = 0.0;  ///< eps1 + eps2
  double p = 0.0;  ///< eps1 eps2
};

/// Those of a mode that rings: its poles are z = r e^(+-i theta), with r = exp(-sigma T) and
/// theta = 2 pi f T. In plain words s = 2 - 2 r cos(theta) and p = 1 - 2 r cos(theta) + r^2, but written so,
/// a low pitch and a slow decay would leave a small difference of numbers near 1, and few digits of it. Both
/// are therefore put together from two small numbers, each with all its digits:
///
///   1 - r = -expm1(-sigma T)   and   2 r (1 - cos theta) = 4 r sin^2(theta/2),
///   s = 2 (1 - r) + 4 r sin^2(theta/2),   p = (1 - r)^2 + 4 r sin^2(theta/2).
EpsSums resonant_sums(double freq_hz, double decay_per_s, double T) noexcept {
  const double theta = 2.0 * kPi * freq_hz * T;
  const double one_minus_r = -std::expm1(-decay_per_s * T);
  const double r = 1.0 - one_minus_r;
  const double sin_half = std::sin(0.5 * theta);
  const double four_r_sin2 = 4.0 * r * sin_half * sin_half;
  return {fmadd(2.0, one_minus_r, four_r_sin2), fmadd(one_minus_r, one_minus_r, four_r_sin2)};
}

/// Those of a mode that does not ring: its two poles are exp(s1 T) and exp(s2 T), s1 and s2 <= 0 [1/s]. Each
/// eps_i = -expm1(s_i T) keeps all its digits, however slow the pole.
EpsSums real_sums(double s1, double s2, double T) noexcept {
  const double eps1 = -std::expm1(s1 * T);
  const double eps2 = -std::expm1(s2 * T);
  return {eps1 + eps2, eps1 * eps2};
}

// ===========================================================================================================
// From the two numbers to the coefficients
// ===========================================================================================================

/// (1 + z1)(1 + z2) = 4 - 2 s + p, the overview's d4 of mode_design.hpp. It is 4 for a mode so slow that both
/// poles are at 1, and comes to 0 when one of them reaches -1, which is half the sampling rate.
double one_plus_poles(const EpsSums& sums) noexcept { return fmadd(-2.0, sums.s, 4.0) + sums.p; }

/// The coefficients that put the update's poles on z_i = 1 - eps_i (ADR-0001 2.2). With d4 =
/// (1 + z1)(1 + z2) and Delta = 4 / d4:
///
///   c_q = p / T,   delta = s - p,   c_v = s - p/2,   y0 = T d4 / (4 m),
///   stiffness = m p Delta / T^2,   damping = m (s - p) Delta / T.
///
/// invalid_argument, writing nothing, for a pole at z = -1, a mass that is not positive, or sums that are not
/// finite; unstable, after writing, for poles whose motion would grow.
Status from_eps_sums(const EpsSums& sums, double mass_kg, double T, ModeCoeffs& out) noexcept {
  const double s = sums.s;
  const double p = sums.p;
  const double d4 = one_plus_poles(sums);
  if (!(d4 > 0.0)) return Status::invalid_argument;
  if (!(mass_kg > 0.0)) return Status::invalid_argument;
  if (!std::isfinite(s) || !std::isfinite(p)) return Status::invalid_argument;

  // What the trapezoidal rule divides by: Delta = 1 + T Sigma + (T Omega / 2)^2. Not to be taken for
  // out.delta, which is the decay of one step.
  const double rule_denominator = 4.0 / d4;
  out.mass = mass_kg;
  out.c_v = fmadd(-0.5, p, s);
  out.c_q = p / T;
  out.delta = s - p;  // 1 - z1 z2
  out.y0 = T * d4 / (4.0 * mass_kg);
  out.stiffness = mass_kg * p * rule_denominator / (T * T);  // m Omega^2
  out.damping = mass_kg * (s - p) * rule_denominator / T;    // 2 Sigma m

  // A mode may keep its energy or lose it, never gain any: neither the stiffness nor the damping is negative.
  if (out.stiffness < 0.0) return Status::unstable;
  if (out.damping < -kDampingRounding * mass_kg / T) return Status::unstable;
  if (out.damping < 0.0) out.damping = 0.0;  // by rounding only: a mode without loss
  return Status::ok;
}

/// The same poles for a quasistatic mode, whose stiffness k [N/m] at rest must be right. The mass does not
/// move the poles, so it is free to be chosen. The stiffness is m Omega^2 with Omega^2 = p Delta / T^2, so
/// the mass that makes it k is k T^2 d4 / (4 p) (mode_design.hpp, "The level is chosen after the poles").
/// c_q, delta and c_v do not depend on it and keep the plain design's bits. invalid_argument, writing
/// nothing, where there is no such mass: p or k not positive, or a mass that overflows or rounds to 0.
Status from_eps_sums_static(const EpsSums& sums, double k, double T, ModeCoeffs& out) noexcept {
  const double d4 = one_plus_poles(sums);
  if (!(sums.p > 0.0) || !(k > 0.0)) return Status::invalid_argument;
  const double mass_kg = k * T * T * d4 / (4.0 * sums.p);
  if (!std::isfinite(mass_kg)) return Status::invalid_argument;
  return from_eps_sums(sums, mass_kg, T, out);
}

// ===========================================================================================================
// The poles of a mass on a spring with a damper
// ===========================================================================================================

/// The poles of m s^2 + c s + k, before any sampling: either a pair that rings (the first two numbers hold)
/// or two that do not (the last two hold).
struct PhysicalPoles {
  bool resonant = false;     ///< whether it rings: c^2 < 4 m k
  double freq_hz = 0.0;      ///< the pitch it rings at, with its damping [Hz]
  double decay_per_s = 0.0;  ///< the decay of its ringing, c / (2 m) [1/s]
  double slow = 0.0;         ///< the pole nearer to 0, <= 0 [1/s]
  double fast = 0.0;         ///< the other, <= slow [1/s]
};

/// They are the roots of the quadratic, (-c +- sqrt(c^2 - 4 m k)) / (2 m). m > 0, c and k >= 0
/// (physical_target).
PhysicalPoles physical_poles(double m, double c, double k) noexcept {
  PhysicalPoles poles;
  const double discriminant = fmadd(c, c, -(4.0 * m * k));  // c^2 - 4 m k
  if (discriminant < 0.0) {
    const double omega = std::sqrt(-discriminant) / (2.0 * m);  // [rad/s]
    poles.resonant = true;
    poles.freq_hz = omega / (2.0 * kPi);
    poles.decay_per_s = c / (2.0 * m);
    return poles;
  }
  // The slow root as the quadratic formula has it, (-c + root) / (2 m), is a small difference of two large
  // numbers when the spring is weak. -2 k / (c + root) is the same root, from a sum. The sum is 0 only for a
  // free mass (c = k = 0), whose two poles are both 0.
  const double root = std::sqrt(discriminant);
  poles.fast = -(c + root) / (2.0 * m);
  poles.slow = (c + root) > 0.0 ? -2.0 * k / (c + root) : 0.0;
  return poles;
}

}  // namespace

// ===========================================================================================================
// Pole-matched designs
// ===========================================================================================================

/// Checks the target, takes its two sums (resonant_sums) and forms the coefficients, which is also where a
/// mass that is not positive is refused.
Status design_resonant_mode(double freq_hz, double decay_per_s, double mass_kg, double fs,
                            ModeCoeffs& out) noexcept {
  if (!resonant_target(freq_hz, decay_per_s, fs)) return Status::invalid_argument;
  const double T = 1.0 / fs;
  return from_eps_sums(resonant_sums(freq_hz, decay_per_s, T), mass_kg, T, out);
}

/// A quasistatic mode takes the same sums, and the stiffness of the mode that rings so:
/// k = m (omega^2 + sigma^2), omega = 2 pi freq_hz. A mass that is not positive gives no positive k, and
/// from_eps_sums_static refuses it.
Status design_resonant_mode(double freq_hz, double decay_per_s, double mass_kg, double fs, ModeRole role,
                            ModeCoeffs& out) noexcept {
  if (role == ModeRole::plain) return design_resonant_mode(freq_hz, decay_per_s, mass_kg, fs, out);
  if (role != ModeRole::quasistatic) return Status::invalid_argument;  // a byte that is no role
  if (!resonant_target(freq_hz, decay_per_s, fs)) return Status::invalid_argument;
  const double T = 1.0 / fs;
  const double omega = 2.0 * kPi * freq_hz;
  const double stiffness = mass_kg * fmadd(omega, omega, decay_per_s * decay_per_s);
  return from_eps_sums_static(resonant_sums(freq_hz, decay_per_s, T), stiffness, T, out);
}

/// Checks the target, takes its two sums (real_sums) and forms the coefficients. A pole above 0 would grow.
Status design_real_pole_mode(double s1, double s2, double mass_kg, double fs, ModeCoeffs& out) noexcept {
  if (!(fs > 0.0)) return Status::invalid_argument;
  if (!(s1 <= 0.0) || !(s2 <= 0.0)) return Status::invalid_argument;
  const double T = 1.0 / fs;
  return from_eps_sums(real_sums(s1, s2, T), mass_kg, T, out);
}

/// Finds the poles (physical_poles) and hands them to the design they belong to. A mode that rings at or
/// above half the rate is refused there.
Status design_physical_mode(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs,
                            ModeCoeffs& out) noexcept {
  if (!physical_target(mass_kg, damping_kg_per_s, stiffness_n_per_m, fs)) return Status::invalid_argument;
  const PhysicalPoles poles = physical_poles(mass_kg, damping_kg_per_s, stiffness_n_per_m);
  if (poles.resonant) return design_resonant_mode(poles.freq_hz, poles.decay_per_s, mass_kg, fs, out);
  return design_real_pole_mode(poles.slow, poles.fast, mass_kg, fs, out);
}

/// A quasistatic mode takes the same poles and the same sums, and its own stiffness as it stands. One without
/// a spring has nothing to hold it at rest, so that both roles are one design.
Status design_physical_mode(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs,
                            ModeRole role, ModeCoeffs& out) noexcept {
  const bool no_spring = role == ModeRole::quasistatic && stiffness_n_per_m == 0.0;
  if (role == ModeRole::plain || no_spring)
    return design_physical_mode(mass_kg, damping_kg_per_s, stiffness_n_per_m, fs, out);
  if (role != ModeRole::quasistatic) return Status::invalid_argument;  // a byte that is no role
  if (!physical_target(mass_kg, damping_kg_per_s, stiffness_n_per_m, fs)) return Status::invalid_argument;

  const double T = 1.0 / fs;
  const PhysicalPoles poles = physical_poles(mass_kg, damping_kg_per_s, stiffness_n_per_m);
  if (!poles.resonant)
    return from_eps_sums_static(real_sums(poles.slow, poles.fast, T), stiffness_n_per_m, T, out);
  if (!resonant_target(poles.freq_hz, poles.decay_per_s, fs)) return Status::invalid_argument;
  return from_eps_sums_static(resonant_sums(poles.freq_hz, poles.decay_per_s, T), stiffness_n_per_m, T, out);
}

/// Nothing pulls a free mass back and nothing slows it: both poles are 1, both sums 0, and all that is left
/// is y0 = T / m.
Status design_rigid_body(double mass_kg, double fs, ModeCoeffs& out) noexcept {
  if (!(fs > 0.0)) return Status::invalid_argument;
  return from_eps_sums(EpsSums{}, mass_kg, 1.0 / fs, out);
}

// ===========================================================================================================
// The bilinear design
// ===========================================================================================================

/// The trapezoidal rule on m q'' + c q' + k q = u itself (mode_design.hpp, "Why a bilinear design"). With
/// D = m + c T/2 + k T^2/4:
///
///   delta = c T / D,   c_q = k T / D,   y0 = T / D,   c_v = (T/2) c_q + delta.
///
/// Every one is a product and a quotient of numbers that are not negative, so nothing cancels, and an element
/// without damping has a delta of exactly 0: it loses nothing. Refuses, writing nothing, a value that is not
/// finite, a mass or a rate that is not positive, a negative damping or stiffness, and a D that overflows.
Status design_bilinear_mode(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs,
                            ModeCoeffs& out) noexcept {
  if (!finite_positive(mass_kg)) return Status::invalid_argument;
  if (!finite_not_negative(damping_kg_per_s)) return Status::invalid_argument;
  if (!finite_not_negative(stiffness_n_per_m)) return Status::invalid_argument;
  if (!finite_positive(fs)) return Status::invalid_argument;

  const double T = 1.0 / fs;
  const double D = fmadd(0.25 * stiffness_n_per_m * T, T, fmadd(0.5 * damping_kg_per_s, T, mass_kg));
  if (!finite_positive(D)) return Status::invalid_argument;

  out.mass = mass_kg;
  out.delta = damping_kg_per_s * T / D;
  out.c_q = stiffness_n_per_m * T / D;
  out.c_v = fmadd(0.5 * T, out.c_q, out.delta);
  out.y0 = T / D;
  // The rule realizes the targets themselves (ADR-0002 5.4), so the energy is counted with them.
  out.stiffness = stiffness_n_per_m;
  out.damping = damping_kg_per_s;
  return Status::ok;
}

// ===========================================================================================================
// Reading a design back
// ===========================================================================================================

/// The bilinear design backwards: D = T / y0, k = c_q / y0, m = D (2 - (T/2) c_q - delta) / 2 and
/// c = (2/T)(D - m - k T^2/4). Nothing is checked: a y0 of 0 gives inf or NaN.
PhysicalMode realized_physical_mode(const ModeCoeffs& c, double fs) noexcept {
  const double T = 1.0 / fs;
  const double D = T / c.y0;
  PhysicalMode realized;
  realized.stiffness = c.c_q / c.y0;
  realized.mass = 0.5 * D * (2.0 - fmadd(0.5 * T, c.c_q, c.delta));
  realized.damping = (2.0 / T) * (D - realized.mass - 0.25 * realized.stiffness * T * T);
  return realized;
}

/// The update's answer to a steady tone. From q+ - q = h (v + v+) and v+ - v = -c_q q - (h c_q + delta) v +
/// y0 u, the velocity per unit of force is y0 (z - 1) / [(z - 1)(z - 1 + h c_q + delta) + h c_q (z + 1)] at z
/// = e^(i theta), theta = 2 pi f T; the mean over the step, (v + v+) / 2, multiplies it by (z + 1) / 2. That
/// is mode_design.hpp's Y_d, in complex double.
Mobility discrete_mobility(const ModeCoeffs& c, double fs, double freq_hz) noexcept {
  const double T = 1.0 / fs;
  const double h = 0.5 * T;
  const double theta = 2.0 * kPi * freq_hz * T;
  // z - 1 = -2 sin^2(theta/2) + i sin(theta) and z + 1 = 2 cos^2(theta/2) + i sin(theta): each keeps its
  // digits where it is small, z - 1 at a low frequency and z + 1 near half the rate.
  const double sin_half = std::sin(0.5 * theta);
  const double cos_half = std::cos(0.5 * theta);
  const std::complex<double> z_minus_1(-2.0 * sin_half * sin_half, std::sin(theta));
  const std::complex<double> z_plus_1(2.0 * cos_half * cos_half, std::sin(theta));

  const std::complex<double> denominator =
      2.0 * (z_minus_1 * (z_minus_1 + (h * c.c_q + c.delta)) + (h * c.c_q) * z_plus_1);
  const std::complex<double> mobility = c.y0 * z_plus_1 * z_minus_1 / denominator;
  return Mobility{mobility.real(), mobility.imag()};
}

/// One step without a force is [q+; v+] = A [q; v]. From v+ = v - c_q (q + h v) - delta v and
/// q+ = q + h (v + v+):
///
///   A = [[1 - h c_q,  h (2 - h c_q - delta)],  [-c_q,  1 - h c_q - delta]],
///
/// and the polynomial is z^2 - (trace A) z + det A. The determinant is 1 - delta in exact arithmetic; here it
/// is computed from the four entries.
PolePair discrete_poly(const ModeCoeffs& c, double fs) noexcept {
  const double h = 0.5 / fs;
  const double h_c_q = h * c.c_q;
  const double a11 = 1.0 - h_c_q;
  const double a12 = h * (2.0 - h_c_q - c.delta);
  const double a21 = -c.c_q;
  const double a22 = 1.0 - h_c_q - c.delta;
  return PolePair{-(a11 + a22), fmadd(a11, a22, -(a12 * a21))};
}

}  // namespace bdsm
