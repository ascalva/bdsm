// -- Benchmarks / Jobs: what cutting a sample into units of work costs, against the serial step -------------
// OBJECT:    a cluster's job path (cluster_job.hpp), the form of its step that several threads can share,
//            timed on one thread against the serial step: on two clusters of piano size (BM_JobTypical,
//            BM_JobWired), on one of them with its board cut into ranges (BM_JobWiredRanges), and on whole
//            assemblies (BM_JobStringKey, BM_JobBridgeKey, BM_JobBridgeKeyTrailing, BM_JobChord). Then, on
//            one thread and on four, units smaller than a row of the bridge (BM_JobTypicalForms,
//            BM_JobChordForms, BM_JobLongStrings). And the other kind of job, lists of units one after the
//            other (rt/list_job.hpp), on units that do nothing of use (BM_JobLists).
// INVARIANT: all timings of one entry compute the same samples, bit for bit, whatever the path, the units and
//            the threads: only their time differs. A job is 32 samples from a control tick, or up to the next
//            tick, as an engine's jobs are. A job that is refused ends the entry with an error, so no serial
//            step is ever timed as a job.
// ENFORCED:  structural, for the refusals (every job's status is checked). That the bits are the same is
//            shown elsewhere: test_cluster_job.cpp, test_cluster_plan.cpp, test_assembly_process.cpp and T21,
//            the test that a scene's samples do not depend on the number of threads (tests/cpp/t21).
// SEE:       cluster_job.hpp (a job, phase by phase); job_plan.hpp (how a cluster is cut into units);
//            rt/executor.hpp and rt/sync.hpp (who runs a job, and the words the threads share);
//            assembly_process.hpp (an assembly's work around its jobs); bench/bdsm_threads (the same jobs on
//            a real-time pool: what more threads gain); ADR-0003 4.3 and 15.4; docs/PROGRESS.md, the entries
//            of steps P3.3 (the job), P3.4 (the board's ranges) and P3.5 (the strings as units), for the
//            numbers.
//
// What a job is. ADR-0003 shares the work of a sample out to several threads, the participants. A job here is
// up to 32 samples of one cluster (multi_cluster_job.hpp puts several clusters into one job). Each sample is
// cut into phases, and a phase into units: the strings of one bridge row, for example, or a range of the
// board's modes. One participant, the driver, does what has an order of its own between the phases (the
// bridge's solve, the contacts) and opens each phase; the participants claim its units and run them; when
// every unit is counted done, the driver goes on. A cluster of strings on a board has three phases a sample:
// the strings' motion without new forces, their motion with them, and their ends moved on with the bridge.
// An executor is what holds the participants: SerialExecutor has the caller alone, a pool has threads of its
// own.
//
// Why one thread is timed. With one participant a job does the serial step's work and the job's machinery
// around it, and nobody helps. So the difference is the machinery's price. It matters because the engine is
// to keep one path: the job at one participant is to become the serial step (ADR-0003 4.3), once a frozen
// copy of today's serial step is there to check it against (7.3). Until then the two are separate, and this
// file says what the change would cost.
//
// Two arguments that several entries share:
//   m  the path
//   0  the serial step: step<false>() per sample (false: without the energy audit), or an assembly's
//      process() with no executor bound
//   1  jobs under SerialSync, the policy for one participant: no word meant for other threads is touched
//   2  jobs under SpinWait, the policy for several threads, run by one: every phase released, every unit
//      claimed and counted
//
//   o  the order of the strings in memory. It counts in a job, which goes row by row; the serial step takes
//      neighbors with equal ports in one kernel call, whatever their rows
//   0  the scene's own, key by key: no two neighbors stand on one row, so in a job every string is a kernel
//      call of its own
//   1  by bridge row, as the piano's builder orders them (piano.hpp): a row's strings are one or two
//      stretches, a call each
//
//   entry, arguments           one iteration  scene and argument values
//   BM_JobTypical/o/m          one sample     the piano's 472 strings, 312 of them under a pressed damper, on
//                                             a board of 300 modes: the cluster of BM_DamperTypical/0. o = 0,
//                                             1; m = 0, 1, 2
//   BM_JobWired/o/m            one sample     460 strings on the bridge of the soundboard of 81 modes with
//                                             its high-band elements. o = 0, 1; m = 0, 1, 2
//   BM_JobWiredRanges/r/m      one sample     BM_JobWired/0 with the board cut into r ranges of modes and r
//                                             of ports: r = 2, 8, 32; m = 1, 2
//   BM_JobStringKey/m          48 samples     middle C, three strings, on StringKey's board of one mode. m =
//                                             0, 1, 2
//   BM_JobBridgeKey/m          48 samples     middle C on the soundboard of 81 modes, with the reverberant
//                                             tail and both microphones. m = 0, 1, 2
//   BM_JobBridgeKeyTrailing/m  48 samples     the same key, its tail and microphones run after the job's
//                                             samples. m = 1, 2
//   BM_JobChord/m              128 samples    the ten highest keys, sub-stepped, struck together: the chord
//                                             of BM_TopChordFF/10/1. m = 0, 1, 2
//   BM_JobTypicalForms/f/P     one sample     BM_JobTypical/1's strings. f = 0: a unit is a row; 1: a string;
//                                             2: a range of a string (2 of modes, 2 of ports). P = 1, 4
//                                             participants
//   BM_JobChordForms/f/P       one sample     ten keys from C2 to E5 at the host's rate. f = 0: rows; 1:
//                                             strings. P = 1, 4
//   BM_JobLongStrings/r/P      one sample     39 strings with 6 or 8 ports each, cut into r = 2, 4, 8 ranges
//                                             of modes and at most 3 of ports; r = 1: rows. P = 1, 4
//   BM_JobLists/n/P            one round      12 lists of 40 units, each n multiply-adds that wait for each
//                                             other: n = 0, 500 (about 1 us). P = 1, 4
//
// The counters: strings, the strings of the scene (each of a string's two directions counts as one), in the
// entries that step a bare cluster, but for BM_JobTypicalForms; items_per_second, samples per second, in the
// four entries that time a key's or a chord's block; ns_a_unit, in BM_JobLists, the round's time divided by
// its 480 units. The last four entries are timed by the wall clock, since with P = 4 most of the work is
// other threads' and not in this one's CPU time.
//
// What was measured (Apple M2 Pro, double; docs/PROGRESS.md). With the strings in row order a job on one
// thread took 1.02 to 1.06 times the serial step on the two clusters, and up to 1.17 times on the small
// assemblies, where the fixed cost of a sample's phases weighs more; with the strings in the scene's own
// order, 1.34 to 1.44 times (2026-12-20). Rows were the fastest units in every comparison of the three
// entries after them, on one thread and on four (2026-12-22): a piano's string has too few modes to pay for a
// claim of its own.

#include <algorithm>
#include <array>
#include <cstddef>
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
#include "bdsm/rt/list_job.hpp"
#include "bdsm/rt/sync.hpp"

#include "t21/builders.hpp"
#include "t21/scenes.hpp"

namespace {

using S = bdsm::sample_t;  ///< the audio path's sample type

// ===========================================================================================================
// Two clusters of piano size
// ===========================================================================================================

/// Step cluster c by the path m = range(1) (the overview's table) for the benchmark's iterations: batches of
/// 32 samples from a control tick, each counted as 32 iterations, so the time printed is a sample's on every
/// path. On the job paths a batch is one job, in an executor block of its own: the span from begin_block() to
/// end_block(), for which an executor takes its participants in, as for a plug-in's block of audio. ex must
/// outlive the binding, so the callers declare it before the scene: a cluster quiesces its executor when it
/// goes, which is to wait until no thread is inside a job. A refusal ends the entry with an error.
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
      (void)ex.begin_block(++block, 1);  // one participant: the caller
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

/// The piano's strings while it is played: 472 strings on 32 rows, 8 keys held and the dampers of the others
/// pressed, on a board of 300 synthetic modes. range(0) = o, the strings' order; range(1) = m, the path. With
/// both 0 it is BM_DamperTypical/0's step (bench_dampers.cpp). There are no hammers, so no contact is solved.
/// Not timed: the building and the binding.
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

/// Plain strings in a piano's number, 230 in two directions, on the two-axis bridge of the default
/// soundboard, whose bank also carries 32 high-band elements. range(0) = o, range(1) = m. It is the cluster
/// of bench_core.cpp's BM_PianoScaleTwoAxisWired/230/48/1; the scene builds that entry's reverberant tail and
/// microphones too, but nothing runs them here.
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

/// BM_JobWired in the scene's own order with the board cut: r = range(0) ranges of its modes and r of its
/// ports. The board's two passes are then 2 r units each, any participant's to take, and a sample has three
/// phases more. One thread runs every unit, so against BM_JobWired/0/m this is what the cut costs; what it
/// gains needs more threads (bench/bdsm_threads' load wired_rows_ranges). On 2026-12-21 a sample took 33.1 us
/// uncut, 33.8 with r = 2, 34.5 with r = 8 and 40.8 with r = 32 (m = 1; docs/PROGRESS.md, step P3.4's entry).
void BM_JobWiredRanges(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  bdsm::rt::SerialExecutor ex;  // before the scene, whose cluster quiesces it at its end
  const auto r = static_cast<int>(state.range(0));
  bdsm::t21::PianoScaleWired<S> w(230, 48, true, bdsm::t21::StringOrder::source, 1,
                                  bdsm::t21::BoardSplit{r, r});
  // A plan may cut less than it was asked to, and then the entry's name would be wrong.
  if (!w.ok || !w.cluster.prepared() || w.cluster.job_plan().port_ranges() != r) {
    state.SkipWithError("the scene did not build split");
    return;
  }
  run_mode(state, w.cluster, ex);  // the mode m is the second argument, as run_mode reads it
  state.counters["strings"] = static_cast<double>(w.strings.size());
}
BENCHMARK(BM_JobWiredRanges)->ArgsProduct({{2, 8, 32}, {1, 2}})->Unit(benchmark::kMicrosecond);

// ===========================================================================================================
// Assemblies: a block of audio through process()
// ===========================================================================================================
// An assembly is a key or a chord that owns its cluster and does its own work around each step: it catches
// the hammers, runs the reverberant tail if it has one, and forms the outputs. Bound to an executor, its
// process() cuts the call at the control ticks and runs a job for each piece, and that work moves into hooks
// which the driver calls at each sample (assembly_process.hpp). So these entries hold the hooks' cost too.
// The argument is m, the path.

/// Bind the assembly `key` to ex for the path m = range(0); nothing to do for m = 0. False, with the
/// benchmark's error set, when the binding is refused. ex must outlive the binding: the callers declare it
/// before the key.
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

/// One call of `render`, which calls key.process(); if the key is bound, inside an executor block, as a
/// plug-in opens one for each block of audio. False, with the benchmark's error set, when a job was refused:
/// process() would then have stepped the rest serially, and the time would be the wrong path's.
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

/// 48 samples of one key, middle C with three strings, on StringKey's small board of one mode: the key of
/// BM_StringKey/3/0 in bench_core.cpp, struck at velocity 100 every half second. 48 samples are two jobs, cut
/// at the control tick between them. The strikes' contacts are in the time, and a small part of it.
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
    if (n % 24000 == 0) key->strike_velocity(100);  // every 0.5 s
    if (!block(state, *key, ex, id, [&] { key->process(out, 48); })) break;
    n += 48;
    benchmark::DoNotOptimize(out[47]);
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * 48);
}
BENCHMARK(BM_JobStringKey)->Arg(0)->Arg(1)->Arg(2)->Unit(benchmark::kMicrosecond);

/// 48 samples of middle C on the bridge of the default soundboard, with the reverberant tail and both
/// microphones, struck at velocity 100 every half second: the key of BM_BridgeKey/0 in bench_core.cpp.
/// `bound` is the most participants the key's jobs may have, fixed when it is built. At 1 the hooks run the
/// tail and the microphones after each sample. Above 1 they become a unit of their own, which trails the
/// driver: at the end of each sample the driver copies what they read into a ring, and whoever claims the
/// unit makes the outputs from the copies.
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
/// The key with its tail and microphones run after each sample. range(0) = m = 0, 1, 2.
void BM_JobBridgeKey(benchmark::State& state) { bridge_key_blocks(state, 1); }
BENCHMARK(BM_JobBridgeKey)->Arg(0)->Arg(1)->Arg(2)->Unit(benchmark::kMicrosecond);
/// The same key built for two participants but run by one, which makes the outputs after the job's last
/// sample. Against BM_JobBridgeKey this is what moving them there costs one thread: the copies, less what is
/// saved when nothing runs between the cluster's samples. On 2026-12-21: 126.4 us (m = 1) and 135.1 (m = 2)
/// against 138.0 and 136.8 (docs/PROGRESS.md, step P3.4's entry). range(0) = m = 1, 2; the serial process()
/// has no such unit.
void BM_JobBridgeKeyTrailing(benchmark::State& state) { bridge_key_blocks(state, 2); }
BENCHMARK(BM_JobBridgeKeyTrailing)->Arg(1)->Arg(2)->Unit(benchmark::kMicrosecond);

/// 128 samples of a chord of the ten highest keys (C8 down), each with the sub-steps the table gives it, all
/// struck at velocity 127 every 24 blocks (64 ms): the chord of bench_substep.cpp's BM_TopChordFF/10/1, here
/// on the average over struck and quiet blocks. A block is four jobs. Each sub-stepped key is a unit of its
/// own in three more kinds of phase: its start, its runs of sub-steps, and its commit.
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
    if (cs.key[k].substeps < 2) cs.key[k].substeps = 0;  // one sub-step: the host's rate itself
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

// ===========================================================================================================
// Units smaller than a row, on one thread and on four
// ===========================================================================================================
// A row of the bridge is the default unit of the strings' work. A cluster can also make each string a unit,
// or cut every string into ranges of its modes and of its ports (ADR-0003 15.4). That pays only if a unit is
// long enough for its claim, and for the phases that come with it in every sample: two more for strings as
// units, three for ranges. These entries put the forms side by side, in jobs of 32 samples under SpinWait,
// with one participant and with four. They are report only: how the engine's own pool does is
// bench/bdsm_threads' to say.

/// The participants of one benchmark: the caller alone for P = 1; above, the caller and the P - 1 threads of
/// a pool, which it owns. The pool's threads are ordinary ones, not real-time (its default setup), and wait
/// for work by spinning. Made before the scene, whose cluster waits for them to leave before it goes.
class Team {
 public:
  /// The team of `participants` threads, the caller included. Ask ready() before using it.
  explicit Team(int participants) {
    if (participants < 2) return;
    pool_ = std::make_unique<Pool>(participants);
    ok_ = static_cast<int>(std::thread::hardware_concurrency()) >= participants &&
          pool_->start(bdsm::pools::WorkerSetup{}, participants - 1) == bdsm::Status::ok;
  }
  /// Whether the participants are there. If not, the entry is skipped, not failed: a machine with fewer cores
  /// than participants has nothing to say here.
  bool ready(benchmark::State& state) const {
    if (!ok_) state.SkipWithMessage("fewer cores than participants, or the pool did not start");
    return ok_;
  }
  /// What a cluster binds to: the pool, or the caller alone.
  bdsm::rt::Executor& executor() {
    if (pool_ != nullptr) return *pool_;
    return serial_;
  }

 private:
  using Pool =
      bdsm::pools::BlockPool<bdsm::rt::SpinWait>;  ///< threads that spin within a block, park between
  bdsm::rt::SerialExecutor serial_;                ///< the caller alone, for one participant
  std::unique_ptr<Pool> pool_;                     ///< the pool, for more; else null
  bool ok_ = true;                                 ///< enough cores, and the pool's threads started
};

/// Step cluster c in jobs of 32 samples with all of the team's participants, for the benchmark's iterations,
/// a sample each. The whole run is one executor block, so no thread of the pool parks between two jobs: a
/// plug-in's threads park between its blocks of audio, and what it costs to wake them is not in these times.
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

/// BM_JobTypical/1's strings, in the order of their rows, in three forms. range(0) = f: 0, a unit is a row;
/// 1, every string is a unit, and the row has units of its own for its two sums, which makes five phases a
/// sample instead of three; 2, every string is cut into up to 2 ranges of modes and 2 of ports (six phases).
/// range(1) = P participants.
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
  // The plan must have taken the form asked for: otherwise the time would be the rows' under another name.
  if (!sc.ok || !sc.cluster.prepared() || (sc.cluster.job_plan().string_units() > 0) != o.units ||
      (sc.cluster.job_plan().string_port_ranges() > 0) != o.split()) {
    state.SkipWithError("the scene did not build in its form");
    return;
  }
  run_jobs(state, sc.cluster, team);
}
BENCHMARK(BM_JobTypicalForms)->ArgsProduct({{0, 1, 2}, {1, 4}})->Unit(benchmark::kMicrosecond)->UseRealTime();

/// A chord of ten keys from C2 to E5, three strings each in two directions, at the host's rate on the default
/// soundboard's bridge (KeyChord), struck at velocity 100 every half second. range(0) = f: 0, rows; 1, a unit
/// per string. range(1) = P. A whole assembly, so its hooks and its contacts are in the time. Each string has
/// its modes in arrays of its own, where the piano's host-rate strings lie side by side in one layout.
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
    if (n % 24000 < bdsm::kControlPeriod)  // the batch that begins each half second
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

/// Strings with more work in each: every twelfth of the piano's, 39 in all, given 5 or 7 ports inside instead
/// of one or two, so 6 or 8 with the end. So many ports take the general kernel, not the fused ones, and
/// every mode costs more. (Cutting a string is meant for strings much longer than a piano's; these have more
/// ports, not more modes.) range(0) = r: each string in up to r ranges of modes and at most 3 of ports; 1:
/// rows. range(1) = P.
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
  // The plan must have cut the strings where it was asked to, and only there.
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

// ===========================================================================================================
// Lists of units, one after the other
// ===========================================================================================================

/// The work of BM_JobLists: a round is 12 lists of 40 units, about as many as a block of 32 samples of a
/// piano on its whole soundboard has. A unit moves a number of its own.
struct ListWork {
  static constexpr int kLists = 12;  ///< lists of a round
  static constexpr int kUnits = 40;  ///< units of a list
  long adds = 0;                     ///< multiply-adds of a unit, each of which needs the one before it
  int list = 0;                      ///< how many lists of its round have been opened
  std::array<double, kUnits> x{};    ///< what the units move

  /// A round's first list.
  static bdsm::rt::NextList begin(void* work, int /*participant*/) noexcept BDSM_NONBLOCKING {
    static_cast<ListWork*>(work)->list = 1;
    return {kUnits, false};
  }
  /// The list after the one that is done; no units after the last, whose end is the round's result too.
  static bdsm::rt::NextList next(void* work, int /*participant*/) noexcept BDSM_NONBLOCKING {
    const bool over = static_cast<ListWork*>(work)->list++ == kLists;
    return {over ? 0 : kUnits, over};
  }
  /// One unit: `adds` multiply-adds on its number.
  static void unit(void* work, int u, int /*participant*/) noexcept BDSM_NONBLOCKING {
    auto& of = *static_cast<ListWork*>(work);
    double x = of.x[static_cast<std::size_t>(u)];
    for (long n = 0; n < of.adds; ++n) x = 0.97 * x + 0.1;
    of.x[static_cast<std::size_t>(u)] = x;
  }
};

/// Rounds of lists of units (rt/list_job.hpp): range(0) = a unit's multiply-adds; with none, the time is the
/// job's own: a unit's claim, a list's end, and with range(1) = P > 1 participants what the shared words
/// cost. The whole run is one executor block, as in run_jobs().
void BM_JobLists(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  ListWork work;
  work.adds = state.range(0);
  const auto p = static_cast<int>(state.range(1));
  Team team(p);
  if (!team.ready(state)) return;
  bdsm::rt::ListSpec spec;
  spec.ctx = &work;
  spec.begin = &ListWork::begin;
  spec.next = &ListWork::next;
  spec.unit = &ListWork::unit;
  spec.max_participants = p;
  bdsm::rt::ListJob job;
  bdsm::rt::Executor& ex = team.executor();
  if (job.init(spec) != bdsm::Status::ok || job.bind<bdsm::rt::SpinWait>(ex) != bdsm::Status::ok) {
    state.SkipWithError("the job was refused");
    return;
  }
  (void)ex.begin_block(1, p);
  for (auto _ : state) {
    if (job.allow(1, p) != bdsm::Status::ok) {
      state.SkipWithError("a round was refused");
      break;
    }
    job.finish();
    benchmark::DoNotOptimize(work.x.data());
  }
  ex.end_block();
  job.unbind();
  state.counters["ns_a_unit"] =
      benchmark::Counter(static_cast<double>(state.iterations()) * ListWork::kLists * ListWork::kUnits * 1e-9,
                         benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}
BENCHMARK(BM_JobLists)->ArgsProduct({{0, 500}, {1, 4}})->Unit(benchmark::kMicrosecond)->UseRealTime();

}  // namespace
