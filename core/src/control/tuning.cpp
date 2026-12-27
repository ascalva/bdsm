// -- Control / Tuning (implementation): temperaments, the keys' pitches, and the stretch --------------------
// OBJECT:    tuning.hpp's functions: the twelve notes of a temperament from its fifths, the pitch of each key
//            from a temperament or from a scale and its map, the stretch as the solution of a banded system
//            of 88 equations, and how far the strings would have to go.
// INVARIANT: every ratio of two pitches is 2^(cents / 1200) by the same call that midi_note_hz makes, so
//            that equal temperament has its bits; the equations are symmetric and positive definite whenever
//            one octave has a pair of partials, and are solved without a pivot; results are handed over last.
// ENFORCED:  test: test_tuning.cpp and test_tuning.py (tuning.hpp says what they compare).
// SEE:       tuning.hpp (the model and the formulas).

#include "bdsm/control/tuning.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>

namespace bdsm {
namespace {

constexpr double kNoPitch = std::numeric_limits<double>::quiet_NaN();  // KeyPitches' mark for a key without
constexpr double kOctave = 1200.0;                                     // cents
constexpr int kMidiA4 = 69;            // the key that gives the reference, by MIDI's number
constexpr int kMidiA0 = 21;            // the piano's lowest key, where its tables begin
constexpr int kMidiC8 = 108;           // ... and its highest
constexpr double kStandardHz = 440.0;  // the A4 that the strings are made for, and a map's outer keys

/// The ratio of two frequencies that lie so many cents apart. (pow and not exp2: midi_note_hz calls pow, and
/// the two may differ in the last digit.)
double ratio_of(double cents) noexcept { return std::pow(2.0, cents / kOctave); }

/// How many cents a frequency lies above another.
double cents_between(double hz, double from_hz) noexcept { return kOctave * std::log2(hz / from_hz); }

/// A key's pitch in equal temperament with A4 at 440 Hz: what the piano's strings are made for, and what a
/// map leaves its outer keys.
double equal_hz(int key) noexcept { return kStandardHz * ratio_of(100.0 * (key - kMidiA4)); }

// -- Temperaments: how narrow each fifth is -----------------------------------------------------------------

// What fifths miss the octave and the third by, and the pure fifth itself, in cents:
constexpr double kPythagoreanComma = 23.460010384649013;  // 1200 log2(3^12 / 2^19)
constexpr double kSyntonicComma = 21.506289596714854;     // 1200 log2(81 / 80)
constexpr double kPureFifth = 701.95500086538742;         // 1200 log2(3 / 2)

// The fifths that a recipe names: Eb-Bb, Bb-F, F-C, C-G, G-D, D-A, A-E, E-B, B-F#, F#-C# and C#-G#. The
// twelfth, G#-Eb, takes what they leave.
constexpr int kFifths = 11;

/// A temperament as a tuner writes it down: by what share of a comma each of the eleven fifths is narrower
/// than 3:2. (What is left over in Kirnberger's, the schisma, is one Pythagorean comma less one syntonic.)
struct Recipe {
  const char* name;             ///< to_string's
  double pythagorean[kFifths];  ///< the share of the Pythagorean comma
  double syntonic[kFifths];     ///< ... and of the syntonic, on top
};

// The shares that occur, short enough for the table.
constexpr double k4 = 1.0 / 4.0;
constexpr double k6 = 1.0 / 6.0;
constexpr double k12 = 1.0 / 12.0;

/// All temperaments, in the order of their enumerators.
constexpr Recipe kRecipes[kTemperaments] = {
    //                         Eb-   Bb-   F-   C-   G-   D-   A-   E-   B-   F#-  C#-
    {"equal", {k12, k12, k12, k12, k12, k12, k12, k12, k12, k12, k12}, {}},
    {"pythagorean", {}, {}},
    {"quarter_comma_meantone", {}, {k4, k4, k4, k4, k4, k4, k4, k4, k4, k4, k4}},
    {"werckmeister_iii", {0.0, 0.0, 0.0, k4, k4, k4, 0.0, 0.0, k4, 0.0, 0.0}, {}},
    {"kirnberger_ii",
     {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0},
     {0.0, 0.0, 0.0, 0.0, 0.0, 0.5, 0.5, 0.0, 0.0, -1.0, 0.0}},
    {"kirnberger_iii",
     {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0},
     {0.0, 0.0, 0.0, k4, k4, k4, k4, 0.0, 0.0, -1.0, 0.0}},
    {"vallotti", {0.0, 0.0, k6, k6, k6, k6, k6, k6, 0.0, 0.0, 0.0}, {}},
    {"young_ii", {0.0, 0.0, 0.0, k6, k6, k6, k6, k6, k6, 0.0, 0.0}, {}},
};

/// Whether a value is one of the enumerators.
bool is_temperament(Temperament temperament) noexcept {
  return static_cast<int>(temperament) < kTemperaments;
}

// -- The stretch: which pairs of partials count -------------------------------------------------------------

constexpr int kPairs = PartialTable::kPartials / 2;  // 2:1, 4:2, 6:3, 8:4, 10:5

// The rule's four numbers (the overview: chosen).
constexpr double kHeardHz = 600.0;          // where the ear takes a pitch from
constexpr double kHeardOctaves = 0.8;       // ... and how wide around it: the bell's standard deviation
constexpr double kStrikePlace = 1.0 / 8.0;  // where a hammer strikes, as a share of the string
constexpr double kSmoothness = 30.0;        // what a bend of the curve costs, against a pair that misses

/// Whether both strings of the octave on key i have the partials of the pair 2 m : m.
bool has_pair(const PartialTable& strings, int i, int m) noexcept {
  return strings.partials[i] >= 2 * m && strings.partials[i + 12] >= m;
}

/// How strongly a hammer drives partial n: not at all where the partial has a node under it.
double driven(int n) noexcept { return std::fabs(std::sin(n * std::numbers::pi * kStrikePlace)); }

/// How well the pair 2 m : m of the octave on key i is heard (the overview's w, not yet normalized).
double heard(int i, int m) noexcept {
  const double hz = 2.0 * m * equal_hz(kMidiA0 + i);  // where the two partials meet, near enough
  const double off = std::log2(hz / kHeardHz) / kHeardOctaves;
  return driven(2 * m) * driven(m) / m * std::exp(-0.5 * off * off);
}

/// The weights of an octave's five pairs. They add up to 1, or all are 0 when the strings have none of the
/// pairs.
struct PairWeights {
  double of[kPairs] = {};  ///< the pair 2 m : m in [m - 1]
};

/// The overview's w for the octave on key i, or the one pair that the rule names there.
PairWeights weigh_pairs(const PartialTable& strings, const StretchRule& rule, int i) noexcept {
  PairWeights weights;
  // 1. One pair alone, or the highest one below it that both strings have.
  if (rule.pair[i] > 0) {
    int m = rule.pair[i];
    while (m > 0 && !has_pair(strings, i, m)) --m;
    if (m > 0) weights.of[m - 1] = 1.0;
    return weights;
  }
  // 2. All that are there, as well as they are heard.
  double sum = 0.0;
  for (int m = 1; m <= kPairs; ++m) {
    if (!has_pair(strings, i, m)) continue;
    weights.of[m - 1] = heard(i, m);
    sum += weights.of[m - 1];
  }
  if (sum > 0.0)
    for (double& weight : weights.of) weight /= sum;
  return weights;
}

// -- The stretch: its equations -----------------------------------------------------------------------------

/// The equations of the minimum, A S = b. A is symmetric, and no key meets another more than an octave away,
/// so only the diagonal and the twelve places left of it are kept: A(i, i - back) in [i][back].
struct Equations {
  static constexpr int kKeys = StretchCurve::kKeys;  ///< the unknowns
  static constexpr int kReach = 12;                  ///< how far left of the diagonal A has numbers
  double a[kKeys][kReach + 1] = {};                  ///< A, and in solve() L in its place
  double b[kKeys] = {};                              ///< the right-hand side, and in solve() S in its place

  /// Add weight (S(high) - S(low) - wanted)^2 to the sum that is to be least; high > low.
  void add_pair(int low, int high, double weight, double wanted) noexcept {
    a[low][0] += weight;
    a[high][0] += weight;
    a[high][high - low] -= weight;
    b[high] += weight * wanted;
    b[low] -= weight * wanted;
  }

  /// Add weight (S(i - 1) - 2 S(i) + S(i + 1))^2.
  void add_bend(int i, double weight) noexcept {
    constexpr double kTerm[3] = {1.0, -2.0, 1.0};
    for (int row = 0; row < 3; ++row)
      for (int column = 0; column <= row; ++column)
        a[i - 1 + row][row - column] += weight * kTerm[row] * kTerm[column];
  }

  /// Hold S(i) at 0: its equation becomes S(i) = 0, and it falls out of all others.
  void hold(int i) noexcept {
    for (int back = 1; back <= kReach; ++back) {
      if (i - back >= 0) a[i][back] = 0.0;
      if (i + back < kKeys) a[i + back][back] = 0.0;
    }
    a[i][0] = 1.0;
    b[i] = 0.0;
  }

  /// Solve in place; b becomes S. By Cholesky, A = L L^T, L with the shape of A's kept half. False when A is
  /// not positive definite.
  [[nodiscard]] bool solve() noexcept {
    // 1. L, row by row, over A.
    for (int i = 0; i < kKeys; ++i) {
      for (int back = std::min(i, kReach); back >= 0; --back) {
        const int j = i - back;
        double left = a[i][back];
        for (int k = std::max(0, i - kReach); k < j; ++k) left -= a[i][i - k] * a[j][j - k];
        if (back > 0) {
          a[i][back] = left / a[j][0];
        } else {
          if (!(left > 0.0)) return false;
          a[i][0] = std::sqrt(left);
        }
      }
    }
    // 2. L y = b, downwards; 3. L^T S = y, upwards.
    for (int i = 0; i < kKeys; ++i) {
      for (int back = 1; back <= std::min(i, kReach); ++back) b[i] -= a[i][back] * b[i - back];
      b[i] /= a[i][0];
    }
    for (int i = kKeys - 1; i >= 0; --i) {
      for (int ahead = 1; ahead <= std::min(kKeys - 1 - i, kReach); ++ahead)
        b[i] -= a[i + ahead][ahead] * b[i + ahead];
      b[i] /= a[i][0];
    }
    return true;
  }
};

/// Whether the stretch can be computed from these strings by this rule at all.
bool usable(const PartialTable& strings, const StretchRule& rule) noexcept {
  for (int i = 0; i < PartialTable::kKeys; ++i) {
    if (strings.partials[i] < 0 || strings.partials[i] > PartialTable::kPartials) return false;
    for (int n = 0; n < strings.partials[i]; ++n)
      if (!std::isfinite(strings.cents[i][n])) return false;
  }
  return std::all_of(std::begin(rule.pair), std::end(rule.pair),
                     [](std::uint8_t pair) { return pair <= StretchRule::kLargestPair; });
}

}  // namespace

// ===========================================================================================================
// Temperaments
// ===========================================================================================================

/// From the recipes, so that a name stands in one place.
const char* to_string(Temperament temperament) noexcept {
  return is_temperament(temperament) ? kRecipes[static_cast<int>(temperament)].name : "unknown";
}

/// Up eleven fifths from Eb, as the recipe narrows them, and back into one octave. In equal temperament a
/// fifth comes to 700 to the last bit (what the two constants are off by lies far below that), so every step
/// is 100 exactly, and the pitches have midi_note_hz's bits: test_tuning.cpp's "A4 stays on the reference".
void temperament_cents(Temperament temperament, double (&cents)[12]) noexcept {
  if (!is_temperament(temperament)) return;
  const Recipe& recipe = kRecipes[static_cast<int>(temperament)];
  // 1. Up the fifths, from Eb (note 3) on: each note is 7 semitones above the last.
  double above_eb[12] = {};
  int note = 3;
  double height = 0.0;
  for (int fifth = 0; fifth < kFifths; ++fifth) {
    height +=
        kPureFifth - recipe.pythagorean[fifth] * kPythagoreanComma - recipe.syntonic[fifth] * kSyntonicComma;
    note = (note + 7) % 12;
    above_eb[note] = height;
  }
  // 2. From C, within one octave.
  for (int n = 0; n < 12; ++n) {
    const double above_c = std::fmod(above_eb[n] - above_eb[0], kOctave);
    cents[n] = above_c < 0.0 ? above_c + kOctave : above_c;
  }
}

/// The frequency's bounds are written so that a NaN fails them.
const char* invalid_field(const ReferenceTuning& tuning) noexcept {
  if (!is_temperament(tuning.temperament)) return "temperament";
  if (tuning.tonic < 0 || tuning.tonic > 11) return "tonic";
  if (!(tuning.a4_hz >= ReferenceTuning::kLowestA4Hz && tuning.a4_hz <= ReferenceTuning::kHighestA4Hz))
    return "a4_hz";
  return nullptr;
}

// ===========================================================================================================
// The pitch of each key
// ===========================================================================================================

/// Every key from A4, and not from the tonic: so A4 gets 2^0 = 1 times the reference, which no rounding
/// moves.
Status key_pitches(const ReferenceTuning& tuning, KeyPitches& pitches) noexcept {
  if (invalid_field(tuning) != nullptr) return Status::invalid_argument;
  double note_cents[12];
  temperament_cents(tuning.temperament, note_cents);
  // How far a key lies above the last tonic below key 0: at or above 0, so that / and % serve.
  const auto cents_of = [&](int key) noexcept {
    const int semitones = key - tuning.tonic + 12;
    const int octaves = semitones / 12;
    return kOctave * octaves + note_cents[semitones % 12];
  };
  const double reference = cents_of(kMidiA4);
  for (int key = 0; key < KeyPitches::kKeys; ++key)
    pitches.hz[key] = tuning.a4_hz * ratio_of(cents_of(key) - reference);
  pitches.fixed_hz = tuning.a4_hz;
  return Status::ok;
}

/// f(k) = f_r 2^((c(d(k)) - c(d(r))) / 1200), the overview's formula, key by key.
Status key_pitches(const Scale& scale, const KeyMap& map, KeyPitches& pitches) noexcept {
  if (invalid_field(scale) != nullptr || invalid_field(map) != nullptr) return Status::invalid_argument;
  std::int64_t degree = 0;
  (void)map.degree_of(map.reference_key, scale.steps, degree);  // it plays: the map is valid
  const double reference = scale.degree_cents(degree);
  for (int key = 0; key < KeyPitches::kKeys; ++key) {
    double hz = kNoPitch;
    if (key < map.first || key > map.last) {
      hz = equal_hz(key);
    } else if (map.degree_of(key, scale.steps, degree)) {
      hz = map.reference_hz * ratio_of(scale.degree_cents(degree) - reference);
    }
    pitches.hz[key] = std::isfinite(hz) && hz > 0.0 ? hz : kNoPitch;
  }
  pitches.fixed_hz = kStandardHz;
  return Status::ok;
}

// ===========================================================================================================
// The stretch
// ===========================================================================================================

/// The segment to the left is held within the table, but the place on it is not: so both ends go on straight.
double StretchCurve::at(double hz) const noexcept {
  if (!(std::isfinite(hz) && hz > 0.0)) return kNoPitch;
  const double place = kA4 + 12.0 * std::log2(hz / kStandardHz);  // in keys, from A0 on
  const double left = std::clamp(std::floor(place), 0.0, static_cast<double>(kKeys - 2));
  const int i = static_cast<int>(left);
  return cents[i] + (place - left) * (cents[i + 1] - cents[i]);
}

/// The minimum of the overview's sum. Where its derivative by every S(k) is 0 stand 88 linear equations; they
/// are gathered term by term and solved.
Status solve_stretch(const PartialTable& strings, const StretchRule& rule, StretchCurve& curve) noexcept {
  if (!usable(strings, rule)) return Status::invalid_argument;
  Equations equations;
  // 1. The pairs: the upper key is to be moved up against the lower one by how much sharper the lower
  // string's partial is.
  bool any = false;
  for (int i = 0; i < StretchRule::kOctaves; ++i) {
    const PairWeights weights = weigh_pairs(strings, rule, i);
    for (int m = 1; m <= kPairs; ++m) {
      const double weight = weights.of[m - 1];
      if (!(weight > 0.0)) continue;
      equations.add_pair(i, i + 12, weight, strings.cents[i][2 * m - 1] - strings.cents[i + 12][m - 1]);
      any = true;
    }
  }
  // A curve that rises evenly has no bend, so without a single pair any slope would do.
  if (!any) return Status::invalid_argument;
  // 2. The bends, and A4 where it is.
  for (int i = 1; i < StretchCurve::kKeys - 1; ++i) equations.add_bend(i, kSmoothness);
  equations.hold(StretchCurve::kA4);
  if (!equations.solve()) return Status::invalid_argument;

  std::copy(std::begin(equations.b), std::end(equations.b), std::begin(curve.cents));
  return Status::ok;
}

/// With an amount of 0 the ratio is 2^0 = 1, and the pitch keeps its bits.
double stretched_hz(const KeyPitches& pitches, int key, const StretchCurve& curve, double amount) noexcept {
  const double hz = pitches.hz[key];
  return hz * ratio_of(amount * (curve.at(hz) - curve.at(pitches.fixed_hz)));
}

// ===========================================================================================================
// How far the strings have to go
// ===========================================================================================================

/// Each key's pitch against two things: its own string's, and the range of all strings there are.
StringDemand string_demand(const KeyPitches& pitches) noexcept {
  StringDemand demand;
  for (int key = kMidiA0; key <= kMidiC8; ++key) {
    const double hz = pitches.hz[key];
    if (std::isnan(hz)) continue;
    const double off = cents_between(hz, equal_hz(key));
    if (demand.farthest_key < 0 || std::fabs(off) > std::fabs(demand.farthest_cents)) {
      demand.farthest_key = key;
      demand.farthest_cents = off;
    }
    if (cents_between(hz, equal_hz(kMidiA0)) < -kStringReachCents ||
        cents_between(hz, equal_hz(kMidiC8)) > kStringReachCents)
      demand.beyond.set(key);
  }
  return demand;
}

}  // namespace bdsm
