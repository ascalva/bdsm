// -- Control / Scale files (implementation): reading Scala's two texts --------------------------------------
// OBJECT:    scale_files.hpp's functions: the degrees of a scale and of a map, what is wrong with one, and
//            the two readers with what they are made of: lines, words and numbers.
// INVARIANT: both readers fill a value of their own and hand it over only when the text has been read to its
//            end; every loop ends with the text, or after a count that was held against its bound first; the
//            only arithmetic on what a text says is in doubles and 64-bit integers, which its bounds cannot
//            overflow.
// ENFORCED:  test: test_scale_files.cpp's cases (scale_files.hpp names them); structural: the text is a
//            string_view that only ever gets shorter.
// SEE:       scale_files.hpp (the two formats, and why there are limits).
//
// From the outside in: a text is a row of lines (Lines leaves out the comments), a value is the first word of
// its line (without a remark that sticks to it), and it is a number of one of three kinds, whole, decimal or
// a ratio. A reader is then a list of what the lines must hold, in their order, and returns at the first one
// that does not.

#include "bdsm/control/scale_files.hpp"

#include <algorithm>
#include <cmath>

namespace bdsm {
namespace {

// -- Lines and words ----------------------------------------------------------------------------------------

/// A text, line by line, without its comments. It ends a line at LF, at CR LF, or at CR as old Macs do.
class Lines {
 public:
  /// The lines of `text`, which must live as long as this.
  explicit Lines(std::string_view text) noexcept : rest_(text) {
    // Some editors put this mark before a text in UTF-8. It would hide the "!" of a comment.
    constexpr std::string_view kUtf8Mark = "\xEF\xBB\xBF";
    if (rest_.starts_with(kUtf8Mark)) rest_.remove_prefix(kUtf8Mark.size());
  }

  /// The next line that is no comment, without its end. False when the text is over.
  bool next(std::string_view& line) noexcept {
    while (!rest_.empty()) {
      std::size_t length = 0;
      while (length < rest_.size() && rest_[length] != '\n' && rest_[length] != '\r') ++length;
      line = rest_;
      line.remove_suffix(rest_.size() - length);
      rest_.remove_prefix(length);
      if (rest_.starts_with("\r\n")) {
        rest_.remove_prefix(2);
      } else if (!rest_.empty()) {
        rest_.remove_prefix(1);
      }
      ++number_;
      if (!line.starts_with('!')) return true;
    }
    return false;
  }

  /// The number of the last line that was looked at, comments counted, from 1 on; 0 before the first.
  [[nodiscard]] int number() const noexcept { return number_; }

 private:
  std::string_view rest_;  // what has not been looked at yet
  int number_ = 0;         // the lines behind; kMaxScaleText keeps it far below an int's end
};

/// Whether a character parts words: a space or a tab.
bool is_blank(char c) noexcept { return c == ' ' || c == '\t'; }

/// A line without the blanks at its front.
std::string_view without_blanks(std::string_view line) noexcept {
  while (!line.empty() && is_blank(line.front())) line.remove_prefix(1);
  return line;
}

/// The first word of a line, where the value stands; empty when there are only blanks.
std::string_view first_word(std::string_view line) noexcept {
  line = without_blanks(line);
  std::size_t length = 0;
  while (length < line.size() && !is_blank(line[length])) ++length;
  line.remove_suffix(line.size() - length);
  return line;
}

/// The value on a line: its first word, without a remark that sticks to it, as in "700.0cents". What sticks
/// to a number is a remark when it begins with a mark that opens one, or holds neither a digit nor a sign.
/// Any other could be more of the number, as in "701,955" or "1.4e-14": then the word is given whole, and the
/// readers of numbers decide.
std::string_view value_on(std::string_view line) noexcept {
  const std::string_view word = first_word(line);
  std::string_view behind = word;
  behind.remove_prefix(std::min(word.find_first_not_of("0123456789+-./"), word.size()));
  if (behind.empty() || behind.size() == word.size()) return word;  // a number alone, or none
  const bool opened = std::string_view("!#;([{=").find(behind.front()) != std::string_view::npos;
  if (!opened && behind.find_first_of("0123456789+-") != std::string_view::npos) return word;
  std::string_view value = word;
  value.remove_suffix(behind.size());
  return value;
}

/// Whether nothing but blanks follows, up to the end of the text. (A copy looks ahead.)
bool only_blanks_follow(Lines lines) noexcept {
  std::string_view line;
  while (lines.next(line))
    if (!first_word(line).empty()) return false;
  return true;
}

/// Take a character off the front of a word if it stands there.
bool take(std::string_view& word, char c) noexcept {
  if (!word.starts_with(c)) return false;
  word.remove_prefix(1);
  return true;
}

// -- Numbers ------------------------------------------------------------------------------------------------

/// A number as it is written: `digits` times ten to the power of `exponent`.
struct Decimal {
  std::uint64_t digits = 0;  ///< the first 19 digits that count, as a whole number; more do not fit
  int exponent = 0;          ///< the power of ten; within the length of the text, or twice that
  bool any = false;          ///< whether there was a digit at all
};

/// Take all digits off the front of a word and put them behind those of `number`; `behind_point` when they
/// are decimals, each of which lowers the exponent by one.
void take_digits(std::string_view& word, Decimal& number, bool behind_point) noexcept {
  constexpr std::uint64_t kRoom = 1'000'000'000'000'000'000;  // 10^18: below it one more digit fits 64 bits
  while (!word.empty() && word.front() >= '0' && word.front() <= '9') {
    if (number.digits < kRoom) {
      number.digits = 10 * number.digits + static_cast<std::uint64_t>(word.front() - '0');
      if (behind_point) --number.exponent;
    } else if (!behind_point) {
      ++number.exponent;  // a digit that finds no room still makes the number ten times as large
    }
    number.any = true;
    word.remove_prefix(1);
  }
}

/// The number's value: 0 or infinity where a double ends.
///
/// Up to 10^22 a power of ten is a double without any rounding, and so are 15 digits. Then the one rounding,
/// that of the product or the quotient, makes the nearest double there is (Clinger 1990). Longer numbers and
/// larger powers are rounded two or three times and lie within some units of the last place.
double value_of(const Decimal& number) noexcept {
  constexpr int kExact = 22;
  constexpr double kPower[kExact + 1] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,
                                         1e8,  1e9,  1e10, 1e11, 1e12, 1e13, 1e14, 1e15,
                                         1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
  auto value = static_cast<double>(number.digits);
  if (number.digits == 0) return value;
  int left = number.exponent;
  while (left > 0 && std::isfinite(value)) {
    const int step = std::min(left, kExact);
    value *= kPower[step];
    left -= step;
  }
  while (left < 0 && value > 0.0) {
    const int step = std::min(-left, kExact);
    value /= kPower[step];
    left += step;
  }
  return value;
}

/// A word that is a whole number, with a sign or without. False when it is anything else.
bool read_whole(std::string_view word, double& value) noexcept {
  const bool negative = take(word, '-');
  if (!negative) take(word, '+');
  Decimal number;
  take_digits(word, number, false);
  if (!number.any || !word.empty()) return false;
  value = negative ? -value_of(number) : value_of(number);
  return true;
}

/// A word that is a whole number between two bounds. False when it is not.
bool read_int(std::string_view word, int least, int most, int& value) noexcept {
  double whole = 0.0;
  if (!read_whole(word, whole) || !(whole >= least && whole <= most)) return false;
  value = static_cast<int>(whole);
  return true;
}

/// A word that is a decimal number: digits with a point before, among or behind them, or with none, and then
/// a power of ten if there is one (programs print a step that is nearly 0 as 1.4e-14). False when it is
/// anything else.
bool read_decimal(std::string_view word, double& value) noexcept {
  const bool negative = take(word, '-');
  if (!negative) take(word, '+');
  Decimal number;
  take_digits(word, number, false);
  if (take(word, '.')) take_digits(word, number, true);
  if (!number.any) return false;
  if (take(word, 'e') || take(word, 'E')) {
    const bool down = take(word, '-');
    if (!down) take(word, '+');
    Decimal power;
    take_digits(word, power, false);
    if (!power.any) return false;
    // Behind a point a text has fewer decimals than this, so a greater power is as good as this one: the
    // value leaves the doubles either way.
    constexpr std::uint64_t kMostPlaces = 2 * kMaxScaleText;
    const int places = static_cast<int>(std::min(power.digits, kMostPlaces));
    number.exponent += down ? -places : places;
  }
  if (!word.empty()) return false;
  value = negative ? -value_of(number) : value_of(number);
  return true;
}

// -- A scale's steps ----------------------------------------------------------------------------------------

/// A ratio of two whole numbers above zero, "3/2", or one of them alone. What is wrong with it, or null.
const char* read_ratio(std::string_view word, double& ratio) noexcept {
  const std::size_t slash = std::min(word.find('/'), word.size());
  std::string_view above = word;
  above.remove_suffix(word.size() - slash);
  std::string_view below = word;
  below.remove_prefix(slash);
  double numerator = 0.0;
  double denominator = 1.0;
  const bool two = take(below, '/');
  if (!read_whole(above, numerator) || (two && !read_whole(below, denominator)))
    return "a step must be a number with a point (cents) or a ratio such as 3/2";
  if (!(numerator > 0.0 && denominator > 0.0)) return "a ratio must be above zero";
  ratio = numerator / denominator;
  return nullptr;
}

/// The step on a line, in cents: a value with a point in it is a number of cents, any other a ratio. What is
/// wrong with it, or null.
const char* read_step(std::string_view line, double& cents) noexcept {
  const std::string_view word = value_on(line);
  if (word.empty()) return "a step is missing: the line is empty";
  if (word.find('.') != std::string_view::npos) {
    if (!read_decimal(word, cents)) return "a step with a point in it must be a number of cents";
  } else {
    double ratio = 0.0;
    if (const char* fault = read_ratio(word, ratio)) return fault;
    // "3 / 2" would be read as 3, with a remark behind it, and be wrong by an octave.
    std::string_view behind = without_blanks(line);
    behind.remove_prefix(word.size());
    if (without_blanks(behind).starts_with('/')) return "a ratio must be written without blanks: 3/2";
    cents = 1200.0 * std::log2(ratio);
  }
  if (!(std::fabs(cents) <= Scale::kMaxCents)) return "a step lies more than 100 octaves from the first note";
  return nullptr;
}

// -- A map's head -------------------------------------------------------------------------------------------

/// One of the whole numbers before a map's pattern: where it goes, what it may be, and what to say otherwise.
struct HeadLine {
  int KeyMap::* field;  ///< where the value goes
  int least;            ///< the smallest that it may be
  int most;             ///< ... and the largest
  const char* fault;    ///< what is said of a line that has no such value
};

constexpr int kLastKey = KeyMap::kKeys - 1;  // the highest key that MIDI has

/// The first five values of a map, in their order. The frequency and the formal octave follow.
constexpr HeadLine kHead[] = {
    {&KeyMap::size, 0, KeyMap::kMaxSize, "a map's first value is the size of its pattern, 0 to 256"},
    {&KeyMap::first, 0, kLastKey, "a map's second value is the first key that is tuned, 0 to 127"},
    {&KeyMap::last, 0, kLastKey, "a map's third value is the last key that is tuned, 0 to 127"},
    {&KeyMap::middle, 0, kLastKey, "a map's fourth value is the middle key, 0 to 127"},
    {&KeyMap::reference_key, 0, kLastKey, "a map's fifth value is the reference key, 0 to 127"},
};

/// Whether the pattern gives the reference key something to play. (The number of steps does not matter.)
bool reference_plays(const KeyMap& map) noexcept {
  std::int64_t degree = 0;
  return map.degree_of(map.reference_key, 1, degree);
}

/// Read a map's pattern: one entry on each line, and fewer lines than keys where the last ones play nothing.
TextFault read_pattern(Lines& lines, KeyMap& map) noexcept {
  std::string_view line;
  for (int i = 0; i < map.size; ++i) {
    map.entry[i] = KeyMap::kSilent;
    if (!lines.next(line)) continue;
    const std::string_view word = value_on(line);
    if (word.empty()) {
      // Empty lines at the end of a file are nothing. Between two entries one could be a key that was
      // forgotten, or be there by mistake, and the entries behind it would lie on other keys.
      if (only_blanks_follow(lines)) continue;
      return {"an entry of the pattern is missing: the line is empty", lines.number()};
    }
    if (word == "x" || word == "X") continue;
    if (!read_int(word, -KeyMap::kMaxDegree, KeyMap::kMaxDegree, map.entry[i]))
      return {"an entry of the pattern must be a degree of the scale, or x", lines.number()};
  }
  return {};
}

/// What divide() gives: whole = quotient * by + remainder.
struct Division {
  std::int64_t quotient;   ///< rounded down, so below 0 for every whole below 0
  std::int64_t remainder;  ///< from 0 to by - 1
};

/// Division that rounds down, by > 0. A key or a degree below the first one finds its place in the pattern
/// with it as one above does.
Division divide(std::int64_t whole, std::int64_t by) noexcept {
  Division d{whole / by, whole % by};
  if (d.remainder < 0) {  // C++ rounds towards 0
    d.remainder += by;
    --d.quotient;
  }
  return d;
}

}  // namespace

// ===========================================================================================================
// A scale, and the keys it lies on
// ===========================================================================================================

/// c(d) = q c_N + c_r, as the overview has it.
double Scale::degree_cents(std::int64_t degree) const noexcept {
  const Division at = divide(degree, steps);
  const double within = at.remainder == 0 ? 0.0 : cents[at.remainder - 1];  // c_r; c_0 is not written down
  return static_cast<double>(at.quotient) * cents[steps - 1] + within;
}

/// entry[r] + q O for the key q M + r keys from the middle. Its largest value, 128 patterns up a formal
/// octave of a million degrees, is far from the end of 64 bits.
bool KeyMap::degree_of(int key, int steps, std::int64_t& degree) const noexcept {
  const int from_middle = key - middle;
  if (size == 0) {
    degree = from_middle;
    return true;
  }
  const Division at = divide(from_middle, size);
  if (entry[at.remainder] == kSilent) return false;
  const std::int64_t octave = octave_degrees != 0 ? octave_degrees : steps;
  degree = entry[at.remainder] + at.quotient * octave;
  return true;
}

/// The same bounds that read_scl holds a text against, each written so that a NaN fails it.
const char* invalid_field(const Scale& scale) noexcept {
  if (scale.steps < 1 || scale.steps > Scale::kMaxSteps) return "steps";
  for (int i = 0; i < scale.steps; ++i)
    if (!(std::fabs(scale.cents[i]) <= Scale::kMaxCents)) return "cents";
  if (!(scale.cents[scale.steps - 1] > 0.0)) return "cents";  // the period
  return nullptr;
}

/// The same bounds that read_kbm holds a text against. `size` comes first: the pattern is read up to it.
const char* invalid_field(const KeyMap& map) noexcept {
  const auto in_range = [](int value, int least, int most) noexcept {
    return value >= least && value <= most;
  };
  // 1. The head.
  if (!in_range(map.size, 0, KeyMap::kMaxSize)) return "size";
  if (!in_range(map.first, 0, kLastKey)) return "first";
  if (!in_range(map.last, map.first, kLastKey)) return "last";
  if (!in_range(map.middle, 0, kLastKey)) return "middle";
  if (!in_range(map.reference_key, 0, kLastKey)) return "reference_key";
  if (!(std::isfinite(map.reference_hz) && map.reference_hz > 0.0)) return "reference_hz";
  if (!in_range(map.octave_degrees, -KeyMap::kMaxDegree, KeyMap::kMaxDegree)) return "octave_degrees";
  // 2. The pattern.
  for (int i = 0; i < map.size; ++i)
    if (map.entry[i] != KeyMap::kSilent && !in_range(map.entry[i], -KeyMap::kMaxDegree, KeyMap::kMaxDegree))
      return "entry";
  if (!reference_plays(map)) return "entry";
  return nullptr;
}

// ===========================================================================================================
// The two texts
// ===========================================================================================================

/// One pass over the lines. The number of steps is held against its bound before the first of them is read,
/// for it says how many are written into the array.
TextFault read_scl(std::string_view text, Scale& scale) noexcept {
  if (text.size() > kMaxScaleText) return {"the text is too long for a scale", 0};
  Scale read;
  Lines lines(text);
  std::string_view line;
  // 1. The description, whatever it says.
  if (!lines.next(line)) return {"the text has no line that describes the scale", lines.number()};
  // 2. The number of steps.
  if (!lines.next(line) || !read_int(value_on(line), 0, std::numeric_limits<int>::max(), read.steps))
    return {"below the description must stand the number of steps", lines.number()};
  if (read.steps < 1) return {"a scale needs at least one step, its period", lines.number()};
  if (read.steps > Scale::kMaxSteps) return {"the scale has more than 2048 steps", lines.number()};
  // 3. The steps.
  for (int i = 0; i < read.steps; ++i) {
    if (!lines.next(line)) return {"the text ends before its last step", lines.number()};
    if (const char* fault = read_step(line, read.cents[i])) return {fault, lines.number()};
  }
  if (!(read.cents[read.steps - 1] > 0.0))
    return {"the last step, the period, must lie above the first note", lines.number()};

  scale = read;
  return {};
}

/// One pass over the lines: the head by its table, two values of other kinds, the pattern. Whether the
/// reference key plays is known only then, and its fault is laid at the line where the key was named.
TextFault read_kbm(std::string_view text, KeyMap& map) noexcept {
  if (text.size() > kMaxScaleText) return {"the text is too long for a map", 0};
  KeyMap read;
  Lines lines(text);
  std::string_view line;
  // 1. Five whole numbers.
  int reference_line = 0;
  for (const HeadLine& head : kHead) {
    if (!lines.next(line) || !read_int(value_on(line), head.least, head.most, read.*head.field))
      return {head.fault, lines.number()};
    if (head.field == &KeyMap::last && read.last < read.first)
      return {"the last key that is tuned lies below the first", lines.number()};
    reference_line = lines.number();  // the fifth line's when the loop is over
  }
  // 2. The frequency and the formal octave.
  if (!lines.next(line) || !read_decimal(value_on(line), read.reference_hz) ||
      !(std::isfinite(read.reference_hz) && read.reference_hz > 0.0))
    return {"a map's sixth value is the reference key's frequency in hertz, above 0", lines.number()};
  if (!lines.next(line) ||
      !read_int(value_on(line), -KeyMap::kMaxDegree, KeyMap::kMaxDegree, read.octave_degrees))
    return {"a map's seventh value is the degree of the formal octave, a whole number", lines.number()};
  // 3. The pattern.
  if (const TextFault fault = read_pattern(lines, read)) return fault;
  if (!reference_plays(read)) return {"the reference key plays nothing in the pattern", reference_line};

  map = read;
  return {};
}

}  // namespace bdsm
