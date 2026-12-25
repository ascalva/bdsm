// -- Bench / bench_board: the soundboard stand-in, made, built and run --------------------------------------
// OBJECT:    bdsm_bench's entries for the soundboard: what its table costs to generate, what a bank of its
//            modes costs to build from that table, and what the bank costs per sample. All on one thread.
// INVARIANT: report only: a time is compared with another run's, never with a limit, here; an entry whose
//            board cannot be made is an error in the output, not a number.
// ENFORCED:  bench/compare.py against bench/baseline.json (scripts/ci_local.sh, on the baseline's machine);
//            CI's bench job runs every entry, and only reports.
// SEE:       bdsm/assemblies/board_standin.hpp (the table), bdsm/assemblies/bridge.hpp (the bridge on it),
//            bdsm/resonators/mode_design.hpp (a mode's coefficients); ADR-0004 6.8 and ADR-0005 5.6 and 7.1
//            (the plan-time figures, and what they are for).
//
// The soundboard is a sum of many damped modes: a table of their frequencies, decays and masses and of their
// weights at the bridge's ports, made once (board_standin.hpp) and turned into a bank for one sample rate.
//
//   when         entry                      what it times
//   plan time    BM_BoardStandinGenerate    board_standin_generate on the default spec, into storage that is
//                                           there: also what a morph of the wood at control rate would cost.
//                                           tick_share_48k: the time over one 32-sample control tick
//                BM_BoardStandinPlateModes  its first part, plate_modes: the modes enumerated and sorted
//                BM_ModeDesigns/M           the coefficients of every mode of the table at 48 kHz, nothing
//                                           else; time_per_mode: one mode's [s]
//                BM_BoardBankBuild<T>/M     init_board_bank: the designs, the weights, and Y0, each port's
//                                           velocity per unit of each port's force within one sample (a sum
//                                           over every mode, for each pair of ports)
//                BM_BridgeBuild<T>/M        TwoAxisBridge::init on the same table: the piano's way
//   per sample   BM_BoardBank<T>            one sample of the bank, every mode, all 32 ports driven.
//                                           core_share_48k = 48000 * time per sample, as in bench_core.cpp
//                BM_BoardBankRanges<T>/M/R  the same sample made of the generic range form's units (M mode
//                                           ranges, R port ranges) on one thread: what the cut costs (P3.4)
//
// M of the plan-time entries: 0, the default table, whose modes end at 1.5 kHz; 1, every mode to 0.45 fs, as
// the full modal board will have them (ADR-0004); 2, the same with every mode quasistatic (mode_design.hpp's
// ModeRole), against 1 the price of a role that is not plain. A build goes into memory that was used before,
// as a morph's would; a first one pays the system's page faults on top.

#include <cstddef>
#include <cstdint>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/orthotropic_plate.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

namespace {

benchmark::Counter core_share(const benchmark::State& state, double samples_per_iteration, double rate_hz) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration / rate_hz,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

void BM_BoardStandinGenerate(benchmark::State& state) {
  const bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  bdsm::HeapArena arena(bdsm::board_standin_bytes(spec));
  bdsm::BoardStandin d;
  if (bdsm::board_standin_alloc(spec, arena, d) != bdsm::Status::ok) {
    state.SkipWithError("board_standin_alloc failed");
    return;
  }
  for (auto _ : state) {
    bdsm::Status s = bdsm::board_standin_generate(spec, d);
    benchmark::DoNotOptimize(s);
    benchmark::DoNotOptimize(d.weight.data());
  }
  state.counters["modes"] = static_cast<double>(d.modes);
  state.counters["tick_share_48k"] = core_share(state, static_cast<double>(bdsm::kControlPeriod), 48000.0);
}
BENCHMARK(BM_BoardStandinGenerate)->Unit(benchmark::kMicrosecond);

void BM_BoardStandinPlateModes(benchmark::State& state) {
  const bdsm::OrthotropicPlateSpec p;
  std::vector<bdsm::PlateMode> modes(512);
  int count = 0;
  for (auto _ : state) {
    bdsm::Status s = bdsm::plate_modes(p, p.max_freq_hz, modes, count);
    benchmark::DoNotOptimize(s);
    benchmark::DoNotOptimize(modes.data());
  }
  state.counters["modes"] = static_cast<double>(count);
}
BENCHMARK(BM_BoardStandinPlateModes)->Unit(benchmark::kMicrosecond);

/// The table of an entry's M (the overview): the default one, or every mode below 0.45 fs at 48 kHz, the
/// limit that a board's modes must stay under (invalid_board_field).
bdsm::BoardStandinSpec standin_spec(const benchmark::State& state) {
  bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  if (state.range(0) != 0) spec.plate.max_freq_hz = 0.45 * 48000.0 - 1e-6;
  return spec;
}
/// Its modes' roles: none given, which is plain, or every one quasistatic.
std::vector<bdsm::ModeRole> roles(const benchmark::State& state, int modes) {
  if (state.range(0) != 2) return {};
  return std::vector<bdsm::ModeRole>(static_cast<std::size_t>(modes), bdsm::ModeRole::quasistatic);
}

// Every mode of the table designed for 48 kHz (design_resonant_mode: the poles matched exactly, the level by
// the mode's role), as each build does it first. No bank, no weights: what a change of the design rule alone
// costs.
void BM_ModeDesigns(benchmark::State& state) {
  const bdsm::BoardStandinSpec spec = standin_spec(state);
  bdsm::HeapArena arena(bdsm::board_standin_bytes(spec));
  bdsm::BoardStandin d;
  if (bdsm::make_board_standin(spec, arena, d) != bdsm::Status::ok) {
    state.SkipWithError("make_board_standin failed");
    return;
  }
  const bdsm::ModeRole role = state.range(0) == 2 ? bdsm::ModeRole::quasistatic : bdsm::ModeRole::plain;
  for (auto _ : state) {
    double sum = 0.0;  // of the modes' own admittances: something that needs every design
    for (int n = 0; n < d.modes; ++n) {
      const bdsm::PlateMode& m = d.mode[static_cast<std::size_t>(n)];
      bdsm::ModeCoeffs c;
      if (bdsm::design_resonant_mode(m.freq_hz, m.decay_per_s, m.mass_kg, 48000.0, role, c) !=
          bdsm::Status::ok) {
        state.SkipWithError("design_resonant_mode failed");
        return;
      }
      sum += c.y0;
    }
    benchmark::DoNotOptimize(sum);
  }
  state.counters["modes"] = static_cast<double>(d.modes);
  state.counters["time_per_mode"] =
      benchmark::Counter(static_cast<double>(state.iterations()) * d.modes,
                         benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}
BENCHMARK(BM_ModeDesigns)->Arg(0)->Arg(1)->Arg(2)->Unit(benchmark::kMicrosecond);

// The board's bank from its table: designs, weights and Y0, in an arena that is reset for every build.
template <class T>
void BM_BoardBankBuild(benchmark::State& state) {
  const bdsm::BoardStandinSpec spec = standin_spec(state);
  bdsm::HeapArena darena(bdsm::board_standin_bytes(spec));
  bdsm::BoardStandin d;
  if (bdsm::make_board_standin(spec, darena, d) != bdsm::Status::ok) {
    state.SkipWithError("make_board_standin failed");
    return;
  }
  const std::vector<bdsm::ModeRole> role = roles(state, d.modes);
  bdsm::HeapArena arena(bdsm::ModalBank<T>::required_bytes(d.modes, d.ports()));
  for (auto _ : state) {
    arena.reset();
    bdsm::ModalBank<T> bank;
    if (bdsm::init_board_bank(bank, arena, d, 48000.0, role) != bdsm::Status::ok) {
      state.SkipWithError("init_board_bank failed");
      return;
    }
    benchmark::DoNotOptimize(bank.Y0(0, 0));
  }
  state.counters["modes"] = static_cast<double>(d.modes);
}
BENCHMARK(BM_BoardBankBuild<bdsm::sample_t>)->Arg(0)->Arg(1)->Arg(2)->Unit(benchmark::kMillisecond);

// The two-axis bridge on the same table, without the high-band elements that stand for the modes above a
// table that ends at 1.5 kHz: they are few, and a table to 0.45 fs has none.
template <class T>
void BM_BridgeBuild(benchmark::State& state) {
  const bdsm::BoardStandinSpec spec = standin_spec(state);
  bdsm::HeapArena darena(bdsm::StandinBoard::required_bytes(spec));
  bdsm::StandinBoard board;
  if (board.init(darena, spec) != bdsm::Status::ok) {
    state.SkipWithError("StandinBoard::init failed");
    return;
  }
  bdsm::BoardDescription d = board.description();
  const std::vector<bdsm::ModeRole> role = roles(state, d.modes);
  d.role = role;
  bdsm::HeapArena arena(bdsm::TwoAxisBridge<T>::required_bytes(d));
  for (auto _ : state) {
    arena.reset();
    bdsm::TwoAxisBridge<T> bridge;
    if (bridge.init(arena, d, 48000.0) != bdsm::Status::ok) {
      state.SkipWithError("TwoAxisBridge::init failed");
      return;
    }
    benchmark::DoNotOptimize(bridge.board().Y0(0, 0));
  }
  state.counters["modes"] = static_cast<double>(d.modes);
}
BENCHMARK(BM_BridgeBuild<bdsm::sample_t>)->Arg(0)->Arg(1)->Arg(2)->Unit(benchmark::kMillisecond);

template <class T>
void BM_BoardBank(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  bdsm::HeapArena darena(bdsm::board_standin_bytes(spec));
  bdsm::BoardStandin d;
  if (bdsm::make_board_standin(spec, darena, d) != bdsm::Status::ok) {
    state.SkipWithError("make_board_standin failed");
    return;
  }
  bdsm::HeapArena arena(bdsm::ModalBank<T>::required_bytes(d.modes, d.ports()));
  bdsm::ModalBank<T> bank;
  if (bdsm::init_board_bank(bank, arena, d, 48000.0) != bdsm::Status::ok) {
    state.SkipWithError("init_board_bank failed");
    return;
  }
  for (int n = 0; n < d.modes; ++n) bank.set_state(n, 0.0, 1e-6);
  double e[bdsm::ModalBank<T>::kMaxPorts] = {};
  std::uint32_t lcg = 12345u;
  for (auto _ : state) {
    bank.free_pass(nullptr);
    for (int p = 0; p < d.ports(); ++p) {
      lcg = lcg * 1664525u + 1013904223u;
      e[p] = 1e-3 * (static_cast<double>(lcg >> 8) / 16777216.0 - 0.5);
    }
    bank.apply(e);
    benchmark::DoNotOptimize(bank.flow_end(0));
  }
  state.counters["modes"] = static_cast<double>(d.modes);
  state.counters["core_share_48k"] = core_share(state, 1.0, 48000.0);
}
BENCHMARK(BM_BoardBank<bdsm::sample_t>);

// BM_BoardBank's sample made of the generic range form's units (modal_bank.hpp, "The generic range
// form"; the P3 plan, P3.4) on one thread: the free pass's mode-range units, then its port-range units,
// the apply's driver part, mode-range and port-range units, at state.range(0) mode ranges and
// state.range(1) port ranges, even splits. The same bits as BM_BoardBank's sample (test_board_ranges.cpp);
// the difference in time is the cost of cutting the passes: each port's sum over every mode is one unit's,
// the same sum, but the ports' dots run eight at a time, so a range of fewer ports runs them in smaller
// blocks; and the per-mode passes restart per range.
template <class T>
void BM_BoardBankRanges(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  bdsm::HeapArena darena(bdsm::board_standin_bytes(spec));
  bdsm::BoardStandin d;
  if (bdsm::make_board_standin(spec, darena, d) != bdsm::Status::ok) {
    state.SkipWithError("make_board_standin failed");
    return;
  }
  bdsm::HeapArena arena(bdsm::ModalBank<T>::required_bytes(d.modes, d.ports()));
  bdsm::ModalBank<T> bank;
  if (bdsm::init_board_bank(bank, arena, d, 48000.0) != bdsm::Status::ok) {
    state.SkipWithError("init_board_bank failed");
    return;
  }
  for (int n = 0; n < d.modes; ++n) bank.set_state(n, 0.0, 1e-6);
  const auto M = static_cast<int>(state.range(0));
  const auto R = static_cast<int>(state.range(1));
  double e[bdsm::ModalBank<T>::kMaxPorts] = {};
  std::uint32_t lcg = 12345u;
  for (auto _ : state) {
    for (int r = 0; r < M; ++r) bank.free_modes_generic(d.modes * r / M, d.modes * (r + 1) / M, nullptr);
    for (int r = 0; r < R; ++r) bank.free_ports_generic(d.ports() * r / R, d.ports() * (r + 1) / R, nullptr);
    for (int p = 0; p < d.ports(); ++p) {
      lcg = lcg * 1664525u + 1013904223u;
      e[p] = 1e-3 * (static_cast<double>(lcg >> 8) / 16777216.0 - 0.5);
    }
    bank.apply_ranges_begin(e);
    for (int r = 0; r < M; ++r) bank.apply_modes_generic(d.modes * r / M, d.modes * (r + 1) / M);
    for (int r = 0; r < R; ++r) bank.apply_ports_generic(d.ports() * r / R, d.ports() * (r + 1) / R);
    benchmark::DoNotOptimize(bank.flow_end(0));
  }
  state.counters["modes"] = static_cast<double>(d.modes);
  state.counters["core_share_48k"] = core_share(state, 1.0, 48000.0);
}
BENCHMARK(BM_BoardBankRanges<bdsm::sample_t>)->Args({1, 1})->Args({4, 4})->Args({8, 8});

}  // namespace
