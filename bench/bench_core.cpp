// -- Benchmarks / Core: the physics core's parts, alone and joined at a piano's size ------------------------
// OBJECT:    what the core's parts cost on one thread, from the smallest up: a bank of modes; the 460 string
//            banks of a piano on a soundboard's bridge; the board's own output; the bridge's changes at
//            control rate; the junction and the contact solves; one whole key; and a string's step cut into
//            the units that several threads could share.
// INVARIANT: every derived counter follows from the CPU time and the work done, whatever the number of
//            iterations; a cluster of a piano's size steps its strings in the form its entry names (all of
//            them in one pass, or each by itself), and on a two-axis bridge on its 32 rows, or the entry
//            reports an error and no time; BM_ContactFallback takes the contact solver's fallback on at
//            least half of its steps.
// ENFORCED:  test: check_counters.py (ctest's bench_counters) runs one entry each of BM_ModalBank,
//            BM_PianoScaleCluster, BM_JunctionCluster, BM_StringKey and BM_ContactFallback, and holds their
//            counters to the CPU time (1e-6 relative) and the fallback's share to 0.5 or more; structural:
//            a check of the cluster before the timed loop (SkipWithError). The times are held by nothing:
//            compare.py sets them against baseline.json, and only reports unless BDSM_BENCH_STRICT=1.
// SEE:       modal_bank.hpp, string_layout.hpp, cluster.hpp, contact.hpp, bridge.hpp, string_key.hpp and
//            bridge_key.hpp (what is timed); tests/cpp/t21/builders.hpp (scale_physics and PianoScaleWired,
//            shared with the tests' scenes); docs/PROGRESS.md (the numbers, change by change).
//
// The model in a few words. A vibrating body, a string or a soundboard, is a sum of damped modes, each an
// oscillator with a displacement q and a velocity v. A bank (ModalBank) holds one body's modes and moves
// them by one sample. Bodies meet at ports: at a port a body takes an effort, the force [N] acting there,
// and gives a flow, the velocity [m/s] of that point, a weighted sum over its modes. A cluster (Cluster)
// joins bodies: each sample it lets them all move freely, solves the forces they put on each other, and
// applies those. A string on a bridge (CBString) is a bank with one port more, for the end that the bridge
// moves, and it stands here twice, once for each direction it vibrates in (its two polarizations, vertical
// and horizontal): 230 strings, about a piano's number, are 460 banks.
//
// The entries. A name reads BM_Family<type>/argument/argument; the type is bdsm::sample_t, the audio path's
// number type (double by default). BM_ContactSolveWarm and BM_StringKey are no templates, so their names have
// no type. Every argument value that is run is in this table; the comment above each function says what the
// arguments do.
//
//   family                         arguments: every value run                                  one iteration
//   BM_ModalBank                   modes/ports: 16/2, 48/2, 96/1, 96/2, 96/3, 96/4, 1024/2,    a sample
//                                  4096/2, 300/16
//   BM_PianoScaleCluster           strings/mode cap: 230/48, 230/96                            a sample
//   BM_PianoScaleClusterPerBank    strings/mode cap: 230/48                                    a sample
//   BM_PianoScaleTwoAxisProxy      strings/mode cap: 230/48, 230/96                            a sample
//   BM_PianoScaleTwoAxis           strings/mode cap/board's top frequency [Hz]: 230/48/1500,   a sample
//                                  230/48/2300, 230/96/1500
//   BM_PianoScaleTwoAxisHighBand   the same three: 230/48/1500                                 a sample
//   BM_PianoScaleTwoAxisWired      strings/mode cap/output: 230/48/0 without, 230/48/1 with    a sample
//   BM_BoardRadiate                output: 0 two microphones, 1 the volume velocity            a sample
//   BM_BoardElements               high band: 0 without its elements, 1 with all 32            a sample
//   BM_HighBandDrive               channels: 32                                                a sample
//   BM_HostRank1                   none                                                        one update
//   BM_HostRebuild32               none                                                        one rebuild
//   BM_JunctionCluster             rigid rows/board modes/modes per piece: 16/300/48,          a sample
//                                  0/300/48, 8/300/48, 16/16/4, 0/16/4
//   BM_JunctionCluster32Proxy      the same three: 32/300/48, 0/300/48, 32/16/4                a sample
//   BM_JunctionPrepare             board modes: 300                                            one change
//   BM_ContactSolveWarm            none                                                        one solve
//   BM_ContactFallback             none (it runs at 96 kHz)                                    a sample
//   BM_StringKey                   strings/mode cap (0: none): 1/0, 3/0, 1/40                  48 samples
//   BM_BridgeKey                   output: 0 two microphones, 1 the volume velocity            48 samples
//   BM_RangeKernels<type, P>       mode ranges 0, 1, 2, 4/port ranges 1, P/padded 1, 0,        a sample
//                                  for P = 1, 2, 3 and 4 ports
//   BM_StringRanges<type, P>       the same                                                    a sample
//
// What the counters say, beside the time of an iteration. A rate is taken over the thread's CPU time.
//
//   items_per_second       mode-steps a second (one mode moved by one sample), where the work is modes; in
//                          BM_StringKey and BM_BridgeKey, samples a second; in the two range families,
//                          slots a second (a slot is a mode, or an empty place that pads a string)
//   modes_per_sample_48k   how many modes a core could move in real time at 48 kHz, at this cost per mode
//   core_share_48k         the share of a core that the work needs in real time at 48 kHz: the time per
//                          sample over the 20.8 us that a sample lasts. Above 1 it cannot keep up
//   core_share_96k         the same at 96 kHz, where a sample lasts 10.4 us
//   fallback_share         the share of steps whose joint contact solve failed (BM_ContactFallback)
//   modes, board_modes,    the size of what was built: every mode, of the strings and the board or of the
//   elements, mics         board and its pieces of bridge; the board's alone; the high-band elements, which
//                          modes leaves out; the board's microphones
//
// Why most functions begin with a DenormalGuard. What moves dies away where nothing drives it. On its way to
// zero it passes through the subnormal numbers, the smallest that a double can hold, and arithmetic on those
// can take a slow path. The guard makes the thread round them to zero, as every thread that renders audio
// does.
//
// Not here: the whole instrument (bench_piano.cpp); a piano's strings with dampers (bench_dampers.cpp), and
// with hammers in contact (bench_proxy.cpp); the bridge's control-rate updates in detail
// (bench_host_updates.cpp); keys stepped at several times the sample rate (bench_substep.cpp); a step run as
// jobs (bench_job.cpp, on one participant and for three families also on four; bdsm_threads, on several
// cores).

#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/assemblies/high_band_tail.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/assemblies/synthetic_board.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/contact.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

#include "t21/builders.hpp"

// ===========================================================================================================
// Shared pieces
// ===========================================================================================================

namespace {
constexpr double kFs = 48000.0;  ///< the sample rate of every entry but BM_ContactFallback [Hz]
constexpr double kPi = 3.14159265358979323846;

/// The core_share counters: rate_hz times the time per sample, the share of one core that a stream at
/// rate_hz needs. The library divides a rate counter's value by the CPU time it measured, and kInvert turns
/// the quotient over; so the value handed over is the sound made in seconds, the samples stepped over
/// rate_hz.
benchmark::Counter core_share(const benchmark::State& state, double samples_per_iteration, double rate_hz) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration / rate_hz,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

/// Fill a bank for BM_ModalBank: mode n at 40 + 15 n Hz, decaying at 1 + 0.01 n per second, 10 g; weights
/// sin((n + 1) pi (0.125 + 0.3 p)) at port p, the shapes of a string's modes; every mode in motion.
template <class T>
void setup_bank(bdsm::ModalBank<T>& bank, int modes, int ports) {
  for (int n = 0; n < modes; ++n) {
    bdsm::ModeCoeffs c;
    // The status is dropped. A frequency at or above half the sample rate is refused, and c then stays what
    // it is here, a free unit mass that no force moves. That happens to the 2,498 modes from 24 kHz up in the
    // bank of 4096. They cost as much as the others: a loop over modes does not look at what a mode is.
    (void)bdsm::design_resonant_mode(40.0 + 15.0 * n, 1.0 + 0.01 * n, 0.01, kFs, c);
    bank.set_mode(n, c);
    for (int p = 0; p < ports; ++p) bank.set_weight(p, n, std::sin((n + 1) * kPi * (0.125 + 0.3 * p)));
  }
  bank.prepare();
  for (int n = 0; n < modes; ++n) bank.set_state(n, 0.0, 1e-3 * std::cos(n));
}

// ===========================================================================================================
// One bank of modes
// ===========================================================================================================

/// One bank alone, range(0) modes with range(1) ports: a free pass (where each mode goes with no new force)
/// and an apply (the force's part, and the flows at the ports), one sample per iteration. This is what a
/// mode costs, and every larger entry is made of modes.
///
/// A bank of one to four ports runs a kernel written for its number of ports: that is the case of a string.
/// More ports take the generic path, the case of a soundboard; 300/16 has a soundboard's size, 300 modes and
/// a port for each of 16 bridge segments. Only port 0 is pushed. The kernels fold in every port's effort all
/// the same, but the generic path skips a port without one, so a board that is pushed on every port costs
/// more than 300/16 says (BM_BoardElements pushes all 32 of its ports).
///
/// Left out: an effort known before the step (a free pass can take one), the energy audit, sleep.
template <class T>
void BM_ModalBank(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const int modes = static_cast<int>(state.range(0));
  const int ports = static_cast<int>(state.range(1));
  bdsm::HeapArena arena(bdsm::ModalBank<T>::required_bytes(modes, ports));
  bdsm::ModalBank<T> bank;
  (void)bank.init(arena, modes, ports, kFs);
  setup_bank(bank, modes, ports);
  double e[bdsm::ModalBank<T>::kMaxPorts] = {};
  for (auto _ : state) {
    bank.free_pass(nullptr);
    e[0] = 1e-6;  // 1 uN, at every sample
    bank.apply(e);
    benchmark::DoNotOptimize(bank.flow_end(0));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * modes);
  // Mode-steps per second of CPU time, over the 48000 samples that a second of sound takes.
  state.counters["modes_per_sample_48k"] = benchmark::Counter(
      static_cast<double>(state.iterations()) * modes / 48000.0, benchmark::Counter::kIsRate);
}
BENCHMARK(BM_ModalBank<bdsm::sample_t>)
    ->Args({16, 2})
    ->Args({48, 2})
    ->Args({96, 1})
    ->Args({96, 2})
    ->Args({96, 3})
    ->Args({96, 4})
    ->Args({1024, 2})
    ->Args({4096, 2})
    ->Args({300, 16});

// ===========================================================================================================
// The strings of a piano on its bridge
// ===========================================================================================================
//
// The bridge is cut into 16 segments, and every string stands on one of them. A string's end moves with its
// segment and pushes back on it, so each string feels all the others through the board. The cluster solves
// that within the sample. What the strings of a segment push back is summed into one row of a small linear
// system, whose unknowns are the segments' motions; the rows are solved together, and every string gets the
// motion of its end (cluster.hpp calls it the host elimination: the board is the strings' host). One row for
// each segment makes a 16 x 16 system.
//
// Every string is in motion here, as with the sustain pedal down after many keys. Nothing strikes them and no
// damper rests on them, so what is timed is the strings, the board and the rows between them.

/// The strings of a piano on a board with one vertical row for each bridge segment, in one cluster. The
/// numbers of the board are placeholders: the counts are what matters for the time.
///
/// The board: board_modes modes at 50 + 5 n Hz, decaying at 20 per second, 2 kg each. String i stands on
/// segment i % segments: plain steel, 0.62 m long and 1.05 mm thick, tuned, its stiffness aside, to
/// 27.5 x 2^(i / 30) Hz (t21::scale_physics), with two polarizations and a port at an eighth of its length,
/// where a hammer would strike. Each polarization has the modes below 16 kHz, modes_per_string at most. At
/// its low notes a string this short is slack, and its stiffness spreads the modes: none of the 230 strings
/// has more than 54. So a cap of 96 keeps every mode, 14,630 in all, and a cap of 48 cuts the lowest strings
/// and leaves 13,866.
///
/// use_layout: the modes of all strings lie in one StringLayout, one string after another in memory, and the
/// cluster steps them as one run, in one pass. The piano keeps the strings it steps at the sample rate in
/// such a layout, but not those of its sub-stepped keys (piano.hpp). Without it every string is a bank of its
/// own, which each step calls twice, for the free pass and for the apply.
///
/// two_axis: what a bridge that also moves sideways costs, without being one. Such a bridge has a second,
/// horizontal row for each segment (ADR-0001 section 10 decided for it; PianoScaleTwoAxis below is the real
/// one). Here the board gets 16 more ports with placeholder weights: other mode shapes, scaled by sqrt(0.1),
/// the reduced horizontal admittance of ADR-0001 5.2. The horizontal polarization of a string hangs on its
/// segment's second row with weight 1, instead of on the vertical row with weight sqrt(0.1). It measures a
/// board of 32 ports and a 32 x 32 system.
template <class T>
struct PianoScale {
  std::unique_ptr<bdsm::HeapArena> arena;                   ///< the memory of every part; released last
  bdsm::ModalBank<T> board;                                 ///< the soundboard, the strings' host
  bdsm::StringLayout<T> layout;                             ///< every string's modes, with use_layout
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;  ///< two for each string: vertical, horizontal
  bdsm::Cluster<T> cluster;                                 ///< the board and the strings, solved together

  /// Build the scene and set it in motion (see the struct). The statuses are dropped; piano_scale asks the
  /// cluster whether it is prepared.
  PianoScale(int n_strings, int segments, int board_modes, int modes_per_string, bool use_layout,
             bool two_axis = false) {
    const int rows = two_axis ? 2 * segments : segments;  // the board's ports: vertical, then horizontal
    // 1. The sizes: the mode count of each string, then the bytes of every part.
    std::vector<int> mode_counts;
    for (int i = 0; i < n_strings; ++i)
      mode_counts.push_back(
          std::min(modes_per_string, bdsm::string_mode_count(physics(i, modes_per_string), kFs)));
    std::size_t bytes = bdsm::ModalBank<T>::required_bytes(board_modes, rows);
    typename bdsm::Cluster<T>::Capacity cap{.banks = 1,
                                            .strings = 2 * n_strings,
                                            .ports = 1,
                                            .junctions = 0,
                                            .contacts = 0,
                                            .terms = 1,
                                            .host_ports = rows};
    bytes += bdsm::Cluster<T>::required_bytes(cap);
    // Two banks for each string, two ports for each bank: the struck point and the end on the bridge.
    typename bdsm::StringLayout<T>::Capacity lcap{2 * n_strings, 0, 2};
    for (const int m : mode_counts) lcap.modes += 2 * m;
    bytes += use_layout ? bdsm::StringLayout<T>::required_bytes(lcap)
                        : static_cast<std::size_t>(2 * n_strings) *
                              bdsm::CBString<T>::required_bytes(modes_per_string, 1);
    arena = std::make_unique<bdsm::HeapArena>(bytes + 4096);
    // 2. The board.
    (void)board.init(*arena, board_modes, rows, kFs);
    for (int n = 0; n < board_modes; ++n) {
      bdsm::ModeCoeffs c;
      (void)bdsm::design_resonant_mode(50.0 + 5.0 * n, 20.0, 2.0, kFs, c);
      board.set_mode(n, c);
      for (int s = 0; s < segments; ++s) board.set_weight(s, n, std::sin((n + 1) * 0.37 * (s + 1)));
      for (int s = segments; s < rows; ++s)  // horizontal rows: placeholder admittances
        board.set_weight(s, n, std::sqrt(0.1) * std::sin((n + 1) * 0.53 * (s - segments + 1)));
    }
    board.prepare();
    // 3. The strings, each polarization on its row.
    if (use_layout) (void)layout.init(*arena, lcap);
    (void)cluster.init(*arena, cap, kFs);
    const int b = cluster.add_bank(&board);
    for (int i = 0; i < n_strings; ++i) {
      const bdsm::StringPhysics sp = physics(i, modes_per_string);
      for (int pol = 0; pol < 2; ++pol) {
        auto s = std::make_unique<bdsm::CBString<T>>();
        const int m = mode_counts[static_cast<std::size_t>(i)];
        (void)(use_layout ? s->init(layout, m, 1, kFs) : s->init(*arena, m, 1, kFs));
        const double pos[1] = {0.125};
        (void)bdsm::configure_cb_string(*s, sp, pos);
        // On one axis both polarizations push the vertical row, the horizontal one with the smaller weight.
        if (pol == 0 || !two_axis)
          cluster.add_string(s.get(), b, i % segments, pol == 0 ? 1.0 : std::sqrt(0.1));
        else
          cluster.add_string(s.get(), b, segments + i % segments, 1.0);
        strings.push_back(std::move(s));
      }
    }
    // 4. The rows' system factored, then the first mode of every string set moving at 1 mm/s.
    (void)cluster.prepare();
    for (auto& s : strings) s->bank().set_state(0, 0.0, 1e-3);
  }

  /// The physics of string i, with a cap of modes_per_string modes: the one the tests' scenes use.
  static bdsm::StringPhysics physics(int i, int modes_per_string) {
    return bdsm::t21::scale_physics(i, modes_per_string);
  }
};

/// What the three families below run: a PianoScale of range(0) strings, at most range(1) modes for each
/// polarization, on 16 segments of a 300-mode board; one step of the cluster, one sample, per iteration.
///
/// It is the layout's best case. The pass over a layout string that ends a step also works out how the string
/// moves freely in the next, and the next step uses that, unless the string was given a new state or a force
/// known in advance, or the step keeps an energy audit (string_layout.hpp, "The precomputed free pass and the
/// fresh flag"; ADR-0002 section 2). None of these happens here.
template <class T, bool Layout, bool TwoAxis = false>
void piano_scale(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  PianoScale<T> ps(static_cast<int>(state.range(0)), 16, 300, static_cast<int>(state.range(1)), Layout,
                   TwoAxis);
  // An unprepared cluster would only count samples, and strings in other runs would take another path.
  if (!ps.cluster.prepared() || ps.cluster.string_runs() != (Layout ? 1 : 0)) {
    state.SkipWithError("the cluster did not prepare, or the strings did not form the expected runs");
    return;
  }
  std::int64_t modes = ps.board.modes();
  for (auto& s : ps.strings) modes += s->bank().modes();
  for (auto _ : state) {
    ps.cluster.template step<false>();
    benchmark::DoNotOptimize(ps.board.flow_end(0));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * modes);
  state.counters["modes"] = static_cast<double>(modes);
  state.counters["core_share_48k"] = core_share(state, 1.0, 48000.0);  // one iteration = one sample
}

/// Every string of a piano ringing, in one layout and one run. It leaves out what makes them ring, what stops
/// them and what is heard: hammers and their contacts, dampers, the board's output.
template <class T>
void BM_PianoScaleCluster(benchmark::State& state) {
  piano_scale<T, true>(state);
}
/// The same strings, each a bank of its own in the arena: what the layout replaced, kept for reference.
template <class T>
void BM_PianoScaleClusterPerBank(benchmark::State& state) {
  piano_scale<T, false>(state);
}
/// The same strings in the layout on 32 rows with placeholder weights: what a two-axis bridge costs
/// (PianoScale's two_axis), not a model of one.
template <class T>
void BM_PianoScaleTwoAxisProxy(benchmark::State& state) {
  piano_scale<T, true, true>(state);
}
BENCHMARK(BM_PianoScaleCluster<bdsm::sample_t>)
    ->Args({230, 48})
    ->Args({230, 96})
    ->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_PianoScaleClusterPerBank<bdsm::sample_t>)->Args({230, 48})->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_PianoScaleTwoAxisProxy<bdsm::sample_t>)
    ->Args({230, 48})
    ->Args({230, 96})
    ->Unit(benchmark::kMicrosecond);

// ===========================================================================================================
// The same strings on the two-axis bridge
// ===========================================================================================================
//
// A bridge segment k has two motions: v_k, up and down with the board, and h_k, sideways, because the bridge
// stands off the board and rocks when the board bends (bridge.hpp; ADR-0002 section 4). A string pushes on
// both, the vertical polarization on v_k and the horizontal on h_k. That makes 32 rows, in the order
// [v_0 .. v_15 | h_0 .. h_15]. The same board modes move them all. So Y_H, the matrix that says how much a
// push on one row changes the velocity of another within a sample, has no zeros that would save work.
//
// The high band. A board's bank stops at some frequency, yet the board goes on taking energy from the strings
// above it. For the modes that are missing stands one high-band element for each segment and direction, 32 in
// all: a small mass on a spring, with a resistance that absorbs (ADR-0002 section 5). What the resistances
// absorb drives a feedback delay network, the FDN tail, which gives the output the dense ringing of those
// modes. On the way it passes a high-pass filter for each element, which keeps the bank's own range out.

/// PianoScale's strings on a real two-axis bridge, in one layout run. String i stands on the segment of note
/// 21 + 88 i / n_strings, both polarizations with weight 1.
///
/// The board is SyntheticBoard, the plate of 1.9 x 1.3 m on which ADR-0002 section 4.4 was worked out, with
/// its modes up to fmax_hz: 182 up to 1500 Hz, 285 up to 2300 Hz. high_band adds default_high_band's 32
/// elements.
template <class T>
struct PianoScaleTwoAxis {
  std::unique_ptr<bdsm::HeapArena> arena;                   ///< the memory of every part; released last
  bdsm::SyntheticBoard sb;                                  ///< the plate's modes, as the bridge reads them
  bdsm::TwoAxisBridge<T> br;                                ///< the board's bank, its 32 ports, its elements
  bdsm::StringLayout<T> layout;                             ///< every string's modes
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;  ///< two for each string: vertical, horizontal
  bdsm::Cluster<T> cluster;                                 ///< the board and the strings, solved together
  bool ok = false;  ///< the cluster prepared, with 32 rows and the strings in one run

  int elements = 0;  ///< the high-band elements: 32, or 0 without high_band

  /// Build the scene and set it in motion; ok says whether that worked.
  PianoScaleTwoAxis(int n_strings, int modes_per_string, double fmax_hz, bool high_band = false) {
    // 1. The sizes: room for 64 elements, twice what is built, and for the one number for each mode that the
    //    bridge keeps beside its bank, the air the mode moves.
    bdsm::SyntheticBoardSpec spec;
    spec.fmax_hz = fmax_hz;
    std::vector<int> mode_counts;
    for (int i = 0; i < n_strings; ++i)
      mode_counts.push_back(std::min(
          modes_per_string, bdsm::string_mode_count(PianoScale<T>::physics(i, modes_per_string), kFs)));
    const int board_modes = bdsm::SyntheticBoard::mode_count(spec);
    typename bdsm::Cluster<T>::Capacity cap{.banks = 1,
                                            .strings = 2 * n_strings,
                                            .ports = 1,
                                            .junctions = 0,
                                            .contacts = 0,
                                            .terms = 1,
                                            .host_ports = 32};
    typename bdsm::StringLayout<T>::Capacity lcap{2 * n_strings, 0, 2};
    for (const int m : mode_counts) lcap.modes += 2 * m;
    const std::size_t bytes =
        bdsm::SyntheticBoard::required_bytes(spec) + bdsm::ModalBank<T>::required_bytes(board_modes, 32, 64) +
        static_cast<std::size_t>(board_modes) * 8 + bdsm::Cluster<T>::required_bytes(cap) +
        bdsm::StringLayout<T>::required_bytes(lcap) + bdsm::HighBandDrive<T>::required_bytes(64) + 8192;
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    // 2. The board, its elements, the bridge.
    if (sb.init(*arena, spec) != bdsm::Status::ok) return;
    bdsm::HighBandElement el[64];
    elements = high_band ? bdsm::default_high_band(sb.description(), kFs, el) : 0;
    if (br.init(*arena, sb.description(), kFs,
                std::span<const bdsm::HighBandElement>(el, static_cast<std::size_t>(elements))) !=
        bdsm::Status::ok)
      return;
    // 3. The strings, each polarization on its row.
    (void)layout.init(*arena, lcap);
    (void)cluster.init(*arena, cap, kFs);
    const int b = cluster.add_bank(&br.board());
    for (int i = 0; i < n_strings; ++i) {
      const bdsm::StringPhysics sp = PianoScale<T>::physics(i, modes_per_string);
      const int k = sb.segment_of_note(21 + (88 * i) / n_strings);
      for (int pol = 0; pol < 2; ++pol) {
        auto s = std::make_unique<bdsm::CBString<T>>();
        (void)s->init(layout, mode_counts[static_cast<std::size_t>(i)], 1, kFs);
        const double pos[1] = {0.125};
        (void)bdsm::configure_cb_string(*s, sp, pos);
        (void)cluster.add_string(s.get(), b, pol == 0 ? br.vertical_port(k) : br.horizontal_port(k), 1.0);
        strings.push_back(std::move(s));
      }
    }
    // 4. The rows' system factored, then the first mode of every string set moving at 1 mm/s.
    ok = cluster.prepare() == bdsm::Status::ok && cluster.host_ports() == 32 && cluster.string_runs() == 1;
    for (auto& s : strings) s->bank().set_state(0, 0.0, 1e-3);
  }
};

/// What the two families below run: PianoScaleTwoAxis with range(0) strings, at most range(1) modes for each
/// polarization and the board's modes up to range(2) Hz; one sample per iteration.
///
/// A step finds the rows' motion with one product by the 32 x 32 matrix. A second one follows for the forces
/// that hammers and junctions put on the rows; there are none here, so the cluster skips it (ADR-0002 4.5).
/// For the layout it is the best case, as in piano_scale.
template <class T, bool HighBand>
void two_axis_bench(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  PianoScaleTwoAxis<T> ps(static_cast<int>(state.range(0)), static_cast<int>(state.range(1)),
                          static_cast<double>(state.range(2)), HighBand);
  if (!ps.ok || (HighBand && ps.elements != 32)) {
    state.SkipWithError("the two-axis cluster did not prepare as 32 rows and one run");
    return;
  }
  std::int64_t modes = ps.br.board().modes();
  for (auto& s : ps.strings) modes += s->bank().modes();
  bdsm::NullDriveSink sink{ps.elements};  // takes the filtered drive and drops it: no FDN is run here
  for (auto _ : state) {
    ps.cluster.template step<false>();
    if constexpr (HighBand) ps.br.drive_fdn(sink);
    benchmark::DoNotOptimize(ps.br.board().flow_end(0));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * modes);
  state.counters["modes"] = static_cast<double>(modes);
  state.counters["board_modes"] = static_cast<double>(ps.br.board().modes());
  state.counters["core_share_48k"] = core_share(state, 1.0, 48000.0);  // one iteration = one sample
}
/// Every string ringing on the two-axis bridge: 230/48/1500 as the base, 230/48/2300 with 103 board modes
/// more, 230/96/1500 with every string mode. It leaves out the high band, the board's output, and as above
/// hammers, contacts and dampers.
template <class T>
void BM_PianoScaleTwoAxis(benchmark::State& state) {
  two_axis_bench<T, false>(state);
}
/// The same with the board's 32 high-band elements, and their drive through its high-pass at every sample.
/// The FDN that the drive is meant for is not run.
template <class T>
void BM_PianoScaleTwoAxisHighBand(benchmark::State& state) {
  two_axis_bench<T, true>(state);
}
BENCHMARK(BM_PianoScaleTwoAxis<bdsm::sample_t>)
    ->Args({230, 48, 1500})
    ->Args({230, 48, 2300})
    ->Args({230, 96, 1500})
    ->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_PianoScaleTwoAxisHighBand<bdsm::sample_t>)->Args({230, 48, 1500})->Unit(benchmark::kMicrosecond);

/// The same strings on the board that BridgeKey and the piano build on, the board stand-in
/// (standin_board.hpp: 81 modes up to 1500 Hz on 2.1 x 1.45 m), with its 32 high-band elements and their
/// drive. range(0) strings, at most range(1) modes for each polarization; one sample per iteration.
///
/// range(2) is the output. 0: the drive is dropped, as in BM_PianoScaleTwoAxisHighBand. 1: it runs the FDN
/// tail, one of its 32 delay lines for each element, and the 81 modes are summed into the pressure at two
/// microphones. That is BridgeKey's output path without its last step, the mix of the two into the channels.
/// Left out, as above: hammers, contacts and dampers.
///
/// The scene is PianoScaleWired from the tests' scene library (tests/cpp/t21/builders.hpp): the tests compare
/// thread counts on the same cluster, and bench_job.cpp times its step as jobs.
template <class T>
void BM_PianoScaleTwoAxisWired(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const bool fdn = state.range(2) != 0;
  bdsm::t21::PianoScaleWired<T> ps(static_cast<int>(state.range(0)), static_cast<int>(state.range(1)), fdn);
  if (!ps.ok || (fdn && !ps.tail.ready())) {
    state.SkipWithError("the wired two-axis cluster did not build");
    return;
  }
  std::int64_t modes = ps.br.board().modes();
  for (auto& s : ps.strings) modes += s->bank().modes();
  bdsm::NullDriveSink sink{ps.elements};
  double p[bdsm::kMaxBoardMics] = {};
  for (auto _ : state) {
    ps.cluster.template step<false>();
    if (fdn) {
      ps.br.drive_fdn(ps.tail);
      ps.tail.template step<false>();
      ps.br.radiate(p);
      benchmark::DoNotOptimize(p[0] + ps.tail.out(0));
    } else {
      ps.br.drive_fdn(sink);
    }
    benchmark::DoNotOptimize(ps.br.board().flow_end(0));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * modes);
  state.counters["modes"] = static_cast<double>(modes);
  state.counters["board_modes"] = static_cast<double>(ps.br.board().modes());
  state.counters["core_share_48k"] = core_share(state, 1.0, 48000.0);  // one iteration = one sample
}
BENCHMARK(BM_PianoScaleTwoAxisWired<bdsm::sample_t>)
    ->Args({230, 48, 0})
    ->Args({230, 48, 1})
    ->Unit(benchmark::kMicrosecond);

// ===========================================================================================================
// Parts of that step alone: the board's output, its high band, the drive's filter
// ===========================================================================================================

/// What the board gives the output, from the 81 modes of the board stand-in, one sample per iteration.
/// range(0) 0: TwoAxisBridge::radiate, the pressure at the board's two microphones (ADR-0002 8.3's B22),
/// two sums over the modes for each. 1: volume_velocity, the air the whole board moves, one sum over the
/// modes: a proxy for the sound that needs no microphone.
///
/// The board is not stepped: its modes keep the velocities they were given. The FDN's part of the output is
/// left out too. The counter mics is the number of microphones the board has: 2 in both entries, also in the
/// one that computes none.
template <class T>
void BM_BoardRadiate(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  bdsm::HeapArena barena(bdsm::StandinBoard::required_bytes(spec));
  bdsm::StandinBoard sb;
  if (sb.init(barena, spec) != bdsm::Status::ok) {
    state.SkipWithError("the stand-in did not build");
    return;
  }
  const bdsm::BoardDescription d = sb.description();
  bdsm::HeapArena arena(bdsm::TwoAxisBridge<T>::required_bytes(d));
  bdsm::TwoAxisBridge<T> br;
  if (br.init(arena, d, kFs) != bdsm::Status::ok) {
    state.SkipWithError("the bridge did not build");
    return;
  }
  for (int n = 0; n < d.modes; ++n) br.board().set_state(n, 0.0, 1e-4 * std::sin(0.37 * n));
  double p[bdsm::kMaxBoardMics] = {};  // the pressures [Pa], or in p[0] the volume velocity [m^3/s]
  const bool volume = state.range(0) != 0;
  for (auto _ : state) {
    if (volume) {
      p[0] = br.volume_velocity();
    } else {
      br.radiate(p);
    }
    benchmark::DoNotOptimize(p[0] + p[1]);
  }
  state.counters["mics"] = br.mics();
  state.counters["core_share_48k"] = core_share(state, 1.0, 48000.0);
}
BENCHMARK(BM_BoardRadiate<bdsm::sample_t>)->Arg(0)->Arg(1)->Unit(benchmark::kNanosecond);

/// The board's bank alone, SyntheticBoard's 182 modes with 32 ports: a free pass and an apply with a force on
/// every port, as the cluster drives a board whose every row carries strings. One sample per iteration.
///
/// range(0) 0: the modes alone. 1: with the 32 high-band elements. The difference is what the elements cost.
/// Each touches one port only, so the bank keeps them in a list of their own, apart from the modes, which
/// touch every port. ADR-0002 5.7 chose the list for its cost: an estimated 0.05 us per sample, against
/// 0.19-0.21 us measured with the elements as 32 more modes of the board.
///
/// Left out: the cluster around the board, and the elements' drive (BM_HighBandDrive).
template <class T>
void BM_BoardElements(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const bdsm::SyntheticBoardSpec spec;
  bdsm::HeapArena board_arena(bdsm::SyntheticBoard::required_bytes(spec));
  bdsm::SyntheticBoard sb;
  if (sb.init(board_arena, spec) != bdsm::Status::ok) {
    state.SkipWithError("the synthetic board did not build");
    return;
  }
  const bdsm::BoardDescription d = sb.description();
  bdsm::HighBandElement el[64];
  const int ne = state.range(0) != 0 ? bdsm::default_high_band(d, kFs, el) : 0;
  bdsm::HeapArena arena(bdsm::TwoAxisBridge<T>::required_bytes(d, ne));
  bdsm::TwoAxisBridge<T> br;
  if (br.init(arena, d, kFs, std::span<const bdsm::HighBandElement>(el, static_cast<std::size_t>(ne))) !=
      bdsm::Status::ok) {
    state.SkipWithError("the bridge did not build");
    return;
  }
  bdsm::ModalBank<T>& b = br.board();
  for (int n = 0; n < b.modes(); ++n) b.set_state(n, 0.0, 1e-4 * std::cos(n));
  double e[bdsm::ModalBank<T>::kMaxPorts] = {};
  for (int p = 0; p < b.ports(); ++p) e[p] = 1e-3 * std::sin(0.7 * p + 0.1);
  for (auto _ : state) {
    b.free_pass(nullptr);
    b.apply(e);
    benchmark::DoNotOptimize(b.flow_end(0));
  }
  state.counters["elements"] = static_cast<double>(b.elements());
  state.counters["core_share_48k"] = core_share(state, 1.0, 48000.0);
}
BENCHMARK(BM_BoardElements<bdsm::sample_t>)->Arg(0)->Arg(1);

/// The filter between the high-band elements and the FDN (ADR-0002 5.5): range(0) channels, one for each
/// element, each through a high-pass at 1.5 kHz (Butterworth, 4th order: two second-order sections). One
/// sample of every channel per iteration. Left out: the elements, whose place a table takes, and the FDN,
/// whose place a sink takes that drops what it gets.
template <class T>
void BM_HighBandDrive(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const int channels = static_cast<int>(state.range(0));
  bdsm::HeapArena arena(bdsm::HighBandDrive<T>::required_bytes(channels));
  bdsm::HighBandDrive<T> hp;
  if (hp.init(arena, channels, 1500.0, kFs) != bdsm::Status::ok) {
    state.SkipWithError("the drive did not build");
    return;
  }
  // The input: a table of 64 samples, played round and round.
  constexpr int kTable = 64;
  std::vector<double> u(static_cast<std::size_t>(kTable * channels));
  for (std::size_t i = 0; i < u.size(); ++i) u[i] = 1e-3 * std::sin(0.37 * static_cast<double>(i));
  bdsm::NullDriveSink sink{channels};
  int n = 0;
  for (auto _ : state) {
    hp.push(std::span<const double>(u.data() + static_cast<std::size_t>(n * channels),
                                    static_cast<std::size_t>(channels)),
            sink);
    n = (n + 1) % kTable;
    benchmark::DoNotOptimize(hp.last_energy());
  }
  state.counters["core_share_48k"] = core_share(state, 1.0, 48000.0);
}
BENCHMARK(BM_HighBandDrive<bdsm::sample_t>)->Arg(32);

// ===========================================================================================================
// Changes to the 32-row bridge, at control rate
// ===========================================================================================================
//
// The steps above use a matrix worked out beforehand, M Y_H: how every row answers a force on every other
// with the strings hanging on the bridge (cluster.hpp's overview). When a string's tension changes, or a
// damper comes down where the string does not keep what it does to itself (cb_string.hpp, "The added
// partial"; the piano's strings do), the string pushes back on its row with another impedance, and the matrix
// must follow before the next step: on the audio thread, as a rule at a control tick, every 32nd sample.
// There are two ways to follow (ADR-0002 3.7): correct the matrix for the row that changed (the
// Sherman-Morrison formula), or work it out again from nothing. These two entries time one of each, on the
// scene of BM_PianoScaleTwoAxis/230/48/1500; an iteration is one change, not a sample. bench_host_updates.cpp
// has the rest: several rows at once, strings with contacts, a pedal that moves 362 strings.

/// One string's impedance changes and the matrix is corrected for its row: update_string_impedances stages
/// the change, commits it, sums the impedances on that row again and makes one Sherman-Morrison update of the
/// 32 x 32 matrix. One change per iteration.
///
/// The change itself is left out: a new stiffness for the string's end, and the constants that follow from
/// it, with the clock stopped. Stopping and starting the clock leaves about 0.3 us in the time all the same
/// (docs/PROGRESS.md, "Host update service").
template <class T>
void BM_HostRank1(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  PianoScaleTwoAxis<T> ps(230, 48, 1500.0);
  if (!ps.ok) {
    state.SkipWithError("the two-axis cluster did not prepare");
    return;
  }
  // The cluster works the matrix out again after 64 updates, against rounding that adds up. Out of reach
  // here, so that every iteration is one update.
  ps.cluster.set_host_refresh_updates(1 << 30);
  int i = 0;
  for (auto _ : state) {
    state.PauseTiming();
    // The 460 strings in turn, 37 places apart, so that the row changes from one iteration to the next. The
    // end's stiffness goes up by 1% at an even i and down by 1% at an odd one. A string always meets the same
    // of the two, since 460 is even, so its stiffness drifts; the work of an update does not depend on it.
    const int s = (37 * i) % static_cast<int>(ps.strings.size());
    bdsm::CBString<T>& str = *ps.strings[static_cast<std::size_t>(s)];
    str.set_boundary(str.boundary_mass(), str.boundary_stiffness() * ((i & 1) != 0 ? 1.0 / 1.01 : 1.01));
    (void)str.prepare();
    const int one[1] = {s};
    state.ResumeTiming();
    benchmark::DoNotOptimize(ps.cluster.update_string_impedances(one));
    ++i;
  }
  if (!ps.cluster.prepared()) state.SkipWithError("an update failed");
}
/// The matrix worked out again: refresh_hosts collects the strings on each row and their impedances, reads
/// the board's 32 x 32 admittance Y_H, factors the rows' system (Cholesky) and solves for M Y_H. One rebuild
/// per iteration. The strings are not prepared again. Nothing has changed since the last rebuild, but that
/// does not make this one cheaper.
template <class T>
void BM_HostRebuild32(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  PianoScaleTwoAxis<T> ps(230, 48, 1500.0);
  if (!ps.ok) {
    state.SkipWithError("the two-axis cluster did not prepare");
    return;
  }
  for (auto _ : state) benchmark::DoNotOptimize(ps.cluster.refresh_hosts());
  if (!ps.cluster.prepared()) state.SkipWithError("a refresh failed");
}
BENCHMARK(BM_HostRank1<bdsm::sample_t>)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_HostRebuild32<bdsm::sample_t>)->Unit(benchmark::kMicrosecond);

// ===========================================================================================================
// Linear junctions
// ===========================================================================================================
//
// A junction here ties two ports together: rigidly, so that they move as one, or by a spring with a damper
// beside it. Its force depends on the motion that every other junction's force causes, so a cluster finds
// all of them at once, as one linear system for each sample (ADR-0001 section 4):
//
//   lambda0 = A^-1 (C phi - r)
//
//   lambda0   the junctions' forces [N], one row for each junction
//   phi       the velocities at the ports if no junction pulled
//   C         which ports a junction joins: here +1 on one and -1 on the other
//   r         a spring-damper's extension and velocity at the start of the step; 0 for a rigid junction
//   A         how much the forces move the joined ports and, on its diagonal, how much a spring-damper gives
//             way itself; prepare() builds it and factors it, once

/// Banks joined by junctions at the size of DESIGN.md's bridge of 16 segments: a board whose 16 ports are
/// tied, one by one, to four pieces of bridge with 4 ports each. No strings, no contacts. Pieces = 8 makes
/// the 32 rows of a two-axis bridge, on a board of 32 ports.
///
/// The first `rigid` rows are rigid, the rest spring-dampers. The board's modes are PianoScale's. Mode n of
/// piece i lies at 120 + 37 n + 11 i Hz, decays at 8 per second and weighs 50 g. All placeholders: the counts
/// are what matters for the time.
template <class T, int Pieces = 4>
struct JunctionScale {
  static constexpr int kPieces = Pieces;               ///< pieces of bridge
  static constexpr int kPiecePorts = 4;                ///< ports of each piece
  static constexpr int kRows = kPieces * kPiecePorts;  ///< junctions, one for each port of the board
  static constexpr double kSpringNPerM = 1e5;          ///< a spring-damper's stiffness [N/m]
  static constexpr double kDamperKgPerS = 2.0;         ///< a spring-damper's damping [kg/s]

  std::unique_ptr<bdsm::HeapArena> arena;  ///< the memory of every part; released last
  bdsm::ModalBank<T> board;                ///< the board: kRows ports
  bdsm::ModalBank<T> pieces[kPieces];      ///< the pieces of bridge
  bdsm::Cluster<T> cluster;                ///< all of them, joined
  bdsm::Status status = bdsm::Status::ok;  ///< ok if every junction was taken and the cluster prepared

  /// Build the scene and set its modes in motion, all but the first of each piece; status says whether that
  /// worked.
  JunctionScale(int rigid, int board_modes, int piece_modes) {
    typename bdsm::Cluster<T>::Capacity cap{.banks = 1 + kPieces,
                                            .strings = 0,
                                            .ports = 2 * kRows,
                                            .junctions = kRows,
                                            .contacts = 0,
                                            .terms = 2 * kRows,
                                            .host_ports = 0};
    std::size_t bytes =
        bdsm::ModalBank<T>::required_bytes(board_modes, kRows) + bdsm::Cluster<T>::required_bytes(cap);
    bytes += static_cast<std::size_t>(kPieces) * bdsm::ModalBank<T>::required_bytes(piece_modes, kPiecePorts);
    arena = std::make_unique<bdsm::HeapArena>(bytes + 4096);
    (void)board.init(*arena, board_modes, kRows, kFs);
    for (int n = 0; n < board_modes; ++n) {
      bdsm::ModeCoeffs c;
      (void)bdsm::design_resonant_mode(50.0 + 5.0 * n, 20.0, 2.0, kFs, c);
      board.set_mode(n, c);
      for (int s = 0; s < kRows; ++s) board.set_weight(s, n, std::sin((n + 1) * 0.37 * (s + 1)));
    }
    for (int i = 0; i < kPieces; ++i) {
      (void)pieces[i].init(*arena, piece_modes, kPiecePorts, kFs);
      for (int n = 0; n < piece_modes; ++n) {
        bdsm::ModeCoeffs c;
        (void)bdsm::design_resonant_mode(120.0 + 37.0 * n + 11.0 * i, 8.0, 0.05, kFs, c);
        pieces[i].set_mode(n, c);
        for (int p = 0; p < kPiecePorts; ++p) pieces[i].set_weight(p, n, std::sin((n + 1) * 0.53 * (p + 1)));
      }
    }
    (void)cluster.init(*arena, cap, kFs);
    const int b = cluster.add_bank(&board);
    for (int i = 0; i < kPieces; ++i) {
      const int ib = cluster.add_bank(&pieces[i]);
      for (int p = 0; p < kPiecePorts; ++p) {
        const int row = i * kPiecePorts + p;
        const bdsm::Term terms[2] = {{cluster.bank_port(b, row), 1.0}, {cluster.bank_port(ib, p), -1.0}};
        const int j = row < rigid ? cluster.add_rigid(terms)
                                  : cluster.add_spring_damper(terms, kSpringNPerM, kDamperKgPerS);
        if (j < 0) status = bdsm::Status::invalid_argument;
      }
    }
    if (status == bdsm::Status::ok) status = cluster.prepare();
    for (int n = 0; n < board_modes; ++n) board.set_state(n, 0.0, 1e-3 * std::cos(n));
    for (auto& piece : pieces)
      for (int n = 0; n < piece_modes; ++n) piece.set_state(n, 0.0, 1e-3 * std::sin(n));
  }
  /// The modes of the board and of every piece.
  [[nodiscard]] std::int64_t modes() const {
    std::int64_t m = board.modes();
    for (const auto& piece : pieces) m += piece.modes();
    return m;
  }
};

/// What the two families below run: a JunctionScale with range(0) rigid rows, range(1) board modes and
/// range(2) modes in each piece; one step of the cluster, one sample, per iteration.
template <class T, int Pieces>
void junction_cluster(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  JunctionScale<T, Pieces> js(static_cast<int>(state.range(0)), static_cast<int>(state.range(1)),
                              static_cast<int>(state.range(2)));
  if (js.status != bdsm::Status::ok) {
    state.SkipWithError("the junction cluster did not prepare");
    return;
  }
  const std::int64_t modes = js.modes();
  for (auto _ : state) {
    js.cluster.template step<false>();
    benchmark::DoNotOptimize(js.board.flow_end(0));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * modes);
  state.counters["modes"] = static_cast<double>(modes);
  state.counters["core_share_48k"] = core_share(state, 1.0, 48000.0);  // one iteration = one sample
}

/// The bridge as 16 junctions. .../300/48 is its full size, with BM_PianoScaleCluster's board of 300 modes;
/// .../16/4 has so few modes that little is left but the solve. The first argument says how many junctions
/// are rigid: all 16, none, or 8. The system has 16 rows whichever they are; a spring-damper adds the
/// extension of its spring, brought up to date at every sample.
template <class T>
void BM_JunctionCluster(benchmark::State& state) {
  junction_cluster<T, 4>(state);
}
BENCHMARK(BM_JunctionCluster<bdsm::sample_t>)
    ->Args({16, 300, 48})
    ->Args({0, 300, 48})
    ->Args({8, 300, 48})
    ->Args({16, 16, 4})
    ->Args({0, 16, 4});

/// The same with 32 junctions, eight pieces on a board of 32 ports: what a two-axis bridge made of junctions
/// would cost (ADR-0001 section 10 decided for a second, horizontal motion of each segment). It stands
/// beside BM_JunctionCluster to compare a solve of 32 rows with one of 16; the banks are placeholders. The
/// first argument counts the rigid ones among the 32.
template <class T>
void BM_JunctionCluster32Proxy(benchmark::State& state) {
  junction_cluster<T, 8>(state);
}
BENCHMARK(BM_JunctionCluster32Proxy<bdsm::sample_t>)
    ->Args({32, 300, 48})
    ->Args({0, 300, 48})
    ->Args({32, 16, 4});

/// A junction changes and prepare() works out A and its factor again: 16 spring-dampers, range(0) = 300 board
/// modes, 48 modes in each piece; one change per iteration. DESIGN.md ("Linear junctions") wants such a
/// change made at control rate on the audio thread when few ports of a small system change, and names the
/// bridge of 16 segments as the case.
///
/// The time is that of all of prepare(), which also checks the parts and lays out the cluster's job plan. The
/// banks' own constants stay as they are, since no mode has changed; so the number of modes hardly matters.
template <class T>
void BM_JunctionPrepare(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  JunctionScale<T> js(0, static_cast<int>(state.range(0)), 48);
  if (js.status != bdsm::Status::ok) {
    state.SkipWithError("the junction cluster did not prepare");
    return;
  }
  // The rows in turn, the even ones at 1e5 N/m and the odd ones at 1.1e5. After the first round every row is
  // given the value it has. That costs the same: neither call looks at whether a value is new.
  int changes = 0;
  for (auto _ : state) {
    const double k = (changes & 1) ? 1.1 * JunctionScale<T>::kSpringNPerM : JunctionScale<T>::kSpringNPerM;
    (void)js.cluster.set_spring_damper(changes % JunctionScale<T>::kRows, k, JunctionScale<T>::kDamperKgPerS);
    bdsm::Status st = js.cluster.prepare();
    benchmark::DoNotOptimize(st);
    ++changes;
  }
  if (!js.cluster.prepared()) state.SkipWithError("a re-prepare failed");
}
BENCHMARK(BM_JunctionPrepare<bdsm::sample_t>)->Arg(300)->Unit(benchmark::kMicrosecond);

// ===========================================================================================================
// Contacts
// ===========================================================================================================
//
// A hammer's felt pushes back harder the more it is pressed, by a power law, and loses some energy on the
// way (contact.hpp, the Hunt-Crossley law). The force decides how far the felt is pressed at the end of the
// step, and that decides the force: a nonlinear equation, solved by Newton's method at every sample. One
// contact has one unknown. Several at once, such as the three strings under one hammer, take a joint Newton
// iteration on all their forces. Where that does not get there in 16 evaluations, a fallback chooses forces
// that make no energy, as far as it can predict (cluster.hpp, "Why a failed contact solve takes a checked
// fallback").

/// One contact, solved from a good start: one call of solve_contact per iteration. The felt is that of C4's
/// default hammer, 130 N at 1 mm, exponent 2.6, loss 0.1 s/m. It is pressed by 0.4 mm and would be pressed
/// by 2 um more in this step if it did not push; each newton of its force changes the speed at which it is
/// pressed by 0.22 m/s.
///
/// Each solve starts from the force that the one before it found. After a few of them that force is exact to
/// the last bit (on the reference machine from the fourth solve on): a solve then evaluates the law twice,
/// finds nothing to correct and stops before its Newton step. A closed contact costs more in a strike, where
/// the start is only an estimate from the last two forces. No cluster is around it here.
void BM_ContactSolveWarm(benchmark::State& state) {
  const bdsm::ContactLaw law = bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
  const double T = 1.0 / kFs;
  double f = 10.0;   // the first start [N]; then the last solution
  double d0 = 4e-4;  // the compression at the start of the step [m]
  for (auto _ : state) {
    const bdsm::ContactSolve s = bdsm::solve_contact(law, d0, 2e-6, 0.5 * T * 0.22, T, f);
    f = s.force;
    benchmark::DoNotOptimize(f);
  }
}
BENCHMARK(BM_ContactSolveWarm);

/// Steps whose joint contact solve fails, at 96 kHz; one step per iteration. A body of 0.14 mg sits between
/// 8 stiff walls without loss, 4 on either side, whose forces at 1 mm are 0.1 to 0.8 MN, and is pushed by
/// 100 N that change sign every 100 steps.
///
/// Nearly every step (1,903 of 2,000 in double, measured on 2026-12-07) the joint Newton iteration misses
/// within its 16 evaluations, and the fallback runs: at most 8 Gauss-Seidel sweeps, each contact solved in
/// turn against the others' forces; then the freeze, which presses no closed contact further; then the glue,
/// which holds every contact where it is. The first of them that is predicted to make no energy is taken, or
/// if none is, the one that comes nearest (ADR-0001 5.4). The scene is the one with walls from the third
/// review of that solver (ADR-0001 section 9, question 23). No instrument is like it; it shows what a failed
/// step costs.
///
/// core_share_96k above 1 says that a step takes longer than the 10.4 us between two samples.
/// fallback_share is the share of the steps that failed. check_counters.py requires 0.5 or more, so that
/// this goes on timing the fallback.
template <class T>
void BM_ContactFallback(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  constexpr double rate_hz = 96000.0;
  constexpr int walls = 8;
  constexpr int episode_steps = 2000;  // steps from one restart to the next
  constexpr double push_n = 100.0;     // the push on the body [N]
  const typename bdsm::Cluster<T>::Capacity cap{.banks = 1,
                                                .strings = 0,
                                                .ports = 1,
                                                .junctions = 0,
                                                .contacts = walls,
                                                .terms = walls,
                                                .host_ports = 0};
  bdsm::HeapArena arena(bdsm::ModalBank<T>::required_bytes(1, 1) + bdsm::Cluster<T>::required_bytes(cap) +
                        4096);
  bdsm::ModalBank<T> body;
  bdsm::Cluster<T> cl;
  bdsm::ModeCoeffs mc;
  bool ok = body.init(arena, 1, 1, rate_hz) == bdsm::Status::ok &&
            bdsm::design_rigid_body(1.4e-7, rate_hz, mc) == bdsm::Status::ok &&
            cl.init(arena, cap, rate_hz) == bdsm::Status::ok;
  if (ok) {
    body.set_mode(0, mc);
    body.set_weight(0, 0, 1.0);
    const int port = cl.bank_port(cl.add_bank(&body), 0);
    const double alphas[walls] = {3.86, 1.0, 1.5, 3.47, 3.0, 1.2, 2.5, 3.3};
    for (int w = 0; w < walls; ++w) {  // walls on both sides: rows +1 and -1
      const bdsm::Term row[1] = {{port, w % 2 == 0 ? 1.0 : -1.0}};
      ok = ok &&
           cl.add_contact(row, bdsm::ContactLaw::from_reference(1e5 * (1.0 + w), 1e-3, alphas[w], 0.0)) >= 0;
    }
    ok = ok && cl.prepare() == bdsm::Status::ok;
  }
  if (!ok) {
    state.SkipWithError("the walls scene did not prepare");
    return;
  }
  // The start of an episode: walls 0, 3 and 6 pressed by 0.1 mm, the others 0.05 mm away, the body moving at
  // 0.1 m/s. Every 2000 steps the scene starts again from here, so that the work of a step does not drift
  // with the length of the run.
  auto restart = [&] {
    for (int w = 0; w < walls; ++w) cl.set_contact_compression(w, 1e-4 * (w % 3 == 0 ? 1.0 : -0.5));
    body.set_state(0, 0.0, 0.1);
  };
  restart();
  const std::uint64_t failed_before = cl.newton_failures();
  int k = 0;
  for (auto _ : state) {
    if (k == episode_steps) {
      restart();
      k = 0;
    }
    cl.external_bank_effort(0, 0, (k / 100) % 2 == 0 ? -push_n : push_n);
    cl.template step<false>();
    benchmark::DoNotOptimize(body.flow_end(0));
    ++k;
  }
  state.counters["core_share_96k"] = core_share(state, 1.0, rate_hz);  // one iteration = one step
  // The failures of the timed steps, over their number.
  state.counters["fallback_share"] = benchmark::Counter(
      static_cast<double>(cl.newton_failures() - failed_before), benchmark::Counter::kAvgIterations);
}
BENCHMARK(BM_ContactFallback<bdsm::sample_t>)->Unit(benchmark::kMicrosecond);

}  // namespace

// ===========================================================================================================
// One key, struck
// ===========================================================================================================
//
// Middle C (C4, MIDI note 60), a hammer on one or three strings, struck again every half second while the
// last note still rings. Here everything a key needs runs at every sample: the strings, the hammer's flight,
// its contacts, the board, the output. An iteration is a block of 48 samples, 1 ms. The hammer is on the
// strings for about 3 ms of the 500 between two strikes, so the time is that of a ringing key; the
// samples of a contact cost more than the mean says. (bench_substep.cpp times a strike by itself, on a
// treble key.)

#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"

namespace {
/// The key on the simplest board: StringKey, whose board is one damped mode. range(0) strings, 1 or 3, each
/// in two polarizations. range(1) caps the modes of a polarization: 0 leaves the 44 that C4 has below 16 kHz.
/// 40 is the mode count of the string that DESIGN.md wants, with its hammer, on a Cortex-M7 microcontroller:
/// one string of 40 modes, where this one has 40 in each polarization.
///
/// Its few strings are banks of their own, not a layout, and the output is the board's velocity. Left out: a
/// damper, the telemetry, the energy audit.
void BM_StringKey(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  bdsm::StringKeySpec spec = bdsm::default_piano_key(60, 48000.0);
  spec.unison = static_cast<int>(state.range(0));
  if (state.range(1) > 0)
    for (auto& s : spec.strings) s.max_modes = static_cast<int>(state.range(1));
  bdsm::HeapArena arena(bdsm::StringKey<bdsm::sample_t>::required_bytes(spec));
  auto key = std::make_unique<bdsm::StringKey<bdsm::sample_t>>();
  (void)key->init(arena, spec);  // not checked: a key that refused its spec would write silence
  float block[48];
  int n = 0;  // the samples made so far
  for (auto _ : state) {
    if (n % 24000 == 0) key->strike_velocity(100);
    key->process(block, 48);
    n += 48;
    benchmark::DoNotOptimize(block[47]);
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * 48);
  state.counters["core_share_48k"] = core_share(state, 48.0, 48000.0);  // one iteration = one block
}
BENCHMARK(BM_StringKey)->Args({1, 0})->Args({3, 0})->Args({1, 40});

/// The key on a whole soundboard: BridgeKey, C4 with its three strings on a two-axis bridge of its own, the
/// board stand-in's 81 modes with 32 high-band elements, and the FDN tail of 32 lines that they drive.
///
/// range(0) is the output. 0: two microphones, each the sound of the board's modes plus the FDN's. 1: the
/// volume velocity, one sum over the modes, on both channels; the FDN still runs, unheard. Left out in both:
/// a damper, the telemetry, the energy audit.
template <class T>
void BM_BridgeKey(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, 48000.0);
  spec.output = state.range(0) == 0 ? bdsm::BridgeKeyOutput::mics : bdsm::BridgeKeyOutput::volume_velocity;
  bdsm::HeapArena arena(bdsm::BridgeKey<T>::required_bytes(spec));
  auto key = std::make_unique<bdsm::BridgeKey<T>>();
  if (key->init(arena, spec) != bdsm::Status::ok) {
    state.SkipWithError("the key did not build");
    return;
  }
  float b0[48], b1[48];
  int n = 0;  // the samples made so far
  for (auto _ : state) {
    if (n % 24000 == 0) key->strike_velocity(100);
    key->process(b0, b1, 48);
    n += 48;
    benchmark::DoNotOptimize(b0[47] + b1[47]);
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * 48);
  state.counters["core_share_48k"] = core_share(state, 48.0, 48000.0);  // one iteration = one block
}
BENCHMARK(BM_BridgeKey<bdsm::sample_t>)->Arg(0)->Arg(1)->Unit(benchmark::kMicrosecond);
}  // namespace

// ===========================================================================================================
// One string's step, cut into units
// ===========================================================================================================
//
// The parallel engine may share one string's step among several threads (ADR-0003 15.3 item 4). A step does
// two things. It moves the modes, and that can be cut, because no mode needs another. And it sums
// the modes into the flow at each port. A port's sum cannot be cut: added up in pieces it could differ in
// the last bit, and the engine gives the same bits on any number of threads. So a cut step has two kinds of
// unit: a mode-range unit moves some of the modes, and after those a port-range unit sums all the modes for
// some of the ports (mode_kernels.hpp, "The range form").
//
// The two families here run the units of a cut step one after another on one core, to be set beside the
// whole step. That shows what the cut costs before a second thread helps: every port-range unit reads all
// the modes again and, where one pass serves two steps ("padded", below), works out for itself how they move
// freely in the next. BM_RangeKernels times the loops alone, BM_StringRanges the string's functions that run
// them. In BM_StringRanges a cut step took 6 to 101% longer than a whole one with every port in one unit,
// and 45 to 150% longer with a unit for each port (docs/PROGRESS.md, "P3.5's range kernels"). Both families
// only report: they are not in baseline.json.
//
// The arguments, R/Q/padded, are the same for both, and so is the string's size: 93 modes, and P ports, the
// last of which is its end on the bridge. (Only BM_StringRanges gives that port an end's weights. The work is
// the same.) One iteration is one sample.
//
//   R        the mode ranges: 1, 2 or 4, cut between chunks (a chunk is the 8 modes, or 4 with three or four
//            ports, that a loop takes at once). 0 is the whole step, the reference
//   Q        the port ranges: 1, all ports in one unit; P, a unit for each port
//   padded   1: the string as it lies in a StringLayout, filled up to 96 slots so that every loop runs whole
//            chunks. With one to three ports a single pass applies the forces and works out the free motion
//            of the next step; with four there are two passes
//            0: the string as a bank of its own, 93 modes and no filling: two passes, each with its last
//            modes one by one
//
// items_per_second counts slots, so a padded entry counts 96 for its 93 modes.

#include "bdsm/resonators/mode_kernels.hpp"

namespace {
/// The modes of one string with P ports, as BM_RangeKernels steps them: mode n at 55 (n + 1) Hz, decaying at
/// 3 per second, 10 g, in columns laid out as a StringLayout segment has them, padded to 96 slots, or as a
/// bank of its own has them. Plain heap vectors, filled once for each run of a benchmark.
template <class T, int P>
struct RangeString {
  static constexpr std::size_t kL = static_cast<std::size_t>(bdsm::kernels::lanes_for<P>());  ///< a chunk
  static constexpr std::size_t kStride = kL * (5 + P);  ///< a padded segment's block, in elements
  static constexpr std::size_t kModes = 93;             ///< the string's modes
  static constexpr std::size_t kSlots = 96;             ///< the same, padded to whole chunks of 4 or 8
  using Blocks = bdsm::kernels::Blocked<kStride>;       ///< the padded segment's addressing

  bool padded;           ///< in blocks (a layout segment), or contiguous (an arena bank)
  std::vector<T> store;  ///< padded: the blocks; else q, v, ndk, ncq, y0, w_0, ... one after another
  std::vector<T> dv;     ///< the free increments, contiguous, kSlots of them
  T* col[5 + P] = {};    ///< each column's base: q, v, ndk, ncq, y0, then the weights
  const T* wp[P] = {};   ///< the weight columns' bases, as the kernels take them
  T e[P] = {};           ///< the solved efforts every step applies
  T h = T(0);            ///< half a sample's length, at 48 kHz [s]

  /// Fill the columns, padded (pad) or contiguous. The slots of the padding hold a mode that never moves.
  explicit RangeString(bool pad) : padded(pad), dv(kSlots, T(0)) {
    store.assign(pad ? kSlots / kL * kStride : (5 + P) * kSlots, T(0));
    for (std::size_t c = 0; c < 5 + P; ++c) col[c] = store.data() + (pad ? c * kL : c * kSlots);
    for (int a = 0; a < P; ++a) wp[a] = col[5 + a];
    h = static_cast<T>(0.5 / kFs);
    for (std::size_t n = 0; n < kSlots; ++n) {
      // The padding: every coefficient, weight and state +0, the negated coefficients -0.
      bdsm::ModeCoeffs c;
      if (n < kModes) (void)bdsm::design_resonant_mode(55.0 * static_cast<double>(n + 1), 3.0, 0.01, kFs, c);
      at(2, n) = -static_cast<T>(c.delta);
      at(3, n) = -static_cast<T>(c.c_q);
      if (n >= kModes) continue;
      at(0, n) = static_cast<T>(1e-6 * std::cos(static_cast<double>(n)));
      at(1, n) = static_cast<T>(1e-3 * std::sin(static_cast<double>(n)));
      at(4, n) = static_cast<T>(c.y0);
      for (int a = 0; a < P; ++a)
        at(5 + static_cast<std::size_t>(a), n) =
            static_cast<T>(std::sin(static_cast<double>(n + 1) * kPi * (0.125 + 0.2 * a)));
    }
    for (int a = 0; a < P; ++a) e[a] = static_cast<T>(1e-6 * (a + 1));
  }
  /// Column c's element for slot n.
  T& at(std::size_t c, std::size_t n) {
    return padded ? store[n / kL * kStride + c * kL + n % kL] : store[c * kSlots + n];
  }
};

/// The bounds of R mode ranges over N slots, R + 1 of them: 0, then multiples of the chunk L as evenly
/// spaced as whole chunks allow, and N at the end.
std::vector<std::size_t> range_bounds(std::size_t N, std::size_t L, int R) {
  const std::size_t chunks = (N + L - 1) / L;
  std::vector<std::size_t> b;
  for (int r = 0; r <= R; ++r)
    b.push_back(r == R ? N : chunks * static_cast<std::size_t>(r) / static_cast<std::size_t>(R) * L);
  return b;
}

/// The loops alone: one string's step per iteration, by the whole kernels (R = 0) or by their units, mode
/// ranges before port ranges (the arguments are above). Every port is pushed, the string's end among them,
/// as a moving bridge pushes it at every step; no force is known before the step. Left out: everything that
/// a string does around its loops (BM_StringRanges).
template <class T, int P>
void BM_RangeKernels(benchmark::State& state) {
  namespace k = bdsm::kernels;
  bdsm::DenormalGuard guard;
  const int R = static_cast<int>(state.range(0));
  const int Q = static_cast<int>(state.range(1));
  const bool padded = state.range(2) != 0;
  RangeString<T, P> s(padded);
  using S = RangeString<T, P>;
  const std::size_t N = padded ? S::kSlots : S::kModes;
  const std::vector<std::size_t> mb = range_bounds(N, S::kL, R > 0 ? R : 1);
  // The port ranges' bounds: 0 and P, or with Q = P every port.
  std::vector<int> pb;
  for (int a = 0; a <= P; a += P / Q) pb.push_back(a);
  T* const q = s.col[0];
  T* const v = s.col[1];
  const T* const ndk = s.col[2];
  const T* const ncq = s.col[3];
  const T* const y0 = s.col[4];
  // The ports' sums: of the free motion, of the velocities at the end, of the next step's free motion.
  double free_out[P] = {}, end_out[P] = {}, next_out[P] = {};
  const T x[P] = {};  // no known effort (read by no variant here)
  for (auto _ : state) {
    if (padded && P <= 3) {
      // The fused apply on the padded blocks; its next free pass is precomputed.
      if constexpr (P <= 3) {
        if (R == 0) {
          k::step_modes<T, P, false, true, false>(N, q, v, ndk, ncq, y0, s.wp, x, s.e, s.h, end_out, next_out,
                                                  typename S::Blocks{});
        } else {
          for (std::size_t r = 0; r + 1 < mb.size(); ++r)
            k::step_mode_range<T, P, false, true, false>(mb[r], mb[r + 1], q, v, ndk, ncq, y0, s.wp, x, s.e,
                                                         s.h, typename S::Blocks{});
          for (std::size_t r = 0; r + 1 < pb.size(); ++r)
            k::step_port_range<T, P, false>(N, pb[r], pb[r + 1], q, v, ndk, ncq, s.wp, s.h, end_out, next_out,
                                            typename S::Blocks{});
        }
      }
    } else if (padded) {
      // Four ports on the padded blocks, a step in two passes: the free pass, then the apply.
      if (R == 0) {
        k::free_modes<T, P, false, false>(N, s.dv.data(), q, v, ndk, ncq, y0, s.wp, x, s.h, free_out,
                                          typename S::Blocks{});
        k::apply_modes<T, P, true, false, false>(N, q, v, s.dv.data(), y0, nullptr, s.wp, s.e, s.h, end_out,
                                                 typename S::Blocks{});
      } else {
        for (std::size_t r = 0; r + 1 < mb.size(); ++r)
          k::free_mode_range<T, P, false, false>(mb[r], mb[r + 1], s.dv.data(), q, v, ndk, ncq, y0, s.wp, x,
                                                 s.h, typename S::Blocks{});
        for (std::size_t r = 0; r + 1 < pb.size(); ++r)
          k::free_port_range<T, P, false>(N, pb[r], pb[r + 1], s.dv.data(), s.wp, free_out,
                                          typename S::Blocks{});
        for (std::size_t r = 0; r + 1 < mb.size(); ++r)
          k::apply_mode_range<T, P, true, false>(mb[r], mb[r + 1], q, v, s.dv.data(), y0, s.wp, s.e, s.h,
                                                 typename S::Blocks{});
        for (std::size_t r = 0; r + 1 < pb.size(); ++r)
          k::apply_port_range<T, P, false>(N, pb[r], pb[r + 1], v, s.wp, end_out, typename S::Blocks{});
      }
    } else {
      // A bank's own modes, contiguous, with the scalar tail, in two passes: the free pass, then the apply.
      if (R == 0) {
        k::free_modes<T, P, false>(N, s.dv.data(), q, v, ndk, ncq, y0, s.wp, x, s.h, free_out);
        k::apply_modes<T, P, true, false>(N, q, v, s.dv.data(), y0, nullptr, s.wp, s.e, s.h, end_out);
      } else {
        for (std::size_t r = 0; r + 1 < mb.size(); ++r)
          k::free_mode_range<T, P, false>(mb[r], mb[r + 1], s.dv.data(), q, v, ndk, ncq, y0, s.wp, x, s.h);
        for (std::size_t r = 0; r + 1 < pb.size(); ++r)
          k::free_port_range<T, P>(N, pb[r], pb[r + 1], s.dv.data(), s.wp, free_out);
        for (std::size_t r = 0; r + 1 < mb.size(); ++r)
          k::apply_mode_range<T, P, true>(mb[r], mb[r + 1], q, v, s.dv.data(), y0, s.wp, s.e, s.h);
        for (std::size_t r = 0; r + 1 < pb.size(); ++r)
          k::apply_port_range<T, P>(N, pb[r], pb[r + 1], v, s.wp, end_out);
      }
    }
    benchmark::DoNotOptimize(end_out[0]);
    benchmark::ClobberMemory();
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(N));
}
/// The arguments of both families for P ports: the whole step, and 1, 2 and 4 mode ranges, each with all
/// ports in one unit and with a unit for each port; padded and not. Over P = 1 to 4 that makes 50 entries of
/// each. With one port the two choices of Q are the same, and registering both would give one name twice.
void range_args(benchmark::Benchmark* b, int P) {
  for (const int padded : {1, 0})
    for (const int R : {0, 1, 2, 4}) {
      b->Args({R, 1, padded});
      if (R > 0 && P > 1) b->Args({R, P, padded});
    }
}
BENCHMARK(BM_RangeKernels<bdsm::sample_t, 1>)->Apply([](benchmark::Benchmark* b) { range_args(b, 1); });
BENCHMARK(BM_RangeKernels<bdsm::sample_t, 2>)->Apply([](benchmark::Benchmark* b) { range_args(b, 2); });
BENCHMARK(BM_RangeKernels<bdsm::sample_t, 3>)->Apply([](benchmark::Benchmark* b) { range_args(b, 3); });
BENCHMARK(BM_RangeKernels<bdsm::sample_t, 4>)->Apply([](benchmark::Benchmark* b) { range_args(b, 4); });
}  // namespace

namespace {
// -- The same step through the string's own functions -------------------------------------------------------
//
// These are the units that the threads of a parallel step run (string_layout.hpp and modal_bank.hpp, "The
// range form"). The difference from BM_RangeKernels is what they add to the loops: each unit chooses the
// kernel of its pass, and reads and writes its ports' numbers; and two things are done once for each string
// and step: its free terms, which say how its end pulls and its ports move if no new force acts, and the row
// of the forces to apply.

/// One string with P ports for BM_StringRanges: a CBString with P - 1 interior ports and its end on the
/// bridge, in a StringLayout of its own (padded) or in an arena. Its modes are BM_RangeKernels'. The weights
/// at an interior port are a point's on the string; at the end they are small, alternate in sign and fall as
/// 1 / n, as a real string's do. It is prepared, and every mode is in motion.
template <class T, int P>
struct StringRangeRig {
  static constexpr int kModes = 93;        ///< the string's modes
  std::unique_ptr<bdsm::HeapArena> arena;  ///< the memory of the layout, or of the string; released last
  bdsm::StringLayout<T> layout;            ///< padded: the store of this one string, its segment 0
  bdsm::CBString<T> str;                   ///< the string

  /// Build the string, in a layout (padded) or not. The statuses are dropped.
  explicit StringRangeRig(bool padded) {
    if (padded) {
      const typename bdsm::StringLayout<T>::Capacity cap{1, kModes, P};
      arena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(cap));
      (void)layout.init(*arena, cap);
      (void)str.init(layout, kModes, P - 1, kFs);
    } else {
      arena = std::make_unique<bdsm::HeapArena>(bdsm::CBString<T>::required_bytes(kModes, P - 1));
      (void)str.init(*arena, kModes, P - 1, kFs);
    }
    bdsm::ModalBank<T>& b = str.bank();
    double coupled = 0.0;
    for (int n = 0; n < kModes; ++n) {
      bdsm::ModeCoeffs c;
      (void)bdsm::design_resonant_mode(55.0 * (n + 1), 3.0, 0.01, kFs, c);
      b.set_mode(n, c);
      for (int a = 0; a < P - 1; ++a) b.set_weight(a, n, std::sin((n + 1) * kPi * (0.125 + 0.2 * a)));
      const double wb = 0.003 * ((n % 2 == 0) ? 1.0 : -1.0) / (n + 1);
      b.set_weight(P - 1, n, wb);
      coupled += wb * wb / b.mass(n);
    }
    // The mass at the end must exceed what the modes already move with it (coupled), or prepare() refuses.
    str.set_boundary(2.0 * coupled + 1e-3, 400.0);
    for (int i = 0; i < P - 1; ++i) str.set_psi(i, 0.1 * (i + 1));
    (void)str.prepare();
    for (int n = 0; n < kModes; ++n) b.set_state(n, 1e-6 * std::cos(n), 1e-3 * std::sin(n));
  }
};

/// One string's step per iteration, through the string's functions: whole (R = 0), by a layout's free_run
/// and apply_run, or for a string that is a bank of its own by free_pass, hybrid_free and apply_modes; else
/// by its units. R/Q/padded as above.
///
/// Every step applies a force at each interior port, and a change of the end's velocity. That one reaches the
/// modes through the end's port, whose effort is no force but an acceleration, minus the change over the
/// step's length (cb_string.hpp, "The beta port"). No force is known before the step. Left out: what a
/// cluster does with a string's end, its pull on the bridge and its motion; so the end stays at rest here.
template <class T, int P>
void BM_StringRanges(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const int R = static_cast<int>(state.range(0));
  const int Q = static_cast<int>(state.range(1));
  const bool padded = state.range(2) != 0;
  StringRangeRig<T, P> rig(padded);
  bdsm::StringLayout<T>& layout = rig.layout;
  bdsm::CBString<T>& str = rig.str;
  bdsm::ModalBank<T>& bank = str.bank();
  const int N = padded ? layout.segment_slots(0) : bank.modes();  // 96 slots, or 93 modes
  const std::vector<std::size_t> mb = range_bounds(
      static_cast<std::size_t>(N), static_cast<std::size_t>(bdsm::kernels::lanes_for<P>()), R > 0 ? R : 1);
  std::vector<int> pb;
  for (int a = 0; a <= P; a += P / Q) pb.push_back(a);
  const double e[3] = {1e-6, -2e-6, 3e-6};  // the forces at the interior ports [N]
  const double delta = 1e-9;                // the change of the end's velocity in the step [m/s]
  double row[4] = {};                       // no force known before the step, at any port
  const auto delta_of = [delta](int) noexcept BDSM_NONBLOCKING { return delta; };
  const auto m = [&mb](std::size_t r) { return static_cast<int>(mb[r]); };
  for (auto _ : state) {
    if (padded) {
      if (R == 0) {
        layout.template free_run<P, false>(0, 1, nullptr, 0, nullptr);
        layout.template apply_run<P, false>(0, 1, e, 0, delta_of, nullptr);
      } else {
        for (std::size_t r = 0; r + 1 < mb.size(); ++r)
          layout.template segment_free_modes<P, false>(0, m(r), m(r + 1), nullptr);
        for (std::size_t q = 0; q + 1 < pb.size(); ++q)
          layout.template segment_free_ports<P, false>(0, pb[q], pb[q + 1], nullptr);
        layout.template segment_free_terms<P>(0, -1);
        layout.template segment_apply_efforts<P>(0, e, delta);
        for (std::size_t r = 0; r + 1 < mb.size(); ++r)
          layout.template segment_apply_modes<P, false>(0, m(r), m(r + 1));
        for (std::size_t q = 0; q + 1 < pb.size(); ++q)
          layout.template segment_apply_ports<P, false>(0, pb[q], pb[q + 1]);
      }
    } else {
      if (R == 0) {
        bank.free_pass(row);
        str.hybrid_free();
        str.template apply_modes<false>(e, delta);
      } else {
        for (std::size_t r = 0; r + 1 < mb.size(); ++r)
          bank.template free_modes_range<P>(m(r), m(r + 1), row, P - 1);
        for (std::size_t q = 0; q + 1 < pb.size(); ++q)
          bank.template free_ports_range<P>(pb[q], pb[q + 1], row, P - 1);
        str.hybrid_free();
        str.keep_efforts(e, delta);
        for (std::size_t r = 0; r + 1 < mb.size(); ++r)
          bank.template apply_modes_range<P, false>(m(r), m(r + 1));
        for (std::size_t q = 0; q + 1 < pb.size(); ++q)
          bank.template apply_ports_range<P, false>(pb[q], pb[q + 1]);
      }
    }
    benchmark::DoNotOptimize(bank.flow_end(0));
    benchmark::ClobberMemory();
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(N));
}
BENCHMARK(BM_StringRanges<bdsm::sample_t, 1>)->Apply([](benchmark::Benchmark* b) { range_args(b, 1); });
BENCHMARK(BM_StringRanges<bdsm::sample_t, 2>)->Apply([](benchmark::Benchmark* b) { range_args(b, 2); });
BENCHMARK(BM_StringRanges<bdsm::sample_t, 3>)->Apply([](benchmark::Benchmark* b) { range_args(b, 3); });
BENCHMARK(BM_StringRanges<bdsm::sample_t, 4>)->Apply([](benchmark::Benchmark* b) { range_args(b, 4); });
}  // namespace
