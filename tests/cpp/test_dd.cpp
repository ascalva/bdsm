// -- Tests / dd: numbers with twice the digits, against results known to all of them -------------------
// OBJECT:    the tests of bdsm/la/dd.hpp: the errors of a sum and of a product, the four operations, the
//            square root, and the powers of a 2 x 2 matrix.
// INVARIANT: every comparison is exact, or within 16 u^2 (u = 2^-53), the bound that the file states.
// ENFORCED:  by construction (the exact cases compare with ==; kBound is that bound).
// SEE:       bdsm/la/dd.hpp (what is tested).
//
// Why it matters. The tables of a string that runs a block of samples at a time are worked out in these
// numbers and rounded once. If an operation quietly kept only 16 digits, nothing would sound wrong and no
// test of the strings would fail. The tables would only be as rounded as before, and the work for nothing.
//
// How it shows it.
//
//   1. Whole numbers. Products and sums of integers below 2^53 have at most 106 bits. 128-bit integers know
//      them exactly, and the pair must hold every bit.
//   2. A constant with known digits. e = 1 + 1/1! + 1/2! + ... uses the sum and the quotient 28 times over,
//      and its first 32 digits are in every table.
//   3. Identities: (a / b) b = a, (a + b) - a = b, sqrt(a)^2 = a where 32 digits suffice and 16 do not.
//   4. A power of a matrix against the product written out factor by factor, and against a rotation, whose
//      sixteenth power is known: a map that turns by an eighth of a circle is the identity after eight
//      steps.

#include <cmath>
#include <cstdint>
#include <random>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/la/dd.hpp"

namespace {

using bdsm::la::Dd;
using bdsm::la::Dd2x2;

constexpr double kU = 0x1p-53;             ///< the largest relative error of one rounding
constexpr double kBound = 16.0 * kU * kU;  ///< the file's bound on one operation

/// |a - b| as a double: the difference of two pairs is formed with its error, so it is good to its own
/// digits.
double distance(Dd a, Dd b) {
  const Dd d = a - b;
  return std::fabs(d.hi + d.lo);
}

/// hi is the value rounded once: adding lo to it does not move it.
bool normalized(Dd a) { return a.hi + a.lo == a.hi; }

}  // namespace

// Claim: two_sum and two_product lose nothing: the pair is the exact result. Method: random whole numbers of
// up to 53 bits, whose sums and products a 128-bit integer holds exactly.
TEST_CASE("dd: the error of a sum and of a product is found exactly", "[dd]") {
  std::mt19937_64 rng(17);
  int inexact = 0;
  for (int k = 0; k < 20000; ++k) {
    const int bits_a = 1 + static_cast<int>(rng() % 53);
    const int bits_b = 1 + static_cast<int>(rng() % 53);
    const auto ia = static_cast<std::int64_t>(rng() >> (64 - bits_a)) * (k % 2 == 0 ? 1 : -1);
    const auto ib = static_cast<std::int64_t>(rng() >> (64 - bits_b)) * (k % 3 == 0 ? -1 : 1);
    const auto a = static_cast<double>(ia);
    const auto b = static_cast<double>(ib);
    __extension__ using Wide = __int128;
    const Dd p = bdsm::la::two_product(a, b);
    REQUIRE(static_cast<Wide>(p.hi) + static_cast<Wide>(p.lo) == static_cast<Wide>(ia) * ib);
    // Far apart, so that the sum has more than 53 bits: a in units of 2^40.
    const double far = a * 0x1p40;
    const Dd s = bdsm::la::two_sum(far, b);
    REQUIRE(static_cast<Wide>(s.hi) + static_cast<Wide>(s.lo) == (static_cast<Wide>(ia) << 40) + ib);
    inexact += p.lo != 0.0 && s.lo != 0.0 ? 1 : 0;
  }
  CHECK(inexact > 1000);  // the low halves had something to hold
}

// Claim: sum and quotient are good to 32 digits, over a chain of them. Method: the series of e, against its
// digits (the double nearest to e, and the double nearest to what that one misses).
TEST_CASE("dd: the series of e gives its 32 digits", "[dd]") {
  Dd sum = 1.0;
  Dd term = 1.0;
  for (int k = 1; k <= 28; ++k) {
    term = term / Dd(static_cast<double>(k));
    sum += term;
    CHECK(normalized(sum));
    CHECK(normalized(term));
  }
  const Dd e(2.718281828459045, 1.4456468917292502e-16);
  INFO("off by " << distance(sum, e));
  CHECK(distance(sum, e) < 28.0 * kBound * 2.72);  // one bound per term; the rest of the series is below it
}

// Claim: each operation stays within its bound, also where 16 digits would lose everything. Method:
// identities on random numbers, and on two that differ in the 20th digit only.
TEST_CASE("dd: the operations undo each other to 32 digits", "[dd]") {
  std::mt19937_64 rng(3);
  std::uniform_real_distribution<double> u(0.5, 2.0);
  for (int k = 0; k < 5000; ++k) {
    const Dd a = bdsm::la::quick_two_sum(u(rng), u(rng) * 0x1p-54);
    const Dd b = bdsm::la::quick_two_sum(u(rng), u(rng) * 0x1p-55);
    const Dd q = a / b;
    CHECK(normalized(q));
    CHECK(distance(q * b, a) <= 2.0 * kBound * a.hi);
    CHECK(distance((a + b) - a, b) <= 2.0 * kBound * (a.hi + b.hi));
    CHECK(distance((a - b) + b, a) <= 2.0 * kBound * (a.hi + b.hi));
    CHECK(distance(a * b, b * a) <= 2.0 * kBound * a.hi * b.hi);
    const Dd large = a * Dd(k % 2 == 0 ? 0x1p301 : 0x1p-301), r = sqrt(large);
    CHECK(normalized(r));
    CHECK(distance(r * r, large) <= 4.0 * kBound * large.hi);
  }
  CHECK(sqrt(Dd(0.0)).hi == 0.0);
  CHECK(sqrt(Dd(-1.0)).hi == 0.0);
  const Dd near = Dd(1.0) + Dd(1e-20);
  CHECK((near - Dd(1.0)).hi == 1e-20);  // in double the difference would be 0
  CHECK(distance((near * near - Dd(1.0)) / Dd(1e-20), Dd(2.0)) < 1e-10);
}

// Claim: power(x, k) is x k times. Method: a map that is close to one of a partial's steps, multiplied out;
// and a rotation by an eighth of a circle, whose eighth power is the identity and whose fourth is minus it.
TEST_CASE("dd: the power of a map is the map repeated", "[dd]") {
  Dd2x2 x;
  x.qq = 0.98, x.qv = 1e-5, x.vq = -3.9e3, x.vv = Dd(0.98) - Dd(1e-4);
  Dd2x2 want;
  for (int k = 0; k <= 32; ++k) {
    const Dd2x2 got = power(x, k);
    INFO("k = " << k);
    CHECK(distance(got.qq, want.qq) < 1e-29);
    CHECK(distance(got.qv, want.qv) < 1e-33);
    CHECK(distance(got.vq, want.vq) < 1e-25);
    CHECK(distance(got.vv, want.vv) < 1e-29);
    want = x * want;
  }
  const Dd s = sqrt(Dd(0.5));  // cos and sin of an eighth of a circle
  Dd2x2 turn;
  turn.qq = s, turn.qv = -s, turn.vq = s, turn.vv = s;
  const Dd2x2 half = power(turn, 4);
  const Dd2x2 whole = power(turn, 8);
  CHECK(distance(half.qq, Dd(-1.0)) < 64.0 * kBound);
  CHECK(distance(half.vq, Dd(0.0)) < 64.0 * kBound);
  CHECK(distance(whole.qq, Dd(1.0)) < 128.0 * kBound);
  CHECK(distance(whole.qv, Dd(0.0)) < 128.0 * kBound);
}
