// -- Tests / LoudString: the stretch of a loud string, against its energy and against sums written out ------
// OBJECT:    junctions/loud_string.hpp by itself, on strings of the piano: V, the energy of the stretch; the
//            forces that follow from it; a block's pass.
// INVARIANT: V is held against an integral over the string's length that knows nothing of lags, mirrors and
//            chunks. The forces of the reference are differences of V, and its motion goes small step by
//            small step from the string's own numbers. So it shares nothing with the pass but V.
// ENFORCED:  by construction. V is a polynomial of the fourth degree in each coordinate, so a difference over
//            five points is its slope to rounding, whatever the points' distance.
// SEE:       loud_string.hpp (the overview); test_loud_key.cpp (such strings in the closed loop, and their
//            ledger); test_string_along.cpp (a string along itself).
//
// What could go wrong, and which case would show it:
//
//   a wrong lag, a wrong weight at the end of a sum, a       "its energy is that of its length"
//   partial that is not there and counts
//   a force that is no slope of the energy; a kick that      "a pass, with every sum written out"
//   the bridge does not feel; a move or an answer that
//   comes a sample late; the hammer's sign
//   something out of nothing                                 "a string at rest"
//   a string made of nonsense; an allocation                 "refusals, memory, and nothing allocates"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/junctions/loud_string.hpp"
#include "bdsm/resonators/pair_body.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/resonators/string_along.hpp"
#include "bdsm/rt/arena.hpp"

#include "loop_rig.hpp"
#include "rt_probe.hpp"

namespace {

using namespace looprig;
using bdsm::HeapArena;
using bdsm::kLoopAxes;
using bdsm::LoudString;
using bdsm::pair_place;
using bdsm::pair_speed;

constexpr double kPi = std::numbers::pi;
constexpr int kLead = LoudString::kLead;

// ===========================================================================================================
// A string with its stretch
// ===========================================================================================================

/// The first string of a note, with its partials along itself or without.
struct Made {
  explicit Made(int note, bool own_along = true) : string(note), rod(note, 1) {
    const bdsm::StringPhysics p = bdsm::StringKey<double>::polarized(
        blockrig::keys().keys[note - bdsm::PianoSpec::kLowestNote].key, 0, 0);
    const bdsm::StringAlong s = bdsm::string_along(p);
    const int n = string.string.bank().modes(), k = rod.string.bank().modes();
    strike.resize(at(n));
    for (int i = 0; i < n; ++i) strike[at(i)] = string.string.bank().weight(0, i);
    const std::size_t bytes = LoudString::required_bytes(n, own_along ? k : 0);
    arena = std::make_unique<HeapArena>(PairBody::required_bytes(n) + PairBody::required_bytes(k) + bytes);
    REQUIRE(across.init(*arena, n) == Status::ok);
    REQUIRE(across.build(string.string, string.string, string.steps, kT) == Status::ok);
    REQUIRE(along.init(*arena, k) == Status::ok);
    REQUIRE(along.build(rod.string, rod.string, 1, kT) == Status::ok);
    source = {.across = &across,
              .along = own_along ? &along : nullptr,
              .strike = strike,
              .stretch_n = s.hold_n - p.tension_n,
              .length_m = s.length_m};
    const std::size_t before = arena->used();
    REQUIRE(loud.init(*arena, n, own_along ? k : 0) == Status::ok);
    CHECK(arena->used() - before == bytes);
    REQUIRE(loud.build(source) == Status::ok);
  }
  /// tan x / x for partial n of a body, x half its turn in a small step.
  static double too_fast(const PairBody& body, int n) {
    const auto& b = body.source();
    const double x = std::atan(b.half * std::sqrt(body.stiffness(n) / b.mass[at(n)]));
    return std::tan(x) / x;
  }
  /// The slopes that a place of 1 m makes [1/m].
  [[nodiscard]] double slope(int n) const {
    return std::sqrt(too_fast(across, n)) * (n + 1) * kPi / source.length_m;
  }
  [[nodiscard]] double slope_along(int k) const {
    return too_fast(along, k) * (k + 1) * kPi / source.length_m;
  }
  KeyString string;
  Keys::Rod rod;
  std::vector<double> strike;
  std::unique_ptr<HeapArena> arena;
  PairBody across, along;
  LoudString::Source source;
  LoudString loud;
};

/// A motion with its own storage.
struct Moving {
  explicit Moving(const Made& s)
      : state(at(bdsm::pair_state_size(s.across.partials()))),
        along(at(bdsm::pair_state_size(s.along.partials()))) {}
  [[nodiscard]] LoudString::Motion motion() const {
    return {.state = state.data(),
            .place = place,
            .speed = speed,
            .along = along.data(),
            .along_place = along_place,
            .along_speed = along_speed};
  }
  std::vector<double> state, along;
  std::array<double, kD> place{}, speed{};
  double along_place = 0.0, along_speed = 0.0;
};

/// A string that swings with slopes of some percent, all partials at random, along itself as well: louder
/// than any hammer makes it.
Moving swinging(const Made& s, unsigned seed) {
  std::mt19937 rng(seed);
  std::normal_distribution<double> g;
  Moving x(s);
  for (int n = 0; n < s.across.partials(); ++n)
    for (int t = 0; t < kD; ++t) {
      const double q = 0.02 * g(rng) / (1.0 + 0.2 * n) / s.slope(n);
      const double turn = std::sqrt(s.across.stiffness(n) / s.across.source().mass[at(n)]);
      x.state[at(pair_place(n) + t)] = q;
      x.state[at(pair_speed(n) + t)] = 0.7 * g(rng) * q * turn;
    }
  for (int k = 0; k < s.along.partials(); ++k)
    for (int t = 0; t < kD; ++t) {
      x.along[at(pair_place(k))] = x.along[at(pair_place(k) + 1)] = 1e-4 * g(rng) / s.slope_along(k);
      x.along[at(pair_speed(k))] = x.along[at(pair_speed(k) + 1)] = 0.5 * g(rng);
    }
  x.place = {3e-4 * g(rng), 2e-4 * g(rng)}, x.speed = {0.1 * g(rng), 0.1 * g(rng)};
  x.along_place = 5e-5 * g(rng), x.along_speed = 0.02 * g(rng);
  return x;
}

/// The strings that are tried: the lowest, with most partials along; one with some; one with a single one;
/// one that has none below the limit, so that its stretch is even; and the lowest told to have none.
struct Which {
  int note;
  bool along;
};
constexpr std::array<Which, 7> kStrings{
    {{21, true}, {28, true}, {33, true}, {45, true}, {60, true}, {84, true}, {21, false}}};

// ===========================================================================================================
// Its energy
// ===========================================================================================================

// Claim: energy() is what the string's lengthening costs, as far as partials below the limits show it, and
// level() is the mean square of what it adds to the pull. Method: the slopes at 8,192 points of the string;
// by them the share by which each place is longer; its mean and its cosines, by the trapezoidal rule, which
// is exact for them; the overview's V from those.
TEST_CASE("loud string: its energy is that of its length", "[loud_string]") {
  for (const Which which : kStrings) {
    CAPTURE(which.note, which.along);
    const Made s(which.note, which.along);
    const Moving x = swinging(s, 5);
    const int partials = s.loud.partials(), along = s.loud.along();
    CHECK(partials > 0);
    CHECK((along > 0) == (which.along && which.note < 84));
    constexpr int kPoints = 8192;
    std::vector<double> longer(at(along + 1));
    for (int i = 0; i <= kPoints; ++i) {
      const double y = static_cast<double>(i) / kPoints, count = i % kPoints == 0 ? 0.5 : 1.0;
      std::array<double, kD> slope{};
      for (int t = 0; t < kD; ++t) {
        slope[at(t)] = x.place[at(t)] / s.source.length_m;
        for (int n = 0; n < partials; ++n)
          slope[at(t)] += s.slope(n) * x.state[at(pair_place(n) + t)] * std::cos((n + 1) * kPi * y);
      }
      longer[0] += count * 0.5 * (slope[0] * slope[0] + slope[1] * slope[1]) / kPoints;
      for (int k = 1; k <= along; ++k)
        longer[at(k)] += 2.0 * count * 0.5 * slope[0] * slope[0] * std::cos(k * kPi * y) / kPoints;
    }
    const double C = s.source.stretch_n, L = s.source.length_m;
    double V = longer[0] * (0.5 * longer[0] + x.along_place / L), level = longer[0] * longer[0];
    for (int k = 1; k <= along; ++k) {
      const double p = longer[at(k)];
      V += 0.5 * p * (0.5 * p + s.slope_along(k - 1) * x.along[at(pair_place(k - 1))]);
      level += 0.5 * p * p;
    }
    V *= C * L, level *= C * C;
    std::printf(
        "[loud string] note %d: %d partials across, %d along; V %.4g J, off by %.1e; level %.4g N^2\n",
        which.note, partials, along, V, s.loud.energy(x.motion()) / V - 1.0, level);
    CHECK(std::fabs(s.loud.energy(x.motion()) / V - 1.0) < 1e-11);
    CHECK(std::fabs(s.loud.level(x.motion()) / level - 1.0) < 1e-11);
  }
}

// ===========================================================================================================
// A pass
// ===========================================================================================================

/// What stands around a string in a block.
struct Around {
  explicit Around(const Made& s, unsigned seed, bool struck) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> g;
    for (std::vector<double>& line : moves) line.resize(kB);
    for (auto& row : answers)
      for (std::vector<double>& line : row) line.assign(at(kLead + kB), 0.0);
    // The bridge moves as fast as it does under a loud note, and gives way as a soundboard does, only faster.
    for (std::vector<double>& line : moves)
      for (double& d : line) d = 0.02 * g(rng);
    for (int i = 0; i < kLoopAxes; ++i)
      for (int j = 0; j < kLoopAxes; ++j)
        for (int l = 0; l < kB; ++l) answers[at(i)][at(j)][at(kLead + l)] = 1e-4 * g(rng) / (1.0 + l);
    if (!struck) return;
    felt.resize(kB);
    for (int m = 0; m < kB; ++m) felt[at(m)] = 400.0 * std::fmax(0.0, std::sin(0.13 * m));
    share = {-0.995, -0.1};
    (void)s;
  }
  [[nodiscard]] LoudString::Block block(std::array<std::vector<double>, kLoopAxes>& pulls) const {
    LoudString::Block b;
    for (std::size_t i = 0; i < pulls.size(); ++i) {
      b.moves[i] = moves[i].data(), b.pulls[i] = pulls[i].data();
      for (std::size_t j = 0; j < pulls.size(); ++j) b.answers[i][j] = answers[i][j].data() + kLead;
    }
    b.felt = felt.empty() ? nullptr : felt.data();
    b.share = share;
    return b;
  }
  std::array<std::vector<double>, kLoopAxes> moves;
  std::array<std::array<std::vector<double>, kLoopAxes>, kLoopAxes> answers;  ///< zeros first
  std::vector<double> felt;
  std::array<double, kD> share{};
};

/// The string through a block with everything written out.
class Slow {
 public:
  Slow(const Made& s, const Moving& from) : s_(s), x_(from), own_(s) {}

  std::array<std::vector<double>, kLoopAxes> pulls;

  void pass(const Around& a) {
    for (std::vector<double>& line : pulls) line.assign(kB, 0.0);
    Forces before = forces();
    std::array<double, kLoopAxes> handed{};
    double share = 0.5;  // of the kick at the block's start
    for (int m = 0; m < kB; ++m) {
      kick(before, share);
      share = 1.0;
      for (int t = 0; t < kD; ++t)
        go(s_.across, own_.state, x_.state, t, a.felt.empty() ? 0.0 : -a.felt[at(m)] * a.share[at(t)]);
      go(s_.along, own_.along, x_.along, 0, 0.0);
      for (int t = 0; t < kD; ++t) x_.place[at(t)] += kT * x_.speed[at(t)];
      x_.along_place += kT * x_.along_speed;
      // The momentum of the kicks' own motion at the end, with half of the next kick.
      const Forces now = forces();
      std::array<double, kLoopAxes> momentum{};
      for (int t = 0; t < kD; ++t)
        for (int n = 0; n < s_.across.partials(); ++n)
          momentum[at(t)] += s_.across.source().end[at(n)] *
                             (own_.state[at(pair_speed(n) + t)] +
                              0.5 * kT * now.across[at(t)][at(n)] / s_.across.source().mass[at(n)]);
      for (int k = 0; k < s_.along.partials(); ++k)
        momentum[2] +=
            s_.along.source().end[at(k)] *
            (own_.along[at(pair_speed(k))] + 0.5 * kT * now.along[at(k)] / s_.along.source().mass[at(k)]);
      for (std::size_t i = 0; i < pulls.size(); ++i) {
        pulls[i][at(m)] = (momentum[i] - handed[i]) / kT + 0.5 * (before.end[i] + now.end[i]);
        handed[i] = momentum[i];
      }
      before = now;
      // The end's moves in this sample, all that it has pulled so far in them.
      std::array<double, kLoopAxes> d{};
      for (std::size_t i = 0; i < d.size(); ++i) {
        d[i] = a.moves[i][at(m)];
        for (std::size_t j = 0; j < d.size(); ++j)
          for (int l = 0; l <= m; ++l) d[i] += a.answers[i][j][at(kLead + l)] * pulls[j][at(m - l)];
      }
      for (int t = 0; t < kD; ++t) {
        move(s_.across, x_.state, t, d[at(t)]);
        x_.place[at(t)] += 0.5 * kT * d[at(t)], x_.speed[at(t)] += d[at(t)];
      }
      move(s_.along, x_.along, 0, d[2]);
      x_.along_place += 0.5 * kT * d[2], x_.along_speed += d[2];
    }
    kick(before, 0.5);
  }
  /// What the kicks alone have made.
  [[nodiscard]] const Moving& own() const { return own_; }

 private:
  struct Forces {
    std::array<std::vector<double>, kD> across;
    std::vector<double> along;
    std::array<double, kLoopAxes> end{};  ///< what the end is pulled with
  };
  /// dV / dx, x at `place`, which a step h makes of the size of the string's own slopes.
  double slope_of_energy(double& place, double h) {
    const double here = place;
    const auto V = [&](double by) {
      place = here + by * h;
      return s_.loud.energy(x_.motion());
    };
    const double d = (V(-2.0) - 8.0 * V(-1.0) + 8.0 * V(1.0) - V(2.0)) / (12.0 * h);
    place = here;
    return d;
  }
  Forces forces() {
    Forces f;
    for (int t = 0; t < kD; ++t) {
      f.across[at(t)].assign(at(s_.across.partials()), 0.0);
      for (int n = 0; n < s_.loud.partials(); ++n)
        f.across[at(t)][at(n)] = -slope_of_energy(x_.state[at(pair_place(n) + t)], 5e-3 / s_.slope(n));
      f.end[at(t)] = slope_of_energy(x_.place[at(t)], 5e-3 * s_.source.length_m);
    }
    f.along.assign(at(s_.along.partials()), 0.0);
    for (int k = 0; k < s_.loud.along(); ++k)
      f.along[at(k)] = -slope_of_energy(x_.along[at(pair_place(k))], 1e-4 / s_.slope_along(k));
    f.end[2] = slope_of_energy(x_.along_place, 1e-4 * s_.source.length_m);
    return f;
  }
  void kick(const Forces& f, double share) {
    for (Moving* x : {&x_, &own_}) {
      for (int t = 0; t < kD; ++t)
        for (int n = 0; n < s_.across.partials(); ++n)
          x->state[at(pair_speed(n) + t)] +=
              share * kT * f.across[at(t)][at(n)] / s_.across.source().mass[at(n)];
      for (int k = 0; k < s_.along.partials(); ++k)
        x->along[at(pair_speed(k))] += share * kT * f.along[at(k)] / s_.along.source().mass[at(k)];
    }
  }
  /// Partial n through a sample from a place and a speed, small step by small step.
  static void through(const PairBody& body, int n, double& q, double& v, double push) {
    const auto& b = body.source();
    for (int j = 0; j < b.steps; ++j) {
      const double next = v - b.c_q[at(n)] * (q + b.half * v) - b.delta[at(n)] * v + b.y0[at(n)] * push;
      q += b.half * (v + next);
      v = next;
    }
  }
  /// Both motions through a sample; push: the hammer's force on the whole one.
  void go(const PairBody& body, std::vector<double>& own, std::vector<double>& all, int t, double push) {
    const bool across = &body == &s_.across;
    for (int n = 0; n < body.partials(); ++n) {
      through(body, n, own[at(pair_place(n) + t)], own[at(pair_speed(n) + t)], 0.0);
      through(body, n, all[at(pair_place(n) + t)], all[at(pair_speed(n) + t)],
              across ? push * s_.strike[at(n)] : 0.0);
    }
  }
  /// The end moved by d in the sample that is over: half before the partials' motion in it and half after.
  static void move(const PairBody& body, std::vector<double>& all, int t, double d) {
    for (int n = 0; n < body.partials(); ++n) {
      double q = 0.0, v = -0.5 * body.share(n) * d;
      through(body, n, q, v, 0.0);
      all[at(pair_place(n) + t)] += q;
      all[at(pair_speed(n) + t)] += v - 0.5 * body.share(n) * d;
    }
  }

  const Made& s_;
  Moving x_, own_;
};

/// The largest of all differences over the largest number.
double apart(std::span<const double> a, std::span<const double> b) {
  double off = 0.0, most = 0.0;
  for (std::size_t i = 0; i < a.size(); ++i)
    off = std::fmax(off, std::fabs(a[i] - b[i])), most = std::fmax(most, std::fabs(b[i]));
  return most > 0.0 ? off / most : off;
}

// Claim: a pass is the string with a kick at every sample's edge, the slope of its energy there, and the
// exact motion between: what it pulls and what the kicks have made are those of the reference, with a hammer
// and without, whatever the bridge does. Method: Slow, above.
TEST_CASE("loud string: a pass, with every sum written out", "[loud_string]") {
  const bool struck = GENERATE(false, true);
  for (const Which which : kStrings) {
    CAPTURE(which.note, which.along, struck);
    Made s(which.note, which.along);
    const Moving from = swinging(s, 6);
    const Around around(s, 7, struck);
    Slow slow(s, from);
    slow.pass(around);
    std::array<std::vector<double>, kLoopAxes> pulls;
    for (std::vector<double>& line : pulls) line.resize(kB);
    s.loud.pass(from.motion(), around.block(pulls));
    Moving own(s);
    s.loud.give(own.state.data());
    s.loud.give_along(own.along.data());
    std::array<double, kLoopAxes> off{};
    for (std::size_t i = 0; i < off.size(); ++i) off[i] = apart(pulls[i], slow.pulls[i]);
    const double state = apart(own.state, slow.own().state);
    std::vector<double> along(own.along.size());
    for (int k = 0; k < s.along.partials(); ++k)
      for (int t = 0; t < kD; ++t) {
        along[at(pair_place(k) + t)] = slow.own().along[at(pair_place(k))];
        along[at(pair_speed(k) + t)] = slow.own().along[at(pair_speed(k))];
      }
    const double state_along = apart(own.along, along);
    std::printf(
        "[loud string] note %d%s%s: pulls %.0f N at the most, off by %.1e, %.1e, %.1e; motion %.1e, %.1e\n",
        which.note, which.along ? "" : ", none along", struck ? ", struck" : "",
        std::fabs(*std::max_element(pulls[0].begin(), pulls[0].end(),
                                    [](double a, double b) { return std::fabs(a) < std::fabs(b); })),
        off[0], off[1], off[2], state, state_along);
    for (const double x : off) CHECK(x < 1e-9);
    CHECK(state < 1e-9);
    CHECK(state_along < 1e-9);
    CHECK(std::fabs(s.loud.level() / s.loud.level(from.motion()) - 1.0) < 1e-14);
  }
}

// Claim: without a swing there is no stretch, whatever the string does along itself; and asked again, a pass
// says the same: it remembers nothing.
TEST_CASE("loud string: a string at rest", "[loud_string]") {
  Made s(28);
  Moving x = swinging(s, 8);
  const Around around(s, 9, false);
  std::array<std::vector<double>, kLoopAxes> once, again;
  for (std::size_t i = 0; i < once.size(); ++i) once[i].resize(kB), again[i].resize(kB);
  s.loud.pass(x.motion(), around.block(once));
  std::vector<double> first(x.state.size()), second(x.state.size());
  s.loud.give(first.data());

  // Straight, but moving along itself.
  Moving straight(s);
  straight.along = x.along, straight.along_place = x.along_place, straight.along_speed = x.along_speed;
  CHECK(s.loud.energy(straight.motion()) == 0.0);
  CHECK(s.loud.level(straight.motion()) == 0.0);
  Around still(s, 9, false);
  for (std::vector<double>& line : still.moves) std::fill(line.begin(), line.end(), 0.0);
  std::array<std::vector<double>, kLoopAxes> none;
  for (std::vector<double>& line : none) line.assign(kB, 1.0);
  s.loud.pass(straight.motion(), still.block(none));
  for (const std::vector<double>& line : none)
    CHECK(std::all_of(line.begin(), line.end(), [](double p) { return p == 0.0; }));

  s.loud.pass(x.motion(), around.block(again));
  s.loud.give(second.data());
  CHECK((once == again && first == second));
}

// Claim: what is no string is refused, required_bytes() is exact, and the audio path allocates nothing.
TEST_CASE("loud string: refusals, memory, and nothing allocates", "[loud_string][rt]") {
  LoudString none;
  CHECK((none.partials() == 0 && none.along() == 0));
  Made s(28);
  CHECK(none.build(s.source) == Status::invalid_argument);
  CHECK(LoudString::required_bytes(0, 3) == 0);
  CHECK(LoudString::required_bytes(10, -1) == 0);
  const int n = s.across.partials(), k = s.along.partials();
  HeapArena little(LoudString::required_bytes(n, k) - 64), enough(LoudString::required_bytes(n, k));
  CHECK(none.init(little, 0, k) == Status::invalid_argument);
  CHECK(little.used() == 0);
  CHECK(none.init(little, n, k) == Status::out_of_memory);
  REQUIRE(none.init(enough, n, k) == Status::ok);
  const auto refused = [&](auto&& change) {
    LoudString::Source bad = s.source;
    change(bad);
    CHECK(none.build(bad) == Status::invalid_argument);
    CHECK(none.partials() == 0);
  };
  const PairBody empty;
  refused([](LoudString::Source& x) { x.across = nullptr; });
  refused([&](LoudString::Source& x) { x.across = &empty; });
  refused([](LoudString::Source& x) { x.along = nullptr; });
  refused([&](LoudString::Source& x) { x.along = x.across; });
  refused([](LoudString::Source& x) { x.strike = x.strike.first(3); });
  refused([](LoudString::Source& x) { x.stretch_n = 0.0; });
  refused([](LoudString::Source& x) { x.length_m = -1.0; });
  refused([](LoudString::Source& x) { x.length_m = std::nan(""); });
  REQUIRE(none.build(s.source) == Status::ok);
  CHECK(none.partials() == s.loud.partials());

  const Moving x = swinging(s, 10);
  const Around around(s, 11, true);
  std::array<std::vector<double>, kLoopAxes> pulls;
  for (std::vector<double>& line : pulls) line.resize(kB);
  const LoudString::Block block = around.block(pulls);
  std::vector<double> state = x.state, along = x.along;
  double sum = 0.0;
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  none.pass(x.motion(), block);
  none.give(state.data());
  none.give_along(along.data());
  sum = none.level() + none.level(x.motion()) + none.energy(x.motion());
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
  CHECK(std::isfinite(sum));
}

}  // namespace
