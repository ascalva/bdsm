// -- Tests / LoopTable: the full board's numbers for blocks of 32 samples, read from the Python tool's files
// OBJECT:    the tests of bdsm/tables/loop_table.hpp: whether the parts of a table are found where the tool
//            put them, and which tables are refused.
// INVARIANT: the numbers that are found are held against each other: what the table says of all modes at once
//            is put together again from the single modes, and a mode's block from its frequency and decay.
// ENFORCED:  by construction (each case names its comparison and where its tolerance comes from).
// SEE:       bdsm/tables/loop_table.hpp (the parts); small_block_board.hpp (the tables);
//            tools/bdsmtools/blocks/table.py (the writer, and its own way there and back).
//
// Why it matters. Seventy arrays lie in such a file, many of the same shape. Two that are taken for each
// other, or a matrix read by columns, still make a board that sounds like something. So the parts are put
// together here as the tool did: only the right ones fit.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numbers>
#include <set>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/tables/loop_table.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "made_table.hpp"
#include "small_block_board.hpp"

namespace {

using bdsm::LoopCounts;
using bdsm::LoopTable;
using bdsm::ModeTable;
using bdsm::Status;
using bdsm::TableArray;
using bdsmtest::MadeTable;
using bdsmtest::SmallBlockBoard;

/// i as an index.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

/// One array of a file, copied out: what a test changes and puts back.
struct Copied {
  std::string name;                 ///< its name
  std::size_t rows = 0, cols = 0;   ///< its shape
  std::vector<double> numbers;      ///< its numbers, or none
  std::vector<std::uint8_t> bytes;  ///< or its bytes

  /// Put it into a table, in the place of the one of its name.
  void into(MadeTable& t) const {
    if (bytes.empty())
      t.numbers(name, rows, cols, numbers);
    else
      t.bytes(name, rows, cols, bytes);
  }
};

/// All arrays of a file, by its directory (mode_table.hpp's layout).
std::vector<Copied> all_arrays(const SmallBlockBoard& board) {
  std::vector<Copied> out;
  for (int a = 0; a < board.table.arrays(); ++a) {
    char name[48];
    std::memcpy(name, board.file.data() + 32 + 96 * at(a), sizeof(name));
    const TableArray x = board.table.find(name);
    Copied c{name, x.rows, x.cols, {}, {}};
    for (std::size_t i = 0; i < x.size(); ++i) {
      if (x.numbers)
        c.numbers.push_back(x.number(i / x.cols, i % x.cols));
      else
        c.bytes.push_back(x.byte(i));
    }
    out.push_back(c);
  }
  return out;
}

/// The array of that name.
Copied& named(std::vector<Copied>& arrays, const std::string& name) {
  for (Copied& a : arrays)
    if (a.name == name) return a;
  FAIL("no array " << name);
  return arrays.front();
}

/// What LoopTable says of a table: the first array that is wrong, or nothing at all if it takes it.
std::string complaint(const MadeTable& t) {
  const std::vector<std::byte> file = t.file();
  ModeTable table;
  REQUIRE(table.open(file) == Status::ok);
  LoopTable loop;
  const Status s = loop.open(table);
  CHECK((s == Status::ok) == (loop.invalid_field() == nullptr));
  if (s == Status::ok) return {};
  CHECK((s == Status::invalid_argument && loop.counts().modes == 0));  // and it leaves nothing
  return loop.invalid_field();
}

/// The same with one array changed.
std::string complaint(const std::vector<Copied>& arrays, const Copied& changed) {
  MadeTable t;
  for (const Copied& a : arrays) a.into(t);
  changed.into(t);
  return complaint(t);
}

/// The name under which LoopTable speaks of an array: those of the bands have one name for all.
std::string spoken(const std::string& name) {
  const std::size_t dot = name.find('.');
  const bool of_band = name.rfind("band", 0) == 0 && name.substr(0, dot) != "band";
  return of_band ? "band<b>" + name.substr(dot) : name;
}

}  // namespace

// ===========================================================================================================
// What is in a table
// ===========================================================================================================

// Claim: the counts are the small board's, and every string is found by its key. Method: the numbers of
// small_block_board.py.
TEST_CASE("loop table: the small board's counts and strings") {
  const SmallBlockBoard high(48000), low(44100);
  CHECK(high.loop.rate_hz() == 48000.0);
  CHECK(low.loop.rate_hz() == 44100.0);
  for (const SmallBlockBoard* b : {&high, &low}) {
    const bdsm::LoopCounts& n = b->loop.counts();
    CHECK((n.strings == 12 && n.directions == 2 && n.rows() == 24));
    CHECK((n.points == 8 && n.mics == 2));
    for (int s = 0; s < n.strings; ++s) {
      const int note = b->loop.note(s), unison = b->loop.unison(s);
      CHECK(b->loop.string_of(note, unison) == s);
      CHECK(b->loop.strings_of(note) == 3);
      CHECK(b->loop.bridge(s) == 1);
    }
    CHECK((b->loop.strings_of(46) == 0 && b->loop.string_of(46, 0) == -1 && b->loop.string_of(45, 3) == -1));
    CHECK((b->loop.strings_of(20) == 0 && b->loop.strings_of(109) == 0));
  }
  CHECK((high.loop.counts().modes == 14 && high.loop.counts().bands == 2));
  CHECK((low.loop.counts().modes == 11 && low.loop.counts().bands == 1));
}

// Claim: a table with rows along the strings has three rows for each, and those along read points of their
// own that no other row reads. Method: the numbers of small_block_board.py: six points up and down, six
// across, four along.
TEST_CASE("loop table: the third direction has its own rows and points") {
  const SmallBlockBoard along(48000, true);
  const bdsm::LoopCounts& n = along.loop.counts();
  CHECK((n.strings == 12 && n.directions == 3 && n.rows() == 36));
  CHECK((n.points == 16 && n.modes == 14 && n.bands == 2 && n.mics == 2));
  const int first[] = {0, 6, 12, 16};  // of each direction's points, and the end
  for (int r = 0; r < n.rows(); ++r)
    for (int i = 0; i < LoopTable::kReads; ++i) {
      const int p = along.loop.arrays().point.byte(at(r * LoopTable::kReads + i)), axis = r / n.strings;
      CHECK((p >= first[axis] && p < first[axis + 1]));
    }
}

// Claim: bands, narrow bands, modes, spring and resistances are each found where they are and in their order.
// Method: how the points move l samples after a force is put together from the single parts, as the tool did:
// the modes' weights at the points, through the patterns, and each mode's course; the spring; the
// resistances. The table's own `lags` must come out. Tolerance: rounding, over some 40 sums; the largest
// difference measured is 3e-16 of the largest answer.
TEST_CASE("loop table: the points' answers are those of the parts") {
  const int rate = GENERATE(48000, 44100);
  const bool along = GENERATE(false, true);
  if (along && rate != 48000) return;  // there is no such file
  const SmallBlockBoard board(rate, along);
  const LoopTable& loop = board.loop;
  const bdsm::LoopArrays& a = loop.arrays();
  const int P = loop.counts().points;
  // Every mode's weight at every point.
  std::vector<double> Q(at(P * loop.counts().modes));
  for (int b = 0; b < loop.counts().bands; ++b) {
    const bdsm::LoopBand& x = loop.band(b);
    for (int n = 0; n < x.modes; ++n)
      for (int p = 0; p < P; ++p)
        for (int r = 0; r < x.patterns; ++r)
          Q[at(p * loop.counts().modes + x.first + n)] +=
              x.point_weight.number(at(p), at(r)) * x.mode_weight.number(at(n), at(r));
  }
  double worst = 0.0, largest = 0.0;
  for (int l = 0; l < LoopTable::kBlock; ++l) {
    // A resistance moves a point by twice the force in the sample of a push, and back and forth after it: the
    // speeds at the samples' edges whose means are the forces.
    const double resistor = l == 0 ? 2.0 : l % 2 == 0 ? 4.0 : -4.0;
    const double spring = a.spring_lags.number(at(l)) - resistor * a.spring_resistance / loop.rate_hz();
    for (int p = 0; p < P; ++p)
      for (int q = 0; q < P; ++q) {
        double sum = spring * a.spring_points.number(at(p), at(q)) +
                     resistor * a.point_resistance.number(at(p), at(q));
        for (int n = 0; n < loop.counts().modes; ++n)
          sum += Q[at(p * loop.counts().modes + n)] * Q[at(q * loop.counts().modes + n)] *
                 a.course.number(at(n), at(l));
        const double says = a.lags.number(at(l * P + p), at(q));
        worst = std::fmax(worst, std::fabs(sum - says)), largest = std::fmax(largest, std::fabs(says));
      }
  }
  CAPTURE(rate, along, worst / largest);
  CHECK(worst < 1e-14 * largest);
}

// Claim: a mode's step over a block is its own: 32 samples of swinging at its frequency and dying away at its
// rate. (The table's frequency is the one without the loss, so the mode swings a little slower.) Method: the
// step's determinant and trace say how much smaller the state is after a block and how far it has turned,
// whatever coordinates it is written in. Tolerance: rounding, some 32 sums.
TEST_CASE("loop table: a block of a mode is 32 samples of its frequency and its decay") {
  const SmallBlockBoard board(GENERATE(48000, 44100));
  const bdsm::LoopArrays& a = board.loop.arrays();
  const double block_s = LoopTable::kBlock / board.loop.rate_hz();
  for (int n = 0; n < board.loop.counts().modes; ++n) {
    const auto step = [&](std::size_t i) { return a.block_step.number(at(n), i); };
    const double left = std::exp(-a.decay_per_s.number(at(n)) * block_s);
    const double omega = 2.0 * std::numbers::pi * a.freq_hz.number(at(n));
    const double turned = std::sqrt(omega * omega - std::pow(a.decay_per_s.number(at(n)), 2)) * block_s;
    CAPTURE(n);
    CHECK(std::fabs(step(0) * step(3) - step(1) * step(2) - left * left) < 1e-12);
    CHECK(std::fabs(step(0) + step(3) - 2.0 * left * std::cos(turned)) < 1e-9);
  }
}

// Claim: the few numbers of LoopSpring say what the 32 lags say. Method: a force of 1 N in sample 0, and one
// of -2 N in sample 3; the speeds after them by the sum over the lags, and by the numbers carried along from
// sample to sample. Tolerance: ten times the largest difference measured, 9e-14 of the largest change.
TEST_CASE("loop table: the spring's answer goes on by its rule") {
  const int rate = GENERATE(48000, 44100);
  const SmallBlockBoard board(rate);
  const bdsm::LoopArrays& a = board.loop.arrays();
  const bdsm::LoopSpring& s = a.spring_in_time;
  const auto force = [](int m) { return m == 0 ? 1.0 : m == 3 ? -2.0 : 0.0; };
  double x = 0.0, before = 0.0, left = 0.0;  // x(m), x(m - 1), and what the resistance leaves, all in a force
  double worst = 0.0, largest = 0.0;
  for (int m = 0; m < LoopTable::kBlock; ++m) {
    double sum = 0.0;
    for (int l = 0; l <= m; ++l) sum += a.spring_lags.number(at(l)) * force(m - l);
    worst = std::fmax(worst, std::fabs(s.now * force(m) + x + left - sum));
    largest = std::fmax(largest, std::fabs(sum));
    const double next = s.turn * x - s.fade * before + s.first * force(m) + s.second * force(m - 1);
    before = x, x = next;
    left = -(left + s.resistance * force(m));
  }
  CAPTURE(rate, worst / largest);
  CHECK(worst < 1e-12 * largest);
}

// ===========================================================================================================
// What is refused
// ===========================================================================================================

// Claim: another kind of table is none for blocks. Method: the whole board's own table.
TEST_CASE("loop table: the whole board's table is refused") {
  const std::vector<std::byte> file = bdsmtest::data_file("small_board.bdsmt");
  ModeTable whole;
  REQUIRE(whole.open(file) == Status::ok);
  LoopTable loop;
  CHECK_FALSE(LoopTable::is_loop(whole));
  CHECK(loop.open(whole) == Status::invalid_argument);
  CHECK(std::string(loop.invalid_field()) == "block.samples");
}

// Claim: no array may be missing, or have a row too few, and no number may be infinite; the first of the
// three and the last are named. Only those that tell people and tools what the table is may be left out.
// Method: each array of the table in turn. (A row too few can come out as a fault of the arrays beside it:
// nobody knows which of them is right.)
TEST_CASE("loop table: every array is needed, whole and finite") {
  const SmallBlockBoard board(44100);
  const std::vector<Copied> arrays = all_arrays(board);
  MadeTable whole;
  for (const Copied& a : arrays) a.into(whole);
  REQUIRE(complaint(whole).empty());
  const std::set<std::string> tells = {"block.top_hz", "band.edge_hz",    "narrow.edge_hz",
                                       "point.bridge", "point.direction", "point.place_m"};
  for (const Copied& a : arrays) {
    CAPTURE(a.name);
    MadeTable without = whole, shorter = whole;
    without.drop(a.name);
    if (tells.contains(a.name)) {
      CHECK(complaint(without).empty());
      continue;
    }
    CHECK(complaint(without) == spoken(a.name));
    shorter.shorten(a.name);
    CHECK_FALSE(complaint(shorter).empty());
    if (a.numbers.empty()) continue;
    Copied wrong = a;
    wrong.numbers.back() = std::numeric_limits<double>::infinity();
    CHECK(complaint(arrays, wrong) == spoken(a.name));
  }
}

// Claim: numbers that point somewhere stay inside, parts follow each other without a gap, what is played from
// one half for both is symmetric to the bit, and columns that nobody plays are empty. Method: one number
// changed at a time, to the smallest wrong one.
TEST_CASE("loop table: what cannot be is refused by name") {
  const SmallBlockBoard board(48000);
  std::vector<Copied> arrays = all_arrays(board);
  const auto with = [&](const std::string& name, std::size_t i, auto value) {
    Copied changed = named(arrays, name);
    if (changed.bytes.empty())
      changed.numbers.at(i) = static_cast<double>(value);
    else
      changed.bytes.at(i) = static_cast<std::uint8_t>(value);
    return complaint(arrays, changed);
  };
  CHECK(with("block.samples", 0, 16) == "block.samples");
  CHECK(with("block.rate_hz", 0, 0) == "block.rate_hz");
  CHECK(with("string.note", 0, 20) == "string.note");      // below the piano
  CHECK(with("string.note", 3, 40) == "string.note");      // not key by key
  CHECK(with("string.unison", 1, 2) == "string.unison");   // not in order
  CHECK(with("string.bridge", 11, 2) == "string.bridge");  // there are two
  CHECK(with("row.point", 3, 8) == "row.point");           // there are eight, 0 to 7
  CHECK(with("row.point", 1, 0) == "row.point");           // a point read twice
  CHECK(with("band.first_mode", 1, 0) == "band.first_mode");
  CHECK(with("band.first_mode", 2, 13) == "band.first_mode");  // and the last mode?
  CHECK(with("band.patterns", 0, 9) == "band.patterns");       // more than there are points
  CHECK(with("narrow.first_mode", 0, 1) == "narrow.first_mode");
  CHECK(with("narrow.band", 0, 1) == "narrow.first_mode");  // its modes are the other band's
  CHECK(with("narrow.patterns", 0, 7) == "narrow.patterns");
  CHECK(with("mode.turn_per_s", 5, 0) == "mode.turn_per_s");
  CHECK(with("mode.resistance", 5, 0) == "mode.resistance");
  for (const std::string name :
       {"point.lags", "point.rest", "point.swing", "point.resistance", "spring.points"}) {
    const double other = std::nextafter(named(arrays, name).numbers.at(1), 1.0);
    CHECK(with(name, 1, other) == name);
  }
  const double other = std::nextafter(named(arrays, "row.own_spring").numbers.at(1), 1.0);
  CHECK(with("row.own_spring", 1, other) == "row.own_spring");
  // The spring's lags are one mode's, so no single one of them can be another. Neither can its resistance.
  for (const std::size_t lag : {1, 2, 17, 31}) {
    CAPTURE(lag);
    CHECK(with("spring.lags", lag, 1.0001 * named(arrays, "spring.lags").numbers.at(lag)) == "spring.lags");
  }
  CHECK(with("spring.resistance", 0, 1e-3) == "spring.lags");
  // The last two of eight columns, where a narrow band has six patterns: the last one of the small board.
  const LoopCounts& n = board.loop.counts();
  REQUIRE(board.loop.narrow(n.narrow - 1).patterns == 6);
  CHECK(with("narrow.mix_in", named(arrays, "narrow.mix_in").numbers.size() - 1, 1e-30) == "narrow.mix_in");
  CHECK(with("narrow.mix_out", named(arrays, "narrow.mix_out").numbers.size() - 2, 1.0) == "narrow.mix_out");
  const std::size_t last = 16 * static_cast<std::size_t>(n.modes);
  CHECK(with("mode.into", last - 1, 1.0) == "mode.into");      // of v
  CHECK(with("mode.into", last - 8 - 2, 1.0) == "mode.into");  // of Omega q
  CHECK(with("mode.out", last - 8 - 1, 1.0) == "mode.out");
}

// Claim: an array may say that it has more rows than any board has modes, and the table is refused before the
// number is made an int. Method: that many bytes where the frequencies should be, with none behind them.
TEST_CASE("loop table: more modes than there can be are refused") {
  const SmallBlockBoard board(48000);
  MadeTable whole;
  for (const Copied& a : all_arrays(board)) a.into(whole);
  std::vector<std::byte> file = whole.file();
  // The entry of mode.freq_hz in the directory: its name, and 56 bytes further on how many rows it has.
  const std::string name = "mode.freq_hz";
  const auto found = std::search(file.begin(), file.end(), name.begin(), name.end(),
                                 [](std::byte x, char c) { return x == static_cast<std::byte>(c); });
  REQUIRE(found != file.end());
  const std::uint64_t many = std::uint64_t{1} << 33;
  std::memcpy(&*found + 56, &many, sizeof(many));
  ModeTable table;
  LoopTable loop;
  // Either reader may find it out.
  CHECK((table.open(file) != Status::ok || loop.open(table) != Status::ok));
  CHECK(loop.counts().modes == 0);
}
