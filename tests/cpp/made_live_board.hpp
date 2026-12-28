#pragma once
// -- Tests / a made live board: a table of the live soundboard whose every number a test knows --------------
// OBJECT:    a live board of any size made up at random (MadeLive), the table that such a board would have,
//            and what follows from its numbers by plain sums.
// INVARIANT: the arrays have the names and shapes that bdsmtools' live board tool writes; the points stand in
//            the tool's order, along each bridge with the two directions in turn, not run by run as the
//            engine sorts them; the give at rest is one that a board can have; a seed gives the same board
//            with every standard library.
// ENFORCED:  test: test_live_board.cpp (LiveBoard takes the table, and finds the plain sums).
// SEE:       bdsm/assemblies/live_board.hpp (what the numbers mean); made_table.hpp (the file).
//
// A computed live board has 2,400 modes, 128 rows and a tool behind it. Here every weight is a random number,
// so that no row, pattern or mode can be mixed up with another without a test seeing it, and the sizes are
// chosen to be awkward: patterns that fill no panel, a band of five modes, a unit that is not full. The
// weights are scaled so that a string's end moves about as fast as a mode does, as on a real board.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "made_table.hpp"

namespace bdsmtest {

/// The numbers that a made board is drawn from. The standard fixes what its random engine gives, but not what
/// its distributions make of that: with them one seed made one board on a Mac and another one on Linux, whose
/// library hands out the same normal numbers in another order. So they are drawn here, and a test that fails
/// on one system fails on the other.
class BoardDraw {
 public:
  /// A seed's numbers from the first one on.
  explicit BoardDraw(unsigned seed) : rng_(seed) {}
  /// Anywhere from `from` to `to`, all places alike.
  double even(double from, double to) {
    return (to - from) * (static_cast<double>(rng_()) * 0x1.0p-64) + from;
  }
  /// Of the normal distribution, with the mean 0 and the spread 1: Marsaglia's polar method. A point anywhere
  /// in the unit disk gives two such numbers; the second waits for the next call.
  double normal() {
    if (waits_) {
      waits_ = false;
      return second_;
    }
    double x = 0.0, y = 0.0, square = 0.0;  // the point, and the square of its distance from the middle
    do {
      x = even(-1.0, 1.0), y = even(-1.0, 1.0);
      square = x * x + y * y;
    } while (square > 1.0 || square == 0.0);
    const double stretch = std::sqrt(-2.0 * std::log(square) / square);
    second_ = y * stretch, waits_ = true;
    return x * stretch;
  }

 private:
  std::mt19937_64 rng_;  ///< 64 random bits a call, the same ones in every library
  bool waits_ = false;   ///< a normal number has been made that nobody has had yet ...
  double second_ = 0.0;  ///< ... this one
};

/// A made live board (the overview). Everything is as in the table: weights for a mode's own mass, without
/// the levels that an engine gives them at its sample rate.
struct MadeLive {
  /// A band to make: how many modes, and how many patterns in each of the four runs.
  struct BandSize {
    int modes = 0;
    int patterns[4] = {};
  };
  /// What to make. Runs: vertical bass, vertical treble, across bass, across treble.
  struct Size {
    std::vector<BandSize> bands = {{5, {3, 4, 2, 3}}, {9, {2, 3, 0, 2}}, {70, {5, 9, 6, 10}}};
    int rows[4] = {3, 10, 3, 10};
    int points[4] = {4, 13, 4, 13};
    /// Each row is one of the points itself, as the tool has it; else every point is a mixture of rows.
    bool rows_are_points = false;
    /// Along a bridge the strings follow each other as the points do, as on a piano; else they stand
    /// anywhere.
    bool strings_in_order = false;
    std::vector<std::uint8_t> note = {21, 40, 40, 60, 60, 60, 108};
    std::vector<std::uint8_t> unison = {0, 0, 1, 0, 1, 2, 0};
    int slices = 5;           ///< broad modes of each key
    int mics = 2;             ///< microphones
    double top_hz = 10000.0;  ///< where the bands end
    double loss = 0.02;       ///< the modes' loss factor
  };
  /// A band made.
  struct Band {
    int first = 0, modes = 0, patterns = 0;
    std::vector<double> weight;      ///< [modes][patterns]
    std::vector<double> row_weight;  ///< [rows][patterns]
  };

  Size size;
  int modes = 0, rows = 0, points = 0;
  std::vector<double> freq_hz, decay_per_s, mass_kg;
  std::vector<Band> band;
  std::vector<int> run_of_row, run_of_point;
  std::vector<double> point_row_weight;     ///< [points][rows]
  std::vector<std::uint8_t> string_point;   ///< [2 S][4]
  std::vector<double> string_point_weight;  ///< [2 S][4]
  std::vector<double> own_freq_hz, own_decay_per_s, own_weight, own_mic;
  std::vector<double> give_above;          ///< [2 x 88][9]
  std::vector<double> mic_accel, mic_vel;  ///< [mics][modes]

  explicit MadeLive(unsigned seed) : MadeLive(seed, Size{}) {}
  MadeLive(unsigned seed, Size what) : size(std::move(what)) {
    BoardDraw draw(seed);
    // 1. The modes, evenly spread, and the bands.
    for (const BandSize& b : size.bands) modes += b.modes;
    for (int n = 0; n < modes; ++n) {
      freq_hz.push_back(40.0 + (size.top_hz - 40.0) * (n + 0.5) / modes);
      decay_per_s.push_back(size.loss * kPi * freq_hz.back());
      mass_kg.push_back(draw.even(0.5, 2.0));
    }
    for (int k = 0; k < 4; ++k)
      run_of_row.insert(run_of_row.end(), cast(size.rows[k]), k), rows += size.rows[k];
    int first = 0;
    for (const BandSize& b : size.bands) {
      Band x;
      x.first = first, x.modes = b.modes;
      std::vector<int> run;
      for (int k = 0; k < 4; ++k) run.insert(run.end(), cast(b.patterns[k]), k);
      x.patterns = static_cast<int>(run.size());
      for (int i = 0; i < x.modes * x.patterns; ++i) x.weight.push_back(draw.normal());
      for (int r = 0; r < rows; ++r)
        for (int p = 0; p < x.patterns; ++p)
          x.row_weight.push_back(
              run[cast(p)] == run_of_row[cast(r)] ? draw.normal() / std::sqrt(x.patterns / 4.0) : 0.0);
      first += x.modes;
      band.push_back(std::move(x));
    }
    // 2. The points: along the bass bridge, then along the treble one, the two directions in turn.
    for (int bridge = 0; bridge < 2; ++bridge)
      for (int i = 0; i < std::max(size.points[bridge], size.points[2 + bridge]); ++i)
        for (int axis = 0; axis < 2; ++axis)
          if (i < size.points[2 * axis + bridge]) run_of_point.push_back(2 * axis + bridge);
    points = static_cast<int>(run_of_point.size());
    int first_row[4] = {0, size.rows[0], size.rows[0] + size.rows[1], rows - size.rows[3]}, seen[4] = {};
    for (int j = 0; j < points; ++j) {
      const int k = run_of_point[cast(j)], i = seen[k]++;
      // Row r stands at its run's point r P / R, rounded down.
      int itself = -1;
      for (int r = 0; size.rows_are_points && r < size.rows[k]; ++r)
        if (r * size.points[k] / size.rows[k] == i) itself = first_row[k] + r;
      for (int r = 0; r < rows; ++r) {
        const double w = k == run_of_row[cast(r)] ? 0.5 * draw.normal() / std::sqrt(rows / 4.0) : 0.0;
        point_row_weight.push_back(itself < 0 ? w : r == itself ? 1.0 : 0.0);
      }
    }
    // 3. The strings' ends: four points of one run, the last string only two.
    const int strings = static_cast<int>(size.note.size());
    for (int axis = 0; axis < 2; ++axis)
      for (int s = 0; s < strings; ++s) {
        const int run = 2 * axis + (size.note[cast(s)] < 50 ? 0 : 1);
        std::vector<std::uint8_t> of;
        for (int j = 0; j < points; ++j)
          if (run_of_point[cast(j)] == run) of.push_back(static_cast<std::uint8_t>(j));
        int before = 0, all = 0;  // strings on this bridge: those nearer to the bass, and how many
        for (int o = 0; o < strings; ++o)
          if ((size.note[cast(o)] < 50) == (size.note[cast(s)] < 50)) before += o < s ? 1 : 0, ++all;
        const std::size_t at = size.strings_in_order ? cast(before) * (of.size() - 3) / cast(all)
                                                     : cast(s) * 5 % (of.size() - 3);
        for (std::size_t k = 0; k < 4; ++k) {
          const bool used = s + 1 < strings || k < 2;
          string_point.push_back(used ? of[at + k] : std::uint8_t{0});
          string_point_weight.push_back(used ? draw.normal() : 0.0);
        }
      }
    // 4. Each key's own modes, and more give at rest than they hold.
    for (int m = 0; m < size.slices; ++m) {
      own_freq_hz.push_back(size.top_hz + 500.0 + 6000.0 * m / size.slices);
      own_decay_per_s.push_back(900.0 + 300.0 * m);
    }
    for (int i = 0; i < 2 * strings * size.slices; ++i) own_weight.push_back(draw.normal());
    for (int i = 0; i < size.mics * 2 * 88 * size.slices; ++i) own_mic.push_back(draw.normal());
    for (int k = 0; k < 2 * 88; ++k) {
      double a[9];  // the give is a a^T and a little more: symmetric, and nothing gives way backwards
      for (double& x : a) x = 1e-4 * draw.normal();
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
          give_above.push_back(a[3 * i] * a[3 * j] + a[3 * i + 1] * a[3 * j + 1] +
                               a[3 * i + 2] * a[3 * j + 2] + (i == j ? 5e-8 : 0.0));
    }
    for (int i = 0; i < size.mics * modes; ++i)
      mic_accel.push_back(1e-3 * draw.normal()), mic_vel.push_back(1e-2 * draw.normal());
  }

  static std::size_t cast(int i) { return static_cast<std::size_t>(i); }
  [[nodiscard]] int strings() const { return static_cast<int>(size.note.size()); }

  // -- What follows by plain sums ---------------------------------------------------------------------------

  /// Row r's speed per speed of mode n.
  [[nodiscard]] double row(int r, int n) const {
    std::size_t b = 0;
    while (n >= band[b].first + band[b].modes) ++b;
    const Band& x = band[b];
    double s = 0.0;
    for (int p = 0; p < x.patterns; ++p)
      s += x.row_weight[cast(r * x.patterns + p)] * x.weight[cast((n - x.first) * x.patterns + p)];
    return s;
  }
  /// End i's speed per speed of row r. Ends: every string up and down, then every string across.
  [[nodiscard]] double end_of_row(int i, int r) const {
    double s = 0.0;
    for (int k = 0; k < 4; ++k)
      s += string_point_weight[cast(4 * i + k)] *
           point_row_weight[cast(string_point[cast(4 * i + k)] * rows + r)];
    return s;
  }
  /// End i's speed per speed of mode n.
  [[nodiscard]] double end(int i, int n) const {
    double s = 0.0;
    for (int r = 0; r < rows; ++r) s += end_of_row(i, r) * row(r, n);
    return s;
  }

  // -- The table --------------------------------------------------------------------------------------------

  /// Its arrays, as the tool writes them.
  [[nodiscard]] MadeTable table() const {
    MadeTable t;
    const std::size_t n = cast(modes), s = cast(strings()), l = cast(size.slices), m = cast(size.mics);
    const auto bytes = [](const std::vector<int>& run, bool axis) {
      std::vector<std::uint8_t> out;
      for (const int k : run) out.push_back(static_cast<std::uint8_t>(axis ? k / 2 : k % 2));
      return out;
    };
    t.numbers("mode.complete_to_hz", 1, 1, {size.top_hz});
    t.numbers("mode.freq_hz", n, 1, freq_hz);
    t.numbers("mode.decay_per_s", n, 1, decay_per_s);
    t.numbers("mode.mass_kg", n, 1, mass_kg);
    t.bytes("mode.role", std::vector<std::uint8_t>(n, 0));
    t.bytes("string.note", size.note);
    t.bytes("string.unison", size.unison);
    t.bytes("string.point", 2 * s, 4, string_point);
    t.numbers("string.point_weight", 2 * s, 4, string_point_weight);
    t.bytes("point.bridge", bytes(run_of_point, false));
    t.bytes("point.axis", bytes(run_of_point, true));
    t.bytes("row.bridge", bytes(run_of_row, false));
    t.bytes("row.axis", bytes(run_of_row, true));
    t.numbers("point.row_weight", cast(points), cast(rows), point_row_weight);
    std::vector<double> first;
    std::vector<std::uint8_t> patterns;
    for (std::size_t b = 0; b < band.size(); ++b) {
      const Band& x = band[b];
      const std::string name = "band" + std::to_string(b);
      first.push_back(x.first);
      for (const int k : size.bands[b].patterns) patterns.push_back(static_cast<std::uint8_t>(k));
      t.numbers(name + ".weight", cast(x.modes), cast(x.patterns), x.weight);
      t.numbers(name + ".row_weight", cast(rows), cast(x.patterns), x.row_weight);
    }
    first.push_back(modes);
    t.numbers("band.first_mode", first.size(), 1, first);
    t.bytes("band.patterns", band.size(), 4, patterns);
    t.numbers("own.freq_hz", l, 1, own_freq_hz);
    t.numbers("own.decay_per_s", l, 1, own_decay_per_s);
    t.numbers("own.weight", 2 * s, l, own_weight);
    t.numbers("own.mic_acceleration", m * 2 * 88, l, own_mic);
    t.numbers("key.give_above", 2 * 88, 9, give_above);
    t.numbers("mic.acceleration", m, n, mic_accel);
    t.numbers("mic.velocity", m, n, mic_vel);
    std::vector<double> place;  // of microphone j: j, j + 0.25 and j + 0.5 m
    for (int j = 0; j < 3 * size.mics; ++j) place.push_back(j / 3 + 0.25 * (j % 3));
    t.numbers("mic.place_m", m, 3, place);
    return t;
  }

  /// The size of the live board made from the full table of record on 2026-12-25 (the B's glued plate with
  /// its air; the tool's third version): 2,383 modes below 10 kHz, 128 rows, 184 points, 216,336 products of
  /// modes and patterns, 14 modes of its own for each key and direction; and a grand's 236 strings.
  [[nodiscard]] static Size of_record() {
    Size s;
    s.bands = {{59, {6, 16, 7, 19}},    {68, {7, 18, 6, 17}},    {108, {9, 23, 7, 21}},
               {187, {10, 27, 9, 26}},  {309, {11, 32, 10, 31}}, {393, {12, 37, 11, 36}},
               {479, {13, 42, 13, 40}}, {780, {11, 38, 11, 36}}};
    constexpr int kRows[4] = {15, 49, 15, 49}, kPoints[4] = {21, 71, 21, 71};
    for (int k = 0; k < 4; ++k) s.rows[k] = kRows[k], s.points[k] = kPoints[k];
    s.rows_are_points = s.strings_in_order = true;
    s.slices = 14;
    s.note.clear(), s.unison.clear();
    for (int key = 0; key < 88; ++key)
      for (int i = 0; i < (key < 8 ? 1 : key < 20 ? 2 : 3); ++i)
        s.note.push_back(static_cast<std::uint8_t>(21 + key)),
            s.unison.push_back(static_cast<std::uint8_t>(i));
    return s;
  }
};

}  // namespace bdsmtest
