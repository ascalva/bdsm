// Top-octave sub-stepping (ADR-0002 section 6, step A6). Every benchmark runs the audio path's
// sample type, bdsm::sample_t (double unless BDSM_FLOAT); float stays only in the keys' output buffers,
// the host's format.
//
// BM_SubsteppedKey/K/mode: the C7 key (MIDI 96, the table's unison 3) on the M2 lumped
//   board at 48 kHz, K = 0 the host rate (ADR-0001's step) or K sub-steps (ADR-0002 6.2).
//   mode 0, idle: no contact can close (a sub-stepped key's short path, bdsm/junctions/cluster_quiet.hpp);
//     one iteration = one 48-sample block, core_share_48k = 48000 * time / 48.
//   mode 1, strike window: an ff throw (velocity 127) and the next 192 samples (the approach, the
//     contact of about 52 host samples, the release); one iteration = one window,
//     ns_per_sample = time / 192.
// BM_TopChordFF/n/sel: the worst block (ADR-0002 6.9, Q8): n keys of the top octave (C8
//   down to D#7, unison 3) struck ff at the start of one 128-sample block of a KeyChord on the
//   board stand-in (81 modes and the 32 high-band elements), timed from the strikes to the end
//   of that block (manual time: the reported time is the mean over the timed blocks); between
//   timed blocks the keys settle for 8 untimed blocks (the hammers caught) while the strings ring
//   on, so the blocks are alike but not identical. sel 0: every key at the host rate (the cost
//   before this step); sel 1: each key at the selection table's K (substep_count at 48 kHz, e_tol
//   1 dB). Counters: block_share = the mean block's time / 2.667 ms, its share of one core in real
//   time; worst_block_us and worst_block_share = the slowest timed block of the run in wall-clock
//   time (a per-block maximum: preemption by other processes included); worst_block_cpu_us = the
//   largest CPU time of one timed block (std::clock: the process's CPU time, so time the thread
//   was not running is left out; on Windows std::clock is wall-clock time; both maxima grow under
//   load, when the thread can land on a slower core); block_runs_max = the most fast-side runs
//   (all keys) in one timed block, the worst block's work without the scheduler's noise;
//   failures = the Newton failures counted over the whole run, timed and untimed blocks (runs
//   that miss ADR-0001 5.4's tolerance after P_max runs count there: float's rounding can leave
//   some in the float configuration, PROGRESS.md). n = 0 is the idle chord.
// BM_DampedSubsteppedKey/note/K/mode: the M2 key of `note` (the table's unison, 6 strings
//   from F2 up) with the table's damper on every string (StringKeySpec::damper) at 48 kHz, at the
//   host rate (K = 0) or sub-stepped (ADR-0002 Q3 on step A6: the collapsed coupled map).
//   mode 0, idle with the dampers engaged: a note struck lifted, caught, then the dampers down;
//     one iteration = one 48-sample block, ns_per_key_step = time / 48.
//   mode 1, idle with the dampers lifted (the per-mode map). Both by the short path of a key that nothing
//     touches.
//   mode 2, the strike window with the damper resting on the strings (the coupled runs): an ff
//     throw and the next 192 samples; ns_per_key_step = time / 192.
//   mode 3, a lift's commit: one host update committing the key's 6 strings at c = 0 (a frame
//     stages an engaged c, then the note-on lift sets every target to 0 and applies them at once:
//     the hook, then for a sub-stepped string the group's c-dependent tables and G' rows, Z^(K),
//     its fast contact matrices once, and the host row); one iteration = one update.
//   mode 4, an engaged commit: the same update committing the frame's engaged c (0.5-0.8 c_full,
//     another at each iteration), applied at once by lift_now of a damper the key does not have
//     (DamperDriver::lift_now applies every staged change; the key's one damper keeps its frame):
//     for a sub-stepped string also the unit response's K efforts (O(K^2)), x_r and the predicate's
//     term, which a lift skips.
// BM_SubstepIdleLayout/layout/engaged: the A6 group's idle host step (ADR-0002 6.6, the collapsed
//   map: Cluster::substep_idle_relation and substep_idle_commit, each string's flows recomputed after
//   it) of the M2 key of MIDI 60 (the table's unison: 6 strings with hammer, pickup and damper ports,
//   four-port banks, 4-mode blocks in a layout), sub-stepped K = 2 in one group on a one-mode board,
//   with no hammer (no contact can close: every step is idle), the strings ringing at the start.
//   layout 0: the strings carved from an arena (contiguous mode columns); 1: from one StringLayout
//   (in blocks, ADR-0003 6.3: the strided paths, the idle commit's fused pass on Blocked addressing
//   or its loop through with_modes, and recompute_flows' strided form), which only the tests built
//   before. engaged 1: the damper resting on every string (the dashpot's fused pass); 0: lifted (the
//   per-mode map). One iteration = one 48-sample block, ns_per_key_step = time / 48; idle_share =
//   the group's idle host steps per host step (1: every step idle). The live set is off, and with it the
//   short path, so that this times the idle path of a key whose certificate has ended.
// BM_SubstepQuietLayout/layout/engaged: the same key by the short path (cluster_quiet.hpp), as it runs
//   whenever nothing touches it; quiet_share = the blocks after which the group was quiet, per block.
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

using S = bdsm::sample_t;  // the audio path's sample type

benchmark::Counter per_sample(const benchmark::State& state, double samples_per_iteration) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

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

constexpr int kChordBlock = 128;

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
    for (int b = 0; b < 8; ++b) chord->process(block, kChordBlock);  // the hammers return and are caught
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
  if (mode == 0 || mode == 1) {  // a note: lifted, struck, caught; then the dampers down (mode 0)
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
    // Mode 3 lifts the key's damper (0); mode 4 names one it does not have (1), which applies the
    // frame's engaged c.
    const int lift = mode == 3 ? 0 : 1;
    int i = 0;
    for (auto _ : state) {
      (void)key->damper().set_engagement(0, 0.5 + 0.1 * (i++ % 4));  // stages the 6 strings
      benchmark::DoNotOptimize(key->damper().lift_now(lift));        // commits them at once
    }
    if (mode == 4 && !(key->damper().applied(0) > 0.0)) state.SkipWithError("the commit was not engaged");
  }
}
BENCHMARK(BM_DampedSubsteppedKey)
    ->ArgsProduct({{43, 60, 84, 89}, {0, 2, 4}, {0, 1, 2, 3, 4}})
    ->Unit(benchmark::kNanosecond);

/// The A6 group of BM_SubstepIdleLayout: a key's strings (hammer, pickup and damper ports, the
/// table's damper on each) sub-stepped in one group on a one-mode board, carved from an arena or
/// from one StringLayout; no hammer (tests/cpp/test_substep_dampers.cpp's Rig without it).
struct IdleGroup {
  static constexpr int kMaxStrings = 6;
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::HeapArena> sarena;  // the layout's store
  bdsm::ModalBank<S> board;
  bdsm::StringLayout<S> layout;
  bdsm::CBString<S> str[kMaxStrings];
  bdsm::Cluster<S> host;
  bdsm::Cluster<S> fast;
  bdsm::SubstepGroup<S> group;
  int strings = 0;
  bool ok = false;

  IdleGroup(const bdsm::StringKeySpec& s, bool use_layout, bool engaged) {
    ok = build(s, use_layout, engaged);
  }

  bool build(const bdsm::StringKeySpec& s, bool use_layout, bool engaged) {
    const int K = s.substeps;
    const double fs = s.fs;
    strings = 2 * s.unison;
    if (K < 1 || strings > kMaxStrings || !s.damper.has_damper) return false;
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
    bdsm::ModeCoeffs bc;
    if (board.init(*arena, 1, 1, fs) != bdsm::Status::ok ||
        bdsm::design_physical_mode(s.board.mass_kg, s.board.resistance_kg_s, s.board.stiffness_n_m, fs, bc) !=
            bdsm::Status::ok)
      return false;
    board.set_mode(0, bc);
    board.set_weight(0, 0, 1.0);
    board.prepare();
    if (use_layout) {
      const typename bdsm::StringLayout<S>::Capacity lc{strings, total, 4};
      sarena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<S>::required_bytes(lc));
      if (layout.init(*sarena, lc) != bdsm::Status::ok) return false;
    }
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
    // The strings ringing (set directly; sync_boundaries takes them in).
    for (int k = 0; k < strings; ++k)
      for (int n = 0; n < str[k].bank().modes(); ++n)
        str[k].bank().set_state(n, 1e-5 / (n + 1), 1e-2 * std::cos(n));
    host.sync_boundaries();
    return true;
  }
};

// BM_SubstepIdleLayout and BM_SubstepQuietLayout: the A6 group's idle host step, by the idle path and by a
// quiet key's short one (the header comment).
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
  if (!g->host.prepared()) state.SkipWithError("the host is not prepared");
}
void BM_SubstepIdleLayout(benchmark::State& state) { idle_steps(state, false); }
void BM_SubstepQuietLayout(benchmark::State& state) { idle_steps(state, true); }
BENCHMARK(BM_SubstepIdleLayout)->ArgsProduct({{0, 1}, {0, 1}})->Unit(benchmark::kNanosecond);
BENCHMARK(BM_SubstepQuietLayout)->ArgsProduct({{0, 1}, {0, 1}})->Unit(benchmark::kNanosecond);

}  // namespace
