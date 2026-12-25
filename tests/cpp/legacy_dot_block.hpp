#pragma once
// A frozen copy of ModalBank's dot blocks as they were before the SIMD layer took them
// (ModalBank<T>::dot_block_kernel at e1d1bd1, a scalar loop written for the compiler's
// vectorizer, run in blocks of up to four ports), as a free function in namespace
// bdsm::legacy_kernels: the oracle that tests/cpp/test_simd.cpp checks kernels::dot_block against,
// bit for bit (ADR-0003 2.1's Level 0 for 6.3's eight-port blocks). Each port's sum depends on
// its own column alone, so the copy answers for blocks of any size. Only the enclosing function
// and this comment differ from that member's code; do not edit it to follow the kernel: a change
// of its arithmetic is what it exists to catch.

#include <cstddef>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"

#include "legacy_mode_kernels.hpp"

namespace bdsm::legacy_kernels {

template <class T, int B>
void dot_block(std::size_t N, const T* const* BDSM_RESTRICT wp, const T* BDSM_RESTRICT x,
               double* BDSM_RESTRICT out) noexcept BDSM_NONBLOCKING {
  constexpr int L = 4;
  const T* BDSM_RESTRICT w[B];
  for (int b = 0; b < B; ++b) w[b] = wp[b];
  T acc[B][L] = {};
  std::size_t i = 0;
  for (; i + L <= N; i += L)
    for (int l = 0; l < L; ++l)
      for (int b = 0; b < B; ++b)
        acc[b][l] =
            fmadd(w[b][i + static_cast<std::size_t>(l)], x[i + static_cast<std::size_t>(l)], acc[b][l]);
  for (int l = 0; i < N; ++i, ++l)
    for (int b = 0; b < B; ++b) acc[b][l] = fmadd(w[b][i], x[i], acc[b][l]);
  for (int b = 0; b < B; ++b) out[b] = reduce_lanes<T, L>(acc[b]);
}

}  // namespace bdsm::legacy_kernels
