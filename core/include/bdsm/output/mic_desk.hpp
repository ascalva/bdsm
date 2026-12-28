#pragma once
// -- Output / MicDesk: several microphones mixed to two channels --------------------------------------------
// OBJECT:    MicStrip, what a player sets for one microphone at a mixing desk (level, pan, polarity, mute,
//            solo), and MicDesk, which adds the microphones' pressures into a left and a right channel by
//            those settings and glides from one setting to the next.
// INVARIANT: at rest a channel is the sum of the microphones' pressures times one number each, in their
//            order; a setting changes a number smoothly and never in a jump, unless nothing has been mixed
//            since prepare() or reset(); the result depends on the sample at which a setting is given, never
//            on the lengths of the blocks; a microphone that is not heard is not read, so nothing of it, no
//            NaN either, reaches a channel; nothing allocates or locks.
// ENFORCED:  test: test_mic_desk.cpp ("a strip is two numbers", "pan keeps the power", "the same bits
//            whatever the blocks", "a change glides, and arrives", "mute and solo", "refusals"); static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests where the compiler has it.
// SEE:       ADR-0007, section 6 (what each microphone has, and that these three move smoothly); fp.hpp
//            (fmadd). Before it: mic_filters.hpp (the pressures, once live microphones are in the engine).
//            Behind it: the instrument's own gain, and safety_limiter.hpp.
//
// A microphone in the piano's space gives one number a sample, the pressure p_m [Pa] at its place. A player
// wants two channels. So each microphone m gets two numbers, one for each side, and
//
//   left  = sum over m of  a_m p_m        a_m = +-g_m cos(x_m)       x_m = (1 + pan) pi / 4
//   right = sum over m of  b_m p_m        b_m = +-g_m sin(x_m)
//
// where g is the level as a factor, the sign is the polarity, and the pan goes from -1 (left) to 1 (right).
//
// Why cosine and sine. A sound that comes from both loudspeakers alike reaches a listener with the sum of
// their powers, a^2 + b^2. With this pair that sum is g^2 wherever the pan stands, so a microphone does not
// get louder or softer as it is moved across. In the middle each side has 1 / sqrt(2) of it, 3 dB less than a
// side has when it has everything. At the two ends the numbers are exactly 1 and 0: a microphone panned all
// the way leaves nothing on the other side.
//
// Mute and solo. A microphone is heard if it is not muted and if, while any microphone has its solo on, it is
// one of those. Not to be heard is to have a = b = 0. So a solo on one strip moves the numbers of all.
//
// How a number moves. By one-pole smoothing with time constant kSmoothingS, a sample at a time from the
// change on:
//
//   a <- a + s (target - a)               s = 1 - exp(-1 / (kSmoothingS fs))
//
// After 10 ms it has gone 63% of the way, after 46 ms 99%. That is quick enough for a mute and slow enough
// that no click is heard. A pan or a polarity goes the straight way too: turned round, a microphone fades
// through silence. Once a number is closer to its target than kArrived it is set to the target, so what has
// arrived is exactly what was asked for, and no difference shrinks for ever. A change that comes before the
// first sample applies at once, since nothing sounds that could click.
//
// What it costs: for each microphone one pass over the samples with two multiply-adds, and while its numbers
// move two more; a microphone that is not heard costs nothing.
//
// Not here: the travel times and the trims (the filters' delays; MicFilters::set_offset()); switching a
// microphone off, which saves its filters' work; the pairs' links, which are the interface's.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"

namespace bdsm::output {

/// What a player sets for one microphone. A plain value; the default is a microphone in the middle.
struct MicStrip {
  double level = 1.0;    ///< a factor on its pressure, 0 or more
  double pan = 0.0;      ///< from -1, all left, to 1, all right; beyond them as at them
  bool flipped = false;  ///< its polarity turned round
  bool mute = false;     ///< not heard
  bool solo = false;     ///< while any strip has this on, only those are heard

  /// Whether nothing differs.
  friend constexpr bool operator==(const MicStrip&, const MicStrip&) noexcept = default;
};

/// The desk (the overview). A small object without memory of its own; one thread at a time.
class MicDesk {
 public:
  static constexpr int kMics = 8;               ///< the most microphones
  static constexpr double kSmoothingS = 0.010;  ///< the time constant of every number's glide [s]
  static constexpr double kArrived = 1e-12;     ///< closer than this to its target, a number is there

  /// Off the audio thread: a desk for `mics` microphones at the sample rate fs [Hz], every strip at its
  /// default. invalid_argument, and nothing changes, for a rate that is no positive number or for less than
  /// one or more than kMics microphones.
  Status prepare(double fs, int mics) noexcept {
    if (!(fs > 0.0) || !std::isfinite(fs) || mics < 1 || mics > kMics) return Status::invalid_argument;
    smooth_ = 1.0 - std::exp(-1.0 / (kSmoothingS * fs));
    mics_ = mics;
    strip_.fill(MicStrip{});
    aim();
    reset();
    return Status::ok;
  }
  /// How many microphones; 0 before a prepare().
  [[nodiscard]] int mics() const noexcept BDSM_NONBLOCKING { return mics_; }

  /// Every number at its target, and the next setting without a glide, as after prepare(). The strips stay.
  void reset() noexcept BDSM_NONBLOCKING {
    for (Side& s : side_) s.now[0] = s.target[0], s.now[1] = s.target[1];
    fresh_ = true;
  }

  /// Microphone `mic` like this, from the next sample on, with a glide. Refused, nothing changing, for a
  /// microphone that does not exist and for a level or a pan that is no number or a level below 0
  /// (invalid_argument).
  Status set(int mic, const MicStrip& s) noexcept BDSM_NONBLOCKING {
    if (mic < 0 || mic >= mics_ || !(s.level >= 0.0) || !std::isfinite(s.level) || !std::isfinite(s.pan))
      return Status::invalid_argument;
    strip_[static_cast<std::size_t>(mic)] = s;
    aim();
    if (fresh_) reset();
    return Status::ok;
  }
  /// What was set last; the default for a microphone that does not exist.
  [[nodiscard]] MicStrip strip(int mic) const noexcept BDSM_NONBLOCKING {
    // mics_ is never above kMics, but GCC does not know that, and warns of a number that is.
    return mic >= 0 && mic < std::min(mics_, kMics) ? strip_[static_cast<std::size_t>(mic)] : MicStrip{};
  }

  /// The next n samples: in[m][i], the pressure at microphone m [Pa], is added into left[i] and right[i] by
  /// the strips. The rows of microphones that are not heard are not read.
  void mix(const double* const* in, double* left, double* right, int n) noexcept BDSM_NONBLOCKING {
    if (n <= 0) return;
    fresh_ = false;
    for (std::size_t m = 0; m < static_cast<std::size_t>(mics_); ++m) {
      Side& s = side_[m];
      const bool rests = s.now[0] == s.target[0] && s.now[1] == s.target[1];
      if (rests)
        hold(s, in[m], left, right, n);
      else
        glide(s, in[m], left, right, n);
    }
  }

 private:
  /// A microphone's two numbers, left and right.
  struct Side {
    double now[2] = {0.0, 0.0};     ///< a and b at the last sample
    double target[2] = {0.0, 0.0};  ///< where they are going
  };

  /// Every number's target, from all strips: a solo on one concerns the others.
  void aim() noexcept BDSM_NONBLOCKING {
    bool solo = false;
    for (std::size_t m = 0; m < static_cast<std::size_t>(mics_); ++m) solo = solo || strip_[m].solo;
    for (std::size_t m = 0; m < static_cast<std::size_t>(kMics); ++m) {
      const MicStrip& s = strip_[m];
      const bool heard = m < static_cast<std::size_t>(mics_) && !s.mute && (!solo || s.solo);
      const double g = heard ? (s.flipped ? -s.level : s.level) : 0.0;
      // The ends by themselves, since the cosine of the nearest double to pi / 2 is not 0.
      constexpr double kQuarterPi = 0.78539816339744830962;
      const double x = (1.0 + s.pan) * kQuarterPi;
      side_[m].target[0] = s.pan <= -1.0 ? g : s.pan >= 1.0 ? 0.0 : g * std::cos(x);
      side_[m].target[1] = s.pan <= -1.0 ? 0.0 : s.pan >= 1.0 ? g : g * std::sin(x);
    }
  }
  /// n samples of a microphone whose numbers have arrived. A number at 0 leaves its channel alone, whatever
  /// the pressure is: 0 times a NaN would be one, and even adding 0 turns a -0 round.
  static void hold(const Side& s, const double* p, double* left, double* right,
                   int n) noexcept BDSM_NONBLOCKING {
    const double a = s.now[0], b = s.now[1];
    if (a != 0.0)
      for (int i = 0; i < n; ++i) left[i] = fmadd(a, p[i], left[i]);
    if (b != 0.0)
      for (int i = 0; i < n; ++i) right[i] = fmadd(b, p[i], right[i]);
  }
  /// n samples of one whose numbers move. Those that arrive on the way stay there, so the bits are hold()'s
  /// from then on, wherever a block ends.
  void glide(Side& s, const double* p, double* left, double* right, int n) const noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < n; ++i) {
      for (int k = 0; k < 2; ++k) {
        const double left_over = s.target[k] - s.now[k];
        s.now[k] = std::fabs(left_over) < kArrived ? s.target[k] : fmadd(smooth_, left_over, s.now[k]);
      }
      if (s.now[0] != 0.0) left[i] = fmadd(s.now[0], p[i], left[i]);
      if (s.now[1] != 0.0) right[i] = fmadd(s.now[1], p[i], right[i]);
    }
  }

  std::array<MicStrip, kMics> strip_{};  ///< what was set
  std::array<Side, kMics> side_{};       ///< what that comes to
  double smooth_ = 1.0;                  ///< the part of the way that a number goes in a sample: s
  int mics_ = 0;                         ///< microphones in use
  bool fresh_ = true;                    ///< nothing mixed since prepare() or reset()
};

}  // namespace bdsm::output
