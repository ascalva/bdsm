#pragma once
// -- Tests / dd: numbers of 32 digits, each the sum of two doubles ------------------------------------------
// OBJECT:    bdsmtest::exact::dd, a number kept as hi + lo with |lo| at most half a unit in the last place of
//            hi, and what the exact step needs of it: + - * /, comparisons, the square root, exp, log and
//            pow; and the same functions for double, so that one template can be computed in either.
// INVARIANT: an operation of dd is off by a few 2^-104 of its result (5e-32), exp, log and pow by some
//            2^-100; hi is the double nearest to the number. No function allocates.
// ENFORCED:  test: test_gate.cpp's "32 digits: sums, products, quotients and roots" and "32 digits: exp, log
//            and pow" (identities that hold for real numbers, and constants known to 32 digits). It needs
//            IEEE arithmetic: a compiler that may regroup sums (-ffast-math) would take the second part
//            away.
// SEE:       exact_step.hpp (who computes with it); ADR-0003 2.1 and 7.3 (why the reference of the accuracy
//            gate has more digits than the audio path).
//
// A double has 16 digits, and every sum of two of them is rounded. What the rounding takes away is again a
// double, and it can be computed exactly: for s = a + b, rounded,
//
//   z = s - a,   e = (a - (s - z)) + (b - z)          a + b = s + e, exactly   (Knuth 1969)
//   p = a b,     e = fma(a, b, -p)                    a b   = p + e, exactly
//
// So a number is kept as such a pair, and each operation carries the second part along (Dekker 1971). That
// gives twice the digits for some twenty times the work, with nothing but doubles.
//
// Why not long double. It has 64 bits of mantissa on Intel, 53 on Apple silicon (a double under another name)
// and 113, in software, on 64-bit ARM Linux. This type is the same everywhere.
//
// exp(x) takes out the powers of two, x = k log 2 + r with |r| <= 0.35, and computes e^(r/512) - 1 by nine
// terms of its series; nine doublings of the argument, (1 + p)^2 - 1 = 2 p + p^2, lead back to r. log(x)
// begins with the double's logarithm y and corrects it once by Newton's method, y + (x e^-y - 1), whose error
// is the square of the first one's. pow(x, a) = exp(a log x), for x > 0.

#include <cmath>

namespace bdsmtest::exact {

// ===========================================================================================================
// The number and its arithmetic
// ===========================================================================================================

/// A number of 32 digits, hi + lo. A plain value. A double converts to it exactly; back goes value().
struct dd {
  double hi = 0.0;  ///< the double nearest to the number
  double lo = 0.0;  ///< what is left, at most half a unit in the last place of hi

  constexpr dd() noexcept = default;
  /// The double x, exactly. Implicit, so that a formula may mix the two.
  constexpr dd(double x) noexcept : hi(x) {}
  /// The number h + l; the caller sees to it that l is small against h (as above).
  constexpr dd(double h, double l) noexcept : hi(h), lo(l) {}
};

/// a + b, exactly, for |a| >= |b| or a = 0.
[[nodiscard]] inline dd ordered_sum(double a, double b) noexcept {
  const double s = a + b;
  return {s, b - (s - a)};
}
/// a + b, exactly, for any two doubles.
[[nodiscard]] inline dd exact_sum(double a, double b) noexcept {
  const double s = a + b;
  const double z = s - a;
  return {s, (a - (s - z)) + (b - z)};
}

[[nodiscard]] inline dd operator+(dd a, dd b) noexcept {
  const dd s = exact_sum(a.hi, b.hi);
  const dd t = exact_sum(a.lo, b.lo);
  const dd r = ordered_sum(s.hi, s.lo + t.hi);
  return ordered_sum(r.hi, r.lo + t.lo);
}
[[nodiscard]] inline dd operator-(dd a) noexcept { return {-a.hi, -a.lo}; }
[[nodiscard]] inline dd operator-(dd a, dd b) noexcept { return a + (-b); }
[[nodiscard]] inline dd operator*(dd a, dd b) noexcept {
  const double p = a.hi * b.hi;
  const double e = std::fma(a.hi, b.hi, -p);
  return ordered_sum(p, e + (a.hi * b.lo + a.lo * b.hi));
}
/// Three quotients of doubles, each of what the ones before have left over.
[[nodiscard]] inline dd operator/(dd a, dd b) noexcept {
  const double q1 = a.hi / b.hi;
  dd r = a - b * dd(q1);
  const double q2 = r.hi / b.hi;
  r = r - b * dd(q2);
  const double q3 = r.hi / b.hi;
  return dd(q1) + dd(q2) + dd(q3);
}
inline dd& operator+=(dd& a, dd b) noexcept { return a = a + b; }
inline dd& operator-=(dd& a, dd b) noexcept { return a = a - b; }
inline dd& operator*=(dd& a, dd b) noexcept { return a = a * b; }

[[nodiscard]] constexpr bool operator==(dd a, dd b) noexcept { return a.hi == b.hi && a.lo == b.lo; }
[[nodiscard]] constexpr bool operator<(dd a, dd b) noexcept {
  return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo);
}
[[nodiscard]] constexpr bool operator>(dd a, dd b) noexcept { return b < a; }
[[nodiscard]] constexpr bool operator<=(dd a, dd b) noexcept { return !(b < a); }
[[nodiscard]] constexpr bool operator>=(dd a, dd b) noexcept { return !(a < b); }

// ===========================================================================================================
// Functions, for dd and for double
// ===========================================================================================================

/// The double nearest to x.
[[nodiscard]] constexpr double value(double x) noexcept { return x; }
[[nodiscard]] constexpr double value(dd x) noexcept { return x.hi; }

/// |x|.
[[nodiscard]] inline double magnitude(double x) noexcept { return std::fabs(x); }
[[nodiscard]] inline dd magnitude(dd x) noexcept { return x < dd(0.0) ? -x : x; }

/// The square root of x >= 0: the double's, corrected once by Newton's method.
[[nodiscard]] inline double root(double x) noexcept { return std::sqrt(x); }
[[nodiscard]] inline dd root(dd x) noexcept {
  if (!(x.hi > 0.0)) return {};
  const double s = std::sqrt(x.hi);
  return dd(s) + (x - dd(s) * dd(s)) / dd(2.0 * s);
}

/// log 2.
inline constexpr dd kLog2{6.931471805599452862e-01, 2.319046813846299558e-17};

/// e^x (the overview has the way), for |x| below 700.
[[nodiscard]] inline dd exponential(dd x) noexcept {
  const double k = std::nearbyint(x.hi / kLog2.hi);
  const dd r = x - dd(k) * kLog2;
  const dd s(r.hi / 512.0, r.lo / 512.0);
  // e^s - 1 = s (1 + s/2 (1 + s/3 (... (1 + s/9)))): |s| <= 7e-4, so the first term left out is 1e-35 of it.
  dd p = 1.0;
  for (int n = 9; n >= 2; --n) p = dd(1.0) + s * p / dd(n);
  p = s * p;
  for (int i = 0; i < 9; ++i) p = dd(2.0) * p + p * p;
  const dd e = dd(1.0) + p;
  const int two = static_cast<int>(k);
  return {std::ldexp(e.hi, two), std::ldexp(e.lo, two)};
}

/// The natural logarithm of x > 0.
[[nodiscard]] inline dd logarithm(dd x) noexcept {
  const double y = std::log(x.hi);
  const dd d = x * exponential(dd(-y)) - dd(1.0);  // some 1e-16: log(1 + d) = d - d^2 / 2 to 1e-48
  return dd(y) + d - d * d / dd(2.0);
}

/// x^a for x > 0.
[[nodiscard]] inline double power(double x, double a) noexcept { return std::pow(x, a); }
[[nodiscard]] inline dd power(dd x, dd a) noexcept { return exponential(a * logarithm(x)); }

}  // namespace bdsmtest::exact
