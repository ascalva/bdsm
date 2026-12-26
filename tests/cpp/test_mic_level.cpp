// -- Tests / microphone levels: the loudness of a table -----------------------------------------------------
// OBJECT:    output/mic_level.hpp: loudness_of() and scale().
// INVARIANT: the number is the integral of the header's overview, taken over the response that the table was
//            made from.
// ENFORCED:  ctest, from this file.
// SEE:       mic_level.hpp (the formula, and how well it tells the loudness of music);
//            mic_filters_fixture.hpp (responses and their tables).
//
// The integral is worked out here from one long transform of each pattern's whole response, and the weight by
// a formula written down once more. The table holds the same response in short parts, whose spectra are
// blurred, so the two do not agree to the last digit.

#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/output/mic_level.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"

#include "mic_filters_fixture.hpp"

namespace {

using bdsm::output::loudness_of;
using namespace mic_fixture;

constexpr double kPi = 3.14159265358979323846;

/// The weight of the overview.
double weight(double hz) {
  const double x = hz / 35.0, y = hz / 500.0;
  return std::pow(x * x / (1.0 + x * x), 2.0) * std::pow(1.0 + y * y, -1.5);
}

/// A plan for one rate that cuts nothing out, as mic_filters_fixture.hpp's table() wants it.
struct Plan {
  explicit Plan(double rate) : memory(MicPlan::required_bytes(cut(rate))) {
    REQUIRE(plan.init(memory, cut(rate)) == Status::ok);
  }
  static MicPlan::Spec cut(double rate) {
    MicPlan::Spec s = Filters::cut();
    s.sample_rate = rate;
    return s;
  }
  HeapArena memory;
  MicPlan plan;
};

/// The square root of the integral, for a response [sample][pattern].
double integral(const std::vector<double>& h, double rate) {
  constexpr int kSize = 65536;
  const std::size_t patterns = at(kPatterns[0]), samples = h.size() / patterns;
  REQUIRE(samples <= at(kSize));
  HeapArena memory(RealFft<double>::required_bytes(kSize));
  RealFft<double> fft;
  REQUIRE(fft.init(memory, kSize) == Status::ok);
  std::vector<double> x(at(kSize * kLanes)), re(at((kSize / 2 + 1) * kLanes)), im(re), work(fft.work());
  double sum = 0.0;
  for (std::size_t g = 0; g * at(kLanes) < patterns; ++g) {
    std::fill(x.begin(), x.end(), 0.0);
    for (std::size_t t = 0; t < samples; ++t)
      for (std::size_t l = 0; l < at(kLanes) && g * at(kLanes) + l < patterns; ++l)
        x[t * at(kLanes) + l] = h[t * patterns + g * at(kLanes) + l];
    fft.forward(x.data(), re.data(), im.data(), work.data());
    for (std::size_t k = 0; k <= at(kSize / 2); ++k)
      for (std::size_t l = 0; l < at(kLanes); ++l) {
        const double a = re[k * at(kLanes) + l], b = im[k * at(kLanes) + l];
        sum += rate / kSize * weight(static_cast<double>(k) * rate / kSize) * (a * a + b * b);
      }
  }
  return std::sqrt(sum);
}

/// The response of a board at one frequency, in one pattern: it dies away by two percent of its energy in
/// each radian. For one newton during one sample, so the numbers are smaller where the samples are shorter.
std::vector<double> tone(const MicPlan& plan, double hz, int pattern) {
  const double rate = plan.spec().sample_rate;
  std::vector<double> h(at(plan.end()) * at(kPatterns[0]));
  for (int a = plan.start(); a < plan.end(); ++a) {
    const double t = (a - plan.start()) / rate;
    h[at(a) * at(kPatterns[0]) + at(pattern)] =
        1.0 / rate * std::exp(-0.01 * 2.0 * kPi * hz * t) * std::sin(2.0 * kPi * hz * t);
  }
  return h;
}

}  // namespace

TEST_CASE("the loudness is that of what the filters play", "[mic_level]") {
  for (const double rate : {44100.0, 96000.0}) {
    CAPTURE(rate);
    const Plan p(rate);
    const std::vector<double> h = response(p.plan, 31);  // noise that dies away, in all patterns
    std::vector<double> t = table(p.plan, h);
    const double loud = loudness_of(p.plan, t), right = integral(h, rate);
    CHECK(std::abs(loud / right - 1.0) < 0.06);  // measured: 1 % and 4 % (25 December 2026)
    // Twice as loud is twice as much.
    bdsm::output::scale(t, 2.0);
    CHECK(loudness_of(p.plan, t) == 2.0 * loud);
  }
}

// One tone at a time, from the bass to the treble. Its loudness is the square root of its weight times what
// its energy is without any: with a decay of d per second that is 1 / sqrt(8 d). Measured, at both rates:
// 1.1 dB too little at 60 Hz, 0.2 dB at 500 Hz, and 2.5 dB too much at 4 kHz, where the weight itself is
// 27 dB down (25 December 2026).
TEST_CASE("each tone counts as its weight says", "[mic_level]") {
  for (const double rate : {48000.0, 96000.0}) {
    CAPTURE(rate);
    const Plan p(rate);
    for (const double hz : {60.0, 120.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0}) {
      CAPTURE(hz);
      const double loud = loudness_of(p.plan, table(p.plan, tone(p.plan, hz, 7)));
      const double right = std::sqrt(weight(hz) / (8.0 * 0.01 * 2.0 * kPi * hz));
      const double off_db = 20.0 * std::log10(loud / right);
      CHECK(off_db > -1.2);
      CHECK(off_db < (hz > 1000.0 ? 2.7 : 0.7));
    }
  }
}
