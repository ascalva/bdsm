// StringKey (the M2 key): spec validation before anything is built (including the
// physical magnitude bounds), string mode counts against the sample rate, strike() on keys
// that cannot take it, restrikes of ringing unison strings (one rigid hammer), the strings
// of the default key table against what is known of the piano that has them, their tuning
// (isolated strings), the pitch the key renders on its board, and the board's realized
// mobility (ADR-0001 2.3).
#include <algorithm>
#include <climits>
#include <cmath>
#include <complex>
#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/denormal.hpp"

#include "approx_util.hpp"
#include "spruce_fixture.hpp"
#include "test_util.hpp"

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/// A key with its own arena (bytes = 0: exactly required_bytes(spec)).
template <class T>
struct OwnedKey {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::StringKey<T>> key = std::make_unique<bdsm::StringKey<T>>();
  bdsm::Status status = bdsm::Status::not_ready;
  explicit OwnedKey(const bdsm::StringKeySpec& spec, std::size_t bytes = 0) {
    arena = std::make_unique<bdsm::HeapArena>(bytes != 0 ? bytes : bdsm::StringKey<T>::required_bytes(spec));
    status = key->init(*arena, spec);
  }
};

std::string invalid_field(const bdsm::StringKeySpec& spec) {
  const char* f = bdsm::StringKey<float>::invalid_field(spec);
  return f != nullptr ? f : "(valid)";
}

/// Heap spec, as the Python bindings hold it.
std::unique_ptr<bdsm::StringKeySpec> c4_spec(int unison) {
  auto spec = std::make_unique<bdsm::StringKeySpec>(bdsm::default_piano_key(60, 48000.0));
  spec->unison = unison;
  return spec;
}

/// init() must reject the spec before it touches the arena or the key.
void check_rejected(const bdsm::StringKeySpec& spec, const std::string& field) {
  INFO("expected field " << field);
  CHECK(invalid_field(spec) == field);
  CHECK(bdsm::StringKey<float>::required_bytes(spec) == 0);
  CHECK(bdsm::StringKey<double>::required_bytes(spec) == 0);
  bdsm::HeapArena arena(std::size_t{1} << 20);
  auto key = std::make_unique<bdsm::StringKey<float>>();
  CHECK(key->init(arena, spec) == bdsm::Status::invalid_argument);
  CHECK(arena.used() == 0);
  CHECK_FALSE(key->ready());
  CHECK(key->string_modes(0) == 0);
}

/// The StringKey topology built from its parts (board, hammer, 2 x unison CB strings, one
/// felt contact per string, the backcheck), with its own re-throw of the hammer:
///   rigid: the one hammer moves, every compression shifts by the same amount and the
///          largest ends at -gap (the strings keep their offsets);
///   reset: every contact is set to -gap on its own (what strike() used to do).
struct PartsKey {
  enum class Throw { rigid, reset };
  bdsm::StringKeySpec spec;
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::ModalBank<double> board, hammer;
  bdsm::CBString<double> strings[2 * bdsm::StringKeySpec::kMaxUnison];
  bdsm::Cluster<double> cluster;
  int contacts[bdsm::StringKeySpec::kMaxUnison] = {-1, -1, -1};
  bool caught = false;

  explicit PartsKey(const bdsm::StringKeySpec& s) : spec(s) {
    const double fs = s.fs;
    const int u = s.unison;
    arena = std::make_unique<bdsm::HeapArena>(bdsm::StringKey<double>::required_bytes(s));
    bdsm::ModeCoeffs mc;
    REQUIRE(board.init(*arena, 1, 1, fs) == bdsm::Status::ok);
    REQUIRE(bdsm::design_physical_mode(s.board.mass_kg, s.board.resistance_kg_s, s.board.stiffness_n_m, fs,
                                       mc) == bdsm::Status::ok);
    board.set_mode(0, mc);
    board.set_weight(0, 0, 1.0);
    board.prepare();
    REQUIRE(hammer.init(*arena, 1, 1, fs) == bdsm::Status::ok);
    REQUIRE(bdsm::design_rigid_body(s.hammer.mass_kg, fs, mc) == bdsm::Status::ok);
    hammer.set_mode(0, mc);
    hammer.set_weight(0, 0, 1.0);
    hammer.prepare();
    const double pos[2] = {s.hammer.strike_position, s.pickup_position};
    for (int i = 0; i < u; ++i) {
      for (int pol = 0; pol < 2; ++pol) {
        const bdsm::StringPhysics sp = bdsm::StringKey<double>::polarized(s, i, pol);
        bdsm::CBString<double>& str = strings[2 * i + pol];
        REQUIRE(str.init(*arena, bdsm::string_bank_modes(sp, fs), 2, fs) == bdsm::Status::ok);
        REQUIRE(bdsm::configure_cb_string(str, sp, pos, spec.fs) == bdsm::Status::ok);
        if (s.hammer.width_m > 0.0)  // the hammer's width, as StringKey spans its port (ADR-0002 B7)
          REQUIRE(bdsm::set_span_port(str, sp, 0, s.hammer.strike_position, s.hammer.width_m) ==
                  bdsm::Status::ok);
      }
    }
    const bdsm::Cluster<double>::Capacity cap{.banks = 2,
                                              .strings = 2 * u,
                                              .ports = 1 + 2 * u,
                                              .junctions = 0,
                                              .contacts = u,
                                              .terms = 3 * u,
                                              .host_ports = 1};
    REQUIRE(cluster.init(*arena, cap, fs) == bdsm::Status::ok);
    const int ib = cluster.add_bank(&board);
    const int ih = cluster.add_bank(&hammer);
    const double wh = std::sqrt(s.horizontal_admittance_factor);
    const int ph = cluster.bank_port(ih, 0);  // one solver port for the one hammer
    const double h = s.hammer.horizontal_fraction;
    const double theta = std::atan2(h, 1.0 - h);
    for (int i = 0; i < u; ++i) {
      const int sv = cluster.add_string(&strings[2 * i], ib, 0, 1.0);
      const int sh = cluster.add_string(&strings[2 * i + 1], ib, 0, wh);
      const bdsm::Term row[3] = {{ph, 1.0},
                                 {cluster.string_port(sv, 0), -std::cos(theta)},
                                 {cluster.string_port(sh, 0), -std::sin(theta)}};
      contacts[i] = cluster.add_contact(row, s.hammer.felt_law());
      REQUIRE(contacts[i] >= 0);
    }
    REQUIRE(cluster.prepare() == bdsm::Status::ok);
    for (int i = 0; i < u; ++i) cluster.set_contact_compression(contacts[i], -s.hammer.catch_distance_m);
  }

  [[nodiscard]] double compression(int i) const { return cluster.contact_state(contacts[i]).compression; }
  [[nodiscard]] double force(int i) const { return cluster.contact_state(contacts[i]).force; }

  void rethrow(double v, Throw how) {
    const double gap = 2.0 * v / spec.fs;
    double dmax = -kInf;
    for (int i = 0; i < spec.unison; ++i) dmax = std::fmax(dmax, compression(i));
    for (int i = 0; i < spec.unison; ++i)
      cluster.set_contact_compression(contacts[i], how == Throw::rigid ? compression(i) - dmax - gap : -gap);
    hammer.set_state(0, 0.0, v);
    caught = false;
  }

  void step() {
    cluster.step();
    if (caught || hammer.velocity(0) >= 0.0) return;
    for (int i = 0; i < spec.unison; ++i)
      if (compression(i) > -spec.hammer.catch_distance_m) return;
    hammer.set_state(0, 0.0, 0.0);
    caught = true;
  }
};

}  // namespace

// ------------------------------------------------------------------ mode counts (crit02)

TEST_CASE("string_mode_count keeps no mode when the fundamental does not fit", "[string_key][modes]") {
  bdsm::StringPhysics s;
  s.tension_n = bdsm::string_tension_for_f0(s, 4000.0);
  REQUIRE(bdsm::string_mode_freq(s, 1) > 0.45 * 8000.0);
  CHECK(bdsm::string_mode_count(s, 8000.0) == 0);
  CHECK(bdsm::string_mode_count(s, 48000.0) >= 1);
  s.max_freq_hz = 0.9 * bdsm::string_mode_freq(s, 1);
  CHECK(bdsm::string_mode_count(s, 48000.0) == 0);
  s.max_freq_hz = 16000.0;
  s.max_modes = 0;
  CHECK(bdsm::string_mode_count(s, 48000.0) == 0);
  s.max_modes = 96;
  for (double fs : {0.0, -48000.0, kNaN, kInf}) CHECK(bdsm::string_mode_count(s, fs) == 0);
  s.tension_n = -1.0;  // no finite frequency
  CHECK(bdsm::string_mode_count(s, 48000.0) == 0);
  // The kept modes are exactly those below min(max_freq_hz, 0.45 fs), up to the cap.
  bdsm::StringPhysics c4 = bdsm::default_piano_key(60, 48000.0).strings[0];
  for (double fs : {44100.0, 48000.0, 96000.0}) {
    const int n = bdsm::string_mode_count(c4, fs);
    const double limit = std::fmin(c4.max_freq_hz, 0.45 * fs);
    REQUIRE(n >= 1);
    CHECK(bdsm::string_mode_freq(c4, n) < limit);
    CHECK((n == c4.max_modes || bdsm::string_mode_freq(c4, n + 1) >= limit));
  }
}

TEST_CASE("a key whose fundamental is not below 0.45 fs is rejected before anything is built",
          "[string_key][modes]") {
  const bdsm::StringKeySpec c8 = bdsm::default_piano_key(108, 8000.0);
  CHECK(bdsm::string_mode_count(c8.strings[0], 8000.0) == 0);
  check_rejected(c8, "strings");
  // At 9 kHz a key builds exactly when every string's fundamental is below 4050 Hz: the top key does not, B7
  // does. (Below some 9 kHz a wound string's partials close to half the rate take more than the mass that it
  // has at its end, bridge_end_level.)
  const double fs = 9000.0;
  int rejected = 0;
  for (int note = 21; note <= 108; ++note) {
    const bdsm::StringKeySpec spec = bdsm::default_piano_key(note, fs);
    bool fits = true;
    for (int i = 0; i < spec.unison; ++i)
      for (int pol = 0; pol < 2; ++pol)
        fits = fits && bdsm::string_mode_freq(bdsm::StringKey<float>::polarized(spec, i, pol), 1) < 0.45 * fs;
    OwnedKey<float> k(spec, std::size_t{1} << 20);
    INFO("note " << note);
    CHECK(k.status == (fits ? bdsm::Status::ok : bdsm::Status::invalid_argument));
    if (!fits) {
      ++rejected;
      CHECK(k.arena->used() == 0);
      CHECK_FALSE(k.key->ready());
    }
  }
  CHECK(rejected == 1);
  CHECK(OwnedKey<float>(bdsm::default_piano_key(107, fs)).status == bdsm::Status::ok);
}

TEST_CASE("all 88 keys build at 22.05, 44.1, 48 and 96 kHz with every mode below the limit",
          "[string_key][modes]") {
  for (double fs : {22050.0, 44100.0, 48000.0, 96000.0}) {
    for (int note = 21; note <= 108; ++note) {
      const bdsm::StringKeySpec spec = bdsm::default_piano_key(note, fs);
      INFO("fs " << fs << " note " << note);
      CHECK(invalid_field(spec) == "(valid)");
      OwnedKey<float> k(spec);
      REQUIRE(k.status == bdsm::Status::ok);
      for (int i = 0; i < spec.unison; ++i) {
        const bdsm::StringPhysics sp = bdsm::StringKey<float>::polarized(spec, i, 0);
        const int n = k.key->string_modes(i);
        CHECK(n >= 1);
        CHECK(n == bdsm::string_mode_count(sp, fs));
        CHECK(bdsm::string_mode_freq(sp, n) < std::fmin(sp.max_freq_hz, 0.45 * fs));
      }
    }
  }
}

// ------------------------------------------------------------------ validation (conf29, conf14)

TEST_CASE("unison outside [1, 3] is rejected without reading past the spec arrays",
          "[string_key][validation]") {
  for (int unison : {0, -1, 4, 100000, INT_MAX, INT_MIN}) {
    INFO("unison " << unison);
    check_rejected(*c4_spec(unison), "unison");
  }
  // Only the first `unison` strings and detunes are read.
  auto spec = c4_spec(2);
  spec->strings[2].tension_n = kNaN;
  spec->detune_cents[2] = kNaN;
  CHECK(invalid_field(*spec) == "(valid)");
  CHECK(OwnedKey<float>(*spec).status == bdsm::Status::ok);
  spec->unison = 3;
  CHECK(invalid_field(*spec) == "detune_cents");
  spec->detune_cents[2] = 0.0;
  CHECK(invalid_field(*spec) == "strings");
}

TEST_CASE("string_modes and contact_id are bounds-checked", "[string_key][validation]") {
  OwnedKey<float> k(*c4_spec(1));
  REQUIRE(k.status == bdsm::Status::ok);
  const bdsm::StringKeySpec& spec = k.key->spec();
  CHECK(k.key->string_modes(0) ==
        bdsm::string_mode_count(bdsm::StringKey<float>::polarized(spec, 0, 0), spec.fs));
  CHECK(k.key->string_modes(0) > 0);
  for (int i : {1, 2, 3, 6, -1, 1000, INT_MAX, INT_MIN}) {
    INFO("index " << i);
    CHECK(k.key->string_modes(i) == 0);
    CHECK(k.key->contact_id(i) == -1);
  }
  CHECK(k.key->contact_id(0) >= 0);
  OwnedKey<float> k3(*c4_spec(3));
  REQUIRE(k3.status == bdsm::Status::ok);
  for (int i = 0; i < 3; ++i) CHECK(k3.key->string_modes(i) > 0);
  CHECK(k3.key->string_modes(3) == 0);
  // No string past the table: tuned() of a bad index is not a string.
  CHECK(bdsm::string_mode_count(bdsm::StringKey<float>::tuned(spec, 3), 48000.0) == 0);
  CHECK(bdsm::string_mode_count(bdsm::StringKey<float>::tuned(spec, -1), 48000.0) == 0);
}

TEST_CASE("init rejects out-of-range spec fields before touching the arena", "[string_key][validation]") {
  struct Case {
    const char* field;
    std::function<void(bdsm::StringKeySpec&)> set;
  };
  const Case cases[] = {
      {"fs", [](bdsm::StringKeySpec& s) { s.fs = 0.0; }},
      {"fs", [](bdsm::StringKeySpec& s) { s.fs = -48000.0; }},
      {"fs", [](bdsm::StringKeySpec& s) { s.fs = kInf; }},
      {"fs", [](bdsm::StringKeySpec& s) { s.fs = kNaN; }},
      {"hammer.mass_kg", [](bdsm::StringKeySpec& s) { s.hammer.mass_kg = 0.0; }},
      {"hammer.mass_kg", [](bdsm::StringKeySpec& s) { s.hammer.mass_kg = kInf; }},
      {"hammer.mass_kg", [](bdsm::StringKeySpec& s) { s.hammer.mass_kg = kNaN; }},
      {"hammer.strike_position", [](bdsm::StringKeySpec& s) { s.hammer.strike_position = 0.0; }},
      {"hammer.strike_position", [](bdsm::StringKeySpec& s) { s.hammer.strike_position = 1.0; }},
      {"hammer.strike_position", [](bdsm::StringKeySpec& s) { s.hammer.strike_position = kNaN; }},
      {"hammer.horizontal_fraction", [](bdsm::StringKeySpec& s) { s.hammer.horizontal_fraction = -1.1; }},
      {"hammer.horizontal_fraction", [](bdsm::StringKeySpec& s) { s.hammer.horizontal_fraction = 1.1; }},
      {"hammer.horizontal_fraction", [](bdsm::StringKeySpec& s) { s.hammer.horizontal_fraction = kNaN; }},
      {"hammer.v_min_mps", [](bdsm::StringKeySpec& s) { s.hammer.v_min_mps = 0.0; }},
      {"hammer.v_max_mps", [](bdsm::StringKeySpec& s) { s.hammer.v_max_mps = kInf; }},
      {"hammer.catch_distance_m", [](bdsm::StringKeySpec& s) { s.hammer.catch_distance_m = -0.01; }},
      {"board", [](bdsm::StringKeySpec& s) { s.board.mass_kg = 0.0; }},
      {"board", [](bdsm::StringKeySpec& s) { s.board.mass_kg = -1.0; }},
      {"board", [](bdsm::StringKeySpec& s) { s.board.mass_kg = kNaN; }},
      {"board", [](bdsm::StringKeySpec& s) { s.board.resistance_kg_s = -1.0; }},
      {"board", [](bdsm::StringKeySpec& s) { s.board.stiffness_n_m = kInf; }},
      {"board", [](bdsm::StringKeySpec& s) { s.board.stiffness_n_m = 1e15; }},  // resonance above Nyquist
      {"horizontal_admittance_factor", [](bdsm::StringKeySpec& s) { s.horizontal_admittance_factor = -0.1; }},
      {"polarization_detune_cents", [](bdsm::StringKeySpec& s) { s.polarization_detune_cents = kNaN; }},
      {"pickup_position", [](bdsm::StringKeySpec& s) { s.pickup_position = 0.0; }},
      {"pickup_position", [](bdsm::StringKeySpec& s) { s.pickup_position = 1.0; }},
      {"pickup_position", [](bdsm::StringKeySpec& s) { s.pickup_position = 1.5; }},
      {"pickup_position", [](bdsm::StringKeySpec& s) { s.pickup_position = kNaN; }},
      {"output_gain", [](bdsm::StringKeySpec& s) { s.output_gain = kInf; }},
      {"detune_cents", [](bdsm::StringKeySpec& s) { s.detune_cents[1] = kInf; }},
      {"strings", [](bdsm::StringKeySpec& s) { s.strings[0].tension_n = -1.0; }},
      {"strings", [](bdsm::StringKeySpec& s) { s.strings[1].length_m = 0.0; }},
      {"strings", [](bdsm::StringKeySpec& s) { s.strings[2].youngs_pa = -2e11; }},
      {"strings", [](bdsm::StringKeySpec& s) { s.strings[0].b1 = -0.5; }},
      {"strings", [](bdsm::StringKeySpec& s) { s.strings[0].max_modes = 0; }},
      {"strings", [](bdsm::StringKeySpec& s) { s.strings[0].winding_mass_kg_m = kNaN; }},
  };
  CHECK(invalid_field(*c4_spec(3)) == "(valid)");
  for (const Case& c : cases) {
    auto spec = c4_spec(3);
    c.set(*spec);
    check_rejected(*spec, c.field);
  }
}

TEST_CASE("an invalid felt law is invalid_argument; only a small arena is out_of_memory",
          "[string_key][validation]") {
  const std::function<void(bdsm::HammerSpec&)> bad_felt[] = {
      [](bdsm::HammerSpec& h) { h.felt_alpha = 0.8; },
      [](bdsm::HammerSpec& h) { h.felt_alpha = kNaN; },
      [](bdsm::HammerSpec& h) { h.felt_alpha = 1e6; },  // d_ref^alpha underflows: k = inf
      [](bdsm::HammerSpec& h) { h.felt_force_1mm_n = 0.0; },
      [](bdsm::HammerSpec& h) { h.felt_force_1mm_n = kInf; },
      [](bdsm::HammerSpec& h) { h.felt_lambda_s_m = -0.1; },
      [](bdsm::HammerSpec& h) { h.felt_lambda_s_m = kInf; },
  };
  for (const auto& set : bad_felt) {
    auto spec = c4_spec(3);
    set(spec->hammer);
    check_rejected(*spec, "hammer.felt");
  }
  // A valid spec in an arena that is too small: a real arena failure.
  auto spec = c4_spec(3);
  const std::size_t bytes = bdsm::StringKey<float>::required_bytes(*spec);
  REQUIRE(bytes > 0);
  OwnedKey<float> small(*spec, bytes / 2);
  CHECK(small.status == bdsm::Status::out_of_memory);
  CHECK_FALSE(small.key->ready());
  OwnedKey<float> exact(*spec, bytes);
  CHECK(exact.status == bdsm::Status::ok);
  CHECK(exact.key->ready());
}

// ------------------------------------------------------------------ magnitude bounds (D3, D0)

namespace {

struct SpecEdit {
  const char* what;  ///< the field invalid_field must name, or a description
  std::function<void(bdsm::StringKeySpec&)> set;
};

/// Strike a key of type T and render it; true when the output and the energy stay finite.
template <class T>
bool renders_finite(const bdsm::StringKeySpec& spec, double velocity, double seconds) {
  OwnedKey<T> k(spec);
  REQUIRE(k.status == bdsm::Status::ok);
  bdsm::DenormalGuard guard;
  REQUIRE(k.key->strike_velocity(velocity));
  std::vector<float> out(static_cast<std::size_t>(seconds * spec.fs));
  k.key->process(out.data(), static_cast<int>(out.size()));
  return std::all_of(out.begin(), out.end(), [](float x) { return std::isfinite(x); }) &&
         std::isfinite(k.key->energy());
}

}  // namespace

// Finite but absurd magnitudes used to pass invalid_field. The review's cases (assembly
// D3 and D0) rendered NaN or inf, or reached undefined behavior; each is now refused
// before anything is built.
TEST_CASE("finite but unphysical magnitudes are rejected before anything is built",
          "[string_key][validation]") {
  using Spec = bdsm::StringKeySpec;
  const SpecEdit cases[] = {
      // fs = 2e12 overflowed the int hold-tick count of ModalBank::init (UBSan); 1e300 rendered NaN.
      {"fs", [](Spec& s) { s.fs = 2e12; }},
      {"fs", [](Spec& s) { s.fs = 1e300; }},
      {"fs", [](Spec& s) { s.fs = 1.001 * Spec::kMaxFsHz; }},
      // A 1e-30 kg board and a 1e100 admittance factor rendered NaN (C4, unison 3: 23512 of
      // 24000 samples, and bdsmrender still exited 0).
      {"board", [](Spec& s) { s.board.mass_kg = 1e-30; }},
      {"board", [](Spec& s) { s.board.mass_kg = std::numeric_limits<double>::denorm_min(); }},
      {"board", [](Spec& s) { s.board.mass_kg = 0.999 * bdsm::LumpedBoardSpec::kMinMassKg; }},
      {"horizontal_admittance_factor", [](Spec& s) { s.horizontal_admittance_factor = 1e100; }},
      {"horizontal_admittance_factor", [](Spec& s) { s.horizontal_admittance_factor = 1e20; }},
      {"horizontal_admittance_factor",
       [](Spec& s) { s.horizontal_admittance_factor = 1.001 * Spec::kMaxHorizontalAdmittanceFactor; }},
      {"horizontal_admittance_factor", [](Spec& s) { s.horizontal_admittance_factor = kInf; }},
      {"horizontal_admittance_factor", [](Spec& s) { s.horizontal_admittance_factor = kNaN; }},
      // 1e300 m/s at either end of the touch curve rendered NaN.
      {"hammer.v_max_mps", [](Spec& s) { s.hammer.v_max_mps = 1e300; }},
      {"hammer.v_max_mps", [](Spec& s) { s.hammer.v_max_mps = 1.001 * bdsm::HammerSpec::kMaxSpeedMps; }},
      {"hammer.v_min_mps", [](Spec& s) { s.hammer.v_min_mps = 1e300; }},
      {"hammer.v_min_mps", [](Spec& s) { s.hammer.v_min_mps = 1.001 * bdsm::HammerSpec::kMaxSpeedMps; }},
      {"hammer.v_min_mps", [](Spec& s) { s.hammer.v_min_mps = kInf; }},
      // A 1e300 output gain overflowed the float output.
      {"output_gain", [](Spec& s) { s.output_gain = 1e300; }},
      {"output_gain", [](Spec& s) { s.output_gain = -1e300; }},
      {"output_gain", [](Spec& s) { s.output_gain = 1.001 * Spec::kMaxOutputGain; }},
      {"output_gain", [](Spec& s) { s.output_gain = kNaN; }},
  };
  for (const SpecEdit& c : cases) {
    auto spec = c4_spec(3);
    c.set(*spec);
    check_rejected(*spec, c.what);
  }
}

// The bounds sit orders of magnitude outside the instrument and inside what renders: every
// default key validates at every rate from 22.05 to 768 kHz, and a spec at the bounds (each
// alone and all together) builds and renders finite output and energy in float and double.
TEST_CASE("specs at the magnitude bounds render finite output and no default key is rejected",
          "[string_key][validation]") {
  for (double fs : {22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 192000.0, 384000.0, 768000.0})
    for (int note = 21; note <= 108; ++note)
      for (int unison = 1; unison <= 3; ++unison) {
        bdsm::StringKeySpec spec = bdsm::default_piano_key(note, fs);
        spec.unison = unison;
        INFO("fs " << fs << " note " << note << " unison " << unison);
        CHECK(invalid_field(spec) == "(valid)");
      }
  using Spec = bdsm::StringKeySpec;
  using Hammer = bdsm::HammerSpec;
  const SpecEdit at_bounds[] = {
      {"lightest board", [](Spec& s) { s.board.mass_kg = bdsm::LumpedBoardSpec::kMinMassKg; }},
      {"largest admittance factor",
       [](Spec& s) { s.horizontal_admittance_factor = Spec::kMaxHorizontalAdmittanceFactor; }},
      {"fastest v_max", [](Spec& s) { s.hammer.v_max_mps = Hammer::kMaxSpeedMps; }},
      // v_min (v_max / v_min) rounded to 100.00000000000001 m/s at velocity 127 (v_min 0.5
      // is exact, 0.3 is not), and strike() refused the loudest note.
      {"fastest v_max from v_min 0.3",
       [](Spec& s) {
         s.hammer.v_min_mps = 0.3;
         s.hammer.v_max_mps = Hammer::kMaxSpeedMps;
       }},
      {"fastest v_min and v_max",
       [](Spec& s) { s.hammer.v_min_mps = s.hammer.v_max_mps = Hammer::kMaxSpeedMps; }},
      {"largest gain", [](Spec& s) { s.output_gain = Spec::kMaxOutputGain; }},
      {"largest negative gain", [](Spec& s) { s.output_gain = -Spec::kMaxOutputGain; }},
      {"all together",
       [](Spec& s) {
         s.board.mass_kg = bdsm::LumpedBoardSpec::kMinMassKg;
         s.horizontal_admittance_factor = Spec::kMaxHorizontalAdmittanceFactor;
         s.hammer.v_min_mps = s.hammer.v_max_mps = Hammer::kMaxSpeedMps;
         s.output_gain = Spec::kMaxOutputGain;
       }},
  };
  for (int note : {21, 60, 108}) {
    for (const SpecEdit& c : at_bounds) {
      bdsm::StringKeySpec spec = bdsm::default_piano_key(note, 48000.0);
      c.set(spec);
      INFO("note " << note << ", " << c.what);
      REQUIRE(invalid_field(spec) == "(valid)");
      CHECK(renders_finite<float>(spec, 127.0, 0.1));
      CHECK(renders_finite<double>(spec, 127.0, 0.1));
    }
  }
  // fs at its bound, briefly: the strike is over within a few milliseconds.
  const bdsm::StringKeySpec fastest = bdsm::default_piano_key(60, Spec::kMaxFsHz);
  REQUIRE(invalid_field(fastest) == "(valid)");
  CHECK(renders_finite<float>(fastest, 127.0, 0.005));
  CHECK(renders_finite<double>(fastest, 127.0, 0.005));
}

// ------------------------------------------------------------------ strike guards (conf19)

TEST_CASE("strike is ignored on a key that is not ready and for a speed outside 0-100 m/s",
          "[string_key][strike]") {
  auto idle = std::make_unique<bdsm::StringKey<double>>();  // never initialized
  CHECK_FALSE(idle->strike(2.0));
  CHECK_FALSE(idle->strike_velocity(64.0));
  float out[16];
  for (float& x : out) x = 1.0f;
  idle->process(out, 16);
  for (float x : out) CHECK(x == 0.0f);

  auto spec = c4_spec(3);
  OwnedKey<double> k(*spec);
  REQUIRE(k.status == bdsm::Status::ok);
  const double rest = -spec->hammer.catch_distance_m;
  constexpr double kMaxSpeed = bdsm::HammerSpec::kMaxSpeedMps;
  REQUIRE(kMaxSpeed == 100.0);
  for (double v : {0.0, -1.0, kNaN, kInf, -kInf, 1.001 * kMaxSpeed, 1e50, 1e300}) {
    INFO("speed " << v);
    CHECK_FALSE(k.key->strike(v));
    CHECK(k.key->hammer().velocity(0) == 0.0);
    for (int i = 0; i < 3; ++i)
      CHECK(k.key->cluster().contact_state(k.key->contact_id(i)).compression == rest);
  }
  CHECK_FALSE(k.key->strike_velocity(kNaN));
  CHECK_FALSE(k.key->strike_velocity(1000.0));  // extrapolates the touch curve past kMaxSpeedMps
  CHECK(k.key->strike_velocity(64.0));
  CHECK(k.key->hammer().velocity(0) == spec->hammer.speed_for_velocity(64.0));
  CHECK(k.key->strike(kMaxSpeed));
  CHECK(k.key->hammer().velocity(0) == kMaxSpeed);
}

// The touch curve's ends are exact and the curve stays between them: v_min (v_max / v_min)
// rounded past v_max at velocity 127 (100.00000000000001 m/s for v_min 0.3, v_max 100), and
// just below 127 past v_max, or below it on a falling curve, for hundreds of v_min values.
TEST_CASE("every velocity in 0-127 maps to a speed between v_min and v_max", "[string_key][strike]") {
  const double just_above_0 = std::nextafter(0.0, 1.0);
  const double just_below_127 = std::nextafter(127.0, 0.0);
  for (double v_max : {bdsm::HammerSpec::kMaxSpeedMps, 6.0, 0.5}) {
    for (int i = 1; i < 1000; ++i) {
      bdsm::HammerSpec h;
      h.v_min_mps = i / 10.0;  // 0.1 to 99.9 m/s: rising and falling curves
      h.v_max_mps = v_max;
      const double lo = std::fmin(h.v_min_mps, v_max);
      const double hi = std::fmax(h.v_min_mps, v_max);
      INFO("v_min " << h.v_min_mps << ", v_max " << v_max);
      CHECK(h.speed_for_velocity(0.0) == h.v_min_mps);
      CHECK(h.speed_for_velocity(127.0) == v_max);
      for (double vel : {just_above_0, 1.0, 64.0, 126.0, just_below_127}) {
        const double s = h.speed_for_velocity(vel);
        CHECK((s >= lo && s <= hi));
      }
    }
  }
  auto spec = c4_spec(1);
  spec->hammer.v_min_mps = 0.3;
  spec->hammer.v_max_mps = bdsm::HammerSpec::kMaxSpeedMps;
  OwnedKey<double> k(*spec);
  REQUIRE(k.status == bdsm::Status::ok);
  CHECK(k.key->strike_velocity(127.0));
  CHECK(k.key->hammer().velocity(0) == bdsm::HammerSpec::kMaxSpeedMps);
}

// A 1e50 m/s throw used to be taken, and its output stayed non-finite even after a normal
// restrike (assembly D3, double key). It is refused now, so the key keeps playing.
TEST_CASE("a throw faster than kMaxSpeedMps is refused and cannot poison the key", "[string_key][strike]") {
  bdsm::DenormalGuard guard;
  auto spec = c4_spec(1);
  OwnedKey<double> k(*spec);
  REQUIRE(k.status == bdsm::Status::ok);
  const int n = static_cast<int>(0.1 * spec->fs);
  std::vector<float> out(static_cast<std::size_t>(n));
  const auto finite = [&out] {
    return std::all_of(out.begin(), out.end(), [](float x) { return std::isfinite(x); });
  };
  CHECK_FALSE(k.key->strike(1e50));
  k.key->process(out.data(), n);
  CHECK(finite());
  REQUIRE(k.key->strike(3.0));
  k.key->process(out.data(), n);
  CHECK(finite());
  CHECK(std::isfinite(k.key->energy()));
  CHECK(*std::max_element(out.begin(), out.end()) > 0.0f);  // the normal strike sounds
}

// ------------------------------------------------------------------ restrikes (crit00)

// All unison contacts share one rigid hammer: d_i = x_H - y_i at string i's strike point.
// A restrike moves that hammer, so the d_i differences (the strings' offsets) must survive.
TEST_CASE("strike moves the one rigid hammer and keeps the unison strings' offsets", "[string_key][strike]") {
  bdsm::DenormalGuard guard;
  auto spec = c4_spec(3);
  OwnedKey<double> k(*spec);
  REQUIRE(k.status == bdsm::Status::ok);
  bdsm::StringKey<double>& key = *k.key;
  const auto d = [&key](int i) { return key.cluster().contact_state(key.contact_id(i)).compression; };
  // From rest all contacts sit at -catch_distance, so the first strike puts each string
  // two samples of travel away (what a per-contact reset gives too).
  const double v1 = spec->hammer.speed_for_velocity(127.0);
  REQUIRE(key.strike(v1));
  for (int i = 0; i < 3; ++i) CHECK(d(i) == Catch::Approx(-2.0 * v1 / spec->fs).epsilon(1e-12));
  key.process(nullptr, static_cast<int>(0.45 * spec->fs));
  double before[3];
  for (int i = 0; i < 3; ++i) before[i] = d(i);
  const double spread = *std::max_element(before, before + 3) - *std::min_element(before, before + 3);
  REQUIRE(spread > 1e-4);  // the ringing strings sit at different heights (0.1 mm and more)

  const double v2 = spec->hammer.speed_for_velocity(20.0);
  REQUIRE(key.strike(v2));
  double after[3];
  for (int i = 0; i < 3; ++i) after[i] = d(i);
  CHECK(*std::max_element(after, after + 3) == Catch::Approx(-2.0 * v2 / spec->fs).epsilon(1e-9));
  // The strike adds the same amount to every string, so their differences change by rounding only,
  // which stays under 1e-15 (absolute).
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) {
      INFO("strings " << i << ", " << j);
      CHECK(after[i] - after[j] == bdsmtest::within(before[i] - before[j], 1e-15));
    }
  CHECK(key.hammer().velocity(0) == v2);
}

// A vel-127 strike of a unison-3 C4, 0.45 s of ringing, then a vel-20 restrike: each
// string's impulse over the next 10 ms must match the same key re-thrown as one rigid
// hammer. Resetting each contact on its own (the old strike) gets them badly wrong.
TEST_CASE("a restrike of a ringing unison matches a rigid-hammer reference", "[string_key][strike]") {
  bdsm::DenormalGuard guard;
  auto spec = c4_spec(3);
  OwnedKey<double> k(*spec);
  REQUIRE(k.status == bdsm::Status::ok);
  bdsm::StringKey<double>& key = *k.key;
  PartsKey rigid(*spec), reset(*spec);
  const double v1 = spec->hammer.speed_for_velocity(127.0);
  REQUIRE(key.strike(v1));
  rigid.rethrow(v1, PartsKey::Throw::rigid);
  reset.rethrow(v1, PartsKey::Throw::rigid);
  const int ring = static_cast<int>(0.45 * spec->fs);
  key.process(nullptr, ring);
  for (int n = 0; n < ring; ++n) {
    rigid.step();
    reset.step();
  }
  // The parts are the key: same state before the restrike.
  for (int i = 0; i < 3; ++i) {
    INFO("string " << i);
    CHECK(rigid.compression(i) == key.cluster().contact_state(key.contact_id(i)).compression);
    CHECK(reset.compression(i) == rigid.compression(i));
  }

  const double v2 = spec->hammer.speed_for_velocity(20.0);
  REQUIRE(key.strike(v2));
  rigid.rethrow(v2, PartsKey::Throw::rigid);
  reset.rethrow(v2, PartsKey::Throw::reset);
  double imp_key[3] = {0, 0, 0}, imp_rigid[3] = {0, 0, 0}, imp_reset[3] = {0, 0, 0};
  int onset_key[3] = {-1, -1, -1}, onset_rigid[3] = {-1, -1, -1};
  const int window = static_cast<int>(0.01 * spec->fs);
  for (int n = 0; n < window; ++n) {
    key.process(nullptr, 1);
    rigid.step();
    reset.step();
    for (int i = 0; i < 3; ++i) {
      const double fk = key.cluster().contact_state(key.contact_id(i)).force;
      imp_key[i] += fk / spec->fs;
      imp_rigid[i] += rigid.force(i) / spec->fs;
      imp_reset[i] += reset.force(i) / spec->fs;
      if (onset_key[i] < 0 && fk > 0.0) onset_key[i] = n;
      if (onset_rigid[i] < 0 && rigid.force(i) > 0.0) onset_rigid[i] = n;
    }
  }
  double worst_reset = 0.0;
  for (int i = 0; i < 3; ++i) {
    INFO("string " << i << ": impulse key " << 1e3 * imp_key[i] << " mN s, rigid " << 1e3 * imp_rigid[i]
                   << ", reset " << 1e3 * imp_reset[i] << "; onset key " << onset_key[i] << ", rigid "
                   << onset_rigid[i]);
    REQUIRE(imp_rigid[i] > 0.0);
    CHECK(imp_key[i] == Catch::Approx(imp_rigid[i]).epsilon(1e-9));
    CHECK(onset_key[i] == onset_rigid[i]);
    worst_reset = std::fmax(worst_reset, std::fabs(imp_reset[i] / imp_rigid[i] - 1.0));
  }
  // The scenario tells the two apart: resetting each contact moves some string's
  // excitation by far more than the tolerance above (24% with today's strings, 3.5x for
  // the middle string of M2's).
  CHECK(worst_reset > 0.2);
  CHECK(key.newton_failures() == 0);
}

// ------------------------------------------------------------------ tuning (conf30)

TEST_CASE("stiff-string tuning helpers put the first partial exactly where asked", "[string_key][tuning]") {
  bdsm::StringPhysics s;  // C4-like plain steel
  s.tension_n = bdsm::string_tension_for_f1(s, 261.6255653005986);
  CHECK(bdsm::string_mode_freq(s, 1) == Catch::Approx(261.6255653005986).epsilon(1e-13));
  CHECK(s.tension_n < bdsm::string_tension_for_f0(s, 261.6255653005986));  // stiffness supplies the rest
  CHECK(bdsm::string_bending_term_n(s) ==
        Catch::Approx(bdsm::string_inharmonicity(s) * s.tension_n).epsilon(1e-13));
  // A winding sized for f1 at a given tension.
  bdsm::StringPhysics w;
  w.length_m = 1.9;
  w.core_diameter_m = 1.5e-3;
  w.tension_n = 1700.0;
  w.winding_mass_kg_m = bdsm::string_mu_for_f1(w, 29.135) - bdsm::string_mu(w);
  REQUIRE(w.winding_mass_kg_m > 0.0);
  CHECK(bdsm::string_mode_freq(w, 1) == Catch::Approx(29.135).epsilon(1e-13));
  // Detuning moves f1 by exactly the asked cents (B follows the tension); 0 is the identity.
  for (double c : {-3.0, -1.0, 0.3, 1.0, 3.0, 100.0}) {
    INFO("cents " << c);
    const bdsm::StringPhysics d = bdsm::string_detuned(s, c);
    // Exact but for the rounding of the tension and of the logarithm: 1e-9 cents (absolute).
    CHECK(bdsmtest::cents(bdsm::string_mode_freq(d, 1), bdsm::string_mode_freq(s, 1)) ==
          bdsmtest::within(c, 1e-9));
    CHECK(bdsm::string_bending_term_n(d) == bdsm::string_bending_term_n(s));
  }
  CHECK(bdsm::string_detuned(s, 0.0).tension_n == s.tension_n);
}

TEST_CASE("a string's own loss: ADR-0006's law, mechanism by mechanism, and the two fitted numbers",
          "[string_key][modes]") {
  // sigma_n = R / (2 mu) + (omega_n / 2) [ (delta_b + delta_t) s_n + 1 / Q_d + delta_w (1 - s_n) ]
  //           + omega_n e (T / L) (1 + B n^2). Each term is taken out by itself: as the difference that its
  // constant makes, and the air's as what is left on a string without stiffness. The whole law is held
  // against the text's formula in Python (test_m2_string.py), and here against decay times from ADR-0006. The
  // piano's strings follow the law, one that is described by hand does not unless it says so. (Of a rod with
  // bare ends B is no measure of the bending's share: test_string_rod.cpp has its losses.)
  CHECK_FALSE(bdsm::StringPhysics{}.loss_law);
  CHECK(bdsm::default_piano_key(21, 48000.0).strings[0].loss_law);
  bdsm::StringPhysics plain = bdsm::default_piano_key(60, 48000.0).strings[0];  // C4
  bdsm::StringPhysics wound =
      bdsmtest::old_piano_key(21, 48000.0).strings[0];  // A0 as it was, wound to its pins
  for (bdsm::StringPhysics* s : {&plain, &wound}) {
    CHECK(s->loss_law);
    s->loss_law = false;
  }
  for (const bdsm::StringPhysics& s : {plain, wound}) {
    for (const int n : {1, 7, 30}) {
      INFO("core " << s.core_diameter_m << " m, partial " << n);
      const double w = 2.0 * bdsmtest::kPi * bdsm::string_mode_freq(s, n);
      const double fitted = bdsm::string_mode_decay(s, n);
      CHECK(std::fabs(fitted / (s.b1 + s.b2 * w * w) - 1.0) < 1e-14);
      bdsm::StringPhysics x = s;
      x.loss_q = 1.0;  // the law is off: its constants change nothing
      x.loss_bending = x.loss_winding = x.loss_ends_m_n = 1.0;
      CHECK(bdsm::string_mode_decay(x, n) == fitted);

      x = s;
      x.loss_law = true;
      const double all = bdsm::string_mode_decay(x, n);
      bdsm::StringPhysics y = x;
      y.b1 = 10.0;  // the law is on: the fitted numbers are not read
      y.b2 = 1.0;
      CHECK(bdsm::string_mode_decay(y, n) == all);
      const double bn = bdsm::string_inharmonicity(s) * n * n, share = bn / (1.0 + bn);
      y = x;
      y.loss_bending = 0.0;
      CHECK(std::fabs((all - bdsm::string_mode_decay(y, n)) - 0.5 * w * share * x.loss_bending) <
            1e-12 * all);
      y = x;
      y.loss_q = 1e300;
      CHECK(std::fabs((all - bdsm::string_mode_decay(y, n)) - 0.5 * w / x.loss_q) < 1e-12 * all);
      y = x;
      y.loss_winding = 0.0;
      const double rub = s.winding_mass_kg_m > 0.0 ? 0.5 * w * (1.0 - share) * x.loss_winding : 0.0;
      CHECK(std::fabs((all - bdsm::string_mode_decay(y, n)) - rub) < 1e-12 * all);
      y = x;
      y.loss_ends_m_n = 0.0;
      const double ends = w * x.loss_ends_m_n * (s.tension_n / s.length_m) * (1.0 + bn);
      CHECK(std::fabs((all - bdsm::string_mode_decay(y, n)) - ends) < 1e-12 * all);
      // The heat: what the bending's share takes when the constants are out of the way, beside the same
      // string made limp by a modulus of zero, at the frequency that the stiff one has.
      y = x;
      y.loss_bending = y.loss_winding = y.loss_ends_m_n = 0.0;
      y.loss_q = 1e300;
      bdsm::StringPhysics limp = y;
      limp.youngs_pa = 0.0;
      limp.tension_n = s.tension_n * (1.0 + bn);
      const double tau =
          s.core_diameter_m * s.core_diameter_m / (13.56 * 1.2e-5);  // Zener, a round steel rod
      const double relax = s.youngs_pa * 11.5e-6 * 11.5e-6 * 293.0 / (7850.0 * 470.0);
      const double heat = 0.5 * w * share * relax * w * tau / (1.0 + w * w * tau * tau);
      const double air = bdsm::string_mode_decay(limp, n);
      CHECK(std::fabs((bdsm::string_mode_decay(y, n) - air) - heat) < 1e-10 * all);
      CHECK(air > 0.0);
    }
  }
  // The air grows as the root of the frequency where its shaken layer is thin (0.13 mm at C4's fundamental).
  bdsm::StringPhysics limp = plain;
  limp.loss_law = true;
  limp.youngs_pa = limp.loss_bending = limp.loss_winding = limp.loss_ends_m_n = 0.0;
  limp.loss_q = 1e300;
  CHECK(std::fabs(bdsm::string_mode_decay(limp, 40) / bdsm::string_mode_decay(limp, 10) - 2.0) < 0.05);

  // The time to fall by 60 dB with the bridge held still, on the strings that ADR-0006 has its tables for:
  // the piano's before it had a Steinway B's. With rigid ends, for a wire by itself and for the lossy end of
  // what is published, these are its own numbers (3.3); with the default constants, those of its amendment of
  // 2026-12-23, they are the law's worked out in Python (test_m2_string.py), rounded alike.
  struct Row {
    int note, partial;
    double t60_s[3];
  };
  struct Constants {
    double q, bending, winding, ends_m_n;
  };
  constexpr Constants kDefaults{2.0e4, 1.5e-4, 5.0e-6, 6.0e-9};
  constexpr Constants kConstants[3] = {kDefaults, {2.0e4, 5.0e-4, 5.0e-5, 0.0}, {5.5e3, 2.0e-3, 7.0e-5, 0.0}};
  const bdsm::StringPhysics by_default;
  CHECK(by_default.loss_q == kDefaults.q);
  CHECK(by_default.loss_bending == kDefaults.bending);
  CHECK(by_default.loss_winding == kDefaults.winding);
  CHECK(by_default.loss_ends_m_n == kDefaults.ends_m_n);
  for (const Row& r :
       {Row{21, 30, {29.0, 18.0, 6.6}}, Row{21, 96, {4.5, 2.2, 0.6}}, Row{60, 1, {55.0, 60.0, 31.0}},
        Row{60, 10, {8.5, 8.5, 2.8}}, Row{84, 1, {15.0, 21.0, 8.8}}}) {
    for (int c = 0; c < 3; ++c) {
      bdsm::StringPhysics s = bdsmtest::old_piano_key(r.note, 48000.0).strings[0];
      s.loss_q = kConstants[c].q;
      s.loss_bending = kConstants[c].bending;
      s.loss_winding = kConstants[c].winding;
      s.loss_ends_m_n = kConstants[c].ends_m_n;
      const double t60 = bdsm::t60_from_decay(bdsm::string_mode_decay(s, r.partial));
      INFO("MIDI " << r.note << " partial " << r.partial << ": " << t60 << " s, not " << r.t60_s[c]);
      CHECK(std::fabs(t60 / r.t60_s[c] - 1.0) < 0.05);
    }
  }
  // Short and tight strings lose more at their ends: the wire and the ends together, as one quality factor
  // for a low partial (ADR-0006 3.2's formula with the constants of its amendment).
  for (const auto& [note, q] : {std::pair{21, 16400.0}, {60, 15700.0}, {84, 10700.0}, {108, 4650.0}}) {
    const bdsm::StringPhysics s = bdsmtest::old_piano_key(note, 48000.0).strings[0];
    const double ends = 2.0 * by_default.loss_ends_m_n * s.tension_n / s.length_m;
    CHECK(std::fabs(q * (1.0 / by_default.loss_q + ends) - 1.0) < 0.01);
  }

  // Constants out of range make the string invalid, but only when the law would read them.
  for (const auto& spoil : {+[](bdsm::StringPhysics& s) { s.loss_q = 0.0; },
                            +[](bdsm::StringPhysics& s) { s.loss_q = std::nan(""); },
                            +[](bdsm::StringPhysics& s) { s.loss_bending = -1e-3; },
                            +[](bdsm::StringPhysics& s) { s.loss_winding = std::nan(""); },
                            +[](bdsm::StringPhysics& s) { s.loss_ends_m_n = -1e-9; }}) {
    bdsm::StringPhysics s = wound;
    spoil(s);
    CHECK(bdsm::string_physics_valid(s));
    s.loss_law = true;
    CHECK_FALSE(bdsm::string_physics_valid(s));
  }
}

namespace {

/// How stiff a string is, as a measurement on a recording says it: B of f_n = n f0 sqrt(1 + B n^2), for a
/// wound string (a rod) that of the straight line through (f_n / n)^2 = f0^2 (1 + B n^2) over n^2, by least
/// squares, over its partials 1 to `partials`.
double measured_inharmonicity(const bdsm::StringPhysics& s, int partials) {
  if (!s.rod) return bdsm::string_inharmonicity(s);
  double n_points = 0.0, x1 = 0.0, x2 = 0.0, y1 = 0.0, xy = 0.0;
  for (int n = 1; n <= partials; ++n) {
    const double x = n * n, f = bdsm::string_mode_freq(s, n) / n, y = f * f;
    n_points += 1.0;
    x1 += x;
    x2 += x * x;
    y1 += y;
    xy += x * y;
  }
  const double slope = (n_points * xy - x1 * y1) / (n_points * x2 - x1 * x1);
  return slope * n_points / (y1 - slope * x1);
}

/// A string whose length and stiffness are known from elsewhere.
struct KnownString {
  int note;
  double length_m, inharmonicity;
};

/// What the strings of a whole piano come to.
struct Scale {
  int keys[4] = {};     ///< how many keys have 1, 2 and 3 strings
  int strings = 0;      ///< how many strings there are
  double pull_n = 0.0;  ///< with what force they pull together
};

/// Goes through a piano's 88 keys and adds them up. Checks on the way what holds for every piano: the strings
/// of a key are alike; the copper ends where the bass bridge does; on each bridge a string is shorter than
/// its neighbor below; and the steel's stress stays between half a GPa and `most_stress_pa`.
Scale survey(bdsm::PianoModel model, double most_stress_pa) {
  Scale scale;
  double last_m = 0.0;
  for (int note = 21; note <= 108; ++note) {
    const bdsm::StringKeySpec key = bdsm::default_piano_key(note, 48000.0, model);
    const bdsm::StringPhysics& s = key.strings[0];
    INFO("MIDI " << note);
    REQUIRE(key.unison >= 1);
    REQUIRE(key.unison <= 3);
    ++scale.keys[key.unison];
    scale.strings += key.unison;
    scale.pull_n += key.unison * s.tension_n;
    for (const bdsm::StringPhysics& x : key.strings) {
      CHECK(x.length_m == s.length_m);
      CHECK(x.tension_n == s.tension_n);
    }
    CHECK((s.winding_mass_kg_m > 0.0) == (note < bdsm::first_treble_note(model)));
    if (note != 21 && note != bdsm::first_treble_note(model)) CHECK(s.length_m < last_m);
    last_m = s.length_m;
    const double d = s.core_diameter_m, stress_pa = s.tension_n / (0.25 * bdsmtest::kPi * d * d);
    INFO("stress " << 1e-9 * stress_pa << " GPa");
    CHECK(stress_pa > 0.5e9);
    CHECK(stress_pa < most_stress_pa);
  }
  return scale;
}

}  // namespace

// The default piano has a Steinway B's strings, by its maker's table (piano_tables.cpp names the source).
// Here they are held against what is known of that piano by other ways: 236 strings that pull with 173.7 kN
// by the maker's own word, and the stiffness of the strings of one that was recorded (University of Iowa
// Musical Instrument Samples), which shows in how far its partials are stretched.
TEST_CASE("the default strings are a Steinway B's: how many, how long, how hard they pull, how stiff",
          "[string_key][tables]") {
  // The steel is never near its breaking point, some 2 GPa and more for wires of this size.
  const Scale scale = survey(bdsm::PianoModel::grand_211, 1.3e9);
  CHECK(bdsm::first_treble_note() == 41);
  CHECK(scale.keys[1] == 8);
  CHECK(scale.keys[2] == 12);
  CHECK(scale.keys[3] == 68);
  CHECK(scale.strings == 236);
  INFO("all strings pull with " << 1e-3 * scale.pull_n << " kN");
  CHECK(std::fabs(scale.pull_n / 173.7e3 - 1.0) < 0.01);

  // Lengths as printed (B3's 679 mm is a misprint), and the measured inharmonicity. The plain strings have it
  // from their wire alone, the wound ones from their wire, their bare ends and the copper that stiffens them:
  // what a formula says that is laid through their partials 1 to 30. (Of E2 the recording has less than its
  // bare wire would give, and the table does not follow it there.) In the top octave the table's strings are
  // up to a fifth stiffer than the recorded ones: a millimetre counts there, and two or three partials are
  // all that can be read.
  for (const KnownString& k :
       {KnownString{22, 1.491, 2.784e-4}, KnownString{28, 1.361, 1.375e-4}, KnownString{33, 1.231, 1.148e-4},
        KnownString{40, 1.027, 1.129e-4}, KnownString{41, 1.472, 1.484e-4}, KnownString{48, 1.215, 1.168e-4},
        KnownString{59, 0.697, 2.764e-4}, KnownString{60, 0.657, 3.117e-4}, KnownString{69, 0.403, 7.318e-4},
        KnownString{72, 0.337, 1.088e-3}, KnownString{84, 0.188, 2.553e-3},
        KnownString{93, 0.114, 5.522e-3}}) {
    const bdsm::StringPhysics s = bdsm::default_piano_key(k.note, 48000.0).strings[0];
    const double stiffness = measured_inharmonicity(s, 30);
    INFO("MIDI " << k.note << ": B " << stiffness << ", measured " << k.inharmonicity);
    CHECK(s.length_m == k.length_m);
    CHECK(std::fabs(stiffness / k.inharmonicity - 1.0) < (k.note == 40 ? 0.18 : 0.06));
  }
}

// The concert grand has the strings of one built in Hamburg, by a technician's table (piano_tables.cpp names
// it). Here they are held against what is known by other ways: 243 strings, the maker's 202 kN of pull, and
// the inharmonicity that others measured on four concert grands, of which each number below is the median.
// The plain strings have it from their wire alone. The wound ones were given a stiffening for it, evened out
// over the keys, so a single one lies up to a fifth off: the four pianos themselves lie up to that far apart
// there.
TEST_CASE("the concert grand's strings: how many, how long, how hard they pull, how stiff",
          "[string_key][tables]") {
  constexpr auto kModel = bdsm::PianoModel::grand_274;
  const Scale scale = survey(kModel, 1.7e9);  // C8's thin wire is pulled hardest, at 1.6 GPa
  CHECK(bdsm::first_treble_note(kModel) == 41);
  CHECK(scale.keys[1] == 8);
  CHECK(scale.keys[2] == 5);
  CHECK(scale.keys[3] == 75);
  CHECK(scale.strings == 243);
  INFO("all strings pull with " << 1e-3 * scale.pull_n << " kN");
  CHECK(std::fabs(scale.pull_n / 201.8e3 - 1.0) < 0.035);

  for (const KnownString& k :
       {KnownString{21, 2.026, 1.425e-4}, KnownString{24, 2.000, 8.66e-5}, KnownString{28, 1.933, 7.345e-5},
        KnownString{33, 1.751, 4.405e-5}, KnownString{36, 1.604, 4.55e-5}, KnownString{40, 1.375, 6.23e-5},
        KnownString{41, 1.832, 6.575e-5}, KnownString{48, 1.295, 1.076e-4}, KnownString{60, 0.664, 3.21e-4},
        KnownString{69, 0.407, 7.50e-4}, KnownString{72, 0.350, 9.41e-4}, KnownString{84, 0.183, 2.85e-3}}) {
    const bdsm::StringPhysics s = bdsm::default_piano_key(k.note, 48000.0, kModel).strings[0];
    const double stiffness = measured_inharmonicity(s, 40);
    INFO("MIDI " << k.note << ": B " << stiffness << ", measured " << k.inharmonicity);
    CHECK(s.length_m == k.length_m);
    CHECK(std::fabs(stiffness / k.inharmonicity - 1.0) < (s.rod ? 0.21 : 0.06));
  }
}

// Both pianos have the same hammers, which strike a string at the same fraction of its length; only the force
// that a string gets of a felt follows from how many share it. And on both the felt ends before the string.
TEST_CASE("the two grands have the same hammers", "[string_key][tables]") {
  for (int note = 21; note <= 108; ++note) {
    const bdsm::StringKeySpec a = bdsm::default_piano_key(note, 48000.0, bdsm::PianoModel::grand_211);
    const bdsm::StringKeySpec b = bdsm::default_piano_key(note, 48000.0, bdsm::PianoModel::grand_274);
    INFO("MIDI " << note);
    CHECK(a.hammer.strike_position == b.hammer.strike_position);
    CHECK(a.hammer.mass_kg == b.hammer.mass_kg);
    CHECK(a.hammer.felt_alpha == b.hammer.felt_alpha);
    CHECK(a.hammer.felt_lambda_s_m == b.hammer.felt_lambda_s_m);
    CHECK(a.hammer.width_m == b.hammer.width_m);
    CHECK(std::fabs(a.unison * a.hammer.felt_force_1mm_n / (b.unison * b.hammer.felt_force_1mm_n) - 1.0) <
          1e-15);
    const double to_the_end_m = b.hammer.strike_position * b.strings[0].length_m;
    CHECK(0.5 * b.hammer.width_m <= 0.75 * to_the_end_m);
  }
}

// The strike points of the default keys. A hammer at the fraction x of a string gives partial n the weight
// sin(n pi x): at 1/8 on every key, as it was until 2026-12-23, partials 8, 16 and 24 are missing on all 88.
// Here no key is without its 8th, and no partial up to the 24th is missing on more than a few neighbors, but
// for the 17th: the low bass is struck at about 2/17 of its strings, 1/8.5, as on the grand that was
// recorded.
TEST_CASE("the hammers strike each key at its own place, and no low partial is missing on many keys",
          "[string_key][tables]") {
  double last = 1.0;
  int missing[25] = {};
  for (int note = 21; note <= 108; ++note) {
    const bdsm::StringKeySpec s = bdsm::default_piano_key(note, 48000.0);
    const double x = s.hammer.strike_position;
    INFO("MIDI " << note << ": 1/" << 1.0 / x);
    if (note > 48) CHECK(x < last);  // from C3 up nearer the end, key by key
    last = x;
    CHECK(x > 1.0 / 16.5);
    CHECK(x < 1.0 / 8.2);
    CHECK(std::fabs(std::sin(8.0 * bdsmtest::kPi * x)) > 0.08);
    for (int n = 1; n <= 24; ++n) missing[n] += std::fabs(std::sin(n * bdsmtest::kPi * x)) < 0.05 ? 1 : 0;
    // The felt ends a quarter of the way or more before the string does.
    CHECK(0.5 * s.hammer.width_m <= 0.75 * x * s.strings[0].length_m * (1.0 + 1e-12));
  }
  for (int n = 1; n <= 24; ++n) {
    INFO("partial " << n << " missing on " << missing[n] << " keys");
    CHECK(missing[n] <= (n == 17 ? 15 : 4));
  }
}

// The default table tunes each string as an isolated string (rigid, hinged ends): its
// first partial f1 = f0 sqrt(1 + B), not the flexible f0, is equal-tempered with A4 =
// 440 Hz, and unison and polarization detunes are offsets of f1 in cents. This checks the
// formula, not a rendered pitch; on its board the key's pitch moves (next test).
TEST_CASE("every default key's isolated first partial is equal-tempered, A4 = 440 Hz",
          "[string_key][tuning]") {
  double worst_et = 0.0, worst_detune = 0.0;
  for (int note = 21; note <= 108; ++note) {
    const bdsm::StringKeySpec spec = bdsm::default_piano_key(note, 48000.0);
    const double et = 440.0 * std::pow(2.0, (note - 69) / 12.0);
    INFO("note " << note);
    CHECK(bdsm::midi_note_hz(note) == Catch::Approx(et).epsilon(1e-14));
    const double f1 = bdsm::string_mode_freq(spec.strings[0], 1);
    const double err = bdsmtest::cents(f1, et);
    worst_et = std::fmax(worst_et, std::fabs(err));
    CHECK(std::fabs(err) < 0.01);
    // Layout: one string up to E1, two up to E2, three from F2, where the plain strings begin.
    CHECK(spec.unison == (note < 29 ? 1 : (note < 41 ? 2 : 3)));
    const double detune[3] = {0.0, spec.unison >= 2 ? 1.0 : 0.0, spec.unison >= 3 ? -1.0 : 0.0};
    for (int i = 0; i < spec.unison; ++i) {
      CHECK(spec.detune_cents[i] == detune[i]);
      const double fi = bdsm::string_mode_freq(bdsm::StringKey<float>::tuned(spec, i), 1);
      const double fh = bdsm::string_mode_freq(bdsm::StringKey<float>::polarized(spec, i, 1), 1);
      const double e_unison = bdsmtest::cents(fi, et) - spec.detune_cents[i];
      const double e_pol = bdsmtest::cents(fh, fi) - spec.polarization_detune_cents;
      worst_detune = std::fmax(worst_detune, std::fmax(std::fabs(e_unison), std::fabs(e_pol)));
      CHECK(std::fabs(e_unison) < 0.01);
      CHECK(std::fabs(e_pol) < 1e-6);
    }
  }
  INFO("worst first-partial error " << worst_et << " cents, worst detune error " << worst_detune << " cents");
  CHECK(worst_et < 1e-6);
  CHECK(worst_detune < 1e-6);
}

namespace {

/// Frequency [Hz] of the component of x near f_hz, from sample i0 on, by phase slope:
/// heterodyne it to 0 Hz, low-pass with two boxcars of 8 periods (their nulls sit on the
/// image at -2 f and next to the other, slightly inharmonic, partials), fit the unwrapped
/// phase against time with weights |y|^2, and refine from the new estimate. Unbiased for
/// one decaying sinusoid (an uncoupled string reads its f1 to 2e-5 cents); for components
/// that beat it reads the window's mean phase slope.
double partial_freq_hz(const std::vector<float>& x, double fs, double f_hz, std::size_t i0) {
  using cd = std::complex<double>;
  for (int iter = 0; iter < 3; ++iter) {
    const auto len = static_cast<std::size_t>(std::lround(8.0 * fs / f_hz));
    REQUIRE(x.size() > i0 + 3 * len);
    const double w = 2.0 * bdsmtest::kPi * f_hz / fs;
    std::vector<cd> y;
    for (std::size_t k = i0; k < x.size(); ++k)
      y.push_back(static_cast<double>(x[k]) * std::polar(1.0, -w * static_cast<double>(k)));
    for (int pass = 0; pass < 2; ++pass) {
      std::vector<cd> sum;
      cd acc = 0.0;
      for (std::size_t k = 0; k < y.size(); ++k) {
        acc += y[k];
        if (k >= len) acc -= y[k - len];
        if (k + 1 >= len) sum.push_back(acc);
      }
      y.swap(sum);
    }
    double peak = 0.0;
    for (const cd& v : y) peak = std::fmax(peak, std::norm(v));
    double sw = 0.0, st = 0.0, sp = 0.0, stt = 0.0, stp = 0.0, phase = std::arg(y[0]);
    for (std::size_t j = 0; j < y.size(); ++j) {
      if (j > 0) phase += std::arg(y[j] * std::conj(y[j - 1]));
      const double wt = std::norm(y[j]) / peak;
      const double t = static_cast<double>(j) / fs;
      sw += wt;
      st += wt * t;
      sp += wt * phase;
      stt += wt * t * t;
      stp += wt * t * phase;
    }
    f_hz += (sw * stp - st * sp) / (sw * stt - st * st) / (2.0 * bdsmtest::kPi);
  }
  return f_hz;
}

/// First-partial shift [cents] of a string whose bridge end sits on a board of admittance
/// Y_b instead of a rigid end. With Z0 = sqrt(T mu), tan(beta L) = j Z0 Y_b gives
/// Re(omega_1) = omega_1 (1 - Z0 Im(Y_b) / pi) to first order in Z0 |Y_b|: a board whose
/// reactance is a spring's (Im Y_b > 0) flattens the string. Y_b is the realized board
/// mode (its mapped damping and stiffness, ADR-0001 2.3).
double bridge_shift_cents(const bdsm::StringPhysics& s, const bdsm::ModeCoeffs& board) {
  const double w = 2.0 * bdsmtest::kPi * bdsm::string_mode_freq(s, 1);
  const double z0 = std::sqrt(s.tension_n * bdsm::string_mu(s));
  const std::complex<double> yb =
      1.0 / std::complex<double>(board.damping, w * board.mass - board.stiffness / w);
  return bdsmtest::cents(1.0 - z0 * yb.imag() / bdsmtest::kPi, 1.0);
}

struct KeySignals {
  std::vector<float> out, pickup;
};

/// Strike a key of sample type T at a MIDI velocity and render seconds of its output and string
/// pickup.
template <class T>
KeySignals render_key(const bdsm::StringKeySpec& spec, double velocity, double seconds) {
  OwnedKey<T> k(spec);
  REQUIRE(k.status == bdsm::Status::ok);
  bdsm::DenormalGuard guard;
  REQUIRE(k.key->strike_velocity(velocity));
  const auto n = static_cast<std::size_t>(seconds * spec.fs);
  KeySignals r{std::vector<float>(n), std::vector<float>(n)};
  bdsm::KeyTelemetry tel;
  tel.pickup = r.pickup.data();
  k.key->process(r.out.data(), static_cast<int>(n), &tel);
  return r;
}

}  // namespace

// The table tunes isolated strings; the key it renders is not equal-tempered. The bridge
// is not rigid: below 503 Hz the M2 placeholder board's reactance is a spring's, the
// string's end gives way, and the first partial goes flat, by about 7 cents at A0 and a
// fraction of a cent at C4 (above 503 Hz the reactance is a mass's and the treble is
// slightly sharp). This test pins the rendered pitch as a regression guard, not an ET
// claim, and checks that the flattening is the bridge termination's:
//   - the uncoupled string (rigid end) reads its analytic f1, so the measurement is right;
//   - the vertical polarization alone on the board reads the impedance-terminated string;
//   - the default key (both polarizations; pickup and board output) stays in a band
//     around the values measured with a Steinway B's strings, 2026-12-23 (M2's own strings
//     gave -6.65 and -7.42 cents at A0, -0.15 and -0.51 at C4). A0 at 44.1 and 96 kHz was
//     within 0.15 c of 48 kHz at M2.
TEST_CASE("the board flattens the rendered first partial: A0 and C4 regression bands",
          "[string_key][tuning]") {
  const double fs = 48000.0;
  const double seconds = 2.0;
  const auto i0 = static_cast<std::size_t>(0.05 * fs);  // after the hammer has left
  struct Band {
    int note;
    double pickup_cents, out_cents, band_cents;  ///< default key: measured, and the band's half-width
    double physics_cents;                        ///< vertical alone vs the terminated string
  };
  // 48 kHz, unison 1, velocity 64, 0.05-2 s; float and double agree to 1e-4 c.
  const Band bands[] = {
      {.note = 21, .pickup_cents = -6.47, .out_cents = -7.23, .band_cents = 0.25, .physics_cents = 0.05},
      {.note = 60, .pickup_cents = -0.09, .out_cents = -0.49, .band_cents = 0.10, .physics_cents = 0.02},
  };
  auto run = [&](auto tag) {
    using T = decltype(tag);
    for (const Band& b : bands) {
      bdsm::StringKeySpec spec = bdsm::default_piano_key(b.note, fs);
      spec.unison = 1;  // as the M2 renders
      const double et = bdsm::midi_note_hz(b.note);
      const auto pitch = [&](const std::vector<float>& x) {
        return bdsmtest::cents(partial_freq_hz(x, fs, et, i0), et);
      };

      bdsm::StringKeySpec rigid = spec;
      rigid.attach_to_board = false;
      const double c_rigid = pitch(render_key<T>(rigid, 64.0, seconds).pickup);

      bdsm::StringKeySpec vertical = spec;
      vertical.horizontal_admittance_factor = 0.0;
      bdsm::ModeCoeffs board;
      REQUIRE(bdsm::design_physical_mode(spec.board.mass_kg, spec.board.resistance_kg_s,
                                         spec.board.stiffness_n_m, fs, board) == bdsm::Status::ok);
      const double c_predicted = bridge_shift_cents(spec.strings[0], board);
      const double c_vertical = pitch(render_key<T>(vertical, 64.0, seconds).pickup);

      const KeySignals key = render_key<T>(spec, 64.0, seconds);
      const double c_pickup = pitch(key.pickup);
      const double c_out = pitch(key.out);

      INFO((sizeof(T) == 4 ? "float" : "double")
           << ", note " << b.note << ": rigid end " << c_rigid << " c; vertical only " << c_vertical
           << " c, predicted " << c_predicted << " c; default key pickup " << c_pickup << " c, output "
           << c_out << " c");
      CHECK(std::fabs(c_rigid) < 0.005);
      CHECK(c_predicted < 0.0);
      CHECK(c_vertical == bdsmtest::within(c_predicted, b.physics_cents));
      CHECK(c_pickup == bdsmtest::within(b.pickup_cents, b.band_cents));
      CHECK(c_out == bdsmtest::within(b.out_cents, b.band_cents));
    }
  };
  run(double{});
  run(float{});
}

// ------------------------------------------------------------------ board mobility (ADR-0001 2.3)

namespace {

/// Driving-point mobility [m/(N s)] of a one-mode bank at f_hz (fs / f_hz an integer): a
/// cosine effort, held over each step, drives the port, and once the transient has died
/// the step-mean flow (flow_now + flow_end) / 2 is projected on the effort over whole
/// periods.
std::complex<double> bank_mobility(const bdsm::ModeCoeffs& c, double fs, double f_hz) {
  bdsmtest::OwnedBank<double> b(1, 1, fs);
  b.bank.set_mode(0, c);
  b.bank.set_weight(0, 0, 1.0);
  b.bank.prepare();
  const double w = 2.0 * bdsmtest::kPi * f_hz / fs;
  const long settle = std::lround(0.25 * fs);  // the slow poles below decay in 1-2.5 ms
  const long span = 4 * std::lround(fs / f_hz);
  std::complex<double> fu = 0.0, uu = 0.0;
  for (long n = 0; n < settle + span; ++n) {
    const double u = std::cos(w * static_cast<double>(n));
    b.bank.free_pass(nullptr);
    b.bank.apply(&u);
    if (n < settle) continue;
    const std::complex<double> ph = std::polar(1.0, -w * static_cast<double>(n));
    fu += 0.5 * (b.bank.flow_now(0) + b.bank.flow_end(0)) * ph;
    uu += u * ph;
  }
  return fu / uu;
}

}  // namespace

// Pole matching keeps a heavily damped physical mode's poles but not its impedance level
// (ADR-0001 2.3): for a fast real pole s_f the mapped damping and stiffness are c and k
// scaled by about tanh(x)/x, x = |s_f| / (2 fs), while the mass is not. This pins the
// figures the ADR and design_physical_mode quote: the key's lumped board is realized as
// 489.5 kg/s and 1.957e5 N/m and is 2.0-2.2% too mobile from 10 Hz to 1 kHz, 0.9% at
// 3 kHz (where the unscaled mass starts to count); a damper-like element of 2 g,
// 2000 kg/s and 2e6 N/m is about 10 times too mobile.
TEST_CASE("the key's board is 2.0-2.2% too mobile to 1 kHz and 0.9% at 3 kHz (ADR-0001 2.3)",
          "[string_key][board]") {
  const double fs = 48000.0;
  const bdsm::LumpedBoardSpec board = bdsm::default_piano_key(60, fs).board;
  REQUIRE(board.mass_kg == 0.02);
  REQUIRE(board.resistance_kg_s == 500.0);
  REQUIRE(board.stiffness_n_m == 2.0e5);
  bdsm::ModeCoeffs realized;
  REQUIRE(bdsm::design_physical_mode(board.mass_kg, board.resistance_kg_s, board.stiffness_n_m, fs,
                                     realized) == bdsm::Status::ok);
  // The realized values are stated to four significant figures; each margin is half a unit in the
  // last place (absolute, in kg/s and N/m).
  CHECK(realized.damping == bdsmtest::within(489.5, 0.05));
  CHECK(realized.stiffness == bdsmtest::within(1.957e5, 50.0));
  struct Element {
    const char* name;
    double mass_kg, damping_kg_s, stiffness_n_m;
    double lo, hi;  ///< |Y| over the physical |Y| from 10 Hz to 1 kHz
    double at_3k;   ///< ... at 3 kHz, within 0.0005 (0: not checked)
  };
  const Element elements[] = {
      {"M2 board", board.mass_kg, board.resistance_kg_s, board.stiffness_n_m, 1.020, 1.022, 1.0085},
      {"damper-like", 2.0e-3, 2000.0, 2.0e6, 10.0, 10.5, 0.0},
  };
  for (const Element& e : elements) {
    INFO(e.name);
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_physical_mode(e.mass_kg, e.damping_kg_s, e.stiffness_n_m, fs, c) ==
            bdsm::Status::ok);
    const double disc = e.damping_kg_s * e.damping_kg_s - 4.0 * e.mass_kg * e.stiffness_n_m;
    REQUIRE(disc > 0.0);  // overdamped: two real poles
    const double x = (e.damping_kg_s + std::sqrt(disc)) / (2.0 * e.mass_kg) / (2.0 * fs);
    const double scale = std::tanh(x) / x;
    CHECK(c.damping == Catch::Approx(e.damping_kg_s * scale).epsilon(0.02));
    CHECK(c.stiffness == Catch::Approx(e.stiffness_n_m * scale).epsilon(0.02));
    const auto ratio = [&](double f_hz) {
      const double w = 2.0 * bdsmtest::kPi * f_hz;
      const std::complex<double> z_phys(e.damping_kg_s, w * e.mass_kg - e.stiffness_n_m / w);
      return std::abs(bank_mobility(c, fs, f_hz)) * std::abs(z_phys);
    };
    for (double f : {10.0, 30.0, 100.0, 300.0, 1000.0}) {
      INFO(f << " Hz");
      const double r = ratio(f);
      CHECK(r >= e.lo);
      CHECK(r <= e.hi);
    }
    if (e.at_3k > 0.0) CHECK(ratio(3000.0) == bdsmtest::within(e.at_3k, 0.0005));
  }
}

// ===========================================================================================================
// What a string gives to its bridge
// ===========================================================================================================

namespace {

/// How fast partial n (from 1) of string p dies away [1/s] with its end on a bridge that is a plain
/// resistance of r_kg_s and is stepped at fs: the string steps with it (K = 0), or K times as often.
/// bridge_fs is what configure_cb_string is given.
///
/// The string is pushed for one sample and rings. A window of 50 ms on the motion of the mode n, turned back
/// by the partial's frequency, is a filter 80 Hz to either side: it leaves the partial alone, whose amplitude
/// is read twice, 0.1 s apart.
double partial_loss(const bdsm::StringPhysics& p, int n, double r_kg_s, double fs, int K, double bridge_fs) {
  const int modes = bdsm::string_mode_count(p, fs);
  const double fs_string = K > 0 ? K * fs : fs;
  // The bridge: a body too light to matter (its inertia is 0.2% of the resistance at 15 kHz) on a dashpot,
  // by the trapezoidal rule itself, which gives a dashpot its resistance at every frequency.
  bdsm::HeapArena bridge_arena(bdsm::ModalBank<double>::required_bytes(1, 1));
  bdsm::ModalBank<double> bridge;
  REQUIRE(bridge.init(bridge_arena, 1, 1, fs) == bdsm::Status::ok);
  bdsm::ModeCoeffs c;
  REQUIRE(bdsm::design_bilinear_mode(1e-5, r_kg_s, 0.0, fs, c) == bdsm::Status::ok);
  bridge.set_mode(0, c);
  bridge.set_weight(0, 0, 1.0);
  bridge.prepare();
  bdsm::HeapArena string_arena(bdsm::CBString<double>::required_bytes(modes, 1));
  bdsm::CBString<double> str;
  REQUIRE(str.init(string_arena, modes, 1, fs_string) == bdsm::Status::ok);
  const double at[1] = {0.09};  // no node of the partials asked for
  REQUIRE(bdsm::configure_cb_string(str, p, at, bridge_fs) == bdsm::Status::ok);

  bdsm::Cluster<double>::Capacity cap;
  cap.banks = 1;
  cap.strings = 1;
  cap.ports = cap.junctions = cap.contacts = cap.terms = 0;
  cap.host_ports = 1;
  cap.substep_groups = K > 0 ? 1 : 0;
  bdsmtest::OwnedCluster<double> host(cap, fs);
  REQUIRE(host.cluster.add_bank(&bridge) == 0);
  cap.banks = cap.host_ports = cap.substep_groups = 0;
  bdsmtest::OwnedCluster<double> fast(cap, fs_string);
  bdsm::HeapArena group_arena(bdsm::SubstepGroup<double>::required_bytes(modes, K > 0 ? K : 1));
  bdsm::SubstepGroup<double> group;
  if (K > 0) {
    REQUIRE(group.init(group_arena, &fast.cluster, K, modes) == bdsm::Status::ok);
    const int g = host.cluster.add_substep_group(&group);
    REQUIRE(fast.cluster.add_string(&str) == 0);
    REQUIRE(host.cluster.add_substep_string(g, 0, 0, 0, 1.0) >= 0);
  } else {
    REQUIRE(host.cluster.add_string(&str, 0, 0, 1.0) == 0);
  }
  REQUIRE(host.cluster.prepare() == bdsm::Status::ok);

  const auto width = static_cast<int>(0.05 * fs), apart = static_cast<int>(0.1 * fs);
  const double turn = 2.0 * bdsmtest::kPi * bdsm::string_mode_freq(p, n) / fs;
  std::complex<double> z[2];
  (K > 0 ? fast : host).cluster.external_string_effort(0, 0, 1.0);
  for (int i = 0; i < apart + width; ++i) {
    host.cluster.step();
    const std::complex<double> back =
        str.bank().position(n - 1) * std::polar(1.0, -std::fmod(turn * i, 2.0 * bdsmtest::kPi));
    for (int j = 0; j < 2; ++j) {
      const double x = 2.0 * bdsmtest::kPi * (i - j * apart + 0.5) / width;
      if (x > 0.0 && x < 2.0 * bdsmtest::kPi)  // four cosines (Blackman and Harris): side lobes 92 dB down
        z[j] += back *
                (0.35875 - 0.48829 * std::cos(x) + 0.14128 * std::cos(2.0 * x) - 0.01168 * std::cos(3.0 * x));
    }
  }
  return std::log(std::abs(z[0]) / std::abs(z[1])) * fs / apart;
}

}  // namespace

// Claim: with its weights at their level (bridge_end_level) a string loses to its bridge what the string's
// equations say, whether it steps with the bridge or in small steps; without them the loss is short by
// (sin x / x)^2, x = pi f / fs with the *bridge's* rate in both cases (ADR-0004's question 9).
// Method: a C7 string whose own loss is small and the same for all partials, on a bridge that only resists.
// Partial n pushes a still end with the force M_qb,n omega_n^2 q, which takes the power (force)^2 / 2 R from
// it, so it dies away by mu L omega_n^2 / (n^2 pi^2 R) more than by itself. Within 1e-4 of that at
// partials from 2 to 15 kHz (measured 2e-5; without the level the loss is 28% short at 15 kHz at 48 kHz).
TEST_CASE("a string gives its bridge what the string's equations say, in small steps too", "[string_key]") {
  bdsm::StringPhysics p = bdsm::default_piano_key(96, 48000.0).strings[0];
  p.loss_law = false;
  p.b1 = 0.5;
  p.b2 = 0.0;
  constexpr double kResistance = 400.0;
  struct Case {
    double fs;
    int substeps;
  };
  for (const Case c : {Case{48000.0, 0}, Case{48000.0, 4}, Case{44100.0, 0}, Case{96000.0, 0}}) {
    const int modes = bdsm::string_mode_count(p, c.fs);
    REQUIRE(modes >= 6);
    for (const int n : {1, 3, modes}) {
      const double omega = 2.0 * bdsmtest::kPi * bdsm::string_mode_freq(p, n), x = 0.5 * omega / c.fs;
      const double right = bdsm::string_mu(p) * p.length_m * omega * omega /
                           (n * n * bdsmtest::kPi * bdsmtest::kPi * kResistance);
      const double level = partial_loss(p, n, kResistance, c.fs, c.substeps, c.fs) - p.b1;
      const double plain = partial_loss(p, n, kResistance, c.fs, c.substeps, 0.0) - p.b1;
      INFO(c.fs << " Hz, K " << c.substeps << ", partial " << n << " at " << omega / (2.0 * bdsmtest::kPi)
                << " Hz: " << level / right << " and without the level " << plain / right << " of " << right
                << " 1/s; (sin x / x)^2 = " << std::pow(std::sin(x) / x, 2));
      CHECK(std::fabs(level / right - 1.0) < 1e-4);
      CHECK(std::fabs(plain / right / std::pow(std::sin(x) / x, 2) - 1.0) < 1e-4);
    }
  }
}
