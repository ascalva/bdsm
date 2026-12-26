// -- Tests / Board stand-in: a ribbed, crowned plate, and the piano's board that is made of it --------------
// OBJECT:    orthotropic_plate.hpp (the modes of a plate that rests on its edges, how dense they lie, their
//            means along a line, their sound far away) and board_standin.hpp (the bridges on that plate:
//            where each key lands, what each piece of a bridge feels, what stands for the modes above the
//            cap, what the microphones hear).
// INVARIANT: a closed form agrees with the integral it stands for; no mode below the cap is missing; every
//            key has a place inside the rim; the board only takes energy; what no board can be is refused.
// ENFORCED:  by itself. tests/python/test_board_standin.py holds the same description against the Python
//            reference.
// SEE:       ADR-0002, 5.1 to 5.7 and step I5 (the stand-in and its numbers); ADR-0012, Appendix D (what
//            the plate's stiffness was taken from); spruce_fixture.hpp (the board before that).
//
// Why it matters. Everything here is computed from formulas while the piano is built, and then heard with
// every note. A wrong sign or a missing mode would not stop anything; it would only sound a little different.
// So each formula is met by a second way to the same number: an integral done by a rule of its own
// (gauss01), a count, a difference in place of a derivative, or a balance of energy.

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <random>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/la/dense.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/orthotropic_plate.hpp"
#include "bdsm/rt/arena.hpp"

#include "spruce_fixture.hpp"

namespace {

constexpr double kPi = 3.14159265358979323846;

/// A board with the memory it lies in, made from `spec`, with room for `extra` more modes.
struct OwnedBoard {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::BoardStandin d;
  bdsm::Status status = bdsm::Status::not_ready;
  explicit OwnedBoard(const bdsm::BoardStandinSpec& spec, int extra = 0) {
    arena = std::make_unique<bdsm::HeapArena>(bdsm::board_standin_bytes(spec, extra));
    status = bdsm::board_standin_alloc(spec, *arena, d, extra);
    if (status == bdsm::Status::ok) status = bdsm::board_standin_generate(spec, d);
  }
};

/// The integral of f over [0, 1]: Gauss and Legendre's rule with 5 points in each of `panels` equal panels.
template <class F>
double gauss01(F&& f, int panels) {
  static constexpr double x[5] = {-0.9061798459386640, -0.5384693101056831, 0.0, 0.5384693101056831,
                                  0.9061798459386640};
  static constexpr double w[5] = {0.2369268850561891, 0.4786286704993665, 0.5688888888888889,
                                  0.4786286704993665, 0.2369268850561891};
  double sum = 0.0;
  const double h = 1.0 / panels;
  for (int p = 0; p < panels; ++p)
    for (int k = 0; k < 5; ++k) sum += 0.5 * h * w[k] * f((p + 0.5 * (x[k] + 1.0)) * h);
  return sum;
}

}  // namespace

// Each mode's frequency is taken apart into what the bending gives and what the crown adds, and put together
// again. That none is missing below the cap, the next mode of every row shows: it lies above.
TEST_CASE("plate modes: closed form, order, cap and crown", "[board]") {
  const bdsm::OrthotropicPlateSpec p;
  bdsm::PlateRigidities r;
  REQUIRE(bdsm::plate_rigidities(p, r) == bdsm::Status::ok);
  const int n = bdsm::plate_mode_count(p, p.max_freq_hz);
  // ADR-0002 8.3, row B18, as amended on 2026-12-23: 81 modes up to 1.5 kHz, 0.054 per Hz, an upright's
  // density (0.05 to 0.06 below 1 kHz: ADR-0012, Appendix D).
  CHECK(n == 81);
  std::vector<bdsm::PlateMode> modes(static_cast<std::size_t>(n));
  int count = 0;
  REQUIRE(bdsm::plate_modes(p, p.max_freq_hz, modes, count) == bdsm::Status::ok);
  REQUIRE(count == n);
  // The crown lifts the lowest mode above A0 (27.5 Hz); measured 42.7 Hz.
  CHECK(modes[0].freq_hz > 27.5);
  std::set<std::pair<int, int>> seen;
  const double crown_hz = std::sqrt(r.crown_omega2) / (2.0 * kPi);
  for (int k = 0; k < count; ++k) {
    const bdsm::PlateMode& m = modes[static_cast<std::size_t>(k)];
    CHECK(seen.insert({m.i, m.j}).second);
    if (k > 0) CHECK(modes[static_cast<std::size_t>(k) - 1].freq_hz <= m.freq_hz);
    CHECK(m.freq_hz <= p.max_freq_hz);
    CHECK(m.kx_rad_m == m.i * kPi / p.length_x_m);
    const double kx2 = m.kx_rad_m * m.kx_rad_m;
    const double ky2 = m.ky_rad_m * m.ky_rad_m;
    const double wb2 =
        (r.dx_n_m * kx2 * kx2 + 2.0 * r.hc_n_m * kx2 * ky2 + r.dy_n_m * ky2 * ky2) / r.rho_h_kg_m2;
    const double f_bend = std::sqrt(wb2) / (2.0 * kPi);
    CHECK(std::fabs(m.freq_hz * m.freq_hz - (f_bend * f_bend + crown_hz * crown_hz)) <=
          1e-9 * m.freq_hz * m.freq_hz);
    CHECK(std::fabs(m.decay_per_s - 0.5 * p.loss_factor * 2.0 * kPi * m.freq_hz) <= 1e-12 * m.decay_per_s);
    CHECK(m.mass_kg == r.mass_kg / 4.0);
  }
  // No mode below the cap is missing: the next (i, j) beyond each row's last is above it.
  for (int i = 1; i <= modes.back().i + 1; ++i) {
    int jmax = 0;
    for (const auto& m : modes)
      if (m.i == i) jmax = std::max(jmax, m.j);
    const double f_next =
        std::sqrt(bdsm::plate_mode_omega2(r, i * kPi / p.length_x_m, (jmax + 1) * kPi / p.width_y_m)) /
        (2.0 * kPi);
    CHECK(f_next > p.max_freq_hz);
  }
  // A span that is too small reports the count it needed.
  std::vector<bdsm::PlateMode> small(10);
  int need = 0;
  CHECK(bdsm::plate_modes(p, p.max_freq_hz, small, need) == bdsm::Status::invalid_argument);
  CHECK(need == n);

  bdsm::OrthotropicPlateSpec flat = p;
  flat.crown_radius_m = 0.0;
  REQUIRE(bdsm::plate_modes(flat, flat.max_freq_hz, modes, count) == bdsm::Status::ok);
  CHECK(modes[0].i == 1);
  CHECK(modes[0].j == 1);
  CHECK(modes[0].freq_hz < 27.5);  // 24.0 Hz: below A0 without the crown
}

// Some tests compare with numbers that were measured on an older board. Those are only worth something while
// the fixture still makes that board.
TEST_CASE("the spruce fixture is the board that ADR-0002's tables were made on", "[board]") {
  // spruce_fixture.hpp: the stand-in as it was until 2026-12-23. PROGRESS.md's entry for step I5 has its
  // numbers: 227 modes up to 1.5 kHz, the lowest at 36.4 Hz, R 378.9 kg/s; C4's b1 was 0.5 per second.
  const bdsm::BoardStandinSpec s = bdsmtest::spruce_standin();
  const OwnedBoard ob(s);
  REQUIRE(ob.status == bdsm::Status::ok);
  CHECK(ob.d.modes == 227);
  CHECK(std::fabs(ob.d.mode[0].freq_hz - 36.45) < 0.01);
  CHECK(std::fabs(ob.d.resistance_kg_s - 378.9) < 0.05);
  const bdsm::BridgeKeySpec c4 = bdsmtest::spruce_bridge_key(60, 48000.0);
  for (const bdsm::StringPhysics& sp : c4.key.strings) CHECK(sp.b1 == 0.5);
  // Its strings: 234 of them, F#2 the last wound one, C3's 1.02 m long, each in tune as the piano's are.
  int strings = 0;
  for (int k = 0; k < bdsm::kBoardKeys; ++k) {
    const bdsm::StringKeySpec key = bdsmtest::old_piano_key(bdsm::kBoardLowestNote + k, 48000.0);
    strings += key.unison;
    CHECK((key.strings[0].winding_mass_kg_m > 0.0) == (key.midi_note <= 42));
    CHECK(std::fabs(bdsm::string_mode_freq(key.strings[0], 1) / bdsm::midi_note_hz(key.midi_note) - 1.0) <
          1e-12);
    CHECK(s.bridges.key_length_m[k] == key.strings[0].length_m);
  }
  CHECK(strings == 234);
  CHECK(std::fabs(bdsmtest::old_piano_key(48, 48000.0).strings[0].length_m - 1.02) < 1e-12);
}

// A plate with a number that no plate can have is refused, the refusal names the field, and none of the
// functions computes anything from it. Every field is spoiled.
TEST_CASE("plate spec validation", "[board]") {
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  constexpr double kInfinite = std::numeric_limits<double>::infinity();
  CHECK(bdsm::invalid_field(bdsm::OrthotropicPlateSpec{}) == nullptr);
  CHECK(bdsm::validate(bdsm::OrthotropicPlateSpec{}) == bdsm::Status::ok);
  const auto refused = [](const char* name, auto edit) {
    INFO(name);
    bdsm::OrthotropicPlateSpec p;
    edit(p);
    const char* const field = bdsm::invalid_field(p);
    REQUIRE(field != nullptr);
    CHECK(std::string_view(field) == name);
    bdsm::PlateRigidities r;
    CHECK(bdsm::validate(p) == bdsm::Status::invalid_argument);
    CHECK(bdsm::plate_rigidities(p, r) == bdsm::Status::invalid_argument);
    CHECK(bdsm::plate_mode_count(p, 1500.0) == -1);
    CHECK(bdsm::plate_modal_density(p) == 0.0);
  };
  refused("length_x_m", [](auto& p) { p.length_x_m = -1.0; });
  refused("width_y_m", [](auto& p) { p.width_y_m = kInfinite; });
  refused("thickness_m", [](auto& p) { p.thickness_m = 0.0; });
  refused("density_kg_m3", [](auto& p) { p.density_kg_m3 = 0.0; });
  refused("youngs_x_pa", [](auto& p) { p.youngs_x_pa = 0.0; });
  refused("youngs_y_pa", [](auto& p) { p.youngs_y_pa = kNan; });
  refused("shear_xy_pa", [](auto& p) { p.shear_xy_pa = -4.9e9; });
  refused("poisson_xy", [](auto& p) { p.poisson_xy = -0.1; });
  refused("poisson_xy", [](auto& p) {  // nu_xy nu_yx = 1: a wood that would not resist being bent
    p.youngs_y_pa = p.youngs_x_pa;
    p.poisson_xy = 1.0;
  });
  refused("rib_stiffness_factor", [](auto& p) { p.rib_stiffness_factor = 0.0; });
  refused("rib_mass_factor", [](auto& p) { p.rib_mass_factor = kNan; });
  refused("crown_radius_m", [](auto& p) { p.crown_radius_m = -1.0; });
  refused("crown_modulus_pa", [](auto& p) { p.crown_modulus_pa = 0.0; });
  refused("loss_factor", [](auto& p) { p.loss_factor = -0.01; });
  refused("max_freq_hz", [](auto& p) { p.max_freq_hz = kInfinite; });
}

// How many modes there are in each hertz, by three other ways: the integral by another rule, the textbook's
// formula for a plate that is as stiff across as along, and the modes themselves, counted above the cap.
TEST_CASE("modal density: general orthotropic integral, isotropic limit, the count above f_N", "[board]") {
  const bdsm::OrthotropicPlateSpec p;
  bdsm::PlateRigidities r;
  REQUIRE(bdsm::plate_rigidities(p, r) == bdsm::Status::ok);
  // Independent quadrature of the same integral.
  const double integral = gauss01(
      [&](double t) { return 0.5 * kPi / std::sqrt(bdsm::plate_stiffness_at(r, 0.5 * kPi * t)); }, 400);
  const double n_ref = p.length_x_m * p.width_y_m / kPi * std::sqrt(r.rho_h_kg_m2) * integral;
  const double n = bdsm::plate_modal_density(p);
  CHECK(std::fabs(n - n_ref) <= 1e-12 * n_ref);
  // ADR-0002 9.3.2: n f_N predicts the modes between f_N and 2 f_N within 5% (measured 235
  // against 242.6, -3.1%).
  const int in_band =
      bdsm::plate_mode_count(p, 2.0 * p.max_freq_hz) - bdsm::plate_mode_count(p, p.max_freq_hz);
  CHECK(std::fabs(in_band / (n * p.max_freq_hz) - 1.0) <= 0.05);

  // Isotropic plate (D_x = D_y = H): n = (A / 2) sqrt(rho h / D).
  bdsm::OrthotropicPlateSpec iso = p;
  iso.youngs_y_pa = iso.youngs_x_pa;
  iso.rib_stiffness_factor = 1.0;
  iso.rib_mass_factor = 1.0;
  iso.poisson_xy = 0.3;
  iso.shear_xy_pa = iso.youngs_x_pa / (2.0 * (1.0 + iso.poisson_xy));
  bdsm::PlateRigidities ri;
  REQUIRE(bdsm::plate_rigidities(iso, ri) == bdsm::Status::ok);
  CHECK(std::fabs(ri.hc_n_m - ri.dx_n_m) <= 1e-12 * ri.dx_n_m);
  const double n_iso = iso.length_x_m * iso.width_y_m / 2.0 * std::sqrt(ri.rho_h_kg_m2 / ri.dx_n_m);
  CHECK(std::fabs(bdsm::plate_modal_density(iso) - n_iso) <= 1e-12 * n_iso);
}

// A piece of a bridge feels the mean of a mode along a straight line. The closed form against a quadrature
// with 256 panels, for lines drawn at random and for one without length, which is a point.
TEST_CASE("line averages of the mode shape and its slopes are exact", "[board]") {
  const bdsm::OrthotropicPlateSpec p;
  std::vector<bdsm::PlateMode> modes(400);
  int count = 0;
  REQUIRE(bdsm::plate_modes(p, p.max_freq_hz, modes, count) == bdsm::Status::ok);
  std::mt19937_64 rng(7);
  std::uniform_real_distribution<double> ux(0.0, p.length_x_m);
  std::uniform_real_distribution<double> uy(0.0, p.width_y_m);
  double worst = 0.0;
  for (int trial = 0; trial < 20; ++trial) {
    const double x0 = ux(rng);
    const double y0 = uy(rng);
    const double x1 = trial == 0 ? x0 : ux(rng);  // trial 0: a zero-length piece (the point value)
    const double y1 = trial == 0 ? y0 : uy(rng);
    for (int k = 0; k < count; k += 7) {
      const bdsm::PlateMode& m = modes[static_cast<std::size_t>(k)];
      const bdsm::ShapeAverage a = bdsm::plate_piece_average(m, x0, y0, x1, y1);
      auto at = [&](double t, int which) {
        const double x = x0 + t * (x1 - x0);
        const double y = y0 + t * (y1 - y0);
        if (which == 0) return std::sin(m.kx_rad_m * x) * std::sin(m.ky_rad_m * y);
        if (which == 1) return m.kx_rad_m * std::cos(m.kx_rad_m * x) * std::sin(m.ky_rad_m * y);
        return m.ky_rad_m * std::sin(m.kx_rad_m * x) * std::cos(m.ky_rad_m * y);
      };
      const double ref[3] = {gauss01([&](double t) { return at(t, 0); }, 256),
                             gauss01([&](double t) { return at(t, 1); }, 256),
                             gauss01([&](double t) { return at(t, 2); }, 256)};
      worst = std::max({worst, std::fabs(a.phi - ref[0]), std::fabs(a.dphi_dx - ref[1]) / m.kx_rad_m,
                        std::fabs(a.dphi_dy - ref[2]) / m.ky_rad_m});
    }
  }
  CHECK(worst <= 1e-12);
}

// Far away one hears the sum of what every spot of the plate gives off, each a little late: an integral along
// each side. In front of the plate the halves of an even mode cancel.
TEST_CASE("far-field factor against quadrature", "[board]") {
  const double a = 2.1;
  // Normal incidence: an odd index radiates 2 L / (m pi) per axis; any even index cancels.
  double re = 0.0;
  double im = 0.0;
  bdsm::plate_far_field_1d(1, a, 0.0, re, im);
  CHECK(std::fabs(re - 2.0 * a / kPi) <= 1e-15 * a);
  CHECK(im == 0.0);
  bdsm::plate_far_field_1d(2, a, 0.0, re, im);
  CHECK(std::fabs(re) + std::fabs(im) <= 1e-15 * a);
  // Oblique: e^(i gamma (x - L/2)) against Gauss-Legendre, odd and even indices, through
  // the removable singularity gamma = m pi / L.
  double worst = 0.0;
  for (int m : {1, 2, 3, 6, 11, 24}) {
    for (double g : {0.3, 1.7, 8.0, 27.5, m * kPi / a}) {
      bdsm::plate_far_field_1d(m, a, g, re, im);
      const double qre =
          a * gauss01([&](double t) { return std::sin(m * kPi * t) * std::cos(g * (t - 0.5) * a); }, 200);
      const double qim =
          a * gauss01([&](double t) { return std::sin(m * kPi * t) * std::sin(g * (t - 0.5) * a); }, 200);
      worst = std::max(worst, std::hypot(re - qre, im - qim) / a);
      CHECK((m % 2 == 1 ? im : re) == 0.0);
    }
  }
  CHECK(worst <= 1e-13);
}

// Where everything lies: 16 pieces of bridge, each key on one of them in the order of the keyboard, with the
// strings and lengths of the piano's own table, and all of it on the plate, inside the rim's margin.
TEST_CASE("board description: geometry, segments and keys (B16)", "[board]") {
  const bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  REQUIRE(bdsm::validate(spec) == bdsm::Status::ok);
  OwnedBoard ob(spec);
  REQUIRE(ob.status == bdsm::Status::ok);
  const bdsm::BoardStandin& d = ob.d;
  CHECK(d.modes == bdsm::plate_mode_count(spec.plate, spec.plate.max_freq_hz));
  CHECK(d.segments == 16);
  CHECK(d.ports() == 32);
  CHECK(d.ports() <= bdsm::ModalBank<double>::kMaxPorts);
  for (int k = 0; k < bdsm::kBoardKeys; ++k) {
    const bdsm::StringKeySpec key = bdsm::default_piano_key(bdsm::kBoardLowestNote + k, 48000.0);
    CHECK(spec.bridges.key_length_m[k] == key.strings[0].length_m);
    CHECK(spec.bridges.key_strings[k] == key.unison);
  }
  // Every key on exactly one segment; segments hold consecutive keys, bass bridge first.
  int strings = 0;
  int next_note = bdsm::kBoardLowestNote;
  for (int s = 0; s < d.segments; ++s) {
    const bdsm::BoardSegment& g = d.segment[s];
    CHECK(g.bridge == (s < spec.bridges.bass_segments ? 0 : 1));
    CHECK(g.first_note == next_note);
    CHECK(g.last_note >= g.first_note);
    next_note = g.last_note + 1;
    int seg_strings = 0;
    for (int note = g.first_note; note <= g.last_note; ++note) {
      CHECK(d.segment_of_note(note) == s);
      seg_strings += spec.bridges.key_strings[note - bdsm::kBoardLowestNote];
    }
    CHECK(seg_strings == g.strings);
    strings += g.strings;
  }
  CHECK(d.segment_of_note(spec.bridges.first_treble_note) == spec.bridges.bass_segments);
  CHECK(next_note == bdsm::kBoardHighestNote + 1);
  CHECK(strings == 236);  // a Steinway B's: 8 keys with one, 12 with two, 68 with three
  CHECK(d.segment_of_note(20) == -1);
  CHECK(d.segment_of_note(109) == -1);
  // Every segment lies on the plate, margin_m inside the rim (segment 0 included: in the
  // draft it lay off the plate), and its polyline has its arc length.
  const double m = spec.bridges.margin_m;
  for (int s = 0; s < d.segments; ++s) {
    const bdsm::BoardSegment& g = d.segment[s];
    REQUIRE(g.vertex_count >= 2);
    double len = 0.0;
    for (int v = g.vertex_begin; v < g.vertex_begin + g.vertex_count; ++v) {
      CHECK(d.vertex_x_m[v] >= m - 1e-12);
      CHECK(d.vertex_x_m[v] <= spec.plate.length_x_m - m + 1e-12);
      CHECK(d.vertex_y_m[v] >= m - 1e-12);
      CHECK(d.vertex_y_m[v] <= spec.plate.width_y_m - m + 1e-12);
      if (v > g.vertex_begin)
        len += std::hypot(d.vertex_x_m[v] - d.vertex_x_m[v - 1], d.vertex_y_m[v] - d.vertex_y_m[v - 1]);
    }
    CHECK(std::fabs(len - g.length_m) <= 1e-12);
    // Equal arcs per bridge.
    CHECK(std::fabs(g.length_m - d.segment[g.bridge == 0 ? 0 : spec.bridges.bass_segments].length_m) <=
          1e-12);
  }
  // Landing points: the longest string at x = a - margin, the shortest at x = margin.
  CHECK(std::fabs(d.landing_x_m[0] - (spec.plate.length_x_m - m)) <= 1e-12);
  CHECK(std::fabs(d.landing_x_m[bdsm::kBoardKeys - 1] - m) <= 1e-12);
  CHECK(std::fabs(d.landing_y_m[bdsm::kBoardKeys - 1] - (spec.plate.width_y_m - m)) <= 1e-12);
}

// What each piece of bridge feels of each mode, up and down and rocking, against a quadrature along the
// piece; and the resistances that stand for all modes above the cap, against their formulas.
TEST_CASE("board description: line-averaged and rocking weights, resistance (B17, 4.2, 5.1)", "[board]") {
  const bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  OwnedBoard ob(spec);
  REQUIRE(ob.status == bdsm::Status::ok);
  const bdsm::BoardStandin& d = ob.d;
  // Weights against a dense quadrature along each segment's polyline.
  double worst_v = 0.0;
  double worst_h = 0.0;
  for (int s = 0; s < d.segments; ++s) {
    const bdsm::BoardSegment& g = d.segment[s];
    for (int n = 0; n < d.modes; n += 5) {
      const bdsm::PlateMode& md = d.mode[static_cast<std::size_t>(n)];
      double iv = 0.0;
      double ih = 0.0;
      double total = 0.0;
      for (int v = g.vertex_begin; v + 1 < g.vertex_begin + g.vertex_count; ++v) {
        const double x0 = d.vertex_x_m[v];
        const double y0 = d.vertex_y_m[v];
        const double dx = d.vertex_x_m[v + 1] - x0;
        const double dy = d.vertex_y_m[v + 1] - y0;
        const double ln = std::hypot(dx, dy);
        iv += ln * gauss01(
                       [&](double t) {
                         return std::sin(md.kx_rad_m * (x0 + t * dx)) * std::sin(md.ky_rad_m * (y0 + t * dy));
                       },
                       16);
        ih += ln *
              gauss01(
                  [&](double t) {
                    const double x = x0 + t * dx;
                    const double y = y0 + t * dy;
                    return g.h_dir_x * md.kx_rad_m * std::cos(md.kx_rad_m * x) * std::sin(md.ky_rad_m * y) +
                           g.h_dir_y * md.ky_rad_m * std::sin(md.kx_rad_m * x) * std::cos(md.ky_rad_m * y);
                  },
                  16);
        total += ln;
      }
      const double wv = iv / total;
      const double wh = spec.bridges.rocking_scale * g.lever_m * ih / total;  // the sign: next case
      worst_v = std::max(worst_v, std::fabs(d.weight_at(d.vertical_port(s), n) - wv));
      worst_h = std::max(worst_h, std::fabs(d.weight_at(d.horizontal_port(s), n) - wh));
    }
  }
  CHECK(worst_v <= 1e-12);
  CHECK(worst_h <= 1e-12);
  // h = z x s: strings along x rock along y.
  CHECK(d.segment[0].h_dir_x == 0.0);
  CHECK(d.segment[0].h_dir_y == 1.0);

  // R = 4 M / n (ADR-0002 5.1): 1002.5 kg/s on this stand-in; kappa_hb = s_r^2 l^2 k_y(f_N)^2 / 2.
  bdsm::PlateRigidities r;
  REQUIRE(bdsm::plate_rigidities(spec.plate, r) == bdsm::Status::ok);
  const double R = 4.0 * r.mass_kg / bdsm::plate_modal_density(spec.plate);
  CHECK(d.resistance_kg_s == R);
  CHECK(R > 980.0);
  CHECK(R < 1025.0);
  const double ky =
      std::pow(std::pow(2.0 * kPi * spec.plate.max_freq_hz, 2) * r.rho_h_kg_m2 / r.dy_n_m, 0.25);
  for (int s = 0; s < d.segments; ++s) {
    const bdsm::BoardSegment& g = d.segment[s];
    const double kap = std::pow(g.lever_m * ky, 2) / 2.0;
    CHECK(std::fabs(g.kappa_hb - kap) <= 1e-12 * kap);
    CHECK(g.r_v_kg_s == R);
    CHECK(std::fabs(g.r_h_kg_s - R / kap) <= 1e-12 * R / kap);
  }
  // ADR-0002 5.3 quotes 0.417 (treble) and 1.424 (bass) on the draft's plate. Seven times as stiff, k_y^2 and
  // so kappa_hb are smaller by sqrt(7).
  CHECK(std::fabs(d.segment[15].kappa_hb - 0.157) < 0.002);
  CHECK(std::fabs(d.segment[0].kappa_hb - 0.536) < 0.005);
  // FDN inputs (5.7).
  CHECK(d.modal_density_per_hz == bdsm::plate_modal_density(spec.plate));
  CHECK(d.loss_factor == spec.plate.loss_factor);
  CHECK(d.max_freq_hz == spec.plate.max_freq_hz);

  // No rocking: no horizontal weights, and an infinite horizontal resistance (no element).
  bdsm::BoardStandinSpec still = spec;
  still.bridges.rocking_scale = 0.0;
  OwnedBoard os(still);
  REQUIRE(os.status == bdsm::Status::ok);
  for (int n = 0; n < os.d.modes; ++n) CHECK(os.d.weight_at(os.d.horizontal_port(3), n) == 0.0);
  CHECK(std::isinf(os.d.segment[3].r_h_kg_s));
}

// Which way a bridge rocks: the sign that the case before this one takes from the same formula as the code.
TEST_CASE("rocking weights are the cap's in-plane motion in the header's frame (4.2)", "[board]") {
  // The frame of board_standin.hpp: z = x cross y points down and the hammers strike along -z,
  // so the strings and the bridge cap are on the -z side of the board, at normal coordinate
  // zeta = -l_k. Kirchhoff kinematics (the normal turns with the slope) moves a point at zeta
  // in-plane by U = -zeta grad w, so per unit modal displacement the cap moves along h_k by the
  // line average of h_k . U. The slopes come from central differences of the mode shape, not
  // from the closed form the generator and the quadrature test above share.
  const bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  OwnedBoard ob(spec);
  REQUIRE(ob.status == bdsm::Status::ok);
  const bdsm::BoardStandin& d = ob.d;
  const double eps = 1e-6;
  std::vector<double> expect(static_cast<std::size_t>(d.modes));
  for (int s = 0; s < d.segments; ++s) {
    const bdsm::BoardSegment& g = d.segment[s];
    const double zeta_cap = -g.lever_m;  // the strings' side of the board
    double scale = 0.0;
    for (int n = 0; n < d.modes; ++n) {
      const bdsm::PlateMode& md = d.mode[static_cast<std::size_t>(n)];
      auto phi = [&](double x, double y) { return std::sin(md.kx_rad_m * x) * std::sin(md.ky_rad_m * y); };
      double u = 0.0;
      double total = 0.0;
      for (int v = g.vertex_begin; v + 1 < g.vertex_begin + g.vertex_count; ++v) {
        const double x0 = d.vertex_x_m[v];
        const double y0 = d.vertex_y_m[v];
        const double dx = d.vertex_x_m[v + 1] - x0;
        const double dy = d.vertex_y_m[v + 1] - y0;
        const double ln = std::hypot(dx, dy);
        u += ln * gauss01(
                      [&](double t) {
                        const double x = x0 + t * dx;
                        const double y = y0 + t * dy;
                        const double wx = (phi(x + eps, y) - phi(x - eps, y)) / (2.0 * eps);
                        const double wy = (phi(x, y + eps) - phi(x, y - eps)) / (2.0 * eps);
                        return g.h_dir_x * (-zeta_cap * wx) + g.h_dir_y * (-zeta_cap * wy);
                      },
                      16);
        total += ln;
      }
      expect[static_cast<std::size_t>(n)] = spec.bridges.rocking_scale * u / total;
      scale = std::max(scale, std::fabs(expect[static_cast<std::size_t>(n)]));
    }
    REQUIRE(scale > 0.0);
    double worst = 0.0;
    int same_sign = 0;
    int counted = 0;
    for (int n = 0; n < d.modes; ++n) {
      const double want = expect[static_cast<std::size_t>(n)];
      const double got = d.weight_at(d.horizontal_port(s), n);
      worst = std::max(worst, std::fabs(got - want));
      if (std::fabs(want) > 1e-3 * scale) {
        ++counted;
        if ((got > 0.0) == (want > 0.0)) ++same_sign;
      }
    }
    INFO("segment " << s << ": " << same_sign << " of " << counted << " modes with the cap's sign");
    CHECK(same_sign == counted);
    CHECK(worst <= 1e-7 * scale);
  }
}

// What a microphone gets of each mode, against a quadrature of the sound that all spots of the plate send to
// it; and on the other side of the plate it hears the same with the opposite sign.
TEST_CASE("board description: radiation weights of the virtual mics (B22)", "[board]") {
  const bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  OwnedBoard ob(spec);
  REQUIRE(ob.status == bdsm::Status::ok);
  const bdsm::BoardStandin& d = ob.d;
  REQUIRE(d.mics == 2);
  const double a = spec.plate.length_x_m;
  const double b = spec.plate.width_y_m;
  for (int mi = 0; mi < d.mics; ++mi) {
    const bdsm::VirtualMicSpec& mic = spec.mics[mi];
    const double r = std::sqrt(mic.dx_m * mic.dx_m + mic.dy_m * mic.dy_m + mic.z_m * mic.z_m);
    CHECK(d.mic_distance_m[mi] == r);
    for (int n = 0; n < d.modes; ++n) {
      const bdsm::PlateMode& m = d.mode[static_cast<std::size_t>(n)];
      const double w = 2.0 * kPi * m.freq_hz;
      const double k = w / spec.sound_speed_m_s;
      // Far-field integral rho_0 / (2 pi r) int int phi e^(i k e.(x - x_c)) dA: separable, so the
      // product of two 1-D quadratures.
      const double ex = mic.dx_m / r;
      const double ey = mic.dy_m / r;
      auto axis = [&](double kk, double L, double g, double& cr, double& ci) {
        cr = L * gauss01([&](double t) { return std::sin(kk * t * L) * std::cos(g * (t - 0.5) * L); }, 256);
        ci = L * gauss01([&](double t) { return std::sin(kk * t * L) * std::sin(g * (t - 0.5) * L); }, 256);
      };
      double xr = 0.0;
      double xi = 0.0;
      double yr = 0.0;
      double yi = 0.0;
      axis(m.kx_rad_m, a, k * ex, xr, xi);
      axis(m.ky_rad_m, b, k * ey, yr, yi);
      const double c0 = spec.air_density_kg_m3 / (2.0 * kPi * r);
      const double qre = c0 * (xr * yr - xi * yi);
      const double qim = c0 * (xr * yi + xi * yr);
      const double scale = std::max(std::hypot(qre, qim), 1e-6 * spec.air_density_kg_m3 * a * b / r);
      CHECK(std::fabs(d.rad_accel_at(mi, n) - qre) <= 1e-9 * scale);
      CHECK(std::fabs(d.rad_vel_at(mi, n) + w * qim) <= 1e-9 * w * scale);
    }
  }
  // The default mics are under the board (z > 0, away from the strings); mirrored over it
  // (z < 0, the strings' side), a mic hears the negative of what it heard under it.
  bdsm::BoardStandinSpec over = spec;
  over.mics[0].z_m = -spec.mics[0].z_m;
  OwnedBoard ob2(over);
  REQUIRE(ob2.status == bdsm::Status::ok);
  for (int n = 0; n < d.modes; ++n) {
    CHECK(ob2.d.rad_accel_at(0, n) == -d.rad_accel_at(0, n));
    CHECK(ob2.d.rad_vel_at(0, n) == -d.rad_vel_at(0, n));
  }
}

// A board must not give more than it got. Shown twice: whatever the bridges do together at one frequency, the
// board takes energy (the real part of its admittance is positive definite); and a bank made of it, pushed at
// random on every port, accounts for its energy in every step and only loses it once it is left alone.
TEST_CASE("board description is passive: parameters, port admittance, a driven board bank", "[board]") {
  const bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  OwnedBoard ob(spec);
  REQUIRE(ob.status == bdsm::Status::ok);
  const bdsm::BoardStandin& d = ob.d;
  for (int n = 0; n < d.modes; ++n) {
    const bdsm::PlateMode& m = d.mode[static_cast<std::size_t>(n)];
    CHECK(m.freq_hz > 0.0);
    CHECK(m.decay_per_s >= 0.0);
    CHECK(m.mass_kg > 0.0);
  }
  for (int s = 0; s < d.segments; ++s) {
    CHECK(d.segment[s].r_v_kg_s > 0.0);
    CHECK(d.segment[s].r_h_kg_s > 0.0);
  }
  // Re Y_H(omega) = W diag(Re y_n) W^T + diag(Re Y_E) is positive definite at every frequency
  // (ADR-0002 4.4, 4.5): Cholesky succeeds with the elements of 5.3 (k_c = 2 pi f_N R,
  // m_c at 48 kHz) on the diagonal.
  const int P = d.ports();
  const double fs = 48000.0;
  const double ww = 2.0 * fs * std::tan(kPi * 16000.0 / fs);
  std::vector<double> A(static_cast<std::size_t>(P * P));
  for (double f : {20.0, 61.0, 262.0, 1000.0, 1499.0, 4000.0, 15000.0}) {
    const double om = 2.0 * kPi * f;
    std::fill(A.begin(), A.end(), 0.0);
    for (int n = 0; n < d.modes; ++n) {
      const bdsm::PlateMode& m = d.mode[static_cast<std::size_t>(n)];
      const double wn = 2.0 * kPi * m.freq_hz;
      const double den =
          (wn * wn - om * om) * (wn * wn - om * om) + 4.0 * m.decay_per_s * m.decay_per_s * om * om;
      const double re_y = 2.0 * m.decay_per_s * om * om / (m.mass_kg * den);
      CHECK(re_y >= 0.0);
      for (int i = 0; i < P; ++i)
        for (int j = 0; j < P; ++j)
          A[static_cast<std::size_t>(i * P + j)] += d.weight_at(i, n) * d.weight_at(j, n) * re_y;
    }
    for (int s = 0; s < d.segments; ++s) {
      for (int axis = 0; axis < 2; ++axis) {
        const double R = axis == 0 ? d.segment[s].r_v_kg_s : d.segment[s].r_h_kg_s;
        const double kc = 2.0 * kPi * d.max_freq_hz * R;
        const double x = om * (R / ww) - kc / om;  // reactance of m_c and k_c
        const int port = axis == 0 ? d.vertical_port(s) : d.horizontal_port(s);
        A[static_cast<std::size_t>(port * P + port)] += R / (R * R + x * x);
      }
    }
    CHECK(bdsm::la::cholesky_factor(A.data(), P));
  }

  // A board bank from the description, every port driven with random efforts: each step's
  // energy balance closes to rounding (the bank's own audit), and the free decay loses energy.
  std::unique_ptr<bdsm::HeapArena> arena =
      std::make_unique<bdsm::HeapArena>(bdsm::ModalBank<double>::required_bytes(d.modes, P));
  bdsm::ModalBank<double> bank;
  REQUIRE(bdsm::init_board_bank(bank, *arena, d, fs) == bdsm::Status::ok);
  CHECK(bank.ports() == 32);
  std::mt19937_64 rng(3);
  std::normal_distribution<double> nd(0.0, 1.0);
  std::vector<double> ext(static_cast<std::size_t>(P), 0.0);
  std::vector<double> eff(static_cast<std::size_t>(P), 0.0);
  double worst = 0.0;
  double dissipated = 0.0;
  for (int step = 0; step < 4000; ++step) {
    const bool drive = step < 2000;
    for (int p = 0; p < P; ++p) eff[static_cast<std::size_t>(p)] = drive ? nd(rng) : 0.0;
    const double e0 = bank.energy();
    bank.free_pass(ext.data());
    bank.apply<true>(eff.data());
    const bdsm::BankStepAudit& au = bank.last_audit();
    const double e1 = bank.energy();
    const double scale = std::max({au.gross_work, e0, e1, 1e-300});
    worst = std::max(worst, std::fabs((e1 - e0) - (au.port_work - au.dissipated)) / scale);
    dissipated += au.dissipated;
    CHECK(au.dissipated >= 0.0);
    if (!drive) CHECK(e1 <= e0);
  }
  CHECK(worst <= 1e-12);
  CHECK(dissipated > 0.0);
}

// A description made anew in the memory it has, as a control does it; what is refused, and that each layout
// that is not refused gives every piece of bridge at least one key.
TEST_CASE("board description: storage, regeneration and validation", "[board]") {
  bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  OwnedBoard ob(spec, 8);
  REQUIRE(ob.status == bdsm::Status::ok);
  CHECK(ob.d.mode_capacity == ob.d.modes + 8);
  // Regenerate in place with another loss factor: same modes, new decays.
  const double f7 = ob.d.mode[7].freq_hz;
  spec.plate.loss_factor = 0.03;
  REQUIRE(bdsm::board_standin_generate(spec, ob.d) == bdsm::Status::ok);
  CHECK(ob.d.mode[7].freq_hz == f7);
  CHECK(std::fabs(ob.d.mode[7].decay_per_s - 0.5 * 0.03 * 2.0 * kPi * f7) <= 1e-12 * f7);
  // More modes than the capacity: rejected.
  bdsm::BoardStandinSpec bigger = spec;
  bigger.plate.max_freq_hz = 2000.0;
  CHECK(bdsm::board_standin_generate(bigger, ob.d) == bdsm::Status::invalid_argument);
  // An unsized description is not ready.
  bdsm::BoardStandin empty;
  CHECK(bdsm::board_standin_generate(spec, empty) == bdsm::Status::not_ready);
  // A small arena.
  bdsm::HeapArena tiny(1024);
  bdsm::BoardStandin d2;
  CHECK(bdsm::board_standin_alloc(spec, tiny, d2) == bdsm::Status::out_of_memory);

  auto bad = [](auto mutate) {
    bdsm::BoardStandinSpec s = bdsm::default_board_standin();
    mutate(s);
    return bdsm::validate(s) == bdsm::Status::invalid_argument && bdsm::board_standin_bytes(s) == 0;
  };
  CHECK(bad([](auto& s) { s.bridges.bass_segments = 0; }));
  CHECK(bad([](auto& s) { s.bridges.treble_segments = 11; }));                             // 17 segments
  CHECK(bad([](auto& s) { s.bridges.bass_segments = std::numeric_limits<int>::max(); }));  // no overflow
  CHECK(bad([](auto& s) { s.bridges.treble_segments = std::numeric_limits<int>::max(); }));
  CHECK(bad([](auto& s) { s.bridges.first_treble_note = 22; }));
  CHECK(bad([](auto& s) { s.bridges.first_treble_note = 108; }));
  CHECK(bad([](auto& s) { s.bridges.margin_m = 0.8; }));
  CHECK(bad([](auto& s) { s.bridges.bass_lever_m = -0.01; }));
  CHECK(bad([](auto& s) { s.bridges.string_dir_x = 0.9; }));
  CHECK(bad([](auto& s) { s.bridges.key_length_m[5] = 0.0; }));
  CHECK(bad([](auto& s) { s.bridges.key_strings[5] = 4; }));
  CHECK(bad([](auto& s) { s.mic_count = 0; }));
  CHECK(bad([](auto& s) { s.mics[1].z_m = 0.0; }));
  CHECK(bad([](auto& s) { s.sound_speed_m_s = 0.0; }));
  CHECK(bad([](auto& s) { s.plate.thickness_m = -0.009; }));
  CHECK(bad([](auto& s) {
    for (double& l : s.bridges.key_length_m) l = 1.0;
  }));
  // Equal arcs leave a segment with no key when a bridge's keys cannot fill its segments: 2 bass
  // keys on 6 segments, 2 treble keys on 10.
  CHECK(bad([](auto& s) { s.bridges.first_treble_note = 23; }));
  CHECK(bad([](auto& s) { s.bridges.first_treble_note = 107; }));
  // Every layout validate() accepts gives every segment at least one key: consecutive keys,
  // bass bridge first, first_note..last_note a non-empty range.
  int accepted = 0;
  int rejected = 0;
  for (const int bass : {1, 4, 6, 10, 15}) {
    for (int ftn = bdsm::kBoardLowestNote + 2; ftn <= bdsm::kBoardHighestNote - 1; ++ftn) {
      bdsm::BoardStandinSpec s = bdsm::default_board_standin();
      s.bridges.bass_segments = bass;
      s.bridges.treble_segments = bdsm::BridgeLayoutSpec::kMaxSegments - bass;
      s.bridges.first_treble_note = ftn;
      if (bdsm::validate(s) != bdsm::Status::ok) {
        ++rejected;
        continue;
      }
      ++accepted;
      OwnedBoard o(s);
      REQUIRE(o.status == bdsm::Status::ok);
      int next = bdsm::kBoardLowestNote;
      for (int k = 0; k < o.d.segments; ++k) {
        const bdsm::BoardSegment& g = o.d.segment[k];
        INFO("bass segments " << bass << ", first treble note " << ftn << ", segment " << k);
        CHECK(g.first_note == next);
        CHECK(g.last_note >= g.first_note);
        CHECK(g.strings > 0);
        next = g.last_note + 1;
      }
      CHECK(next == bdsm::kBoardHighestNote + 1);
    }
  }
  CHECK(accepted > 0);
  CHECK(rejected > 0);
  // A 12/4 split (an overstrung bass, B16's estimate) is valid.
  bdsm::BoardStandinSpec split = bdsm::default_board_standin();
  split.bridges.bass_segments = 4;
  split.bridges.treble_segments = 12;
  OwnedBoard os(split);
  REQUIRE(os.status == bdsm::Status::ok);
  CHECK(os.d.segment_of_note(split.bridges.first_treble_note - 1) == 3);
  CHECK(os.d.segment_of_note(split.bridges.first_treble_note) == 4);
}
