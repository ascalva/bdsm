// -- Tests / SymmetricStrips: half a matrix, a whole product ------------------------------------------------
// OBJECT:    the tests of bdsm/la/symmetric_strips.hpp: the products against plain ones, and that their bits
//            do not depend on who takes which strip.
// INVARIANT: the plain product here knows nothing of strips: it runs over a full matrix, row by row.
// ENFORCED:  by construction (each case names its comparison).
// SEE:       bdsm/la/symmetric_strips.hpp (the layout, the order of the sums); test_live_blocks.cpp (its
//            user).
//
// Why whole numbers. A product that adds in another order rounds otherwise, so against a plain one only a
// tolerance could be asked for, and a tolerance hides a missing small entry. With whole numbers below 100
// nothing rounds: every order gives the same sum, and the two must be equal.

#include <algorithm>
#include <cstddef>
#include <random>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/la/symmetric_strips.hpp"

namespace {

using bdsm::la::SymmetricStrips;

/// The layout of the live board's tables, by hand: 132 rows are eight strips of 16 and one of 4.
constexpr SymmetricStrips kLive(130);
static_assert(kLive.rows() == 132 && kLive.strips() == 9);
static_assert(kLive.rows_of(0) == 16 && kLive.rows_of(8) == 4);
static_assert(kLive.cost_of(0) == 256 && kLive.cost_of(8) == 132 * 4);
static_assert(kLive.numbers() == 256 * 36 + 132 * 4);
static_assert(kLive.answers() == 132 + 16 * 36);

/// Matrices of `rows` rows with random entries, stored in strips and whole, and two vectors.
struct Made {
  SymmetricStrips g;
  std::size_t rows;
  std::vector<double> half, whole, e, y;
  template <class Number>
  Made(int n, Number&& number) : g(n), rows(static_cast<std::size_t>(g.rows())) {
    half.assign(g.numbers(), 0.0);
    whole.assign(rows * rows, 0.0);
    for (int i = 0; i < n; ++i)
      for (int j = 0; j <= i; ++j) {
        // In two parts, from both sides: what is added to an entry is added to its mirror image.
        const double a = number(), b = number();
        g.add_to(half.data(), i, j, a);
        g.add_to(half.data(), j, i, b);
        const auto r = static_cast<std::size_t>(i), c = static_cast<std::size_t>(j);
        whole[r * rows + c] = whole[c * rows + r] = a + b;
      }
    for (std::size_t i = 0; i < 2 * rows; ++i)
      e.push_back(i % rows < static_cast<std::size_t>(n) ? number() : 0.0);
    y.assign(2 * g.answers(), 0.0);
  }
  [[nodiscard]] const double* of(int v) const { return e.data() + static_cast<std::size_t>(v) * rows; }
  [[nodiscard]] double* answer(int v) { return y.data() + static_cast<std::size_t>(v) * g.answers(); }
  /// Strip s's part for both vectors at once.
  void both(int s) {
    const double* const from[2] = {of(0), of(1)};
    double* const to[2] = {answer(0), answer(1)};
    g.add<2>(s, half.data(), from, to);
  }
  /// ... and for vector v alone.
  void one(int s, int v) {
    const double* const from[1] = {of(v)};
    double* const to[1] = {answer(v)};
    g.add<1>(s, half.data(), from, to);
  }
};

}  // namespace

// Claim: for every size, x += M e is the plain product's, for one vector and for two at once; products add up
// in the same numbers. Method: whole numbers (the overview), sizes 1 to 70, so strips of every width and up
// to five of them; x begins at 3, and the second product comes on top of the first.
TEST_CASE("symmetric strips: the plain product, at every size", "[symmetric_strips]") {
  std::mt19937_64 rng(1);
  int wrong = 0;
  for (int n = 1; n <= 70; ++n) {
    Made m(n, [&] { return static_cast<double>(static_cast<int>(rng() % 201) - 100); });
    for (int s = 0; s < m.g.strips(); ++s) m.both(s), m.one(s, 1);
    for (int v = 0; v < 2; ++v) {
      std::vector<double> x(m.rows, 3.0);
      m.g.finish(m.answer(v), x.data());
      for (std::size_t i = 0; i < m.rows; ++i) {
        double plain = 0.0;
        for (std::size_t j = 0; j < m.rows; ++j) plain += m.whole[i * m.rows + j] * m.of(v)[j];
        wrong += x[i] != 3.0 + (v == 1 ? 2.0 : 1.0) * plain;
      }
    }
  }
  CHECK(wrong == 0);
}

// Claim: the bits do not depend on the order in which the strips are taken, on who takes them, or on whether
// two vectors go together. Method: random numbers, whose sums do round; forwards, backwards, a thread for
// each strip, and one vector after the other.
TEST_CASE("symmetric strips: any order, any thread, the same bits", "[symmetric_strips][tsan]") {
  std::mt19937_64 rng(2);
  std::normal_distribution<double> g;
  for (const int n : {5, 60, 132}) {
    const Made made(n, [&] { return g(rng); });
    Made m[4] = {made, made, made, made};
    const int strips = made.g.strips();
    for (int s = 0; s < strips; ++s) m[0].both(s), m[1].both(strips - 1 - s), m[3].one(s, 1);
    for (int s = 0; s < strips; ++s) m[3].one(s, 0);
    std::vector<std::thread> threads;
    for (int s = 0; s < strips; ++s) threads.emplace_back([&, s] { m[2].both(s); });
    for (std::thread& t : threads) t.join();
    CHECK((m[1].y == m[0].y && m[2].y == m[0].y && m[3].y == m[0].y));
  }
}
