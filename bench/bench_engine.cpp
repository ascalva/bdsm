// -- Bench / Engine: the facade over the stub and the whole piano, a block as a plug-in drives it
// ------------ OBJECT:    BM_EngineStub/keys, a block through the facade without an executor, `keys` keys
// sounding: the
//            facade's own cost (keys = 0) and the stub's serial render. BM_EngineStubJob/keys/m, the same
//            block with the keys as a job on the serial executor, one participant playing every unit: m = 1
//            under SerialSync (no protocol word touched), m = 2 under SpinWait (the threaded protocol).
//            BM_EngineGrand/keys, the block over the whole piano (GrandPiano), serially.
// INVARIANT: one iteration is one 128-sample block (48 kHz, 2.667 ms) with two MIDI messages and two
//            parameter changes, whichever benchmark; items_per_second counts samples.
// ENFORCED:  static: all the benchmarks run one function (run_blocks); test: that the job's samples are the
//            serial render's is test_engine.cpp's and test_engine_jobs.cpp's to show, not this file's.
// SEE:       engine.hpp, stub_piano.hpp and grand_piano.hpp (what is timed); bench_piano.cpp (the piano
//            without the facade); bench_job.cpp (the cluster's job at one participant); the P6 plan's P6.4,
//            "Benchmarks" (artifacts/m3/p6/P6-plan.md, gitignored).
//
// What the job costs one thread. BM_EngineStubJob/keys/m less BM_EngineStub/keys is what the job adds when
// nobody helps: the executor's block (one per process()), a job per sub-block (6 here: the messages at
// samples 17 and 90 split two of the block's four control periods), 22 units run and mixed in each (claimed
// too under SpinWait), and the keys' samples written to rows and read back, which the serial render keeps in
// registers. Report-only: the stub's jobs run on one participant wherever threads on demand chooses, and the
// piano's cluster has its own numbers (bench_job.cpp).
//
// What BM_EngineGrand says. With no key it is an instance that is loaded and not played: the piano falls
// asleep within the first tenth of a second, and what remains is the facade, the control layer and the case.
// With keys it is the piano's own cost, which the facade's few nanoseconds do not change.

#include <array>
#include <cstdint>
#include <memory>

#include <benchmark/benchmark.h>

#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/engine/stub_piano.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

namespace {

constexpr int kBlock = 128;

/// The benchmark's iterations on `eng`, a prepared instrument: the lowest `keys` keys struck in the first
/// block and held, then a block per iteration.
template <class Instrument>
void run_blocks(benchmark::State& state, Instrument& eng, int keys) {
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

/// The facade over the whole piano, serially: range(0) keys. Denormals are flushed, as a plug-in has them.
void BM_EngineGrand(benchmark::State& state) {
  const bdsm::DenormalGuard denormals;
  auto eng = std::make_unique<bdsm::engine::GrandPiano>();
  if (eng->prepare(48000.0, kBlock) != bdsm::Status::ok) {
    state.SkipWithError("prepare failed");
    return;
  }
  run_blocks(state, *eng, static_cast<int>(state.range(0)));
}
BENCHMARK(BM_EngineGrand)->Arg(0)->Arg(10);

}  // namespace
