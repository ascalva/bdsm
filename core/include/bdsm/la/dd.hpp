#pragma once
// -- Linear algebra / dd: numbers with twice the digits, for tables that are rounded once -------------------
// OBJECT:    Dd, a number kept as the sum of two doubles, with +, -, * and /; and Dd2x2, a 2 x 2 matrix of
//            them, with its product and its powers.
// INVARIANT: a Dd is normalized after every operation: hi is the double nearest to hi + lo, so hi alone is
//            the value rounded once; each operation is within 16 u^2 of the exact result, u = 2^-53, relative
//            to it (sum and difference: to |a| + |b|); plan time only: nothing here is for the audio path.
// ENFORCED:  test: test_dd.cpp (identities that hold exactly, results known to 32 digits, the powers of a
//            matrix against a product written out); structural (every operation ends in quick_two_sum, which
//            normalizes).
// SEE:       resonators/block_tables.hpp (what it is for: a string's numbers for a whole block of samples);
//            ADR-0017 A.3 (which roundings that takes out); fp.hpp (why the compiler may not reorder this
//            arithmetic: -ffp-contract=off, and no fast-math in any build); T. J. Dekker, Numer. Math. 18
//            (1971) 224, and M. Joldes, J.-M. Muller and V. Popescu, ACM Trans. Math. Softw. 44 (2017) 15res
//            (the algorithms and their error bounds).
//
// A double holds 16 digits. That is plenty for a sound, but not always for a number that is used thousands of
// times a second for as long as a string rings: the engine applies some maps once every 16 samples, and an
// error in the map's last digit is made again each time, always in the same direction. The remedy is to work
// such numbers out with twice the digits, before anything sounds, and to round the result a single time.
//
// The idea is Dekker's. The rounding error of a sum of two doubles is itself a double, and three more
// additions find it; the error of a product too, by one fused multiply-add. So a number can be carried as a
// pair, a double and what that double misses:
//
//   value = hi + lo,   |lo| <= u |hi|          about 32 digits; the exponents reach as far as a double's
//
//   two_sum(a, b)      s = a + b rounded, and e with s + e = a + b exactly
//   two_product(a, b)  p = a b rounded,   and e with p + e = a b exactly
//
// Each operation below adds up such errors and brings the pair back into this form. It costs some 10 to 30
// operations instead of one, which is little at plan time: the tables of all strings of the piano take 11 ms,
// and what they need under resting dampers (own_partials.hpp) half a second.
//
// Not here: comparison (of the leading halves, where a table needs it), other functions than the square root;
// arithmetic on the audio thread.

#include <cmath>

namespace bdsm::la {

// ===========================================================================================================
// The number
// ===========================================================================================================

/// A number with twice a double's digits: hi + lo, with lo at most half a last digit of hi. A double converts
/// to it by itself, so that tables can be written as ordinary formulas. Plan time.
struct Dd {
  double hi = 0.0;  ///< the value, rounded to a double
  double lo = 0.0;  ///< what hi misses

  Dd() = default;
  /// The double x, exactly.
  constexpr Dd(double x) noexcept : hi(x) {}
  /// The pair as given: the caller knows that |low| is at most half a last digit of `high`.
  constexpr Dd(double high, double low) noexcept : hi(high), lo(low) {}
};

/// a + b for |a| >= |b| (or a = 0): the sum rounded, and exactly what the rounding lost.
[[nodiscard]] inline Dd quick_two_sum(double a, double b) noexcept {
  const double s = a + b;
  return {s, b - (s - a)};
}

/// a + b for any two doubles: the sum rounded, and exactly what the rounding lost. (z is the part of b that
/// arrived in s; what is missing of a and of b is then found without another rounding.)
[[nodiscard]] inline Dd two_sum(double a, double b) noexcept {
  const double s = a + b;
  const double z = s - a;
  return {s, (a - (s - z)) + (b - z)};
}

/// a b: the product rounded, and exactly what the rounding lost. std::fma, not bdsm::fmadd: here the single
/// rounding is the point, also on a machine that has to compute it the slow way.
[[nodiscard]] inline Dd two_product(double a, double b) noexcept {
  const double p = a * b;
  return {p, std::fma(a, b, -p)};
}

/// -a, exactly.
[[nodiscard]] inline Dd operator-(Dd a) noexcept { return {-a.hi, -a.lo}; }

/// a + b. Both halves are added with their errors, so that also a difference of nearly equal numbers keeps
/// its digits.
[[nodiscard]] inline Dd operator+(Dd a, Dd b) noexcept {
  const Dd s = two_sum(a.hi, b.hi);
  const Dd t = two_sum(a.lo, b.lo);
  const Dd r = quick_two_sum(s.hi, s.lo + t.hi);
  return quick_two_sum(r.hi, r.lo + t.lo);
}

/// a - b.
[[nodiscard]] inline Dd operator-(Dd a, Dd b) noexcept { return a + (-b); }

/// a b. The product of the two low halves is left out: it lies beyond the digits kept.
[[nodiscard]] inline Dd operator*(Dd a, Dd b) noexcept {
  const Dd p = two_product(a.hi, b.hi);
  return quick_two_sum(p.hi, p.lo + std::fma(a.hi, b.lo, a.lo * b.hi));
}

/// a / b, for b != 0: long division with three digits, each a double.
[[nodiscard]] inline Dd operator/(Dd a, Dd b) noexcept {
  const double q1 = a.hi / b.hi;
  Dd rest = a - b * Dd(q1);
  const double q2 = rest.hi / b.hi;
  rest = rest - b * Dd(q2);
  const Dd q = quick_two_sum(q1, q2);
  return q + Dd(rest.hi / b.hi);
}

/// a = a + b.
inline Dd& operator+=(Dd& a, Dd b) noexcept { return a = a + b; }

/// The square root of a; 0 for a <= 0. One step of Newton's method from the double's root doubles its digits.
[[nodiscard]] inline Dd sqrt(Dd a) noexcept {
  if (!(a.hi > 0.0)) return {};
  const double r = std::sqrt(a.hi);
  return quick_two_sum(r, (a - two_product(r, r)).hi / (2.0 * r));
}

// ===========================================================================================================
// 2 x 2 matrices: a map of a partial's place and speed
// ===========================================================================================================

/// The matrix [qq qv; vq vv], a linear map of a pair (q, v); as constructed the identity.
struct Dd2x2 {
  Dd qq = 1.0;  ///< the new q per old q
  Dd qv = 0.0;  ///< the new q per old v
  Dd vq = 0.0;  ///< the new v per old q
  Dd vv = 1.0;  ///< the new v per old v
};

/// x y: first the map y, then the map x.
[[nodiscard]] inline Dd2x2 operator*(const Dd2x2& x, const Dd2x2& y) noexcept {
  Dd2x2 r;
  r.qq = x.qq * y.qq + x.qv * y.vq;
  r.qv = x.qq * y.qv + x.qv * y.vv;
  r.vq = x.vq * y.qq + x.vv * y.vq;
  r.vv = x.vq * y.qv + x.vv * y.vv;
  return r;
}

/// x applied k times, k >= 0 (the identity for 0): by squaring, so that 16 steps take four products.
[[nodiscard]] inline Dd2x2 power(Dd2x2 x, int k) noexcept {
  Dd2x2 r;
  for (; k > 0; k >>= 1) {
    if ((k & 1) != 0) r = x * r;
    x = x * x;
  }
  return r;
}

}  // namespace bdsm::la
