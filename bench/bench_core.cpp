// Core benchmarks: modal bank throughput, piano-scale bridge cluster, contact solve.
//   items_per_second on BM_ModalBank = mode-steps per second; divide by 48000 for
//   "modes per sample per core" at 48 kHz (PROGRESS.md).
// Derived counters (checked against the measured time by bench/check_counters.py):
//   modes_per_sample_48k  modes one core can run at 48 kHz = modes / (48000 * time per sample)
//   core_share_48k        share of one core a 48 kHz stream needs = 48000 * time per sample
#include <cmath>
#include <memory>
#include <vector>

#include <benchmark/benchmark.h>

#include "pm/junctions/cluster.hpp"
#include "pm/junctions/contact.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/string_modes.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/denormal.hpp"

namespace {
constexpr double kFs = 48000.0;
constexpr double kPi = 3.14159265358979323846;

// 48000 * (time per sample). A rate counter divides its value by the measured time and
// kInvert flips the result, so the value is the number of samples rendered over 48000.
benchmark::Counter core_share_48k(const benchmark::State& state, double samples_per_iteration) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration / 48000.0,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

template <class T>
void setup_bank(pm::ModalBank<T>& bank, int modes, int ports) {
  for (int n = 0; n < modes; ++n) {
    pm::ModeCoeffs c;
    (void)pm::design_resonant_mode(40.0 + 15.0 * n, 1.0 + 0.01 * n, 0.01, kFs, c);
    bank.set_mode(n, c);
    for (int p = 0; p < ports; ++p) bank.set_weight(p, n, std::sin((n + 1) * kPi * (0.125 + 0.3 * p)));
  }
  bank.prepare();
  for (int n = 0; n < modes; ++n) bank.set_state(n, 0.0, 1e-3 * std::cos(n));
}

template <class T>
void BM_ModalBank(benchmark::State& state) {
  pm::DenormalGuard guard;
  const int modes = static_cast<int>(state.range(0));
  const int ports = static_cast<int>(state.range(1));
  pm::HeapArena arena(pm::ModalBank<T>::required_bytes(modes, ports));
  pm::ModalBank<T> bank;
  (void)bank.init(arena, modes, ports, kFs);
  setup_bank(bank, modes, ports);
  double e[pm::ModalBank<T>::kMaxPorts] = {};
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
BENCHMARK(BM_ModalBank<float>)
    ->Args({16, 2})
    ->Args({48, 2})
    ->Args({96, 1})
    ->Args({96, 2})
    ->Args({96, 3})
    ->Args({96, 4})
    ->Args({1024, 2})
    ->Args({4096, 2})
    ->Args({300, 16});
BENCHMARK(BM_ModalBank<double>)->Args({48, 2})->Args({1024, 2});

// Piano-scale bridge cluster: 230 strings x 2 polarizations on 16 segments of a 300-mode
// board, no active contacts. One iteration = one sample.
template <class T>
struct PianoScale {
  std::unique_ptr<pm::HeapArena> arena;
  pm::ModalBank<T> board;
  std::vector<std::unique_ptr<pm::CBString<T>>> strings;
  pm::Cluster<T> cluster;

  PianoScale(int n_strings, int segments, int board_modes, int modes_per_string) {
    std::size_t bytes = pm::ModalBank<T>::required_bytes(board_modes, segments);
    typename pm::Cluster<T>::Capacity cap{.banks = 1,
                                          .strings = 2 * n_strings,
                                          .ports = 1,
                                          .junctions = 0,
                                          .contacts = 0,
                                          .terms = 1,
                                          .host_ports = segments};
    bytes += pm::Cluster<T>::required_bytes(cap);
    bytes += static_cast<std::size_t>(2 * n_strings) * pm::CBString<T>::required_bytes(modes_per_string, 1);
    arena = std::make_unique<pm::HeapArena>(bytes + 4096);
    (void)board.init(*arena, board_modes, segments, kFs);
    for (int n = 0; n < board_modes; ++n) {
      pm::ModeCoeffs c;
      (void)pm::design_resonant_mode(50.0 + 5.0 * n, 20.0, 2.0, kFs, c);
      board.set_mode(n, c);
      for (int s = 0; s < segments; ++s) board.set_weight(s, n, std::sin((n + 1) * 0.37 * (s + 1)));
    }
    board.prepare();
    (void)cluster.init(*arena, cap, kFs);
    const int b = cluster.add_bank(&board);
    for (int i = 0; i < n_strings; ++i) {
      pm::StringPhysics sp;
      sp.max_modes = modes_per_string;
      sp.tension_n = pm::string_tension_for_f0(sp, 27.5 * std::pow(2.0, i / 30.0));
      for (int pol = 0; pol < 2; ++pol) {
        auto s = std::make_unique<pm::CBString<T>>();
        (void)s->init(*arena, std::min(modes_per_string, pm::string_mode_count(sp, kFs)), 1, kFs);
        const double pos[1] = {0.125};
        (void)pm::configure_cb_string(*s, sp, pos);
        cluster.add_string(s.get(), b, i % segments, pol == 0 ? 1.0 : std::sqrt(0.1));
        strings.push_back(std::move(s));
      }
    }
    (void)cluster.prepare();
    for (auto& s : strings) s->bank().set_state(0, 0.0, 1e-3);
  }
};

template <class T>
void BM_PianoScaleCluster(benchmark::State& state) {
  pm::DenormalGuard guard;
  PianoScale<T> ps(static_cast<int>(state.range(0)), 16, 300, static_cast<int>(state.range(1)));
  std::int64_t modes = ps.board.modes();
  for (auto& s : ps.strings) modes += s->bank().modes();
  for (auto _ : state) {
    ps.cluster.template step<false>();
    benchmark::DoNotOptimize(ps.board.flow_end(0));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * modes);
  state.counters["modes"] = static_cast<double>(modes);
  state.counters["core_share_48k"] = core_share_48k(state, 1.0);  // one iteration = one sample
}
BENCHMARK(BM_PianoScaleCluster<float>)->Args({230, 48})->Args({230, 96})->Unit(benchmark::kMicrosecond);

void BM_ContactSolveWarm(benchmark::State& state) {
  const pm::ContactLaw law = pm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
  const double T = 1.0 / kFs;
  double f = 10.0;
  double d0 = 4e-4;
  for (auto _ : state) {
    const pm::ContactSolve s = pm::solve_contact(law, d0, 2e-6, 0.5 * T * 0.22, T, f);
    f = s.force;
    benchmark::DoNotOptimize(f);
  }
}
BENCHMARK(BM_ContactSolveWarm);

}  // namespace

#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"

namespace {
// One M2 key per sample: C4 single string (2 polarizations, 44 modes each), hammer in
// contact for the first 3 ms of every 0.5 s, lumped board. Arg 1: 40-mode cap (the
// Cortex-M7 target's size).
void BM_StringKey(benchmark::State& state) {
  pm::DenormalGuard guard;
  pm::StringKeySpec spec = pm::default_piano_key(60, 48000.0);
  spec.unison = static_cast<int>(state.range(0));
  if (state.range(1) > 0)
    for (auto& s : spec.strings) s.max_modes = static_cast<int>(state.range(1));
  pm::HeapArena arena(pm::StringKey<float>::required_bytes(spec));
  auto key = std::make_unique<pm::StringKey<float>>();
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
  state.counters["core_share_48k"] = core_share_48k(state, 48.0);  // one iteration = one block
}
BENCHMARK(BM_StringKey)->Args({1, 0})->Args({3, 0})->Args({1, 40});
}  // namespace
