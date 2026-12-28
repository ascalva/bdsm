#pragma once
// -- Resonators / Mode design: the coefficients of one mode's discrete update, from its target --------------
// OBJECT:    the design of one mode's delta-form trapezoidal update (ModeCoeffs, which a ModalBank
//            stores): pole matching from a resonance, two real poles, a physical mass, damping and
//            stiffness, or a free mass; what the mode's role adds to it, the frequency at which its level
//            is exact (ModeRole); the bilinear design for synthetic elements; and the readings back (the
//            mass, damping and stiffness an update realizes; its discrete mobility; its characteristic
//            polynomial).
// INVARIANT: pole matching puts the update's poles exactly on the targets exp(s T) (frequency and decay
//            exact by construction; in double the polynomial's coefficients within 1e-13); the
//            update's determinant is exactly 1 - delta for any rounding of h and c_q, so a mode's decay
//            rests on delta alone, a small number formed without cancellation near z = 1; a role changes
//            no bit of c_q, delta and c_v, and a quasistatic mode's compliance at rest, y0 / c_q, is the
//            physical 1/k (within 1e-12); with a finite fs and mass, every design that returns ok is
//            passive (y0 > 0, mapped stiffness and damping >= 0); the bilinear design realizes its mass,
//            damping and stiffness exactly (to rounding), and delta = 0 exactly for a lossless element.
// ENFORCED:  test: test_modal_bank.cpp's "pole matching puts the discrete poles on the targets" (a1 and
//            a2 within 1e-13 at 44.1, 48 and 96 kHz, up to 0.499 fs; y0 > 0, damping >= 0), "overdamped,
//            physical and rigid-body modes match their poles", "T1 modal bank accuracy, float" (and ",
//            double": every mode up to 0.45 fs within 0.1 cent and 1% of its T60); test_high_band.cpp's
//            "the bilinear Kelvin-Voigt element realizes R, k_c and m_c and the warped mobility" (within
//            1e-12; delta == 0 for a lossless element; the refusals) and "an element in a bank has the
//            designed discrete mobility, measured in time"; test_mode_roles.cpp (T22: the roles, by
//            mobility); test_string_key.cpp's "the key's board is 2.0-2.2% too mobile to 1 kHz and 0.9% at
//            3 kHz (ADR-0001 2.3)" (pole matching's level error, pinned).
// SEE:       ADR-0001 2.1-2.3 (the update, pole matching, the energy, the level error); ADR-0002 5.4 (the
//            bilinear design); ADR-0005 (levels chosen after the poles, a role per mode); modal_bank.hpp (the
//            update these coefficients drive); mode_design.cpp (the arithmetic).
//
// Pole-matched bilinear (trapezoidal) mode design (ADR-0001 2). A mode q'' + 2 sigma q' + w^2 q = u/m
// is advanced with the trapezoidal rule on mapped parameters (Sigma, Omega), chosen so that the discrete
// poles sit exactly on the targets. The update is kept in a decay-separated delta form (h = T/2):
//
//   v+ = v - c_q (q + h v) - delta v + y0 u,     q+ = q + h (v + v+)
//
// the same trapezoidal update as the plain v+ = v - c_q q - c_v v + y0 u with c_v = h c_q + delta ("Why
// the decay-separated form", below). Here w is omega [rad/s], sigma the decay rate [1/s], m the modal
// mass [kg], u the generalized force [N], T = 1/fs the step [s], and r = exp(-sigma T) a resonant pair's
// pole radius. The trapezoidal rule on (Sigma, Omega) gives the coefficients (ADR-0001 2.1;
// modal_bank.hpp derives the update):
//
//   Delta     = 1 + T Sigma + (T Omega / 2)^2
//   c_q       = T Omega^2 / Delta       [1/s]       the position-to-velocity coupling
//   delta     = 2 T Sigma / Delta                   = 1 - z1 z2, the per-step decay
//   y0        = T / (m Delta)           [m/(N s)]   the velocity change per unit generalized force
//   c_v       = h c_q + delta                       the plain delta form's decrement (banks ignore it)
//   stiffness = m Omega^2               [N/m]       the energy's (the mapped stiffness)
//   damping   = 2 Sigma m               [kg/s]      times T, the audit's dissipation per vbar^2
//
// Pole matching (ADR-0001 2.2; from_eps_sums in mode_design.cpp). The update's poles z1, z2 are the
// roots of z^2 + a1 z + a2 (discrete_poly). Given the targets, write eps_i = 1 - z_i, s = eps1 + eps2 and
// p = eps1 eps2. Then 1 + a1 + a2 = p, 1 - a2 = s - p and 1 - a1 + a2 = (1 + z1)(1 + z2) = 4 - 2s + p
// (d4 in the code), and the coefficients invert to
//
//   Delta = 4 / d4,   c_q = p / T,   delta = s - p,   c_v = s - p/2,   y0 = T d4 / (4 m),
//   stiffness = m p Delta / T^2,   damping = m (s - p) Delta / T
//
// The targets, each eps from a small number computed directly:
//
//   resonant pair   z = r e^(+-i theta), theta = 2 pi f T, f the damped frequency [Hz]:
//                   1 - r = -expm1(-sigma T), s = 2 (1 - r) + 4 r sin^2(theta/2),
//                   p = (1 - r)^2 + 4 r sin^2(theta/2)                              design_resonant_mode
//   two real poles  s1, s2 <= 0 [1/s]: eps_i = -expm1(s_i T)                          design_real_pole_mode
//   physical        the roots of m s^2 + c s + k: a resonant pair when underdamped, else two real poles
//                   (the slow one as -2k / (c + sqrt(c^2 - 4mk)), with no cancellation)  design_physical_mode
//   free mass       z1 = z2 = 1, s = p = 0: c_q = delta = 0, y0 = T / m                design_rigid_body
//
// With no loss the resonant pair gives the familiar prewarp, Omega = (2/T) tan(omega T / 2), Sigma = 0.
// Validity: d4 > 0 unless a pole sits at z = -1 (every mode needs theta < pi, f < fs/2); Sigma >= 0 iff
// |z1 z2| <= 1; Omega^2 >= 0 for any conjugate pair and any real pair below 1.
//
// Why without cancellation. A low mode or a slow decay puts its poles near z = 1, where 1 - z is tiny:
// formed from z, it would lose its digits. So every coefficient is formed in double from the eps sums
// s and p, which come from small numbers computed directly (expm1, or (1 - r)^2 + 4 r sin^2(theta/2)),
// and delta = s - p from those: nothing is formed by cancellation near z = 1. The one difference of
// O(1) numbers is d4 near z = -1 (a mode near Nyquist). It enters y0 and the energy's coefficients,
// never the poles, and its relative error is at most about 4 DBL_EPSILON / d4 (DBL_EPSILON = 2.2e-16):
// up to 1e-14 at 0.45 fs and 2.4e-11 at 0.499 fs (48 kHz, sigma 0-1000 1/s, the code's arithmetic
// against a 60-digit evaluation of the cancellation-free (1 - r)^2 + 4 r cos^2(theta/2); measured
// 2026-12-19).
//
// Why the decay-separated form (ADR-0001 2.1). The update matrix's determinant is 1 - c_v + h c_q = r^2.
// Storing delta = c_v - h c_q = 1 - r^2 instead of c_v makes the determinant exactly 1 - delta for any
// rounding of h and c_q, so a mode's decay rests on delta alone, a small number stored to full relative
// precision. With c_v stored, the decay near Nyquist was a small difference of numbers near 2 (c_v is
// close to 2 there): the accuracy test (T1) measured a 2.4% T60 error at 20 kHz in float32 (T60 60 s),
// and a worst 0.06% after the change.
//
// What pole matching makes exact, and what it does not (ADR-0001 2.2, 2.3). The poles, so every mode's
// free-decay frequency and T60, are exact by construction (T1 tests the rounding, not the method). The
// level is not: the bilinear map warps the response between the poles. The mapped stiffness m Omega^2,
// which the energy uses, differs from m omega^2 by O((omega T)^2). For a mode designed from a physical
// mass, damping and stiffness with a fast real pole s_f, the mapped damping and stiffness are the
// physical c and k scaled by about tanh(x)/x, x = |s_f| T / 2: the poles stay exact, the mobility level
// shifts at every frequency, DC included.
//
// The level is chosen after the poles (ADR-0005; ModeRole). The mass and the weights do not enter the
// poles: c_q and delta depend on s and p alone, the mass only y0 and the energy's coefficients. So a mode has
// one gain left to choose, which makes its level exact at one frequency, and the choice is the mode's role in
// the instrument. A lossless mode of angular frequency omega, x = omega T / 2:
//
//   role          at rest, against 1/k   at its resonance, the peak   how
//   plain         (x / tan x)^2          cos^2 x                      the modal mass and the weights as given
//   quasistatic   1                      (sin x / x)^2                the mass m' = k / Omega^2 for m
//   (resonance)   (x / sin x)^2          1                            the port's weights times
//                                                                     sqrt(1 + (T Omega / 2)^2)
//
// At 48 kHz and 16 kHz, plain is 0.366 of the compliance at rest and 0.25 of the peak. A mode that is driven
// far below its resonance (a string's longitudinal modes, a membrane's behind a bridge) answers there as a
// spring, and must be the right spring: k = m (omega_d^2 + sigma^2), so with Omega^2 = p Delta / T^2 the mass
// that gives it is m' = k T^2 d4 / (4 p) (from_eps_sums_static). Then y0 / c_q = 1/k, the energy the bank
// keeps is (m' v^2 + k q^2) / 2, and the poles are the pole design's bits. The third row belongs to a mode
// that is driven at its resonance (a string's at a damper, a board's under the strings). It is a factor on
// the weights of a port, not a design: warp_compensate_port (string_modes.hpp). No mode takes both: it would
// be 1 / cos^2 x too compliant at rest and (tan x / x)^2 too mobile at its resonance.
//
// Why a bilinear design for synthetic elements (ADR-0002 5.4, its question 6(c)). An element that
// stands for a mobility, not a resonance (the bridge's high-band Kelvin-Voigt elements), needs its level
// right more than its poles, and pole matching realizes only 0.50-0.93 of its resistance (0.497, 0.595
// and 0.925 at 44.1, 48 and 96 kHz). So design_bilinear_mode applies the trapezoidal rule to
// m q'' + c q' + k q = u itself: the update realizes m, c and k exactly (to rounding), and the poles
// are frequency-warped instead. Board, string and case modes keep pole matching; heavily damped
// physical elements with two real poles take the bilinear design from the sixth milestone (M6) on
// (ADR-0005 Q6).
//
// Reading a design back. realized_physical_mode inverts the trapezoidal rule: from (c_q, delta, y0) alone,
// the mass, damping and stiffness an update realizes (a bilinear design's targets; a pole-matched one's
// level error). discrete_mobility is an update's step-mean velocity per unit effort at a frequency: for
// any update, the continuous mobility of realized_physical_mode at the warped frequency. discrete_poly is
// its characteristic polynomial, for the tests.
//
// Not here: the update itself and its energy balance (modal_bank.hpp); the resonance row's factor, for the
// dampers' ports (warp_compensate_port, string_modes.hpp) and for the full board's
// (assemblies/full_board.hpp); what a string's bridge end wants, which pushes with an acceleration and not
// with a force (x / sin x: bridge_end_level, string_modes.hpp; ADR-0004's question 9); each table's choice of
// design and roles (string_modes.hpp, board_standin.hpp, full_board.hpp, bridge.hpp, case_bank.cpp,
// string_key.hpp).

#include <cstdint>

#include "bdsm/config.hpp"

namespace bdsm {

// ===========================================================================================================
// The coefficients
// ===========================================================================================================

/// Discrete coefficients of one mode, in double; banks round them once to their type.
///
/// The overview's table. A value: a design writes one, ModalBank::set_mode stores it (c_q and delta
/// negated, damping times T; c_v unused), ModalBank::set_element takes a bilinear one. The defaults are
/// an inert unit mass.
struct ModeCoeffs {
  double c_v = 0.0;        ///< velocity decrement of the plain delta form (= h c_q + delta)
  double c_q = 0.0;        ///< position-to-velocity coupling [1/s]
  double delta = 0.0;      ///< decay coefficient 1 - r^2 = 1 - z1 z2 (dimensionless)
  double y0 = 0.0;         ///< end-of-step velocity change per unit generalized force [m/(N s)]
  double mass = 1.0;       ///< modal mass m [kg]; a quasistatic mode's m' = k / Omega^2 (energy uses this)
  double stiffness = 0.0;  ///< mapped stiffness m Omega^2 [N/m], a quasistatic mode's k (energy uses this)
  double damping = 0.0;    ///< mapped damping 2 Sigma m [kg/s] (dissipation uses this)
};

// ===========================================================================================================
// Pole-matched designs (plan time and control rate; mode_design.cpp)
// ===========================================================================================================
// Each returns invalid_argument for a target out of range (each bound is written so that a NaN fails it)
// before out is touched. unstable is from_eps_sums' passivity guard (a negative mapped stiffness, or a
// damping below -1e-12 m / T; out then holds the refused coefficients), which these targets do not reach:
// theirs have p >= 0 and s - p >= 0, rounding included. ok writes every field of out. fs and the mass
// are checked > 0, not finite: an infinite fs (T = 0) returns ok with NaN coefficients, an infinite
// mass with y0 = 0, so a caller passes finite ones (a bank's fs is; design_bilinear_mode refuses both).

/// Where a pole-matched mode's level is exact (the overview, "The level is chosen after the poles"): how the
/// instrument drives the mode. One byte, stored with a mode in a table, whose reader says what follows from
/// it (full_board.hpp). ADR-0005's third role, resonance, is no design: such a mode is plain here, and the
/// weights of the port that drives it carry the factor.
enum class ModeRole : std::uint8_t {
  plain = 0,        ///< the modal mass as given
  quasistatic = 1,  ///< driven far below its resonance: the compliance at rest is exact (the static anchor)
};
/// Whether r is one of the roles above (a table's byte may be anything).
[[nodiscard]] constexpr bool valid(ModeRole r) noexcept {
  return r == ModeRole::plain || r == ModeRole::quasistatic;
}

/// Resonant mode: damped frequency freq_hz (0 < freq < fs/2), decay rate sigma [1/s] >= 0.
/// T60 = 3 ln(10) / sigma.
///
/// Also invalid_argument unless fs > 0 and mass_kg > 0. The poles are r e^(+-i 2 pi f T),
/// r = exp(-sigma T). Test: "pole matching puts the discrete poles on the targets".
Status design_resonant_mode(double freq_hz, double decay_per_s, double mass_kg, double fs,
                            ModeCoeffs& out) noexcept;
/// The same for a mode of role `role`. plain: the design above, bit for bit. quasistatic: its c_q, delta and
/// c_v, with the mass k / Omega^2 for mass_kg, k = mass_kg ((2 pi freq_hz)^2 + sigma^2): the stiffness the
/// mode has at rest. Also invalid_argument for a byte that is no role, a mass that is not finite, and a
/// frequency so low that p rounds to 0. Test: test_mode_roles.cpp.
Status design_resonant_mode(double freq_hz, double decay_per_s, double mass_kg, double fs, ModeRole role,
                            ModeCoeffs& out) noexcept;

/// Mode with two real continuous poles s1, s2 <= 0 [1/s] (overdamped, or s1 = 0 for a
/// free mass with a dashpot).
///
/// invalid_argument unless fs > 0, s1 and s2 <= 0, and mass_kg > 0. The discrete poles are exp(s_i T).
Status design_real_pole_mode(double s1, double s2, double mass_kg, double fs, ModeCoeffs& out) noexcept;

/// Mode from physical mass, damping and stiffness: matches the continuous poles of
/// m s^2 + c s + k at any damping ratio, with mass_kg as the modal mass. For a fast real
/// pole s_f the mapped damping and stiffness are then c and k scaled by about tanh(x)/x,
/// x = |s_f| / (2 fs), so the poles stay exact but the mobility level does not (ADR-0001
/// 2.3): at 48 kHz the M2 board is 2% too mobile, a 2 g, 2000 kg/s, 2e6 N/m element 10x.
///
/// The M2 board is the lumped board of the second milestone (0.02 kg, 500 kg/s, 2e5 N/m; the test named
/// in the header block pins its 2.0-2.2%). invalid_argument unless mass > 0, damping and stiffness >= 0,
/// and fs > 0. Underdamped: design_resonant_mode at the damped frequency; otherwise
/// design_real_pole_mode. Test: "overdamped, physical and rigid-body modes match their poles".
Status design_physical_mode(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs,
                            ModeCoeffs& out) noexcept;
/// The same for a mode of role `role`. quasistatic: the design's c_q, delta and c_v, and stiffness_n_per_m
/// itself at rest, at any damping: an overdamped element's stiffness is then exact, and its damping near the
/// physical one. Without a stiffness (0) there is nothing to be exact, and the design is the plain one.
Status design_physical_mode(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs,
                            ModeRole role, ModeCoeffs& out) noexcept;

/// Rigid-body mode (z1 = z2 = 1): a free mass, v+ = v + (T/m) u.
///
/// c_q = delta = c_v = 0, y0 = T / m; no stiffness, no damping (a hammer's one mode). invalid_argument
/// unless fs > 0 and mass_kg > 0.
Status design_rigid_body(double mass_kg, double fs, ModeCoeffs& out) noexcept;

// ===========================================================================================================
// The bilinear design (synthetic elements)
// ===========================================================================================================

/// Bilinear design for synthetic, non-modal elements (ADR-0002 5.4, Q6(c)), and from the sixth milestone on
/// for heavily damped physical ones with two real poles (ADR-0005 Q6): the trapezoidal
/// rule on m q'' + c q' + k q = u itself, so the target poles are the bilinear images
/// z_i = (1 + s_i T/2) / (1 - s_i T/2) of the roots of m s^2 + c s + k and the update realizes
/// mass_kg, damping_kg_per_s and stiffness_n_per_m exactly (up to rounding); the poles are
/// frequency-warped instead. The discrete mobility at f is then the continuous one at the warped
/// frequency (2/T) tan(pi f T) (discrete_mobility). In closed form, with D = m + c T/2 + k T^2/4:
///   delta = c T / D,  c_q = k T / D,  y0 = T / D,
/// each from positive terms, so delta is exactly 0 for c = 0 (a lossless element). Board,
/// string and case modes keep pole matching (design_resonant_mode, design_physical_mode), each with its role.
/// invalid_argument unless mass > 0 and damping, stiffness >= 0, all finite, and fs > 0.
///
/// fs must be finite too. stiffness and damping are stored as the targets themselves (what the energy
/// and the audit read). Test: "the bilinear Kelvin-Voigt element realizes R, k_c and m_c and the warped
/// mobility". Plan time and control rate.
Status design_bilinear_mode(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs,
                            ModeCoeffs& out) noexcept;

// ===========================================================================================================
// Reading a design back
// ===========================================================================================================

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
/// The realized m, c and k of an update with coefficients c at fs (PhysicalMode). Needs fs > 0 and
/// c.y0 > 0 (not checked).
PhysicalMode realized_physical_mode(const ModeCoeffs& c, double fs) noexcept;

/// Discrete mobility of a delta-form update at frequency f: the step-mean velocity
/// (v_n + v_{n+1}) / 2 per unit effort held over the step, at z = exp(i 2 pi f T),
///   Y_d(z) = y0 (z + 1)(z - 1) / (2 [(z - 1)(z - 1 + c_q T/2 + delta) + c_q (T/2)(z + 1)]),
/// computed from the coefficients alone (the power-conjugate pair of the Cluster's ports).
/// For any update it equals the continuous mobility of realized_physical_mode at the warped
/// frequency (2/T) tan(pi f T). f in (0, fs/2).
struct Mobility {
  double re = 0.0;  ///< [m/(N s)]
  double im = 0.0;  ///< [m/(N s)]
};
/// Y_d at freq_hz [Hz] for the update with coefficients c at fs (Mobility). Test: "an element in a bank
/// has the designed discrete mobility, measured in time" (a driven bank against it, to 1e-9).
Mobility discrete_mobility(const ModeCoeffs& c, double fs, double freq_hz) noexcept;
/// The point z = exp(i 2 pi f T) at which a mobility is looked at, as z - 1 and z + 1: near z = 1 or z = -1
/// one of them is small, and z itself would have lost it. For whoever asks many modes at one frequency: it
/// takes less than half as long as finding the point anew for each of them.
struct UnitCirclePoint {
  double re_minus_one = 0.0;  ///< the real part of z - 1
  double re_plus_one = 2.0;   ///< the real part of z + 1
  double im = 0.0;            ///< the imaginary part of both
};
/// That point for freq_hz [Hz] at fs [Hz].
UnitCirclePoint unit_circle_point(double fs, double freq_hz) noexcept;
/// Y_d there, bit for bit as from the frequency.
Mobility discrete_mobility(const ModeCoeffs& c, double fs, const UnitCirclePoint& z) noexcept;

/// Discrete poles of the delta-form update with these coefficients (for tests):
/// the roots of z^2 + a1 z + a2.
struct PolePair {
  double a1 = 0.0;  ///< -(z1 + z2): minus the update matrix's trace
  double a2 = 0.0;  ///< z1 z2: the update matrix's determinant (1 - delta in exact arithmetic)
};
/// The polynomial of the update with coefficients c at fs (PolePair), from its 2 x 2 update matrix.
PolePair discrete_poly(const ModeCoeffs& c, double fs) noexcept;

// ===========================================================================================================
// T60 and the decay rate
// ===========================================================================================================

/// T60 in seconds for a decay rate sigma [1/s].
///
/// T60 = ln(1000) / sigma = 3 ln(10) / sigma (6.907755278982137, ln 1000 in double): the time the
/// amplitude exp(-sigma t) takes to fall by 60 dB, a factor of 1000.
constexpr double t60_from_decay(double decay_per_s) noexcept { return 6.907755278982137 / decay_per_s; }
/// The decay rate sigma [1/s] for a T60 [s]: t60_from_decay's inverse.
constexpr double decay_from_t60(double t60_s) noexcept { return 6.907755278982137 / t60_s; }

}  // namespace bdsm
