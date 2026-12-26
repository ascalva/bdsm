// -- Tests / Damper pair: a felt that the string feels at two points -------------------------------------
// OBJECT:    a dashpot with two points (CBDashpot::pair, CBString), the weights that a felt gives them
//            (string_modes.hpp: set_loss_span_pair) and configure_damper's pair.
// INVARIANT: what the overviews of cb_string.hpp ("A pair") and string_modes.hpp say of them.
// ENFORCED:  test: this file, in the default test run.
// SEE:       test_dampers.cpp (one point), test_local_touch.cpp (ports that keep their touches),
//            test_piano_physics.py (every damped key against a felt that resists at every point).

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

namespace {

constexpr double kFs = 48000.0;
using Str = bdsm::CBString<double>;

/// A string of the piano's key `note` at K steps a sample, hammer on port 0 and the damper's felt on ports 1
/// and 2 (pair) or 1 (one), its dashpot at rest on it.
struct Rig {
  bdsm::DamperKeySpec dk;
  bdsm::StringPhysics sp;
  double c = 0.0;
  std::unique_ptr<bdsm::HeapArena> arena;
  Str str;
  bool ok = false;

  Rig(int note, bool pair, int K = 1, bool partial = true, double fs = kFs) {
    const auto piano = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(fs));
    const bdsm::StringKeySpec& key = piano->keys[note - 21].key;
    dk = key.damper;
    sp = bdsm::StringKey<double>::polarized(key, 0, 0);
    c = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
    const int ports = pair ? 3 : 2;
    const int modes = partial ? bdsm::string_bank_modes(sp, fs) : bdsm::string_mode_count(sp, fs);
    arena = std::make_unique<bdsm::HeapArena>(Str::required_bytes(modes, ports));
    const double at[3] = {key.hammer.strike_position, dk.position, dk.position};
    ok = str.init(*arena, modes, ports, K * fs) == bdsm::Status::ok &&
         bdsm::configure_cb_string(str, sp, std::span<const double>(at, static_cast<std::size_t>(ports)),
                                   partial ? fs : 0.0) == bdsm::Status::ok &&
         bdsm::configure_damper(str, sp, 1, dk, c, pair) == bdsm::Status::ok;
  }
};

/// The loss matrix a dashpot's points make between modes n and m, per c: the sum of their weights' products.
double loss(const Str& s, int n, int m) {
  double x = 0.0;
  for (int i = 1; i < s.interior_ports(); ++i) x += s.bank().weight(i, n) * s.bank().weight(i, m);
  return x;
}

}  // namespace

// Claim: the two weights of a partial under a felt are the average of its shape over the span and the root of
// what that leaves of the mean square, and for two partials the sum of the products is the mean of the
// product of the shapes as long as both are straight lines there. Method: a midpoint rule over the span,
// 20,000 points.
TEST_CASE("a felt's two points: the average, what it leaves, and two partials together", "[damper][pair]") {
  for (const double x : {0.12, 0.13, 0.37}) {
    for (const double h : {0.004, 0.02, 0.06}) {
      for (int n = 1; n <= 40; ++n) {
        const double a = n * std::numbers::pi;
        const double mean = bdsm::span_averaged_weight(a, 0.0, x, h);
        const double rest = bdsm::span_rest_weight(a, 0.0, x, h);
        constexpr int kPoints = 20000;
        double one = 0.0, square = 0.0, turning = 0.0, both = 0.0;
        for (int i = 0; i < kPoints; ++i) {
          const double u = h * (2.0 * (i + 0.5) / kPoints - 1.0);
          const double phi = std::sin(a * (x + u));
          one += phi / kPoints;
          square += phi * phi / kPoints;
          turning += phi * u / kPoints;
          both += phi * std::sin(std::numbers::pi * (x + u)) / kPoints;
        }
        INFO("x " << x << ", h " << h << ", partial " << n);
        CHECK(std::fabs(mean - one) < 1e-7);
        CHECK(std::fabs(mean * mean + rest * rest - square) < 1e-7);
        if (std::fabs(turning) > 1e-6) CHECK((rest > 0.0) == (turning > 0.0));
        // Two partials together, the first one and this, while this one turns by less than a tenth of a wave.
        if (a * h < 0.3) {
          const double first = bdsm::span_averaged_weight(std::numbers::pi, 0.0, x, h);
          const double first_rest = bdsm::span_rest_weight(std::numbers::pi, 0.0, x, h);
          CHECK(std::fabs(mean * first + rest * first_rest - both) < 1e-3 * a * h);
        }
      }
      CHECK(bdsm::span_rest_weight(std::numbers::pi, 0.0, x, 0.0) == 0.0);
    }
  }
}

// Claim: prepare() turns a pair until neither point feels the other within a step, and the turn changes no
// loss: the matrix of the two together, the end's share included, is that of the weights as they were set. A
// string prepared again is not turned again. Method: every damped key at two rates and at 1 and 2 steps a
// sample; the loss matrix from string_modes.hpp's weights against the one the string holds.
TEST_CASE("a pair is turned until neither point feels the other, and loses what it lost", "[damper][pair]") {
  for (const double fs : {44100.0, 48000.0}) {
    for (int note = 21; note <= 89; note += 4) {
      for (const int K : {1, 2}) {
        Rig r(note, true, K, true, fs);
        INFO("note " << note << ", " << K << " steps at " << fs);
        REQUIRE(r.ok);
        const Str& s = r.str;
        const double size = std::sqrt(s.bank().Y0(1, 1) * s.bank().Y0(2, 2));
        CHECK(std::fabs(s.bank().Y0(1, 2)) <= 2e-14 * size);
        CHECK(s.dashpot_points() == 2);
        CHECK((s.dashpot_at(1) && s.dashpot_at(2) && !s.dashpot_at(0)));
        const double h = 0.5 * r.dk.width_m / r.sp.length_m;
        const bdsm::SpanSigns signs = bdsm::span_rest_signs(r.sp, r.dk.position, h);
        const auto set = [&](int n, int which) {  // as set_loss_span_pair and the compensation make it
          const bdsm::StringPartial p = bdsm::string_partial(r.sp, n + 1);
          const double x = 0.5 * s.bank().step() * std::sqrt(s.bank().stiffness(n) / s.bank().mass(n));
          return std::sqrt(1.0 + x * x) *
                 (which == 0 ? bdsm::span_averaged_weight(p.wave, p.phase, r.dk.position, h)
                             : signs.of(n + 1) * bdsm::span_rest_weight(p.wave, p.phase, r.dk.position, h));
        };
        const int kept = s.bank().modes() - 1;  // the added partial has weights of its own
        double worst = 0.0;
        for (int n = 0; n < kept; n += 3)
          for (int m = 0; m < kept; m += 5)
            worst = std::max(worst, std::fabs(loss(s, n, m) - set(n, 0) * set(m, 0) - set(n, 1) * set(m, 1)));
        CHECK(worst < 1e-13);
        const double lever = s.psi(1) * s.psi(1) + s.psi(2) * s.psi(2);
        CHECK(std::fabs(lever - r.dk.position * r.dk.position - h * h / 3.0) < 1e-15);
        const double was = s.bank().weight(2, 3);
        REQUIRE(r.str.prepare() == bdsm::Status::ok);
        CHECK(s.bank().weight(2, 3) == was);
      }
    }
  }
}

// Claim: both points of the piano's felts keep their touches: whatever the damper's strength, the string's Z
// and the hammer's lever on the end stay the undamped ones, bit for bit. Method: every damped key at four
// rates, 1 to 3 steps a sample, lifted against engaged; and how large the added partial's weights are.
TEST_CASE("both points of every damper keep their touches", "[damper][pair]") {
  double largest = 0.0;
  for (const double fs : {44100.0, 48000.0, 88200.0, 96000.0}) {
    for (int note = 21; note <= 89; ++note) {
      for (const int K : {1, 2, 3}) {
        Rig r(note, true, K, true, fs);
        INFO("note " << note << ", " << K << " steps at " << fs);
        REQUIRE(r.ok);
        CHECK((r.str.keeps(1) && r.str.keeps(2)));
        const int last = r.str.bank().modes() - 1;
        const double x =
            0.5 * r.str.bank().step() * std::sqrt(r.str.bank().stiffness(last) / r.str.bank().mass(last));
        for (int i = 1; i <= 2; ++i)
          largest = std::max(largest, std::fabs(r.str.bank().weight(i, last)) / std::sqrt(1.0 + x * x));
        if (K > 1) continue;
        const double z = r.str.Z(), g = r.str.G(0);
        REQUIRE(r.str.set_dashpot(0.0) == bdsm::Status::ok);
        CHECK((r.str.Z() == z && r.str.G(0) == g));
      }
    }
  }
  INFO("the added partial's largest weight at a damper's point " << largest);
  CHECK(largest < 2.0);
}

// Claim: a step of a string with an engaged pair is the exact solution of the raw hybrid relation with e = -c
// fbar at both points, whether or not they keep their touches, and no step gains energy beyond the work done
// on it less what the dashpot says it took. Method: a twin without a dashpot, given the efforts of the 2 x 2
// system in all four admittances, for 400 steps with a push at the hammer's port and a moving end; states and
// reaction against it, and the energy before and after each step.
TEST_CASE("a pair's elimination equals a monolithic solve of the step", "[damper][pair]") {
  for (const bool partial : {true, false}) {
    for (const int note : {28, 45, 60, 84}) {
      Rig a(note, true, 1, partial), b(note, true, 1, partial);
      INFO("note " << note << (partial ? "" : ", without the added partial"));
      REQUIRE((a.ok && b.ok));
      CHECK(a.str.keeps(1) == partial);
      REQUIRE(b.str.set_dashpot(0.0) == bdsm::Status::ok);
      const double hc = 0.5 * a.c;
      double worst = 0.0, size = 0.0, gained = 0.0, most = 0.0, lost = 0.0;
      for (int i = 0; i < 400; ++i) {
        const double push = i < 60 ? 3.0 * std::sin(std::numbers::pi * i / 60.0) : 0.0;
        const double delta = 1e-3 * std::sin(0.07 * i);
        const double before = a.str.energy();
        const double vb0 = a.str.v_b();
        a.str.bank().free_pass(nullptr);
        b.str.bank().free_pass(nullptr);
        a.str.hybrid_free();
        b.str.hybrid_free();
        // The twin: s_p = f_p + ftilde_p + Y_p0 push - G_p delta, and (1 + hc Y) e = -hc s.
        const auto& bank = b.str.bank();
        double s[2] = {}, m[2][2] = {};
        for (int p = 0; p < 2; ++p) {
          const double f0 = bank.flow_now(1 + p) + b.str.psi(1 + p) * b.str.v_b();
          const double g = bank.Y0(b.str.beta_port(), 1 + p) * kFs - b.str.psi(1 + p);
          s[p] = -hc * (f0 + b.str.ftilde(1 + p) + bank.Y0(1 + p, 0) * push - g * delta);
          for (int q = 0; q < 2; ++q) m[p][q] = (p == q ? 1.0 : 0.0) + hc * bank.Y0(1 + p, 1 + q);
        }
        const double det = m[0][0] * m[1][1] - m[0][1] * m[1][0];
        const double e[3] = {push, (s[0] * m[1][1] - m[0][1] * s[1]) / det,
                             (m[0][0] * s[1] - m[1][0] * s[0]) / det};
        const double solver[3] = {push, 0.0, 0.0};
        const double reaction = a.str.reaction(solver, delta);
        // The twin's reaction from its raw G row, the dashpot's efforts among the interior ones.
        double raw = b.str.Z() * delta + b.str.R0();
        for (int p = 0; p < 3; ++p)
          raw += (partial && p > 0 ? 0.0 : bank.Y0(b.str.beta_port(), p) * kFs - b.str.psi(p)) * e[p];
        const double hammer0 = a.str.flow_now(0);  // the hammer point's speed as the step begins
        a.str.apply(solver, delta);
        b.str.apply_modes(e, delta);
        b.str.advance_boundary(b.str.v_b() + delta);
        for (int n = 0; n < bank.modes(); ++n) {
          const double k = std::sqrt(bank.stiffness(n) / bank.mass(n));
          worst = std::max({worst, std::fabs(a.str.bank().velocity(n) - bank.velocity(n)),
                            k * std::fabs(a.str.bank().position(n) - bank.position(n))});
          size = std::max({size, std::fabs(bank.velocity(n)), k * std::fabs(bank.position(n))});
        }
        worst = std::max(worst, 1e-3 * std::fabs(reaction - raw));
        const double dash =
            Str::dashpot_dissipation(a.str.dashpot_state(), 1.0 / kFs, a.str.flow_end(1), a.str.flow_end(2));
        CHECK(dash >= 0.0);
        lost += dash;
        const double work =
            (push * 0.5 * (hammer0 + a.str.flow_end(0)) + reaction * 0.5 * (vb0 + a.str.v_b())) / kFs;
        // What the partials lose by themselves is left out, so the balance may only be negative.
        gained = std::max(gained, a.str.energy() - before - work + dash);
        most = std::max(most, a.str.energy());
      }
      CHECK(worst < 1e-12 * size);
      CHECK(lost > 0.0);
      CHECK(gained <= 1e-13 * most);
    }
  }
}
