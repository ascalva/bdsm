#pragma once
// -- Tests / MicFilters fixture: two small bridges, known responses, and the sound by the direct sum --------
// OBJECT:    what test_mic_filters.cpp and test_mic_filters_threads.cpp share: a made-up pair of bridges
//            (Bridges), responses and the tables made of them (response, table), pushes (Pushes), the filters
//            with their memory (Filters), and the sound that is expected of them (reference).
// INVARIANT: reference() uses no transform, block or table.
// ENFORCED:  by the code below: it has none in it.
// SEE:       test_mic_filters.cpp (the method in words).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <numeric>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/output/gliding_delay.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"

namespace mic_fixture {

using bdsm::HeapArena;
using bdsm::Status;
using bdsm::output::GlidingDelay;
using bdsm::output::MicFilters;
using bdsm::output::MicLayer;
using bdsm::output::MicPlan;
using bdsm::output::RealFft;

inline constexpr int kLanes = bdsm::output::kMicLanes;  ///< patterns of a group
/// What each layer takes: 6, 5, 5 and 3 groups, none of them full in the first, second and third, so that a
/// block's transforms spread over several rounds and units.
inline constexpr std::array<int, 4> kPatterns{43, 35, 33, 17};

/// i as an index.
inline std::size_t at(std::int64_t i) { return static_cast<std::size_t>(i); }

/// Two bridges of 5 and 7 points and the patterns in which they move, 18 on the first and 25 on the second,
/// in a random order. (No bridge of so few points has so many; the filters do not mind.) The strings: 21 ends
/// that push up to four points each, or, without them, the points alone.
struct Bridges {
  explicit Bridges(bool ends) : inputs(ends ? 21 : 12) {
    std::mt19937 g(77);
    std::normal_distribution<double> d;
    std::vector<int> bridge(static_cast<std::size_t>(kPatterns[0]));
    for (std::size_t q = 0; q < bridge.size(); ++q) bridge[q] = q < 18 ? 0 : 1;
    std::shuffle(bridge.begin(), bridge.end(), g);
    pattern.resize(at(points) * at(kPatterns[0]));
    for (int p = 0; p < points; ++p)
      for (int q = 0; q < kPatterns[0]; ++q)
        if ((p < run[1]) == (bridge[at(q)] == 0)) pattern[at(p * kPatterns[0] + q)] = d(g);
    if (!ends) return;
    for (int i = 0; i < inputs; ++i)
      for (int k = 0; k < 4; ++k) {
        point.push_back(i < 8 ? k + i % 2 : 5 + i % 4 + k);
        weight.push_back(k == 3 && i % 3 == 0 ? 0.0 : d(g));  // some use three points
      }
  }
  /// How much a unit push on input i is in pattern q.
  [[nodiscard]] double share(int i, int q) const {
    if (point.empty()) return pattern[at(i * kPatterns[0] + q)];
    double s = 0.0;
    for (int k = 0; k < 4; ++k)
      s += weight[at(4 * i + k)] * pattern[at(point[at(4 * i + k)] * kPatterns[0] + q)];
    return s;
  }
  int inputs;
  int points = 12;
  std::vector<int> run{0, 5, 12};
  std::vector<int> point;
  std::vector<double> weight, pattern;
};

/// Responses for all patterns, [sample][pattern], over the plan's whole length: noise that dies away. A layer
/// that takes fewer patterns hears nothing of the others, so there they are zero.
inline std::vector<double> response(const MicPlan& plan, unsigned seed) {
  std::mt19937_64 g(seed);
  std::normal_distribution<double> d;
  const int n = kPatterns[0];
  std::vector<double> h(at(plan.end()) * at(n));
  for (int a = plan.start(); a < plan.end(); ++a) {
    int most = 0;
    for (int j = 0; j < MicPlan::kLayers; ++j)
      if (a >= plan.layer(j).start && a < plan.layer(j).end())
        most = kPatterns[at(j)];  // the later of two that share it
    for (int q = 0; q < n; ++q) {
      const double x = d(g) * std::exp(-a / 5000.0);
      h[at(a) * at(n) + at(q)] = q < most ? x : 0.0;
    }
  }
  return h;
}

/// How much of sample a of the response layer j holds: 1 in its parts, 0 elsewhere, and where two layers
/// share a stretch half a cosine down in the one and up in the other.
inline double held(const MicPlan& plan, int j, int a) {
  const MicLayer& l = plan.layer(j);
  if (a < l.start || a >= l.end()) return 0.0;
  const auto down = [](int i, int n) { return 0.5 + 0.5 * std::cos(3.14159265358979323846 * (i + 0.5) / n); };
  if (l.meets && a >= l.end() - l.hop) return down(a - (l.end() - l.hop), l.hop);
  if (j > 0 && plan.layer(j - 1).meets && a < plan.layer(j - 1).end())
    return 1.0 - down(a - l.start, plan.layer(j - 1).hop);
  return 1.0;
}

/// The table of a response: each part's samples transformed, as many bins as the part has. It is the whole
/// response if the plan leaves none out.
inline std::vector<double> table(const MicPlan& plan, const std::vector<double>& h) {
  std::vector<double> t(plan.numbers());
  for (int j = 0; j < MicPlan::kLayers; ++j) {
    const MicLayer& l = plan.layer(j);
    HeapArena memory(RealFft<double>::required_bytes(l.size));
    RealFft<double> fft;
    REQUIRE(fft.init(memory, l.size) == Status::ok);
    std::vector<double> x(at(l.size) * kLanes), re(at(l.all_bins()) * kLanes), im(re), work(fft.work());
    for (int p = 0; p < l.parts; ++p) {
      for (int g = 0; g < l.groups; ++g) {
        std::fill(x.begin(), x.end(), 0.0);
        for (int i = 0; i < l.hop; ++i)
          for (int q = g * kLanes; q < std::min(kPatterns[0], (g + 1) * kLanes); ++q) {
            const int a = l.start + p * l.hop + i;
            x[at(i * kLanes + q % kLanes)] = held(plan, j, a) * h[at(a) * at(kPatterns[0]) + at(q)];
          }
        fft.forward(x.data(), re.data(), im.data(), work.data());
        for (int k = 0; k < l.bins[at(p)]; ++k)
          for (int i = 0; i < kLanes; ++i) {
            t[plan.at(j, p, k, g) + at(i)] = re[at(k * kLanes + i)];
            t[plan.at(j, p, k, g) + at(kLanes + i)] = im[at(k * kLanes + i)];
          }
      }
    }
  }
  return t;
}

/// Pushes of one sample each.
struct Pushes {
  struct Push {
    int input;
    std::int64_t when;
    double force;
  };
  /// `many` of them, anywhere in the first n samples.
  Pushes(const Bridges& b, std::int64_t n, int many, unsigned seed) : samples(n), inputs(b.inputs) {
    std::mt19937_64 g(seed);
    std::normal_distribution<double> d;
    for (int i = 0; i < many; ++i)
      all.push_back({static_cast<int>(g() % at(b.inputs)), static_cast<std::int64_t>(g() % at(n)), d(g)});
  }
  /// The forces of one sample.
  void at_sample(std::int64_t t, std::vector<double>& x) const {
    std::fill(x.begin(), x.end(), 0.0);
    for (const Push& p : all)
      if (p.when == t) x[at(p.input)] += p.force;
  }
  std::int64_t samples;
  int inputs;
  std::vector<Push> all;
};

/// The sound that one response makes of the pushes, `delay` samples later, by the direct sum: of the whole
/// response, or of what layer `only` holds.
inline std::vector<double> reference(const MicPlan& plan, const Bridges& b, const Pushes& pushes,
                                     const std::vector<double>& h, int delay, int only = -1) {
  std::vector<double> y(at(pushes.samples));
  const int n = kPatterns[0];
  // What layer `only` holds of each sample.
  std::vector<double> part(at(plan.end()), 1.0);
  if (only >= 0)
    for (int a = 0; a < plan.end(); ++a) part[at(a)] = held(plan, only, a);
  for (const Pushes::Push& p : pushes.all) {
    std::vector<double> share(at(n));
    for (int q = 0; q < n; ++q) share[at(q)] = p.force * b.share(p.input, q);
    for (int a = plan.start(); a < plan.end(); ++a) {
      const std::int64_t t = p.when + a + delay + GlidingDelay::kBehind;
      if (t >= pushes.samples) break;
      if (part[at(a)] == 0.0) continue;
      double s = 0.0;
      for (int q = 0; q < n; ++q) s += share[at(q)] * h[at(a) * at(n) + at(q)];
      y[at(t)] += part[at(a)] * s;
    }
  }
  return y;
}

/// A response of 0.31 s that no layer cuts in frequency.
inline MicPlan::Spec whole() {
  MicPlan::Spec s;
  s.sample_rate = 44100.0, s.patterns = kPatterns, s.seconds = 0.31, s.least_loss = 1e-9;
  return s;
}

/// The filters for `mics` microphones, with their plan and their memory.
struct Filters {
  Filters(const Bridges& b, int mics, int tables, double longest_unit_us = 5.0,
          const MicPlan::Spec& cut = whole())
      : plan_memory(MicPlan::required_bytes(cut)),
        spec(make(b, mics, tables, longest_unit_us, cut)),
        memory(MicFilters::required_bytes(spec)) {
    REQUIRE(filters.init(memory, spec) == Status::ok);
  }
  /// Whether every part of every layer has all bins.
  [[nodiscard]] bool is_whole() const {
    bool all = true;
    for (int j = 0; j < MicPlan::kLayers; ++j)
      for (const int bins : plan.layer(j).bins) all = all && bins == plan.layer(j).all_bins();
    return all;
  }
  MicFilters::Spec make(const Bridges& b, int mics, int tables, double longest_unit_us,
                        const MicPlan::Spec& cut) {
    REQUIRE(plan.init(plan_memory, cut) == Status::ok);
    MicFilters::Spec s;
    s.plan = &plan, s.inputs = b.inputs, s.points = b.points, s.point = b.point, s.point_weight = b.weight;
    s.pattern = b.pattern, s.run = b.run, s.mics = mics, s.tables = tables;
    s.most_delay = 100, s.most_block = kMostBlock, s.longest_unit_us = longest_unit_us;
    return s;
  }
  /// Hands over the table of response h, for a plan that is_whole().
  void use(const std::vector<double>& h, int mic, double delay, std::int64_t from) {
    REQUIRE(is_whole());
    use_table(table(plan, h), mic, delay, from);
  }
  /// Hands over a table.
  void use_table(const std::vector<double>& numbers, int mic, double delay, std::int64_t from) {
    const int t = filters.borrow();
    REQUIRE(t != MicFilters::kNone);
    std::copy(numbers.begin(), numbers.end(), filters.numbers(t));
    filters.hand_over(t, mic, delay, from);
  }
  /// The sound of the pushes, [microphone][sample], sample by sample, each round done at once. `before` is
  /// called ahead of every sample.
  std::vector<std::vector<double>> play(const Pushes& p,
                                        const std::function<void(std::int64_t)>& before = {}) {
    std::vector<std::vector<double>> y(at(filters.mics()), std::vector<double>(at(p.samples)));
    std::vector<double> x(at(p.inputs));
    for (std::int64_t t = 0; t < p.samples; ++t) {
      if (before) before(t);
      p.at_sample(t, x);
      filters.put(x.data());
      take(y, t, 1);
      if (filters.full()) begin(), filters.run();
    }
    return y;
  }
  /// The same as a host with threads would do it: blocks of random length are put in and then taken out, and
  /// a round is worked out only when its sound is needed or the next one has to begin. The units of each step
  /// come in a random order.
  std::vector<std::vector<double>> play_late(const Pushes& p, unsigned seed) {
    std::mt19937 g(seed);
    std::vector<std::vector<double>> y(at(filters.mics()), std::vector<double>(at(p.samples)));
    std::vector<double> x(at(p.inputs));
    bool open = false;
    const auto close = [&] {
      if (open) units(g);
      open = false;
    };
    for (std::int64_t t = 0; t < p.samples;) {
      const auto n = static_cast<int>(
          std::min<std::int64_t>(p.samples - t, 1 + static_cast<std::int64_t>(g() % kMostBlock)));
      for (int i = 0; i < n; ++i) {
        p.at_sample(t + i, x);
        filters.put(x.data());
        if (filters.full()) close(), begin(), open = true;
      }
      if (filters.needs_round(n)) close();
      take(y, t, n);
      t += n;
    }
    return y;
  }
  /// As far ahead as a host may go: the sound of every tick is taken before the first of its forces is put
  /// in. Each round is done at once.
  std::vector<std::vector<double>> play_ahead(const Pushes& p) {
    std::vector<std::vector<double>> y(at(filters.mics()), std::vector<double>(at(p.samples)));
    std::vector<double> x(at(p.inputs));
    for (std::int64_t t = 0; t < p.samples;) {
      const auto n = static_cast<int>(std::min<std::int64_t>(p.samples - t, filters.tick()));
      take(y, t, n);
      for (int i = 0; i < n; ++i) {
        p.at_sample(t + i, x);
        filters.put(x.data());
      }
      if (filters.full()) begin(), filters.run();
      t += n;
    }
    return y;
  }
  /// The next round. If `drifts` is set, microphone 2 gets another way in each, so that no two ticks have the
  /// same goal.
  void begin() {
    if (drifts) filters.set_offset(2, 8.0 + 8.0 * std::sin(++rounds));
    filters.begin();
  }
  /// What play() does, for a piano that goes in blocks: the forces come input by input, `block` samples at a
  /// time. block = 0: any number at a time, now and then as single samples, and a null for the blocks in
  /// which nobody pushes. For pushes that end with a tick.
  std::vector<std::vector<double>> play_blocks(const Pushes& p, int block, unsigned seed) {
    REQUIRE(p.samples % filters.tick() == 0);
    std::mt19937 g(seed);
    std::vector<std::vector<double>> y(at(filters.mics()), std::vector<double>(at(p.samples)));
    std::vector<double> x(at(p.inputs)), rows;
    int lacks = filters.tick();  // samples that the tick still lacks
    for (std::int64_t t = 0; t < p.samples;) {
      const int n = block > 0 ? block : 1 + static_cast<int>(g() % at(lacks));
      const bool single = block == 0 && g() % 3 == 0;
      rows.assign(at(p.inputs) * at(n), 0.0);
      for (int i = 0; i < n; ++i) {
        p.at_sample(t + i, x);
        if (single) filters.put(x.data());
        for (int k = 0; k < p.inputs; ++k) rows[at(k * n + i)] = x[at(k)];
      }
      const bool pushed = std::any_of(rows.begin(), rows.end(), [](double f) { return f != 0.0; });
      if (!single) filters.put(block > 0 || pushed ? rows.data() : nullptr, n);
      take(y, t, n);
      t += n, lacks -= n;
      if (lacks > 0) continue;
      REQUIRE(filters.full());
      begin(), filters.run();
      lacks = filters.tick();
    }
    return y;
  }
  /// The round's units, those of each step in a random order.
  void units(std::mt19937& g) {
    for (int step = 0, first = 0; step < MicFilters::groups(); ++step) {
      std::vector<int> order(at(filters.units_of(step)));
      std::iota(order.begin(), order.end(), first);
      std::shuffle(order.begin(), order.end(), g);
      for (const int p : order) filters.unit(p);
      first += filters.units_of(step);
    }
  }
  /// n samples of all microphones into y, at t.
  void take(std::vector<std::vector<double>>& y, std::int64_t t, int n) {
    std::array<double*, MicFilters::kMostMics> to{};
    for (std::size_t m = 0; m < y.size(); ++m) to[m] = &y[m][at(t)];
    filters.take(to.data(), n);
  }

  static constexpr int kMostBlock = 300;  ///< samples that play_late() puts in before it takes any, at most
  bool drifts = false;                    ///< see begin()
  int rounds = 0;                         ///< begun with it
  HeapArena plan_memory;
  MicPlan plan;
  MicFilters::Spec spec;
  HeapArena memory;
  MicFilters filters;
};

}  // namespace mic_fixture
