// Level 0's digest hook (scripts/level0/kernel_digest.hpp; ADR-0003 2.1, the P3 plan, P3.1): its
// four accumulators are relaxed atomics, so passes folded on several threads give the digest a
// serial fold of the same passes gives (a sum mod 2^64 does not depend on the order), and the hook
// adds no data race. In the tsan label: CI's ThreadSanitizer job runs it, and with plain integers
// it reports the race (and here the threads lose additions). The hook is compiled into this file
// alone (BDSM_KERNEL_DIGEST defined here; run.sh's builds define it everywhere). Its fold is called
// from a BDSM_NONBLOCKING function, as at the kernels' call sites, so -Werror=function-effects
// checks that the atomics keep the hook nonblocking. And signs alone: FNV-1a without its fold
// hashed two sign-bit differences in one pass alike (kernel_digest.hpp, word()).
#ifndef BDSM_KERNEL_DIGEST
#define BDSM_KERNEL_DIGEST 1
#endif

#include <cstddef>
#include <cstdint>
#include <limits>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "kernel_digest.hpp"

namespace {

namespace kd = bdsm::kernel_digest;

constexpr int kThreads = 8;
constexpr int kPasses = 20000;

struct Sums {
  std::uint64_t passes = 0, sum = 0, raw = 0, zero = 0;
};

Sums now() { return {kd::g_passes.load(), kd::g_sum.load(), kd::g_raw.load(), kd::g_zero.load()}; }

Sums since(const Sums& before) {
  const Sums n = now();
  return {n.passes - before.passes, n.sum - before.sum, n.raw - before.raw, n.zero - before.zero};
}

// Thread t's passes: each hashes eight modes of q, v and dv and two flows, a negative zero, a
// subnormal and a negative NaN (bits other than the sum's one NaN) among them, the values moving
// with t and the pass.
void fold_passes(int t) noexcept BDSM_NONBLOCKING {
  double q[8];
  double v[8];
  double dv[8];
  double flows[2];
  for (int k = 0; k < kPasses; ++k) {
    for (int i = 0; i < 8; ++i) {
      q[i] = 0.25 * i + 1e-3 * k + t;
      v[i] = -0.5 * i;
      dv[i] = i == 3 ? std::numeric_limits<double>::denorm_min() : 1e-9 * (k - i);
    }
    flows[0] = (k + t) % 5 == 0 ? -std::numeric_limits<double>::quiet_NaN() : 1.0 / (1 + k);
    flows[1] = -0.0;
    BDSM_KERNEL_DIGEST_FOLD(3, std::size_t{0}, std::size_t{8}, &q[0], &v[0], &dv[0], &flows[0], 2, nullptr, 0,
                            nullptr, 0);
  }
}

/// The sums' change from one pass that hashes `values` alone (no modes).
template <std::size_t N>
Sums fold_values(const double (&values)[N]) {
  const Sums before = now();
  const double* const none = nullptr;
  BDSM_KERNEL_DIGEST_FOLD(5, std::size_t{0}, std::size_t{0}, none, none, none, &values[0],
                          static_cast<int>(N), nullptr, 0, nullptr, 0);
  return since(before);
}

}  // namespace

TEST_CASE("kernel digest: signs alone tell, two in one pass too", "[level0]") {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double plain[] = {1.5, 0.0, 2.0, 0.0, nan, nan};
  const double two_zero_signs[] = {1.5, -0.0, 2.0, -0.0, nan, nan};
  const double negated_and_zero[] = {-1.5, -0.0, 2.0, 0.0, nan, nan};
  const double two_nan_signs[] = {1.5, 0.0, 2.0, 0.0, -nan, -nan};
  const Sums p = fold_values(plain);
  const Sums z = fold_values(two_zero_signs);
  const Sums n = fold_values(negated_and_zero);
  const Sums s = fold_values(two_nan_signs);
  CHECK(fold_values(plain).sum == p.sum);  // deterministic
  // Two zeros' signs alone: the sum and the raw sum, not the zero sum.
  CHECK(z.sum != p.sum);
  CHECK(z.raw != p.raw);
  CHECK(z.zero == p.zero);
  // A value's sign and a zero's: every sum.
  CHECK(n.sum != p.sum);
  CHECK(n.raw != p.raw);
  CHECK(n.zero != p.zero);
  // Two NaNs' signs alone: the raw sum only.
  CHECK(s.sum == p.sum);
  CHECK(s.zero == p.zero);
  CHECK(s.raw != p.raw);
}

TEST_CASE("kernel digest: passes folded on threads give the serial digest", "[level0]") {
  const Sums before_serial = now();
  for (int t = 0; t < kThreads; ++t) fold_passes(t);
  const Sums serial = since(before_serial);

  const Sums before_threads = now();
  std::vector<std::thread> threads;
  threads.reserve(kThreads);
  for (int t = 0; t < kThreads; ++t) threads.emplace_back(fold_passes, t);
  for (std::thread& th : threads) th.join();
  const Sums threaded = since(before_threads);

  CHECK(serial.passes == std::uint64_t{kThreads} * kPasses);
  CHECK(threaded.passes == serial.passes);
  CHECK(threaded.sum == serial.sum);
  CHECK(threaded.raw == serial.raw);
  CHECK(threaded.zero == serial.zero);
  // The raw sum sees the negative NaNs the sum hashes as its one NaN.
  CHECK(serial.sum != serial.raw);
}
