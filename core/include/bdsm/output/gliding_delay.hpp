#pragma once
// -- Output / GlidingDelay: the way from the piano to a microphone that moves -------------------------------
// OBJECT:    GlidingDelay, a delay whose length may change while sound runs through it: it reads a stored
//            signal at a place behind the present sample that glides to where it is sent; and BetweenSamples,
//            how a signal is read at a place between two of its samples.
// INVARIANT: at rest on a whole number of samples the output is the stored sample, bit for bit. On its way
//            the place never moves faster than kFastest, and it arrives without running past its goal. A
//            goal farther off than kFar is not glided to: the old and the new place fade into each other in
//            kFade. The output depends on the samples, the goals and the samples at which they were set, and
//            on nothing else, such as how many samples one call of run() makes. No function of the audio path
//            allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_gliding_delay.cpp's "at rest it is the stored signal, bit for bit", "a tone through
//            a delay that glides", "it arrives, and never too fast", "a far goal is faded to" and "blocks of
//            any length give the same bits"; static: BDSM_NONBLOCKING, by -Werror=function-effects in the
//            tests where the compiler has it.
// SEE:       ADR-0007 5 and 13.5 (what one hears of it); mic_filters.hpp (who stores the signal and sends the
//            delay to its goals).
//
// What it is. A microphone two meters away hears the piano 5.8 ms after one that is there already. The
// filters of a microphone bring its sound without that time (mic_filters.hpp says why), and the time is made
// up here: the output at sample t is what the filters gave at t - kBehind - d, with d the delay in samples.
//
// When the microphone moves, d changes, and the sound is read faster or slower than it was written. One hears
// that as a bend of the pitch, the Doppler effect, which a real microphone in somebody's hand has as well: at
// a speed v the pitch bends by v / c, c = 343 m/s the speed of sound, 3 cents at 0.6 m/s.
//
// How d follows its goal D. The goals come some twenty times a second, one for each place that has been
// worked out. In between d moves like a weight on a damped spring,
//
//   d'' = w^2 (D - d) - 2 w d'          [per sample], w = 1 / (fs kFollow)
//
// which goes to its goal without swinging past it and never jumps, not in its speed either. So the pitch
// bends smoothly. |d'| is held to kFastest / c. When the rest of the way is less than kThere of a sample, d
// is set to D, and if that is a whole number, the output is the stored signal itself from then on.
//
// A goal that is far away, because somebody has clicked on another place or the hand is faster than the
// glide, would bend the pitch for a long time. So from kFar on the sound at the old place fades out while the
// one at the new place fades in.
//
// Between samples. A signal without anything near half the sample rate can be read at any place x: it is
//
//   y(x) = sum_n y[n] sinc(x - n)
//
// and with the sum cut to 16 samples by a window (Kaiser's, beta = 8) the error stays 76 dB down as long as
// the signal has nothing above a third of the sample rate; the microphones' filters end at 14 kHz. The 16
// weights are tabled for kSteps places between two samples, and a straight line joins the entries.
//
// Memory. The signal lies in a ring: sample t at index t & mask, a power of two of them, which its owner
// writes. A delay needs the samples back to t - kBehind - d - 7 and none after t.
//
// Not here: the ring; the choice of the goals (the way, the travel time that the player asks for).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm::output {

/// How a signal is read between two of its samples (the overview): the weights of 16 neighbors, for a table
/// of places. Made once at plan time, for any number of delays; read by any number of threads.
class BetweenSamples {
 public:
  static constexpr int kTaps = 16;      ///< samples that take part
  static constexpr int kBefore = 7;     ///< how many of them lie before the sample in front of the place
  static constexpr int kSteps = 512;    ///< places in the table between two samples
  static constexpr double kBeta = 8.0;  ///< the window's shape

  /// The bytes of arena that init() takes.
  [[nodiscard]] static constexpr std::size_t required_bytes() noexcept {
    return Arena::bytes_for<double>(static_cast<std::size_t>((kSteps + 1) * kTaps));
  }
  /// Makes the table. out_of_memory for an arena too small.
  Status init(Arena& arena) noexcept {
    const auto table = arena.alloc<double>(static_cast<std::size_t>((kSteps + 1) * kTaps));
    if (arena.failed()) return Status::out_of_memory;
    constexpr double kPi = 3.14159265358979323846;
    for (int s = 0; s <= kSteps; ++s) {
      double* const w = &table[static_cast<std::size_t>(s * kTaps)];
      double sum = 0.0;
      for (int i = 0; i < kTaps; ++i) {
        // How far sample i lies behind the place, in samples: a whole number where the table begins and ends.
        const double x = i - kBefore - static_cast<double>(s) / kSteps, u = x / (0.5 * kTaps);
        const double sinc = x == std::floor(x) ? (x == 0.0 ? 1.0 : 0.0) : std::sin(kPi * x) / (kPi * x);
        w[i] = u * u < 1.0 ? sinc * bessel(kBeta * std::sqrt(1.0 - u * u)) / bessel(kBeta) : 0.0;
        sum += w[i];
      }
      for (int i = 0; i < kTaps; ++i) w[i] /= sum;  // a constant stays what it is
    }
    table_ = table.data();
    return Status::ok;
  }

  /// What each of the kTaps samples from `whole - kBefore` on counts for the signal at `whole + part`, 0 <=
  /// part < 1: w[kTaps]. For somebody who reads many signals at one place.
  void weights(double part, double* w) const noexcept BDSM_NONBLOCKING {
    const double at = part * kSteps;
    const int s = static_cast<int>(at);
    const double *a = table_ + static_cast<std::ptrdiff_t>(s) * kTaps, *b = a + kTaps;
    for (int i = 0; i < kTaps; ++i) w[i] = fmadd(at - s, b[i] - a[i], a[i]);
  }

  /// The signal in the ring x at the place `whole + part`, 0 <= part < 1: whole counts samples as the ring
  /// does. Real-time safe.
  [[nodiscard]] double read(const double* x, std::size_t mask, std::int64_t whole,
                            double part) const noexcept BDSM_NONBLOCKING {
    const double at = part * kSteps;
    const int s = static_cast<int>(at);  // at most kSteps - 1, since part < 1
    const double u = at - s;
    const double *a = table_ + static_cast<std::ptrdiff_t>(s) * kTaps, *b = a + kTaps;
    double y = 0.0;
    for (int i = 0; i < kTaps; ++i) {
      const double w = fmadd(u, b[i] - a[i], a[i]);
      y = fmadd(w, x[static_cast<std::size_t>(whole + i - kBefore) & mask], y);
    }
    return y;
  }

 private:
  /// The modified Bessel function of order 0, by its series: 40 terms are more than enough up to kBeta.
  static double bessel(double x) noexcept {
    double term = 1.0, sum = 1.0;
    for (int k = 1; k < 40; ++k) term *= x * x / (4.0 * k * k), sum += term;
    return sum;
  }

  const double* table_ = nullptr;  ///< [kSteps + 1][kTaps]
};

/// One delay that glides (the overview). A plain object without memory of its own; one thread at a time uses
/// it, the audio thread.
class GlidingDelay {
 public:
  static constexpr double kFastest = 0.6;   ///< how fast the place may move, as a microphone's speed [m/s]
  static constexpr double kSound = 343.0;   ///< the speed of sound [m/s]
  static constexpr double kFollow = 0.015;  ///< the time that the glide takes to follow [s]
  static constexpr double kFar = 5e-4;      ///< a goal this far off is faded to [s]: 17 cm of way
  static constexpr double kFade = 0.02;     ///< how long that takes [s]
  static constexpr double kThere = 1e-4;    ///< near enough to be there [samples]
  /// What the output lies behind the stored signal besides the delay, in samples: what a place between two
  /// samples needs after it.
  static constexpr int kBehind = BetweenSamples::kTaps - BetweenSamples::kBefore - 1;

  /// The samples before the present one that a delay of at most `most` samples reads.
  [[nodiscard]] static constexpr int reach(int most) noexcept {
    return most + kBehind + BetweenSamples::kBefore + 1;
  }

  /// A delay at rest at `delay` samples, 0 or more, for `between`, which must outlive it.
  void init(const BetweenSamples& between, double sample_rate, double delay) noexcept {
    between_ = &between;
    follow_ = 1.0 / (sample_rate * kFollow);
    fastest_ = kFastest / kSound;
    far_ = kFar * sample_rate;
    fade_ = static_cast<int>(sample_rate * kFade);
    rest(delay);
  }
  /// At rest at `delay` samples, at once.
  void rest(double delay) noexcept BDSM_NONBLOCKING {
    goal_ = place_ = old_ = delay;
    speed_ = 0.0;
    left_ = 0;
  }
  /// Send it to `delay` samples, 0 or more: from the next sample of run() on it is on its way. Real-time
  /// safe.
  void aim(double delay) noexcept BDSM_NONBLOCKING { goal_ = delay; }

  /// Where it is now [samples].
  [[nodiscard]] double place() const noexcept { return place_; }
  /// Where it goes [samples].
  [[nodiscard]] double goal() const noexcept { return goal_; }
  /// At its goal, with nothing left of a fade.
  [[nodiscard]] bool resting() const noexcept { return place_ == goal_ && speed_ == 0.0 && left_ == 0; }

  /// The output of samples t, ..., t + n - 1, from the ring x (the overview). Real-time safe.
  void run(const double* BDSM_RESTRICT x, std::size_t mask, std::int64_t t, double* BDSM_RESTRICT out,
           int n) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < n; ++i, ++t) {
      if (resting() && place_ == std::floor(place_)) {
        // The usual case: nothing moves until the next aim(), so the rest of the block is a copy.
        const std::int64_t from = t - kBehind - static_cast<std::int64_t>(place_);
        for (int k = 0; k < n - i; ++k) out[i + k] = x[static_cast<std::size_t>(from + k) & mask];
        return;
      }
      step();
      double y = read(x, mask, t, place_);
      if (left_ > 0) {
        const double w = static_cast<double>(left_) / (fade_ + 1);  // the old place's share, falling
        y = fmadd(w, read(x, mask, t, old_) - y, y);
        --left_;
      }
      out[i] = y;
    }
  }

 private:
  /// One sample further on the way to the goal.
  void step() noexcept BDSM_NONBLOCKING {
    const double rest_of_way = goal_ - place_;
    if (std::fabs(rest_of_way) > far_ && left_ == 0) {
      old_ = place_, place_ = goal_, speed_ = 0.0, left_ = fade_;
      return;
    }
    if (std::fabs(rest_of_way) < kThere && std::fabs(speed_) < kThere * follow_) {
      place_ = goal_, speed_ = 0.0;
      return;
    }
    speed_ = fmadd(follow_, fmadd(follow_, rest_of_way, -2.0 * speed_), speed_);
    speed_ = speed_ > fastest_ ? fastest_ : speed_ < -fastest_ ? -fastest_ : speed_;
    place_ += speed_;
  }
  /// The stored signal at t - kBehind - delay.
  [[nodiscard]] double read(const double* x, std::size_t mask, std::int64_t t,
                            double delay) const noexcept BDSM_NONBLOCKING {
    const double up = std::ceil(delay);
    return between_->read(x, mask, t - kBehind - static_cast<std::int64_t>(up), up - delay);
  }

  const BetweenSamples* between_ = nullptr;  ///< how to read between two samples
  double follow_ = 0.0;                      ///< w of the overview [1/sample]
  double fastest_ = 0.0;                     ///< the most that the place moves in a sample
  double far_ = 0.0;                         ///< from here on a goal is faded to [samples]
  int fade_ = 0;                             ///< how long a fade is [samples]
  double goal_ = 0.0;                        ///< D, where it goes [samples]
  double place_ = 0.0;                       ///< d, where it is
  double speed_ = 0.0;                       ///< d', how far it moves in a sample
  double old_ = 0.0;                         ///< the place that is being faded out
  int left_ = 0;                             ///< samples left of that fade
};

}  // namespace bdsm::output
