#pragma once
// Pole-matched bilinear (trapezoidal) mode design. ADR-0001 section 2.
//
// A mode q'' + 2 sigma q' + w^2 q = u/m is advanced with the trapezoidal rule on
// mapped parameters (Sigma, Omega) chosen so the discrete poles sit exactly on the
// targets. The update is kept in a decay-separated delta form (h = T/2):
//
//   v+ = v - c_q (q + h v) - delta v + y0 u,     q+ = q + h (v + v+)
//
// which is the same trapezoidal update with c_v = h c_q + delta. Its determinant is
// exactly 1 - delta = r^2 for any rounding of h and c_q, so the decay depends only on
// delta = 1 - r^2, a small number stored with full relative precision. (With c_v stored
// directly, modes near Nyquist lose their decay in float32: c_v is close to 2 there.)
// Every coefficient is computed in double from eps_i = 1 - z_i, so nothing is formed
// by cancellation near z = 1.

#include "pm/config.hpp"

namespace pm {

/// Discrete coefficients of one mode, in double; banks round them once to their type.
struct ModeCoeffs {
  double c_v = 0.0;        ///< velocity decrement of the plain delta form (= h c_q + delta)
  double c_q = 0.0;        ///< position-to-velocity coupling [1/s]
  double delta = 0.0;      ///< decay coefficient 1 - r^2 = 1 - z1 z2 (dimensionless)
  double y0 = 0.0;         ///< end-of-step velocity change per unit generalized force [m/(N s)]
  double mass = 1.0;       ///< modal mass m [kg]
  double stiffness = 0.0;  ///< mapped stiffness m Omega^2 [N/m] (energy uses this)
  double damping = 0.0;    ///< mapped damping 2 Sigma m [kg/s] (dissipation uses this)
};

/// Resonant mode: damped frequency freq_hz (0 < freq < fs/2), decay rate sigma [1/s] >= 0.
/// T60 = 3 ln(10) / sigma.
Status design_resonant_mode(double freq_hz, double decay_per_s, double mass_kg, double fs,
                            ModeCoeffs& out) noexcept;

/// Mode with two real continuous poles s1, s2 <= 0 [1/s] (overdamped, or s1 = 0 for a
/// free mass with a dashpot).
Status design_real_pole_mode(double s1, double s2, double mass_kg, double fs, ModeCoeffs& out) noexcept;

/// Mode from physical mass, damping and stiffness: matches the continuous poles of
/// m s^2 + c s + k at any damping ratio, with mass_kg as the modal mass. For a fast real
/// pole s_f the mapped damping and stiffness are then c and k scaled by about tanh(x)/x,
/// x = |s_f| / (2 fs), so the poles stay exact but the mobility level does not (ADR-0001
/// 2.3): at 48 kHz the M2 board is 2% too mobile, a 2 g, 2000 kg/s, 2e6 N/m element 10x.
Status design_physical_mode(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs,
                            ModeCoeffs& out) noexcept;

/// Rigid-body mode (z1 = z2 = 1): a free mass, v+ = v + (T/m) u.
Status design_rigid_body(double mass_kg, double fs, ModeCoeffs& out) noexcept;

/// Bilinear design for synthetic, non-modal elements (ADR-0002 5.4, Q6(c)): the trapezoidal
/// rule on m q'' + c q' + k q = u itself, so the target poles are the bilinear images
/// z_i = (1 + s_i T/2) / (1 - s_i T/2) of the roots of m s^2 + c s + k and the update realizes
/// mass_kg, damping_kg_per_s and stiffness_n_per_m exactly (up to rounding); the poles are
/// frequency-warped instead. The discrete mobility at f is then the continuous one at the warped
/// frequency (2/T) tan(pi f T) (discrete_mobility). In closed form, with D = m + c T/2 + k T^2/4:
///   delta = c T / D,  c_q = k T / D,  y0 = T / D,
/// each from positive terms, so delta is exactly 0 for c = 0 (a lossless element). Board,
/// string and case modes keep pole matching (design_resonant_mode, design_physical_mode).
/// invalid_argument unless mass > 0 and damping, stiffness >= 0, all finite, and fs > 0.
Status design_bilinear_mode(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs,
                            ModeCoeffs& out) noexcept;

/// The physical mass, damping and stiffness a delta-form update realizes, read back from its
/// coefficients (c_q, delta, y0) alone: the trapezoidal rule on m s^2 + c s + k with
///   D = T / y0,  k = c_q / y0,  m = D (2 - c_q T/2 - delta) / 2,  c = (2/T)(D - m - k T^2/4).
/// For a bilinear design these are its targets; for pole matching they show its level error
/// (ADR-0002 5.4: 0.50-0.93 of R for the warped high-band element).
struct PhysicalMode {
  double mass = 0.0;       ///< [kg]
  double damping = 0.0;    ///< [kg/s]
  double stiffness = 0.0;  ///< [N/m]
};
PhysicalMode realized_physical_mode(const ModeCoeffs& c, double fs) noexcept;

/// Discrete mobility of a delta-form update at frequency f: the step-mean velocity
/// (v_n + v_{n+1}) / 2 per unit effort held over the step, at z = exp(i 2 pi f T),
///   Y_d(z) = y0 (z + 1)(z - 1) / (2 [(z - 1)(z - 1 + c_q T/2 + delta) + c_q (T/2)(z + 1)]),
/// computed from the coefficients alone (the power-conjugate pair of the Cluster's ports).
/// For any update it equals the continuous mobility of realized_physical_mode at the warped
/// frequency (2/T) tan(pi f T). f in (0, fs/2).
struct Mobility {
  double re = 0.0;  ///< [m/(N s)]
  double im = 0.0;
};
Mobility discrete_mobility(const ModeCoeffs& c, double fs, double freq_hz) noexcept;

/// Discrete poles of the delta-form update with these coefficients (for tests):
/// the roots of z^2 + a1 z + a2.
struct PolePair {
  double a1 = 0.0;
  double a2 = 0.0;
};
PolePair discrete_poly(const ModeCoeffs& c, double fs) noexcept;

/// T60 in seconds for a decay rate sigma [1/s].
constexpr double t60_from_decay(double decay_per_s) noexcept { return 6.907755278982137 / decay_per_s; }
constexpr double decay_from_t60(double t60_s) noexcept { return 6.907755278982137 / t60_s; }

}  // namespace pm
