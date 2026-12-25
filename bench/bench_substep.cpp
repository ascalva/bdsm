// -- Benchmarks / Sub-stepping: keys whose hammer contact runs in several steps per sample ------------------
// OBJECT:    what sub-stepped keys cost on one thread at 48 kHz. One high key, silent and through a loud
//            strike, with 0 to 8 sub-steps (BM_SubsteppedKey); up to ten keys of the top octave struck loudly
//            in one block, the hardest case for a block's deadline (BM_TopChordFF); keys with a damper, idle,
//            struck and while the damper moves (BM_DampedSubsteppedKey); and the step of a key that no
//            hammer touches, in full and by its short path, with the strings in two memory layouts
//            (BM_SubstepIdleLayout, BM_SubstepQuietLayout).
// INVARIANT: a key's sub-step count K changes nothing else in its description, so an entry with K sub-steps
//            and its twin at K = 0, the same key at the host's rate, differ by the sub-stepping alone. The
//            keys run in the audio path's number type, bdsm::sample_t (double unless the build defines
//            BDSM_FLOAT=1); only their output buffers are float, the host's format.
// ENFORCED:  structural: K is set in one place, on a description made for every K alike. Reported, not
//            enforced: contact solves that failed (failures) and steps that did not stay idle (idle_share).
//            That a sub-stepped key is right is test_substep.cpp's and test_substep_dampers.cpp's.
// SEE:       substep.hpp (the model, "Why sub-step"); cluster_substep.hpp (one host step of such a key);
//            cluster_quiet.hpp (the short path); substep_idle.hpp and substep_quiet.hpp (the two paths'
//            passes over the modes); substep_table.hpp (which keys take how many sub-steps); string_key.hpp
//            and key_chord.hpp (the keys timed here); ADR-0002 6; bench_job.cpp (BM_JobChord, the chord of
//            BM_TopChordFF/10/1 cut into jobs).
//
// Why keys are sub-stepped. A felt hammer touches a high string for a millisecond or less: struck loudly, 26
// samples at C7 and 15 at C8 (48 kHz; see also ADR-0002 6.1). One step per sample is too coarse for so short
// a contact, and the strike's spectrum comes out wrong. So such a key runs its hammer, the modes of its
// strings and its contacts in K equal sub-steps per sample, in a small cluster of its own at K times the
// rate, while the soundboard, the other keys and the strings' ends on the bridge stay at the host's rate. A
// measured table (substep_table.hpp) gives each key its K.
//
// Two kinds of samples. While no contact of the key is closed, or can close before the sample ends, the K
// sub-steps of a mode are one fixed 2 x 2 map, applied once: the idle step. (A pressed damper couples the
// modes, which adds K terms to the map.) A key that nothing touches is quiet: a bound found once shows for
// many samples ahead that no contact can close, and its idle step leaves out the look for one, and whatever
// nobody reads. That is the short path; its bits are the idle step's. Otherwise the K sub-steps are run one
// by one, each with its contact solve: the active step. Once is enough, since what the hammer and the damper
// do in a sample does not depend on how the bridge moves in it (substep.hpp, "A lever per sub-step"). (Where
// it does, close to a string's end or without the added partial, the K are run again, up to four times in
// all, until the contact forces fit the motion that the bridge's solve then gives.) An active step costs many
// times an idle one, and a chord's keys are all active in the same samples. So the entries time the two
// apart, and the chord by its worst block.
//
//   entry, arguments                     one iteration             argument values
//   BM_SubsteppedKey/K/mode              48 samples; in mode 1,    C7 with its three strings. K = 0 (the
//                                        192                       host's rate), 1, 2, 3, 4, 8. mode 0: never
//                                                                  struck; mode 1: a loud throw and the 192
//                                                                  samples after it
//   BM_TopChordFF/n/sel                  the 128 samples that      n = 0, 1, 2, 3, 5, 8, 10 keys from C8
//                                        begin with the strikes    down; n = 0: C8 alone, never struck. sel
//                                                                  0: every key at the host's rate; sel 1:
//                                                                  each with the table's K
//   BM_DampedSubsteppedKey/note/K/mode   48 samples; in mode 2,    note = 43, 60, 84, 89 (G2, C4, C6, F6),
//                                        192; in 3 and 4, one      three strings each. K = 0, 2, 4. mode = 0
//                                        update                    to 4: the list below
//   BM_SubstepIdleLayout/layout/engaged  48 samples                layout 0: each string's modes in arrays of
//                                                                  their own; 1: all strings in one
//                                                                  StringLayout. engaged 0: the damper
//                                                                  lifted; 1: pressed
//   BM_SubstepQuietLayout                the same                  the same
//        /layout/engaged
//
// BM_SubstepIdleLayout has the live set off, and with it the short path: it times the idle step in full,
// which a key takes when it has just been touched. BM_SubstepQuietLayout times the short path. All other
// entries take whichever their key would take in the piano: silent keys the short one.
//
// The modes of BM_DampedSubsteppedKey:
//   mode  what it times
//   0     idle steps, quiet, with the damper pressed on ringing strings: the map with its K terms
//   1     idle steps, quiet, with the damper lifted: the map alone
//   2     a loud throw against strings whose damper presses, and the 192 samples after it
//   3     one damper update that commits "lifted", as a note-on's lift does, on strings that are lifted
//         already
//   4     one damper update that commits another pressed value
//
//   counter             what it says
//   core_share_48k      BM_SubsteppedKey, mode 0: the share of one core the key needs in real time at 48 kHz
//   ns_per_sample       BM_SubsteppedKey, mode 1: CPU time per sample over the whole window, contact and all
//   ns_per_key_step     the same per sample (one host step of the key) for modes 0 to 2 of
//                       BM_DampedSubsteppedKey and for the two layout entries. A sample at 48 kHz lasts
//                       20,833 ns
//   block_share         BM_TopChordFF: the mean time of a timed block over the 2.667 ms it lasts; above 1 it
//                       is late
//   worst_block_us      the slowest timed block of the run [us] by the wall clock, with whatever else the
//                       machine did
//   worst_block_share   worst_block_us over 2.667 ms
//   worst_block_cpu_us  the most CPU time that one timed block took (std::clock), without the time in which
//                       the thread did not run. Both maxima grow under load, when the thread can land on a
//                       slower core
//   block_runs_max      the most runs of K sub-steps, over all keys, in one timed block: the worst block's
//                       work without the machine's noise. 0 with sel 0
//   failures            contact solves that missed their tolerance, over the whole run, untimed blocks
//                       included. 0 is right in double; float's rounding can leave some (docs/PROGRESS.md)
//   idle_share          the two layout entries: the share of steps that were idle, by either path; 1 is right
//   quiet_share         BM_SubstepQuietLayout: the share of blocks of 48 samples after which the key was
//                       quiet; 1 is right

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <memory>
#include <span>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

namespace {

using S = bdsm::sample_t;  ///< the audio path's sample type

/// CPU time per sample: an iteration's CPU time over its samples_per_iteration. In seconds for a plain count
/// of samples; the callers pass the count times 1e-9, which gives nanoseconds.
benchmark::Counter per_sample(const benchmark::State& state, double samples_per_iteration) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

// ===========================================================================================================
// One key, silent and through a strike
// ===========================================================================================================

/// C7 (MIDI 96, three strings) on its own small soundboard of one mode (StringKey), with range(0) = K
/// sub-steps per sample. 0 is the host's rate, and 1 the same step written in the sub-stepping's variables,
/// so K = 1 against K = 0 shows what the scheme costs before it resolves anything.
///
/// range(1) = 0: idle steps, 48 samples per iteration. The key was never struck, so every state and force is
/// exactly zero. The sub-stepped key is quiet and does the same work for any state; but at K = 0 the strings'
/// kernel leaves out its force terms when every force is zero, so /0/0 is less than a ringing key costs. The
/// keys of BM_DampedSubsteppedKey do ring.
///
/// range(1) = 1: a throw at velocity 127 and the next 192 samples (4 ms): two samples of flight, the contact
/// (26 samples at the host's rate with three strings), then idle steps. Each window starts on
/// strings that still ring from the one before. Not timed: the building.
void BM_SubsteppedKey(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  bdsm::StringKeySpec spec = bdsm::default_piano_key(96, 48000.0);
  spec.substeps = static_cast<int>(state.range(0));
  bdsm::HeapArena arena(bdsm::StringKey<S>::required_bytes(spec));
  auto key = std::make_unique<bdsm::StringKey<S>>();
  if (key->init(arena, spec) != bdsm::Status::ok) {
    state.SkipWithError("the key did not build");
    return;
  }
  float block[48];
  if (state.range(1) == 0) {
    for (auto _ : state) {
      key->process(block, 48);
      benchmark::DoNotOptimize(block[47]);
    }
    state.counters["core_share_48k"] =
        benchmark::Counter(static_cast<double>(state.iterations()) * 48.0 / 48000.0,
                           benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
  } else {
    for (auto _ : state) {
      key->strike_velocity(127.0);
      for (int b = 0; b < 4; ++b) key->process(block, 48);
      benchmark::DoNotOptimize(block[47]);
    }
    state.counters["ns_per_sample"] = per_sample(state, 192.0 * 1e-9);
  }
}
BENCHMARK(BM_SubsteppedKey)->ArgsProduct({{0, 1, 2, 3, 4, 8}, {0, 1}})->Unit(benchmark::kNanosecond);

// ===========================================================================================================
// The top octave's chord: the worst block
// ===========================================================================================================

constexpr int kChordBlock = 128;  ///< samples of the timed block: 2.667 ms

/// range(0) = n keys from C8 down, three strings each, struck at velocity 127 at the start of a block of 128
/// samples, on the bridge of the soundboard of 81 modes with its high-band elements (KeyChord; no
/// reverberant tail or microphones). range(1) = 0: every key at the host's rate, the cost without
/// sub-stepping; 1: each key with the K the table gives it at 48 kHz for a tolerance of 1 dB (every octave
/// band of the strike within 1 dB of the same strike in many more sub-steps), from C8 down 2, 3, then 2 for
/// seven keys, and 3 (the table of 2026-12-24).
///
/// Timed: the strikes and that one block, by the entry's own clock, because it needs every block's time for
/// the worst one. The hammers leave their strings well inside it and are caught just after it, some 145
/// samples after the throw. Not timed: the 8 blocks (21 ms) after it, in which the strings ring on. So the
/// timed blocks are alike but not identical. n = 0 is the block of a silent chord of one key.
void BM_TopChordFF(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const int n = static_cast<int>(state.range(0));
  const bool sel = state.range(1) != 0;
  bdsm::KeyChordSpec cs;
  cs.fs = 48000.0;
  cs.keys = n > 0 ? n : 1;
  for (int k = 0; k < cs.keys; ++k) {
    cs.key[k] = bdsm::default_piano_key(108 - k, cs.fs);
    cs.key[k].substeps = sel ? bdsm::substep_count(108 - k, cs.fs) : 0;
    // A table entry of 1 says that the host's rate resolves the contact: such a key steps at the host's rate
    // itself, not as a group with one sub-step.
    if (cs.key[k].substeps < 2) cs.key[k].substeps = 0;
  }
  bdsm::HeapArena arena(bdsm::KeyChord<S>::required_bytes(cs));
  auto chord = std::make_unique<bdsm::KeyChord<S>>();
  if (chord->init(arena, cs) != bdsm::Status::ok) {
    state.SkipWithError("the chord did not build");
    return;
  }
  float block[kChordBlock];
  constexpr double kBlockS = kChordBlock / 48000.0;
  double sum_s = 0.0;
  double worst_s = 0.0;
  std::clock_t worst_cpu = 0;
  std::uint64_t runs_max = 0;
  // The runs of K sub-steps so far, over the keys that are sub-stepped: one for a sample in which a key is
  // active.
  const auto runs = [&chord, &cs]() {
    std::uint64_t r = 0;
    for (int k = 0; k < cs.keys; ++k)
      if (cs.key[k].substeps > 0) r += chord->group(k).runs();
    return r;
  };
  for (auto _ : state) {
    const std::uint64_t r0 = runs();
    const std::clock_t c0 = std::clock();
    const auto t0 = std::chrono::steady_clock::now();
    for (int k = 0; k < n; ++k) chord->strike_velocity(k, 127.0);
    chord->process(block, kChordBlock);
    benchmark::DoNotOptimize(block[kChordBlock - 1]);
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    worst_cpu = std::max(worst_cpu, std::clock() - c0);
    runs_max = std::max(runs_max, runs() - r0);
    state.SetIterationTime(s);
    sum_s += s;
    worst_s = std::max(worst_s, s);
    for (int b = 0; b < 8; ++b) chord->process(block, kChordBlock);  // untimed: the strings ring on
  }
  const double blocks = static_cast<double>(state.iterations());
  state.counters["block_share"] = blocks > 0.0 ? sum_s / blocks / kBlockS : 0.0;
  state.counters["worst_block_us"] = worst_s * 1e6;
  state.counters["worst_block_share"] = worst_s / kBlockS;
  state.counters["worst_block_cpu_us"] = 1e6 * static_cast<double>(worst_cpu) / CLOCKS_PER_SEC;
  state.counters["block_runs_max"] = static_cast<double>(runs_max);
  state.counters["failures"] = static_cast<double>(chord->newton_failures());
}
BENCHMARK(BM_TopChordFF)
    ->ArgsProduct({{0, 1, 2, 3, 5, 8, 10}, {0, 1}})
    ->Unit(benchmark::kMicrosecond)
    ->UseManualTime()
    ->MinTime(0.2);

// ===========================================================================================================
// A key with its damper
// ===========================================================================================================

/// One key (range(0), MIDI) with the piano table's damper on each of its strings, on StringKey's soundboard
/// of one mode, with range(1) = K sub-steps (0: the host's rate). Three strings in two directions each make 6
/// string objects, all of them on the bridge's one row. range(2) chooses what is timed:
/// - 0, 1: idle steps while the strings ring, 48 samples per iteration, with the damper pressed (0) or lifted
///   (1).
/// - 2: a throw at velocity 127 and the next 192 samples, with the damper pressed all the while, so its terms
///   are in every step and sub-step.
/// - 3: one damper update that commits c = 0, the lift of a note-on: a pressed value is staged, then
///   lift_now() sets the target to 0 and commits at once. The strings are lifted after the first iteration,
///   so from then on the commit finds their c unchanged. What is timed is the service itself, the 6 strings'
///   commit hooks and the contact solver's entries for them. For a sub-stepped key these are its contact
///   matrix, built again, with those numbers of its tables that depend on c; the tables over the modes stay.
///   The bridge's own solve is left as it is.
/// - 4: one damper update that commits a pressed c, 0.5 to 0.8 of the full value, another at each iteration.
///   The strings take a new c every time, which mode 3's do not. The bridge's solve stays as it is here too:
///   no damper of these keys changes its strings' impedance (cb_string.hpp, "The added partial").
/// Modes 3 and 4 have no counter: the time printed is one update's.
void BM_DampedSubsteppedKey(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const int note = static_cast<int>(state.range(0));
  const int mode = static_cast<int>(state.range(2));
  bdsm::StringKeySpec spec = bdsm::default_piano_key(note, 48000.0);
  spec.substeps = static_cast<int>(state.range(1));
  spec.damper = bdsm::default_piano_damper(note);
  bdsm::HeapArena arena(bdsm::StringKey<S>::required_bytes(spec));
  auto key = std::make_unique<bdsm::StringKey<S>>();
  if (!spec.damper.has_damper || key->init(arena, spec) != bdsm::Status::ok) {
    state.SkipWithError("the key did not build");
    return;
  }
  float block[48];
  if (mode == 0 || mode == 1) {
    // Untimed: a note as a player makes it. The damper is lifted, the key struck, and after 50 ms, with the
    // hammer caught, the damper comes down again in mode 0: at the next control tick, within the 96 samples
    // that follow.
    (void)key->damper().lift_now(0);
    key->strike_velocity(100.0);
    for (int b = 0; b < 50; ++b) key->process(block, 48);
    if (mode == 0) (void)key->damper().set_engagement(0, 1.0);
    for (int b = 0; b < 2; ++b) key->process(block, 48);
    for (auto _ : state) {
      key->process(block, 48);
      benchmark::DoNotOptimize(block[47]);
    }
    state.counters["ns_per_key_step"] = per_sample(state, 48.0 * 1e-9);
  } else if (mode == 2) {
    for (auto _ : state) {
      key->strike_velocity(127.0);
      for (int b = 0; b < 4; ++b) key->process(block, 48);
      benchmark::DoNotOptimize(block[47]);
    }
    state.counters["ns_per_key_step"] = per_sample(state, 192.0 * 1e-9);
  } else {
    // lift_now(d) sets damper d's target to 0 and then commits every staged change. Mode 3 names the key's
    // damper, 0. Mode 4 names one that the key does not have, 1, so the staged pressed value is what gets
    // committed.
    const int lift = mode == 3 ? 0 : 1;
    int i = 0;
    for (auto _ : state) {
      (void)key->damper().set_engagement(0, 0.5 + 0.1 * (i++ % 4));  // stages the 6 strings' new c
      benchmark::DoNotOptimize(key->damper().lift_now(lift));        // commits them at once
    }
    if (mode == 4 && !(key->damper().applied(0) > 0.0)) state.SkipWithError("the commit was not engaged");
  }
}
BENCHMARK(BM_DampedSubsteppedKey)
    ->ArgsProduct({{43, 60, 84, 89}, {0, 2, 4}, {0, 1, 2, 3, 4}})
    ->Unit(benchmark::kNanosecond);

// ===========================================================================================================
// The idle step on two memory layouts
// ===========================================================================================================

/// A sub-stepped key without its hammer, built part by part so that its strings' memory can be chosen: up to
/// six strings (hammer, pickup and damper ports, the table's damper on each) in one group on a soundboard of
/// one mode. With no hammer there is no contact, so every host step is an idle step.
/// test_substep_dampers.cpp's Rig is the same key with its hammer and the damper's driver. It owns its
/// memory; one thread.
struct IdleGroup {
  static constexpr int kMaxStrings = 6;     ///< three strings a key, each in two directions
  std::unique_ptr<bdsm::HeapArena> arena;   ///< the memory of everything but a layout's modes
  std::unique_ptr<bdsm::HeapArena> sarena;  ///< the layout's store, with use_layout
  bdsm::ModalBank<S> board;                 ///< the soundboard: one mode, one port
  bdsm::StringLayout<S> layout;             ///< the strings' modes side by side, with use_layout
  bdsm::CBString<S> str[kMaxStrings];       ///< string k: string k / 2 of the key, direction k % 2
  bdsm::Cluster<S> host;                    ///< at the host's rate: the board, the strings' ends, the group
  bdsm::Cluster<S> fast;                    ///< at K times that rate: the strings' modes
  bdsm::SubstepGroup<S> group;              ///< the key's tables, and what ties the two clusters together
  int strings = 0;                          ///< strings in use
  bool ok = false;                          ///< everything built; check it before stepping

  /// Build the key `s` with its strings in one StringLayout or in the arena, its dampers pressed or lifted.
  IdleGroup(const bdsm::StringKeySpec& s, bool use_layout, bool engaged) {
    ok = build(s, use_layout, engaged);
  }

  /// The constructor's work: false where a part refused. The key must have a damper and at least one
  /// sub-step. Plan time.
  bool build(const bdsm::StringKeySpec& s, bool use_layout, bool engaged) {
    const int K = s.substeps;
    const double fs = s.fs;
    strings = 2 * s.unison;
    if (K < 1 || strings > kMaxStrings || !s.damper.has_damper) return false;
    // 1. The sizes: each string's mode count, the two clusters' room, and the memory for all of it (the host
    // cluster's share is counted twice, which leaves room to spare).
    int modes[kMaxStrings] = {};
    int total = 0;
    for (int k = 0; k < strings; ++k) {
      modes[k] = bdsm::string_mode_count(bdsm::StringKey<S>::polarized(s, k / 2, k % 2), fs);
      total += modes[k];
    }
    typename bdsm::Cluster<S>::Capacity hc;
    hc.banks = 1;
    hc.strings = strings;
    hc.ports = 0;
    hc.junctions = 0;
    hc.contacts = 0;
    hc.terms = 0;
    hc.host_ports = 1;
    hc.substep_groups = 1;
    typename bdsm::Cluster<S>::Capacity fc;
    fc.banks = 1;
    fc.strings = strings;
    fc.ports = 1;
    fc.junctions = 0;
    fc.contacts = 0;
    fc.terms = 0;
    fc.host_ports = 0;
    std::size_t bytes = bdsm::ModalBank<S>::required_bytes(1, 1) + 2 * bdsm::Cluster<S>::required_bytes(hc) +
                        bdsm::Cluster<S>::required_bytes(fc) +
                        bdsm::SubstepGroup<S>::required_bytes(total, K, total) + 32 * bdsm::Arena::kAlign;
    for (int k = 0; k < strings; ++k) bytes += bdsm::CBString<S>::required_bytes(modes[k], 3);
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    // 2. The soundboard: the key's own, one mode from its mass, loss and stiffness.
    bdsm::ModeCoeffs bc;
    if (board.init(*arena, 1, 1, fs) != bdsm::Status::ok ||
        bdsm::design_physical_mode(s.board.mass_kg, s.board.resistance_kg_s, s.board.stiffness_n_m, fs, bc) !=
            bdsm::Status::ok)
      return false;
    board.set_mode(0, bc);
    board.set_weight(0, 0, 1.0);
    board.prepare();
    // 3. The layout, if asked for: room for every string, four ports each (three inside, and the end).
    if (use_layout) {
      const typename bdsm::StringLayout<S>::Capacity lc{strings, total, 4};
      sarena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<S>::required_bytes(lc));
      if (layout.init(*sarena, lc) != bdsm::Status::ok) return false;
    }
    // 4. The strings, designed for K times the host's rate, since that is where their modes step: the
    // hammer's port as wide as its felt, and the damper's port with its dashpot, pressed or lifted.
    const double pos[3] = {s.hammer.strike_position, s.pickup_position, s.damper.position};
    for (int k = 0; k < strings; ++k) {
      const bdsm::StringPhysics sp = bdsm::StringKey<S>::polarized(s, k / 2, k % 2);
      const bdsm::Status st =
          use_layout ? str[k].init(layout, modes[k], 3, K * fs) : str[k].init(*arena, modes[k], 3, K * fs);
      if (st != bdsm::Status::ok ||
          bdsm::configure_cb_string(str[k], sp, std::span<const double>(pos, 3)) != bdsm::Status::ok)
        return false;
      if (s.hammer.width_m > 0.0 &&
          bdsm::set_span_port(str[k], sp, 0, s.hammer.strike_position, s.hammer.width_m) != bdsm::Status::ok)
        return false;
      const double c_full = bdsm::damper_c_for_t60(sp, s.damper.position, s.damper.width_m, s.damper.t60_s);
      if (bdsm::configure_damper(str[k], sp, 2, s.damper, c_full) != bdsm::Status::ok) return false;
      if (!engaged && str[k].set_dashpot(0.0) != bdsm::Status::ok) return false;
    }
    // 5. The two clusters and the group. The strings belong to the fast cluster; their ends stand on the
    // host's one row, the vertical ones with weight 1, the horizontal ones with less, since the board gives
    // way less in that direction.
    if (host.init(*arena, hc, fs) != bdsm::Status::ok || host.add_bank(&board) != 0 ||
        fast.init(*arena, fc, K * fs) != bdsm::Status::ok ||
        group.init(*arena, &fast, K, total, total) != bdsm::Status::ok)
      return false;
    const int gi = host.add_substep_group(&group);
    const double wh = std::sqrt(s.horizontal_admittance_factor);
    for (int k = 0; k < strings; ++k)
      if (host.add_substep_string(gi, fast.add_string(&str[k]), 0, 0, k % 2 == 0 ? 1.0 : wh) < 0)
        return false;
    if (host.prepare() != bdsm::Status::ok) return false;
    // 6. Every mode of every string set ringing. A sub-stepped string needs no call for that: the next step
    // takes its state as it finds it. sync_boundaries() puts the strings' ends on the board; the board is at
    // rest, so here it moves nothing.
    for (int k = 0; k < strings; ++k)
      for (int n = 0; n < str[k].bank().modes(); ++n)
        str[k].bank().set_state(n, 1e-5 / (n + 1), 1e-2 * std::cos(n));
    host.sync_boundaries();
    return true;
  }
};

/// Idle steps of C4's six strings with K = 2, 48 samples per iteration. range(0) = 0: each string's modes in
/// arrays of their own, as every key of this engine stores its sub-stepped strings; 1: all of them in one
/// StringLayout, which keeps the modes of strings with four ports, as these are, in blocks of four. No key is
/// built that way: the tests do it, and this entry times it. range(1) = 1: the damper pressed, whose map
/// couples the modes; 0: lifted. The two layouts give the same samples, bit for bit, and differ in how the
/// passes reach the modes. With quiet the key takes the short path, without it the idle step in full. Not
/// timed: the building.
void idle_steps(benchmark::State& state, bool quiet) {
  bdsm::DenormalGuard guard;
  bdsm::StringKeySpec spec = bdsm::default_piano_key(60, 48000.0);
  spec.substeps = 2;
  spec.damper = bdsm::default_piano_damper(60);
  auto g = std::make_unique<IdleGroup>(spec, state.range(0) != 0, state.range(1) != 0);
  if (!g->ok) {
    state.SkipWithError("the group did not build");
    return;
  }
  using LiveSet = bdsm::Cluster<S>::LiveSet;
  g->host.set_live_set(quiet ? LiveSet::on : LiveSet::off);
  const std::uint64_t idle0 = g->group.idle_steps();
  std::uint64_t steps = 0;
  std::uint64_t quiet_blocks = 0;
  for (auto _ : state) {
    for (int t = 0; t < 48; ++t) g->host.step();
    steps += 48;
    quiet_blocks += g->group.quiet() ? 1 : 0;
    benchmark::DoNotOptimize(g->board.velocity(0));
  }
  state.counters["ns_per_key_step"] = per_sample(state, 48.0 * 1e-9);
  const double n = steps > 0 ? static_cast<double>(steps) : 1.0;
  state.counters["idle_share"] = static_cast<double>(g->group.idle_steps() - idle0) / n;
  if (quiet) state.counters["quiet_share"] = 48.0 * static_cast<double>(quiet_blocks) / n;
  // An unprepared cluster stops early in its step, and the time would mean nothing.
  if (!g->host.prepared()) state.SkipWithError("the host is not prepared");
}
/// The idle step in full.
void BM_SubstepIdleLayout(benchmark::State& state) { idle_steps(state, false); }
/// The short path of a key that nothing touches.
void BM_SubstepQuietLayout(benchmark::State& state) { idle_steps(state, true); }
BENCHMARK(BM_SubstepIdleLayout)->ArgsProduct({{0, 1}, {0, 1}})->Unit(benchmark::kNanosecond);
BENCHMARK(BM_SubstepQuietLayout)->ArgsProduct({{0, 1}, {0, 1}})->Unit(benchmark::kNanosecond);

}  // namespace
