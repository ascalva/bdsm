// -- Benchmarks / Control: a piano's control layer on a block of MIDI, with no physics behind it ------------
// OBJECT:    BM_ControlBlock/messages: ControlLayer::process (control_layer.hpp: MIDI in; hammer throws and
//            the dampers' engagement out) for a piano's 88 keys, 69 dampers and three pedals, on one block of
//            128 samples at 48 kHz.
// INVARIANT: one iteration is one block, whatever the messages: 128 samples, and four control ticks, one
//            every 32 samples. What receives the layer's calls (its sink) only counts, so no string, hammer
//            or damper is in the time.
//            items_per_second counts samples; core_share_48k is the time per sample over a sample's length
//            at 48 kHz, the share of one core that the layer takes from a running instrument.
// ENFORCED:  by nothing here: no test reads the numbers. What the layer does with its messages is
//            test_control_layer.cpp's to show, and that it never allocates test_realtime.cpp's.
// SEE:       control_layer.hpp (what a message and a tick do); control_spec.hpp (piano_control_spec, the
//            map timed here); bench_core.cpp (core_share, the same counter); docs/PROGRESS.md, "Control
//            layer" (the cost as measured).
//
//   entry                 messages in a block, evenly spaced                   messages per second
//   BM_ControlBlock/0     none: the four ticks alone                           0
//   BM_ControlBlock/16    one every 8 samples                                  6,000
//   BM_ControlBlock/256   two at every sample                                  96,000
//
// What a tick costs. Every 32 samples the layer works out how far each of the 69 dampers is on its string,
// whether or not anything moves, and hands the result to its sink. That is all of /0.
//
// What a message costs. It is decoded, it takes effect at its own sample, and it ends the stretch of samples
// that the sink may render in one go. The four kinds come in turn, in groups of four:
//
//   note-on     the next key up the keyboard, from A0 to C8 and round again, at velocity 40 to 119
//   note-off    the key 12 behind it, at release velocity 20 to 119
//   CC64        the sustain pedal, swept from 0 to 126 and back in steps of 9
//   CC88        the high-resolution velocity prefix: seven more bits for the velocity of the next note
//
// So 12 to 21 keys are down at a time, dampers are always falling (a fall takes 30 to 100 ms, many blocks),
// and the pedal's smoothed position is always on its way to a new target: the ticks of /16 and /256 find
// dampers and pedal in motion, and have more to work out than those of /0.

#include <cstdint>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/control/control_layer.hpp"
#include "bdsm/control/control_spec.hpp"

namespace {

/// The core_share counter: the CPU time spent for each second of sound, which is the share of one core that
/// the work needs in real time (above 1 it cannot keep up). The library divides a rate counter's value, here
/// the seconds of sound made, by the CPU time, and kInvert turns the quotient over.
benchmark::Counter core_share(const benchmark::State& state, double samples_per_iteration, double rate_hz) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration / rate_hz,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

/// The cheapest sink that keeps the layer's work alive: each throw, release and tick adds a number from its
/// argument to one sum, which the benchmark reads at the end, so the compiler cannot drop the calls. The
/// callbacks it does not name, render and on_sound_off, stay ControlSink's empty ones.
struct CountingSink : bdsm::ControlSink {
  std::int64_t sum = 0;  ///< the keys thrown and released, by number, and the dampers that moved
  void on_throw(const bdsm::HammerThrow& t) noexcept { sum += t.key; }
  void on_release(const bdsm::KeyRelease& r) noexcept { sum += r.key; }
  void on_tick(const bdsm::ControlFrame& f) noexcept { sum += f.changed.count(); }
};

/// A three-byte MIDI message at sample `offset` of its block: status byte b0, data bytes b1 and b2.
bdsm::TimedMidi message(int offset, int b0, int b1, int b2) {
  bdsm::TimedMidi m;
  m.offset = offset;
  m.size = 3;
  m.bytes[0] = static_cast<std::uint8_t>(b0);
  m.bytes[1] = static_cast<std::uint8_t>(b1);
  m.bytes[2] = static_cast<std::uint8_t>(b2);
  return m;
}

/// The control layer on one block with range(0) messages, per iteration. It leaves out what an instrument
/// does with the calls: striking the hammers, setting the dampers, rendering the samples from one message or
/// tick to the next.
void BM_ControlBlock(benchmark::State& state) {
  constexpr int kBlock = 128;  // samples per block, four control periods
  const int events = static_cast<int>(state.range(0));
  bdsm::ControlLayer layer;
  // The status is not looked at. A refused map would leave the layer unconfigured, and this would time the
  // single render call that it then makes.
  (void)layer.configure(bdsm::piano_control_spec(), 48000.0);
  // 64 blocks of messages, made before the timed loop and played in turn: `key` walks up the keyboard and
  // `sweep` the pedal, from one block to the next.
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
        case 1:  // 12 keys behind is 76 ahead, modulo 88
          b.push_back(message(offset, 0x80, 21 + (key + 76) % 88, 20 + key % 100));
          ++key;
          break;
        case 2:  // a triangle: up to 126, then down again
          sweep = (sweep + 9) % 254;
          b.push_back(message(offset, 0xB0, 64, sweep < 127 ? sweep : 253 - sweep));
          break;
        default:  // the next group's note-on reads it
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
  // The one reader of all the sink's calls.
  benchmark::DoNotOptimize(sink.sum);
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * kBlock);
  state.counters["core_share_48k"] = core_share(state, kBlock, 48000.0);
}
BENCHMARK(BM_ControlBlock)->Arg(0)->Arg(16)->Arg(256);

}  // namespace
