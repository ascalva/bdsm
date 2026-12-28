// -- Tests / Piano tuning: every string of a piano brought to its pitch -------------------------------------
// OBJECT:    assemblies/piano_tuning.hpp: tune_piano and the stretch of a piano's own strings.
// INVARIANT: each string's first partial is computed from the tension it was given, with the string's own law
//            (string_mode_freq), and held against the pitch that the temperament, the curve and the offsets
//            ask for, worked out here; what must not change is compared bit for bit.
// ENFORCED:  ctest, from this file.
// SEE:       piano_tuning.hpp (the steps); test_tuning.cpp (the pitches, the curve and the law, each by
//            itself); tests/python/test_piano_tuning.py (a tuned piano played).

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/piano_tuning.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/resonators/string_modes.hpp"

namespace {

using bdsm::KeyMap;
using bdsm::KeyPitches;
using bdsm::PianoSpec;
using bdsm::PianoTuning;
using bdsm::ReferenceTuning;
using bdsm::Scale;
using bdsm::Status;
using bdsm::StretchCurve;
using bdsm::StretchRule;
using bdsm::StringKeySpec;
using bdsm::StringPhysics;
using bdsm::Temperament;
using bdsm::TunedPiano;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr int kKeys = PianoSpec::kKeys;
constexpr int kLow = PianoSpec::kLowestNote;

double cents(double hz, double from_hz) { return 1200.0 * std::log2(hz / from_hz); }

/// The default piano, on the heap: it has 69 KB.
std::unique_ptr<PianoSpec> piano() { return std::make_unique<PianoSpec>(bdsm::default_piano_spec(48000.0)); }

/// A tuning by a temperament.
PianoTuning tuning_of(Temperament temperament, double a4_hz, double stretch, int tonic = 0) {
  PianoTuning tuning;
  REQUIRE(bdsm::key_pitches(ReferenceTuning{temperament, tonic, a4_hz}, tuning.pitches) == Status::ok);
  tuning.stretch = stretch;
  return tuning;
}

/// A tuning by a scale of equal steps with A4 at 440 Hz on every key's next step.
PianoTuning steps_of(int steps) {
  Scale scale;
  scale.steps = steps;
  for (int i = 0; i < steps; ++i) scale.cents[i] = 1200.0 * (i + 1) / steps;
  KeyMap map;
  map.reference_key = 69;
  map.reference_hz = 440.0;
  PianoTuning tuning;
  REQUIRE(bdsm::key_pitches(scale, map, tuning.pitches) == Status::ok);
  return tuning;
}

/// Unison string j of key i as the piano builds it: its own offset on top of its tension.
StringPhysics built(const PianoSpec& spec, int i, int j) {
  const StringKeySpec& key = spec.keys[i].key;
  return bdsm::string_detuned(key.strings[j], key.detune_cents[j]);
}

/// Where a key sounds as far as its strings alone decide it: the mean of their first partials, in cents above
/// `from_hz`.
double key_cents(const PianoSpec& spec, int i, double from_hz) {
  double sum = 0.0;
  for (int j = 0; j < spec.keys[i].key.unison; ++j)
    sum += cents(bdsm::string_mode_freq(built(spec, i, j), 1), from_hz);
  return sum / spec.keys[i].key.unison;
}

/// The stretch by its definition, for a second opinion on piano_stretch: each string at its key's tempered
/// pitch, of a unison the mean, and only partials that every string of it has below 16 kHz.
StretchCurve curve_by_hand(const PianoSpec& spec) {
  bdsm::PartialTable table;
  for (int i = 0; i < kKeys; ++i) {
    const StringKeySpec& key = spec.keys[i].key;
    const double f1_hz = 440.0 * std::exp2((kLow + i - 69) / 12.0);
    for (int n = 1; n <= bdsm::PartialTable::kPartials; ++n) {
      double sum = 0.0;
      bool heard = true;
      for (int j = 0; j < key.unison; ++j) {
        StringPhysics string = key.strings[j];
        string.tension_n = bdsm::string_tension_for_f1(string, f1_hz);
        const double hz = bdsm::string_mode_freq(string, n);
        heard = heard && hz < 16000.0;
        sum += cents(hz, n * f1_hz);
      }
      if (!heard) break;
      table.cents[i][n - 1] = sum / key.unison;
      table.partials[i] = n;
    }
  }
  StretchCurve curve;
  REQUIRE(bdsm::solve_stretch(table, StretchRule{}, curve) == Status::ok);
  return curve;
}

/// Whether all tensions of two pianos agree to the bit, their strikes take as many small steps, and the same
/// keys are left out.
bool same_tuning(const PianoSpec& a, const PianoSpec& b) {
  for (int i = 0; i < kKeys; ++i) {
    if (a.keys[i].present != b.keys[i].present) return false;
    if (a.keys[i].key.substeps != b.keys[i].key.substeps) return false;
    for (int j = 0; j < StringKeySpec::kMaxUnison; ++j)
      if (a.keys[i].key.strings[j].tension_n != b.keys[i].key.strings[j].tension_n) return false;
  }
  return true;
}

}  // namespace

// ===========================================================================================================
// Where the strings lie
// ===========================================================================================================

// Equal temperament at 440 Hz without a stretch is how the default piano is strung, so each string's first
// partial stays, but for the mean of its unison's offsets, which is taken out. In the table they add up to 0
// but for the rounding to 0.01 cent, so it is a third of that at most.
TEST_CASE("the usual tuning without a stretch gives back the default piano", "[tuning][piano]") {
  const auto before = piano();
  auto spec = piano();
  TunedPiano tuned;
  REQUIRE(bdsm::tune_piano(*spec, tuning_of(Temperament::equal, 440.0, 0.0), tuned) == Status::ok);
  double worst = 0.0;
  for (int i = 0; i < kKeys; ++i) {
    CHECK(spec->keys[i].present);
    CHECK(tuned.hz[i] == bdsm::midi_note_hz(kLow + i));
    CHECK(spec->keys[i].key.substeps == before->keys[i].key.substeps);
    const StringKeySpec& key = spec->keys[i].key;
    double mean = 0.0;
    for (int j = 0; j < key.unison; ++j) mean += key.detune_cents[j] / key.unison;
    CHECK(std::fabs(mean) < 0.01 / 3 + 1e-12);
    for (int j = 0; j < StringKeySpec::kMaxUnison; ++j) {
      const double moved = cents(bdsm::string_mode_freq(key.strings[j], 1),
                                 bdsm::string_mode_freq(before->keys[i].key.strings[j], 1));
      worst = std::fmax(worst, std::fabs(moved + mean));
    }
  }
  INFO("the largest error: " << worst << " cent");
  CHECK(worst < 1e-9);
  CHECK(bdsm::invalid_field(*spec) == nullptr);
  CHECK(std::all_of(std::begin(tuned.curve.cents), std::end(tuned.curve.cents),
                    [](double c) { return c == 0.0; }));
}

// A baroque reference, an unequal temperament, half again the stretch, and an offset on two keys: the mean of
// each key's strings is where all this puts it, within 1e-9 cent, and each string beside it by its own
// offset.
TEST_CASE("the strings of every key lie around its pitch", "[tuning][piano]") {
  auto spec = piano();
  PianoTuning tuning = tuning_of(Temperament::werckmeister_iii, 415.0, 1.5, 2);
  tuning.key_cents[0] = -7.5;
  tuning.key_cents[60] = 12.0;
  spec->keys[40].key.detune_cents[0] =
      5.0;  // a string that somebody left out of tune: the mean is no longer 0
  TunedPiano tuned;
  REQUIRE(bdsm::tune_piano(*spec, tuning, tuned) == Status::ok);

  StretchCurve curve;
  REQUIRE(bdsm::piano_stretch(*spec, StretchRule{}, curve) == Status::ok);
  double worst = 0.0;
  for (int i = 0; i < kKeys; ++i) {
    const double scale_hz = tuning.pitches.hz[kLow + i];
    const double want = 1.5 * (curve.at(scale_hz) - curve.at(415.0)) + tuning.key_cents[i];
    worst = std::fmax(worst, std::fabs(key_cents(*spec, i, scale_hz) - want));
    worst = std::fmax(worst, std::fabs(cents(tuned.hz[i], scale_hz) - want));
    const StringKeySpec& key = spec->keys[i].key;
    double tautest = 0.0;
    for (int j = 0; j < key.unison; ++j)
      tautest = std::fmax(tautest, bdsm::string_strength_share(built(*spec, i, j)));
    CHECK(tuned.strength_share[i] == tautest);
    const double away = cents(tuned.hz[i], 440.0 * std::exp2((kLow + i - 69) / 12.0));
    const int steps = bdsm::tuned_substep_count(kLow + i, 48000.0, away);
    CHECK(key.substeps == (steps > 1 ? steps : 0));
    for (int j = 1; j < key.unison; ++j) {
      const double apart =
          cents(bdsm::string_mode_freq(built(*spec, i, j), 1), bdsm::string_mode_freq(built(*spec, i, 0), 1));
      worst = std::fmax(worst, std::fabs(apart - (key.detune_cents[j] - key.detune_cents[0])));
    }
  }
  INFO("the largest error: " << worst << " cent");
  CHECK(worst < 1e-9);
  CHECK(bdsm::invalid_field(*spec) == nullptr);
}

// How many small steps a strike needs belongs to a pitch at a sample rate: the piano's own.
TEST_CASE("a tuned key takes the small steps of its pitch", "[tuning][piano]") {
  for (double fs : {44100.0, 96000.0}) {
    auto spec = piano();
    spec->fs = fs;
    TunedPiano tuned;
    REQUIRE(bdsm::tune_piano(*spec, tuning_of(Temperament::equal, 415.0, 1.0), tuned) == Status::ok);
    for (int i = 0; i < kKeys; ++i) {
      const double away = cents(tuned.hz[i], bdsm::midi_note_hz(kLow + i));
      const int steps = bdsm::tuned_substep_count(kLow + i, fs, away);
      CHECK(spec->keys[i].key.substeps == (steps > 1 ? steps : 0));
    }
  }
}

// Another piano's strings meet the same hammers in another way, so its steps are its own table's.
TEST_CASE("a tuned concert grand takes the small steps of its own table", "[tuning][piano]") {
  constexpr double kRate = 48000.0;
  const auto model = bdsm::PianoModel::grand_274;
  const auto spec = std::make_unique<PianoSpec>(bdsm::default_piano_spec(kRate, model));
  REQUIRE(spec->model == model);
  TunedPiano tuned;
  REQUIRE(bdsm::tune_piano(*spec, tuning_of(Temperament::equal, 415.0, 1.0), tuned) == Status::ok);
  int unlike_the_first = 0;  // keys that would have another number by the first piano's table
  for (int i = 0; i < kKeys; ++i) {
    const double away = cents(tuned.hz[i], bdsm::midi_note_hz(kLow + i));
    const int steps = bdsm::tuned_substep_count(kLow + i, kRate, away, model);
    CHECK(spec->keys[i].key.substeps == (steps > 1 ? steps : 0));
    unlike_the_first += steps != bdsm::tuned_substep_count(kLow + i, kRate, away);
  }
  CHECK(unlike_the_first > 0);  // so the check above can tell the two tables apart
}

// The tensions that stood there play no part, nor in what order the tunings came.
TEST_CASE("tuning twice is tuning once", "[tuning][piano]") {
  const PianoTuning vallotti = tuning_of(Temperament::vallotti, 442.0, 1.0);
  auto once = piano();
  auto twice = piano();
  TunedPiano tuned;
  REQUIRE(bdsm::tune_piano(*once, vallotti, tuned) == Status::ok);
  REQUIRE(bdsm::tune_piano(*twice, tuning_of(Temperament::quarter_comma_meantone, 392.0, 2.0), tuned) ==
          Status::ok);
  CHECK_FALSE(same_tuning(*once, *twice));
  for (bdsm::PianoKeySpec& key : twice->keys)
    for (StringPhysics& string : key.key.strings) string.tension_n *= 1.1;
  REQUIRE(bdsm::tune_piano(*twice, vallotti, tuned) == Status::ok);
  CHECK(same_tuning(*once, *twice));
}

// A unison that is opened, closed or loses a string leaves the note where it was.
TEST_CASE("a unison is widened without moving the note", "[tuning][piano]") {
  const PianoTuning tuning = tuning_of(Temperament::equal, 440.0, 1.0);
  for (const auto& [unison, detuning] : {std::pair{3, 0.0}, {3, 3.0}, {2, 1.39}, {1, 1.39}}) {
    auto spec = piano();
    bdsm::set_unison(spec->keys[39], unison, detuning);
    TunedPiano tuned;
    REQUIRE(bdsm::tune_piano(*spec, tuning, tuned) == Status::ok);
    INFO(unison << " strings, " << detuning << " cents");
    CHECK(std::fabs(key_cents(*spec, 39, tuned.hz[39])) < 1e-9);
  }
  // Two strings of which one is off by 3 cents: the note lies between them.
  auto spec = piano();
  spec->keys[39].key.unison = 2;
  std::copy_n(std::begin({3.0, 0.0, 0.0}), 3, spec->keys[39].key.detune_cents);
  TunedPiano tuned;
  REQUIRE(bdsm::tune_piano(*spec, tuning, tuned) == Status::ok);
  CHECK(std::fabs(key_cents(*spec, 39, tuned.hz[39])) < 1e-9);
  CHECK(std::fabs(cents(bdsm::string_mode_freq(spec->keys[39].key.strings[0], 1), tuned.hz[39]) + 1.5) <
        1e-9);
}

// ===========================================================================================================
// The stretch of a piano's own strings
// ===========================================================================================================

// The curve by its definition, on a piano that somebody has worked on: one of C7's strings is thicker, so its
// partials pass 16 kHz before the others' do, and C6 has lost its third string, whose steel no longer counts.
TEST_CASE("the stretch is that of the strings as they are", "[tuning][piano][stretch]") {
  auto spec = piano();
  CHECK(spec->keys[75].key.unison == 3);
  spec->keys[75].key.strings[1].core_diameter_m = 1.6e-3;
  spec->keys[63].key.unison = 2;
  spec->keys[63].key.strings[2].core_diameter_m = 6e-3;
  for (const auto& strings : {piano(), std::move(spec)}) {
    StretchCurve curve;
    REQUIRE(bdsm::piano_stretch(*strings, StretchRule{}, curve) == Status::ok);
    const StretchCurve want = curve_by_hand(*strings);
    double worst = 0.0;
    for (int i = 0; i < kKeys; ++i) worst = std::fmax(worst, std::fabs(curve.cents[i] - want.cents[i]));
    INFO("the largest difference: " << worst << " cent");
    CHECK(worst < 1e-9);
  }
}

// In the upper half of the keyboard one hears partial 2 of the lower key beat with partial 1 of the upper: on
// the stretched piano they meet far better there. And stiffer wires ask for more: with a fifth more in the
// steel the curve is steeper at both ends.
TEST_CASE("the octaves are stretched for these strings", "[tuning][piano][stretch]") {
  const auto miss = [](const PianoSpec& spec) {  // rms over the octaves on A4 to C7 [cent]
    double sum = 0.0;
    int octaves = 0;
    for (int i = 48; i < kKeys - 12; ++i, ++octaves) {
      const double low = bdsm::string_mode_freq(spec.keys[i].key.strings[0], 2);
      const double high = bdsm::string_mode_freq(spec.keys[i + 12].key.strings[0], 1);
      sum += cents(low, high) * cents(low, high);
    }
    return std::sqrt(sum / octaves);
  };
  auto flat = piano();
  auto stretched = piano();
  TunedPiano tuned;
  REQUIRE(bdsm::tune_piano(*flat, tuning_of(Temperament::equal, 440.0, 0.0), tuned) == Status::ok);
  REQUIRE(bdsm::tune_piano(*stretched, tuning_of(Temperament::equal, 440.0, 1.0), tuned) == Status::ok);
  INFO("2:1 misses by " << miss(*flat) << " cent without a stretch, by " << miss(*stretched) << " with it");
  CHECK(miss(*stretched) < 0.25 * miss(*flat));
  CHECK(tuned.curve.cents[StretchCurve::kA4] == 0.0);

  auto stiff = piano();
  for (bdsm::PianoKeySpec& key : stiff->keys)
    for (StringPhysics& string : key.key.strings) string.youngs_pa *= 1.2;
  StretchCurve steeper;
  REQUIRE(bdsm::piano_stretch(*stiff, StretchRule{}, steeper) == Status::ok);
  CHECK(steeper.cents[0] < 1.1 * tuned.curve.cents[0]);
  CHECK(steeper.cents[kKeys - 1] > 1.1 * tuned.curve.cents[kKeys - 1]);
}

// ===========================================================================================================
// Keys that do not play, and tunings that cannot be
// ===========================================================================================================

// A map with an x on every D: those keys are left out, and the others are tuned as if they were there.
TEST_CASE("a key without a pitch is left out", "[tuning][piano]") {
  PianoTuning tuning = tuning_of(Temperament::equal, 440.0, 1.0);
  auto all = piano();
  TunedPiano tuned;
  REQUIRE(bdsm::tune_piano(*all, tuning, tuned) == Status::ok);
  for (int note = 2; note < KeyPitches::kKeys; note += 12) tuning.pitches.hz[note] = kNaN;
  const auto untouched = piano();
  auto spec = piano();
  REQUIRE(bdsm::tune_piano(*spec, tuning, tuned) == Status::ok);
  for (int i = 0; i < kKeys; ++i) {
    const bool is_d = (kLow + i) % 12 == 2;
    CHECK(spec->keys[i].present == !is_d);
    CHECK(std::isnan(tuned.hz[i]) == is_d);
    CHECK(std::isnan(tuned.strength_share[i]) == is_d);
    // The strings of a key that is left out stay as they were.
    const PianoSpec& same = is_d ? *untouched : *all;
    for (int j = 0; j < StringKeySpec::kMaxUnison; ++j)
      CHECK(spec->keys[i].key.strings[j].tension_n == same.keys[i].key.strings[j].tension_n);
  }
  CHECK(bdsm::invalid_field(*spec) == nullptr);
}

// At a low sample rate the highest first partials have no room, and their keys are left out: one for one
// those whose pitch lies above 0.45 of the rate.
TEST_CASE("a key too high for the sample rate is left out", "[tuning][piano]") {
  auto spec = std::make_unique<PianoSpec>(bdsm::default_piano_spec(8000.0));
  TunedPiano tuned;
  REQUIRE(bdsm::tune_piano(*spec, tuning_of(Temperament::equal, 440.0, 0.0), tuned) == Status::ok);
  int left_out = 0;
  for (int i = 0; i < kKeys; ++i) {
    CHECK(spec->keys[i].present == (bdsm::midi_note_hz(kLow + i) < 0.45 * 8000.0));
    left_out += spec->keys[i].present ? 0 : 1;
  }
  CHECK(left_out == 3);  // A#7, B7 and C8

  // A7 lies 39 cents below that. One of its strings 60 cents above the others' mean has no room either, and
  // the engine could not build the key.
  spec = std::make_unique<PianoSpec>(bdsm::default_piano_spec(8000.0));
  std::copy_n(std::begin({60.0, -30.0, -30.0}), 3, spec->keys[84].key.detune_cents);
  REQUIRE(bdsm::tune_piano(*spec, tuning_of(Temperament::equal, 440.0, 0.0), tuned) == Status::ok);
  CHECK_FALSE(spec->keys[84].present);
  CHECK(spec->keys[83].present);
}

// Nineteen steps to the octave lie up to 1768 cents from the strings: refused, with the key that is worst,
// and nothing has changed. The strings are kept if one wants it. Then the lowest keys pass what a wire bears
// and the highest hang almost slack, but each has its pitch: no stiffness alone lies above it.
TEST_CASE("a scale that lies far from the strings", "[tuning][piano]") {
  const auto before = piano();
  auto spec = piano();
  PianoTuning tuning = steps_of(19);
  TunedPiano tuned;
  CHECK(bdsm::tune_piano(*spec, tuning, tuned) == Status::invalid_argument);
  CHECK(same_tuning(*spec, *before));
  CHECK_FALSE(tuned.demand.strings_stay());
  CHECK(tuned.demand.farthest_key == kLow);
  CHECK(std::fabs(tuned.demand.farthest_cents - 1768.0) < 2.0);  // A0's own strings lie a cent apart

  // The player's own offset of a key counts as the scale's pitch does.
  PianoTuning flat_key = tuning_of(Temperament::equal, 440.0, 1.0);
  flat_key.key_cents[30] = -300.5;
  CHECK(bdsm::tune_piano(*spec, flat_key, tuned) == Status::invalid_argument);
  CHECK(tuned.demand.farthest_key == kLow + 30);
  flat_key.key_cents[30] = -298.0;  // and a cent or so for the string that lies lowest in its unison
  CHECK(bdsm::tune_piano(*piano(), flat_key, tuned) == Status::ok);

  // ... and so does the offset of a string in its unison, from where its key lies.
  const auto spread = [](double key_cents, std::initializer_list<double> offsets, TunedPiano& told) {
    auto one = piano();
    std::copy(offsets.begin(), offsets.end(), one->keys[39].key.detune_cents);
    PianoTuning usual = tuning_of(Temperament::equal, 440.0, 0.0);
    usual.key_cents[39] = key_cents;
    return bdsm::tune_piano(*one, usual, told);
  };
  CHECK(spread(0.0, {290.0, -140.0, -150.0}, tuned) == Status::ok);
  CHECK(tuned.demand.farthest_key == kLow + 39);
  CHECK(std::fabs(tuned.demand.farthest_cents - 290.0) < 1e-9);
  CHECK(spread(20.0, {290.0, -140.0, -150.0}, tuned) == Status::invalid_argument);
  CHECK(std::fabs(tuned.demand.farthest_cents - 310.0) < 1e-9);
  CHECK(spread(-100.0, {290.0, -140.0, -150.0}, tuned) == Status::ok);  // now one of the others
  CHECK(std::fabs(tuned.demand.farthest_cents + 250.0) < 1e-9);
  CHECK(spread(-160.0, {290.0, -140.0, -150.0}, tuned) == Status::invalid_argument);
  CHECK(spread(0.0, {500.0, 510.0, 520.0}, tuned) == Status::ok);  // it is the mean that lies on the pitch
  CHECK(std::fabs(std::fabs(tuned.demand.farthest_cents) - 10.0) < 1e-9);

  tuning.keep_strings = true;
  REQUIRE(bdsm::tune_piano(*spec, tuning, tuned) == Status::ok);
  CHECK(tuned.strength_share[0] > 1.0);
  CHECK(tuned.strength_share[48] < bdsm::kStrengthWarning);
  for (int i = 0; i < kKeys; ++i) {
    CHECK(spec->keys[i].present);
    CHECK(std::fabs(key_cents(*spec, i, tuned.hz[i])) < 1e-9);
  }
}

// So many steps to the octave that the scale rises by little from key to key: then the lowest strings are
// pulled up by three octaves and more, farther than the engine can build them, and the highest let go by
// almost as much. A key is left out, like one without a pitch, if one of its strings would have no mass left
// at its end, or no tension; and no other key is.
TEST_CASE("a string that is pulled too far is left out", "[tuning][piano]") {
  struct Case {
    int steps;      ///< to the octave
    double fs;      ///< [Hz]
    bool some_out;  ///< whether any key is left out
  };
  for (const auto& [steps, fs, some_out] :
       {Case{53, 44100.0, true}, {53, 48000.0, false}, {72, 44100.0, true}, {72, 48000.0, true}}) {
    INFO(steps << " steps at " << fs << " Hz");
    auto spec = std::make_unique<PianoSpec>(bdsm::default_piano_spec(fs));
    const auto was = std::make_unique<PianoSpec>(*spec);
    PianoTuning tuning = steps_of(steps);
    tuning.keep_strings = true, tuning.stretch = 0.0;
    TunedPiano tuned;
    REQUIRE(bdsm::tune_piano(*spec, tuning, tuned) == Status::ok);
    int out = 0;
    for (int i = 0; i < kKeys; ++i) {
      const StringKeySpec& key = was->keys[i].key;
      double mean = 0.0;  // of the unison: that lies on the key's pitch
      for (int j = 0; j < key.unison; ++j) mean += key.detune_cents[j] / key.unison;
      bool each = true;  // of its strings can be built
      for (int j = 0; j < key.unison; ++j) {
        StringPhysics string = key.strings[j];
        const double hz = tuning.pitches.hz[kLow + i] * std::exp2((key.detune_cents[j] - mean) / 1200.0);
        string.tension_n = bdsm::string_tension_for_f1(string, hz);
        each = each && string.tension_n > 0.0 && bdsm::string_end_share_left(string, fs) > 1e-4;
      }
      CHECK(spec->keys[i].present == each);
      CHECK(std::isnan(tuned.hz[i]) == !each);
      // key_can_sound says the same of the key at those tensions, whether it is in the piano or not.
      StringKeySpec moved = key;
      const double f1_hz = tuning.pitches.hz[kLow + i] * std::exp2(-mean / 1200.0);
      for (StringPhysics& string : moved.strings)
        string.tension_n = bdsm::string_tension_for_f1(string, f1_hz);
      CHECK(bdsm::key_can_sound(moved, fs) == each);
      out += each ? 0 : 1;
    }
    CHECK((out > 0) == some_out);
    CHECK(out < 24);
  }
}

// Each reason to refuse, and that the piano is then as it was.
TEST_CASE("a tuning that cannot be leaves the piano alone", "[tuning][piano]") {
  const auto before = piano();
  const auto refused = [&](auto change_tuning, auto change_piano) {
    auto spec = piano();
    change_piano(*spec);
    const auto was = std::make_unique<PianoSpec>(*spec);
    PianoTuning tuning = tuning_of(Temperament::equal, 440.0, 1.0);
    change_tuning(tuning);
    TunedPiano tuned;
    const Status status = bdsm::tune_piano(*spec, tuning, tuned);
    return status == Status::invalid_argument && same_tuning(*spec, *was) &&
           std::all_of(std::begin(tuned.hz), std::end(tuned.hz), [](double hz) { return std::isnan(hz); });
  };
  const auto nothing = [](auto&) {};
  CHECK_FALSE(refused(nothing, nothing));
  CHECK(refused([](PianoTuning& t) { t.stretch = 2.1; }, nothing));
  CHECK(refused([](PianoTuning& t) { t.key_cents[3] = 1300.0; }, nothing));
  CHECK(refused([](PianoTuning& t) { t = PianoTuning{}; }, nothing));  // not one key has a pitch
  // A unison that no key has: the strings behind it are not looked for.
  CHECK(refused(nothing, [](PianoSpec& s) { s.keys[5].key.unison = 4; }));
  CHECK(refused(nothing, [](PianoSpec& s) { s.keys[5].key.unison = 0; }));
  CHECK(refused([](PianoTuning& t) { t.stretch = 0.0; }, [](PianoSpec& s) { s.keys[5].key.unison = 4; }));
  for (const int unison : {0, 4}) {
    auto spec = piano();
    spec->keys[5].key.unison = unison;
    StretchCurve curve;
    CHECK(bdsm::piano_stretch(*spec, StretchRule{}, curve) == Status::invalid_argument);
  }
  // Only one key is there, and it has no pitch.
  CHECK(refused([](PianoTuning& t) { t.pitches.hz[kLow + 7] = kNaN; },
                [](PianoSpec& s) {
                  for (int i = 0; i < kKeys; ++i) s.keys[i].present = i == 7;
                }));

  // Only one key is there, and it cannot have its pitch.
  CHECK(refused([](PianoTuning& t) { t.stretch = 0.0; },
                [](PianoSpec& s) {
                  for (int i = 0; i < kKeys; ++i) s.keys[i].present = i == 87;
                  s.keys[87].key.strings[0].core_diameter_m = 6e-3;
                }));
  // Bars in place of all strings but A4's: one key says nothing about octaves. So no stretch can be had, and
  // without one the key can be tuned.
  const auto one_string = [](PianoSpec& s) {
    for (int i = 0; i < kKeys; ++i)
      for (StringPhysics& string : s.keys[i].key.strings)
        if (i != 48) string.core_diameter_m = 1.0;
  };
  CHECK(refused(nothing, one_string));
  auto lone = piano();
  one_string(*lone);
  TunedPiano one;
  REQUIRE(bdsm::tune_piano(*lone, tuning_of(Temperament::equal, 440.0, 0.0), one) == Status::ok);
  for (int i = 0; i < kKeys; ++i) CHECK(lone->keys[i].present == (i == 48));

  const auto field = [](auto change) {
    PianoTuning tuning = tuning_of(Temperament::equal, 440.0, 1.0);
    change(tuning);
    const char* name = bdsm::invalid_field(tuning);
    return std::string(name == nullptr ? "" : name);
  };
  CHECK(field(nothing).empty());
  CHECK(field([](PianoTuning& t) { t.pitches.hz[60] = 0.0; }) == "pitches");
  CHECK(field([](PianoTuning& t) { t.pitches.hz[60] = std::numeric_limits<double>::infinity(); }) ==
        "pitches");
  CHECK(field([](PianoTuning& t) { t.pitches.fixed_hz = kNaN; }) == "pitches");
  CHECK(field([](PianoTuning& t) { t.stretch = -0.1; }) == "stretch");
  CHECK(field([](PianoTuning& t) { t.stretch = kNaN; }) == "stretch");
  CHECK(field([](PianoTuning& t) { t.rule.pair[75] = 5; }) == "rule");
  CHECK(field([](PianoTuning& t) { t.key_cents[87] = kNaN; }) == "key_cents");
  for (const double edge : {-1200.0, 1200.0}) {
    CHECK(field([edge](PianoTuning& t) { t.key_cents[87] = edge; }).empty());
    CHECK(field([edge](PianoTuning& t) { t.key_cents[87] = 1.0001 * edge; }) == "key_cents");
  }
}

// Strings that somebody has changed: a bar of 6 mm at C8, and one of 10 cm at A0, whose string is a rod with
// copper on it, sound higher than their keys' pitches before they are pulled at all. So they say nothing
// about the stretch, and their keys are left out. The others are tuned all the same. One such string is
// enough, if it is in use.
TEST_CASE("a string that cannot have its pitch", "[tuning][piano]") {
  auto spec = piano();
  spec->keys[87].key.strings[0].core_diameter_m = 6e-3;  // the first of three
  CHECK(spec->keys[0].key.strings[0].rod);
  spec->keys[0].key.strings[0].core_diameter_m = 0.1;
  spec->keys[86].key.unison = 1;  // its other two are not in use
  for (const int j : {1, 2}) spec->keys[86].key.strings[j].core_diameter_m = 6e-3;
  TunedPiano tuned;
  REQUIRE(bdsm::tune_piano(*spec, tuning_of(Temperament::equal, 440.0, 1.0), tuned) == Status::ok);
  for (const int i : {0, 87}) {
    CHECK_FALSE(spec->keys[i].present);
    CHECK(std::isnan(tuned.hz[i]));
  }
  CHECK(spec->keys[86].present);
  CHECK(std::fabs(key_cents(*spec, 86, tuned.hz[86])) < 1e-9);
  CHECK(tuned.strength_share[86] == bdsm::string_strength_share(built(*spec, 86, 0)));
}
