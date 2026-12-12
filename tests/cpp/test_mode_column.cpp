// ModeColumn (pm/resonators/mode_column.hpp): the strided per-string accessor of ADR-0003 6.3.
// Its addressing on contiguous columns and on block strides (every mode at its own element, the
// gaps untouched), its extent, and column_dot against simd::dot bit for bit on strided copies of
// the same values (signed zeros, subnormals, infinities and NaN among them; a NaN compared as a
// NaN), with IEEE subnormals and under flush-to-zero, in float and double.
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

#include "pm/resonators/mode_column.hpp"
#include "pm/rt/denormal.hpp"
#include "pm/simd/simd.hpp"

namespace {

// The chunk strides a block layout gives (ADR-0003 6.3: q v dk cq y0 and one to four weight
// columns of four modes each), the contiguous one, and an odd one.
constexpr std::size_t kStrides[] = {4, 5, 24, 28, 32, 36};

/// Same bits, or both NaN (ADR-0003 2.1: a NaN is compared as a NaN).
template <class T>
bool same(T a, T b) {
  if (a != a && b != b) return true;
  return std::memcmp(&a, &b, sizeof(T)) == 0;
}

template <class T>
void check_addressing() {
  for (const std::size_t s : kStrides) {
    for (const std::size_t n : {std::size_t{0}, std::size_t{1}, std::size_t{3}, std::size_t{4},
                                std::size_t{5}, std::size_t{8}, std::size_t{13}, std::size_t{40}}) {
      const std::size_t ext = pm::ModeColumn<T>::extent(n, s);
      std::vector<T> buf(ext + 8, T(-7));
      const pm::ModeColumn<T> c(buf.data(), s);
      CHECK(c.data() == buf.data());
      CHECK(c.chunk_stride() == s);
      CHECK(c.contiguous() == (s == pm::kModeChunk));
      // Mode m at (m / 4) s + m % 4; the last mode's element is the extent's last.
      for (std::size_t m = 0; m < n; ++m) {
        CHECK(&c[m] == buf.data() + (m / pm::kModeChunk) * s + m % pm::kModeChunk);
        c[m] = static_cast<T>(m + 1);
      }
      if (n > 0) CHECK(&c[n - 1] == buf.data() + ext - 1);
      if (s == pm::kModeChunk) CHECK(ext == n);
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
  const pm::ModeColumn<T> c{std::span<T>(v)};
  CHECK(c.contiguous());
  for (std::size_t m = 0; m < v.size(); ++m) CHECK(&c[m] == &v[m]);
  const pm::ModeColumn<T> empty;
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
  std::unique_ptr<pm::DenormalGuard> guard;
  if (ftz) guard = std::make_unique<pm::DenormalGuard>();
  REQUIRE(pm::DenormalGuard::active() == ftz);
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
    const T ref = pm::simd::dot(a.data(), b.data(), n);
    for (const std::size_t s : kStrides) {
      // The same values at stride s, the gaps poisoned with NaN (a read of a gap would show).
      const std::size_t ext = pm::ModeColumn<T>::extent(n, s);
      std::vector<T> as(ext, std::numeric_limits<T>::quiet_NaN());
      std::vector<T> bs(ext, std::numeric_limits<T>::quiet_NaN());
      const pm::ModeColumn<T> ca(as.data(), s);
      const pm::ModeColumn<T> cb(bs.data(), s);
      for (std::size_t i = 0; i < n; ++i) {
        ca[i] = a[i];
        cb[i] = b[i];
      }
      ++runs;
      if (!same(ref, pm::column_dot(ca, cb, n))) ++differ;
    }
  }
  INFO((ftz ? "flush-to-zero" : "IEEE subnormals") << ": " << differ << " of " << runs << " differ");
  CHECK(differ == 0);
  CHECK(runs == 400 * static_cast<long>(std::size(kStrides)));
}

}  // namespace

TEST_CASE("ModeColumn addresses mode n at (n / 4) stride + n % 4 and touches nothing else",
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
