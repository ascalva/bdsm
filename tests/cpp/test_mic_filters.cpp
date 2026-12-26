// -- Tests / MicFilters: the microphones' filters against the sum that defines them -------------------------
// OBJECT:    output/mic_filters.hpp: the forces on a small made-up pair of bridges through tables made from
//            responses that are known sample by sample.
// INVARIANT: the reference never uses a transform, a block or a table: it adds up the responses themselves,
//            shifted to each push. What is said to be the same is the same to the last bit.
// ENFORCED:  by construction (Reference below has no part of the filters in it).
// SEE:       mic_filters.hpp (the overview); mic_plan.hpp (the parts); test_mic_filters_threads.cpp (the same
//            on several threads); test_gliding_delay.cpp (the way behind the filters, at rest here).
//
// Why it matters. An error here would be heard as a wrong piano and not as a wrong filter: an echo, a hole in
// the decay, a click when a microphone moves.
//
// How it shows it. A linear system is known when its answer to pushes is known. So the forces are a few
// pushes, each one sample long, at random inputs and samples; with P the points that an input pushes and W
// the points' shares in the patterns, the sound at microphone m is
//
//   p_m(t) = sum over pushes (i, s, f):  f sum_q (P W)_iq h_mq(t - s)
//
// which costs next to nothing to add up directly. The responses h are noise that dies away over the whole
// length, in every pattern another one.
//
// The plan. At 44.1 kHz and with a loss factor of nearly zero no part of a plan is cut in frequency, so the
// tables can hold any response, noise too, and the filters must agree with the reference to rounding.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"

#include "mic_filters_fixture.hpp"

namespace {

using bdsm::HeapArena;
using bdsm::Status;
using bdsm::output::GlidingDelay;
using bdsm::output::MicFilters;
using bdsm::output::MicLayer;
using bdsm::output::MicPlan;
using namespace mic_fixture;

/// The largest difference between two signals from sample `first` on, relative to the largest sample of the
/// second.
double apart(const std::vector<double>& a, const std::vector<double>& b, std::size_t first = 0) {
  double d = 0.0, most = 0.0;
  for (std::size_t i = first; i < b.size(); ++i)
    d = std::max(d, std::fabs(a[i] - b[i])), most = std::max(most, std::fabs(b[i]));
  return d / most;
}

/// The sound of a change from one response to another that may be heard from sample `from` on (null:
/// silence). Each layer goes over at its next block. So this is made layer by layer: the part of the response
/// that the layer holds, with the old one and with the new one, weighted by half a cosine over kFade from the
/// first sample of that block's output on.
std::vector<double> change(const MicPlan& plan, const Bridges& b, const Pushes& pushes,
                           const std::vector<double>* old, const std::vector<double>* fresh,
                           std::int64_t from) {
  const int tick = plan.tick();
  const std::int64_t round = (from + tick - 1) / tick;  // the first that may use it
  const auto fade = static_cast<int>(plan.spec().sample_rate * MicFilters::kFade);
  std::vector<double> sound(at(pushes.samples));
  for (int j = 0; j < MicPlan::kLayers; ++j) {
    const MicLayer& l = plan.layer(j);
    // The end of the first block that is worked out from this round on, in ticks; its output's first sample.
    const std::int64_t rounds = l.hop / tick;
    const std::int64_t end = j == 0 ? round : (round - 1 + rounds - 1) / rounds * rounds;
    const std::int64_t begins = end * tick - l.hop - l.guard + l.start + GlidingDelay::kBehind;
    const std::vector<double> nothing(sound.size());
    const std::vector<double> before = old != nullptr ? reference(plan, b, pushes, *old, 0, j) : nothing;
    const std::vector<double> after = fresh != nullptr ? reference(plan, b, pushes, *fresh, 0, j) : nothing;
    for (std::size_t t = 0; t < sound.size(); ++t) {
      const double x = (static_cast<double>(static_cast<std::int64_t>(t) - begins) + 0.5) / fade;
      const double w = x <= 0.0 ? 0.0 : x >= 1.0 ? 1.0 : 0.5 - 0.5 * std::cos(3.14159265358979323846 * x);
      sound[t] += (1.0 - w) * before[t] + w * after[t];
    }
  }
  return sound;
}

constexpr std::size_t kSettled = 15000;  ///< by now a first table has come in everywhere, in samples

}  // namespace

// The whole way, for two microphones with tables from the start: the filters against the direct sum, over the
// length of the response and more, so that every part of every layer has had pushes in it. All of these
// comparisons are relative to the largest sample. What rounds is a transform there and back and a sum over
// patterns and parts, some 30 operations deep; the worst measured in any case of this file is 6e-16
// (Apple clang 21, arm64, 2026-12-25), and the bound leaves room for processors that round a product and its
// addition apart.
TEST_CASE("the sound is the direct convolution's", "[mic_filters]") {
  for (const bool ends :
       {true, false}) {  // with strings' ends that push four points, or the points themselves
    CAPTURE(ends);
    const Bridges b(ends);
    Filters f(b, 2, 4);
    const std::vector<double> h0 = response(f.plan, 1), h1 = response(f.plan, 2);
    f.use(h0, 0, 5.0, 0);
    f.use(h1, 1, 0.0, 0);
    const Pushes pushes(b, f.plan.end() + 9000, 40, 3);
    const auto y = f.play(pushes);
    CHECK(apart(y[0], reference(f.plan, b, pushes, h0, 5), kSettled) < 1e-14);
    CHECK(apart(y[1], reference(f.plan, b, pushes, h1, 0), kSettled) < 1e-14);
  }
}

// The very first table comes in from silence, and a second one while notes ring; change() says what is to be
// heard. Another table for the same microphone is handed over with the second, just before it: that one must
// never be heard.
TEST_CASE("a new table fades in, layer by layer", "[mic_filters]") {
  const Bridges b(true);
  Filters f(b, 1, 5);
  const std::vector<double> old = response(f.plan, 4), fresh = response(f.plan, 5);
  f.use(old, 0, 0.0, 0);
  const std::int64_t from = 21000;  // not on a tick
  f.use(response(f.plan, 6), 0, 0.0, from);
  f.use(fresh, 0, 0.0, from);
  const Pushes pushes(b, from + 12000, 60, 6);
  const auto y = f.play(pushes);
  const std::vector<double> first = change(f.plan, b, pushes, nullptr, &old, 1);
  const std::vector<double> second = change(f.plan, b, pushes, &old, &fresh, from);
  CHECK(apart(std::vector<double>(y[0].begin(), y[0].begin() + from),
              std::vector<double>(first.begin(), first.begin() + from)) < 1e-14);
  CHECK(apart(y[0], second, kSettled) < 1e-14);
}

// The same events three times: every sample taken at once and the pieces in order; taken in blocks of random
// length, with each round left undone as long as nobody needs it and its pieces in a random order; and with
// another number of units. The first two must give the same bits. The third cuts no sum in another place
// either, since a stretch of bins never shares one, so it must too.
TEST_CASE("pieces in any order and blocks of any length give the same bits", "[mic_filters]") {
  const Bridges b(true);
  std::vector<std::vector<std::vector<double>>> made;
  for (const int way : {0, 1, 2}) {
    Filters f(b, 3, 7, way == 2 ? 5 : 2);
    for (int m = 0; m < 3; ++m) f.use(response(f.plan, 10 + static_cast<unsigned>(m)), m, 3.3 * m, 100 * m);
    f.use(response(f.plan, 20), 1, 9.75, 6000);  // one moves, and its delay glides
    const Pushes pushes(b, 16000, 50, 7);
    made.push_back(way == 1 ? f.play_late(pushes, 8) : f.play(pushes));
  }
  CHECK((made[0] == made[1]));
  CHECK((made[0] == made[2]));
}

// The builder may write into a table as soon as it has borrowed it. So here it writes NaN at once, and the
// right numbers later; one microphone is given a new table as often as there is a free one, the other keeps
// its own. If anything could still hear a borrowed table, a NaN would reach the sound and stay in it.
TEST_CASE("a table is never handed out while something can hear it", "[mic_filters]") {
  const Bridges b(false);
  Filters f(b, 2, 6);
  const std::vector<double> h0 = response(f.plan, 30);
  std::vector<std::vector<double>> written;
  for (unsigned i = 0; i < 3; ++i) written.push_back(table(f.plan, response(f.plan, 31 + i)));
  f.use(h0, 1, 0.0, 0);
  const Pushes pushes(b, 40000, 60, 9);
  std::mt19937 g(10);
  std::vector<int> borrowed;
  int handed_over = 0, most_borrowed = 0;
  const auto y = f.play(pushes, [&](std::int64_t t) {
    if (t % 64 != 0) return;
    if (const int i = f.filters.borrow(); i != MicFilters::kNone) {
      std::fill_n(f.filters.numbers(i), f.plan.numbers(), std::numeric_limits<double>::quiet_NaN());
      borrowed.push_back(i);
    }
    most_borrowed = std::max(most_borrowed, static_cast<int>(borrowed.size()));
    // Two at once now and then: the older one is never heard.
    while (!borrowed.empty() && g() % 3 != 0) {
      const std::vector<double>& w = written[g() % written.size()];
      std::copy(w.begin(), w.end(), f.filters.numbers(borrowed.back()));
      if (g() % 8 == 0) {
        f.filters.give_back(borrowed.back());
      } else {
        f.filters.hand_over(borrowed.back(), 0, static_cast<double>(g() % 30), t);
        ++handed_over;
      }
      borrowed.pop_back();
    }
  });
  int bad = 0;
  for (const auto& x : y)
    for (const double v : x) bad += std::isfinite(v) ? 0 : 1;
  CHECK(bad == 0);
  CHECK(handed_over > 100);
  CHECK(most_borrowed >= 1);
  // The other microphone never noticed.
  CHECK(apart(y[1], reference(f.plan, b, pushes, h0, 0), kSettled) < 1e-14);
}

// Off: every layer fades to nothing at its next block, as change() has it. Once the last block with sound in
// it is out there is silence, zeros and not only small numbers. On again: the table is still there, and after
// the fades the sound is that of a microphone that was never off, since the past of the forces has been kept.
TEST_CASE("a microphone goes silent and comes back", "[mic_filters]") {
  const Bridges b(true);
  Filters f(b, 1, 3);
  const std::vector<double> h = response(f.plan, 40);
  f.use(h, 0, 0.0, 0);
  const std::int64_t off = 16000, on = 36000;
  const Pushes pushes(b, 60000, 90, 11);
  const auto y = f.play(pushes, [&](std::int64_t t) {
    if (t == off) f.filters.set_on(0, false);
    if (t == on) f.filters.set_on(0, true);
  });
  // set_on() counts from the next round, whose first sample is the next whole tick.
  const std::vector<double> gone = change(f.plan, b, pushes, &h, nullptr, off + 1);
  const std::vector<double> back = change(f.plan, b, pushes, nullptr, &h, on + 1);
  const auto until = [](const std::vector<double>& x, std::int64_t n) {
    return std::vector<double>(x.begin(), x.begin() + n);
  };
  CHECK(apart(until(y[0], on), until(gone, on), kSettled) < 1e-14);
  CHECK(apart(y[0], back, at(on)) < 1e-14);
  int sounds = 0;
  for (std::size_t t = 26000; t < at(on); ++t) sounds += y[0][t] != 0.0 ? 1 : 0;
  CHECK(sounds == 0);
  CHECK(f.filters.has_table(0));
}

// After clear() the filters have forgotten the sound and not the tables. It comes here in the middle of a
// fade, which is over with it: what plays next is the new table's alone, from the first sample on, and the
// same a second time.
TEST_CASE("cleared filters begin anew with their tables", "[mic_filters]") {
  const Bridges b(true);
  Filters f(b, 1, 3);
  const std::vector<double> h = response(f.plan, 51);
  f.use(response(f.plan, 50), 0, 0.0, 0);
  f.use(h, 0, 4.0, 8900);
  const Pushes loud(b, 9000, 40, 12), pushes(b, 9000, 40, 13);
  f.play(loud);
  f.filters.clear();
  const auto once = f.play(pushes);
  f.filters.clear();
  const auto again = f.play(pushes);
  CHECK((once == again));
  CHECK(apart(once[0], reference(f.plan, b, pushes, h, 4)) < 1e-14);
}

// What init() refuses, by the name of the field that is wrong, and that the memory it asks for is what it
// takes.
TEST_CASE("the filters' memory and their refusals", "[mic_filters]") {
  const Bridges b(true);
  Filters f(b, 2, 4);
  CHECK(f.memory.used() == MicFilters::required_bytes(f.spec));
  CHECK(MicFilters::invalid_field(f.spec) == nullptr);
  const auto refused = [&](const std::string& field, const MicFilters::Spec& s) {
    HeapArena memory(1 << 16);
    MicFilters x;
    const char* const named = MicFilters::invalid_field(s);
    return named != nullptr && named == field && MicFilters::required_bytes(s) == 0 &&
           x.init(memory, s) == Status::invalid_argument && !x.ready();
  };
  MicFilters::Spec s = f.spec;
  s.plan = nullptr;
  CHECK(refused("plan", s));
  s = f.spec, s.mics = MicFilters::kMostMics + 1;
  CHECK(refused("mics", s));
  s = f.spec, s.tables = 2;  // none to spare
  CHECK(refused("tables", s));
  s = f.spec, s.most_delay = -1;
  CHECK(refused("most_delay", s));
  s = f.spec, s.most_block = 0;
  CHECK(refused("most_block", s));
  s = f.spec, s.split = 0;
  CHECK(refused("split", s));
  s = f.spec, s.point = s.point.first(s.point.size() - 1);
  CHECK(refused("point", s));
  s = f.spec, s.points = 7;  // some inputs push points beyond that
  CHECK(refused("point", s));
  s = f.spec, s.points = b.points + 1;
  CHECK(refused("run", s));
  std::vector<double> mixed = b.pattern;
  for (double& v : mixed) v = 1.0;  // every pattern moves both bridges
  s = f.spec, s.pattern = mixed;
  CHECK(refused("pattern", s));
  HeapArena small(1 << 12);
  MicFilters x;
  CHECK(x.init(small, f.spec) == Status::out_of_memory);
  CHECK_FALSE(x.ready());
}
