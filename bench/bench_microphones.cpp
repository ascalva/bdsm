// -- Benchmarks / Microphones: what the microphones' filters cost, at rest and while one moves --------------
// OBJECT:    output/mic_filters.hpp with the sizes of the piano's live board: the whole of it on one thread
//            (BM_MicFilters), the part of it that the audio thread does itself (BM_MicFiltersAudio), and the
//            transform behind it (BM_RealFft).
// INVARIANT: one iteration of the filters is a block of their longest layer, 3584 samples, so every iteration
//            does the same work; the forces come from a table and are never zero.
// ENFORCED:  by nothing here: no test reads the counters. That the filters are right is
// test_mic_filters.cpp's
//            to show.
// SEE:       mic_filters.hpp (what is done when, and by whom); mic_plan.hpp (the sizes); ADR-0007 13 (what
//            the times mean for playing live).
//
//   entry, arguments           one iteration   what it times
//   BM_MicFilters/m/v          3584 samples    put, begin, every piece of a round, take: m microphones, of
//                                              which v move all the time
//   BM_MicFiltersAudio/m       3584 samples    the same without the pieces, which other threads can do
//   BM_RealFft/n               1 transform     forward() of n samples of eight signals
//
// A microphone that moves gets its next table as soon as the last one has faded in, so its layers hear two
// tables nearly all the time. That is more than a hand can ask for: a table takes some 40 ms to make, and
// its fade 20 ms.
//
//   counter           what it says
//   ns_per_sample     the time for one sample of all microphones. A sample at 48 kHz lasts 20,833 ns
//   core_share_48k    the same as a share of one core
//
// The numbers in the tables are noise: only how many there are matters.

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/config.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

namespace {

using bdsm::output::MicFilters;
using bdsm::output::MicPlan;

constexpr double kFs = 48000.0;  ///< the sample rate [Hz]
constexpr int kBlock = 3584;     ///< samples of an iteration
constexpr int kInputs = 472;     ///< strings' ends on the live board, two directions each
constexpr std::array<int, 5> kRun{0, 21, 92, 113,
                                  184};  ///< its points: bass and treble bridge, up and across
constexpr std::array<int, 4> kPatterns{20, 68, 20, 68};  ///< the patterns of each run
constexpr int kAll = 176;                                ///< all patterns

std::size_t at(int i) { return static_cast<std::size_t>(i); }

/// The live piano's filters with noise in their tables.
struct Live {
  explicit Live(int mics) : plan_memory(MicPlan::required_bytes(cut())), tables(mics + 4) {
    std::mt19937 g(1);
    std::uniform_real_distribution<double> d(-1.0, 1.0);
    ok = plan.init(plan_memory, cut()) == bdsm::Status::ok;
    pattern.resize(at(kRun[4]) * at(kAll));
    // The runs' patterns take turns, as their order from slow to fast has them.
    std::vector<int> run_of;
    for (int i = 0; i < 68; ++i)
      for (int r = 0; r < 4; ++r)
        if (i < kPatterns[at(r)]) run_of.push_back(r);
    for (int q = 0; q < kAll; ++q)
      for (int p = kRun[at(run_of[at(q)])]; p < kRun[at(run_of[at(q)] + 1)]; ++p)
        pattern[at(p) * at(kAll) + at(q)] = d(g);
    for (int i = 0; i < kInputs; ++i)
      for (int k = 0; k < 4; ++k) {
        point.push_back(i * (kRun[4] - 4) / kInputs + k);
        weight.push_back(d(g));
      }
    MicFilters::Spec s;
    s.plan = &plan, s.inputs = kInputs, s.points = kRun[4], s.point = point, s.point_weight = weight;
    s.pattern = pattern, s.run = kRun, s.mics = mics, s.tables = tables;
    s.most_delay = 1500, s.most_block = 256;
    memory = std::make_unique<bdsm::HeapArena>(MicFilters::required_bytes(s));
    ok = ok && filters.init(*memory, s) == bdsm::Status::ok;
    if (!ok) return;
    for (int t = 0; t < tables; ++t) {
      double* const x = filters.numbers(t);
      for (std::size_t i = 0; i < plan.numbers(); ++i) x[i] = 1e-3 * d(g);
    }
    for (int m = 0; m < mics; ++m) filters.hand_over(filters.borrow(), m, 100.0 * m, 0);
    force.resize(at(kForces * kInputs));
    for (double& x : force) x = d(g);
    // The last fade is over after two of the longest blocks.
    for (int i = 0; i < 3; ++i) block(0, true);
  }
  static MicPlan::Spec cut() {
    MicPlan::Spec s;
    s.sample_rate = kFs, s.patterns = {kAll, 144, 96, 48};
    return s;
  }
  /// One iteration; `moving` microphones get every table that is free. Without `pieces` the rounds are begun
  /// and not worked out.
  void block(int moving, bool pieces) {
    for (int i = 0; i < kBlock; ++i) {
      filters.put(&force[at(next * kInputs)]);
      next = (next + 1) % kForces;
      if (!filters.full()) continue;
      if (const int t = moving > 0 ? filters.borrow() : MicFilters::kNone; t != MicFilters::kNone) {
        ++turn;
        filters.hand_over(t, turn % moving, 10.0 * (turn % 3), 0);
      }
      filters.begin();
      if (pieces) filters.run();
      std::array<double*, MicFilters::kMostMics> to{};
      for (std::size_t m = 0; m < to.size(); ++m) to[m] = out[m].data();
      filters.take(to.data(), filters.tick());
    }
  }
  static constexpr int kForces = 64;  ///< samples of forces in the table

  bdsm::HeapArena plan_memory;
  MicPlan plan;
  int tables;
  std::vector<double> pattern, weight, force;
  std::vector<int> point;
  std::unique_ptr<bdsm::HeapArena> memory;
  MicFilters filters;
  std::array<std::array<double, 64>, MicFilters::kMostMics> out{};
  int next = 0, turn = 0;
  bool ok = false;
};

/// The counters of the overview, from the time of all iterations.
void count(benchmark::State& state, double samples) {
  state.SetItemsProcessed(static_cast<std::int64_t>(static_cast<double>(state.iterations()) * samples));
  using benchmark::Counter;
  state.counters["ns_per_sample"] =
      Counter(samples * 1e-9, Counter::kIsIterationInvariantRate | Counter::kInvert);
  state.counters["core_share_48k"] =
      Counter(samples / kFs, Counter::kIsIterationInvariantRate | Counter::kInvert);
}

}  // namespace

static void BM_MicFilters(benchmark::State& state) {
  Live x(static_cast<int>(state.range(0)));
  if (!x.ok) return state.SkipWithError("the filters were refused");
  const bdsm::DenormalGuard guard;
  for (auto _ : state) {
    x.block(static_cast<int>(state.range(1)), true);
    benchmark::DoNotOptimize(x.out[0].data());
  }
  count(state, kBlock);
}
BENCHMARK(BM_MicFilters)
    ->Args({1, 0})
    ->Args({1, 1})
    ->Args({2, 0})
    ->Args({4, 0})
    ->Args({4, 1})
    ->Unit(benchmark::kMillisecond);

static void BM_MicFiltersAudio(benchmark::State& state) {
  Live x(static_cast<int>(state.range(0)));
  if (!x.ok) return state.SkipWithError("the filters were refused");
  const bdsm::DenormalGuard guard;
  for (auto _ : state) {
    x.block(0, false);
    benchmark::DoNotOptimize(x.out[0].data());
  }
  count(state, kBlock);
}
BENCHMARK(BM_MicFiltersAudio)->Arg(1)->Arg(4)->Unit(benchmark::kMillisecond);

static void BM_RealFft(benchmark::State& state) {
  using Fft = bdsm::output::RealFft<double>;
  const int n = static_cast<int>(state.range(0));
  bdsm::HeapArena memory(Fft::required_bytes(n));
  Fft fft;
  if (fft.init(memory, n) != bdsm::Status::ok) return state.SkipWithError("no such transform");
  std::mt19937 g(2);
  std::uniform_real_distribution<double> d(-1.0, 1.0);
  std::vector<double> x(at(n) * at(Fft::kLanes)), re(at(fft.bins()) * at(Fft::kLanes)), im(re),
      work(fft.work());
  for (double& v : x) v = d(g);
  for (auto _ : state) {
    fft.forward(x.data(), re.data(), im.data(), work.data());
    benchmark::DoNotOptimize(re.data());
    benchmark::ClobberMemory();
  }
  state.SetItemsProcessed(state.iterations() * n * Fft::kLanes);
}
BENCHMARK(BM_RealFft)->Arg(128)->Arg(256)->Arg(1024)->Arg(8192);
