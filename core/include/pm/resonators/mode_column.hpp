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
// returns simd::dot's bits on the same values, whatever the strides.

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

/// sum_i a[i] * b[i] over modes [0, n): simd::dot's eight interleaved partial sums (mode i on
/// lane i % 8) and its pairwise combination, through the columns' addressing. Equal to simd::dot
/// on the same values, bit for bit.
template <class T>
[[nodiscard]] inline T column_dot(ModeColumn<T> a, ModeColumn<T> b, std::size_t n) noexcept PM_NONBLOCKING {
  constexpr std::size_t L = simd::kLanes;
  T acc[L] = {};
  std::size_t i = 0;
  for (; i + L <= n; i += L)
    for (std::size_t l = 0; l < L; ++l) acc[l] = pm::fmadd(a[i + l], b[i + l], acc[l]);
  for (std::size_t l = 0; i < n; ++i, ++l) acc[l] = pm::fmadd(a[i], b[i], acc[l]);
  const T s01 = acc[0] + acc[1];
  const T s23 = acc[2] + acc[3];
  const T s45 = acc[4] + acc[5];
  const T s67 = acc[6] + acc[7];
  return (s01 + s23) + (s45 + s67);
}

}  // namespace pm
