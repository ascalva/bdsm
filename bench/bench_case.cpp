// -- Benchmarks / Case: the piano's case ringing, struck by the action, and asleep --------------------------
// OBJECT:    what CaseNoise (case_noise.hpp) costs on one thread at 48 kHz: the case of a grand piano, one
//            body of 64 damped modes, ringing with nothing on it, struck by one key or by ten, and asleep.
// INVARIANT: each entry times the state it names. BM_CaseBank: the case awake with no impact in flight, for
//            at least its first 2.7 million iterations. BM_CaseImpact, BM_CaseChord: whole impacts, from the
//            sample the keys are thrown at to the block in which the last one is over. BM_CaseIdle: the case
//            asleep.
// ENFORCED:  structural: the timed loop of an impact ends when none is in flight, and awake_spec keeps the
//            case from sleeping for an hour of its time; a check before the timed loop, which reports an
//            error instead of a time (BM_CaseBank, BM_CaseIdle). That the forces were solved is reported, not
//            enforced (solver_failures); the physics is test_case_noise.cpp's.
// SEE:       case_noise.hpp (the impact, its solve, the sleep); case_bank.hpp (the modes and the ports);
//            bench_core.cpp (BM_ModalBank, a bank alone at other sizes); bench/baseline.json (the numbers of
//            the reference machine, against which bench/compare.py reports).
//
// What is timed. Playing also strikes the piano's case: the front of a pressed key lands on the felt of the
// keybed, a thrown hammer falls back on its rail, a pedal hits its stop. CaseNoise computes these noises
// instead of playing recordings. The keybed, the action's rail and the pedal lyre are one body with 64
// damped modes between 80 Hz and 4 kHz (placeholder values), and a key that lands is a rigid mass meeting a
// felt, whose force grows nonlinearly with its compression and loses some of the energy (contact.hpp). The
// felt pushes the body and throws the mass back. The body has 12 ports, the points where it is pushed or
// heard: six along the keybed, three along the rail, one on the lyre, and one for each of two microphones.
//
// An impact, in CaseNoise's terms. The mass starts two samples of travel away from the felt. Each sample, the
// contact force follows from the felt's law and the motion it causes, which is one nonlinear equation in the
// force; keys that land together all move the same body, so their equations are solved together. Once the
// felt is open again and the mass no longer moves toward it, the impact is over: the finger holds the key,
// and the mass is dropped from the computation ("caught").
//
//   entry             one iteration                               what it times
//   BM_CaseBank<T>    64 samples                                  the case ringing, no impact in flight
//   BM_CaseImpact<T>  one key's impact: 64 samples in the         flight, contact and catch of one key at the
//                     baseline of 2026-12-19                      speed of the loudest strike
//   BM_CaseChord<T>   ten keys thrown at the same sample, until   the same with the contacts solved together
//                     the last is caught: 64 samples there too
//   BM_CaseIdle       64 samples                                  the case asleep: zeros written to the mics
//
// T is the audio path's number type, bdsm::sample_t: double, or float in a build with BDSM_FLOAT=1. None of
// the entries has an argument.
//
//   counter             what it says
//   core_share_48k      the share of one core that this work needs at 48 kHz: an iteration's CPU time over
//                       the time its samples last. Above 1 it is slower than real time.
//   modes, ports        the size of the body (BM_CaseBank)
//   samples_per_impact  samples per iteration, on average: from the throw to the block of the last catch
//   joint_solves        joint solves, each of two or more contacts: one in every sample in which two touch,
//                       and one more whenever another contact joins them within the sample; over the whole
//                       run, so it grows with the number of iterations (0 for one key)
//   solver_failures     samples whose forces missed the solver's tolerance, over the whole run: 0 is right

#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/case_noise.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

namespace {

/// The share of one core that the work needs at rate_hz [Hz]: the CPU time of an iteration over the time that
/// its samples_per_iteration samples last. (Google Benchmark divides the samples' time by the CPU time, and
/// kInvert turns the quotient over.)
benchmark::Counter core_share(const benchmark::State& state, double samples_per_iteration, double rate_hz) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration / rate_hz,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

/// The default case, kept from falling asleep. A case at rest stops computing: its bank sleeps once its
/// energy has stayed below a threshold for a hold time, 0.05 s by default. One second of BM_CaseBank renders
/// almost two minutes of the case, long after its strike has died away, so with that hold it would time a
/// sleeping case. The longest hold there is, an hour of the case's own time, keeps it awake for at least
/// 172.8 million samples: 2.7 million iterations of BM_CaseBank.
bdsm::CaseNoiseSpec awake_spec() {
  bdsm::CaseNoiseSpec spec;
  spec.sleep_hold_s = bdsm::ModalBank<double>::kMaxHoldS;
  return spec;
}

// -- The case ringing alone ---------------------------------------------------------------------------------

/// The case with no impact in flight. One iteration is process() for 64 samples: each sample the bank's two
/// passes over the 64 modes (the motion with no force, then the step) and the pressure at both mics, and
/// every 32nd the bank's test whether it may sleep. Not timed: the building, the key that makes the case ring
/// and the 0.1 s after it. The modes die away while the entry runs (the slowest, at 83 Hz, loses 60 dB in
/// 1.3 s), but the passes do the same work at every level.
template <class T>
void BM_CaseBank(benchmark::State& state) {
  bdsm::DenormalGuard guard;  // subnormal numbers flushed to zero, as on the audio thread
  const bdsm::CaseNoiseSpec spec = awake_spec();
  bdsm::HeapArena arena(bdsm::CaseNoise<T>::required_bytes(spec));
  bdsm::CaseNoise<T> cn;
  if (cn.init(arena, spec) != bdsm::Status::ok) {
    state.SkipWithError("CaseNoise::init failed");
    return;
  }
  std::vector<float> m0(64), m1(64);
  float* mics[2] = {m0.data(), m1.data()};
  cn.key_bottom(60, 1.2);                             // middle C lands at 1.2 m/s, as in run_impacts
  for (int b = 0; b < 75; ++b) cn.process(mics, 64);  // 0.1 s: the impact is over, the case rings
  // An impact still in flight, or a case asleep, would make this another entry's time.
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

// -- Impacts ------------------------------------------------------------------------------------------------

/// Impacts, one after the other: the body of BM_CaseImpact and BM_CaseChord. One iteration throws `keys` keys
/// at one sample, three semitones apart from MIDI 48 up, and runs until all of them are caught. The first
/// iteration strikes a silent case, every later one a case that still rings from those before. Timed: the
/// events, the flight, the contacts with their solves, the catch, and the bank and the mics under them.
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
  // Blocks of 8 samples: the loop below can stop only at a block's end, so an iteration runs at most 7
  // samples past the last catch, and its count of samples is a multiple of 8.
  std::vector<float> m0(8), m1(8);
  float* mics[2] = {m0.data(), m1.data()};
  double samples = 0.0;
  const double speed = spec.key_speed_for_hammer(6.0);  // 1.2 m/s: the hammer leaves at 6 m/s, velocity 127
  for (auto _ : state) {
    for (int i = 0; i < keys; ++i) cn.key_bottom(48 + 3 * i, speed);
    do {
      cn.process(mics, 8);
      samples += 8.0;
    } while (cn.active_impacts() > 0);
    benchmark::DoNotOptimize(m0.data());
  }
  // How long an impact lasts is the contact's outcome, not a setting, so the rate counter takes its samples
  // per iteration from the average.
  const double iters = static_cast<double>(state.iterations());
  state.counters["samples_per_impact"] = iters > 0.0 ? samples / iters : 0.0;
  state.counters["core_share_48k"] = core_share(state, iters > 0.0 ? samples / iters : 0.0, 48000.0);
  state.counters["joint_solves"] = static_cast<double>(cn.joint_solves());
  state.counters["solver_failures"] = static_cast<double>(cn.solver_failures());
}

/// One key (MIDI 48) landing at the speed of the loudest strike, from the throw until it is caught. A contact
/// on its own takes the solver's one-unknown path.
template <class T>
void BM_CaseImpact(benchmark::State& state) {
  run_impacts<T>(state, 1);
}
BENCHMARK(BM_CaseImpact<bdsm::sample_t>)->Unit(benchmark::kMicrosecond);

/// Ten keys (MIDI 48 to 75) landing at the same sample, until the last is caught. Their contacts push the
/// same body, so every sample in which two or more touch solves their forces together: that joint solve is
/// what this entry adds to BM_CaseImpact.
template <class T>
void BM_CaseChord(benchmark::State& state) {
  run_impacts<T>(state, 10);
}
BENCHMARK(BM_CaseChord<bdsm::sample_t>)->Unit(benchmark::kMicrosecond);

// -- The case asleep ----------------------------------------------------------------------------------------

/// The case asleep with nothing in flight. One iteration is process() for 64 samples, which then only writes
/// zeros into both mics and moves its clock. Not timed: the fresh case's way into sleep. Unlike the entries
/// above, this one has the default hold of 0.05 s, since it needs the case to fall asleep.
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
  // A fresh case is at rest but awake, and sleeps only after its hold: 38 blocks here, so 100 are enough.
  for (int b = 0; b < 100 && !cn.idle(); ++b) cn.process(mics, 64);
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
