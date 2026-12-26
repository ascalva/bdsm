#pragma once
// -- Control / Scale files: a scale, the keys it lies on, and Scala's two texts for them --------------------
// OBJECT:    Scale, the pitches of a scale's steps in cents; KeyMap, which key of a keyboard plays which of
//            them, and which key sounds at which frequency; read_scl and read_kbm, which make the two from
//            the texts (.scl and .kbm) that the program Scala writes and most software for tunings exchanges.
// INVARIANT: a text is read whole, and what came of it is valid (invalid_field finds nothing), or it is
//            refused with a reason and the number of a line, and then the scale or the map is as it was. No
//            text, however damaged, makes a reader look past its end, allocate, or work longer than in
//            proportion to its length. A number of up to 15 digits, the last of them within 22 places of the
//            point, becomes the double nearest to it, in whatever language the computer is set.
// ENFORCED:  test: test_scale_files.cpp's "a scale's text", "a map's text", "a damaged text is refused, names
//            its line, and what was there stays", "a number becomes the double nearest to it" and "texts
//            damaged at random are read whole or refused whole" (in CI under the address and
//            undefined-behaviour sanitizers too, and every night with a thousand times as many);
//            test_tuning.py (the same texts through a second reader, in Python).
// SEE:       tuning.hpp (what a scale and a map make of the keys: their pitches in hertz); ADR-0013 3 (the
//            sources of a tuning) and its section 14 (where the formats are described).
//
// A scale is a row of pitches that repeats. Each step is given by how far it lies above the first note, in
// cents. 1200 cents make an octave, the doubled frequency, so c cents are the ratio 2^(c / 1200), and a
// semitone on an equal-tempered piano is 100. The last step is the period: there the row begins again. Mostly
// it is the octave, but it need not be. The Bohlen-Pierce scale repeats at the threefold frequency.
//
// Let the steps be c_1 .. c_N, and c_0 = 0 the first note. Then every whole number d is a degree of the
// scale: with d = q N + r and 0 <= r < N it lies
//
//   c(d) = q c_N + c_r
//
// cents above the first note. Degree N is one period up, degree -1 the last step below the first note.
//
// The text of a scale (.scl), line by line. A line that begins with "!" is a comment and does not count.
//
//   ! quarter_comma.scl
//   Meantone, the thirds pure        what it is, in one line, which may be empty
//    12                              how many steps follow
//    76.04900                        a step: with a point in it, a number of cents
//    193.15686
//    310.26471
//    5/4                             without one a ratio of frequencies, or a whole number: 2 is 2/1
//    ...
//    2/1                             the last step, the period
//
// The first note is not written. Whatever stands behind a value on its line does not count either, and it
// need not keep a distance: 700.0cents and 3/2(fifth) are steps. But 701,955 is none, nor 3:2, nor 701.9x5:
// read only as far as the number goes, they would be steps that nobody meant.
//
// The text of a map (.kbm). A scale says nothing about keys: 19 steps to the octave do not fit twelve keys,
// and a scale of five leaves keys over. The map gives each key its degree, by a pattern that repeats:
//
//   12       the size M of the pattern: after so many keys it begins again
//   0        the first key that is tuned, by its MIDI number
//   127      ... and the last. A key outside keeps equal temperament with A4 at 440 Hz
//   60       the middle key: there the pattern begins
//   69       the reference key
//   440.0    ... and its frequency [Hz]
//   12       the formal octave O: how many degrees higher the pattern lies when it comes again
//   0        now the pattern, M lines: the degree that each of its keys plays
//   1
//   x        an x for a key that plays nothing; at the end such lines may be left out
//   ...
//
// Key k lies k - middle = q M + r keys from the middle, 0 <= r < M, and plays the degree entry[r] + q O. If O
// is 0, the scale's own N stands in for it. A pattern of size 0 is none: every key plays the next degree, and
// key k the degree k - middle. That is also what a scale without a map gets, its first note on middle C.
//
// Why a damaged text is refused and not mended. A scale with one line missing is another scale. It would
// play, and nobody could tell which key is wrong. So the reader stops at the first fault, says what it is and
// in which line, and the tuning that was there stays.
//
// Why there are limits. The text comes from outside. Everything it says is held against a bound, so that no
// sum behind it can overflow: 2048 steps, 256 entries, a hundred octaves to either side, a million degrees, a
// megabyte of text. All five are chosen, far above what a keyboard can use.
//
// Why the numbers are read here, digit by digit. The C library's strtod follows the computer's language:
// where decimals stand behind a comma it stops at the point of 701.955 and gives 701, and a plug-in may not
// change the language of the program that it runs in. C++'s std::from_chars does not follow it, but Apple's
// library has it for doubles only from macOS 26 on, and this code runs from macOS 11 on.
//
// All of this is plan-time work: a text is read when it is loaded, never on the audio thread. Not here: the
// file itself, which tools and plug-ins open (the core sees its text only); the frequencies of the keys, and
// scales that need no file (tuning.hpp).

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

namespace bdsm {

// ===========================================================================================================
// A scale, and the keys it lies on
// ===========================================================================================================

/// The steps of a scale. A plain value of 16 KB. The default is equal temperament, twelve steps of 100 cents.
struct Scale {
  static constexpr int kMaxSteps = 2048;  ///< the most steps, chosen: a step at every cent needs 1200
  /// The farthest that a step may lie from the first note, to either side [cent]: 100 octaves. Chosen.
  static constexpr double kMaxCents = 120000.0;

  int steps = 12;  ///< N, from 1 to kMaxSteps
  /// c_1 .. c_N in [0] .. [N - 1], in cents above the first note, in any order; the last, the period, is
  /// above 0. What stands behind the last one means nothing.
  double cents[kMaxSteps] = {100.0, 200.0, 300.0, 400.0,  500.0,  600.0,
                             700.0, 800.0, 900.0, 1000.0, 1100.0, 1200.0};

  /// How far a degree lies above the first note [cent]: c(d) = q c_N + c_r with d = q N + r. Every whole
  /// number is a degree, below 0 too.
  [[nodiscard]] double degree_cents(std::int64_t degree) const noexcept;
};

/// Which degree of a scale each key of a keyboard plays, and which key has which frequency. A plain value of
/// 1 KB. The default is what a scale without a map gets: every key plays the next degree, and degree 0 lies
/// on middle C at 261.63 Hz.
struct KeyMap {
  static constexpr int kKeys = 128;             ///< the keys by their MIDI numbers: 60 is middle C, 69 A4
  static constexpr int kMaxSize = 256;          ///< the most entries, chosen: twice the keys there are
  static constexpr int kMaxDegree = 1'000'000;  ///< the farthest degree in an entry, to either side; chosen
  /// The entry of a key that plays nothing: a number that no degree is.
  static constexpr int kSilent = std::numeric_limits<int>::min();

  int size = 0;            ///< M, the length of the pattern, 0 to kMaxSize; 0: none, key by key
  int first = 0;           ///< the first key that is tuned
  int last = kKeys - 1;    ///< ... and the last, not below it
  int middle = 60;         ///< the key on which the pattern begins
  int reference_key = 60;  ///< the key whose frequency is given; the pattern must let it play
  double reference_hz = 261.6255653005986;  ///< ... that frequency; the default is 440 / 2^(9/12)
  int octave_degrees = 0;    ///< O, how many degrees higher the pattern comes again; 0: the scale's N
  int entry[kMaxSize] = {};  ///< the pattern: a degree within +-kMaxDegree, or kSilent; read up to `size`

  /// The degree that a key plays in a scale of `steps` steps. False for a key that plays nothing; `degree` is
  /// then as it was. Whether the key lies between first and last is not looked at.
  [[nodiscard]] bool degree_of(int key, int steps, std::int64_t& degree) const noexcept;
};

/// What is wrong with a scale: the name of the first field that is out of its range, null when none is. The
/// readers' scales have no such field; one that is made by hand may.
[[nodiscard]] const char* invalid_field(const Scale& scale) noexcept;

/// The same for a map. "entry" is also the name of a pattern that gives the reference key nothing to play.
[[nodiscard]] const char* invalid_field(const KeyMap& map) noexcept;

// ===========================================================================================================
// The two texts
// ===========================================================================================================

/// The longest text that is read [byte]. A scale of 2048 steps with a long remark on each fits.
inline constexpr std::size_t kMaxScaleText = 1'000'000;

/// Why a text was refused, or that it was not.
struct TextFault {
  const char* what = nullptr;  ///< the reason in plain words, to be shown to the player; null: none
  int line = 0;  ///< the line that it was found in, from 1 on and with the comments counted; 0 without a line

  /// Whether there is a fault.
  [[nodiscard]] explicit operator bool() const noexcept { return what != nullptr; }
};

/// Read the text of a .scl file. A text that ends too early has its fault in its last line. When one is
/// returned, `scale` is as it was. Plan time; linear in the length of the text.
///
/// Refused are: no line for the description or the number of steps; fewer than one step or more than
/// Scale::kMaxSteps; fewer lines than steps; a step that is neither a number with a point nor a ratio of
/// whole numbers above zero, or that lies beyond Scale::kMaxCents; a last step, the period, that is not above
/// the first note; a text longer than kMaxScaleText. (The format allows a scale of no steps. A keyboard
/// cannot repeat it.)
[[nodiscard]] TextFault read_scl(std::string_view text, Scale& scale) noexcept;

/// Read the text of a .kbm file. The same for a map: when a fault is returned, `map` is as it was.
///
/// Refused are: fewer than the seven values before the pattern, or one that is no number or lies outside the
/// range that KeyMap gives; a first key above the last; an entry that is neither a degree nor an x; an empty
/// line between two entries; a reference key that plays nothing; a text longer than kMaxScaleText.
[[nodiscard]] TextFault read_kbm(std::string_view text, KeyMap& map) noexcept;

}  // namespace bdsm
