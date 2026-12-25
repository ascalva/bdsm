// ModeColumn (bdsm/resonators/mode_column.hpp): the strided per-string accessor of ADR-0003 6.3.
// Its addressing on contiguous columns and on block strides (every mode at its own element, the
// gaps untouched; RunModes, with_mode_runs' access, at the same elements), its extent, and
// column_dot against simd::dot bit for bit on strided copies of the same values (signed zeros,
// subnormals, infinities and NaN among them; a NaN compared as a NaN), with IEEE subnormals and
// under flush-to-zero, in float and double: on every pair of shapes, the chunk-wise loop's (a
// bank's: contiguous, or chunks of four or eight) and the mode-by-mode one's (other chunks).
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/resonators/mode_column.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/simd/simd.hpp"

namespace {

// Chunks and chunk strides: StringLayout's blocks (ADR-0003 6.3: q v dk cq y0 and P weight
// columns of one kernel chunk each, 8 modes for one or two ports, 4 for three or four), the
// contiguous ones, and odd ones; chunks of one, two and sixteen modes, which no bank uses, take
// column_dot's mode-by-mode loop when strided.
struct Shape {
  std::size_t chunk;
  std::size_t stride;
};
constexpr Shape kShapes[] = {{4, 4},  {4, 5}, {4, 24}, {4, 32}, {4, 36}, {8, 8},   {8, 9},  {8, 48},
                             {8, 56}, {1, 1}, {1, 3},  {2, 2},  {2, 7},  {16, 16}, {16, 20}};

/// Same bits, or both NaN (ADR-0003 2.1: a NaN is compared as a NaN).
template <class T>
bool same(T a, T b) {
  if (a != a && b != b) return true;
  return std::memcmp(&a, &b, sizeof(T)) == 0;
}

template <class T>
void check_addressing() {
  for (const auto [k, s] : kShapes) {
    INFO("chunk " << k << ", stride " << s);
    for (const std::size_t n :
         {std::size_t{0}, std::size_t{1}, std::size_t{3}, std::size_t{4}, std::size_t{5}, std::size_t{8},
          std::size_t{13}, std::size_t{17}, std::size_t{40}}) {
      const std::size_t ext = bdsm::ModeColumn<T>::extent(n, s, k);
      std::vector<T> buf(ext + 8, T(-7));
      const bdsm::ModeColumn<T> c(buf.data(), s, k);
      CHECK(c.data() == buf.data());
      CHECK(c.chunk() == k);
      CHECK(c.chunk_stride() == s);
      CHECK(c.contiguous() == (s == k));
      // Mode m at (m / k) s + m % k (offsets() too; RunModes from its chunk's first mode, as
      // ModalBank::with_mode_runs reads a block's run); the last mode's element is the extent's last.
      for (std::size_t m = 0; m < n; ++m) {
        CHECK(&c[m] == buf.data() + (m / k) * s + m % k);
        CHECK(c.offsets()(m) == (m / k) * s + m % k);
        CHECK(&bdsm::RunModes{m / k * k}(c, m) == &c[m]);
        c[m] = static_cast<T>(m + 1);
      }
      if (n > 0) CHECK(&c[n - 1] == buf.data() + ext - 1);
      if (s == k) CHECK(ext == n);
      // Every mode wrote its own element and nothing else.
      std::size_t written = 0;
      for (std::size_t e = 0; e < buf.size(); ++e)
        if (buf[e] != T(-7)) ++written;
      CHECK(written == n);
      for (std::size_t m = 0; m < n; ++m) CHECK(c[m] == static_cast<T>(m + 1));
    }
  }
  // A contiguous column over a span.
  std::vector<T> v = {T(1), T(2), T(3), T(4), T(5), T(6)};
  const bdsm::ModeColumn<T> c{std::span<T>(v)};
  CHECK(c.contiguous());
  for (std::size_t m = 0; m < v.size(); ++m) CHECK(&c[m] == &v[m]);
  const bdsm::ModeColumn<T> empty;
  CHECK(empty.data() == nullptr);
  CHECK(empty.contiguous());
}

/// A value from a mix that holds every class the kernels meet: ordinary values of both signs and
/// wide range, zeros of both signs, subnormals, the extremes, infinities and NaN (rarely).
template <class T>
T special(std::mt19937_64& rng) {
  using L = std::numeric_limits<T>;
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  switch (rng() % 16) {
    case 0:
      return T(0);
    case 1:
      return -T(0);
    case 2:
      return static_cast<T>(u(rng)) * L::denorm_min() * T(64);
    case 3:
      return L::min() * static_cast<T>(u(rng));
    case 4:
      return static_cast<T>(u(rng)) * L::max() * T(0.5);
    case 5:
      return rng() % 64 == 0 ? (rng() % 2 ? L::infinity() : -L::infinity()) : T(1);
    case 6:
      return rng() % 128 == 0 ? L::quiet_NaN() : T(-1);
    default:
      return static_cast<T>(u(rng) * std::ldexp(1.0, static_cast<int>(rng() % 40) - 20));
  }
}

template <class T>
void check_dot(bool ftz) {
  std::unique_ptr<bdsm::DenormalGuard> guard;
  if (ftz) guard = std::make_unique<bdsm::DenormalGuard>();
  REQUIRE(bdsm::DenormalGuard::active() == ftz);
  std::mt19937_64 rng(0x6d0dc01u + (ftz ? 1u : 0u) + sizeof(T));
  long runs = 0;
  long differ = 0;
  for (int trial = 0; trial < 400; ++trial) {
    const std::size_t n = static_cast<std::size_t>(trial % 42);
    std::vector<T> a(n);
    std::vector<T> b(n);
    for (std::size_t i = 0; i < n; ++i) {
      a[i] = special<T>(rng);
      b[i] = special<T>(rng);
    }
    const T ref = bdsm::simd::dot(a.data(), b.data(), n);
    // The same values in chunks of k at stride s, the gaps poisoned with NaN (a read of a gap
    // would show): a's and b's columns in every pair of shapes.
    std::vector<std::vector<T>> as;
    std::vector<std::vector<T>> bs;
    for (const auto [k, s] : kShapes) {
      const std::size_t ext = bdsm::ModeColumn<T>::extent(n, s, k);
      as.emplace_back(ext, std::numeric_limits<T>::quiet_NaN());
      bs.emplace_back(ext, std::numeric_limits<T>::quiet_NaN());
      const bdsm::ModeColumn<T> ca(as.back().data(), s, k);
      const bdsm::ModeColumn<T> cb(bs.back().data(), s, k);
      for (std::size_t i = 0; i < n; ++i) {
        ca[i] = a[i];
        cb[i] = b[i];
      }
    }
    for (std::size_t x = 0; x < std::size(kShapes); ++x)
      for (std::size_t y = 0; y < std::size(kShapes); ++y) {
        const bdsm::ModeColumn<T> ca(as[x].data(), kShapes[x].stride, kShapes[x].chunk);
        const bdsm::ModeColumn<T> cb(bs[y].data(), kShapes[y].stride, kShapes[y].chunk);
        ++runs;
        if (!same(ref, bdsm::column_dot(ca, cb, n))) ++differ;
      }
  }
  INFO((ftz ? "flush-to-zero" : "IEEE subnormals") << ": " << differ << " of " << runs << " differ");
  CHECK(differ == 0);
  CHECK(runs == 400 * static_cast<long>(std::size(kShapes) * std::size(kShapes)));
}

}  // namespace

TEST_CASE("ModeColumn addresses mode n at (n / chunk) stride + n % chunk and touches nothing else",
          "[mode_column][accessors]") {
  SECTION("float") { check_addressing<float>(); }
  SECTION("double") { check_addressing<double>(); }
}

TEST_CASE("column_dot is simd::dot bit for bit on strided columns", "[mode_column][accessors]") {
  SECTION("float, IEEE") { check_dot<float>(false); }
  SECTION("double, IEEE") { check_dot<double>(false); }
  SECTION("float, flush-to-zero") { check_dot<float>(true); }
  SECTION("double, flush-to-zero") { check_dot<double>(true); }
}
