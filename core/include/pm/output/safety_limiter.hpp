#pragma once
// Safety limiter: the last stage of every engine output (DESIGN.md, "Conditioning and safety":
// "Output: safety limiter, transparent below -1 dBFS" and "No FFT or lookahead anywhere in the
// audio path"; ADR-0002 question 9 (a), spec map B22). The engine facade runs it on both
// outputs after the instrument renders (pm/engine/engine.hpp), so the plugin and every render
// through the facade get it.
//
// A memoryless curve, applied to each sample of each channel on its own. With the knee k and
// the ceiling c as amplitudes (defaults -1 dBFS and 0 dBFS, 0 dBFS = 1) and w = c - k:
//
//   |x| <= k:  y = x, bit for bit (the sample is not written);
//   |x| >  k:  y = sign(x) (k + w s(u)),  u = (|x| - k) / w,  s(u) = u / sqrt(1 + u^2).
//
// s(0) = 0, s'(0) = 1 and s''(0) = 0, so the curve leaves the identity at the knee with the
// same value, slope and curvature; s rises strictly towards 1, so |y| < c for every finite x,
// and |y| <= |x|. Levels with the default knee and ceiling:
//
//   in  (dBFS)   -0.99   -0.9    -0.5     0     +1     +3     +6    +12   +43.4 and up
//   out (dBFS)   -0.99   -0.900  -0.549  -0.281 -0.091 -0.020 -0.005 -0.001     0
//
// Non-finite input: +-inf gives +-c (the curve's limit) and NaN gives 0, so every output is
// finite and within [-c, c]. The statistics count both.
//
// Stereo linking: none. DESIGN.md asks for transparency below -1 dBFS and no lookahead
// (L282-L283), and its outputs are stereo plus per-mic and per-drum outs (L237, L367). A curve
// per channel leaves every sample at or below the knee untouched whatever the other channels
// carry; a linked gain would change a quiet channel whenever another went over. Linking keeps
// the image steady while a shared gain recovers after a peak; this curve holds no gain, so it
// changes only the over samples themselves, and it serves any number of outputs without link
// groups.
//
// Arithmetic: the curve runs in double (one fused or unfused multiply-add, a square root and a
// division: see pm/fp.hpp) and is rounded to float once, then clamped to the ceiling, which
// keeps the bound in any rounding mode. The statistics are the only state: a sample's output
// depends on that sample alone, so any block split gives the same output, bit for bit, and
// there is no latency.
//
// Real time: limit(), curve(), process() and reset_stats() are PM_NONBLOCKING and allocate
// nothing. configure() runs off the audio thread, never during process().

#include <cmath>
#include <cstdint>
#include <limits>

#include "pm/config.hpp"
#include "pm/fp.hpp"

namespace pm::output {

/// The safety limiter's knee and ceiling, in dBFS (0 dBFS is amplitude 1).
struct LimiterConfig {
  static constexpr double kMinDbfs = -60.0;  ///< lowest knee or ceiling configure() takes

  double knee_dbfs = -1.0;    ///< every sample at or below this level passes unchanged
  double ceiling_dbfs = 0.0;  ///< no output sample exceeds it

  /// Finite, kMinDbfs <= knee_dbfs < ceiling_dbfs <= 0.
  [[nodiscard]] constexpr bool valid() const noexcept {
    // The comparisons are false for NaN, and an infinity fails the range.
    return knee_dbfs >= kMinDbfs && knee_dbfs < ceiling_dbfs && ceiling_dbfs <= 0.0;
  }
};

/// What the limiter has seen since construction or reset_stats().
struct LimiterStats {
  std::uint64_t over_knee = 0;  ///< samples above the knee, the non-finite ones included
  std::uint64_t nonfinite = 0;  ///< +-inf samples (now +-ceiling) and NaN samples (now 0)
  /// Largest |x| over the knee (NaN aside; inf after an inf), 0 if none: the input's peak
  /// whenever over_knee > 0. With over_knee == 0 the output is the input, so its peak is the
  /// output's.
  float peak_over = 0.0F;
};

class SafetyLimiter {
 public:
  /// The default knee (-1 dBFS) and ceiling (0 dBFS).
  SafetyLimiter() noexcept { (void)configure(LimiterConfig{}); }

  /// Off the audio thread, never during process(). Sets the knee to the float nearest
  /// 10^(knee_dbfs / 20) and the ceiling to the largest float at or below 10^(ceiling_dbfs / 20).
  /// An invalid config (LimiterConfig::valid(), or a knee that rounds onto the ceiling) returns
  /// invalid_argument and changes nothing. The statistics stay.
  Status configure(const LimiterConfig& cfg) noexcept {
    if (!cfg.valid()) return Status::invalid_argument;
    const double knee = std::pow(10.0, cfg.knee_dbfs / 20.0);
    const double ceiling = std::pow(10.0, cfg.ceiling_dbfs / 20.0);
    const auto knee_f = static_cast<float>(knee);
    auto ceiling_f = static_cast<float>(ceiling);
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

  [[nodiscard]] const LimiterConfig& config() const noexcept { return cfg_; }
  /// The knee as an amplitude: every |x| <= knee() passes unchanged.
  [[nodiscard]] float knee() const noexcept { return knee_; }
  /// The ceiling as an amplitude: every output has |y| <= ceiling().
  [[nodiscard]] float ceiling() const noexcept { return ceiling_; }

  /// One sample through the limiter, without statistics.
  [[nodiscard]] float limit(float x) const noexcept PM_NONBLOCKING {
    return std::fabs(x) <= knee_ ? x : over(x);  // NaN fails the comparison
  }

  /// The curve before rounding, for a finite magnitude a >= 0: a itself at or below the knee.
  [[nodiscard]] double curve(double a) const noexcept PM_NONBLOCKING {
    if (!(a > k_)) return a;
    const double v = a - k_;
    // k + w s(v / w) = k + w v / sqrt(v^2 + w^2); v^2 stays far from overflow for any float.
    return k_ + (w_ * v) / std::sqrt(fmadd(v, v, w2_));
  }

  /// n samples in place (nothing for a null x or n <= 0); the statistics accumulate.
  void process(float* x, int n) noexcept PM_NONBLOCKING {
    if (x == nullptr || n <= 0) return;
    // One pass counts the samples above the knee (NaN counts). It has no loop-carried chain
    // but the count, so it vectorizes, and a block with none ends here, untouched.
    const float knee = knee_;
    int over_n = 0;
    for (int i = 0; i < n; ++i) over_n += std::fabs(x[i]) <= knee ? 0 : 1;
    if (over_n == 0) return;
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

  [[nodiscard]] const LimiterStats& stats() const noexcept { return stats_; }
  void reset_stats() noexcept PM_NONBLOCKING { stats_ = LimiterStats{}; }

 private:
  /// A sample above the knee, or NaN.
  [[nodiscard]] float over(float x) const noexcept PM_NONBLOCKING {
    if (std::isnan(x)) return 0.0F;
    if (std::isinf(x)) return std::copysign(ceiling_, x);
    const auto y = static_cast<float>(curve(static_cast<double>(std::fabs(x))));
    return std::copysign(y < ceiling_ ? y : ceiling_, x);
  }

  LimiterConfig cfg_{};
  float knee_ = 0.0F;
  float ceiling_ = 0.0F;
  double k_ = 0.0;   ///< knee_
  double w_ = 0.0;   ///< ceiling_ - knee_
  double w2_ = 0.0;  ///< w_ squared
  LimiterStats stats_{};
};

}  // namespace pm::output
