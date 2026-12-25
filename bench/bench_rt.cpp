// -- Benchmarks / rt: one dot product, the sum of n products ------------------------------------------------
// OBJECT:    BM_SimdDot/n: bdsm::simd::dot over two arrays of n numbers of the audio path's type
// bdsm::sample_t
//            (double; float in the float configuration).
// INVARIANT: one iteration is one whole sum; items_per_second counts the products, so that the two sizes
//            can be compared.
// ENFORCED:  by nothing here. That dot gives the right sum is test_rt.cpp's "simd dot and abs_sum match a
//            plain loop" to show.
// SEE:       bdsm/simd/simd.hpp (dot, and the order of its additions); modal_bank.hpp
//            (ModalBank::recompute_flows, which calls it); bench_core.cpp (BM_ModalBank, a whole step).
//
//   entry             n      what one sum takes
//   BM_SimdDot/64     64     8 rounds of eight products, then seven additions that join the partial sums
//   BM_SimdDot/1024   1024   128 rounds and the same seven additions: nearly the loop alone
//
// What is timed. dot keeps eight partial sums, each over every eighth product, spends one multiply-add on a
// product, and joins the eight in a fixed order at the end. Both sizes are multiples of eight, so its code
// for a remainder never runs. Both pairs of arrays (16 KB at most, in double) fit in the level-1 data cache:
// the time is arithmetic, not memory.
//
// Where the engine needs it. A body moves at a port with the velocity sum_n w_n v_n, over its modes n with
// the port's weights w_n and the modes' velocities v_n. A step's own kernels form that sum as they go. dot
// forms it when something else has written the modes: a hammer that was thrown, for one. So this is the cost
// of a sum of products, not of a step.

#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/config.hpp"
#include "bdsm/simd/simd.hpp"

/// One dot product of n = range(0) numbers per iteration. The arrays are filled before the timed loop and
/// never written in it.
static void BM_SimdDot(benchmark::State& state) {
  const auto n = static_cast<std::size_t>(state.range(0));
  // Ordinary values: every product is 1/8 and every partial sum exact, far from the subnormal numbers that
  // can slow a processor down.
  std::vector<bdsm::sample_t> a(n, bdsm::sample_t{0.5});
  std::vector<bdsm::sample_t> b(n, bdsm::sample_t{0.25});
  for (auto _ : state) {
    // Handed on, so that the compiler cannot drop a sum nobody reads.
    benchmark::DoNotOptimize(bdsm::simd::dot(a.data(), b.data(), n));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(n));
}
BENCHMARK(BM_SimdDot)->Arg(64)->Arg(1024);
