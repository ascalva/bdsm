#pragma once
// -- Output / SafetyLimiter: the last stage of every output, transparent until something is too loud --------
// OBJECT:    SafetyLimiter, a fixed curve that an output's float samples go through on their way out: the
//            identity up to a knee (-1 dBFS), then a smooth bend towards a ceiling (0 dBFS) that no sample
//            passes. LimiterConfig, the knee and the ceiling; LimiterStats, what it has had to do.
// INVARIANT: a sample at or below the knee comes out unchanged, bit for bit; every output is finite and
//            within the ceiling, whatever the input, inf and NaN included; the curve never falls, treats
//            both signs alike and never makes a sample louder; a sample's output depends on that sample
//            alone, so there is no latency and no dependence on block sizes; nothing allocates or locks.
// ENFORCED:  test: test_safety_limiter.cpp's six cases: "I8 the limiter passes every sample at or below -1
//            dBFS unchanged, bit for bit" (every float from half the knee up), "I8 the limiter is monotonic
//            and odd, never louder than its input, and reaches the ceiling" (every float from the knee to
//            +48 dBFS) and the four after it; test_engine.cpp's "I8 B24 with the safety limiter engaged the
//            output still does not depend on the block split"; test_realtime.cpp (no allocation); static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests where the compiler has it.
// SEE:       engine.hpp (the facade runs one limiter over both outputs, after the instrument); DESIGN.md,
//            "Conditioning and safety"; ADR-0002, question 9 (why it was built early); fp.hpp (fmadd).
//
// Everything before this stage is physics, and physics has no ceiling: a hard chord, a resonance driven by a
// sidechain or a mistake in a new model can ask for more than a converter can play, or for a number that is
// no number. This stage is what stands between that and a loudspeaker. Below the knee it does nothing.
//
// Levels are in dBFS, decibels against full scale: 0 dBFS is amplitude 1, the largest a converter plays, and
// an amplitude a is at 20 log10(a) dBFS. With the knee k and the ceiling c as amplitudes and w = c - k:
//
//   |x| <= k:  y = x                       (the sample is not even written)
//   |x| >  k:  y = sign(x) (k + w s(u))    u = (|x| - k) / w,  s(u) = u / sqrt(1 + u^2)
//
// s leaves the origin with slope 1 and no curvature (s(0) = 0, s'(0) = 1, s''(0) = 0), so the bend meets the
// identity at the knee in value, slope and curvature: nothing is heard to begin there. And s rises towards 1
// without reaching it, so the output rises towards the ceiling, and |y| <= |x|. With the defaults:
//
//   in  (dBFS)   -0.99   -0.9    -0.5     0     +1     +3     +6    +12   +43.4 and up
//   out (dBFS)   -0.99   -0.900  -0.549  -0.281 -0.091 -0.020 -0.005 -0.001     0
//
// (from +43.4 dBFS on the output, rounded to float, is the ceiling itself). An infinity gives the ceiling
// with its sign, the curve's limit; NaN gives 0. The statistics count both.
//
// Why a curve on each sample and not a gain that follows the peaks, as most limiters are. A gain must see a
// peak coming, which takes lookahead, and DESIGN.md allows none; or it comes late and lets the first samples
// through; and as it recovers it changes the level of music that was never too loud. This curve changes the
// samples over the knee and no others. The price is distortion on those: right for a safety stage, wrong for
// a loudness effect.
//
// Why the channels are not linked. Linking keeps a stereo image steady while a shared gain recovers. This
// curve holds no gain, and a shared one would turn a quiet channel down whenever the other went over. Each
// channel on its own leaves every sample at or below the knee untouched whatever the other carries, and that
// serves any number of outputs.
//
// Arithmetic. The samples are float, the hosts' format (engine.hpp). The curve runs in double (six
// operations, a square root and a division among them), is rounded to float once and then clamped to the
// ceiling, so the bound holds in any rounding mode.
//
// Not here: the soft limiter that DESIGN.md puts on an input, and its energy monitor, which turns up the
// damping of the model instead of bending its output.

#include <cmath>
#include <cstdint>
#include <limits>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"

namespace bdsm::output {

// ===========================================================================================================
// What it is told, and what it reports
// ===========================================================================================================

/// The safety limiter's knee and ceiling, in dBFS (0 dBFS is amplitude 1). A plain value.
struct LimiterConfig {
  static constexpr double kMinDbfs = -60.0;  ///< lowest knee or ceiling configure() takes [dBFS]

  double knee_dbfs = -1.0;    ///< every sample at or below this level passes unchanged [dBFS]
  double ceiling_dbfs = 0.0;  ///< no output sample exceeds this level [dBFS]

  /// Whether both are numbers with kMinDbfs <= knee_dbfs < ceiling_dbfs <= 0.
  [[nodiscard]] constexpr bool valid() const noexcept {
    // The comparisons are false for NaN, and an infinity fails the range.
    return knee_dbfs >= kMinDbfs && knee_dbfs < ceiling_dbfs && ceiling_dbfs <= 0.0;
  }
};

/// What the limiter has seen since construction or reset_stats(): whether an output was ever too loud, and by
/// how much. A plain value, written by process(): read it on the same thread, or between blocks.
struct LimiterStats {
  std::uint64_t over_knee = 0;  ///< samples above the knee, the non-finite ones included
  std::uint64_t nonfinite = 0;  ///< +-inf samples (now +-ceiling) and NaN samples (now 0)
  /// Largest |x| over the knee (NaN aside; inf after an inf), 0 if none. Above 0 it is the input's peak. At 0
  /// no sample but a NaN was changed, so the input's peak (NaN aside) is the output's.
  float peak_over = 0.0F;
};

// ===========================================================================================================
// The limiter
// ===========================================================================================================

/// The limiter (the overview above). One object can serve several channels, a process() call for each, as the
/// engine's serves both outputs: the curve has no memory, and only the statistics run over all of them.
/// configure() off the audio thread, never while process() runs; everything else is real-time safe. Its
/// statistics are its only state that a sample changes. It owns no memory outside itself.
class SafetyLimiter {
 public:
  // -- Configuration, off the audio thread ------------------------------------------------------------------

  /// With the default knee (-1 dBFS) and ceiling (0 dBFS).
  SafetyLimiter() noexcept { (void)configure(LimiterConfig{}); }

  /// Set the knee to the float nearest 10^(knee_dbfs / 20) and the ceiling to the largest float at or below
  /// 10^(ceiling_dbfs / 20). An invalid config (LimiterConfig::valid(), or a knee that rounds onto the
  /// ceiling) returns invalid_argument and changes nothing. The statistics stay. Off the audio thread, never
  /// during process().
  Status configure(const LimiterConfig& cfg) noexcept {
    if (!cfg.valid()) return Status::invalid_argument;
    const double knee = std::pow(10.0, cfg.knee_dbfs / 20.0);
    const double ceiling = std::pow(10.0, cfg.ceiling_dbfs / 20.0);
    const auto knee_f = static_cast<float>(knee);
    auto ceiling_f = static_cast<float>(ceiling);
    // Rounding to float must not lift the ceiling over the level that was asked for.
    if (static_cast<double>(ceiling_f) > ceiling) ceiling_f = std::nextafter(ceiling_f, 0.0F);
    if (!(knee_f > 0.0F && knee_f < ceiling_f)) return Status::invalid_argument;
    cfg_ = cfg;
    knee_ = knee_f;
    ceiling_ = ceiling_f;
    k_ = static_cast<double>(knee_f);
    w_ = static_cast<double>(ceiling_f) - k_;  // exact: both are floats
    w2_ = w_ * w_;
    return Status::ok;
  }

  /// The configuration in use.
  [[nodiscard]] const LimiterConfig& config() const noexcept { return cfg_; }
  /// The knee as an amplitude: every |x| <= knee() passes unchanged.
  [[nodiscard]] float knee() const noexcept { return knee_; }
  /// The ceiling as an amplitude: every output has |y| <= ceiling().
  [[nodiscard]] float ceiling() const noexcept { return ceiling_; }

  // -- Per sample and per block, on the audio thread --------------------------------------------------------

  /// One sample through the limiter, without statistics.
  [[nodiscard]] float limit(float x) const noexcept BDSM_NONBLOCKING {
    return std::fabs(x) <= knee_ ? x : over(x);  // NaN fails the comparison
  }

  /// The curve before it is rounded to float, for the magnitude a >= 0 of a finite float: a itself at or
  /// below the knee. (Past about 1e154 a double's v^2 overflows and the result drops to the knee.)
  [[nodiscard]] double curve(double a) const noexcept BDSM_NONBLOCKING {
    if (!(a > k_)) return a;
    const double v = a - k_;
    // k + w s(v / w) = k + w v / sqrt(v^2 + w^2); v^2 stays far from overflow for any float.
    return k_ + (w_ * v) / std::sqrt(fmadd(v, v, w2_));
  }

  /// n samples of one channel in place (nothing for a null x or n <= 0); the statistics accumulate. A block
  /// with nothing over the knee costs one pass over its samples and is not written.
  void process(float* x, int n) noexcept BDSM_NONBLOCKING {
    if (x == nullptr || n <= 0) return;
    // 1. Count the samples above the knee (NaN counts: it fails the comparison). Nothing but the count goes
    // from one pass of the loop to the next, so it can vectorize, and an ordinary block ends here, untouched.
    const float knee = knee_;
    int over_n = 0;
    for (int i = 0; i < n; ++i) over_n += std::fabs(x[i]) <= knee ? 0 : 1;
    if (over_n == 0) return;
    // 2. Bend those samples, and note them.
    std::uint64_t nonfinite = 0;
    float peak = stats_.peak_over;
    for (int i = 0; i < n; ++i) {
      const float a = std::fabs(x[i]);
      if (a <= knee) continue;
      nonfinite += std::isfinite(a) ? 0 : 1;
      peak = std::fmax(peak, a);  // ignores NaN
      x[i] = over(x[i]);
    }
    stats_.over_knee += static_cast<std::uint64_t>(over_n);
    stats_.nonfinite += nonfinite;
    stats_.peak_over = peak;
  }

  // -- Statistics -------------------------------------------------------------------------------------------

  /// What it has seen since construction or reset_stats().
  [[nodiscard]] const LimiterStats& stats() const noexcept { return stats_; }
  /// Start counting again.
  void reset_stats() noexcept BDSM_NONBLOCKING { stats_ = LimiterStats{}; }

 private:
  /// The output for a sample above the knee, or for NaN.
  [[nodiscard]] float over(float x) const noexcept BDSM_NONBLOCKING {
    if (std::isnan(x)) return 0.0F;
    if (std::isinf(x)) return std::copysign(ceiling_, x);
    const auto y = static_cast<float>(curve(static_cast<double>(std::fabs(x))));
    // Rounding to nearest cannot take a value past the ceiling. The clamp is for the other rounding modes.
    return std::copysign(y < ceiling_ ? y : ceiling_, x);
  }

  LimiterConfig cfg_{};   ///< the configuration in use
  float knee_ = 0.0F;     ///< the knee as an amplitude
  float ceiling_ = 0.0F;  ///< the ceiling as an amplitude
  double k_ = 0.0;        ///< knee_ in double
  double w_ = 0.0;        ///< the bend's height: ceiling_ - knee_
  double w2_ = 0.0;       ///< w_ squared
  LimiterStats stats_{};  ///< what process() has seen
};

}  // namespace bdsm::output
