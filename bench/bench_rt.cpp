#include <vector>

#include <benchmark/benchmark.h>

#include "pm/config.hpp"
#include "pm/simd/simd.hpp"

static void BM_SimdDot(benchmark::State& state) {
  const auto n = static_cast<std::size_t>(state.range(0));
  std::vector<pm::sample_t> a(n, pm::sample_t{0.5});  // the audio path's type: the bank's port sums
  std::vector<pm::sample_t> b(n, pm::sample_t{0.25});
  for (auto _ : state) {
    benchmark::DoNotOptimize(pm::simd::dot(a.data(), b.data(), n));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(n));
}
BENCHMARK(BM_SimdDot)->Arg(64)->Arg(1024);
