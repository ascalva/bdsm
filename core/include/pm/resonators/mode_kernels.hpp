#pragma once
// The fused per-mode kernels of ModalBank (up to four ports), shared with StringLayout's run
// kernels so that both run the same arithmetic. ADR-0001 sections 2.1 and 2.4.
//
// Free pass (no effort applied yet):
//   dv = -(c_q (q + h v) + delta v) [+ y0 u_ext],      out[a] = sum_n w_an dv_n
// Apply pass (efforts e known):
//   d = dv [+ y0 u],  v+ = v + d,  q+ = q + h (v + v+),  out[a] = sum_n w_an v+_n
// with u = sum_a w_an e_a. Each loop works in chunks of L modes with one partial sum per lane
// and port (L = 8 for one or two ports, 4 above, for register pressure), and the summation
// order is fixed: lane l accumulates the modes l, l + L, l + 2L, ... in order, and the lanes are
// combined pairwise, ((a0 + a1) + (a2 + a3)) + ((a4 + a5) + (a6 + a7)). A run of N modes that is
// not a whole number of chunks ends in a scalar tail that puts mode chunk_end + l on lane l, the
// lane a longer run would use, so a range padded with inert modes (every coefficient, weight and
// state zero: each adds an exact zero to its lane) gives the same sums. StringLayout relies on
// that. Only with finite efforts: an inert mode's weight times an infinite or NaN effort is NaN,
// so StringLayout runs a step with a non-finite effort on the unpadded range. And only with IEEE
// subnormals: under flush-to-zero a flushed lane sum can be a zero of either sign, and an inert
// mode's +0 turns a -0 into +0, so padded and unpadded sums agree up to the sign of zero.
//
// Written with the SIMD layer (pm/simd/simd.hpp, ADR-0003 6.2; written for double first, 6.2):
// a chunk's L lanes are J = L / W vectors of W lanes, W = simd::chunk_width<T, L>() (NEON:
// two doubles or four floats; AVX2: four doubles or eight floats; the scalar backend: one), so
// lane l of a chunk is lane l % W of vector l / W, and each vector holds the partial sums of its
// lanes. Every operation is the layer's lane-wise IEEE operation and the lanes are combined by
// simd::reduce_tree, the same tree, so the sums are those of the scalar loops these kernels
// replaced, bit for bit, on every backend and at every width (tests/cpp/test_simd.cpp checks
// every kernel against a frozen copy of the scalar kernels and against its own width-1
// instantiation), a NaN compared as a NaN (no source form pins a NaN's sign bit: simd.hpp's
// "Bits"), with one exception the source does not decide: the sign of a free increment
// that is exactly zero (a zero product and a zero addend of opposite signs, or an exact
// cancellation). -(c_q (q + h v) + delta v) leaves it to the compiler, which may compute
// fneg(fma(a, b, c)) as the negated multiply-add fma(-a, b, -c) (FNMADD): +0 where IEEE
// negation gives -0. Compilers do so in scalar code (clang at every optimization level, GCC from
// -O1), while the vector loops of these kernels, and those clang made of the scalar kernels, keep
// the IEEE negation; so a build's signs follow which loops it vectorizes. With clang at -O2 and -O3
// (Apple clang 21, the reference toolchain of every shipped binary and digest; LLVM clang 23 where
// the engine and test_simd call them, not in every caller) the scalar kernels were vectorized where
// these kernels use vectors, their tails folded as these kernels' are, and the two agree bit for
// bit; under GCC at -O1 and -O2 (the scalar kernels' four-lane loops stayed scalar), clang at -O1
// and -Os (the scalar kernels not vectorized where these kernels use vectors) and clang at -O0
// (these kernels' vectors are not folded), such a zero can change sign, its value unchanged
// (docs/PROGRESS.md, P5a, question 2). The scalar tail runs the same per-mode functions on the
// layer's one-lane reference type, its lanes taken from the vectors and summed by the same tree.
// The partial sums stay in registers: the kernels hold their chunk's vectors in arrays indexed by
// constants once the chunk loop is unrolled (PM_SIMD_UNROLL), which the generic scalar loops did
// not achieve in double (the precision study: x2.73 of float on the three-port kernel, partial sums
// in memory), and the padded fused step takes a chunk's vectors in passes (step_pass_vectors), so
// that it keeps them there inlined into StringLayout's runs too (but for one variant,
// docs/PROGRESS.md, P5a).
//
// Every multiply-add is the layer's fmadd, pm::fmadd's rule (pm/fp.hpp): fused where the target
// has fast FMA (arm64), a rounded product and a rounded sum where it does not (x86-64 without
// FMA), the same in every caller and on every compiler. The free increment is
// fmadd(c_q, fmadd(h, v, q), delta v), negated: the product c_q (q + h v) fused, delta v rounded
// first, as clang contracted it before.
//
// The kernels are free functions with restrict-qualified parameters: the stores to dv, q and v
// must not alias the coefficient columns the loads read.

#include <cstddef>

#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/simd/simd.hpp"

// Before a four-lane chunk's lane loop in scalar code written for the compiler's vectorizer (the
// sub-stepped idle pass, cluster_substep.hpp): keep it a loop. clang unrolls a four-trip lane loop
// fully before its loop vectorizer runs, and its SLP vectorizer rebuilt the unrolled chunk from
// two-lane pieces with lane shuffles (about twice the instructions per mode in StringLayout's
// three-port runs before they used the SIMD layer); kept a loop, each operation is one four-lane
// vector.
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

/// Lanes per vector of the P-port kernels in T on this build's backend.
template <class T, int P>
inline constexpr int kWidthFor = simd::chunk_width<T, lanes_for<P>()>();

/// The lanes' partial sums combined pairwise in T, then widened to double (scalar code's form;
/// the kernels below use simd::reduce_tree, the same tree).
template <class T, int L>
PM_ALWAYS_INLINE double reduce_lanes(const T (&acc)[L]) noexcept PM_NONBLOCKING {
  if constexpr (L == 8) {
    return static_cast<double>(((acc[0] + acc[1]) + (acc[2] + acc[3])) +
                               ((acc[4] + acc[5]) + (acc[6] + acc[7])));
  } else {
    return static_cast<double>((acc[0] + acc[1]) + (acc[2] + acc[3]));
  }
}

namespace detail {

/// The free increment of W modes: -(c_q (q + h v) + delta v).
template <class V>
PM_ALWAYS_INLINE V increment(V q, V v, V dk, V cq, V h) noexcept PM_NONBLOCKING {
  return simd::neg(simd::fmadd(cq, simd::fmadd(h, v, q), simd::mul(dk, v)));
}

/// sum_a w_a e_a from +0, in port order.
template <class V, int P>
PM_ALWAYS_INLINE V port_sum(const V (&w)[P], const V (&e)[P]) noexcept PM_NONBLOCKING {
  V u = V::zero();
  PM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) u = simd::fmadd(w[a], e[a], u);
  return u;
}

/// The dissipation sum diss_n vbar_n^2 over W modes, added to diss in mode order in double.
template <class V>
PM_ALWAYS_INLINE double dissipation(V v0, V v1, const typename V::value_type* PM_RESTRICT dsp,
                                    double diss) noexcept PM_NONBLOCKING {
  using T = V::value_type;
  T a[V::width];
  T b[V::width];
  simd::store(a, v0);
  simd::store(b, v1);
  for (int l = 0; l < V::width; ++l) {
    const double vb = 0.5 * (static_cast<double>(a[l]) + static_cast<double>(b[l]));
    diss = fmadd(static_cast<double>(dsp[l]) * vb, vb, diss);
  }
  return diss;
}

/// Each port's J vectors of partial sums, spilled to lanes in lane order (the scalar tail's form).
template <class T, int P, int L, class V, int J>
PM_ALWAYS_INLINE void spill(const V (&acc)[P][J], T (&lanes)[P][L]) noexcept PM_NONBLOCKING {
  static_assert(J * V::width == L, "a chunk's vectors hold its lanes");
  for (int a = 0; a < P; ++a)
    for (int j = 0; j < J; ++j) simd::store(&lanes[a][j * V::width], acc[a][j]);
}

/// lanes[l] = fmadd(w, d, lanes[l]) for the one-lane reference values of the scalar tail.
template <class T>
PM_ALWAYS_INLINE void accumulate(T& lane, simd::ref<T, 1> w, simd::ref<T, 1> d) noexcept PM_NONBLOCKING {
  lane = simd::fmadd(w, d, simd::ref<T, 1>{{lane}}).lane[0];
}

}  // namespace detail

/// The padded fused step's passes (step_modes without Tail) take at most this many vectors of a
/// chunk, and hold at most kStepPassSums partial-sum vectors.
inline constexpr int kStepPassVectors = 2;
inline constexpr int kStepPassSums = 8;

/// Vectors per pass of the padded fused step with P ports in T at width W: the largest power of
/// two up to the chunk's L / W vectors and kStepPassVectors whose 2 P partial sums each (this
/// step's flows and the next step's free sums) stay within kStepPassSums. The chunk's vectors are
/// taken in passes of this many, each pass over every chunk of the run (step_modes says why). On
/// NEON: double 2, 2 and 1 for one, two and three ports (of 4, 4 and 2), float one pass.
template <class T, int P, int W = kWidthFor<T, P>>
constexpr int step_pass_vectors() noexcept {
  int jp = lanes_for<P>() / W;
  while (jp > 1 && (jp > kStepPassVectors || 2 * P * jp > kStepPassSums)) jp /= 2;
  return jp;
}

/// Free pass over N modes with P ports (P <= 4): writes dv and out[0..P). Without Tail, N
/// must be a multiple of the lane count (a padded StringLayout segment). W: lanes per vector
/// (the backend's by default; 1 is the scalar reference, for the tests).
template <class T, int P, bool HasE, bool Tail = true, int W = kWidthFor<T, P>>
PM_ALWAYS_INLINE void free_modes(std::size_t N, T* PM_RESTRICT dv, const T* PM_RESTRICT q,
                                 const T* PM_RESTRICT v, const T* PM_RESTRICT dk, const T* PM_RESTRICT cq,
                                 [[maybe_unused]] const T* PM_RESTRICT y0, const T* const* PM_RESTRICT wp,
                                 [[maybe_unused]] const T* PM_RESTRICT ep, T h,
                                 double* PM_RESTRICT out) noexcept PM_NONBLOCKING {
  constexpr int L = lanes_for<P>();
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  const T* PM_RESTRICT w[P];
  V e[P];
  PM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    w[a] = wp[a];
    e[a] = V::broadcast(HasE ? ep[a] : T(0));
  }
  const V hv = V::broadcast(h);
  V acc[P][J];
  PM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    PM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) acc[a][j] = V::zero();
  }
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    PM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const std::size_t k = i + static_cast<std::size_t>(j * W);
      V wk[P];
      PM_SIMD_UNROLL
      for (int a = 0; a < P; ++a) wk[a] = V::load(w[a] + k);
      V d = detail::increment(V::load(q + k), V::load(v + k), V::load(dk + k), V::load(cq + k), hv);
      if constexpr (HasE) d = simd::fmadd(V::load(y0 + k), detail::port_sum(wk, e), d);
      simd::store(dv + k, d);
      PM_SIMD_UNROLL
      for (int a = 0; a < P; ++a) acc[a][j] = simd::fmadd(wk[a], d, acc[a][j]);
    }
  }
  if constexpr (Tail) {
    if (i < N) {
      using S = simd::ref<T, 1>;
      T lanes[P][L];
      detail::spill(acc, lanes);
      S es[P];
      for (int a = 0; a < P; ++a) es[a] = S::broadcast(HasE ? ep[a] : T(0));
      for (int l = 0; i < N; ++i, ++l) {
        S wk[P];
        for (int a = 0; a < P; ++a) wk[a] = S::load(w[a] + i);
        S d = detail::increment(S::load(q + i), S::load(v + i), S::load(dk + i), S::load(cq + i),
                                S::broadcast(h));
        if constexpr (HasE) d = simd::fmadd(S::load(y0 + i), detail::port_sum(wk, es), d);
        simd::store(dv + i, d);
        for (int a = 0; a < P; ++a) detail::accumulate(lanes[a][l], wk[a], d);
      }
      for (int a = 0; a < P; ++a) out[a] = static_cast<double>(simd::detail::tree<T, L>(lanes[a]));
      return;
    }
  }
  PM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) out[a] = static_cast<double>(simd::reduce_tree(acc[a]));
}

/// Apply pass over N modes with P ports (P <= 4): advances q and v, writes out[0..P) and
/// returns the dissipation sum diss_n vbar_n^2 (Audit only; 0 otherwise), accumulated in
/// double in mode order. Without Tail, N must be a multiple of the lane count. W as in
/// free_modes.
template <class T, int P, bool HasE, bool Audit, bool Tail = true, int W = kWidthFor<T, P>>
PM_ALWAYS_INLINE double apply_modes(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v,
                                    const T* PM_RESTRICT dv, [[maybe_unused]] const T* PM_RESTRICT y0,
                                    [[maybe_unused]] const T* PM_RESTRICT dsp, const T* const* PM_RESTRICT wp,
                                    [[maybe_unused]] const T* PM_RESTRICT ep, T h,
                                    double* PM_RESTRICT out) noexcept PM_NONBLOCKING {
  constexpr int L = lanes_for<P>();
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  const T* PM_RESTRICT w[P];
  V e[P];
  PM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    w[a] = wp[a];
    e[a] = V::broadcast(HasE ? ep[a] : T(0));
  }
  const V hv = V::broadcast(h);
  V acc[P][J];
  PM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    PM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) acc[a][j] = V::zero();
  }
  double diss = 0.0;
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    PM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const std::size_t k = i + static_cast<std::size_t>(j * W);
      V wk[P];
      PM_SIMD_UNROLL
      for (int a = 0; a < P; ++a) wk[a] = V::load(w[a] + k);
      V d = V::load(dv + k);
      if constexpr (HasE) d = simd::fmadd(V::load(y0 + k), detail::port_sum(wk, e), d);
      const V v0 = V::load(v + k);
      const V v1 = simd::add(v0, d);
      simd::store(q + k, simd::fmadd(hv, simd::add(v0, v1), V::load(q + k)));
      simd::store(v + k, v1);
      PM_SIMD_UNROLL
      for (int a = 0; a < P; ++a) acc[a][j] = simd::fmadd(wk[a], v1, acc[a][j]);
      if constexpr (Audit) diss = detail::dissipation(v0, v1, dsp + k, diss);
    }
  }
  if constexpr (Tail) {
    if (i < N) {
      using S = simd::ref<T, 1>;
      T lanes[P][L];
      detail::spill(acc, lanes);
      S es[P];
      for (int a = 0; a < P; ++a) es[a] = S::broadcast(HasE ? ep[a] : T(0));
      const S hs = S::broadcast(h);
      for (int l = 0; i < N; ++i, ++l) {
        S wk[P];
        for (int a = 0; a < P; ++a) wk[a] = S::load(w[a] + i);
        S d = S::load(dv + i);
        if constexpr (HasE) d = simd::fmadd(S::load(y0 + i), detail::port_sum(wk, es), d);
        const S v0 = S::load(v + i);
        const S v1 = simd::add(v0, d);
        simd::store(q + i, simd::fmadd(hs, simd::add(v0, v1), S::load(q + i)));
        simd::store(v + i, v1);
        for (int a = 0; a < P; ++a) detail::accumulate(lanes[a][l], wk[a], v1);
        if constexpr (Audit) diss = detail::dissipation(v0, v1, dsp + i, diss);
      }
      for (int a = 0; a < P; ++a) out[a] = static_cast<double>(simd::detail::tree<T, L>(lanes[a]));
      return diss;
    }
  }
  PM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) out[a] = static_cast<double>(simd::reduce_tree(acc[a]));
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
/// segment), and the scalar tail is not compiled. One to three ports: the fused pass reads each
/// mode once where the two passes read it twice. Four ports keep the two passes (no string has
/// four). W as in free_modes.
template <class T, int P, bool HasX, bool HasE, bool Tail = true, int W = kWidthFor<T, P>>
PM_ALWAYS_INLINE void step_modes(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v, const T* PM_RESTRICT dk,
                                 const T* PM_RESTRICT cq, [[maybe_unused]] const T* PM_RESTRICT y0,
                                 const T* const* PM_RESTRICT wp, [[maybe_unused]] const T* PM_RESTRICT xp,
                                 [[maybe_unused]] const T* PM_RESTRICT ep, T h, double* PM_RESTRICT out_end,
                                 double* PM_RESTRICT out_next) noexcept PM_NONBLOCKING {
  constexpr int L = lanes_for<P>();
  static_assert(P <= 3, "the fused pass serves one to three ports");
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  const T* PM_RESTRICT w[P];
  V x[P];
  V e[P];
  PM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    w[a] = wp[a];
    x[a] = V::broadcast(HasX ? xp[a] : T(0));
    e[a] = V::broadcast(HasE ? ep[a] : T(0));
  }
  const V hv = V::broadcast(h);
  // Passes. A padded run takes its chunks' vectors in passes of JP (step_pass_vectors), each pass
  // over every chunk: at most two vectors and eight partial-sum vectors at once. Inlined into
  // StringLayout's runs, larger chunks ran out of registers: in double on NEON the one-, two- and
  // three-port steps' 4, 4 and 2 vectors (8, 16 and 12 partial-sum vectors) spilled to the stack in
  // every effort-carrying variant, the variants of moving strings, which carry a beta effort. The
  // bounds are the measured ones (in float a two-port chunk's 2 vectors run best in one pass). A
  // lane's sum takes the same modes in the same order in whichever pass makes it, each mode is
  // updated once, and the tree over the L lanes is the tree over the passes' trees (the passes
  // hold whole subtrees, in order), so every bit is the one pass's. A run with the scalar tail (the
  // non-finite steps' own modes) makes one pass.
  constexpr int JP = Tail ? J : step_pass_vectors<T, P, W>();
  constexpr int NP = J / JP;
  T part_end[P][NP];
  T part_next[P][NP];
  std::size_t i = 0;
  PM_SIMD_UNROLL
  for (int pass = 0; pass < NP; ++pass) {
    V acc[P][JP];
    V nxt[P][JP];
    PM_SIMD_UNROLL
    for (int a = 0; a < P; ++a) {
      PM_SIMD_UNROLL
      for (int j = 0; j < JP; ++j) acc[a][j] = nxt[a][j] = V::zero();
    }
    for (i = 0; i + L <= N; i += L) {
      PM_SIMD_UNROLL
      for (int j = 0; j < JP; ++j) {
        const std::size_t k = i + static_cast<std::size_t>((pass * JP + j) * W);
        V wk[P];
        PM_SIMD_UNROLL
        for (int a = 0; a < P; ++a) wk[a] = V::load(w[a] + k);
        const V q0 = V::load(q + k);
        const V v0 = V::load(v + k);
        const V dkk = V::load(dk + k);
        const V cqq = V::load(cq + k);
        V d = detail::increment(q0, v0, dkk, cqq, hv);
        if constexpr (HasX || HasE) {
          const V y = V::load(y0 + k);
          if constexpr (HasX) d = simd::fmadd(y, detail::port_sum(wk, x), d);
          if constexpr (HasE) d = simd::fmadd(y, detail::port_sum(wk, e), d);
        }
        const V v1 = simd::add(v0, d);
        const V q1 = simd::fmadd(hv, simd::add(v0, v1), q0);
        simd::store(q + k, q1);
        simd::store(v + k, v1);
        PM_SIMD_UNROLL
        for (int a = 0; a < P; ++a) acc[a][j] = simd::fmadd(wk[a], v1, acc[a][j]);
        const V d1 = detail::increment(q1, v1, dkk, cqq, hv);
        PM_SIMD_UNROLL
        for (int a = 0; a < P; ++a) nxt[a][j] = simd::fmadd(wk[a], d1, nxt[a][j]);
      }
    }
    if constexpr (Tail) {
      static_assert(NP == 1, "a run with the scalar tail makes one pass");
      if (i < N) {
        using S = simd::ref<T, 1>;
        T lanes_end[P][L];
        T lanes_next[P][L];
        detail::spill(acc, lanes_end);
        detail::spill(nxt, lanes_next);
        S xs[P];
        S es[P];
        for (int a = 0; a < P; ++a) {
          xs[a] = S::broadcast(HasX ? xp[a] : T(0));
          es[a] = S::broadcast(HasE ? ep[a] : T(0));
        }
        const S hs = S::broadcast(h);
        for (int l = 0; i < N; ++i, ++l) {
          S wk[P];
          for (int a = 0; a < P; ++a) wk[a] = S::load(w[a] + i);
          const S q0 = S::load(q + i);
          const S v0 = S::load(v + i);
          const S dkk = S::load(dk + i);
          const S cqq = S::load(cq + i);
          S d = detail::increment(q0, v0, dkk, cqq, hs);
          if constexpr (HasX) d = simd::fmadd(S::load(y0 + i), detail::port_sum(wk, xs), d);
          if constexpr (HasE) d = simd::fmadd(S::load(y0 + i), detail::port_sum(wk, es), d);
          const S v1 = simd::add(v0, d);
          const S q1 = simd::fmadd(hs, simd::add(v0, v1), q0);
          simd::store(q + i, q1);
          simd::store(v + i, v1);
          for (int a = 0; a < P; ++a) detail::accumulate(lanes_end[a][l], wk[a], v1);
          const S d1 = detail::increment(q1, v1, dkk, cqq, hs);
          for (int a = 0; a < P; ++a) detail::accumulate(lanes_next[a][l], wk[a], d1);
        }
        for (int a = 0; a < P; ++a) {
          out_end[a] = static_cast<double>(simd::detail::tree<T, L>(lanes_end[a]));
          out_next[a] = static_cast<double>(simd::detail::tree<T, L>(lanes_next[a]));
        }
        return;
      }
    }
    PM_SIMD_UNROLL
    for (int a = 0; a < P; ++a) {
      part_end[a][pass] = simd::reduce_tree(acc[a]);
      part_next[a][pass] = simd::reduce_tree(nxt[a]);
    }
  }
  PM_SIMD_UNROLL
  for (int a = 0; a < P; ++a) {
    out_end[a] = static_cast<double>(simd::detail::tree<T, NP>(part_end[a]));
    out_next[a] = static_cast<double>(simd::detail::tree<T, NP>(part_next[a]));
  }
}

}  // namespace pm::kernels
