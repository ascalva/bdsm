// Engine facade over the stub piano: one iteration is one 128-sample block (48 kHz) with
// `keys` sounding, two MIDI messages and two parameter changes per block, as the plugin's
// processBlock drives it. items_per_second counts samples.
#include <array>
#include <cstdint>
#include <memory>

#include <benchmark/benchmark.h>

#include "pm/engine/piano_params.hpp"
#include "pm/engine/stub_piano.hpp"

static void BM_EngineStub(benchmark::State& state) {
  constexpr int kBlock = 128;
  const auto keys = static_cast<int>(state.range(0));
  auto eng = std::make_unique<pm::engine::StubPiano>();
  if (eng->prepare(48000.0, kBlock) != pm::Status::ok) {
    state.SkipWithError("prepare failed");
    return;
  }
  for (int k = 0; k < keys; ++k) {
    const std::array<std::uint8_t, 3> on{0x90, static_cast<std::uint8_t>(21 + k), 100};
    (void)eng->push_midi(on.data(), 3, 0);
  }
  std::array<float, kBlock> l{};
  std::array<float, kBlock> r{};
  const std::array<std::uint8_t, 3> cc{0xB0, 1, 0};
  float gain_db = 0.0F;
  for (auto _ : state) {
    eng->set_param(pm::engine::piano::param::output_gain_db, gain_db);
    eng->set_param(pm::engine::piano::param::touch_gamma, 1.0F);
    (void)eng->push_midi(cc.data(), 3, 17);
    (void)eng->push_midi(cc.data(), 3, 90);
    eng->process(nullptr, nullptr, l.data(), r.data(), kBlock);
    benchmark::DoNotOptimize(l.data());
    benchmark::ClobberMemory();
    gain_db = gain_db == 0.0F ? -0.1F : 0.0F;
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * kBlock);
}
BENCHMARK(BM_EngineStub)->Arg(0)->Arg(10)->Arg(88);
