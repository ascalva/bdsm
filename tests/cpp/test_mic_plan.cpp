// -- Tests / MicPlan: a response cut into layers of blocks --------------------------------------------------
// OBJECT:    output/mic_plan.hpp: which stretch of a microphone's response each part of each layer holds, how
//            many bins it has, and where its numbers lie in a table.
// INVARIANT: every case holds at each sample rate that the engine offers.
// ENFORCED:  ctest, from this file; every CHECK names the rate and the layer it failed at.
// SEE:       mic_plan.hpp (the overview explains what the numbers are for); test_mic_filters.cpp (the filters
//            that run on such a plan).
//
// Why these properties. The filters add up what the parts hold. A gap between two parts would be a hole in
// every note's decay, and a sample held twice an echo. The filters also rely on time: a later layer's sound
// may be worked out over a whole block only if it is due no sooner.

#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/output/mic_plan.hpp"
#include "bdsm/rt/arena.hpp"

namespace {

using bdsm::HeapArena;
using bdsm::Status;
using bdsm::output::MicLayer;
using bdsm::output::MicPlan;

constexpr std::array<double, 5> kRates{44100.0, 48000.0, 88200.0, 96000.0, 192000.0};  ///< [Hz]

/// The piano's plan at one rate: as many patterns in each layer as its bridges need.
MicPlan::Spec piano(double fs) {
  MicPlan::Spec s;
  s.sample_rate = fs;
  s.patterns = {176, 144, 96, 48};
  return s;
}

/// A plan and the memory that it lives in.
struct Made {
  explicit Made(const MicPlan::Spec& s) : memory(MicPlan::required_bytes(s)) {
    status = plan.init(memory, s);
  }
  HeapArena memory;
  MicPlan plan;
  Status status;
};

}  // namespace

// Count for every sample of the response how many parts hold it. It must be one, or two in the one stretch
// that a cut layer shares with the next, whose length is the first one's part.
TEST_CASE("the parts hold the whole response, each sample once", "[mic_plan]") {
  for (const double fs : kRates) {
    CAPTURE(fs);
    const Made m(piano(fs));
    REQUIRE(m.status == Status::ok);
    const MicPlan& p = m.plan;
    std::vector<int> held(static_cast<std::size_t>(p.end()));
    int shared = 0;
    for (int j = 0; j < MicPlan::kLayers; ++j) {
      const MicLayer& l = p.layer(j);
      CAPTURE(j);
      if (j > 0) CHECK(l.start == p.layer(j - 1).end() - (p.layer(j - 1).meets ? p.layer(j - 1).hop : 0));
      if (l.meets) shared += l.hop;
      for (int a = l.start; a < l.end(); ++a) ++held[static_cast<std::size_t>(a)];
    }
    int none = 0, two = 0, more = 0;
    for (int a = p.start(); a < p.end(); ++a) {
      const int n = held[static_cast<std::size_t>(a)];
      none += n == 0 ? 1 : 0, two += n == 2 ? 1 : 0, more += n > 2 ? 1 : 0;
    }
    CHECK(none == 0);
    CHECK(more == 0);
    CHECK(two == shared);
    CHECK(p.start() == p.tick());
    CHECK(p.end() >= 3.0 * fs);
  }
}

// The lengths that the filters count on: a transform holds a block, the block before it and the two guards;
// every block is a whole number of ticks; and the first layer's sound is due when its input is there, a
// later layer's a block after that.
TEST_CASE("a later layer has a whole block of time for its work", "[mic_plan]") {
  for (const double fs : kRates) {
    CAPTURE(fs);
    const Made m(piano(fs));
    REQUIRE(m.status == Status::ok);
    for (int j = 0; j < MicPlan::kLayers; ++j) {
      CAPTURE(j);
      const MicLayer& l = m.plan.layer(j);
      CHECK(l.size == 2 * l.hop + 2 * l.guard);
      CHECK(l.hop % m.plan.tick() == 0);
      CHECK(l.size % m.plan.tick() == 0);
      CHECK(l.start - l.hop - l.guard >= (j == 0 ? 0 : l.hop));
      CHECK(l.groups * bdsm::output::kMicLanes >= l.patterns);
      if (j > 0) CHECK(l.patterns <= m.plan.layer(j - 1).patterns);
    }
  }
}

// A band ends where every tone has fallen by quiet_db, no sooner: put into the formula of the decay, the
// band's top must be exactly that far down at the part's first sample (less the time that the air holds it).
// And the bins must reach an edge beyond the top.
TEST_CASE("bins are left out only where every tone has died away", "[mic_plan]") {
  constexpr double kPi = 3.14159265358979323846;
  for (const double fs : kRates) {
    CAPTURE(fs);
    const Made m(piano(fs));
    REQUIRE(m.status == Status::ok);
    const MicPlan::Spec& s = m.plan.spec();
    int cut = 0;
    for (int j = 0; j < MicPlan::kLayers; ++j) {
      const MicLayer& l = m.plan.layer(j);
      for (int p = 0; p < l.parts; ++p) {
        CAPTURE(j, p);
        const auto i = static_cast<std::size_t>(p);
        if (p > 0) CHECK(l.bins[i] <= l.bins[i - 1]);
        CHECK(l.bins[i] <= l.all_bins());
        if (l.bins[i] == l.all_bins()) continue;
        ++cut;
        const double top = m.plan.top_hz(j, p), edge = MicPlan::kEdge * fs / l.guard;
        CHECK((l.bins[i] - 1) * fs / l.size >= top + edge);
        if (top == 22500.0) continue;  // nobody hears more: a limit of its own
        const double age = (l.start + p * l.hop) / fs - (j + 1 < MicPlan::kLayers ? s.air_s : 0.0);
        const double fallen_db = 20.0 / std::log(10.0) * kPi * s.least_loss * top * age;
        CHECK(std::fabs(fallen_db - s.quiet_db) < 1e-9 * s.quiet_db);
      }
    }
    CHECK(cut > 40);  // nearly all parts of the last two layers
  }
}

// Walk through a table in the order in which the overview says its numbers lie, and find each one's place
// where the walk stands.
TEST_CASE("a table's numbers lie one after the other", "[mic_plan]") {
  const Made m(piano(48000.0));
  REQUIRE(m.status == Status::ok);
  std::size_t here = 0, wrong = 0;
  for (int j = 0; j < MicPlan::kLayers; ++j) {
    const MicLayer& l = m.plan.layer(j);
    CHECK(l.place == here);
    for (int k = 0; k < l.most_bins(); ++k) {
      CHECK(l.parts_with(k) >= 1);
      for (int p = 0; p < l.parts; ++p) {
        const bool held = k < l.bins[static_cast<std::size_t>(p)];
        wrong += held != (p < l.parts_with(k)) ? 1 : 0;
        for (int g = 0; held && g < l.groups; ++g, here += 16) wrong += m.plan.at(j, p, k, g) != here ? 1 : 0;
      }
    }
  }
  CHECK(wrong == 0);
  CHECK(here == m.plan.numbers());
}

// A plan takes exactly the memory it says, and refuses numbers outside their ranges without touching the one
// that is there.
TEST_CASE("a plan's memory and its refusals", "[mic_plan]") {
  Made m(piano(48000.0));
  REQUIRE(m.status == Status::ok);
  CHECK(m.memory.used() == MicPlan::required_bytes(piano(48000.0)));
  const std::size_t numbers = m.plan.numbers();

  const auto refused = [&](MicPlan::Spec s) {
    HeapArena memory(1 << 20);
    return MicPlan::required_bytes(s) == 0 && m.plan.init(memory, s) == Status::invalid_argument;
  };
  MicPlan::Spec s = piano(48000.0);
  s.patterns = {96, 144, 96, 48};  // a later layer with more
  CHECK(refused(s));
  s = piano(48000.0), s.patterns[3] = 0;
  CHECK(refused(s));
  s = piano(8000.0);
  CHECK(refused(s));
  s = piano(48000.0), s.seconds = 0.0;
  CHECK(refused(s));
  s = piano(48000.0), s.least_loss = 0.0;
  CHECK(refused(s));
  s = piano(std::nan(""));
  CHECK(refused(s));
  HeapArena small(64);
  CHECK(m.plan.init(small, piano(48000.0)) == Status::out_of_memory);
  CHECK(m.plan.numbers() == numbers);
}
