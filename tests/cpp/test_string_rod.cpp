// -- Tests / String as a rod: shear, turning slices and the bare ends of wound strings ----------------------
// OBJECT:    string_modes.hpp's StringPhysics::rod: string_partial, string_end_mass_kg, the tuning
//            helpers and the mode count, on the piano's wound strings and on made-up ones; and what no
//            string can be, rod or not (invalid_field).
// INVARIANT: what each case is named for.
// ENFORCED:  by itself; test_bare_ends.py holds the same functions against a solution by another method (T6).
// SEE:       ADR-0006 4 and its derivations, 12; string_modes.cpp (how a partial is found).
//
// Most of what is checked here is an identity that no line of the code writes down: that the partials of a
// rod without bare ends have a closed form, that a wire without stiffness refracts at the joint as light
// does, that all partials together weigh on the bridge what the whole string does, and that a partial's
// frequency follows the tension by its stretch over its mass (Rayleigh). Mass, pull, shape, stretch and
// frequency each come from lines of their own, and an error in one of them breaks at least one of these.

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

#include "test_util.hpp"

namespace {

constexpr double kPi = std::numbers::pi;

/// The key's string as the table has it.
bdsm::StringPhysics table_string(int note) { return bdsm::default_piano_key(note, 48000.0).strings[0]; }

/// The same string wound from pin to pin.
bdsm::StringPhysics without_bare_ends(bdsm::StringPhysics s) {
  s.rod = true;
  s.bare_near_m = s.bare_bridge_m = 0.0;
  return s;
}

/// How far a is from b, relative to b.
double off(double a, double b) { return std::fabs(a / b - 1.0); }

}  // namespace

// Without bare ends y = U sin(k x), theta = Theta cos(k x), k = n pi / L, solve the equations exactly, and
// the partial is the lower root of (a - w^2)(b - w^2) = (kGA k)^2 / (mu I_r), a = (T + kGA) k^2 / mu, b = (EI
// k^2 + kGA) / I_r. So does a plain string that is asked to be a rod.
TEST_CASE("a rod without bare ends has the closed form's partials", "[string][rod]") {
  for (const int note : {21, 36, 60, 96}) {
    const bdsm::StringPhysics s = without_bare_ends(table_string(note));
    const double d = s.core_diameter_m, L = s.length_m, area = 0.25 * kPi * d * d;
    const double mu = bdsm::string_mu(s), kga = 0.9 * s.shear_pa * area;
    const double ei = s.youngs_pa * area * d * d / 16.0 * (1.0 + s.winding_stiffens);
    // The copper wire's diameter w, from (pi^2 / 4) w (d + w) = its mass per length over its density.
    const double wire = 0.5 * (std::sqrt(d * d + 16.0 * s.winding_mass_kg_m / (kPi * kPi * 8920.0)) - d);
    const double ring = 0.5 * (d + wire);
    const double turning = s.density_kg_m3 * area * d * d / 16.0 +
                           s.winding_mass_kg_m * (ring * ring / 2.0 + 3.0 * wire * wire / 32.0);
    CHECK(off(bdsm::string_end_mass_kg(s), mu * L / 3.0 + turning / L) < 1e-14);
    double worst_f = 0.0, worst_m = 0.0;
    for (int n = 1; n <= 96 && bdsm::string_mode_freq(s, n) < 16000.0; ++n) {
      const double k = n * kPi / L;
      const double a = (s.tension_n + kga) * k * k / mu, b = (ei * k * k + kga) / turning;
      const double cc = kga * k * kga * k / (mu * turning);
      // The roots' product over the larger one; a b - cc without its canceling part, (kGA k)^2 / (mu I_r).
      const double product = k * k * ((s.tension_n + kga) * ei * k * k + s.tension_n * kga) / (mu * turning);
      const double w2 = 2.0 * product / (a + b + std::sqrt((a - b) * (a - b) + 4.0 * cc));
      const double turn = mu * (a - w2) / (kga * k);  // Theta / U
      const bdsm::StringPartial p = bdsm::string_partial(s, n);
      worst_f = std::fmax(worst_f, std::fabs(bdsmtest::cents(p.freq_hz, std::sqrt(w2) / (2.0 * kPi))));
      worst_m = std::fmax(worst_m, off(p.mass_kg, 0.5 * L * (mu + turning * turn * turn)));
      worst_m = std::fmax(worst_m, off(p.boundary_kg, (n % 2 == 1 ? 1.0 : -1.0) * mu * L / (n * kPi)));
      worst_m = std::fmax(worst_m, off(p.wave, n * kPi));
      CHECK(p.phase == 0.0);
      CHECK(p.freq_hz == bdsm::string_mode_freq(s, n));
      CHECK(p.decay_per_s == bdsm::string_mode_decay(s, n));
    }
    INFO("MIDI " << note << ": " << worst_f << " cents, masses and pulls " << worst_m);
    CHECK(worst_f < 1e-9);
    CHECK(worst_m < 1e-11);
  }
}

// A wire without stiffness, whose slices still turn: in either part k^2 = w^2 mu / (T - w^2 I_r), and at the
// joint y and the force (T - w^2 I_r) y' go on evenly. So the bare end's own phase k_c a becomes phi with
// tan(phi) = tan(k_c a) / r, r^2 = mu_c (T - w^2 I_c) / (mu (T - w^2 I_r)), the angles on the same branch.
// (The dying waves are then as short as nothing, and cosh(e_c a) overflows, which must not matter.) With
// unequal ends.
TEST_CASE("bare ends of a limp wire shift the wave as two densities do", "[string][rod]") {
  bdsm::StringPhysics s = table_string(21);
  s.youngs_pa = 1.0;    // no bending
  s.shear_pa = 7.9e18;  // no shear
  s.winding_stiffens = 0.0;
  s.bare_near_m = 0.021;
  s.bare_bridge_m = 0.034;
  const double d = s.core_diameter_m, mu = bdsm::string_mu(s), mu_c = s.density_kg_m3 * 0.25 * kPi * d * d;
  const double L = s.length_m, turning_c = mu_c * d * d / 16.0;
  // I_r of the wound part, from what the rod without bare ends weighs on the bridge beyond mu L / 3.
  const double turning = L * (bdsm::string_end_mass_kg(without_bare_ends(s)) - mu * L / 3.0);
  double worst = 0.0;
  for (int n = 1; n <= 96; ++n) {
    const bdsm::StringPartial p = bdsm::string_partial(s, n);
    const double w = 2.0 * kPi * p.freq_hz;
    const double wound_n = s.tension_n - w * w * turning, core_n = s.tension_n - w * w * turning_c;
    const double k = w * std::sqrt(mu / wound_n), k_c = w * std::sqrt(mu_c / core_n);
    const double r = std::sqrt(mu_c * core_n / (mu * wound_n));
    double phases = k * (L - s.bare_near_m - s.bare_bridge_m);
    for (const double a : {s.bare_near_m, s.bare_bridge_m})
      phases += std::atan2(std::sin(k_c * a), r * std::cos(k_c * a));
    worst = std::fmax(worst, std::fabs(phases / (n * kPi) - 1.0));
    CHECK(off(p.wave, k * L) < 1e-9);
    CHECK(p.mass_kg > 0.0);
    CHECK(std::isfinite(p.boundary_kg));
  }
  INFO("furthest from n half waves: " << worst);
  CHECK(worst < 1e-9);
}

// The straight line x / L that a moving bridge pulls the string into is a sum over all partials, each with
// the weight M_qb,n / m_n. So the partials' M_qb,n^2 / m_n add up to the end's mass, and M_qb,n y_n(x) / m_n
// to x: the first sum rises to within a thousandth of 97 g, the second, which only settles slowly, to its
// mean.
TEST_CASE("the partials of a string with bare ends weigh on the bridge what the string does",
          "[string][rod]") {
  for (const int note : {21, 24, 28, 36, 40}) {
    bdsm::StringPhysics s = table_string(note);
    REQUIRE(s.rod);
    REQUIRE(s.bare_near_m > 0.015);
    s.max_modes = 1000;
    const int count = bdsm::string_mode_count(s, 48000.0);
    CHECK(count > 100);
    const double x = 0.3;
    double mass = 0.0, line = 0.0, mean = 0.0;
    for (int n = 1; n <= count; ++n) {
      const bdsm::StringPartial p = bdsm::string_partial(s, n);
      CHECK((p.boundary_kg > 0.0) == (n % 2 == 1));
      mass += p.boundary_kg * p.boundary_kg / p.mass_kg;
      line += p.boundary_kg / p.mass_kg * std::sin(p.wave * x + p.phase);
      if (n > count / 2) mean += line / (count - count / 2);
    }
    INFO("MIDI " << note << ": " << 1e3 * mass << " g of " << 1e3 * bdsm::string_end_mass_kg(s) << ", "
                 << mean);
    CHECK(mass < bdsm::string_end_mass_kg(s));
    CHECK(mass > 0.998 * bdsm::string_end_mass_kg(s));
    CHECK(std::fabs(mean - x) < 1e-3);
    // The string wound from pin to pin weighs some 4% more there.
    const double wound = bdsm::string_end_mass_kg(without_bare_ends(s)) / bdsm::string_end_mass_kg(s) - 1.0;
    CHECK(wound > 0.03);
    CHECK(wound < 0.05);
  }
}

// A little more tension raises omega_n^2 by dT kappa_n / m_n (Rayleigh), kappa_n the integral of y'^2. The
// winding's loss is half of omega_n delta_w times the tension's share of the stiffness, T kappa_n / (m_n
// omega_n^2): so what that constant alone adds to a decay is (delta_w / 2) (T / omega_n) d(omega_n^2) / dT,
// taken here from two tensions. And the ends take what the partial's pull on them gives.
TEST_CASE("a rod's losses follow its stretch and its pull", "[string][rod]") {
  for (const int note : {21, 28, 40}) {
    bdsm::StringPhysics s = table_string(note);
    REQUIRE(s.loss_law);
    for (const int n : {1, 9, 40, 90}) {
      const bdsm::StringPartial p = bdsm::string_partial(s, n);
      const double w = 2.0 * kPi * p.freq_hz;
      bdsm::StringPhysics x = s;
      x.loss_winding = 0.0;
      const double rub = p.decay_per_s - bdsm::string_mode_decay(x, n);
      const double step = 1e-4;
      const auto square = [&](double tension_n) {
        bdsm::StringPhysics y = s;
        y.tension_n = tension_n;
        const double v = 2.0 * kPi * bdsm::string_mode_freq(y, n);
        return v * v;
      };
      const double slope =
          (square(s.tension_n * (1.0 + step)) - square(s.tension_n * (1.0 - step))) / (2.0 * step);
      INFO("MIDI " << note << " partial " << n);
      CHECK(off(rub, 0.5 * s.loss_winding * slope / w) < 1e-6);

      x = s;
      x.loss_ends_m_n = 0.0;
      const double ends = p.decay_per_s - bdsm::string_mode_decay(x, n);
      CHECK(off(ends, 0.5 * w * w * w * s.loss_ends_m_n * p.boundary_kg * p.boundary_kg / p.mass_kg) < 1e-9);
      // The two fitted numbers do as they do on any string.
      x = s;
      x.loss_law = false;
      CHECK(off(bdsm::string_mode_decay(x, n), x.b1 + x.b2 * w * w) < 1e-14);
    }
  }
}

// A string's pitch is that of its first partial. A rod's comes from the rod's equations, so the tuning has to
// ask them and not the formula: the piano's wound strings stand on their keys' pitches, and a detuned one is
// off by as many cents as were asked for. By the formula the 40th partial would be over a cent away.
TEST_CASE("a rod is tuned and detuned by its own first partial", "[string][rod][tuning]") {
  for (int note = 21; note <= 40; ++note) {
    const bdsm::StringPhysics s = table_string(note);
    INFO("MIDI " << note);
    REQUIRE(s.rod);
    CHECK(off(bdsm::string_mode_freq(s, 1), bdsm::midi_note_hz(note)) < 1e-13);
    // The same string by the formula would be cents away from where it is.
    bdsm::StringPhysics thin = without_bare_ends(s);
    thin.rod = false;
    thin.winding_stiffens = 0.0;
    CHECK(std::fabs(bdsmtest::cents(bdsm::string_mode_freq(thin, 40), bdsm::string_mode_freq(s, 40))) > 1.0);
    for (const double c : {-1200.0, -100.0, -1.0, 0.3, 1.0, 100.0, 1200.0}) {
      INFO("cents " << c);
      const bdsm::StringPhysics d = bdsm::string_detuned(s, c);
      CHECK(std::fabs(bdsmtest::cents(bdsm::string_mode_freq(d, 1), bdsm::string_mode_freq(s, 1)) - c) <
            1e-9);
      // All else is the same string: a rod at another tension, with all of that rod's partials.
      bdsm::StringPhysics same = s;
      same.tension_n = d.tension_n;
      CHECK(bdsm::string_mode_freq(d, 40) == bdsm::string_mode_freq(same, 40));
      CHECK(d.rod);
      CHECK(d.bare_near_m == s.bare_near_m);
    }
    CHECK(bdsm::string_detuned(s, 0.0).tension_n == s.tension_n);
  }
  // No tension brings it so low: bending alone has the first partial above it.
  CHECK_FALSE(bdsm::string_tension_for_f1(table_string(21), 0.1) > 0.0);
}

// Nothing in the engine changes a tension while a note sounds. A plan made with other tensions, as every
// change of tuning makes one, has the rods of those tensions, not the formula's partials.
TEST_CASE("a piano planned at other tensions has the rods of those tensions", "[string][rod][tuning]") {
  bdsm::PianoSpec spec = bdsm::default_piano_spec(48000.0);
  for (int k = 0; k < 20; ++k)
    for (bdsm::StringPhysics& s : spec.keys[k].key.strings) s.tension_n *= std::exp2((k - 10) / 6.0);
  REQUIRE(bdsm::invalid_field(spec, nullptr) == nullptr);
  bdsm::HeapArena arena(bdsm::PianoStringTable::required_bytes(spec));
  bdsm::PianoStringTable table;
  REQUIRE(bdsm::make_piano_strings(spec, arena, table) == bdsm::Status::ok);
  for (int k = 0; k < 20; ++k) {
    const bdsm::StringKeySpec& key = spec.keys[k].key;
    for (int i = 0; i < key.unison; ++i)
      for (int pol = 0; pol < 2; ++pol) {
        const bdsm::StringPhysics s = bdsm::StringKey<double>::polarized(key, i, pol);
        const bdsm::PianoString& row = table.at(k, i, pol);
        INFO("key " << k << ", string " << i << ", " << (pol == 0 ? "vertical" : "horizontal"));
        REQUIRE(s.rod);
        REQUIRE(row.modes() > 40);
        CHECK(row.freq_hz[39] == bdsm::string_mode_freq(s, 40));
        const double thin =
            40.0 * bdsm::string_f0(s) * std::sqrt(1.0 + 1600.0 * bdsm::string_inharmonicity(s));
        CHECK(std::fabs(bdsmtest::cents(row.freq_hz[39], thin)) > 5.0);
      }
  }
}

// A bank gets as many modes as there are partials below the limit. string_mode_count finds a rod's by
// halving; here they are counted one by one, and it must be the same number, whether the limit ends the
// count, the cap or the rod itself, which has no partials above some frequency.
TEST_CASE("a rod keeps the partials below the limit, no more and no fewer", "[string][rod]") {
  for (const int note : {21, 28, 40}) {
    for (const int most : {1, 2, 95, 96, 1000}) {
      for (const double fs : {60.0, 8000.0, 44100.0, 48000.0, 96000.0}) {
        bdsm::StringPhysics s = table_string(note);
        s.max_modes = most;
        const double limit = std::fmin(s.max_freq_hz, 0.45 * fs);
        int count = 0;
        while (count < most && bdsm::string_mode_freq(s, count + 1) < limit) ++count;
        INFO("MIDI " << note << ", at most " << most << " at " << fs << " Hz");
        CHECK(bdsm::string_mode_count(s, fs) == count);
      }
    }
  }
  // Above the frequency at which the slices no longer follow there is no such partial, and no mode.
  bdsm::StringPhysics s = table_string(21);
  CHECK(std::isnan(bdsm::string_mode_freq(s, 1000000)));
  s.max_modes = std::numeric_limits<int>::max();
  s.max_freq_hz = std::numeric_limits<double>::infinity();
  const int all = bdsm::string_mode_count(s, 1e9);
  CHECK(all > 500);
  CHECK(std::isfinite(bdsm::string_mode_freq(s, all)));
  CHECK_FALSE(std::isfinite(bdsm::string_mode_freq(s, all + 1)));
}

// Strings no maker winds: a tenth of a metre to three metres long, copper up to twice as thick as its core or
// none, up to 45% of the length bare at either end. What holds for every string holds for them: each partial
// lies above the one before, pulls the bridge the other way, and all together weigh on it less than the
// string does; the tension follows from the first partial, and the mode count from all of them.
TEST_CASE("random rods have partials that rise, alternate and never outweigh the string",
          "[string][rod][fuzz]") {
  std::mt19937_64 rng(0xBA4E);
  const auto between = [&](double lo, double hi) {
    return std::uniform_real_distribution<double>(lo, hi)(rng);
  };
  int partials = 0;
  for (int i = 0; i < 400; ++i) {
    bdsm::StringPhysics s;
    s.rod = true;
    s.length_m = std::exp(between(std::log(0.1), std::log(3.0)));
    s.core_diameter_m = between(0.3e-3, 2.0e-3);
    s.youngs_pa = between(5e10, 2.5e11);
    s.shear_pa = between(2e10, 1e11);
    const double wire = between(0.0, 1.0) < 0.2 ? 0.0 : s.core_diameter_m * between(0.1, 2.0);
    s.winding_mass_kg_m = bdsm::kWindingKgM3 * 0.25 * kPi * kPi * wire * (s.core_diameter_m + wire);
    s.winding_stiffens = between(0.0, 2.0);
    s.bare_near_m = between(0.0, 1.0) < 0.2 ? 0.0 : between(0.0, 0.45) * s.length_m;
    s.bare_bridge_m = between(0.0, 1.0) < 0.2 ? s.bare_near_m : between(0.0, 0.45) * s.length_m;
    const double stress_pa = std::exp(between(std::log(5e7), std::log(2e9)));
    s.tension_n = stress_pa * 0.25 * kPi * s.core_diameter_m * s.core_diameter_m;
    s.loss_law = true;
    s.max_modes = 200;
    INFO("string " << i << ": L " << s.length_m << ", d " << s.core_diameter_m << ", copper " << wire
                   << ", bare " << s.bare_near_m << " and " << s.bare_bridge_m << ", T " << s.tension_n);
    REQUIRE(bdsm::string_physics_valid(s));
    double below = 0.0, mass = 0.0;
    int count = 0;
    bool good = true;
    for (int n = 1; n <= s.max_modes; ++n) {
      const bdsm::StringPartial p = bdsm::string_partial(s, n);
      if (!(p.freq_hz < 16000.0)) break;
      ++count;
      good = good && p.freq_hz > below && p.mass_kg > 0.0 && p.decay_per_s > 0.0 &&
             std::isfinite(p.decay_per_s) && (p.boundary_kg > 0.0) == (n % 2 == 1) && std::isfinite(p.wave) &&
             std::isfinite(p.phase);
      below = p.freq_hz;
      mass += p.boundary_kg * p.boundary_kg / p.mass_kg;
    }
    partials += count;
    CHECK(good);
    CHECK(mass < bdsm::string_end_mass_kg(s));
    CHECK(bdsm::string_mode_count(s, 48000.0) == count);
    CHECK(off(bdsm::string_tension_for_f1(s, bdsm::string_mode_freq(s, 1)), s.tension_n) < 1e-9);
  }
  CHECK(partials > 10000);
}

// The plain strings are the formula's until milestone 4, to the bit, whatever the rod does. Written with the
// engine's own multiply-add, which rounds once or twice as the processor has it (fp.hpp).
TEST_CASE("the plain strings keep the formula's bits, and only the wound ones are rods",
          "[string][rod][tables]") {
  int plain = 0;
  for (int note = 21; note <= 108; ++note) {
    const bdsm::StringKeySpec key = bdsm::default_piano_key(note, 48000.0);
    INFO("MIDI " << note);
    CHECK(key.strings[0].rod == (note < bdsm::first_treble_note()));
    CHECK(key.strings[0].rod == (key.strings[0].winding_mass_kg_m > 0.0));
    CHECK(key.strings[0].youngs_pa == 202e9);  // one steel for all, cores too
    if (key.strings[0].rod) continue;
    for (int i = 0; i < key.unison; ++i) {
      ++plain;
      const bdsm::StringPhysics s = bdsm::StringKey<double>::polarized(key, i, 1);
      const double B = bdsm::string_inharmonicity(s), mu = bdsm::string_mu(s);
      bool same = bdsm::string_end_mass_kg(s) == mu * s.length_m / 3.0;
      for (int n = 1; n <= bdsm::string_mode_count(s, 48000.0); ++n) {
        const bdsm::StringPartial p = bdsm::string_partial(s, n);
        const double nn = n;
        same = same && p.freq_hz == nn * bdsm::string_f0(s) * std::sqrt(bdsm::fmadd(B * nn, nn, 1.0));
        same = same && p.mass_kg == 0.5 * mu * s.length_m && p.wave == n * kPi && p.phase == 0.0;
        same = same && p.boundary_kg == mu * s.length_m * (n % 2 == 1 ? 1.0 : -1.0) / (n * kPi);
        same = same && p.decay_per_s == bdsm::string_mode_decay(s, n);
      }
      CHECK(same);
    }
  }
  CHECK(plain == 204);
}

// A rod's partial is one sine only where the copper lies. So a hammer, a felt or a pickup may stand there and
// nowhere else: a string and a key refuse a place on the bare core, and the string keeps what it had.
TEST_CASE("nothing touches a rod where its shape is another", "[string][rod]") {
  const bdsm::StringPhysics s = table_string(21);
  const double bare = s.bare_near_m / s.length_m;
  CHECK(bdsm::string_span_wound(s, 0.5, 0.5 - 1.01 * bare));
  CHECK_FALSE(bdsm::string_span_wound(s, 0.5, 0.5 - 0.99 * bare));
  CHECK_FALSE(bdsm::string_span_wound(s, 0.99 * bare, 0.0));
  CHECK_FALSE(bdsm::string_span_wound(s, 1.0 - 0.99 * bare, 0.0));
  CHECK_FALSE(bdsm::string_span_wound(s, std::nan(""), 0.0));

  // A bank and a string refuse such a port and keep what they had.
  bdsm::HeapArena heap(1 << 20);
  bdsm::CBString<double> str;
  REQUIRE(str.init(heap, 96, 1, 48000.0) == bdsm::Status::ok);
  const double good[1] = {0.12}, near[1] = {0.9 * bare}, far[1] = {1.0 - 0.9 * bare};
  CHECK(bdsm::configure_cb_string(str, s, near, 48000.0) == bdsm::Status::invalid_argument);
  CHECK(bdsm::configure_cb_string(str, s, far, 48000.0) == bdsm::Status::invalid_argument);
  REQUIRE(bdsm::configure_cb_string(str, s, good, 48000.0) == bdsm::Status::ok);
  const double weight = str.bank().weight(0, 7);
  const double reaching = 2.0 * (0.12 - 0.9 * bare) * s.length_m;  // a felt over the copper's end
  CHECK(bdsm::set_span_port(str, s, 0, 0.12, reaching) == bdsm::Status::invalid_argument);
  CHECK(bdsm::set_loss_span_port(str, s, 0, 0.12, reaching) == bdsm::Status::invalid_argument);
  CHECK(str.bank().weight(0, 7) == weight);
  CHECK(bdsm::damper_c_for_t60(s, 0.12, reaching, 0.5) == 0.0);
  CHECK(bdsm::damper_c_for_t60(s, 0.12, 0.06, 0.5) > 0.0);

  // So does a key, by name.
  const bdsm::StringKeySpec key = bdsm::default_piano_key(21, 48000.0);
  using Key = bdsm::StringKey<double>;
  REQUIRE(Key::invalid_field(key) == nullptr);
  bdsm::StringKeySpec k = key;
  k.pickup_position = 0.9 * bare;
  CHECK(std::string_view(Key::invalid_field(k)) == "pickup_position");
  k = key;
  k.hammer.strike_position = 0.9 * bare;
  k.hammer.width_m = 0.0;
  CHECK(std::string_view(Key::invalid_field(k)) == "hammer.width_m");
  k = key;
  k.damper = bdsm::default_piano_damper(21);
  REQUIRE(Key::invalid_field(k) == nullptr);
  k.damper.width_m = reaching;
  CHECK(std::string_view(Key::invalid_field(k)) == "damper");
}

// A string with a number that no string can have is refused, and the refusal names the field, so that whoever
// makes a table sees which number is wrong. Every field is spoiled, on the string that reads it: a thin wire
// by the formula, a wire with the loss law, and a rod.
TEST_CASE("a field that no string can have is refused by its name", "[string][rod]") {
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  constexpr double kInfinite = std::numeric_limits<double>::infinity();
  bdsm::StringPhysics s;
  // s is a string that can be; `edit` spoils a copy of it, and the check must say `name`.
  const auto refused = [&s](const char* name, auto edit) {
    INFO(name);
    REQUIRE(bdsm::invalid_field(s) == nullptr);
    bdsm::StringPhysics spoiled = s;
    edit(spoiled);
    const char* const field = bdsm::invalid_field(spoiled);
    REQUIRE(field != nullptr);
    CHECK(std::string_view(field) == name);
    CHECK_FALSE(bdsm::string_physics_valid(spoiled));
  };

  // 1. A thin wire.
  refused("length_m", [](auto& x) { x.length_m = 0.0; });
  refused("length_m", [](auto& x) { x.length_m = kInfinite; });
  refused("core_diameter_m", [](auto& x) { x.core_diameter_m = -1e-3; });
  refused("density_kg_m3", [](auto& x) { x.density_kg_m3 = kNan; });
  refused("youngs_pa", [](auto& x) { x.youngs_pa = -2e11; });
  refused("tension_n", [](auto& x) { x.tension_n = 0.0; });
  refused("winding_mass_kg_m", [](auto& x) { x.winding_mass_kg_m = -1e-3; });
  refused("mu", [](auto& x) { x.core_diameter_m = 0.0; });    // neither core nor winding: it weighs nothing
  refused("mu", [](auto& x) { x.core_diameter_m = 1e200; });  // it weighs more than a double can say
  refused("b1", [](auto& x) { x.b1 = -0.1; });
  refused("b2", [](auto& x) { x.b2 = kNan; });
  refused("max_freq_hz", [](auto& x) { x.max_freq_hz = 0.0; });
  refused("max_freq_hz", [](auto& x) { x.max_freq_hz = kNan; });
  refused("max_modes", [](auto& x) { x.max_modes = 0; });
  // What only a rod has: the formula would pass over it in silence.
  refused("winding_stiffens", [](auto& x) { x.winding_stiffens = 0.1; });
  refused("bare_near_m", [](auto& x) { x.bare_near_m = 0.01; });
  refused("bare_bridge_m", [](auto& x) { x.bare_bridge_m = 0.01; });
  // What such a wire does not read may hold anything, and its partials need no upper limit.
  s.loss_q = 0.0;
  s.shear_pa = 0.0;
  s.max_freq_hz = kInfinite;
  CHECK(bdsm::string_physics_valid(s));

  // 2. The loss law, on a wire with a winding, which gives it a weight even where its core has none.
  s = bdsm::StringPhysics{};
  s.loss_law = true;
  s.winding_mass_kg_m = 1e-3;
  refused("density_kg_m3", [](auto& x) { x.density_kg_m3 = 0.0; });
  refused("loss_q", [](auto& x) { x.loss_q = 0.0; });
  refused("loss_q", [](auto& x) { x.loss_q = kInfinite; });
  refused("loss_bending", [](auto& x) { x.loss_bending = -1e-5; });
  refused("loss_winding", [](auto& x) { x.loss_winding = kNan; });
  refused("loss_ends_m_n", [](auto& x) { x.loss_ends_m_n = -1e-9; });

  // 3. A rod: A0's string, without the loss law, which would find a missing density before the rod does.
  s = table_string(21);
  REQUIRE(s.rod);
  s.loss_law = false;
  refused("core_diameter_m", [](auto& x) { x.core_diameter_m = 0.0; });
  refused("density_kg_m3", [](auto& x) { x.density_kg_m3 = 0.0; });
  refused("youngs_pa", [](auto& x) { x.youngs_pa = 0.0; });
  refused("shear_pa", [](auto& x) { x.shear_pa = 0.0; });
  refused("shear_pa", [](auto& x) { x.shear_pa = kNan; });
  refused("winding_stiffens", [](auto& x) { x.winding_stiffens = -0.1; });
  refused("winding_stiffens", [](auto& x) { x.winding_stiffens = kNan; });
  refused("bare_near_m", [](auto& x) { x.bare_near_m = -1e-3; });
  refused("bare_bridge_m", [](auto& x) { x.bare_bridge_m = kNan; });
  refused("bare_bridge_m",
          [](auto& x) { x.bare_near_m = x.length_m - x.bare_bridge_m; });  // nothing is wound
  refused("winding_stiffens", [](auto& x) { x.rod = false; });
  // Any string may be a rod, a plain one too.
  CHECK(bdsm::string_physics_valid(without_bare_ends(table_string(60))));
}
