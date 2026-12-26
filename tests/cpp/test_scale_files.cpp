// -- Tests / Scale files: Scala's texts for a scale and a keyboard map, whole and damaged -------------------
// OBJECT:    control/scale_files.hpp: read_scl, read_kbm, and the degrees that a scale and a map count in.
// INVARIANT: every text here is either read, and the values are the ones that stand in it, or refused, and
//            then the reason, the line and the untouched value are all looked at.
// ENFORCED:  ctest, from this file; CI's sanitizers job runs it with a check on every access to memory. The
//            texts of the random cases lie in blocks of exactly their length, so a step past the end is
//            found.
// SEE:       scale_files.hpp (the two formats); test_tuning.cpp (what the keys sound at); test_tuning.py (the
//            same readers against a second one, written in Python).
//
// A text comes from outside, from a program that nobody here knows or from a player's own hand. Two faults
// would be bad: to read half of it, so that a wrong scale plays, and to read past its end. The cases go from
// what a sound file looks like, over the damaged ones that a person would make, to those that nobody would.

#include <algorithm>
#include <clocale>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/control/scale_files.hpp"

namespace {

using bdsm::KeyMap;
using bdsm::Scale;
using bdsm::TextFault;

/// Scala's own example of a scale file: meantone with a quarter of the comma, two of its steps as ratios.
constexpr std::string_view kMeantone =
    "! meanquar.scl\n!\n1/4-comma meantone scale. Pietro Aaron's temperament (1523)\n 12\n!\n"
    " 76.04900\n 193.15686\n 310.26471\n 5/4\n 503.42157\n 579.47057\n 696.57843\n 25/16\n 889.73529\n"
    " 1006.84314\n 1082.89214\n 2/1\n";

/// A map of the usual twelve keys with A4 at 440 Hz and one key, D, that plays nothing.
constexpr std::string_view kTwelveKeys =
    "! a map\n12\n0\n127\n60\n69\n440.0\n12\n! the pattern\n0\n1\nx\n3\n4\n5\n6\n7\n8\n9\n10\n11\n";

/// A scale that no text here holds: whatever it is overwritten with shows.
Scale other_scale() {
  Scale scale;
  scale.steps = 3;
  scale.cents[0] = 1.25;
  scale.cents[1] = 2.5;
  scale.cents[2] = 777.0;
  scale.cents[Scale::kMaxSteps - 1] = 9.0;
  return scale;
}

/// The same for a map.
KeyMap other_map() {
  KeyMap map;
  map.size = 2;
  map.first = 3;
  map.middle = 61;
  map.reference_key = 61;
  map.reference_hz = 1.0;
  map.entry[1] = 5;
  return map;
}

/// Whether two scales agree in everything, what stands behind the last step too.
bool same(const Scale& a, const Scale& b) {
  return a.steps == b.steps && std::equal(std::begin(a.cents), std::end(a.cents), std::begin(b.cents));
}

/// Whether two maps agree in everything.
bool same(const KeyMap& a, const KeyMap& b) {
  return a.size == b.size && a.first == b.first && a.last == b.last && a.middle == b.middle &&
         a.reference_key == b.reference_key && a.reference_hz == b.reference_hz &&
         a.octave_degrees == b.octave_degrees &&
         std::equal(std::begin(a.entry), std::end(a.entry), std::begin(b.entry));
}

/// The cents of a step written as `step`, by way of a scale that has only this one and an octave.
double cents_of(const std::string& step) {
  Scale scale;
  const TextFault fault = bdsm::read_scl("a step\n2\n" + step + "\n2/1\n", scale);
  INFO(step << ": " << (fault ? fault.what : "read"));
  CHECK_FALSE(fault);
  return scale.cents[0];
}

/// The frequency written as `number`, by way of a map without a pattern.
double hz_of(const std::string& number) {
  KeyMap map;
  const TextFault fault = bdsm::read_kbm("0\n0\n127\n60\n60\n" + number + "\n0\n", map);
  INFO(number << ": " << (fault ? fault.what : "read"));
  CHECK_FALSE(fault);
  return map.reference_hz;
}

/// A number from the environment, for the nightly's longer runs, or the usual one.
int count_from(const char* name, int usual) {
  const char* text = std::getenv(name);
  return text == nullptr ? usual : std::atoi(text);
}

}  // namespace

// ===========================================================================================================
// Sound texts
// ===========================================================================================================

// Every way of writing a step that Scala's description of the format gives as valid, and what each is.
TEST_CASE("a scale's text", "[tuning][files]") {
  Scale scale = other_scale();
  REQUIRE_FALSE(bdsm::read_scl(kMeantone, scale));
  CHECK(scale.steps == 12);
  CHECK(scale.cents[0] == 76.049);
  CHECK(scale.cents[1] == 193.15686);
  CHECK(scale.cents[3] == 1200.0 * std::log2(1.25));
  CHECK(scale.cents[7] == 1200.0 * std::log2(1.5625));
  CHECK(scale.cents[11] == 1200.0);
  CHECK(bdsm::invalid_field(scale) == nullptr);

  CHECK(cents_of("81/64") == 1200.0 * std::log2(81.0 / 64.0));
  CHECK(cents_of("408.0") == 408.0);
  CHECK(cents_of("408.") == 408.0);
  CHECK(cents_of(".5") == 0.5);
  CHECK(cents_of("5") == 1200.0 * std::log2(5.0));  // a whole number is a ratio
  CHECK(cents_of("-5.0") == -5.0);                  // below the first note: allowed
  CHECK(cents_of("10/20") == -1200.0);
  CHECK(cents_of("100.0 cents") == 100.0);  // what follows does not count
  CHECK(cents_of(" \t 100.0\tC#") == 100.0);
  CHECK(cents_of("5/4   E\\") == 1200.0 * std::log2(1.25));
  CHECK(cents_of("1.4210854715202004e-14") == 1.4210854715202004e-14);  // as programs print a step that is 0
  // Nor does it when it sticks to the value, as long as it could not be more of the number.
  for (const char* remark :
       {"cents", "C#", ",", "e", "\xC2\xA2", "!2", "#5", ";2", "(5th)", "[2]", "{2}", "=G4"}) {
    CHECK(cents_of(std::string("700.0") + remark) == 700.0);
    CHECK(cents_of(std::string("5/4") + remark) == 1200.0 * std::log2(1.25));
  }
  CHECK(cents_of("+100.0cents") == 100.0);
  CHECK(cents_of("5/4(pure.)") == 1200.0 * std::log2(1.25));  // a point in a remark makes no cents of a ratio
  // The 53rd fifth: more digits than any integer of the machine holds.
  CHECK(std::fabs(cents_of("19383245667680019896796723/19342813113834066795298816") - 3.6150458) < 1e-6);

  // As many steps as there may be, in a text as long as it may be.
  std::string longest = "a long scale\n2048\n";
  for (int i = 0; i < Scale::kMaxSteps; ++i) longest += "1.0\n";
  longest.resize(bdsm::kMaxScaleText, ' ');
  REQUIRE_FALSE(bdsm::read_scl(longest, scale));
  CHECK(scale.steps == Scale::kMaxSteps);
  CHECK(scale.cents[Scale::kMaxSteps - 1] == 1.0);
  CHECK(bdsm::invalid_field(scale) == nullptr);
}

// Line ends of three systems, a mark that an editor puts first, a description that is empty, and what stands
// behind the last step.
TEST_CASE("the same scale in other files", "[tuning][files]") {
  const auto read = [](std::string_view text) {
    Scale scale = other_scale();
    const TextFault fault = bdsm::read_scl(text, scale);
    INFO((fault ? fault.what : "read"));
    CHECK_FALSE(fault);
    CHECK(scale.steps == 2);
    CHECK(scale.cents[0] == 700.0);
    CHECK(scale.cents[1] == 1200.0);
  };
  read("two steps\n2\n700.0\n2/1\n");
  read("two steps\r\n2\r\n700.0\r\n2/1\r\n");
  read("two steps\r2\r700.0\r2/1\r");
  read("two steps\n2\n700.0\n2/1");  // no end of the last line
  read("\xEF\xBB\xBF! a comment\ntwo steps\n2\n700.0\n2/1\n");
  read("\n2\n700.0\n2/1\n");          // an empty description
  read("Zw\xF6lf\n2\n700.0\n2/1\n");  // ... and one in an old alphabet
  read("two steps\n2 steps\n!\n700.0 a fifth\n! ...\n2/1 the period\nnothing of this is read\n");
  read("two steps\n2(steps)\n700.0{a fifth}\n2/1octave\n");
}

// The seven values, the pattern, the keys that play nothing, and the ones that are left out.
TEST_CASE("a map's text", "[tuning][files]") {
  KeyMap map = other_map();
  REQUIRE_FALSE(bdsm::read_kbm(kTwelveKeys, map));
  CHECK(map.size == 12);
  CHECK(map.first == 0);
  CHECK(map.last == 127);
  CHECK(map.middle == 60);
  CHECK(map.reference_key == 69);
  CHECK(map.reference_hz == 440.0);
  CHECK(map.octave_degrees == 12);
  for (int i = 0; i < 12; ++i) CHECK(map.entry[i] == (i == 2 ? KeyMap::kSilent : i));
  CHECK(bdsm::invalid_field(map) == nullptr);
  // Remarks that stick to the values, as in a scale.
  KeyMap remarked = other_map();
  REQUIRE_FALSE(bdsm::read_kbm(
      "12(keys)\n0!\n127!\n60(C4)\n69(A4)\n440.0Hz\n12(octave)\n0(C)\n1\nx\n3,\n4\n5\n6\n7\n8\n"
      "9\n10\n11B\n",
      remarked));
  CHECK(same(map, remarked));

  // Fewer entries than keys, with empty lines at the end of the file: the rest plays nothing.
  REQUIRE_FALSE(bdsm::read_kbm("5\n10\n100\n60\n60\n261.625565 Hz\n-7\n0\n-2\n\n \n\n", map));
  CHECK(map.size == 5);
  CHECK(map.first == 10);
  CHECK(map.last == 100);
  CHECK(map.octave_degrees == -7);
  CHECK(map.entry[0] == 0);
  CHECK(map.entry[1] == -2);
  for (int i = 2; i < 5; ++i) CHECK(map.entry[i] == KeyMap::kSilent);

  // No pattern at all.
  REQUIRE_FALSE(bdsm::read_kbm("0\n0\n127\n60\n59\n246.941651\n0\n", map));
  CHECK(map.size == 0);
  CHECK(map.reference_hz == 246.941651);

  // As many entries as there may be, in a text as long as it may be; the x may be a capital.
  std::string longest = "256\n0\n127\n60\n60\n440.0\n0\n1000000\nX\n";
  for (int i = 2; i < KeyMap::kMaxSize; ++i) longest += "-1000000\n";
  longest.resize(bdsm::kMaxScaleText, ' ');
  REQUIRE_FALSE(bdsm::read_kbm(longest, map));
  CHECK(map.size == KeyMap::kMaxSize);
  CHECK(map.entry[0] == KeyMap::kMaxDegree);
  CHECK(map.entry[1] == KeyMap::kSilent);
  CHECK(map.entry[KeyMap::kMaxSize - 1] == -KeyMap::kMaxDegree);
  CHECK(bdsm::invalid_field(map) == nullptr);
}

// Degrees below the first note and beyond the period, of a scale and of a map: division rounds down, also
// left of the middle key.
TEST_CASE("degrees go on in both directions", "[tuning][files]") {
  Scale scale;  // three steps to a period of 1000 cents
  scale.steps = 3;
  scale.cents[0] = 200.0;
  scale.cents[1] = 500.0;
  scale.cents[2] = 1000.0;
  const double want[] = {-1000.0, -800.0, -500.0, 0.0, 200.0, 500.0, 1000.0, 1200.0};
  for (int d = -3; d <= 4; ++d) CHECK(scale.degree_cents(d) == want[d + 3]);
  CHECK(scale.degree_cents(std::int64_t{3'000'000'000}) == 1e12);

  KeyMap map;  // two keys that play degrees 0 and 2, then a silent one; the pattern comes again 3 higher
  map.size = 3;
  map.entry[1] = 2;
  map.entry[2] = KeyMap::kSilent;
  std::int64_t degree = -99;
  const auto plays = [&](int key, std::int64_t what) {
    return map.degree_of(key, 3, degree) && degree == what;
  };
  CHECK(plays(60, 0));
  CHECK(plays(61, 2));
  CHECK(plays(63, 3));  // octave_degrees is 0: the scale's own three steps
  CHECK(plays(57, -3));
  CHECK(plays(58, -1));
  degree = -99;
  CHECK_FALSE(map.degree_of(62, 3, degree));
  CHECK_FALSE(map.degree_of(59, 3, degree));
  CHECK(degree == -99);
  map.octave_degrees = 5;
  CHECK(plays(63, 5));
  CHECK(plays(57, -5));
  map.size = 0;
  CHECK(plays(0, -60));
  CHECK(plays(127, 67));
}

// ===========================================================================================================
// Damaged texts
// ===========================================================================================================

namespace {

/// A damaged text, the line that its fault is in, and a piece of the reason.
struct Damaged {
  std::string text;
  int line;
  const char* reason;
};

/// Read each text over a value that is there already, and hold the fault against what it should be.
template <class T, class Read>
void refuse_all(const std::vector<Damaged>& texts, const T& there, Read read) {
  for (const Damaged& damaged : texts) {
    INFO("the text: " << damaged.text.substr(0, 80));
    T value = there;
    const TextFault fault = read(damaged.text, value);
    CHECK(fault);
    if (!fault) continue;
    INFO("refused in line " << fault.line << ": " << fault.what);
    CHECK(fault.line == damaged.line);
    CHECK(std::string_view(fault.what).find(damaged.reason) != std::string_view::npos);
    CHECK(same(value, there));
  }
}

}  // namespace

// What a person or a program would get wrong, one fault in each text.
TEST_CASE("a damaged text is refused, names its line, and what was there stays", "[tuning][files]") {
  const std::string one = "a scale\n1\n";  // what stands before a scale's only step
  refuse_all<Scale>(
      {
          {"", 0, "no line that describes"},
          {"! only a comment\n! and another", 2, "no line that describes"},
          {"a scale\n", 1, "number of steps"},
          {"a scale\ntwelve\n", 2, "number of steps"},
          {"a scale\n\n12\n", 2, "number of steps"},
          {"a scale\n1.5\n", 2, "number of steps"},
          {"a scale\n-1\n", 2, "number of steps"},
          {"a scale\n99999999999999999999\n", 2, "number of steps"},
          {"a scale\n0\n", 2, "at least one step"},
          {"a scale\n2049\n", 2, "more than 2048"},
          {"a scale\n2\n100.0\n", 3, "ends before its last step"},
          {"a scale\n2\n100.0\n! the octave is missing\n", 4, "ends before its last step"},
          {"a scale\n2\n100.0\n\n2/1\n", 4, "line is empty"},
          {one + "fifth\n", 3, "point (cents) or a ratio"},
          {one + "701,955\n", 3, "point (cents) or a ratio"},
          {one + "1e3\n", 3, "point (cents) or a ratio"},
          {one + "3/2/1\n", 3, "point (cents) or a ratio"},
          {one + "3/\n", 3, "point (cents) or a ratio"},
          {one + "/2\n", 3, "point (cents) or a ratio"},
          {one + "/\n", 3, "point (cents) or a ratio"},
          {one + "3 / 2\n", 3, "without blanks"},
          {one + "3 /2\n", 3, "without blanks"},
          {one + "-3/2\n", 3, "above zero"},
          {one + "3/0\n", 3, "above zero"},
          {one + "0\n", 3, "above zero"},
          {one + "nan.\n", 3, "number of cents"},
          {one + "inf.\n", 3, "number of cents"},
          {one + ".\n", 3, "number of cents"},
          {one + "-.\n", 3, "number of cents"},
          {one + "--1.0\n", 3, "number of cents"},
          {one + "1.2.3\n", 3, "number of cents"},
          {one + "1.0e+\n", 3, "number of cents"},
          {one + "1.0e-\n", 3, "number of cents"},
          {one + "1.0e2.0\n", 3, "number of cents"},
          {one + "0x1.8p3\n", 3, "number of cents"},
          // What sticks to a number and could be more of it.
          {one + "701.9x5\n", 3, "number of cents"},
          {one + "1'200.0\n", 3, "number of cents"},
          {one + "1200.0-cents\n", 3, "number of cents"},
          {one + "3:2\n", 3, "point (cents) or a ratio"},
          {one + "2^1/2\n", 3, "point (cents) or a ratio"},
          {one + "130000.0\n", 3, "100 octaves"},
          {one + "1.0e99\n", 3, "100 octaves"},
          {one + "1.0e99999999999999999999\n", 3, "100 octaves"},
          {one + "1" + std::string(400, '0') + "\n", 3, "100 octaves"},
          {one + "0.0\n", 3, "period"},
          {one + "1/1\n", 3, "period"},
          {one + "-1200.0\n", 3, "period"},
          {std::string(bdsm::kMaxScaleText + 1, 'a'), 0, "too long"},
      },
      other_scale(), [](std::string_view text, Scale& scale) { return bdsm::read_scl(text, scale); });

  const std::string head = "4\n0\n127\n60\n60\n440.0\n7\n";  // a sound beginning for a pattern of four keys
  refuse_all<KeyMap>(
      {
          {"", 0, "first value"},
          {"257\n", 1, "first value"},
          {"-1\n", 1, "first value"},
          {"12\n0\n", 2, "third value"},
          {"12\n128\n", 2, "second value"},
          {"12\n0\nx\n", 3, "third value"},
          {"12\n61\n60\n", 3, "below the first"},
          {"12\n0\n127\n128\n", 4, "fourth value"},
          {"12\n0\n127\n60\n-1\n", 5, "fifth value"},
          {"12\n0\n127\n60\n69\n0.0\n", 6, "sixth value"},
          {"12\n0\n127\n60\n69\n-440.0\n", 6, "sixth value"},
          {"12\n0\n127\n60\n69\n1e400\n", 6, "sixth value"},
          {"12\n0\n127\n60\n69\n1e-400\n", 6, "sixth value"},
          {"12\n0\n127\n60\n69\nA\n", 6, "sixth value"},
          {"12\n0\n127\n60\n69\n440.0\n", 6, "seventh value"},
          {"12\n0\n127\n60\n69\n440.0\n12.5\n", 7, "seventh value"},
          {head + "0\nC\n", 9, "a degree of the scale, or x"},
          {head + "0\n1.5\n", 9, "a degree of the scale, or x"},
          {head + "0\n1000001\n", 9, "a degree of the scale, or x"},
          {head + "0\n\n4\n5\n", 9, "line is empty"},
          {head + "x\n2\n4\n5\n", 5, "reference key plays nothing"},
          {head, 5, "reference key plays nothing"},
          {std::string(bdsm::kMaxScaleText + 1, '1'), 0, "too long"},
      },
      other_map(), [](std::string_view text, KeyMap& map) { return bdsm::read_kbm(text, map); });
}

// A scale or a map that is made by hand is held against the same bounds.
TEST_CASE("a scale or a map that cannot be names its field", "[tuning][files]") {
  constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
  constexpr double kInfinity = std::numeric_limits<double>::infinity();
  const auto scale_with = [](auto change) {
    Scale scale;
    change(scale);
    const char* field = bdsm::invalid_field(scale);
    return std::string(field == nullptr ? "" : field);
  };
  CHECK(scale_with([](Scale&) {}).empty());
  CHECK(scale_with([](Scale& s) { s.steps = 0; }) == "steps");
  CHECK(scale_with([](Scale& s) { s.steps = Scale::kMaxSteps + 1; }) == "steps");
  CHECK(scale_with([](Scale& s) { s.cents[3] = kNaN; }) == "cents");
  CHECK(scale_with([](Scale& s) { s.cents[3] = 1e6; }) == "cents");
  CHECK(scale_with([](Scale& s) { s.cents[11] = 0.0; }) == "cents");
  CHECK(scale_with([](Scale& s) { s.cents[12] = kNaN; }).empty());  // behind the last step

  const auto map_with = [](auto change) {
    KeyMap map;
    map.size = 2;
    map.entry[1] = 1;
    change(map);
    const char* field = bdsm::invalid_field(map);
    return std::string(field == nullptr ? "" : field);
  };
  CHECK(map_with([](KeyMap&) {}).empty());
  CHECK(map_with([](KeyMap& m) { m.size = -1; }) == "size");
  CHECK(map_with([](KeyMap& m) { m.size = KeyMap::kMaxSize + 1; }) == "size");
  CHECK(map_with([](KeyMap& m) { m.first = -1; }) == "first");
  CHECK(map_with([](KeyMap& m) { m.last = 128; }) == "last");
  CHECK(map_with([](KeyMap& m) { m.first = 70, m.last = 69; }) == "last");
  CHECK(map_with([](KeyMap& m) { m.middle = 128; }) == "middle");
  CHECK(map_with([](KeyMap& m) { m.reference_key = -1; }) == "reference_key");
  CHECK(map_with([](KeyMap& m) { m.reference_hz = kNaN; }) == "reference_hz");
  CHECK(map_with([](KeyMap& m) { m.reference_hz = 0.0; }) == "reference_hz");
  CHECK(map_with([](KeyMap& m) { m.reference_hz = kInfinity; }) == "reference_hz");
  CHECK(map_with([](KeyMap& m) { m.octave_degrees = KeyMap::kMaxDegree + 1; }) == "octave_degrees");
  CHECK(map_with([](KeyMap& m) { m.entry[1] = -KeyMap::kMaxDegree - 1; }) == "entry");
  CHECK(map_with([](KeyMap& m) { m.entry[0] = KeyMap::kSilent; }) == "entry");  // the reference key's
  CHECK(map_with([](KeyMap& m) { m.entry[1] = KeyMap::kSilent; }).empty());
}

// ===========================================================================================================
// Numbers
// ===========================================================================================================

// Up to 15 digits the reader's double is the one that the C library's strtod finds, which is the nearest
// (IEEE 754 asks it of a conversion). Longer numbers and larger powers of ten: within 4 units of the last
// place (2.2e-16 of the value each); the largest error measured was 2.5 (2026-12-26).
TEST_CASE("a number becomes the double nearest to it", "[tuning][files]") {
  std::mt19937_64 random(20261226);
  const auto below = [&](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
  const auto digits = [&](int n) {
    std::string text;
    for (int i = 0; i < n; ++i) text += static_cast<char>('0' + below(10));
    return text;
  };
  double worst = 0.0;
  for (int i = 0; i < 20000; ++i) {
    // 1. Short: up to 15 digits, the point anywhere among them.
    const int before = below(8);
    const std::string text = "1" + digits(before) + "." + digits(below(15 - before));
    if (hz_of(text) != std::strtod(text.c_str(), nullptr)) FAIL_CHECK(text);
    // 2. Long, with a power of ten.
    const std::string longer =
        "1" + digits(below(25)) + "." + digits(below(25)) + "e" + std::to_string(below(500) - 250);
    const double want = std::strtod(longer.c_str(), nullptr);
    worst = std::fmax(worst, std::fabs(hz_of(longer) / want - 1.0) / std::numeric_limits<double>::epsilon());
  }
  INFO("the largest error of a long number: " << worst << " units of the last place");
  CHECK(worst <= 4.0);
  // 0.1 and 700.1 are no doubles; a zero in front, a sign and leading zeros change nothing.
  CHECK(hz_of("0.1") == 0.1);
  CHECK(hz_of("+0000700.1000") == 700.1);
  CHECK(cents_of("-700.1") == -700.1);
  CHECK(hz_of("5e-324") == 5e-324);  // the smallest there is
  CHECK(std::fabs(hz_of("1" + std::string(300, '0')) / 1e300 - 1.0) < 1e-15);
  CHECK(std::fabs(hz_of("0." + std::string(299, '0') + "1e300") - 1.0) < 1e-15);
}

// Where decimals stand behind a comma, the C library reads 701.955 as 701. The reader does not ask it.
TEST_CASE("the computer's language does not change a scale", "[tuning][files]") {
  const std::string before = std::setlocale(LC_ALL, nullptr);
  const char* found = nullptr;
  for (const char* name : {"de_DE.UTF-8", "de_DE.utf8", "de_DE", "fr_FR.UTF-8", "fr_FR.utf8"})
    if (found == nullptr) found = std::setlocale(LC_ALL, name);
  if (found == nullptr) SKIP("no language with a decimal comma on this computer");
  const double by_library = std::strtod("701.955", nullptr);
  const double here = cents_of("701.955");
  std::setlocale(LC_ALL, before.c_str());
  CHECK(by_library == 701.0);  // the trap is there
  CHECK(here == 701.955);
}

// ===========================================================================================================
// Texts that nobody would write
// ===========================================================================================================

namespace {

/// Damages sound texts at random, always in the same way for the same seed.
class Vandal {
 public:
  explicit Vandal(std::uint64_t seed) : random_(seed) {}

  /// A number from 0 to n - 1.
  std::size_t below(std::size_t n) { return n == 0 ? 0 : static_cast<std::size_t>(random_() % n); }

  /// One of the texts with one to eight changes.
  std::string damage(const std::vector<std::string>& texts) {
    std::string text = texts[below(texts.size())];
    for (std::size_t changes = 1 + below(8); changes > 0; --changes) change(text, texts);
    return text;
  }

 private:
  void change(std::string& text, const std::vector<std::string>& texts) {
    // Pieces that mean something to the readers, so that the damage reaches deep.
    static const std::vector<std::string> kPieces = {"\n",
                                                     "\r",
                                                     "\r\n",
                                                     "!",
                                                     " ",
                                                     "\t",
                                                     "/",
                                                     ".",
                                                     "-",
                                                     "+",
                                                     "e",
                                                     "E",
                                                     "x",
                                                     "X",
                                                     "0",
                                                     "1",
                                                     "9",
                                                     "12",
                                                     "2/1",
                                                     "\n\n",
                                                     "127",
                                                     "128",
                                                     "-1",
                                                     "1e9",
                                                     ".0e-5",
                                                     "2048",
                                                     "2049",
                                                     "256",
                                                     "257",
                                                     "99999999999999999999",
                                                     "1000001",
                                                     std::string(1, '\0'),
                                                     "\xFF",
                                                     "\xEF\xBB\xBF",
                                                     std::string(30, '7')};
    const std::size_t at = below(text.size() + 1);
    const std::size_t length = below(below(4) == 0 ? text.size() + 1 : 4);
    switch (below(6)) {
      case 0:  // one byte becomes another
        if (at < text.size()) text[at] = static_cast<char>(random_() & 0xFFU);
        break;
      case 1:  // a piece is put in
        text.insert(at, kPieces[below(kPieces.size())]);
        break;
      case 2:  // a stretch is taken out
        text.erase(at, length);
        break;
      case 3:  // ... or comes twice
        text.insert(at, text.substr(at, length));
        break;
      case 4:  // the text ends here
        text.resize(at);
        break;
      default: {  // it goes on as another one
        const std::string& other = texts[below(texts.size())];
        text = text.substr(0, at) + other.substr(below(other.size() + 1));
        break;
      }
    }
  }

  std::mt19937_64 random_;
};

/// The text in a block of memory that ends where the text does.
std::vector<char> exact(const std::string& text) { return {text.begin(), text.end()}; }

}  // namespace

// Each of 20,000 damaged texts (BDSM_TEXT_FUZZ sets another number: the nightly runs twenty million) is given
// to both readers. What is read must be valid and must be the same when it is read again; what is refused
// must name a line of the text and leave the value that was there. How many are read and how many refused is
// checked too: a vandal that only ever made rubbish, or none, would test nothing.
TEST_CASE("texts damaged at random are read whole or refused whole", "[tuning][files][fuzz]") {
  const int texts = count_from("BDSM_TEXT_FUZZ", 20000);
  const std::vector<std::string> sound = {std::string(kMeantone),
                                          std::string(kTwelveKeys),
                                          "19 equal\n3\n63.158\n600.\n1200.0\n",
                                          "a scale\r\n5\r\n9/8\r\n5/4\r\n3/2\r\n27/16\r\n2\r\n",
                                          "4\n0\n127\n60\n70\n400.0\n6\n0\n1\n3\n4\n",
                                          "0\n0\n127\n60\n59\n246.941651\n0\n"};
  const Scale scale_there = other_scale();
  const KeyMap map_there = other_map();
  int scales = 0;
  int maps = 0;
  for (int i = 0; i < texts; ++i) {
    Vandal vandal(static_cast<std::uint64_t>(i));
    const std::string damaged = vandal.damage(sound);
    const std::vector<char> block = exact(damaged);
    const std::string_view text(block.data(), block.size());
    const int lines = 1 + static_cast<int>(std::count_if(text.begin(), text.end(),
                                                         [](char c) { return c == '\n' || c == '\r'; }));
    INFO("text " << i << ":\n" << damaged);

    Scale scale = scale_there;
    if (const TextFault fault = bdsm::read_scl(text, scale)) {
      if (fault.line < 0 || fault.line > lines || std::strlen(fault.what) == 0) FAIL_CHECK("no such line");
      if (!same(scale, scale_there)) FAIL_CHECK("the scale was touched");
    } else {
      ++scales;
      if (bdsm::invalid_field(scale) != nullptr) FAIL_CHECK("an invalid scale was read");
      Scale again;
      if (bdsm::read_scl(text, again) || !same(again, scale)) FAIL_CHECK("read again, it is another scale");
    }

    KeyMap map = map_there;
    if (const TextFault fault = bdsm::read_kbm(text, map)) {
      if (fault.line < 0 || fault.line > lines || std::strlen(fault.what) == 0) FAIL_CHECK("no such line");
      if (!same(map, map_there)) FAIL_CHECK("the map was touched");
    } else {
      ++maps;
      if (bdsm::invalid_field(map) != nullptr) FAIL_CHECK("an invalid map was read");
    }
  }
  INFO(scales << " scales and " << maps << " maps were read out of " << texts << " texts");
  CHECK(scales > texts / 20);
  CHECK(maps > texts / 40);
  CHECK(scales + maps < texts / 2);
}
