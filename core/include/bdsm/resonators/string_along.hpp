#pragma once
// -- Resonators / StringAlong: a string along itself, the stiff rod by which it holds its bridge ------------
// OBJECT:    what a string is in the direction of its own length: how hard it is to lengthen, what it
//            weighs, what it loses, its partials there; and the engine's string (cb_string.hpp) that is
//            made from these numbers. Nothing strikes or damps it in this direction. Only its end on the
//            bridge moves it, and it pulls back.
// INVARIANT: held out by u for long it pulls E A u / L. To any other move of its end it answers as the
//            continuous rod does; up to a third of the limit on its partials the two differ by 1 % and the
//            loss factor at the most, of the answer itself or, where that goes through nothing, of what a
//            rod without a far end would pull. n strings as one have n times the stiffness and the mass,
//            the same partials and the same losses.
// ENFORCED:  test: test_string_along.cpp ("its numbers are the rod's": the couplings against their
//            integrals, the answer of its end against E A kappa cot(kappa L); "its step answers as the
//            rod does"; "strings as one"; the refusals).
// SEE:       ADR-0009 2, 6 and 13 (what it does to the sound, and where its losses come from);
//            string_modes.hpp (the same string across); cb_string.hpp (the step, the energy and their
//            proof); assemblies/loop_sources.hpp (which strings of a piano have it).
//
// To a touch from the side a string gives way easily. Along itself it is a thin rod of steel that is held
// at its far end. A Steinway B's A0 pulls there with 275 newtons for every millimetre that the bridge goes
// away from it, and all 236 strings together with some 140,000, struck or not, damped or not. So the
// strings hold their bridge, and every note of the piano is heard through a bridge that is held so.
//
// The equation. With x from the far end to the bridge and w how far the string is displaced along itself:
//
//   mu w_tt = E A w_xx,    w(0, t) = 0,    w(L, t) = u(t), the bridge
//
// That is the equation of a string across, with E A in the place of its tension. So what helps there helps
// here: a straight line that follows the bridge, and on it the partials between two ends that stand still,
//
//   w = u x / L + sum_k w_k sin(k pi x / L)
//
//   f_k  = k c / (2 L),  c = sqrt(E A / mu)     c: how fast sound runs along the string
//   m_k  = mu L / 2                             a partial's mass
//   M_k  = mu L (-1)^(k+1) / (k pi)             its inertial coupling to the end
//   M_bb = mu L / 3,     K_bb = E A / L         the end's own mass, and its spring
//
// These are all the numbers that a CBString wants, so it is one: without a port for a hammer or a damper.
//
// Sound runs along plain steel at 5,050 m/s. The winding of a bass string weighs and does not hold, for a
// coil of wire is a soft spring: along A0 it is 1,460 m/s. The first partial along lies at 486 Hz on the
// B's A0, at 3.8 kHz on C4 and at 52 kHz on C8.
//
// Which partials. Those below a limit that the caller sets. For the piano it is 9 kHz: so far the points on
// its bridges tell the strings' ends apart in this direction. The others are not there, but they weigh:
// below its pitch a partial follows the end like a mass. That mass is what M_bb has beyond the sum of
// M_k^2 / m_k over the partials that are there, and CBString keeps it at the end. A short string has no
// partial at all below the limit. Then it is a spring with a mass on it. As a bank cannot be empty, it gets
// one partial that hangs on nothing and never moves.
//
// What it loses. All partials along have the same loss factor eta = 2 sigma_k / omega_k:
//
//   eta = kAlongSteel + kAlongWinding (if it is wound) + 2 kAlongEnds E A / L
//
// the steel's own loss, the rubbing of the winding's turns, and what the string's ends take, by the law
// that they have across (string_modes.hpp), with E A for the tension. The ends take the most: eta is 0.007 at
// A0, 0.005 at C4 and 0.04 at C8. Nobody has measured it; ADR-0009 (13) says how much hangs on it.
//
// Strings as one. The strings of a key end side by side, on a bridge that is stiff over so short a way. If
// they are taken to move together, they are one string of n times the stiffness and n times the mass.
//
// Not here: the stretch that a loud string has from its motion across, which pulls along it (ADR-0009 3).

#include "bdsm/config.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/string_modes.hpp"

namespace bdsm {

/// The loss factor of the steel along itself, as in bending, with its crystal's part (string_modes.hpp's
/// law).
inline constexpr double kAlongSteel = 3.5e-4;
/// What the turns of a winding add to it: a guess (ADR-0009 13).
inline constexpr double kAlongWinding = 1.0e-3;
/// What a string's ends take [m/N]: the loss factor that they add is twice this times E A / L.
inline constexpr double kAlongEnds = 1.0e-8;

/// A string along itself, or some strings as one: the overview's numbers. A value; plan time.
struct StringAlong {
  double hold_n = 0.0;     ///< E A [N]: its pull for a stretch by its own length
  double mass_kg_m = 0.0;  ///< mu, its core and its winding [kg/m]
  double length_m = 0.0;   ///< L, from the far end to the bridge
  double loss = 0.0;       ///< eta, the loss factor of all partials

  /// Its first partial's frequency [Hz]; partial k has k times as much.
  [[nodiscard]] double first_hz() const noexcept;
  /// K_bb, its end's spring [N/m].
  [[nodiscard]] double spring_n_m() const noexcept { return hold_n / length_m; }
  /// All numbers are finite, stiffness, mass and length above 0 and the loss factor from 0 to below 1.
  [[nodiscard]] bool valid() const noexcept;
};

/// The most partials along that a string may have. The piano's have 18 at the most, below 9 kHz.
inline constexpr int kMostAlong = 64;

/// The string `s` along itself, or `strings` like it as one. Not valid() if s has no size or weight.
[[nodiscard]] StringAlong string_along(const StringPhysics& s, int strings = 1) noexcept;

/// How many partials it has below top_hz, 0 to kMostAlong. 0 for a string that is not valid().
[[nodiscard]] int along_partials(const StringAlong& s, double top_hz) noexcept;
/// The modes of its bank: as many, but one at least (the overview, "Which partials").
[[nodiscard]] inline int along_modes(const StringAlong& s, double top_hz) noexcept {
  const int n = along_partials(s, top_hz);
  return n > 0 ? n : 1;
}

/// Makes `str`, which has been initialized with along_modes(s, top_hz) modes, no interior port and the rate
/// at which its bridge is stepped, the string `s` along itself, and prepares it. Plan time.
///
/// invalid_argument for another number of modes or ports, a string that is not valid(), and a limit that is
/// not above 0 or beyond 0.45 of the rate; what CBString::prepare() says of numbers that are no string's.
Status configure_string_along(CBString<double>& str, const StringAlong& s, double top_hz) noexcept;

}  // namespace bdsm
