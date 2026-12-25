// I8: the safety limiter (bdsm/output/safety_limiter.hpp; DESIGN.md L282-L283, ADR-0002 question
// 9 (a), spec map B22). The identity at and below the knee, bit for bit; monotonic, odd and
// never louder than its input; finite and within the ceiling for every input, inf and NaN
// included; continuous in value, slope and curvature at the knee and smooth above it; the
// statistics; the knee and the ceiling as parameters. The facade's use of it (both outputs,
// block-size invariance) is tested in test_engine.cpp, its allocation freedom in
// test_realtime.cpp.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/output/safety_limiter.hpp"

namespace {

using bdsm::output::LimiterConfig;
using bdsm::output::SafetyLimiter;

constexpr float kInf = std::numeric_limits<float>::infinity();

std::uint32_t bits(float x) { return std::bit_cast<std::uint32_t>(x); }
float from_bits(std::uint32_t b) { return std::bit_cast<float>(b); }
double dbfs(double level) { return std::pow(10.0, level / 20.0); }
double db(float amplitude) { return 20.0 * std::log10(static_cast<double>(amplitude)); }

/// Calls check(x, n) on the floats with bit patterns lo, lo + step, ... up to hi, in order, in
/// blocks of up to 4096.
template <class Check>
void sweep(std::uint32_t lo, std::uint32_t hi, std::uint32_t step, Check&& check) {
  std::array<float, 4096> block{};
  std::uint64_t b = lo;
  while (b <= hi) {
    int n = 0;
    for (; n < static_cast<int>(block.size()) && b <= hi; ++n, b += step)
      block[static_cast<std::size_t>(n)] = from_bits(static_cast<std::uint32_t>(b));
    check(block.data(), n);
  }
}

/// The identity at and below the knee: every float from knee / 2 up to it, and every 61st bit
/// pattern below that (zero, the subnormals, every exponent), both signs, through limit() and
/// through process(). Returns the samples that changed.
std::uint64_t identity_violations(const SafetyLimiter& lim) {
  SafetyLimiter proc = lim;
  proc.reset_stats();
  std::uint64_t changed = 0;
  const auto check = [&](const float* x, int n) {
    std::array<float, 4096> y{};
    for (const float sign : {1.0F, -1.0F}) {
      for (int i = 0; i < n; ++i) y[static_cast<std::size_t>(i)] = sign * x[i];
      for (int i = 0; i < n; ++i) {
        const float v = y[static_cast<std::size_t>(i)];
        changed += bits(lim.limit(v)) != bits(v) ? 1 : 0;
      }
      std::array<float, 4096> z = y;
      proc.process(z.data(), n);
      changed += std::memcmp(z.data(), y.data(), static_cast<std::size_t>(n) * sizeof(float)) != 0 ? 1 : 0;
    }
  };
  const float k = lim.knee();
  sweep(bits(k / 2.0F), bits(k), 1, check);
  sweep(0, bits(k / 2.0F), 61, check);
  changed += proc.stats().over_knee;
  return changed;
}

}  // namespace

TEST_CASE("I8 the limiter passes every sample at or below -1 dBFS unchanged, bit for bit",
          "[output][limiter][I8]") {
  const SafetyLimiter lim;
  const float k = lim.knee();
  // The knee is the largest float at or below -1 dBFS: no float lies between the two.
  CHECK(static_cast<double>(k) <= dbfs(-1.0));
  CHECK(static_cast<double>(std::nextafter(k, 2.0F)) > dbfs(-1.0));
  CHECK(lim.ceiling() == 1.0F);
  CHECK(lim.config().knee_dbfs == -1.0);
  CHECK(lim.config().ceiling_dbfs == 0.0);

  CHECK(identity_violations(lim) == 0);
  CHECK(bits(lim.limit(-0.0F)) == bits(-0.0F));
  CHECK(bits(lim.limit(std::numeric_limits<float>::denorm_min())) ==
        bits(std::numeric_limits<float>::denorm_min()));
  CHECK(lim.limit(k) == k);
  CHECK(lim.limit(-k) == -k);
}

TEST_CASE("I8 the limiter is monotonic and odd, never louder than its input, and reaches the ceiling",
          "[output][limiter][I8]") {
  SafetyLimiter lim;
  const float k = lim.knee();
  const float c = lim.ceiling();
  // Every float from the knee to 256 (+48 dBFS) through process(), the engine's path; every 7th
  // also through limit() and with its sign flipped.
  float prev = k;
  float first_changed = 0.0F;  // the smallest input above the knee whose output differs from it
  float first_ceiling = 0.0F;  // the smallest input whose output is the ceiling
  std::uint64_t decreases = 0;
  std::uint64_t louder = 0;
  std::uint64_t not_above_knee = 0;
  std::uint64_t mismatched = 0;
  std::uint64_t asymmetric = 0;
  std::uint64_t count = 0;
  sweep(bits(k), bits(256.0F), 1, [&](const float* x, int n) {
    std::array<float, 4096> y{};
    std::copy(x, x + n, y.begin());
    lim.process(y.data(), n);
    for (int i = 0; i < n; ++i) {
      const float xi = x[i];
      const float yi = y[static_cast<std::size_t>(i)];
      decreases += yi < prev ? 1 : 0;
      louder += yi > xi ? 1 : 0;
      not_above_knee += xi > k && !(yi > k) ? 1 : 0;
      if (first_changed == 0.0F && yi != xi) first_changed = xi;
      if (first_ceiling == 0.0F && yi == c) first_ceiling = xi;
      if (count % 7 == 0) {
        mismatched += bits(lim.limit(xi)) != bits(yi) ? 1 : 0;
        asymmetric += bits(lim.limit(-xi)) != bits(-yi) ? 1 : 0;
      }
      prev = yi;
      ++count;
    }
  });
  CHECK(count > 60'000'000);  // every float in the range
  CHECK(decreases == 0);
  CHECK(louder == 0);
  CHECK(not_above_knee == 0);
  CHECK(mismatched == 0);
  CHECK(asymmetric == 0);
  CHECK(prev == c);
  // The curve leaves the identity smoothly: within float rounding it is the identity up to
  // -0.99 dBFS (0.01 dB above the knee); it reaches the ceiling at +43.4 dBFS.
  INFO("first changed sample " << db(first_changed) << " dBFS, first at the ceiling " << db(first_ceiling)
                               << " dBFS");
  CHECK(static_cast<double>(first_changed) > dbfs(-0.995));
  CHECK(static_cast<double>(first_changed) < dbfs(-0.98));
  CHECK(static_cast<double>(first_ceiling) > dbfs(43.0));
  CHECK(static_cast<double>(first_ceiling) < dbfs(44.0));

  // Above 256 up to the largest float, every 4093rd: the ceiling, as for inf.
  std::uint64_t off_ceiling = 0;
  sweep(bits(256.0F), bits(std::numeric_limits<float>::max()), 4093, [&](const float* x, int n) {
    for (int i = 0; i < n; ++i) {
      off_ceiling += lim.limit(x[i]) == c ? 0 : 1;
      off_ceiling += lim.limit(-x[i]) == -c ? 0 : 1;
    }
  });
  CHECK(off_ceiling == 0);
  CHECK(lim.limit(std::numeric_limits<float>::max()) == c);

  // Levels against the closed form (the table in safety_limiter.hpp).
  for (const double in_db : {-0.5, 0.0, 1.0, 3.0, 6.0, 12.0}) {
    const double a = static_cast<double>(static_cast<float>(dbfs(in_db)));
    const double u = (a - static_cast<double>(k)) / (static_cast<double>(c) - static_cast<double>(k));
    const double want = static_cast<double>(k) +
                        (static_cast<double>(c) - static_cast<double>(k)) * u / std::sqrt(1.0 + u * u);
    INFO("input " << in_db << " dBFS");
    CHECK(std::fabs(static_cast<double>(lim.limit(static_cast<float>(a))) - want) <= 1e-7);
  }
  CHECK(std::fabs(db(lim.limit(1.0F)) - -0.281) < 0.001);
  CHECK(std::fabs(db(lim.limit(static_cast<float>(dbfs(6.0)))) - -0.00455) < 0.0001);
}

TEST_CASE("I8 every output is finite and within the ceiling: inf gives the ceiling, NaN gives 0",
          "[output][limiter][I8]") {
  SafetyLimiter lim;
  const float c = lim.ceiling();
  // Every 4099th bit pattern, 1 047 809 in all: both signs, every exponent, and 4093 NaN
  // payloads (2046 quiet, 2047 signalling). No infinity falls on this grid: limit(+-inf) is
  // checked below, process(-inf) in the statistics test.
  std::uint64_t out_of_bounds = 0;
  std::uint64_t nan_not_zero = 0;
  std::uint64_t nans = 0;
  std::uint64_t quiet_nans = 0;
  std::uint64_t infs = 0;
  std::uint64_t total = 0;
  sweep(0, 0xFFFF'FFFFU, 4099, [&](const float* x, int n) {
    std::array<float, 4096> y{};
    std::copy(x, x + n, y.begin());
    lim.process(y.data(), n);
    for (int i = 0; i < n; ++i) {
      const float yi = y[static_cast<std::size_t>(i)];
      out_of_bounds += std::isfinite(yi) && std::fabs(yi) <= c ? 0 : 1;
      out_of_bounds += bits(lim.limit(x[i])) == bits(yi) ? 0 : 1;
      if (std::isnan(x[i])) {
        ++nans;
        quiet_nans += (bits(x[i]) & 0x0040'0000U) != 0 ? 1 : 0;
        nan_not_zero += bits(yi) == 0 ? 0 : 1;  // +0, whatever the NaN's sign and payload
      }
      infs += std::isinf(x[i]) ? 1 : 0;
    }
    total += static_cast<std::uint64_t>(n);
  });
  // The counts are exact so that the ones in docs/PROGRESS.md stay true.
  CHECK(total == 1'047'809);
  CHECK(nans == 4093);
  CHECK(quiet_nans == 2046);
  CHECK(infs == 0);
  CHECK(out_of_bounds == 0);
  CHECK(nan_not_zero == 0);
  CHECK(lim.stats().nonfinite == nans + infs);

  CHECK(lim.limit(kInf) == c);
  CHECK(lim.limit(-kInf) == -c);
  CHECK(lim.limit(std::numeric_limits<float>::lowest()) == -c);
  for (const float nan :
       {std::numeric_limits<float>::quiet_NaN(), -std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::signaling_NaN(), from_bits(0x7FC0'1234U), from_bits(0xFF80'0001U)}) {
    REQUIRE(std::isnan(nan));
    CHECK(bits(lim.limit(nan)) == 0U);
  }
}

TEST_CASE("I8 the curve meets the identity at the knee in value, slope and curvature, and is smooth above it",
          "[output][limiter][I8]") {
  const SafetyLimiter lim;
  const auto k = static_cast<double>(lim.knee());
  const double w = static_cast<double>(lim.ceiling()) - k;

  // At and left of the knee the curve is the identity: value a, slope 1, curvature 0.
  CHECK(lim.curve(k) == k);
  for (const double h : {0.3, 0.1, 1e-3, 1e-6}) CHECK(lim.curve(k - h) == k - h);
  CHECK(lim.curve(0.0) == 0.0);

  // Right of it the curve is k + w s(h / w) with s(u) = u - u^3 / 2 + 3 u^5 / 8 - ..., so its
  // deviation from the identity starts at -h^3 / (2 w^2): value, slope and curvature are
  // continuous at the knee and the third derivative jumps (to -3 / w^2).
  for (const double h : {3e-2, 1e-2, 3e-3, 1e-3, 3e-4, 1e-4}) {
    const double u = h / w;
    const double dev = lim.curve(k + h) - (k + h);
    const double lead = -h * h * h / (2.0 * w * w);
    INFO("h = " << h << ": deviation " << dev << ", leading term " << lead);
    CHECK(dev < 0.0);
    CHECK(std::fabs(dev - lead) <= 0.75 * u * u * std::fabs(lead) + 1e-15);
  }

  // Slope by central differences: 1 at the knee from both sides, (1 + u^2)^(-3/2) above it.
  const auto slope = [&](double a, double d) { return (lim.curve(a + d) - lim.curve(a - d)) / (2.0 * d); };
  for (const double h : {1e-2, 1e-3, 1e-4}) {
    const double u = h / w;
    INFO("h = " << h);
    CHECK(std::fabs(slope(k - h, h / 10.0) - 1.0) <= 1e-9);
    CHECK(std::fabs(slope(k + h, h / 10.0) - std::pow(1.0 + u * u, -1.5)) <= 0.02 * u * u + 1e-9);
  }
  CHECK(std::fabs(slope(k, 1e-6) - 1.0) <= 1e-6);

  // Above the knee the slope is in (0, 1] and changes by at most max|f''| = 0.859 / w (at
  // u = 1/2) per unit of input: no kink anywhere up to +12 dBFS.
  const double step = 1e-4;
  const double d = 1e-6;
  double prev = slope(k + d, d);
  double worst_jump = 0.0;
  double lowest = 1.0;
  double highest = 0.0;
  for (double a = k + step; a <= dbfs(12.0); a += step) {
    const double s = slope(a, d);
    worst_jump = std::max(worst_jump, std::fabs(s - prev));
    lowest = std::min(lowest, s);
    highest = std::max(highest, s);
    prev = s;
  }
  INFO("largest slope change per step " << worst_jump);
  CHECK(lowest > 0.0);
  CHECK(highest <= 1.0 + 1e-9);
  CHECK(worst_jump <= 0.859 / w * step * 1.01 + 1e-8);
}

TEST_CASE("I8 the statistics count the samples above the knee and the non-finite ones, and keep their peak",
          "[output][limiter][I8]") {
  SafetyLimiter lim;
  const float nan = std::numeric_limits<float>::quiet_NaN();
  std::array<float, 8> x{0.5F, -0.9F, 2.0F, -kInf, nan, 0.1F, -1.5F, 0.0F};
  const std::array<float, 8> in = x;
  lim.process(x.data(), static_cast<int>(x.size()));
  CHECK(lim.stats().over_knee == 5);
  CHECK(lim.stats().nonfinite == 2);
  CHECK(lim.stats().peak_over == kInf);
  for (std::size_t i = 0; i < x.size(); ++i) {
    INFO("sample " << i);
    CHECK(bits(x[i]) == bits(lim.limit(in[i])));
  }
  CHECK(x[0] == 0.5F);
  CHECK(x[3] == -1.0F);
  CHECK(bits(x[4]) == 0U);
  CHECK(x[5] == 0.1F);

  lim.reset_stats();
  CHECK(lim.stats().over_knee == 0);
  CHECK(lim.stats().nonfinite == 0);
  CHECK(lim.stats().peak_over == 0.0F);
  std::array<float, 3> quiet{0.25F, -0.5F, 0.125F};
  lim.process(quiet.data(), 3);
  CHECK(lim.stats().over_knee == 0);
  CHECK(lim.stats().peak_over == 0.0F);  // nothing over the knee: the output's peak is the input's
  std::array<float, 2> loud{nan, -3.0F};
  lim.process(loud.data(), 2);
  CHECK(lim.stats().over_knee == 2);
  CHECK(lim.stats().nonfinite == 1);
  CHECK(lim.stats().peak_over == 3.0F);  // NaN is not a peak
  std::array<float, 2> less{1.5F, 0.0F};
  lim.process(less.data(), 2);
  CHECK(lim.stats().over_knee == 3);
  CHECK(lim.stats().peak_over == 3.0F);  // the largest so far
  lim.process(nullptr, 4);
  lim.process(loud.data(), 0);
  lim.process(loud.data(), -1);
  CHECK(lim.stats().over_knee == 3);
}

TEST_CASE("I8 the knee and the ceiling are parameters: bad values are refused, good ones hold",
          "[output][limiter][I8]") {
  SafetyLimiter lim;
  const float default_knee = lim.knee();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  for (const LimiterConfig bad :
       {LimiterConfig{-1.0, 0.5}, LimiterConfig{0.0, 0.0}, LimiterConfig{-0.5, -1.0}, LimiterConfig{nan, 0.0},
        LimiterConfig{-1.0, nan}, LimiterConfig{-inf, 0.0}, LimiterConfig{-1.0, inf},
        LimiterConfig{-61.0, 0.0}, LimiterConfig{-1e-9, 0.0}}) {  // a knee that rounds onto the ceiling
    INFO("knee " << bad.knee_dbfs << " dBFS, ceiling " << bad.ceiling_dbfs << " dBFS");
    CHECK(lim.configure(bad) == bdsm::Status::invalid_argument);
    CHECK(lim.knee() == default_knee);
    CHECK(lim.ceiling() == 1.0F);
    CHECK(lim.config().knee_dbfs == -1.0);
  }

  // A tighter knee (-0.5 dBFS) under a lower ceiling (-0.1 dBFS), a wide one (-6 dBFS) and the
  // lowest range configure() takes (-60 to -50 dBFS).
  for (const LimiterConfig good :
       {LimiterConfig{-0.5, -0.1}, LimiterConfig{-6.0, 0.0}, LimiterConfig{-60.0, -50.0}}) {
    INFO("knee " << good.knee_dbfs << " dBFS, ceiling " << good.ceiling_dbfs << " dBFS");
    REQUIRE(lim.configure(good) == bdsm::Status::ok);
    CHECK(lim.config().knee_dbfs == good.knee_dbfs);
    CHECK(lim.knee() == static_cast<float>(dbfs(good.knee_dbfs)));
    const double c = dbfs(good.ceiling_dbfs);
    CHECK(static_cast<double>(lim.ceiling()) <= c);
    CHECK(static_cast<double>(std::nextafter(lim.ceiling(), 2.0F)) > c);
    CHECK(identity_violations(lim) == 0);
    // Above the knee: monotonic, within the ceiling, never louder than the input (every 3rd
    // float up to 64 times the ceiling), and the curve is C1 at the knee.
    float prev = lim.knee();
    std::uint64_t bad_samples = 0;
    sweep(bits(lim.knee()), bits(64.0F * lim.ceiling()), 3, [&](const float* x, int n) {
      for (int i = 0; i < n; ++i) {
        const float y = lim.limit(x[i]);
        const bool bad = y < prev || y > x[i] || y > lim.ceiling() || bits(lim.limit(-x[i])) != bits(-y);
        bad_samples += bad ? 1 : 0;
        prev = y;
      }
    });
    CHECK(bad_samples == 0);
    CHECK(lim.limit(kInf) == lim.ceiling());
    const auto k = static_cast<double>(lim.knee());
    const double w = static_cast<double>(lim.ceiling()) - k;
    const double h = 1e-3 * w;
    CHECK(std::fabs((lim.curve(k + h) - lim.curve(k)) / h - 1.0) <= 1e-6);
  }

  REQUIRE(lim.configure(LimiterConfig{}) == bdsm::Status::ok);
  CHECK(lim.knee() == default_knee);
  CHECK(lim.ceiling() == 1.0F);
}
