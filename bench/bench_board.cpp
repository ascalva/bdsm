// Board stand-in benchmarks (ADR-0002 step I5).
//   BM_BoardStandinGenerate   board_standin_generate on the default spec into existing
//                             storage: what a control-rate regeneration (M4's Tier-B wood
//                             morph) would cost. tick_share_48k = time / (one 32-sample
//                             control tick at 48 kHz).
//   BM_BoardStandinPlateModes plate_modes alone (enumerate and sort).
//   BM_BoardBank<T>           one sample of the board bank built from the description
//                             (init_board_bank): every mode, all 32 ports driven.
//                             core_share_48k = 48000 * time per sample, as in bench_core.cpp.
#include <cstdint>
#include <vector>

#include <benchmark/benchmark.h>

#include "pm/assemblies/board_standin.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/orthotropic_plate.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/denormal.hpp"

namespace {

benchmark::Counter core_share(const benchmark::State& state, double samples_per_iteration, double rate_hz) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration / rate_hz,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

void BM_BoardStandinGenerate(benchmark::State& state) {
  const pm::BoardStandinSpec spec = pm::default_board_standin();
  pm::HeapArena arena(pm::board_standin_bytes(spec));
  pm::BoardDescription d;
  if (pm::board_standin_alloc(spec, arena, d) != pm::Status::ok) {
    state.SkipWithError("board_standin_alloc failed");
    return;
  }
  for (auto _ : state) {
    pm::Status s = pm::board_standin_generate(spec, d);
    benchmark::DoNotOptimize(s);
    benchmark::DoNotOptimize(d.weight.data());
  }
  state.counters["modes"] = static_cast<double>(d.modes);
  state.counters["tick_share_48k"] = core_share(state, static_cast<double>(pm::kControlPeriod), 48000.0);
}
BENCHMARK(BM_BoardStandinGenerate)->Unit(benchmark::kMicrosecond);

void BM_BoardStandinPlateModes(benchmark::State& state) {
  const pm::OrthotropicPlateSpec p;
  std::vector<pm::PlateMode> modes(512);
  int count = 0;
  for (auto _ : state) {
    pm::Status s = pm::plate_modes(p, p.max_freq_hz, modes, count);
    benchmark::DoNotOptimize(s);
    benchmark::DoNotOptimize(modes.data());
  }
  state.counters["modes"] = static_cast<double>(count);
}
BENCHMARK(BM_BoardStandinPlateModes)->Unit(benchmark::kMicrosecond);

template <class T>
void BM_BoardBank(benchmark::State& state) {
  pm::DenormalGuard guard;
  const pm::BoardStandinSpec spec = pm::default_board_standin();
  pm::HeapArena darena(pm::board_standin_bytes(spec));
  pm::BoardDescription d;
  if (pm::make_board_standin(spec, darena, d) != pm::Status::ok) {
    state.SkipWithError("make_board_standin failed");
    return;
  }
  pm::HeapArena arena(pm::ModalBank<T>::required_bytes(d.modes, d.ports()));
  pm::ModalBank<T> bank;
  if (pm::init_board_bank(bank, arena, d, 48000.0) != pm::Status::ok) {
    state.SkipWithError("init_board_bank failed");
    return;
  }
  for (int n = 0; n < d.modes; ++n) bank.set_state(n, 0.0, 1e-6);
  double e[pm::ModalBank<T>::kMaxPorts] = {};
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
BENCHMARK(BM_BoardBank<float>);
BENCHMARK(BM_BoardBank<double>);

}  // namespace
