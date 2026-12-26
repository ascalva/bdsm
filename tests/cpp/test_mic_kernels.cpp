// -- Tests / mic kernels: the loops in which a microphone's table is made -----------------------------------
// OBJECT:    output/mic_vector.hpp and output/mic_kernels.hpp: eight numbers at a time, the products with
//            matrices in few bits, the choice of the columns that matter, and the sums over sines.
// INVARIANT: every loop gives what the plain sum in double gives, to the bound that its doc names.
// ENFORCED:  ctest, from this file.
// SEE:       mic_kernels.hpp (what each loop gives); test_real_fft.cpp (the transform under the sums over
//            sines).
//
// Each case works the same numbers out once more, by the definition, in double and one at a time. The random
// numbers come from a generator whose start is written down, so every run has the same ones.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <numeric>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/output/mic_kernels.hpp"
#include "bdsm/output/mic_vector.hpp"
#include "bdsm/rt/arena.hpp"

namespace {

using bdsm::HeapArena;
using bdsm::Status;
using bdsm::output::Blocks16;
using bdsm::output::Chosen;
using bdsm::output::Eight;
using bdsm::output::SineSums;
using bdsm::output::Tiles8;

constexpr double kPi = 3.14159265358979323846;

/// Random numbers, the same ones in every run.
class Dice {
 public:
  explicit Dice(std::uint32_t start) : engine_(start) {}
  /// A number from -1 to 1.
  float number() { return static_cast<float>(static_cast<double>(engine_()) / 2147483647.5 - 1.0); }
  /// A whole number from -most to most.
  int whole(int most) {
    return static_cast<int>(engine_() % static_cast<std::uint32_t>(2 * most + 1)) - most;
  }
  /// So many numbers from -1 to 1.
  std::vector<float> numbers(std::size_t n) {
    std::vector<float> x(n);
    for (float& v : x) v = number();
    return x;
  }

 private:
  std::mt19937 engine_;
};

/// The lanes of an Eight.
std::array<float, 8> lanes(Eight x) {
  std::array<float, 8> out{};
  x.store(out.data());
  return out;
}

/// The bytes of whole numbers of type I, as a file holds them.
template <class I>
std::vector<std::byte> bytes_of(const std::vector<I>& x) {
  std::vector<std::byte> out(x.size() * sizeof(I));
  std::memcpy(out.data(), x.data(), out.size());
  return out;
}

}  // namespace

// ===========================================================================================================
// Eight numbers
// ===========================================================================================================

// Each operation of Eight against the same one on single floats: bit for bit, because each is defined by IEEE
// 754, whatever the processor calls it.
TEST_CASE("eight numbers are eight times one", "[mic_kernels]") {
  Dice dice(1);
  for (int round = 0; round < 200; ++round) {
    const std::vector<float> a = dice.numbers(8), b = dice.numbers(8), c = dice.numbers(8);
    const Eight x = Eight::load(a.data()), y = Eight::load(b.data()), z = Eight::load(c.data());
    std::vector<std::int16_t> whole(8);
    for (std::int16_t& w : whole) w = static_cast<std::int16_t>(dice.whole(32767));
    const std::vector<std::byte> raw = bytes_of(whole);
    const auto sum = lanes(x + y), less = lanes(x - y), times = lanes(x * y), by = lanes(x / y),
               minus = lanes(-x), size = lanes(abs(x)), fused = lanes(fmadd(x, y, z)),
               of_root = lanes(root(abs(x))), made = lanes(bdsm::output::from_16_bits(raw.data())),
               near = lanes(bdsm::output::nearest(x * Eight::of(1000.0F)));
    for (std::size_t l = 0; l < 8; ++l) {
      REQUIRE(sum[l] == a[l] + b[l]);
      REQUIRE(less[l] == a[l] - b[l]);
      REQUIRE(times[l] == a[l] * b[l]);
      REQUIRE(by[l] == a[l] / b[l]);
      REQUIRE(minus[l] == -a[l]);
      REQUIRE(size[l] == std::abs(a[l]));
      REQUIRE(fused[l] == bdsm::fmadd(a[l], b[l], c[l]));
      REQUIRE(of_root[l] == std::sqrt(std::abs(a[l])));
      REQUIRE(made[l] == static_cast<float>(whole[l]));
      REQUIRE(near[l] == std::nearbyint(a[l] * 1000.0F));
    }
  }
}

// Every number says from where it comes: row i, place l holds 10 i + l.
TEST_CASE("rows become columns", "[mic_kernels]") {
  Eight x[8];
  for (int i = 0; i < 8; ++i) {
    std::array<float, 8> row{};
    for (int l = 0; l < 8; ++l) row[static_cast<std::size_t>(l)] = static_cast<float>(10 * i + l);
    x[i] = Eight::load(row.data());
  }
  rows_to_columns(x);
  for (int i = 0; i < 8; ++i)
    for (int l = 0; l < 8; ++l)
      CHECK(lanes(x[i])[static_cast<std::size_t>(l)] == static_cast<float>(10 * l + i));
}

// The bounds are the docs' own. An angle of many turns is a float too, which can be off by half its last bit;
// so the comparison takes the angle as the float has it.
TEST_CASE("sines, cosines and falls of eight numbers", "[mic_kernels]") {
  double sine_off = 0.0, fall_off = 0.0;
  const auto look = [&](float turns) {
    Eight s, c;
    sine_and_cosine(Eight::of(turns), s, c);
    const double angle = 2.0 * kPi * std::remainder(static_cast<double>(turns), 1.0);
    sine_off = std::max(sine_off, std::abs(static_cast<double>(lanes(s)[3]) - std::sin(angle)));
    sine_off = std::max(sine_off, std::abs(static_cast<double>(lanes(c)[5]) - std::cos(angle)));
  };
  for (int i = -4000; i <= 4000; ++i) look(static_cast<float>(i) / 1600.0F);  // 2.5 turns to both sides
  Dice dice(2);
  for (int i = 0; i < 20000; ++i) look(9999.0F * dice.number());
  for (int i = 0; i <= 4200; ++i) {
    const float x = -3.2F + static_cast<float>(i) / 1000.0F;
    const double right = std::exp(static_cast<double>(x));
    fall_off =
        std::max(fall_off, std::abs(static_cast<double>(lanes(exponential(Eight::of(x)))[0]) / right - 1.0));
  }
  INFO("sines and cosines off by " << sine_off << ", the exponential by " << fall_off << " of itself");
  CHECK(sine_off < 2e-7);
  CHECK(fall_off < 1.1e-6);
}

// ===========================================================================================================
// Products
// ===========================================================================================================

// Every row against the plain sum in double, for odd and even numbers of columns and a step for each block.
// The bound is what single precision may lose in so long a sum.
TEST_CASE("a matrix in 16 bits times a vector", "[mic_kernels]") {
  Dice dice(3);
  for (const int columns : {1, 2, 7, 64, 333}) {
    CAPTURE(columns);
    constexpr int kBlocks = 5;
    std::vector<std::int16_t> m(static_cast<std::size_t>(kBlocks * columns * 16));
    for (std::int16_t& x : m) x = static_cast<std::int16_t>(dice.whole(32767));
    const std::vector<std::byte> raw = bytes_of(m);
    const std::vector<float> step{1e-5F, 3e-5F, 2e-4F, 1e-3F, 7e-6F};
    const std::vector<float> xr = dice.numbers(static_cast<std::size_t>(columns)),
                             xi = dice.numbers(static_cast<std::size_t>(columns));
    std::vector<float> yr(8 * kBlocks), yi(8 * kBlocks);
    const Blocks16 view{raw.data(), step.data(), kBlocks, columns};
    REQUIRE(view.bytes() == raw.size());
    multiply(view, xr.data(), xi.data(), yr.data(), yi.data());
    for (int r = 0; r < 8 * kBlocks; ++r) {
      double re = 0.0, im = 0.0, size = 0.0;
      for (int c = 0; c < columns; ++c) {
        const std::size_t at = static_cast<std::size_t>(((r / 8) * columns + c) * 16 + r % 8);
        const double a = m[at], b = m[at + 8], u = static_cast<double>(xr[static_cast<std::size_t>(c)]),
                     v = static_cast<double>(xi[static_cast<std::size_t>(c)]);
        re += a * u - b * v, im += a * v + b * u, size += std::abs(a * u) + std::abs(b * v);
      }
      const double s = static_cast<double>(step[static_cast<std::size_t>(r / 8)]);
      // every sum of floats is off by its number of terms times half a last bit at most, 6e-8
      const double bound = s * size * 6e-8 * (columns + 4) + 1e-12;
      CHECK(std::abs(static_cast<double>(yr[static_cast<std::size_t>(r)]) - s * re) < bound);
      CHECK(std::abs(static_cast<double>(yi[static_cast<std::size_t>(r)]) - s * im) < 2.0 * bound);
    }
  }
}

namespace {

/// A matrix in bytes with a step for each column, a vector whose numbers fall off steeply from one column to
/// the next but one, and the room that choose() needs.
struct Choice {
  Choice(int columns_, int tiles_, std::uint32_t start) : columns(columns_), tiles(tiles_) {
    Dice dice(start);
    const auto n = static_cast<std::size_t>(columns), wide = (n + 7) / 8 * 8;
    m.resize(n * static_cast<std::size_t>(tiles) * 32);
    for (std::int8_t& x : m) x = static_cast<std::int8_t>(dice.whole(127));
    raw = bytes_of(m);
    xr.resize(wide), xi.resize(wide), power.resize(wide), scale.resize(wide);
    for (std::size_t c = 0; c < n; ++c) {
      const float size = std::pow(10.0F, -2.0F * dice.number() * dice.number());
      xr[c] = size * dice.number(), xi[c] = size * dice.number();
      scale[c] = 0.01F * (1.5F + dice.number());
      double sum = 0.0;
      for (int r = 0; r < 16 * tiles; ++r) {
        const auto [re, im] = entry(r, static_cast<int>(c));
        sum += re * re + im * im;
      }
      power[c] = static_cast<float>(sum);
    }
    energy.resize(wide), column.resize(n + 1), number.resize(2 * n + 2);
    out.column = column.data(), out.number = number.data();
  }
  /// Row r of column c in true units, real and imaginary part.
  [[nodiscard]] std::array<double, 2> entry(int r, int c) const {
    const std::size_t at = static_cast<std::size_t>(((r / 16) * columns + c) * 32 + r % 16);
    const double s = static_cast<double>(scale[static_cast<std::size_t>(c)]);
    return {s * m[at], s * m[at + 16]};
  }
  /// |x[c]|^2 power[c], what column c brings.
  [[nodiscard]] double brings(int c) const {
    const auto i = static_cast<std::size_t>(c);
    const double a = static_cast<double>(xr[i]), b = static_cast<double>(xi[i]);
    return (a * a + b * b) * static_cast<double>(power[i]);
  }
  void choose(float share) {
    bdsm::output::choose(xr.data(), xi.data(), power.data(), scale.data(), columns, share, energy.data(),
                         out);
  }
  int columns, tiles;
  std::vector<std::int8_t> m;
  std::vector<std::byte> raw;
  std::vector<float> xr, xi, power, scale, energy;
  std::vector<std::uint16_t> column;
  std::vector<std::int16_t> number;
  Chosen out;
};

}  // namespace

// Every fifth column is counted, so the share that is really left out differs from the one asked for, by a
// third or so when there are hundreds of columns and by more when there are few.
TEST_CASE("the columns that are left out bring little", "[mic_kernels]") {
  for (const int columns : {40, 500, 5000})
    for (const float share : {0.03F, 0.002F, 0.0005F}) {
      CAPTURE(columns, share);
      Choice t(columns, 1, 4);
      t.choose(share);
      std::vector<bool> taken(static_cast<std::size_t>(columns), false);
      for (int i = 0; i < t.out.count; ++i) {
        REQUIRE(t.column[static_cast<std::size_t>(i)] < columns);
        if (i > 0) REQUIRE(t.column[static_cast<std::size_t>(i)] > t.column[static_cast<std::size_t>(i - 1)]);
        taken[t.column[static_cast<std::size_t>(i)]] = true;
      }
      double whole = 0.0, left = 0.0, least_in = 1e30, most_out = 0.0;
      for (int c = 0; c < columns; ++c) {
        const double e = t.brings(c);
        whole += e;
        if (taken[static_cast<std::size_t>(c)])
          least_in = std::min(least_in, e);
        else
          left += e, most_out = std::max(most_out, e);
      }
      CHECK(left < (columns < 100 ? 6.0 : 1.5) * static_cast<double>(share) * whole);
      CHECK(most_out < least_in * (1.0 + 1e-5));  // the large ones, and none of the small
      CHECK(t.out.count < columns);
    }
}

// The product knows nothing of the columns that were left out, so it is held against the plain sum over the
// chosen ones. The sums are whole numbers and exact; only the vector was rounded.
TEST_CASE("the chosen columns in bytes times a vector", "[mic_kernels]") {
  for (const int columns : {1, 9, 700})
    for (const int tiles : {1, 11}) {
      CAPTURE(columns, tiles);
      Choice t(columns, tiles, 5);
      t.choose(1e-3F);
      REQUIRE(t.out.count > 0);
      const Tiles8 view{t.raw.data(), tiles, columns};
      REQUIRE(view.bytes() == t.raw.size());
      std::vector<float> yr(static_cast<std::size_t>(16 * tiles)), yi(yr);
      multiply(view, t.out, yr.data(), yi.data());
      // The vector's numbers are rounded to steps of `back`, each by half of one at most; the rest is exact.
      for (int r = 0; r < 16 * tiles; ++r) {
        double re = 0.0, im = 0.0, bound = 0.0;
        for (int i = 0; i < t.out.count; ++i) {
          const int c = t.column[static_cast<std::size_t>(i)];
          const auto [a, b] = t.entry(r, c);
          const double u = static_cast<double>(t.xr[static_cast<std::size_t>(c)]),
                       v = static_cast<double>(t.xi[static_cast<std::size_t>(c)]);
          re += a * u - b * v, im += a * v + b * u;
          const double units =
              (std::abs(a) + std::abs(b)) / static_cast<double>(t.scale[static_cast<std::size_t>(c)]);
          bound += 0.501 * static_cast<double>(t.out.back) * units;
        }
        bound += 1e-6 * (std::abs(re) + std::abs(im));
        CHECK(std::abs(static_cast<double>(yr[static_cast<std::size_t>(r)]) - re) <= bound);
        CHECK(std::abs(static_cast<double>(yi[static_cast<std::size_t>(r)]) - im) <= bound);
      }
    }
}

// The largest bytes with the largest numbers, all of one sign: the sums must stay within 32 bits.
TEST_CASE("the largest sums do not overflow", "[mic_kernels]") {
  constexpr int kColumns = 4096;
  Choice t(kColumns, 1, 6);
  std::fill(t.m.begin(), t.m.end(), std::int8_t{127});
  t.raw = bytes_of(t.m);
  std::fill(t.xr.begin(), t.xr.end(), 1.0F), std::fill(t.xi.begin(), t.xi.end(), 1.0F);
  std::fill(t.power.begin(), t.power.end(), 1.0F), std::fill(t.scale.begin(), t.scale.end(), 1.0F);
  t.choose(1e-9F);
  REQUIRE(t.out.count == kColumns);
  float yr[16], yi[16];
  multiply(Tiles8{t.raw.data(), 1, kColumns}, t.out, yr, yi);
  for (int r = 0; r < 16; ++r) {
    CHECK(yr[r] == 0.0F);  // 127 (1 + i)(1 + i) = 254 i for each column
    CHECK(std::abs(yi[r] / (254.0F * kColumns) - 1.0F) < 1e-3F);
  }
}

// A vector of zeros has no largest numbers to go by: no column is taken, and the product is silence, not a
// division by zero.
TEST_CASE("silence is no reason to choose", "[mic_kernels]") {
  Choice t(100, 1, 7);
  std::fill(t.xr.begin(), t.xr.end(), 0.0F), std::fill(t.xi.begin(), t.xi.end(), 0.0F);
  t.choose(1e-3F);
  CHECK(t.out.count == 0);
  float yr[16], yi[16];
  multiply(Tiles8{t.raw.data(), 1, 100}, t.out, yr, yi);
  for (int r = 0; r < 16; ++r) CHECK((yr[r] == 0.0F && yi[r] == 0.0F));
}

// Added to what was there, for numbers of rows and columns that the blocks do not divide. The rows lie
// further apart than they are long, and what lies between them stays as it was. The bound: half a last bit
// for each of `inner` terms, whose sums grow as the square root of their number.
TEST_CASE("a product of two real matrices is added", "[mic_kernels]") {
  Dice dice(8);
  for (const int rows : {1, 6, 17})
    for (const int inner : {1, 100, 300})
      for (const int eights : {1, 2, 5}) {
        CAPTURE(rows, inner, eights);
        const std::size_t a_apart = static_cast<std::size_t>(inner) + 3,
                          b_apart = static_cast<std::size_t>(8 * eights) + 8,
                          c_apart = static_cast<std::size_t>(8 * eights) + 16;
        const std::vector<float> a = dice.numbers(a_apart * static_cast<std::size_t>(rows)),
                                 b = dice.numbers(b_apart * static_cast<std::size_t>(inner)),
                                 before = dice.numbers(c_apart * static_cast<std::size_t>(rows));
        std::vector<float> c = before;
        bdsm::output::add_product({a.data(), a_apart}, {b.data(), b_apart}, c.data(), c_apart, rows, inner,
                                  eights);
        double off = 0.0;
        for (int r = 0; r < rows; ++r)
          for (std::size_t v = 0; v < c_apart; ++v) {
            const std::size_t at = static_cast<std::size_t>(r) * c_apart + v;
            double sum = static_cast<double>(before[at]);
            if (v < static_cast<std::size_t>(8 * eights))
              for (int k = 0; k < inner; ++k)
                sum += static_cast<double>(
                           a[static_cast<std::size_t>(r) * a_apart + static_cast<std::size_t>(k)]) *
                       static_cast<double>(b[static_cast<std::size_t>(k) * b_apart + v]);
            else
              REQUIRE(c[at] == before[at]);  // what lies between the rows is nobody's
            off = std::max(off, std::abs(static_cast<double>(c[at]) - sum));
          }
        CHECK(off < 6e-8 * (inner + 2) * std::sqrt(static_cast<double>(inner)));
      }
}

// ===========================================================================================================
// Sums over sines
// ===========================================================================================================

// For lengths with and without a factor of three, and for a few, half and all of the sums. The limit grows as
// the square root of the length, as the sums themselves do for numbers at random.
TEST_CASE("sums over sines are the direct sums", "[mic_kernels]") {
  Dice dice(9);
  for (const int n : {8, 64, 96, 128, 192}) {
    CAPTURE(n);
    HeapArena memory(SineSums::required_bytes(n));
    SineSums sums;
    REQUIRE(sums.init(memory, n) == Status::ok);
    REQUIRE(memory.used() == SineSums::required_bytes(n));
    const std::vector<float> x = dice.numbers(static_cast<std::size_t>(8 * n));
    std::vector<float> work(SineSums::work(n));
    for (const int most : {1, n / 2, n - 1}) {
      CAPTURE(most);
      std::vector<float> s(static_cast<std::size_t>(8 * n), 7.0F);
      sums.run(x.data(), s.data(), most, work.data());
      double off = 0.0;
      for (int j = 1; j <= most; ++j)
        for (int l = 0; l < 8; ++l) {
          double right = 0.0;
          for (int i = 0; i < n; ++i)
            right += static_cast<double>(x[static_cast<std::size_t>(8 * i + l)]) *
                     std::sin(kPi * j * (i + 0.5) / n);
          off = std::max(off, std::abs(static_cast<double>(s[static_cast<std::size_t>(8 * j + l)]) - right));
        }
      CHECK(off < 1e-6 * std::sqrt(static_cast<double>(n)));
      for (int j = 0; j < n; ++j)  // nothing is written beyond what was asked for
        if (j == 0 || j > most) CHECK(s[static_cast<std::size_t>(8 * j)] == 7.0F);
    }
  }
  SineSums none;
  HeapArena small(SineSums::required_bytes(64) - 64);
  CHECK(none.init(small, 64) == Status::out_of_memory);
  CHECK(none.init(small, 100) == Status::invalid_argument);
}
