#pragma once
// The fused per-mode kernels of ModalBank (up to four ports), shared with StringLayout's run
// kernels so that both run the same arithmetic. ADR-0001 sections 2.1 and 2.4. At the end, the
// dot blocks of ModalBank's generic path (more than four ports: a board), dot_block.
//
// Free pass (no effort applied yet):
//   dv = (-c_q) (q + h v) + (-delta) v [+ y0 u_ext],   out[a] = sum_n w_an dv_n
// Apply pass (efforts e known):
//   d = dv [+ y0 u],  v+ = v + d,  q+ = q + h (v + v+),  out[a] = sum_n w_an v+_n
// with u = sum_a w_an e_a. The kernels read the decay coefficients negated: the columns ncq = -c_q
// and ndk = -delta (ModalBank stores them so, "Signs" below). Each loop works in chunks of L modes
// with one partial sum per lane and port (L = 8 for one or two ports, 4 above, for register
// pressure), and the summation order is fixed: lane l accumulates the modes l, l + L, l + 2L, ...
// in order, and the lanes are combined pairwise, ((a0 + a1) + (a2 + a3)) + ((a4 + a5) + (a6 + a7)).
// A run of N modes that is not a whole number of chunks ends in a scalar tail that puts mode
// chunk_end + l on lane l, the lane a longer run would use, so a range padded with inert modes
// (every coefficient, weight and state zero: each adds an exact zero to its lane) gives the same
// sums. StringLayout relies on that. Only with finite efforts: an inert mode's weight times an
// infinite or NaN effort is NaN, so StringLayout runs a step with a non-finite effort on the
// unpadded range. And only up to the sign of zero, with IEEE subnormals or under flush-to-zero: a
// lane sum can be -0 (a fused multiply-add's negative result of at most half the smallest
// subnormal, or a result flushed under flush-to-zero), and an inert mode's product of +0 turns it
// into +0 ("Padding" below), so padded and unpadded sums agree up to the sign of zero wherever a
// lane sum is -0.
//
// Written with the SIMD layer (pm/simd/simd.hpp, ADR-0003 6.2; written for double first, 6.2):
// a chunk's L lanes are J = L / W vectors of W lanes, W = simd::chunk_width<T, L>() (NEON:
// two doubles or four floats; AVX2: four doubles or eight floats; the scalar backend: one), so
// lane l of a chunk is lane l % W of vector l / W, and each vector holds the partial sums of its
// lanes. Every operation is the layer's lane-wise IEEE operation and the lanes are combined by
// simd::reduce_tree, the same tree, so the sums are those of the scalar loops these kernels
// replaced, on every backend and at every width, every value bit for bit and a NaN compared as a
// NaN (no source form pins a NaN's sign bit: simd.hpp's "Bits"), and bit for bit, signed zeros
// included, as a frozen copy of those kernels with the negated columns computes them
// (tests/cpp/test_simd.cpp checks every kernel against both copies and against its own width-1
// instantiation, in every build). The scalar tail runs the same per-mode functions on the layer's
// one-lane reference type, its lanes taken from the vectors and summed by the same tree.
//
// Signs. The free increment is fmadd(ncq, q + h v, ndk v), with no negation of a result left for
// a compiler to fold, so the sign of an increment that is exactly zero (a zero product and a zero
// addend of opposite signs, or an exact cancellation) is the source's in every build and every
// loop. Written as -(c_q (q + h v) + delta v), as the scalar kernels and P5a's had it, that sign
// was the compiler's: it may compute fneg(fma(a, b, c)) as the negated multiply-add
// fma(-a, b, -c) (FNMADD), +0 where IEEE negation gives -0, and compilers did so in scalar code
// (clang at every optimization level, GCC from -O1) while the vector loops kept the IEEE negation,
// so a build's zero signs followed which loops it vectorized (docs/PROGRESS.md, P5a's first
// finding). Negating an operand is exact, so fmadd(ncq, x, ndk v) is that negated multiply-add
// bit for bit: every value as before, and such a zero is +0 in every build, where the vector loops
// had stored -0 (a Level-1 change of signed zeros: docs/PROGRESS.md, P5b, "Candidate for your
// approval"). The negated columns of an inert or unset mode hold -0, the negation of its zero
// coefficients, so while its state is zero (q = v = +0) its increment stays -0
// (fmadd(-0, +0, -0 x +0)), as before; so does a designed mode at rest, whose terms are both -0
// (tests/cpp/test_simd.cpp pins these zeros and the +0).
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
// fmadd(ncq, fmadd(h, v, q), ndk v): the product (-c_q) (q + h v) fused, (-delta) v rounded first,
// the negation of the form clang contracted before, c_q (q + h v) + delta v.
//
// The kernels are free functions with restrict-qualified parameters: the stores to dv, q and v
// must not alias the coefficient columns the loads read.
//
// Addressing (ADR-0003 6.3). The kernels take each column's base pointer and an addressing
// policy for q, v, ndk, ncq, y0 and the weights: Contig (the default), mode n at p[n], an arena
// bank's columns; Blocked<S>, StringLayout's block layout, where each chunk of kBlockModes = 4
// modes of every such column lies in one block of S elements, mode n at p[(n / 4) S + n % 4] (S
// known at compile time in its runs, given at run time, Blocked<>{S}, on a layout string's own
// bank): a three- or four-port chunk is one block, a one- or two-port chunk of eight modes two.
// dv and the dissipation coefficients are contiguous columns in every caller (the layout keeps
// them out of the blocks). Only the loads and stores change: no vector crosses a block (on
// blocked columns a vector holds at most a block's four lanes: AVX2's eight floats of a one- or
// two-port chunk take two vectors of four, width_at), so the vectors hold the same modes on the
// same lanes, every lane makes the same operations in the same order, and the lanes are combined
// by the same tree. The scalar tail takes the same modes: a three- or four-port tail lies in one
// block, contiguous in each column, and runs the contiguous tail's loop on base pointers moved to
// it; a one- or two-port tail of up to seven modes can span two blocks and takes each mode's
// offset. So a kernel on blocked columns gives a contiguous one's bits (tests/cpp/test_simd.cpp
// checks it on every backend, a zero's sign included: no sign depends on which tail modes the
// compiler vectorizes, "Signs").
//
// Padding (ADR-0003 6.3). StringLayout pads a segment with inert slots to its kernels' chunk, 4
// slots for three or four ports and 8 for one or two, and its runs' sums are those of the segment
// so padded. An inert slot adds an exact zero to every lane of each sum: +0 x +0 to the end flows
// (its velocity stays +0) and to the free sums with an effort (its increment is then +0), +0 x -0
// to the free sums without one and to the next step's free sums (its increment is -0: its negated
// columns hold -0, "Signs" above). A -0 product changes no lane; a +0 product turns a lane of -0
// into +0, and lanes of -0 occur: a product that underflows (IEEE) or is flushed (flush-to-zero)
// keeps its sign. So the sums of the same modes padded to four and to eight slots agree in every
// value, and can differ in the sign of a zero (P5b had kept eight-slot padding's signs for three-
// and four-port segments stored four slots short of them, adding that chunk's +0 to the lanes: a
// Level-1 change of signed zeros to drop, docs/PROGRESS.md, P5b, "Candidate for your approval").

#include <cstddef>

#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/resonators/mode_column.hpp"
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

/// Modes per block of blocked columns (Blocked): four, the three- and four-port kernels' chunk; a
/// one- or two-port chunk of eight modes is two blocks.
inline constexpr std::size_t kBlockModes = 4;

/// Contiguous columns: mode n at p[n] (the kernels' default addressing).
struct Contig {
  static constexpr bool kContiguous = true;
};

/// Columns stored in blocks of kBlockModes modes each: mode n at p[(n / 4) stride + n % 4]. S > 0
/// is the stride, known at compile time (StringLayout's runs); Blocked<>{s} takes it at run time (a
/// layout string's own bank). The stride is at least kBlockModes.
template <std::size_t S = 0>
struct Blocked {
  static constexpr bool kContiguous = false;
  std::size_t s = S;
  [[nodiscard]] constexpr std::size_t stride() const noexcept {
    if constexpr (S > 0)
      return S;
    else
      return s;
  }
};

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

/// Lanes per vector of a kernel whose vectors hold at most Wmax lanes, with addressing A: Wmax on
/// contiguous columns, at most a block's kBlockModes on blocked ones, so that no vector crosses a
/// block (Addressing above).
template <class A, int Wmax>
constexpr int width_at() noexcept {
  return A::kContiguous || Wmax <= static_cast<int>(kBlockModes) ? Wmax : static_cast<int>(kBlockModes);
}

/// The offset of vector j (W lanes) of the chunk of L modes that starts at mode i (a multiple of
/// L) in a column addressed by a: its first mode, i + j W (on blocked columns in the block of four
/// that holds it, W at most four).
template <int L, int W, class A>
PM_ALWAYS_INLINE std::size_t vector_at(const A& a, std::size_t i, int j) noexcept PM_NONBLOCKING {
  const auto o = static_cast<std::size_t>(j * W);
  if constexpr (A::kContiguous)
    return i + o;
  else
    return (i + o) / kBlockModes * a.stride() + o % kBlockModes;
}

/// For the scalar tail from mode i (a multiple of L) where its modes lie in one block (contiguous
/// columns, or a chunk of one block: L == kBlockModes): the shift that moves a column's base pointer
/// so that mode k of the tail is at base + shift + k, as in a contiguous column (0 there).
template <int L, class A>
PM_ALWAYS_INLINE std::size_t tail_shift(const A& a, std::size_t i) noexcept PM_NONBLOCKING {
  if constexpr (A::kContiguous || static_cast<std::size_t>(L) != kBlockModes)
    return 0;
  else
    return i / kBlockModes * a.stride() - i;
}

/// The offset of mode k of the scalar tail, from tail_shift's sh: sh + k where the tail lies in
/// one block (or on contiguous columns); a one- or two-port tail on blocks, which can span two,
/// mode by mode.
template <int L, class A>
PM_ALWAYS_INLINE std::size_t tail_at(const A& a, std::size_t sh, std::size_t k) noexcept PM_NONBLOCKING {
  if constexpr (A::kContiguous || static_cast<std::size_t>(L) == kBlockModes)
    return sh + k;
  else
    return k / kBlockModes * a.stride() + k % kBlockModes;
}

/// The free increment of W modes from the negated columns ncq = -c_q and ndk = -delta:
/// (-c_q) (q + h v) + (-delta) v, no result negated ("Signs" above).
template <class V>
PM_ALWAYS_INLINE V increment(V q, V v, V ndk, V ncq, V h) noexcept PM_NONBLOCKING {
  return simd::fmadd(ncq, simd::fmadd(h, v, q), simd::mul(ndk, v));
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
/// chunk, and hold at most kStepPassSums partial-sum vectors; in double, their partial sums and
/// effort broadcasts together at most kStepPassLiveDouble vectors.
inline constexpr int kStepPassVectors = 2;
inline constexpr int kStepPassSums = 8;
inline constexpr int kStepPassLiveDouble = 10;

/// Vectors per pass of the padded fused step with P ports in T at width W, with external efforts
/// (HasX) and efforts (HasE) or not: the largest power of two up to the chunk's L / W vectors and
/// kStepPassVectors whose 2 P partial sums each (this step's flows and the next step's free sums)
/// stay within kStepPassSums, and, in double, whose partial sums and P effort broadcasts per effort
/// kind stay within kStepPassLiveDouble. The chunk's vectors are taken in passes of this many, each
/// pass over every chunk of the run (step_modes says why). On NEON: double 2, 2 and 1 for one, two
/// and three ports (of 4, 4 and 2), but 1 for the two-port step with both effort kinds; float one
/// pass. That step's two vectors per pass had spilled a partial sum to the stack in every chunk,
/// inlined into StringLayout's runs (Apple clang 21 before the block layout, LLVM clang 23 with
/// it: docs/PROGRESS.md, P5a's question 8).
template <class T, int P, bool HasX = false, bool HasE = false, int W = kWidthFor<T, P>>
constexpr int step_pass_vectors() noexcept {
  int jp = lanes_for<P>() / W;
  while (jp > 1 && (jp > kStepPassVectors || 2 * P * jp > kStepPassSums)) jp /= 2;
  const int broadcasts = P * ((HasX ? 1 : 0) + (HasE ? 1 : 0));
  while (sizeof(T) == 8 && jp > 1 && 2 * P * jp + broadcasts > kStepPassLiveDouble) jp /= 2;
  return jp;
}

/// Free pass over N modes with P ports (P <= 4): writes dv and out[0..P). Without Tail, N
/// must be a multiple of the lane count (a padded StringLayout segment). Wmax: lanes per vector
/// (the backend's by default; 1 is the scalar reference, for the tests; at most four on blocked
/// columns, width_at). addr: the addressing of
/// q, v, ndk, ncq, y0 and the weights (dv is contiguous). ndk and ncq: the negated columns, -delta
/// and -c_q.
template <class T, int P, bool HasE, bool Tail = true, int Wmax = kWidthFor<T, P>, class A = Contig>
PM_ALWAYS_INLINE void free_modes(std::size_t N, T* PM_RESTRICT dv, const T* PM_RESTRICT q,
                                 const T* PM_RESTRICT v, const T* PM_RESTRICT ndk, const T* PM_RESTRICT ncq,
                                 [[maybe_unused]] const T* PM_RESTRICT y0, const T* const* PM_RESTRICT wp,
                                 [[maybe_unused]] const T* PM_RESTRICT ep, T h, double* PM_RESTRICT out,
                                 [[maybe_unused]] A addr = A{}) noexcept PM_NONBLOCKING {
  constexpr int L = lanes_for<P>();
  constexpr int W = detail::width_at<A, Wmax>();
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
      const std::size_t m = detail::vector_at<L, W>(addr, i, j);
      V wk[P];
      PM_SIMD_UNROLL
      for (int a = 0; a < P; ++a) wk[a] = V::load(w[a] + m);
      V d = detail::increment(V::load(q + m), V::load(v + m), V::load(ndk + m), V::load(ncq + m), hv);
      if constexpr (HasE) d = simd::fmadd(V::load(y0 + m), detail::port_sum(wk, e), d);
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
      const std::size_t sh = detail::tail_shift<L>(addr, i);
      for (int l = 0; i < N; ++i, ++l) {
        const std::size_t o = detail::tail_at<L>(addr, sh, i);
        S wk[P];
        for (int a = 0; a < P; ++a) wk[a] = S::load(w[a] + o);
        S d = detail::increment(S::load(q + o), S::load(v + o), S::load(ndk + o), S::load(ncq + o),
                                S::broadcast(h));
        if constexpr (HasE) d = simd::fmadd(S::load(y0 + o), detail::port_sum(wk, es), d);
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
/// double in mode order. Without Tail, N must be a multiple of the lane count. Wmax and addr as in
/// free_modes (dv and dsp are contiguous).
template <class T, int P, bool HasE, bool Audit, bool Tail = true, int Wmax = kWidthFor<T, P>,
          class A = Contig>
PM_ALWAYS_INLINE double apply_modes(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v,
                                    const T* PM_RESTRICT dv, [[maybe_unused]] const T* PM_RESTRICT y0,
                                    [[maybe_unused]] const T* PM_RESTRICT dsp, const T* const* PM_RESTRICT wp,
                                    [[maybe_unused]] const T* PM_RESTRICT ep, T h, double* PM_RESTRICT out,
                                    [[maybe_unused]] A addr = A{}) noexcept PM_NONBLOCKING {
  constexpr int L = lanes_for<P>();
  constexpr int W = detail::width_at<A, Wmax>();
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
      const std::size_t m = detail::vector_at<L, W>(addr, i, j);
      V wk[P];
      PM_SIMD_UNROLL
      for (int a = 0; a < P; ++a) wk[a] = V::load(w[a] + m);
      V d = V::load(dv + k);
      if constexpr (HasE) d = simd::fmadd(V::load(y0 + m), detail::port_sum(wk, e), d);
      const V v0 = V::load(v + m);
      const V v1 = simd::add(v0, d);
      simd::store(q + m, simd::fmadd(hv, simd::add(v0, v1), V::load(q + m)));
      simd::store(v + m, v1);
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
      const std::size_t sh = detail::tail_shift<L>(addr, i);
      for (int l = 0; i < N; ++i, ++l) {
        const std::size_t o = detail::tail_at<L>(addr, sh, i);
        S wk[P];
        for (int a = 0; a < P; ++a) wk[a] = S::load(w[a] + o);
        S d = S::load(dv + i);
        if constexpr (HasE) d = simd::fmadd(S::load(y0 + o), detail::port_sum(wk, es), d);
        const S v0 = S::load(v + o);
        const S v1 = simd::add(v0, d);
        simd::store(q + o, simd::fmadd(hs, simd::add(v0, v1), S::load(q + o)));
        simd::store(v + o, v1);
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
/// On blocked columns (addr: a layout string, whose bank and runs both call this one copy) it is
/// the same arithmetic on the same lanes, so it gives the contiguous copy's bits.
template <class T, int P, bool HasE, class A = Contig>
PM_NOINLINE double apply_modes_audited(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v,
                                       const T* PM_RESTRICT dv, const T* PM_RESTRICT y0,
                                       const T* PM_RESTRICT dsp, const T* const* PM_RESTRICT wp,
                                       const T* PM_RESTRICT ep, T h, double* PM_RESTRICT out,
                                       A addr = A{}) noexcept PM_NONBLOCKING {
  return apply_modes<T, P, HasE, true, true, kWidthFor<T, P>, A>(N, q, v, dv, y0, dsp, wp, ep, h, out, addr);
}

/// One fused pass for StringLayout's run kernels: this step's apply, then the next step's free
/// increment and its flow sums, so the next free pass has no mode work. Per mode it evaluates
/// the expressions of free_modes and apply_modes on the same values: the free increment is
/// recomputed from q and v (with this step's external efforts x when HasX) instead of loaded
/// from dv, which is the value free_modes stored; then the efforts e are applied as
/// apply_modes applies them. out_end[a] = sum w v+ (this step's flow_end) and out_next[a] =
/// sum w dv' with dv' = (-c_q) (q+ + h v+) + (-delta) v+, the free sums of the next step if it has
/// no external effort. Lanes and their order are free_modes' and apply_modes'. dv is not
/// written. Without Tail, N must be a multiple of the lane count L (a padded StringLayout
/// segment), and the scalar tail is not compiled. One to three ports: the fused pass reads each
/// mode once where the two passes read it twice. Four ports keep the two passes (no string has
/// four). Wmax and addr as in free_modes.
template <class T, int P, bool HasX, bool HasE, bool Tail = true, int Wmax = kWidthFor<T, P>,
          class A = Contig>
PM_ALWAYS_INLINE void step_modes(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v, const T* PM_RESTRICT ndk,
                                 const T* PM_RESTRICT ncq, [[maybe_unused]] const T* PM_RESTRICT y0,
                                 const T* const* PM_RESTRICT wp, [[maybe_unused]] const T* PM_RESTRICT xp,
                                 [[maybe_unused]] const T* PM_RESTRICT ep, T h, double* PM_RESTRICT out_end,
                                 double* PM_RESTRICT out_next,
                                 [[maybe_unused]] A addr = A{}) noexcept PM_NONBLOCKING {
  constexpr int L = lanes_for<P>();
  constexpr int W = detail::width_at<A, Wmax>();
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
  // every effort-carrying variant, the variants of moving strings, which carry a beta effort; the
  // two-port step with both effort kinds (strings in hammer contact) holds four effort broadcasts
  // more and takes one vector per pass in double. The bounds are the measured ones (in float a
  // two-port chunk's 2 vectors run best in one pass). A
  // lane's sum takes the same modes in the same order in whichever pass makes it, each mode is
  // updated once, and the tree over the L lanes is the tree over the passes' trees (the passes
  // hold whole subtrees, in order), so every bit is the one pass's. A run with the scalar tail (the
  // non-finite steps' own modes) makes one pass.
  constexpr int JP = Tail ? J : step_pass_vectors<T, P, HasX, HasE, W>();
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
        const std::size_t k = detail::vector_at<L, W>(addr, i, pass * JP + j);
        V wk[P];
        PM_SIMD_UNROLL
        for (int a = 0; a < P; ++a) wk[a] = V::load(w[a] + k);
        const V q0 = V::load(q + k);
        const V v0 = V::load(v + k);
        const V ndkk = V::load(ndk + k);
        const V ncqk = V::load(ncq + k);
        V d = detail::increment(q0, v0, ndkk, ncqk, hv);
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
        const V d1 = detail::increment(q1, v1, ndkk, ncqk, hv);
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
        const std::size_t sh = detail::tail_shift<L>(addr, i);
        for (int l = 0; i < N; ++i, ++l) {
          const std::size_t o = detail::tail_at<L>(addr, sh, i);
          S wk[P];
          for (int a = 0; a < P; ++a) wk[a] = S::load(w[a] + o);
          const S q0 = S::load(q + o);
          const S v0 = S::load(v + o);
          const S ndkk = S::load(ndk + o);
          const S ncqk = S::load(ncq + o);
          S d = detail::increment(q0, v0, ndkk, ncqk, hs);
          if constexpr (HasX) d = simd::fmadd(S::load(y0 + o), detail::port_sum(wk, xs), d);
          if constexpr (HasE) d = simd::fmadd(S::load(y0 + o), detail::port_sum(wk, es), d);
          const S v1 = simd::add(v0, d);
          const S q1 = simd::fmadd(hs, simd::add(v0, v1), q0);
          simd::store(q + o, q1);
          simd::store(v + o, v1);
          for (int a = 0; a < P; ++a) detail::accumulate(lanes_end[a][l], wk[a], v1);
          const S d1 = detail::increment(q1, v1, ndkk, ncqk, hs);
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

/// Lanes per port of the dot blocks (dot_block): four, as ModalBank's generic path has summed them.
inline constexpr int kDotLanes = 4;
/// Ports per dot block in ModalBank's generic path (ADR-0003 6.3: eight, from four).
inline constexpr int kDotBlockPorts = 8;

/// The flow sums of B ports over N modes, for ModalBank's generic path (more than four ports: a
/// board): out[b] = sum_n w_b[n] x[n] (x the free increments dv or the velocities v+), on contiguous
/// columns. Each port's sum is its own, whatever the ports beside it: four lanes (kDotLanes), lane l
/// accumulating the modes l, l + 4, l + 8, ... in order with a multiply-add each, a run's last N % 4
/// modes on lanes 0, 1, ... in a scalar tail, and the lanes combined as ((a0 + a1) + (a2 + a3)) in T,
/// widened to double: the sums the scalar blocks of four ports made before, in the same order, so a
/// block of any size gives every port the same bits (tests/cpp/test_simd.cpp checks them against a
/// frozen copy of those blocks). A port's four lanes are J = 4 / W vectors of W lanes, W =
/// simd::chunk_width<T, 4>() (NEON: two doubles or four floats); B ports hold B J partial-sum vectors
/// (eight ports in double on NEON: sixteen, which stay in its 32 registers; at x86-64's SSE2 floor,
/// with 16 registers in all, three of them pass through the stack each chunk, docs/PROGRESS.md, P5b's
/// question 10), and each chunk loads x once for all B ports. Written with the layer because the
/// compiler's vectorizer had turned the scalar eight-port block scalar (ADR-0003 6.2: 3x slower);
/// tests/cpp/simd_guard.cpp counts its vectors.
/// W: lanes per vector (the backend's by default; 1 is the scalar reference, for the tests).
template <class T, int B, int W = simd::chunk_width<T, kDotLanes>()>
PM_ALWAYS_INLINE void dot_block(std::size_t N, const T* const* PM_RESTRICT wp, const T* PM_RESTRICT x,
                                double* PM_RESTRICT out) noexcept PM_NONBLOCKING {
  constexpr int L = kDotLanes;
  static_assert(B >= 1 && B <= kDotBlockPorts, "a dot block holds one to eight ports");
  static_assert(L % W == 0, "a chunk is a whole number of vectors");
  constexpr int J = L / W;
  using V = simd::vec<T, W>;
  const T* PM_RESTRICT w[B];
  PM_SIMD_UNROLL
  for (int b = 0; b < B; ++b) w[b] = wp[b];
  V acc[B][J];
  PM_SIMD_UNROLL
  for (int b = 0; b < B; ++b) {
    PM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) acc[b][j] = V::zero();
  }
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    PM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      const std::size_t k = i + static_cast<std::size_t>(j * W);
      const V xk = V::load(x + k);
      PM_SIMD_UNROLL
      for (int b = 0; b < B; ++b) acc[b][j] = simd::fmadd(V::load(w[b] + k), xk, acc[b][j]);
    }
  }
  if (i < N) {
    using S = simd::ref<T, 1>;
    T lanes[B][L];
    detail::spill(acc, lanes);
    for (int l = 0; i < N; ++i, ++l)
      for (int b = 0; b < B; ++b) detail::accumulate(lanes[b][l], S::load(w[b] + i), S::load(x + i));
    for (int b = 0; b < B; ++b) out[b] = static_cast<double>(simd::detail::tree<T, L>(lanes[b]));
    return;
  }
  PM_SIMD_UNROLL
  for (int b = 0; b < B; ++b) out[b] = static_cast<double>(simd::reduce_tree(acc[b]));
}

}  // namespace pm::kernels
