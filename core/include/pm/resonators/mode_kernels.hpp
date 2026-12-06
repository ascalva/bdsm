#pragma once
// The fused per-mode kernels of ModalBank (up to four ports), shared with StringLayout's run
// kernels so that both run the same arithmetic. ADR-0001 sections 2.1 and 2.4.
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
// state zero: each adds an exact zero to its lane) gives the same sums. StringLayout relies on
// that. Only with finite efforts: an inert mode's weight times an infinite or NaN effort is
// NaN, so StringLayout runs a step with a non-finite effort on the unpadded range. And only
// with IEEE subnormals: under flush-to-zero the scalar tail and a vector chunk can give a
// flushed result zeros of opposite sign, so the sums agree up to the sign of zero.
//
// Every multiply-add is written as pm::fmadd (pm/fp.hpp), so the source decides its rounding:
// fused where the target has fast FMA (arm64), a rounded product and a rounded sum where it
// does not (x86-64 without FMA, MSVC), the same in every caller and on every compiler. The free
// increment is fmadd(c_q, fmadd(h, v, q), delta v), negated: the product c_q (q + h v) fused,
// delta v rounded first, as clang contracted it before.
//
// The kernels are free functions with restrict-qualified parameters: compilers honor restrict
// reliably only on function parameters, and without it the stores to dv, q and v block
// vectorization ("unsafe dependent memory operations").
//
// Four-lane chunks (three or four ports) keep their lane loop a loop under clang
// (PM_LANES_AS_LOOP). clang unrolls a four-trip lane loop fully before its loop vectorizer runs,
// and its SLP vectorizer rebuilt the unrolled chunk from two-lane pieces with lane shuffles:
// about twice the instructions per mode in StringLayout's three-port runs, which is why the fused
// pass had measured slower than two passes there. Kept a loop, each operation is one four-lane
// vector. Eight lanes clang vectorizes well as they are (two vectors per operation), and the
// hint would make it keep their partial sums in memory, so the eight-lane loops are left alone:
// each kernel holds its chunk loop twice, identical but for the hint. The code was measured in
// place: moving a mode's work into a helper function or a lambda changed what clang made of the
// eight-lane loops (scalar or two-lane code), so the arithmetic stays written in the loops.
// Unrolling and vectorizing change no rounding: the source decides each one.

#include <cstddef>

#include "pm/config.hpp"
#include "pm/fp.hpp"

// Before a four-lane chunk's lane loop: keep it a loop (header comment).
#if defined(__clang__)
#define PM_LANES_AS_LOOP _Pragma("clang loop unroll(disable)")
#else
#define PM_LANES_AS_LOOP
#endif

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
/// must be a multiple of the lane count (a padded StringLayout segment).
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
  if constexpr (L == 4) {
    for (; i + L <= N; i += L) {
      PM_LANES_AS_LOOP
      for (int l = 0; l < L; ++l) {
        const std::size_t k = i + static_cast<std::size_t>(l);
        T d = -fmadd(cq[k], fmadd(h, v[k], q[k]), dk[k] * v[k]);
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
        T d = -fmadd(cq[k], fmadd(h, v[k], q[k]), dk[k] * v[k]);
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
      T d = -fmadd(cq[i], fmadd(h, v[i], q[i]), dk[i] * v[i]);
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
  if constexpr (L == 4) {
    for (; i + L <= N; i += L) {
      PM_LANES_AS_LOOP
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
/// another; as pm::fmadd it rounds alike in any caller, and the one copy keeps that certain.
template <class T, int P, bool HasE>
PM_NOINLINE double apply_modes_audited(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v,
                                       const T* PM_RESTRICT dv, const T* PM_RESTRICT y0,
                                       const T* PM_RESTRICT dsp, const T* const* PM_RESTRICT wp,
                                       const T* PM_RESTRICT ep, T h,
                                       double* PM_RESTRICT out) noexcept PM_NONBLOCKING {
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
PM_ALWAYS_INLINE void step_modes(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v, const T* PM_RESTRICT dk,
                                 const T* PM_RESTRICT cq, [[maybe_unused]] const T* PM_RESTRICT y0,
                                 const T* const* PM_RESTRICT wp, [[maybe_unused]] const T* PM_RESTRICT xp,
                                 [[maybe_unused]] const T* PM_RESTRICT ep, T h, double* PM_RESTRICT out_end,
                                 double* PM_RESTRICT out_next) noexcept PM_NONBLOCKING {
  constexpr int L = lanes_for<P>();
  static_assert(P <= 3, "the fused pass serves one to three ports");
  const T* PM_RESTRICT w[P];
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
      PM_LANES_AS_LOOP
      for (int l = 0; l < L; ++l) {
        const std::size_t k = i + static_cast<std::size_t>(l);
        T d = -fmadd(cq[k], fmadd(h, v[k], q[k]), dk[k] * v[k]);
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
        const T d1 = -fmadd(cq[k], fmadd(h, v1, q1), dk[k] * v1);
        for (int a = 0; a < P; ++a) nxt[a][l] = fmadd(w[a][k], d1, nxt[a][l]);
      }
    }
  } else {
    for (; i + L <= N; i += L) {
      for (int l = 0; l < L; ++l) {
        const std::size_t k = i + static_cast<std::size_t>(l);
        T d = -fmadd(cq[k], fmadd(h, v[k], q[k]), dk[k] * v[k]);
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
        const T d1 = -fmadd(cq[k], fmadd(h, v1, q1), dk[k] * v1);
        for (int a = 0; a < P; ++a) nxt[a][l] = fmadd(w[a][k], d1, nxt[a][l]);
      }
    }
  }
  if constexpr (Tail) {
    for (int l = 0; i < N; ++i, ++l) {
      T d = -fmadd(cq[i], fmadd(h, v[i], q[i]), dk[i] * v[i]);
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
      const T d1 = -fmadd(cq[i], fmadd(h, v1, q1), dk[i] * v1);
      for (int a = 0; a < P; ++a) nxt[a][l] = fmadd(w[a][i], d1, nxt[a][l]);
    }
  }
  for (int a = 0; a < P; ++a) {
    out_end[a] = reduce_lanes<T, L>(acc[a]);
    out_next[a] = reduce_lanes<T, L>(nxt[a]);
  }
}

}  // namespace pm::kernels
