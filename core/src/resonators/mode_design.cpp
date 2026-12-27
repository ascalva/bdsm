// -- Resonators / Mode design (implementation): pole matching, the bilinear design, the readings back -------
// OBJECT:    the arithmetic of mode_design.hpp: the pole-matched coefficients from the targets' eps sums
//            (from_eps_sums, and from_eps_sums_static for a quasistatic mode), each design's targets, the
//            bilinear closed form, and the readings back (the realized mass, damping and stiffness; the
//            discrete mobility; the polynomial).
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
// The model and every symbol are mode_design.hpp's overview (h = T/2, eps_i = 1 - z_i, s = eps1 + eps2,
// p = eps1 eps2, d4 = (1 + z1)(1 + z2) = 4 - 2s + p, Delta = 4 / d4). Each definition below says how it
// forms its coefficients, and why where the form matters. Plan time and control rate.

#include "bdsm/resonators/mode_design.hpp"

#include <cmath>
#include <complex>
#include <numbers>

#include "bdsm/fp.hpp"

namespace bdsm {
namespace {

constexpr double kPi = std::numbers::pi;  // pi in double

// -- The pole-matched coefficients from the eps sums --------------------------------------------------------

// From s = eps1 + eps2 and p = eps1 * eps2 (eps_i = 1 - z_i). ADR-0001 section 2.2.
//
/// The coefficients that put the update's poles on z_i = 1 - eps_i, given s, p, the mass [kg] and the
/// step T [s]: Delta = 4 / d4, c_v = s - p/2, c_q = p / T, delta = s - p, y0 = T d4 / (4 m), stiffness =
/// m p Delta / T^2, damping = m (s - p) Delta / T (mode_design.hpp's pole matching). invalid_argument,
/// writing nothing, for a pole at z = -1 (d4 <= 0), a mass that is not positive, or s or p not finite;
/// unstable, after writing, for a design that is not passive; a damping below zero only by rounding is
/// set to 0. Every caller passes s, p from small numbers, so nothing here is formed by cancellation near
/// z = 1.
Status from_eps_sums(double s, double p, double mass, double T, ModeCoeffs& out) noexcept {
  const double d4 = fmadd(-2.0, s, 4.0) + p;  // (1 + z1)(1 + z2) = 4 / Delta
  if (!(d4 > 0.0) || !(mass > 0.0) || !std::isfinite(s) || !std::isfinite(p)) return Status::invalid_argument;
  // Named delta, this is Delta = 1 + T Sigma + (T Omega / 2)^2 = 4 / d4: not out.delta (1 - z1 z2).
  const double delta = 4.0 / d4;
  out.mass = mass;
  out.c_v = fmadd(-0.5, p, s);
  out.c_q = p / T;
  out.delta = s - p;  // 1 - z1 z2
  out.y0 = T * d4 / (4.0 * mass);
  // m Omega^2 with Omega^2 = p Delta / T^2, and 2 Sigma m with 2 Sigma = (s - p) Delta / T.
  out.stiffness = mass * p * delta / (T * T);
  out.damping = mass * (s - p) * delta / T;
  // Passivity: Omega^2 >= 0 and Sigma >= 0 (|z1 z2| <= 1).
  if (out.stiffness < 0.0 || out.damping < -1e-12 * mass / T) return Status::unstable;
  // A damping below zero by no more than rounding (1e-12 m / T) stands for an exact 0.
  if (out.damping < 0.0) out.damping = 0.0;
  return Status::ok;
}

/// The same poles with the mass that makes the mapped stiffness the physical one, k [N/m]: Omega^2 =
/// p Delta / T^2 does not depend on the mass, so m' = k / Omega^2 = k T^2 d4 / (4 p) (mode_design.hpp, "The
/// level is chosen after the poles"). from_eps_sums forms the rest: c_q, delta and c_v do not see the mass,
/// and are the plain design's bits. invalid_argument, writing nothing, where that mass is none: p or k not
/// positive, or a mass that overflows or rounds to 0.
Status from_eps_sums_static(double s, double p, double k, double T, ModeCoeffs& out) noexcept {
  const double d4 = fmadd(-2.0, s, 4.0) + p;
  if (!(p > 0.0) || !(k > 0.0)) return Status::invalid_argument;
  const double mass = k * T * T * d4 / (4.0 * p);
  if (!std::isfinite(mass)) return Status::invalid_argument;
  return from_eps_sums(s, p, mass, T, out);
}

/// The eps sums of a design's target: s = eps1 + eps2 and p = eps1 eps2.
struct EpsSums {
  double s = 0.0;  ///< eps1 + eps2
  double p = 0.0;  ///< eps1 eps2
};

/// Those of the resonant pair z = r e^(+-i theta), r = exp(-sigma T), theta = 2 pi f T, from small numbers:
/// 1 - r = -expm1(-sigma T), to full relative precision (no cancellation) for a slow decay, where
/// 1 - exp(-sigma T) would cancel, and 4 r sin^2(theta/2) = 2 r (1 - cos theta), to full relative
/// precision for a low frequency, where 1 - cos would cancel. Then s = 2 (1 - r) + 4 r sin^2(theta/2)
/// and p = (1 - r)^2 + 4 r sin^2(theta/2), one multiply-add each.
EpsSums resonant_sums(double freq_hz, double decay_per_s, double T) noexcept {
  const double theta = 2.0 * kPi * freq_hz * T;
  const double one_minus_r = -std::expm1(-decay_per_s * T);
  const double r = 1.0 - one_minus_r;
  const double sh = std::sin(0.5 * theta);
  const double four_r_sin2 = 4.0 * r * sh * sh;  // 2 r (1 - cos theta)
  // eps1 + eps2 = 2 - 2 r cos theta and eps1 eps2 = |1 - z|^2 = 1 - 2 r cos theta + r^2, rewritten.
  return {fmadd(2.0, one_minus_r, four_r_sin2), fmadd(one_minus_r, one_minus_r, four_r_sin2)};
}

/// Those of two real poles exp(s_i T), s_i <= 0 [1/s]: eps_i = -expm1(s_i T), to full relative precision (no
/// cancellation) for a slow pole (s_i T near 0).
EpsSums real_sums(double s1, double s2, double T) noexcept {
  const double e1 = -std::expm1(s1 * T);
  const double e2 = -std::expm1(s2 * T);
  return {e1 + e2, e1 * e2};
}

/// What a resonant mode needs of its rate, frequency and decay: fs > 0, 0 < f < fs/2, sigma >= 0, each bound
/// written so that a NaN fails it.
bool resonant_target(double freq_hz, double decay_per_s, double fs) noexcept {
  return fs > 0.0 && freq_hz > 0.0 && freq_hz < 0.5 * fs && decay_per_s >= 0.0;
}

/// The continuous poles of m s^2 + c s + k (m > 0, c and k >= 0): a resonant pair (its damped frequency and
/// decay) where c^2 < 4 m k, else two real ones.
struct PhysicalPoles {
  bool resonant = false;     ///< a pair: the next two; else the two after them
  double freq_hz = 0.0;      ///< the pair's damped frequency [Hz]
  double decay_per_s = 0.0;  ///< its decay rate [1/s]
  double slow = 0.0;         ///< the real pole nearer 0 [1/s]
  double fast = 0.0;         ///< the other [1/s]
};
PhysicalPoles physical_poles(double m, double c, double k) noexcept {
  PhysicalPoles r;
  const double disc = fmadd(c, c, -(4.0 * m * k));  // c^2 - 4 m k
  if (disc < 0.0) {
    const double wd = std::sqrt(-disc) / (2.0 * m);
    r.resonant = true;
    r.freq_hz = wd / (2.0 * kPi);
    r.decay_per_s = c / (2.0 * m);
    return r;
  }
  const double sq = std::sqrt(disc);
  // The slow root (-c + sq) / (2m) cancels when 4 m k << c^2; -2k / (c + sq) is the same root, from a
  // sum. c + sq = 0 only for c = k = 0 (a free mass): both poles 0.
  r.fast = -(c + sq) / (2.0 * m);
  r.slow = (c + sq) > 0.0 ? -2.0 * k / (c + sq) : 0.0;
  return r;
}

}  // namespace

// -- Pole-matched designs -----------------------------------------------------------------------------------

/// The resonant pair (resonant_sums) with the mass given. Refuses, writing nothing, what resonant_target
/// does; from_eps_sums refuses a mass that is not positive.
Status design_resonant_mode(double freq_hz, double decay_per_s, double mass_kg, double fs,
                            ModeCoeffs& out) noexcept {
  if (!resonant_target(freq_hz, decay_per_s, fs)) return Status::invalid_argument;
  const double T = 1.0 / fs;
  const EpsSums e = resonant_sums(freq_hz, decay_per_s, T);
  return from_eps_sums(e.s, e.p, mass_kg, T, out);
}

/// quasistatic: the same pair, and k = m (omega_d^2 + sigma^2), the stiffness of the mode whose damped
/// frequency and decay these are. A mass that is not positive gives no k > 0, and from_eps_sums_static
/// refuses it.
Status design_resonant_mode(double freq_hz, double decay_per_s, double mass_kg, double fs, ModeRole role,
                            ModeCoeffs& out) noexcept {
  if (role == ModeRole::plain) return design_resonant_mode(freq_hz, decay_per_s, mass_kg, fs, out);
  if (role != ModeRole::quasistatic || !resonant_target(freq_hz, decay_per_s, fs))
    return Status::invalid_argument;
  const double T = 1.0 / fs;
  const EpsSums e = resonant_sums(freq_hz, decay_per_s, T);
  const double wd = 2.0 * kPi * freq_hz;
  return from_eps_sums_static(e.s, e.p, mass_kg * fmadd(wd, wd, decay_per_s * decay_per_s), T, out);
}

/// Two real poles (real_sums). Refuses, writing nothing, fs <= 0 or a pole above 0 (a NaN too).
Status design_real_pole_mode(double s1, double s2, double mass_kg, double fs, ModeCoeffs& out) noexcept {
  if (!(fs > 0.0) || !(s1 <= 0.0) || !(s2 <= 0.0)) return Status::invalid_argument;
  const double T = 1.0 / fs;
  const EpsSums e = real_sums(s1, s2, T);
  return from_eps_sums(e.s, e.p, mass_kg, T, out);
}

/// The roots of m s^2 + c s + k (physical_poles), as a resonant mode or as two real poles. Refuses, writing
/// nothing, a mass that is not positive, a negative damping or stiffness, or fs <= 0 (a NaN fails each).
Status design_physical_mode(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs,
                            ModeCoeffs& out) noexcept {
  if (!(mass_kg > 0.0) || !(damping_kg_per_s >= 0.0) || !(stiffness_n_per_m >= 0.0) || !(fs > 0.0))
    return Status::invalid_argument;
  const PhysicalPoles r = physical_poles(mass_kg, damping_kg_per_s, stiffness_n_per_m);
  if (r.resonant) return design_resonant_mode(r.freq_hz, r.decay_per_s, mass_kg, fs, out);
  return design_real_pole_mode(r.slow, r.fast, mass_kg, fs, out);
}

/// quasistatic: the same poles, their eps sums formed as the plain design forms them, and the element's own
/// stiffness at rest. A resonant element is refused where the plain one is (its damped frequency at or above
/// fs/2).
Status design_physical_mode(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs,
                            ModeRole role, ModeCoeffs& out) noexcept {
  if (role == ModeRole::plain || (role == ModeRole::quasistatic && stiffness_n_per_m == 0.0))
    return design_physical_mode(mass_kg, damping_kg_per_s, stiffness_n_per_m, fs, out);
  if (role != ModeRole::quasistatic || !(mass_kg > 0.0) || !(damping_kg_per_s >= 0.0) ||
      !(stiffness_n_per_m > 0.0) || !(fs > 0.0))
    return Status::invalid_argument;
  const PhysicalPoles r = physical_poles(mass_kg, damping_kg_per_s, stiffness_n_per_m);
  if (r.resonant && !resonant_target(r.freq_hz, r.decay_per_s, fs)) return Status::invalid_argument;
  const double T = 1.0 / fs;
  const EpsSums e = r.resonant ? resonant_sums(r.freq_hz, r.decay_per_s, T) : real_sums(r.slow, r.fast, T);
  return from_eps_sums_static(e.s, e.p, stiffness_n_per_m, T, out);
}

/// z1 = z2 = 1: s = p = 0, so c_q = delta = c_v = 0 and y0 = T / m. Refuses fs <= 0 (a NaN too);
/// from_eps_sums refuses a mass that is not positive.
Status design_rigid_body(double mass_kg, double fs, ModeCoeffs& out) noexcept {
  if (!(fs > 0.0)) return Status::invalid_argument;
  return from_eps_sums(0.0, 0.0, mass_kg, 1.0 / fs, out);
}

// -- The bilinear design ------------------------------------------------------------------------------------

/// The trapezoidal rule on m q'' + c q' + k q = u itself (mode_design.hpp, "Why a bilinear design"): with
/// D = m + c T/2 + k T^2/4, delta = c T / D, c_q = k T / D, y0 = T / D, c_v = (T/2) c_q + delta, and the
/// targets stored as the realized stiffness and damping. Refuses, writing nothing, a mass that is not
/// positive, a negative damping or stiffness, a value or fs that is not finite, fs <= 0, and a D that
/// is not positive and finite (an overflow).
Status design_bilinear_mode(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs,
                            ModeCoeffs& out) noexcept {
  const double m = mass_kg;
  const double c = damping_kg_per_s;
  const double k = stiffness_n_per_m;
  if (!(m > 0.0) || !(c >= 0.0) || !(k >= 0.0) || !std::isfinite(m) || !std::isfinite(c) ||
      !std::isfinite(k) || !(fs > 0.0) || !std::isfinite(fs))
    return Status::invalid_argument;
  const double T = 1.0 / fs;
  // D = m + c T/2 + k T^2/4 = m Delta: (1 - s1 T/2)(1 - s2 T/2) times m, all terms >= 0.
  const double D = fmadd(0.25 * k * T, T, fmadd(0.5 * c, T, m));
  if (!(D > 0.0) || !std::isfinite(D)) return Status::invalid_argument;
  // Each coefficient a product and a quotient of non-negative numbers: no cancellation, and c = 0 gives
  // delta = 0 exactly (a lossless element loses nothing).
  out.mass = m;
  out.delta = c * T / D;                         // 1 - z1 z2
  out.c_q = k * T / D;                           // p / T with p = eps1 eps2 = k T^2 / D
  out.c_v = fmadd(0.5 * T, out.c_q, out.delta);  // h c_q + delta
  out.y0 = T / D;
  // The trapezoidal rule realizes the targets themselves (ADR-0002 5.4): energy uses them.
  out.stiffness = k;
  out.damping = c;
  return Status::ok;
}

// -- Reading a design back ----------------------------------------------------------------------------------

/// The trapezoidal rule inverted (mode_design.hpp's PhysicalMode): D = T / y0 = m Delta, k = c_q / y0,
/// m = D (2 - (T/2) c_q - delta) / 2, c = (2/T)(D - m - k T^2/4). No checks: y0 = 0 gives inf or NaN.
PhysicalMode realized_physical_mode(const ModeCoeffs& c, double fs) noexcept {
  const double T = 1.0 / fs;
  const double D = T / c.y0;
  PhysicalMode r;
  r.stiffness = c.c_q / c.y0;
  r.mass = 0.5 * D * (2.0 - fmadd(0.5 * T, c.c_q, c.delta));
  r.damping = (2.0 / T) * (D - r.mass - 0.25 * r.stiffness * T * T);
  return r;
}

/// Y_d(z) = y0 (z + 1)(z - 1) / (2 [(z - 1)(z - 1 + h c_q + delta) + h c_q (z + 1)]) at z = exp(i th),
/// th = 2 pi f T, in complex double (mode_design.hpp's discrete_mobility). The update's z-transform: from
/// q+ - q = h (v + v+) and v+ - v = -c_q q - (h c_q + delta) v + y0 u, V(z) / U(z) is
/// y0 (z - 1) / [...], and the step mean (v + v+) / 2 multiplies it by (z + 1) / 2.
Mobility discrete_mobility(const ModeCoeffs& c, double fs, const UnitCirclePoint& z) noexcept {
  const double T = 1.0 / fs;
  const double h = 0.5 * T;
  const std::complex<double> zm1(z.re_minus_one, z.im);
  const std::complex<double> zp1(z.re_plus_one, z.im);
  const std::complex<double> den = 2.0 * (zm1 * (zm1 + (h * c.c_q + c.delta)) + (h * c.c_q) * zp1);
  const std::complex<double> y = c.y0 * zp1 * zm1 / den;
  return Mobility{y.real(), y.imag()};
}

/// z - 1 = -2 sin^2(th/2) + i sin th and z + 1 = 2 cos^2(th/2) + i sin th: no cancellation near z = 1 or
/// z = -1.
UnitCirclePoint unit_circle_point(double fs, double freq_hz) noexcept {
  const double T = 1.0 / fs;
  const double th = 2.0 * kPi * freq_hz * T;
  const double sh = std::sin(0.5 * th);
  const double ch = std::cos(0.5 * th);
  return {-2.0 * sh * sh, 2.0 * ch * ch, std::sin(th)};
}

/// By way of its point.
Mobility discrete_mobility(const ModeCoeffs& c, double fs, double freq_hz) noexcept {
  return discrete_mobility(c, fs, unit_circle_point(fs, freq_hz));
}

/// The characteristic polynomial of the update matrix A below: a1 = -trace A, a2 = det A, which is
/// 1 - delta in exact arithmetic (computed here as a11 a22 - a12 a21, one multiply-add).
PolePair discrete_poly(const ModeCoeffs& c, double fs) noexcept {
  // [q+; v+] = A [q; v] with v+ = v - c_q (q + h v) - delta v and q+ = q + h (v + v+):
  //   A = [[1 - h c_q, h (2 - h c_q - delta)], [-c_q, 1 - h c_q - delta]],  det A = 1 - delta
  const double h = 0.5 / fs;
  const double hc = h * c.c_q;
  const double a11 = 1.0 - hc;
  const double a12 = h * (2.0 - hc - c.delta);
  const double a21 = -c.c_q;
  const double a22 = 1.0 - hc - c.delta;
  return PolePair{-(a11 + a22), fmadd(a11, a22, -(a12 * a21))};
}

}  // namespace bdsm
