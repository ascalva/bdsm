// -- Tests / MicDesk: microphones mixed to two channels ----------------------------------------------------
// OBJECT:    MicDesk (output/mic_desk.hpp): what a strip's settings come to at rest, how they glide, who is
//            heard with mutes and solos, and that the blocks' lengths change nothing.
// INVARIANT: every expected number is worked out here from the definition, by plain formulas, not taken from
//            the desk; bits are compared as bits.
// ENFORCED:  test (these cases), in every CI build; under -Werror=function-effects where the compiler has it.
// SEE:       mic_desk.hpp (the sums and the glide); ADR-0007, section 6.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/output/mic_desk.hpp"

namespace {

using bdsm::Status;
using bdsm::output::MicDesk;
using bdsm::output::MicStrip;

constexpr double kFs = 48000.0;
constexpr double kPi = 3.14159265358979323846;
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

/// Two channels.
struct Stereo {
  std::vector<double> l, r;  ///< a sample each
  explicit Stereo(std::size_t n) : l(n), r(n) {}
};

/// Noise at `mics` microphones, n samples each.
std::vector<std::vector<double>> noise(int mics, std::size_t n, unsigned seed) {
  std::mt19937_64 rng(seed);
  std::normal_distribution<double> g;
  std::vector<std::vector<double>> p(static_cast<std::size_t>(mics), std::vector<double>(n));
  for (auto& row : p)
    for (double& x : row) x = g(rng);
  return p;
}

/// Samples [from, to) of the microphones through the desk, added into `out`.
void mix(MicDesk& desk, const std::vector<std::vector<double>>& p, Stereo& out, std::size_t from,
         std::size_t to) {
  std::array<const double*, MicDesk::kMics> in{};
  for (std::size_t m = 0; m < p.size(); ++m) in[m] = p[m].data() + from;
  desk.mix(in.data(), out.l.data() + from, out.r.data() + from, static_cast<int>(to - from));
}

/// What one sample of 1 Pa at microphone `mic` alone gives on each side, once everything has arrived.
std::array<double, 2> numbers(MicDesk& desk, int mic) {
  desk.reset();
  std::vector<std::vector<double>> p(static_cast<std::size_t>(desk.mics()), std::vector<double>(1));
  p[static_cast<std::size_t>(mic)][0] = 1.0;
  Stereo out(1);
  mix(desk, p, out, 0, 1);
  return {out.l[0], out.r[0]};
}

/// The same doubles, bit for bit.
bool same(const std::vector<double>& a, const std::vector<double>& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (std::bit_cast<std::uint64_t>(a[i]) != std::bit_cast<std::uint64_t>(b[i])) return false;
  return true;
}

}  // namespace

// Claim: at rest each channel is the sum of the pressures, each times one number: the level, the polarity's
// sign and the pan's cosine or sine; at the ends of the pan the other side gets nothing. Method: three strips
// against the formula written out, on noise.
TEST_CASE("MicDesk: a strip is two numbers", "[mic_desk]") {
  MicDesk desk;
  REQUIRE(desk.prepare(kFs, 3) == Status::ok);
  REQUIRE(desk.set(0, {.level = 0.5, .pan = -1.0}) == Status::ok);
  REQUIRE(desk.set(1, {.level = 2.0, .pan = 0.3, .flipped = true}) == Status::ok);
  REQUIRE(desk.set(2, {.level = 0.25, .pan = 1.0}) == Status::ok);
  const auto p = noise(3, 500, 1);
  Stereo out(500);
  mix(desk, p, out, 0, 500);
  const double a = -2.0 * std::cos(1.3 * kPi / 4.0), b = -2.0 * std::sin(1.3 * kPi / 4.0);
  for (std::size_t i = 0; i < 500; ++i) {
    CHECK(std::fabs(out.l[i] - (0.5 * p[0][i] + a * p[1][i])) < 1e-14);
    CHECK(std::fabs(out.r[i] - (b * p[1][i] + 0.25 * p[2][i])) < 1e-14);
  }
  // Exactly nothing on the other side, and exactly everything on its own.
  CHECK((numbers(desk, 0)[0] == 0.5 && numbers(desk, 0)[1] == 0.0));
  CHECK((numbers(desk, 2)[0] == 0.0 && numbers(desk, 2)[1] == 0.25));
}

// Claim: the power of the two sides together does not depend on the pan; the middle gives both the same, and
// a pan beyond an end is that end. Method: 201 places from end to end.
TEST_CASE("MicDesk: pan keeps the power", "[mic_desk]") {
  MicDesk desk;
  REQUIRE(desk.prepare(kFs, 1) == Status::ok);
  double before = -1.0;
  for (int k = 0; k <= 200; ++k) {
    REQUIRE(desk.set(0, {.level = 3.0, .pan = -1.0 + 0.01 * k}) == Status::ok);
    const auto [l, r] = numbers(desk, 0);
    CHECK(std::fabs(l * l + r * r - 9.0) < 1e-13);
    CHECK(r > before);  // it moves to the right, always
    before = r;
  }
  REQUIRE(desk.set(0, {.pan = 0.0}) == Status::ok);
  CHECK(std::fabs(numbers(desk, 0)[0] - std::sqrt(0.5)) < 1e-15);
  CHECK(std::fabs(numbers(desk, 0)[1] - std::sqrt(0.5)) < 1e-15);
  REQUIRE(desk.set(0, {.pan = 7.0}) == Status::ok);
  CHECK((numbers(desk, 0)[0] == 0.0 && numbers(desk, 0)[1] == 1.0));
}

// Claim: the output depends on when a setting comes and not on the blocks around it, to the last bit.
// Method: 200 settings at drawn samples, mixed in one block between two settings, sample by sample, and in
// drawn lengths; numbers that arrive in the middle of a block are among them, since some pauses are long.
TEST_CASE("MicDesk: the same bits whatever the blocks", "[mic_desk]") {
  constexpr std::size_t n = 120000;
  constexpr int mics = 4;
  std::mt19937 rng(7);
  const auto unit = [&rng] { return static_cast<double>(rng() % 1001U) / 1000.0; };
  struct Change {
    std::size_t at;
    int mic;
    MicStrip strip;
  };
  std::vector<Change> changes;
  for (std::size_t at = 0; at < n; at += rng() % 12U == 0 ? 20000 : rng() % 700U)
    changes.push_back({at,
                       static_cast<int>(rng() % mics),
                       {.level = 2.0 * unit(),
                        .pan = rng() % 4U == 0 ? 1.0 : 2.0 * unit() - 1.0,
                        .flipped = rng() % 5U == 0,
                        .mute = rng() % 6U == 0,
                        .solo = rng() % 9U == 0}});
  const auto p = noise(mics, n, 2);
  const auto render = [&](auto&& length) {
    MicDesk desk;
    REQUIRE(desk.prepare(kFs, mics) == Status::ok);
    Stereo out(n);
    std::size_t next = 0;
    for (std::size_t i = 0; i < n;) {
      for (; next < changes.size() && changes[next].at == i; ++next)
        REQUIRE(desk.set(changes[next].mic, changes[next].strip) == Status::ok);
      const std::size_t until = next < changes.size() ? changes[next].at : n;
      const std::size_t to = std::min(until, i + length());
      mix(desk, p, out, i, to);
      i = to;
    }
    return out;
  };
  const Stereo whole = render([] { return n; });
  const Stereo single = render([] { return std::size_t{1}; });
  const Stereo drawn = render([&rng] { return std::size_t{1} + rng() % 512U; });
  CHECK((same(whole.l, single.l) && same(whole.r, single.r)));
  CHECK((same(whole.l, drawn.l) && same(whole.r, drawn.r)));
}

// Claim: a change moves a number the way of a one-pole filter with a time constant of 10 ms, without a jump,
// and it ends exactly where it was sent; before the first sample after prepare() or reset() a change applies
// at once. Method: 1 Pa at one microphone, so that the output is the number itself, against the exponential;
// a level, a pan and a polarity.
TEST_CASE("MicDesk: a change glides, and arrives", "[mic_desk]") {
  constexpr std::size_t n = 24000;
  const std::vector<std::vector<double>> p(1, std::vector<double>(n, 1.0));
  MicDesk desk;
  REQUIRE(desk.prepare(kFs, 1) == Status::ok);
  REQUIRE(desk.set(0, {.level = 0.8, .pan = -1.0}) == Status::ok);
  Stereo first(n);
  mix(desk, p, first, 0, 1);
  CHECK(first.l[0] == 0.8);  // at once
  for (const MicStrip& to : {MicStrip{.level = 0.2, .pan = -1.0}, MicStrip{.level = 0.8, .pan = 0.5},
                             MicStrip{.level = 0.8, .pan = -1.0, .flipped = true}}) {
    REQUIRE(desk.set(0, {.level = 0.8, .pan = -1.0}) == Status::ok);
    desk.reset();
    Stereo out(n);
    mix(desk, p, out, 0, 10);
    REQUIRE(desk.set(0, to) == Status::ok);
    mix(desk, p, out, 10, n);
    const double sign = to.flipped ? -1.0 : 1.0, x = (1.0 + to.pan) * kPi / 4.0;
    const double end_l = sign * to.level * std::cos(x), end_r = sign * to.level * std::sin(x);
    for (std::size_t i = 10; i < n; ++i) {
      const double left_over = std::exp(-static_cast<double>(i - 9) / (0.010 * kFs));
      CHECK(std::fabs(out.l[i] - (end_l + (0.8 - end_l) * left_over)) < 1e-11);
      CHECK(std::fabs(out.r[i] - (end_r - end_r * left_over)) < 1e-11);
    }
    CHECK(std::fabs(out.l[n - 1] - end_l) < 1e-15);  // there, not just near
    CHECK(out.l[n - 1] == out.l[n - 2]);
  }
}

// Claim: a microphone is heard if it is not muted and, while a solo is on anywhere, has its own on. One that
// is not heard is not read: a pressure that is no number does not get out, once the fade is over. Method:
// every combination of mute and solo on three strips.
TEST_CASE("MicDesk: mute and solo", "[mic_desk]") {
  for (unsigned bits = 0; bits < 64; ++bits) {
    MicDesk desk;
    REQUIRE(desk.prepare(kFs, 3) == Status::ok);
    std::array<MicStrip, 3> s{};
    bool any = false;
    for (std::size_t m = 0; m < 3; ++m) {
      s[m] = {.level = 1.0 + static_cast<double>(m),
              .pan = -1.0,
              .mute = (bits >> m & 1U) != 0,
              .solo = (bits >> (3 + m) & 1U) != 0};
      any = any || s[m].solo;
      REQUIRE(desk.set(static_cast<int>(m), s[m]) == Status::ok);
    }
    double want = 0.0;
    std::vector<std::vector<double>> p(3, std::vector<double>(64, 1.0));
    for (std::size_t m = 0; m < 3; ++m) {
      const bool heard = !s[m].mute && (!any || s[m].solo);
      want += heard ? s[m].level : 0.0;
      if (!heard) p[m].assign(64, m == 0 ? kNan : kInf);
    }
    Stereo out(64);
    mix(desk, p, out, 0, 64);
    INFO("mutes and solos " << bits);
    CHECK((out.l[0] == want && out.l[63] == want && out.r[63] == 0.0));
  }
  // Muted while it sounds: read until it has faded out, and then not any more.
  MicDesk desk;
  REQUIRE(desk.prepare(kFs, 1) == Status::ok);
  std::vector<std::vector<double>> p(1, std::vector<double>(48000, 1.0));
  Stereo out(48000);
  mix(desk, p, out, 0, 100);
  REQUIRE(desk.set(0, {.mute = true}) == Status::ok);
  mix(desk, p, out, 100, 24000);
  CHECK((out.l[101] > 0.5 && out.l[23999] == 0.0));
  p[0].assign(48000, kNan);
  mix(desk, p, out, 24000, 48000);
  CHECK((out.l[47999] == 0.0 && out.r[24000] == 0.0));
}

// Claim: what makes no sense is refused and changes nothing; a new prepare() begins from the defaults.
TEST_CASE("MicDesk: refusals", "[mic_desk]") {
  MicDesk desk;
  CHECK(desk.mics() == 0);
  CHECK(desk.set(0, {}) == Status::invalid_argument);
  for (const double fs : {0.0, -48000.0, kNan, kInf}) CHECK(desk.prepare(fs, 4) == Status::invalid_argument);
  for (const int mics : {0, -1, MicDesk::kMics + 1})
    CHECK(desk.prepare(kFs, mics) == Status::invalid_argument);
  REQUIRE(desk.prepare(kFs, 4) == Status::ok);
  const MicStrip good{.level = 0.5, .pan = 0.25, .solo = true};
  REQUIRE(desk.set(3, good) == Status::ok);
  CHECK(desk.set(4, good) == Status::invalid_argument);
  CHECK(desk.set(-1, good) == Status::invalid_argument);
  for (const MicStrip& bad : {MicStrip{.level = -0.1}, MicStrip{.level = kNan}, MicStrip{.level = kInf},
                              MicStrip{.pan = kNan}, MicStrip{.pan = -kInf}})
    CHECK(desk.set(3, bad) == Status::invalid_argument);
  CHECK((desk.strip(3) == good && desk.strip(0) == MicStrip{} && desk.strip(9) == MicStrip{}));
  CHECK(desk.prepare(kFs, 9) == Status::invalid_argument);
  CHECK((desk.mics() == 4 && desk.strip(3) == good));  // as it was
  REQUIRE(desk.prepare(kFs, 2) == Status::ok);
  CHECK((desk.strip(1) == MicStrip{} && desk.strip(3) == MicStrip{}));
}
