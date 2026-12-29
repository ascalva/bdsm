// -- Tests / StringAlong: a string along itself, against the rod that it is ---------------------------------
// OBJECT:    the numbers of string_along.hpp against integrals over the rod's shapes and against the exact
//            answer of a rod that is moved at one end; the engine's string that is made from them, stepped,
//            against the same answer; what it loses; several strings as one; the refusals.
// INVARIANT: the reference knows nothing of partials: a rod of stiffness S = E A (1 + i eta) whose end moves
//            by u e^(i w t) is pulled there by S kappa cot(kappa L) u, kappa = w sqrt(mu / S).
// ENFORCED:  by construction.
// SEE:       resonators/string_along.hpp; test_loop_strings.cpp (such strings in the closed loop).

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <numbers>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/pair_body.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/resonators/string_along.hpp"
#include "bdsm/rt/arena.hpp"

#include "block_rig.hpp"

namespace {

using bdsm::along_modes;
using bdsm::along_partials;
using bdsm::CBString;
using bdsm::HeapArena;
using bdsm::PairBody;
using bdsm::Status;
using bdsm::StringAlong;
using Complex = std::complex<double>;

constexpr double kPi = std::numbers::pi;
constexpr double kFs = 48000.0;
constexpr double kTopHz = 9000.0;

/// The first string of a key of the default piano.
bdsm::StringPhysics physics(int note) {
  return bdsm::StringKey<double>::tuned(blockrig::keys().keys[note - bdsm::PianoSpec::kLowestNote].key, 0);
}

/// A string of a key along itself, or some like it as one, in the engine's words.
struct Made {
  explicit Made(int note, int strings = 1) : along(bdsm::string_along(physics(note), strings)) {
    const int modes = along_modes(along, kTopHz);
    arena = std::make_unique<HeapArena>(CBString<double>::required_bytes(modes, 0) +
                                        PairBody::required_bytes(modes));
    REQUIRE(string.init(*arena, modes, 0, kFs) == Status::ok);
    REQUIRE(configure_string_along(string, along, kTopHz) == Status::ok);
    REQUIRE(body.init(*arena, modes) == Status::ok);
    REQUIRE(body.build(string, string, 1, 1.0 / kFs) == Status::ok);
  }
  /// M_k, k = i + 1, without the level that a coupling has for the bridge's step.
  [[nodiscard]] double coupling(int i) const {
    return string.bank().weight(string.beta_port(), i) /
           bdsm::bridge_end_level((i + 1) * along.first_hz(), kFs);
  }
  StringAlong along;
  std::unique_ptr<HeapArena> arena;
  CBString<double> string;
  PairBody body;
};

/// The pull of a rod's end per metre of its place, at f [N/m].
Complex exact(const StringAlong& s, double f) {
  const double w = 2.0 * kPi * f;
  const Complex hold = s.hold_n * Complex(1.0, s.loss);
  const Complex kappa = w * std::sqrt(s.mass_kg_m / hold);
  return hold * kappa / std::tan(kappa * s.length_m);
}

/// What an error of that pull is measured by: the pull itself, or where it goes through nothing, that of a
/// rod without a far end, E A kappa; at the lowest pitches the spring's.
double yardstick(const StringAlong& s, double f, Complex pull) {
  return std::max({std::abs(pull), 2.0 * kPi * f * std::sqrt(s.hold_n * s.mass_kg_m), s.spring_n_m()});
}

/// The strings that are tried: the lowest wound one, one of the middle, one with two partials below 9 kHz,
/// and one that has none.
constexpr std::array<int, 4> kNotes{21, 40, 60, 96};

}  // namespace

// Claim: the string has the rod's stiffness, mass, partials and couplings, and with the partials that it has
// it answers a move of its end as the continuous rod does: to 1 % and the loss factor up to a third of
// 9 kHz, to 4 % and the loss factor up to a half. Method: the couplings and the end's mass against
// integrals over the shapes (Simpson's rule); the answer in the frequency domain, from the string's own
// numbers and without any step, against the closed form. What is left over: the partials above 9 kHz, which
// are only a mass here, and the losses of the straight line, which are not there.
TEST_CASE("string along: its numbers are the rod's", "[string][along]") {
  for (const int note : kNotes) {
    CAPTURE(note);
    const Made x(note);
    const StringAlong& s = x.along;
    const bdsm::StringPhysics p = physics(note);
    const double area = kPi / 4.0 * p.core_diameter_m * p.core_diameter_m;
    CHECK(std::fabs(s.hold_n / (p.youngs_pa * area) - 1.0) < 1e-14);
    CHECK(std::fabs(s.mass_kg_m / (p.density_kg_m3 * area + p.winding_mass_kg_m) - 1.0) < 1e-14);
    const int partials = along_partials(s, kTopHz);
    CHECK(partials * s.first_hz() < kTopHz);
    CHECK((partials + 1) * s.first_hz() >= kTopHz);
    CHECK(x.string.bank().modes() == std::max(partials, 1));

    // 1. Integrals over x / L from 0 to 1: mu L times the straight line, times a shape, times itself.
    const double mass = s.mass_kg_m * s.length_m;
    const auto integral = [](auto&& f) {
      constexpr int kSteps = 4096;
      double all = f(0.0) + f(1.0);
      for (int i = 1; i < kSteps; ++i) all += (i % 2 == 1 ? 4.0 : 2.0) * f(static_cast<double>(i) / kSteps);
      return all / (3.0 * kSteps);
    };
    CHECK(std::fabs(x.string.boundary_mass() / (mass * integral([](double y) { return y * y; })) - 1.0) <
          1e-9);
    CHECK(std::fabs(x.string.boundary_stiffness() / (p.youngs_pa * area / p.length_m) - 1.0) < 1e-14);
    for (int i = 0; i < partials; ++i) {
      const double k = kPi * (i + 1);
      CHECK(std::fabs(x.coupling(i) / (mass * integral([k](double y) { return y * std::sin(k * y); })) -
                      1.0) < 1e-8);
      CHECK(std::fabs(x.string.bank().mass(i) / (0.5 * mass) - 1.0) < 1e-14);
    }
    if (partials == 0) CHECK(x.string.bank().weight(x.string.beta_port(), 0) == 0.0);

    // 2. What its end feels: the spring, the mass, and the partials that the end shakes.
    double third = 0.0, half = 0.0;
    for (double f = 20.0; f < 0.5 * kTopHz; f *= 1.001) {
      const double w = 2.0 * kPi * f;
      Complex pull = s.spring_n_m() - w * w * x.string.boundary_mass();
      for (int i = 0; i < partials; ++i) {
        const double own = 2.0 * kPi * (i + 1) * s.first_hz();
        const double coupled = x.coupling(i) * x.coupling(i) / x.string.bank().mass(i);
        pull -= std::pow(w, 4) * coupled / Complex(own * own - w * w, s.loss * own * w);
      }
      const Complex want = exact(s, f);
      const double off = std::abs(pull - want) / yardstick(s, f, want);
      (f < kTopHz / 3.0 ? third : half) = std::max(f < kTopHz / 3.0 ? third : half, off);
    }
    CHECK(third < 0.01 + s.loss);
    CHECK(half < 0.04 + s.loss);
    std::printf(
        "[along] note %d: %d partials, first at %.0f Hz, eta %.4f; its end's answer off by %.1e below "
        "3 kHz, %.1e below 4.5\n",
        note, partials, s.first_hz(), s.loss, third, half);
  }
}

// Claim: stepped at 48 kHz it pulls on its end as the rod does. Method: its end is moved to and fro once,
// within three samples, the string is let ring out, and the transforms of its pull and of its end's way are
// divided. A step's force is a mean over its sample and its way a line between two edges, so the quotient is
// held against the closed form times what these two make of a tone at that pitch, sin(x) / x for each of
// them, x = pi f / fs.
TEST_CASE("string along: its step answers as the rod does", "[string][along]") {
  for (const int note : kNotes) {
    CAPTURE(note);
    Made x(note);
    const int samples = 1 << 17;
    std::vector<double> pull(static_cast<std::size_t>(samples)), way(pull);
    const std::vector<double> rest(static_cast<std::size_t>(bdsm::pair_state_size(x.body.partials())), 0.0);
    x.body.begin_walk(rest.data(), 0);
    double u = 0.0, v = 0.0;
    for (int m = 0; m < samples; ++m) {
      const double before = u;
      const double move = m == 0 || m == 2 ? 1.0 : m == 1 ? -2.0 : 0.0;
      pull[static_cast<std::size_t>(m)] = x.body.walk(move, 0.0, u, v).reaction;
      way[static_cast<std::size_t>(m)] = 0.5 * (before + u);
    }
    CHECK((std::fabs(u) < 1e-18 && v == 0.0));
    CHECK(std::fabs(pull.back()) < 1e-6 * std::fabs(pull[1]));
    const auto transform = [](const std::vector<double>& y, double f) {
      Complex all = 0.0;
      for (std::size_t m = 0; m < y.size(); ++m)
        all += y[m] * std::polar(1.0, -2.0 * kPi * f / kFs * static_cast<double>(m));
      return all;
    };
    double worst = 0.0;
    for (const double f : {50.0, 200.0, 440.0, 700.0, 1100.0, 1700.0, 2300.0, 2900.0}) {
      const Complex want = exact(x.along, f);
      const Complex got = transform(pull, f) / transform(way, f);
      // `way` is the mean of two edges, cos(x) of the tone at the middle; the line between them has
      // (sin(x) / x)^2 of it, and the force's mean once more sin(x) / x.
      const double y = kPi * f / kFs;
      const double step = std::pow(std::sin(y) / y, 3) / std::cos(y);
      worst = std::max(worst, std::abs(got - want * step) / yardstick(x.along, f, want));
    }
    CHECK(worst < 0.01 + x.along.loss);
    std::printf("[along] note %d stepped: its end's answer off by %.1e up to 3 kHz\n", note, worst);
  }
}

// Claim: a partial dies away by the loss factor, and n strings as one are n strings. Method: the first
// partial left to itself with its end held, its energy after a while against exp(-2 pi f eta t); three
// strings as one against one of them, number by number.
TEST_CASE("string along: its losses, and strings as one", "[string][along]") {
  for (const int note : {21, 40, 60}) {
    CAPTURE(note);
    Made x(note);
    // Room for as many partials as a string can have. A vector as long as the body says might be empty for
    // all that GCC knows, and it warns of the write (-Wnull-dereference).
    std::array<double, static_cast<std::size_t>(bdsm::pair_state_size(bdsm::kMostAlong))> state{};
    state[static_cast<std::size_t>(bdsm::pair_place(0))] = 1e-6;
    x.body.begin_walk(state.data(), 0);
    double u = 0.0, v = 0.0;
    const double before = x.body.walk_energy(u, v);
    const int samples = 4800;
    for (int m = 0; m < samples; ++m) (void)x.body.walk(0.0, 0.0, u, v);
    const double left = x.body.walk_energy(u, v) / before;
    const double want = std::exp(-2.0 * kPi * x.along.first_hz() * x.along.loss * samples / kFs);
    CHECK(std::fabs(std::log(left / want)) < 0.02);

    const Made three(note, 3);
    CHECK(std::fabs(three.along.first_hz() / x.along.first_hz() - 1.0) < 1e-14);
    CHECK(three.along.loss == x.along.loss);
    CHECK(std::fabs(three.body.first_answer() / (3.0 * x.body.first_answer()) - 1.0) < 1e-12);
    CHECK(std::fabs(three.string.boundary_mass() / (3.0 * x.string.boundary_mass()) - 1.0) < 1e-14);
    CHECK(std::fabs(three.string.boundary_stiffness() / (3.0 * x.string.boundary_stiffness()) - 1.0) < 1e-14);
    for (int i = 0; i < x.body.partials(); ++i)
      CHECK(std::fabs(three.coupling(i) / (3.0 * x.coupling(i)) - 1.0) < 1e-14);
  }
  // The winding and the ends have their parts in it.
  bdsm::StringPhysics bare = physics(21);
  bare.winding_mass_kg_m = 0.0;
  const double with = bdsm::string_along(physics(21)).loss, without = bdsm::string_along(bare).loss;
  CHECK(std::fabs(with - without - bdsm::kAlongWinding) < 1e-15);
  CHECK(without > bdsm::kAlongSteel);
}

// Claim: it refuses what string_along.hpp says it does.
TEST_CASE("string along: refusals", "[string][along]") {
  const StringAlong good = bdsm::string_along(physics(40));
  REQUIRE(good.valid());
  const int modes = along_modes(good, kTopHz);
  HeapArena arena(4 * CBString<double>::required_bytes(modes + 1, 1));
  const auto status = [&](const StringAlong& s, int n, int ports, double top) {
    CBString<double> string;
    HeapArena own(CBString<double>::required_bytes(n, ports));
    REQUIRE(string.init(own, n, ports, kFs) == Status::ok);
    return configure_string_along(string, s, top);
  };
  CHECK(status(good, modes, 0, kTopHz) == Status::ok);
  CHECK(status(good, modes + 1, 0, kTopHz) == Status::invalid_argument);
  CHECK(status(good, modes, 1, kTopHz) == Status::invalid_argument);
  CHECK(status(good, modes, 0, 0.46 * kFs) == Status::invalid_argument);
  CHECK(status(good, 1, 0, 0.0) == Status::invalid_argument);
  CBString<double> never;
  CHECK(configure_string_along(never, good, kTopHz) == Status::invalid_argument);
  for (const auto& change :
       {+[](StringAlong& s) { s.hold_n = 0.0; }, +[](StringAlong& s) { s.mass_kg_m = -1.0; },
        +[](StringAlong& s) { s.length_m = std::nan(""); }, +[](StringAlong& s) { s.loss = 1.0; },
        +[](StringAlong& s) { s.loss = -1e-9; }}) {
    StringAlong bad = good;
    change(bad);
    CHECK_FALSE(bad.valid());
    CHECK(along_partials(bad, kTopHz) == 0);
    CHECK(status(bad, 1, 0, kTopHz) == Status::invalid_argument);
  }
  CHECK(along_partials(good, std::nan("")) == 0);
  CHECK(along_partials(good, 1e12) == bdsm::kMostAlong);
}
