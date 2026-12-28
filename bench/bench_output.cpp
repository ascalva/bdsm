// -- Benchmarks / Output: the safety limiter on a block, and the microphones' desk --------------------------
// OBJECT:    BM_SafetyLimiter/signal: the last stage of every output (output/safety_limiter.hpp) on one
//            stereo block of 128 float samples a channel, which is 2.7 ms of sound at 48 kHz; and
//            BM_MicDesk/moving: four microphones mixed to two channels (output/mic_desk.hpp), a control
//            period of 32 samples an iteration.
// INVARIANT: one iteration copies the same two source blocks in, as an instrument writes a new block, and
//            limits them in place, one channel after the other, as the engine facade does. The two copies of
//            512 bytes are part of the time. items_per_second counts samples per channel (128 an iteration);
//            over_share is the share of the samples, both channels together, that lay above the knee.
// ENFORCED:  by nothing here: no test reads the counters. What the limiter makes of a sample is
//            test_safety_limiter.cpp's to show.
// SEE:       safety_limiter.hpp (the curve and its two passes); engine.hpp (the facade, which runs one
//            limiter over both outputs of every block); docs/PROGRESS.md, "Safety limiter" (its cost as
//            measured).
//
//   entry                 the signal, the same in every iteration                              over_share
//   BM_SafetyLimiter/0    997 Hz peaking at -1.4 dBFS (sine left, cosine right): below the knee  0
//   BM_SafetyLimiter/1    the same two waves peaking at +3 dBFS                                  0.56
//   BM_SafetyLimiter/2    random levels between +1 and +12 dBFS: every sample above the knee     1
//
// (dBFS is decibels against full scale, amplitude 1. The knee, where the limiter begins to bend a sample, is
// at -1 dBFS, amplitude 0.89.)
//
// Why three signals. The limiter first counts the samples above the knee, in one vectorized pass that writes
// nothing, and an ordinary block ends there: that is /0, the usual case. If there are any, a second pass
// takes each of them through a curve with a square root and a division. /1 sends just over half of the
// samples that way, and /2 all of them, the most a block can ask for.
//
// BM_MicDesk/0 has every strip at rest, as most of the time; in /1 all four levels glide, each period to
// another place, which is more than a player's hand can do. items_per_second counts samples.
//
// Not here: the facade around the limiter (bench_engine.cpp's BM_EngineStub times both together); the filters
// that make the microphones' pressures.

#include <array>
#include <cmath>
#include <cstdint>
#include <random>

#include <benchmark/benchmark.h>

#include "bdsm/config.hpp"
#include "bdsm/output/mic_desk.hpp"
#include "bdsm/output/safety_limiter.hpp"

namespace {
/// Limit the n samples of one channel in place, by a call that is never inlined.
///
/// The facade learns a block's length at run time and keeps the limiter's statistics. In a benchmark's loop
/// the compiler can know more than that. Inlined there with a constant 128, it unrolls the scan instead of
/// vectorizing it; and with sources that never change and statistics that nobody reads, it may move work out
/// of the loop or drop it. This wrapper, the sources handed to DoNotOptimize below and the limiter passed in
/// by reference prevent all three.
BDSM_NOINLINE void limit_block(bdsm::output::SafetyLimiter& lim, float* x, int n) noexcept {
  lim.process(x, n);
}
}  // namespace

/// One stereo block of the signal range(0) (the table above) through the limiter, per iteration. It leaves
/// out the instrument that would have made the samples and the facade that would have called the limiter.
static void BM_SafetyLimiter(benchmark::State& state) {
  constexpr int kBlock = 128;  // samples per channel
  constexpr double kPi = 3.14159265358979323846;
  const auto kind = state.range(0);
  // The two source blocks, made once.
  std::array<float, kBlock> src_l{};
  std::array<float, kBlock> src_r{};
  std::mt19937 rng(11);  // a fixed seed: the same signal in every run
  std::uniform_real_distribution<double> level_db(1.0, 12.0);
  for (int i = 0; i < kBlock; ++i) {
    const auto ui = static_cast<std::size_t>(i);
    const double phase = 2.0 * kPi * 997.0 * i / 48000.0;
    if (kind == 0) {
      src_l[ui] = static_cast<float>(0.85 * std::sin(phase));  // -1.4 dBFS peak
      src_r[ui] = static_cast<float>(0.85 * std::cos(phase));
    } else if (kind == 1) {
      const double a = std::pow(10.0, 3.0 / 20.0);  // +3 dBFS
      src_l[ui] = static_cast<float>(a * std::sin(phase));
      src_r[ui] = static_cast<float>(a * std::cos(phase));
    } else {
      // Both signs on both channels, opposite on the two.
      const double sign = (i % 3 == 0) ? -1.0 : 1.0;
      src_l[ui] = static_cast<float>(sign * std::pow(10.0, level_db(rng) / 20.0));
      src_r[ui] = static_cast<float>(-sign * std::pow(10.0, level_db(rng) / 20.0));
    }
  }
  bdsm::output::SafetyLimiter lim;  // the default knee (-1 dBFS) and ceiling (0 dBFS)
  std::array<float, kBlock> l{};
  std::array<float, kBlock> r{};
  // From here the compiler knows neither the length nor the sources (limit_block says why).
  int n = kBlock;
  benchmark::DoNotOptimize(n);
  benchmark::DoNotOptimize(src_l.data());
  benchmark::DoNotOptimize(src_r.data());
  for (auto _ : state) {
    l = src_l;
    r = src_r;
    limit_block(lim, l.data(), n);
    limit_block(lim, r.data(), n);
    // The limited block counts as read, so writing it cannot be dropped.
    benchmark::DoNotOptimize(l.data());
    benchmark::DoNotOptimize(r.data());
    benchmark::ClobberMemory();
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * kBlock);
  // The limiter has counted over every iteration and both channels.
  const auto over = static_cast<double>(lim.stats().over_knee);
  const double channel_samples = 2.0 * kBlock * static_cast<double>(state.iterations());
  state.counters["over_share"] = channel_samples > 0.0 ? over / channel_samples : 0.0;
}
BENCHMARK(BM_SafetyLimiter)->Arg(0)->Arg(1)->Arg(2);

/// A control period of four microphones through the desk, per iteration: at rest (range(0) = 0), or with
/// every level on its way (1).
static void BM_MicDesk(benchmark::State& state) {
  constexpr int kMics = 4;
  constexpr int kPeriod = bdsm::kControlPeriod;
  std::array<std::array<double, kPeriod>, kMics> pressure{};
  std::mt19937 rng(13);
  std::normal_distribution<double> noise;
  for (auto& row : pressure)
    for (double& x : row) x = noise(rng);
  std::array<const double*, kMics> in{};
  for (std::size_t m = 0; m < in.size(); ++m) in[m] = pressure[m].data();
  bdsm::output::MicDesk desk;
  if (desk.prepare(48000.0, kMics) != bdsm::Status::ok) {
    state.SkipWithError("the desk was refused");
    return;
  }
  for (int m = 0; m < kMics; ++m) (void)desk.set(m, {.level = 0.8, .pan = 0.5 * m - 0.75});
  std::array<double, kPeriod> l{};
  std::array<double, kPeriod> r{};
  const bool moving = state.range(0) != 0;
  int n = kPeriod;
  double level = 0.8;
  benchmark::DoNotOptimize(n);
  benchmark::DoNotOptimize(in.data());
  for (auto _ : state) {
    if (moving) {
      level = 1.6 - level;
      for (int m = 0; m < kMics; ++m) (void)desk.set(m, {.level = level + 0.1, .pan = 0.5 * m - 0.75});
    }
    l.fill(0.0);
    r.fill(0.0);
    desk.mix(in.data(), l.data(), r.data(), n);
    benchmark::DoNotOptimize(l.data());
    benchmark::DoNotOptimize(r.data());
    benchmark::ClobberMemory();
  }
  state.SetItemsProcessed(state.iterations() * kPeriod);
}
BENCHMARK(BM_MicDesk)->Arg(0)->Arg(1);
