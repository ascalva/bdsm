#pragma once
// -- Resonators / String modes: a stiff string's partials, losses and constants from its physics ------------
// OBJECT:    the stiff string with hinged ends, from its physical inputs (StringPhysics: length, core
//            diameter and density, Young's modulus, tension, winding mass, how much of its ends the winding
//            leaves bare, what it loses energy to) to numbers: its partials (StringPartial: f_n, sigma_n,
//            mass, pull on the bridge, shape), mode count at a sample rate and tuning helpers
//            (string_modes.cpp computes them); and the functions that write a string into a ModalBank or a
//            CBString (modes, point weights, the beta weights, M_bb, K_bb, psi), put a port over a span, and
//            compensate a loss port for the bilinear rule's warping.
// INVARIANT: f_n = n f0 sqrt(1 + B n^2) as written (in double, to rounding), or with StringPhysics::rod the
//            partials of ADR-0006's rod, to 1e-9 cent, and never the one where the other was asked for;
//            string_mode_count keeps exactly the n >= 1 with f_n < min(max_freq_hz, 0.45 fs), at most
//            max_modes; the tuning helpers invert the formulas (f_1 on its target to 1e-13 relative; a
//            detune within 1e-9 cent, K unchanged); configure_string_modes and configure_cb_string write
//            nothing unless every mode designs; the Craig-Bampton constants are ADR-0001 3.1's expressions,
//            exactly (a rod's, ADR-0006's).
// ENFORCED:  test: test_string_key.cpp's "stiff-string tuning helpers put the first partial exactly where
//            asked", "string_mode_count keeps no mode when the fundamental does not fit", "all 88 keys
//            build at 22.05, 44.1, 48 and 96 kHz with every mode below the limit", "every default key's
//            isolated first partial is equal-tempered, A4 = 440 Hz"; test_string_rod.cpp and
//            test_bare_ends.py (the rod, the latter against a solution by another method, T6);
//            test_cluster.cpp's "Craig-Bampton boundary constants are passive and match the residual mass"
//            (M_bb and K_bb compared ==) and "Craig-Bampton coupling G matches the analytic constraint-mode
//            series" (the beta weights' signs and psi: its mutants fail it); test_dampers_review_r1.cpp's
//            "Dampers review: the felt's span weights, psi and c against their definitions";
//            test_dampers.cpp's "the table keys' damped decay against the exact complex eigenvalues"
//            (warp_compensate_port); the all-or-nothing writes by construction (a check pass designs every
//            mode before the write pass), with no test of their own.
// SEE:       DESIGN.md "Piano assembly" (Strings); ADR-0001 3.1 (the reduced model); ADR-0006 4 and its
//            derivations, 12 (the rod) and 13 (the losses); cb_string.hpp (the component these fill);
//            mode_design.hpp (each mode's coefficients); dampers.hpp (the damper ports: configure_damper);
//            piano_tables.hpp (the key tables built on the tuning helpers).
//
// A piano string is stiff: besides its tension it resists bending, which raises each partial the more
// the higher it is, so the partials stretch above the harmonic series (inharmonicity). With hinged ends
// (y = y'' = 0 at both) the modes stay sines and the partials have a closed form:
//
//   f_n = n f0 sqrt(1 + B n^2),  f0 = sqrt(T/mu) / (2L),  B = pi^3 E d^4 / (64 T L^2)
//   f_1^2 = (T + K) / (mu (2L)^2),  K = B T = pi^3 E d^4 / (64 L^2)   (stiff first partial)
//   sigma_n = b1 + b2 omega_n^2
//   phi_n = sin(n pi x / L), m_n = mu L / 2, M_qb,n = mu L (-1)^(n+1) / (n pi)
//   M_bb = mu L / 3, K_bb = T / L, psi = x / L
//
// In these lines T is the tension [N] (T_s elsewhere, beside the step T), and:
//
//   L     speaking length [m]                     d      core diameter [m]
//   E     the core's Young's modulus [Pa]         mu     linear density [kg/m]: rho pi d^2 / 4 + winding
//   f0    the flexible string's fundamental [Hz]  B      the inharmonicity coefficient (dimensionless)
//   K     the bending's share of f_1^2, in N      omega_n = 2 pi f_n [rad/s]
//
// K does not depend on the tension: the stiff first partial is f_1 = f0 sqrt(1 + B), and the tuning
// helpers solve f_1^2 = (T + K) / (mu (2L)^2) for T or mu. Retensioning moves T + K by the square of the
// frequency ratio while K stays, so B = K / T falls as 1/T (string_detuned). Each partial decays at
// sigma_n [1/s]: b1 [1/s] a frequency-independent loss, b2 [s] one that grows with the square of the
// frequency (both fitted per note in calibration; DESIGN.md); T60 = 3 ln(10) / sigma_n.
//
// Two fitted numbers do not know what a string is made of: change its tension, its length or its steel, and
// they have nothing to say. With loss_law on, sigma_n is the sum of what takes a partial's energy (ADR-0006
// 3.1; Valette's law as Pate, Le Carrou and Fabre use it for guitar strings, Woodhouse's winding, and the
// string's ends):
//
//   sigma_n = R(omega_n) / (2 mu) + (omega_n / 2) [ (delta_b + delta_t(omega_n)) s_n + 1 / Q_d
//                                                   + delta_w (1 - s_n) ]
//             + omega_n e (T / L) (1 + B n^2),       s_n = B n^2 / (1 + B n^2)
//
//   R         the drag of the air that the string carries along, per length and speed [N s/m^2]: Stokes's
//             drag on a cylinder of the string's outer diameter; no constant to choose
//   s_n       the share of a partial's stiffness that comes from bending: small for the low partials, and
//             at most 0.74, for the highest that a bank keeps of A0 (the 96th)
//   delta_b   the loss factor of the steel when it is bent to and fro
//   delta_t   the same for the heat that flows across the wire from its pressed to its stretched side
//             (Zener's relaxation, from the steel's thermal data and the wire's thickness)
//   Q_d       the quality factor of the crystal defects that move with the tension, at every frequency
//   delta_w   the loss factor of the turns of a winding that rub on each other; wound strings only
//   e         how much what holds the string's ends (pins, felts) gives and loses [m/N]: the loss factor of
//             the support over its stiffness, summed over both ends; 6e-9 is, for instance, one end on 5
//             million N/m with 3%, the other rigid
//
// The ends' term is the bridge's own formula with a spring in the board's place. For each newton on it a
// support of stiffness k and loss factor eta moves with the velocity omega eta / k = omega e in step with the
// force, so it takes the power (force)^2 omega e / 2. Partial n pulls on its end with its amplitude times
// (n pi / L) T (1 + B n^2); over twice the partial's energy that power is the term above. So short and tight
// strings lose more: T / L is 880 N/m on A0, 1,090 on C4 and 12,800 on C8, where the ends take two thirds of
// all that is lost. Such a support would also flatten the string, by 0.4 cent on C4 and 4.4 on C8, nearly
// alike for all partials: a tuner takes that out, and it is not in these formulas.
//
// It is what a string loses with the board held still: what the board takes, the bridge's model takes. The
// default constants are the largest that two recorded pianos allow (ADR-0006 3.2, amended 2026-12-23): no
// partial can die more slowly than its string would alone. The wire's 1/20,000 is from the literature and
// held against one piano string that was measured by itself. A winding's rubbing cannot be seen in the
// recordings, so its share is small.
//
// The string as a rod. The formula treats the wire as a thread that resists bending. A rod does two things
// more: it gives a little sideways where a force shears it, and its slices have to turn as the wave passes,
// in a wound string with the heavy copper round them. And on a wound string the copper stops some 20 mm
// before each pin. The bare core left there is four to thirteen times as light as the rest, and a wave runs
// through it two to three and a half times as fast. A slow wave does not notice; for a quick one the string
// is a little shorter than it looks, so the high partials lie higher (on a Steinway B's A0 the 40th by 22
// cents), and they pull less on the bridge (the 40th by 5 dB), because the light end hangs almost straight
// between the pin and the copper. With `rod` on, each partial is one root of Timoshenko's equations,
//
//   mu y_tt = (T y' + kGA (y' - theta))',   I_r theta_tt = EI theta'' + kGA (y' - theta),
//
// solved in three parts, bare core, wound core, bare core, y and theta even across the joints (ADR-0006 4.1;
// string_modes.cpp has the solution). y is the string's motion, theta the angle that its slices turn by, and
//
//   kGA   what shears the core, 0.9 G pi d^2 / 4 [N], G the steel's shear modulus; the copper adds nothing
//   I_r   how heavy the slices are to turn, per length [kg m]: mu_c d^2 / 16 of the core, and of copper wire
//         of diameter w on it mu_w (R^2 / 2 + 3 w^2 / 32), R = (d + w) / 2
//   EI    the bending stiffness [N m^2], E pi d^4 / 64 of the core; where the copper lies, more by the share
//         that it stiffens the core by
//
// What the engine reads of a partial (StringPartial) is the same as of a sine: a frequency, a mass, a decay,
// the pull on the bridge's end, and a shape. Where the copper lies the shape is still one sine, sin(k x +
// phi), but no longer n half waves from pin to pin, and hammers, dampers and pickups must lie there. (What is
// left out of it dies away within some 10 mm of the copper's end: at a hammer 150 mm on it is 1e-8 of the
// rest or less.) The mass is the integral of mu y^2 + I_r theta^2, M_qb,n the pull on the bridge's pin over
// omega_n^2, and M_bb = the integral of mu (x / L)^2 + I_r / L^2, over all three parts. The losses are the
// law's above with s_n = 1 - T kappa_n / (m_n omega_n^2), kappa_n the integral of y'^2, and the ends take
// what the partial's own pull gives them, omega_n^3 (e / 2) (the sum of the two pulls squared) / (2 m_n), the
// pulls per omega_n^2. There is no closed formula for f_n, so B, K and f0 below are the thin wire's in every
// case, and what asks for a frequency or a tension takes the root, about 1 us each. The piano's wound strings
// are rods; its plain ones keep the formula until milestone 4 (as rods C4's 40th partial would lie 4 cents
// lower and F2's 96th 8).
//
// The modes a bank keeps at a sample rate fs are the n >= 1 with f_n < min(max_freq_hz, 0.45 fs), up to
// max_modes (string_mode_count): DESIGN.md's everything below 16 kHz and below 0.45 fs (the range the
// bank's accuracy test, T1, holds to 0.1 cent and 1% of T60), capped at 96 per polarization in the bass.
// A string whose fundamental does not fit keeps no mode and cannot be built at that fs.
//
// The formula's last two lines are the Craig-Bampton constants (ADR-0001 3.1; cb_string.hpp says what each
// does): phi_n the fixed-interface modes, each of modal mass m_n; the beta port's weights M_qb,n = the
// integral of mu phi_n psi over the string [kg], whose signs alternate; the constraint mode's mass M_bb and
// static stiffness K_bb (bending adds nothing to it: psi'' = 0); and psi_i = x_i / L at interior port i. A
// point port at x_i takes the weights sin(n pi x_i) (positions are fractions of L here).
//
// f_n, and the tuning helpers below, are the isolated string's: both ends rigid. On a compliant bridge
// (the Craig-Bampton boundary) the partials move: a spring-like bridge reactance flattens them and a
// mass-like one sharpens them (piano_tables.hpp). The default table tunes each isolated first partial to
// equal temperament, and on its board the rendered pitch moves ("the board flattens the rendered first
// partial: A0 and C4 regression bands").
//
// Why a felt's port is averaged over a span, and a damper's compensated for warping. A felt presses on a
// span of the string, not a point. A hammer pushes: what counts is how far the string moves under it on
// average, so its weights are the mode shapes averaged over the span (span_averaged_weight, set_span_port:
// StringKey, BridgeKey, KeyChord and the piano). A damper takes energy, and it takes some wherever the string
// moves under it, also where a partial has a node there and only turns the string about it, one side up and
// one side down, so that the average is zero: its weights are the root mean square of each shape over the
// span (span_rms_weight, set_loss_span_port: configure_damper), or by two points that share it, the average
// and what it leaves (set_loss_span_pair). And a loss coupled through a port moves each
// partial's pole as if its loss were scaled by 1 / (1 + (T Omega_n / 2)^2), Omega_n the mode's mapped
// frequency (mode_design.hpp), which the pole-matched modes undo for their own loss and nothing undoes for
// the port's: warp_compensate_port scales the port's weights by the square root of the inverse, so that every
// partial keeps its physical loss to the damper (ADR-0002 Q3; it is the resonance anchor's weight factor of
// ADR-0005 5.2).
//
// Why the weights at the bridge's end are scaled as well. A string gives its energy to the bridge through the
// inertia that couples its modes to the end's acceleration, M_qb,n. The end's motion is known once a sample,
// at the rate fs of the bridge, and by the trapezoidal rule the acceleration of a sine at f_n comes out at
// sin x_n / x_n of itself, x_n = pi f_n / fs. It enters twice, once each way, so what a partial loses to the
// bridge, and how far the bridge pulls its pitch, came out at (sin x_n / x_n)^2: at 48 kHz 6% too little at
// 6.6 kHz and 23% at 13.5, and the highest partials rang too long by that much, less at higher rates. So
// every M_qb,n is multiplied by x_n / sin x_n (bridge_end_level, ADR-0004's question 9). The rate is the
// bridge's also for a string in small steps: its end moves in a straight line between two samples of the
// bridge, whatever its own steps. The partial's own frequency and loss do not change, nor does what the end
// does at rest, and the force that a blow sends to the bridge comes nearer to the string's as it is.
//
// The added partial (ADR-0016). A bank for a string on a bridge holds one mode more than the partials above:
// the first one left out, number N + 1 (string_bank_modes). Nobody hears it, it dies by 60 dB in 2 ms. It is
// there for what touches the string. With N partials a push at one point reaches the bridge's end a little in
// the sample in which it happens (0.1% as a rule, 7% on C8), where on the string a wave would need several.
// The added partial stands for the ones left out and takes that share away: its weight at every point that is
// touched is the number that makes the share zero (CBString::prepare(), cb_string.hpp), not the sine there.
// Its coupling to the bridge is the physical one. It lies at most at 0.42 of the bridge's rate, since near
// half the rate a partial's mean speed over a sample goes to zero and it could cancel nothing. A string
// without any loss gets it without one (tests that close an energy balance to rounding).
//
// Not here: the bank's update and each mode's coefficients (modal_bank.hpp, mode_design.hpp); the
// Craig-Bampton component itself, and the added partial's weights (cb_string.hpp); a damper's coefficient
// from its T60 and its wiring (dampers.hpp: damper_c_for_t60, configure_damper); the keys' tables
// (piano_tables.hpp); the same scaling on the board's side (ADR-0004's question 10); longitudinal modes
// (DESIGN.md: later).

#include <cmath>
#include <numbers>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"

namespace bdsm {

// ===========================================================================================================
// The string's physics and its closed forms (string_modes.cpp)
// ===========================================================================================================

/// The density of a winding's copper [kg/m^3]: its mass per length says with it how thick its wire is.
inline constexpr double kWindingKgM3 = 8920.0;

/// One string's physical inputs, the whole of what the closed forms read. A value type; plan time (a
/// key's spec holds one per unison string, and string_key.hpp derives each polarization's, detuned with
/// string_detuned: StringKey::tuned, polarized). The defaults are a C4-like plain steel string (the
/// tuning test starts from them); string_physics_valid says which values a string can be built from.
struct StringPhysics {
  double length_m = 0.62;            ///< speaking length L
  double core_diameter_m = 1.05e-3;  ///< d (sets the bending stiffness)
  double density_kg_m3 = 7850.0;     ///< core material density
  double youngs_pa = 2.0e11;         ///< core Young's modulus E
  double tension_n = 700.0;          ///< T
  /// Extra mass per length of a winding (0 for plain strings): one close layer of round copper wire.
  double winding_mass_kg_m = 0.0;
  double b1 = 0.5;     ///< frequency-independent loss [1/s]
  double b2 = 1.0e-9;  ///< frequency-dependent loss [s]
  /// Where sigma_n comes from: false, the two numbers above; true, what the string is made of (the
  /// overview's law) with the four constants below, and b1 and b2 are not read.
  bool loss_law = false;
  double loss_q = 2.0e4;          ///< the law's Q_d, of the steel's crystal defects
  double loss_bending = 1.5e-4;   ///< the law's delta_b, of the steel's bending
  double loss_winding = 5.0e-6;   ///< the law's delta_w, of a winding's rubbing turns (wound strings only)
  double loss_ends_m_n = 6.0e-9;  ///< the law's e [m/N], of what holds the string's ends; 0: rigid ends
  /// How the partials are found: false, the formula f_n = n f0 sqrt(1 + B n^2); true, as a rod's (the
  /// overview), with the four numbers below. They have no meaning to the formula, so a string that has bare
  /// ends or a stiffening winding and is no rod is not valid.
  bool rod = false;
  double shear_pa = 7.9e10;       ///< the core's shear modulus G
  double bare_near_m = 0.0;       ///< bare core before the winding begins, at x = 0, where the hammers are
  double bare_bridge_m = 0.0;     ///< ... and after it ends, at x = L, the bridge
  double winding_stiffens = 0.0;  ///< the share of its own EI by which the winding makes the core stiffer
  /// Modes are kept while f_n < min(max_freq_hz, 0.45 fs), up to max_modes. A string whose
  /// fundamental is not below that limit keeps no mode and cannot be built at that fs.
  double max_freq_hz = 16000.0;
  int max_modes = 96;  ///< mode cap per polarization
};

/// One partial of a string whose two ends are held, as a bank or a row of the piano's table takes it. Its
/// shape has the amplitude 1 (of the sine, where the winding lies) and is positive next to the end x = 0.
struct StringPartial {
  double freq_hz = 0.0;      ///< f_n
  double decay_per_s = 0.0;  ///< sigma_n
  double mass_kg = 0.0;      ///< m_n
  double boundary_kg = 0.0;  ///< M_qb,n, its pull on the bridge over omega_n^2; its sign alternates with n
  /// The shape at the fraction x of the string: sin(wave x + phase). n pi and 0 but on a rod with bare ends,
  /// where it holds between them (string_span_wound).
  double wave = 0.0;
  double phase = 0.0;  ///< ... its phase [rad]
};

/// Linear density mu [kg/m]: core plus winding.
///
/// rho pi d^2 / 4 + winding_mass_kg_m.
double string_mu(const StringPhysics& s) noexcept;
/// Fundamental of the flexible string f0 [Hz].
///
/// sqrt(T / mu) / (2 L): the string without its bending stiffness, wound from pin to pin.
double string_f0(const StringPhysics& s) noexcept;
/// Inharmonicity coefficient B of the formula.
///
/// pi^3 E d^4 / (64 T L^2), dimensionless: the core's own. A rod's partials follow no single B.
double string_inharmonicity(const StringPhysics& s) noexcept;
/// Bending term K = B T = pi^3 E d^4 / (64 L^2) [N]: f_1^2 = (T + K) / (mu (2L)^2).
double string_bending_term_n(const StringPhysics& s) noexcept;
/// Partial n (1-based) of the isolated string, both ends held: all that a bank needs of it. The formula's n
/// f0 sqrt(1 + B n^2) with the mass mu L / 2 and M_qb,n = mu L (-1)^(n+1) / (n pi), or the rod's (the
/// overview). A rod's partial that does not exist (above its cut-off, some 100 kHz on a bass string) has
/// frequency NaN.
///
/// Tests: "a rod without bare ends has the closed form's partials"; test_bare_ends.py (T6: five strings with
/// bare ends against transfer matrices, frequencies and pulls).
StringPartial string_partial(const StringPhysics& s, int n) noexcept;
/// Frequency of mode n (1-based) [Hz], string_partial's by itself.
///
/// The isolated string's partial (both ends rigid). configure_string_modes takes it as the pole's frequency
/// (design_resonant_mode's damped frequency).
double string_mode_freq(const StringPhysics& s, int n) noexcept;
/// The bridge end's mass M_bb [kg], mu L / 3: what the string weighs to a moving bridge when it follows as a
/// straight line. Of a rod the integral of mu (x / L)^2 + I_r / L^2, which its light end at the bridge makes
/// 4% less on a piano's wound strings.
double string_end_mass_kg(const StringPhysics& s) noexcept;
/// Decay rate of mode n [1/s], string_partial's by itself.
///
/// sigma_n = b1 + b2 omega_n^2, omega_n = 2 pi f_n; with loss_law on, the overview's sum over the air, the
/// bending, the crystal defects, the winding and the ends.
///
/// Tests: "a string's own loss: ADR-0006's law, mechanism by mechanism, and the two fitted numbers";
/// test_m2_string.py's "test_the_ends_take_what_a_lossy_support_takes" (the ends' term against the exact
/// stiff string on such a support).
double string_mode_decay(const StringPhysics& s, int n) noexcept;
/// Number of modes kept at sample rate fs: the n >= 1 with f_n < min(max_freq_hz, 0.45 fs),
/// at most max_modes. 0 when not even the fundamental fits, when the physics give no
/// finite frequency or when fs is not finite and positive: no string can be built then.
///
/// Test: "string_mode_count keeps no mode when the fundamental does not fit".
int string_mode_count(const StringPhysics& s, double fs) noexcept;
/// The modes a string's bank holds when its bridge is stepped at fs: the partials it keeps there
/// (string_mode_count) and the added one (the overview, "The added partial"). 0 where it keeps none.
int string_bank_modes(const StringPhysics& s, double fs) noexcept;

/// A mode's pole: its frequency [Hz] and its decay rate [1/s].
struct StringPole {
  double freq_hz = 0.0;
  double decay_per_s = 0.0;
};
/// How far the string gives way under a steady push of 1 N at x, spread over a felt of half length h (both as
/// fractions of L), its ends held [m/N]: sum_n w_n^2 / (m_n omega_n^2) over the first 2,000 partials, w_n the
/// shapes' averages over the felt. For a rod, a bass string that hardly bends stiffly, a flexible string's:
/// (x (1 - x) - h / 3) L / T, whose first part is a point's. Plan time.
double string_give(const StringPhysics& s, double x, double h) noexcept;

/// The added partial's decay rate [1/s]: 60 dB in 2 ms, ln(1000) / 0.002.
inline constexpr double kAddedDecay = 3453.8776394910684;
/// Where the added partial lies at most, as a share of the bridge's rate.
inline constexpr double kAddedMaxShare = 0.42;
/// The added partial's pole, from the first partial that the string leaves out (its frequency and its own
/// decay) and the bridge's rate [Hz]. Test: "the added partial lies above the string's own and dies within
/// two milliseconds".
inline StringPole string_added_pole(double freq_hz, double decay_per_s, double bridge_fs) noexcept {
  return {std::fmin(freq_hz, kAddedMaxShare * bridge_fs), decay_per_s > 0.0 ? kAddedDecay : 0.0};
}
/// Tension that tunes the flexible string to f0_hz with the given geometry (its stiff first
/// partial then sits at f0_hz sqrt(1 + B)).
///
/// T = mu (2 L f0)^2 [N].
double string_tension_for_f0(const StringPhysics& s, double f0_hz) noexcept;
/// Tension that tunes the stiff string's first partial to f1_hz with the given geometry:
/// T = mu (2 L f1)^2 - K, or the rod's root. Not positive when bending alone puts f_1 at or above f1_hz.
double string_tension_for_f1(const StringPhysics& s, double f1_hz) noexcept;
/// Tension that tunes partial n (1-based) to f_hz: T = mu (2 L f / n)^2 - K n^2, or the rod's root.
///
/// string_tension_for_f1 is n = 1. The bending's share grows as n^2, so for a high partial of a short string
/// no tension is low enough (on the default piano partial 8 at eight times the pitch, from G#7 up): what
/// comes back is then not positive, or NaN, and the caller has to refuse it. Test: test_tuning.cpp's "a
/// chosen partial of the lone string lies where it was asked for, in every tuning".
double string_tension_for_partial(const StringPhysics& s, int n, double f_hz) noexcept;
/// How sharp partial n is against n times the first [cent]: 1200 log2(f_n / (n f_1)); by the formula 600
/// log2((1 + B n^2) / (1 + B)). This is what beats in an octave of 2:1, and what a tuner stretches it for
/// (control/tuning.hpp). NaN for a partial that the string has not got.
double string_partial_cents(const StringPhysics& s, int n) noexcept;
/// Linear density that tunes the stiff string's first partial to f1_hz at its tension
/// (sizes a bass winding): mu = (T + K) / (2 L f1)^2. By the formula, also for a rod, whose first partial
/// then lies some cents from f1_hz.
double string_mu_for_f1(const StringPhysics& s, double f1_hz) noexcept;
/// The same string retensioned so that its first partial moves by cents:
/// T' + K = (T + K) 2^(cents / 600). B falls as 1/T; K is unchanged. 0 cents is the identity.
///
/// f_1^2 is proportional to T + K, and a frequency ratio of c cents is 2^(c / 1200), 2^(c / 600) squared. A
/// rod gets the tension of the moved partial (string_tension_for_f1). Test: "stiff-string tuning helpers put
/// the first partial exactly where asked" (within 1e-9 cent).
StringPhysics string_detuned(const StringPhysics& s, double cents) noexcept;
/// The least strength of music wire of a diameter [Pa], by the standard ASTM A228: 2300 MPa at 0.7 mm down to
/// 2000 at 1.6, which is where a piano's wires lie; beyond both, the end's own. From published tables, not
/// from the standard itself (ADR-0013 14).
double wire_strength_pa(double diameter_m) noexcept;
/// The share of its wire's least strength that a string's tension takes: the stress in the core, T / (pi d^2
/// / 4), over wire_strength_pa(d). A winding carries nothing. At 1 a real wire may break; the engine's does
/// not. Test: test_tuning.cpp's "how much of their strength the wires carry".
double string_strength_share(const StringPhysics& s) noexcept;
/// True when every field is finite (max_freq_hz may be +inf) and in its physical range:
/// L, T, mu and max_freq_hz > 0; d, density, E, winding mass, b1 and b2 >= 0; max_modes >= 1. With loss_law
/// on also the density and loss_q > 0 and loss_bending, loss_winding and loss_ends_m_n >= 0. A rod needs d,
/// density, E and shear_pa > 0, winding_stiffens and both bare ends >= 0 and some winding left between them;
/// any other string has no bare ends and nothing that stiffens it.
///
/// The closed forms above do not check it; a key's builder does (string_key.hpp).
bool string_physics_valid(const StringPhysics& s) noexcept;
/// Whether the span [x - h, x + h] (fractions of L) lies inside the string and, on a rod, on its winding:
/// only there is a partial's shape the one sine that StringPartial has. On other strings: 0 < x - h and x + h
/// < 1.
bool string_span_wound(const StringPhysics& s, double x, double h) noexcept;

// ===========================================================================================================
// Filling a bank, or a Craig-Bampton string, from the physics
// ===========================================================================================================

/// Fill a ModalBank with the string's modes and point weights sin(n pi x_i) at
/// positions x_i (fractions of L) for ports 0..positions.size()-1. Every mode is designed
/// and checked first, so a failure (invalid_argument for a mode at or above Nyquist, a
/// negative decay or a non-finite position) leaves the bank untouched.
///
/// Mode k (k = 0 .. bank.modes() - 1) is partial n = k + 1, designed by pole matching
/// (design_resonant_mode) at f_n and sigma_n with its modal mass, mu L / 2 by the formula; a point's weight
/// is the partial's shape there (string_partial). Also invalid_argument for more positions than the bank has
/// ports, a position on a rod's bare end, or a mass that is not positive. The other ports' weights are not
/// touched; prepare() is not called (the caller's, or configure_cb_string's through the string's).
/// With added_fs > 0, the rate of the string's bridge [Hz], the bank's last mode is the added partial.
/// Plan time.
template <class T>
Status configure_string_modes(ModalBank<T>& bank, const StringPhysics& s, std::span<const double> positions,
                              double added_fs = 0.0) noexcept {
  const int n_modes = bank.modes();
  // 1. Refuse what the bank cannot take, before anything is written.
  if (static_cast<int>(positions.size()) > bank.ports()) return Status::invalid_argument;
  for (const double x : positions)
    if (!std::isfinite(x) || (s.rod && !string_span_wound(s, x, 0.0))) return Status::invalid_argument;
  const auto partial = [&](int n) noexcept {  // partial n, the last one with the added partial's pole
    StringPartial p = string_partial(s, n);
    if (added_fs > 0.0 && n == n_modes) {
      const StringPole a = string_added_pole(p.freq_hz, p.decay_per_s, added_fs);
      p.freq_hz = a.freq_hz;
      p.decay_per_s = a.decay_per_s;
    }
    return p;
  };
  // 2. The check pass: every mode designs, or the first failure's status returns with nothing written.
  for (int k = 0; k < n_modes; ++k) {  // check pass: nothing is written until every mode designs
    ModeCoeffs c;
    const StringPartial p = partial(k + 1);
    if (const Status st = design_resonant_mode(p.freq_hz, p.decay_per_s, p.mass_kg, bank.fs(), c);
        st != Status::ok)
      return st;
  }
  // 3. The write pass: the same designs again (they succeed now), and the point weights.
  for (int k = 0; k < n_modes; ++k) {
    const StringPartial p = partial(k + 1);
    ModeCoeffs c;
    (void)design_resonant_mode(p.freq_hz, p.decay_per_s, p.mass_kg, bank.fs(), c);
    bank.set_mode(k, c);
    for (std::size_t i = 0; i < positions.size(); ++i)
      bank.set_weight(static_cast<int>(i), k, std::sin(p.wave * positions[i] + p.phase));
  }
  return Status::ok;
}

/// What a partial's weight at the bridge's end is multiplied by, x / sin x with x = pi freq_hz / bridge_fs,
/// so that it loses to the bridge what the string does (the overview says why). bridge_fs [Hz] is the rate at
/// which the bridge is stepped, whatever the string's own. 1 for a bridge_fs of 0: a string whose end is not
/// a bridge's. Plan time.
///
/// Beyond 0.3628 of the rate, which is 16 kHz at 44.1 kHz, it stays as it is there. At 44.1 kHz and above no
/// partial of the piano lies beyond (max_freq_hz); at a lower rate the highest do. A key that is built at
/// 9 kHz may even have one or two partials close to half the rate, and with all of the factor they would take
/// more than the mass that the string has at its end (CBString::prepare() refuses that, and at 8 kHz refuses
/// some strings with bare ends as it is).
inline double bridge_end_level(double freq_hz, double bridge_fs) noexcept {
  if (!(bridge_fs > 0.0)) return 1.0;
  const double x = std::numbers::pi * std::fmin(freq_hz / bridge_fs, 0.3628);
  return x / std::sin(x);
}

/// What the string's partials leave of the mass M_bb at its end, as a share of it, on a bridge that is
/// stepped at bridge_fs [Hz]: 1 - sum_n (l_n M_qb,n)^2 / (m_n M_bb) over the partials that it keeps there,
/// l_n their bridge_end_level. CBString::prepare() refuses a string that leaves no more than kSchurTolerance;
/// one without a single partial leaves all of it.
///
/// At its own pitch every string of the piano leaves 0.1% and more. Partials take the more, the fewer and
/// higher they are, since the level grows with the frequency; and a wound string with bare ends has little to
/// spare. Pulled 2.7 octaves above its pitch the first of them has nothing left at 44.1 kHz, at 48 kHz 2.95
/// octaves above it, and at 96 kHz none runs out within the piano's reach. Plan time, a microsecond for each
/// partial of a rod.
///
/// Test: "a wound string that is pulled too far leaves its end no mass".
double string_end_share_left(const StringPhysics& s, double bridge_fs) noexcept;

/// Configure a Craig-Bampton string: modes, interior weights at positions (fractions of
/// L), the beta coupling weights and the boundary constants. Calls prepare(). Fails before
/// touching the string when configure_string_modes would (see there); prepare() reports
/// Status::unstable only for inconsistent Craig-Bampton matrices.
///
/// positions must hold exactly interior_ports() entries (else invalid_argument); psi_i = x_i. The
/// constants are the overview's, written as those expressions (a test compares M_bb and K_bb with ==); each
/// beta weight is M_qb,n times bridge_end_level at bridge_fs [Hz], the bridge's rate. The keys pass theirs.
/// Without it the weights are the reduced model's own, for whoever wants that model alone. A bank of
/// string_bank_modes(s, bridge_fs) modes takes the added partial as its last one, and the string is told so
/// (CBString::set_added_mode, with the steps it takes in a sample of the bridge).
/// Returns prepare()'s status (not_ready for a string that is not initialized). Plan time.
template <class T>
Status configure_cb_string(CBString<T>& str, const StringPhysics& s, std::span<const double> positions,
                           double bridge_fs = 0.0) noexcept {
  if (static_cast<int>(positions.size()) != str.interior_ports()) return Status::invalid_argument;
  ModalBank<T>& bank = str.bank();
  const int kept = bridge_fs > 0.0 ? string_mode_count(s, bridge_fs) : 0;
  const bool added = kept > 0 && bank.modes() == kept + 1;
  // 1. The fixed-interface modes and the interior point weights.
  if (Status st = configure_string_modes(bank, s, positions, added ? bridge_fs : 0.0); st != Status::ok)
    return st;
  // 2. Beta's weights M_qb,n = mu L (-1)^(n+1) / (n pi), or a rod's, signs alternating: the sign pattern
  //    decides how much of an interior force reaches the bridge within a step ("Craig-Bampton coupling G
  //    matches the analytic constraint-mode series" fails on a pattern of one sign). Each at its level for
  //    the bridge's rate.
  for (int k = 0; k < bank.modes(); ++k) {
    const StringPartial p = string_partial(s, k + 1);
    const double freq = added && k == kept ? string_added_pole(p.freq_hz, 0.0, bridge_fs).freq_hz : p.freq_hz;
    bank.set_weight(str.beta_port(), k, p.boundary_kg * bridge_end_level(freq, bridge_fs));
  }
  // 3. M_bb = mu L / 3 (or a rod's), K_bb = T / L, and psi_i = x_i; then the string's prepare(), which checks
  //    them. A straight line has no slope that varies, so what the rod adds leaves K_bb and psi as they are.
  str.set_boundary(string_end_mass_kg(s), s.tension_n / s.length_m);
  for (std::size_t i = 0; i < positions.size(); ++i) str.set_psi(static_cast<int>(i), positions[i]);
  if (Status st = str.set_added_mode(added ? static_cast<int>(std::lround(bank.fs() / bridge_fs)) : 0);
      st != Status::ok)
    return st;
  Status st = str.prepare();
  // 4. Which points keep their touches (CBString::limit_give).
  for (std::size_t i = 0; added && st == Status::ok && i < positions.size(); ++i)
    st = str.limit_give(static_cast<int>(i), CBString<T>::kMaxGive * string_give(s, positions[i], 0.0));
  return st;
}

// ===========================================================================================================
// Ports over a span, and the warping compensation of a loss port
// ===========================================================================================================

/// Mode shape sin(a x + phi) averaged over the span [x - h, x + h] (fractions of L, h = half the
/// span): sin(a x + phi) sin(a h) / (a h), or sin(a x + phi) for h = 0. a and phi are a StringPartial's wave
/// and phase.
///
/// The mean of sin(a u + phi) over the span, in closed form (written !(h > 0), so a NaN h takes the point
/// value). Test: "Dampers review: the felt's span weights, psi and c against their definitions"
/// (against a midpoint rule, to 1e-9).
inline double span_averaged_weight(double wave, double phase, double x, double h) noexcept {
  if (!(h > 0.0)) return std::sin(wave * x + phase);
  return std::sin(wave * x + phase) * std::sin(wave * h) / (wave * h);
}
/// ... of the shape sin(n pi x) of a string that is alike from pin to pin.
inline double span_averaged_weight(int n, double x, double h) noexcept {
  return span_averaged_weight(n * std::numbers::pi, 0.0, x, h);
}

/// Root mean square of the mode shape sin(a x + phi) over the span [x - h, x + h] (fractions of L, h = half
/// the span), with the sign of its average (span_averaged_weight); sin(a x + phi) for h = 0.
///
/// The mean of sin^2(a u + phi) over the span is (1 - cos(2 a x + 2 phi) sin(2 a h) / (2 a h)) / 2. It is
/// what one partial loses to a felt that resists the string along its whole length: c times this square times
/// the partial's speed squared. The average misses the part that turns the string: at an eighth of the
/// string, where a piano's dampers lie, the 8th partial's average is zero however long the felt is. (Written
/// !(h > 0), so a NaN h takes the point value.) Test: "the damper's weights: the root mean square over the
/// felt, its signs, and what they leave of the push that reaches the bridge".
inline double span_rms_weight(double wave, double phase, double x, double h) noexcept {
  if (!(h > 0.0)) return std::sin(wave * x + phase);
  const double turn = 2.0 * wave;
  const double square = 0.5 * (1.0 - std::cos(turn * x + 2.0 * phase) * std::sin(turn * h) / (turn * h));
  return std::copysign(std::sqrt(std::fmax(square, 0.0)), span_averaged_weight(wave, phase, x, h));
}
/// ... of the shape sin(n pi x) of a string that is alike from pin to pin.
inline double span_rms_weight(int n, double x, double h) noexcept {
  return span_rms_weight(n * std::numbers::pi, 0.0, x, h);
}

/// What the average leaves of that root mean square: sqrt(<phi^2> - <phi>^2) over the span, 0 for h = 0. With
/// the sign of the shape's turning about the span's middle, the mean of phi (u - x): for a low partial, which
/// is a straight line under the felt, this is that turning itself, a cos(a x + phi) h / sqrt 3.
///
/// A felt's loss, c times the mean of the squared speed over its length, is then for one partial c times the
/// sum of the two squares, that of its average and that of this. Test: "a felt's two points: ...".
inline double span_rest_weight(double wave, double phase, double x, double h) noexcept {
  if (!(h > 0.0)) return 0.0;
  const double mean = span_averaged_weight(wave, phase, x, h);
  const double rms = span_rms_weight(wave, phase, x, h);
  const double turning = std::cos(wave * x + phase) * (std::sin(wave * h) - wave * h * std::cos(wave * h));
  return std::copysign(std::sqrt(std::fmax((rms - mean) * (rms + mean), 0.0)), turning);
}

/// The partials whose weight at a felt changes its sign against span_rms_weight's (span_rms_signs), or
/// against span_rest_weight's (span_rest_signs).
struct SpanSigns {
  static constexpr int kMax = 8;  ///< no more are ever changed; the piano's felts need 2
  int partial[kMax] = {};         ///< their numbers, from 1
  int count = 0;                  ///< how many

  /// The factor of partial n's weight, -1 or 1.
  [[nodiscard]] double of(int n) const noexcept {
    for (int i = 0; i < count; ++i)
      if (partial[i] == n) return -1.0;
    return 1.0;
  }
};

/// Signs for the weights of a felt at `position` with half-length h (fractions of L) on string s, such that a
/// push of the felt stays in the string for the sample in which it acts.
///
/// Why there is a choice. A partial that a felt mostly turns, its average below half of its root mean square,
/// has no sign of its own there, and no decay depends on one: a dashpot takes c (sum w_n v_n)^2, and turning
/// w_n and v_n together changes nothing. But a push F at the port also reaches the bridge's end, by the share
///
///   G = sum_n w_n u_n - x,   u_n = M_qb,n / m_n x_n / tan x_n,   x_n = pi f_n / fs
///
/// (n over the string's partials; M_qb,n / m_n is 2 (-1)^(n+1) / (n pi) by the formula, and x_n / tan x_n is
/// cos x_n, of the step, times bridge_end_level) within the
/// same sample. For the shapes at one point the sum is x, to a rest: a string is too slow to carry
/// a push over that way at once. For a felt's root mean squares it is not: up to 16% of the push is there at
/// once. So the free signs are turned one after the other, each time the one that brings G nearest to zero,
/// until none helps. G is then at most 0.35% on half of the piano's damped keys and 4% on any, at 44.1
/// to 96 kHz (in a key that takes K sub-steps the cosine is the sub-step's, of pi f_n / (K fs)).
/// (The added partial takes the rest.)
///
/// The signs are chosen at 48 kHz, whatever rate the string will be stepped at, so that a string's row of
/// numbers does not depend on the rate; at 44.1 to 96 kHz they serve as well. Plan time.
SpanSigns span_rms_signs(const StringPhysics& s, double position, double h) noexcept;
/// The same choice for what the average leaves (span_rest_weight): a partial's sign is free where its turning
/// under the felt is below half of its weight there, and the lever that the sum G is held against is the
/// turning's own, h / sqrt 3 in place of x.
SpanSigns span_rest_signs(const StringPhysics& s, double position, double h) noexcept;

/// The refusals set_span_port and set_loss_span_port share, and h, half the felt's length as a fraction of L:
/// invalid_argument for a bad port, a position or width that is not finite, a negative width (each bound
/// written !(x >= 0), so a NaN fails it), or a span that reaches past either end, or off a rod's winding.
template <class T>
Status span_half(const CBString<T>& str, const StringPhysics& s, int port, double position, double width_m,
                 double& h) noexcept {
  if (port < 0 || port >= str.interior_ports() || !std::isfinite(position) || !(width_m >= 0.0) ||
      !std::isfinite(width_m))
    return Status::invalid_argument;
  h = 0.5 * width_m / s.length_m;
  return string_span_wound(s, position, h) ? Status::ok : Status::invalid_argument;
}

/// Put interior port `port` of a configured string on a contact of width_m [m] centred at `position` (a
/// fraction of L) that pushes the string, a hammer's felt: its modal weights become the
/// mode shapes averaged over the span (span_averaged_weight) and psi the span's mean of x / L, which is
/// `position`. Then prepare(). invalid_argument, changing nothing, for a port out of range, or unless
/// the span lies inside the string, and on a rod's winding (string_span_wound, h = width_m / (2 L)), with
/// width_m >= 0 finite.
///
/// Returns prepare()'s status otherwise. A width of 0 gives the point weights (span_averaged_weight's
/// h = 0). Plan time (StringKey, BridgeKey and KeyChord call it for the hammer's port of a hammer with a
/// width). A felt that takes energy, a damper's, is set_loss_span_port's.
template <class T>
Status set_span_port(CBString<T>& str, const StringPhysics& s, int port, double position,
                     double width_m) noexcept {
  double h = 0.0;
  if (const Status st = span_half(str, s, port, position, width_m, h); st != Status::ok) return st;
  // The span-averaged weights; psi, linear in x, averages to the centre.
  ModalBank<T>& bank = str.bank();
  for (int k = 0; k < bank.modes(); ++k) {
    const StringPartial p = string_partial(s, k + 1);
    bank.set_weight(port, k, span_averaged_weight(p.wave, p.phase, position, h));
  }
  str.set_psi(port, position);
  if (const Status st = str.prepare(); st != Status::ok) return st;
  return str.limit_give(port, CBString<T>::kMaxGive * string_give(s, position, h));
}

/// set_span_port for a loss that resists the string along the whole span, a damper's felt: the weights are
/// the mode shapes' root mean squares over it (span_rms_weight) with span_rms_signs' signs. The same refusals
/// and the same psi.
///
/// One dashpot through these weights is not the felt itself, which would be a dashpot at every point of the
/// span: it takes from each partial alone what the felt takes, and exchanges a little between them that the
/// felt does not. Against 24 small dashpots on a string with its board (six keys, 2026-12-23) the whole level
/// after a release is within 0.1 dB. Plan time (configure_damper).
template <class T>
Status set_loss_span_port(CBString<T>& str, const StringPhysics& s, int port, double position,
                          double width_m) noexcept {
  double h = 0.0;
  if (const Status st = span_half(str, s, port, position, width_m, h); st != Status::ok) return st;
  const SpanSigns signs = span_rms_signs(s, position, h);
  ModalBank<T>& bank = str.bank();
  for (int k = 0; k < bank.modes(); ++k) {
    const StringPartial p = string_partial(s, k + 1);
    bank.set_weight(port, k, signs.of(k + 1) * span_rms_weight(p.wave, p.phase, position, h));
  }
  str.set_psi(port, position);
  return str.prepare();
}

/// The weights and psi of a damper's felt felt at two points, on interior ports `port` and `port` + 1: the
/// first moves as the string does on the average over the span (span_averaged_weight, psi = position), the
/// second as what the average leaves (span_rest_weight with span_rest_signs' signs, psi = h / sqrt 3). The
/// same refusals as set_loss_span_port's, for either port. Nothing is prepared: scale the weights
/// (warp_compensate_port), make the two ports a pair (CBString::set_dashpot_port) and call prepare(), which
/// may turn them.
///
/// Why two. A felt resists the string at every point of its length, so it takes from two partials moving
/// together more, or less, than from each alone, by the mean of the product of their shapes. One dashpot has
/// the right loss for each partial alone and the largest possible for every two: it holds the string in one
/// pattern and lets all others go. Two points have the mean of the product right wherever the shapes are
/// straight lines under the felt, which they are for the partials that one hears a damper miss. Plan time.
template <class T>
Status set_loss_span_pair(CBString<T>& str, const StringPhysics& s, int port, double position,
                          double width_m) noexcept {
  double h = 0.0;
  if (const Status st = span_half(str, s, port, position, width_m, h); st != Status::ok) return st;
  if (port + 1 >= str.interior_ports()) return Status::invalid_argument;
  const SpanSigns signs = span_rest_signs(s, position, h);
  ModalBank<T>& bank = str.bank();
  for (int k = 0; k < bank.modes(); ++k) {
    const StringPartial p = string_partial(s, k + 1);
    bank.set_weight(port, k, span_averaged_weight(p.wave, p.phase, position, h));
    bank.set_weight(port + 1, k, signs.of(k + 1) * span_rest_weight(p.wave, p.phase, position, h));
  }
  str.set_psi(port, position);
  str.set_psi(port + 1, h / std::numbers::sqrt3);
  return Status::ok;
}

/// Scale the weights of a loss element's port (a dashpot: CBString's) for the trapezoidal rule:
/// w_n *= sqrt(1 + (T Omega_n / 2)^2), Omega_n the mode's mapped frequency sqrt(stiffness / mass).
/// The pole-matched modes are exact alone, but a loss coupled through a port moves a pole at
/// mapped frequency Omega in z as if scaled by 1 / (1 + (T Omega / 2)^2); the factor undoes that
/// for the diagonal of the loss, as the per-mode loss's Delta Sigma_n (1 + (T Omega_n / 2)^2) does
/// (ADR-0002 Q3). Damped T60 errors of the placeholder damper table against the exact damped string
/// fall from up to 173% (partials 1-12 of the top octave) to at most 0.24% (3.3% over every
/// partial; test_dampers.cpp, [decay]). Call prepare() afterwards (the string's prepare() for a CBString).
///
/// Use it where a force at the port drives the modes at their resonances (ADR-0005's resonance anchor: a loss
/// element, a board's port; not a string's bridge end, whose coupling acts through an acceleration and wants
/// x_n / sin x_n, bridge_end_level). The port's flow is then each mode's velocity scaled by
/// sqrt(1 + (T Omega_n / 2)^2), 1 / cos x_n in the lossless limit: exact at the mode's resonance there (with
/// loss, its peak conductance is sigma T / tanh(sigma T) times the continuous one), and (x_n / sin x_n)^2 too
/// compliant far below it.
///
/// The 173% is at C6 (the plain weights' worst, partials 1-12; measured 2026-12-23); the test is "the table
/// keys' damped decay against the exact complex eigenvalues", which bounds the compensated errors at 0.25%
/// and 3.5%. Omega_n is read from the bank's stored mass and mapped stiffness, so the factor follows whatever
/// the modes were designed with. It is the resonance anchor's weight factor (ADR-0005 5.2: in the lossless
/// limit T Omega_n / 2 = tan x_n, with x_n = pi f_n / fs = omega_n T / 2, so the factor is 1 / cos x_n).
/// Each call multiplies the weights again: call it once per configuration. Plan time.
template <class T>
void warp_compensate_port(ModalBank<T>& bank, int port) noexcept {
  const double half_T = 0.5 * bank.step();
  for (int n = 0; n < bank.modes(); ++n) {
    // x = T Omega_n / 2 (tan x_n without loss), from the stored coefficients; the weight takes sqrt(1 + x^2).
    const double x = half_T * std::sqrt(bank.stiffness(n) / bank.mass(n));
    bank.set_weight(port, n, bank.weight(port, n) * std::sqrt(fmadd(x, x, 1.0)));
  }
}

}  // namespace bdsm
