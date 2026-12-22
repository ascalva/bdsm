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
//   tickets, the claims and the completion counts of three phases per sample; BM_JobChord's jobs also
//   open the groups' phases, their begin, runs and commit).
//   BM_JobWiredRanges/r/m: BM_JobWired/0/m with the board split into r mode ranges and r port ranges
//     (Cluster::set_bank_ranges; ADR-0003 4.3's L0: three phases more per sample, R1b, B4a and B4b,
//     and the board's passes as 2 r units), m = 1 or 2: what the split costs one participant, which
//     runs every unit (its gain needs more participants: the P3 plan's P4 measures it).
//
// The assemblies (assemblies/assembly_process.hpp), process() through the cluster's jobs at one
// participant against the serial process(): one iteration = one block, each job block inside an
// executor block of its own (a front end's audio block), process() splitting it at the control ticks;
// the per-sample work (the energy, the catch, the outputs, the FDN and the mics) runs in the job's
// hooks. m as above (0: the serial process(), unbound).
//   BM_JobStringKey/m: BM_StringKey/3/0's key (MIDI 60, unison 3, the lumped board), blocks of 48,
//     struck every 0.5 s;
//   BM_JobBridgeKey/m: BM_BridgeKey/0's wired key (MIDI 60 on the stand-in: 32 high-band elements, the
//     FDN tail, both mics), blocks of 48, struck every 0.5 s;
//   BM_JobBridgeKeyTrailing/m: the same key at a participant bound of 2, its FDN, mics and outputs in the
//     jobs' trailing output unit (bridge_key.hpp; ADR-0003 4.9): at one participant they run after the
//     driver, from the ring the driver captures into, so m = 1 and 2 against BM_JobBridgeKey's show what
//     moving them there costs one thread, the copies, less what no longer runs between the cluster's
//     samples (the gain needs a second participant: the P3 plan's P4 measures it);
//   BM_JobChord/m: BM_TopChordFF/10/1's chord (the top ten keys, sub-stepped at the selection table's
//     K), blocks of 128, all ten struck ff every 24 blocks.

#include <cstdint>
#include <memory>
#include <vector>

#include <benchmark/benchmark.h>

#include "pm/assemblies/bridge_key.hpp"
#include "pm/assemblies/key_chord.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/assemblies/substep_table.hpp"
#include "pm/config.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/rt/arena.hpp"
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

void BM_JobWiredRanges(benchmark::State& state) {
  pm::DenormalGuard guard;
  pm::rt::SerialExecutor ex;  // before the scene, whose cluster quiesces it at its end
  const auto r = static_cast<int>(state.range(0));
  pm::t21::PianoScaleWired<S> w(230, 48, true, pm::t21::StringOrder::source, 1, pm::t21::BoardSplit{r, r});
  if (!w.ok || !w.cluster.prepared() || w.cluster.job_plan().port_ranges() != r) {
    state.SkipWithError("the scene did not build split");
    return;
  }
  run_mode(state, w.cluster, ex);  // the mode m is the second argument, as run_mode reads it
  state.counters["strings"] = static_cast<double>(w.strings.size());
}
BENCHMARK(BM_JobWiredRanges)->ArgsProduct({{2, 8, 32}, {1, 2}})->Unit(benchmark::kMicrosecond);

// ---- the assemblies -------------------------------------------------------------------------------

/// Binds `key` (an assembly) to ex by mode m (the file comment); false, with the benchmark's error set,
/// when the binding is refused. ex must outlive the binding: the caller declares it before the key.
template <class Key>
bool bind_mode(benchmark::State& state, Key& key, pm::rt::SerialExecutor& ex) {
  const auto m = state.range(0);
  if (m == 1 && key.template bind_executor<pm::rt::SerialSync>(ex) != pm::Status::ok) {
    state.SkipWithError("binding SerialSync was refused");
    return false;
  }
  if (m == 2 && key.template bind_executor<pm::rt::SpinWait>(ex) != pm::Status::ok) {
    state.SkipWithError("binding SpinWait was refused");
    return false;
  }
  return true;
}

/// One block of `render` (the key's process() call), in an executor block of its own when bound (as a
/// front end opens them); false, with the benchmark's error set, when a job was refused.
template <class Key, class Render>
bool block(benchmark::State& state, Key& key, pm::rt::SerialExecutor& ex, std::uint64_t& id,
           Render&& render) {
  if (!key.executor_bound()) {
    render();
    return true;
  }
  (void)ex.begin_block(++id, 1);
  render();
  ex.end_block();
  if (key.last_job_status() != pm::Status::ok) {
    state.SkipWithError("a job was refused");
    return false;
  }
  return true;
}

void BM_JobStringKey(benchmark::State& state) {
  pm::DenormalGuard guard;
  pm::rt::SerialExecutor ex;  // before the key, which quiesces it at its end
  pm::StringKeySpec spec = pm::default_piano_key(60, 48000.0);
  spec.unison = 3;
  pm::HeapArena arena(pm::StringKey<S>::required_bytes(spec));
  auto key = std::make_unique<pm::StringKey<S>>();
  if (key->init(arena, spec) != pm::Status::ok) {
    state.SkipWithError("the key did not build");
    return;
  }
  if (!bind_mode(state, *key, ex)) return;
  float out[48];
  std::uint64_t id = 0;
  int n = 0;
  for (auto _ : state) {
    if (n % 24000 == 0) key->strike_velocity(100);
    if (!block(state, *key, ex, id, [&] { key->process(out, 48); })) break;
    n += 48;
    benchmark::DoNotOptimize(out[47]);
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * 48);
}
BENCHMARK(BM_JobStringKey)->Arg(0)->Arg(1)->Arg(2)->Unit(benchmark::kMicrosecond);

/// BM_JobBridgeKey's and BM_JobBridgeKeyTrailing's body: the wired key at participant bound `bound`.
void bridge_key_blocks(benchmark::State& state, int bound) {
  pm::DenormalGuard guard;
  pm::rt::SerialExecutor ex;  // before the key, which quiesces it at its end
  pm::BridgeKeySpec spec = pm::default_bridge_key(60, 48000.0);
  spec.key.max_participants = bound;
  pm::HeapArena arena(pm::BridgeKey<S>::required_bytes(spec));
  auto key = std::make_unique<pm::BridgeKey<S>>();
  if (key->init(arena, spec) != pm::Status::ok) {
    state.SkipWithError("the key did not build");
    return;
  }
  if (!bind_mode(state, *key, ex)) return;
  float o0[48], o1[48];
  std::uint64_t id = 0;
  int n = 0;
  for (auto _ : state) {
    if (n % 24000 == 0) key->strike_velocity(100);
    if (!block(state, *key, ex, id, [&] { key->process(o0, o1, 48); })) break;
    n += 48;
    benchmark::DoNotOptimize(o0[47] + o1[47]);
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * 48);
}
void BM_JobBridgeKey(benchmark::State& state) { bridge_key_blocks(state, 1); }
BENCHMARK(BM_JobBridgeKey)->Arg(0)->Arg(1)->Arg(2)->Unit(benchmark::kMicrosecond);
void BM_JobBridgeKeyTrailing(benchmark::State& state) { bridge_key_blocks(state, 2); }
BENCHMARK(BM_JobBridgeKeyTrailing)->Arg(1)->Arg(2)->Unit(benchmark::kMicrosecond);

void BM_JobChord(benchmark::State& state) {
  pm::DenormalGuard guard;
  pm::rt::SerialExecutor ex;  // before the chord, which quiesces it at its end
  constexpr int kKeys = 10;
  constexpr int kBlock = 128;
  pm::KeyChordSpec cs;
  cs.fs = 48000.0;
  cs.keys = kKeys;
  for (int k = 0; k < kKeys; ++k) {
    cs.key[k] = pm::default_piano_key(108 - k, cs.fs);
    cs.key[k].substeps = pm::substep_count(108 - k, cs.fs);
    if (cs.key[k].substeps < 2) cs.key[k].substeps = 0;
  }
  pm::HeapArena arena(pm::KeyChord<S>::required_bytes(cs));
  auto chord = std::make_unique<pm::KeyChord<S>>();
  if (chord->init(arena, cs) != pm::Status::ok) {
    state.SkipWithError("the chord did not build");
    return;
  }
  if (!bind_mode(state, *chord, ex)) return;
  float out[kBlock];
  std::uint64_t id = 0;
  int b = 0;
  for (auto _ : state) {
    if (b % 24 == 0)
      for (int k = 0; k < kKeys; ++k) chord->strike_velocity(k, 127.0);
    if (!block(state, *chord, ex, id, [&] { chord->process(out, kBlock); })) break;
    ++b;
    benchmark::DoNotOptimize(out[kBlock - 1]);
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * kBlock);
}
BENCHMARK(BM_JobChord)->Arg(0)->Arg(1)->Arg(2)->Unit(benchmark::kMicrosecond);

}  // namespace
