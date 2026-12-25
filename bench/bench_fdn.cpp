// High-band FDN benchmarks (ADR-0002 I6): the network with 16 lines (the draft board's n 0.1318)
// and 32 (the bridge's: the stand-in's n 0.0611, one line per element), and its design step.
//   BM_FdnTail<T>/fs/lossless/lines   128 frames per iteration with a noise drive high-passed
//                               by the bridge's HighBandDrive and both microphone outputs;
//                               lossless = 1 skips the loss filters (delay lines, Hadamard,
//                               injection and taps only)
//   BM_FdnConfigure/fs          configure(): line lengths and the loss-filter fit
// Counters: items_per_second = frames per second; core_share_48k / core_share_96k = the share
// of one core a stream at the network's own rate needs (48000 or 96000 x time per frame).
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/fdn_tail.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

namespace {

constexpr int kBlock = 128;

benchmark::Counter core_share(const benchmark::State& state, double samples_per_iteration, double rate_hz) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration / rate_hz,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

// A block of high-passed noise drives (sqrt(R) vbar with R = 377 kg/s, vbar about 1 mm/s) on
// `lines` lines, through the bridge's HighBandDrive (the one high-pass on the path).
template <class T>
std::vector<T> drive_block(double fs, int lines) {
  bdsm::HeapArena arena(bdsm::HighBandDrive<T>::required_bytes(lines));
  bdsm::HighBandDrive<T> hp;
  (void)hp.init(arena, lines, 1500.0, fs);
  std::vector<T> d(static_cast<std::size_t>(kBlock) * static_cast<std::size_t>(lines));
  std::uint64_t s = 1;
  for (int n = 0; n < kBlock; ++n) {
    double u[bdsm::fdn::kMaxLines];
    for (int i = 0; i < lines; ++i) {
      s = s * 6364136223846793005ULL + 1442695040888963407ULL;
      u[i] = static_cast<double>(
          static_cast<T>(std::sqrt(377.0) * 1e-3 * (static_cast<double>(s >> 11) * 0x1.0p-52 - 1.0)));
    }
    bdsm::FrameDriveSink<T> sink{d.data() + static_cast<std::ptrdiff_t>(n) * lines, lines};
    hp.push(std::span<const double>(u, static_cast<std::size_t>(lines)), sink);
  }
  return d;
}

template <class T>
void BM_FdnTail(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const auto fs = static_cast<double>(state.range(0));
  bdsm::FdnTailParams p;
  p.lossless = state.range(1) != 0;
  p.lines = static_cast<int>(state.range(2));
  if (p.lines ==
      32) {  // the bridge's network: the stand-in's n, BridgeKey's spread (bridge_key_fdn_defaults)
    p.board.modal_density_per_hz = 0.0611;
    p.length_spread = 0.5;
    p.max_length_spread = bdsm::fdn::kMaxLengthSpread;  // 2933 samples at 48 kHz have no set at 0.5
  }
  const int cap = bdsm::FdnTail<T>::capacity_for(p.board.modal_density_per_hz, fs);
  bdsm::HeapArena arena(bdsm::FdnTail<T>::required_bytes(cap));
  auto fdn = std::make_unique<bdsm::FdnTail<T>>();
  if (fdn->init(arena, cap, fs) != bdsm::Status::ok || fdn->configure(p) != bdsm::Status::ok) {
    state.SkipWithError("configure failed");
    return;
  }
  const std::vector<T> drive = drive_block<T>(fs, p.lines);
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
BENCHMARK(BM_FdnTail<bdsm::sample_t>)
    ->Args({48000, 0, 16})
    ->Args({48000, 1, 16})
    ->Args({96000, 0, 16})
    ->Args({48000, 0, 32})
    ->Args({48000, 1, 32})
    ->Args({96000, 0, 32});

void BM_FdnConfigure(benchmark::State& state) {
  const auto fs = static_cast<double>(state.range(0));
  bdsm::FdnTailParams p;
  const int cap = bdsm::FdnTail<bdsm::sample_t>::capacity_for(p.board.modal_density_per_hz, fs);
  bdsm::HeapArena arena(bdsm::FdnTail<bdsm::sample_t>::required_bytes(cap));
  auto fdn = std::make_unique<bdsm::FdnTail<bdsm::sample_t>>();
  (void)fdn->init(arena, cap, fs);
  for (auto _ : state) benchmark::DoNotOptimize(fdn->configure(p));
}
BENCHMARK(BM_FdnConfigure)->Arg(48000)->Arg(96000)->Unit(benchmark::kMillisecond);

}  // namespace
