#pragma once
// The frozen scalar kernels of legacy_mode_kernels.hpp (core/include/bdsm/resonators/mode_kernels.hpp
// at aa0e92b, written for the compiler's vectorizer) with the free increment computed from the
// negated columns ndk = -delta and ncq = -c_q, fmadd(ncq, fmadd(h, v, q), ndk v), in place of
// -fmadd(cq, fmadd(h, v, q), dk v), in namespace bdsm::negated_kernels: the oracle whose bits
// tests/cpp/test_simd.cpp holds the layer's kernels to, signed zeros included, in every build (no
// result is negated, so no compiler can fold a negation and change the sign of a zero). Only the
// namespace, this comment, those two parameters' names and the increments' expressions differ from
// legacy_mode_kernels.hpp (every other line is that file's); do not edit it to follow the kernels.

#include <cstddef>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"

#ifndef BDSM_LANES_AS_LOOP
#if defined(__clang__)
#define BDSM_LANES_AS_LOOP _Pragma("clang loop unroll(disable)")
#else
#define BDSM_LANES_AS_LOOP
#endif
#endif

namespace bdsm::negated_kernels {

/// Accumulator lanes per port: eight for one or two ports, four above (register pressure).
template <int P>
constexpr int lanes_for() noexcept {
  return P <= 2 ? 8 : 4;
}

/// The lanes' partial sums combined pairwise in T, then widened to double.
template <class T, int L>
BDSM_ALWAYS_INLINE double reduce_lanes(const T (&acc)[L]) noexcept BDSM_NONBLOCKING {
  if constexpr (L == 8) {
    return static_cast<double>(((acc[0] + acc[1]) + (acc[2] + acc[3])) +
                               ((acc[4] + acc[5]) + (acc[6] + acc[7])));
  } else {
    return static_cast<double>((acc[0] + acc[1]) + (acc[2] + acc[3]));
  }
}

/// Free pass over N modes with P ports (P <= 4): writes dv and out[0..P). Without Tail, N
/// must be a multiple of the lane count (a padded StringLayout segment).
template <class T, int P, bool HasE, bool Tail = true>
BDSM_ALWAYS_INLINE void free_modes(std::size_t N, T* BDSM_RESTRICT dv, const T* BDSM_RESTRICT q,
                                   const T* BDSM_RESTRICT v, const T* BDSM_RESTRICT ndk,
                                   const T* BDSM_RESTRICT ncq, [[maybe_unused]] const T* BDSM_RESTRICT y0,
                                   const T* const* BDSM_RESTRICT wp, const T* BDSM_RESTRICT ep, T h,
                                   double* BDSM_RESTRICT out) noexcept BDSM_NONBLOCKING {
  constexpr int L = lanes_for<P>();
  const T* BDSM_RESTRICT w[P];
  T e[P];
  for (int a = 0; a < P; ++a) {
    w[a] = wp[a];
    e[a] = ep[a];
  }
  T acc[P][L] = {};
  std::size_t i = 0;
  if constexpr (L == 4) {
    for (; i + L <= N; i += L) {
      BDSM_LANES_AS_LOOP
      for (int l = 0; l < L; ++l) {
        const std::size_t k = i + static_cast<std::size_t>(l);
        T d = fmadd(ncq[k], fmadd(h, v[k], q[k]), ndk[k] * v[k]);
        if constexpr (HasE) {
          T u = T(0);
          for (int a = 0; a < P; ++a) u = fmadd(w[a][k], e[a], u);
          d = fmadd(y0[k], u, d);
        }
        dv[k] = d;
        for (int a = 0; a < P; ++a) acc[a][l] = fmadd(w[a][k], d, acc[a][l]);
      }
    }
  } else {
    for (; i + L <= N; i += L) {
      for (int l = 0; l < L; ++l) {
        const std::size_t k = i + static_cast<std::size_t>(l);
        T d = fmadd(ncq[k], fmadd(h, v[k], q[k]), ndk[k] * v[k]);
        if constexpr (HasE) {
          T u = T(0);
          for (int a = 0; a < P; ++a) u = fmadd(w[a][k], e[a], u);
          d = fmadd(y0[k], u, d);
        }
        dv[k] = d;
        for (int a = 0; a < P; ++a) acc[a][l] = fmadd(w[a][k], d, acc[a][l]);
      }
    }
  }
  if constexpr (Tail) {
    for (int l = 0; i < N; ++i, ++l) {
      T d = fmadd(ncq[i], fmadd(h, v[i], q[i]), ndk[i] * v[i]);
      if constexpr (HasE) {
        T u = T(0);
        for (int a = 0; a < P; ++a) u = fmadd(w[a][i], e[a], u);
        d = fmadd(y0[i], u, d);
      }
      dv[i] = d;
      for (int a = 0; a < P; ++a) acc[a][l] = fmadd(w[a][i], d, acc[a][l]);
    }
  }
  for (int a = 0; a < P; ++a) out[a] = reduce_lanes<T, L>(acc[a]);
}

/// Apply pass over N modes with P ports (P <= 4): advances q and v, writes out[0..P) and
/// returns the dissipation sum diss_n vbar_n^2 (Audit only; 0 otherwise), accumulated in
/// double in mode order. Without Tail, N must be a multiple of the lane count.
template <class T, int P, bool HasE, bool Audit, bool Tail = true>
BDSM_ALWAYS_INLINE double apply_modes(std::size_t N, T* BDSM_RESTRICT q, T* BDSM_RESTRICT v,
                                      const T* BDSM_RESTRICT dv, [[maybe_unused]] const T* BDSM_RESTRICT y0,
                                      [[maybe_unused]] const T* BDSM_RESTRICT dsp,
                                      const T* const* BDSM_RESTRICT wp, const T* BDSM_RESTRICT ep, T h,
                                      double* BDSM_RESTRICT out) noexcept BDSM_NONBLOCKING {
  constexpr int L = lanes_for<P>();
  const T* BDSM_RESTRICT w[P];
  T e[P];
  for (int a = 0; a < P; ++a) {
    w[a] = wp[a];
    e[a] = ep[a];
  }
  T acc[P][L] = {};
  double diss = 0.0;
  std::size_t i = 0;
  if constexpr (L == 4) {
    for (; i + L <= N; i += L) {
      BDSM_LANES_AS_LOOP
      for (int l = 0; l < L; ++l) {
        const std::size_t k = i + static_cast<std::size_t>(l);
        T d = dv[k];
        if constexpr (HasE) {
          T u = T(0);
          for (int a = 0; a < P; ++a) u = fmadd(w[a][k], e[a], u);
          d = fmadd(y0[k], u, d);
        }
        const T v0 = v[k];
        const T v1 = v0 + d;
        q[k] = fmadd(h, v0 + v1, q[k]);
        v[k] = v1;
        for (int a = 0; a < P; ++a) acc[a][l] = fmadd(w[a][k], v1, acc[a][l]);
        if constexpr (Audit) {
          const double vb = 0.5 * (static_cast<double>(v0) + static_cast<double>(v1));
          diss = fmadd(static_cast<double>(dsp[k]) * vb, vb, diss);
        }
      }
    }
  } else {
    for (; i + L <= N; i += L) {
      for (int l = 0; l < L; ++l) {
        const std::size_t k = i + static_cast<std::size_t>(l);
        T d = dv[k];
        if constexpr (HasE) {
          T u = T(0);
          for (int a = 0; a < P; ++a) u = fmadd(w[a][k], e[a], u);
          d = fmadd(y0[k], u, d);
        }
        const T v0 = v[k];
        const T v1 = v0 + d;
        q[k] = fmadd(h, v0 + v1, q[k]);
        v[k] = v1;
        for (int a = 0; a < P; ++a) acc[a][l] = fmadd(w[a][k], v1, acc[a][l]);
        if constexpr (Audit) {
          const double vb = 0.5 * (static_cast<double>(v0) + static_cast<double>(v1));
          diss = fmadd(static_cast<double>(dsp[k]) * vb, vb, diss);
        }
      }
    }
  }
  if constexpr (Tail) {
    for (int l = 0; i < N; ++i, ++l) {
      T d = dv[i];
      if constexpr (HasE) {
        T u = T(0);
        for (int a = 0; a < P; ++a) u = fmadd(w[a][i], e[a], u);
        d = fmadd(y0[i], u, d);
      }
      const T v0 = v[i];
      const T v1 = v0 + d;
      q[i] = fmadd(h, v0 + v1, q[i]);
      v[i] = v1;
      for (int a = 0; a < P; ++a) acc[a][l] = fmadd(w[a][i], v1, acc[a][l]);
      if constexpr (Audit) {
        const double vb = 0.5 * (static_cast<double>(v0) + static_cast<double>(v1));
        diss = fmadd(static_cast<double>(dsp[i]) * vb, vb, diss);
      }
    }
  }
  for (int a = 0; a < P; ++a) out[a] = reduce_lanes<T, L>(acc[a]);
  return diss;
}

/// The audited apply (apply_modes with Audit), kept out of line: ModalBank and StringLayout
/// call this one function, so they run the same machine code. Its dissipation is a double sum
/// over the modes in order. Written as a contracted a * b + c it was an llvm.fmuladd
/// reduction, which the loop vectorizer could split (unfused) in one caller and keep fused in
/// another; as bdsm::fmadd it rounds alike in any caller, and the one copy keeps that certain.
template <class T, int P, bool HasE>
BDSM_NOINLINE double apply_modes_audited(std::size_t N, T* BDSM_RESTRICT q, T* BDSM_RESTRICT v,
                                         const T* BDSM_RESTRICT dv, const T* BDSM_RESTRICT y0,
                                         const T* BDSM_RESTRICT dsp, const T* const* BDSM_RESTRICT wp,
                                         const T* BDSM_RESTRICT ep, T h,
                                         double* BDSM_RESTRICT out) noexcept BDSM_NONBLOCKING {
  return apply_modes<T, P, HasE, true>(N, q, v, dv, y0, dsp, wp, ep, h, out);
}

/// One fused pass for StringLayout's run kernels: this step's apply, then the next step's free
/// increment and its flow sums, so the next free pass has no mode work. Per mode it evaluates
/// the expressions of free_modes and apply_modes on the same values: the free increment is
/// recomputed from q and v (with this step's external efforts x when HasX) instead of loaded
/// from dv, which is the value free_modes stored; then the efforts e are applied as
/// apply_modes applies them. out_end[a] = sum w v+ (this step's flow_end) and out_next[a] =
/// sum w dv' with dv' = -(c_q (q+ + h v+) + delta v+), the free sums of the next step if it has
/// no external effort. Lanes and their order are free_modes' and apply_modes'. dv is not
/// written. Without Tail, N must be a multiple of the lane count L (a padded StringLayout
/// segment): the scalar tail is not compiled, and the partial sums can stay in registers.
/// One to three ports. Three (four lanes, six partial-sum vectors) had measured slower than the
/// two passes it replaces (the M2 key's three-port strings, 9.8 -> 13.2 us per 48 samples) while
/// clang unrolled its lanes (header comment); as a four-lane loop it reads each mode once where
/// the two passes read it twice. Four ports keep the two passes (no string has four).
template <class T, int P, bool HasX, bool HasE, bool Tail = true>
BDSM_ALWAYS_INLINE void step_modes(
    std::size_t N, T* BDSM_RESTRICT q, T* BDSM_RESTRICT v, const T* BDSM_RESTRICT ndk,
    const T* BDSM_RESTRICT ncq, [[maybe_unused]] const T* BDSM_RESTRICT y0, const T* const* BDSM_RESTRICT wp,
    [[maybe_unused]] const T* BDSM_RESTRICT xp, [[maybe_unused]] const T* BDSM_RESTRICT ep, T h,
    double* BDSM_RESTRICT out_end, double* BDSM_RESTRICT out_next) noexcept BDSM_NONBLOCKING {
  constexpr int L = lanes_for<P>();
  static_assert(P <= 3, "the fused pass serves one to three ports");
  const T* BDSM_RESTRICT w[P];
  T x[P];
  T e[P];
  for (int a = 0; a < P; ++a) {
    w[a] = wp[a];
    x[a] = HasX ? xp[a] : T(0);
    e[a] = HasE ? ep[a] : T(0);
  }
  T acc[P][L] = {};
  T nxt[P][L] = {};
  std::size_t i = 0;
  if constexpr (L == 4) {
    for (; i + L <= N; i += L) {
      BDSM_LANES_AS_LOOP
      for (int l = 0; l < L; ++l) {
        const std::size_t k = i + static_cast<std::size_t>(l);
        T d = fmadd(ncq[k], fmadd(h, v[k], q[k]), ndk[k] * v[k]);
        if constexpr (HasX) {
          T u = T(0);
          for (int a = 0; a < P; ++a) u = fmadd(w[a][k], x[a], u);
          d = fmadd(y0[k], u, d);
        }
        if constexpr (HasE) {
          T u = T(0);
          for (int a = 0; a < P; ++a) u = fmadd(w[a][k], e[a], u);
          d = fmadd(y0[k], u, d);
        }
        const T v0 = v[k];
        const T v1 = v0 + d;
        const T q1 = fmadd(h, v0 + v1, q[k]);
        q[k] = q1;
        v[k] = v1;
        for (int a = 0; a < P; ++a) acc[a][l] = fmadd(w[a][k], v1, acc[a][l]);
        const T d1 = fmadd(ncq[k], fmadd(h, v1, q1), ndk[k] * v1);
        for (int a = 0; a < P; ++a) nxt[a][l] = fmadd(w[a][k], d1, nxt[a][l]);
      }
    }
  } else {
    for (; i + L <= N; i += L) {
      for (int l = 0; l < L; ++l) {
        const std::size_t k = i + static_cast<std::size_t>(l);
        T d = fmadd(ncq[k], fmadd(h, v[k], q[k]), ndk[k] * v[k]);
        if constexpr (HasX) {
          T u = T(0);
          for (int a = 0; a < P; ++a) u = fmadd(w[a][k], x[a], u);
          d = fmadd(y0[k], u, d);
        }
        if constexpr (HasE) {
          T u = T(0);
          for (int a = 0; a < P; ++a) u = fmadd(w[a][k], e[a], u);
          d = fmadd(y0[k], u, d);
        }
        const T v0 = v[k];
        const T v1 = v0 + d;
        const T q1 = fmadd(h, v0 + v1, q[k]);
        q[k] = q1;
        v[k] = v1;
        for (int a = 0; a < P; ++a) acc[a][l] = fmadd(w[a][k], v1, acc[a][l]);
        const T d1 = fmadd(ncq[k], fmadd(h, v1, q1), ndk[k] * v1);
        for (int a = 0; a < P; ++a) nxt[a][l] = fmadd(w[a][k], d1, nxt[a][l]);
      }
    }
  }
  if constexpr (Tail) {
    for (int l = 0; i < N; ++i, ++l) {
      T d = fmadd(ncq[i], fmadd(h, v[i], q[i]), ndk[i] * v[i]);
      if constexpr (HasX) {
        T u = T(0);
        for (int a = 0; a < P; ++a) u = fmadd(w[a][i], x[a], u);
        d = fmadd(y0[i], u, d);
      }
      if constexpr (HasE) {
        T u = T(0);
        for (int a = 0; a < P; ++a) u = fmadd(w[a][i], e[a], u);
        d = fmadd(y0[i], u, d);
      }
      const T v0 = v[i];
      const T v1 = v0 + d;
      const T q1 = fmadd(h, v0 + v1, q[i]);
      q[i] = q1;
      v[i] = v1;
      for (int a = 0; a < P; ++a) acc[a][l] = fmadd(w[a][i], v1, acc[a][l]);
      const T d1 = fmadd(ncq[i], fmadd(h, v1, q1), ndk[i] * v1);
      for (int a = 0; a < P; ++a) nxt[a][l] = fmadd(w[a][i], d1, nxt[a][l]);
    }
  }
  for (int a = 0; a < P; ++a) {
    out_end[a] = reduce_lanes<T, L>(acc[a]);
    out_next[a] = reduce_lanes<T, L>(nxt[a]);
  }
}

}  // namespace bdsm::negated_kernels
