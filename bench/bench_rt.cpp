#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/config.hpp"
#include "bdsm/simd/simd.hpp"

static void BM_SimdDot(benchmark::State& state) {
  const auto n = static_cast<std::size_t>(state.range(0));
  std::vector<bdsm::sample_t> a(n, bdsm::sample_t{0.5});  // the audio path's type: the bank's port sums
  std::vector<bdsm::sample_t> b(n, bdsm::sample_t{0.25});
  for (auto _ : state) {
    benchmark::DoNotOptimize(bdsm::simd::dot(a.data(), b.data(), n));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(n));
}
BENCHMARK(BM_SimdDot)->Arg(64)->Arg(1024);
