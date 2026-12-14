#pragma once
// ModeColumn: one per-mode column of a ModalBank (q, v, dv, dk, cq, y0, mass, stiff, diss, or a
// port's weights), as the bank and its friends address it: the strided per-string accessor of
// ADR-0003 6.3. The modes are stored in chunks of chunk() consecutive modes (a power of two,
// kModeChunk by default), chunk c of the column chunk_stride() elements after chunk c - 1, so
// mode n is at
//
//   data()[(n / chunk) chunk_stride + n % chunk] = data()[n + (n / chunk) gap],
//
// gap = chunk_stride - chunk. A gap of 0 is a contiguous column: an arena bank's. StringLayout
// stores each chunk of a segment (the fused kernels' chunk: 8 modes for one or two ports, 4 for
// three or four) as one block of several columns (ADR-0003 6.3), and gives its strings' banks
// the block's stride, so every per-mode access below keeps working on them.
//
// Every per-mode access of a bank's column goes through operator[]; data() is the base pointer the
// mode kernels take, which read a contiguous column (contiguous(): mode n at data()[n]). The
// addressing computes no floating-point value: a column read through it holds the same bits.
//
// column_dot(a, b, n) is simd::dot over two columns: the same eight lanes (mode i on lane i % 8, the
// tail's modes continuing the lanes), the same multiply-adds and the same pairwise tree, so it
// returns simd::dot's bits on the same values, whatever the strides, a NaN compared as a NaN (where
// two NaNs meet, which one survives, sign and payload, depends on operand order, which a compiler
// may swap: pm/simd/simd.hpp, "Bits"). It reads chunk-wise (decided on 2026-12-13,
// docs/PROGRESS.md, P5b's question 9): a bank's columns hold each lane vector's eight modes as two
// runs of four consecutive elements at fixed offsets (a chunk of eight is one lane vector, two
// chunks of four make one), so its loop is simd::dot's vector loop, where reading each mode
// through the addressing had left it scalar.

#include <cstddef>
#include <cstdint>
#include <span>

#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/simd/simd.hpp"

namespace pm {

/// Modes per storage chunk of a mode column (ModeColumn) unless it says otherwise.
inline constexpr std::size_t kModeChunk = 4;

/// A ModeColumn's addressing without its base pointer: mode n at (*this)(n) elements from it.
/// Every column of a StringLayout string's blocks shares it.
struct ModeOffsets {
  std::size_t gap = 0;
  unsigned shift = 2;  ///< log2 of the chunk
  [[nodiscard]] constexpr std::size_t operator()(std::size_t n) const noexcept PM_NONBLOCKING {
    return n + (n >> shift) * gap;
  }
};

template <class T>
class ModeColumn {
 public:
  /// The largest gap a column takes (chunk_stride - chunk).
  static constexpr std::size_t kMaxGap = 0xffffffffu;

  constexpr ModeColumn() noexcept = default;
  /// The column at p whose chunks of `chunk` modes (a power of two) lie chunk_stride elements
  /// apart (chunk <= chunk_stride <= chunk + kMaxGap; chunk_stride == chunk: contiguous).
  constexpr ModeColumn(T* p, std::size_t chunk_stride, std::size_t chunk = kModeChunk) noexcept
      : p_(p), gap_(static_cast<std::uint32_t>(chunk_stride - chunk)), shift_(log2(chunk)) {}
  /// A contiguous column over s's elements.
  constexpr explicit ModeColumn(std::span<T> s) noexcept : p_(s.data()) {}

  /// Mode n's element.
  [[nodiscard]] constexpr T& operator[](std::size_t n) const noexcept PM_NONBLOCKING {
    return p_[n + (n >> shift_) * gap_];
  }
  /// The base pointer: mode 0's element (the mode kernels' base, with offsets()).
  [[nodiscard]] constexpr T* data() const noexcept PM_NONBLOCKING { return p_; }
  /// Modes per chunk.
  [[nodiscard]] constexpr std::size_t chunk() const noexcept PM_NONBLOCKING {
    return std::size_t{1} << shift_;
  }
  /// Elements from one chunk to the next.
  [[nodiscard]] constexpr std::size_t chunk_stride() const noexcept PM_NONBLOCKING { return chunk() + gap_; }
  /// Mode n's offset from data(), for every n.
  [[nodiscard]] constexpr ModeOffsets offsets() const noexcept PM_NONBLOCKING { return {gap_, shift_}; }
  /// Whether mode n is at data()[n] for every n.
  [[nodiscard]] constexpr bool contiguous() const noexcept PM_NONBLOCKING { return gap_ == 0; }

  /// Elements from data() to one past mode n - 1's, in chunks of `chunk` modes at chunk stride s:
  /// the extent of n modes.
  [[nodiscard]] static constexpr std::size_t extent(std::size_t n, std::size_t s,
                                                    std::size_t chunk = kModeChunk) noexcept {
    return n == 0 ? 0 : (n - 1) / chunk * s + (n - 1) % chunk + 1;
  }

 private:
  static constexpr unsigned log2(std::size_t chunk) noexcept {
    unsigned k = 0;
    while ((std::size_t{1} << (k + 1)) <= chunk) ++k;
    return k;
  }

  T* p_ = nullptr;
  std::uint32_t gap_ = 0;
  unsigned shift_ = 2;
};

/// How a loop over a bank's modes reads its columns, chosen once per loop
/// (ModalBank::with_modes): ContiguousModes reads mode n at data()[n], for columns known to be
/// contiguous, so that the loop compiles to plain array indexing (and vectorizes as before);
/// AnyModes reads through each column's chunk stride. The compiler cannot keep a per-access
/// fast path: it folds `contiguous() ? data()[n] : c[n]` into the strided form, which equals
/// the first when the stride is kModeChunk (measured: +7-11% on the sub-stepped keys' loops).
/// RunModes, the blocked form's (ModalBank::with_mode_runs), reads one run of a chunk's modes.
struct ContiguousModes {
  template <class T>
  PM_ALWAYS_INLINE constexpr T& operator()(const ModeColumn<T>& c,
                                           std::size_t n) const noexcept PM_NONBLOCKING {
    return c.data()[n];
  }
};
struct AnyModes {
  template <class T>
  PM_ALWAYS_INLINE constexpr T& operator()(const ModeColumn<T>& c,
                                           std::size_t n) const noexcept PM_NONBLOCKING {
    return c[n];
  }
};
/// The access of with_modes' blocked form (ModalBank::with_mode_runs) in one run of modes that
/// starts at mode i0 and lies at consecutive elements of every column (in one chunk of a column in
/// blocks): mode n at n - i0 elements past the run's first, which each column gives once, so that
/// a loop over the run reads every column from one element, as ContiguousModes does, instead of
/// finding each mode's chunk (AnyModes).
struct RunModes {
  std::size_t i0 = 0;  ///< the run's first mode
  template <class T>
  PM_ALWAYS_INLINE constexpr T& operator()(const ModeColumn<T>& c,
                                           std::size_t n) const noexcept PM_NONBLOCKING {
    return (&c[i0])[n - i0];
  }
};

/// sum_i a[i] * b[i] over modes [0, n): simd::dot's eight interleaved partial sums (mode i on
/// lane i % 8) and its pairwise combination, through the columns' addressing. Equal to simd::dot
/// on the same values, bit for bit but for a NaN's sign and payload (a NaN compared as a NaN:
/// pm/simd/simd.hpp, "Bits"). Chunk-wise, on the columns a bank holds (contiguous, or in chunks
/// of four or eight modes): the eight modes of a lane vector (from a multiple of eight) lie
/// as two runs of four consecutive elements, the second offsets()(4) after the first, and each
/// lane vector offsets()(8) after the one before, so the loop reads lanes 0-3 and 4-7 as the SIMD
/// layer's vectors (pm/simd/simd.hpp: W lanes each, simd::chunk_width<T, 4>()) from two pointers it
/// moves by a constant: the vector loop simd::dot compiles to, the same modes on the same lanes,
/// one multiply-add each in mode order, the lanes combined by simd::reduce_tree, simd::dot's tree.
/// The tail (n % 8 modes) continues the lanes in scalar code from the same two runs. A column in
/// other chunks (fewer than four modes, or more than eight with a gap) reads every mode through
/// the addressing, in simd::dot's scalar order.
template <class T>
[[nodiscard]] PM_ALWAYS_INLINE T column_dot(ModeColumn<T> a, ModeColumn<T> b,
                                            std::size_t n) noexcept PM_NONBLOCKING {
  constexpr std::size_t L = simd::kLanes;
  constexpr std::size_t H = L / 2;  // a half lane vector: four modes, consecutive in each column
  constexpr int W = simd::chunk_width<T, static_cast<int>(H)>();
  constexpr int J = static_cast<int>(H) / W;  // vectors per half
  using V = simd::vec<T, W>;
  const auto in_halves = [](const ModeColumn<T>& c) noexcept PM_NONBLOCKING {
    return c.contiguous() || c.chunk() == H || c.chunk() == L;
  };
  T lanes[L];
  std::size_t i = 0;
  if (in_halves(a) && in_halves(b)) [[likely]] {
    const T* const pa = a.data();
    const T* const pb = b.data();
    const std::size_t ha = a.offsets()(H);  // lanes 4-7 from lanes 0-3
    const std::size_t hb = b.offsets()(H);
    const std::size_t sa = a.offsets()(L);  // one lane vector to the next
    const std::size_t sb = b.offsets()(L);
    std::size_t oa = 0;  // mode i's element in each column
    std::size_t ob = 0;
    V acc[2 * J];
    PM_SIMD_UNROLL
    for (int j = 0; j < 2 * J; ++j) acc[j] = V::zero();
    for (; i + L <= n; i += L, oa += sa, ob += sb) {
      PM_SIMD_UNROLL
      for (int j = 0; j < J; ++j)
        acc[j] = simd::fmadd(V::load(pa + oa + j * W), V::load(pb + ob + j * W), acc[j]);
      PM_SIMD_UNROLL
      for (int j = 0; j < J; ++j)
        acc[J + j] = simd::fmadd(V::load(pa + oa + ha + j * W), V::load(pb + ob + hb + j * W), acc[J + j]);
    }
    if (i == n) return simd::reduce_tree(acc);
    PM_SIMD_UNROLL
    for (int j = 0; j < 2 * J; ++j) simd::store(lanes + j * W, acc[j]);
    std::size_t l = 0;
    for (; l < H && i < n; ++l, ++i) lanes[l] = pm::fmadd(pa[oa + l], pb[ob + l], lanes[l]);
    for (; i < n; ++l, ++i) lanes[l] = pm::fmadd(pa[oa + ha + (l - H)], pb[ob + hb + (l - H)], lanes[l]);
  } else {
    for (T& x : lanes) x = T(0);
    for (; i + L <= n; i += L)
      for (std::size_t l = 0; l < L; ++l) lanes[l] = pm::fmadd(a[i + l], b[i + l], lanes[l]);
    for (std::size_t l = 0; i < n; ++i, ++l) lanes[l] = pm::fmadd(a[i], b[i], lanes[l]);
  }
  return simd::detail::tree<T, static_cast<int>(L)>(lanes);
}

}  // namespace pm
