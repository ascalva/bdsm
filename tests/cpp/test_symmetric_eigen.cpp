// -- Tests / symmetric_eigen: the principal directions of a symmetric matrix --------------------------------
// OBJECT:    the tests of bdsm/la/symmetric_eigen.hpp: every eigenvalue and eigenvector of a symmetric
// matrix. INVARIANT: a result is held against closed forms where there are any, and otherwise against the
// matrix it
//            came from: rebuilt from its directions, which must be at right angles to each other.
// ENFORCED:  by construction (each case below names what it compares with).
// SEE:       bdsm/la/symmetric_eigen.hpp (the method); assemblies/full_board.hpp (what it is for); N. J.
//            Higham, Accuracy and Stability of Numerical Algorithms (why the errors go with the largest
//            eigenvalue).
//
// Why it matters. The full soundboard keeps the give of the modes it cannot carry as one matrix over all
// strings, and this function takes that matrix apart into springs. A wrong direction would couple strings
// that have nothing to do with each other; a lost negative sign would make a spring that gives energy.
//
// The tolerance. Mirrors and rotations are orthogonal, so each of them adds an error of a few roundings of
// the largest entry, wherever it acts: the result is exact for a matrix that differs from the given one by
// some n u |A|, u = 2^-53. The tests ask for 10 n u |A|; the largest error measured was 3.1 n u |A|
// (2026-12-23).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/la/symmetric_eigen.hpp"

namespace {

constexpr double kUnit = 0x1p-53;  ///< u, the largest relative error of one rounding in double

/// The result for one matrix: whether it came, the eigenvalues, and the directions as rows.
struct Result {
  bool ok = false;
  std::vector<double> d, z;
};

/// symmetric_eigen on a copy of a, with marks around every array that it must not touch.
Result eigen(const std::vector<double>& a, int n) {
  constexpr double kMark = -123456.0;
  const auto m = static_cast<std::size_t>(n);
  std::vector<double> z(m * m + 2, kMark), d(m + 2, kMark), e(m + 2, kMark);
  std::copy(a.begin(), a.end(), z.begin() + 1);
  Result r;
  r.ok = bdsm::la::symmetric_eigen(z.data() + 1, n, d.data() + 1, e.data() + 1);
  for (const std::vector<double>* v : {&z, &d, &e}) {
    CHECK(v->front() == kMark);
    CHECK(v->back() == kMark);
  }
  r.d.assign(d.begin() + 1, d.end() - 1);
  r.z.assign(z.begin() + 1, z.end() - 1);
  return r;
}

/// The largest error of the result against the matrix a it came from, in units of n u |A|, |A| the largest
/// eigenvalue in size: of the rebuilt matrix sum_k d_k z_k z_k^T, and of the directions' right angles (these
/// in units of n u).
double error_of(const Result& r, const std::vector<double>& a, int n) {
  const auto m = static_cast<std::size_t>(n);
  double size = 0.0;
  for (const double x : r.d) size = std::max(size, std::fabs(x));
  // Reckoned at size 1 to 2, where nothing here can underflow.
  const int one = size > 0.0 ? -std::ilogb(size) : 0;
  size = std::scalbn(size, one);
  double worst = 0.0;
  for (std::size_t i = 0; i < m; ++i)
    for (std::size_t j = 0; j < m; ++j) {
      double b = 0.0, dot = 0.0;
      for (std::size_t k = 0; k < m; ++k) {
        b += std::scalbn(r.d[k], one) * r.z[k * m + i] * r.z[k * m + j];
        dot += r.z[i * m + k] * r.z[j * m + k];
      }
      const double unit = n * kUnit;
      if (size > 0.0) worst = std::max(worst, std::fabs(b - std::scalbn(a[i * m + j], one)) / (unit * size));
      worst = std::max(worst, std::fabs(dot - (i == j ? 1.0 : 0.0)) / unit);
    }
  return worst;
}

/// A symmetric matrix of independent normal numbers, each row and column scaled by a power of ten between
/// 10^-spread and 1.
std::vector<double> random_matrix(int n, double spread, std::mt19937_64& rng) {
  std::normal_distribution<double> number;
  std::uniform_real_distribution<double> decade(-spread, 0.0);
  const auto m = static_cast<std::size_t>(n);
  std::vector<double> scale(m), a(m * m);
  for (double& s : scale) s = std::pow(10.0, decade(rng));
  for (std::size_t i = 0; i < m; ++i)
    for (std::size_t j = 0; j <= i; ++j) a[i * m + j] = a[j * m + i] = scale[i] * scale[j] * number(rng);
  return a;
}

}  // namespace

// A chain of equal springs, 2 on the diagonal and -1 beside it, has the eigenvalues 2 - 2 cos(k pi / (n +
// 1)), and its directions are sines. It is tridiagonal already, so this is the second half of the method
// alone.
TEST_CASE("symmetric eigen: a chain of springs has its sines") {
  for (const int n : {1, 2, 3, 7, 40}) {
    const auto m = static_cast<std::size_t>(n);
    std::vector<double> a(m * m);
    for (std::size_t i = 0; i < m; ++i) {
      a[i * m + i] = 2.0;
      if (i > 0) a[i * m + i - 1] = a[(i - 1) * m + i] = -1.0;
    }
    const Result r = eigen(a, n);
    REQUIRE(r.ok);
    CHECK(error_of(r, a, n) < 10.0);
    for (std::size_t k = 0; k < m; ++k) {
      const double angle = static_cast<double>(k + 1) * std::numbers::pi / (n + 1);
      CHECK(std::fabs(r.d[k] - (2.0 - 2.0 * std::cos(angle))) < 10.0 * n * kUnit * 4.0);
      // The direction, up to its sign, which is free.
      const double sign = r.z[k * m] < 0.0 ? -1.0 : 1.0;
      for (std::size_t i = 0; i < m; ++i) {
        const double want = std::sqrt(2.0 / (n + 1)) * std::sin(static_cast<double>(i + 1) * angle);
        CHECK(std::fabs(sign * r.z[k * m + i] - want) < 1e-12);
      }
    }
  }
}

// Eigenvalues that come several times, zeros and negative ones: nothing (all zero), the identity, a diagonal
// out of order, and the matrix of ones, whose eigenvalues are n once and 0 otherwise. Directions that belong
// to one eigenvalue are not unique, but they must still be at right angles.
TEST_CASE("symmetric eigen: repeated, zero and negative eigenvalues") {
  constexpr int n = 12;
  constexpr auto m = static_cast<std::size_t>(n);
  const std::vector<double> zero(m * m, 0.0), ones(m * m, 1.0);
  std::vector<double> identity(m * m, 0.0), mixed(m * m, 0.0);
  for (std::size_t i = 0; i < m; ++i) {
    identity[i * m + i] = 1.0;
    mixed[i * m + i] = static_cast<double>((i * 5) % m) - 6.0;  // -6 to 5, in no order
  }
  for (const std::vector<double>& a : {zero, identity, mixed, ones}) {
    const Result r = eigen(a, n);
    REQUIRE(r.ok);
    CHECK(error_of(r, a, n) < 10.0);
    CHECK(std::is_sorted(r.d.begin(), r.d.end()));
  }
  const Result whole = eigen(mixed, n);
  for (std::size_t k = 0; k < m; ++k) CHECK(whole.d[k] == static_cast<double>(k) - 6.0);  // exact: no mirror
  const Result one = eigen(ones, n);
  for (std::size_t k = 0; k + 1 < m; ++k) CHECK(std::fabs(one.d[k]) < 10.0 * n * kUnit * n);
  CHECK(std::fabs(one.d[m - 1] - n) < 10.0 * n * kUnit * n);
}

// Random matrices up to 90 x 90, with rows of like size and with rows that span eight decades, as the
// compliances of a piano's places can.
TEST_CASE("symmetric eigen: random matrices are rebuilt from their directions") {
  std::mt19937_64 rng(20261223);
  double worst = 0.0;
  for (const double spread : {0.0, 4.0})
    for (int n = 1; n <= 90; n += (n < 12 ? 1 : 13)) {
      const std::vector<double> a = random_matrix(n, spread, rng);
      const Result r = eigen(a, n);
      REQUIRE(r.ok);
      REQUIRE(std::is_sorted(r.d.begin(), r.d.end()));
      worst = std::max(worst, error_of(r, a, n));
    }
  CAPTURE(worst);
  CHECK(worst < 10.0);
}

// What it is for: a compliance of low rank, W W^T with n places and fewer springs, up to a piano's 468 rows.
// So many eigenvalues are the springs', the others are zero to rounding, some of them below it: a caller that
// keeps the positive ones above a small share of the largest gets exactly the springs. In such a matrix most
// of the tridiagonal form is rounding and nothing else. An iteration that asks for entries small beside their
// own neighbors never ends there: with 5, 12 or 60 springs on 234 places, for example.
TEST_CASE("symmetric eigen: a compliance of few springs shows as many") {
  struct Shape {
    std::size_t places, springs;
  };
  std::mt19937_64 rng(7);
  std::normal_distribution<double> number;
  for (const Shape c : {Shape{40, 9}, Shape{120, 5}, Shape{120, 12}, Shape{234, 5}, Shape{234, 12},
                        Shape{234, 60}, Shape{468, 3}}) {
    INFO(c.springs << " springs on " << c.places << " places");
    const std::size_t n = c.places;
    std::vector<double> w(n * c.springs), a(n * n);
    for (double& x : w) x = 1e-5 * number(rng);
    for (std::size_t i = 0; i < n; ++i)
      for (std::size_t j = 0; j < n; ++j)
        for (std::size_t k = 0; k < c.springs; ++k)
          a[i * n + j] += w[i * c.springs + k] * w[j * c.springs + k];
    const Result r = eigen(a, static_cast<int>(n));
    REQUIRE(r.ok);
    const double top = r.d.back();
    const auto count = std::count_if(r.d.begin(), r.d.end(), [&](double x) { return x > 1e-12 * top; });
    CHECK(count == static_cast<std::ptrdiff_t>(c.springs));
    CHECK(r.d.front() > -10.0 * static_cast<double>(n) * kUnit * top);
    if (n < 200) CHECK(error_of(r, a, static_cast<int>(n)) < 10.0);
  }
}

// The size of the numbers does not matter: a matrix times a power of two has the same directions, bit for
// bit, and eigenvalues times that power, from the smallest normal doubles to where the sums would overflow.
// The squares of such entries under- or overflow, and an entry whose square is 0 would be taken for one.
TEST_CASE("symmetric eigen: a matrix of any size has the same directions") {
  std::mt19937_64 rng(5);
  constexpr int n = 14;
  const std::vector<double> a = random_matrix(n, 1.0, rng);
  const Result r = eigen(a, n);
  REQUIRE(r.ok);
  for (const int power : {-900, -500, 300, 1000}) {
    INFO("times 2^" << power);
    std::vector<double> b = a;
    for (double& x : b) x = std::scalbn(x, power);
    Result s = eigen(b, n);
    REQUIRE(s.ok);
    for (double& x : s.d) x = std::scalbn(x, -power);
    CHECK((s.d == r.d && s.z == r.z));
  }
}

// Matrices whose entries span everything a double can hold, zeros among them, and matrices of a few of the
// smallest doubles there are: the iteration settles, and gives the matrix back.
TEST_CASE("symmetric eigen: entries of all sizes at once, and the smallest there are") {
  std::mt19937_64 rng(9);
  double worst = 0.0;
  int settled = 0;
  for (int trial = 0; trial < 5000; ++trial) {
    const int n = 2 + static_cast<int>(rng() % 6);
    const auto m = static_cast<std::size_t>(n);
    const bool smallest = trial % 2 == 0;
    std::vector<double> a(m * m);
    for (std::size_t i = 0; i < m; ++i)
      for (std::size_t j = 0; j <= i; ++j) {
        const double few = static_cast<double>(rng() % 5) - 2.0;  // -2 to 2
        a[i * m + j] = a[j * m + i] = std::scalbn(few, smallest ? -1074 : -static_cast<int>(rng() % 1070));
      }
    const Result r = eigen(a, n);
    settled += r.ok ? 1 : 0;
    if (!r.ok) continue;
    REQUIRE(std::is_sorted(r.d.begin(), r.d.end()));
    // Eigenvalues among the smallest doubles are whole multiples of the smallest: nothing to compare.
    if (!smallest) worst = std::max(worst, error_of(r, a, n));
  }
  CAPTURE(worst);
  CHECK(settled == 5000);
  CHECK(worst < 10.0);
}

// The lower triangle is all it reads: other numbers above the diagonal change no bit. And the same matrix
// gives the same bits again.
TEST_CASE("symmetric eigen: reads the lower triangle, and repeats itself bit for bit") {
  std::mt19937_64 rng(3);
  constexpr int n = 25;
  constexpr auto m = static_cast<std::size_t>(n);
  const std::vector<double> a = random_matrix(n, 2.0, rng);
  std::vector<double> odd = a;
  for (std::size_t i = 0; i < m; ++i)
    for (std::size_t j = i + 1; j < m; ++j) odd[i * m + j] = std::numeric_limits<double>::quiet_NaN();
  const Result r = eigen(a, n), again = eigen(a, n), lower = eigen(odd, n);
  REQUIRE(r.ok);
  CHECK((r.d == again.d && r.z == again.z));
  CHECK((r.d == lower.d && r.z == lower.z));
}

// What it refuses: a number that is not finite, wherever it stands, and a size below zero. No matrix at all
// is an answer: nothing.
TEST_CASE("symmetric eigen: refuses what is not finite") {
  constexpr int n = 5;
  std::mt19937_64 rng(1);
  const std::vector<double> a = random_matrix(n, 0.0, rng);
  for (const double bad : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
    for (std::size_t i = 0; i < 5; ++i)
      for (std::size_t j = 0; j <= i; ++j) {
        std::vector<double> b = a;
        b[i * 5 + j] = bad;
        CHECK_FALSE(eigen(b, n).ok);
      }
  double none = 0.0;
  CHECK(bdsm::la::symmetric_eigen(&none, 0, &none, &none));
  CHECK_FALSE(bdsm::la::symmetric_eigen(&none, -1, &none, &none));
}
