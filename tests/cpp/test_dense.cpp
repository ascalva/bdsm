// -- Tests / dense: the small solvers inside every cluster step, against systems solved by hand -------------
// OBJECT:    the tests of bdsm/la/dense.hpp: Cholesky for symmetric positive definite systems and LU with
//            partial pivoting for the others, each as a factorization and a solve.
// INVARIANT: every tolerance is a theorem's bound, not a measured one; every other comparison is exact.
// ENFORCED:  by construction (the exact cases compare with ==; the bound is worked out in "The bound" below).
// SEE:       bdsm/la/dense.hpp (what is tested, and who uses it); N. J. Higham, Accuracy and Stability of
//            Numerical Algorithms, 2nd ed., theorems 9.4 and 10.4 (the bound).
//
// Why it matters. Where the parts of an instrument touch, the engine solves for their forces together: the
// bridge with its strings, several felt contacts at once, rigid joints. Those systems go through this file at
// every setup and inside the audio loop, so a wrong factor would show up as a wrong force somewhere far away.
// The tests of the junctions would catch most of that, but not say where it came from.
//
// How it shows it, in three ways.
//
//   1. Systems whose answer is known to the last bit. The factors are chosen first, from small whole numbers
//      and quarters, and multiplied out; then every step of the factorization and of the solve is exact in
//      double, and the solver must give back the very factors and the very solution. No tolerance can hide a
//      wrong index there.
//   2. Random systems of the kinds the engine has, from 1 to 48 unknowns, some of them badly scaled, against
//      the bound that rounding obeys whatever the matrix ("The bound", next).
//   3. What each factorization refuses, and that it writes nothing outside its matrix.
//
// The bound. Rounding makes the solver answer a neighboring question exactly: the computed x satisfies
// (A + E) x = b, with |E| <= g |F||G| entry by entry, where F G are the computed factors (L L^T, or L and U
// with A's rows exchanged), g = k u / (1 - k u), u = 2^-53 the largest relative error of one rounding, and k
// the number of roundings one entry can pass through: 3 n + 1 for Cholesky, 3 n for LU, and one more for the
// reciprocal that lu_factor multiplies by. So the residual r = b - A x obeys |r| <= g |F||G||x|. The test
// works out r in double too, which adds at most (n + 1) u (|A||x| + |b|). Both together, with k = 4 n + 4,
// are what the test asks for. An error in the algorithm is some 1e10 times larger than such a bound.

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/fp.hpp"
#include "bdsm/la/dense.hpp"

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kUnit = 0x1p-53;  ///< u, the largest relative error of one rounding in double

// ===========================================================================================================
// Matrices, and what surrounds them
// ===========================================================================================================

/// n x m doubles in row order, as dense.hpp reads them, between two rows of guards that no solver may touch.
class Guarded {
 public:
  /// n x m zeros.
  Guarded(int n, int m)
      : m_(m), v_(static_cast<std::size_t>(n) * static_cast<std::size_t>(m) + 2 * kGuards, 0.0) {
    for (std::size_t g = 0; g < kGuards; ++g) v_[g] = v_[v_.size() - 1 - g] = kMark;
  }
  /// Row i, column j.
  double& operator()(int i, int j) { return v_[at(i, j)]; }
  double operator()(int i, int j) const { return v_[at(i, j)]; }
  /// The matrix's first number, as the solvers take it.
  double* data() { return v_.data() + kGuards; }
  /// Whether every guard still holds its mark.
  [[nodiscard]] bool untouched() const {
    for (std::size_t g = 0; g < kGuards; ++g)
      if (v_[g] != kMark || v_[v_.size() - 1 - g] != kMark) return false;
    return true;
  }

 private:
  static constexpr std::size_t kGuards = 8;   ///< guards on each side
  static constexpr double kMark = -123456.0;  ///< what a guard holds
  /// Where row i, column j is in v_.
  [[nodiscard]] std::size_t at(int i, int j) const {
    return kGuards + static_cast<std::size_t>(i) * static_cast<std::size_t>(m_) + static_cast<std::size_t>(j);
  }
  int m_;                  ///< the length of a row
  std::vector<double> v_;  ///< guards, the matrix, guards
};

/// A x, each entry summed in column order.
std::vector<double> times(const Guarded& a, int n, const std::vector<double>& x) {
  std::vector<double> y(static_cast<std::size_t>(n), 0.0);
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j)
      y[static_cast<std::size_t>(i)] =
          bdsm::fmadd(a(i, j), x[static_cast<std::size_t>(j)], y[static_cast<std::size_t>(i)]);
  return y;
}

/// b in guards, as a column.
Guarded column(const std::vector<double>& b) {
  Guarded c(static_cast<int>(b.size()), 1);
  for (std::size_t i = 0; i < b.size(); ++i) c(static_cast<int>(i), 0) = b[i];
  return c;
}

/// n whole numbers from -9 to 9.
std::vector<double> whole_numbers(int n, std::mt19937& rng) {
  std::uniform_int_distribution<int> pick(-9, 9);
  std::vector<double> x(static_cast<std::size_t>(n));
  for (double& v : x) v = pick(rng);
  return x;
}

/// The largest of |r_i| / (g (|F||G||x| + |A||x| + |b|)_i), r = b - A x: at most 1 for a solver that only
/// rounds (the header's bound). fg(i, j) is |F||G|'s entry.
template <class Product>
double residual_over_bound(const Guarded& a, int n, const std::vector<double>& b, const Guarded& x,
                           Product&& fg) {
  const double k = 4.0 * n + 4.0;
  const double g = k * kUnit / (1.0 - k * kUnit);
  double worst = 0.0;
  for (int i = 0; i < n; ++i) {
    double r = b[static_cast<std::size_t>(i)];
    double scale = std::fabs(r);
    for (int j = 0; j < n; ++j) {
      r = bdsm::fmadd(-a(i, j), x(j, 0), r);
      scale += (fg(i, j) + std::fabs(a(i, j))) * std::fabs(x(j, 0));
    }
    if (!std::isfinite(r)) return std::numeric_limits<double>::infinity();
    if (scale > 0.0) worst = std::fmax(worst, std::fabs(r) / (g * scale));
  }
  return worst;
}

/// The sizes of the random systems: every small one, and up to more than the bridge's rows of a key.
constexpr std::array kSizes = {1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 16, 24, 32, 48};

}  // namespace

// ===========================================================================================================
// Cholesky
// ===========================================================================================================

// The claim: from the lower triangle alone, the factorization finds L, clears the rest, and the solve finds
// x. The method: L of whole numbers, so A = L L^T, the pivots (squares of L's diagonal), the quotients and
// both substitutions are whole numbers far below 2^53: nothing rounds. The upper triangle holds NaN, which
// any read of it would spread. 40 matrices of each size up to 12.
TEST_CASE("dense: Cholesky finds a factor of whole numbers, and the solution, exactly", "[dense]") {
  std::mt19937 rng(1);
  std::uniform_int_distribution<int> diagonal(1, 4);
  std::uniform_int_distribution<int> below(-3, 3);
  for (int n = 1; n <= 12; ++n) {
    for (int trial = 0; trial < 40; ++trial) {
      INFO("n = " << n << ", matrix " << trial);
      Guarded l(n, n);
      for (int i = 0; i < n; ++i) {
        for (int j = 0; j < i; ++j) l(i, j) = below(rng);
        l(i, i) = diagonal(rng);
      }
      Guarded a(n, n);
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
          for (int k = 0; k <= std::min(i, j); ++k) a(i, j) += l(i, k) * l(j, k);
      const std::vector<double> x = whole_numbers(n, rng);
      Guarded b = column(times(a, n, x));

      for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) a(i, j) = kNaN;
      REQUIRE(bdsm::la::cholesky_factor(a.data(), n));
      bool same = true;
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) same = same && a(i, j) == l(i, j);  // l's upper triangle is 0
      CHECK(same);

      bdsm::la::cholesky_solve(a.data(), n, b.data());
      for (int i = 0; i < n; ++i) same = same && b(i, 0) == x[static_cast<std::size_t>(i)];
      CHECK(same);
      CHECK(a.untouched());
      CHECK(b.untouched());
    }
  }
}

// The claim: on matrices as the engine makes them the solution is as good as rounding allows. The method:
// A = G G^T from random rows g_i (as a contact set's or a joint set's is, each row one part's reach on the
// others), n + 2 numbers long so that A is definite, each row in a unit of its own (scaled by 10^-2 to 10^2,
// so A's diagonal spans up to 8 decades); the residual against the header's bound. 50 matrices of each size.
// Worst ratio measured: 0.1 of the bound (2026-12-23).
TEST_CASE("dense: a Cholesky solution's residual is within rounding's bound", "[dense]") {
  std::mt19937 rng(2);
  std::normal_distribution<double> normal;
  std::uniform_real_distribution<double> decade(-2.0, 2.0);
  double worst = 0.0;
  for (const int n : kSizes) {
    for (int trial = 0; trial < 50; ++trial) {
      INFO("n = " << n << ", matrix " << trial);
      Guarded rows(n, n + 2);
      for (int i = 0; i < n; ++i) {
        const double unit = std::pow(10.0, decade(rng));
        for (int j = 0; j < n + 2; ++j) rows(i, j) = unit * normal(rng);
      }
      Guarded a(n, n);
      for (int i = 0; i < n; ++i)
        for (int j = 0; j <= i; ++j) {
          for (int k = 0; k < n + 2; ++k) a(i, j) += rows(i, k) * rows(j, k);
          a(j, i) = a(i, j);
        }
      std::vector<double> b(static_cast<std::size_t>(n));
      for (double& v : b) v = normal(rng);

      Guarded l = a;
      REQUIRE(bdsm::la::cholesky_factor(l.data(), n));
      Guarded x = column(b);
      bdsm::la::cholesky_solve(l.data(), n, x.data());
      const double ratio = residual_over_bound(a, n, b, x, [&](int i, int j) {
        double s = 0.0;
        for (int k = 0; k <= std::min(i, j); ++k) s += std::fabs(l(i, k)) * std::fabs(l(j, k));
        return s;
      });
      CHECK(ratio <= 1.0);
      worst = std::fmax(worst, ratio);
    }
  }
  CAPTURE(worst);
  CHECK(worst > 0.0);  // something was rounded, and measured
}

// The claim: a matrix that is not positive definite, or is so only by its rounding errors, is refused, and
// the refusal does not depend on A's unit. The engine relies on it to turn away a set of rigid joints in
// which one already implies another (Cluster::prepare()). The method: matrices whose last pivot is known.
TEST_CASE("dense: Cholesky refuses what is not positive definite, whatever its unit", "[dense]") {
  // 1. The threshold itself: diag(1, t) and diag(t, 1) have the pivots 1 and t. t is refused at 1e-13 of the
  // largest diagonal entry, wherever that one stands, and taken just above; and the same after multiplying A
  // by a power of 4, which is exact.
  const double floor = 1e-13;
  const double above = std::nextafter(floor, 1.0);
  for (const int e : {-200, -20, 0, 20, 200}) {
    INFO("A times 4^" << e);
    const double unit = std::ldexp(1.0, 2 * e);
    for (const bool small_first : {false, true}) {
      INFO((small_first ? "diag(t, 1)" : "diag(1, t)"));
      const auto diagonal = [&](double t) {
        return small_first ? std::array<double, 4>{t * unit, 0.0, 0.0, unit}
                           : std::array<double, 4>{unit, 0.0, 0.0, t * unit};
      };
      std::array<double, 4> at = diagonal(floor);
      CHECK_FALSE(bdsm::la::cholesky_factor(at.data(), 2));
      std::array<double, 4> over = diagonal(above);
      CHECK(bdsm::la::cholesky_factor(over.data(), 2));
    }
    // The factor of 4^e A is 2^e times A's, to the bit.
    std::array<double, 9> one{2.0, 0.0, 0.0, 0.3, 5.0, 0.0, -0.7, 0.1, 3.0};
    std::array<double, 9> scaled = one;
    for (double& v : scaled) v *= unit;
    REQUIRE(bdsm::la::cholesky_factor(one.data(), 3));
    REQUIRE(bdsm::la::cholesky_factor(scaled.data(), 3));
    for (std::size_t i = 0; i < one.size(); ++i) CHECK(scaled[i] == std::ldexp(one[i], e));
  }

  // 2. Redundant to rounding: three random rows and a fourth that is a combination of them, as a joint that
  // the others imply. The last pivot is what rounding leaves, some 1e-16 of the diagonal, of either sign.
  std::mt19937 rng(3);
  std::normal_distribution<double> normal;
  for (int trial = 0; trial < 200; ++trial) {
    INFO("matrix " << trial);
    std::array<std::array<double, 6>, 4> rows{};
    for (int i = 0; i < 3; ++i)
      for (double& v : rows[static_cast<std::size_t>(i)]) v = normal(rng);
    for (std::size_t k = 0; k < 6; ++k) rows[3][k] = 0.3 * rows[0][k] - 1.7 * rows[1][k] + rows[2][k];
    std::array<double, 16> a{};
    for (std::size_t i = 0; i < 4; ++i)
      for (std::size_t j = 0; j < 4; ++j)
        for (std::size_t k = 0; k < 6; ++k) a[i * 4 + j] += rows[i][k] * rows[j][k];
    CHECK_FALSE(bdsm::la::cholesky_factor(a.data(), 4));
  }

  // 3. Indefinite, zero, and not a number, wherever it stands in the lower triangle.
  std::array<double, 4> indefinite{1.0, 2.0, 2.0, 1.0};
  CHECK_FALSE(bdsm::la::cholesky_factor(indefinite.data(), 2));
  std::array<double, 4> zero{};
  CHECK_FALSE(bdsm::la::cholesky_factor(zero.data(), 2));
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j <= i; ++j) {
      INFO("NaN at row " << i << ", column " << j);
      std::array<double, 9> a{4.0, 0.0, 0.0, 1.0, 4.0, 0.0, 1.0, 1.0, 4.0};
      a[static_cast<std::size_t>(i * 3 + j)] = kNaN;
      CHECK_FALSE(bdsm::la::cholesky_factor(a.data(), 3));
    }

  // 4. No unknowns, nothing to refuse: a cluster without joints.
  CHECK(bdsm::la::cholesky_factor(nullptr, 0));
}

// ===========================================================================================================
// LU with partial pivoting
// ===========================================================================================================

// The claim: whatever order A's rows come in, the factorization finds L and U, with the exchanges that put
// the rows in order, and the solve finds x. The method: L with multipliers of quarters, all below 1 in size,
// U with powers of two on its diagonal (their reciprocals are exact) and whole numbers above it, A = L U with
// its rows shuffled. At step k the row that holds U's row k has the largest entry of its column, since the
// others hold it times a multiplier, so pivoting must pick it: the factors come back as they were, whatever
// the shuffle. Every number on the way is a small multiple of a power of 1/4, so nothing rounds. 40 matrices
// of each size up to 12.
TEST_CASE("dense: LU finds the factors, the row exchanges and the solution, exactly", "[dense]") {
  std::mt19937 rng(4);
  std::uniform_int_distribution<int> quarters(-3, 3);
  std::uniform_int_distribution<int> above(-4, 4);
  std::uniform_int_distribution<int> power(0, 3);
  std::bernoulli_distribution negative;
  int exchanged = 0;
  for (int n = 1; n <= 12; ++n) {
    for (int trial = 0; trial < 40; ++trial) {
      INFO("n = " << n << ", matrix " << trial);
      Guarded lu(n, n);  // L's multipliers below the diagonal, U on and above it, as lu_factor leaves them
      for (int i = 0; i < n; ++i) {
        for (int j = 0; j < i; ++j) lu(i, j) = 0.25 * quarters(rng);
        lu(i, i) = std::ldexp(negative(rng) ? -1.0 : 1.0, power(rng));
        for (int j = i + 1; j < n; ++j) lu(i, j) = above(rng);
      }
      std::vector<int> row_of(static_cast<std::size_t>(n));  // A's row i is (L U)'s row row_of[i]
      std::iota(row_of.begin(), row_of.end(), 0);
      std::shuffle(row_of.begin(), row_of.end(), rng);
      Guarded a(n, n);
      for (int i = 0; i < n; ++i) {
        const int r = row_of[static_cast<std::size_t>(i)];
        for (int j = 0; j < n; ++j)
          for (int k = 0; k <= std::min(r, j); ++k) a(i, j) += (k == r ? 1.0 : lu(r, k)) * lu(k, j);
      }
      const std::vector<double> x = whole_numbers(n, rng);
      Guarded b = column(times(a, n, x));

      std::vector<int> piv(static_cast<std::size_t>(n), -1);
      REQUIRE(bdsm::la::lu_factor(a.data(), n, piv.data()));
      bool same = true;
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) same = same && a(i, j) == lu(i, j);
      CHECK(same);
      // The exchanges, made one after another, put the shuffled rows back in order.
      for (int k = 0; k < n; ++k) {
        const int p = piv[static_cast<std::size_t>(k)];
        REQUIRE(p >= k);
        REQUIRE(p < n);
        std::swap(row_of[static_cast<std::size_t>(k)], row_of[static_cast<std::size_t>(p)]);
        if (p != k) ++exchanged;
      }
      CHECK(std::is_sorted(row_of.begin(), row_of.end()));

      bdsm::la::lu_solve(a.data(), piv.data(), n, b.data());
      for (int i = 0; i < n; ++i) same = same && b(i, 0) == x[static_cast<std::size_t>(i)];
      CHECK(same);
      CHECK(a.untouched());
      CHECK(b.untouched());
    }
  }
  CHECK(exchanged > 1000);  // the shuffles did shuffle
}

// The claim: a pivot is the first of the entries that are equally large. Which of them it is changes the
// order of every later operation, so the last bits of the solution too: it must not depend on how the search
// is written.
TEST_CASE("dense: of equal pivots LU takes the first", "[dense]") {
  std::array<double, 9> a{2.0, 0.0, 1.0, -2.0, 4.0, 1.0, 2.0, 4.0, 4.0};
  std::array<int, 3> piv{};
  REQUIRE(bdsm::la::lu_factor(a.data(), 3, piv.data()));
  // Column 0 holds 2, -2, 2: row 0 stays. That leaves 4 and 4 in column 1 (rows 1 and 2): row 1 stays.
  CHECK(piv == std::array<int, 3>{0, 1, 2});
  CHECK(a == std::array<double, 9>{2.0, 0.0, 1.0, -1.0, 4.0, 2.0, 1.0, 1.0, 1.0});
}

// The claim: on systems as the contacts make them, and on random ones, the solution is as good as rounding
// allows. The method: I + D B, the Newton step of several contacts at once (B symmetric positive definite,
// the contacts' change of velocity per unit of force; D the slopes of their force laws, 0 for an open
// contact, else from 10^-3 to 10^3 in B's units), and matrices of random numbers with rows in units of their
// own (10^-3 to 10^3); the residual against the header's bound. 50 of each kind and size. Worst ratio
// measured: 0.07 of the bound (2026-12-23).
TEST_CASE("dense: an LU solution's residual is within rounding's bound", "[dense]") {
  std::mt19937 rng(5);
  std::normal_distribution<double> normal;
  std::uniform_real_distribution<double> uniform;
  double worst = 0.0;
  for (const int n : kSizes) {
    for (int trial = 0; trial < 100; ++trial) {
      const bool contacts = trial % 2 == 0;
      INFO("n = " << n << ", matrix " << trial << (contacts ? " (contacts)" : " (random)"));
      Guarded a(n, n);
      if (contacts) {
        Guarded rows(n, n + 2);
        for (int i = 0; i < n; ++i)
          for (int j = 0; j < n + 2; ++j) rows(i, j) = normal(rng);
        for (int i = 0; i < n; ++i) {
          const double slope = uniform(rng) < 0.2 ? 0.0 : std::pow(10.0, 6.0 * uniform(rng) - 3.0);
          for (int j = 0; j < n; ++j) {
            for (int k = 0; k < n + 2; ++k) a(i, j) += rows(i, k) * rows(j, k);
            a(i, j) = (i == j ? 1.0 : 0.0) + slope * a(i, j);
          }
        }
      } else {
        for (int i = 0; i < n; ++i) {
          const double unit = std::pow(10.0, 6.0 * uniform(rng) - 3.0);
          for (int j = 0; j < n; ++j) a(i, j) = unit * normal(rng);
        }
      }
      std::vector<double> b(static_cast<std::size_t>(n));
      for (double& v : b) v = normal(rng);

      Guarded lu = a;
      std::vector<int> piv(static_cast<std::size_t>(n));
      REQUIRE(bdsm::la::lu_factor(lu.data(), n, piv.data()));
      Guarded x = column(b);
      bdsm::la::lu_solve(lu.data(), piv.data(), n, x.data());
      // |L||U| belongs to A with its rows exchanged: exchange A's and b's the same way.
      Guarded pa = a;
      std::vector<double> pb = b;
      for (int k = 0; k < n; ++k) {
        const int p = piv[static_cast<std::size_t>(k)];
        for (int j = 0; j < n; ++j) std::swap(pa(k, j), pa(p, j));
        std::swap(pb[static_cast<std::size_t>(k)], pb[static_cast<std::size_t>(p)]);
      }
      const double ratio = residual_over_bound(pa, n, pb, x, [&](int i, int j) {
        double s = 0.0;
        for (int k = 0; k <= std::min(i, j); ++k)
          s += (k == i ? 1.0 : std::fabs(lu(i, k))) * std::fabs(lu(k, j));
        return s;
      });
      CHECK(ratio <= 1.0);
      worst = std::fmax(worst, ratio);
      // Partial pivoting keeps every multiplier at 1 or below, which is what keeps that bound small.
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < i; ++j) CHECK(std::fabs(lu(i, j)) <= 1.0);
    }
  }
  CAPTURE(worst);
  CHECK(worst > 0.0);
}

// The claim: a matrix with a column that nothing is left of, or with a NaN anywhere, is refused; the joint
// contact solve then falls back on its frozen iteration instead of using what came out. The method: singular
// matrices of whole numbers, whose elimination is exact and ends in a true 0, and a NaN put into every place
// of a full matrix and of one with zeros below its diagonal (where a multiplier is 0, and 0 times NaN is
// NaN).
TEST_CASE("dense: LU refuses a singular matrix and one that is not all numbers", "[dense]") {
  std::array<int, 4> piv{};
  std::array<double, 4> zero{};
  CHECK_FALSE(bdsm::la::lu_factor(zero.data(), 2, piv.data()));
  std::array<double, 9> equal_rows{1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 1.0, 2.0, 3.0};
  CHECK_FALSE(bdsm::la::lu_factor(equal_rows.data(), 3, piv.data()));
  std::array<double, 9> empty_column{1.0, 0.0, 3.0, 4.0, 0.0, 6.0, 7.0, 0.0, 9.0};
  CHECK_FALSE(bdsm::la::lu_factor(empty_column.data(), 3, piv.data()));

  const std::array<double, 16> full{4.0, 1.0, -2.0, 1.0, 1.0, 5.0, 1.0, -1.0,
                                    2.0, 1.0, 6.0,  2.0, 1.0, 1.0, 1.0, 7.0};
  std::array<double, 16> upper = full;
  for (std::size_t i = 0; i < 4; ++i)
    for (std::size_t j = 0; j < i; ++j) upper[i * 4 + j] = 0.0;
  for (const auto& numbers : {full, upper}) {
    std::array<double, 16> a = numbers;
    CHECK(bdsm::la::lu_factor(a.data(), 4, piv.data()));  // as it stands it is fine
    for (std::size_t at = 0; at < a.size(); ++at) {
      INFO("NaN at row " << at / 4 << ", column " << at % 4);
      a = numbers;
      a[at] = kNaN;
      CHECK_FALSE(bdsm::la::lu_factor(a.data(), 4, piv.data()));
    }
  }
  CHECK(bdsm::la::lu_factor(nullptr, 0, nullptr));  // no unknowns, nothing to refuse
}
