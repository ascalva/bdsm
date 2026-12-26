// -- Output / mic kernels: the loops themselves -------------------------------------------------------------
// OBJECT:    the bodies of mic_kernels.hpp's five loops.
// INVARIANT: that header's.
// ENFORCED:  that header's.
// SEE:       mic_kernels.hpp (what each loop gives, and how the matrices lie in memory).
//
// How each loop is written: as many sums at a time as the processor has registers for, because one product
// takes several cycles to come out and a sum that waits for the last one stands still in the meantime.

#include "bdsm/output/mic_kernels.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

#include "bdsm/output/mic_vector.hpp"

namespace bdsm::output {

// ===========================================================================================================
// Blocks of 16 bits
// ===========================================================================================================

namespace {

/// Sums of products of the real and imaginary parts of a matrix (first letter) and a vector (second), over
/// the columns, for eight rows. They are put together only at the end.
struct FourSums {
  Eight rr = Eight::zero(), ii = Eight::zero(), ri = Eight::zero(), ir = Eight::zero();
  /// One more column, which lies at p.
  BDSM_ALWAYS_INLINE void add(const std::byte* p, float vr, float vi) noexcept {
    const Eight re = from_16_bits(p), im = from_16_bits(p + Blocks16::kColumn / 2);
    const Eight r = Eight::of(vr), i = Eight::of(vi);
    rr = fmadd(re, r, rr), ii = fmadd(im, i, ii);
    ri = fmadd(re, i, ri), ir = fmadd(im, r, ir);
  }
};

}  // namespace

/// Block after block, column after column, in the order in which the numbers lie: the processor reads ahead.
void multiply(const Blocks16& m, const float* BDSM_RESTRICT xr, const float* BDSM_RESTRICT xi,
              float* BDSM_RESTRICT yr, float* BDSM_RESTRICT yi) noexcept {
  const std::byte* p = m.numbers;
  for (int b = 0; b < m.blocks; ++b) {
    FourSums even, odd;  // two columns at a time
    int c = 0;
    for (; c + 1 < m.columns; c += 2, p += 2 * Blocks16::kColumn) {
      even.add(p, xr[c], xi[c]);
      odd.add(p + Blocks16::kColumn, xr[c + 1], xi[c + 1]);
    }
    if (c < m.columns) even.add(p, xr[c], xi[c]), p += Blocks16::kColumn;
    const Eight step = Eight::of(m.step[b]);
    (step * ((even.rr + odd.rr) - (even.ii + odd.ii))).store(yr + 8 * b);
    (step * ((even.ri + odd.ri) + (even.ir + odd.ir))).store(yi + 8 * b);
  }
}

// ===========================================================================================================
// Bytes
// ===========================================================================================================

namespace {

// A product in 8 bits is summed in 32: one term is at most 127 |x|, and choose() makes the numbers x so small
// that the sum of all their sizes, times 127, stays below 2^31. And none may leave 16 bits.
constexpr float kMostSum = 1.6e7F;       ///< 2^31 / 127 is 1.69e7
constexpr float kMostNumber = 32000.0F;  ///< 2^15 is 32768

/// Sizes in steps of 1.5 dB: the number of the step that a positive float lies in, from the bits of its
/// exponent and the first bit behind them (so half of the steps are 1.76 dB and half of them 1.25).
int step_of(float x) noexcept { return static_cast<int>(std::bit_cast<std::uint32_t>(x) >> 22); }
/// The least number of a step.
float least_of(int step) noexcept { return std::bit_cast<float>(static_cast<std::uint32_t>(step) << 22); }

/// The size below which the columns of `energy` bring together less than about `share` of `whole`, their sum.
/// It is read off a count of every fifth column in 64 steps down from the whole.
float limit_of(const float* energy, int columns, float whole, float share) noexcept {
  constexpr int kSteps = 64, kEvery = 5;
  float in[kSteps] = {};  // the energy of the counted columns in each step
  const int top = step_of(whole);
  for (int c = 0; c < columns; c += kEvery)
    in[std::clamp(top - step_of(energy[c]), 0, kSteps - 1)] += energy[c];
  float left_out = 0.0F;
  int s = kSteps - 1;
  while (s > 0 && kEvery * (left_out + in[s]) < share * whole) left_out += in[s--];
  return least_of(top - s);
}

}  // namespace

/// Three times over the columns: what each brings, which ones stay, and their numbers in 16 bits.
void choose(const float* xr, const float* xi, const float* power, const float* scale, int columns,
            float share, float* energy, Chosen& to) noexcept {
  to.count = 0;
  to.back = 0.0F;
  // 1. What each column brings, and all of them.
  Eight sum = Eight::zero();
  for (int c = 0; c < columns; c += 8) {
    const Eight a = Eight::load(xr + c), b = Eight::load(xi + c);
    const Eight e = fmadd(a, a, b * b) * Eight::load(power + c);
    e.store(energy + c);
    sum = sum + e;
  }
  float lane[8], whole = 0.0F;
  sum.store(lane);
  for (const float x : lane) whole += x;
  if (!(whole > 0.0F)) return;  // silence: nothing matters
  const float limit = limit_of(energy, columns, whole, share);

  // 2. Which ones. Every column's number is written, and the next one takes its place if it does not count.
  //    So there is no branch, whose outcome the processor could not foresee.
  int k = 0;
  for (int c = 0; c < columns; ++c) {
    to.column[k] = static_cast<std::uint16_t>(c);
    k += energy[c] >= limit ? 1 : 0;
  }
  // 3. How large their numbers are, so that they fill their 16 bits as well as they can.
  float total = 0.0F, most = 0.0F;
  for (int i = 0; i < k; ++i) {
    const int c = to.column[i];
    const float re = std::abs(xr[c] * scale[c]), im = std::abs(xi[c] * scale[c]);
    total += re + im;
    most = std::max(most, std::max(re, im));
  }
  if (!(total > 0.0F)) return;  // energy, but no numbers: a scale of zero
  const float up = std::min(kMostSum / total, kMostNumber / most);
  for (int i = 0; i < k; ++i) {
    const int c = to.column[i];
    to.number[2 * i] = static_cast<std::int16_t>(std::lrintf(xr[c] * scale[c] * up));
    to.number[2 * i + 1] = static_cast<std::int16_t>(std::lrintf(xi[c] * scale[c] * up));
  }
  to.count = k;
  to.back = 1.0F / up;
}

namespace {

/// The sums over the chosen columns for the sixteen rows of one tile, in whole numbers.
struct TileSums {
  std::int32_t re[16], im[16];  ///< the real and the imaginary part of each row
};

#if defined(BDSM_SIMD_BACKEND_NEON)

/// The sums of one tile whose first column lies at `tile`.
TileSums sum_tile(const std::int8_t* tile, const Chosen& x) noexcept {
  // Eight registers for the even columns and eight for the odd ones: real parts of 4 x 4 rows, then the
  // imaginary ones.
  int32x4_t s[2][8];
  for (auto& half : s)
    for (int32x4_t& v : half) v = vdupq_n_s32(0);
  // One column: v holds its number at the lanes R and I.
  const auto add = [](int32x4_t(&q)[8], const std::int8_t* p, int16x4_t v) noexcept {
    const int8x16_t r = vld1q_s8(p), i = vld1q_s8(p + 16);
    const int16x8_t r0 = vmovl_s8(vget_low_s8(r)), r1 = vmovl_high_s8(r);
    const int16x8_t i0 = vmovl_s8(vget_low_s8(i)), i1 = vmovl_high_s8(i);
    q[0] = vmlsl_lane_s16(vmlal_lane_s16(q[0], vget_low_s16(r0), v, 0), vget_low_s16(i0), v, 1);
    q[1] = vmlsl_high_lane_s16(vmlal_high_lane_s16(q[1], r0, v, 0), i0, v, 1);
    q[2] = vmlsl_lane_s16(vmlal_lane_s16(q[2], vget_low_s16(r1), v, 0), vget_low_s16(i1), v, 1);
    q[3] = vmlsl_high_lane_s16(vmlal_high_lane_s16(q[3], r1, v, 0), i1, v, 1);
    q[4] = vmlal_lane_s16(vmlal_lane_s16(q[4], vget_low_s16(i0), v, 0), vget_low_s16(r0), v, 1);
    q[5] = vmlal_high_lane_s16(vmlal_high_lane_s16(q[5], i0, v, 0), r0, v, 1);
    q[6] = vmlal_lane_s16(vmlal_lane_s16(q[6], vget_low_s16(i1), v, 0), vget_low_s16(r1), v, 1);
    q[7] = vmlal_high_lane_s16(vmlal_high_lane_s16(q[7], i1, v, 0), r1, v, 1);
  };
  constexpr int kAhead = 32;  // columns: they lie far apart, so the processor is told in time what comes
  int c = 0;
  for (; c + 1 < x.count; c += 2) {
    if (c + kAhead + 1 < x.count) {
      __builtin_prefetch(tile + Tiles8::kColumn * x.column[c + kAhead]);
      __builtin_prefetch(tile + Tiles8::kColumn * x.column[c + kAhead + 1]);
    }
    const int16x4_t v = vld1_s16(x.number + 2 * c);
    add(s[0], tile + Tiles8::kColumn * x.column[c], v);
    add(s[1], tile + Tiles8::kColumn * x.column[c + 1], vext_s16(v, v, 2));  // the second pair in front
  }
  if (c < x.count) {
    const std::int16_t pair[4] = {x.number[2 * c], x.number[2 * c + 1], 0, 0};
    add(s[0], tile + Tiles8::kColumn * x.column[c], vld1_s16(pair));
  }
  TileSums out;
  for (int k = 0; k < 4; ++k) {
    vst1q_s32(out.re + 4 * k, vaddq_s32(s[0][k], s[1][k]));
    vst1q_s32(out.im + 4 * k, vaddq_s32(s[0][4 + k], s[1][4 + k]));
  }
  return out;
}

#else

/// The sums of one tile whose first column lies at `tile`: the same whole numbers as above, in plain C++.
TileSums sum_tile(const std::int8_t* tile, const Chosen& x) noexcept {
  TileSums s = {};
  for (int c = 0; c < x.count; ++c) {
    const std::int8_t* const p = tile + Tiles8::kColumn * x.column[c];
    const std::int32_t re = x.number[2 * c], im = x.number[2 * c + 1];
    for (int r = 0; r < 16; ++r) s.re[r] += p[r] * re - p[16 + r] * im;
    for (int r = 0; r < 16; ++r) s.im[r] += p[16 + r] * re + p[r] * im;
  }
  return s;
}

#endif

}  // namespace

/// Tile after tile: each reads the chosen columns once, and its thirty-two sums fit the registers.
void multiply(const Tiles8& m, const Chosen& x, float* BDSM_RESTRICT yr, float* BDSM_RESTRICT yi) noexcept {
  // Bytes may be read as signed characters: std::int8_t is one.
  const auto* tile = reinterpret_cast<const std::int8_t*>(m.numbers);
  for (int t = 0; t < m.tiles; ++t, tile += Tiles8::kColumn * static_cast<std::size_t>(m.columns)) {
    const TileSums s = sum_tile(tile, x);
    for (int r = 0; r < 16; ++r) yr[16 * t + r] = static_cast<float>(s.re[r]) * x.back;
    for (int r = 0; r < 16; ++r) yi[16 * t + r] = static_cast<float>(s.im[r]) * x.back;
  }
}

// ===========================================================================================================
// Real matrices
// ===========================================================================================================

namespace {

/// N rows of C and V groups of eight columns: C += A B over `inner` columns of A. The sums stay in registers.
template <int N, int V>
void add_block(const float* a, std::size_t a_apart, const float* b, std::size_t b_apart, float* c,
               std::size_t c_apart, int inner) noexcept {
  Eight s[N][V];
  for (auto& row : s)
    for (Eight& x : row) x = Eight::zero();
  for (int k = 0; k < inner; ++k, b += b_apart)
    for (int r = 0; r < N; ++r) {
      const Eight x = Eight::of(a[static_cast<std::size_t>(r) * a_apart + static_cast<std::size_t>(k)]);
      for (int v = 0; v < V; ++v) s[r][v] = fmadd(x, Eight::load(b + 8 * v), s[r][v]);
    }
  for (int r = 0; r < N; ++r)
    for (int v = 0; v < V; ++v) {
      float* const to = c + static_cast<std::size_t>(r) * c_apart + 8 * v;
      (Eight::load(to) + s[r][v]).store(to);
    }
}

/// All rows for V groups of eight columns: six rows at a time, then the rest one by one.
template <int V>
void add_columns(Rows a, const float* b, std::size_t b_apart, float* c, std::size_t c_apart, int rows,
                 int inner) noexcept {
  constexpr int kAtOnce = 6;  // times V times two registers are the sums; the rest holds a row of B
  int r = 0;
  for (; r + kAtOnce <= rows; r += kAtOnce)
    add_block<kAtOnce, V>(a.first + static_cast<std::size_t>(r) * a.apart, a.apart, b, b_apart,
                          c + static_cast<std::size_t>(r) * c_apart, c_apart, inner);
  for (; r < rows; ++r)
    add_block<1, V>(a.first + static_cast<std::size_t>(r) * a.apart, a.apart, b, b_apart,
                    c + static_cast<std::size_t>(r) * c_apart, c_apart, inner);
}

}  // namespace

/// Cut so that what is read again and again stays in the first cache: a stretch of B's rows, two groups of
/// eight columns wide, for all rows of A.
void add_product(Rows a, Rows b, float* c, std::size_t apart, int rows, int inner, int eights) noexcept {
  constexpr int kDeep = 256;  // rows of B at a time: as many as the first cache holds of one pair of columns
  for (int k = 0; k < inner; k += kDeep) {
    const int deep = std::min(kDeep, inner - k);
    const Rows part{a.first + k, a.apart};
    const float* const from = b.first + static_cast<std::size_t>(k) * b.apart;
    int v = 0;
    for (; v + 2 <= eights; v += 2) add_columns<2>(part, from + 8 * v, b.apart, c + 8 * v, apart, rows, deep);
    if (v < eights) add_columns<1>(part, from + 8 * v, b.apart, c + 8 * v, apart, rows, deep);
  }
}

// ===========================================================================================================
// Sums over sines
// ===========================================================================================================

/// The transform's tables, and one angle for each of its bins.
Status SineSums::init(Arena& arena, int n) noexcept {
  const Status made = fft_.init(arena, n);
  if (made != Status::ok) return made;
  const auto angle = arena.alloc<float>(static_cast<std::size_t>(n + 2));
  if (arena.failed()) return Status::out_of_memory;
  constexpr double kPi = 3.14159265358979323846;
  for (int k = 0; k <= n / 2; ++k) {
    angle[static_cast<std::size_t>(2 * k)] = static_cast<float>(std::cos(kPi * k / (2.0 * n)));
    angle[static_cast<std::size_t>(2 * k + 1)] = static_cast<float>(std::sin(kPi * k / (2.0 * n)));
  }
  angle_ = angle.data();
  return Status::ok;
}

/// Another order and other signs, the transform, and a turn by a quarter of a bin for each sum.
void SineSums::run(const float* BDSM_RESTRICT x, float* BDSM_RESTRICT s, int most,
                   float* BDSM_RESTRICT work) const noexcept {
  const int n = cells(), half = n / 2;
  float *const v = work, *const re = v + 8 * n, *const im = re + 8 * (half + 1),
               *const rest = im + 8 * (half + 1);
  // The even cells forwards, the odd ones backwards from the end, with their sign turned.
  for (int i = 0; i < half; ++i) {
    Eight::load(x + 16 * i).store(v + 8 * i);
    (-Eight::load(x + 16 * i + 8)).store(v + 8 * (n - 1 - i));
  }
  fft_.forward(v, re, im, rest);
  // With V the transform and a = pi k / (2 n): S[k] = sin(a) Re V[k] - cos(a) Im V[k] for k up to n/2, and
  // the rest from V's other half, which is its mirror image: S[n - k] = cos(a) Re V[k] + sin(a) Im V[k].
  for (int j = 1; j <= std::min(most, half); ++j) {
    const Eight c = Eight::of(angle_[2 * j]), d = Eight::of(angle_[2 * j + 1]);
    fmadd(d, Eight::load(re + 8 * j), -(c * Eight::load(im + 8 * j))).store(s + 8 * j);
  }
  for (int j = half + 1; j <= most; ++j) {
    const int k = n - j;
    const Eight c = Eight::of(angle_[2 * k]), d = Eight::of(angle_[2 * k + 1]);
    fmadd(c, Eight::load(re + 8 * k), d * Eight::load(im + 8 * k)).store(s + 8 * j);
  }
}

}  // namespace bdsm::output
