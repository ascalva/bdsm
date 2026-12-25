#pragma once
// The board frame (ADR-0002 4.1-4.3): the one frame the board descriptions (the stand-in, the
// synthetic board, M10's FEM tables), the two-axis bridge, the hammer and the output share.
// Every sign convention of the piano's board lives here; the other headers refer to it.
//
//   x  along the strings, from the agraffe toward the bridge;
//   y  across the strings, from A0 toward C8;
//   z = x cross y, the board normal. It points away from the strings: down in a grand seen
//      from the keyboard, so the strings, the bridge caps and the lid are on the -z side.
//
// Vertical. The board's deflection w and every vertical port velocity v_k are along +z: a
// mode's shape phi_n is its deflection along +z, and w_v,kn = (1/|G_k|) int_{G_k} phi_n ds.
//
// Horizontal. Segment k's axis is h_k = z cross s_k, s_k its mean string direction (h = +y,
// toward the treble, for strings along +x). The cap sits on the strings' side, at normal
// coordinate zeta = kCapZeta * l_k = -l_k (l_k = cap height + h/2). By Kirchhoff kinematics a
// point at zeta moves in-plane by -zeta grad w, so the cap moves by +l_k grad w and
//   w_h,kn = kRockingSign (s_r l_k / |G_k|) int_{G_k} h_k . grad phi_n ds,  kRockingSign = +1.
// ADR-0002 4.2 writes -l_k because its w points toward the cap (-z here).
//
// Strings. Each polarization attaches to its port with weight +1, so a string's vertical
// coordinate at the bridge is along +z and its horizontal one along +h_k: a string displaced
// along a direction pulls the cap that way (its tension), and the port force is the cap force.
//
// Hammer. It strikes from below the strings in a grand and pushes them away from the board,
// along -z, tilted toward +h_k for a positive horizontal fraction: with
// theta = hammer_tilt_rad(h_f) the push is
//   d = cos(theta) (kHammerVertical z) + sin(theta) h_k,   kHammerVertical = -1,
// and the contact row's string coefficients are -d (a contact's force on each port is minus
// its row coefficient times F >= 0): {(hammer, 1), (v-port, +cos theta), (h-port, -sin theta)}.
//
// The sign that matters physically is the cross admittance's against the tilt; flipping either
// one alone is the same as flipping h_f. At a partial the two polarizations form a
// near-degenerate pair coupled through the segment's 2 x 2 admittance Y (the high-band
// elements in Y_vv and Y_hh, none in Y_vh). Its two modes are the roots omega of
//   det((omega - omega_n) I - i c Y(omega)) = 0   (e^{i omega t}; c = (T/L)(1 + B n^2), and
//                                                  omega_n = 2 pi f_n + i sigma_n the string's own),
// each with Y at its own complex frequency and an eigenvector (x, y) of Y(omega) in (v, h). The
// push d = (-cos theta, sin theta) excites a mode by -x cos theta + y sin theta, so
//   |.|^2 = |x|^2 cos^2 theta + |y|^2 sin^2 theta - 2 Re(x conj y) sin theta cos theta:
// a mode is louder for the tilt of the sign of -Re(x conj y), at every output alike. The
// aftersound is the slower mode, the prompt the faster. Writing the vertical-like mode as
// (1, eps_v) and the horizontal-like one as (-eps_h, 1), the aftersound's louder tilt has the
// sign of Re(eps_h) where the horizontal-like mode is the slower, and of -Re(eps_v) where the
// vertical-like one is. To first order (weak coupling) both modes see Y at f_n,
// omega = omega_n + i c lambda, the eigenvectors are orthogonal (e^T e' = 0) and
// eps_v = eps_h = eps with
//   eps = Y_vh / (lambda_v - Y_hh) ~ Y_vh / (Y_vv - Y_hh)   (lambda_v the vertical-like
//                                                             eigenvalue; the second form to
//                                                             first order),
// so the prompt is quieter for the aftersound's louder tilt (at the modes' own frequencies
// nearly so: on the spruce board, below, the prompt is louder for it at MIDI 39 and 62, by at most
// 0.06 dB) and the aftersound's level against the prompt moves the aftersound's way.
//
// The examples here are the spruce board's: the board stand-in with a plate of plain spruce, and strings
// with the fitted loss of that time, the defaults until 2026-12-23 (tests/cpp/spruce_fixture.hpp). It has
// three times as many modes as today's, so more of its strings lie close to one, and test_wire.cpp holds
// the numbers on it.
//
// The horizontal-like mode is the slower while |eps| is small and Re(Y_vv - Y_hh) > 0, not
// always: with |eps| near 1 the pair is strongly mixed and either can be (the spruce
// board's MIDI 63: |eps| = 0.99, the vertical-like mode 7.9 s against 4.2 s; MIDI 74: 2.18 s
// against 2.15 s, too close for a distinct aftersound). ADR-0002 4.4's table calls the
// horizontal-like mode the aftersound on every key; its T60 ratios below 1 are keys where that
// mode is the faster.
// Y at f_n is not enough where Y moves fast near it, by a board mode within about its
// bandwidth: the spruce board's MIDI 35 has board mode 5 at 62.36 Hz (3.92 /s, 0.62 Hz above
// f1 = 61.74 Hz), and Re(eps) is +0.0058 at f1 but Re(eps_h) -0.0052 at the horizontal-like
// mode's own frequency, 0.07 Hz lower: the aftersound is 0.59 dB louder for -0.05 than for
// +0.05 in the engine and in the pair at its own frequencies (to first order 0.62 dB quieter).
// Re(eps) has the sign of Re Y_vh Re D + Im Y_vh Im D (D = Y_vv - Y_hh, first order): rho's,
// rho = Re Y_vh / sqrt(Re Y_vv Re Y_hh) (the modal part), only while the resistive product
// leads. On the spruce board at 48 kHz (one string, h_f = +-0.05; the pair at its own
// frequencies) the aftersound's louder tilt is against rho's sign on 11 of 88 keys, MIDI 35,
// 40, 43, 64, 75, 78, 81, 83, 84, 104 and 105, by 0.002 dB (105) to 4.95 dB (43). The top keys
// on that list (gaps below 0.02 dB) depend on the sample rate: at 44.1 kHz 106 and 107 join
// it, and at 88.2 and 96 kHz 102 and 103 replace 104 and 105; the nine from 35 to 84 are on it
// at every rate, and the rule itself holds at every rate. The engine agrees where
// test_wire measures it (35, 40, 63, 75, 81 and 83, within 0.08 dB) and, in sign, on all 84
// keys with a distinct aftersound (its hidden [wire-tilt-88]). ADR-0002 4.3's lumped pair
// (rho = +0.3: aftersound -66 dB, rho = -0.3: -57 dB) reads the same way once its w, toward the
// cap, is turned into this frame's (rho changes sign): there Re(eps) has rho's sign.
//
// Output. The far-field mics of a board description sit on either side (z > 0: under the board,
// z < 0: over it); a baffled plate's field on the -z side is the +z side's with the opposite sign.

#include <cmath>

namespace bdsm {

namespace board_frame {

/// The cap's normal coordinate per unit lever arm: zeta = kCapZeta * l (the strings' side).
inline constexpr double kCapZeta = -1.0;
/// Kirchhoff: a point at zeta moves in-plane by -zeta grad w, so the rocking weight is
/// kRockingSign * s_r * l * (h . grad phi): +1 in this frame.
inline constexpr double kRockingSign = -kCapZeta;
/// The hammer pushes the string along kHammerVertical * z (away from the board).
inline constexpr double kHammerVertical = -1.0;

}  // namespace board_frame

/// The hammer's tilt [rad] from the board normal in the segment frame, for a signed horizontal
/// fraction h in [-1, 1] (ADR-0002 4.3, amending ADR-0001 9.4):
///   theta = sign(h) atan2(|h|, 1 - |h|),
/// odd to the bit: hammer_tilt_rad(-h) == -hammer_tilt_rad(h) for every h, the zeros included.
/// For h >= 0 it is M2's atan2(h, 1 - h) exactly (+0.05: 3.01 degrees); M2's map was not odd
/// (-0.05 gave -2.73 degrees). theta > 0 tilts the push toward +h_k (board_frame above).
[[nodiscard]] inline double hammer_tilt_rad(double horizontal_fraction) noexcept {
  const double a = std::fabs(horizontal_fraction);
  return std::copysign(std::atan2(a, 1.0 - a), horizontal_fraction);
}

/// The hammer's push direction on the string in the board frame: components along z and h_k
/// (a unit vector). For h_f > 0: vertical -cos theta (away from the board), horizontal
/// +sin theta (toward +h_k).
struct HammerPush {
  double vertical = 0.0;
  double horizontal = 0.0;
};
[[nodiscard]] inline HammerPush hammer_push(double horizontal_fraction) noexcept {
  const double theta = hammer_tilt_rad(horizontal_fraction);
  return {board_frame::kHammerVertical * std::cos(theta), std::sin(theta)};
}

/// The high band's resistance R = 4 M / n (ADR-0002 5.1): the mean-value mobility of a board of
/// mass M [kg] with n modes per Hz above its bank. The one formula the board descriptions and
/// the bridge's defaults use, so their values agree to the bit.
[[nodiscard]] inline double high_band_resistance_kg_s(double plate_mass_kg,
                                                      double modal_density_per_hz) noexcept {
  return 4.0 * plate_mass_kg / modal_density_per_hz;
}

}  // namespace bdsm
