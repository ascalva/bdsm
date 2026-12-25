// Control-layer benchmarks (M3 I2): ControlLayer::process on the piano map, one 128-sample
// block (four control ticks of 69 dampers) per iteration.
//   BM_ControlBlock/0    no events: the cost of the ticks alone
//   BM_ControlBlock/16   16 messages per block (6000 per second): note-ons walking the
//                        keyboard, note-offs 12 keys behind (release ramps always in flight),
//                        a CC64 sweep that keeps the sustain position gliding, CC88 prefixes
//   BM_ControlBlock/256  the same mix, 256 messages per block
// core_share_48k = 48000 * time per sample, as in bench_core.cpp.
#include <cstdint>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/control/control_layer.hpp"
#include "bdsm/control/control_spec.hpp"

namespace {

benchmark::Counter core_share(const benchmark::State& state, double samples_per_iteration, double rate_hz) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration / rate_hz,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

struct CountingSink : bdsm::ControlSink {
  std::int64_t sum = 0;
  void on_throw(const bdsm::HammerThrow& t) noexcept { sum += t.key; }
  void on_release(const bdsm::KeyRelease& r) noexcept { sum += r.key; }
  void on_tick(const bdsm::ControlFrame& f) noexcept { sum += f.changed.count(); }
};

bdsm::TimedMidi message(int offset, int b0, int b1, int b2) {
  bdsm::TimedMidi m;
  m.offset = offset;
  m.size = 3;
  m.bytes[0] = static_cast<std::uint8_t>(b0);
  m.bytes[1] = static_cast<std::uint8_t>(b1);
  m.bytes[2] = static_cast<std::uint8_t>(b2);
  return m;
}

void BM_ControlBlock(benchmark::State& state) {
  constexpr int kBlock = 128;
  const int events = static_cast<int>(state.range(0));
  bdsm::ControlLayer layer;
  (void)layer.configure(bdsm::piano_control_spec(), 48000.0);
  // 64 blocks of events, cycled; keys walk the keyboard and are released 12 keys behind.
  std::vector<std::vector<bdsm::TimedMidi>> blocks(64);
  int key = 0;
  int sweep = 0;
  for (std::vector<bdsm::TimedMidi>& b : blocks) {
    for (int e = 0; e < events; ++e) {
      const int offset = e * kBlock / events;
      switch (e % 4) {
        case 0:
          b.push_back(message(offset, 0x90, 21 + key % 88, 40 + key % 80));
          break;
        case 1:
          b.push_back(message(offset, 0x80, 21 + (key + 76) % 88, 20 + key % 100));
          ++key;
          break;
        case 2:
          sweep = (sweep + 9) % 254;
          b.push_back(message(offset, 0xB0, 64, sweep < 127 ? sweep : 253 - sweep));
          break;
        default:
          b.push_back(message(offset, 0xB0, 88, key % 128));
          break;
      }
    }
  }
  CountingSink sink;
  std::size_t i = 0;
  for (auto _ : state) {
    const std::vector<bdsm::TimedMidi>& b = blocks[i++ % blocks.size()];
    layer.process(b.data(), static_cast<int>(b.size()), kBlock, sink);
  }
  benchmark::DoNotOptimize(sink.sum);
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * kBlock);
  state.counters["core_share_48k"] = core_share(state, kBlock, 48000.0);
}
BENCHMARK(BM_ControlBlock)->Arg(0)->Arg(16)->Arg(256);

}  // namespace
