// The SIMD layer (core/include/pm/simd/simd.hpp; ADR-0003 6.2):
//   - every native operation against the scalar reference (simd::ref), bit for bit, on random
//     and special values (signed zeros, subnormals, infinities, NaN), with IEEE subnormals and
//     under flush-to-zero;
//   - fmadd fused exactly where kFastFma<T> says;
//   - the reduction tree's fixed order, on lanes that every other order sums differently.
// On x86-64 this file is also built as test_simd_avx2, at AVX2 and FMA (ADR-0003 6.2: AVX2
// written and checked bit-identical to scalar in CI's x86 jobs); PM_TEST_SIMD_EXPECT_AVX2 says so.

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <string>
#include <type_traits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "pm/fp.hpp"
#include "pm/rt/denormal.hpp"
#include "pm/simd/simd.hpp"


namespace {

namespace simd = pm::simd;

template <class T>
using Bits = std::conditional_t<sizeof(T) == 8, std::uint64_t, std::uint32_t>;

/// The same bits, or both NaN (a NaN's payload is outside the layer's contract, simd.hpp).
template <class T>
bool same(T a, T b) {
  if (std::isnan(a) && std::isnan(b)) return true;
  return std::bit_cast<Bits<T>>(a) == std::bit_cast<Bits<T>>(b);
}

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

template <class V>
std::vector<typename V::value_type> lanes_of(V x) {
  std::vector<typename V::value_type> out(static_cast<std::size_t>(V::width));
  simd::store(out.data(), x);
  return out;
}

/// The first lane where the native result and the reference's differ, or -1.
template <class N, class R>
int first_difference(N n, R r) {
  const auto a = lanes_of(n);
  const auto b = lanes_of(r);
  for (std::size_t i = 0; i < a.size(); ++i)
    if (!same(a[i], b[i])) return static_cast<int>(i);
  return -1;
}

/// Counts the operations whose native result differs from the reference's, per operation.
struct OpTally {
  long checked = 0;
  long add = 0, sub = 0, mul = 0, neg = 0, fmadd = 0, bit_clear = 0, abs = 0, widen = 0, tree = 0, memory = 0;
  long total() const { return add + sub + mul + neg + fmadd + bit_clear + abs + widen + tree + memory; }
};

/// The reference tree over n lanes (n a power of two), written out as a recursion here.
template <class T>
T tree_of(const T* x, int n) {
  return n == 1 ? x[0] : tree_of(x, n / 2) + tree_of(x + n / 2, n / 2);
}

template <class T, int W, int J>
void check_tree(Values<T>& gen, OpTally& t) {
  using N = simd::vec<T, W>;
  using R = simd::ref<T, W>;
  T x[J * W];
  for (T& v : x) v = gen.next();
  N n[J];
  R r[J];
  for (int j = 0; j < J; ++j) {
    n[j] = N::load(x + j * W);
    r[j] = R::load(x + j * W);
  }
  const T expect = tree_of(x, J * W);
  if (!same(simd::reduce_tree(n), expect) || !same(simd::reduce_tree(r), expect)) ++t.tree;
}

/// Every operation of the native type vec<T, W> against simd::ref<T, W> on `count` random
/// argument sets.
template <class T, int W>
OpTally check_ops(std::uint64_t seed, int count) {
  using N = simd::vec<T, W>;
  using R = simd::ref<T, W>;
  static_assert(simd::kNative<T, W>, "a native type");
  static_assert(N::width == W && std::is_same_v<typename N::value_type, T>, "its shape");
  Values<T> gen(seed);
  OpTally t;
  for (int it = 0; it < count; ++it) {
    T a[W], b[W], c[W];
    for (int i = 0; i < W; ++i) {
      a[i] = gen.next();
      b[i] = gen.next();
      c[i] = gen.next();
    }
    const N na = N::load(a), nb = N::load(b), nc = N::load(c);
    const R ra = R::load(a), rb = R::load(b), rc = R::load(c);
    // load and store keep every bit (NaN payloads included), broadcast and zero fill every lane
    T back[W];
    simd::store(back, na);
    for (int i = 0; i < W; ++i)
      if (std::bit_cast<Bits<T>>(back[i]) != std::bit_cast<Bits<T>>(a[i])) ++t.memory;
    for (const T z : lanes_of(N::zero()))
      if (std::bit_cast<Bits<T>>(z) != 0) ++t.memory;
    for (const T z : lanes_of(N::broadcast(a[0])))
      if (std::bit_cast<Bits<T>>(z) != std::bit_cast<Bits<T>>(a[0])) ++t.memory;
    if (first_difference(simd::add(na, nb), simd::add(ra, rb)) >= 0) ++t.add;
    if (first_difference(simd::sub(na, nb), simd::sub(ra, rb)) >= 0) ++t.sub;
    if (first_difference(simd::mul(na, nb), simd::mul(ra, rb)) >= 0) ++t.mul;
    if (first_difference(simd::neg(na), simd::neg(ra)) >= 0) ++t.neg;
    if (first_difference(simd::fmadd(na, nb, nc), simd::fmadd(ra, rb, rc)) >= 0) ++t.fmadd;
    if (first_difference(simd::bit_clear(na, nb), simd::bit_clear(ra, rb)) >= 0) ++t.bit_clear;
    if (first_difference(simd::abs(na), simd::abs(ra)) >= 0) ++t.abs;
    if constexpr (std::is_same_v<T, float> && W >= 4) {
      if (first_difference(simd::widen_lo(na), simd::widen_lo(ra)) >= 0) ++t.widen;
      if (first_difference(simd::widen_hi(na), simd::widen_hi(ra)) >= 0) ++t.widen;
    }
    check_tree<T, W, 1>(gen, t);
    check_tree<T, W, 2>(gen, t);
    check_tree<T, W, 4>(gen, t);
    ++t.checked;
  }
  return t;
}

/// Values where a fused multiply-add and a rounded product then sum differ: a = b = 1 + 2^-k,
/// c = -(1 + 2^(1-k)), so a b + c = 2^-2k exactly and the rounded product loses it.
template <class T>
struct FmaProbe {
  static constexpr int k = std::numeric_limits<T>::digits / 2 + 1;
  static T a() { return T(1) + std::ldexp(T(1), -k); }
  static T c() { return -(T(1) + std::ldexp(T(1), 1 - k)); }
};

template <class T, int W>
void check_fmadd_rule() {
  using N = simd::vec<T, W>;
  const T a = FmaProbe<T>::a(), c = FmaProbe<T>::c();
  const T fused = std::fma(a, a, c);
  const T unfused = a * a + c;
  REQUIRE(fused != unfused);  // the probe tells the two apart
  const T expect = pm::kFastFma<T> ? fused : unfused;
  for (const T x : lanes_of(simd::fmadd(N::broadcast(a), N::broadcast(a), N::broadcast(c))))
    CHECK(x == expect);
  // the layer's fused instruction is std::fma, and fmadd's other form is a rounded product then sum
  for (const T x : lanes_of(simd::detail::fused(N::broadcast(a), N::broadcast(a), N::broadcast(c))))
    CHECK(x == fused);
  for (const T x : lanes_of(simd::add(simd::mul(N::broadcast(a), N::broadcast(a)), N::broadcast(c))))
    CHECK(x == unfused);
  // the reference is pm::fmadd lane by lane, and its fused form std::fma
  using R = simd::ref<T, W>;
  for (const T x : lanes_of(simd::fmadd(R::broadcast(a), R::broadcast(a), R::broadcast(c))))
    CHECK(x == expect);
  for (const T x : lanes_of(simd::detail::fused(R::broadcast(a), R::broadcast(a), R::broadcast(c))))
    CHECK(x == fused);
  CHECK(pm::fmadd(a, a, c) == expect);
}

template <class T, int W>
void check_type(bool ftz) {
  if constexpr (!simd::kNative<T, W>) {
    SUCCEED("no native vec<" << type_name<T>() << ", " << W << "> on this backend");
  } else {
    INFO(type_name<T>() << " x" << W << (ftz ? ", flush-to-zero" : ", IEEE subnormals"));
    const OpTally t = check_ops<T, W>(ftz ? 2024 : 1203, 20000);
    INFO("argument sets " << t.checked << "; differences: add " << t.add << ", sub " << t.sub << ", mul "
                          << t.mul << ", neg " << t.neg << ", fmadd " << t.fmadd << ", bit_clear "
                          << t.bit_clear << ", abs " << t.abs << ", widen " << t.widen << ", tree " << t.tree
                          << ", load/store " << t.memory);
    CHECK(t.checked == 20000);
    CHECK(t.total() == 0);
    if (!ftz) check_fmadd_rule<T, W>();
  }
}

template <class T>
void check_all_types(bool ftz) {
  check_type<T, 2>(ftz);
  check_type<T, 4>(ftz);
  check_type<T, 8>(ftz);
}

}  // namespace

TEST_CASE("the SIMD backend is the build's instruction-set level", "[simd]") {
  INFO("backend " << simd::to_string(simd::kBackend) << "; fast FMA: float "
                  << pm::kFastFma<float> << ", double " << pm::kFastFma<double>);
#if defined(PM_SIMD_SCALAR) && PM_SIMD_SCALAR
  CHECK(simd::kBackend == simd::Backend::scalar);
#elif defined(__aarch64__)
  CHECK(simd::kBackend == simd::Backend::neon);
  CHECK(simd::kWidth<double> == 2);
  CHECK(simd::kWidth<float> == 4);
#elif defined(__x86_64__) && defined(__AVX2__)
  CHECK(simd::kBackend == simd::Backend::avx2);
  CHECK(simd::kWidth<double> == 4);
  CHECK(simd::kWidth<float> == 8);
#elif defined(__x86_64__)
  CHECK(simd::kBackend == simd::Backend::sse2);
  CHECK(simd::kWidth<double> == 2);
  CHECK(simd::kWidth<float> == 4);
#else
  CHECK(simd::kBackend == simd::Backend::scalar);
#endif
#if defined(PM_TEST_SIMD_EXPECT_AVX2)
  STATIC_REQUIRE(simd::kBackend == simd::Backend::avx2);
#endif
}

TEST_CASE("every native operation equals the scalar reference bit for bit", "[simd]") {
  SECTION("IEEE subnormals") {
    check_all_types<double>(false);
    check_all_types<float>(false);
  }
  SECTION("flush-to-zero") {
    pm::DenormalGuard guard;
    check_all_types<double>(true);
    check_all_types<float>(true);
  }
}

namespace {

template <class V, int J>
typename V::value_type tree_from(const typename V::value_type* x) {
  V v[J];
  for (int j = 0; j < J; ++j) v[j] = V::load(x + j * V::width);
  return simd::reduce_tree(v);
}

/// On lanes that a sequential sum, a reversed one and a strided pairing (lane i with lane
/// i + L/2) all sum differently from the tree, every backend's reduce_tree gives the tree's sum.
template <class T, int L>
void check_tree_order() {
  INFO(type_name<T>() << ", " << L << " lanes");
  Values<T> gen(77 + L);
  T x[L];
  T tree = 0, seq = 0, rev = 0, strided = 0;
  int tries = 0;
  for (; tries < 100000; ++tries) {
    for (T& v : x) v = std::ldexp(gen.in(T(-1), T(1)), static_cast<int>(gen.in(T(0), T(1)) * 40));
    tree = tree_of(x, L);
    seq = 0;
    rev = 0;
    for (int i = 0; i < L; ++i) {
      seq += x[i];
      rev += x[L - 1 - i];
    }
    T half[L];
    for (int i = 0; i < L; ++i) half[i] = x[i];
    for (int n = L; n > 1; n /= 2)
      for (int i = 0; i < n / 2; ++i) half[i] = half[i] + half[i + n / 2];
    strided = half[0];
    if (tree != seq && tree != rev && tree != strided) break;
  }
  REQUIRE(tries < 100000);
  CHECK(simd::detail::tree<T, L>(x) == tree);
  if constexpr (L == 8) CHECK(tree == ((x[0] + x[1]) + (x[2] + x[3])) + ((x[4] + x[5]) + (x[6] + x[7])));
  if constexpr (L == 4) CHECK(tree == (x[0] + x[1]) + (x[2] + x[3]));
  // every way the layer holds L lanes: one-lane references, and each native width
  CHECK(tree_from<simd::ref<T, 1>, L>(x) == tree);
  if constexpr (simd::kNative<T, 2> && L % 2 == 0) CHECK(tree_from<simd::vec<T, 2>, L / 2>(x) == tree);
  if constexpr (simd::kNative<T, 4> && L % 4 == 0) CHECK(tree_from<simd::vec<T, 4>, L / 4>(x) == tree);
  if constexpr (simd::kNative<T, 8> && L % 8 == 0) CHECK(tree_from<simd::vec<T, 8>, L / 8>(x) == tree);
}

}  // namespace

TEST_CASE("the reduction tree has one fixed order on every backend", "[simd]") {
  check_tree_order<double, 4>();
  check_tree_order<double, 8>();
  check_tree_order<double, 16>();
  check_tree_order<float, 4>();
  check_tree_order<float, 8>();
  check_tree_order<float, 16>();
}
