// StringKey (the M2 key): spec validation before anything is built, string mode counts
// against the sample rate, and strike() on keys that cannot take it.
#include <climits>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/resonators/string_modes.hpp"

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/// A key with its own arena (bytes = 0: exactly required_bytes(spec)).
template <class T>
struct OwnedKey {
  std::unique_ptr<pm::HeapArena> arena;
  std::unique_ptr<pm::StringKey<T>> key = std::make_unique<pm::StringKey<T>>();
  pm::Status status = pm::Status::not_ready;
  explicit OwnedKey(const pm::StringKeySpec& spec, std::size_t bytes = 0) {
    arena = std::make_unique<pm::HeapArena>(bytes != 0 ? bytes : pm::StringKey<T>::required_bytes(spec));
    status = key->init(*arena, spec);
  }
};

std::string invalid_field(const pm::StringKeySpec& spec) {
  const char* f = pm::StringKey<float>::invalid_field(spec);
  return f != nullptr ? f : "(valid)";
}

/// Heap spec, as the Python bindings hold it.
std::unique_ptr<pm::StringKeySpec> c4_spec(int unison) {
  auto spec = std::make_unique<pm::StringKeySpec>(pm::default_piano_key(60, 48000.0));
  spec->unison = unison;
  return spec;
}

/// init() must reject the spec before it touches the arena or the key.
void check_rejected(const pm::StringKeySpec& spec, const std::string& field) {
  INFO("expected field " << field);
  CHECK(invalid_field(spec) == field);
  CHECK(pm::StringKey<float>::required_bytes(spec) == 0);
  CHECK(pm::StringKey<double>::required_bytes(spec) == 0);
  pm::HeapArena arena(std::size_t{1} << 20);
  auto key = std::make_unique<pm::StringKey<float>>();
  CHECK(key->init(arena, spec) == pm::Status::invalid_argument);
  CHECK(arena.used() == 0);
  CHECK_FALSE(key->ready());
  CHECK(key->string_modes(0) == 0);
}

}  // namespace

// ------------------------------------------------------------------ mode counts (crit02)

TEST_CASE("string_mode_count keeps no mode when the fundamental does not fit", "[string_key][modes]") {
  pm::StringPhysics s;
  s.tension_n = pm::string_tension_for_f0(s, 4000.0);
  REQUIRE(pm::string_mode_freq(s, 1) > 0.45 * 8000.0);
  CHECK(pm::string_mode_count(s, 8000.0) == 0);
  CHECK(pm::string_mode_count(s, 48000.0) >= 1);
  s.max_freq_hz = 0.9 * pm::string_mode_freq(s, 1);
  CHECK(pm::string_mode_count(s, 48000.0) == 0);
  s.max_freq_hz = 16000.0;
  s.max_modes = 0;
  CHECK(pm::string_mode_count(s, 48000.0) == 0);
  s.max_modes = 96;
  for (double fs : {0.0, -48000.0, kNaN, kInf}) CHECK(pm::string_mode_count(s, fs) == 0);
  s.tension_n = -1.0;  // no finite frequency
  CHECK(pm::string_mode_count(s, 48000.0) == 0);
  // The kept modes are exactly those below min(max_freq_hz, 0.45 fs), up to the cap.
  pm::StringPhysics c4 = pm::default_piano_key(60, 48000.0).strings[0];
  for (double fs : {44100.0, 48000.0, 96000.0}) {
    const int n = pm::string_mode_count(c4, fs);
    const double limit = std::fmin(c4.max_freq_hz, 0.45 * fs);
    REQUIRE(n >= 1);
    CHECK(pm::string_mode_freq(c4, n) < limit);
    CHECK((n == c4.max_modes || pm::string_mode_freq(c4, n + 1) >= limit));
  }
}

TEST_CASE("a key whose fundamental is not below 0.45 fs is rejected before anything is built",
          "[string_key][modes]") {
  const pm::StringKeySpec c8 = pm::default_piano_key(108, 8000.0);
  CHECK(pm::string_mode_count(c8.strings[0], 8000.0) == 0);
  check_rejected(c8, "strings");
  // At 8 kHz a key builds exactly when every string's fundamental is below 3600 Hz:
  // the top three keys do not (A#7 and up), A7 does.
  const double fs = 8000.0;
  int rejected = 0;
  for (int note = 21; note <= 108; ++note) {
    const pm::StringKeySpec spec = pm::default_piano_key(note, fs);
    bool fits = true;
    for (int i = 0; i < spec.unison; ++i)
      for (int pol = 0; pol < 2; ++pol)
        fits = fits && pm::string_mode_freq(pm::StringKey<float>::polarized(spec, i, pol), 1) < 0.45 * fs;
    OwnedKey<float> k(spec, std::size_t{1} << 20);
    INFO("note " << note);
    CHECK(k.status == (fits ? pm::Status::ok : pm::Status::invalid_argument));
    if (!fits) {
      ++rejected;
      CHECK(k.arena->used() == 0);
      CHECK_FALSE(k.key->ready());
    }
  }
  CHECK(rejected == 3);
  CHECK(OwnedKey<float>(pm::default_piano_key(105, fs)).status == pm::Status::ok);
}

TEST_CASE("all 88 keys build at 44.1, 48 and 96 kHz with every mode below the limit", "[string_key][modes]") {
  for (double fs : {44100.0, 48000.0, 96000.0}) {
    for (int note = 21; note <= 108; ++note) {
      const pm::StringKeySpec spec = pm::default_piano_key(note, fs);
      INFO("fs " << fs << " note " << note);
      CHECK(invalid_field(spec) == "(valid)");
      OwnedKey<float> k(spec);
      REQUIRE(k.status == pm::Status::ok);
      for (int i = 0; i < spec.unison; ++i) {
        const pm::StringPhysics sp = pm::StringKey<float>::polarized(spec, i, 0);
        const int n = k.key->string_modes(i);
        CHECK(n >= 1);
        CHECK(n == pm::string_mode_count(sp, fs));
        CHECK(pm::string_mode_freq(sp, n) < std::fmin(sp.max_freq_hz, 0.45 * fs));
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
  CHECK(OwnedKey<float>(*spec).status == pm::Status::ok);
  spec->unison = 3;
  CHECK(invalid_field(*spec) == "detune_cents");
  spec->detune_cents[2] = 0.0;
  CHECK(invalid_field(*spec) == "strings");
}

TEST_CASE("string_modes and contact_id are bounds-checked", "[string_key][validation]") {
  OwnedKey<float> k(*c4_spec(1));
  REQUIRE(k.status == pm::Status::ok);
  const pm::StringKeySpec& spec = k.key->spec();
  CHECK(k.key->string_modes(0) ==
        pm::string_mode_count(pm::StringKey<float>::polarized(spec, 0, 0), spec.fs));
  CHECK(k.key->string_modes(0) > 0);
  for (int i : {1, 2, 3, 6, -1, 1000, INT_MAX, INT_MIN}) {
    INFO("index " << i);
    CHECK(k.key->string_modes(i) == 0);
    CHECK(k.key->contact_id(i) == -1);
  }
  CHECK(k.key->contact_id(0) >= 0);
  OwnedKey<float> k3(*c4_spec(3));
  REQUIRE(k3.status == pm::Status::ok);
  for (int i = 0; i < 3; ++i) CHECK(k3.key->string_modes(i) > 0);
  CHECK(k3.key->string_modes(3) == 0);
  // No string past the table: tuned() of a bad index is not a string.
  CHECK(pm::string_mode_count(pm::StringKey<float>::tuned(spec, 3), 48000.0) == 0);
  CHECK(pm::string_mode_count(pm::StringKey<float>::tuned(spec, -1), 48000.0) == 0);
}

TEST_CASE("init rejects out-of-range spec fields before touching the arena", "[string_key][validation]") {
  struct Case {
    const char* field;
    std::function<void(pm::StringKeySpec&)> set;
  };
  const Case cases[] = {
      {"fs", [](pm::StringKeySpec& s) { s.fs = 0.0; }},
      {"fs", [](pm::StringKeySpec& s) { s.fs = -48000.0; }},
      {"fs", [](pm::StringKeySpec& s) { s.fs = kInf; }},
      {"fs", [](pm::StringKeySpec& s) { s.fs = kNaN; }},
      {"hammer.mass_kg", [](pm::StringKeySpec& s) { s.hammer.mass_kg = 0.0; }},
      {"hammer.mass_kg", [](pm::StringKeySpec& s) { s.hammer.mass_kg = kInf; }},
      {"hammer.mass_kg", [](pm::StringKeySpec& s) { s.hammer.mass_kg = kNaN; }},
      {"hammer.strike_position", [](pm::StringKeySpec& s) { s.hammer.strike_position = 0.0; }},
      {"hammer.strike_position", [](pm::StringKeySpec& s) { s.hammer.strike_position = 1.0; }},
      {"hammer.strike_position", [](pm::StringKeySpec& s) { s.hammer.strike_position = kNaN; }},
      {"hammer.horizontal_fraction", [](pm::StringKeySpec& s) { s.hammer.horizontal_fraction = -0.1; }},
      {"hammer.horizontal_fraction", [](pm::StringKeySpec& s) { s.hammer.horizontal_fraction = kNaN; }},
      {"hammer.v_min_mps", [](pm::StringKeySpec& s) { s.hammer.v_min_mps = 0.0; }},
      {"hammer.v_max_mps", [](pm::StringKeySpec& s) { s.hammer.v_max_mps = kInf; }},
      {"hammer.catch_distance_m", [](pm::StringKeySpec& s) { s.hammer.catch_distance_m = -0.01; }},
      {"board", [](pm::StringKeySpec& s) { s.board.mass_kg = 0.0; }},
      {"board", [](pm::StringKeySpec& s) { s.board.mass_kg = -1.0; }},
      {"board", [](pm::StringKeySpec& s) { s.board.mass_kg = kNaN; }},
      {"board", [](pm::StringKeySpec& s) { s.board.resistance_kg_s = -1.0; }},
      {"board", [](pm::StringKeySpec& s) { s.board.stiffness_n_m = kInf; }},
      {"board", [](pm::StringKeySpec& s) { s.board.stiffness_n_m = 1e15; }},  // resonance above Nyquist
      {"horizontal_admittance_factor", [](pm::StringKeySpec& s) { s.horizontal_admittance_factor = -0.1; }},
      {"polarization_detune_cents", [](pm::StringKeySpec& s) { s.polarization_detune_cents = kNaN; }},
      {"pickup_position", [](pm::StringKeySpec& s) { s.pickup_position = 0.0; }},
      {"pickup_position", [](pm::StringKeySpec& s) { s.pickup_position = 1.0; }},
      {"pickup_position", [](pm::StringKeySpec& s) { s.pickup_position = 1.5; }},
      {"pickup_position", [](pm::StringKeySpec& s) { s.pickup_position = kNaN; }},
      {"output_gain", [](pm::StringKeySpec& s) { s.output_gain = kInf; }},
      {"detune_cents", [](pm::StringKeySpec& s) { s.detune_cents[1] = kInf; }},
      {"strings", [](pm::StringKeySpec& s) { s.strings[0].tension_n = -1.0; }},
      {"strings", [](pm::StringKeySpec& s) { s.strings[1].length_m = 0.0; }},
      {"strings", [](pm::StringKeySpec& s) { s.strings[2].youngs_pa = -2e11; }},
      {"strings", [](pm::StringKeySpec& s) { s.strings[0].b1 = -0.5; }},
      {"strings", [](pm::StringKeySpec& s) { s.strings[0].max_modes = 0; }},
      {"strings", [](pm::StringKeySpec& s) { s.strings[0].winding_mass_kg_m = kNaN; }},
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
  const std::function<void(pm::HammerSpec&)> bad_felt[] = {
      [](pm::HammerSpec& h) { h.felt_alpha = 0.8; },
      [](pm::HammerSpec& h) { h.felt_alpha = kNaN; },
      [](pm::HammerSpec& h) { h.felt_alpha = 1e6; },  // d_ref^alpha underflows: k = inf
      [](pm::HammerSpec& h) { h.felt_force_1mm_n = 0.0; },
      [](pm::HammerSpec& h) { h.felt_force_1mm_n = kInf; },
      [](pm::HammerSpec& h) { h.felt_lambda_s_m = -0.1; },
      [](pm::HammerSpec& h) { h.felt_lambda_s_m = kInf; },
  };
  for (const auto& set : bad_felt) {
    auto spec = c4_spec(3);
    set(spec->hammer);
    check_rejected(*spec, "hammer.felt");
  }
  // A valid spec in an arena that is too small: a real arena failure.
  auto spec = c4_spec(3);
  const std::size_t bytes = pm::StringKey<float>::required_bytes(*spec);
  REQUIRE(bytes > 0);
  OwnedKey<float> small(*spec, bytes / 2);
  CHECK(small.status == pm::Status::out_of_memory);
  CHECK_FALSE(small.key->ready());
  OwnedKey<float> exact(*spec, bytes);
  CHECK(exact.status == pm::Status::ok);
  CHECK(exact.key->ready());
}

// ------------------------------------------------------------------ strike guards (conf19)

TEST_CASE("strike is ignored on a key that is not ready and for a speed that is not finite and positive",
          "[string_key][strike]") {
  auto idle = std::make_unique<pm::StringKey<double>>();  // never initialized
  CHECK_FALSE(idle->strike(2.0));
  CHECK_FALSE(idle->strike_velocity(64.0));
  float out[16];
  for (float& x : out) x = 1.0f;
  idle->process(out, 16);
  for (float x : out) CHECK(x == 0.0f);

  auto spec = c4_spec(3);
  OwnedKey<double> k(*spec);
  REQUIRE(k.status == pm::Status::ok);
  const double rest = -spec->hammer.catch_distance_m;
  for (double v : {0.0, -1.0, kNaN, kInf, -kInf}) {
    INFO("speed " << v);
    CHECK_FALSE(k.key->strike(v));
    CHECK(k.key->hammer().velocity(0) == 0.0);
    for (int i = 0; i < 3; ++i)
      CHECK(k.key->cluster().contact_state(k.key->contact_id(i)).compression == rest);
  }
  CHECK_FALSE(k.key->strike_velocity(kNaN));
  CHECK(k.key->strike_velocity(64.0));
  CHECK(k.key->hammer().velocity(0) == spec->hammer.speed_for_velocity(64.0));
}
