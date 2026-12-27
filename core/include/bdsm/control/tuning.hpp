#pragma once
// -- Control / Tuning: the pitch of every key, and how far a piano's octaves are stretched ------------------
// OBJECT:    the way from a tuning (a reference pitch and a temperament, or a scale and its map) to what it
//            means for a keyboard: KeyPitches, a frequency for each key or none; the stretch, StretchCurve,
//            by which a piano's octaves are wider than 2:1, computed from how sharp its strings' partials
//            are; and how far a tuning asks the strings to go from the pitches that they were made for
//            (StringDemand).
// INVARIANT: every pitch is finite and above 0, or NaN for a key that has none; a temperament leaves A4 on
//            the reference to the last bit, whatever its key; equal temperament is midi_note_hz bit for bit;
//            the stretch is the one minimum of the overview's sum, 0 at A4, and with an amount of 0 every
//            pitch stays bit for bit; what is refused leaves the result as it was; nothing allocates.
// ENFORCED:  test: test_tuning.cpp (temperaments against published tables, maps against the frequencies that
//            another implementation expects, the stretch against its own condition for a minimum and against
//            cases that can be solved by hand); test_tuning.py (random scales and maps, and the stretch of
//            the default strings, each computed a second time in Python).
// SEE:       ADR-0013 3 (the steps from a source to a tension), 5 and A.5 (the stretch), 7 (how far a string
//            goes); scale_files.hpp (Scale and KeyMap, and the texts they come from); string_modes.hpp
//            (string_tension_for_partial: from a pitch to a tension; string_partial_cents: how sharp a
//            partial is).
//
// Pitches are compared in cents, 1200 to the octave: a ratio r of two frequencies is 1200 log2(r) cents.
//
// 1. Temperaments. The purest interval after the octave is the fifth, 3:2. Twelve of them in a row should
// come back to the note they began with, seven octaves up, but they overshoot it by (3/2)^12 / 2^7, the
// Pythagorean comma of 23.46 cents. And four of them should make a pure third, 5:4, two octaves up; they
// overshoot that by 81/80, the syntonic comma of 21.51 cents. So a keyboard with twelve notes cannot have all
// its fifths and thirds pure. A temperament is a decision which fifths are made narrower, and by how much:
//
//   equal                    all twelve by 1/12 of the Pythagorean comma: every key sounds alike
//   Pythagorean              none of eleven; the twelfth, G#-Eb, has to bear the whole comma
//   quarter-comma meantone   eleven by 1/4 of the syntonic comma: pure thirds; the twelfth is 36 cents wide
//   Werckmeister III         C-G, G-D, D-A and B-F# by 1/4 of the Pythagorean comma
//   Kirnberger II            D-A and A-E by 1/2 of the syntonic comma, F#-C# by what is then left over
//   Kirnberger III           C-G, G-D, D-A and A-E by 1/4 of the syntonic comma, F#-C# by what is left over
//   Vallotti                 F-C, C-G, G-D, D-A, A-E and E-B by 1/6 of the Pythagorean comma
//   Young II                 C-G, G-D, D-A, A-E, E-B and B-F# by 1/6 of the Pythagorean comma
//
// What is left over in Kirnberger's two is the difference of the two commas, the schisma of 1.95 cents. The
// notes are found by going up the fifths Eb-Bb-F-C-G-D-A-E-B-F#-C#-G#, each 701.955 cents less what it is
// narrowed by, and taking octaves off. The names above are for a temperament on C; on another tonic
// everything moves with it, but A4 stays on the reference, as a tuner's fork gives it.
//
// 2. A scale and its map. The map says which degree d(k) a key k plays, the scale how high c(d) it lies, and
// the reference key r has its frequency f_r:
//
//   f(k) = f_r 2^((c(d(k)) - c(d(r))) / 1200)
//
// A key that the map leaves out has no pitch and does not play. A key outside the map's first and last is not
// tuned by it and keeps equal temperament at A4 = 440 Hz.
//
// 3. The stretch. A string is stiff, so its partials are sharp: partial n lies P_n = 1200 log2(f_n / (n f_1))
// cents above n times the first, and more the higher it is and the shorter the string. Tune an octave to 2:1,
// and the partials that ought to meet do not: partial 2 m of the lower string is sharper than partial m of
// the upper one, and they beat. A tuner widens the octave until the beats that can be heard are slow. In the
// middle and the treble these are partial 2 of the lower string with partial 1 of the upper (a 2:1 octave) or
// 4:2; in the bass 6:3, 8:4 or 10:5. Over the keyboard it adds up: the bass ends low, the treble high.
//
// So the curve S(k), in cents, by which key k is moved, is to make five pairs of partials meet in every
// octave, as well as they can be made to at once, and to run smoothly. It is the minimum of
//
//   sum_k sum_m w_km [ S(k+12) + P_m(k+12) - S(k) - P_2m(k) ]^2 + 30 sum_k [ S(k+1) - 2 S(k) + S(k-1) ]^2
//
// over all curves with S(A4) = 0, m = 1 to 5. The weights say how well a pair is heard:
//
//   w_km ~ (1 / m) |sin(2 m pi / 8) sin(m pi / 8)| exp(-1/2 (log2(2 m f_k / 600 Hz) / 0.8)^2)
//
// The upper partials are weaker (1 / m); a hammer that strikes at an eighth of the string cannot drive a
// partial that has a node there (the sines); and the ear takes a pitch mostly from what lies near 600 Hz,
// wherever the first partial is (the bell, 0.8 octaves wide). The weights of one octave add up to 1. Nobody
// told this rule which pairs a tuner listens to. It finds them by itself: around 10:5 at the bottom, 6:3 and
// 4:2 in the tenor, 2:1 from the middle up.
//
// The four numbers in it, 600 Hz, 0.8 octaves, one eighth and 30, are chosen (ADR-0013 5: moving them within
// reason moves the curve by up to 7 cents in the bass and 13 at the very top). That is why there is a knob
// for the amount, and a second way: choose one pair, say 4:2, and the curve makes that one meet
// (StretchRule).
//
// S is computed for the keys as they are strung, but it is a curve over pitch: StretchCurve::at reads it at
// any frequency, so it serves a scale of 19 steps too. Between two keys it is a straight line, and beyond A0
// and C8 it goes on as it went at last. For a pitch F it adds amount (S(F) - S(F_0)) cents, with F_0 the
// pitch that stays: the A4 of a temperament, 440 Hz of a map.
//
// Why a least-squares problem of 88 unknowns needs so little. Key k meets only its neighbours and the key an
// octave away, so the matrix is empty beyond 12 places from its diagonal, and so is its Cholesky factor. The
// solution takes 88 x 13 numbers and some ten thousand multiplications.
//
// All of this is plan-time work, for the thread that sets a tuning up. Not here: the texts of scales
// (scale_files.hpp); the pull of the bridge on a key's partials, and offsets for single strings, the next
// steps of ADR-0013; how a pitch becomes a tension (string_modes.hpp).

#include <cmath>
#include <cstdint>
#include <limits>

#include "bdsm/config.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/control/scale_files.hpp"

namespace bdsm {

// ===========================================================================================================
// Temperaments
// ===========================================================================================================

/// How the comma is spread over the twelve fifths (the overview says it fifth by fifth).
enum class Temperament : std::uint8_t {
  equal,                   ///< every semitone 100 cents
  pythagorean,             ///< pure fifths, all but one
  quarter_comma_meantone,  ///< pure thirds, eight of twelve
  werckmeister_iii,        ///< four narrow fifths; every key can be played
  kirnberger_ii,           ///< two narrow fifths; the third C-E is pure
  kirnberger_iii,          ///< four narrow fifths; the third C-E is pure
  vallotti,                ///< six slightly narrow ones, so that the common keys are purer than the far ones
  young_ii,                ///< Vallotti's, one fifth further on
};
/// How many temperaments there are.
inline constexpr int kTemperaments = 8;

/// A temperament's name, as its enumerator has it. "unknown" for a value that is none.
[[nodiscard]] const char* to_string(Temperament temperament) noexcept;

/// The twelve notes C, C#, D, Eb, E, F, F#, G, G#, A, Bb, B of a temperament on C, in cents above C: from 0
/// to below 1200, rising. Nothing is written for a value that is none.
void temperament_cents(Temperament temperament, double (&cents)[12]) noexcept;

/// A reference pitch and a temperament: what a tuner is asked for.
struct ReferenceTuning {
  static constexpr double kLowestA4Hz = 380.0;   ///< the lowest reference [Hz], ADR-0013's range
  static constexpr double kHighestA4Hz = 480.0;  ///< ... and the highest

  Temperament temperament = Temperament::equal;
  int tonic = 0;         ///< the key that the temperament is on: 0 for C, 1 for C# ... 11 for B
  double a4_hz = 440.0;  ///< A4's frequency, kLowestA4Hz to kHighestA4Hz
};

/// The first field that is out of its range, or null.
[[nodiscard]] const char* invalid_field(const ReferenceTuning& tuning) noexcept;

// ===========================================================================================================
// The pitch of each key
// ===========================================================================================================

/// What a tuning means for a keyboard. A plain value, made without a pitch on any key; key_pitches fills it
/// from any source.
struct KeyPitches {
  static constexpr int kKeys = KeyMap::kKeys;  ///< all of MIDI's keys, 69 is A4

  double hz[kKeys];  ///< each key's pitch before any stretch; NaN: it has none and does not play
  /// The pitch that the stretch leaves where it is [Hz]: the A4 of a temperament, 440 for a map.
  double fixed_hz = 440.0;

  /// A keyboard on which no key has a pitch yet.
  KeyPitches() noexcept {
    for (double& pitch : hz) pitch = std::numeric_limits<double>::quiet_NaN();
  }
};

/// The pitches of a reference and a temperament. invalid_argument for a tuning that has an invalid_field;
/// `pitches` is then as it was.
[[nodiscard]] Status key_pitches(const ReferenceTuning& tuning, KeyPitches& pitches) noexcept;

/// The pitches of a scale that lies on the keys as a map says (KeyMap{} for a scale without a map). A pitch
/// too high or too low for a double is none. invalid_argument for a scale or a map that has an
/// invalid_field; `pitches` is then as it was.
[[nodiscard]] Status key_pitches(const Scale& scale, const KeyMap& map, KeyPitches& pitches) noexcept;

// ===========================================================================================================
// The stretch
// ===========================================================================================================

/// How sharp the partials of a piano's strings are: what the stretch is computed from. 7 KB.
struct PartialTable {
  static constexpr int kKeys = 88;      ///< A0 to C8
  static constexpr int kPartials = 10;  ///< the overview's pairs reach up to partial 10
  double cents[kKeys][kPartials] = {};  ///< P_n of key i's string in [i][n - 1]; [i][0] is 0
  int partials[kKeys] = {};  ///< how many partials that string has, 0 to kPartials; the rest is not read
};

/// Which partials are to meet in the octaves.
struct StretchRule {
  static constexpr int kOctaves = PartialTable::kKeys - 12;  ///< octave i begins at key i, A0 the first
  static constexpr int kLargestPair = 4;                     ///< 8:4, the highest pair to be chosen alone

  /// 0: all five pairs, each as well as it is heard (the overview's weights). m from 1 to kLargestPair: that
  /// one alone, partial 2 m of the lower string with partial m of the upper: 2:1, 4:2, 6:3 or 8:4. Where a
  /// string has no such partial, the next lower pair stands in for it.
  std::uint8_t pair[kOctaves] = {};
};

/// By how many cents a piano is tuned higher than its scale, as a curve over pitch.
struct StretchCurve {
  static constexpr int kKeys = PartialTable::kKeys;  ///< one point for each key
  static constexpr int kA4 = 69 - 21;                ///< A4 among them, the point that is 0

  double cents[kKeys] = {};  ///< S at the pitches of equal temperament with A4 at 440 Hz, A0 to C8

  /// S at a pitch above 0 [cent]: on the straight line between the points around it, beyond the ends on the
  /// last one.
  [[nodiscard]] double at(double hz) const noexcept;
};

/// The curve that makes the partials meet as well as they can (the overview, 3). invalid_argument for a
/// partial that is not finite, a number of partials outside 0 to 10 or a pair beyond kLargestPair, and when
/// no octave has a pair at all, so that nothing would say how far to stretch; `curve` is then as it was.
[[nodiscard]] Status solve_stretch(const PartialTable& strings, const StretchRule& rule,
                                   StretchCurve& curve) noexcept;

/// A key's pitch with the stretch put on it [Hz]: F 2^(amount (S(F) - S(F_0)) / 1200). `amount` is the knob,
/// 0 for none, 1 for the curve as it is, 2 for twice as much. NaN for a key that has no pitch.
[[nodiscard]] double stretched_hz(const KeyPitches& pitches, int key, const StretchCurve& curve,
                                  double amount) noexcept;

// ===========================================================================================================
// How far the strings have to go
// ===========================================================================================================

/// How far a key's pitch may lie from the pitch that its string was made for [cent]. Up to here the strings
/// stay and only their tension changes; beyond it every key wants the string that belongs to its pitch, as a
/// maker would build the piano (ADR-0013 7, chosen: a reference of 380 Hz or a historical temperament stays
/// within it, a scale of 19 steps to the octave does not).
inline constexpr double kStringReachCents = 300.0;

/// From this share of its wire's strength on (string_strength_share, string_modes.hpp) a string is worth a
/// warning. Nothing is forbidden: the engine's wire does not break (ADR-0013 7, chosen).
inline constexpr double kStrengthWarning = 0.8;

/// What a tuning asks of a piano whose strings were made for equal temperament with A4 at 440 Hz.
struct StringDemand {
  int farthest_key = -1;        ///< the key whose pitch lies farthest from its string's; -1 if none has one
  double farthest_cents = 0.0;  ///< by how much, above 0 for a pitch above the string's
  /// Keys beyond the strings there are: their pitch lies more than kStringReachCents below A0's or above
  /// C8's. If the strings follow the pitch, these stay silent.
  Bits128 beyond;

  /// Whether the piano can keep its strings.
  [[nodiscard]] bool strings_stay() const noexcept { return std::fabs(farthest_cents) <= kStringReachCents; }
};

/// What `pitches` ask of the keys from A0 to C8. The stretch does not count: the strings themselves ask for
/// it. An offset that a player gives a key does, and must be in `pitches` already.
[[nodiscard]] StringDemand string_demand(const KeyPitches& pitches) noexcept;

}  // namespace bdsm
