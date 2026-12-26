#pragma once
// -- Output / Eight: eight numbers at a time, for the builder of the microphones' tables --------------------
// OBJECT:    Eight, eight floats that every operation treats alike, lane by lane; and what the builder needs
//            of them beyond sums and products: quotients, roots, sines and cosines, falls of an exponential,
//            numbers of 16 bits made floats, and eight rows of eight turned into columns.
// INVARIANT: each lane is what the same operations give on that number alone, whatever the machine's vectors;
//            sines and cosines are right to 2e-7, the exponential to 1.1e-6 of itself, on the ranges that
//            their docs name. Nothing here allocates, locks or calls the system.
// ENFORCED:  test: test_mic_kernels.cpp's "sines, cosines and falls of eight numbers", "eight numbers are
//            eight times one" and "rows become columns".
// SEE:       simd/simd.hpp (the vectors under it, and why a product and a sum are fused only where fmadd is
//            written); mic_kernels.hpp (the loops); mic_builder.hpp (what they are for).
//
// Why single precision. A table is right to some thirty decibels at best (ADR-0007 13.4), a float to 140. So
// the builder works in floats, which are twice as many to a vector and half as many bytes to the memory. What
// comes out goes into the filters in double.
//
// Why eight. The transforms (real_fft.hpp) take eight signals side by side, and the filters' tables hold
// eight patterns side by side. And a processor whose vectors hold four floats works best when it has two of
// them to do at once.
//
// Not here: anything that the audio thread runs. The builder has a thread of its own.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "bdsm/config.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm::output {

/// Eight floats (the overview). A value: pass it as you would pass one number.
struct Eight {
  using Half = simd::vec<float, 4>;  ///< what most processors hold in one vector
  Half low, high;                    ///< lanes 0 to 3, and 4 to 7

  /// The eight numbers at p, which may lie anywhere.
  BDSM_ALWAYS_INLINE static Eight load(const float* p) noexcept { return {Half::load(p), Half::load(p + 4)}; }
  /// x in every lane.
  BDSM_ALWAYS_INLINE static Eight of(float x) noexcept { return {Half::broadcast(x), Half::broadcast(x)}; }
  /// Zeros.
  BDSM_ALWAYS_INLINE static Eight zero() noexcept { return {Half::zero(), Half::zero()}; }
  /// The lanes to p, which may lie anywhere.
  BDSM_ALWAYS_INLINE void store(float* p) const noexcept { simd::store(p, low), simd::store(p + 4, high); }
};

// -- Sums and products --------------------------------------------------------------------------------------

/// a + b.
BDSM_ALWAYS_INLINE Eight operator+(Eight a, Eight b) noexcept {
  return {add(a.low, b.low), add(a.high, b.high)};
}
/// a - b.
BDSM_ALWAYS_INLINE Eight operator-(Eight a, Eight b) noexcept {
  return {sub(a.low, b.low), sub(a.high, b.high)};
}
/// a b.
BDSM_ALWAYS_INLINE Eight operator*(Eight a, Eight b) noexcept {
  return {mul(a.low, b.low), mul(a.high, b.high)};
}
/// -a.
BDSM_ALWAYS_INLINE Eight operator-(Eight a) noexcept { return {neg(a.low), neg(a.high)}; }
/// a b + c, with one rounding where the processor can.
BDSM_ALWAYS_INLINE Eight fmadd(Eight a, Eight b, Eight c) noexcept {
  return {fmadd(a.low, b.low, c.low), fmadd(a.high, b.high, c.high)};
}
/// |a|.
BDSM_ALWAYS_INLINE Eight abs(Eight a) noexcept { return {abs(a.low), abs(a.high)}; }

// -- What the vectors of simd.hpp do not have ---------------------------------------------------------------

namespace detail {

/// a / b.
BDSM_ALWAYS_INLINE Eight::Half quotient(Eight::Half a, Eight::Half b) noexcept {
#if defined(BDSM_SIMD_BACKEND_NEON)
  return {vdivq_f32(a.v, b.v)};
#elif defined(BDSM_SIMD_BACKEND_X86)
  return {_mm_div_ps(a.v, b.v)};
#else
  for (int i = 0; i < 4; ++i) a.lane[i] /= b.lane[i];
  return a;
#endif
}

/// The square root of a, a >= 0.
BDSM_ALWAYS_INLINE Eight::Half square_root(Eight::Half a) noexcept {
#if defined(BDSM_SIMD_BACKEND_NEON)
  return {vsqrtq_f32(a.v)};
#elif defined(BDSM_SIMD_BACKEND_X86)
  return {_mm_sqrt_ps(a.v)};
#else
  for (int i = 0; i < 4; ++i) a.lane[i] = std::sqrt(a.lane[i]);
  return a;
#endif
}

/// The four signed numbers of 16 bits at p, as floats: exact.
BDSM_ALWAYS_INLINE Eight::Half four_from_16_bits(const std::byte* p) noexcept {
#if defined(BDSM_SIMD_BACKEND_NEON)
  return {vcvtq_f32_s32(vmovl_s16(vreinterpret_s16_u8(vld1_u8(reinterpret_cast<const std::uint8_t*>(p)))))};
#elif defined(BDSM_SIMD_BACKEND_X86)
  const __m128i x = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(p));
  return {
      _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(x, x), 16))};  // each in the upper half, then down
#else
  std::int16_t x[4];
  std::memcpy(x, p, sizeof x);
  Eight::Half a;
  for (int i = 0; i < 4; ++i) a.lane[i] = static_cast<float>(x[i]);
  return a;
#endif
}

/// Four rows of four turned into columns: afterwards lane j of row i is what lane i of row j was.
BDSM_ALWAYS_INLINE void turn_four(Eight::Half& a, Eight::Half& b, Eight::Half& c, Eight::Half& d) noexcept {
#if defined(BDSM_SIMD_BACKEND_NEON)
  // First pairs of neighbors, (a0 b0 a2 b2) and (a1 b1 a3 b3), then pairs of pairs.
  const float64x2_t p = vreinterpretq_f64_f32(vtrn1q_f32(a.v, b.v));
  const float64x2_t q = vreinterpretq_f64_f32(vtrn2q_f32(a.v, b.v));
  const float64x2_t r = vreinterpretq_f64_f32(vtrn1q_f32(c.v, d.v));
  const float64x2_t s = vreinterpretq_f64_f32(vtrn2q_f32(c.v, d.v));
  a.v = vreinterpretq_f32_f64(vtrn1q_f64(p, r));
  b.v = vreinterpretq_f32_f64(vtrn1q_f64(q, s));
  c.v = vreinterpretq_f32_f64(vtrn2q_f64(p, r));
  d.v = vreinterpretq_f32_f64(vtrn2q_f64(q, s));
#elif defined(BDSM_SIMD_BACKEND_X86)
  _MM_TRANSPOSE4_PS(a.v, b.v, c.v, d.v);
#else
  Eight::Half* const row[4] = {&a, &b, &c, &d};
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < i; ++j) {
      const float x = row[i]->lane[j];
      row[i]->lane[j] = row[j]->lane[i];
      row[j]->lane[i] = x;
    }
#endif
}

}  // namespace detail

/// a / b.
BDSM_ALWAYS_INLINE Eight operator/(Eight a, Eight b) noexcept {
  return {detail::quotient(a.low, b.low), detail::quotient(a.high, b.high)};
}
/// The square roots of numbers that are not negative.
BDSM_ALWAYS_INLINE Eight root(Eight a) noexcept {
  return {detail::square_root(a.low), detail::square_root(a.high)};
}
/// The eight signed numbers of 16 bits at p, as floats: exact.
BDSM_ALWAYS_INLINE Eight from_16_bits(const std::byte* p) noexcept {
  return {detail::four_from_16_bits(p), detail::four_from_16_bits(p + 4 * sizeof(std::int16_t))};
}

/// Eight rows of eight turned into columns, in place: afterwards lane j of x[i] is what lane i of x[j] was.
BDSM_ALWAYS_INLINE void rows_to_columns(Eight (&x)[8]) noexcept {
  // In quarters: each is turned by itself, and the two off the diagonal change places.
  detail::turn_four(x[0].low, x[1].low, x[2].low, x[3].low);
  detail::turn_four(x[4].high, x[5].high, x[6].high, x[7].high);
  detail::turn_four(x[0].high, x[1].high, x[2].high, x[3].high);
  detail::turn_four(x[4].low, x[5].low, x[6].low, x[7].low);
  for (int i = 0; i < 4; ++i) {
    const Eight::Half upper = x[i].high;
    x[i].high = x[i + 4].low;
    x[i + 4].low = upper;
  }
}

// -- Functions ----------------------------------------------------------------------------------------------

/// The whole number nearest to x, |x| < 2^22. A float near 1.5 x 2^23 has no room for anything behind the
/// point, so adding that much rounds, and taking it away again leaves the rounded number.
BDSM_ALWAYS_INLINE Eight nearest(Eight x) noexcept {
  const Eight big = Eight::of(12582912.0F);
  return (x + big) - big;
}

namespace detail {
/// sin(2 pi z) for |z| <= 1/4, 5e-8 off at most: z times the polynomial in z^2 of this length whose largest
/// error is the least (fitted on 2026-12-25).
BDSM_ALWAYS_INLINE Eight sine_of_a_quarter(Eight z) noexcept {
  const Eight y = z * z;
  Eight p = Eight::of(39.536705F);
  p = fmadd(p, y, Eight::of(-76.5497818F));
  p = fmadd(p, y, Eight::of(81.6010056F));
  p = fmadd(p, y, Eight::of(-41.3416557F));
  p = fmadd(p, y, Eight::of(6.28318501F));
  return z * p;
}
}  // namespace detail

/// Sine and cosine of 2 pi x, x in turns, |x| < 1e4: to 2e-7, beside what x itself was rounded by.
///
/// A sine repeats after a turn and changes its sign after half a one. So with k the nearest whole number of
/// half turns, z = x - k/2 lies within a quarter of a turn of zero, and sin(2 pi x) = (-1)^k sin(2 pi z). The
/// cosine is the sine a quarter of a turn away.
BDSM_ALWAYS_INLINE void sine_and_cosine(Eight x, Eight& sine, Eight& cosine) noexcept {
  // Within half a turn of zero first. Then k is -1, 0 or 1, and (-1)^k is 1 - 2 k^2.
  const Eight u = x - nearest(x);
  const Eight k = nearest(u + u);
  const Eight sign = fmadd(-(k + k), k, Eight::of(1.0F));
  sine = sign * detail::sine_of_a_quarter(fmadd(Eight::of(-0.5F), k, u));
  // cos(2 pi u) = sin(2 pi (1/4 - |u|)), and that angle is within a quarter of a turn already.
  cosine = detail::sine_of_a_quarter(Eight::of(0.25F) - abs(u));
}

/// e^x for -3.2 <= x <= 1, to 1.1e-6 of itself: the eighth power of a polynomial for e^(x/8).
BDSM_ALWAYS_INLINE Eight exponential(Eight x) noexcept {
  const Eight y = x * Eight::of(0.125F);
  Eight p = Eight::of(0.00724493247F);  // fitted on -0.4 <= y <= 0.125, 3e-8 off at most (2026-12-25)
  p = fmadd(p, y, Eight::of(0.0414194986F));
  p = fmadd(p, y, Eight::of(0.166669309F));
  p = fmadd(p, y, Eight::of(0.500004888F));
  p = fmadd(p, y, Eight::of(1.00000012F));
  p = fmadd(p, y, Eight::of(1.0F));
  p = p * p;
  p = p * p;
  return p * p;
}

}  // namespace bdsm::output
