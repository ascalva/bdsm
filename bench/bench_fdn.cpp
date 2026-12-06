// High-band FDN benchmarks (ADR-0002 I6): the 16-line network on the stand-in board,
// its drive high-pass and its design step.
//   BM_FdnTail<T>/fs/lossless   128 frames per iteration with a high-passed noise drive and
//                               both microphone outputs; lossless = 1 skips the loss filters
//                               (delay lines, Hadamard, injection and taps only)
//   BM_FdnDriveHighpass<T>      128 frames of 16 lanes per iteration
//   BM_FdnConfigure/fs          configure(): line lengths and the loss-filter fit
// Counters: items_per_second = frames per second; core_share_48k / core_share_96k = the share
// of one core a stream at the network's own rate needs (48000 or 96000 x time per frame).
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include <benchmark/benchmark.h>

#include "pm/resonators/fdn_tail.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/denormal.hpp"

namespace {

constexpr int kBlock = 128;
constexpr int kLines = pm::fdn::kLines;

benchmark::Counter core_share(const benchmark::State& state, double samples_per_iteration, double rate_hz) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration / rate_hz,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

// A block of high-passed noise drives (sqrt(R) vbar with R = 377 kg/s, vbar about 1 mm/s).
template <class T>
std::vector<T> drive_block(double fs) {
  pm::FdnDriveHighpass<T> hp;
  (void)hp.configure(1500.0, fs);
  std::vector<T> d(static_cast<std::size_t>(kBlock) * kLines);
  std::uint64_t s = 1;
  for (int n = 0; n < kBlock; ++n) {
    T u[kLines];
    for (T& x : u) {
      s = s * 6364136223846793005ULL + 1442695040888963407ULL;
      x = static_cast<T>(std::sqrt(377.0) * 1e-3 * (static_cast<double>(s >> 11) * 0x1.0p-52 - 1.0));
    }
    hp.process(u, d.data() + static_cast<std::ptrdiff_t>(n) * kLines);
  }
  return d;
}

template <class T>
void BM_FdnTail(benchmark::State& state) {
  pm::DenormalGuard guard;
  const auto fs = static_cast<double>(state.range(0));
  pm::FdnTailParams p;
  p.lossless = state.range(1) != 0;
  const int cap = pm::FdnTail<T>::capacity_for(p.board.modal_density_per_hz, fs);
  pm::HeapArena arena(pm::FdnTail<T>::required_bytes(cap));
  auto fdn = std::make_unique<pm::FdnTail<T>>();
  if (fdn->init(arena, cap, fs) != pm::Status::ok || fdn->configure(p) != pm::Status::ok) {
    state.SkipWithError("configure failed");
    return;
  }
  const std::vector<T> drive = drive_block<T>(fs);
  std::vector<T> out0(kBlock), out1(kBlock);
  for (int b = 0; b < 64; ++b)
    fdn->process(drive.data(), out0.data(), out1.data(), kBlock);  // fill the lines
  for (auto _ : state) {
    fdn->process(drive.data(), out0.data(), out1.data(), kBlock);
    benchmark::DoNotOptimize(out0.data());
    benchmark::DoNotOptimize(out1.data());
    benchmark::ClobberMemory();
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * kBlock);
  state.counters[fs > 60000.0 ? "core_share_96k" : "core_share_48k"] = core_share(state, kBlock, fs);
  state.counters["sections"] = fdn->sections();
  state.counters["total_delay"] = fdn->total_delay();
}
BENCHMARK(BM_FdnTail<float>)->Args({48000, 0})->Args({48000, 1})->Args({96000, 0});
BENCHMARK(BM_FdnTail<double>)->Args({48000, 0});

template <class T>
void BM_FdnDriveHighpass(benchmark::State& state) {
  pm::DenormalGuard guard;
  pm::FdnDriveHighpass<T> hp;
  (void)hp.configure(1500.0, 48000.0);
  std::vector<T> in = drive_block<T>(48000.0), out(in.size());
  for (auto _ : state) {
    for (int n = 0; n < kBlock; ++n)
      hp.process(in.data() + static_cast<std::ptrdiff_t>(n) * kLines,
                 out.data() + static_cast<std::ptrdiff_t>(n) * kLines);
    benchmark::DoNotOptimize(out.data());
    benchmark::ClobberMemory();
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * kBlock);
  state.counters["core_share_48k"] = core_share(state, kBlock, 48000.0);
}
BENCHMARK(BM_FdnDriveHighpass<float>);

void BM_FdnConfigure(benchmark::State& state) {
  const auto fs = static_cast<double>(state.range(0));
  pm::FdnTailParams p;
  const int cap = pm::FdnTail<float>::capacity_for(p.board.modal_density_per_hz, fs);
  pm::HeapArena arena(pm::FdnTail<float>::required_bytes(cap));
  auto fdn = std::make_unique<pm::FdnTail<float>>();
  (void)fdn->init(arena, cap, fs);
  for (auto _ : state) benchmark::DoNotOptimize(fdn->configure(p));
}
BENCHMARK(BM_FdnConfigure)->Arg(48000)->Arg(96000)->Unit(benchmark::kMillisecond);

}  // namespace
