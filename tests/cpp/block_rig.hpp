#pragma once
// -- Tests / block rig: single strings of the piano for the tests of strings in blocks ----------------------
// OBJECT:    a key's first string as the key builds it, with or without its damper; the string's step in 32
//            digits, partial by partial and small step by small step (ExactString, and ExactDamped under a
//            felt); states such as a hammer leaves, and moves of a bridge.
// INVARIANT: the exact steps share nothing with the code under test: they step the partials one by one from
//            the bank's own coefficients, in the tests' own numbers of 32 digits.
// ENFORCED:  by construction; test_gate.cpp checks those numbers (exact/dd.hpp); exact/exact_step.hpp is a
//            second step of this kind, for the whole piano.
// SEE:       its users, among them test_block_strings.cpp (free strings), test_block_dampers.cpp and
//            test_pair_damper.cpp (strings under a damper); cb_string.hpp and junctions/substep.hpp (the
//            steps that are repeated here).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

#include "exact/dd.hpp"

namespace blockrig {

using bdsm::CBString;
using bdsm::Status;
using Dd = bdsmtest::exact::dd;

inline constexpr double kFs = 48000.0;
/// The long cases at their full length: every build but one without NDEBUG (the sanitizers' preset).
#ifdef NDEBUG
inline constexpr bool kFull = true;
#else
inline constexpr bool kFull = false;
#endif

/// The block lengths, as types for the template cases.
struct Eight {
  static constexpr int B = 8;
};
struct Sixteen {
  static constexpr int B = 16;
};
struct ThirtyTwo {
  static constexpr int B = 32;
};

/// The piano's default keys at 48 kHz.
inline const bdsm::PianoSpec& keys() {
  static const auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(kFs));
  return *spec;
}

/// The first string of a key, built as the key builds it. `points` 0: hammer and a point where the damper
/// would be, nothing on them; 1 or 2: the hammer, and the damper's dashpot at one point or two, lifted
/// (`full`: its strength when it rests). `steps` 0: as many small steps a sample as the key's table says.
struct KeyString {
  explicit KeyString(int note, int points = 0, int steps_a_sample = 0) {
    const bdsm::StringKeySpec& key = keys().keys[note - bdsm::PianoSpec::kLowestNote].key;
    steps = steps_a_sample > 0 ? steps_a_sample : std::max(key.substeps, 1);
    const bdsm::StringPhysics p = bdsm::StringKey<double>::polarized(key, 0, 0);
    const int modes = bdsm::string_bank_modes(p, kFs);
    const int ports = points == 2 ? 3 : 2;
    arena = std::make_unique<bdsm::HeapArena>(CBString<double>::required_bytes(modes, ports));
    REQUIRE(string.init(*arena, modes, ports, steps * kFs) == Status::ok);
    const double x = points > 0 ? key.damper.position : 0.13;
    const double at[3] = {key.hammer.strike_position, x, x};
    REQUIRE(bdsm::configure_cb_string(string, p, std::span<const double>(at, static_cast<std::size_t>(ports)),
                                      kFs) == Status::ok);
    if (points == 0) return;
    full = bdsm::damper_c_for_t60(p, x, key.damper.width_m, key.damper.t60_s);
    REQUIRE(bdsm::configure_damper(string, p, 1, key.damper, full, points == 2) == Status::ok);
    REQUIRE(string.set_dashpot(0.0) == Status::ok);
  }
  std::unique_ptr<bdsm::HeapArena> arena;
  CBString<double> string;
  int steps = 1;      ///< small steps in a sample
  double full = 0.0;  ///< the damper's strength when it rests on the string [kg/s]
};

/// The string's step with 32 digits, partial by partial and small step by small step, from the bank's own
/// coefficients: what both the engine and the blocks round.
struct ExactString {
  ExactString(const CBString<double>& s, int steps_, double weight) : steps(steps_), w(weight) {
    const auto& b = s.bank();
    for (int n = 0; n < b.modes(); ++n) {
      c_q.push_back(b.c_q(n)), delta.push_back(b.delta(n)), y0.push_back(b.y0(n)), mass.push_back(b.mass(n));
      end.push_back(b.weight(s.beta_port(), n));
    }
    q.assign(c_q.size(), Dd(0.0)), v.assign(c_q.size(), Dd(0.0));
    h = 0.5 * b.step();
  }
  /// What the string pushes on its row in this sample if the row's speed stays: w (sum M v after - before) /
  /// T. Then the sample, in which the row's speed changes by d.
  Dd step(double d) {
    Dd push = 0.0;
    for (std::size_t n = 0; n < q.size(); ++n) {
      Dd a = q[n], b = v[n];
      small_steps(n, a, b);
      push += Dd(w) * Dd(end[n]) / T * (b - v[n]);
      q[n] = a, v[n] = b;
      take_up(n, d);
    }
    return push;
  }
  /// What a change d of the row's speed in the sample adds to partial n at the sample's end.
  void take_up(std::size_t n, double d) {
    if (steps == 1) {
      // The engine's step at the host's rate: the end's change is a push on the partials, -M_n w d / T.
      const Dd u = -(Dd(y0[n]) * Dd(end[n]) * Dd(w) * Dd(d) / T);
      q[n] = q[n] + Dd(h) * u;
      v[n] = v[n] + u;
    } else {
      // Half of it before the small steps, half after them.
      const Dd kick = -(Dd(0.5) * Dd(w) * Dd(d) * Dd(end[n]) / Dd(mass[n]));
      Dd a = 0.0, b = kick;
      small_steps(n, a, b);
      q[n] = q[n] + a;
      v[n] = v[n] + b + kick;
    }
  }
  /// The small steps of a sample.
  void small_steps(std::size_t n, Dd& a, Dd& b) const {
    for (int j = 0; j < steps; ++j) small_step(n, a, b);
  }
  /// One small step of partial n with nothing acting on it, from place a and speed b.
  void small_step(std::size_t n, Dd& a, Dd& b) const {
    const Dd b1 = b - Dd(c_q[n]) * (a + Dd(h) * b) - Dd(delta[n]) * b;
    a = a + Dd(h) * (b + b1);
    b = b1;
  }
  std::vector<double> c_q, delta, y0, mass, end;  ///< the bank's numbers; end: M_n, the beta port's weight
  std::vector<Dd> q, v;                           ///< places [m], and speeds as seen from the end [m/s]
  double h = 0.0;                                 ///< half a small step [s]
  const Dd T = Dd(1.0 / kFs);                     ///< a sample [s]
  int steps = 1;                                  ///< small steps in it
  double w = 1.0;                                 ///< the string's share of its row's speed
};

/// The step of a string under a damper's felt with 32 digits. The pulls are found as cb_string.hpp's dashpot
/// says, e = -g (twice the speed that the point would have in the small step without the pull), while the
/// string's end keeps the speed that it has; then the partials take the change of the end's speed. A point
/// that keeps its touches does not feel that change in its sample (ADR-0016), so the pulls stand.
struct ExactDamped : ExactString {
  ExactDamped(const CBString<double>& s, int steps_, double weight) : ExactString(s, steps_, weight) {
    points = s.dashpot_points();
    for (int p = 0; p < points; ++p) {
      const auto k = static_cast<std::size_t>(p);
      for (int n = 0; n < s.bank().modes(); ++n) {
        const double at_n = s.bank().weight(s.dashpot_port() + p, n);
        at[k].push_back(at_n);
        give[k] += Dd(at_n) * Dd(at_n) * Dd(y0[static_cast<std::size_t>(n)]);
      }
      s.levers(s.dashpot_port() + p, steps, lever[k].data());
    }
  }
  /// Pulls [N], one for each point and small step of a sample.
  using Pulls = std::array<std::array<Dd, 16>, 2>;
  /// As ExactString::step, under a felt of strength c, the row's speed at the start in `speed`, which moves
  /// on by d. The pulls of the sample are left in `pulls`.
  Dd step(double d, double c) {
    return step_with(d, [this, c](std::size_t p, std::size_t, const Dd& s) {
      return -(Dd(0.5) * Dd(c) / (Dd(1.0) + Dd(0.5) * Dd(c) * give[p]) * s);
    });
  }
  /// The same under the pulls e, whatever a felt would do.
  Dd step_under(double d, const Pulls& e) {
    return step_with(d, [&e](std::size_t p, std::size_t j, const Dd&) { return e[p][j]; });
  }
  /// The same with pull(p, j, s) at point p in small step j, s being twice the mean speed that the point
  /// has in it without a pull.
  template <class Pull>
  Dd step_with(double d, Pull&& pull) {
    std::vector<Dd> before = v;
    Dd push = 0.0;
    for (int j = 0; j < steps; ++j) {
      std::vector<Dd> q1 = q, v1 = v;
      for (std::size_t n = 0; n < q.size(); ++n) small_step(n, q1[n], v1[n]);
      std::array<Dd, 2> e{};
      for (std::size_t p = 0; p < static_cast<std::size_t>(points); ++p) {
        const Dd psi = lever[p][static_cast<std::size_t>(j)];
        Dd s = Dd(2.0) * psi * Dd(w) * speed;
        for (std::size_t n = 0; n < q.size(); ++n) s += Dd(at[p][n]) * (v[n] + v1[n]);
        e[p] = pull(p, static_cast<std::size_t>(j), s);
        pulls[p][static_cast<std::size_t>(j)] = e[p];
        // At the host's rate a pull hands nothing to the end in its sample; with small steps the end carries
        // the lever's share of it, and what the partials pass on is in their speeds.
        if (steps > 1) push = push - Dd(w) * psi * e[p] / Dd(static_cast<double>(steps));
      }
      for (std::size_t n = 0; n < q.size(); ++n) {
        const Dd u = Dd(y0[n]) * (Dd(at[0][n]) * e[0] + (points == 2 ? Dd(at[1][n]) * e[1] : Dd(0.0)));
        if (steps == 1) push += Dd(w) * Dd(end[n]) / T * (v1[n] - v[n]);
        q[n] = q1[n] + Dd(h) * u;
        v[n] = v1[n] + u;
      }
    }
    for (std::size_t n = 0; n < q.size(); ++n) {
      if (steps > 1) push += Dd(w) * Dd(end[n]) / T * (v[n] - before[n]);
      take_up(n, d);
    }
    speed += Dd(d);
    return push;
  }
  int points = 0;                                 ///< of the felt
  std::array<std::vector<double>, 2> at;          ///< the points' weights
  std::array<std::array<double, 16>, 2> lever{};  ///< their levers in the small steps
  std::array<Dd, 2> give{};                       ///< what they give way to a push at once
  Pulls pulls{};                                  ///< of the last sample
  Dd speed = 0.0;                                 ///< the row's [m/s]
};

/// What a string's end gives way at once in a sample, Z^(K) [kg/s] (substep.hpp, "The hybrid relation"): its
/// bare mass, its spring, and what the partials take up of a jump.
inline double impedance(const KeyString& key) {
  const ExactString x(key.string, key.steps, 1.0);
  Dd taken = 0.0;
  for (std::size_t n = 0; n < x.q.size(); ++n) {
    Dd q = 0.0, v = 1.0;
    x.small_steps(n, q, v);
    taken += Dd(x.end[n]) * Dd(x.end[n]) / Dd(x.mass[n]) * (Dd(1.0) - v);
  }
  return kFs * (key.string.schur_mass() + 0.5 * taken.hi) + 0.25 * key.string.boundary_stiffness() / kFs;
}

/// A state such as a hammer leaves: every partial moving, the higher ones less.
inline void strike(std::mt19937_64& rng, const CBString<double>& s, std::vector<double>& q,
                   std::vector<double>& v) {
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  const int N = s.bank().modes();
  q.assign(static_cast<std::size_t>(N), 0.0), v = q;
  for (int n = 0; n < N; ++n) {
    const double omega = std::sqrt(s.bank().stiffness(n) / s.bank().mass(n));
    const double loud = 0.5 / (1.0 + std::pow(omega / 9000.0, 2.0));
    q[static_cast<std::size_t>(n)] = loud * u(rng) / omega;
    v[static_cast<std::size_t>(n)] = loud * u(rng);
  }
}

/// The changes of a bridge row's speed: a few tones of a millimeter a second, and some noise.
inline std::vector<double> bridge_moves(std::mt19937_64& rng, int samples) {
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  double f[4], a[4], p[4];
  for (int i = 0; i < 4; ++i)
    f[i] = 100.0 * std::pow(60.0, 0.5 + 0.5 * u(rng)), a[i] = 1e-3 * u(rng), p[i] = 3.0 * u(rng);
  std::vector<double> d(static_cast<std::size_t>(samples));
  double before = 0.0;
  for (int m = 0; m < samples; ++m) {
    double now = 1e-6 * u(rng);
    for (int i = 0; i < 4; ++i) now += a[i] * std::sin(6.283185307179586 * f[i] * (m + 1) / kFs + p[i]);
    d[static_cast<std::size_t>(m)] = now - before;
    before = now;
  }
  return d;
}

/// The largest magnitude of a run's pushes or states, for a relative error.
inline double largest(const std::vector<double>& x) {
  double m = 0.0;
  for (double y : x) m = std::max(m, std::fabs(y));
  return m;
}

/// The error of a state against the exact one, both partials' places and speeds in it: the square root of the
/// energy of the difference (up to a factor).
template <class Q, class V>
double state_error(const ExactString& x, Q&& q, V&& v) {
  double e = 0.0;
  for (std::size_t n = 0; n < x.q.size(); ++n) {
    const double k = x.c_q[n] / x.y0[n];
    const double dq = (x.q[n] - Dd(q(static_cast<int>(n)))).hi;
    const double dv = (x.v[n] - Dd(v(static_cast<int>(n)))).hi;
    e += k * dq * dq + x.mass[n] * dv * dv;
  }
  return std::sqrt(e);
}

/// The small steps in a sample of a key's strings.
inline int steps_of(int note) {
  return std::max(keys().keys[note - bdsm::PianoSpec::kLowestNote].key.substeps, 1);
}
/// The keys whose strings run at the host's rate.
inline std::vector<int> host_rate_notes() {
  std::vector<int> notes;
  for (int note = 21; note <= 108; ++note)
    if (steps_of(note) == 1) notes.push_back(note);
  return notes;
}
/// Every octave's A from the bottom, C8, and the first key of every number of small steps that the table has.
inline std::vector<int> sample_notes() {
  std::vector<int> notes = {21, 33, 45, 57, 69, 81, 93, 108};
  for (int k = 1; k <= 16; ++k)
    for (int note = 21; note <= 108; ++note)
      if (steps_of(note) == k) {
        notes.push_back(note);
        break;
      }
  return notes;
}

}  // namespace blockrig
