// The cluster's job path at one participant against the serial step (cluster_job.hpp; the P3 plan,
// P3.3, "Benchmarks"). After the plan's step P1.2 the job at one participant becomes the serial step,
// so the two must agree within noise; an excess beyond noise is reported, with its cause, before the
// merge. One iteration = one sample; the jobs run whole control periods (32 samples) from a tick, as
// KeepRunningBatch(32) counts them, so the time per iteration is a sample's either way.
//
//   BM_JobTypical/o/m: the typical scene (T21's DampedStrings: the piano's 468 strings in one layout on
//     a 32-row, 300-mode board, 308 dashpots engaged; BM_DamperTypical/0's cluster);
//   BM_JobWired/o/m: the wired scene's cluster (T21's PianoScaleWired: 460 strings on the board
//     stand-in's two-axis bridge with its 32 high-band elements; BM_PianoScaleTwoAxisWired/230/48/1's
//     cluster, without its FDN tail and mics, which an assembly's hooks would run).
//   o = 0: the strings in the scenes' own order (a row's strings scattered through the run: every
//   piece of a row is one string); o = 1: ordered by host row at build time (T21's StringOrder::by_row:
//   a row's strings one run piece or two), the order the plan's builder step A5 is to emit.
//   m = 0: the serial step, step<false>() per sample; m = 1: jobs through the serial executor with
//   SerialSync (no protocol word touched: the driver's stages and every unit on the caller);
//   m = 2: the same executor with SpinWait (the threaded protocol at one participant: the release
//   tickets, the claims and the completion counts of three phases per sample).

#include <cstdint>
#include <vector>

#include <benchmark/benchmark.h>

#include "pm/config.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/rt/denormal.hpp"
#include "pm/rt/executor.hpp"
#include "pm/rt/sync.hpp"

#include "t21/builders.hpp"

namespace {

using S = pm::sample_t;  // the audio path's sample type

/// Runs cluster c's samples by mode m (the file comment) for the benchmark's iterations: 32 samples per
/// batch, from a tick. ex must outlive the binding: the caller declares it before the scene.
void run_mode(benchmark::State& state, pm::Cluster<S>& c, pm::rt::SerialExecutor& ex) {
  const auto m = state.range(1);
  if (m == 1 && c.bind_executor<pm::rt::SerialSync>(ex) != pm::Status::ok) {
    state.SkipWithError("binding SerialSync was refused");
    return;
  }
  if (m == 2 && c.bind_executor<pm::rt::SpinWait>(ex) != pm::Status::ok) {
    state.SkipWithError("binding SpinWait was refused");
    return;
  }
  while (c.sample_time() % pm::kControlPeriod != 0) c.step<false>();  // a job starts at a tick
  std::uint64_t block = 0;
  while (state.KeepRunningBatch(pm::kControlPeriod)) {
    if (m == 0) {
      for (int i = 0; i < pm::kControlPeriod; ++i) c.step<false>();
    } else {
      (void)ex.begin_block(++block, 1);
      if (c.run_job<false>(pm::kControlPeriod, 1) != pm::Status::ok) {
        state.SkipWithError("a job was refused");
        break;
      }
      ex.end_block();
    }
    benchmark::ClobberMemory();
  }
  c.unbind_executor();
}

void BM_JobTypical(benchmark::State& state) {
  pm::DenormalGuard guard;
  pm::rt::SerialExecutor ex;  // before the scene, whose cluster quiesces it at its end
  pm::t21::DampedStrings<S> sc(
      pm::t21::piano_strings(true), 32, true, 0.0,
      state.range(0) == 1 ? pm::t21::StringOrder::by_row : pm::t21::StringOrder::source);
  if (!sc.ok || !sc.cluster.prepared()) {
    state.SkipWithError("the scene did not build");
    return;
  }
  run_mode(state, sc.cluster, ex);
  state.counters["strings"] = static_cast<double>(sc.strings.size());
}
BENCHMARK(BM_JobTypical)->ArgsProduct({{0, 1}, {0, 1, 2}})->Unit(benchmark::kMicrosecond);

void BM_JobWired(benchmark::State& state) {
  pm::DenormalGuard guard;
  pm::rt::SerialExecutor ex;  // before the scene, whose cluster quiesces it at its end
  pm::t21::PianoScaleWired<S> w(
      230, 48, true, state.range(0) == 1 ? pm::t21::StringOrder::by_row : pm::t21::StringOrder::source);
  if (!w.ok || !w.cluster.prepared()) {
    state.SkipWithError("the scene did not build");
    return;
  }
  run_mode(state, w.cluster, ex);
  state.counters["strings"] = static_cast<double>(w.strings.size());
}
BENCHMARK(BM_JobWired)->ArgsProduct({{0, 1}, {0, 1, 2}})->Unit(benchmark::kMicrosecond);

}  // namespace
