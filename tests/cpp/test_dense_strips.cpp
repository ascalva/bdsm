// -- Tests / DenseStrips: products of a full matrix, both ways ----------------------------------------------
// OBJECT:    the tests of bdsm/la/dense_strips.hpp against plain sums.
// INVARIANT: the plain sums here know nothing of strips: they run over a full matrix, number by number.
// ENFORCED:  by construction (the case names its comparison).
// SEE:       bdsm/la/dense_strips.hpp (the layout, the order of the sums); test_symmetric_strips.cpp (why
//            whole numbers); test_live_body.cpp (its user).

#include <cstddef>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/la/dense_strips.hpp"

namespace {

using bdsm::la::DenseStrips;

/// Layouts by hand: 49 rows make two strips, of 28 and of 24, and 30 rows two of 16.
constexpr DenseStrips kTreble(49, 47), kHalves(30, 5);
static_assert(kTreble.rows() == 52 && kTreble.numbers() == 52 * 47);
static_assert(kTreble.place(0, 1) == 28 && kTreble.place(29, 2) == 28 * 47 + 2 * 24 + 1);
static_assert(kHalves.rows() == 32 && kHalves.place(15, 1) == 31 && kHalves.place(16, 1) == 16 * 5 + 16);

/// A whole number between -100 and 100: what they add up to is never rounded.
double whole(std::mt19937_64& rng) { return static_cast<double>(static_cast<int>(rng() % 201) - 100); }

}  // namespace

// Claim: for every shape, A x and A^T x are the plain products. Method: whole numbers, 1 to 90 rows and 1 to
// 12 columns, so strips of every width and up to four of them; both products overwrite what was there.
TEST_CASE("dense strips: both plain products, at every shape", "[dense_strips]") {
  std::mt19937_64 rng(1);
  int wrong = 0;
  for (int rows = 1; rows <= 90; ++rows)
    for (int columns = 1; columns <= 12; ++columns) {
      const DenseStrips g(rows, columns);
      const auto m = static_cast<std::size_t>(rows), n = static_cast<std::size_t>(columns);
      std::vector<double> a(m * n), strips(g.numbers(), 0.0), x(n),
          e(static_cast<std::size_t>(g.rows()), 0.0);
      for (std::size_t i = 0; i < m; ++i)
        for (std::size_t j = 0; j < n; ++j)
          strips[g.place(static_cast<int>(i), static_cast<int>(j))] = a[i * n + j] = whole(rng);
      for (double& v : x) v = whole(rng);
      for (std::size_t i = 0; i < m; ++i) e[i] = whole(rng);
      std::vector<double> y(e.size(), 7.0), z(n, 7.0);
      g.times(strips.data(), x.data(), y.data());
      g.transposed(strips.data(), e.data(), z.data());
      for (std::size_t i = 0; i < e.size(); ++i) {
        double plain = 0.0;
        for (std::size_t j = 0; i < m && j < n; ++j) plain += a[i * n + j] * x[j];
        wrong += y[i] != plain;
      }
      for (std::size_t j = 0; j < n; ++j) {
        double plain = 0.0;
        for (std::size_t i = 0; i < m; ++i) plain += a[i * n + j] * e[i];
        wrong += z[j] != plain;
      }
    }
  CHECK(wrong == 0);
}
