#pragma once
// -- Linear algebra / symmetric matrices in strips: half of the numbers, and work that can be shared out ----
// OBJECT:    products y = M e with symmetric matrices of which one half is stored, cut into strips of 16
//            rows that several threads can take, each strip by itself.
// INVARIANT: every strip adds only to numbers of its own, and finish() joins them in one fixed order, so a
//            product has the same bits whoever takes which strip and in whatever order; the additions do not
//            depend on the vectors' width; the storage is the caller's and nothing is allocated.
// ENFORCED:  test: test_symmetric_strips.cpp (every size up to 70 rows against the plain product, in whole
//            numbers, where any order of the sums gives the same; strips in every order); static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests where the compiler has it.
// SEE:       assemblies/live_blocks.hpp (its user: what a push on the bridge does some samples later);
//            simd/simd.hpp (the vectors, reduce_tree); dense.hpp (solving equations).
//
// What a push at one place of a bridge does at another is what it does the other way round: M_ij = M_ji. So
// one half of the matrix says it all. Reading a number from memory costs more than the two multiplications
// that it is good for, so a product that takes each number once and uses it twice is almost twice as fast.
//
//             j ->                          strip s holds the rows i = 16 s, ..., 16 s + 15 up to the
//      |  D0                                diagonal: its columns j < 16 s, and the square D on the
//    i |  -- strip 1 -- D1                  diagonal, which is stored whole
//      v  -- strip 2 ------- D2
//
// With e_s the 16 numbers of e that belong to the strip's rows, the strip's two uses are
//
//   near:   y_i += sum_j K_ij e_j            for its own rows i, over every column j that it has
//   far:    y_j += sum_i K_ij (e_s)_i        for the columns j < 16 s: the other half, which nobody stored
//
// Two strips would write to the same y_j. So each keeps its far sums for itself, and finish() adds them up:
//
//   y_j = near_j + far_j of the next strip + ... + far_j of the last one.
//
// A strip lies in memory column by column, 16 numbers each. Then its near sums stay in registers from the
// first column to the last, and a column's far sum is one dot product.
//
// Two vectors e at once (V = 2) share the reading, which saves another eighth where the matrices lie in the
// second-level cache.
//
// The sums' order. near_i runs over j in ascending order; far_j adds the strip's rows four at a time, lane by
// lane, and joins the four in reduce_tree's order. Rows are filled up to a multiple of four with zeros.

#include <cstddef>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm::la {

/// Symmetric matrices of one size in strips (the overview). It holds only the sizes: a matrix is numbers()
/// doubles of the caller's, a product under way answers() doubles.
class SymmetricStrips {
 public:
  static constexpr int kStrip = 16;  ///< rows of a strip; the last one may have 4, 8 or 12
  static constexpr int kLane = 4;    ///< rows are filled up to a multiple of this

  constexpr SymmetricStrips() noexcept = default;
  /// For matrices with that many rows, at least 1.
  constexpr explicit SymmetricStrips(int rows) noexcept : rows_((rows + kLane - 1) / kLane * kLane) {}

  /// The rows, filled up: a vector e has this many numbers, zeros where no row is.
  [[nodiscard]] constexpr int rows() const noexcept { return rows_; }
  /// How many strips.
  [[nodiscard]] constexpr int strips() const noexcept { return (rows_ + kStrip - 1) / kStrip; }
  /// How many rows strip s has. The first is row s kStrip.
  [[nodiscard]] constexpr int rows_of(int s) const noexcept {
    return rows_ - s * kStrip < kStrip ? rows_ - s * kStrip : kStrip;
  }
  /// How many numbers strip s has: its share of the work.
  [[nodiscard]] constexpr int cost_of(int s) const noexcept { return (s * kStrip + rows_of(s)) * rows_of(s); }

  /// How many numbers a matrix takes.
  [[nodiscard]] constexpr std::size_t numbers() const noexcept {
    return start_of(strips() - 1) + static_cast<std::size_t>(cost_of(strips() - 1));
  }
  /// How many numbers a product takes until finish(): the near sums, then every strip's far ones.
  [[nodiscard]] constexpr std::size_t answers() const noexcept { return far_of(strips()); }

  /// The entry (i, j) of matrix m, which is the entry (j, i).
  [[nodiscard]] constexpr double number(const double* m, int i, int j) const noexcept {
    if (i < j) return number(m, j, i);
    const int s = i / kStrip;
    return m[start_of(s) + static_cast<std::size_t>(j * rows_of(s) + i % kStrip)];
  }
  /// Add x to the entries (i, j) and (j, i) of matrix m, once if they are the same one. Plan time.
  constexpr void add_to(double* m, int i, int j, double x) const noexcept {
    if (i < j) return add_to(m, j, i, x);
    const int s = i / kStrip;
    double* const k = m + start_of(s);
    k[j * rows_of(s) + i % kStrip] += x;
    // The square on the diagonal is whole.
    if (j / kStrip == s && i != j) k[i * rows_of(s) + j % kStrip] += x;
  }

  /// Strip s's part of y[v] += M e[v], for V vectors at once: into y[v]'s numbers of this strip only. e[v]:
  /// rows() numbers. y[v]: answers() numbers, zeros before the first product that is to be added up in them.
  template <int V>
  void add(int s, const double* m, const double* const* e, double* const* y) const noexcept BDSM_NONBLOCKING {
    static_assert(V == 1 || V == 2);
    by_width(
        s, [&]<int W>(std::integral_constant<int, W>) noexcept BDSM_NONBLOCKING { strip<V, W>(s, m, e, y); });
  }

  /// The end of a product, when every strip is in y: x[i] += near_i + far_i of strip after strip.
  void finish(const double* BDSM_RESTRICT y, double* BDSM_RESTRICT x) const noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < strips(); ++s)
      by_width(s, [&]<int W>(std::integral_constant<int, W>) noexcept BDSM_NONBLOCKING { join<W>(s, y, x); });
  }

 private:
  /// The widest vector for four neighboring rows.
  using Vec = simd::vec<double, simd::chunk_width<double, kLane>()>;
  static constexpr int kW = Vec::width;  ///< its numbers

  /// Where strip s begins in a matrix. Only the last strip can be narrow.
  static constexpr std::size_t start_of(int s) noexcept {
    return static_cast<std::size_t>(s) * static_cast<std::size_t>(s + 1) / 2 * kStrip * kStrip;
  }
  /// Where strip s's far sums begin in a product.
  [[nodiscard]] constexpr std::size_t far_of(int s) const noexcept {
    return static_cast<std::size_t>(rows_) +
           (s > 0 ? static_cast<std::size_t>(s) * static_cast<std::size_t>(s - 1) / 2 * kStrip : 0);
  }

  /// op(W) for a strip of W rows, W known to the compiler, so that its rows' sums stay in registers.
  template <class Op>
  BDSM_ALWAYS_INLINE void by_width(int s, Op&& op) const noexcept BDSM_NONBLOCKING {
    switch (rows_of(s)) {
      case 4:
        return op(std::integral_constant<int, 4>{});
      case 8:
        return op(std::integral_constant<int, 8>{});
      case 12:
        return op(std::integral_constant<int, 12>{});
      default:
        return op(std::integral_constant<int, kStrip>{});
    }
  }

  /// add() for a strip of W rows.
  template <int V, int W>
  void strip(int s, const double* m, const double* const* e,
             double* const* y) const noexcept BDSM_NONBLOCKING {
    constexpr int J = W / kW, L = kLane / kW;
    const int left = s * kStrip;
    const double* BDSM_RESTRICT k = m + start_of(s);
    // The strip's own rows: their sums so far, and their numbers of e.
    Vec near[V][J], own[V][J];
    for (int v = 0; v < V; ++v)
      for (int n = 0; n < J; ++n) {
        near[v][n] = Vec::load(y[v] + left + n * kW);
        own[v][n] = Vec::load(e[v] + left + n * kW);
      }
    // 1. The columns left of the diagonal, each number twice.
    double* far[V];
    for (int v = 0; v < V; ++v) far[v] = y[v] + far_of(s);
    for (int j = 0; j < left; ++j, k += W) {
      Vec x[V], dot[V][L];
      for (int v = 0; v < V; ++v) {
        x[v] = Vec::broadcast(e[v][j]);
        for (Vec& d : dot[v]) d = Vec::zero();
      }
      BDSM_SIMD_UNROLL
      for (int n = 0; n < J; ++n) {
        const Vec a = Vec::load(k + n * kW);
        for (int v = 0; v < V; ++v) {
          near[v][n] = simd::fmadd(a, x[v], near[v][n]);
          dot[v][n % L] = simd::fmadd(a, own[v][n], dot[v][n % L]);
        }
      }
      for (int v = 0; v < V; ++v) far[v][j] += simd::reduce_tree(dot[v]);
    }
    // 2. The square on the diagonal.
    for (int j = left; j < left + W; ++j, k += W)
      for (int v = 0; v < V; ++v) {
        const Vec x = Vec::broadcast(e[v][j]);
        BDSM_SIMD_UNROLL
        for (int n = 0; n < J; ++n) near[v][n] = simd::fmadd(Vec::load(k + n * kW), x, near[v][n]);
      }
    for (int v = 0; v < V; ++v)
      for (int n = 0; n < J; ++n) simd::store(y[v] + left + n * kW, near[v][n]);
  }

  /// finish() for the W rows of a strip.
  template <int W>
  void join(int s, const double* BDSM_RESTRICT y, double* BDSM_RESTRICT x) const noexcept BDSM_NONBLOCKING {
    constexpr int J = W / kW;
    const int left = s * kStrip;
    Vec sum[J];
    for (int n = 0; n < J; ++n) sum[n] = Vec::load(y + left + n * kW);
    for (int t = s + 1; t < strips(); ++t) {
      const double* const far = y + far_of(t) + left;
      BDSM_SIMD_UNROLL
      for (int n = 0; n < J; ++n) sum[n] = simd::add(sum[n], Vec::load(far + n * kW));
    }
    for (int n = 0; n < J; ++n)
      simd::store(x + left + n * kW, simd::add(Vec::load(x + left + n * kW), sum[n]));
  }

  int rows_ = 0;  ///< filled up
};

}  // namespace bdsm::la
