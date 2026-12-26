#pragma once
// -- Linear algebra / DenseStrips: one copy of a matrix for both of its products ----------------------------
// OBJECT:    a dense matrix A of any shape, laid out in strips of up to 28 rows, with y = A x and y = A^T x
//            from the same copy of its numbers.
// INVARIANT: each number of a product is a sum in one fixed order, which does not depend on the vectors'
//            width; the storage is the caller's and nothing is allocated.
// ENFORCED:  test: test_dense_strips.cpp (every shape up to 90 x 12 against the plain sums, in whole numbers,
//            where any order gives the same); static: BDSM_NONBLOCKING, by -Werror=function-effects in the
//            tests where the compiler has it.
// SEE:       assemblies/live_body.hpp (its user: how the points of a bridge move with its rows, and strings'
//            ends with the points); symmetric_strips.hpp (a symmetric matrix, of which half is stored).
//
// Whatever two parts of an instrument exchange goes both ways through the same numbers: if a row's speed
// moves a point by A_ij, a push on the point reaches the row by A_ij. So both products are wanted, one after
// the other, and two copies of A would only fill the cache.
//
// A strip is some neighboring rows, and lies in memory column by column:
//
//   y = A x      a strip's sums stay in registers from the first column to the last, each number of A times
//                its x_j, j ascending
//   y = A^T x    a column's numbers in the strip times the strip's own of x, in four partial sums over every
//                fourth row, joined in reduce_tree's order; then strip after strip
//
// How wide a strip is. A sum can take its next product only when it has the last one, some four steps later.
// So a strip needs 8 sums or more side by side, on vectors of two numbers 16 rows, or the machine waits: four
// rows take as long as sixteen. 28 rows are as many as leave registers for everything else. So the rows are
// cut into strips of 28 as long as 40 are left, and the last 32 or 36 go in two halves. Rows are filled up to
// a multiple of four with zeros.

#include <cstddef>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm::la {

/// Matrices of one shape in strips (the overview). It holds only the shape: a matrix is numbers() doubles of
/// the caller's.
class DenseStrips {
 public:
  static constexpr int kStrip = 28;  ///< the most rows of a strip; it has a multiple of kLane
  static constexpr int kLane = 4;    ///< rows are filled up to a multiple of this

  constexpr DenseStrips() noexcept = default;
  /// For matrices of that many rows and columns; none of either is allowed.
  constexpr DenseStrips(int rows, int columns) noexcept
      : rows_((rows + kLane - 1) / kLane * kLane), columns_(columns) {}

  /// The rows, filled up: a product A x has this many numbers, and so must an x that A^T is to take.
  [[nodiscard]] constexpr int rows() const noexcept { return rows_; }
  /// The columns.
  [[nodiscard]] constexpr int columns() const noexcept { return columns_; }
  /// How many numbers a matrix takes.
  [[nodiscard]] constexpr std::size_t numbers() const noexcept {
    return static_cast<std::size_t>(rows_) * static_cast<std::size_t>(columns_);
  }
  /// Where the number in row i and column j lies.
  [[nodiscard]] constexpr std::size_t place(int i, int j) const noexcept {
    int first = 0;  // of the strip's rows
    while (first + width(first) <= i) first += width(first);
    return static_cast<std::size_t>(first) * static_cast<std::size_t>(columns_) +
           static_cast<std::size_t>(j * width(first) + i - first);
  }

  /// y = A x: rows() numbers from columns() ones.
  void times(const double* BDSM_RESTRICT a, const double* BDSM_RESTRICT x,
             double* BDSM_RESTRICT y) const noexcept BDSM_NONBLOCKING {
    each_strip([&]<int W>(int first, std::integral_constant<int, W>) noexcept BDSM_NONBLOCKING {
      constexpr int J = W / kW;
      const double* BDSM_RESTRICT k = a + first * columns_;
      Vec sum[J];
      for (Vec& s : sum) s = Vec::zero();
      for (int j = 0; j < columns_; ++j, k += W) {
        const Vec by = Vec::broadcast(x[j]);
        BDSM_SIMD_UNROLL
        for (int n = 0; n < J; ++n) sum[n] = simd::fmadd(Vec::load(k + n * kW), by, sum[n]);
      }
      for (int n = 0; n < J; ++n) simd::store(y + first + n * kW, sum[n]);
    });
  }

  /// y = A^T x: columns() numbers from rows() ones, zeros in those that fill the rows up.
  void transposed(const double* BDSM_RESTRICT a, const double* BDSM_RESTRICT x,
                  double* BDSM_RESTRICT y) const noexcept BDSM_NONBLOCKING {
    for (int j = 0; j < columns_; ++j) y[j] = 0.0;
    each_strip([&]<int W>(int first, std::integral_constant<int, W>) noexcept BDSM_NONBLOCKING {
      constexpr int J = W / kW, L = kLane / kW;
      const double* BDSM_RESTRICT k = a + first * columns_;
      Vec own[J];
      for (int n = 0; n < J; ++n) own[n] = Vec::load(x + first + n * kW);
      for (int j = 0; j < columns_; ++j, k += W) {
        Vec dot[L];
        for (Vec& d : dot) d = Vec::zero();
        BDSM_SIMD_UNROLL
        for (int n = 0; n < J; ++n) dot[n % L] = simd::fmadd(Vec::load(k + n * kW), own[n], dot[n % L]);
        y[j] += simd::reduce_tree(dot);
      }
    });
  }

 private:
  /// The widest vector for four neighboring rows.
  using Vec = simd::vec<double, simd::chunk_width<double, kLane>()>;
  static constexpr int kW = Vec::width;  ///< its numbers

  /// How many rows the strip has that begins at row `first` (the overview).
  [[nodiscard]] constexpr int width(int first) const noexcept {
    const int left = rows_ - first;
    if (left <= kStrip) return left;
    return left < kStrip + 12 ? (left / 2 + kLane - 1) / kLane * kLane : kStrip;
  }
  /// op(its first row, W) for every strip, W its rows as a number that the compiler knows, so that its sums
  /// stay in registers.
  template <class Op>
  BDSM_ALWAYS_INLINE void each_strip(Op&& op) const noexcept BDSM_NONBLOCKING {
    for (int first = 0; first < rows_; first += width(first)) switch (width(first)) {
        case 4:
          op(first, std::integral_constant<int, 4>{});
          break;
        case 8:
          op(first, std::integral_constant<int, 8>{});
          break;
        case 12:
          op(first, std::integral_constant<int, 12>{});
          break;
        case 16:
          op(first, std::integral_constant<int, 16>{});
          break;
        case 20:
          op(first, std::integral_constant<int, 20>{});
          break;
        case 24:
          op(first, std::integral_constant<int, 24>{});
          break;
        default:
          op(first, std::integral_constant<int, kStrip>{});
      }
  }

  int rows_ = 0;     ///< filled up
  int columns_ = 0;  ///< as given
};

}  // namespace bdsm::la
