// -- Tests / Piano: the assembly of the 88 keys, against the parts it is made of ----------------------------
// OBJECT:    piano.hpp, piano_spec.hpp and piano_strings.hpp: the strings' table, the builder, the playing,
//            the energy books.
// INVARIANT: what piano.hpp's header states. The parts (a string, a felt, the bridge, a damper, the case, the
//            control layer) have tests of their own; what can go wrong here is the wiring: a string on the
//            wrong row, a hammer on the wrong strings, a damper on another key, a joule booked twice or not
//            at all, an event that acts a sample off when the block ends there.
// ENFORCED:  test: this file, in the default test run; one case is tagged [T3] (energy), one [B24] (blocks).
// SEE:       piano.hpp; test_wire.cpp and test_assembly_process.cpp (BridgeKey, the reference used here).
//
// How the wiring is checked. A key alone on the piano's board is, in physics, exactly a BridgeKey, whose own
// tests hold it to the board, the felts and the FDN. So one key inside the piano is compared with a BridgeKey
// of the same data, and must give its bits. What a BridgeKey does not have (dampers, una corda, gaps, many
// keys, MIDI) is checked by laws that hold whatever the numbers are: energy is conserved step by step, all
// felts of one key measure one hammer, the same events give the same bits however the stream is cut.
//
// Most cases build a piano of a few keys (PianoKeySpec::present), which steps ten times as fast as the whole
// one; "a performance closes its energy books step by step" plays all 88.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/assemblies/unison_table.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

namespace {

constexpr double kFs = 48000.0;
/// The long cases at their full length: every build but one without NDEBUG (the sanitizers' preset).
#ifdef NDEBUG
constexpr bool kFull = true;
#else
constexpr bool kFull = false;
#endif

// ===========================================================================================================
// Helpers
// ===========================================================================================================

/// A MIDI message at an absolute sample.
struct At {
  std::int64_t time = 0;
  std::uint8_t bytes[3] = {};
};
At on(std::int64_t t, int note, int velocity) {
  return {t, {0x90, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(velocity)}};
}
At off(std::int64_t t, int note, int velocity = 64) {
  return {t, {0x80, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(velocity)}};
}
At cc(std::int64_t t, int controller, int value) {
  return {t, {0xB0, static_cast<std::uint8_t>(controller), static_cast<std::uint8_t>(value)}};
}

/// The default piano with these notes only (all 88 for none).
std::unique_ptr<bdsm::PianoSpec> piano_of(std::initializer_list<int> notes, double fs = kFs) {
  auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(fs));
  if (notes.size() > 0)
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
      spec->keys[k].present =
          std::find(notes.begin(), notes.end(), bdsm::PianoSpec::kLowestNote + k) != notes.end();
  return spec;
}

/// A built piano with the arena it stands in, and a script of events by absolute time.
template <class T>
struct Rig {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::Piano<T>> piano = std::make_unique<bdsm::Piano<T>>();
  std::vector<float> out[2];  ///< everything rendered so far

  explicit Rig(const bdsm::PianoSpec& spec) {
    const std::size_t bytes = bdsm::Piano<T>::required_bytes(spec);
    REQUIRE(bytes > 0);
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    REQUIRE(piano->init(*arena, spec) == bdsm::Status::ok);
  }
  bdsm::Piano<T>& operator*() { return *piano; }
  bdsm::Piano<T>* operator->() { return piano.get(); }

  /// Render `n` samples in one call, the events of `script` that fall in them at their offsets.
  template <bool Audit = false>
  void block(const std::vector<At>& script, int n, const bdsm::PianoTelemetry* tel = nullptr) {
    const std::int64_t start = piano->sample_time();
    std::vector<bdsm::TimedMidi> events;
    for (const At& e : script)
      if (e.time >= start && e.time < start + n) {
        bdsm::TimedMidi m;
        m.offset = static_cast<std::int32_t>(e.time - start);
        m.size = 3;
        std::copy(std::begin(e.bytes), std::end(e.bytes), std::begin(m.bytes));
        events.push_back(m);
      }
    const std::size_t at = out[0].size();
    for (std::vector<float>& ch : out) ch.resize(at + static_cast<std::size_t>(n));
    piano->template process<Audit>(events.data(), static_cast<int>(events.size()), out[0].data() + at,
                                   out[1].data() + at, n, tel);
  }
};

/// The largest magnitude of either channel.
float peak(const std::vector<float> (&out)[2]) {
  float p = 0.0F;
  for (const std::vector<float>& ch : out)
    for (const float x : ch) p = std::max(p, std::fabs(x));
  return p;
}

int index_of(int note) { return note - bdsm::PianoSpec::kLowestNote; }

/// Make key `note` of spec a sub-stepped one, two steps a sample, whatever the selection table says for it:
/// which keys take sub-steps moves with the board and the strings.
void sub_step(bdsm::PianoSpec& spec, int note) { spec.keys[index_of(note)].key.substeps = 2; }

/// Collects a BridgeKey's per-sample doubles (BridgeKey::ObservedValue), from sample `first` of the store on.
struct KeyDoubles {
  std::vector<double>* store;
  int first = 0;
  void begin_sample(int /*k*/, bool /*audit*/) const noexcept {}
  void end_sample(int k, bool /*audit*/, std::span<const double> y) const noexcept {
    std::copy(y.begin(), y.end(), store->begin() + static_cast<std::ptrdiff_t>(first + k) * 7);
  }
};

}  // namespace

// ===========================================================================================================
// The spec and the strings' table
// ===========================================================================================================

// Claim: the default piano is the tables' piano, key by key, and a spec the builder takes. Method: value
// comparison with the functions that own each table; exact, since the spec copies them.
TEST_CASE("the default piano is a valid spec with the tables' keys", "[piano][A5]") {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  const auto spec = piano_of({}, fs);
  int key = 0;
  REQUIRE(bdsm::invalid_field(*spec, &key) == nullptr);
  CHECK(key == -1);
  CHECK(bdsm::Piano<double>::invalid_field(*spec) == nullptr);
  int substepped = 0;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
    const int note = 21 + k;
    INFO("note " << note);
    const bdsm::StringKeySpec& ks = spec->keys[k].key;
    const bdsm::StringKeySpec table = bdsm::default_piano_key(note, fs);
    CHECK(ks.midi_note == note);
    CHECK(ks.unison == table.unison);
    const bdsm::UnisonRow& row = bdsm::unison_row(note);
    for (int i = 0; i < 3; ++i) {
      const bdsm::StringPhysics& wire = ks.strings[i];
      const bdsm::StringPhysics& plain = table.strings[i];
      CHECK(wire.length_m == plain.length_m);
      CHECK(wire.core_diameter_m == plain.core_diameter_m);
      CHECK(wire.winding_mass_kg_m == plain.winding_mass_kg_m);
      // Its own stiffness, and tuned: the first partial is the table's all the same.
      CHECK(wire.youngs_pa == plain.youngs_pa * (1.0 + row.stiffness[i]));
      CHECK(std::fabs(bdsm::string_mode_freq(wire, 1) / bdsm::string_mode_freq(plain, 1) - 1.0) < 1e-12);
      CHECK(ks.detune_cents[i] == (ks.unison == 3            ? row.triple_cents[i]
                                   : ks.unison == 2 && i < 2 ? (i == 0 ? row.pair_cents : -row.pair_cents)
                                                             : 0.0));
    }
    CHECK(ks.hammer.mass_kg == table.hammer.mass_kg);
    CHECK(ks.polarization_detune_cents == 0.0);  // ADR-0002 4.3's default, not the M2 table's 0.3
    CHECK(ks.damper.has_damper == (note < 90));
    const int substeps = bdsm::substep_count(note, fs);
    CHECK(ks.substeps == (substeps >= 2 ? substeps : 0));
    substepped += ks.substeps > 0 ? 1 : 0;
    CHECK(spec->board.bridges.key_length_m[k] == ks.strings[0].length_m);
    CHECK(spec->board.bridges.key_strings[k] == ks.unison);
  }
  if (fs == 48000.0) CHECK(substepped == 42);  // it was 48 on ADR-0002 6.7's board and strings
  // Above the board's modes the piano and a key by itself have the same elements (ADR-0002 5.3).
  const bdsm::BridgeKeySpec alone = bdsm::default_bridge_key(60, fs);
  for (const bdsm::HighBandRules& rules : {spec->high_band_rules, alone.high_band_rules}) {
    CHECK(rules.resistance_scale == bdsm::kStandinHighBandScale);
    CHECK(rules.middle_scale == bdsm::kStandinMiddleScale);
    CHECK((rules.middle_first_note == 48 && rules.middle_last_note == 83));  // C3 to B5
  }
}

// Claim: the engine's other piano, the concert grand, is a whole piano too: its spec has that model's
// strings, board keys and sub-steps, the builder takes it, and it plays. Method: as above, against the
// tables' own functions, exact; then a chord across the keyboard on it at 48 kHz, without a solver's failure.
TEST_CASE("the concert grand is a valid spec with its own strings, and plays", "[piano][A5]") {
  constexpr auto kModel = bdsm::PianoModel::grand_274;
  const auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(48000.0, kModel));
  REQUIRE(bdsm::Piano<double>::invalid_field(*spec) == nullptr);
  int strings = 0;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
    const int note = 21 + k;
    INFO("note " << note);
    const bdsm::StringKeySpec& ks = spec->keys[k].key;
    const bdsm::StringKeySpec table = bdsm::default_piano_key(note, 48000.0, kModel);
    strings += ks.unison;
    CHECK(ks.unison == table.unison);
    CHECK(ks.strings[0].length_m == table.strings[0].length_m);
    CHECK(ks.strings[0].winding_mass_kg_m == table.strings[0].winding_mass_kg_m);
    const int substeps =
        bdsm::substep_count(note, 48000.0, bdsm::kSubstepDefaultTolDb, bdsm::kSubstepTableKMax, kModel);
    CHECK(ks.substeps == (substeps >= 2 ? substeps : 0));
    CHECK(spec->board.bridges.key_length_m[k] == ks.strings[0].length_m);
    CHECK(spec->board.bridges.key_strings[k] == ks.unison);
  }
  CHECK(strings == 243);
  Rig<double> r(*spec);
  r.block({on(0, 21, 100), on(0, 45, 100), on(0, 60, 100), on(0, 84, 100), on(0, 108, 100)}, 4800);
  CHECK(r->solver_failures() == 0);
  CHECK(peak(r.out) > 0.01F);  // it did sound
}

// Claim: whatever data the placeholders hold, the whole default piano can be built at the sample rates in
// use, and its network has the samples it should. A stiffer plate once made that untrue without a word
// (2026-12-23): it has fewer modes per hertz, and at 44.1 kHz and below its share of samples was too short
// for the network's 32 lines; kMinNetworkSamples (bridge_key.hpp) has kept it long enough since. From 44.1
// kHz up it goes in blocks; below that some dampers reach the bridge within a sample, and it goes sample by
// sample. Method: every rate from 44.1 to 96 kHz, and in optimized builds also the rarer ones, one block with
// a note each.
TEST_CASE("the default piano builds and plays at every usual sample rate", "[piano][A5]") {
  const std::vector<double> rates =
      kFull ? std::vector<double>{22050.0, 32000.0, 44100.0, 48000.0, 88200.0, 96000.0, 192000.0}
            : std::vector<double>{44100.0, 48000.0, 88200.0, 96000.0};
  for (const double fs : rates) {
    INFO(fs << " Hz");
    const auto spec = piano_of({}, fs);
    REQUIRE(bdsm::Piano<double>::invalid_field(*spec) == nullptr);
    Rig<double> r(*spec);
    const bdsm::FdnTail<double>& net = r->tail().network();
    const double samples = r->standin().description().modal_density_per_hz * fs;
    CHECK(net.lines() == 32);
    CHECK(std::fabs(net.total_delay() - std::fmax(samples, bdsm::kMinNetworkSamples)) <=
          bdsm::fdn::kLengthSlack + 0.5);
    CHECK(r->blocks_ready() == (fs >= 44100.0));
    r.block({on(0, 60, 100)}, 64);
    CHECK(r->in_blocks() == r->blocks_ready());
    CHECK(r->solver_failures() == 0);
  }
}

// Claim: set_highest_damped_note gives the keys up to a note a damper each and no other key, in the keys and
// in the control layer's map alike, whatever was set before; back at the default's 89 the dampers are the
// default's. A felt fits the shortest string of its key. Method: four notes one after another on one spec,
// every key and map entry read, exact; then F6 with its second string cut from 125 mm to 115.
TEST_CASE("the highest damped note moves the dampers of the keys and of the control layer", "[piano][A5]") {
  const auto fresh = piano_of({});
  const auto spec = piano_of({});
  for (const int highest : {108, 20, 59, 89}) {
    INFO("highest damped note " << highest);
    bdsm::set_highest_damped_note(*spec, highest);
    REQUIRE(spec->control.num_dampers == highest - 20);
    for (int d = 0; d < spec->control.num_dampers; ++d) CHECK(spec->control.damper_key[d] == 21 + d);
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
      CHECK(spec->keys[k].key.damper.has_damper == (21 + k <= highest));
    CHECK(bdsm::Piano<double>::invalid_field(*spec) == nullptr);
  }
  for (int k = 0; k < 69; ++k) {  // 21 to 89
    const bdsm::DamperKeySpec& a = spec->keys[k].key.damper;
    const bdsm::DamperKeySpec& b = fresh->keys[k].key.damper;
    CHECK(std::tie(a.position, a.width_m, a.t60_s, a.compensate_warping) ==
          std::tie(b.position, b.width_m, b.t60_s, b.compensate_warping));
  }
  bdsm::PianoKeySpec& f6 = spec->keys[index_of(89)];
  f6.key.strings[1].length_m = 0.115;
  CHECK(bdsm::Piano<double>::invalid_field(*spec) != nullptr);  // the table's felt is too long for it
  bdsm::set_highest_damped_note(*spec, 89);
  CHECK(f6.key.damper.width_m < 2.0 * f6.key.damper.position * 0.115);
  CHECK(bdsm::Piano<double>::invalid_field(*spec) == nullptr);
}

// Claim: set_unison gives a key so many strings and the detunes that its note has for that many, whatever
// the key had before, and scales them to the width it is asked for. Method: a single, a pair and a triple of
// the default piano, each made the two others and itself again, against the note's row; then twice as wide
// (3 cents) and closed (0); exact.
TEST_CASE("a key given another count of strings takes that count's detunes", "[piano][A5]") {
  const auto spec = piano_of({});
  for (const int note : {21, 36, 60}) {
    bdsm::PianoKeySpec& key = spec->keys[index_of(note)];
    const bdsm::UnisonRow& row = bdsm::unison_row(note);
    for (const int unison : {1, 3, 2, 3, 1}) {
      INFO("note " << note << " with " << unison << " strings");
      bdsm::set_unison(key, unison);
      CHECK(key.key.unison == unison);
      const double* cents = key.key.detune_cents;
      if (unison == 1) CHECK((cents[0] == 0.0 && cents[1] == 0.0 && cents[2] == 0.0));
      if (unison == 2) CHECK((cents[0] == row.pair_cents && cents[1] == -row.pair_cents && cents[2] == 0.0));
      if (unison == 3) CHECK(std::equal(cents, cents + 3, row.triple_cents));
      const double table[3] = {cents[0], cents[1], cents[2]};
      bdsm::set_unison(key, unison, 2.0 * bdsm::kUnisonDetuningCents);
      for (int i = 0; i < 3; ++i) CHECK(cents[i] == 2.0 * table[i]);
      bdsm::set_unison(key, unison, 0.0);
      for (int i = 0; i < 3; ++i) CHECK(cents[i] == 0.0);
    }
  }
}

// Claim: every unison is a little different, and none moves its key's pitch (unison_table.hpp). Method: the
// 88 rows read one by one: a triple's offsets add up to 0, rounded; its outermost lie 0.4 to 2.7 cents apart,
// kUnisonDetuningCents on average (to the 0.005 it is rounded to), a pair's 0.5 to 2.7; the steel differs by
// 1.5% rms and nowhere by more than 5%; no two keys have the same offsets.
TEST_CASE("the strings of a unison are all a little different", "[piano][A5]") {
  double apart = 0.0, square = 0.0;
  for (int note = 21; note <= 108; ++note) {
    const bdsm::UnisonRow& r = bdsm::unison_row(note);
    INFO("note " << note);
    CHECK(std::fabs(r.triple_cents[0] + r.triple_cents[1] + r.triple_cents[2]) < 0.0101);
    const auto [low, high] = std::minmax_element(r.triple_cents, r.triple_cents + 3);
    CHECK(*high - *low > 0.4);
    CHECK(*high - *low < 2.7);
    CHECK(std::fabs(r.pair_cents) > 0.25);
    CHECK(std::fabs(r.pair_cents) < 1.35);
    apart += (*high - *low) / 88.0;
    for (const double s : r.stiffness) {
      CHECK(std::fabs(s) < 0.05);
      square += s * s / (3.0 * 88.0);
    }
    for (int other = 21; other < note; ++other)
      CHECK_FALSE(std::equal(r.triple_cents, r.triple_cents + 3, bdsm::unison_row(other).triple_cents));
  }
  CHECK(std::fabs(apart - bdsm::kUnisonDetuningCents) < 0.005);
  CHECK(std::fabs(std::sqrt(square) - 0.015) < 0.002);
}

// Claim: the table changes where the numbers come from, not the numbers. Every string of the default piano
// built from its row has the coefficients the formulas write into a bank directly (configure_cb_string,
// set_span_port, configure_damper: what StringKey and BridgeKey run), at the rate it is stepped at. Method:
// both strings built side by side, every stored coefficient and constant compared with ==. Also with a damper
// strength other than 1, which scales c alone.
TEMPLATE_TEST_CASE("a string built from its table row is the formulas' string, bit for bit", "[piano][A5]",
                   float, double) {
  using T = TestType;
  const auto spec = piano_of({});
  spec->damper_strength = 1.7;
  bdsm::HeapArena table_arena(bdsm::PianoStringTable::required_bytes(*spec));
  bdsm::PianoStringTable table;
  REQUIRE(bdsm::make_piano_strings(*spec, table_arena, table) == bdsm::Status::ok);
  CHECK(table_arena.used() == bdsm::PianoStringTable::required_bytes(*spec));
  long differences = 0;
  int strings = 0;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
    const bdsm::StringKeySpec& ks = spec->keys[k].key;
    const double rate = ks.substeps > 0 ? ks.substeps * kFs : kFs;
    const auto ports = bdsm::PianoStringPorts::of(true, ks.damper.ports());
    for (int i = 0; i < ks.unison; ++i)
      for (int pol = 0; pol < 2; ++pol) {
        ++strings;
        const bdsm::PianoString& row = table.at(k, i, pol);
        REQUIRE(bdsm::invalid_field(row) == nullptr);
        const bdsm::StringPhysics sp = bdsm::StringKey<T>::polarized(ks, i, pol);
        const int modes = bdsm::piano_bank_modes(row, kFs);
        REQUIRE(modes == bdsm::string_bank_modes(sp, kFs));
        bdsm::HeapArena arena(2 * bdsm::CBString<T>::required_bytes(modes, ports.count));
        bdsm::CBString<T> a;
        bdsm::CBString<T> b;
        REQUIRE(a.init(arena, modes, ports.count, rate) == bdsm::Status::ok);
        REQUIRE(b.init(arena, modes, ports.count, rate) == bdsm::Status::ok);
        REQUIRE(bdsm::configure_piano_string(a, row, ports, kFs, ks.damper.compensate_warping) ==
                bdsm::Status::ok);
        const double pos[4] = {ks.hammer.strike_position, ks.pickup_position, ks.damper.position,
                               ks.damper.position};
        const std::span<const double> places(pos, static_cast<std::size_t>(ports.count));
        REQUIRE(bdsm::configure_cb_string(b, sp, places, kFs) == bdsm::Status::ok);
        REQUIRE(bdsm::set_span_port(b, sp, 0, ks.hammer.strike_position, ks.hammer.width_m) ==
                bdsm::Status::ok);
        if (ks.damper.has_damper) {
          const double c =
              1.7 * bdsm::damper_c_for_t60(sp, ks.damper.position, ks.damper.width_m, ks.damper.t60_s);
          REQUIRE(bdsm::configure_damper(b, sp, ports.damper, ks.damper, c, ports.points > 1) ==
                  bdsm::Status::ok);
        }
        const auto same = [&](double x, double y) { differences += x == y ? 0 : 1; };
        for (int n = 0; n < modes; ++n) {
          same(a.bank().c_q(n), b.bank().c_q(n));
          same(a.bank().delta(n), b.bank().delta(n));
          same(a.bank().mass(n), b.bank().mass(n));
          same(a.bank().stiffness(n), b.bank().stiffness(n));
          for (int p = 0; p <= ports.count; ++p) same(a.bank().weight(p, n), b.bank().weight(p, n));
        }
        for (int p = 0; p < ports.count; ++p) {
          same(a.psi(p), b.psi(p));
          same(a.G(p), b.G(p));
        }
        same(a.Z(), b.Z());
        same(a.boundary_mass(), b.boundary_mass());
        same(a.boundary_stiffness(), b.boundary_stiffness());
        same(a.dashpot(), b.dashpot());
        same(a.dashpot_gain(), b.dashpot_gain());
      }
  }
  CHECK(strings == 472);  // 236, each in two directions
  CHECK(differences == 0);
}

// Claim: a string that sets itself no limit has every partial a piano can keep, at any rate up to the table's
// highest, and none beyond, so it does not fill the memory. Method: C4 with 100 000 partials allowed up to
// 1e12 Hz: its row against the formulas' count at three rates, its last partial, and the table's bytes.
TEST_CASE("a string without limits of its own has the partials a piano can keep, no more", "[piano][A5]") {
  const auto spec = piano_of({60});
  bdsm::StringKeySpec& key = spec->keys[index_of(60)].key;
  for (bdsm::StringPhysics& s : key.strings) {
    s.max_modes = 100000;
    s.max_freq_hz = 1.0e12;
  }
  const std::size_t bytes = bdsm::PianoStringTable::required_bytes(*spec);
  CHECK(bytes < (std::size_t{1} << 20U));
  bdsm::HeapArena arena(bytes);
  bdsm::PianoStringTable table;
  REQUIRE(bdsm::make_piano_strings(*spec, arena, table) == bdsm::Status::ok);
  const bdsm::PianoString& row = table.at(index_of(60), 0, 0);
  const bdsm::StringPhysics sp = bdsm::StringKey<double>::polarized(key, 0, 0);
  for (const double fs : {48000.0, 96000.0, bdsm::PianoStringTable::kMaxFsHz})
    CHECK(bdsm::piano_string_modes(row, fs) == bdsm::string_mode_count(sp, fs));
  // Its last partial is the first that no piano keeps, for the added one's sake.
  const double limit = 0.45 * bdsm::PianoStringTable::kMaxFsHz;
  CHECK(row.freq_hz[row.freq_hz.size() - 2] < limit);
  CHECK(row.freq_hz.back() >= limit);
}

// Claim: a row that is no string is refused, by name, before it reaches a bank. Method: one fault at a time
// in a good row.
TEST_CASE("a string row that is not a string is refused", "[piano][A5]") {
  const auto spec = piano_of({60});
  const auto refused = [&](const std::function<void(bdsm::PianoString&)>& spoil, const std::string& name) {
    bdsm::HeapArena arena(bdsm::PianoStringTable::required_bytes(*spec));
    bdsm::PianoStringTable table;
    REQUIRE(bdsm::make_piano_strings(*spec, arena, table) == bdsm::Status::ok);
    bdsm::PianoString& row = table.at(index_of(60), 1, 0);
    REQUIRE(bdsm::invalid_field(row) == nullptr);
    spoil(row);
    INFO(name);
    REQUIRE(bdsm::invalid_field(row) != nullptr);
    CHECK(std::string(bdsm::invalid_field(row)) == name);
    // The builder refuses the piano that row belongs to.
    bdsm::HeapArena big(std::size_t{64} << 20U);
    auto piano = std::make_unique<bdsm::Piano<double>>();
    CHECK(piano->init(big, *spec, table) == bdsm::Status::invalid_argument);
    CHECK_FALSE(piano->ready());
  };
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  refused([](bdsm::PianoString& r) { r.freq_hz = {}; }, "modes");
  refused([](bdsm::PianoString& r) { r.hammer = r.hammer.first(3); }, "modes");
  refused([](bdsm::PianoString& r) { r.freq_hz[5] = r.freq_hz[4]; }, "freq_hz");
  refused([](bdsm::PianoString& r) { r.decay_per_s[0] = -1.0; }, "decay_per_s");
  refused([](bdsm::PianoString& r) { r.mass_kg[2] = 0.0; }, "mass_kg");
  refused([=](bdsm::PianoString& r) { r.boundary_kg[2] = kNan; }, "boundary_kg");
  refused([=](bdsm::PianoString& r) { r.hammer[0] = kNan; }, "hammer");
  refused([=](bdsm::PianoString& r) { r.damper[0] = kNan; }, "damper");
  refused([=](bdsm::PianoString& r) { r.damper_rest[0] = kNan; }, "damper_rest");
  refused([](bdsm::PianoString& r) { r.boundary_mass_kg = 0.0; }, "boundary_mass_kg");
  refused([](bdsm::PianoString& r) { r.boundary_stiffness_n_m = -1.0; }, "boundary_stiffness_n_m");
  refused([](bdsm::PianoString& r) { r.hammer_psi = 1.5; }, "psi");
  refused([](bdsm::PianoString& r) { r.damper_full_kg_s = -1.0; }, "damper_full_kg_s");
}

// Claim: a spec the builder cannot build is refused before anything is carved, with the field's name and the
// key. Method: one fault at a time in the default piano; init() must refuse the same spec.
TEST_CASE("the piano refuses what it cannot build, naming the field and the key", "[piano][A5]") {
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  const auto refused = [&](const std::function<void(bdsm::PianoSpec&)>& spoil, const std::string& name,
                           int key) {
    const auto spec = piano_of({});
    spoil(*spec);
    int at = -2;
    const char* f = bdsm::Piano<double>::invalid_field(*spec, &at);
    INFO(name << ", got " << (f != nullptr ? f : "nothing") << " at key " << at);
    REQUIRE(f != nullptr);
    CHECK(std::string(f) == name);
    CHECK(at == key);
    CHECK(bdsm::Piano<double>::required_bytes(*spec) == 0);
    bdsm::HeapArena arena(std::size_t{16} << 20U);
    auto piano = std::make_unique<bdsm::Piano<double>>();
    CHECK(piano->init(arena, *spec) != bdsm::Status::ok);
    CHECK_FALSE(piano->ready());
  };
  refused([](bdsm::PianoSpec& s) { s.fs = 0.0; }, "fs", -1);
  refused([](bdsm::PianoSpec& s) { s.fs = 44100.0; }, "fs", 0);  // the keys are at 48 kHz
  refused([](bdsm::PianoSpec& s) { s.model = bdsm::PianoModel{bdsm::kPianoModels}; }, "model", -1);
  refused([](bdsm::PianoSpec& s) { s = bdsm::default_piano_spec(48000.0, bdsm::PianoModel{200}); }, "model",
          -1);
  refused(
      [](bdsm::PianoSpec& s) {
        for (bdsm::PianoKeySpec& k : s.keys) k.present = false;
      },
      "keys", -1);
  refused([](bdsm::PianoSpec& s) { s.keys[39].key.midi_note = 61; }, "midi_note", 39);
  refused([](bdsm::PianoSpec& s) { s.keys[39].key.unison = 4; }, "unison", 39);
  refused([](bdsm::PianoSpec& s) { s.keys[39].key.hammer.mass_kg = 0.0; }, "hammer.mass_kg", 39);
  refused([](bdsm::PianoSpec& s) { s.keys[39].hammer_gap_m[1] = -1e-4; }, "hammer_gap_m", 39);
  refused([](bdsm::PianoSpec& s) { s.keys[39].hammer_gap_m[1] = 0.1; }, "hammer_gap_m", 39);
  refused([](bdsm::PianoSpec& s) { s.keys[39].segment = 16; }, "segment", 39);
  // A key's damper and the control layer's map must name each other.
  refused([](bdsm::PianoSpec& s) { s.keys[39].key.damper.has_damper = false; }, "dampers", 39);
  refused([](bdsm::PianoSpec& s) { s.keys[80].key.damper.has_damper = true; }, "dampers", 80);
  refused([](bdsm::PianoSpec& s) { s.control.highest_note = 109; }, "control", -1);
  refused([](bdsm::PianoSpec& s) { s.damper_strength = -1.0; }, "damper_strength", -1);
  refused([=](bdsm::PianoSpec& s) { s.own_partials_strength = kNan; }, "own_partials_strength", -1);
  refused([](bdsm::PianoSpec& s) { s.una_corda_felt_scale = 0.0; }, "una_corda_felt_scale", -1);
  refused([](bdsm::PianoSpec& s) { s.high_band = false; }, "fdn", -1);  // the network's drive gone
  refused([](bdsm::PianoSpec& s) { s.fdn_params.lines = 16; }, "fdn", -1);
  refused([](bdsm::PianoSpec& s) { s.board.mic_count = 0; }, "board", -1);
  refused([](bdsm::PianoSpec& s) { s.case_spec.slots = 0; }, "case", -1);
  refused([](bdsm::PianoSpec& s) { s.board.sound_speed_m_s = 1e-9; }, "case_delay", -1);  // years late
  refused([=](bdsm::PianoSpec& s) { s.case_gain = kNan; }, "case_gain", -1);
  refused([=](bdsm::PianoSpec& s) { s.mic_gain_per_pa = kNan; }, "mic_gain_per_pa", -1);
  refused([](bdsm::PianoSpec& s) { s.output_gain = -1.0; }, "output_gain", -1);
}

// Claim: a small arena is reported, not overrun, and required_bytes is enough. Method: init in arenas of the
// asked size and of 64 bytes less than what was used.
TEST_CASE("the piano needs the bytes it asks for and reports an arena that is too small", "[piano][A5]") {
  const auto spec = piano_of({24, 60, 96});
  const std::size_t bytes = bdsm::Piano<double>::required_bytes(*spec);
  REQUIRE(bytes > 0);
  bdsm::HeapArena enough(bytes);
  auto piano = std::make_unique<bdsm::Piano<double>>();
  REQUIRE(piano->init(enough, *spec) == bdsm::Status::ok);
  CHECK_FALSE(enough.failed());
  CHECK(enough.used() <= bytes);
  CHECK(bytes - enough.used() <= 4096);  // slack: the count's alignments, not a guess
  const std::size_t used = enough.used();
  for (const std::size_t less : {std::size_t{64}, used / 2, used - 64}) {
    bdsm::HeapArena small(used - less);
    CHECK(piano->init(small, *spec) == bdsm::Status::out_of_memory);
    CHECK_FALSE(piano->ready());
    // Not ready: silence, and no part of the last build touched.
    float l[16];
    float r[16];
    std::fill(std::begin(l), std::end(l), 1.0F);
    std::fill(std::begin(r), std::end(r), 1.0F);
    piano->process(nullptr, 0, l, r, 16);
    CHECK(std::all_of(std::begin(l), std::end(l), [](float x) { return x == 0.0F; }));
    CHECK(std::all_of(std::begin(r), std::end(r), [](float x) { return x == 0.0F; }));
  }
  bdsm::HeapArena again(bytes);
  CHECK(piano->init(again, *spec) == bdsm::Status::ok);
  CHECK(piano->ready());
}

// Claim: init() again makes another piano, whatever the last one was: no part, count or sample of it is left,
// and nothing reads the arena it stood in. Method: one piano object played with a case and a network, built
// again without them, and once more with them, each time in a new arena while the last one is freed (so ASan
// sees a read of it), against new objects playing the same notes; compared with ==. Without a case its
// recording is silence, not what the buffer held.
TEST_CASE("a piano initialized again has nothing of the last one", "[piano][A5]") {
  const auto full = piano_of({48, 72});
  const auto bare = piano_of({48, 72});
  bare->case_noise = false;
  bare->fdn = false;
  const std::vector<At> script = {on(0, 48, 100), on(50, 72, 100)};
  Rig<double> rig(*full);
  rig.block(script, 4800);
  REQUIRE(rig->case_noise().newton_iterations() > 0);
  const auto init_again = [&](const bdsm::PianoSpec& spec) {
    auto arena = std::make_unique<bdsm::HeapArena>(bdsm::Piano<double>::required_bytes(spec));
    REQUIRE(rig->init(*arena, spec) == bdsm::Status::ok);
    rig.arena = std::move(arena);
    for (std::vector<float>& ch : rig.out) ch.clear();
  };

  init_again(*bare);
  CHECK_FALSE(rig->case_noise().ready());
  CHECK(rig->case_noise().energy() == 0.0);
  CHECK(rig->case_noise().newton_iterations() == 0);
  CHECK_FALSE(rig->tail().ready());
  std::vector<double> silent(4800, 1.0);
  bdsm::PianoTelemetry tel;
  tel.case_noise[1] = silent.data();
  rig.block(script, 4800, &tel);
  CHECK(std::all_of(silent.begin(), silent.end(), [](double x) { return x == 0.0; }));
  Rig<double> new_bare(*bare);
  new_bare.block(script, 4800);
  CHECK(rig.out[0] == new_bare.out[0]);
  CHECK(rig.out[1] == new_bare.out[1]);

  init_again(*full);
  rig.block(script, 4800);
  Rig<double> new_full(*full);
  new_full.block(script, 4800);
  CHECK(rig.out[0] == new_full.out[0]);
  CHECK(rig.out[1] == new_full.out[1]);
  CHECK(rig->case_noise().newton_iterations() == new_full->case_noise().newton_iterations());
}

// ===========================================================================================================
// The wiring
// ===========================================================================================================

// Claim: the strings stand where ADR-0003 4.2 wants them, each on its key's segment: cluster strings in the
// order of the host's rows [v_0 .. v_15 | h_0 .. h_15], within a row the damped, the undamped and the
// sub-stepped ones, each in key order; and host-rate neighbors of one kind step as one run. Method: the order
// read back from the built piano.
TEST_CASE("the strings stand in the order of their bridge rows", "[piano][A5]") {
  const double fs = GENERATE(48000.0, 96000.0);  // at 96 kHz undamped keys stand at the host rate too
  const auto spec = piano_of({}, fs);
  Rig<double> rig(*spec);
  const bdsm::Piano<double>& p = *rig.piano;
  REQUIRE(p.strings() == 472);  // 236, each in two directions
  struct Place {
    int row, part, key, unison;
    bool operator<(const Place& o) const {
      return std::tie(row, part, key, unison) < std::tie(o.row, o.part, o.key, o.unison);
    }
  };
  std::vector<Place> place(472, Place{-1, -1, -1, -1});
  for (int k = 0; k < 88; ++k) {
    CHECK(p.segment(k) == bdsm::board_segment_of_note(p.standin().description(), 21 + k));
    for (int i = 0; i < p.unison(k); ++i)
      for (int pol = 0; pol < 2; ++pol) {
        const int part = p.substepped(k) ? 2 : (spec->keys[k].key.damper.has_damper ? 0 : 1);
        place[static_cast<std::size_t>(p.string_index(k, i, pol))] = {16 * pol + p.segment(k), part, k, i};
      }
  }
  CHECK(std::is_sorted(place.begin(), place.end()));
  // Every string hangs on the row of its place, and the host-rate ones of one kind in a row share a run.
  int runs = 0;
  for (int s = 0; s < 472; ++s) {
    const Place& at = place[static_cast<std::size_t>(s)];
    REQUIRE(at.row >= 0);
    CHECK(p.cluster().host_bank_port(p.cluster().string_host_row(s)) == at.row);
    if (at.part == 2) {
      CHECK(p.cluster().string_run(s) == -1);
      continue;
    }
    CHECK(p.cluster().string_run(s) >= 0);
    if (s == 0 || place[static_cast<std::size_t>(s - 1)].part != at.part) ++runs;
  }
  CHECK(p.cluster().string_runs() <= runs);  // a run may go on into the next row
}

// Claim: a key alone on the piano's board is a BridgeKey, sample for sample and bit for bit: the wiring adds
// nothing and loses nothing. Method: each key with a pickup on its strings (a BridgeKey has one, so both take
// the same kernels) and no damper (it has none) in a piano without a case; the same hammer speed through MIDI
// and through strike_velocity; 0.2 s of every output double (radiation and FDN at both mics) and of the
// hammer's force compared with ==. The row order puts v_0 v_1 v_2 before h_0 h_1 h_2 where a BridgeKey
// interleaves them: each bridge row still sums its strings in unison order, so only sums over all strings
// (energies) round apart. Keys: single, pair and triple strings, at the host rate and at 2, 3 and 4
// sub-steps.
TEMPLATE_TEST_CASE("one key of the piano is a BridgeKey, bit for bit", "[piano][A5]", float, double) {
  using T = TestType;
  const int note = GENERATE(21, 30, 43, 48, 60, 72, 89, 100, 105);
  const auto spec = piano_of({note});
  spec->blocks = false;  // a BridgeKey goes sample by sample
  spec->pickups = true;
  spec->case_noise = false;
  spec->control = bdsm::piano_control_spec(21, 108, 20);  // no dampers
  for (bdsm::PianoKeySpec& k : spec->keys) k.key.damper.has_damper = false;
  Rig<T> rig(*spec);

  bdsm::BridgeKeySpec ks = bdsm::default_bridge_key(note, kFs);
  ks.key = spec->keys[index_of(note)].key;
  ks.mic_gain_per_pa = spec->mic_gain_per_pa;
  bdsm::HeapArena arena(bdsm::BridgeKey<T>::required_bytes(ks));
  auto key = std::make_unique<bdsm::BridgeKey<T>>();
  REQUIRE(key->init(arena, ks) == bdsm::Status::ok);

  constexpr int kN = 9600;
  std::vector<double> board[2], fdn[2], force(kN), doubles(static_cast<std::size_t>(kN) * 7);
  bdsm::PianoTelemetry tel;
  for (int j = 0; j < 2; ++j) {
    board[j].resize(kN);
    fdn[j].resize(kN);
    tel.board[j] = board[j].data();
    tel.fdn[j] = fdn[j].data();
  }
  tel.note = note;
  tel.force = force.data();
  rig.block({on(0, note, 110)}, kN, &tel);

  std::vector<float> l(kN), r(kN), key_force(kN);
  bdsm::BridgeKeyTelemetry key_tel;
  key_tel.force = key_force.data();
  KeyDoubles observer{&doubles};
  REQUIRE(key->strike_velocity(110));
  key->process(l.data(), r.data(), kN, &key_tel, &observer);

  long differences = 0;
  for (int s = 0; s < kN; ++s) {
    const auto u = static_cast<std::size_t>(s);
    const double* y = doubles.data() + 7 * u;
    using K = bdsm::BridgeKey<T>;
    differences += board[0][u] == y[K::kRadiation0] ? 0 : 1;
    differences += board[1][u] == y[K::kRadiation1] ? 0 : 1;
    differences += fdn[0][u] == y[K::kFdn0] ? 0 : 1;
    differences += fdn[1][u] == y[K::kFdn1] ? 0 : 1;
    differences += static_cast<float>(force[u]) == key_force[u] ? 0 : 1;
    differences += rig.out[0][u] == l[u] && rig.out[1][u] == r[u] ? 0 : 1;
  }
  CHECK(differences == 0);
  CHECK(peak(rig.out) > 0.01F);  // it did sound
  CHECK(rig->solver_failures() == key->newton_failures());
}

// Claim: a piano string's own ports change nothing but the rounding: the same key without a pickup and with
// its damper (lifted at the note-on) renders the BridgeKey's sound too, over two strokes. Its strings then
// have other ports, so their kernels sum the modes in other lanes, and the output differs by rounding only:
// each sample's error is some units in the last place of the modal sums, carried by a passive system that
// does not amplify it. The second stroke finds the hammer held here (Piano::kAwayM) and only at rest there,
// so the distance it starts from carries another rounding, some 1e-14 m; the felt turns that into 1e-14 m
// times its stiffness, 4e5 N/m, over the 50 N of the stroke: 1e-10 of it. Tolerance 1e-10 of the peak
// pressure; measured on 2026-12-23, five keys, 0.2 s each: 7.1e-14 Pa of 0.73 Pa after one stroke, at
// most 7.8e-12 Pa of 0.91 Pa after two.
TEST_CASE("a damped key with its damper lifted sounds as the BridgeKey without one, to rounding",
          "[piano][A5]") {
  const int note = GENERATE(21, 36, 60, 72, 89);
  const auto spec = piano_of({note});
  spec->case_noise = false;
  Rig<double> rig(*spec);
  bdsm::BridgeKeySpec ks = bdsm::default_bridge_key(note, kFs);
  ks.key = spec->keys[index_of(note)].key;
  ks.key.damper.has_damper = false;  // a BridgeKey has none
  bdsm::HeapArena arena(bdsm::BridgeKey<double>::required_bytes(ks));
  auto key = std::make_unique<bdsm::BridgeKey<double>>();
  REQUIRE(key->init(arena, ks) == bdsm::Status::ok);
  constexpr int kN = 9600;
  std::vector<double> board(kN), doubles(static_cast<std::size_t>(kN) * 7);
  bdsm::PianoTelemetry tel;
  tel.board[0] = board.data();
  rig.block({on(0, note, 110), on(kN / 2, note, 90)}, kN, &tel);
  KeyDoubles observer{&doubles};
  REQUIRE(key->strike_velocity(110));
  key->process(nullptr, nullptr, kN / 2, nullptr, &observer);
  observer.first = kN / 2;
  REQUIRE(key->strike_velocity(90));
  key->process(nullptr, nullptr, kN / 2, nullptr, &observer);
  double worst = 0.0;
  double loudest = 0.0;
  for (std::size_t s = 0; s < kN; ++s) {
    const double y = doubles[7 * s + bdsm::BridgeKey<double>::kRadiation0];
    worst = std::max(worst, std::fabs(board[s] - y));
    loudest = std::max(loudest, std::fabs(y));
  }
  INFO("note " << note << ": worst " << worst << " of " << loudest << " Pa");
  CHECK(worst <= 1e-10 * loudest);
}

// Claim: all felts of one key measure one hammer, always. Contact i's compression is the hammer's position
// less string i's displacement along the push less a constant (its gap), so adding the string's displacement
// back must give one number per key, the same for every string but for the gaps, whatever has been played:
// loud strikes, restrikes, una corda throws (whose missed string is out of reach by kAwayM) and catches in
// between. It fails if a throw shifts the strings apart, a miss is not undone, a row has a wrong sign, or a
// contact hangs on another key's string. In blocks the motion is handed back for every look, hammers in
// flight included. Tolerance 1e-12 m: a held or missed one's compression is near kAwayM = 1 m, where one
// step's sum rounds by up to 1.1e-16 m, so 28 800 steps that all rounded one way would make 3e-12, and as a
// random walk 2e-14; measured on 2026-12-23, sample by sample: 1.1e-14 m.
TEST_CASE("every felt of a key measures the same hammer, struck, missed or caught", "[piano][A5]") {
  const auto spec = piano_of({36, 48, 60, 100});  // a pair and a triple at the host rate, two sub-stepped
  spec->blocks = GENERATE(true, false);
  sub_step(*spec, 60);
  const double gap = 0.2e-3;
  for (const int note : {36, 48, 60, 100}) spec->keys[index_of(note)].hammer_gap_m[1] = gap;
  Rig<double> rig(*spec);
  std::vector<At> script;
  std::int64_t t = 0;
  for (int round = 0; round < 6; ++round) {
    script.push_back(cc(t, 67, round % 2 == 1 ? 127 : 0));
    for (const int note : {36, 48, 60, 100}) {
      script.push_back(on(t + 3 * note, note, 40 + 15 * round));
      if (round == 4) script.push_back(on(t + 3 * note + 60, note, 120));  // again while the felt is on it
    }
    t += 4800;
  }
  double worst = 0.0;
  while (rig->sample_time() < t) {
    rig.block(script, 480);
    rig->leave_blocks();
    const bdsm::Piano<double>& p = *rig.piano;
    for (const int note : {36, 48, 60, 100}) {
      const int k = index_of(note);
      const bdsm::HammerPush push = bdsm::hammer_push(spec->keys[k].key.hammer.horizontal_fraction);
      double hammer[3] = {};
      for (int i = 0; i < p.unison(k); ++i) {
        double y = 0.0;  // the string's displacement along the push
        for (int pol = 0; pol < 2; ++pol) {
          const bdsm::CBString<double>& str = p.string(k, i, pol);
          // A sub-stepped string's bridge end is its group's record, on the board: read it there.
          const int port = 16 * pol + p.segment(k);
          const double end = p.bridge().board().port_displacement(port);
          const double along = pol == 0 ? push.vertical : push.horizontal;
          y += along * (str.bank().port_displacement(0) + str.psi(0) * end);
        }
        const double d = p.contact_cluster(k).contact_state(p.contact_id(k, i)).compression;
        const bool away = d < -0.5 * bdsm::Piano<double>::kAwayM;
        hammer[i] = d + (away ? bdsm::Piano<double>::kAwayM : 0.0) + y + spec->keys[k].hammer_gap_m[i];
      }
      for (int i = 1; i < p.unison(k); ++i) worst = std::max(worst, std::fabs(hammer[i] - hammer[0]));
    }
  }
  INFO("worst spread " << worst << " m");
  CHECK(worst <= 1e-12);
  CHECK(rig->solver_failures() == 0);
}

// ===========================================================================================================
// Playing
// ===========================================================================================================

// Claim: a caught hammer is held until its next throw, however far its strings swing: it does not move, and
// no felt of it pushes. Method: C1 struck at velocity 127 every three periods of its fundamental with the
// pedal down, so that every stroke adds to the swing: after 0.5 s the string goes more than the catch
// distance past its rest. Every sample outside a flight is checked; the swing itself too, so that the case
// stays hard. Without the hold (contacts left within reach of a hammer that is only at rest) the string
// throws the hammer off 14 times in these two seconds, with up to 0.07 J of the 0.19 J of a throw (measured
// on 2026-12-23).
TEST_CASE("a caught hammer is held, whatever its strings do", "[piano][A5]") {
  const auto spec = piano_of({24});
  spec->blocks = GENERATE(true, false);
  const int k = index_of(24);
  Rig<double> rig(*spec);
  const bdsm::Piano<double>& p = *rig.piano;
  constexpr int kPeriod = 4403;  // three periods of 32.7 Hz
  constexpr int kStrokes = kFull ? 22 : 8;
  std::vector<At> script = {cc(0, 64, 127)};
  for (int i = 0; i < kStrokes; ++i) script.push_back(on(10 + i * kPeriod, 24, 127));
  std::vector<double> gap(1), speed(1);
  bdsm::PianoTelemetry tel;
  tel.note = 24;
  tel.compression = gap.data();
  tel.hammer_velocity = speed.data();
  int moved = 0;
  double nearest = -1.0;  // the closest a string comes to where a held hammer's felt is [m]
  for (int s = 0; s < kStrokes * kPeriod; ++s) {
    rig.block(script, 1, &tel);
    if (p.in_flight(k)) continue;
    nearest = std::max(nearest, gap[0]);
    moved += speed[0] != 0.0 || p.felt_force(k, 0) != 0.0;
  }
  CHECK(moved == 0);
  INFO("nearest " << nearest << " m");
  CHECK(nearest > 0.0);  // the string has swung through the place of the felt
  CHECK(rig->solver_failures() == 0);
}

// Claim (B3): with the una corda pedal down at the throw a triple's leftmost string is not touched, the
// others meet a felt whose force is 0.6 of the normal one's at every compression, a pair sounds on one
// string, a single string stays; the pedal counts at the throw only; and the next normal throw has every
// string back. Method: the impulse each contact gives, sample by sample (sub-stepped keys: the step's mean
// force); and the law of each contact, which in blocks a struck key keeps to itself (there the accuracy gate
// judges the softer felt's forces: test_cluster_blocks.cpp, "struck at any sample").
TEST_CASE("una corda misses the leftmost string and softens the felt, latched at the throw",
          "[piano][A5][B3]") {
  const auto spec = piano_of({24, 36, 48, 72});  // one, two, three strings; three, sub-stepped
  const bool blocks = spec->blocks = GENERATE(true, false);
  sub_step(*spec, 72);
  Rig<double> rig(*spec);
  const bdsm::Piano<double>& p = *rig.piano;
  const auto impulses = [&](const std::vector<At>& script, int n) {
    std::vector<std::vector<double>> j(88, std::vector<double>(3, 0.0));
    for (int s = 0; s < n; ++s) {
      rig.block(script, 1);
      for (const int note : {24, 36, 48, 72}) {
        const int k = index_of(note);
        for (int i = 0; i < p.unison(k); ++i)
          j[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)] += p.felt_force(k, i) / kFs;
      }
    }
    return j;
  };
  // 1. The pedal goes down, the keys are struck, the pedal is up again before the hammers reach the strings:
  //    the throw has decided.
  std::vector<At> soft = {cc(0, 67, 127)};
  for (const int note : {24, 36, 48, 72}) soft.push_back(on(10, note, 100));
  soft.push_back(cc(11, 67, 0));
  auto j = impulses(soft, 2400);
  CHECK(j[3][0] > 0.0);
  CHECK(j[15][0] == 0.0);
  CHECK(j[15][1] > 0.0);
  for (const int k : {27, 51}) {
    CHECK(j[static_cast<std::size_t>(k)][0] == 0.0);
    CHECK(j[static_cast<std::size_t>(k)][1] > 0.0);
    CHECK(j[static_cast<std::size_t>(k)][2] > 0.0);
  }
  for (const int note : {24, 36, 48, 72}) {
    if (blocks) break;
    const int k = index_of(note);
    const bdsm::ContactLaw normal = spec->keys[k].key.hammer.felt_law();
    const bdsm::ContactLaw law = p.contact_cluster(k).contact_law(p.contact_id(k, p.unison(k) - 1));
    CHECK(std::fabs(law.k / normal.k - 0.6) <= 1e-15);
    CHECK(std::fabs(law.c / normal.c - 0.6) <= 1e-15);
    CHECK(law.alpha == normal.alpha);
  }
  // 2. A normal throw: every string, the normal felt.
  std::vector<At> normal_throw;
  for (const int note : {24, 36, 48, 72}) normal_throw.push_back(on(2410, note, 100));
  j = impulses(normal_throw, 2400);
  for (const int note : {24, 36, 48, 72}) {
    const int k = index_of(note);
    for (int i = 0; i < p.unison(k); ++i) {
      INFO("note " << note << " string " << i);
      CHECK(j[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)] > 0.0);
      if (!blocks)
        CHECK(p.contact_cluster(k).contact_law(p.contact_id(k, i)).k ==
              spec->keys[k].key.hammer.felt_law().k);
    }
  }
}

// Claim (the hammer's gaps): a string hung h farther from the hammer is met h / v later. Method: the first
// sub-step with a force on strings 0 and 1 of a sub-stepped triple whose strings 1 and 2 hang 0.1 and 0.2 mm
// farther; thrown at about 2 m/s and at 6 m/s. The hammer has lost little speed by then, so the delay is
// between h / v and 1.5 h / v; the sub-step is 10 us, half of the resolution at 48 kHz. In blocks nobody
// outside sees the sub-steps: there the first sample with a force, twice as coarse.
TEST_CASE("a string that hangs farther from the hammer is struck that much later", "[piano][A5]") {
  const int velocity = GENERATE(71, 127);
  const auto spec = piano_of({60});
  const bool blocks = spec->blocks = GENERATE(true, false);
  sub_step(*spec, 60);
  const int k = index_of(60);
  spec->keys[k].hammer_gap_m[1] = 0.1e-3;
  spec->keys[k].hammer_gap_m[2] = 0.2e-3;
  Rig<double> rig(*spec);
  const double v = spec->keys[k].key.hammer.speed_for_velocity(velocity);
  double onset[3] = {-1.0, -1.0, -1.0};
  for (int s = 0; s < 240; ++s) {
    rig.block({on(0, 60, velocity)}, 1);
    const bdsm::SubstepGroup<double>& g = rig->cluster().substep_group(0);
    for (int i = 0; i < 3; ++i) {
      if (onset[i] >= 0.0) continue;
      if (blocks) {
        if (rig->felt_force(k, i) > 0.0) onset[i] = s / kFs;
        continue;
      }
      const bdsm::SubstepContact& c = g.run_contact(rig->contact_id(k, i));
      for (int sub = 0; sub < g.substeps() && g.contact_substeps(i) > 0 && onset[i] < 0.0; ++sub)
        if (c.F[sub] > 0.0) onset[i] = (s + static_cast<double>(sub) / g.substeps()) / kFs;
    }
  }
  const double step = 1.0 / (kFs * (blocks ? 1 : spec->keys[k].key.substeps));
  INFO("v " << v << " m/s, onsets " << onset[0] << " " << onset[1] << " " << onset[2]);
  REQUIRE(onset[0] >= 0.0);
  for (int i = 1; i < 3; ++i) {
    const double late = onset[i] - onset[0];
    const double nominal = i * 0.1e-3 / v;
    CHECK(late >= nominal - step);
    CHECK(late <= 1.5 * nominal + step);
  }
}

// Claim (B5, B11): a key's damper is off its strings when its hammer arrives and falls back when it is
// released: held for 0.5 s the strings keep most of their energy, released after 0.1 s they lose it to the
// felt; and no other key's damper moves. Method: the energy in the strings; the dampers' coefficients. The
// felt is a hundred times (20 dB) faster than the string alone, a bound that says "damped", not how fast: the
// partials with a node near the felt ring on (dampers' own tests hold their decay). Measured on 2026-12-23:
// 2.3e-5 of the held energy at C2 and 1.9e-4 at C4.
TEST_CASE("a note-on lifts its own damper, a note-off lets it fall", "[piano][A5][B5]") {
  const int note = GENERATE(36, 60);
  const auto spec = piano_of({note, 62});
  Rig<double> held(*spec);
  Rig<double> released(*spec);
  const int k = index_of(note);
  const auto c_of = [&](const Rig<double>& r, int key) {
    r.piano->leave_blocks();  // the cluster's strings show the present then
    return r.piano->string(key, 0, 0).dashpot();
  };
  const double full = c_of(held, k);
  const double other = c_of(held, index_of(62));
  CHECK(full > 0.0);
  held.block({on(17, note, 100)}, 18);  // sample 17 is no control tick: the lift is the note-on's own
  CHECK(c_of(held, k) == 0.0);
  CHECK(c_of(held, index_of(62)) == other);
  released.block({on(17, note, 100)}, 18);
  held.block({}, 24000);
  released.block({off(4800, note, 127)}, 24000);  // the fastest release: the felt is down after 30 ms
  CHECK(c_of(held, k) == 0.0);
  CHECK(c_of(released, k) == full);
  const double ratio = released->key_energy(k) / held->key_energy(k);
  INFO("note " << note << ": energy damped over held " << ratio);
  CHECK(ratio < 1e-2);
}

// Claim: a key held silently sounds with the others, one at rest does not: the damper is lifted without a
// throw. Method: C3 (48) held down silently or not while C4 is struck and held; C3's strings gain energy only
// if they are free to move. (How much sympathy a piano must show is the resonance test's subject, T9.)
TEST_CASE("a silently held key resonates with a struck one", "[piano][A5]") {
  const auto spec = piano_of({48, 60});
  double energy[2] = {};
  for (const bool hold : {false, true}) {
    Rig<double> rig(*spec);
    CHECK_FALSE(rig->hold_silently(61, true));   // not in this piano
    CHECK_FALSE(rig->hold_silently(108, true));  // not in this piano, and has no damper in any
    if (hold) CHECK(rig->hold_silently(48, true));
    rig.block({on(0, 60, 112)}, 9600);
    energy[hold ? 1 : 0] = rig->key_energy(index_of(48));
    CHECK_FALSE(rig->in_flight(index_of(48)));
    if (hold) {
      rig->leave_blocks();
      CHECK(rig->string(index_of(48), 0, 0).dashpot() == 0.0);
      CHECK(rig->hold_silently(48, false));
      rig.block({}, 64);
      rig->leave_blocks();
      CHECK(rig->string(index_of(48), 0, 0).dashpot() > 0.0);
    }
  }
  INFO("energy held " << energy[1] << " J, not held " << energy[0] << " J");
  CHECK(energy[1] > 100.0 * energy[0]);
}

// Claim: the two channels are the board's first two mics; a board with one mic is heard on both, the same
// signal in every part. Method: the default piano's two mics, three (the third must change nothing) and one,
// with a note at the host rate and a sub-stepped one, the network and the case sounding; outputs compared
// with ==.
TEST_CASE("the channels are the first two mics, and one mic is heard on both", "[piano][A5]") {
  const auto render = [](int mics) {
    const auto spec = piano_of({48, 72});
    sub_step(*spec, 72);
    spec->board.mics[2] = {.dx_m = -0.5, .dy_m = 0.2, .z_m = 1.5};
    spec->board.mic_count = mics;
    Rig<double> rig(*spec);
    rig.block({on(0, 48, 100), on(50, 72, 100)}, 4800);
    REQUIRE(peak(rig.out) > 0.01F);
    return std::pair(rig.out[0], rig.out[1]);
  };
  const auto two = render(2);
  const auto three = render(3);
  const auto one = render(1);
  CHECK(two.first != two.second);
  CHECK(three == two);
  CHECK(one.first == one.second);
  CHECK(one.first == two.first);  // mic 0 hears the same whoever listens beside it
}

// ===========================================================================================================
// Energy
// ===========================================================================================================

namespace {

/// Half a second for all 88 keys: a sustain pedal that goes down and up, a chord over the range, restrikes
/// (after the catch, in flight, and on the string), una corda throws, a sostenuto, releases at three speeds.
std::vector<At> performance() {
  std::vector<At> s = {cc(0, 64, 127)};
  for (const int note : {24, 31, 36, 43, 48, 55, 60, 64, 67, 72, 79, 84, 96, 108})
    s.push_back(on(5, note, 100));
  s.push_back(on(40, 60, 30));   // still on its strings
  s.push_back(on(45, 36, 127));  // likewise, a bass string
  s.push_back(on(1500, 84, 20));
  s.push_back(on(1700, 84, 127));  // in flight, before the catch
  s.push_back(cc(4000, 67, 127));
  for (const int note : {24, 36, 48, 60, 72, 100}) s.push_back(on(4005, note, 90));
  s.push_back(cc(6000, 66, 127));
  s.push_back(cc(7000, 64, 0));
  for (const int note : {24, 31, 36, 43, 48}) s.push_back(off(8000 + note, note, note * 2));
  s.push_back(cc(9000, 67, 0));
  s.push_back(on(9001, 60, 127));
  s.push_back(on(9001, 61, 127));
  s.push_back(cc(12000, 66, 0));
  s.push_back(cc(15000, 64, 70));  // half pedal
  s.push_back(on(16000, 48, 112));
  s.push_back(cc(20000, 64, 127));
  for (const int note : {55, 60, 64, 67, 72}) s.push_back(off(20500, note, 0));
  return s;
}

}  // namespace

// Claim (T3 on the assembly): every step of a performance on all 88 keys closes its energy balance to the
// cluster's own bound (1e-9 of the step's energy scale in double, ADR-0001 7's T3), no contact solve fails,
// and over the whole performance the stored energy is what the books say went in and did not come out.
// Method: process<true> over performance(), 0.5 s; the books' closing error relative to all the energy that
// went through, bounded far above the rounding of 24 000 steps' sums (1e-16 each). Then the case's own books.
// Measured on 2026-12-23: 3.2e-15 at the worst step; the books close to 6.9e-15 J with 1.55 J thrown, 0.063 J
// of it still stored. Without NDEBUG (the sanitizers' build, some fifty times slower) a third of the keys
// play a fifth of it.
TEST_CASE("a performance closes its energy books step by step", "[piano][A5][T3]") {
  const auto spec =
      kFull ? piano_of({}) : piano_of({24, 31, 36, 43, 48, 55, 60, 61, 67, 72, 84, 96, 100, 108});
  spec->blocks = GENERATE(true, false);
  Rig<double> rig(*spec);
  const std::vector<At> script = performance();
  double least_loss = 0.0;
  for (int b = 0; b < (kFull ? 24 : 5); ++b) {
    const bdsm::PianoBooks before = rig->books();
    rig.block<true>(script, 1000);
    least_loss = std::min(least_loss, rig->books().dissipated - before.dissipated);
  }
  const bdsm::PianoBooks& books = rig->books();
  INFO("max step error " << books.max_step_error << ", stored " << rig->energy() << " J, off the books by "
                         << rig->energy() - books.expected_energy() << " J, turnover " << books.turnover()
                         << " J");
  CHECK(books.max_step_error <= 1e-9);
  CHECK(std::fabs(rig->energy() - books.expected_energy()) <= 1e-10 * books.turnover());
  CHECK(least_loss >= 0.0);
  CHECK(rig->solver_failures() == 0);
  // Every part of the losses took its share, none more than the whole.
  for (const double part : {books.high_band, books.dampers, books.contacts}) {
    CHECK(part > 0.0);
    CHECK(part < books.dissipated);
  }
  CHECK(books.parametric == 0.0);  // a damper's coefficient stores nothing
  CHECK(books.external == 0.0);
  CHECK(books.fdn_input > 0.0);
  CHECK(rig->case_noise().books().max_balance_error <= 1e-9);
  CHECK(peak(rig.out) > 0.1F);
}

// Claim: a step whose energy is not a number is the worst there is. The books say so, instead of the worst of
// the steps before it, which a maximum that passes over a NaN would leave standing. Method: a NaN written
// into one mode of a struck string (nothing a player or a host sends is known to make one).
TEST_CASE("a state that is not a number shows in the books", "[piano][A5][T3]") {
  const auto spec = piano_of({48});
  spec->blocks = GENERATE(true, false);
  Rig<double> rig(*spec);
  rig.block<true>({on(0, 48, 100)}, 480);
  REQUIRE(rig->books().max_step_error <= 1e-9);
  rig->leave_blocks();
  const bdsm::ModalBank<double>& bank = rig->string(index_of(48), 0, 0).bank();
  const_cast<bdsm::ModalBank<double>&>(bank).set_state(0, std::numeric_limits<double>::quiet_NaN(), 0.0);
  rig.block<true>({}, 480);
  CHECK(std::isinf(rig->books().max_step_error));
}

// Claim: a caught hammer's kinetic energy goes into the case, to the last bit, and only there. Method:
// host-rate keys struck in a piano without the other noises: the case's injected energy is the sum of the
// catches, as long as the throws end in catches; a sub-stepped key's catch gives it nothing (ADR-0002 6.8
// leaves that return out). The sums are of the same products in the same order.
TEST_CASE("a caught hammer lands on the case with the energy it had", "[piano][A5][B20]") {
  const auto spec = piano_of({24, 36, 48, 60});
  sub_step(*spec, 60);
  spec->key_bottoming = false;
  spec->pedal_lyre = false;
  Rig<double> rig(*spec);
  REQUIRE(rig->substepped(index_of(60)));
  rig.block<true>({on(0, 60, 100)}, 9600);
  CHECK_FALSE(rig->in_flight(index_of(60)));
  CHECK(rig->books().caught > 0.0);
  CHECK(rig->case_noise().books().injected == 0.0);
  const double before = rig->books().caught;
  rig.block<true>({on(9600, 24, 100), on(9700, 36, 60), on(9800, 48, 127)}, 9600);
  for (const int note : {24, 36, 48}) CHECK_FALSE(rig->in_flight(index_of(note)));
  const double caught = rig->books().caught - before;
  CHECK(caught > 0.0);
  CHECK(std::fabs(rig->case_noise().books().injected - caught) <= 1e-14 * caught);
}

// Claim (B25): all sound off leaves nothing moving, not a bit, and books what it took; the piano plays on
// afterwards as one that never sounded. Method: a chord, CC120, then two notes: against the same notes, at
// the same phase of the control period, on a piano that only ever played those. After a clear the board's
// radiation agrees to 1e-12 of its peak, not in every bit: the dampers that moved have updated the bridge's
// block, and its rounding stays (measured on 2026-12-23: 4.3e-14 Pa of 1.15 Pa). reset() builds the block
// again and starts time and the books anew: every bit is a new piano's (test_piano_sleep.cpp plays it a whole
// piece). (No pedal noise: the una corda pedal comes up after the clear, and its landing would be heard.)
TEST_CASE("all sound off and reset leave a piano at rest", "[piano][A5][B25]") {
  const auto spec = piano_of({30, 48, 60, 72, 100});
  spec->pedal_lyre = false;
  spec->blocks = GENERATE(true, false);
  const bool reset = GENERATE(false, true);
  Rig<double> rig(*spec);
  std::vector<At> script;
  for (const int note : {30, 48, 60, 72, 100}) script.push_back(on(3, note, 110));
  script.push_back(cc(3, 67, 127));
  script.push_back(on(4, 72, 90));
  rig.block(script, 3200);
  const double before = rig->energy();
  REQUIRE(before > 1e-3);
  if (reset) {
    rig->reset();
    CHECK(rig->sample_time() == 0);
    CHECK(rig->books().thrown == 0.0);
  } else {
    bdsm::TimedMidi m[2];  // CC120 and a note-on
    m[0].size = m[1].size = 3;
    m[0].bytes[0] = 0xB0;
    m[0].bytes[1] = 120;
    m[1].bytes[0] = 0x90;
    m[1].bytes[1] = 48;
    m[1].bytes[2] = 100;
    rig->process(m, 1, nullptr, nullptr, 0);  // an empty block applies its events
    CHECK(rig->books().cleared == before);
    // A second one at the same sample (a panic sends sixteen) finds nothing to do; one after a throw takes
    // the throw away again.
    rig->process(m, 1, nullptr, nullptr, 0);
    CHECK(rig->books().cleared == before);
    const double thrown = rig->books().thrown;
    rig->process(m + 1, 1, nullptr, nullptr, 0);
    CHECK(rig->in_flight(index_of(48)));
    rig->process(m, 1, nullptr, nullptr, 0);
    CHECK(rig->books().thrown > thrown);
    CHECK(std::fabs(rig->books().cleared - before - (rig->books().thrown - thrown)) <= 1e-15 * before);
  }
  CHECK(rig->energy() == 0.0);
  for (int k = 0; k < 88; ++k) CHECK_FALSE(rig->in_flight(k));
  // Released keys and the pedal up, so that both pianos stand alike; 0.2 s for the dampers.
  const std::int64_t t = rig->sample_time();
  std::vector<At> up = {cc(t, 67, 0)};
  for (const int note : {30, 48, 60, 72, 100}) up.push_back(off(t, note, 127));
  rig.block<true>(up, 9600);
  CHECK(rig->books().max_step_error <= 1e-9);
  Rig<double> fresh(*spec);
  fresh.block({}, 9600);
  std::vector<double> heard[2] = {std::vector<double>(4800), std::vector<double>(4800)};
  for (int which = 0; which < 2; ++which) {
    Rig<double>& r = which == 0 ? rig : fresh;
    const std::int64_t start = r->sample_time();
    bdsm::PianoTelemetry tel;
    tel.board[0] = heard[which].data();
    r.block({on(start + 10, 48, 100), on(start + 10, 72, 100)}, 4800, &tel);
  }
  double worst = 0.0;
  double loudest = 0.0;
  for (std::size_t s = 0; s < 4800; ++s) {
    worst = std::max(worst, std::fabs(heard[0][s] - heard[1][s]));
    loudest = std::max(loudest, std::fabs(heard[1][s]));
  }
  INFO("worst difference " << worst << " Pa of " << loudest);
  CHECK(loudest > 0.1);
  CHECK(worst <= (reset ? 0.0 : 1e-12 * loudest));
}

// ===========================================================================================================
// Blocks
// ===========================================================================================================

// Claim (B24): the output is a function of the events' absolute times alone. Blocks of 1, 7, 32, 128 and 1024
// samples, random splits and empty blocks give one another's bits: both channels, the stored energy, the
// books, the case. It fails if a tick follows the block, a caught hammer reaches the case a sample off at a
// block's end, or a delay is indexed by the block. Method: performance() cut each way, on keys that take
// every path (host-rate and sub-stepped, damped and not), compared with == against one call for all of it.
// Shorter without NDEBUG, as above.
TEMPLATE_TEST_CASE("the piano's bits do not depend on how the stream is split into blocks",
                   "[piano][A5][B24]", float, double) {
  using T = TestType;
  const auto spec = piano_of({24, 36, 48, 60, 72, 84, 96, 108});
  spec->blocks = GENERATE(true, false);
  const std::vector<At> script = performance();
  constexpr int kN = kFull ? 22000 : 4800;
  Rig<T> whole(*spec);
  whole.block(script, kN);
  REQUIRE(peak(whole.out) > 0.05F);
  const auto same = [&](const std::function<int()>& next, const std::string& name) {
    Rig<T> rig(*spec);
    int at = 0;
    while (at < kN) {
      const int n = std::min(next(), kN - at);
      rig.block(script, n);
      at += n;
    }
    long differences = 0;
    for (int j = 0; j < 2; ++j)
      for (std::size_t s = 0; s < kN; ++s) differences += rig.out[j][s] == whole.out[j][s] ? 0 : 1;
    INFO("blocks: " << name);
    CHECK(differences == 0);
    CHECK(rig->energy() == whole->energy());
    CHECK(rig->books().thrown == whole->books().thrown);
    CHECK(rig->books().caught == whole->books().caught);
    CHECK(rig->case_noise().energy() == whole->case_noise().energy());
    CHECK(rig->sample_time() == whole->sample_time());
  };
  for (const int n : {1, 7, 32, 128, 1024}) same([n] { return n; }, std::to_string(n));
  std::mt19937 rng(20261223);
  same([&] { return static_cast<int>(rng() % 300); }, "random, some empty");
}
