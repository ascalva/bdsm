// -- Tests / Tuning: the keys' pitches, the stretch, and the tensions that give them ------------------------
// OBJECT:    control/tuning.hpp (temperaments, scales on a keyboard, the stretch, how far strings must go),
//            and the part of resonators/string_modes.hpp that tunes a chosen partial and says what a wire
//            bears.
// INVARIANT: pitches are held against numbers that other people printed or other programs expect, or against
//            a law that can be written in a line; the stretch against the condition that makes it a minimum,
//            worked out here in another way than there.
// ENFORCED:  ctest, from this file.
// SEE:       tuning.hpp (the model); ADR-0013 10 (its tests TU1, scales, and TU2, the law of a string);
//            test_scale_files.cpp (the texts themselves); test_tuning.py (random scales, maps and the stretch
//            of the default strings, against a second computation in Python).
//
// A wrong pitch is the plainest fault an instrument can have, and one that hides: a temperament with one
// fifth a comma off still sounds like a temperament. So nothing here is compared with an earlier run of our
// own.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/control/tuning.hpp"
#include "bdsm/resonators/string_modes.hpp"

namespace {

using bdsm::KeyMap;
using bdsm::KeyPitches;
using bdsm::PartialTable;
using bdsm::ReferenceTuning;
using bdsm::Scale;
using bdsm::Status;
using bdsm::StretchCurve;
using bdsm::StretchRule;
using bdsm::StringPhysics;
using bdsm::Temperament;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr int kA0 = 21;  ///< the piano's lowest key by MIDI's numbers
constexpr int kC8 = 108;

double cents(double hz, double from_hz) { return 1200.0 * std::log2(hz / from_hz); }

/// The pitches of a temperament. It must be one that can be.
KeyPitches pitches_of(Temperament temperament, int tonic = 0, double a4_hz = 440.0) {
  KeyPitches pitches;
  REQUIRE(bdsm::key_pitches(ReferenceTuning{temperament, tonic, a4_hz}, pitches) == Status::ok);
  return pitches;
}

/// The pitches of a scale under a map.
KeyPitches pitches_of(const Scale& scale, const KeyMap& map) {
  KeyPitches pitches;
  REQUIRE(bdsm::key_pitches(scale, map, pitches) == Status::ok);
  return pitches;
}

/// A scale of equal steps.
Scale equal_steps(int steps, double period_cents = 1200.0) {
  Scale scale;
  scale.steps = steps;
  for (int i = 0; i < steps; ++i) scale.cents[i] = period_cents * (i + 1) / steps;
  return scale;
}

/// A map read from its text.
KeyMap map_of(std::string_view text) {
  KeyMap map;
  const bdsm::TextFault fault = bdsm::read_kbm(text, map);
  INFO((fault ? fault.what : "read"));
  REQUIRE_FALSE(fault);
  return map;
}

/// Every key plays the next step, and A4 is at 440 Hz.
KeyMap from_a4() {
  KeyMap map;
  map.reference_key = 69;
  map.reference_hz = 440.0;
  return map;
}

/// The default piano's string of each key.
std::vector<StringPhysics> piano_strings() {
  std::vector<StringPhysics> strings;
  for (int note = kA0; note <= kC8; ++note)
    strings.push_back(bdsm::default_piano_key(note, 48000.0).strings[0]);
  return strings;
}

/// How sharp the partials of those strings are, as far as they lie below 16 kHz.
PartialTable partials_of(const std::vector<StringPhysics>& strings) {
  PartialTable table;
  for (std::size_t i = 0; i < strings.size(); ++i)
    for (int n = 1; n <= PartialTable::kPartials; ++n) {
      if (!(bdsm::string_mode_freq(strings[i], n) < 16000.0)) break;
      table.cents[i][n - 1] = bdsm::string_partial_cents(strings[i], n);
      table.partials[i] = n;
    }
  return table;
}

}  // namespace

// ===========================================================================================================
// Temperaments
// ===========================================================================================================

// Werckmeister III and Kirnberger's two are printed in cents above C to 0.001 cent, Vallotti and Young II as
// deviations from equal temperament to 0.1 cent, in the order of the fifths, A at 0 (Wikipedia, read on
// 2026-12-22). The largest differences measured were 0.0005 and 0.045 cent, which is their rounding.
TEST_CASE("the temperaments are the published ones", "[tuning][temperament]") {
  const struct {
    Temperament temperament;
    double above_c[12];
  } printed[] = {
      {Temperament::werckmeister_iii,
       {0, 90.225, 192.180, 294.135, 390.225, 498.045, 588.270, 696.090, 792.180, 888.270, 996.090,
        1092.180}},
      {Temperament::kirnberger_iii,
       {0, 90.225, 193.157, 294.135, 386.314, 498.045, 590.224, 696.578, 792.180, 889.735, 996.090,
        1088.269}},
      {Temperament::kirnberger_ii,
       {0, 90.225, 203.910, 294.135, 386.314, 498.045, 590.224, 701.955, 792.180, 895.112, 996.090,
        1088.269}},
  };
  for (const auto& table : printed) {
    double got[12];
    bdsm::temperament_cents(table.temperament, got);
    for (int note = 0; note < 12; ++note) {
      INFO(bdsm::to_string(table.temperament) << ", note " << note);
      CHECK(std::fabs(got[note] - table.above_c[note]) < 6e-4);
    }
  }
  constexpr int kByFifths[] = {3, 10, 5,  0, 7, 2,
                               9, 4,  11, 6, 1, 8};  // Eb, Bb, F, C, G, D, A, E, B, F#, C#, G#
  const struct {
    Temperament temperament;
    double off_equal[12];
  } rounded[] = {
      {Temperament::vallotti, {3.9, 5.9, 7.8, 5.9, 3.9, 2.0, 0, -2.0, -3.9, -2.0, 0, 2.0}},
      {Temperament::young_ii, {0, 2.0, 3.9, 5.9, 3.9, 2.0, 0, -2.0, -3.9, -5.9, -3.9, -2.0}},
  };
  for (const auto& table : rounded) {
    double got[12];
    bdsm::temperament_cents(table.temperament, got);
    for (int i = 0; i < 12; ++i) {
      const int note = kByFifths[i];
      INFO(bdsm::to_string(table.temperament) << ", note " << note);
      CHECK(std::fabs(got[note] - 100.0 * note - (got[9] - 900.0) - table.off_equal[i]) < 0.05 + 1e-9);
    }
  }
}

// The three that need no table: Pythagorean has pure fifths but one, meantone pure thirds on eight notes, and
// equal temperament's steps are 100. In all of them the twelve notes rise, and the twelve fifths add up to
// seven octaves.
TEST_CASE("fifths and thirds are what their temperament promises", "[tuning][temperament]") {
  const double pure_fifth = 1200.0 * std::log2(1.5);
  const double pure_third = 1200.0 * std::log2(1.25);
  double pythagorean[12];
  double meantone[12];
  double equal[12];
  bdsm::temperament_cents(Temperament::pythagorean, pythagorean);
  bdsm::temperament_cents(Temperament::quarter_comma_meantone, meantone);
  bdsm::temperament_cents(Temperament::equal, equal);
  const auto interval = [](const double (&notes)[12], int from, int semitones) {
    const double up = notes[(from + semitones) % 12] - notes[from];
    return up < 0.0 ? up + 1200.0 : up;
  };
  for (int note = 0; note < 12; ++note) {
    CHECK(equal[note] == 100.0 * note);
    if (note != 8) {  // G#-Eb is the one that takes the rest
      CHECK(std::fabs(interval(pythagorean, note, 7) - pure_fifth) < 1e-9);
      CHECK(std::fabs(interval(meantone, note, 7) - (pure_fifth - 1200.0 * std::log2(81.0 / 80.0) / 4)) <
            1e-9);
    }
  }
  CHECK(std::fabs(interval(meantone, 8, 7) - 737.637) < 1e-3);  // the wolf
  // The other comma, in Werckmeister's C-G, and the difference of the two, in Kirnberger's F#-C#.
  const double pythagorean_comma = 1200.0 * std::log2(531441.0 / 524288.0);  // 3^12 / 2^19
  double notes_w[12];
  double notes_k[12];
  bdsm::temperament_cents(Temperament::werckmeister_iii, notes_w);
  bdsm::temperament_cents(Temperament::kirnberger_iii, notes_k);
  CHECK(std::fabs(interval(notes_w, 0, 7) - (pure_fifth - pythagorean_comma / 4)) < 1e-9);
  CHECK(std::fabs(interval(notes_k, 6, 7) -
                  (pure_fifth - pythagorean_comma + 1200.0 * std::log2(81.0 / 80.0))) < 1e-9);
  for (const int note : {0, 2, 3, 4, 5, 7, 9, 10})
    CHECK(std::fabs(interval(meantone, note, 4) - pure_third) < 1e-9);
  for (int t = 0; t < bdsm::kTemperaments; ++t) {
    double notes[12];
    bdsm::temperament_cents(static_cast<Temperament>(t), notes);
    double fifths = 0.0;
    for (int note = 0; note < 12; ++note) fifths += interval(notes, note, 7);
    CHECK(std::fabs(fifths - 7.0 * 1200.0) < 1e-9);
    CHECK(notes[0] == 0.0);
    CHECK(std::is_sorted(std::begin(notes), std::end(notes)));
    CHECK(notes[11] < 1200.0);
  }
}

// A tuner's fork gives A4, whatever key the temperament is on; and equal temperament is what the engine has
// had all along, to the last bit, so that choosing it changes nothing.
TEST_CASE("A4 stays on the reference, and equal temperament has midi_note_hz's bits",
          "[tuning][temperament]") {
  for (int t = 0; t < bdsm::kTemperaments; ++t)
    for (int tonic = 0; tonic < 12; ++tonic)
      for (const double a4_hz : {380.0, 415.0, 440.0, 442.0, 480.0}) {
        const KeyPitches pitches = pitches_of(static_cast<Temperament>(t), tonic, a4_hz);
        CHECK(pitches.hz[69] == a4_hz);
        CHECK(pitches.fixed_hz == a4_hz);
        CHECK(std::fabs(pitches.hz[57] / a4_hz - 0.5) < 1e-15);
        CHECK(std::is_sorted(std::begin(pitches.hz), std::end(pitches.hz)));
      }
  for (const int tonic : {0, 5})
    for (const double a4_hz : {415.0, 440.0}) {
      const KeyPitches pitches = pitches_of(Temperament::equal, tonic, a4_hz);
      for (int key = 0; key < 128; ++key) CHECK(pitches.hz[key] == bdsm::midi_note_hz(key, a4_hz));
    }
  // Meantone on D: the pure thirds move along, from C-E to D-F#.
  const KeyPitches on_c = pitches_of(Temperament::quarter_comma_meantone);
  const KeyPitches on_d = pitches_of(Temperament::quarter_comma_meantone, 2);
  for (int key = 0; key < 126; ++key)
    CHECK(std::fabs(cents(on_d.hz[key + 2], on_d.hz[62]) - cents(on_c.hz[key], on_c.hz[60])) < 1e-9);
}

// ===========================================================================================================
// Scales on a keyboard
// ===========================================================================================================

// Scala's example file, which a hand rounded to 0.00001 cent, is the temperament built from its fifths.
TEST_CASE("Scala's own file is quarter-comma meantone", "[tuning][scale]") {
  Scale scale;
  REQUIRE_FALSE(
      bdsm::read_scl("! meanquar.scl\n!\n1/4-comma meantone scale\n 12\n!\n 76.04900\n 193.15686\n"
                     " 310.26471\n 5/4\n 503.42157\n 579.47057\n 696.57843\n 25/16\n 889.73529\n"
                     " 1006.84314\n 1082.89214\n 2/1\n",
                     scale));
  double built[12];
  bdsm::temperament_cents(Temperament::quarter_comma_meantone, built);
  for (int note = 1; note < 12; ++note) CHECK(std::fabs(scale.cents[note - 1] - built[note]) < 6e-6);
}

// The frequencies that the tests of another implementation expect of these maps (Surge's tuning-library, MIT
// license; typed in from its source on 2026-12-22). Where it prints a frequency the bound is its rounding,
// where it gives steps the bound is ours.
TEST_CASE("every key has the pitch that another program gives it", "[tuning][scale]") {
  const Scale equal;
  const auto semitones_from = [](double hz, double from_hz) { return cents(hz, from_hz) / 100.0; };
  const auto near = [](double got, double want) { return std::fabs(got - want) < 1e-9; };

  // Four keys with an octave of seven steps: twice the keys, four times the pitch.
  KeyPitches p = pitches_of(equal, map_of("4\n0\n127\n60\n60\n261.625565\n7\n0\n2\n4\n5\n"));
  CHECK(std::fabs(cents(p.hz[61], 293.664768)) < 1e-5);
  CHECK(std::fabs(cents(p.hz[65], 440.0)) < 1e-5);
  CHECK(std::fabs(cents(p.hz[127], 225280.0)) < 1e-5);
  CHECK(near(semitones_from(p.hz[59], p.hz[60]), -2));
  CHECK(near(semitones_from(p.hz[56], p.hz[60]), -7));
  CHECK(near(semitones_from(p.hz[52], p.hz[60]), -14));
  CHECK(near(semitones_from(p.hz[72], p.hz[60]), 21));

  // A pattern of four that comes again only two steps higher.
  p = pitches_of(equal, map_of("4\n0\n127\n60\n60\n261.625565\n2\n0\n1\n2\n3\n"));
  constexpr int kOverlapping[] = {-2, -1, 0, 1, 0, 1, 2, 3, 2, 3, 4, 5};
  for (int i = 0; i < 12; ++i) CHECK(near(semitones_from(p.hz[56 + i], 261.625565), kOverlapping[i]));

  // The reference away from the middle key, and one pattern further up.
  p = pitches_of(equal, map_of("4\n0\n127\n60\n69\n440.0\n7\n0\n2\n4\n5\n"));
  CHECK(p.hz[69] == 440.0);
  CHECK(near(semitones_from(p.hz[60], 440.0), -16));
  CHECK(near(semitones_from(p.hz[59], 440.0), -18));
  CHECK(near(semitones_from(p.hz[72], 440.0), 5));
  p = pitches_of(equal, map_of("4\n0\n127\n60\n64\n440.0\n7\n0\n2\n4\n5\n"));
  CHECK(std::fabs(cents(p.hz[60], 293.664768)) < 1e-5);
  CHECK(near(semitones_from(p.hz[65], 440.0), 2));

  // The usual map with its reference an octave up; and no pattern, the reference below the middle key.
  p = pitches_of(equal, map_of("12\n0\n127\n60\n72\n440.0\n12\n0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n"));
  CHECK(near(semitones_from(p.hz[60], 220.0), 0));
  p = pitches_of(equal, map_of("0\n0\n127\n60\n59\n246.941651\n0\n"));
  CHECK(near(semitones_from(p.hz[60], 246.941651), 1));

  // An uneven scale, a major one, whose pattern comes again after six of its seven steps.
  Scale major;
  REQUIRE_FALSE(bdsm::read_scl("major\n7\n200.0\n400.0\n500.0\n700.0\n900.0\n1100.0\n1200.0\n", major));
  p = pitches_of(major, map_of("4\n0\n127\n60\n70\n400.0\n6\n0\n1\n3\n4\n"));
  CHECK(near(semitones_from(p.hz[60], 400.0), -26));
  CHECK(near(semitones_from(p.hz[61], 400.0), -24));
  CHECK(near(semitones_from(p.hz[64], 400.0), -15));
  CHECK(near(semitones_from(p.hz[59], 400.0), -29));

  // Keys that play nothing, and those around them.
  p = pitches_of(equal, map_of("4\n0\n127\n60\n60\n261.625565\n7\n0\nx\n4\n5\n"));
  for (const int key : {53, 57, 61, 65, 69}) CHECK(std::isnan(p.hz[key]));
  for (const auto& [key, semitones] : {std::pair{62, 4}, {64, 7}, {66, 11}, {59, -2}, {58, -3}})
    CHECK(near(semitones_from(p.hz[key], 261.625565), semitones));
}

// Without a map the first note lies on middle C and every key is the next step: a scale of twelve equal steps
// is then the piano as it was. The stretch stays at 440 Hz, since a map says nothing about A4.
TEST_CASE("a scale without a map lies on middle C", "[tuning][scale]") {
  const KeyPitches p = pitches_of(Scale{}, KeyMap{});
  for (int key = 0; key < 128; ++key) CHECK(std::fabs(cents(p.hz[key], bdsm::midi_note_hz(key))) < 1e-9);
  CHECK(p.fixed_hz == 440.0);
  // The Bohlen-Pierce scale: thirteen steps to the threefold frequency.
  const KeyPitches bohlen = pitches_of(equal_steps(13, 1200.0 * std::log2(3.0)), from_a4());
  CHECK(std::fabs(bohlen.hz[69 + 13] / 1320.0 - 1.0) < 1e-14);
  CHECK(std::fabs(bohlen.hz[69 - 26] * 9.0 / 440.0 - 1.0) < 1e-14);
}

// A map leaves the keys outside its first and last alone; a pitch that no double holds is none; and what
// cannot be is refused, with the pitches as they were.
TEST_CASE("keys that a tuning does not reach", "[tuning][scale]") {
  KeyMap map = from_a4();
  map.reference_hz = 430.0;
  map.first = 40;
  map.last = 80;
  KeyPitches p = pitches_of(Scale{}, map);
  for (const int key : {0, 39, 81, 127}) CHECK(p.hz[key] == bdsm::midi_note_hz(key));
  for (const int key : {40, 80})
    CHECK(std::fabs(cents(p.hz[key], bdsm::midi_note_hz(key)) - cents(430.0, 440.0)) < 1e-9);

  Scale far;  // every key a hundred octaves above the last
  far.steps = 1;
  far.cents[0] = Scale::kMaxCents;
  p = pitches_of(far, from_a4());
  CHECK(p.hz[70] == 440.0 * 0x1p100);
  CHECK(std::isnan(p.hz[69 + 11]));
  CHECK(std::isnan(p.hz[69 - 11]));

  const auto refused = [&p](Status status) {
    return status == Status::invalid_argument && p.hz[70] == 440.0 * 0x1p100 && p.fixed_hz == 440.0;
  };
  far.steps = 0;
  CHECK(refused(bdsm::key_pitches(far, KeyMap{}, p)));
  map.size = -1;
  CHECK(refused(bdsm::key_pitches(Scale{}, map, p)));
  CHECK(refused(bdsm::key_pitches(ReferenceTuning{static_cast<Temperament>(8), 0, 440.0}, p)));
  CHECK(refused(bdsm::key_pitches(ReferenceTuning{Temperament::equal, 12, 440.0}, p)));
  CHECK(refused(bdsm::key_pitches(ReferenceTuning{Temperament::equal, -1, 440.0}, p)));
  CHECK(refused(bdsm::key_pitches(ReferenceTuning{Temperament::equal, 0, 379.9}, p)));
  CHECK(refused(bdsm::key_pitches(ReferenceTuning{Temperament::equal, 0, kNaN}, p)));
  CHECK(std::string_view(bdsm::invalid_field(ReferenceTuning{Temperament::equal, 0, 481.0})) == "a4_hz");
  CHECK(std::string_view(bdsm::to_string(static_cast<Temperament>(8))) == "unknown");
  CHECK(std::string_view(bdsm::to_string(Temperament::young_ii)) == "young_ii");
}

// ===========================================================================================================
// The stretch
// ===========================================================================================================

namespace {

/// The overview's sum, written down as it stands there: how badly the partials meet under a curve, and how
/// much it bends. (tuning.cpp never computes it; it solves the equations that its minimum obeys.)
double cost_of(const PartialTable& strings, const StretchRule& rule, const double (&curve)[88]) {
  constexpr double kPi = std::numbers::pi;
  double cost = 0.0;
  for (int k = 0; k + 12 < 88; ++k) {
    const auto there = [&](int m) { return strings.partials[k] >= 2 * m && strings.partials[k + 12] >= m; };
    const auto miss = [&](int m) {
      return curve[k + 12] + strings.cents[k + 12][m - 1] - curve[k] - strings.cents[k][2 * m - 1];
    };
    if (rule.pair[k] != 0) {
      int m = rule.pair[k];
      while (m > 0 && !there(m)) --m;
      if (m > 0) cost += miss(m) * miss(m);
      continue;
    }
    const double first_hz = 440.0 * std::exp2((k + 21 - 69) / 12.0);
    double sum = 0.0;
    double weighed = 0.0;
    for (int m = 1; m <= 5; ++m) {
      if (!there(m)) continue;
      const double w = std::fabs(std::sin(2 * m * kPi / 8) * std::sin(m * kPi / 8)) / m *
                       std::exp(-0.5 * std::pow(std::log2(2 * m * first_hz / 600.0) / 0.8, 2));
      sum += w;
      weighed += w * miss(m) * miss(m);
    }
    if (sum > 0.0) cost += weighed / sum;
  }
  for (int k = 1; k < 87; ++k) cost += 30.0 * std::pow(curve[k + 1] - 2.0 * curve[k] + curve[k - 1], 2);
  return cost;
}

/// The steepest that the sum still falls in the direction of one key, over all keys but A4 [cent^2 per cent].
/// The sum is quadratic, so the difference of two values, one cent to either side, is its slope exactly.
double steepest(const PartialTable& strings, const StretchRule& rule, const StretchCurve& curve) {
  double worst = 0.0;
  for (int k = 0; k < 88; ++k) {
    if (k == StretchCurve::kA4) continue;
    double up[88];
    double down[88];
    std::copy(std::begin(curve.cents), std::end(curve.cents), up);
    std::copy(std::begin(curve.cents), std::end(curve.cents), down);
    up[k] += 1.0;
    down[k] -= 1.0;
    worst = std::fmax(worst, std::fabs(cost_of(strings, rule, up) - cost_of(strings, rule, down)) / 2.0);
  }
  return worst;
}

}  // namespace

// The curve is the minimum it is said to be: from it, moving any key either way makes the sum larger, for the
// default strings by the listening rule and by each single pair, for strings that lack partials, and for
// random ones. The largest slope measured was 8e-12 (2026-12-26); a curve that is one cent off at a single
// key has a slope of more than 100.
TEST_CASE("the stretch is the minimum of its sum", "[tuning][stretch]") {
  const PartialTable strings = partials_of(piano_strings());
  StretchCurve curve;
  double worst = 0.0;
  const auto check = [&](const PartialTable& table, const StretchRule& rule) {
    REQUIRE(bdsm::solve_stretch(table, rule, curve) == Status::ok);
    CHECK(curve.cents[StretchCurve::kA4] == 0.0);
    worst = std::fmax(worst, steepest(table, rule, curve));
  };
  check(strings, StretchRule{});
  for (std::uint8_t pair = 1; pair <= StretchRule::kLargestPair; ++pair) {
    StretchRule rule;
    std::fill(std::begin(rule.pair), std::end(rule.pair), pair);
    check(strings, rule);
  }
  StretchRule mixed;  // 6:3 in the bass, the rule in the middle, 2:1 at the top
  for (int i = 0; i < 20; ++i) mixed.pair[i] = 3;
  for (int i = 60; i < StretchRule::kOctaves; ++i) mixed.pair[i] = 1;
  check(strings, mixed);
  std::uint32_t state = 1;
  const auto random = [&state] {  // 0 to 1, always the same
    state = state * 1664525U + 1013904223U;
    return static_cast<double>(state >> 8) / 0x1p24;
  };
  for (int round = 0; round < 20; ++round) {
    PartialTable table = strings;
    StretchRule rule;
    for (int i = 0; i < 88; ++i) {
      table.partials[i] = static_cast<int>(11.0 * random());
      for (int n = 1; n < 10; ++n) table.cents[i][n] = 40.0 * random() - 10.0;
      if (i < StretchRule::kOctaves) rule.pair[i] = static_cast<std::uint8_t>(5.0 * random());
    }
    check(table, rule);
  }
  INFO("the steepest slope: " << worst);
  CHECK(worst < 1e-8);
}

// Two cases that can be solved by hand. Strings without stiffness need no stretch. And if partial 2 m of
// every string is always 12 a cents sharper than partial m of the one an octave up, whatever m is, then a
// curve that rises by a from key to key makes every pair meet and has no bend: that is the solution, the sum
// is 0.
TEST_CASE("a stretch that can be worked out by hand", "[tuning][stretch]") {
  PartialTable strings;
  for (int& partials : strings.partials) partials = 10;
  StretchCurve curve;
  std::fill(std::begin(curve.cents), std::end(curve.cents), 5.0);
  REQUIRE(bdsm::solve_stretch(strings, StretchRule{}, curve) == Status::ok);
  for (const double s : curve.cents) CHECK(s == 0.0);

  constexpr double kRise = 0.25;  // cents per key
  for (auto& row : strings.cents)
    for (int n = 1; n <= 10; ++n) row[n - 1] = 12.0 * kRise * std::log2(n);
  for (const std::uint8_t pair : {0, 2, 4}) {
    StretchRule rule;
    std::fill(std::begin(rule.pair), std::end(rule.pair), pair);
    REQUIRE(bdsm::solve_stretch(strings, rule, curve) == Status::ok);
    for (int k = 0; k < 88; ++k) CHECK(std::fabs(curve.cents[k] - kRise * (k - 48)) < 1e-9);
  }
}

// What the default strings ask for: the bass low, the treble high, every octave wide, and the octave of A4
// tuned by its 2:1. The limits are wide: a new table of strings may move the curve, but not turn it round.
TEST_CASE("the default piano's stretch", "[tuning][stretch]") {
  const PartialTable strings = partials_of(piano_strings());
  StretchCurve curve;
  REQUIRE(bdsm::solve_stretch(strings, StretchRule{}, curve) == Status::ok);
  INFO("A0 " << curve.cents[0] << ", A1 " << curve.cents[12] << ", A2 " << curve.cents[24] << ", A3 "
             << curve.cents[36] << ", C5 " << curve.cents[51] << ", C6 " << curve.cents[63] << ", C7 "
             << curve.cents[75] << ", C8 " << curve.cents[87]);
  CHECK(std::is_sorted(std::begin(curve.cents), std::end(curve.cents)));
  CHECK(curve.cents[0] < -10.0);  // -26.5 on 2026-12-26
  CHECK(curve.cents[0] > -40.0);
  CHECK(curve.cents[87] > 15.0);  // +29.4
  CHECK(curve.cents[87] < 50.0);
  const double miss = curve.cents[60] - curve.cents[48] - strings.cents[48][1];  // A5's first on A4's second
  CHECK(std::fabs(miss) < 1.0);
}

// Between the keys the curve is a straight line over pitch, beyond the ends it goes on as it went at last,
// and the knob scales what it adds. With the knob at 0 every pitch keeps its bits.
TEST_CASE("the stretch is read at any pitch", "[tuning][stretch]") {
  StretchCurve curve;
  for (int k = 0; k < 88; ++k) curve.cents[k] = (k - 48) * std::fabs(k - 48.0) / 100.0;
  const auto hz = [](double key) { return 440.0 * std::exp2((key - 69.0) / 12.0); };
  for (int k = 0; k < 88; ++k) CHECK(std::fabs(curve.at(hz(21 + k)) - curve.cents[k]) < 1e-10);
  CHECK(curve.at(440.0) == 0.0);
  CHECK(std::fabs(curve.at(hz(60.5)) - 0.5 * (curve.cents[39] + curve.cents[40])) < 1e-10);
  CHECK(std::fabs(curve.at(hz(19.0)) - (3.0 * curve.cents[0] - 2.0 * curve.cents[1])) < 1e-10);
  CHECK(std::fabs(curve.at(hz(118.0)) - (11.0 * curve.cents[87] - 10.0 * curve.cents[86])) < 1e-9);
  CHECK(std::isnan(curve.at(0.0)));
  CHECK(std::isnan(curve.at(kNaN)));

  const KeyPitches low = pitches_of(Temperament::vallotti, 0, 415.0);
  for (int key = 0; key < 128; ++key) {
    CHECK(bdsm::stretched_hz(low, key, curve, 0.0) == low.hz[key]);
    const double once = cents(bdsm::stretched_hz(low, key, curve, 1.0), low.hz[key]);
    const double twice = cents(bdsm::stretched_hz(low, key, curve, 2.0), low.hz[key]);
    CHECK(std::fabs(once - (curve.at(low.hz[key]) - curve.at(415.0))) < 1e-9);
    CHECK(std::fabs(twice - 2.0 * once) < 1e-9);
  }
  CHECK(bdsm::stretched_hz(low, 69, curve, 1.0) == 415.0);  // the fork's note stays
  KeyPitches some;
  CHECK(std::isnan(bdsm::stretched_hz(some, 60, curve, 1.0)));
}

// Strings of which nothing can be said, a rule that names no pair, and a piano without a single octave whose
// partials could meet: refused, and the curve stays.
TEST_CASE("a stretch that cannot be computed is refused", "[tuning][stretch]") {
  const PartialTable strings = partials_of(piano_strings());
  StretchCurve curve;
  curve.cents[7] = 77.0;
  const auto refused = [&](auto change) {
    PartialTable table = strings;
    StretchRule rule;
    change(table, rule);
    return bdsm::solve_stretch(table, rule, curve) == Status::invalid_argument && curve.cents[7] == 77.0;
  };
  CHECK(refused([](PartialTable& t, StretchRule&) { t.cents[5][3] = kNaN; }));
  CHECK(refused([](PartialTable& t, StretchRule&) { t.partials[5] = 11; }));
  CHECK(refused([](PartialTable& t, StretchRule&) { t.partials[5] = -1; }));
  CHECK(refused([](PartialTable&, StretchRule& r) { r.pair[75] = 5; }));
  CHECK(refused([](PartialTable& t, StretchRule&) { std::fill_n(t.partials, 88, 1); }));
  CHECK_FALSE(refused([](PartialTable& t, StretchRule&) {  // not read: the string has not got it
    t.partials[87] = 2;
    t.cents[87][5] = kNaN;
  }));
}

// ===========================================================================================================
// The strings
// ===========================================================================================================

// The law of a string, solved for its tension, for every key of the default piano, plain or wound, in sixteen
// tunings, each with and without the stretch, and for its partials 1 to 8, each asked to lie on n times the
// key's pitch. The string with that tension is then asked where the partial is: within 1e-14 of the pitch
// (the largest error measured was 6e-16 on a plain string and 7e-16 on a wound one, 2026-12-26). Where there
// is no such tension, bending alone puts the partial at or above its place.
TEST_CASE("a chosen partial of the lone string lies where it was asked for, in every tuning",
          "[tuning][string]") {
  const std::vector<StringPhysics> strings = piano_strings();
  StretchCurve curve;
  REQUIRE(bdsm::solve_stretch(partials_of(strings), StretchRule{}, curve) == Status::ok);

  std::vector<KeyPitches> tunings;
  for (int t = 0; t < bdsm::kTemperaments; ++t) tunings.push_back(pitches_of(static_cast<Temperament>(t)));
  for (const double a4_hz : {392.0, 415.0, 466.0})
    tunings.push_back(pitches_of(Temperament::equal, 0, a4_hz));
  for (const int steps : {19, 24, 31, 53}) tunings.push_back(pitches_of(equal_steps(steps), from_a4()));
  tunings.push_back(pitches_of(equal_steps(13, 1200.0 * std::log2(3.0)), from_a4()));

  double worst = 0.0;
  int tuned = 0;
  int refused = 0;
  for (const KeyPitches& pitches : tunings)
    for (const double amount : {0.0, 1.0})
      for (int key = kA0; key <= kC8; ++key)
        for (int n = 1; n <= 8; ++n) {
          StringPhysics s = strings[static_cast<std::size_t>(key - kA0)];
          const double want = n * bdsm::stretched_hz(pitches, key, curve, amount);
          s.tension_n = bdsm::string_tension_for_partial(s, n, want);
          if (s.tension_n > 0.0) {
            ++tuned;
            worst = std::fmax(worst, std::fabs(bdsm::string_mode_freq(s, n) / want - 1.0));
          } else {
            ++refused;
            // sqrt(K n^2 / mu) n / (2 L): where the partial of a string without tension lies.
            const double limp =
                n * n / (2.0 * s.length_m) * std::sqrt(bdsm::string_bending_term_n(s) / bdsm::string_mu(s));
            if (!(limp >= want * (1.0 - 1e-12))) FAIL_CHECK("key " << key << ", partial " << n);
          }
        }
  INFO(tuned << " partials tuned, worst error " << worst << "; " << refused << " refused");
  CHECK(worst < 1e-14);
  CHECK(tuned > 20000);
  CHECK(refused > 100);

  // Partial 1 is the old function's, to the bit.
  for (const StringPhysics& s : strings)
    CHECK(bdsm::string_tension_for_partial(s, 1, 300.0) == bdsm::string_tension_for_f1(s, 300.0));
}

// How sharp a partial is, against the formula of a string without a winding (600 log2((1 + B n^2) / (1 +
// B))), and a wound one's, which must rise as well.
TEST_CASE("the higher the partial, the sharper", "[tuning][string]") {
  for (const StringPhysics& s : piano_strings()) {
    CHECK(bdsm::string_partial_cents(s, 1) == 0.0);
    double last = 0.0;
    for (int n = 2; n <= 10; ++n) {
      const double sharp = bdsm::string_partial_cents(s, n);
      CHECK(sharp > last);
      last = sharp;
      if (s.rod) continue;
      const double b = bdsm::string_inharmonicity(s);
      CHECK(std::fabs(sharp - 600.0 * std::log2((1.0 + b * n * n) / (1.0 + b))) < 1e-9);
    }
  }
}

// How far a scale asks the strings to go: ADR-0013's section 7, whose numbers come from another program
// (t4_limits.py). Twelve notes at any reference leave the strings where they are; more notes, or another
// period, do not, and the Bohlen-Pierce scale leaves the piano's strings at both ends.
TEST_CASE("how far a scale asks the strings to go", "[tuning][string]") {
  const struct {
    double a4_hz;
    double cents;
  } references[] = {{392.0, -200.0}, {415.0, -101.3}, {430.0, -39.8}, {442.0, 7.9}, {466.0, 99.4}};
  for (const auto& [a4_hz, off] : references) {
    const bdsm::StringDemand demand = bdsm::string_demand(pitches_of(Temperament::equal, 0, a4_hz));
    CHECK(std::fabs(demand.farthest_cents - off) < 0.06);
    CHECK(demand.strings_stay());
    CHECK_FALSE(demand.beyond.any());
  }
  for (int t = 0; t < bdsm::kTemperaments; ++t)
    for (int tonic = 0; tonic < 12; ++tonic)
      CHECK(bdsm::string_demand(pitches_of(static_cast<Temperament>(t), tonic, 415.0)).strings_stay());

  const struct {
    int steps;
    double cents;
  } finer[] = {{19, 1768.4}, {24, 2400.0}, {31, 2941.9}, {53, 3713.2}};
  for (const auto& [steps, off] : finer) {
    const bdsm::StringDemand demand = bdsm::string_demand(pitches_of(equal_steps(steps), from_a4()));
    CHECK(demand.farthest_key == kA0);
    CHECK(std::fabs(demand.farthest_cents - off) < 0.06);
    CHECK_FALSE(demand.strings_stay());
    CHECK_FALSE(demand.beyond.any());
  }
  const bdsm::StringDemand bohlen =
      bdsm::string_demand(pitches_of(equal_steps(13, 1200.0 * std::log2(3.0)), from_a4()));
  CHECK(bohlen.farthest_key == kA0);
  CHECK(std::fabs(bohlen.farthest_cents + 2222.6) < 0.06);
  bdsm::Bits128 ends = bdsm::Bits128::range(kA0, kA0 + 13);
  for (int key = kC8 - 10; key <= kC8; ++key) ends.set(key);
  CHECK(bohlen.beyond == ends);
  // One key moved by hand, and a keyboard without pitches.
  KeyPitches one = pitches_of(Temperament::equal);
  one.hz[60] *= std::exp2(-301.0 / 1200.0);
  CHECK(bdsm::string_demand(one).farthest_key == 60);
  CHECK_FALSE(bdsm::string_demand(one).strings_stay());
  const bdsm::StringDemand none = bdsm::string_demand(KeyPitches{});
  CHECK(none.farthest_key == -1);
  CHECK(none.strings_stay());
}

// The strength of music wire at the table's own diameters, half way between two and beyond the ends; and what
// share of it the default strings carry, which is what a maker would dare: from 0.25 to 0.58 (2026-12-26).
TEST_CASE("how much of their strength the wires carry", "[tuning][string]") {
  CHECK(std::fabs(bdsm::wire_strength_pa(0.7e-3) - 2300e6) < 1.0);
  CHECK(std::fabs(bdsm::wire_strength_pa(1.0e-3) - 2150e6) < 1.0);
  CHECK(std::fabs(bdsm::wire_strength_pa(1.1e-3) - 2125e6) < 1.0);
  CHECK(std::fabs(bdsm::wire_strength_pa(1.5e-3) - 2025e6) < 1.0);
  CHECK(std::fabs(bdsm::wire_strength_pa(1.6e-3) - 2000e6) < 1.0);
  CHECK(std::fabs(bdsm::wire_strength_pa(0.5e-3) - 2300e6) < 1.0);
  CHECK(std::fabs(bdsm::wire_strength_pa(3.0e-3) - 2000e6) < 1.0);
  double least = 1.0;
  double most = 0.0;
  for (const StringPhysics& s : piano_strings()) {
    const double share = bdsm::string_strength_share(s);
    const double d = s.core_diameter_m;
    CHECK(std::fabs(share * bdsm::wire_strength_pa(d) * std::numbers::pi * d * d / 4.0 / s.tension_n - 1.0) <
          1e-14);
    least = std::fmin(least, share);
    most = std::fmax(most, share);
  }
  INFO("from " << least << " to " << most);
  CHECK(least > 0.2);
  CHECK(most < 0.65);
  CHECK(most < bdsm::kStrengthWarning);
}
