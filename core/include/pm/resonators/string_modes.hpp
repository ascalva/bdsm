#pragma once
// Stiff string with hinged ends: mode table and Craig-Bampton matrices.
// DESIGN.md "Piano assembly / Strings"; ADR-0001 section 3.1.
//
//   f_n = n f0 sqrt(1 + B n^2),  f0 = sqrt(T/mu) / (2L),  B = pi^3 E d^4 / (64 T L^2)
//   f_1^2 = (T + K) / (mu (2L)^2),  K = B T = pi^3 E d^4 / (64 L^2)   (stiff first partial)
//   sigma_n = b1 + b2 omega_n^2
//   phi_n = sin(n pi x / L), m_n = mu L / 2, M_qb,n = mu L (-1)^(n+1) / (n pi)
//   M_bb = mu L / 3, K_bb = T / L, psi = x / L
//
// f_n, and the tuning helpers below, are the isolated string's: both ends rigid. On a
// compliant bridge (the Craig-Bampton boundary) the partials move: a spring-like bridge
// reactance flattens them and a mass-like one sharpens them (piano_tables.hpp).

#include <cmath>
#include <numbers>
#include <span>

#include "pm/config.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/mode_design.hpp"

namespace pm {

struct StringPhysics {
  double length_m = 0.62;            ///< speaking length L
  double core_diameter_m = 1.05e-3;  ///< d (sets the bending stiffness)
  double density_kg_m3 = 7850.0;     ///< core material density
  double youngs_pa = 2.0e11;         ///< core Young's modulus E
  double tension_n = 700.0;          ///< T
  double winding_mass_kg_m = 0.0;    ///< extra mass per length of a winding (0 for plain strings)
  double b1 = 0.5;                   ///< frequency-independent loss [1/s]
  double b2 = 1.0e-9;                ///< frequency-dependent loss [s]
  /// Modes are kept while f_n < min(max_freq_hz, 0.45 fs), up to max_modes. A string whose
  /// fundamental is not below that limit keeps no mode and cannot be built at that fs.
  double max_freq_hz = 16000.0;
  int max_modes = 96;  ///< mode cap per polarization
};

/// Linear density mu [kg/m]: core plus winding.
double string_mu(const StringPhysics& s) noexcept;
/// Fundamental of the flexible string f0 [Hz].
double string_f0(const StringPhysics& s) noexcept;
/// Inharmonicity coefficient B.
double string_inharmonicity(const StringPhysics& s) noexcept;
/// Bending term K = B T = pi^3 E d^4 / (64 L^2) [N]: f_1^2 = (T + K) / (mu (2L)^2).
double string_bending_term_n(const StringPhysics& s) noexcept;
/// Frequency of mode n (1-based) [Hz].
double string_mode_freq(const StringPhysics& s, int n) noexcept;
/// Decay rate of mode n [1/s].
double string_mode_decay(const StringPhysics& s, int n) noexcept;
/// Number of modes kept at sample rate fs: the n >= 1 with f_n < min(max_freq_hz, 0.45 fs),
/// at most max_modes. 0 when not even the fundamental fits, when the physics give no
/// finite frequency or when fs is not finite and positive: no string can be built then.
int string_mode_count(const StringPhysics& s, double fs) noexcept;
/// Tension that tunes the flexible string to f0_hz with the given geometry (its stiff first
/// partial then sits at f0_hz sqrt(1 + B)).
double string_tension_for_f0(const StringPhysics& s, double f0_hz) noexcept;
/// Tension that tunes the stiff string's first partial to f1_hz with the given geometry:
/// T = mu (2 L f1)^2 - K. Not positive when bending alone puts f_1 at or above f1_hz.
double string_tension_for_f1(const StringPhysics& s, double f1_hz) noexcept;
/// Linear density that tunes the stiff string's first partial to f1_hz at its tension
/// (sizes a bass winding): mu = (T + K) / (2 L f1)^2.
double string_mu_for_f1(const StringPhysics& s, double f1_hz) noexcept;
/// The same string retensioned so that its first partial moves by cents:
/// T' + K = (T + K) 2^(cents / 600). B falls as 1/T; K is unchanged. 0 cents is the identity.
StringPhysics string_detuned(const StringPhysics& s, double cents) noexcept;
/// True when every field is finite (max_freq_hz may be +inf) and in its physical range:
/// L, T, mu and max_freq_hz > 0; d, density, E, winding mass, b1 and b2 >= 0; max_modes >= 1.
bool string_physics_valid(const StringPhysics& s) noexcept;

/// Fill a ModalBank with the string's modes and point weights sin(n pi x_i) at
/// positions x_i (fractions of L) for ports 0..positions.size()-1. Every mode is designed
/// and checked first, so a failure (invalid_argument for a mode at or above Nyquist, a
/// negative decay or a non-finite position) leaves the bank untouched.
template <class T>
Status configure_string_modes(ModalBank<T>& bank, const StringPhysics& s,
                              std::span<const double> positions) noexcept {
  const double mu = string_mu(s);
  const double m_n = 0.5 * mu * s.length_m;
  const int n_modes = bank.modes();
  if (static_cast<int>(positions.size()) > bank.ports()) return Status::invalid_argument;
  for (const double x : positions)
    if (!std::isfinite(x)) return Status::invalid_argument;
  for (int k = 0; k < n_modes; ++k) {  // check pass: nothing is written until every mode designs
    ModeCoeffs c;
    const int n = k + 1;
    if (const Status st =
            design_resonant_mode(string_mode_freq(s, n), string_mode_decay(s, n), m_n, bank.fs(), c);
        st != Status::ok)
      return st;
  }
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

/// Configure a Craig-Bampton string: modes, interior weights at positions (fractions of
/// L), the beta coupling weights and the boundary constants. Calls prepare(). Fails before
/// touching the string when configure_string_modes would (see there); prepare() reports
/// Status::unstable only for inconsistent Craig-Bampton matrices.
template <class T>
Status configure_cb_string(CBString<T>& str, const StringPhysics& s,
                           std::span<const double> positions) noexcept {
  if (static_cast<int>(positions.size()) != str.interior_ports()) return Status::invalid_argument;
  ModalBank<T>& bank = str.bank();
  if (Status st = configure_string_modes(bank, s, positions); st != Status::ok) return st;
  const double mu = string_mu(s);
  const double L = s.length_m;
  for (int k = 0; k < bank.modes(); ++k) {
    const int n = k + 1;
    const double sign = (n % 2 == 1) ? 1.0 : -1.0;
    bank.set_weight(str.beta_port(), k, mu * L * sign / (n * std::numbers::pi));
  }
  str.set_boundary(mu * L / 3.0, s.tension_n / L);
  for (std::size_t i = 0; i < positions.size(); ++i) str.set_psi(static_cast<int>(i), positions[i]);
  return str.prepare();
}

/// Mode shape sin(n pi x) averaged over the span [x - h, x + h] (fractions of L, h = half the
/// span): sin(n pi x) sin(n pi h) / (n pi h), or sin(n pi x) for h = 0.
inline double span_averaged_weight(int n, double x, double h) noexcept {
  const double a = n * std::numbers::pi;
  if (!(h > 0.0)) return std::sin(a * x);
  return std::sin(a * x) * std::sin(a * h) / (a * h);
}

/// Put interior port `port` of a configured string on a contact of width_m [m] centred at
/// `position` (a fraction of L), such as a damper felt (ADR-0002 Q3): its modal weights become
/// the mode shapes averaged over the span (span_averaged_weight) and psi the span's mean of x / L,
/// which is `position`. Then prepare(). invalid_argument, changing nothing, for a port out of
/// range, or unless the span lies inside the string (0 < position - h, position + h < 1, h =
/// width_m / (2 L)) with width_m >= 0 finite.
template <class T>
Status set_span_port(CBString<T>& str, const StringPhysics& s, int port, double position,
                     double width_m) noexcept {
  if (port < 0 || port >= str.interior_ports() || !std::isfinite(position) || !(width_m >= 0.0) ||
      !std::isfinite(width_m))
    return Status::invalid_argument;
  const double h = 0.5 * width_m / s.length_m;
  if (!(position - h > 0.0) || !(position + h < 1.0)) return Status::invalid_argument;
  ModalBank<T>& bank = str.bank();
  for (int k = 0; k < bank.modes(); ++k) bank.set_weight(port, k, span_averaged_weight(k + 1, position, h));
  str.set_psi(port, position);
  return str.prepare();
}

/// Scale the weights of a loss element's port (a dashpot: CBString's) for the trapezoidal rule:
/// w_n *= sqrt(1 + (T Omega_n / 2)^2), Omega_n the mode's mapped frequency sqrt(stiffness / mass).
/// The pole-matched modes are exact alone, but a loss coupled through a port moves a pole at
/// mapped frequency Omega in z as if scaled by 1 / (1 + (T Omega / 2)^2); the factor undoes that
/// for the diagonal of the loss, as the per-mode loss's Delta Sigma_n (1 + (T Omega_n / 2)^2) does
/// (ADR-0002 Q3). Damped T60 errors of the placeholder damper table against the exact damped string
/// fall from up to 187% (partials 1-12 of the top octave) to at most 0.21% (1.13% over every
/// partial; test_dampers.cpp, [decay]). The port's flow then is no physical velocity: use it for a
/// loss element only. Call prepare() afterwards (the string's prepare() for a CBString).
template <class T>
void warp_compensate_port(ModalBank<T>& bank, int port) noexcept {
  const double half_T = 0.5 * bank.step();
  for (int n = 0; n < bank.modes(); ++n) {
    const double x = half_T * std::sqrt(bank.stiffness(n) / bank.mass(n));
    bank.set_weight(port, n, bank.weight(port, n) * std::sqrt(fmadd(x, x, 1.0)));
  }
}

}  // namespace pm
