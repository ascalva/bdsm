// -- Tests / MicPoints and MicOrder: from the strings' ends to a row of patterns ----------------------------
// OBJECT:    output/mic_pulls.hpp, the row in which the filters have the patterns of two kinds of pulls; and
//            output/mic_points.hpp, which says what a newton at each string's end does to them.
// INVARIANT: each layer of the filters takes the first patterns of either kind, no other ones, and each once;
//            a newton at a string's end is in every pattern what the file's shares and weights say.
// ENFORCED:  ctest, from this file.
// SEE:       test_mic_builder.cpp (the tables, in the same row); test_mic_filters.cpp (what the filters do
// with
//            points and patterns); tools/bdsmtools/mics/make.py (who makes the file).

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/output/mic_points.hpp"
#include "bdsm/output/mic_pulls.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "made_table.hpp"
#include "mic_files_fixture.hpp"

namespace {

using bdsm::HeapArena;
using bdsm::ModeTable;
using bdsm::Status;
using bdsm::output::MicFilters;
using bdsm::output::MicOrder;
using bdsm::output::MicPlan;
using bdsm::output::MicPoints;
using bdsm::output::MicPulls;

/// A row made from a file that says these numbers.
MicOrder order_of(const std::vector<double>& others, const std::vector<double>& along, MicPulls pulls) {
  bdsmtest::MadeTable t;
  t.numbers("layer.patterns", 4, 1, others), t.numbers("along.layers", 4, 1, along);
  const std::vector<std::byte> file = t.file();
  ModeTable table;
  REQUIRE(table.open(file) == Status::ok);
  REQUIRE(MicOrder::missing(table, pulls) == nullptr);
  return {table, pulls};
}

/// The points of one kind of pulls and the strings' ends on them, made up: `runs` runs of 5 to 7 points,
/// patterns that move the points of one run each, and ends that push four neighboring points.
struct Kind {
  int points = 0, patterns, ends;
  std::vector<double> first{0.0}, weight, point, share;

  Kind(int runs, int patterns_, int ends_, std::uint32_t start) : patterns(patterns_), ends(ends_) {
    mic_fixture::Dice dice(start);
    for (int r = 0; r < runs; ++r) points += dice.whole(5, 7), first.push_back(points);
    const auto at = [&](int r) { return static_cast<int>(first[static_cast<std::size_t>(r)]); };
    for (int p = 0; p < points; ++p)
      for (int q = 0; q < patterns; ++q) {
        const bool its = p >= at(q % runs) && p < at(q % runs + 1);
        weight.push_back(its ? dice.between(-1.0, 1.0) : 0.0);
      }
    for (int i = 0; i < ends; ++i) {
      const int r = dice.whole(0, runs - 1), p = dice.whole(at(r), at(r + 1) - 4);
      for (int k = 0; k < 4; ++k) point.push_back(p + k), share.push_back(dice.between(-0.2, 0.9));
    }
  }
  /// What a newton at end i is in pattern q.
  [[nodiscard]] double newton(int i, int q) const {
    double sum = 0.0;
    for (int k = 0; k < 4; ++k) {
      const auto n = static_cast<std::size_t>(4 * i + k);
      sum += share[n] * weight[static_cast<std::size_t>(static_cast<int>(point[n]) * patterns + q)];
    }
    return sum;
  }
  /// Its arrays, under the names that make.py gives them.
  void put(bdsmtest::MadeTable& t, bool along) const {
    const std::string own = along ? "along." : "string.";
    const auto n = static_cast<std::size_t>(ends);
    t.numbers(along ? "along.first" : "run.first", first.size(), 1, first);
    t.numbers(along ? "along.weight" : "pattern.weight", static_cast<std::size_t>(points),
              static_cast<std::size_t>(patterns), weight);
    t.numbers(own + "point", n, 4, point), t.numbers(own + "point_weight", n, 4, share);
  }
};

constexpr int kStrings = 9;

/// The part of a board's file that says all this: nine strings, two bridges.
bdsmtest::MadeTable made(const Kind& others, const Kind& along) {
  bdsmtest::MadeTable t;
  t.numbers("layer.patterns", 4, 1, {40, 40, 24, 8}), t.numbers("along.layers", 4, 1, {24, 16, 16, 16});
  others.put(t, false), along.put(t, true);
  return t;
}

}  // namespace

// The filters' layers take the first patterns of the row, each its own number. For numbers at random: what a
// layer finds there has to be the first ones of either kind, and in the whole row each stands once.
TEST_CASE("every layer takes the first patterns of both kinds", "[mic_points]") {
  mic_fixture::Dice dice(81);
  for (int trial = 0; trial < 300; ++trial) {
    std::vector<double> others, along;
    int a = 8 * dice.whole(1, 20), b = 8 * dice.whole(1, 8);
    for (int j = 0; j < MicPlan::kLayers; ++j) {
      others.push_back(a), along.push_back(b);
      a = 8 * dice.whole(1, a / 8), b = 8 * dice.whole(1, b / 8);
    }
    CAPTURE(others, along);
    const MicOrder order = order_of(others, along, MicPulls::three);
    REQUIRE(order.both());
    for (std::size_t j = 0; j < MicPlan::kLayers; ++j) {
      REQUIRE(order.patterns()[j] == static_cast<int>(others[j] + along[j]));
      REQUIRE(order.along()[j] == static_cast<int>(along[j]));
      std::vector<std::pair<bool, int>> is, right;
      for (int g = 0; g < order.patterns()[j] / 8; ++g) is.emplace_back(order[g].along, order[g].number);
      for (int g = 0; g < static_cast<int>(others[j]) / 8; ++g) right.emplace_back(false, g);
      for (int g = 0; g < static_cast<int>(along[j]) / 8; ++g) right.emplace_back(true, g);
      std::sort(is.begin(), is.end());
      REQUIRE(is == right);
    }
  }
}

// Nobody who does not ask for the pulls along the strings sees anything of them, and then the numbers need
// not be whole groups of eight.
TEST_CASE("one kind of patterns stands as the file has it", "[mic_points]") {
  const MicOrder order = order_of({45, 40, 17, 3}, {24, 16, 16, 8}, MicPulls::two);
  CHECK_FALSE(order.both());
  CHECK(order.patterns() == std::array<int, 4>{45, 40, 17, 3});
  CHECK(order.along() == std::array<int, 4>{});
  for (int g = 0; g < 6; ++g) CHECK((!order[g].along && order[g].number == g));
}

// Newton by newton, against the file's own numbers. The row for {40, 40, 24, 8} and {24, 16, 16, 16} patterns
// is, in groups of eight: 0 | a0 a1, then 1 2, then 3 4, then a2.
TEST_CASE("a newton at a string's end", "[mic_points]") {
  const Kind others(4, 40, 2 * kStrings, 82), along(2, 24, kStrings, 83);
  const std::vector<std::byte> file = made(others, along).file();
  ModeTable table;
  REQUIRE(table.open(file) == Status::ok);
  for (const MicPulls pulls : {MicPulls::two, MicPulls::three}) {
    const bool three = pulls == MicPulls::three;
    CAPTURE(three);
    REQUIRE(MicPoints::missing(table, pulls) == nullptr);
    HeapArena memory(MicPoints::required_bytes(table, pulls));
    MicPoints points;
    CHECK(points.strings() == 0);
    REQUIRE(points.init(memory, table, pulls) == Status::ok);
    CHECK(memory.used() == MicPoints::required_bytes(table, pulls));
    CHECK(points.strings() == kStrings);

    // The filters take it as it is, with a plan for these patterns.
    MicPlan::Spec cut;
    cut.patterns = MicOrder(table, pulls).patterns(), cut.seconds = 0.5;
    HeapArena plan_memory(MicPlan::required_bytes(cut));
    MicPlan plan;
    REQUIRE(plan.init(plan_memory, cut) == Status::ok);
    MicFilters::Spec spec;
    spec.plan = &plan;
    points.describe(spec);
    REQUIRE(MicFilters::invalid_field(spec) == nullptr);
    REQUIRE(spec.inputs == (three ? 3 : 2) * kStrings);
    REQUIRE(spec.points == others.points + (three ? along.points : 0));

    constexpr std::pair<bool, int> kRow[8] = {{false, 0}, {true, 0},  {true, 1},  {false, 1},
                                              {false, 2}, {false, 3}, {false, 4}, {true, 2}};
    const auto patterns = static_cast<std::size_t>(three ? 64 : 40);
    bool same = true;
    for (std::size_t i = 0; i < static_cast<std::size_t>(spec.inputs); ++i)
      for (std::size_t q = 0; q < patterns; ++q) {
        double is = 0.0;
        for (std::size_t k = 4 * i; k < 4 * i + 4; ++k)
          is += spec.point_weight[k] * spec.pattern[static_cast<std::size_t>(spec.point[k]) * patterns + q];
        const bool of_along = three && kRow[q / 8].first, end_along = i >= 2 * kStrings;
        const int n = three ? 8 * kRow[q / 8].second + static_cast<int>(q % 8) : static_cast<int>(q);
        const int end = static_cast<int>(i) - (end_along ? 2 * kStrings : 0);
        const double right = of_along != end_along ? 0.0 : (of_along ? along : others).newton(end, n);
        same = same && is == right;
      }
    CHECK(same);
  }
}

// missing() names what is wrong, and init() refuses the same files.
TEST_CASE("a file that does not fit is refused", "[mic_points]") {
  const Kind others(4, 40, 2 * kStrings, 84), along(2, 24, kStrings, 85);
  using Spoil = std::function<void(bdsmtest::MadeTable&)>;
  const auto refused = [&](const Spoil& spoil, MicPulls pulls) -> std::string {
    bdsmtest::MadeTable t = made(others, along);
    spoil(t);
    const std::vector<std::byte> file = t.file();
    ModeTable table;
    REQUIRE(table.open(file) == Status::ok);
    const char* const name = MicPoints::missing(table, pulls);
    HeapArena memory(1 << 20);
    MicPoints points;
    CHECK(points.init(memory, table, pulls) == (name == nullptr ? Status::ok : Status::invalid_argument));
    return name == nullptr ? "" : name;
  };
  const double none = std::numeric_limits<double>::quiet_NaN();
  for (const std::string name :
       {"layer.patterns", "run.first", "pattern.weight", "string.point", "string.point_weight",
        "along.layers", "along.first", "along.weight", "along.point", "along.point_weight"}) {
    CAPTURE(name);
    const bool third = name.starts_with("along");
    for (const Spoil& spoil : {Spoil([&](bdsmtest::MadeTable& t) { t.drop(name); }),
                               Spoil([&](bdsmtest::MadeTable& t) { t.spoil(name, none); })}) {
      CHECK(refused(spoil, MicPulls::three) == name);
      CHECK(refused(spoil, MicPulls::two) == (third ? "" : name));
    }
    CHECK(refused([&](bdsmtest::MadeTable& t) { t.shorten(name); }, MicPulls::three) != "");
  }
  // Points that there are not, or between two; runs that do not rise; ends of more strings than there are.
  for (const double x : {-1.0, 0.5, 99.0}) {
    CAPTURE(x);
    CHECK(refused([&](bdsmtest::MadeTable& t) { t.spoil("string.point", x); }, MicPulls::two) ==
          "string.point");
    CHECK(refused([&](bdsmtest::MadeTable& t) { t.spoil("along.point", x); }, MicPulls::three) ==
          "along.point");
  }
  REQUIRE(others.first.size() == 5);
  const double *const at = others.first.data(), falling[5] = {at[0], at[2], at[1], at[3], at[4]};
  CHECK(refused([&](bdsmtest::MadeTable& t) { t.numbers("run.first", 5, 1, {falling, falling + 5}); },
                MicPulls::two) == "run.first");
  CHECK(refused([](bdsmtest::MadeTable& t) { Kind(2, 24, kStrings + 1, 86).put(t, true); },
                MicPulls::three) == "along.point");
  // Room for less than all of it.
  const std::vector<std::byte> file = made(others, along).file();
  ModeTable table;
  REQUIRE(table.open(file) == Status::ok);
  HeapArena small(MicPoints::required_bytes(table, MicPulls::three) - 64);
  MicPoints points;
  CHECK(points.init(small, table, MicPulls::three) == Status::out_of_memory);
  CHECK(points.strings() == 0);
}
