// The SIMD layer (core/include/bdsm/simd/simd.hpp; ADR-0003 6.2) and the string kernels written
// with it (core/include/bdsm/resonators/mode_kernels.hpp):
//   - every native operation against the scalar reference (simd::ref), bit for bit, on random
//     and special values (signed zeros, subnormals, infinities, NaN), with IEEE subnormals and
//     under flush-to-zero;
//   - fmadd fused exactly where kFastFma<T> says;
//   - min_num (fp.hpp): -0 below +0 and a NaN ignored, the same bits in either operand order;
//   - the reduction tree's fixed order, on lanes that every other order sums differently;
//   - a sum and a product together with what their rounding took away (simd/exact.hpp): exact, at every
//     width, the product in both its forms;
//   - every kernel the audio path runs (free_modes, apply_modes and its audited form, step_modes;
//     every port count, effort combination and tail) against a frozen copy of the scalar kernels
//     it replaced (legacy_mode_kernels.hpp), every value, against the same frozen kernels with the
//     negated columns (negated_mode_kernels.hpp), bit for bit, and against its own width-1
//     instantiation (the scalar reference backend), bit for bit, over several steps, with and
//     without flush-to-zero, in every build (the negated columns leave no sign of zero to the
//     compiler: "Signs" below).
// On x86-64 this file is also built as test_simd_avx2, at AVX2 and FMA (ADR-0003 6.2: AVX2
// written and checked bit-identical to scalar in CI's x86 jobs); BDSM_TEST_SIMD_EXPECT_AVX2 says so.
// The kernels' range form has its own file, test_mode_ranges.cpp (built as test_mode_ranges_avx2
// too); the bank columns and value generators both use are in kernel_fixtures.hpp.

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/fp.hpp"
#include "bdsm/resonators/mode_kernels.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/simd/exact.hpp"
#include "bdsm/simd/simd.hpp"

#include "kernel_fixtures.hpp"
#include "legacy_dot_block.hpp"
#include "legacy_mode_kernels.hpp"
#include "negated_mode_kernels.hpp"

namespace {

namespace simd = bdsm::simd;
namespace kernels = bdsm::kernels;
namespace legacy = bdsm::legacy_kernels;
namespace negated = bdsm::negated_kernels;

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
  long add = 0, sub = 0, mul = 0, neg = 0, fmadd = 0, factor = 0, bit_clear = 0, abs = 0, widen = 0,
       narrow = 0, pairs = 0, tree = 0, memory = 0;
  long total() const {
    return add + sub + mul + neg + fmadd + factor + bit_clear + abs + widen + narrow + pairs + tree + memory;
  }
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
    // factors: one number out of memory in every lane, a vector times it, and plus another vector, for each
    // of the numbers that one object holds
    [&]<int... L>(std::integer_sequence<int, L...>) {
      const simd::factors<N> f = simd::factors<N>::load(b);
      const auto differs = [&](N lanes, N product, N sum, T by) {
        const R x = R::broadcast(by);
        return first_difference(lanes, x) >= 0 || first_difference(product, simd::mul(ra, x)) >= 0 ||
               first_difference(sum, simd::fmadd(ra, x, rc)) >= 0;
      };
      ((t.factor += differs(f.template all<L>(), f.template mul<L>(na), f.template fmadd<L>(na, nc), b[L])),
       ...);
      if constexpr (std::is_same_v<T, double>) {  // the same numbers out of floats, widened
        float s[W];
        for (int i = 0; i < W; ++i) s[i] = static_cast<float>(b[i]);
        const simd::factors<N> g = simd::factors<N>::load(s);
        ((t.factor += differs(g.template all<L>(), g.template mul<L>(na), g.template fmadd<L>(na, nc),
                              static_cast<double>(s[L]))),
         ...);
      }
    }(std::make_integer_sequence<int, simd::factors<N>::count>{});
    if (first_difference(simd::add_pairs(na, nb), simd::add_pairs(ra, rb)) >= 0) ++t.pairs;
    if (first_difference(simd::bit_clear(na, nb), simd::bit_clear(ra, rb)) >= 0) ++t.bit_clear;
    if (first_difference(simd::abs(na), simd::abs(ra)) >= 0) ++t.abs;
    if constexpr (std::is_same_v<T, float> && W >= 4) {
      if (first_difference(simd::widen_lo(na), simd::widen_lo(ra)) >= 0) ++t.widen;
      if (first_difference(simd::widen_hi(na), simd::widen_hi(ra)) >= 0) ++t.widen;
    }
    if constexpr (std::is_same_v<T, double> && simd::kNative<float, 2 * W>) {
      // narrow rounds two vectors' doubles to float: on the random values (rounded, overflowing
      // to infinity, underflowing to float subnormals or flushed, NaN), on values a float holds
      // (narrow then widen gives them back), and on values in float's subnormal range
      if (first_difference(simd::narrow(na, nb), simd::narrow(ra, rb)) >= 0) ++t.narrow;
      T f[W], s[W];
      for (int i = 0; i < W; ++i) {
        f[i] = static_cast<T>(static_cast<float>(a[i]));
        s[i] = std::ldexp(b[i] - std::trunc(b[i]), -126 - (it + 7 * i) % 30);
      }
      const N nf = N::load(f), ns = N::load(s);
      const R rf = R::load(f), rs = R::load(s);
      if (first_difference(simd::narrow(nf, ns), simd::narrow(rf, rs)) >= 0) ++t.narrow;
      if (first_difference(simd::narrow(ns, nf), simd::narrow(rs, rf)) >= 0) ++t.narrow;
      if (first_difference(simd::widen_lo(simd::narrow(nf, nf)), nf) >= 0) ++t.narrow;
      // a load that widens, of the same three kinds of floats
      float x[3 * W];
      for (int i = 0; i < W; ++i) {
        x[i] = static_cast<float>(a[i]);
        x[W + i] = static_cast<float>(f[i]);
        x[2 * W + i] = static_cast<float>(s[i]);
      }
      for (int k = 0; k < 3; ++k)
        if (first_difference(N::load(x + k * W), R::load(x + k * W)) >= 0) ++t.widen;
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
  const T expect = bdsm::kFastFma<T> ? fused : unfused;
  for (const T x : lanes_of(simd::fmadd(N::broadcast(a), N::broadcast(a), N::broadcast(c))))
    CHECK(x == expect);
  // the layer's fused instruction is std::fma, and fmadd's other form is a rounded product then sum
  for (const T x : lanes_of(simd::detail::fused(N::broadcast(a), N::broadcast(a), N::broadcast(c))))
    CHECK(x == fused);
  for (const T x : lanes_of(simd::add(simd::mul(N::broadcast(a), N::broadcast(a)), N::broadcast(c))))
    CHECK(x == unfused);
  // the reference is bdsm::fmadd lane by lane, and its fused form std::fma
  using R = simd::ref<T, W>;
  for (const T x : lanes_of(simd::fmadd(R::broadcast(a), R::broadcast(a), R::broadcast(c))))
    CHECK(x == expect);
  for (const T x : lanes_of(simd::detail::fused(R::broadcast(a), R::broadcast(a), R::broadcast(c))))
    CHECK(x == fused);
  CHECK(bdsm::fmadd(a, a, c) == expect);
}

template <class T, int W>
void check_type(bool ftz) {
  if constexpr (!simd::kNative<T, W>) {
    SUCCEED("no native vec<" << type_name<T>() << ", " << W << "> on this backend");
  } else {
    INFO(type_name<T>() << " x" << W << (ftz ? ", flush-to-zero" : ", IEEE subnormals"));
    const OpTally t = check_ops<T, W>(ftz ? 2024 : 1203, 20000);
    INFO("argument sets " << t.checked << "; differences: add " << t.add << ", sub " << t.sub << ", mul "
                          << t.mul << ", neg " << t.neg << ", fmadd " << t.fmadd << ", factors " << t.factor
                          << ", bit_clear " << t.bit_clear << ", abs " << t.abs << ", widen " << t.widen
                          << ", narrow " << t.narrow << ", pairs " << t.pairs << ", tree " << t.tree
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
                  << bdsm::kFastFma<float> << ", double " << bdsm::kFastFma<double>);
#if defined(BDSM_SIMD_SCALAR) && BDSM_SIMD_SCALAR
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
#if defined(BDSM_TEST_SIMD_EXPECT_AVX2)
  STATIC_REQUIRE(simd::kBackend == simd::Backend::avx2);
#endif
  // The kernels' widths: a chunk of L lanes is L / W whole vectors.
  CHECK(kernels::kWidthFor<double, 1> == simd::chunk_width<double, 8>());
  CHECK(kernels::kWidthFor<double, 3> == simd::chunk_width<double, 4>());
  CHECK(kernels::kWidthFor<float, 3> == simd::chunk_width<float, 4>());
  CHECK(simd::kNative<double, kernels::kWidthFor<double, 3>> == (simd::kWidth<double> > 1));
  CHECK(simd::kNative<float, kernels::kWidthFor<float, 3>> == (simd::kWidth<float> > 1));
  // The padded fused step's passes take at most kStepPassVectors vectors and kStepPassSums
  // partial-sum vectors each.
  CHECK(kernels::step_pass_vectors<double, 1>() <= kernels::kStepPassVectors);
  CHECK(2 * 1 * kernels::step_pass_vectors<double, 1>() <= kernels::kStepPassSums);
  CHECK(2 * 2 * kernels::step_pass_vectors<double, 2>() <= kernels::kStepPassSums);
  CHECK(2 * 3 * kernels::step_pass_vectors<double, 3>() <= kernels::kStepPassSums);
  CHECK(2 * 2 * kernels::step_pass_vectors<float, 2>() <= kernels::kStepPassSums);
  // In double, a pass's partial sums and effort broadcasts stay within kStepPassLiveDouble.
  CHECK(2 * 1 * kernels::step_pass_vectors<double, 1, true, true>() + 2 <= kernels::kStepPassLiveDouble);
  CHECK(2 * 2 * kernels::step_pass_vectors<double, 2, true, true>() + 4 <= kernels::kStepPassLiveDouble);
  CHECK(2 * 2 * kernels::step_pass_vectors<double, 2, false, true>() + 2 <= kernels::kStepPassLiveDouble);
#if defined(__aarch64__) && !(defined(BDSM_SIMD_SCALAR) && BDSM_SIMD_SCALAR)
  // NEON: double takes its chunks' 4, 4, 2 and 2 vectors (one to four ports) in passes of 2, 2, 1
  // and 1, the two-port step with both effort kinds in passes of 1; float its 2, 2, 1 and 1 in one
  // pass.
  CHECK(kernels::step_pass_vectors<double, 1>() == 2);
  CHECK(kernels::step_pass_vectors<double, 1, true, true>() == 2);
  CHECK(kernels::step_pass_vectors<double, 2>() == 2);
  CHECK(kernels::step_pass_vectors<double, 2, true, false>() == 2);
  CHECK(kernels::step_pass_vectors<double, 2, false, true>() == 2);
  CHECK(kernels::step_pass_vectors<double, 2, true, true>() == 1);
  CHECK(kernels::step_pass_vectors<double, 3>() == 1);
  CHECK(kernels::step_pass_vectors<double, 3, true, true>() == 1);
  CHECK(kernels::step_pass_vectors<double, 4>() == 1);
  CHECK(kernels::step_pass_vectors<double, 4, true, true>() == 1);
  CHECK(kernels::step_pass_vectors<float, 1>() == 2);
  CHECK(kernels::step_pass_vectors<float, 2>() == 2);
  CHECK(kernels::step_pass_vectors<float, 2, true, true>() == 2);
  CHECK(kernels::step_pass_vectors<float, 3>() == 1);
  CHECK(kernels::step_pass_vectors<float, 4>() == 1);
#endif
}

TEST_CASE("every native operation equals the scalar reference bit for bit", "[simd]") {
  SECTION("IEEE subnormals") {
    check_all_types<double>(false);
    check_all_types<float>(false);
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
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
  if constexpr (L == 4 || L == 8) CHECK(kernels::reduce_lanes<T, L>(x) == static_cast<double>(tree));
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

// ---- a sum and a product with their rests (simd/exact.hpp) -------------------------------------

namespace {

/// two_sum in both orders and two_product in both its forms, on vectors of type V: random whole numbers of up
/// to 53 bits, one of them 2^40 times larger in the sums. Returns how many lanes had both rests to hold.
template <class V>
int check_exact(std::uint64_t seed) {
  __extension__ using Wide = __int128;  // holds every exact sum and product of the test
  constexpr int W = V::width;
  std::mt19937_64 rng(seed);
  int wrong = 0, rests = 0;
  for (int k = 0; k < 4000; ++k) {
    std::int64_t ia[W], ib[W];
    double a[W], b[W], far[W];
    for (int i = 0; i < W; ++i) {
      ia[i] = static_cast<std::int64_t>(rng() >> (11 + rng() % 53)) * (rng() % 2 == 0 ? 1 : -1);
      ib[i] = static_cast<std::int64_t>(rng() >> (11 + rng() % 53)) * (rng() % 2 == 0 ? 1 : -1);
      a[i] = static_cast<double>(ia[i]), b[i] = static_cast<double>(ib[i]), far[i] = a[i] * 0x1p40;
    }
    const V va = V::load(a), vb = V::load(b), vf = V::load(far);
    const auto sum = simd::two_sum(vf, vb), swapped = simd::two_sum(vb, vf);
    const auto product = simd::two_product(va, vb), halves = simd::detail::product_by_halves(va, vb);
    const auto s = lanes_of(sum.value), sr = lanes_of(sum.rest);
    const auto p = lanes_of(product.value), pr = lanes_of(product.rest);
    if (lanes_of(swapped.value) != s || lanes_of(swapped.rest) != sr) ++wrong;
    if (lanes_of(halves.value) != p || lanes_of(halves.rest) != pr) ++wrong;
    for (int i = 0; i < W; ++i) {
      const auto l = static_cast<std::size_t>(i);
      if (s[l] != far[i] + b[i] || p[l] != a[i] * b[i]) ++wrong;  // the rounded results are the plain ones
      const Wide exact_sum = static_cast<Wide>(ia[i]) * (static_cast<Wide>(1) << 40) + ib[i];
      if (static_cast<Wide>(s[l]) + static_cast<Wide>(sr[l]) != exact_sum) ++wrong;
      if (static_cast<Wide>(p[l]) + static_cast<Wide>(pr[l]) != static_cast<Wide>(ia[i]) * ib[i]) ++wrong;
      rests += sr[l] != 0.0 && pr[l] != 0.0 ? 1 : 0;
    }
  }
  CHECK(wrong == 0);
  return rests;
}

}  // namespace

// Claim: value + rest is the exact sum, or product, in every lane. Method: whole numbers, whose exact sums
// and products fit into 128 bits.
TEST_CASE("a sum and a product with their rests are exact", "[simd]") {
  CHECK(check_exact<simd::ref<double, 1>>(1) > 500);
  CHECK(check_exact<simd::ref<double, 8>>(2) > 4000);
  if constexpr (simd::kNative<double, 2>) CHECK(check_exact<simd::vec<double, 2>>(3) > 1000);
  if constexpr (simd::kNative<double, 4>) CHECK(check_exact<simd::vec<double, 4>>(4) > 2000);
}

// ---- the kernels ------------------------------------------------------------------------------

namespace {

// Signs. The frozen scalar kernels write each free increment as -fmadd(c_q, q + h v, delta v),
// which leaves the sign of an increment that is exactly zero (a zero product and a zero addend of
// opposite signs, or an exact cancellation) to the compiler: IEEE negation gives -0 where the
// negated multiply-add fmadd(-c_q, q + h v, -delta v) (FNMADD) gives +0, and compilers compute the
// first as the second in scalar code (clang at every optimization level, GCC from -O1) but not in
// the vector loops they make of it (docs/PROGRESS.md, P5a's first finding). So the legacy kernels'
// zero signs follow which of their loops the build vectorizes, and the layer's kernels, which read
// the negated columns and compute fmadd(ncq, q + h v, ndk v) (mode_kernels.hpp, "Signs"), must
// equal them in every value, a zero's sign aside: the runs that differ only in such a sign are
// counted (in the reference builds, where the legacy vector loops negate: the Level-1 change of
// signed zeros approved on 2026-12-13, ADR-0003 6.3's third row; docs/PROGRESS.md, P5b, "The
// negated columns and plain four-slot padding"). negated_mode_kernels.hpp is the legacy kernels
// with that increment, no result negated: no compiler can change a sign of theirs, so the layer's
// kernels, at the backend's width and at width 1, must give its bits, signed zeros included, in
// every build (tests/cpp/CMakeLists.txt's BDSM_TEST_EXACT_SIGNS, which had named the builds where the
// legacy kernels fold as the layer's, is gone with that).
// (Compare and matches, the two ways a run is compared: kernel_fixtures.hpp.)

/// Where two runs differ: a column's first differing slot, or an output's index; empty if none.
template <class T>
std::string difference(const Modes<T>& a, const Modes<T>& b, Compare how) {
  const std::vector<T> Modes<T>::* columns[] = {&Modes<T>::q, &Modes<T>::v, &Modes<T>::dv};
  const char* names[] = {"q", "v", "dv"};
  for (int c = 0; c < 3; ++c) {
    const auto& x = a.*columns[c];
    const auto& y = b.*columns[c];
    for (std::size_t k = 0; k < x.size(); ++k)
      if (!matches(x[k], y[k], how)) return std::string(names[c]) + "[" + std::to_string(k) + "]";
  }
  return {};
}

std::string difference(const double* a, const double* b, int n, const char* what, Compare how) {
  for (int i = 0; i < n; ++i)
    if (!matches(a[i], b[i], how)) return std::string(what) + "[" + std::to_string(i) + "]";
  return {};
}

struct KernelTally {
  long runs = 0;
  long differences = 0;  // in value
  long sign_only = 0;    // only in the sign of a zero
  std::string first;
  std::string first_sign;
  template <class F>
  void note(const std::string& where, F&& diff) {
    ++runs;
    const std::string values = diff(Compare::values);
    const std::string bits = diff(Compare::bits);
    if (!values.empty()) {
      ++differences;
      if (first.empty()) first = where + ": " + values;
    } else if (!bits.empty()) {
      ++sign_only;
      if (first_sign.empty()) first_sign = where + ": " + bits;
    }
  }
};

constexpr int kSteps = 6;

/// The comparisons of one kernel set: the legacy kernels (every value: `legacy`) and the negated
/// ones (every bit: `exact`).
struct KernelTallies {
  KernelTally legacy;
  KernelTally exact;
};

/// free_modes then apply_modes, kSteps times, by the legacy kernels, the negated ones, the layer's
/// at the backend's width and the layer's at width 1, on four copies of one bank.
template <class T, int P, bool HasE, bool Tail, bool Audit>
void run_two_pass(std::size_t n, std::uint64_t seed, bool specials, KernelTallies& t) {
  Values<T> gen(seed);
  Modes<T> a(n, gen, specials);
  Modes<T> b = a, c = a, d = a;
  const T h = T(0.5);
  for (int s = 0; s < kSteps; ++s) {
    T ext[4], eff[4];
    for (int i = 0; i < 4; ++i) {
      ext[i] = gen.in(T(-1), T(1));
      eff[i] = gen.in(T(-1), T(1));
    }
    double oa[P], ob[P], oc[P], od[P];
    legacy::free_modes<T, P, HasE, Tail>(n, a.dv.data(), a.q.data(), a.v.data(), a.dk.data(), a.cq.data(),
                                         a.y0.data(), a.weights(), ext, h, oa);
    kernels::free_modes<T, P, HasE, Tail>(n, b.dv.data(), b.q.data(), b.v.data(), b.ndk.data(), b.ncq.data(),
                                          b.y0.data(), b.weights(), ext, h, ob);
    kernels::free_modes<T, P, HasE, Tail, 1>(n, c.dv.data(), c.q.data(), c.v.data(), c.ndk.data(),
                                             c.ncq.data(), c.y0.data(), c.weights(), ext, h, oc);
    negated::free_modes<T, P, HasE, Tail>(n, d.dv.data(), d.q.data(), d.v.data(), d.ndk.data(), d.ncq.data(),
                                          d.y0.data(), d.weights(), ext, h, od);
    const std::string where = std::string(type_name<T>()) + " P=" + std::to_string(P) +
                              " HasE=" + std::to_string(HasE) + " Tail=" + std::to_string(Tail) +
                              " N=" + std::to_string(n) + " step " + std::to_string(s);
    t.legacy.note(where + " free (backend, legacy)",
                  [&](Compare how) { return difference(a, b, how) + difference(oa, ob, P, "out", how); });
    t.exact.note(where + " free (backend)",
                 [&](Compare how) { return difference(d, b, how) + difference(od, ob, P, "out", how); });
    t.exact.note(where + " free (width 1)",
                 [&](Compare how) { return difference(d, c, how) + difference(od, oc, P, "out", how); });
    double da = 0, db = 0, dc = 0, dd = 0;
    if constexpr (Audit) {
      da = legacy::apply_modes_audited<T, P, HasE>(n, a.q.data(), a.v.data(), a.dv.data(), a.y0.data(),
                                                   a.dsp.data(), a.weights(), eff, h, oa);
      db = kernels::apply_modes_audited<T, P, HasE>(n, b.q.data(), b.v.data(), b.dv.data(), b.y0.data(),
                                                    b.dsp.data(), b.weights(), eff, h, ob);
      dc = kernels::apply_modes<T, P, HasE, true, Tail, 1>(
          n, c.q.data(), c.v.data(), c.dv.data(), c.y0.data(), c.dsp.data(), c.weights(), eff, h, oc);
      dd = negated::apply_modes_audited<T, P, HasE>(n, d.q.data(), d.v.data(), d.dv.data(), d.y0.data(),
                                                    d.dsp.data(), d.weights(), eff, h, od);
    } else {
      legacy::apply_modes<T, P, HasE, false, Tail>(n, a.q.data(), a.v.data(), a.dv.data(), a.y0.data(),
                                                   a.dsp.data(), a.weights(), eff, h, oa);
      kernels::apply_modes<T, P, HasE, false, Tail>(n, b.q.data(), b.v.data(), b.dv.data(), b.y0.data(),
                                                    b.dsp.data(), b.weights(), eff, h, ob);
      kernels::apply_modes<T, P, HasE, false, Tail, 1>(n, c.q.data(), c.v.data(), c.dv.data(), c.y0.data(),
                                                       c.dsp.data(), c.weights(), eff, h, oc);
      negated::apply_modes<T, P, HasE, false, Tail>(n, d.q.data(), d.v.data(), d.dv.data(), d.y0.data(),
                                                    d.dsp.data(), d.weights(), eff, h, od);
    }
    const std::string audit = Audit ? " audited" : "";
    t.legacy.note(where + " apply" + audit + " (backend, legacy)", [&](Compare how) {
      return difference(a, b, how) + difference(oa, ob, P, "out", how) + difference(&da, &db, 1, "diss", how);
    });
    t.exact.note(where + " apply" + audit + " (backend)", [&](Compare how) {
      return difference(d, b, how) + difference(od, ob, P, "out", how) + difference(&dd, &db, 1, "diss", how);
    });
    t.exact.note(where + " apply" + audit + " (width 1)", [&](Compare how) {
      return difference(d, c, how) + difference(od, oc, P, "out", how) + difference(&dd, &dc, 1, "diss", how);
    });
  }
}

/// step_modes, kSteps times, by the four implementations.
template <class T, int P, bool HasX, bool HasE, bool Tail>
void run_fused(std::size_t n, std::uint64_t seed, bool specials, KernelTallies& t) {
  Values<T> gen(seed);
  Modes<T> a(n, gen, specials);
  Modes<T> b = a, c = a, d = a;
  const T h = T(0.5);
  for (int s = 0; s < kSteps; ++s) {
    T x[4], e[4];
    for (int i = 0; i < 4; ++i) {
      x[i] = gen.in(T(-1), T(1));
      e[i] = gen.in(T(-1), T(1));
    }
    double ea[P], eb[P], ec[P], ed[P], na[P], nb[P], nc[P], nd[P];
    legacy::step_modes<T, P, HasX, HasE, Tail>(n, a.q.data(), a.v.data(), a.dk.data(), a.cq.data(),
                                               a.y0.data(), a.weights(), x, e, h, ea, na);
    kernels::step_modes<T, P, HasX, HasE, Tail>(n, b.q.data(), b.v.data(), b.ndk.data(), b.ncq.data(),
                                                b.y0.data(), b.weights(), x, e, h, eb, nb);
    kernels::step_modes<T, P, HasX, HasE, Tail, 1>(n, c.q.data(), c.v.data(), c.ndk.data(), c.ncq.data(),
                                                   c.y0.data(), c.weights(), x, e, h, ec, nc);
    negated::step_modes<T, P, HasX, HasE, Tail>(n, d.q.data(), d.v.data(), d.ndk.data(), d.ncq.data(),
                                                d.y0.data(), d.weights(), x, e, h, ed, nd);
    const std::string where = std::string(type_name<T>()) + " step_modes P=" + std::to_string(P) +
                              " HasX=" + std::to_string(HasX) + " HasE=" + std::to_string(HasE) +
                              " Tail=" + std::to_string(Tail) + " N=" + std::to_string(n) + " step " +
                              std::to_string(s);
    t.legacy.note(where + " (backend, legacy)", [&](Compare how) {
      return difference(a, b, how) + difference(ea, eb, P, "out_end", how) +
             difference(na, nb, P, "out_next", how);
    });
    t.exact.note(where + " (backend)", [&](Compare how) {
      return difference(d, b, how) + difference(ed, eb, P, "out_end", how) +
             difference(nd, nb, P, "out_next", how);
    });
    t.exact.note(where + " (width 1)", [&](Compare how) {
      return difference(d, c, how) + difference(ed, ec, P, "out_end", how) +
             difference(nd, nc, P, "out_next", how);
    });
  }
}

/// Mode counts: every tail length around one, two and three chunks, and longer runs.
std::vector<std::size_t> mode_counts(bool padded, int lanes) {
  std::vector<std::size_t> out;
  if (padded) {
    for (int c = 0; c <= 6; ++c) out.push_back(static_cast<std::size_t>(c * lanes));
    out.push_back(static_cast<std::size_t>(12 * lanes));
  } else {
    for (std::size_t k = 0; k <= 3 * 8 + 3; ++k) out.push_back(k);
    for (const std::size_t k : {37u, 48u, 95u, 96u, 97u}) out.push_back(k);
  }
  return out;
}

template <class T, int P, bool HasE, bool Tail>
void two_pass_counts(bool specials, KernelTallies& t) {
  for (const std::size_t n : mode_counts(!Tail, kernels::lanes_for<P>())) {
    run_two_pass<T, P, HasE, Tail, false>(n, 1000 + n * 7 + P, specials, t);
    if constexpr (Tail) run_two_pass<T, P, HasE, Tail, true>(n, 2000 + n * 7 + P, specials, t);
  }
}

template <class T, int P, bool HasX, bool HasE, bool Tail>
void fused_counts(bool specials, KernelTallies& t) {
  for (const std::size_t n : mode_counts(!Tail, kernels::lanes_for<P>()))
    run_fused<T, P, HasX, HasE, Tail>(n, 3000 + n * 11 + P, specials, t);
}

template <class T, int P>
void check_port_count(bool specials, KernelTallies& t) {
  two_pass_counts<T, P, false, true>(specials, t);
  two_pass_counts<T, P, true, true>(specials, t);
  two_pass_counts<T, P, false, false>(specials, t);
  two_pass_counts<T, P, true, false>(specials, t);
  {  // the fused step
    fused_counts<T, P, false, false, false>(specials, t);
    fused_counts<T, P, false, true, false>(specials, t);
    fused_counts<T, P, true, false, false>(specials, t);
    fused_counts<T, P, true, true, false>(specials, t);
    fused_counts<T, P, false, true, true>(specials, t);
    fused_counts<T, P, true, false, true>(specials, t);
    fused_counts<T, P, true, true, true>(specials, t);
  }
}

template <class T>
void check_kernels(bool specials) {
  KernelTallies t;
  check_port_count<T, 1>(specials, t);
  check_port_count<T, 2>(specials, t);
  check_port_count<T, 3>(specials, t);
  check_port_count<T, 4>(specials, t);
  const KernelTally& x = t.exact;
  const KernelTally& l = t.legacy;
  INFO(type_name<T>() << ": " << x.runs << " kernel runs against the negated kernels, " << x.differences
                      << " differ in value" << (x.first.empty() ? std::string() : " (first: " + x.first + ")")
                      << ", " << x.sign_only << " only in the sign of a zero"
                      << (x.first_sign.empty() ? std::string() : " (first: " + x.first_sign + ")") << "; "
                      << l.runs << " against the legacy kernels, " << l.differences << " differ in value"
                      << (l.first.empty() ? std::string() : " (first: " + l.first + ")"));
  CHECK(x.runs > 0);
  CHECK(x.differences == 0);
  CHECK(x.sign_only == 0);
  CHECK(l.runs > 0);
  CHECK(l.differences == 0);
  // The Level-1 change of signed zeros against the legacy kernels, where this build's legacy
  // loops kept the IEEE negation ("Signs" above): counted, not judged.
  if (l.sign_only > 0)
    WARN(type_name<T>() << ": " << l.sign_only << " of " << l.runs
                        << " kernel runs differ from the legacy kernels only in the sign of a zero (first: "
                        << l.first_sign << ")");
}

}  // namespace

TEST_CASE(
    "the layer's kernels equal the scalar kernels they replaced in value, and with the negated columns bit "
    "for bit",
    "[simd][kernels]") {
  constexpr int wd1 = kernels::kWidthFor<double, 1>, wd3 = kernels::kWidthFor<double, 3>;
  constexpr int wf1 = kernels::kWidthFor<float, 1>, wf3 = kernels::kWidthFor<float, 3>;
  INFO("backend " << simd::to_string(simd::kBackend) << ", widths double " << wd1 << "/" << wd3 << ", float "
                  << wf1 << "/" << wf3);
  SECTION("IEEE subnormals") {
    check_kernels<double>(false);
    check_kernels<float>(false);
    check_kernels<double>(true);
    check_kernels<float>(true);
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_kernels<double>(true);
    check_kernels<float>(true);
  }
}

// ---- The block layout (ADR-0003 6.3): the kernels on blocked columns against contiguous ones ----

namespace {

/// The four efforts of one step: random, or (nonfinite, the bank form's own steps) with one
/// infinite or NaN effort.
template <class T>
void step_efforts(Values<T>& gen, bool nonfinite, int s, T (&x)[4], T (&e)[4]) {
  for (int i = 0; i < 4; ++i) {
    x[i] = gen.in(T(-1), T(1));
    e[i] = gen.in(T(-1), T(1));
  }
  if (nonfinite && s == 2) e[s % 2] = std::numeric_limits<T>::infinity();
  if (nonfinite && s == 4) x[0] = std::numeric_limits<T>::quiet_NaN();
}

/// free_modes then apply_modes (audited or not), kSteps times, on contiguous columns and on the
/// same values in blocks (addressing A, stride s).
template <class T, int P, bool HasE, bool Tail, bool Audit, class A>
void run_two_pass_blocked(std::size_t n, std::uint64_t seed, bool specials, bool nonfinite, A addr,
                          KernelTally& t, long& touched) {
  Values<T> gen(seed);
  Modes<T> a(n, gen, specials);
  BlockedModes<T, P> b(a, addr.stride());
  const T h = T(0.5);
  for (int s = 0; s < kSteps; ++s) {
    T ext[4], eff[4];
    step_efforts(gen, nonfinite, s, ext, eff);
    double oa[P], ob[P];
    kernels::free_modes<T, P, HasE, Tail>(n, a.dv.data(), a.q.data(), a.v.data(), a.ndk.data(), a.ncq.data(),
                                          a.y0.data(), a.weights(), ext, h, oa);
    kernels::free_modes<T, P, HasE, Tail>(n, b.dv.data(), b.col(0), b.col(1), b.col(2), b.col(3), b.col(4),
                                          b.weights(), ext, h, ob, addr);
    const std::string where = std::string(type_name<T>()) + " P=" + std::to_string(P) +
                              " HasE=" + std::to_string(HasE) + " Tail=" + std::to_string(Tail) +
                              " stride=" + std::to_string(addr.stride()) + " N=" + std::to_string(n) +
                              " step " + std::to_string(s);
    t.note(where + " free (blocked)", [&](Compare how) {
      return difference(a, b.gathered(a), how) + difference(oa, ob, P, "out", how);
    });
    double da = 0, db = 0;
    if constexpr (Audit) {
      da = kernels::apply_modes_audited<T, P, HasE>(n, a.q.data(), a.v.data(), a.dv.data(), a.y0.data(),
                                                    a.dsp.data(), a.weights(), eff, h, oa);
      db = kernels::apply_modes_audited<T, P, HasE>(n, b.col(0), b.col(1), b.dv.data(), b.col(4),
                                                    b.dsp.data(), b.weights(), eff, h, ob, addr);
    } else {
      kernels::apply_modes<T, P, HasE, false, Tail>(n, a.q.data(), a.v.data(), a.dv.data(), a.y0.data(),
                                                    a.dsp.data(), a.weights(), eff, h, oa);
      kernels::apply_modes<T, P, HasE, false, Tail>(n, b.col(0), b.col(1), b.dv.data(), b.col(4),
                                                    b.dsp.data(), b.weights(), eff, h, ob, addr);
    }
    t.note(where + (Audit ? " apply audited (blocked)" : " apply (blocked)"), [&](Compare how) {
      return difference(a, b.gathered(a), how) + difference(oa, ob, P, "out", how) +
             difference(&da, &db, 1, "diss", how);
    });
  }
  if (!b.untouched(a)) ++touched;
}

/// step_modes, kSteps times, on contiguous and blocked columns.
template <class T, int P, bool HasX, bool HasE, bool Tail, class A>
void run_fused_blocked(std::size_t n, std::uint64_t seed, bool specials, bool nonfinite, A addr,
                       KernelTally& t, long& touched) {
  Values<T> gen(seed);
  Modes<T> a(n, gen, specials);
  BlockedModes<T, P> b(a, addr.stride());
  const T h = T(0.5);
  for (int s = 0; s < kSteps; ++s) {
    T x[4], e[4];
    step_efforts(gen, nonfinite, s, x, e);
    double ea[P], eb[P], na[P], nb[P];
    kernels::step_modes<T, P, HasX, HasE, Tail>(n, a.q.data(), a.v.data(), a.ndk.data(), a.ncq.data(),
                                                a.y0.data(), a.weights(), x, e, h, ea, na);
    kernels::step_modes<T, P, HasX, HasE, Tail>(n, b.col(0), b.col(1), b.col(2), b.col(3), b.col(4),
                                                b.weights(), x, e, h, eb, nb, addr);
    const std::string where = std::string(type_name<T>()) + " step_modes P=" + std::to_string(P) +
                              " HasX=" + std::to_string(HasX) + " HasE=" + std::to_string(HasE) +
                              " Tail=" + std::to_string(Tail) + " stride=" + std::to_string(addr.stride()) +
                              " N=" + std::to_string(n) + " step " + std::to_string(s);
    t.note(where + " (blocked)", [&](Compare how) {
      return difference(a, b.gathered(a), how) + difference(ea, eb, P, "out_end", how) +
             difference(na, nb, P, "out_next", how);
    });
  }
  if (!b.untouched(a)) ++touched;
}

template <class T, int P>
void check_port_count_blocked(bool specials, KernelTally& t, long& touched) {
  constexpr std::size_t L = static_cast<std::size_t>(kernels::lanes_for<P>());
  constexpr std::size_t S = L * (5 + P);  // StringLayout's block
  using Fixed = kernels::Blocked<S>;
  // The padded runs: the layout's stride known at compile time, no tail.
  for (const std::size_t n : mode_counts(true, kernels::lanes_for<P>())) {
    const std::uint64_t seed = 5000 + n * 13 + P;
    run_two_pass_blocked<T, P, false, false, false>(n, seed, specials, false, Fixed{}, t, touched);
    run_two_pass_blocked<T, P, true, false, false>(n, seed + 1, specials, false, Fixed{}, t, touched);
    {  // the fused step
      run_fused_blocked<T, P, false, false, false>(n, seed + 2, specials, false, Fixed{}, t, touched);
      run_fused_blocked<T, P, false, true, false>(n, seed + 3, specials, false, Fixed{}, t, touched);
      run_fused_blocked<T, P, true, false, false>(n, seed + 4, specials, false, Fixed{}, t, touched);
      run_fused_blocked<T, P, true, true, false>(n, seed + 5, specials, false, Fixed{}, t, touched);
    }
  }
  // The bank's form (the scalar tail): a layout string's own bank (its stride at run time, the
  // layout's and one with a gap) and the runs' steps with a non-finite effort (stride known).
  for (const std::size_t n : mode_counts(false, kernels::lanes_for<P>())) {
    const std::uint64_t seed = 7000 + n * 17 + P;
    for (const std::size_t s : {S, S + L}) {
      const kernels::Blocked<> rt{s};
      run_two_pass_blocked<T, P, false, true, false>(n, seed, specials, false, rt, t, touched);
      run_two_pass_blocked<T, P, true, true, false>(n, seed + 1, specials, false, rt, t, touched);
      run_two_pass_blocked<T, P, false, true, true>(n, seed + 2, specials, false, rt, t, touched);
      run_two_pass_blocked<T, P, true, true, true>(n, seed + 3, specials, false, rt, t, touched);
    }
    run_two_pass_blocked<T, P, true, true, false>(n, seed + 4, specials, true, Fixed{}, t, touched);
    {  // the fused step
      run_fused_blocked<T, P, false, true, true>(n, seed + 5, specials, true, Fixed{}, t, touched);
      run_fused_blocked<T, P, true, false, true>(n, seed + 6, specials, true, Fixed{}, t, touched);
      run_fused_blocked<T, P, true, true, true>(n, seed + 7, specials, true, Fixed{}, t, touched);
    }
  }
}

template <class T>
void check_kernels_blocked(bool specials) {
  KernelTally t;
  long touched = 0;
  check_port_count_blocked<T, 1>(specials, t, touched);
  check_port_count_blocked<T, 2>(specials, t, touched);
  check_port_count_blocked<T, 3>(specials, t, touched);
  check_port_count_blocked<T, 4>(specials, t, touched);
  INFO(type_name<T>() << ": " << t.runs << " kernel runs compared, " << t.differences << " differ in value"
                      << (t.first.empty() ? std::string() : " (first: " + t.first + ")") << ", "
                      << t.sign_only << " only in the sign of a zero"
                      << (t.first_sign.empty() ? std::string() : " (first: " + t.first_sign + ")") << ", "
                      << touched << " block stores touched outside their columns");
  CHECK(t.runs > 0);
  CHECK(t.differences == 0);
  CHECK(touched == 0);
  CHECK(t.sign_only == 0);
}

}  // namespace

TEST_CASE("the kernels on blocked columns equal the kernels on contiguous columns, bit for bit",
          "[simd][kernels][blocks]") {
  INFO("backend " << simd::to_string(simd::kBackend));
  SECTION("IEEE subnormals") {
    check_kernels_blocked<double>(false);
    check_kernels_blocked<float>(false);
    check_kernels_blocked<double>(true);
    check_kernels_blocked<float>(true);
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_kernels_blocked<double>(true);
    check_kernels_blocked<float>(true);
  }
}

// ---- The board's dot blocks (ADR-0003 6.3): eight ports through the layer ----

namespace {

/// One value of a dot block's columns: moderate, or (specials) a special value or a tiny one whose
/// products underflow to a zero of either sign (so lane sums of -0 occur, IEEE or flushed);
/// infinities and NaN only with nonfinite (else they would make most longer sums NaN).
template <class T>
T dot_value(Values<T>& gen, bool specials, bool nonfinite, std::size_t k, int column) {
  if (!specials) return gen.in(T(-1), T(1));
  switch ((k + static_cast<std::size_t>(column)) % 4) {
    case 0: {
      const T s = gen.next();
      return (nonfinite || std::isfinite(s)) ? s : gen.in(T(-1), T(1));
    }
    case 1: {
      using L = std::numeric_limits<T>;
      const T tiny = std::ldexp(gen.in(T(0.5), T(1)), L::min_exponent - 4 - static_cast<int>(k % 24));
      return (k / 4 + static_cast<std::size_t>(column)) % 2 == 0 ? tiny : -tiny;
    }
    case 2:
      return (k + static_cast<std::size_t>(column)) % 3 == 0 ? -T(0) : T(0);
    default:
      return gen.in(T(-1), T(1));
  }
}

/// kernels::dot_block<T, B> at the backend's width and at width 1, against the frozen four-lane
/// block of the same B ports (legacy_dot_block.hpp) and against each port alone in a one-port
/// frozen block: every port's sum, bit for bit (a NaN as a NaN).
/// The values of a dot block run: moderate ones; specials (dot_value), with or without infinities
/// and NaN; or products that all underflow to zero, negative on the even ports (x tiny and positive,
/// the weights tiny, negative on the even ports): with a fused multiply-add every lane of those
/// ports, and their sums, are -0, IEEE or flushed.
enum class DotValues { moderate, specials, nonfinite, underflow };

template <class T, int B>
void run_dot(std::size_t n, std::uint64_t seed, DotValues kind, KernelTally& t, long (&zeros)[2]) {
  Values<T> gen(seed);
  std::vector<T> x(n + 1, T(0));
  std::vector<T> w[B];
  for (int b = 0; b < B; ++b) w[b].assign(n + 1, T(0));
  const bool specials = kind != DotValues::moderate;
  const bool nonfinite = kind == DotValues::nonfinite;
  using L = std::numeric_limits<T>;
  for (std::size_t k = 0; k < n; ++k) {
    if (kind == DotValues::underflow) {
      // A normal number whose square lies below the smallest subnormal.
      const auto tiny = [&] {
        return std::ldexp(gen.in(T(0.5), T(1)), (L::min_exponent - L::digits) / 2 - 3);
      };
      x[k] = tiny();
      for (int b = 0; b < B; ++b) w[b][k] = b % 2 == 0 ? -tiny() : tiny();
      continue;
    }
    x[k] = dot_value(gen, specials, nonfinite, k, 0);
    for (int b = 0; b < B; ++b) w[b][k] = dot_value(gen, specials, nonfinite, k, b + 1);
  }
  const T* wp[B];
  for (int b = 0; b < B; ++b) wp[b] = w[b].data();
  double ref[B], native[B], width1[B], alone[B];
  legacy::dot_block<T, B>(n, wp, x.data(), ref);
  kernels::dot_block<T, B>(n, wp, x.data(), native);
  kernels::dot_block<T, B, 1>(n, wp, x.data(), width1);
  for (int b = 0; b < B; ++b) legacy::dot_block<T, 1>(n, wp + b, x.data(), alone + b);
  const char* kinds[] = {"moderate", "specials", "non-finite", "underflow"};
  const std::string where = std::string(type_name<T>()) + " dot_block B=" + std::to_string(B) +
                            " N=" + std::to_string(n) + " " + kinds[static_cast<int>(kind)];
  t.note(where + " (backend)", [&](Compare how) { return difference(ref, native, B, "out", how); });
  t.note(where + " (width 1)", [&](Compare how) { return difference(ref, width1, B, "out", how); });
  t.note(where + " (each port alone)", [&](Compare how) { return difference(ref, alone, B, "out", how); });
  for (int b = 0; b < B; ++b)
    if (ref[b] == 0.0) ++zeros[std::signbit(ref[b]) ? 1 : 0];
}

template <class T, int B>
void dot_counts(bool specials, KernelTally& t, long (&zeros)[2]) {
  for (const std::size_t n : mode_counts(false, kernels::kDotLanes))
    for (std::uint64_t r = 0; r < 4; ++r) {
      const DotValues kind = !specials ? DotValues::moderate
                             : r == 2  ? DotValues::underflow
                             : r == 3  ? DotValues::nonfinite
                                       : DotValues::specials;
      run_dot<T, B>(n, 5000 + n * 13 + B * 101 + r, kind, t, zeros);
    }
}

/// Every block size multi_dot runs (eight, and one to seven for the rest of the ports). The sums
/// hold no negation, so no compiler rewrite may change a bit: every build checks every sign.
template <class T>
void check_dot_blocks(bool specials) {
  KernelTally t;
  long zeros[2] = {0, 0};  // sums of +0 and of -0 among the frozen blocks' outputs
  dot_counts<T, 1>(specials, t, zeros);
  dot_counts<T, 2>(specials, t, zeros);
  dot_counts<T, 3>(specials, t, zeros);
  dot_counts<T, 4>(specials, t, zeros);
  dot_counts<T, 5>(specials, t, zeros);
  dot_counts<T, 6>(specials, t, zeros);
  dot_counts<T, 7>(specials, t, zeros);
  dot_counts<T, 8>(specials, t, zeros);
  INFO(type_name<T>() << ": " << t.runs << " dot block runs compared, " << t.differences << " differ in value"
                      << (t.first.empty() ? std::string() : " (first: " + t.first + ")") << ", "
                      << t.sign_only << " only in the sign of a zero"
                      << (t.first_sign.empty() ? std::string() : " (first: " + t.first_sign + ")") << "; "
                      << zeros[0] << " sums of +0, " << zeros[1] << " of -0");
  CHECK(t.runs > 0);
  CHECK(t.differences == 0);
  CHECK(t.sign_only == 0);
  if (specials) {  // zero sums of both signs (-0 needs a fused multiply-add: run_dot)
    CHECK(zeros[0] > 0);
    if (bdsm::kFastFma<T>) CHECK(zeros[1] > 0);
  }
}

}  // namespace

TEST_CASE("the board's dot blocks equal the four-port blocks they replaced, bit for bit",
          "[simd][kernels][dot]") {
  constexpr int wd = simd::chunk_width<double, kernels::kDotLanes>();
  constexpr int wf = simd::chunk_width<float, kernels::kDotLanes>();
  INFO("backend " << simd::to_string(simd::kBackend) << ", dot block widths double " << wd << ", float "
                  << wf);
  SECTION("IEEE subnormals") {
    check_dot_blocks<double>(false);
    check_dot_blocks<float>(false);
    check_dot_blocks<double>(true);
    check_dot_blocks<float>(true);
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_dot_blocks<double>(true);
    check_dot_blocks<float>(true);
  }
}

// ---- Padding (ADR-0003 6.3): an inert chunk changes no value of a padded run ----

namespace {

/// The values of a padding run: Modes' moderate ones or specials; or states and weights whose
/// products are subnormal (flushed: a zero of their sign under flush-to-zero) or too small for a
/// subnormal (underflow: a zero of their sign with a fused multiply-add), negative for most modes,
/// so that lane sums of -0 occur.
enum class PadValues { moderate, specials, flushed, underflow };

template <class T>
Modes<T> pad_modes(std::size_t n, Values<T>& gen, PadValues kind) {
  Modes<T> m(n, gen, kind == PadValues::specials);
  if (kind == PadValues::flushed || kind == PadValues::underflow) {
    using L = std::numeric_limits<T>;
    const T tiny = std::ldexp(T(1), (L::min_exponent - L::digits) / 2 - 3);
    for (std::size_t k = 0; k < n; ++k) {
      const T sign = k % 7 == 3 ? T(1) : T(-1);
      m.q[k] = T(0);
      if (kind == PadValues::flushed) {
        m.v[k] = sign * L::min() * gen.in(T(1.5), T(2));
        for (auto& wa : m.w) wa[k] = gen.in(T(0.25), T(0.5));
      } else {
        m.v[k] = sign * tiny * gen.in(T(0.5), T(1));
        for (auto& wa : m.w) wa[k] = tiny * gen.in(T(0.5), T(1));
      }
    }
  }
  return m;
}

/// What a padding run saw: its comparisons and the reference's sums of -0.
struct PadTally {
  KernelTally t;
  long negative_zero_sums = 0;
};

/// Where a short run (n4 slots) and a reference over the inert chunk too (n8 slots) differ: q and
/// v over every slot, dv over the short run's (the reference also writes the inert chunk's).
template <class T>
std::string pad_difference(const Modes<T>& a, const Modes<T>& b, std::size_t n4, Compare how) {
  for (std::size_t k = 0; k < a.q.size(); ++k) {
    if (!matches(a.q[k], b.q[k], how)) return "q[" + std::to_string(k) + "]";
    if (!matches(a.v[k], b.v[k], how)) return "v[" + std::to_string(k) + "]";
    if (k < n4 && !matches(a.dv[k], b.dv[k], how)) return "dv[" + std::to_string(k) + "]";
  }
  return {};
}

void count_negative_zeros(const double* o, int n, long& c) {
  for (int i = 0; i < n; ++i)
    if (o[i] == 0.0 && std::signbit(o[i])) ++c;
}

/// The padded kernels of P ports (P >= 3: four-mode chunks) on n modes, two copies: padded to 8
/// slots (the reference) and to 4, as StringLayout pads such a segment; kSteps steps of free and
/// apply (and, for three ports, of the fused step on two more copies). Each kernel's sums and state
/// in every value; a zero's sign may differ where a lane of -0 meets the reference's extra inert
/// chunk (mode_kernels.hpp, "Padding"), and such runs are counted.
template <class T, int P, bool HasE>
void run_pad(std::size_t n, std::uint64_t seed, PadValues kind, PadTally& pt) {
  static_assert(kernels::lanes_for<P>() == 4, "the four-mode chunks");
  Values<T> gen(seed);
  const std::size_t n8 = (n + 7) / 8 * 8;
  const std::size_t n4 = (n + 3) / 4 * 4;
  Modes<T> a = pad_modes<T>(n, gen, kind);
  Modes<T> b = a;
  const T h = T(0.5);
  const std::string where0 = std::string(type_name<T>()) + " P=" + std::to_string(P) +
                             " HasE=" + std::to_string(HasE) + " N=" + std::to_string(n) + " kind " +
                             std::to_string(static_cast<int>(kind));
  for (int s = 0; s < kSteps; ++s) {
    T ext[4], eff[4];
    for (int i = 0; i < 4; ++i) {
      ext[i] = gen.in(T(-1), T(1));
      eff[i] = gen.in(T(-1), T(1));
    }
    double oa[P], ob[P];
    kernels::free_modes<T, P, HasE, false>(n8, a.dv.data(), a.q.data(), a.v.data(), a.ndk.data(),
                                           a.ncq.data(), a.y0.data(), a.weights(), ext, h, oa);
    kernels::free_modes<T, P, HasE, false>(n4, b.dv.data(), b.q.data(), b.v.data(), b.ndk.data(),
                                           b.ncq.data(), b.y0.data(), b.weights(), ext, h, ob);
    const std::string where = where0 + " step " + std::to_string(s);
    pt.t.note(where + " free",
              [&](Compare how) { return pad_difference(a, b, n4, how) + difference(oa, ob, P, "out", how); });
    count_negative_zeros(oa, P, pt.negative_zero_sums);
    kernels::apply_modes<T, P, HasE, false, false>(n8, a.q.data(), a.v.data(), a.dv.data(), a.y0.data(),
                                                   a.dsp.data(), a.weights(), eff, h, oa);
    kernels::apply_modes<T, P, HasE, false, false>(n4, b.q.data(), b.v.data(), b.dv.data(), b.y0.data(),
                                                   b.dsp.data(), b.weights(), eff, h, ob);
    pt.t.note(where + " apply",
              [&](Compare how) { return pad_difference(a, b, n4, how) + difference(oa, ob, P, "out", how); });
    count_negative_zeros(oa, P, pt.negative_zero_sums);
  }
  if constexpr (P == 3) {
    Values<T> gen2(seed + 1);
    Modes<T> d = pad_modes<T>(n, gen2, kind);
    Modes<T> e = d;
    for (int s = 0; s < kSteps; ++s) {
      T x[4], ef[4];
      for (int i = 0; i < 4; ++i) {
        x[i] = (s % 2 == 0) ? gen2.in(T(-1), T(1)) : T(0);
        ef[i] = HasE ? gen2.in(T(-1), T(1)) : T(0);
      }
      double ed[P], ee[P], nd[P], ne[P];
      const auto step = [&](Modes<T>& m, std::size_t slots, double* oe, double* on) {
        if (s % 2 == 0)
          kernels::step_modes<T, P, true, HasE, false>(slots, m.q.data(), m.v.data(), m.ndk.data(),
                                                       m.ncq.data(), m.y0.data(), m.weights(), x, ef, h, oe,
                                                       on);
        else
          kernels::step_modes<T, P, false, HasE, false>(slots, m.q.data(), m.v.data(), m.ndk.data(),
                                                        m.ncq.data(), m.y0.data(), m.weights(), x, ef, h, oe,
                                                        on);
      };
      step(d, n8, ed, nd);
      step(e, n4, ee, ne);
      const std::string where = where0 + " fused step " + std::to_string(s);
      pt.t.note(where, [&](Compare how) {
        return pad_difference(d, e, n4, how) + difference(ed, ee, P, "out_end", how) +
               difference(nd, ne, P, "out_next", how);
      });
      count_negative_zeros(ed, P, pt.negative_zero_sums);
    }
  }
}

template <class T, int P>
void pad_counts(PadValues kind, PadTally& pt) {
  for (std::size_t n = 1; n <= 3 * 8 + 4; ++n) {
    run_pad<T, P, false>(n, 7000 + n * 17 + P, kind, pt);
    run_pad<T, P, true>(n, 8000 + n * 17 + P, kind, pt);
  }
  for (const std::size_t n : {36u, 44u, 47u, 92u, 100u}) {
    run_pad<T, P, false>(n, 7000 + n * 17 + P, kind, pt);
    run_pad<T, P, true>(n, 8000 + n * 17 + P, kind, pt);
  }
}

/// Every padded kernel with four-mode chunks: the run padded to four slots gives the eight-slot
/// reference's values on every build, and its runs that differ only in a zero's sign are counted
/// (where the reference has sums of -0, when `sensitive`: the value sets that make such sums).
template <class T>
void check_padding(PadValues kind, bool sensitive) {
  PadTally pt;
  pad_counts<T, 3>(kind, pt);
  pad_counts<T, 4>(kind, pt);
  INFO(type_name<T>() << " kind " << static_cast<int>(kind) << ": " << pt.t.runs << " runs compared, "
                      << pt.t.differences << " differ in value"
                      << (pt.t.first.empty() ? std::string() : " (first: " + pt.t.first + ")") << ", "
                      << pt.t.sign_only << " only in the sign of a zero"
                      << (pt.t.first_sign.empty() ? std::string() : " (first: " + pt.t.first_sign + ")")
                      << "; " << pt.negative_zero_sums << " sums of -0 in the reference");
  CHECK(pt.t.runs > 0);
  CHECK(pt.t.differences == 0);
  if (sensitive) CHECK(pt.negative_zero_sums > 0);
  if (pt.t.sign_only > 0)
    WARN(type_name<T>() << " kind " << static_cast<int>(kind) << ": " << pt.t.sign_only << " of " << pt.t.runs
                        << " runs padded to four slots differ from eight-slot padding only in a zero's sign");
}

}  // namespace

TEST_CASE("a padded run one inert chunk short gives the full padding's values", "[simd][kernels][padding]") {
  INFO("backend " << simd::to_string(simd::kBackend));
  SECTION("IEEE subnormals") {
    check_padding<double>(PadValues::moderate, false);
    check_padding<float>(PadValues::moderate, false);
    check_padding<double>(PadValues::specials, false);
    check_padding<float>(PadValues::specials, false);
    check_padding<double>(PadValues::underflow, bdsm::kFastFma<double>);
    check_padding<float>(PadValues::underflow, bdsm::kFastFma<float>);
  }
  // The value sets reach sums of -0 (the test's own check) where the multiply-add is fused: unfused
  // (x86-64 without FMA), a product flushed or underflowed to -0 is added to a lane of +0, which
  // stays +0.
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_padding<double>(PadValues::specials, false);
    check_padding<float>(PadValues::specials, false);
    check_padding<double>(PadValues::flushed, bdsm::kFastFma<double>);
    check_padding<float>(PadValues::flushed, bdsm::kFastFma<float>);
    check_padding<double>(PadValues::underflow, bdsm::kFastFma<double>);
    check_padding<float>(PadValues::underflow, bdsm::kFastFma<float>);
  }
}

namespace {

/// Modes whose free increment is an exact zero, by mode k (case k % 5): 0 at rest, q = v = +0 (the
/// terms (-c_q)(q + h v) and (-delta) v both -0); 1 q = +0, v = -0 (zero terms of opposite signs, -0
/// and +0); 2 q = v = -0 (both +0); 3 an exact cancellation (q = -1, v = 1, h = 1/2, c_q = 3,
/// delta = 3/2: the terms 3/2 and -3/2); 4 an inert or unset mode at rest (c_q = delta = 0, the
/// negated columns -0: both terms -0). free_modes writes each increment to dv over two whole chunks
/// and a scalar tail of three, at the backend's width and at width 1, and the legacy kernels,
/// -fmadd(c_q, q + h v, delta v), on the same modes. ADR-0003 6.3's third row (approved on
/// 2026-12-13; docs/PROGRESS.md, P5b): zero terms of opposite signs or an exact cancellation give
/// +0 in every build, where the legacy vector loops gave -0; a mode at rest, inert or not, gives
/// -0, as the legacy kernels did in every build.
template <class T, int P>
void check_zero_increments() {
  const auto n = static_cast<std::size_t>(2 * kernels::lanes_for<P>() + 3);
  std::vector<T> q(n), v(n), ncq(n), ndk(n), cq(n), dk(n), y0(n, T(0)), w(n, T(1));
  for (std::size_t k = 0; k < n; ++k) {
    const std::size_t c = k % 5;
    q[k] = c == 3 ? T(-1) : c == 2 ? T(-0.0) : T(0);
    v[k] = c == 3 ? T(1) : c == 1 || c == 2 ? T(-0.0) : T(0);
    cq[k] = c == 4 ? T(0) : T(3);
    dk[k] = c == 4 ? T(0) : c == 3 ? T(1.5) : T(0.25);
    ncq[k] = -cq[k];
    ndk[k] = -dk[k];
  }
  const T* wp[4] = {w.data(), w.data(), w.data(), w.data()};
  const T eff[4] = {};  // unread without efforts, but the legacy kernels load it
  const T h = T(0.5);
  std::vector<T> dv(n), dv1(n), dvl(n);
  double out[P], out1[P], outl[P];
  kernels::free_modes<T, P, false>(n, dv.data(), q.data(), v.data(), ndk.data(), ncq.data(), y0.data(), wp,
                                   eff, h, out);
  kernels::free_modes<T, P, false, true, 1>(n, dv1.data(), q.data(), v.data(), ndk.data(), ncq.data(),
                                            y0.data(), wp, eff, h, out1);
  legacy::free_modes<T, P, false>(n, dvl.data(), q.data(), v.data(), dk.data(), cq.data(), y0.data(), wp, eff,
                                  h, outl);
  for (std::size_t k = 0; k < n; ++k) {
    const bool at_rest = k % 5 == 0 || k % 5 == 4;
    INFO(type_name<T>() << " P=" << P << " mode " << k << " (case " << k % 5 << "): increment " << dv[k]
                        << ", at width 1 " << dv1[k] << ", legacy " << dvl[k]);
    CHECK(dv[k] == T(0));
    CHECK(same(dv[k], dv1[k]));
    CHECK(std::signbit(dv[k]) == at_rest);
    if (at_rest) CHECK(std::signbit(dvl[k]));
  }
}

}  // namespace

TEST_CASE("the sign of an exactly zero free increment follows its terms on every backend",
          "[simd][kernels][signs]") {
  INFO("backend " << simd::to_string(simd::kBackend));
  check_zero_increments<double, 1>();
  check_zero_increments<double, 3>();
  check_zero_increments<float, 1>();
  check_zero_increments<float, 3>();
}

// ---------------------------------------------------------------------------------------------------
// bdsm::min_num (fp.hpp): a minimum whose sign for two zeros the source decides
// ---------------------------------------------------------------------------------------------------

namespace {

/// Every pair of special and ordinary values of type T, in both orders: min_num(a, b) and
/// min_num(b, a) have the same bits, and those bits are the expected minimum (a NaN ignored unless
/// both are; of two equal values -0 if either is -0; else the smaller).
template <class T>
void check_min_num() {
  using Bits = std::conditional_t<std::is_same_v<T, double>, std::uint64_t, std::uint32_t>;
  const T inf = std::numeric_limits<T>::infinity();
  const T nan = std::numeric_limits<T>::quiet_NaN();
  const T tiny = std::numeric_limits<T>::denorm_min();
  const T values[] = {T(-0.0), T(0.0), T(1), T(-1), tiny, -tiny, inf, -inf, nan, T(2.5)};
  for (const T a : values) {
    for (const T b : values) {
      INFO("a " << a << " (sign " << std::signbit(a) << "), b " << b << " (sign " << std::signbit(b) << ")");
      const T ab = bdsm::min_num(a, b);
      const T ba = bdsm::min_num(b, a);
      if (std::isnan(a) && std::isnan(b)) {  // both NaN: a NaN (its payload is not the claim)
        CHECK(std::isnan(ab));
        CHECK(std::isnan(ba));
        continue;
      }
      T expect;
      if (std::isnan(a))
        expect = b;
      else if (std::isnan(b))
        expect = a;
      else if (a == b)
        expect = (a == T(0) && (std::signbit(a) || std::signbit(b))) ? T(-0.0) : a;
      else
        expect = a < b ? a : b;
      CHECK(std::bit_cast<Bits>(ab) == std::bit_cast<Bits>(expect));
      CHECK(std::bit_cast<Bits>(ba) == std::bit_cast<Bits>(expect));  // symmetric, bit for bit
    }
  }
}

}  // namespace

// Claim: bdsm::min_num(a, b) is IEEE 754-2019's minimumNumber, bit for bit and in either order: -0 for
// two zeros of either sign, the number of a number and a NaN, else the smaller; so two copies of one
// minimum agree whatever order a compiler hands its operands in (std::fmin(-0, +0) may return either
// zero, and on x86-64's GCC two copies of one fmin gave different zeros: fp.hpp). Method: every pair
// of signed zeros, ones, subnormals, infinities, a NaN and 2.5, both orders, against the expected bits;
// float and double.
TEST_CASE("min_num: -0 below +0 and NaN ignored, in either order", "[fp]") {
  check_min_num<double>();
  check_min_num<float>();
}
