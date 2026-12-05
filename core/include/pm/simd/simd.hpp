#pragma once
// Thin SIMD layer. M0-M2 ship the scalar reference backend only: loops written
// with independent accumulators so compilers can vectorize them without
// -ffast-math, and with a fixed summation order so renders stay bit-identical
// on one platform. NEON and AVX2 backends arrive at M11 behind the same calls.

#include <cstddef>

#include "pm/config.hpp"
#include "pm/fp.hpp"

namespace pm::simd {

inline constexpr int kLanes = 8;  ///< accumulator count of the scalar backend

/// sum_i a[i] * b[i], eight interleaved partial sums combined pairwise.
template <class T>
inline T dot(const T* PM_RESTRICT a, const T* PM_RESTRICT b, std::size_t n) noexcept PM_NONBLOCKING {
  T acc[kLanes] = {};
  std::size_t i = 0;
  for (; i + kLanes <= n; i += kLanes) {
    for (int l = 0; l < kLanes; ++l)
      acc[l] = fmadd(a[i + static_cast<std::size_t>(l)], b[i + static_cast<std::size_t>(l)], acc[l]);
  }
  for (int l = 0; i < n; ++i, ++l) acc[l] = fmadd(a[i], b[i], acc[l]);
  const T s01 = acc[0] + acc[1];
  const T s23 = acc[2] + acc[3];
  const T s45 = acc[4] + acc[5];
  const T s67 = acc[6] + acc[7];
  return (s01 + s23) + (s45 + s67);
}

/// sum_i |a[i]|
template <class T>
inline T abs_sum(const T* PM_RESTRICT a, std::size_t n) noexcept PM_NONBLOCKING {
  T acc[kLanes] = {};
  std::size_t i = 0;
  for (; i + kLanes <= n; i += kLanes) {
    for (int l = 0; l < kLanes; ++l) {
      const T x = a[i + static_cast<std::size_t>(l)];
      acc[l] += x < T(0) ? -x : x;
    }
  }
  for (int l = 0; i < n; ++i, ++l) acc[l] += a[i] < T(0) ? -a[i] : a[i];
  return ((acc[0] + acc[1]) + (acc[2] + acc[3])) + ((acc[4] + acc[5]) + (acc[6] + acc[7]));
}

}  // namespace pm::simd
