#pragma once
// ModeColumn: one per-mode column of a ModalBank (q, v, dv, dk, cq, y0, mass, stiff, diss, or a
// port's weights), as the bank and its friends address it: the strided per-string accessor of
// ADR-0003 6.3. The modes are stored in chunks of kModeChunk consecutive modes, chunk c of the
// column chunk_stride() elements after chunk c - 1, so mode n is at
//
//   data()[(n / kModeChunk) chunk_stride + n % kModeChunk] = data()[n + (n / kModeChunk) gap],
//
// gap = chunk_stride - kModeChunk. A chunk stride of kModeChunk (gap 0) is a contiguous column:
// an arena bank's, and every StringLayout string's in the contiguous layout. A layout that stores
// each 4-mode chunk of a segment as one block of several columns (ADR-0003 6.3, P5b) gives its
// strings' banks the block's stride, and every per-mode access below keeps working.
//
// Every per-mode access of a bank's column goes through operator[]; data() is the base pointer the
// mode kernels take, which read a contiguous column (contiguous(): mode n at data()[n]). The
// addressing computes no floating-point value: a column read through it holds the same bits.
//
// column_dot(a, b, n) is simd::dot over two columns: the same eight lanes (mode i on lane i % 8, the
// tail's modes continuing the lanes), the same multiply-adds and the same pairwise tree, so it
// returns simd::dot's bits on the same values, whatever the strides.

#include <cstddef>
#include <span>

#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/simd/simd.hpp"

namespace pm {

/// Modes per storage chunk of a mode column (ModeColumn): the unit of ADR-0003 6.3's block layout.
inline constexpr std::size_t kModeChunk = 4;

template <class T>
class ModeColumn {
 public:
  constexpr ModeColumn() noexcept = default;
  /// The column at p whose chunks of kModeChunk modes lie chunk_stride elements apart
  /// (chunk_stride >= kModeChunk; kModeChunk: contiguous).
  constexpr explicit ModeColumn(T* p, std::size_t chunk_stride = kModeChunk) noexcept
      : p_(p), gap_(chunk_stride - kModeChunk) {}
  /// A contiguous column over s's elements.
  constexpr explicit ModeColumn(std::span<T> s) noexcept : p_(s.data()) {}

  /// Mode n's element.
  [[nodiscard]] constexpr T& operator[](std::size_t n) const noexcept PM_NONBLOCKING {
    return p_[n + (n / kModeChunk) * gap_];
  }
  /// The base pointer: mode 0's element. The mode kernels read data()[n] for mode n, which holds
  /// only for a contiguous column.
  [[nodiscard]] constexpr T* data() const noexcept PM_NONBLOCKING { return p_; }
  /// Elements from one chunk of kModeChunk modes to the next.
  [[nodiscard]] constexpr std::size_t chunk_stride() const noexcept PM_NONBLOCKING {
    return kModeChunk + gap_;
  }
  /// Whether mode n is at data()[n] for every n.
  [[nodiscard]] constexpr bool contiguous() const noexcept PM_NONBLOCKING { return gap_ == 0; }

  /// Elements from data() to one past mode n - 1's at chunk stride s: the extent of n modes.
  [[nodiscard]] static constexpr std::size_t extent(std::size_t n, std::size_t s) noexcept {
    return n == 0 ? 0 : (n - 1) / kModeChunk * s + (n - 1) % kModeChunk + 1;
  }

 private:
  T* p_ = nullptr;
  std::size_t gap_ = 0;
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
