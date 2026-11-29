#include <vector>

#include <benchmark/benchmark.h>

#include "pm/simd/simd.hpp"

static void BM_SimdDot(benchmark::State& state) {
  const auto n = static_cast<std::size_t>(state.range(0));
  std::vector<float> a(n, 0.5f);
  std::vector<float> b(n, 0.25f);
  for (auto _ : state) {
    benchmark::DoNotOptimize(pm::simd::dot(a.data(), b.data(), n));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(n));
}
BENCHMARK(BM_SimdDot)->Arg(64)->Arg(1024);
