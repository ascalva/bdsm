#pragma once
// -- SIMD / exact: a sum and a product together with what their rounding took away ----------------------
// OBJECT:    two_sum(a, b) and two_product(a, b) on vectors of simd.hpp, each a rounded result and the
//            rest that the rounding lost; Exact, the pair they give.
// INVARIANT: in every lane value + rest is a + b, or a b, exactly, and value is what add() or mul() gives;
//            for numbers whose rest is no smaller than the smallest normal double (under flush-to-zero a
//            smaller one is 0), and for products of factors below 2^996.
// ENFORCED:  test: test_simd.cpp's "a sum and a product with their rests are exact" (random numbers of very
//            different sizes, at every width, the product in both its forms, against std::fma).
// SEE:       simd.hpp (the vectors); fp.hpp (kFastFma: which targets fuse); la/dd.hpp (the same idea for
//            whole computations, at plan time); resonators/block_kernels.hpp (the use: the map of a block).
//
// A sum or a product of two doubles is rounded to the nearest double. What that takes away is a double
// itself, and a few more operations find it. A kernel needs it where the same rounding would push a state
// the same way in every block, thousands of times a second: there the rest goes back into the result.
//
//   s = a + b, rounded;   z = s - a;   rest = (a - (s - z)) + (b - z)        for any two sizes (Knuth)
//   p = a b, rounded;                  rest = a b - p                        by one fused multiply-add
//
// Without a fused multiply-add the product's rest takes more. Each factor is cut into a high and a low half
// of 26 bits, whose products are exact, and p is subtracted from their sum, the largest first (Dekker 1971).
// Every step of that is exact. It costs 17 operations instead of 2, so it is used only where the target has
// no such instruction (x86-64 built without FMA).
//
// The compiler must not simplify any of this: s - a is b only for real numbers. The build sees to that
// (fp.hpp: no fast-math, no contraction).
//
// Not here: longer sums with their rests; la/dd.hpp's arithmetic with 32 digits.

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm::simd {

/// A rounded result and what the rounding took away, lane by lane: value + rest is exact.
template <class V>
struct Exact {
  V value;  ///< the sum or the product, rounded as add() and mul() round it
  V rest;   ///< the exact result less value, at most half a unit in value's last place
};

/// a + b with its rest. Six additions; a and b in any order and of any size.
template <class V>
BDSM_ALWAYS_INLINE Exact<V> two_sum(V a, V b) noexcept BDSM_NONBLOCKING {
  const V s = add(a, b);
  const V z = sub(s, a);
  return {s, add(sub(a, sub(s, z)), sub(b, z))};
}

namespace detail {

/// a b with its rest, for a target without a fused multiply-add: by the halves of a and b (Dekker).
template <class V>
BDSM_ALWAYS_INLINE Exact<V> product_by_halves(V a, V b) noexcept BDSM_NONBLOCKING {
  // The high half: (2^27 + 1) a, less what is left of it when a is taken away, keeps the first 26 bits.
  const V cut = V::broadcast(134217729.0);
  const V ca = mul(cut, a), cb = mul(cut, b);
  const V ah = sub(ca, sub(ca, a)), bh = sub(cb, sub(cb, b));
  const V al = sub(a, ah), bl = sub(b, bh);
  // a b - p, from the largest part to the smallest; in this order every partial result is a double.
  const V p = mul(a, b);
  V rest = sub(mul(ah, bh), p);
  rest = add(rest, mul(ah, bl));
  rest = add(rest, mul(al, bh));
  return {p, add(rest, mul(al, bl))};
}

}  // namespace detail

/// a b with its rest: by the fused instruction where fp.hpp's rule has it, else by halves. Doubles only.
template <class V>
BDSM_ALWAYS_INLINE Exact<V> two_product(V a, V b) noexcept BDSM_NONBLOCKING {
  static_assert(sizeof(typename V::value_type) == 8, "the halves are those of a double");
  if constexpr (kFastFma<double>) {
    const V p = mul(a, b);
    return {p, fmadd(a, b, neg(p))};
  } else {
    return detail::product_by_halves(a, b);
  }
}

}  // namespace bdsm::simd
