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

/// The sound that a table makes of the pushes, block by block as mic_plan.hpp cuts it, with every spectrum
/// kept: no ring, no unit, no step.
std::vector<double> block_by_block(const MicPlan& plan, const Bridges& b, const Pushes& pushes,
                                   const std::vector<double>& numbers) {
  constexpr int kPairs = 2 * kLanes;  // numbers of a group's bin
  const int n = kPatterns[0];
  std::vector<double> x(at(pushes.samples) * at(n)), sound(at(pushes.samples));  // x[sample][pattern]
  for (const Pushes::Push& p : pushes.all)
    for (int q = 0; q < n; ++q) x[at(p.when) * at(n) + at(q)] += p.force * b.share(p.input, q);
  for (int j = 0; j < MicPlan::kLayers; ++j) {
    const MicLayer& l = plan.layer(j);
    HeapArena memory(bdsm::output::RealFft<double>::required_bytes(l.size));
    bdsm::output::RealFft<double> fft;
    REQUIRE(fft.init(memory, l.size) == Status::ok);
    const std::size_t half = at(l.all_bins()) * kLanes;  // numbers of a group's real or imaginary parts
    std::vector<std::vector<double>> spectra;            // [block][group][2][bin][lane]
    std::vector<double> samples(at(l.size) * kLanes), work(fft.work());
    for (std::int64_t end = 0; end - l.hop - l.guard + l.start < pushes.samples; end += l.hop) {
      // 1. The block that ends here, all its patterns.
      std::vector<double> spectrum(at(l.groups) * 2 * half);
      for (int g = 0; g < l.groups; ++g) {
        std::fill(samples.begin(), samples.end(), 0.0);
        for (std::int64_t t = std::max<std::int64_t>(0, end - l.size); t < std::min(end, pushes.samples); ++t)
          for (int q = g * kLanes; q < std::min(n, (g + 1) * kLanes); ++q)
            samples[at((t - end + l.size) * kLanes + q % kLanes)] = x[at(t) * at(n) + at(q)];
        double* const to = &spectrum[at(g) * 2 * half];
        fft.forward(samples.data(), to, to + half, work.data());
      }
      spectra.push_back(std::move(spectrum));
      // 2. Each part's product with the block that is so many blocks older, and back.
      std::vector<double> re(half), im(half);
      for (int p = 0; p < std::min(l.parts, static_cast<int>(spectra.size())); ++p)
        for (int k = 0; k < l.bins[at(p)]; ++k)
          for (int g = 0; g < l.groups; ++g)
            for (int i = 0; i < kLanes; ++i) {
              const double* const h = &numbers[plan.at(j, p, k, g) + at(i)];
              const double* const from =
                  &spectra[spectra.size() - 1 - at(p)][at(g) * 2 * half + at(k * kLanes + i)];
              re[at(k * kLanes)] += h[0] * from[0] - h[kPairs / 2] * from[half];
              im[at(k * kLanes)] += h[0] * from[half] + h[kPairs / 2] * from[0];
            }
      fft.inverse(re.data(), im.data(), samples.data(), work.data());
      // 3. Its good part to where mic_filters.cpp's overview puts it.
      for (int i = 0; i < l.hop; ++i) {
        const std::int64_t t = end - l.hop - l.guard + l.start + i + GlidingDelay::kBehind;
        if (t >= 0 && t < pushes.samples) sound[at(t)] += samples[at((l.hop + l.guard + i) * kLanes)];
      }
    }
  }
  return sound;
}

constexpr std::size_t kSettled = 15000;  ///< by now a first table has come in everywhere, in samples

}  // namespace

// The whole way, for five microphones with tables from the start, one more than share a transform on the way
// back: the filters against the direct sum, over the length of the response and more, so that every part of
// every layer has had pushes in it. All of these
// comparisons are relative to the largest sample. What rounds is a transform there and back and a sum over
// patterns and parts, some 30 operations deep; the worst measured in any case of this file is 6e-16
// (Apple clang 21, arm64, 2026-12-25), and the bound leaves room for processors that round a product and its
// addition apart.
TEST_CASE("the sound is the direct convolution's", "[mic_filters]") {
  for (const bool ends :
       {true, false}) {  // with strings' ends that push four points, or the points themselves
    CAPTURE(ends);
    const Bridges b(ends);
    constexpr std::array<int, 5> kDelay{5, 0, 2, 9, 1};
    Filters f(b, 5, 6);
    std::vector<std::vector<double>> h;
    for (int m = 0; m < 5; ++m) {
      h.push_back(response(f.plan, 60 + static_cast<unsigned>(m)));
      f.use(h.back(), m, kDelay[at(m)], 0);
    }
    const Pushes pushes(b, f.plan.end() + 9000, 40, 3);
    const auto y = f.play(pushes);
    for (int m = 0; m < 5; ++m) {
      CAPTURE(m);
      CHECK(apart(y[at(m)], reference(f.plan, b, pushes, h[at(m)], kDelay[at(m)]), kSettled) < 1e-14);
    }
  }
}

// The piano's own plan is cut in frequency: the later a part, the fewer bins it has. Then the high bins need
// fewer blocks of the past than the low ones, and the filters keep no more of them. So here two tables of
// random numbers in such a plan, against the same products with nothing thrown away (block_by_block()), over
// more blocks than the longest ring has. What is compared went through the same transforms; that these are
// right the case before this one has shown.
TEST_CASE("high bins, which few parts have, meet the right blocks", "[mic_filters]") {
  const Bridges b(true);
  MicPlan::Spec cut;
  cut.sample_rate = 48000.0, cut.patterns = kPatterns, cut.seconds = 0.9;
  Filters f(b, 2, 4, 5.0, cut);
  CHECK_FALSE(f.is_whole());
  const MicLayer& last = f.plan.layer(MicPlan::kLayers - 1);
  CHECK(last.bins.back() < last.bins.front());
  const Pushes pushes(b, 70000, 300, 71);
  CHECK(pushes.samples > static_cast<std::int64_t>(last.parts + 4) * last.hop);
  std::vector<std::vector<double>> tables;
  std::mt19937_64 g(72);
  std::normal_distribution<double> d;
  for (int m = 0; m < 2; ++m) {
    tables.emplace_back(f.plan.numbers());
    for (double& v : tables.back()) v = d(g);
    f.use_table(tables.back(), m, 0.0, 0);
  }
  const auto y = f.play(pushes);
  for (std::size_t m = 0; m < 2; ++m)
    CHECK(apart(y[m], block_by_block(f.plan, b, pushes, tables[m]), kSettled) < 1e-13);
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

// The same events again and again: every sample taken at once and the units in order; then taken in blocks of
// random length, with each round left undone as long as nobody needs it and the units of its steps in a
// random order. And the work cut finer and finer, from units of any length, where a layer has one in each
// step, to ones that are shorter than anything can be cut, where every transform is shared by several. No cut
// goes through a sum, so all of them must give the same bits. There are so many pushes that every stretch of
// the kept forces has some in it, and one microphone's way never rests.
TEST_CASE("units in any order, of any length, and blocks of any length give the same bits", "[mic_filters]") {
  const Bridges b(true);
  std::vector<std::vector<std::vector<double>>> made;
  std::vector<int> units;
  constexpr std::array<double, 6> kLongest{1e6, 1e6, 20.0, 5.0, 2.0, 0.01};  // [us]
  for (std::size_t way = 0; way < kLongest.size(); ++way) {
    Filters f(b, 3, 7, kLongest[way]);
    f.drifts = true;

    units.push_back(0);
    for (int g = 0; g < MicFilters::groups(); ++g) units.back() += f.filters.units_of(g);
    for (int m = 0; m < 3; ++m) f.use(response(f.plan, 10 + static_cast<unsigned>(m)), m, 3.3 * m, 100 * m);
    f.use(response(f.plan, 20), 1, 9.75, 6000);  // one moves, and its delay glides
    const Pushes pushes(b, 16000, 1000, 7);
    made.push_back(way == 0 ? f.play(pushes) : f.play_late(pushes, 8 + static_cast<unsigned>(way)));
  }
  for (std::size_t way = 1; way < made.size(); ++way) {
    CAPTURE(way);
    CHECK((made[0] == made[way]));
    CHECK(units[way] >= units[way - 1]);
  }
  CHECK(units[0] == 16);  // four layers in four steps
  CHECK(units.back() > 4 * units[2]);
}

// A piano that goes in blocks has each input's samples side by side. In whatever pieces the forces come, the
// sound has the same bits: in blocks of 32, as the full piano has them, in shorter ones, in whole ticks, and
// in pieces of any length with single samples and silence in between, as when a piano falls asleep or wakes
// in the middle of a tick. Once with strings' ends and once without, since the points alone take another way
// through the first step.
TEST_CASE("forces come one sample at a time or in blocks", "[mic_filters]") {
  for (const bool ends : {true, false}) {
    CAPTURE(ends);
    const Bridges b(ends);
    Filters f(b, 1, 3);
    f.use(response(f.plan, 61), 0, 2.0, 0);
    f.play(Pushes(b, 64, 1, 62));  // the table comes in, and after clear() it is there from the start
    const Pushes pushes(b, 250 * 64, 400, 63);
    f.filters.clear();
    const auto single = f.play(pushes);
    for (const int block : {32, 8, 64, 0}) {
      CAPTURE(block);
      f.filters.clear();
      CHECK((f.play_blocks(pushes, block, 64) == single));
    }
  }
}

// Whatever length is asked for from 20 us down to 2, the filters find a cut whose units are no longer, by
// their own estimates. How right these are only a clock can say (bench_microphones.cpp).
TEST_CASE("no unit is meant to be longer than was asked for", "[mic_filters]") {
  const Bridges b(true);
  for (double longest_us = 20.0; longest_us > 2.0; longest_us *= 0.97) {
    CAPTURE(longest_us);
    const Filters f(b, 3, 4, longest_us);
    CHECK(f.filters.longest_unit_ns() <= 1e3 * longest_us);
  }
}

// Before a host takes sound it asks whether the round under way has to be done for that. The round makes the
// sound from the last whole tick on, so up to there nothing is needed, and one sample more needs it.
TEST_CASE("a round is needed from its first sample on", "[mic_filters]") {
  const Bridges b(false);
  Filters f(b, 1, 3);
  const std::vector<double> quiet(at(b.inputs));
  constexpr int kPut = 3 * 64, kTaken = 10;
  for (int i = 0; i < kPut; ++i) {
    f.filters.put(quiet.data());
    if (f.filters.full()) f.filters.begin(), f.filters.run();
  }
  std::vector<std::vector<double>> y(1, std::vector<double>(at(kTaken)));
  f.take(y, 0, kTaken);
  CHECK_FALSE(f.filters.needs_round(kPut - kTaken));
  CHECK(f.filters.needs_round(kPut - kTaken + 1));
}

// The responses begin a tick after the force. So the sound of a tick is complete before the first of its own
// forces is there, and a host may take it then. Here it does so with every tick, while tables change and two
// delays glide, and must get the bits of the sound that is taken in step.
TEST_CASE("sound may be taken a tick ahead of its forces", "[mic_filters]") {
  const Bridges b(true);
  const Pushes pushes(b, 16000, 1000, 7);
  std::vector<std::vector<std::vector<double>>> made;
  for (const bool ahead : {false, true}) {
    Filters f(b, 3, 7);
    f.drifts = true;
    for (int m = 0; m < 3; ++m) f.use(response(f.plan, 10 + static_cast<unsigned>(m)), m, 3.3 * m, 100 * m);
    f.use(response(f.plan, 20), 1, 9.75, 6000);
    made.push_back(ahead ? f.play_ahead(pushes) : f.play(pushes));
  }
  CHECK((made[0] == made[1]));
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
  s = f.spec, s.longest_unit_us = 0.0;
  CHECK(refused("longest_unit_us", s));
  s = f.spec, s.point = s.point.first(s.point.size() - 1);
  CHECK(refused("point", s));
  std::vector<int> elsewhere = b.point;
  elsewhere.at(5) = b.points;  // there is no such point
  s = f.spec, s.point = elsewhere;
  CHECK(refused("point", s));
  elsewhere.at(5) = b.run[1];  // it lies on the other bridge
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
