// -- Tests / real FFT: a transform against the sum that defines it ------------------------------------------
// OBJECT:    the tests of bdsm/output/real_fft.hpp: the transform of eight real signals side by side, and its
//            inverse.
// INVARIANT: the bounds are a theorem's, not measured ones; what is said to be the same is the same to the
//            last bit.
// ENFORCED:  by construction (the reference is the defining sum in twice the digits; bits are compared as
//            bits).
// SEE:       bdsm/output/real_fft.hpp (what is tested); bdsm/la/dd.hpp (the digits of the reference);
//            N. J. Higham, Accuracy and Stability of Numerical Algorithms, 2nd ed., theorem 24.2 (the bound).
//
// Why it matters. The microphones hear the instrument through long filters that are applied in the
// frequencies. A wrong sign or a wrong place in the transform would sound like a wrong microphone, at some
// block length and not at others, and nothing that is audible would point here.
//
// How it shows it.
//
//   1. The definition. X[k] = sum_t x[t] e^(-2 pi i k t / n), summed up as it stands with some 32 digits,
//   must
//      be what the transform gives, up to rounding.
//   2. The way back returns the samples.
//   3. A lane does not know its neighbours, and a machine's vector width changes nothing: the same bits.
//
// The bound. A transform of n = 2^t numbers by passes that each do a few operations loses at most t eta /
// (1 - t eta) of the result's length (the root of the sum of squares over all bins), with eta = mu + g4 (sqrt
// 2 + mu), g4 = 4 u / (1 - 4 u), u the unit of rounding and mu the error of the tables, here one u. That is
// 6.7 u a pass of pairs. A pass of fours does two passes' work with fewer roundings, one of threes less than
// two passes' work with no more, and taking the two halves of a real signal apart is one pass of pairs more.
// So t = log2(n) + 1, rounded up where n has a three in it.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <numeric>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"

namespace {

using bdsm::la::Dd;
constexpr int kLanes = 8;

/// The bound of the overview for n samples, relative to the length of the result.
template <class T>
double bound(int n) {
  const double u = 0.5 * static_cast<double>(std::numeric_limits<T>::epsilon()), g4 = 4 * u / (1 - 4 * u);
  const double eta = u + g4 * (std::sqrt(2.0) + u), t = std::ceil(std::log2(n)) + 1;
  return t * eta / (1 - t * eta);
}

/// A transform with its memory and its work space.
template <class T, int W = bdsm::simd::chunk_width<T, 8>()>
struct Ready {
  explicit Ready(int n) : arena(bdsm::output::RealFft<T, W>::required_bytes(n)) {
    REQUIRE(fft.init(arena, n) == bdsm::Status::ok);
    REQUIRE(arena.used() == bdsm::output::RealFft<T, W>::required_bytes(n));
    work.assign(fft.work(), T(0));
  }
  bdsm::HeapArena arena;
  bdsm::output::RealFft<T, W> fft;
  std::vector<T> work;
};

/// n samples of eight signals: noise, each lane at a loudness of its own.
template <class T>
std::vector<T> noise(int n, unsigned seed) {
  std::mt19937_64 g(seed);
  std::normal_distribution<double> d;
  std::vector<T> x(static_cast<std::size_t>(n) * kLanes);
  for (std::size_t i = 0; i < x.size(); ++i)
    x[i] = static_cast<T>(d(g) * std::ldexp(1.0, static_cast<int>(i % kLanes) - 4));
  return x;
}

/// e^(-2 pi i k / n) in some 32 digits, by the series of sine and cosine for the angle folded to an eighth.
struct Turn {
  Dd c, s;
};
Turn turn(long k, long n) {
  k %= n;
  // q: the eighth of the circle; r: how far from the nearest quarter's edge, in units of 1/(8 n) of the
  // circle.
  const long q = 8 * k / n, r = q % 2 == 0 ? 8 * k - q * n : (q + 1) * n - 8 * k;
  const Dd two_pi{6.283185307179586, 2.4492935982947064e-16},
      a = two_pi * Dd(static_cast<double>(r)) / Dd(8.0 * static_cast<double>(n));
  Dd c = 1.0, s = a, tc = 1.0, ts = a;
  for (int i = 1; i < 16; ++i) {
    tc = tc * a * a / Dd(-(2.0 * i - 1) * (2.0 * i)), c += tc;
    ts = ts * a * a / Dd(-(2.0 * i) * (2.0 * i + 1)), s += ts;
  }
  if (q % 4 == 1 || q % 4 == 2) std::swap(c, s);
  if (q >= 2 && q < 6) c = -c;
  if (q >= 4) s = -s;
  return {c, -s};
}

/// The same number, bit for bit.
template <class T>
bool same(T a, T b) {
  using U = std::conditional_t<sizeof(T) == 8, std::uint64_t, std::uint32_t>;
  return std::bit_cast<U>(a) == std::bit_cast<U>(b);
}

/// The defining sum in 32 digits against forward(), every bin of one lane after the other.
template <class T>
void against_the_sum(int n) {
  Ready<T> r(n);
  const int bins = n / 2 + 1;
  const auto x = noise<T>(n, 11);
  std::vector<T> re(static_cast<std::size_t>(bins) * kLanes), im(re);
  r.fft.forward(x.data(), re.data(), im.data(), r.work.data());
  std::vector<Turn> table;
  for (int k = 0; k < n; ++k) table.push_back(turn(k, n));
  for (int l = 0; l < kLanes; l += 3) {
    double wrong = 0, whole = 0;
    for (int k = 0; k < bins; ++k) {
      Dd sr = 0.0, si = 0.0;
      for (int t = 0; t < n; ++t) {
        const Turn& w = table[static_cast<std::size_t>(static_cast<long>(k) * t % n)];
        const Dd v = static_cast<double>(x[static_cast<std::size_t>(t * kLanes + l)]);
        sr += v * w.c, si += v * w.s;
      }
      const std::size_t i = static_cast<std::size_t>(k * kLanes + l);
      const double dr = (sr - Dd(static_cast<double>(re[i]))).hi,
                   di = (si - Dd(static_cast<double>(im[i]))).hi;
      const double twice = k == 0 || k == n / 2 ? 1 : 2;  // every other bin stands for its conjugate as well
      wrong += twice * (dr * dr + di * di), whole += twice * (sr.hi * sr.hi + si.hi * si.hi);
    }
    INFO("n " << n << ", signal " << l << ": relative error " << std::sqrt(wrong / whole) << ", bound "
              << bound<T>(n));
    CHECK(std::sqrt(wrong / whole) <= bound<T>(n));
  }
}

}  // namespace

// The powers of two from 8 to 2,048 and three times those from 4 to 512, in double and in float, so every
// kind of last pass (fours, pairs, threes, both), and noise at levels 128 times apart in neighbouring lanes.
// Measured on 2026-12-25 (arm64): 0.044 of the bound at most, in both types.
TEST_CASE("every bin is the direct sum's, to the bound that rounding obeys", "[fft]") {
  for (int n = 8; n <= 2048; n *= 2) {
    against_the_sum<double>(n);
    against_the_sum<float>(n);
  }
  for (int n = 12; n <= 1536; n *= 2) {
    against_the_sum<double>(n);
    against_the_sum<float>(n);
  }
}

// complex() has no reference of its own, because it is forward()'s inside: the transform of the complex
// samples x[2t] + i x[2t+1] must be what the definition puts together from forward()'s bins of the even
// samples and of the odd ones, Z[k] = E[k] + i O[k], to the bound of the three transforms together. The
// frequencies above h/2 are those below zero, E and O at h - k conjugated.
TEST_CASE("complex samples have their own transform", "[fft]") {
  const auto check = []<class T>(T, int n) {
    const int h = n / 2;
    Ready<T> whole(n), half(h);
    const auto x = noise<T>(n, 7);
    const auto numbers = static_cast<std::size_t>(h) * kLanes;
    std::vector<T> re(numbers), im(numbers), er(numbers), ei(numbers), odd_r(numbers), odd_i(numbers);
    for (std::size_t i = 0; i < numbers; ++i) {
      const std::size_t t = i / kLanes, l = i % kLanes;
      re[i] = x[2 * t * kLanes + l], im[i] = x[(2 * t + 1) * kLanes + l];
    }
    half.fft.forward(re.data(), er.data(), ei.data(), half.work.data());
    half.fft.forward(im.data(), odd_r.data(), odd_i.data(), half.work.data());
    whole.fft.complex(re.data(), im.data(), whole.work.data());
    double wrong = 0, all = 0;
    for (int k = 0; k < h; ++k)
      for (int l = 0; l < kLanes; l += 3) {  // each at a loudness of its own: signal by signal below
        const auto i = static_cast<std::size_t>(k * kLanes + l);
        const auto j = static_cast<std::size_t>((k <= h / 2 ? k : h - k) * kLanes + l);
        const double sign = k <= h / 2 ? 1 : -1;
        const double zr = static_cast<double>(er[j]) - sign * static_cast<double>(odd_i[j]);
        const double zi = sign * static_cast<double>(ei[j]) + static_cast<double>(odd_r[j]);
        const double dr = static_cast<double>(re[i]) - zr, di = static_cast<double>(im[i]) - zi;
        const double level = std::ldexp(1.0, 2 * (4 - l));  // the lanes' loudness taken out again
        wrong += level * (dr * dr + di * di), all += level * (zr * zr + zi * zi);
      }
    INFO("n " << n << ": relative error " << std::sqrt(wrong / all));
    CHECK(std::sqrt(wrong / all) <= 3 * bound<T>(n));
  };
  for (const int n : {16, 48, 96, 128, 192, 256, 384}) check(double{}, n), check(float{}, n);
}

// inverse(forward(x)) against x, up to the longest transform the microphones use. Two transforms, so twice
// the bound; the scaling by 1/n is exact for a power of two and one rounding otherwise. Measured on
// 2026-12-25 (arm64): 0.037 of it.
TEST_CASE("there and back again", "[fft]") {
  const auto check = []<class T>(T, int n) {
    Ready<T> r(n);
    const auto x = noise<T>(n, 5);
    std::vector<T> re(static_cast<std::size_t>(n / 2 + 1) * kLanes), im(re), y(x.size());
    r.fft.forward(x.data(), re.data(), im.data(), r.work.data());
    r.fft.inverse(re.data(), im.data(), y.data(), r.work.data());
    for (std::size_t l = 0; l < kLanes; ++l) {
      double wrong = 0, whole = 0;
      for (std::size_t t = l; t < x.size(); t += kLanes) {
        const double d = static_cast<double>(y[t]) - static_cast<double>(x[t]);
        wrong += d * d, whole += static_cast<double>(x[t]) * static_cast<double>(x[t]);
      }
      INFO("n " << n << ", signal " << l << ": relative error " << std::sqrt(wrong / whole));
      CHECK(std::sqrt(wrong / whole) <= 2 * bound<T>(n) * 1.01);
    }
  };
  for (int n = 8; n <= 16384; n *= 2) check(double{}, n), check(float{}, n);
  for (int n = 12; n <= 3072; n *= 2) check(double{}, n), check(float{}, n);
}

// Signal 3 by itself, with its neighbours silent, and among seven others that change: the same bits in every
// bin, and in every sample of the way back. The filters rely on it: which signals share a vector is only a
// matter of their order.
TEST_CASE("a signal's result does not depend on its neighbours", "[fft]") {
  constexpr int n = 512;
  Ready<bdsm::sample_t> r(n);
  using Samples = std::vector<bdsm::sample_t>;
  const Samples a = noise<bdsm::sample_t>(n, 1);
  Samples b = noise<bdsm::sample_t>(n, 2), c = b;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (i % kLanes == 3)
      b[i] = c[i] = a[i];
    else
      c[i] = 0;
  }
  std::vector<Samples> out;
  for (const Samples* x : std::initializer_list<const Samples*>{&a, &b, &c}) {
    Samples re(static_cast<std::size_t>(n / 2 + 1) * kLanes), im(re), y(x->size());
    r.fft.forward(x->data(), re.data(), im.data(), r.work.data());
    r.fft.inverse(re.data(), im.data(), y.data(), r.work.data());
    re.insert(re.end(), im.begin(), im.end());
    re.insert(re.end(), y.begin(), y.end());
    out.push_back(re);
  }
  bool equal = true;
  for (std::size_t i = 3; i < out[0].size(); i += kLanes)
    equal = equal && same(out[0][i], out[1][i]) && same(out[0][i], out[2][i]);
  CHECK(equal);
}

// The transform written for one lane at a time (vectors of width 1, the layer's plain C++ reference) against
// the machine's widest vectors: the same bits, for lengths with each kind of last pass.
TEST_CASE("a vector's width changes no bit", "[fft]") {
  const auto check = []<class T>(T, int n) {
    Ready<T> wide(n);
    Ready<T, 1> plain(n);
    const auto x = noise<T>(n, 9);
    std::vector<T> re(static_cast<std::size_t>(n / 2 + 1) * kLanes), im(re), y(x.size()), re1(re), im1(re),
        y1(y);
    wide.fft.forward(x.data(), re.data(), im.data(), wide.work.data());
    plain.fft.forward(x.data(), re1.data(), im1.data(), plain.work.data());
    wide.fft.inverse(re.data(), im.data(), y.data(), wide.work.data());
    plain.fft.inverse(re1.data(), im1.data(), y1.data(), plain.work.data());
    bool equal = true;
    for (std::size_t i = 0; i < re.size(); ++i) equal = equal && same(re[i], re1[i]) && same(im[i], im1[i]);
    for (std::size_t i = 0; i < y.size(); ++i) equal = equal && same(y[i], y1[i]);
    INFO("n " << n);
    CHECK(equal);
  };
  for (int n : {96, 128, 192, 256}) check(double{}, n), check(float{}, n);
}

// Each step cut into stretches at random places and these done in a random order, against the whole
// transform: the same bits, there and back. Every bin of the spectrum goes to a place of its own, far from
// its neighbors, and of some lengths only the lowest bins are wanted, as the filters do it; what lies between
// them must not be touched.
TEST_CASE("a transform in pieces gives the same bits", "[fft]") {
  using Fft = bdsm::output::RealFft<double>;
  using Samples = std::vector<double>;
  std::mt19937 g(14);
  // All of 0 .. things - 1, in stretches.
  const auto in_pieces = [&g](int things, auto&& piece) {
    std::vector<int> border{0, things};
    for (int i = 0; i < 4; ++i) border.push_back(static_cast<int>(g() % static_cast<unsigned>(things + 1)));
    std::sort(border.begin(), border.end());
    std::vector<int> order{0, 1, 2, 3, 4};
    std::shuffle(order.begin(), order.end(), g);
    for (const int i : order)
      piece(border[static_cast<std::size_t>(i)], border[static_cast<std::size_t>(i) + 1]);
  };
  for (const int n : {8, 24, 32, 128, 256, 384, 1024, 8192})
    for (const int bins : {n / 2 + 1, n / 4 + 2, n / 4 + 1, n / 4, 1}) {
      CAPTURE(n, bins);
      Ready<double> r(n);
      const Samples x = noise<double>(n, 15);
      Samples re(static_cast<std::size_t>(n / 2 + 1) * kLanes), im(re), y(x.size()), z(x.size(), 7.0);
      r.fft.forward(x.data(), re.data(), im.data(), r.work.data());
      constexpr std::ptrdiff_t kNext = 40;
      Samples there(static_cast<std::size_t>(n / 2 + 1) * static_cast<std::size_t>(kNext), 7.0);
      std::vector<int> bin(static_cast<std::size_t>(n / 2 + 1)), place(bin.size());  // which stands where
      std::iota(bin.begin(), bin.end(), 0);
      std::shuffle(bin.begin(), bin.end(), g);
      for (std::size_t i = 0; i < bin.size(); ++i)
        place[static_cast<std::size_t>(bin[i])] = static_cast<int>(i);
      const auto where = [&place](int k) noexcept { return place[static_cast<std::size_t>(k)] * kNext; };
      const Fft::Spectrum<decltype(where)> to{there.data(), there.data() + 16, where, bins};
      std::fill(r.work.begin(), r.work.end(), std::numeric_limits<double>::quiet_NaN());
      for (int i = 0; i < r.fft.forward_steps(); ++i)
        in_pieces(r.fft.forward_things(i, bins), [&](int first, int last) {
          r.fft.forward_step(i, first, last, x.data(), to, r.work.data());
        });
      bool equal = true;
      for (std::size_t i = 0; i < there.size(); ++i) {
        const auto k = static_cast<std::size_t>(bin[i / static_cast<std::size_t>(kNext)]);
        const std::size_t l = i % static_cast<std::size_t>(kNext);
        const bool wanted = k < static_cast<std::size_t>(bins) && (l < 8 || (l >= 16 && l < 24));
        const double right = !wanted ? 7.0 : l < 8 ? re[k * kLanes + l] : im[k * kLanes + l - 16];
        equal = equal && same(there[i], right);
      }
      CHECK(equal);

      r.fft.inverse(re.data(), im.data(), y.data(), r.work.data());
      std::fill(r.work.begin(), r.work.end(), std::numeric_limits<double>::quiet_NaN());
      for (int i = 0; i < r.fft.inverse_steps(); ++i)
        in_pieces(r.fft.inverse_things(i), [&](int first, int last) {
          r.fft.inverse_step(i, first, last, re.data(), im.data(), z.data(), r.work.data());
        });
      equal = true;
      for (std::size_t i = 0; i < y.size(); ++i) equal = equal && same(y[i], z[i]);
      CHECK(equal);
    }
}

// What it refuses: lengths that are neither a power of two nor three times one, or out of range, and an arena
// that is one byte short. The object stays as it was, so a filter whose set-up failed never runs with half a
// table.
TEST_CASE("a length without a transform is refused", "[fft]") {
  using Fft = bdsm::output::RealFft<double>;
  bdsm::HeapArena arena(1 << 16);
  Fft f;
  for (int n : {-8, 0, 1, 2, 4, 6, 9, 36, 100, 640, (1 << 16) + 1, 3 << 15, 1 << 17}) {
    INFO("n " << n);
    CHECK_FALSE(Fft::possible(n));
    CHECK(f.init(arena, n) == bdsm::Status::invalid_argument);
  }
  CHECK(f.size() == 0);
  bdsm::HeapArena small(Fft::required_bytes(256) - 1);
  CHECK(f.init(small, 256) == bdsm::Status::out_of_memory);
  CHECK(f.size() == 0);
}
