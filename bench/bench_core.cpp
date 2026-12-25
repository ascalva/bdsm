// Core benchmarks: modal bank throughput, piano-scale bridge cluster, linear junctions,
// contact solve and the multi-contact fallback.
//   items_per_second on BM_ModalBank = mode-steps per second; divide by 48000 for
//   "modes per sample per core" at 48 kHz (PROGRESS.md).
// Derived counters (checked against the measured time by bench/check_counters.py):
//   modes_per_sample_48k  modes one core can run at 48 kHz = modes / (48000 * time per sample)
//   core_share_48k        share of one core a 48 kHz stream needs = 48000 * time per sample
//   core_share_96k        the same for a 96 kHz stream = 96000 * time per sample
//   fallback_share        steps that failed and took the multi-contact fallback, per step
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

namespace {
constexpr double kFs = 48000.0;
constexpr double kPi = 3.14159265358979323846;

// rate_hz * (time per sample): the share of one core a stream at rate_hz needs. A rate
// counter divides its value by the measured time and kInvert flips the result, so the
// value is the number of samples rendered over rate_hz.
benchmark::Counter core_share(const benchmark::State& state, double samples_per_iteration, double rate_hz) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration / rate_hz,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

template <class T>
void setup_bank(bdsm::ModalBank<T>& bank, int modes, int ports) {
  for (int n = 0; n < modes; ++n) {
    bdsm::ModeCoeffs c;
    (void)bdsm::design_resonant_mode(40.0 + 15.0 * n, 1.0 + 0.01 * n, 0.01, kFs, c);
    bank.set_mode(n, c);
    for (int p = 0; p < ports; ++p) bank.set_weight(p, n, std::sin((n + 1) * kPi * (0.125 + 0.3 * p)));
  }
  bank.prepare();
  for (int n = 0; n < modes; ++n) bank.set_state(n, 0.0, 1e-3 * std::cos(n));
}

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
    e[0] = 1e-6;
    bank.apply(e);
    benchmark::DoNotOptimize(bank.flow_end(0));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * modes);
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

// Piano-scale bridge cluster: 230 strings x 2 polarizations on 16 segments of a 300-mode
// board, no active contacts, every string awake (pedal down). The strings sit in one
// StringLayout, so the cluster advances them as one run (the production path); the PerBank
// variant carves each string from the arena instead, so each runs as its own bank (the path
// before the layout, kept for reference). One iteration = one sample.
//
// two_axis: the cost proxy of the two-axis bridge (ADR-0001 section 10: a separate horizontal
// degree of freedom per segment, a 32-row segment system). The board gets 16 more ports, one
// per segment's horizontal degree of freedom, with placeholder admittances (other mode shapes,
// scaled by sqrt(0.1), DESIGN.md's reduced horizontal admittance), and each string's
// horizontal polarization hangs on its segment's horizontal row with weight 1 instead of on
// the vertical row with weight sqrt(0.1). It is not a model of the bridge: it measures what a
// 32-row segment system costs (a 32-port host and a 32 x 32 elimination).
template <class T>
struct PianoScale {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::ModalBank<T> board;
  bdsm::StringLayout<T> layout;
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;
  bdsm::Cluster<T> cluster;

  PianoScale(int n_strings, int segments, int board_modes, int modes_per_string, bool use_layout,
             bool two_axis = false) {
    const int rows = two_axis ? 2 * segments : segments;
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
    typename bdsm::StringLayout<T>::Capacity lcap{2 * n_strings, 0, 2};
    for (const int m : mode_counts) lcap.modes += 2 * m;
    bytes += use_layout ? bdsm::StringLayout<T>::required_bytes(lcap)
                        : static_cast<std::size_t>(2 * n_strings) *
                              bdsm::CBString<T>::required_bytes(modes_per_string, 1);
    arena = std::make_unique<bdsm::HeapArena>(bytes + 4096);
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
        if (pol == 0 || !two_axis)
          cluster.add_string(s.get(), b, i % segments, pol == 0 ? 1.0 : std::sqrt(0.1));
        else
          cluster.add_string(s.get(), b, segments + i % segments, 1.0);
        strings.push_back(std::move(s));
      }
    }
    (void)cluster.prepare();
    for (auto& s : strings) s->bank().set_state(0, 0.0, 1e-3);
  }

  static bdsm::StringPhysics physics(int i, int modes_per_string) {
    return bdsm::t21::scale_physics(i, modes_per_string);
  }
};

template <class T, bool Layout, bool TwoAxis = false>
void piano_scale(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  PianoScale<T> ps(static_cast<int>(state.range(0)), 16, 300, static_cast<int>(state.range(1)), Layout,
                   TwoAxis);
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

template <class T>
void BM_PianoScaleCluster(benchmark::State& state) {
  piano_scale<T, true>(state);
}
template <class T>
void BM_PianoScaleClusterPerBank(benchmark::State& state) {
  piano_scale<T, false>(state);
}
// The two-axis bridge's cost proxy (see PianoScale): 32-row segment system, layout path.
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

// The two-axis bridge itself at piano scale (ADR-0002 4.5, step A1): the synthetic board
// (bdsm/assemblies/synthetic_board.hpp: the stand-in's 182 modes up to 1500 Hz; the third arg
// sets f_max), the vertical and horizontal rows of its 16 segments with the rocking weights
// (a dense 32 x 32 Y_H and the block factor), and 230 strings x 2 polarizations, string i on
// the segment of note 21 + 88 i / 230: vertical on v_k, horizontal on h_k, weight 1. Strings
// as in BM_PianoScaleCluster: one layout run, all awake, no contacts, so no solver effort
// reaches the host rows (the elimination's second product is skipped). One iteration = one
// sample. Args: strings, modes per string, board f_max [Hz]. BM_PianoScaleTwoAxisHighBand is
// the same system with the board's 32 high-band elements (ADR-0002 section 5, default_high_band:
// one Kelvin-Voigt one-port per segment and axis) and the FDN drive's high-pass on every sample
// into a sink that drops it.
template <class T>
struct PianoScaleTwoAxis {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::SyntheticBoard sb;
  bdsm::TwoAxisBridge<T> br;
  bdsm::StringLayout<T> layout;
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;
  bdsm::Cluster<T> cluster;
  bool ok = false;

  int elements = 0;

  PianoScaleTwoAxis(int n_strings, int modes_per_string, double fmax_hz, bool high_band = false) {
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
    if (sb.init(*arena, spec) != bdsm::Status::ok) return;
    bdsm::HighBandElement el[64];
    elements = high_band ? bdsm::default_high_band(sb.description(), kFs, el) : 0;
    if (br.init(*arena, sb.description(), kFs,
                std::span<const bdsm::HighBandElement>(el, static_cast<std::size_t>(elements))) !=
        bdsm::Status::ok)
      return;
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
    ok = cluster.prepare() == bdsm::Status::ok && cluster.host_ports() == 32 && cluster.string_runs() == 1;
    for (auto& s : strings) s->bank().set_state(0, 0.0, 1e-3);
  }
};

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
  bdsm::NullDriveSink sink{ps.elements};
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
template <class T>
void BM_PianoScaleTwoAxis(benchmark::State& state) {
  two_axis_bench<T, false>(state);
}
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

// The wired two-axis bridge at piano scale (ADR-0002 steps I5 + A1 + I6): the board stand-in
// (bdsm/assemblies/standin_board.hpp: 81 modes up to 1500 Hz on 2.1 x 1.45 m), its 32 high-band
// elements and their drive's high-pass on every sample, 230 strings x 2 polarizations as in
// BM_PianoScaleTwoAxis. Arg 2: 0 drops the drive into a sink (BM_PianoScaleTwoAxisHighBand on
// the stand-in); 1 runs BridgeKey's output path as well: the 32-line FDN tail (one line per
// element) and both mics' radiation from the 81 modes. One iteration = one sample. The builder
// is T21's scene library's (tests/cpp/t21/builders.hpp: PianoScaleWired), whose wired scenes build
// the same cluster.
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

// The output's board part alone (ADR-0002 B22): TwoAxisBridge::radiate on the stand-in's 81
// modes for its two mics (arg 0), or the volume-velocity proxy (arg 1). One iteration = one sample.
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
  double p[bdsm::kMaxBoardMics] = {};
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

// The board bank alone, with and without its 32 high-band elements (ADR-0002 5.7: a sparse list
// of one-port modes, estimated at 0.05 us per sample, against 0.19-0.21 us as dense board
// modes): free pass and apply with an effort on every port, as the cluster drives a host whose
// rows all carry strings. Arg: 0 (no elements) or 1 (default_high_band's 32). One iteration =
// one sample.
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

// The FDN drive's high-pass (ADR-0002 5.5): `channels` drives through 4th-order Butterworth
// high-passes at 1.5 kHz into a sink that drops them. Inputs cycle through a 64-sample table.
// One iteration = one sample.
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

// Control rate on that 32-row system (ADR-0002 3.7, 9.2 item 6). BM_HostRank1: one string's
// row changes (its K_bb steps by 1%, the string is re-prepared outside the timed part) and
// update_string_impedances follows with one rank-one update of the 32 x 32 block plus the
// rebuild of the (one-port) effective admittance; the refresh is pushed out of reach.
// BM_HostRebuild32: refresh_hosts() rebuilds the block from scratch (block factor, 32 loaded
// rows). One iteration = one change.
template <class T>
void BM_HostRank1(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  PianoScaleTwoAxis<T> ps(230, 48, 1500.0);
  if (!ps.ok) {
    state.SkipWithError("the two-axis cluster did not prepare");
    return;
  }
  ps.cluster.set_host_refresh_updates(1 << 30);
  int i = 0;
  for (auto _ : state) {
    state.PauseTiming();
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

// Linear junctions sized like DESIGN.md's 16-segment bridge: a board bank with 16 ports
// joined port by port to four bridge banks (4 ports each) by 16 junction rows, rigid or
// spring-damper (ADR-0001 section 4). prepare() factors the 16 x 16 junction matrix; every
// sample solves lambda0 = A^-1 (C phi - r) with it and applies the junction efforts. No
// strings, no contacts. Pieces = 8 gives the two-axis bridge's 32 rows (a 32-port board).
template <class T, int Pieces = 4>
struct JunctionScale {
  static constexpr int kPieces = Pieces;
  static constexpr int kPiecePorts = 4;
  static constexpr int kRows = kPieces * kPiecePorts;  // one row per board port
  static constexpr double kSpringNPerM = 1e5;
  static constexpr double kDamperKgPerS = 2.0;

  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::ModalBank<T> board;
  bdsm::ModalBank<T> pieces[kPieces];
  bdsm::Cluster<T> cluster;
  bdsm::Status status = bdsm::Status::ok;

  // The first `rigid` rows are rigid, the rest spring-dampers.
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
  [[nodiscard]] std::int64_t modes() const {
    std::int64_t m = board.modes();
    for (const auto& piece : pieces) m += piece.modes();
    return m;
  }
};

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

// Args: rigid rows (the rest of the 16 are spring-dampers), board modes, modes per bridge
// bank. 300 / 48 is the bridge (its board as in BM_PianoScaleCluster); 16 / 4 leaves
// little but the junction solve. One iteration = one sample.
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

// Cost proxy for the two-axis bridge (ADR-0001 section 10: a separate horizontal degree of
// freedom per segment, so 32 rows): BM_JunctionCluster with 32 junction rows, a 32-port board
// joined to eight bridge banks of 4 ports. Placeholder banks; it times a 32 x 32 junction
// solve next to the 16 x 16 one. Args as BM_JunctionCluster (rigid rows of the 32).
template <class T>
void BM_JunctionCluster32Proxy(benchmark::State& state) {
  junction_cluster<T, 8>(state);
}
BENCHMARK(BM_JunctionCluster32Proxy<bdsm::sample_t>)
    ->Args({32, 300, 48})
    ->Args({0, 300, 48})
    ->Args({32, 16, 4});

// The control-rate path DESIGN.md keeps inline for the bridge: one spring-damper changes
// and prepare() refactors the 16 x 16 junction matrix (and rebuilds the admittances). Arg:
// board modes; 16 spring-damper rows, 48 modes per bridge bank. One iteration = one change.
template <class T>
void BM_JunctionPrepare(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  JunctionScale<T> js(0, static_cast<int>(state.range(0)), 48);
  if (js.status != bdsm::Status::ok) {
    state.SkipWithError("the junction cluster did not prepare");
    return;
  }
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

void BM_ContactSolveWarm(benchmark::State& state) {
  const bdsm::ContactLaw law = bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
  const double T = 1.0 / kFs;
  double f = 10.0;
  double d0 = 4e-4;
  for (auto _ : state) {
    const bdsm::ContactSolve s = bdsm::solve_contact(law, d0, 2e-6, 0.5 * T * 0.22, T, f);
    f = s.force;
    benchmark::DoNotOptimize(f);
  }
}
BENCHMARK(BM_ContactSolveWarm);

// A failing multi-contact step (ADR-0001 5.4 and question 23): 8 walls of 0.1-0.8 MN at
// 1 mm on a 0.14 mg body at 96 kHz, pushed by 100 N whose sign flips every 100 samples
// (the third review's walls scene). Nearly every step's joint Newton misses within its 16
// evaluations and takes the checked fallback: Gauss-Seidel sweeps, then the freeze. One
// iteration = one step; the scene restarts from the same state every 2000 steps, so the
// work per step does not drift with the run's length. core_share_96k above 1 means a step
// takes longer than the 10.4 us period; fallback_share is the share of steps that failed
// (check_counters.py requires at least 0.5, so this keeps timing the fallback).
template <class T>
void BM_ContactFallback(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  constexpr double rate_hz = 96000.0;
  constexpr int walls = 8;
  constexpr int episode_steps = 2000;
  constexpr double push_n = 100.0;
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
  state.counters["fallback_share"] = benchmark::Counter(
      static_cast<double>(cl.newton_failures() - failed_before), benchmark::Counter::kAvgIterations);
}
BENCHMARK(BM_ContactFallback<bdsm::sample_t>)->Unit(benchmark::kMicrosecond);

}  // namespace

#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"

namespace {
// One M2 key per sample: C4 single string (2 polarizations, 44 modes each), hammer in
// contact for the first 3 ms of every 0.5 s, lumped board. Arg 1: 40-mode cap (the
// Cortex-M7 target's size).
void BM_StringKey(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  bdsm::StringKeySpec spec = bdsm::default_piano_key(60, 48000.0);
  spec.unison = static_cast<int>(state.range(0));
  if (state.range(1) > 0)
    for (auto& s : spec.strings) s.max_modes = static_cast<int>(state.range(1));
  bdsm::HeapArena arena(bdsm::StringKey<bdsm::sample_t>::required_bytes(spec));
  auto key = std::make_unique<bdsm::StringKey<bdsm::sample_t>>();
  (void)key->init(arena, spec);
  float block[48];
  int n = 0;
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

// One wired key per block (ADR-0002 steps I5 + I6 into A1): C4 unison 3 on the board stand-in
// (81 modes), its 32 high-band elements and the 32-line FDN tail, the hammer striking every
// 0.5 s as BM_StringKey's. Arg: the output, 0 the two mics (the board's radiation plus the
// calibrated FDN), 1 the volume-velocity proxy, both without telemetry.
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
  int n = 0;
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

#include "bdsm/resonators/mode_kernels.hpp"

namespace {
// The string kernels' range form (mode_kernels.hpp, "The range form"): one P-port string's step,
// through its whole kernels or split into mode-range and port-range units, the units run one after
// another on one core. So it measures what the split costs before any participant shares it: each
// port-range unit reads every slot again, and the fused apply's recomputes the next free increment
// there. Report only (the P3 plan's P3.5 benchmarks). BM_RangeKernels<T, P> for P = 1 to 4 ports,
// with the args:
//   R         mode ranges: 0, the whole kernels (the reference); 1, 2 or 4 ranges on chunk bounds
//   Q         port ranges: 1, every port in one unit; P, one unit per port
//   padded    1: a StringLayout segment, its 93 modes padded to 96 slots in blocks (the stride known
//             at compile time), the fused apply for one to three ports and the two passes for four,
//             no tail, as the layout's runs; 0: a bank's own 93 modes on contiguous columns, the two
//             passes with the scalar tail, as an arena string's bank
// Each step applies a solved effort on every port (a string's beta port carries one whenever its
// host moves), no known effort, and the modes are designed (bdsm::design_resonant_mode), so the state
// stays finite. One iteration = one sample's step of the string.

/// One P-port string's mode columns for BM_RangeKernels: 93 designed modes (55 Hz apart, decaying at
/// 3/s), in a StringLayout segment's blocks padded to 96 slots, or contiguous; plain heap vectors,
/// built once per benchmark run.
template <class T, int P>
struct RangeString {
  static constexpr std::size_t kL = static_cast<std::size_t>(bdsm::kernels::lanes_for<P>());  ///< L
  static constexpr std::size_t kStride = kL * (5 + P);  ///< a padded segment's block, in elements
  static constexpr std::size_t kModes = 93;             ///< the string's modes
  static constexpr std::size_t kSlots = 96;             ///< padded to whole chunks of 4 or 8
  using Blocks = bdsm::kernels::Blocked<kStride>;       ///< the padded segment's addressing

  bool padded;           ///< in blocks (a layout segment), or contiguous (an arena bank)
  std::vector<T> store;  ///< padded: the blocks; else q, v, ndk, ncq, y0, w_0, ... one after another
  std::vector<T> dv;     ///< the free increments, contiguous, kSlots of them
  T* col[5 + P] = {};    ///< each column's base: q, v, ndk, ncq, y0, then the weights
  const T* wp[P] = {};   ///< the weight columns' bases, as the kernels take them
  T e[P] = {};           ///< the solved efforts every step applies
  T h = T(0);            ///< T/2 at 48 kHz

  /// The designed columns, padded (pad) or contiguous; the padding inert.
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

/// The mode ranges of a step: R ranges on chunk bounds over N slots (the last ends at N).
std::vector<std::size_t> range_bounds(std::size_t N, std::size_t L, int R) {
  const std::size_t chunks = (N + L - 1) / L;
  std::vector<std::size_t> b;
  for (int r = 0; r <= R; ++r)
    b.push_back(r == R ? N : chunks * static_cast<std::size_t>(r) / static_cast<std::size_t>(R) * L);
  return b;
}

/// One string's step per iteration, by the whole kernels (R = 0) or by the range form's units (the
/// family's comment above).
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
  std::vector<int> pb;
  for (int a = 0; a <= P; a += P / Q) pb.push_back(a);
  T* const q = s.col[0];
  T* const v = s.col[1];
  const T* const ndk = s.col[2];
  const T* const ncq = s.col[3];
  const T* const y0 = s.col[4];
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
      // Four ports on the padded blocks: the free pass, then the two-pass apply.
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
      // A bank's own modes, contiguous, with the scalar tail: the free pass, then the two-pass apply.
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
/// The args per port count: the whole kernels (R = 0) and 1, 2 and 4 mode ranges, with every port in
/// one unit and (two or more ports) one unit per port; padded and on a bank's own modes. Each arg set
/// once: with one port, one unit per port is every port in one unit (until the range form's third
/// adversarial round a loop over Q in {1, P} registered each one-port set twice, under one name).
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
// The range form at the string level (string_layout.hpp's and modal_bank.hpp's "The range form"): one
// P-port string's step through its whole step, or through its units run one after another on one
// core, the decisions and the rows included. BM_RangeKernels above times the kernels alone; the
// difference is what the string-level forms add: each unit's decision, its rows, and the string-wide
// work (the free terms and the efforts row, once per step, as a Cluster's fold units would run them).
// Report only (the P3 plan's P3.5 benchmarks). BM_StringRanges<T, P> for P = 1 to 4 ports, with the
// args:
//   R       mode ranges: 0, the whole step (StringLayout::free_run and apply_run; ModalBank::free_pass,
//           CBString::hybrid_free and apply_modes); 1, 2 or 4 ranges on chunk bounds
//   Q       port ranges: 1, every port in one unit; P, one unit per port
//   padded  1: a layout string in a run, its segment's 93 modes padded to 96 slots (StringLayout's
//           segment units: the fused apply for one to three ports, so the next free pass takes the
//           precomputed sums; the two passes for four); 0: an arena string, its bank's 93 modes on
//           contiguous columns (ModalBank's range units: the two passes with the scalar tail)
// Each step applies a solved effort on every interior port and a boundary velocity change (beta's
// effort), and no known effort. One iteration = one sample's step of the string.

/// One P-port string of 93 designed modes for BM_StringRanges, carved from a StringLayout (padded) or
/// from its own arena: resonant modes 55 Hz apart decaying at 3/s, a sine's interior weights, beta's
/// small alternating weights, a boundary heavier than the coupled mass; prepared, every mode moving.
template <class T, int P>
struct StringRangeRig {
  static constexpr int kModes = 93;  ///< the string's modes
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::StringLayout<T> layout;  ///< padded: the one segment's store
  bdsm::CBString<T> str;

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
    str.set_boundary(2.0 * coupled + 1e-3, 400.0);
    for (int i = 0; i < P - 1; ++i) str.set_psi(i, 0.1 * (i + 1));
    (void)str.prepare();
    for (int n = 0; n < kModes; ++n) b.set_state(n, 1e-6 * std::cos(n), 1e-3 * std::sin(n));
  }
};

/// One string's step per iteration, whole (R = 0) or by its units (the family's comment above).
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
  const int N = padded ? layout.segment_slots(0) : bank.modes();
  const std::vector<std::size_t> mb = range_bounds(
      static_cast<std::size_t>(N), static_cast<std::size_t>(bdsm::kernels::lanes_for<P>()), R > 0 ? R : 1);
  std::vector<int> pb;
  for (int a = 0; a <= P; a += P / Q) pb.push_back(a);
  const double e[3] = {1e-6, -2e-6, 3e-6};  // the interior ports' solved efforts [N]
  const double delta = 1e-9;                // the boundary velocity change [m/s]: beta's effort
  double row[4] = {};                       // no known effort (per bank: beta's slot too)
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
