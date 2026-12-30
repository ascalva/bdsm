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
//   comes a sample late, or a stretch that does not see
//   the end's last move; the hammer's sign; a kick under
//   the felt, or none when it has let go; a pull that
//   jumps where a string comes from its mean or goes there
//   energy out of nothing, by a stretch that is counted      "an end that gives way"
//   at the wrong moment
//   a partial that no kick can hold                          "which partials take part"
//   numbers without end, or none at all, on the bridge       "a pass that runs away"
//   something out of nothing                                 "a string at rest"
//   a mean that is not that of the pull; a pitch that is     "without a pass"
//   not a pass's; a turn that brings energy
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
#include <tuple>
#include <utility>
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

/// Numbers at random from the bell curve, after Box and Muller, the same with every library: the standard
/// says to the bit what mt19937 gives, but not what std::normal_distribution makes of it.
class Bell {
 public:
  explicit Bell(unsigned seed) : rng_(seed) {}
  double operator()() {
    const double far = std::sqrt(-2.0 * std::log(even()));
    return far * std::cos(2.0 * kPi * even());
  }

 private:
  /// Between 0 and 1, and neither of them.
  double even() { return (static_cast<double>(rng_()) + 0.5) / 4294967296.0; }
  std::mt19937 rng_;
};

/// A string that swings with slopes of a hundredth, all partials at random, along itself as well. Its stretch
/// pulls with 12 to 183 N, more than after a blow at velocity 127 (9 to 53 N), and with less than half of
/// what makes a pass count as run away.
Moving swinging(const Made& s, unsigned seed) {
  Bell g(seed);
  Moving x(s);
  for (int n = 0; n < s.across.partials(); ++n)
    for (int t = 0; t < kD; ++t) {
      const double q = 0.01 * g() / (1.0 + 0.2 * n) / s.slope(n);
      const double turn = std::sqrt(s.across.stiffness(n) / s.across.source().mass[at(n)]);
      x.state[at(pair_place(n) + t)] = q;
      x.state[at(pair_speed(n) + t)] = 0.7 * g() * q * turn;
    }
  for (int k = 0; k < s.along.partials(); ++k)
    for (int t = 0; t < kD; ++t) {
      x.along[at(pair_place(k))] = x.along[at(pair_place(k) + 1)] = 1e-4 * g() / s.slope_along(k);
      x.along[at(pair_speed(k))] = x.along[at(pair_speed(k) + 1)] = 0.5 * g();
    }
  x.place = {3e-4 * g(), 2e-4 * g()}, x.speed = {0.1 * g(), 0.1 * g()};
  x.along_place = 5e-5 * g(), x.along_speed = 0.02 * g();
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

/// How the felt pushes in a block: as sin(turn (m - from)) wherever that is above 0. Without a turn there is
/// no hammer.
struct Felt {
  double from = 0.0, turn = 0.0;
};
/// And with how much at the most, so that a string lives through it [N].
double hardest(int note) { return note < 60 ? 200.0 : 20.0; }
/// No hammer; a push that is over within the block; one that begins in it; the end of one; one all along.
constexpr std::array<Felt, 5> kFelts{{{}, {0.0, 0.13}, {12.0, 0.13}, {-12.0, 0.13}, {-2.0, 0.09}}};

/// What stands around a string in a block.
struct Around {
  explicit Around(unsigned seed, const Felt& push = {}, double most_n = 0.0) {
    Bell g(seed);
    for (std::vector<double>& line : moves) line.resize(kB);
    for (auto& row : answers)
      for (std::vector<double>& line : row) line.assign(at(kLead + kB), 0.0);
    // The bridge moves as fast as it does under a loud note, and gives way as a soundboard does, only faster.
    for (std::vector<double>& line : moves)
      for (double& d : line) d = 0.02 * g();
    for (int i = 0; i < kLoopAxes; ++i)
      for (int j = 0; j < kLoopAxes; ++j)
        for (int l = 0; l < kB; ++l) answers[at(i)][at(j)][at(kLead + l)] = 1e-4 * g() / (1.0 + l);
    if (push.turn == 0.0) return;
    felt.resize(kB);
    for (int m = 0; m < kB; ++m) felt[at(m)] = most_n * std::fmax(0.0, std::sin(push.turn * (m - push.from)));
    share = {-0.995, -0.1};
  }
  [[nodiscard]] LoudString::Block block(std::array<std::vector<double>, kLoopAxes>& pulls) const {
    LoudString::Block b;
    for (std::size_t i = 0; i < pulls.size(); ++i) {
      b.moves[i] = moves[i].data(), b.pulls[i] = pulls[i].data();
      for (std::size_t j = 0; j < pulls.size(); ++j) b.answers[i][j] = answers[i][j].data() + kLead;
    }
    b.felt = felt.empty() ? nullptr : felt.data();
    b.share = share;
    b.kept = kept;
    b.starts = starts, b.ends = ends, b.mean = mean;
    return b;
  }
  std::array<std::vector<double>, kLoopAxes> moves;
  std::array<std::array<std::vector<double>, kLoopAxes>, kLoopAxes> answers;  ///< zeros first
  std::vector<double> felt;
  std::array<double, kD> share{};
  double kept = 0.0, starts = 1.0, ends = 1.0, mean = 0.0;
};

/// Partial n of a body through a sample from a place and a speed, small step by small step.
void through(const PairBody& body, int n, double& q, double& v, double push) {
  const auto& b = body.source();
  for (int j = 0; j < b.steps; ++j) {
    const double next = v - b.c_q[at(n)] * (q + b.half * v) - b.delta[at(n)] * v + b.y0[at(n)] * push;
    q += b.half * (v + next);
    v = next;
  }
}

/// The string through a block with everything written out.
class Slow {
 public:
  Slow(const Made& s, const Moving& from) : s_(s), x_(from), own_(s) {}

  std::array<std::vector<double>, kLoopAxes> pulls;
  double kept = 0.0;  ///< what the stretch has held at the last kick, or the most since

  void pass(const Around& a) {
    for (std::vector<double>& line : pulls) line.assign(kB, 0.0);
    // Of every kick one half belongs to the sample before it and one to the sample after. If the stretch is
    // even, a sample in which the felt pushes has neither.
    const auto half = [&](int m) {
      const bool waits = s_.loud.along() == 0 && !a.felt.empty() && m >= 0 && a.felt[at(m)] != 0.0;
      return m < 0 || waits ? 0.0 : 0.5;
    };
    kept = a.kept;
    // How much of the stretch there is where sample m begins.
    const auto part = [&](int m) {
      const double x = static_cast<double>(m) / kB;
      return a.starts + (a.ends - a.starts) * (3.0 * x * x - 2.0 * x * x * x);
    };
    Forces before = forces(part(0));
    std::array<double, kLoopAxes> handed{};
    for (int m = 0; m < kB; ++m) {
      kick(before, half(m - 1) + half(m));
      for (int t = 0; t < kD; ++t)
        go(s_.across, own_.state, x_.state, t, a.felt.empty() ? 0.0 : -a.felt[at(m)] * a.share[at(t)]);
      go(s_.along, own_.along, x_.along, 0, 0.0);
      for (int t = 0; t < kD; ++t) x_.place[at(t)] += kT * x_.speed[at(t)];
      x_.along_place += kT * x_.along_speed;
      // What the string pulls in direction i in this sample: the momentum of the kicks' own motion at the
      // end, with half of the next kick, and the pull on the end itself. By the forces at the sample's end;
      // nullptr: all but what these add. Returns the momentum.
      const auto pull = [&](int i, const Forces* now) {
        const PairBody& body = i < kD ? s_.across : s_.along;
        const std::vector<double>& own = i < kD ? own_.state : own_.along;
        double momentum = 0.0;
        for (int n = 0; n < body.partials(); ++n) {
          const double f = now == nullptr ? 0.0 : (i < kD ? now->across[at(i)] : now->along)[at(n)];
          momentum += body.source().end[at(n)] *
                      (own[at(pair_speed(n) + i % kD)] + half(m) * kT * f / body.source().mass[at(n)]);
        }
        const double end = before.end[at(i)] + (now == nullptr ? 0.0 : now->end[at(i)]);
        pulls[at(i)][at(m)] = (momentum - handed[at(i)]) / kT + 0.5 * end;
        // What there is not of the stretch the mean pulls, along itself.
        if (i == 2) pulls[2][at(m)] += a.mean * (1.0 - 0.5 * (part(m) + part(m + 1)));
        return momentum;
      };
      // How its end moves in this sample by all that it has pulled so far.
      const auto moved = [&](int i) {
        double d = a.moves[at(i)][at(m)];
        for (std::size_t j = 0; j < pulls.size(); ++j)
          for (int l = 0; l <= m; ++l) d += a.answers[at(i)][j][at(kLead + l)] * pulls[j][at(m - l)];
        return d;
      };
      // The forces along itself hang on the shape across alone. So they are known first, and with them how
      // the end moves along itself, but for what the forces across at the sample's end add to that.
      const Forces along = forces(part(m + 1));
      for (int i = 0; i < kLoopAxes; ++i) pull(i, i < kD ? nullptr : &along);
      const double first = moved(2);
      take(2, first);
      const Forces now = forces(part(m + 1));
      const double holds = part(m + 1) * s_.loud.energy(x_.motion());
      kept = half(m) > 0.0 ? holds : std::fmax(kept, holds);
      for (int i = 0; i < kLoopAxes; ++i) handed[at(i)] = pull(i, &now);
      for (int i = 0; i < kLoopAxes; ++i) take(i, moved(i) - (i == 2 ? first : 0.0));
      before = now;
    }
    kick(before, half(kB - 1));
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
  /// The forces of so much of the stretch.
  Forces forces(double part) {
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
    for (std::vector<double>* line : {&f.across[0], &f.across[1], &f.along})
      for (double& x : *line) x *= part;
    for (double& x : f.end) x *= part;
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
  /// Both motions through a sample; push: the hammer's force on the whole one.
  void go(const PairBody& body, std::vector<double>& own, std::vector<double>& all, int t, double push) {
    const bool across = &body == &s_.across;
    for (int n = 0; n < body.partials(); ++n) {
      through(body, n, own[at(pair_place(n) + t)], own[at(pair_speed(n) + t)], 0.0);
      through(body, n, all[at(pair_place(n) + t)], all[at(pair_speed(n) + t)],
              across ? push * s_.strike[at(n)] : 0.0);
    }
  }
  /// The end, and the partials with it, moved in direction i by d in the sample that is over.
  void take(int i, double d) {
    if (i < kD) {
      move(s_.across, x_.state, i, d);
      x_.place[at(i)] += 0.5 * kT * d, x_.speed[at(i)] += d;
    } else {
      move(s_.along, x_.along, 0, d);
      x_.along_place += 0.5 * kT * d, x_.along_speed += d;
    }
  }
  /// The partials, when the end has moved by d in a sample: half before their motion in it and half after.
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
// and without, whatever the bridge does. If its stretch is even, a sample in which the felt pushes has no
// kicks; and if the block ends in one, kept() is what the reference says. Where the string comes from its
// mean or goes over to it, only a part of the stretch is there, and the mean pulls for the rest. Method:
// Slow, above; a felt that pushes all along comes with a stretch in the books that is more than all others.
// Slow has no limit to its pulls, a pass has one; so they have to be well below it, or there is nothing to
// compare.
TEST_CASE("loud string: a pass, with every sum written out", "[loud_string]") {
  // Which felt, and how much of the stretch there is at the start and at the end.
  const auto [push, starts, ends] = GENERATE(table<int, double, double>({{0, 1.0, 1.0},
                                                                         {1, 1.0, 1.0},
                                                                         {2, 1.0, 1.0},
                                                                         {3, 1.0, 1.0},
                                                                         {4, 1.0, 1.0},
                                                                         {0, 0.0, 1.0},
                                                                         {0, 1.0, 0.0},
                                                                         {2, 0.0, 1.0}}));
  for (const Which which : kStrings) {
    CAPTURE(which.note, which.along, push, starts, ends);
    Made s(which.note, which.along);
    const Moving from = swinging(s, 6);
    Around around(7, kFelts[at(push)], hardest(which.note));
    around.kept = push == 4 ? 100.0 : 0.0;
    around.starts = starts, around.ends = ends, around.mean = 37.0;
    Slow slow(s, from);
    slow.pass(around);
    double most = 0.0;
    for (const std::vector<double>& line : slow.pulls)
      for (const double pull : line) most = std::fmax(most, std::fabs(pull));
    REQUIRE(most < 0.8 * LoudString::kMostStretch * s.source.stretch_n);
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
        which.note, which.along ? "" : ", none along", push > 0 ? ", struck" : "", most, off[0], off[1],
        off[2], state, state_along);
    for (const double x : off) CHECK(x < 1e-9);
    CHECK(state < 1e-9);
    CHECK(state_along < 1e-9);
    CHECK(std::fabs(s.loud.level() / s.loud.level(from.motion()) - 1.0) < 1e-14);
    REQUIRE(s.loud.waiting() == (s.loud.along() == 0 && (push == 2 || push == 4)));
    if (s.loud.waiting()) CHECK(std::fabs(s.loud.kept() / slow.kept - 1.0) < 1e-9);
  }
}

/// The end of a string along itself: a mass on a spring, by the trapezoidal rule, which neither gives it
/// energy nor takes any.
struct LightEnd {
  /// Through a sample in which the string pulls with so much [N]. The change of its speed [m/s].
  double step(double pull) {
    const double d = -kT / mass_kg * (spring * (place + 0.5 * kT * speed) + pull) /
                     (1.0 + 0.25 * kT * kT * spring / mass_kg);
    place += kT * (speed + 0.5 * d), speed += d;
    return d;
  }
  [[nodiscard]] double energy() const { return 0.5 * mass_kg * speed * speed + 0.5 * spring * place * place; }
  double mass_kg, spring;           ///< [N/m]
  double place = 0.0, speed = 0.0;  ///< [m], [m/s]
};

// Claim: a string whose end gives way along itself, as easily as a bridge can and far more easily, never
// holds more than it held at the beginning, end and stretch included, and it loses no more than a tenth
// above what the same string loses without a stretch. Method: strings of the top, one by itself, whose
// stretch is even; its first partial and its fourth ring in both directions, so that the pull inside it rises
// by a fiftieth or a twentieth of its tension; the end is a mass of 0.3 to 10 g on a spring as stiff as the
// string is along itself. 200 blocks, the end's answers and its moves without the stretch worked out by the
// end's own law. With kicks that see the end where it would be without its move in the very sample, the
// energy grew in 15 of these 32 cases, up to 115-fold.
TEST_CASE("loud string: an end that gives way", "[loud_string]") {
  double most = 0.0, least = 1.0;
  for (const int note : {84, 90, 96, 102})
    for (const double grams : {0.3, 1.0, 3.0, 10.0})
      for (const double share : {0.02, 0.05}) {
        CAPTURE(note, grams, share);
        Made s(note, false);
        const double tension = bdsm::StringKey<double>::polarized(
                                   blockrig::keys().keys[note - bdsm::PianoSpec::kLowestNote].key, 0, 0)
                                   .tension_n;
        LightEnd end{1e-3 * grams, s.source.stretch_n / s.source.length_m};
        Moving x(s), calm(s);
        // Slopes that make C p_0 of the first partial, up and down, `share` of the tension.
        const double a = std::sqrt(4.0 * share * tension / s.source.stretch_n);
        for (const auto& [n, t, of_it, phase] : {std::tuple{0, 0, 1.0, 0.3}, std::tuple{0, 1, 0.7, 1.1},
                                                 std::tuple{3, 0, 0.3, 0.7}, std::tuple{3, 1, 0.1, 2.0}}) {
          if (n >= s.across.partials()) continue;
          const double q = of_it * a / s.slope(n);
          x.state[at(pair_place(n) + t)] = q * std::cos(phase);
          x.state[at(pair_speed(n) + t)] =
              q * std::sqrt(s.across.stiffness(n) / s.across.source().mass[at(n)]) * std::sin(phase);
        }
        calm.state = x.state;
        const auto across = [&](const Moving& of) {
          return s.across.energy(of.state.data(), 0, 0.0, 0.0) +
                 s.across.energy(of.state.data(), 1, 0.0, 0.0);
        };
        const auto held = [&] {
          x.along_place = end.place, x.along_speed = end.speed;
          return across(x) + end.energy() + s.loud.energy(x.motion());
        };
        const auto rings = [&](Moving& of) {
          for (int t = 0; t < kD; ++t) {
            s.across.begin_walk(of.state.data(), t);
            for (int m = 0; m < kB; ++m) {
              double place = 0.0, speed = 0.0;
              (void)s.across.walk(0.0, 0.0, place, speed);
            }
            for (int n = 0; n < s.across.partials(); ++n) {
              of.state[at(pair_place(n) + t)] = s.across.walk_position(n);
              of.state[at(pair_speed(n) + t)] = s.across.walk_velocity(n);
            }
          }
        };
        const std::vector<double> none(kB, 0.0);
        std::vector<double> answer(at(kLead + kB), 0.0), moves(kB);
        std::array<std::vector<double>, kLoopAxes> pulls;
        for (std::vector<double>& line : pulls) line.resize(kB);
        LoudString::Block block{.moves = {none.data(), none.data(), moves.data()}};
        block.answers[2][2] = answer.data() + kLead;
        for (std::size_t i = 0; i < pulls.size(); ++i) block.pulls[i] = pulls[i].data();
        LightEnd once{end.mass_kg, end.spring};
        for (int l = 0; l < kB; ++l) answer[at(kLead + l)] = once.step(l == 0 ? 1.0 : 0.0);

        const double began = held(), began_calm = across(calm);
        double above = 0.0;
        for (int k = 0; k < 200; ++k) {
          LightEnd free = end;
          for (double& d : moves) d = free.step(0.0);
          s.loud.pass(x.motion(), block);
          rings(x), rings(calm);
          s.loud.give(x.state.data());
          for (const double pull : pulls[2]) end.step(pull);
          above = std::fmax(above, held() / began);
        }
        const double left = held() / began, left_calm = across(calm) / began_calm;
        CHECK(above <= 1.0);
        CHECK(left > 0.9 * left_calm);
        most = std::fmax(most, above), least = std::fmin(least, left / left_calm);
      }
  std::printf(
      "[loud string] on an end that gives way: at the most %.4f of what it held at the beginning, at "
      "the end %.3f of what is left without a stretch\n",
      most, least);
}

// Claim: every partial across below 4.5 kHz takes part, and above that those which fill a row of eight
// places, whose first is the end; but none from a quarter of the sample rate on. Likewise along: 8 kHz, and
// rows of four. Method: the pitches of all strings' partials, by their stiffness and mass.
TEST_CASE("loud string: which partials take part", "[loud_string]") {
  int cut = 0, some_along = 0;
  for (int note = bdsm::PianoSpec::kLowestNote; note <= 108; ++note) {
    CAPTURE(note);
    const Made s(note);
    const auto look = [&](const PairBody& body, int count, double top_hz, int row) {
      const auto hz = [&](int n) {
        const auto& b = body.source();
        return std::atan(b.half * std::sqrt(body.stiffness(n) / b.mass[at(n)])) * b.steps / (kPi * kT);
      };
      REQUIRE(count > 0);
      CHECK(hz(count - 1) < 0.25 / kT);
      CHECK(hz(count / row * row - (count >= row ? 1 : 0)) < top_hz);  // the first of the last row
      if (count == body.partials()) return;
      const bool full = (count + 1) % row == 0, too_high = hz(count) >= 0.25 / kT;
      CHECK(hz(count) >= top_hz);
      CHECK((full || too_high));
      cut += !full;
    };
    look(s.across, s.loud.partials(), 4500.0, 8);
    if (s.loud.along() > 0) look(s.along, s.loud.along(), 8000.0, 4), ++some_along;
  }
  std::printf("[loud string] %d rows end at a quarter of the sample rate; %d strings with partials along\n",
              cut, some_along);
  CHECK((cut > 10 && some_along > 20));
}

// Claim: a pass that runs away has found nothing, whatever has made it do so: a swing that no string would
// live through, or a move that is no number. The next one knows nothing of that. Method: strings that swing
// harder than any hammer makes them, whose pulls are still far below the limit; the same with 300 times the
// swing; and with one move spoiled.
TEST_CASE("loud string: a pass that runs away", "[loud_string]") {
  for (const Which which : kStrings) {
    CAPTURE(which.note, which.along);
    Made s(which.note, which.along);
    const Moving good = swinging(s, 12);
    Moving wild = good;
    for (double& x : wild.state) x *= 300.0;
    const Around around(13, kFelts[2], hardest(which.note));
    Around spoiled = around;
    spoiled.moves[1][9] = std::nan("");
    std::array<std::vector<double>, kLoopAxes> once, again, none;
    for (std::size_t i = 0; i < once.size(); ++i) once[i].resize(kB), again[i].resize(kB), none[i].resize(kB);
    Moving first(s), second(s);
    s.loud.pass(good.motion(), around.block(once));
    s.loud.give(first.state.data()), s.loud.give_along(first.along.data());
    double most = 0.0;
    for (const std::vector<double>& line : once)
      for (const double pull : line) most = std::fmax(most, std::fabs(pull));
    CHECK((most > 0.0 && most < 0.8 * LoudString::kMostStretch * s.source.stretch_n));

    for (const bool hard : {true, false}) {
      for (std::vector<double>& line : none) line.assign(kB, 1.0);
      s.loud.pass(hard ? wild.motion() : good.motion(), (hard ? around : spoiled).block(none));
      Moving made(s);
      s.loud.give(made.state.data()), s.loud.give_along(made.along.data());
      const auto nothing = [](const std::vector<double>& line) {
        return std::all_of(line.begin(), line.end(), [](double x) { return x == 0.0; });
      };
      CHECK((nothing(none[0]) && nothing(none[1]) && nothing(none[2])));
      CHECK((nothing(made.state) && nothing(made.along)));
      CHECK(!s.loud.waiting());
    }

    s.loud.pass(good.motion(), around.block(again));
    s.loud.give(second.state.data()), s.loud.give_along(second.along.data());
    CHECK((once == again && first.state == second.state && first.along == second.along));
  }
}

// Claim: without a swing there is no stretch, whatever the string does along itself; and asked again, a pass
// says the same: it remembers nothing.
TEST_CASE("loud string: a string at rest", "[loud_string]") {
  Made s(28);
  Moving x = swinging(s, 8);
  const Around around(9);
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
  Around still(9);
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

// ===========================================================================================================
// Without a pass
// ===========================================================================================================

/// The energy of the difference of two motions of a string's partials across over that of the second, and
/// the root of it.
double motions_apart(const PairBody& body, const std::vector<double>& a, const std::vector<double>& b) {
  double off = 0.0, all = 0.0;
  for (int n = 0; n < body.partials(); ++n)
    for (int t = 0; t < kD; ++t)
      for (const auto& [j, by] : {std::pair{pair_place(n) + t, body.stiffness(n)},
                                  std::pair{pair_speed(n) + t, body.source().mass[at(n)]}}) {
        off += by * (a[at(j)] - b[at(j)]) * (a[at(j)] - b[at(j)]);
        all += by * b[at(j)] * b[at(j)];
      }
  return std::sqrt(off / all);
}

// Claim: a string that goes by passes pulls along itself with mean(), in the mean; and glide() takes the
// partials to where the passes take them, but for a tenth of the way that these make them get ahead.
// Method: strings whose stretch is even, in a third of a second, the end held still: by passes; by glide(),
// the mean worked out anew in one block of eight; and as if there were no stretch.
TEST_CASE("loud string: without a pass", "[loud_string]") {
  constexpr int kBlocks = 500;
  for (const int note : {52, 60, 72, 84}) {
    CAPTURE(note);
    Made s(note, false);
    Moving passes = swinging(s, 12);
    for (double& x : passes.state) x *= 0.1;
    passes.place = passes.speed = {};
    passes.along_place = passes.along_speed = 0.0;
    std::vector<double> glides = passes.state, calm = passes.state;
    std::array<std::vector<double>, kLoopAxes> pulls;
    for (std::vector<double>& line : pulls) line.resize(kB);
    Around still(1);
    for (std::vector<double>& line : still.moves) std::fill(line.begin(), line.end(), 0.0);
    for (auto& row : still.answers)
      for (std::vector<double>& line : row) std::fill(line.begin(), line.end(), 0.0);
    const std::array<double, kD> nowhere{};
    double pulled = 0.0, meant = 0.0, mean = s.loud.mean(glides.data(), nowhere);
    const double first = mean;
    for (int k = 0; k < kBlocks; ++k) {
      s.loud.pass(passes.motion(), still.block(pulls));
      for (const double x : pulls[2]) pulled += x / (kB * kBlocks);
      meant += mean / kBlocks;
      for (std::vector<double>* state : {&passes.state, &glides, &calm})
        for (int n = 0; n < s.across.partials(); ++n)
          for (int t = 0; t < kD; ++t)
            for (int m = 0; m < kB; ++m)
              through(s.across, n, (*state)[at(pair_place(n) + t)], (*state)[at(pair_speed(n) + t)], 0.0);
      s.loud.give(passes.state.data());
      s.loud.glide(glides.data(), nowhere, mean);
      if (k % 8 == 7) mean = s.loud.mean(glides.data(), nowhere);
    }
    const double off = motions_apart(s.across, glides, passes.state);
    const double none = motions_apart(s.across, calm, passes.state);
    std::printf(
        "[loud string] note %d: pulled along itself by %.3f N, in the mean by passes; mean() says %.3f, %.3f "
        "at first; after %d blocks the motion is off by %.1e, without a mean by %.1e\n",
        note, pulled, meant, first, kBlocks, off, none);
    CHECK(std::fabs(meant / pulled - 1.0) < 0.02);
    CHECK(none > 0.1);
    CHECK(off < 0.1 * none);
  }
}

// Claim: glide() leaves a string the energy that it has, its end's part included, however hard it is pulled
// and whatever its end does; and a string that lies still where its end stands stays so. energy_of() is what
// energy() says for a string that is as long as the mean makes it. Method: strings at random; and a single
// partial, whose stretch at a moment is that of a pull.
TEST_CASE("loud string: a turn costs nothing", "[loud_string]") {
  double worst = 0.0;
  for (const Which which : kStrings) {
    CAPTURE(which.note, which.along);
    const Made s(which.note, which.along);
    for (unsigned seed = 20; seed < 30; ++seed) {
      Moving x = swinging(s, seed);
      const auto held = [&] {
        double all = 0.0;
        for (int t = 0; t < kD; ++t)
          all += s.across.energy(x.state.data(), t, x.place[at(t)], x.speed[at(t)]);
        return all;
      };
      const double before = held();
      const std::vector<double> from = x.state;
      s.loud.glide(x.state.data(), x.speed, 100.0);
      CHECK(from != x.state);
      worst = std::fmax(worst, std::fabs(held() / before - 1.0));
    }
    // At rest in the room while its end moves: each partial goes back as fast as its share says.
    Moving rest(s);
    rest.speed = {0.3, -0.2};
    for (int n = 0; n < s.across.partials(); ++n)
      for (int t = 0; t < kD; ++t) rest.state[at(pair_speed(n) + t)] = -s.across.share(n) * rest.speed[at(t)];
    const std::vector<double> from = rest.state;
    CHECK(s.loud.mean(rest.state.data(), rest.speed) < 1e-30);
    s.loud.glide(rest.state.data(), rest.speed, 100.0);
    CHECK(apart(rest.state, from) < 1e-15);
  }
  std::printf("[loud string] a turn changes the energy by %.1e at the most\n", worst);
  CHECK(worst < 1e-14);

  // The first partial of a string whose stretch is even: p_0 = (slope q)^2 / 4.
  const Made s(60, false);
  Moving one(s);
  one.state[at(pair_place(0))] = 1e-3;
  one.along_place = -2e-5;
  const double pull = s.source.stretch_n * std::pow(1e-3 * s.slope(0), 2) / 4.0;
  CHECK(std::fabs(s.loud.energy_of(pull, one.along_place) / s.loud.energy(one.motion()) - 1.0) < 1e-12);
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
  const Around around(11, kFelts[1], hardest(28));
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
