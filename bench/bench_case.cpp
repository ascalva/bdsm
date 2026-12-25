// Case bank and action impactor benchmarks (ADR-0002 step I7).
//   BM_CaseBank<T>    CaseNoise::process with the case ringing and no impact in flight: 64
//                     modes, 10 contact ports and two mics, 64 samples per iteration.
//                     core_share_48k = 48000 * time / 64.
//   BM_CaseImpact<T>  one ff key bottoming from its event until the key is caught (flight,
//                     contact, rebound), on the ringing case: time per impact, with the samples
//                     it took (samples_per_impact) and core_share_48k over those samples.
//   BM_CaseChord<T>   ten keys bottoming at one sample (the joint solve), until all are caught.
//   BM_CaseIdle       process() of a sleeping case with nothing in flight: the fast path, 64
//                     samples per iteration.
// The ringing benchmarks hold sleep off with an hour's hold, so the case stays awake however
// many iterations run.
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/case_noise.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

namespace {

benchmark::Counter core_share(const benchmark::State& state, double samples_per_iteration, double rate_hz) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration / rate_hz,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

bdsm::CaseNoiseSpec awake_spec() {
  bdsm::CaseNoiseSpec spec;
  spec.sleep_hold_s = bdsm::ModalBank<double>::kMaxHoldS;
  return spec;
}

template <class T>
void BM_CaseBank(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const bdsm::CaseNoiseSpec spec = awake_spec();
  bdsm::HeapArena arena(bdsm::CaseNoise<T>::required_bytes(spec));
  bdsm::CaseNoise<T> cn;
  if (cn.init(arena, spec) != bdsm::Status::ok) {
    state.SkipWithError("CaseNoise::init failed");
    return;
  }
  std::vector<float> m0(64), m1(64);
  float* mics[2] = {m0.data(), m1.data()};
  cn.key_bottom(60, 1.2);
  for (int b = 0; b < 75; ++b) cn.process(mics, 64);  // 0.1 s: the impact is over, the case rings
  if (cn.active_impacts() != 0 || cn.idle()) {
    state.SkipWithError("the case is not ringing alone");
    return;
  }
  for (auto _ : state) {
    cn.process(mics, 64);
    benchmark::DoNotOptimize(m0.data());
  }
  state.counters["modes"] = static_cast<double>(cn.bank().modes());
  state.counters["ports"] = static_cast<double>(cn.bank().ports());
  state.counters["core_share_48k"] = core_share(state, 64.0, 48000.0);
}
BENCHMARK(BM_CaseBank<bdsm::sample_t>);

template <class T>
void run_impacts(benchmark::State& state, int keys) {
  bdsm::DenormalGuard guard;
  const bdsm::CaseNoiseSpec spec = awake_spec();
  bdsm::HeapArena arena(bdsm::CaseNoise<T>::required_bytes(spec));
  bdsm::CaseNoise<T> cn;
  if (cn.init(arena, spec) != bdsm::Status::ok) {
    state.SkipWithError("CaseNoise::init failed");
    return;
  }
  std::vector<float> m0(8), m1(8);
  float* mics[2] = {m0.data(), m1.data()};
  double samples = 0.0;
  const double speed = spec.key_speed_for_hammer(6.0);  // ff
  for (auto _ : state) {
    for (int i = 0; i < keys; ++i) cn.key_bottom(48 + 3 * i, speed);
    do {
      cn.process(mics, 8);
      samples += 8.0;
    } while (cn.active_impacts() > 0);
    benchmark::DoNotOptimize(m0.data());
  }
  const double iters = static_cast<double>(state.iterations());
  state.counters["samples_per_impact"] = iters > 0.0 ? samples / iters : 0.0;
  state.counters["core_share_48k"] = core_share(state, iters > 0.0 ? samples / iters : 0.0, 48000.0);
  state.counters["joint_solves"] = static_cast<double>(cn.joint_solves());
  state.counters["solver_failures"] = static_cast<double>(cn.solver_failures());
}

template <class T>
void BM_CaseImpact(benchmark::State& state) {
  run_impacts<T>(state, 1);
}
BENCHMARK(BM_CaseImpact<bdsm::sample_t>)->Unit(benchmark::kMicrosecond);

template <class T>
void BM_CaseChord(benchmark::State& state) {
  run_impacts<T>(state, 10);
}
BENCHMARK(BM_CaseChord<bdsm::sample_t>)->Unit(benchmark::kMicrosecond);

void BM_CaseIdle(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const bdsm::CaseNoiseSpec spec;
  bdsm::HeapArena arena(bdsm::CaseNoise<bdsm::sample_t>::required_bytes(spec));
  bdsm::CaseNoise<bdsm::sample_t> cn;
  if (cn.init(arena, spec) != bdsm::Status::ok) {
    state.SkipWithError("CaseNoise::init failed");
    return;
  }
  std::vector<float> m0(64), m1(64);
  float* mics[2] = {m0.data(), m1.data()};
  for (int b = 0; b < 100 && !cn.idle(); ++b) cn.process(mics, 64);  // the fresh bank's hold
  if (!cn.idle()) {
    state.SkipWithError("the case did not fall asleep");
    return;
  }
  for (auto _ : state) {
    cn.process(mics, 64);
    benchmark::DoNotOptimize(m0.data());
  }
  state.counters["core_share_48k"] = core_share(state, 64.0, 48000.0);
}
BENCHMARK(BM_CaseIdle);

}  // namespace
