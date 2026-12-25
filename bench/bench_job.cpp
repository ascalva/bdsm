// The cluster's job path at one participant against the serial step (cluster_job.hpp; the P3 plan,
// P3.3, "Benchmarks"). After the plan's step P1.2 the job at one participant becomes the serial step,
// so the two must agree within noise; an excess beyond noise is reported, with its cause, before the
// merge. One iteration = one sample; the jobs run whole control periods (32 samples) from a tick, as
// KeepRunningBatch(32) counts them, so the time per iteration is a sample's either way.
//
//   BM_JobTypical/o/m: the typical scene (T21's DampedStrings: the piano's 472 strings in one layout on
//     a 32-row, 300-mode board, 312 dashpots engaged; BM_DamperTypical/0's cluster);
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
//
// The strings' other forms (ADR-0003 15.4 and its note's item (e); the P3 plan, P3.5: report only, placement
// is P4's). Per sample, in wall time, at P = 1 (the serial executor with SpinWait) and at P = 4 (a block pool
// of three spinning workers, in one executor block; skipped with fewer cores), in jobs of 32 samples:
//   BM_JobTypicalForms/f/P: BM_JobTypical/1's scene (the strings in host-row order); f = 0 its rows as units
//     (the piano's plan), 1 a unit per string (Cluster::set_string_units), 2 every string split into 2 mode
//     and 2 port ranges (set_string_ranges; the runs' fused kernels in ranges);
//   BM_JobChordForms/f/P: a chord of ten keys from C2 to E5 at the host rate, three strings a key in two
//     polarizations, struck once every half second: f = 0 rows, 1 a unit per string;
//   BM_JobLongStrings/r/P: T21's long-string scene (39 strings of six and eight bank ports, the generic
//     path), each in r mode ranges and min(r, 3) port ranges; r = 1: rows.

#include <algorithm>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#include "t21/builders.hpp"
#include "t21/scenes.hpp"

namespace {

using S = bdsm::sample_t;  // the audio path's sample type

/// Runs cluster c's samples by mode m (the file comment) for the benchmark's iterations: 32 samples per
/// batch, from a tick. ex must outlive the binding: the caller declares it before the scene.
void run_mode(benchmark::State& state, bdsm::Cluster<S>& c, bdsm::rt::SerialExecutor& ex) {
  const auto m = state.range(1);
  if (m == 1 && c.bind_executor<bdsm::rt::SerialSync>(ex) != bdsm::Status::ok) {
    state.SkipWithError("binding SerialSync was refused");
    return;
  }
  if (m == 2 && c.bind_executor<bdsm::rt::SpinWait>(ex) != bdsm::Status::ok) {
    state.SkipWithError("binding SpinWait was refused");
    return;
  }
  while (c.sample_time() % bdsm::kControlPeriod != 0) c.step<false>();  // a job starts at a tick
  std::uint64_t block = 0;
  while (state.KeepRunningBatch(bdsm::kControlPeriod)) {
    if (m == 0) {
      for (int i = 0; i < bdsm::kControlPeriod; ++i) c.step<false>();
    } else {
      (void)ex.begin_block(++block, 1);
      if (c.run_job<false>(bdsm::kControlPeriod, 1) != bdsm::Status::ok) {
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
  bdsm::DenormalGuard guard;
  bdsm::rt::SerialExecutor ex;  // before the scene, whose cluster quiesces it at its end
  bdsm::t21::DampedStrings<S> sc(
      bdsm::t21::piano_strings(true), 32, true, 0.0,
      state.range(0) == 1 ? bdsm::t21::StringOrder::by_row : bdsm::t21::StringOrder::source);
  if (!sc.ok || !sc.cluster.prepared()) {
    state.SkipWithError("the scene did not build");
    return;
  }
  run_mode(state, sc.cluster, ex);
  state.counters["strings"] = static_cast<double>(sc.strings.size());
}
BENCHMARK(BM_JobTypical)->ArgsProduct({{0, 1}, {0, 1, 2}})->Unit(benchmark::kMicrosecond);

void BM_JobWired(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  bdsm::rt::SerialExecutor ex;  // before the scene, whose cluster quiesces it at its end
  bdsm::t21::PianoScaleWired<S> w(
      230, 48, true, state.range(0) == 1 ? bdsm::t21::StringOrder::by_row : bdsm::t21::StringOrder::source);
  if (!w.ok || !w.cluster.prepared()) {
    state.SkipWithError("the scene did not build");
    return;
  }
  run_mode(state, w.cluster, ex);
  state.counters["strings"] = static_cast<double>(w.strings.size());
}
BENCHMARK(BM_JobWired)->ArgsProduct({{0, 1}, {0, 1, 2}})->Unit(benchmark::kMicrosecond);

void BM_JobWiredRanges(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  bdsm::rt::SerialExecutor ex;  // before the scene, whose cluster quiesces it at its end
  const auto r = static_cast<int>(state.range(0));
  bdsm::t21::PianoScaleWired<S> w(230, 48, true, bdsm::t21::StringOrder::source, 1,
                                  bdsm::t21::BoardSplit{r, r});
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
bool bind_mode(benchmark::State& state, Key& key, bdsm::rt::SerialExecutor& ex) {
  const auto m = state.range(0);
  if (m == 1 && key.template bind_executor<bdsm::rt::SerialSync>(ex) != bdsm::Status::ok) {
    state.SkipWithError("binding SerialSync was refused");
    return false;
  }
  if (m == 2 && key.template bind_executor<bdsm::rt::SpinWait>(ex) != bdsm::Status::ok) {
    state.SkipWithError("binding SpinWait was refused");
    return false;
  }
  return true;
}

/// One block of `render` (the key's process() call), in an executor block of its own when bound (as a
/// front end opens them); false, with the benchmark's error set, when a job was refused.
template <class Key, class Render>
bool block(benchmark::State& state, Key& key, bdsm::rt::SerialExecutor& ex, std::uint64_t& id,
           Render&& render) {
  if (!key.executor_bound()) {
    render();
    return true;
  }
  (void)ex.begin_block(++id, 1);
  render();
  ex.end_block();
  if (key.last_job_status() != bdsm::Status::ok) {
    state.SkipWithError("a job was refused");
    return false;
  }
  return true;
}

void BM_JobStringKey(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  bdsm::rt::SerialExecutor ex;  // before the key, which quiesces it at its end
  bdsm::StringKeySpec spec = bdsm::default_piano_key(60, 48000.0);
  spec.unison = 3;
  bdsm::HeapArena arena(bdsm::StringKey<S>::required_bytes(spec));
  auto key = std::make_unique<bdsm::StringKey<S>>();
  if (key->init(arena, spec) != bdsm::Status::ok) {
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
  bdsm::DenormalGuard guard;
  bdsm::rt::SerialExecutor ex;  // before the key, which quiesces it at its end
  bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, 48000.0);
  spec.key.max_participants = bound;
  bdsm::HeapArena arena(bdsm::BridgeKey<S>::required_bytes(spec));
  auto key = std::make_unique<bdsm::BridgeKey<S>>();
  if (key->init(arena, spec) != bdsm::Status::ok) {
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
  bdsm::DenormalGuard guard;
  bdsm::rt::SerialExecutor ex;  // before the chord, which quiesces it at its end
  constexpr int kKeys = 10;
  constexpr int kBlock = 128;
  bdsm::KeyChordSpec cs;
  cs.fs = 48000.0;
  cs.keys = kKeys;
  for (int k = 0; k < kKeys; ++k) {
    cs.key[k] = bdsm::default_piano_key(108 - k, cs.fs);
    cs.key[k].substeps = bdsm::substep_count(108 - k, cs.fs);
    if (cs.key[k].substeps < 2) cs.key[k].substeps = 0;
  }
  bdsm::HeapArena arena(bdsm::KeyChord<S>::required_bytes(cs));
  auto chord = std::make_unique<bdsm::KeyChord<S>>();
  if (chord->init(arena, cs) != bdsm::Status::ok) {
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

// ---- the strings form and split strings, at one participant and at four ---------------------------------

/// The executor of a run's P participants, the serial one at 1 and a block pool of P - 1 spinning workers
/// above: made before the scene, whose cluster quiesces it at its end.
class Team {
 public:
  explicit Team(int participants) {
    if (participants < 2) return;
    pool_ = std::make_unique<Pool>(participants);
    ok_ = static_cast<int>(std::thread::hardware_concurrency()) >= participants &&
          pool_->start(bdsm::pools::WorkerSetup{}, participants - 1) == bdsm::Status::ok;
  }
  /// The participants are there; if not, the benchmark is skipped.
  bool ready(benchmark::State& state) const {
    if (!ok_) state.SkipWithMessage("fewer cores than participants, or the pool did not start");
    return ok_;
  }
  bdsm::rt::Executor& executor() {
    if (pool_ != nullptr) return *pool_;
    return serial_;
  }

 private:
  using Pool = bdsm::pools::BlockPool<bdsm::rt::SpinWait>;
  bdsm::rt::SerialExecutor serial_;
  std::unique_ptr<Pool> pool_;
  bool ok_ = true;
};

/// Runs cluster c's samples as jobs of 32 at `team`'s participants for the benchmark's iterations, one
/// sample each, inside one executor block (so that no worker rests between two).
void run_jobs(benchmark::State& state, bdsm::Cluster<S>& c, Team& team) {
  bdsm::rt::Executor& ex = team.executor();
  const int p = ex.max_participants();
  if (c.bind_executor<bdsm::rt::SpinWait>(ex) != bdsm::Status::ok) {
    state.SkipWithError("the binding was refused");
    return;
  }
  while (c.sample_time() % bdsm::kControlPeriod != 0) c.step<false>();  // a job starts at a tick
  (void)ex.begin_block(1, p);
  while (state.KeepRunningBatch(bdsm::kControlPeriod)) {
    if (c.run_job<false>(bdsm::kControlPeriod, p) != bdsm::Status::ok) {
      state.SkipWithError("a job was refused");
      break;
    }
    benchmark::ClobberMemory();
  }
  ex.end_block();
  c.unbind_executor();
}

void BM_JobTypicalForms(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const auto p = static_cast<int>(state.range(1));
  Team team(p);
  if (!team.ready(state)) return;
  bdsm::t21::StringOptions o;
  o.units = state.range(0) == 1;
  if (state.range(0) == 2) o.mode_ranges = o.port_ranges = 2;
  bdsm::t21::DampedStrings<S> sc(bdsm::t21::piano_strings(true), 32, true, 0.0,
                                 bdsm::t21::StringOrder::by_row, p, {},
                                 bdsm::t21::DampedStrings<S>::kBoardModes, o);
  if (!sc.ok || !sc.cluster.prepared() || (sc.cluster.job_plan().string_units() > 0) != o.units ||
      (sc.cluster.job_plan().string_port_ranges() > 0) != o.split()) {
    state.SkipWithError("the scene did not build in its form");
    return;
  }
  run_jobs(state, sc.cluster, team);
}
BENCHMARK(BM_JobTypicalForms)->ArgsProduct({{0, 1, 2}, {1, 4}})->Unit(benchmark::kMicrosecond)->UseRealTime();

void BM_JobChordForms(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const auto p = static_cast<int>(state.range(1));
  Team team(p);
  if (!team.ready(state)) return;
  constexpr int kNotes[] = {36, 43, 48, 52, 55, 60, 64, 67, 72, 76};
  bdsm::KeyChordSpec cs;
  cs.fs = 48000.0;
  cs.keys = 10;
  cs.max_participants = p;
  cs.string_units = state.range(0) == 1;
  for (int k = 0; k < cs.keys; ++k) {
    cs.key[k] = bdsm::default_piano_key(kNotes[k], cs.fs);
    cs.key[k].substeps = 0;
    cs.key[k].unison = 3;
  }
  bdsm::HeapArena arena(bdsm::KeyChord<S>::required_bytes(cs));
  auto chord = std::make_unique<bdsm::KeyChord<S>>();
  if (chord->init(arena, cs) != bdsm::Status::ok ||
      (chord->cluster().job_plan().string_units() > 0) != cs.string_units) {
    state.SkipWithError("the chord did not build in its form");
    return;
  }
  bdsm::rt::Executor& ex = team.executor();
  if (chord->bind_executor<bdsm::rt::SpinWait>(ex) != bdsm::Status::ok) {
    state.SkipWithError("the binding was refused");
    return;
  }
  float out[bdsm::kControlPeriod];
  std::int64_t n = 0;
  (void)ex.begin_block(1, p);
  while (state.KeepRunningBatch(bdsm::kControlPeriod)) {
    if (n % 24000 < bdsm::kControlPeriod)
      for (int k = 0; k < cs.keys; ++k) chord->strike_velocity(k, 100.0);
    chord->process(out, bdsm::kControlPeriod);
    if (chord->last_job_status() != bdsm::Status::ok) {
      state.SkipWithError("a job was refused");
      break;
    }
    n += bdsm::kControlPeriod;
    benchmark::DoNotOptimize(out[bdsm::kControlPeriod - 1]);
  }
  ex.end_block();
  chord->unbind_executor();
}
BENCHMARK(BM_JobChordForms)->ArgsProduct({{0, 1}, {1, 4}})->Unit(benchmark::kMicrosecond)->UseRealTime();

void BM_JobLongStrings(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const auto p = static_cast<int>(state.range(1));
  Team team(p);
  if (!team.ready(state)) return;
  using bdsm::t21::TypicalVariant;
  bdsm::t21::StringOptions o = bdsm::t21::typical_options(TypicalVariant::split_long);
  o.mode_ranges = static_cast<int>(state.range(0));
  o.port_ranges = std::min(o.mode_ranges, 3);
  bdsm::t21::DampedStrings<S> sc(bdsm::t21::typical_strings(TypicalVariant::split_long), 32, true, 0.0,
                                 bdsm::t21::StringOrder::source, p, {},
                                 bdsm::t21::DampedStrings<S>::kBoardModes, o);
  if (!sc.ok || !sc.cluster.prepared() || (sc.cluster.job_plan().string_mode_ranges() > 0) != o.split()) {
    state.SkipWithError("the scene did not build split");
    return;
  }
  run_jobs(state, sc.cluster, team);
  state.counters["strings"] = static_cast<double>(sc.strings.size());
}
BENCHMARK(BM_JobLongStrings)
    ->ArgsProduct({{1, 2, 4, 8}, {1, 4}})
    ->Unit(benchmark::kMicrosecond)
    ->UseRealTime();

}  // namespace
