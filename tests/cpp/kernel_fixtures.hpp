#pragma once
// -- Tests / kernel_fixtures: one bank's mode columns, contiguous or in blocks ------------------------------
// OBJECT:    what test_simd.cpp and test_mode_ranges.cpp both run the string kernels on: Values, a
//            seeded generator of moderate and special values; Modes, one bank's columns for N modes,
//            contiguous, padded with inert zeros to whole chunks of eight and one chunk more;
//            BlockedModes, the same values in StringLayout's blocks at a chosen stride, a sentinel in
//            any gap; and the bit-for-bit comparison, same and matches.
// INVARIANT: a generator's values follow from its seed alone; Modes' slots from n on are inert (every
//            coefficient, weight and state +0, the negated coefficients -0); BlockedModes(m, s)
//            holds m's q, v, ndk, ncq, y0 and weights at the kernels' blocked addresses (mode k of
//            column c at (k / L) s + L c + k % L, L = lanes_for<P>()), dv and dsp contiguous, and the
//            sentinel everywhere else; same(a, b) is equality of bits, or both NaN.
// ENFORCED:  test: the kernel tests that use them (a fixture that put a value in the wrong place
//            would make the blocked and contiguous kernels differ: test_simd.cpp's "the kernels on
//            blocked columns equal the kernels on contiguous columns, bit for bit", which also checks
//            untouched()).
// SEE:       mode_kernels.hpp ("Addressing", "Padding", "Signs"); string_layout.hpp (the blocks);
//            bdsm/simd/simd.hpp ("Bits": why a NaN is compared as a NaN).
//
// Moved here from test_simd.cpp unchanged (but for these comments and the namespace of lanes_for)
// when the kernels' range form got its own test file, so that both files run the kernels on the same
// columns. Everything is in an unnamed namespace, as it was in test_simd.cpp: each test file that
// includes this header has its own copy, and no test binary links two.

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <type_traits>
#include <vector>

#include "bdsm/resonators/mode_kernels.hpp"

namespace {

/// The unsigned integer type of T's bits.
template <class T>
using Bits = std::conditional_t<sizeof(T) == 8, std::uint64_t, std::uint32_t>;

/// The same bits, or both NaN (a NaN's sign and payload are outside the layer's contract, simd.hpp).
template <class T>
bool same(T a, T b) {
  if (std::isnan(a) && std::isnan(b)) return true;
  return std::bit_cast<Bits<T>>(a) == std::bit_cast<Bits<T>>(b);
}

/// T's name, for messages.
template <class T>
const char* type_name() {
  return sizeof(T) == 8 ? "double" : "float";
}

/// Random values, a fifth of them special: signed zeros, subnormals, infinities, NaN, the
/// extremes, and values near 1 whose products round.
template <class T>
class Values {
 public:
  explicit Values(std::uint64_t seed) : rng_(seed) {}

  T next() {
    using L = std::numeric_limits<T>;
    const int kind = static_cast<int>(rng_() % 40);
    const T sign = (rng_() & 1) != 0 ? T(-1) : T(1);
    switch (kind) {
      case 0:
        return T(0);
      case 1:
        return -T(0);
      case 2:
        return sign * L::denorm_min();
      case 3: {  // a random subnormal
        const Bits<T> mant = static_cast<Bits<T>>(rng_()) & ((Bits<T>(1) << (L::digits - 1)) - 1);
        return sign * std::bit_cast<T>(static_cast<Bits<T>>(mant | 1));
      }
      case 4:
        return sign * L::infinity();
      case 5:
        return L::quiet_NaN();
      case 6:
        return sign * L::max();
      case 7:
        return sign * L::min();
      case 8:
        return sign * (T(1) + T(static_cast<int>(rng_() % 64)) * L::epsilon());
      default:
        break;
    }
    // A random significand at a moderate exponent (the kernels' range), or anywhere.
    const int emax = kind < 12 ? L::max_exponent - 2 : 30;
    const int e = static_cast<int>(rng_() % static_cast<std::uint64_t>(2 * emax + 1)) - emax;
    return sign * std::ldexp(uniform(), e);
  }

  /// A value in [lo, hi).
  T in(T lo, T hi) { return lo + (hi - lo) * uniform(); }

 private:
  T uniform() { return std::uniform_real_distribution<T>(T(0.5), T(1))(rng_); }
  std::mt19937_64 rng_;
};

/// One bank's mode columns for N modes, padded with inert zeros to whole chunks of 8 and one chunk
/// more: a copyable value, each column a vector of the same length.
template <class T>
struct Modes {
  std::size_t n = 0;  ///< the modes; every slot from n on is inert
  // dk and cq (delta and c_q) for the legacy kernels, ndk and ncq (their negations: -0 in the
  // padding) for the layer's kernels and the negated ones; q [m], v [m/s], dv (the free pass's
  // increments), y0, dsp (the dissipation coefficients) and four ports' weights w.
  std::vector<T> q, v, dv, dk, cq, ndk, ncq, y0, dsp, w[4];

  /// n = count modes of random moderate values from gen; with specials, every fifth mode's state
  /// subnormal or a signed zero, as decayed modes hold.
  Modes(std::size_t count, Values<T>& gen, bool specials) : n(count) {
    const std::size_t slots = (count + 7) / 8 * 8 + 8;
    for (std::vector<T>* c : {&q, &v, &dv, &dk, &cq, &y0, &dsp, &w[0], &w[1], &w[2], &w[3]})
      c->assign(slots, T(0));
    for (std::size_t k = 0; k < count; ++k) {
      q[k] = gen.in(T(-1e-3), T(1e-3));
      v[k] = gen.in(T(-1), T(1));
      dk[k] = gen.in(T(0), T(0.05));
      cq[k] = gen.in(T(0), T(0.9));
      y0[k] = gen.in(T(0), T(2));
      dsp[k] = gen.in(T(0), T(3));
      for (auto& wa : w) wa[k] = gen.in(T(-1), T(1));
      if (specials && k % 5 == 2) {  // subnormal and signed-zero state, as decayed modes hold
        q[k] = gen.next();
        v[k] = (k % 2 == 0) ? -T(0) : std::numeric_limits<T>::denorm_min() * T(3);
        if (!std::isfinite(q[k]) || std::abs(q[k]) > T(1)) q[k] = -T(0);
      }
    }
    ndk.resize(slots);
    ncq.resize(slots);
    for (std::size_t k = 0; k < slots; ++k) {
      ndk[k] = -dk[k];
      ncq[k] = -cq[k];
    }
  }
  /// The four weight columns, as the kernels take them (valid while this object lives unmoved).
  const T* const* weights() const {
    ptr_[0] = w[0].data();
    ptr_[1] = w[1].data();
    ptr_[2] = w[2].data();
    ptr_[3] = w[3].data();
    return ptr_;
  }

 private:
  mutable const T* ptr_[4] = {};  ///< weights()'s array
};

/// How two runs are compared: every bit (a NaN as a NaN), or every value (a zero of either sign
/// as zero too).
enum class Compare {
  bits,    ///< every bit, a NaN as a NaN
  values,  ///< every value: also a zero of either sign as zero
};

/// The same value: the same bits, both NaN, or (Compare::values) both zero whatever their signs.
template <class T>
bool matches(T a, T b, Compare how) {
  return same(a, b) || (how == Compare::values && a == T(0) && b == T(0));
}

/// A Modes' columns as StringLayout stores them: q, v, ndk, ncq, y0 and the P weights of each chunk
/// of the kernels' L modes in one block, `stride` elements apart (L (5 + P) in the layout; more
/// leaves a gap, filled with a sentinel no kernel may touch), dv and dsp contiguous.
template <class T, int P>
struct BlockedModes {
  static constexpr std::size_t kChunk = static_cast<std::size_t>(bdsm::kernels::lanes_for<P>());  ///< L
  static constexpr int kColumns = 5 + P;  ///< q, v, ndk, ncq, y0 and the P weights
  std::size_t stride = 0;                 ///< elements per block, at least kChunk kColumns
  std::vector<T> blocks, dv, dsp;         ///< the blocks; dv and dsp contiguous, as m's

  /// What every element outside the columns holds.
  static T sentinel() { return T(-1234.5); }

  /// m's values in blocks of `s` elements, the gap after each block's columns the sentinel.
  BlockedModes(const Modes<T>& m, std::size_t s) : stride(s), dv(m.dv), dsp(m.dsp) {
    blocks.assign(m.q.size() / kChunk * stride, sentinel());
    for (std::size_t k = 0; k < m.q.size(); ++k)
      for (int c = 0; c < kColumns; ++c) at(c, k) = source(m, c)[k];
  }
  /// m's column c, in the block's column order.
  static const std::vector<T>& source(const Modes<T>& m, int c) {
    const std::vector<T>* cols[] = {&m.q, &m.v, &m.ndk, &m.ncq, &m.y0, &m.w[0], &m.w[1], &m.w[2], &m.w[3]};
    return *cols[c];
  }
  /// Column c's element for mode k.
  T& at(int c, std::size_t k) {
    return blocks[k / kChunk * stride + kChunk * static_cast<std::size_t>(c) + k % kChunk];
  }
  /// Column c's base pointer, as the kernels take it with Blocked addressing.
  T* col(int c) { return blocks.data() + kChunk * static_cast<std::size_t>(c); }
  /// The P weight columns' base pointers (valid while this object lives unmoved).
  const T* const* weights() {
    for (int a = 0; a < P; ++a) wp_[a] = col(5 + a);
    return wp_;
  }
  /// The state and dv back in a Modes (for difference()), the rest copied from m.
  Modes<T> gathered(const Modes<T>& m) {
    Modes<T> out = m;
    for (std::size_t k = 0; k < m.q.size(); ++k) {
      out.q[k] = at(0, k);
      out.v[k] = at(1, k);
    }
    out.dv = dv;
    return out;
  }
  /// Whether every block element outside the columns still holds the sentinel, and every
  /// coefficient column still holds m's values.
  bool untouched(const Modes<T>& m) {
    for (std::size_t i = 0; i < blocks.size(); ++i)
      if (i % stride >= kChunk * kColumns && !same(blocks[i], sentinel())) return false;
    for (std::size_t k = 0; k < m.q.size(); ++k)
      for (int c = 2; c < kColumns; ++c)
        if (!same(at(c, k), source(m, c)[k])) return false;
    return true;
  }

 private:
  const T* wp_[4] = {};  ///< weights()'s array
};

}  // namespace
