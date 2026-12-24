#pragma once
// -- Resonators / String modes: a stiff string's partials, losses and constants from its physics ------------
// OBJECT:    the stiff string with hinged ends, from its physical inputs (StringPhysics: length, core
//            diameter and density, Young's modulus, tension, winding mass, what it loses energy to) to
//            numbers: its partials f_n, decay rates sigma_n, mode count at a sample rate and tuning
//            helpers (string_modes.cpp computes them); and the functions that write a string into a
//            ModalBank or a CBString (modes, point weights, the beta weights, M_bb, K_bb, psi), put a
//            port over a span, and compensate a loss port for the bilinear rule's warping.
// INVARIANT: f_n = n f0 sqrt(1 + B n^2) as written (in double, to rounding); string_mode_count keeps
//            exactly the n >= 1 with f_n < min(max_freq_hz, 0.45 fs), at most max_modes; the tuning
//            helpers invert the formulas (f_1 on its target to 1e-13 relative; a detune within 1e-9
//            cent, K unchanged); configure_string_modes and configure_cb_string write nothing unless
//            every mode designs; the Craig-Bampton constants are ADR-0001 3.1's expressions, exactly.
// ENFORCED:  test: test_string_key.cpp's "stiff-string tuning helpers put the first partial exactly where
//            asked", "string_mode_count keeps no mode when the fundamental does not fit", "all 88 keys
//            build at 22.05, 44.1, 48 and 96 kHz with every mode below the limit", "every default key's
//            isolated first partial is equal-tempered, A4 = 440 Hz"; test_cluster.cpp's "Craig-Bampton
//            boundary constants are passive and match the residual mass" (M_bb and K_bb compared ==) and
//            "Craig-Bampton coupling G matches the analytic constraint-mode series" (the beta weights'
//            signs and psi: its mutants fail it); test_dampers_review_r1.cpp's "Dampers review: the
//            felt's span weights, psi and c against their definitions"; test_dampers.cpp's "the table
//            keys' damped decay against the exact complex eigenvalues" (warp_compensate_port); the
//            all-or-nothing writes by construction (a check pass designs every mode before the write
//            pass), with no test of their own.
// SEE:       DESIGN.md "Piano assembly" (Strings); ADR-0001 3.1 (the reduced model); cb_string.hpp (the
//            component these fill); mode_design.hpp (each mode's coefficients); dampers.hpp (the damper
//            ports: configure_damper); piano_tables.hpp (the key tables built on the tuning helpers).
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
// The modes a bank keeps at a sample rate fs are the n >= 1 with f_n < min(max_freq_hz, 0.45 fs), up to
// max_modes (string_mode_count): DESIGN.md's everything below 16 kHz and below 0.45 fs (the range the
// bank's accuracy test, T1, holds to 0.1 cent and 1% of T60), capped at 96 per polarization in the bass.
// A string whose fundamental does not fit keeps no mode and cannot be built at that fs.
//
// The last two lines are the Craig-Bampton constants (ADR-0001 3.1; cb_string.hpp says what each does):
// phi_n the fixed-interface modes, each of modal mass m_n; the beta port's weights M_qb,n = the integral
// of mu phi_n psi over the string [kg], whose signs alternate; the constraint mode's mass M_bb and static
// stiffness K_bb (bending adds nothing to it: psi'' = 0); and psi_i = x_i / L at interior port i. A point
// port at x_i takes the weights sin(n pi x_i) (positions are fractions of L here).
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
// span (span_rms_weight, set_loss_span_port: configure_damper). And a loss coupled through a port moves each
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
// Not here: the bank's update and each mode's coefficients (modal_bank.hpp, mode_design.hpp); the
// Craig-Bampton component itself (cb_string.hpp); a damper's coefficient from its T60 and its wiring
// (dampers.hpp: damper_c_for_t60, configure_damper); the keys' tables (piano_tables.hpp); the same scaling on
// the board's side (ADR-0004's question 10); longitudinal modes (DESIGN.md: later).

#include <cmath>
#include <numbers>
#include <span>

#include "pm/config.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/mode_design.hpp"

namespace pm {

// ===========================================================================================================
// The string's physics and its closed forms (string_modes.cpp)
// ===========================================================================================================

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
  double winding_mass_kg_m = 0.0;    ///< extra mass per length of a winding (0 for plain strings)
  double b1 = 0.5;                   ///< frequency-independent loss [1/s]
  double b2 = 1.0e-9;                ///< frequency-dependent loss [s]
  /// Where sigma_n comes from: false, the two numbers above; true, what the string is made of (the
  /// overview's law) with the four constants below, and b1 and b2 are not read.
  bool loss_law = false;
  double loss_q = 2.0e4;          ///< the law's Q_d, of the steel's crystal defects
  double loss_bending = 1.5e-4;   ///< the law's delta_b, of the steel's bending
  double loss_winding = 5.0e-6;   ///< the law's delta_w, of a winding's rubbing turns (wound strings only)
  double loss_ends_m_n = 6.0e-9;  ///< the law's e [m/N], of what holds the string's ends; 0: rigid ends
  /// Modes are kept while f_n < min(max_freq_hz, 0.45 fs), up to max_modes. A string whose
  /// fundamental is not below that limit keeps no mode and cannot be built at that fs.
  double max_freq_hz = 16000.0;
  int max_modes = 96;  ///< mode cap per polarization
};

/// Linear density mu [kg/m]: core plus winding.
///
/// rho pi d^2 / 4 + winding_mass_kg_m.
double string_mu(const StringPhysics& s) noexcept;
/// Fundamental of the flexible string f0 [Hz].
///
/// sqrt(T / mu) / (2 L): the string without its bending stiffness.
double string_f0(const StringPhysics& s) noexcept;
/// Inharmonicity coefficient B.
///
/// pi^3 E d^4 / (64 T L^2), dimensionless.
double string_inharmonicity(const StringPhysics& s) noexcept;
/// Bending term K = B T = pi^3 E d^4 / (64 L^2) [N]: f_1^2 = (T + K) / (mu (2L)^2).
double string_bending_term_n(const StringPhysics& s) noexcept;
/// Frequency of mode n (1-based) [Hz].
///
/// f_n = n f0 sqrt(1 + B n^2), the isolated string's partial (both ends rigid). configure_string_modes
/// takes it as the pole's frequency (design_resonant_mode's damped frequency).
double string_mode_freq(const StringPhysics& s, int n) noexcept;
/// Decay rate of mode n [1/s].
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
/// Tension that tunes the flexible string to f0_hz with the given geometry (its stiff first
/// partial then sits at f0_hz sqrt(1 + B)).
///
/// T = mu (2 L f0)^2 [N].
double string_tension_for_f0(const StringPhysics& s, double f0_hz) noexcept;
/// Tension that tunes the stiff string's first partial to f1_hz with the given geometry:
/// T = mu (2 L f1)^2 - K. Not positive when bending alone puts f_1 at or above f1_hz.
double string_tension_for_f1(const StringPhysics& s, double f1_hz) noexcept;
/// Linear density that tunes the stiff string's first partial to f1_hz at its tension
/// (sizes a bass winding): mu = (T + K) / (2 L f1)^2.
double string_mu_for_f1(const StringPhysics& s, double f1_hz) noexcept;
/// The same string retensioned so that its first partial moves by cents:
/// T' + K = (T + K) 2^(cents / 600). B falls as 1/T; K is unchanged. 0 cents is the identity.
///
/// f_1^2 is proportional to T + K, and a frequency ratio of c cents is 2^(c / 1200), 2^(c / 600) squared.
/// Test: "stiff-string tuning helpers put the first partial exactly where asked" (within 1e-9 cent).
StringPhysics string_detuned(const StringPhysics& s, double cents) noexcept;
/// True when every field is finite (max_freq_hz may be +inf) and in its physical range:
/// L, T, mu and max_freq_hz > 0; d, density, E, winding mass, b1 and b2 >= 0; max_modes >= 1. With loss_law
/// on also the density and loss_q > 0 and loss_bending, loss_winding and loss_ends_m_n >= 0.
///
/// The closed forms above do not check it; a key's builder does (string_key.hpp).
bool string_physics_valid(const StringPhysics& s) noexcept;

// ===========================================================================================================
// Filling a bank, or a Craig-Bampton string, from the physics
// ===========================================================================================================

/// Fill a ModalBank with the string's modes and point weights sin(n pi x_i) at
/// positions x_i (fractions of L) for ports 0..positions.size()-1. Every mode is designed
/// and checked first, so a failure (invalid_argument for a mode at or above Nyquist, a
/// negative decay or a non-finite position) leaves the bank untouched.
///
/// Mode k (k = 0 .. bank.modes() - 1) is partial n = k + 1, designed by pole matching
/// (design_resonant_mode) at f_n and sigma_n with the modal mass mu L / 2. Also invalid_argument for more
/// positions than the bank has ports, or a mass that is not positive. The other ports' weights are not
/// touched; prepare() is not called (the caller's, or configure_cb_string's through the string's).
/// Plan time.
template <class T>
Status configure_string_modes(ModalBank<T>& bank, const StringPhysics& s,
                              std::span<const double> positions) noexcept {
  const double mu = string_mu(s);
  const double m_n = 0.5 * mu * s.length_m;
  const int n_modes = bank.modes();
  // 1. Refuse what the bank cannot take, before anything is written.
  if (static_cast<int>(positions.size()) > bank.ports()) return Status::invalid_argument;
  for (const double x : positions)
    if (!std::isfinite(x)) return Status::invalid_argument;
  // 2. The check pass: every mode designs, or the first failure's status returns with nothing written.
  for (int k = 0; k < n_modes; ++k) {  // check pass: nothing is written until every mode designs
    ModeCoeffs c;
    const int n = k + 1;
    if (const Status st =
            design_resonant_mode(string_mode_freq(s, n), string_mode_decay(s, n), m_n, bank.fs(), c);
        st != Status::ok)
      return st;
  }
  // 3. The write pass: the same designs again (they succeed now), and the point weights.
  for (int k = 0; k < n_modes; ++k) {
    const int n = k + 1;
    ModeCoeffs c;
    (void)design_resonant_mode(string_mode_freq(s, n), string_mode_decay(s, n), m_n, bank.fs(), c);
    bank.set_mode(k, c);
    for (std::size_t i = 0; i < positions.size(); ++i)
      bank.set_weight(static_cast<int>(i), k, std::sin(n * std::numbers::pi * positions[i]));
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
/// 8 kHz may even have one or two partials close to half the rate, and with all of the factor they would take
/// more than the mass that the string has at its end (CBString::prepare() refuses that).
inline double bridge_end_level(double freq_hz, double bridge_fs) noexcept {
  if (!(bridge_fs > 0.0)) return 1.0;
  const double x = std::numbers::pi * std::fmin(freq_hz / bridge_fs, 0.3628);
  return x / std::sin(x);
}

/// Configure a Craig-Bampton string: modes, interior weights at positions (fractions of
/// L), the beta coupling weights and the boundary constants. Calls prepare(). Fails before
/// touching the string when configure_string_modes would (see there); prepare() reports
/// Status::unstable only for inconsistent Craig-Bampton matrices.
///
/// positions must hold exactly interior_ports() entries (else invalid_argument); psi_i = x_i. The
/// constants are the overview's, written as those expressions (a test compares M_bb and K_bb with ==); each
/// beta weight is M_qb,n times bridge_end_level at bridge_fs [Hz], the bridge's rate. The keys pass theirs.
/// Without it the weights are the reduced model's own, for whoever wants that model alone.
/// Returns prepare()'s status (not_ready for a string that is not initialized). Plan time.
template <class T>
Status configure_cb_string(CBString<T>& str, const StringPhysics& s, std::span<const double> positions,
                           double bridge_fs = 0.0) noexcept {
  if (static_cast<int>(positions.size()) != str.interior_ports()) return Status::invalid_argument;
  ModalBank<T>& bank = str.bank();
  // 1. The fixed-interface modes and the interior point weights.
  if (Status st = configure_string_modes(bank, s, positions); st != Status::ok) return st;
  const double mu = string_mu(s);
  const double L = s.length_m;
  // 2. Beta's weights M_qb,n = mu L (-1)^(n+1) / (n pi), signs alternating: the sign pattern decides
  //    how much of an interior force reaches the bridge within a step ("Craig-Bampton coupling G
  //    matches the analytic constraint-mode series" fails on a pattern of one sign). Each at its level for
  //    the bridge's rate.
  for (int k = 0; k < bank.modes(); ++k) {
    const int n = k + 1;
    const double sign = (n % 2 == 1) ? 1.0 : -1.0;
    const double level = bridge_end_level(string_mode_freq(s, n), bridge_fs);
    bank.set_weight(str.beta_port(), k, mu * L * sign / (n * std::numbers::pi) * level);
  }
  // 3. M_bb = mu L / 3, K_bb = T / L, and psi_i = x_i; then the string's prepare(), which checks them.
  str.set_boundary(mu * L / 3.0, s.tension_n / L);
  for (std::size_t i = 0; i < positions.size(); ++i) str.set_psi(static_cast<int>(i), positions[i]);
  return str.prepare();
}

// ===========================================================================================================
// Ports over a span, and the warping compensation of a loss port
// ===========================================================================================================

/// Mode shape sin(n pi x) averaged over the span [x - h, x + h] (fractions of L, h = half the
/// span): sin(n pi x) sin(n pi h) / (n pi h), or sin(n pi x) for h = 0.
///
/// The mean of sin(n pi u) over the span, in closed form (written !(h > 0), so a NaN h takes the point
/// value). Test: "Dampers review: the felt's span weights, psi and c against their definitions"
/// (against a midpoint rule, to 1e-9).
inline double span_averaged_weight(int n, double x, double h) noexcept {
  const double a = n * std::numbers::pi;
  if (!(h > 0.0)) return std::sin(a * x);
  return std::sin(a * x) * std::sin(a * h) / (a * h);
}

/// Root mean square of the mode shape sin(n pi x) over the span [x - h, x + h] (fractions of L, h = half the
/// span), with the sign of its average (span_averaged_weight); sin(n pi x) for h = 0.
///
/// The mean of sin^2(n pi u) over the span is (1 - cos(2 n pi x) sin(2 n pi h) / (2 n pi h)) / 2. It is what
/// one partial loses to a felt that resists the string along its whole length: c times this square times the
/// partial's speed squared. The average misses the part that turns the string: at an eighth of the string,
/// where a piano's dampers lie, the 8th partial's average is zero however long the felt is. (Written !(h >
/// 0), so a NaN h takes the point value.) Test: "the damper's weights: the root mean square over the felt,
/// its signs, and what they leave of the push that reaches the bridge".
inline double span_rms_weight(int n, double x, double h) noexcept {
  const double a = n * std::numbers::pi;
  if (!(h > 0.0)) return std::sin(a * x);
  const double square = 0.5 * (1.0 - std::cos(2.0 * a * x) * std::sin(2.0 * a * h) / (2.0 * a * h));
  return std::copysign(std::sqrt(std::fmax(square, 0.0)), span_averaged_weight(n, x, h));
}

/// The partials whose weight at a felt changes its sign against span_rms_weight's (span_rms_signs).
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
///   G = sum_n w_n u_n - x,   u_n = 2 (-1)^(n+1) / (n pi) x_n / tan x_n,   x_n = pi f_n / fs
///
/// (n over the string's partials; x_n / tan x_n is cos x_n, of the step, times bridge_end_level) within the
/// same sample. For the shapes at one point the sum is x, to a rest: a string is too slow to carry
/// a push over that way at once. For a felt's root mean squares it is not: up to 16% of the push is there at
/// once. So the free signs are turned one after the other, each time the one that brings G nearest to zero,
/// until none helps. G is then at most 0.35% on half of the piano's damped keys and 4% on any, at 44.1
/// to 96 kHz (in a key that takes K sub-steps the cosine is the sub-step's, of pi f_n / (K fs)).
/// (ADR-0016 will add a partial that takes the rest.)
///
/// The signs are chosen at 48 kHz, whatever rate the string will be stepped at, so that a string's row of
/// numbers does not depend on the rate; at 44.1 to 96 kHz they serve as well. Plan time.
SpanSigns span_rms_signs(const StringPhysics& s, double position, double h) noexcept;

/// Put interior port `port` of a configured string on a contact of width_m [m] centred at `position` (a
/// fraction of L) that pushes the string, a hammer's felt: its modal weights become the
/// mode shapes averaged over the span (span_averaged_weight) and psi the span's mean of x / L, which is
/// `position`. Then prepare(). invalid_argument, changing nothing, for a port out of range, or unless
/// the span lies inside the string (0 < position - h, position + h < 1, h = width_m / (2 L)) with
/// width_m >= 0 finite.
///
/// Returns prepare()'s status otherwise. A width of 0 gives the point weights (span_averaged_weight's
/// h = 0). Plan time (StringKey, BridgeKey and KeyChord call it for the hammer's port of a hammer with a
/// width). A felt that takes energy, a damper's, is set_loss_span_port's.
template <class T>
Status set_span_port(CBString<T>& str, const StringPhysics& s, int port, double position,
                     double width_m) noexcept {
  // 1. Refuse, changing nothing: a bad port, a position or width that is not finite, a negative width
  //    (each bound written !(x >= 0), so a NaN fails it), then a span reaching past either end.
  if (port < 0 || port >= str.interior_ports() || !std::isfinite(position) || !(width_m >= 0.0) ||
      !std::isfinite(width_m))
    return Status::invalid_argument;
  const double h = 0.5 * width_m / s.length_m;
  if (!(position - h > 0.0) || !(position + h < 1.0)) return Status::invalid_argument;
  // 2. The span-averaged weights; psi, linear in x, averages to the centre.
  ModalBank<T>& bank = str.bank();
  for (int k = 0; k < bank.modes(); ++k) bank.set_weight(port, k, span_averaged_weight(k + 1, position, h));
  str.set_psi(port, position);
  return str.prepare();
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
  if (const Status st = set_span_port(str, s, port, position, width_m); st != Status::ok) return st;
  const double h = 0.5 * width_m / s.length_m;
  const SpanSigns signs = span_rms_signs(s, position, h);
  ModalBank<T>& bank = str.bank();
  for (int k = 0; k < bank.modes(); ++k)
    bank.set_weight(port, k, signs.of(k + 1) * span_rms_weight(k + 1, position, h));
  return str.prepare();
}

/// Scale the weights of a loss element's port (a dashpot: CBString's) for the trapezoidal rule:
/// w_n *= sqrt(1 + (T Omega_n / 2)^2), Omega_n the mode's mapped frequency sqrt(stiffness / mass).
/// The pole-matched modes are exact alone, but a loss coupled through a port moves a pole at
/// mapped frequency Omega in z as if scaled by 1 / (1 + (T Omega / 2)^2); the factor undoes that
/// for the diagonal of the loss, as the per-mode loss's Delta Sigma_n (1 + (T Omega_n / 2)^2) does
/// (ADR-0002 Q3). Damped T60 errors of the placeholder damper table against the exact damped string
/// fall from up to 173% (partials 1-12 of the top octave) to at most 0.24% (3.3% over every
/// partial; test_dampers.cpp, [decay]). The port's flow then is no physical velocity: use it for a
/// loss element only. Call prepare() afterwards (the string's prepare() for a CBString).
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

}  // namespace pm
