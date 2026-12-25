// -- Bench / Engine: the facade over the stub piano, a block as the plugin's processBlock drives it ---------
// OBJECT:    BM_EngineStub/keys, a block through the facade without an executor, `keys` keys sounding: the
//            facade's own cost (keys = 0) and the stub's serial render. BM_EngineStubJob/keys/m, the same
//            block with the keys as a job on the serial executor, one participant playing every unit: m = 1
//            under SerialSync (no protocol word touched), m = 2 under SpinWait (the threaded protocol).
// INVARIANT: one iteration is one 128-sample block (48 kHz, 2.667 ms) with two MIDI messages and two
//            parameter changes, whichever benchmark; items_per_second counts samples.
// ENFORCED:  static: both benchmarks run one function (run_blocks); test: that the job's samples are the
//            serial render's is test_engine.cpp's and test_engine_jobs.cpp's to show, not this file's.
// SEE:       engine.hpp and stub_piano.hpp (what is timed); bench_job.cpp (the cluster's job at one
//            participant); the P6 plan's P6.4, "Benchmarks" (artifacts/m3/p6/P6-plan.md, gitignored).
//
// What the job costs one thread. BM_EngineStubJob/keys/m less BM_EngineStub/keys is what the job adds when
// nobody helps: the executor's block (one per process()), a job per sub-block (6 here: the messages at
// samples 17 and 90 split two of the block's four control periods), 22 units run and mixed in each (claimed
// too under SpinWait), and the keys' samples written to rows and read back, which the serial render keeps in
// registers. Report-only: the stub's jobs run on one participant wherever threads on demand chooses, and the
// piano's cluster has its own numbers (bench_job.cpp).

#include <array>
#include <cstdint>
#include <memory>

#include <benchmark/benchmark.h>

#include "bdsm/engine/piano_params.hpp"
#include "bdsm/engine/stub_piano.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

namespace {

constexpr int kBlock = 128;

/// The benchmark's iterations on `eng`, a prepared stub: the lowest `keys` keys struck in the first block
/// and held, then a block per iteration.
void run_blocks(benchmark::State& state, bdsm::engine::StubPiano& eng, int keys) {
  for (int k = 0; k < keys; ++k) {
    const std::array<std::uint8_t, 3> on{0x90, static_cast<std::uint8_t>(21 + k), 100};
    (void)eng.push_midi(on.data(), 3, 0);
  }
  std::array<float, kBlock> l{};
  std::array<float, kBlock> r{};
  const std::array<std::uint8_t, 3> cc{0xB0, 1, 0};
  float gain_db = 0.0F;
  for (auto _ : state) {
    eng.set_param(bdsm::engine::piano::param::output_gain_db, gain_db);
    eng.set_param(bdsm::engine::piano::param::touch_gamma, 1.0F);
    (void)eng.push_midi(cc.data(), 3, 17);
    (void)eng.push_midi(cc.data(), 3, 90);
    eng.process(nullptr, nullptr, l.data(), r.data(), kBlock);
    benchmark::DoNotOptimize(l.data());
    benchmark::ClobberMemory();
    gain_db = gain_db == 0.0F ? -0.1F : 0.0F;
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * kBlock);
}

/// The facade without an executor: range(0) keys, played serially.
void BM_EngineStub(benchmark::State& state) {
  auto eng = std::make_unique<bdsm::engine::StubPiano>();
  if (eng->prepare(48000.0, kBlock) != bdsm::Status::ok) {
    state.SkipWithError("prepare failed");
    return;
  }
  run_blocks(state, *eng, static_cast<int>(state.range(0)));
}
BENCHMARK(BM_EngineStub)->Arg(0)->Arg(10)->Arg(88);

/// The same as a job on the serial executor: range(0) keys, under SerialSync (range(1) = 1) or SpinWait (2).
void BM_EngineStubJob(benchmark::State& state) {
  bdsm::rt::SerialExecutor ex;  // before the engine, which quiesces it at its end
  auto eng = std::make_unique<bdsm::engine::StubPiano>();
  if (eng->prepare(48000.0, kBlock, &ex) != bdsm::Status::ok) {
    state.SkipWithError("prepare failed");
    return;
  }
  const bdsm::Status bound = state.range(1) == 1 ? eng->bind_executor<bdsm::rt::SerialSync>(ex)
                                                 : eng->bind_executor<bdsm::rt::SpinWait>(ex);
  if (bound != bdsm::Status::ok) {
    state.SkipWithError("binding the executor was refused");
    return;
  }
  run_blocks(state, *eng, static_cast<int>(state.range(0)));
  // A refused job would have been timed as the serial render that takes over.
  if (eng->refused_blocks() != 0 || ex.generation() == 0) state.SkipWithError("a block or a job was refused");
}
BENCHMARK(BM_EngineStubJob)->ArgsProduct({{0, 10, 88}, {1, 2}});

}  // namespace
