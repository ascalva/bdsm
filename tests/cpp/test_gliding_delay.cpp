// -- Tests / GlidingDelay: a delay that changes while sound runs through it ---------------------------------
// OBJECT:    output/gliding_delay.hpp: the way from the piano to a microphone, at rest, on the move, and when
//            the microphone is suddenly somewhere else.
// INVARIANT: the stored signals are made here and known at every place between their samples, so each output
//            can be held against what it ought to be there.
// ENFORCED:  ctest, from this file.
// SEE:       gliding_delay.hpp (the overview: the glide, the fade, how a signal is read between samples).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/output/gliding_delay.hpp"
#include "bdsm/rt/arena.hpp"

namespace {

using bdsm::HeapArena;
using bdsm::Status;
using bdsm::output::BetweenSamples;
using bdsm::output::GlidingDelay;

constexpr double kPi = 3.14159265358979323846;
constexpr double kFs = 48000.0;               ///< [Hz]
constexpr std::size_t kMask = (1 << 16) - 1;  ///< the ring's length less one

/// The table that all delays of a test read with.
struct Reader {
  Reader() : memory(BetweenSamples::required_bytes()) { REQUIRE(between.init(memory) == Status::ok); }
  HeapArena memory;
  BetweenSamples between;
};

/// A ring full of noise.
std::vector<double> noise(unsigned seed) {
  std::mt19937 g(seed);
  std::normal_distribution<double> d;
  std::vector<double> x(kMask + 1);
  for (double& v : x) v = d(g);
  return x;
}

}  // namespace

// Nothing moves: every sample is a stored one, kBehind and the delay before it, exactly.
TEST_CASE("at rest it is the stored signal, bit for bit", "[gliding_delay]") {
  const Reader r;
  const std::vector<double> x = noise(1);
  GlidingDelay d;
  for (const int delay : {0, 1, 777}) {
    d.init(r.between, kFs, delay);
    CHECK(d.resting());
    std::vector<double> y(1000);
    d.run(x.data(), kMask, 5000, y.data(), 1000);
    int wrong = 0;
    for (int i = 0; i < 1000; ++i)
      wrong += y[static_cast<std::size_t>(i)] !=
                       x[static_cast<std::size_t>(5000 + i - GlidingDelay::kBehind - delay)]
                   ? 1
                   : 0;
    CHECK(wrong == 0);
  }
}

// A sine is known at every place. So what comes out while the delay glides can be held against the sine at
// t - kBehind - place(). The bound is the reading's own error, the ripple of 16 taps under a window with
// beta 8: measured 4.6e-5 at 1 kHz and 1.0e-4 at 12 kHz (Apple clang 21, arm64, 2026-12-25).
TEST_CASE("a tone through a delay that glides", "[gliding_delay]") {
  const Reader r;
  for (const double f : {1000.0, 12000.0}) {
    CAPTURE(f);
    const double w = 2.0 * kPi * f / kFs;
    std::vector<double> x(kMask + 1);
    for (std::size_t t = 0; t < x.size(); ++t) x[t] = std::sin(w * static_cast<double>(t));
    GlidingDelay d;
    d.init(r.between, kFs, 300.0);
    double worst = 0.0;
    std::int64_t t = 2000;
    for (const double goal : {310.0, 303.7, 320.25}) {
      d.aim(goal);
      for (int i = 0; i < 18000; ++i, ++t) {
        double y = 0.0;
        d.run(x.data(), kMask, t, &y, 1);
        worst = std::max(
            worst, std::fabs(y - std::sin(w * (static_cast<double>(t) - GlidingDelay::kBehind - d.place()))));
      }
      CHECK(d.resting());
    }
    CHECK(worst < 2.5e-4);
  }
}

// The place itself: it never moves faster than a microphone at 0.6 m/s, it doesn't swing past the goal, and
// at the end it stands there exactly. The time: 20 samples at the highest speed take 0.24 s, and what the
// damped spring needs to come within kThere of its goal is about ten times kFollow, 0.15 s. Measured: 0.39 s.
TEST_CASE("it arrives, and never too fast", "[gliding_delay]") {
  const Reader r;
  const std::vector<double> x = noise(2);
  GlidingDelay d;
  d.init(r.between, kFs, 100.0);
  d.aim(120.0);
  double before = 100.0, fastest = 0.0, y = 0.0;
  int backwards = 0, arrived = 0;
  for (int i = 0; i < 48000; ++i) {
    d.run(x.data(), kMask, 1000 + i, &y, 1);
    fastest = std::max(fastest, d.place() - before);
    backwards += d.place() < before || d.place() > 120.0 ? 1 : 0;
    before = d.place();
    if (arrived == 0 && d.resting()) arrived = i;
  }
  CHECK(fastest <= GlidingDelay::kFastest / GlidingDelay::kSound * (1.0 + 1e-9));
  CHECK(backwards == 0);
  CHECK(d.place() == 120.0);
  CHECK(arrived > 0);
  CHECK(arrived < 0.45 * kFs);
}

// A goal beyond kFar: the output goes from the old place's sound to the new one's in kFade, always a mixture
// of the two whose weights add up to one, and then the new one alone.
TEST_CASE("a far goal is faded to", "[gliding_delay]") {
  const Reader r;
  const std::vector<double> x = noise(3);
  GlidingDelay d;
  d.init(r.between, kFs, 50.0);
  d.aim(250.0);
  const auto fade = static_cast<int>(GlidingDelay::kFade * kFs);
  std::vector<double> y(static_cast<std::size_t>(fade) + 100);
  d.run(x.data(), kMask, 3000, y.data(), static_cast<int>(y.size()));
  double worst = 0.0;
  int late = 0;
  for (std::size_t i = 0; i < y.size(); ++i) {
    const double before = x[3000 + i - GlidingDelay::kBehind - 50],
                 after = x[3000 + i - GlidingDelay::kBehind - 250];
    const double w = static_cast<int>(i) < fade ? (fade - static_cast<double>(i)) / (fade + 1.0) : 0.0;
    worst = std::max(worst, std::fabs(y[i] - (w * before + (1.0 - w) * after)));
    late += static_cast<int>(i) >= fade && y[i] != after ? 1 : 0;
  }
  CHECK(worst < 1e-14);  // two products and two sums of numbers up to 5
  CHECK(late == 0);
}

// The same goals at the same samples, once sample by sample and once in blocks of any length: the same bits.
// So a host may ask for as many samples as it likes.
TEST_CASE("blocks of any length give the same bits", "[gliding_delay]") {
  const Reader r;
  const std::vector<double> x = noise(4);
  std::mt19937 g(5);
  // A goal every 64 samples, as the filters give them: near ones, far ones, and none new for a while.
  std::vector<double> goals(300);
  for (std::size_t i = 0; i < goals.size(); ++i) {
    const unsigned what = g() % 8;
    goals[i] = i == 0 || what == 0 ? 20.0 + g() % 500
               : what < 4 ? std::max(0.0, goals[i - 1] + 0.01 * (static_cast<double>(g() % 600) - 300.0))
                          : goals[i - 1];
  }
  std::vector<std::vector<double>> made;
  for (const int most : {1, 64, 23}) {
    GlidingDelay d;
    d.init(r.between, kFs, 10.0);
    std::vector<double> y(goals.size() * 64);
    std::size_t t = 0;
    for (const double goal : goals) {
      d.aim(goal);
      for (int left = 64; left > 0;) {
        const int n = std::min(left, most == 23 ? 1 + static_cast<int>(g() % 23) : most);
        d.run(x.data(), kMask, 2000 + static_cast<std::int64_t>(t), &y[t], n);
        left -= n, t += static_cast<std::size_t>(n);
      }
    }
    made.push_back(y);
  }
  CHECK((made[0] == made[1]));
  CHECK((made[0] == made[2]));
}
