#pragma once
// The fused per-mode kernels of ModalBank (up to four ports), in a header of their own so that
// other arrangements of the same modes can run the same arithmetic. ADR-0001 sections 2.1
// and 2.4.
//
// Free pass (no effort applied yet):
//   dv = -(c_q (q + h v) + delta v) [+ y0 u_ext],      out[a] = sum_n w_an dv_n
// Apply pass (efforts e known):
//   d = dv [+ y0 u],  v+ = v + d,  q+ = q + h (v + v+),  out[a] = sum_n w_an v+_n
// with u = sum_a w_an e_a. Each loop works in chunks of L modes with one partial sum per lane
// and port (L = 8 for one or two ports, 4 above, for register pressure), so compilers
// vectorize it without -ffast-math and the summation order is fixed: lane l accumulates the
// modes l, l + L, l + 2L, ... in order, and the lanes are combined pairwise,
// ((a0 + a1) + (a2 + a3)) + ((a4 + a5) + (a6 + a7)). A run of N modes that is not a whole
// number of chunks ends in a scalar tail that puts mode chunk_end + l on lane l, the lane a
// longer run would use, so a range padded with inert modes (every coefficient, weight and
// state zero: each adds an exact zero to its lane) gives the same sums.
//
// The kernels are free functions with restrict-qualified parameters: compilers honor restrict
// reliably only on function parameters, and without it the stores to dv, q and v block
// vectorization ("unsafe dependent memory operations").

#include <cstddef>

#include "pm/config.hpp"

namespace pm::kernels {

/// Accumulator lanes per port: eight for one or two ports, four above (register pressure).
template <int P>
constexpr int lanes_for() noexcept {
  return P <= 2 ? 8 : 4;
}

/// The lanes' partial sums combined pairwise in T, then widened to double.
template <class T, int L>
PM_ALWAYS_INLINE double reduce_lanes(const T (&acc)[L]) noexcept PM_NONBLOCKING {
  if constexpr (L == 8) {
    return static_cast<double>(((acc[0] + acc[1]) + (acc[2] + acc[3])) +
                               ((acc[4] + acc[5]) + (acc[6] + acc[7])));
  } else {
    return static_cast<double>((acc[0] + acc[1]) + (acc[2] + acc[3]));
  }
}

/// Free pass over N modes with P ports (P <= 4): writes dv and out[0..P). Without Tail, N
/// must be a multiple of the lane count (a range padded to whole chunks).
template <class T, int P, bool HasE, bool Tail = true>
PM_ALWAYS_INLINE void free_modes(std::size_t N, T* PM_RESTRICT dv, const T* PM_RESTRICT q,
                                 const T* PM_RESTRICT v, const T* PM_RESTRICT dk, const T* PM_RESTRICT cq,
                                 [[maybe_unused]] const T* PM_RESTRICT y0, const T* const* PM_RESTRICT wp,
                                 const T* PM_RESTRICT ep, T h,
                                 double* PM_RESTRICT out) noexcept PM_NONBLOCKING {
  constexpr int L = lanes_for<P>();
  const T* PM_RESTRICT w[P];
  T e[P];
  for (int a = 0; a < P; ++a) {
    w[a] = wp[a];
    e[a] = ep[a];
  }
  T acc[P][L] = {};
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    for (int l = 0; l < L; ++l) {
      const std::size_t k = i + static_cast<std::size_t>(l);
      T d = -(cq[k] * (q[k] + h * v[k]) + dk[k] * v[k]);
      if constexpr (HasE) {
        T u = T(0);
        for (int a = 0; a < P; ++a) u += w[a][k] * e[a];
        d += y0[k] * u;
      }
      dv[k] = d;
      for (int a = 0; a < P; ++a) acc[a][l] += w[a][k] * d;
    }
  }
  if constexpr (Tail) {
    for (int l = 0; i < N; ++i, ++l) {
      T d = -(cq[i] * (q[i] + h * v[i]) + dk[i] * v[i]);
      if constexpr (HasE) {
        T u = T(0);
        for (int a = 0; a < P; ++a) u += w[a][i] * e[a];
        d += y0[i] * u;
      }
      dv[i] = d;
      for (int a = 0; a < P; ++a) acc[a][l] += w[a][i] * d;
    }
  }
  for (int a = 0; a < P; ++a) out[a] = reduce_lanes<T, L>(acc[a]);
}

/// Apply pass over N modes with P ports (P <= 4): advances q and v, writes out[0..P) and
/// returns the dissipation sum diss_n vbar_n^2 (Audit only; 0 otherwise), accumulated in
/// double in mode order.
template <class T, int P, bool HasE, bool Audit>
PM_ALWAYS_INLINE double apply_modes(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v,
                                    const T* PM_RESTRICT dv, [[maybe_unused]] const T* PM_RESTRICT y0,
                                    [[maybe_unused]] const T* PM_RESTRICT dsp, const T* const* PM_RESTRICT wp,
                                    const T* PM_RESTRICT ep, T h,
                                    double* PM_RESTRICT out) noexcept PM_NONBLOCKING {
  constexpr int L = lanes_for<P>();
  const T* PM_RESTRICT w[P];
  T e[P];
  for (int a = 0; a < P; ++a) {
    w[a] = wp[a];
    e[a] = ep[a];
  }
  T acc[P][L] = {};
  double diss = 0.0;
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    for (int l = 0; l < L; ++l) {
      const std::size_t k = i + static_cast<std::size_t>(l);
      T d = dv[k];
      if constexpr (HasE) {
        T u = T(0);
        for (int a = 0; a < P; ++a) u += w[a][k] * e[a];
        d += y0[k] * u;
      }
      const T v0 = v[k];
      const T v1 = v0 + d;
      q[k] += h * (v0 + v1);
      v[k] = v1;
      for (int a = 0; a < P; ++a) acc[a][l] += w[a][k] * v1;
      if constexpr (Audit) {
        const double vb = 0.5 * (static_cast<double>(v0) + static_cast<double>(v1));
        diss += static_cast<double>(dsp[k]) * vb * vb;
      }
    }
  }
  for (int l = 0; i < N; ++i, ++l) {
    T d = dv[i];
    if constexpr (HasE) {
      T u = T(0);
      for (int a = 0; a < P; ++a) u += w[a][i] * e[a];
      d += y0[i] * u;
    }
    const T v0 = v[i];
    const T v1 = v0 + d;
    q[i] += h * (v0 + v1);
    v[i] = v1;
    for (int a = 0; a < P; ++a) acc[a][l] += w[a][i] * v1;
    if constexpr (Audit) {
      const double vb = 0.5 * (static_cast<double>(v0) + static_cast<double>(v1));
      diss += static_cast<double>(dsp[i]) * vb * vb;
    }
  }
  for (int a = 0; a < P; ++a) out[a] = reduce_lanes<T, L>(acc[a]);
  return diss;
}

/// The audited apply (apply_modes with Audit), kept out of line: every caller calls this one
/// function, so all run the same machine code. Its dissipation is a double sum
/// over the modes in order, which a compiler may vectorize differently in different callers
/// (llvm.fmuladd may stay fused in one and not in another); the per-mode and per-lane
/// arithmetic does not depend on the caller.
template <class T, int P, bool HasE>
PM_NOINLINE double apply_modes_audited(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v,
                                       const T* PM_RESTRICT dv, const T* PM_RESTRICT y0,
                                       const T* PM_RESTRICT dsp, const T* const* PM_RESTRICT wp,
                                       const T* PM_RESTRICT ep, T h,
                                       double* PM_RESTRICT out) noexcept PM_NONBLOCKING {
  return apply_modes<T, P, HasE, true>(N, q, v, dv, y0, dsp, wp, ep, h, out);
}

}  // namespace pm::kernels
