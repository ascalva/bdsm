// Output stage: the safety limiter (bdsm/output/safety_limiter.hpp). One iteration is one stereo
// 128-sample block, copied in from fixed source blocks (as the instrument renders a new block)
// and limited in place one channel at a time, as the engine facade does: out of line, with the
// block length a run-time value and the statistics kept. The two 512-byte copies are part of
// the time. items_per_second counts samples per channel (128 per iteration); over_share is the
// share of the samples above the knee.
//   /0  every sample at or below the knee (the usual case: one scan, nothing written)
//   /1  a sine on each channel peaking at +3 dBFS: 56% of the samples above the knee
//   /2  every sample above the knee: noise with magnitudes from +1 to +12 dBFS
#include <array>
#include <cmath>
#include <cstdint>
#include <random>

#include <benchmark/benchmark.h>

#include "bdsm/config.hpp"
#include "bdsm/output/safety_limiter.hpp"

namespace {
// The facade calls the limiter out of line with a run-time length. Inlined into the loop with
// a constant 128, the compiler unrolls the scan instead of vectorizing it, and with fixed
// sources and unread statistics it may hoist or drop work: the wrapper, the escaped sources
// and the escaped limiter prevent all three.
BDSM_NOINLINE void limit_block(bdsm::output::SafetyLimiter& lim, float* x, int n) noexcept {
  lim.process(x, n);
}
}  // namespace

static void BM_SafetyLimiter(benchmark::State& state) {
  constexpr int kBlock = 128;
  constexpr double kPi = 3.14159265358979323846;
  const auto kind = state.range(0);
  std::array<float, kBlock> src_l{};
  std::array<float, kBlock> src_r{};
  std::mt19937 rng(11);
  std::uniform_real_distribution<double> level_db(1.0, 12.0);
  for (int i = 0; i < kBlock; ++i) {
    const auto ui = static_cast<std::size_t>(i);
    const double phase = 2.0 * kPi * 997.0 * i / 48000.0;
    if (kind == 0) {
      src_l[ui] = static_cast<float>(0.85 * std::sin(phase));  // -1.4 dBFS peak
      src_r[ui] = static_cast<float>(0.85 * std::cos(phase));
    } else if (kind == 1) {
      const double a = std::pow(10.0, 3.0 / 20.0);
      src_l[ui] = static_cast<float>(a * std::sin(phase));
      src_r[ui] = static_cast<float>(a * std::cos(phase));
    } else {
      const double sign = (i % 3 == 0) ? -1.0 : 1.0;
      src_l[ui] = static_cast<float>(sign * std::pow(10.0, level_db(rng) / 20.0));
      src_r[ui] = static_cast<float>(-sign * std::pow(10.0, level_db(rng) / 20.0));
    }
  }
  bdsm::output::SafetyLimiter lim;
  std::array<float, kBlock> l{};
  std::array<float, kBlock> r{};
  int n = kBlock;
  benchmark::DoNotOptimize(n);
  benchmark::DoNotOptimize(src_l.data());
  benchmark::DoNotOptimize(src_r.data());
  for (auto _ : state) {
    l = src_l;
    r = src_r;
    limit_block(lim, l.data(), n);
    limit_block(lim, r.data(), n);
    benchmark::DoNotOptimize(l.data());
    benchmark::DoNotOptimize(r.data());
    benchmark::ClobberMemory();
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * kBlock);
  const auto over = static_cast<double>(lim.stats().over_knee);
  const double channel_samples = 2.0 * kBlock * static_cast<double>(state.iterations());
  state.counters["over_share"] = channel_samples > 0.0 ? over / channel_samples : 0.0;
}
BENCHMARK(BM_SafetyLimiter)->Arg(0)->Arg(1)->Arg(2);
