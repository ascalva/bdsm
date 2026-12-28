#pragma once
// -- SIMD / vec: the few vector operations the kernels are written in, each bit for bit its plain C++ -------
// OBJECT:    vec<T, W>, W numbers of type T (its lanes) that one instruction works on at once, and some
//            sixteen operations on them; ref<T, W>, the same in plain C++, lane by lane, which says what each
//            operation means; the choice of a backend (NEON, SSE2, AVX2 or none) per build. And two sums
//            over arrays, dot and abs_sum, for code outside the kernels.
// INVARIANT: every lane of a native operation is the reference's, bit for bit, signed zeros and subnormal
//            numbers included, with flush-to-zero on or off (a NaN is compared as a NaN: "Bits" below);
//            reduce_tree() adds its lanes in one order everywhere; a build has one backend, chosen when it is
//            compiled, never by the machine it runs on.
// ENFORCED:  test: test_simd.cpp's "every native operation equals the scalar reference bit for bit", "the
//            reduction tree has one fixed order on every backend" and "the SIMD backend is the build's
//            instruction-set level", on x86-64 built a second time for AVX2 (test_simd_avx2); that the
//            kernels stay vector code: tests/cpp/simd_guard.cpp and check_simd_guard.py, which count each
//            kernel's instructions in the build's own object code; static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests where the compiler has it.
// SEE:       ADR-0003 2.5 (every backend held to the scalar reference), 6.2 (this layer) and 6.6 (x86 and the
//            fusing rule); DESIGN.md, "Performance budget and real-time rules"; fp.hpp (fmadd's rule);
//            resonators/mode_kernels.hpp (the kernels, and their lanes); resonators/mode_column.hpp
//            (column_dot, dot over spaced columns); the top CMakeLists.txt (BDSM_SIMD_LEVEL).
//
// A string is a few dozen modes that all take the same few multiplications and additions, each sample. A
// processor can do two or four of them (in double) in the time of one, if it is told to: that is what a
// vector register is for. This file is how the kernels tell it, in one notation for every processor.
//
// Types. vec<T, W> holds W lanes of T (float or double).
//   - ref<T, W>, the scalar reference, keeps its lanes in an array and evaluates every operation lane by
//     lane in T. It is vec<T, W> wherever the backend has no register of that shape (W = 1 always), and the
//     tests hold every native type to it.
//   - The native types, by backend:
//       NEON (arm64)               f64x2 = vec<double, 2>, f32x4 = vec<float, 4>
//       x86-64 (SSE2, its floor)   f64x2, f32x4
//       x86-64 built for AVX2      f64x2, f32x4 (VEX-encoded), f64x4 = vec<double, 4>,
//                                  f32x8 = vec<float, 8>
//       scalar                     none: BDSM_SIMD_SCALAR=1 (the CMake option BDSM_SIMD_LEVEL=scalar), the
//                                  Cortex-M7, any other target
//     kWidth<T> is the widest native width for T (1 on the scalar backend).
//
// Operations, lane by lane unless said otherwise:
//
//   V::load, V::broadcast, V::zero, store    memory to a vector, one number in every lane, zeros, and back;
//                                            a vector of doubles also loads floats, widened
//   add, sub, mul, neg                       a + b, a - b, a * b, -a
//   fmadd                                    a * b + c, by bdsm::fmadd's rule (below)
//   bit_clear, abs                           the bits of a without those of m; |a|
//   widen_lo, widen_hi, narrow               float lanes to double, half a vector at a time, and back
//   add_pairs                                the sums of neighbours, a's and then b's: a0 + a1, ..., b0 + b1
//                                            and so on
//   reduce_tree                              the sum of all the lanes of J vectors in one fixed order,
//                                            neighbours first: for eight lanes,
//                                            ((x0 + x1) + (x2 + x3)) + ((x4 + x5) + (x6 + x7))
//
// How a kernel uses them. It fixes a number of lanes L for itself, the same on every backend, because L
// decides the order in which a sum is added up. Then it covers each chunk of L modes with as many vectors as
// the backend needs. The sum of w_n v_n over N modes, N a multiple of L:
//
//   constexpr int W = chunk_width<T, L>();          // the widest vector that divides the chunk
//   using V = vec<T, W>;
//   V acc[L / W];                                   // one partial sum per lane; all V::zero() at first
//   for (int n = 0; n < N; n += L)
//     for (int j = 0; j < L / W; ++j)
//       acc[j] = fmadd(V::load(w + n + j * W), V::load(v + n + j * W), acc[j]);
//   const T sum = reduce_tree(acc);
//
// Lane l of the chunk always sums the modes l, l + L, l + 2L, ..., and the lanes are always joined in the
// same tree. So the additions, and their roundings, are the same whether W is 1, 2 or 4.
//
// Bits. The engine's results are held to the last bit (ADR-0003's Level 0), so the layer must be exact about
// what an operation is. A native operation is the IEEE operation of its reference lane: add, sub, mul and
// the fused multiply-add round once to nearest, neg flips the sign bit (as unary minus does), bit_clear and
// abs act on the bits, widening is exact (but a subnormal float under flush-to-zero reads as zero, in the
// reference too), and narrowing is the IEEE conversion (rounded to nearest, as static_cast<float> rounds a
// double). So every lane equals the reference's, with subnormals kept and under flush-to-zero alike (arm64's
// FPCR.FZ and x86's FTZ and DAZ act on vector and scalar instructions the same way), and reduce_tree makes
// exactly the reference tree's additions. Two things are outside that:
//
//   - Of an expression the compiler may rewrite more than IEEE allows. Compilers turn fneg(fma(a, b, c)) into
//     fma(-a, b, -c), which differs in the sign of an exact zero, in some code and not in other. The kernels
//     therefore negate operands and never a result, so that there is none left to fold (mode_kernels.hpp,
//     "Signs").
//   - A NaN's bits. Where two NaNs meet, which one survives, sign and payload, depends on the order of the
//     operands, which a compiler may swap in scalar code too. And no source form pins the sign bit of a NaN
//     that an operation makes, a default NaN from inf - inf or 0 * inf included: LLVM's semantics leave it
//     unspecified, and whether a negation is folded into a multiply-add (FNMADD, FMLS) or kept as FNEG is
//     each compiler's choice in each context (GCC 16's too). So the NaNs a kernel writes after a force that
//     is inf or NaN can change sign when the code around them changes, in every optimized build. The tests
//     compare a NaN as a NaN (ADR-0003 2.1).
//
// fmadd follows bdsm::fmadd (fp.hpp), from its one constant kFastFma<T>: the target's fused multiply-add
// instruction (one rounding) where kFastFma<T> holds, a rounded product then a rounded sum where it does
// not. So a kernel written with the layer rounds as the scalar code it replaces, on every target. Two targets
// that fuse differently still differ in the last bits: NEON fuses, SSE2 cannot (ADR-0003 2.6).
//
// Why not leave it to the compiler. A loop over lanes can be vectorized by a good compiler, and ours were,
// but not each of them: the soundboard's flow sums, vectorized four ports at a time, compiled to scalar code
// when taken eight at a time, three times slower, and four-lane chunks needed a macro to stay vector code
// (ADR-0003 6.2). Nothing failed; it was only slow. Code written with these types cannot be turned back by
// such a heuristic, and the guard counts its instructions.
//
// Why one backend per build, and no choice at run time. A build for AVX2 may fuse where one for SSE2 cannot,
// so a program that chose by the machine would render differently on two machines (ADR-0003 2.5).
//
// Why not a library. The candidates round a multiply-add by other rules than fp.hpp's on some target, or do
// not exist in every standard library (ADR-0003 6.2 compares them); sixteen operations are quickly written.
//
// Not here: the kernels themselves (mode_kernels.hpp, junctions/substep_idle.hpp); turning flush-to-zero on
// (rt/denormal.hpp's DenormalGuard); vector versions of pow, sin or exp.

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"

// The backend, from the compiler's target: one of BDSM_SIMD_BACKEND_NEON, _X86 or _SCALAR is defined below,
// and on x86-64 BDSM_SIMD_X86_AVX2 and BDSM_SIMD_X86_FMA as the build has them. BDSM_SIMD_SCALAR=1 asks for
// the scalar one anywhere: then every kernel runs the reference.
#if defined(BDSM_SIMD_SCALAR) && BDSM_SIMD_SCALAR
#define BDSM_SIMD_BACKEND_SCALAR 1
#elif defined(__aarch64__) && defined(__ARM_NEON)
#define BDSM_SIMD_BACKEND_NEON 1
#include <arm_neon.h>
#elif defined(__x86_64__) && defined(__SSE2__)
#define BDSM_SIMD_BACKEND_X86 1
#include <immintrin.h>
#if defined(__AVX2__)
#define BDSM_SIMD_X86_AVX2 1
#endif
#if defined(__FMA__)
#define BDSM_SIMD_X86_FMA 1
#endif
#else
#define BDSM_SIMD_BACKEND_SCALAR 1
#endif

// BDSM_SIMD_UNROLL goes before a loop whose trip count is a small constant (a chunk's vectors, the ports):
// unroll it fully, so that arrays indexed by its counter stay in registers.
#if defined(__clang__)
#define BDSM_SIMD_UNROLL _Pragma("clang loop unroll(full)")
#elif defined(__GNUC__)
#define BDSM_SIMD_UNROLL _Pragma("GCC unroll 16")
#else
#define BDSM_SIMD_UNROLL
#endif

namespace bdsm::simd {

// ===========================================================================================================
// The build's backend
// ===========================================================================================================

/// The backends; one per build (kBackend).
enum class Backend : std::uint8_t {
  scalar,  ///< none: the reference's plain loops
  neon,    ///< arm64: two doubles or four floats
  sse2,    ///< every x86-64: two doubles or four floats
  avx2     ///< x86-64 with AVX2: four doubles or eight floats
};

/// The backend of this build.
#if defined(BDSM_SIMD_BACKEND_NEON)
inline constexpr Backend kBackend = Backend::neon;
#elif defined(BDSM_SIMD_BACKEND_X86) && defined(BDSM_SIMD_X86_AVX2)
inline constexpr Backend kBackend = Backend::avx2;
#elif defined(BDSM_SIMD_BACKEND_X86)
inline constexpr Backend kBackend = Backend::sse2;
#else
inline constexpr Backend kBackend = Backend::scalar;
#endif

/// The backend's name, for the tests' messages and the table that check_simd_guard.py reads.
constexpr const char* to_string(Backend b) noexcept {
  switch (b) {
    case Backend::scalar:
      return "scalar";
    case Backend::neon:
      return "neon";
    case Backend::sse2:
      return "sse2";
    case Backend::avx2:
      return "avx2";
  }
  return "unknown";
}

/// The widest native vector for T, in lanes (1: no native vector, the reference's scalar lanes).
template <class T>
inline constexpr int kWidth = 1;
#if defined(BDSM_SIMD_BACKEND_NEON) || (defined(BDSM_SIMD_BACKEND_X86) && !defined(BDSM_SIMD_X86_AVX2))
template <>
inline constexpr int kWidth<double> = 2;
template <>
inline constexpr int kWidth<float> = 4;
#elif defined(BDSM_SIMD_BACKEND_X86)
template <>
inline constexpr int kWidth<double> = 4;
template <>
inline constexpr int kWidth<float> = 8;
#endif

/// Lanes per vector for a kernel whose chunks hold L lanes: the widest native vector, or L if that is less.
template <class T, int L>
constexpr int chunk_width() noexcept {
  return kWidth<T> < L ? kWidth<T> : L;
}

namespace detail {

/// The unsigned integer with T's bits (float or double), to work on them.
template <class T>
using bits_t = std::conditional_t<sizeof(T) == 8, std::uint64_t, std::uint32_t>;

/// The fixed tree over the L lanes at a (L a power of two): the two halves' trees, added. That adds
/// neighbours first, level by level: ((a0 + a1) + (a2 + a3)) + ((a4 + a5) + (a6 + a7)) for L = 8. A tree and
/// not a chain because vector instructions add in pairs, and it rounds log2(L) times on the way to the root.
template <class T, int L>
BDSM_ALWAYS_INLINE T tree(const T* a) noexcept BDSM_NONBLOCKING {
  static_assert(L >= 1 && std::has_single_bit(static_cast<unsigned>(L)),
                "the reduction tree needs a power-of-two lane count");
  if constexpr (L == 1)
    return a[0];
  else
    return tree<T, L / 2>(a) + tree<T, L / 2>(a + L / 2);
}

}  // namespace detail

// ===========================================================================================================
// The scalar reference: what each operation means
// ===========================================================================================================

/// W lanes of T in an array; every operation below works lane by lane in T. The reference that the native
/// types are tested against, and the vector type of every shape a backend has no register for.
template <class T, int W>
struct ref {
  static_assert(std::is_floating_point_v<T> && W >= 1, "W lanes of a floating-point type");
  using value_type = T;            ///< a lane's type
  static constexpr int width = W;  ///< how many lanes
  T lane[W];                       ///< the lanes, lane 0 first in memory

  /// The W numbers at p (any alignment), p[0] in lane 0.
  BDSM_ALWAYS_INLINE static ref load(const T* p) noexcept BDSM_NONBLOCKING {
    ref r;
    for (int i = 0; i < W; ++i) r.lane[i] = p[i];
    return r;
  }
  /// The W floats at p as doubles; exact (a subnormal under flush-to-zero: 0).
  BDSM_ALWAYS_INLINE static ref load(const float* p) noexcept BDSM_NONBLOCKING
    requires std::is_same_v<T, double>
  {
    ref r;
    for (int i = 0; i < W; ++i) r.lane[i] = static_cast<double>(p[i]);
    return r;
  }
  /// x in every lane.
  BDSM_ALWAYS_INLINE static ref broadcast(T x) noexcept BDSM_NONBLOCKING {
    ref r;
    for (int i = 0; i < W; ++i) r.lane[i] = x;
    return r;
  }
  /// +0 in every lane.
  BDSM_ALWAYS_INLINE static ref zero() noexcept BDSM_NONBLOCKING { return broadcast(T(0)); }
};

/// The lanes of a to the W numbers at p (any alignment), lane 0 to p[0].
template <class T, int W>
BDSM_ALWAYS_INLINE void store(T* p, ref<T, W> a) noexcept BDSM_NONBLOCKING {
  for (int i = 0; i < W; ++i) p[i] = a.lane[i];
}
/// a + b.
template <class T, int W>
BDSM_ALWAYS_INLINE ref<T, W> add(ref<T, W> a, ref<T, W> b) noexcept BDSM_NONBLOCKING {
  for (int i = 0; i < W; ++i) a.lane[i] = a.lane[i] + b.lane[i];
  return a;
}
/// a - b.
template <class T, int W>
BDSM_ALWAYS_INLINE ref<T, W> sub(ref<T, W> a, ref<T, W> b) noexcept BDSM_NONBLOCKING {
  for (int i = 0; i < W; ++i) a.lane[i] = a.lane[i] - b.lane[i];
  return a;
}
/// a * b.
template <class T, int W>
BDSM_ALWAYS_INLINE ref<T, W> mul(ref<T, W> a, ref<T, W> b) noexcept BDSM_NONBLOCKING {
  for (int i = 0; i < W; ++i) a.lane[i] = a.lane[i] * b.lane[i];
  return a;
}
/// -a: the sign bit flipped, so that the negative of +0 is -0 (0 - a would give +0).
template <class T, int W>
BDSM_ALWAYS_INLINE ref<T, W> neg(ref<T, W> a) noexcept BDSM_NONBLOCKING {
  for (int i = 0; i < W; ++i) a.lane[i] = -a.lane[i];
  return a;
}
/// a * b + c by bdsm::fmadd's rule: here bdsm::fmadd itself.
template <class T, int W>
BDSM_ALWAYS_INLINE ref<T, W> fmadd(ref<T, W> a, ref<T, W> b, ref<T, W> c) noexcept BDSM_NONBLOCKING {
  for (int i = 0; i < W; ++i) c.lane[i] = bdsm::fmadd(a.lane[i], b.lane[i], c.lane[i]);
  return c;
}
/// The bits of a with every bit set in m cleared: a & ~m.
template <class T, int W>
BDSM_ALWAYS_INLINE ref<T, W> bit_clear(ref<T, W> a, ref<T, W> m) noexcept BDSM_NONBLOCKING {
  using U = detail::bits_t<T>;
  for (int i = 0; i < W; ++i)
    a.lane[i] = std::bit_cast<T>(static_cast<U>(std::bit_cast<U>(a.lane[i]) & ~std::bit_cast<U>(m.lane[i])));
  return a;
}
/// The lower half of a's float lanes (0 to W / 2 - 1) as doubles; exact (a subnormal under flush-to-zero: 0).
template <int W>
BDSM_ALWAYS_INLINE ref<double, W / 2> widen_lo(ref<float, W> a) noexcept BDSM_NONBLOCKING {
  static_assert(W % 2 == 0, "widen splits an even lane count");
  ref<double, W / 2> r;
  for (int i = 0; i < W / 2; ++i) r.lane[i] = static_cast<double>(a.lane[i]);
  return r;
}
/// The upper half of a's float lanes (W / 2 to W - 1) as doubles; exact, as widen_lo.
template <int W>
BDSM_ALWAYS_INLINE ref<double, W / 2> widen_hi(ref<float, W> a) noexcept BDSM_NONBLOCKING {
  static_assert(W % 2 == 0, "widen splits an even lane count");
  ref<double, W / 2> r;
  for (int i = 0; i < W / 2; ++i) r.lane[i] = static_cast<double>(a.lane[W / 2 + i]);
  return r;
}
/// a's and b's double lanes rounded to float, a's in the lower half: the inverse of widen_lo and widen_hi on
/// values a float holds.
template <int W>
BDSM_ALWAYS_INLINE ref<float, 2 * W> narrow(ref<double, W> a, ref<double, W> b) noexcept BDSM_NONBLOCKING {
  ref<float, 2 * W> r;
  for (int i = 0; i < W; ++i) {
    r.lane[i] = static_cast<float>(a.lane[i]);
    r.lane[W + i] = static_cast<float>(b.lane[i]);
  }
  return r;
}

/// The sums of neighbours: a0 + a1, a2 + a3, ..., and then b0 + b1, .... Two of them, one after the other,
/// make reduce_tree's tree of four vectors of four lanes, all four at once.
template <class T, int W>
BDSM_ALWAYS_INLINE ref<T, W> add_pairs(ref<T, W> a, ref<T, W> b) noexcept BDSM_NONBLOCKING {
  static_assert(W % 2 == 0, "neighbours come in twos");
  ref<T, W> r;
  for (int i = 0; i < W / 2; ++i) {
    r.lane[i] = a.lane[2 * i] + a.lane[2 * i + 1];
    r.lane[W / 2 + i] = b.lane[2 * i] + b.lane[2 * i + 1];
  }
  return r;
}

namespace detail {
/// a * b + c with one rounding, by std::fma: the reference's form of the backends' fused instructions below.
/// Only the tests call it. The reference's fmadd is bdsm::fmadd, which makes the choice itself.
template <class T, int W>
BDSM_ALWAYS_INLINE ref<T, W> fused(ref<T, W> a, ref<T, W> b, ref<T, W> c) noexcept BDSM_NONBLOCKING {
  for (int i = 0; i < W; ++i) c.lane[i] = std::fma(a.lane[i], b.lane[i], c.lane[i]);
  return c;
}
}  // namespace detail

// ===========================================================================================================
// The native types: the same operations, a few instructions each
// ===========================================================================================================
// Per backend: the types, then every operation of the reference under its name, so that a kernel compiles for
// any of them. Each means what the reference's says; only what is particular to a processor is noted here.

#if defined(BDSM_SIMD_BACKEND_NEON)

// -- NEON (arm64): two doubles, four floats -----------------------------------------------------------------

/// Two doubles in a NEON register.
struct f64x2 {
  using value_type = double;       ///< a lane's type
  static constexpr int width = 2;  ///< how many lanes
  float64x2_t v;                   ///< the register
  BDSM_ALWAYS_INLINE static f64x2 load(const double* p) noexcept BDSM_NONBLOCKING { return {vld1q_f64(p)}; }
  /// The two floats at p, widened.
  BDSM_ALWAYS_INLINE static f64x2 load(const float* p) noexcept BDSM_NONBLOCKING {
    return {vcvt_f64_f32(vld1_f32(p))};
  }
  BDSM_ALWAYS_INLINE static f64x2 broadcast(double x) noexcept BDSM_NONBLOCKING { return {vdupq_n_f64(x)}; }
  BDSM_ALWAYS_INLINE static f64x2 zero() noexcept BDSM_NONBLOCKING { return {vdupq_n_f64(0.0)}; }
};
/// Four floats in a NEON register.
struct f32x4 {
  using value_type = float;        ///< a lane's type
  static constexpr int width = 4;  ///< how many lanes
  float32x4_t v;                   ///< the register
  BDSM_ALWAYS_INLINE static f32x4 load(const float* p) noexcept BDSM_NONBLOCKING { return {vld1q_f32(p)}; }
  BDSM_ALWAYS_INLINE static f32x4 broadcast(float x) noexcept BDSM_NONBLOCKING { return {vdupq_n_f32(x)}; }
  BDSM_ALWAYS_INLINE static f32x4 zero() noexcept BDSM_NONBLOCKING { return {vdupq_n_f32(0.0f)}; }
};

BDSM_ALWAYS_INLINE void store(double* p, f64x2 a) noexcept BDSM_NONBLOCKING { vst1q_f64(p, a.v); }
BDSM_ALWAYS_INLINE void store(float* p, f32x4 a) noexcept BDSM_NONBLOCKING { vst1q_f32(p, a.v); }
BDSM_ALWAYS_INLINE f64x2 add(f64x2 a, f64x2 b) noexcept BDSM_NONBLOCKING { return {vaddq_f64(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f32x4 add(f32x4 a, f32x4 b) noexcept BDSM_NONBLOCKING { return {vaddq_f32(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f64x2 sub(f64x2 a, f64x2 b) noexcept BDSM_NONBLOCKING { return {vsubq_f64(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f32x4 sub(f32x4 a, f32x4 b) noexcept BDSM_NONBLOCKING { return {vsubq_f32(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f64x2 mul(f64x2 a, f64x2 b) noexcept BDSM_NONBLOCKING { return {vmulq_f64(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f32x4 mul(f32x4 a, f32x4 b) noexcept BDSM_NONBLOCKING { return {vmulq_f32(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f64x2 neg(f64x2 a) noexcept BDSM_NONBLOCKING { return {vnegq_f64(a.v)}; }
BDSM_ALWAYS_INLINE f32x4 neg(f32x4 a) noexcept BDSM_NONBLOCKING { return {vnegq_f32(a.v)}; }
BDSM_ALWAYS_INLINE f64x2 bit_clear(f64x2 a, f64x2 m) noexcept BDSM_NONBLOCKING {
  return {vreinterpretq_f64_u64(vbicq_u64(vreinterpretq_u64_f64(a.v), vreinterpretq_u64_f64(m.v)))};
}
BDSM_ALWAYS_INLINE f32x4 bit_clear(f32x4 a, f32x4 m) noexcept BDSM_NONBLOCKING {
  return {vreinterpretq_f32_u32(vbicq_u32(vreinterpretq_u32_f32(a.v), vreinterpretq_u32_f32(m.v)))};
}
BDSM_ALWAYS_INLINE f64x2 widen_lo(f32x4 a) noexcept BDSM_NONBLOCKING {
  return {vcvt_f64_f32(vget_low_f32(a.v))};
}
BDSM_ALWAYS_INLINE f64x2 widen_hi(f32x4 a) noexcept BDSM_NONBLOCKING { return {vcvt_high_f64_f32(a.v)}; }
/// a0 + a1, b0 + b1.
BDSM_ALWAYS_INLINE f64x2 add_pairs(f64x2 a, f64x2 b) noexcept BDSM_NONBLOCKING {
  return {vpaddq_f64(a.v, b.v)};
}
/// a0 + a1, a2 + a3, b0 + b1, b2 + b3.
BDSM_ALWAYS_INLINE f32x4 add_pairs(f32x4 a, f32x4 b) noexcept BDSM_NONBLOCKING {
  return {vpaddq_f32(a.v, b.v)};
}
BDSM_ALWAYS_INLINE f32x4 narrow(f64x2 a, f64x2 b) noexcept BDSM_NONBLOCKING {
  return {vcvt_high_f32_f64(vcvt_f32_f64(a.v), b.v)};
}

namespace detail {
// The fused multiply-add instruction: c + a * b, one rounding.
BDSM_ALWAYS_INLINE f64x2 fused(f64x2 a, f64x2 b, f64x2 c) noexcept BDSM_NONBLOCKING {
  return {vfmaq_f64(c.v, a.v, b.v)};
}
BDSM_ALWAYS_INLINE f32x4 fused(f32x4 a, f32x4 b, f32x4 c) noexcept BDSM_NONBLOCKING {
  return {vfmaq_f32(c.v, a.v, b.v)};
}
}  // namespace detail

// The trees over one, two or four vectors: vpaddq adds neighbouring lanes of its two operands, (a0 + a1,
// a2 + a3, b0 + b1, ...), one level of the tree at a time; vpaddd and vpadds add the last pair.
BDSM_ALWAYS_INLINE double reduce_tree(const f64x2 (&x)[1]) noexcept BDSM_NONBLOCKING {
  return vpaddd_f64(x[0].v);
}
BDSM_ALWAYS_INLINE double reduce_tree(const f64x2 (&x)[2]) noexcept BDSM_NONBLOCKING {
  return vpaddd_f64(vpaddq_f64(x[0].v, x[1].v));
}
BDSM_ALWAYS_INLINE double reduce_tree(const f64x2 (&x)[4]) noexcept BDSM_NONBLOCKING {
  return vpaddd_f64(vpaddq_f64(vpaddq_f64(x[0].v, x[1].v), vpaddq_f64(x[2].v, x[3].v)));
}
BDSM_ALWAYS_INLINE float reduce_tree(const f32x4 (&x)[1]) noexcept BDSM_NONBLOCKING {
  return vpadds_f32(vget_low_f32(vpaddq_f32(x[0].v, x[0].v)));
}
BDSM_ALWAYS_INLINE float reduce_tree(const f32x4 (&x)[2]) noexcept BDSM_NONBLOCKING {
  const float32x4_t p = vpaddq_f32(x[0].v, x[1].v);
  return vpadds_f32(vget_low_f32(vpaddq_f32(p, p)));
}

#elif defined(BDSM_SIMD_BACKEND_X86)

// -- SSE2 (every x86-64): two doubles, four floats ----------------------------------------------------------

/// Two doubles in an SSE register.
struct f64x2 {
  using value_type = double;       ///< a lane's type
  static constexpr int width = 2;  ///< how many lanes
  __m128d v;                       ///< the register
  BDSM_ALWAYS_INLINE static f64x2 load(const double* p) noexcept BDSM_NONBLOCKING {
    return {_mm_loadu_pd(p)};
  }
  /// The two floats at p, widened.
  BDSM_ALWAYS_INLINE static f64x2 load(const float* p) noexcept BDSM_NONBLOCKING {
    return {_mm_cvtps_pd(_mm_castsi128_ps(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(p))))};
  }
  BDSM_ALWAYS_INLINE static f64x2 broadcast(double x) noexcept BDSM_NONBLOCKING { return {_mm_set1_pd(x)}; }
  BDSM_ALWAYS_INLINE static f64x2 zero() noexcept BDSM_NONBLOCKING { return {_mm_setzero_pd()}; }
};
/// Four floats in an SSE register.
struct f32x4 {
  using value_type = float;        ///< a lane's type
  static constexpr int width = 4;  ///< how many lanes
  __m128 v;                        ///< the register
  BDSM_ALWAYS_INLINE static f32x4 load(const float* p) noexcept BDSM_NONBLOCKING { return {_mm_loadu_ps(p)}; }
  BDSM_ALWAYS_INLINE static f32x4 broadcast(float x) noexcept BDSM_NONBLOCKING { return {_mm_set1_ps(x)}; }
  BDSM_ALWAYS_INLINE static f32x4 zero() noexcept BDSM_NONBLOCKING { return {_mm_setzero_ps()}; }
};

BDSM_ALWAYS_INLINE void store(double* p, f64x2 a) noexcept BDSM_NONBLOCKING { _mm_storeu_pd(p, a.v); }
BDSM_ALWAYS_INLINE void store(float* p, f32x4 a) noexcept BDSM_NONBLOCKING { _mm_storeu_ps(p, a.v); }
BDSM_ALWAYS_INLINE f64x2 add(f64x2 a, f64x2 b) noexcept BDSM_NONBLOCKING { return {_mm_add_pd(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f32x4 add(f32x4 a, f32x4 b) noexcept BDSM_NONBLOCKING { return {_mm_add_ps(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f64x2 sub(f64x2 a, f64x2 b) noexcept BDSM_NONBLOCKING { return {_mm_sub_pd(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f32x4 sub(f32x4 a, f32x4 b) noexcept BDSM_NONBLOCKING { return {_mm_sub_ps(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f64x2 mul(f64x2 a, f64x2 b) noexcept BDSM_NONBLOCKING { return {_mm_mul_pd(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f32x4 mul(f32x4 a, f32x4 b) noexcept BDSM_NONBLOCKING { return {_mm_mul_ps(a.v, b.v)}; }
// Unary minus flips the sign bit: an xor with -0.0, as compilers negate scalars on x86.
BDSM_ALWAYS_INLINE f64x2 neg(f64x2 a) noexcept BDSM_NONBLOCKING {
  return {_mm_xor_pd(a.v, _mm_set1_pd(-0.0))};
}
BDSM_ALWAYS_INLINE f32x4 neg(f32x4 a) noexcept BDSM_NONBLOCKING {
  return {_mm_xor_ps(a.v, _mm_set1_ps(-0.0f))};
}
BDSM_ALWAYS_INLINE f64x2 bit_clear(f64x2 a, f64x2 m) noexcept BDSM_NONBLOCKING {
  return {_mm_andnot_pd(m.v, a.v)};
}
BDSM_ALWAYS_INLINE f32x4 bit_clear(f32x4 a, f32x4 m) noexcept BDSM_NONBLOCKING {
  return {_mm_andnot_ps(m.v, a.v)};
}
BDSM_ALWAYS_INLINE f64x2 widen_lo(f32x4 a) noexcept BDSM_NONBLOCKING { return {_mm_cvtps_pd(a.v)}; }
BDSM_ALWAYS_INLINE f64x2 widen_hi(f32x4 a) noexcept BDSM_NONBLOCKING {
  return {_mm_cvtps_pd(_mm_movehl_ps(a.v, a.v))};
}
// _mm_cvtpd_ps rounds two doubles into the lower two lanes (the upper two zero).
BDSM_ALWAYS_INLINE f32x4 narrow(f64x2 a, f64x2 b) noexcept BDSM_NONBLOCKING {
  return {_mm_movelh_ps(_mm_cvtpd_ps(a.v), _mm_cvtpd_ps(b.v))};
}

namespace detail {
// The fused multiply-add instruction where the build has one (FMA3); fmadd uses it only where
// kFastFma<T> holds, which on x86 implies it (bdsm/fp.hpp). Without it, each lane's std::fma.
BDSM_ALWAYS_INLINE f64x2 fused(f64x2 a, f64x2 b, f64x2 c) noexcept BDSM_NONBLOCKING {
#if defined(BDSM_SIMD_X86_FMA)
  return {_mm_fmadd_pd(a.v, b.v, c.v)};
#else
  alignas(16) double x[2], y[2], z[2];
  _mm_store_pd(x, a.v);
  _mm_store_pd(y, b.v);
  _mm_store_pd(z, c.v);
  for (int i = 0; i < 2; ++i) z[i] = std::fma(x[i], y[i], z[i]);
  return {_mm_load_pd(z)};
#endif
}
BDSM_ALWAYS_INLINE f32x4 fused(f32x4 a, f32x4 b, f32x4 c) noexcept BDSM_NONBLOCKING {
#if defined(BDSM_SIMD_X86_FMA)
  return {_mm_fmadd_ps(a.v, b.v, c.v)};
#else
  alignas(16) float x[4], y[4], z[4];
  _mm_store_ps(x, a.v);
  _mm_store_ps(y, b.v);
  _mm_store_ps(z, c.v);
  for (int i = 0; i < 4; ++i) z[i] = std::fma(x[i], y[i], z[i]);
  return {_mm_load_ps(z)};
#endif
}
// SSE2 has no instruction that adds neighbours, so the trees are built from two steps. pairs() is one level:
// it puts the even lanes of a and b in one register, the odd ones in another, and adds them. first_pair() is
// the last addition, lane 0 plus lane 1.

/// (a0 + a1, b0 + b1).
BDSM_ALWAYS_INLINE __m128d pairs(__m128d a, __m128d b) noexcept BDSM_NONBLOCKING {
  return _mm_add_pd(_mm_unpacklo_pd(a, b), _mm_unpackhi_pd(a, b));
}
/// (a0 + a1, a2 + a3, b0 + b1, b2 + b3).
BDSM_ALWAYS_INLINE __m128 pairs(__m128 a, __m128 b) noexcept BDSM_NONBLOCKING {
  return _mm_add_ps(_mm_shuffle_ps(a, b, _MM_SHUFFLE(2, 0, 2, 0)),
                    _mm_shuffle_ps(a, b, _MM_SHUFFLE(3, 1, 3, 1)));
}
/// a0 + a1.
BDSM_ALWAYS_INLINE double first_pair(__m128d a) noexcept BDSM_NONBLOCKING {
  return _mm_cvtsd_f64(_mm_add_sd(a, _mm_unpackhi_pd(a, a)));
}
/// a0 + a1.
BDSM_ALWAYS_INLINE float first_pair(__m128 a) noexcept BDSM_NONBLOCKING {
  return _mm_cvtss_f32(_mm_add_ss(a, _mm_shuffle_ps(a, a, _MM_SHUFFLE(1, 1, 1, 1))));
}
}  // namespace detail

/// a0 + a1, b0 + b1.
BDSM_ALWAYS_INLINE f64x2 add_pairs(f64x2 a, f64x2 b) noexcept BDSM_NONBLOCKING {
  return {detail::pairs(a.v, b.v)};
}
/// a0 + a1, a2 + a3, b0 + b1, b2 + b3.
BDSM_ALWAYS_INLINE f32x4 add_pairs(f32x4 a, f32x4 b) noexcept BDSM_NONBLOCKING {
  return {detail::pairs(a.v, b.v)};
}

// The trees over one, two or four vectors.
BDSM_ALWAYS_INLINE double reduce_tree(const f64x2 (&x)[1]) noexcept BDSM_NONBLOCKING {
  return detail::first_pair(x[0].v);
}
BDSM_ALWAYS_INLINE double reduce_tree(const f64x2 (&x)[2]) noexcept BDSM_NONBLOCKING {
  return detail::first_pair(detail::pairs(x[0].v, x[1].v));
}
BDSM_ALWAYS_INLINE double reduce_tree(const f64x2 (&x)[4]) noexcept BDSM_NONBLOCKING {
  return detail::first_pair(detail::pairs(detail::pairs(x[0].v, x[1].v), detail::pairs(x[2].v, x[3].v)));
}
BDSM_ALWAYS_INLINE float reduce_tree(const f32x4 (&x)[1]) noexcept BDSM_NONBLOCKING {
  return detail::first_pair(detail::pairs(x[0].v, x[0].v));
}
BDSM_ALWAYS_INLINE float reduce_tree(const f32x4 (&x)[2]) noexcept BDSM_NONBLOCKING {
  const __m128 p = detail::pairs(x[0].v, x[1].v);
  return detail::first_pair(detail::pairs(p, p));
}

#if defined(BDSM_SIMD_X86_AVX2)

// -- AVX2 (x86-64 built for it): four doubles, eight floats, beside the two types above ---------------------

/// Four doubles in an AVX register.
struct f64x4 {
  using value_type = double;       ///< a lane's type
  static constexpr int width = 4;  ///< how many lanes
  __m256d v;                       ///< the register
  BDSM_ALWAYS_INLINE static f64x4 load(const double* p) noexcept BDSM_NONBLOCKING {
    return {_mm256_loadu_pd(p)};
  }
  /// The four floats at p, widened.
  BDSM_ALWAYS_INLINE static f64x4 load(const float* p) noexcept BDSM_NONBLOCKING {
    return {_mm256_cvtps_pd(_mm_loadu_ps(p))};
  }
  BDSM_ALWAYS_INLINE static f64x4 broadcast(double x) noexcept BDSM_NONBLOCKING {
    return {_mm256_set1_pd(x)};
  }
  BDSM_ALWAYS_INLINE static f64x4 zero() noexcept BDSM_NONBLOCKING { return {_mm256_setzero_pd()}; }
};
/// Eight floats in an AVX register.
struct f32x8 {
  using value_type = float;        ///< a lane's type
  static constexpr int width = 8;  ///< how many lanes
  __m256 v;                        ///< the register
  BDSM_ALWAYS_INLINE static f32x8 load(const float* p) noexcept BDSM_NONBLOCKING {
    return {_mm256_loadu_ps(p)};
  }
  BDSM_ALWAYS_INLINE static f32x8 broadcast(float x) noexcept BDSM_NONBLOCKING { return {_mm256_set1_ps(x)}; }
  BDSM_ALWAYS_INLINE static f32x8 zero() noexcept BDSM_NONBLOCKING { return {_mm256_setzero_ps()}; }
};

BDSM_ALWAYS_INLINE void store(double* p, f64x4 a) noexcept BDSM_NONBLOCKING { _mm256_storeu_pd(p, a.v); }
BDSM_ALWAYS_INLINE void store(float* p, f32x8 a) noexcept BDSM_NONBLOCKING { _mm256_storeu_ps(p, a.v); }
BDSM_ALWAYS_INLINE f64x4 add(f64x4 a, f64x4 b) noexcept BDSM_NONBLOCKING { return {_mm256_add_pd(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f32x8 add(f32x8 a, f32x8 b) noexcept BDSM_NONBLOCKING { return {_mm256_add_ps(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f64x4 sub(f64x4 a, f64x4 b) noexcept BDSM_NONBLOCKING { return {_mm256_sub_pd(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f32x8 sub(f32x8 a, f32x8 b) noexcept BDSM_NONBLOCKING { return {_mm256_sub_ps(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f64x4 mul(f64x4 a, f64x4 b) noexcept BDSM_NONBLOCKING { return {_mm256_mul_pd(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f32x8 mul(f32x8 a, f32x8 b) noexcept BDSM_NONBLOCKING { return {_mm256_mul_ps(a.v, b.v)}; }
BDSM_ALWAYS_INLINE f64x4 neg(f64x4 a) noexcept BDSM_NONBLOCKING {
  return {_mm256_xor_pd(a.v, _mm256_set1_pd(-0.0))};
}
BDSM_ALWAYS_INLINE f32x8 neg(f32x8 a) noexcept BDSM_NONBLOCKING {
  return {_mm256_xor_ps(a.v, _mm256_set1_ps(-0.0f))};
}
BDSM_ALWAYS_INLINE f64x4 bit_clear(f64x4 a, f64x4 m) noexcept BDSM_NONBLOCKING {
  return {_mm256_andnot_pd(m.v, a.v)};
}
BDSM_ALWAYS_INLINE f32x8 bit_clear(f32x8 a, f32x8 m) noexcept BDSM_NONBLOCKING {
  return {_mm256_andnot_ps(m.v, a.v)};
}
BDSM_ALWAYS_INLINE f64x4 widen_lo(f32x8 a) noexcept BDSM_NONBLOCKING {
  return {_mm256_cvtps_pd(_mm256_castps256_ps128(a.v))};
}
BDSM_ALWAYS_INLINE f64x4 widen_hi(f32x8 a) noexcept BDSM_NONBLOCKING {
  return {_mm256_cvtps_pd(_mm256_extractf128_ps(a.v, 1))};
}
/// a0 + a1, a2 + a3, b0 + b1, b2 + b3. The instruction adds within each half of its registers: (a0 + a1,
/// b0 + b1 | a2 + a3, b2 + b3), in pairs of floats the same. So the two middle quarters change places
/// afterwards.
BDSM_ALWAYS_INLINE f64x4 add_pairs(f64x4 a, f64x4 b) noexcept BDSM_NONBLOCKING {
  return {_mm256_permute4x64_pd(_mm256_hadd_pd(a.v, b.v), _MM_SHUFFLE(3, 1, 2, 0))};
}
/// The same for floats, four sums of a and four of b.
BDSM_ALWAYS_INLINE f32x8 add_pairs(f32x8 a, f32x8 b) noexcept BDSM_NONBLOCKING {
  const __m256d halves = _mm256_castps_pd(_mm256_hadd_ps(a.v, b.v));
  return {_mm256_castpd_ps(_mm256_permute4x64_pd(halves, _MM_SHUFFLE(3, 1, 2, 0)))};
}
BDSM_ALWAYS_INLINE f32x8 narrow(f64x4 a, f64x4 b) noexcept BDSM_NONBLOCKING {
  return {_mm256_insertf128_ps(_mm256_castps128_ps256(_mm256_cvtpd_ps(a.v)), _mm256_cvtpd_ps(b.v), 1)};
}

namespace detail {
// The fused multiply-add on 256 bits, as the 128-bit one above.
BDSM_ALWAYS_INLINE f64x4 fused(f64x4 a, f64x4 b, f64x4 c) noexcept BDSM_NONBLOCKING {
#if defined(BDSM_SIMD_X86_FMA)
  return {_mm256_fmadd_pd(a.v, b.v, c.v)};
#else
  alignas(32) double x[4], y[4], z[4];
  _mm256_store_pd(x, a.v);
  _mm256_store_pd(y, b.v);
  _mm256_store_pd(z, c.v);
  for (int i = 0; i < 4; ++i) z[i] = std::fma(x[i], y[i], z[i]);
  return {_mm256_load_pd(z)};
#endif
}
BDSM_ALWAYS_INLINE f32x8 fused(f32x8 a, f32x8 b, f32x8 c) noexcept BDSM_NONBLOCKING {
#if defined(BDSM_SIMD_X86_FMA)
  return {_mm256_fmadd_ps(a.v, b.v, c.v)};
#else
  alignas(32) float x[8], y[8], z[8];
  _mm256_store_ps(x, a.v);
  _mm256_store_ps(y, b.v);
  _mm256_store_ps(z, c.v);
  for (int i = 0; i < 8; ++i) z[i] = std::fma(x[i], y[i], z[i]);
  return {_mm256_load_ps(z)};
#endif
}
}  // namespace detail

// The 256-bit trees split each vector into its 128-bit halves, which hold lanes (0, 1) and (2, 3) (doubles)
// or 0-3 and 4-7 (floats), and add neighbours as the 128-bit trees do.
BDSM_ALWAYS_INLINE double reduce_tree(const f64x4 (&x)[1]) noexcept BDSM_NONBLOCKING {
  return detail::first_pair(detail::pairs(_mm256_castpd256_pd128(x[0].v), _mm256_extractf128_pd(x[0].v, 1)));
}
BDSM_ALWAYS_INLINE double reduce_tree(const f64x4 (&x)[2]) noexcept BDSM_NONBLOCKING {
  const __m128d p0 = detail::pairs(_mm256_castpd256_pd128(x[0].v), _mm256_extractf128_pd(x[0].v, 1));
  const __m128d p1 = detail::pairs(_mm256_castpd256_pd128(x[1].v), _mm256_extractf128_pd(x[1].v, 1));
  return detail::first_pair(detail::pairs(p0, p1));
}
BDSM_ALWAYS_INLINE float reduce_tree(const f32x8 (&x)[1]) noexcept BDSM_NONBLOCKING {
  const __m128 p = detail::pairs(_mm256_castps256_ps128(x[0].v), _mm256_extractf128_ps(x[0].v, 1));
  return detail::first_pair(detail::pairs(p, p));
}

#endif  // BDSM_SIMD_X86_AVX2
#endif  // backends

// ===========================================================================================================
// vec<T, W>: the native type where the backend has one, else the reference
// ===========================================================================================================

namespace detail {
/// The type of W lanes of T: the reference's, unless a specialization below names the backend's.
template <class T, int W>
struct vec_select {
  using type = ref<T, W>;  ///< that type
};
#if defined(BDSM_SIMD_BACKEND_NEON) || defined(BDSM_SIMD_BACKEND_X86)
template <>
struct vec_select<double, 2> {
  using type = f64x2;
};
template <>
struct vec_select<float, 4> {
  using type = f32x4;
};
#endif
#if defined(BDSM_SIMD_X86_AVX2)
template <>
struct vec_select<double, 4> {
  using type = f64x4;
};
template <>
struct vec_select<float, 8> {
  using type = f32x8;
};
#endif
}  // namespace detail

/// W lanes of T: what a kernel names (the overview above).
template <class T, int W>
using vec = detail::vec_select<T, W>::type;

/// Whether vec<T, W> is a native register (not the reference's array).
template <class T, int W>
inline constexpr bool kNative = !std::is_same_v<vec<T, W>, ref<T, W>>;

/// A vector type of the layer: the reference or a native one.
template <class V>
concept vector_type = requires {
  typename V::value_type;
  V::width;
};
/// A native vector type (not the reference's array).
template <class V>
concept native_type = vector_type<V> && !std::is_same_v<V, ref<typename V::value_type, V::width>>;

/// a * b + c by bdsm::fmadd's rule, for a native vector: the fused instruction where kFastFma<T> holds, a
/// rounded product then a rounded sum where it does not. (The reference's overload above is bdsm::fmadd.)
template <native_type V>
BDSM_ALWAYS_INLINE V fmadd(V a, V b, V c) noexcept BDSM_NONBLOCKING {
  if constexpr (kFastFma<typename V::value_type>)
    return detail::fused(a, b, c);
  else
    return add(mul(a, b), c);
}

/// Neighboring numbers in memory that a kernel multiplies whole vectors by, one after the other: the weights
/// of a row, with one of these for every `count` of them. fmadd<L>(a, c) is a * x[L] + c, to the last bit
/// what fmadd(a, V::broadcast(x[L]), c) gives, mul<L>(a) is a * x[L], and all<L>() is x[L] in every lane, for
/// a formula that needs it as a vector. NEON multiplies by one lane of a register, so there two numbers come
/// with one load (an eighth faster in the soundboard's products, 2026-12-25); elsewhere each is broadcast,
/// count = 1.
template <vector_type V>
struct factors {
  static constexpr int count = 1;  ///< the numbers that one object holds
  V x;                             ///< that number in every lane
  /// p[0], widened if p has floats and V doubles.
  template <class U>
  BDSM_ALWAYS_INLINE static factors load(const U* p) noexcept BDSM_NONBLOCKING {
    static_assert(sizeof(U) <= sizeof(typename V::value_type), "nothing is rounded here");
    return {V::broadcast(static_cast<V::value_type>(*p))};
  }
  /// p[L] in every lane.
  template <int L>
  BDSM_ALWAYS_INLINE V all() const noexcept BDSM_NONBLOCKING {
    static_assert(L == 0);
    return x;
  }
  /// a * p[L].
  template <int L>
  BDSM_ALWAYS_INLINE V mul(V a) const noexcept BDSM_NONBLOCKING {
    static_assert(L == 0);
    return simd::mul(a, x);
  }
  /// a * p[L] + c.
  template <int L>
  BDSM_ALWAYS_INLINE V fmadd(V a, V c) const noexcept BDSM_NONBLOCKING {
    static_assert(L == 0);
    return simd::fmadd(a, x, c);
  }
};
#if defined(BDSM_SIMD_BACKEND_NEON)
/// The same for NEON's two doubles, two numbers at a time.
template <>
struct factors<f64x2> {
  static constexpr int count = 2;  ///< the numbers that one object holds
  float64x2_t x;                   ///< both of them
  /// p[0] and p[1], widened if they are floats.
  template <class U>
  BDSM_ALWAYS_INLINE static factors load(const U* p) noexcept BDSM_NONBLOCKING {
    return {f64x2::load(p).v};
  }
  /// p[L] in both lanes, L = 0 or 1.
  template <int L>
  BDSM_ALWAYS_INLINE f64x2 all() const noexcept BDSM_NONBLOCKING {
    return {vdupq_laneq_f64(x, L)};
  }
  /// a * p[L], L = 0 or 1.
  template <int L>
  BDSM_ALWAYS_INLINE f64x2 mul(f64x2 a) const noexcept BDSM_NONBLOCKING {
    return {vmulq_laneq_f64(a.v, x, L)};
  }
  /// a * p[L] + c, L = 0 or 1.
  template <int L>
  BDSM_ALWAYS_INLINE f64x2 fmadd(f64x2 a, f64x2 c) const noexcept BDSM_NONBLOCKING {
    static_assert(kFastFma<double>, "arm64 fuses a multiply-add, as fp.hpp has it");
    return {vfmaq_laneq_f64(c.v, a.v, x, L)};
  }
};
/// The same for NEON's four floats, four numbers at a time.
template <>
struct factors<f32x4> {
  static constexpr int count = 4;  ///< the numbers that one object holds
  float32x4_t x;                   ///< all of them
  /// p[0] to p[3].
  BDSM_ALWAYS_INLINE static factors load(const float* p) noexcept BDSM_NONBLOCKING { return {vld1q_f32(p)}; }
  /// p[L] in all four lanes, L = 0 to 3.
  template <int L>
  BDSM_ALWAYS_INLINE f32x4 all() const noexcept BDSM_NONBLOCKING {
    return {vdupq_laneq_f32(x, L)};
  }
  /// a * p[L], L = 0 to 3.
  template <int L>
  BDSM_ALWAYS_INLINE f32x4 mul(f32x4 a) const noexcept BDSM_NONBLOCKING {
    return {vmulq_laneq_f32(a.v, x, L)};
  }
  /// a * p[L] + c, L = 0 to 3.
  template <int L>
  BDSM_ALWAYS_INLINE f32x4 fmadd(f32x4 a, f32x4 c) const noexcept BDSM_NONBLOCKING {
    static_assert(kFastFma<float>, "arm64 fuses a multiply-add, as fp.hpp has it");
    return {vfmaq_laneq_f32(c.v, a.v, x, L)};
  }
};
#endif

/// |a|: the sign bit cleared (-0 has that bit and no other).
template <vector_type V>
BDSM_ALWAYS_INLINE V abs(V a) noexcept BDSM_NONBLOCKING {
  return bit_clear(a, V::broadcast(-typename V::value_type(0)));
}

/// The sum of the J * W lanes of x[0], ..., x[J - 1], in the fixed tree over them in lane order
/// (detail::tree). This one goes through memory. For the counts a kernel uses the backends have overloads
/// above, which the compiler prefers and which make the same additions in registers.
template <vector_type V, int J>
BDSM_ALWAYS_INLINE V::value_type reduce_tree(const V (&x)[J]) noexcept BDSM_NONBLOCKING {
  using T = V::value_type;
  T lanes[J * V::width];
  for (int j = 0; j < J; ++j) store(lanes + j * V::width, x[j]);
  return detail::tree<T, J * V::width>(lanes);
}

// ===========================================================================================================
// Sums over arrays, for code outside the kernels
// ===========================================================================================================

inline constexpr int kLanes = 8;  ///< the partial sums of dot and abs_sum

/// sum_i a[i] * b[i] over n numbers, in T: eight interleaved partial sums, each a chain of fmadd over its
/// indices i, i + 8, ..., joined in the fixed tree. The order is part of the result: ModalBank recomputes its
/// flows with this sum after its state was set (in a step the kernels form them, in their own lanes), and
/// mode_column.hpp's column_dot repeats it bit for bit over spaced columns.
template <class T>
inline T dot(const T* BDSM_RESTRICT a, const T* BDSM_RESTRICT b, std::size_t n) noexcept BDSM_NONBLOCKING {
  T acc[kLanes] = {};
  std::size_t i = 0;
  for (; i + kLanes <= n; i += kLanes) {
    for (int l = 0; l < kLanes; ++l)
      acc[l] = bdsm::fmadd(a[i + static_cast<std::size_t>(l)], b[i + static_cast<std::size_t>(l)], acc[l]);
  }
  // The rest, fewer than eight: each on the lane that a full chunk would give it.
  for (int l = 0; i < n; ++i, ++l) acc[l] = bdsm::fmadd(a[i], b[i], acc[l]);
  const T s01 = acc[0] + acc[1];
  const T s23 = acc[2] + acc[3];
  const T s45 = acc[4] + acc[5];
  const T s67 = acc[6] + acc[7];
  return (s01 + s23) + (s45 + s67);
}

/// sum_i |a[i]| over n numbers, in T, in dot's lanes and tree.
template <class T>
inline T abs_sum(const T* BDSM_RESTRICT a, std::size_t n) noexcept BDSM_NONBLOCKING {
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

}  // namespace bdsm::simd
