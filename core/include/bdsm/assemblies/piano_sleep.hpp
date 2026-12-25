#pragma once
// -- Assemblies / PianoSleep: how loud what a piano still holds can become ----------------------------------
// OBJECT:    the bound a piano falls asleep by (piano.hpp): from two numbers, the energy its coupled system
//            still stores and the energy its network does, the loudest sample either channel can give from
//            now on, whatever that energy does in the meantime; and the level below which that is silence.
// INVARIANT: once silent() has said yes twice, asked as "The filter between them" says, and as long as
//            nothing is played (no hammer in flight, no effort from outside, no pedal in the case), no later
//            sample of a channel is louder than `silence`: a proof, below, with nothing measured in it; to
//            the rounding of the steps it speaks about. NaN, in a state or in the bound, is never silent.
// ENFORCED:  test: test_piano_sleep.cpp's "the board's loudest state stays below its bound", "the drive that
//            fills the network best stays below its bound", "the filter before the network gives back at
//            most what it was given", "a piano that may sleep is never heard again" and "what is not a number
//            is not silent"; static: BDSM_NONBLOCKING (config.hpp).
// SEE:       piano.hpp ("Sleep": when it asks, and what falling asleep is); bridge.hpp (radiate(): the mics'
//            sum); fdn_tail.hpp (the network, its floor on the losses); fdn_drive.hpp (the high-pass between
//            them); ADR-0002 3.1, the note of 2026-12-23 (the piano sleeps as a whole).
//
// When the last key has been let go, a piano does not stop: it dies away. The dampers take most of the sound
// in half a second. What is left are the partials that have a node under their damper, the strings above the
// dampers, and the low modes of the board, each a little quieter every second and none of them ever at zero.
// A model that follows them computes numbers that nobody hears, for as long as the program runs. At some
// point it may stop and set everything to rest. The question is when.
//
// Listening to the output does not answer it. Two partials that beat against each other can be silent
// together now and be back in a second. What does answer it is the energy. Nothing in an unplayed piano makes
// energy: every step of the coupled system ends with at most the energy it began with (ADR-0001 7; the audits
// of test_piano.cpp hold every step to that). So if a given energy cannot make a loud sound in any
// arrangement at all, then neither can anything the piano will ever do with it.
//
// The rest of this page finds the loudest arrangement. The names: E_c is the energy of the coupled system
// (the board, its high-band elements, strings, hammers and felts: Cluster::energy()), E_f that of the network
// (FdnTail::energy()), both now; j is a channel, and m its mic.
//
// The board. A mic hears the board's modes by their accelerations and velocities, which radiate() forms from
// the velocities v of this step and v' of the last (T is the step, A and R the mode's two weights):
//
//   p = sum_n A_n (v_n - v'_n) / T + R_n (v_n + v'_n) / 2
//     = sum_n (A_n / T + R_n / 2) v_n - sum_n (A_n / T - R_n / 2) v'_n .
//
// Whatever else moves, the modes' kinetic energy sum_n m_n v_n^2 / 2 is part of E_c. Of all velocities with
// sum_n m_n v_n^2 <= 2 E_c the one along w_n / m_n makes sum_n w_n v_n largest, and that is (Cauchy-Schwarz)
//
//   |sum_n w_n v_n| <= sqrt(sum_n w_n^2 / m_n) sqrt(2 E_c) .
//
// Used once for each of the two sums, this gives |p| <= a sqrt(E_c). It asks nothing of the strings, the
// felts or the bridge except that their energy is not negative, so it holds for whatever will hang on the
// board. It is not tight: it lets a mode turn round completely within one sample, as only a mode near half
// the sample rate could. On the stand-in, whose modes end at 1.5 kHz, a is 42 times what a bound from the
// equations of motion gives, with every string's mass and stiffness in it, and the piano's whole bound 12
// times (measured 2026-12-23). That is 22 dB, which a piano that dies away loses in four or five seconds:
// the price of a bound that cannot be wrong about the strings, since it does not mention them.
//
// The network. Its lines hold samples; the energy of a sample x is T x^2, and a mic's tap adds up the newest
// sample of every line with weights c_i. While nothing drives it, it cannot gain energy either, so its tap
// stays below |c| sqrt(E_f / T).
//
// But it is driven, by what the board's high-band elements absorb. That is energy the coupled system loses,
// so all of it together is at most E_c. The network can still make more of it than E_c: a drive that comes in
// step with what is already going round adds to it as amplitudes add, not as energies do. How much more is
// limited by what the lines lose on every pass. Let line i pass at most the share g_i of any signal
// (FdnTail::target_gain(i, 0), its loss at the floor frequency; the filters pass less everywhere), g the
// largest of them, u the drives and y what comes back into the lines, which then hold w = y + u. Take the sum
// of the squares over all lines and all samples up to now. What came out of the lines went in before, except
// what they still hold, so with S for these sums and H for the held samples' own,
//
//   S(y) <= g^2 (S(w) - H),      S(w) = S(y + u) <= S(y) / g^2 + S(u) / (1 - g^2) .
//
// The second is (a + b)^2 <= (1 + e) a^2 + (1 + 1/e) b^2 with e = 1 / g^2 - 1. Put the first into it, and
// S(w) cancels:
//
//   H <= S(u) / (1 - g^2) .
//
// So a joule of drive leaves at most 1 / (1 - g^2) joules in the lines, however it comes; the newest samples
// are among them. The drive is the elements' absorbed power after a high-pass that amplifies nothing, hence
// T S(u) <= E_c, and the network's part at the mic is at most
//
//   d (sqrt(E_f) + sqrt(E_c / (1 - g^2))),      d = |gain_j| |c| / sqrt(T) .
//
// Together. Both parts at their loudest at the same moment, with the same sign:
//
//   |y_j| <= gain [ (a_j + d_j / sqrt(1 - g^2)) sqrt(E_c) + d_j sqrt(E_f) ] .
//
// PianoLoudness keeps the two factors; plan time works them out once (piano_loudness).
//
// The filter between them. The high-pass holds a little of what is passing through it, and neither energy
// counts that: an impulse has left a third of itself inside when the next sample comes. So the piano asks
// twice, 50 ms apart, and the second time it gives E_c as the first look found it. What the filter held at
// the first look has died away by the second, at 3.6 nepers a millisecond with its corner at 1.5 kHz (its
// slowest pole): 1500 dB in 50 ms, 300 in the 10 ms that are the least a spec may ask for. What it has taken
// in since, the coupled system has lost since. So whatever still comes out of it, and whatever that system
// will lose from now on, is together at most the energy that system had at the first look: a filter that
// amplifies nothing gives back no more than it was given.
//
// What it leaves out. The case is a body of its own with a bound and a sleep of its own (case_noise.hpp). And
// a network without losses (g = 1) is never silent: the bound is infinite, and the piano does not sleep.
//
// Not here: when the piano asks and what it does with the answer (piano.hpp).

#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/fdn_tail.hpp"
#include "bdsm/resonators/mode_design.hpp"

namespace bdsm {

/// The most each channel can give per square root of the energy left, and what counts as silence (the
/// overview). A value type: piano_loudness() fills it at plan time, the audio thread asks silent().
struct PianoLoudness {
  static constexpr int kChannels = 2;  ///< the piano's output channels
  /// Per channel, for the coupled system's energy E_c: the board's own sound and what it can still drive the
  /// network to, gain (a + d / sqrt(1 - g^2)) [full scale per sqrt(J)]. Infinity: a network without losses.
  double coupled[kChannels] = {};
  /// Per channel, for the network's own energy E_f: gain d [full scale per sqrt(J)].
  double network[kChannels] = {};
  /// The level that counts as silence, a fraction of full scale (10^(-110 / 20) = 3.2e-6 by default).
  double silence = 0.0;

  /// The loudest any later sample of channel j can be [fraction of full scale], from the energies stored now
  /// [J]. NaN for an energy that is not a number, or for none at all under an infinite bound.
  [[nodiscard]] double loudest(int j, double coupled_j, double network_j) const noexcept BDSM_NONBLOCKING {
    return coupled[j] * std::sqrt(coupled_j) + network[j] * std::sqrt(network_j);
  }
  /// Whether nothing the piano still holds can be heard on any channel, now or later.
  [[nodiscard]] bool silent(double coupled_j, double network_j) const noexcept BDSM_NONBLOCKING {
    for (int j = 0; j < kChannels; ++j)
      if (!(loudest(j, coupled_j, network_j) <= silence)) return false;  // so written that a NaN is loud
    return true;
  }
};

/// The bound a of the board's own sound at mic `mic` [Pa per sqrt(J)] (the overview, "The board"): at sample
/// rate fs, for any system that stores at least the kinetic energy of board d's modes. That energy is of the
/// mass a mode is stepped with, which its role can make another than the description's
/// (ModeRole::quasistatic: down to a twentieth just below half the rate). Infinity for a board that no bank
/// can be made of. Plan time, O(modes).
[[nodiscard]] inline double board_loudness(const BoardDescription& d, int mic, double fs) noexcept {
  const auto n = static_cast<std::size_t>(d.modes);
  const std::size_t row = static_cast<std::size_t>(mic) * n;
  double now = 0.0;   // sum of (A fs + R / 2)^2 / m: the weights of this step's velocities
  double last = 0.0;  // sum of (A fs - R / 2)^2 / m: of the last one's
  for (std::size_t i = 0; i < n; ++i) {
    ModeCoeffs c;
    const ModeRole role = d.role.empty() ? ModeRole::plain : d.role[i];
    if (design_resonant_mode(d.freq_hz[i], d.decay_per_s[i], d.mass_kg[i], fs, role, c) != Status::ok)
      return std::numeric_limits<double>::infinity();
    const double accel = d.mic_accel[row + i] * fs;
    const double half = 0.5 * d.mic_vel[row + i];
    now += (accel + half) * (accel + half) / c.mass;
    last += (accel - half) * (accel - half) / c.mass;
  }
  return std::numbers::sqrt2 * (std::sqrt(now) + std::sqrt(last));
}

/// The most energy a network can come to hold for each joule it is driven with, 1 / (1 - g^2) (the overview,
/// "The network"); infinity for one without losses. Plan time, O(lines).
template <class T>
[[nodiscard]] double network_build_up(const FdnTail<T>& network) noexcept {
  double g = 0.0;
  for (int i = 0; i < network.lines(); ++i) g = std::fmax(g, network.target_gain(i, 0.0));
  return g < 1.0 ? 1.0 / ((1.0 - g) * (1.0 + g)) : std::numeric_limits<double>::infinity();
}

/// The bound d / |gain_j| of the network's tap at mic `mic` for the energy it holds: |c| / sqrt(T)
/// [sqrt(W) per sqrt(J)]. Plan time, O(lines).
template <class T>
[[nodiscard]] double network_loudness(const FdnTail<T>& network, int mic, double fs) noexcept {
  double taps = 0.0;
  for (int i = 0; i < network.lines(); ++i) taps += network.mic_tap(mic, i) * network.mic_tap(mic, i);
  return std::sqrt(taps * fs);
}

/// The bound of a piano whose channel j hears mic mic[j] of board d and, network_gain[j] times, that mic's
/// tap of `network` (null: it has none), everything times `gain` [full scale per Pa]; below silence_dbfs it
/// is silent. Plan time.
template <class T>
[[nodiscard]] PianoLoudness piano_loudness(const BoardDescription& d,
                                           const int (&mic)[PianoLoudness::kChannels],
                                           const FdnTail<T>* network,
                                           const double (&network_gain)[PianoLoudness::kChannels],
                                           double gain, double fs, double silence_dbfs) noexcept {
  PianoLoudness l;
  l.silence = std::pow(10.0, silence_dbfs / 20.0);
  for (int j = 0; j < PianoLoudness::kChannels; ++j) {
    l.coupled[j] = std::fabs(gain) * board_loudness(d, mic[j], fs);
    if (network == nullptr) continue;
    l.network[j] = std::fabs(gain * network_gain[j]) * network_loudness(*network, mic[j], fs);
    // A network the mix does not take (level_scale 0) is not heard, lossless or not.
    if (l.network[j] > 0.0) l.coupled[j] += l.network[j] * std::sqrt(network_build_up(*network));
  }
  return l;
}

}  // namespace bdsm
