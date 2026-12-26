#pragma once
// -- Assemblies / LiveBoard: the soundboard for live playing, from its table to numbers at one sample rate --
// OBJECT:    the live board of ADR-0012 at one sample rate: every mode of the full board below the split
//            (10 kHz), in bands that move the bridges in a few patterns each; the rows in which the strings
//            meet all bands; how each string's end reads those rows; and for every key and direction the few
//            modes of its own that stand for all that lies above the split.
// INVARIANT: a string pushes and reads through one and the same numbers, so no table can make energy; at rest
//            a key's strings give way as the full board's do, but for the third direction of three strings
//            and for directions that would need a source of energy; every mode is at its level at its own
//            resonance. The object is not changed after init().
// ENFORCED:  test: test_live_board.cpp (a small board worked out by hand: rows and points, the modes' level,
//            the give at rest; what a damaged table does); structural (one weight for the push and the
//            answer).
// SEE:       ADR-0012 3 and Appendix A.1 (the form, and why power is preserved); tables/mode_table.hpp (the
//            file); full_board.hpp (the board that this one stands for, and a mode's level);
//            live_blocks.hpp (its modes in time).
//
// The full board (full_board.hpp) has a pair of ports for every string and lets each push on every mode.
// But a bridge is a stiff bar: even at 10 kHz it moves as a wave some 10 cm long, and its strings stand 6 mm
// apart. So the 470 ends of the strings move in some 130 independent ways, no more, and the live board has a
// row for each of these. From a mode to a string the way is
//
//   speed of string end i      v_i = sum_j W_ij s_j  +  sum_m L_im l_m      four points; its key's own modes
//   speed of point j           s_j = sum_r C_jr u_r                         the rows of its own run
//   speed of row r             u_r = sum_b sum_p P^b_rp x^b_p               the patterns of every band b
//   speed of pattern p         x^b_p = sum_n G^b_np nu_n                    all modes n of the band
//
//   points    places along the bridges, close enough that a string reads the smooth curve through the four
//             next to it. Only the strings know them.
//   rows      what strings and board exchange. They come in runs that do not mix: one for each bridge and
//             direction (up and down, or across), since a string's push in one direction moves nothing in the
//             other but through the modes.
//   patterns  the shapes in which a band's modes bend the bridges, the strongest ones. Slow modes bend them
//             little and need few.
//
// A push goes back through the same numbers: point j gets W_ij F_i, row r then C_jr of that, pattern p then
// P^b_rp f_r, mode n then G^b_np e_p. So what the strings give is what the modes get, whatever the numbers
// are (ADR-0012 A.1).
//
// Above the split a hundred modes answer at any pitch, and a string feels their sum. For each key and each of
// the two directions the table has some 14 broad modes for that sum, which the key's strings alone feel. And
// what gives way far below: seen from there, everything above the split is a spring, and the table holds how
// much it gives between a key's strings, [m/N]. This class carries it by two more modes:
//
//   missing = give above the split  -  what the broad modes hold of it, as they are stepped
//             -  what the modes below the split give too much at rest, as they are stepped
//
// (A mode that is at its level at resonance gives a little too much far below it: full_board.hpp, step 2.)
// The two directions of `missing` that give the most become two modes at 0.449 of the sample rate that die
// away in 10 ms, as the full board's spring does. A third direction, of a key with three strings, is left
// out, and so is one that would need a negative spring.
//
// The strings' ends. As on the full board, end s is string s up and down and end S + s across, S strings in
// all, in the table's order: key by key from the bass.
//
// Plan time only, one thread at a time. Not here: the file (tables/mode_table.hpp), how the table is made
// (tools, ADR-0012 3.4), the modes in time (live_blocks.hpp).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <span>
#include <string_view>

#include "bdsm/assemblies/board_blocks.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/la/symmetric_eigen.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

namespace bdsm {

/// Where a string's end reads the bridge: four points with their weights, one that is not used with the
/// weight 0.
struct ReadsFour {
  std::uint16_t at[4] = {};  ///< which points
  double weight[4] = {};     ///< and how much of each
};

/// The rows of one bridge and one direction, and the points that read them, as LiveBoard gives them.
struct LiveRun {
  int row = 0, rows = 0;           ///< its first row, and how many it has
  int point = 0, points = 0;       ///< its first point, and how many it has
  std::span<const double> weight;  ///< [points][rows]: a point's speed per speed of a row (C)
};

/// One band of the live board's modes, as LiveBoard gives it: views into the board.
struct LiveBand {
  int first = 0;                       ///< its first mode
  int modes = 0;                       ///< how many it has
  int patterns = 0;                    ///< in how many patterns it moves the bridges
  std::span<const double> weight;      ///< [modes][patterns]: a pattern's speed per speed of the mode (G)
  std::span<const double> row_weight;  ///< [rows][patterns]: a row's speed per speed of a pattern (P)
};

/// The live board at one sample rate (the overview). Made in an arena, read by those who step it.
class LiveBoard {
 public:
  static constexpr int kKeys = kBoardDescriptionKeys;  ///< keys, A0 to C8
  static constexpr int kDirections = 2;                ///< of a string's end: up and down, and across
  static constexpr int kGiveModes = 2;                 ///< modes that carry what is missing at rest
  static constexpr int kRuns = 2 * kDirections;        ///< runs of rows: two bridges, each in both directions
  /// Strings that a key may have.
  static constexpr int kMaxUnison = FullBoard::kMaxUnison;
  /// The give modes' frequency as a share of the sample rate, and the time in which they fall by 60 dB [s]:
  /// the full board's spring's.
  static constexpr double kGiveAt = FullBoard::kSpringAt, kGiveT60S = FullBoard::kSpringT60S;

  LiveBoard() noexcept = default;
  LiveBoard(const LiveBoard&) = delete;
  LiveBoard& operator=(const LiveBoard&) = delete;

  // =========================================================================================================
  // The table
  // =========================================================================================================

  /// Whether the table is a live board's (it has bands), not a full one's.
  [[nodiscard]] static bool is_live(const ModeTable& t) noexcept {
    return t.find("band.first_mode").first != nullptr;
  }

  /// The first array of the table that is missing, of the wrong shape or holds a value that no board can
  /// have, or nullptr: names and shapes as the table's maker writes them (ADR-0012 3.4). Whether the numbers
  /// belong together is not looked at.
  [[nodiscard]] static const char* invalid_table_field(const ModeTable& t) noexcept;

  /// The least sample rate for the table [Hz]: every mode must lie below 0.45 of it, the broad ones of the
  /// keys too, and those below the give modes. 0 for a table that invalid_table_field() refuses.
  [[nodiscard]] static double least_fs_hz(const ModeTable& t) noexcept {
    if (invalid_table_field(t) != nullptr) return 0.0;
    const TableArray f = t.find("mode.freq_hz"), o = t.find("own.freq_hz");
    double top = f.number(f.rows - 1);
    for (std::size_t m = 0; m < o.rows; ++m) top = std::fmax(top, o.number(m));
    return top / kGiveAt * (1.0 + 1e-12);
  }

  /// Arena bytes that init() takes; 0 for a table that invalid_table_field() refuses.
  [[nodiscard]] static std::size_t required_bytes(const ModeTable& t) noexcept;

  /// Make the board of table t at the sample rate fs [Hz]. invalid_argument for a table that
  /// invalid_table_field() refuses, for a rate below least_fs_hz(), and for a mode that mode_design.hpp
  /// refuses; out_of_memory for a small arena; unstable if a key's give could not be taken apart, for numbers
  /// near the end of double's range. Any of them leaves the board not ready(). O(modes x patterns + strings x
  /// modes x patterns).
  Status init(Arena& arena, const ModeTable& t, double fs) noexcept;

  /// init() has succeeded (and no later one failed).
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// The sample rate it was made for [Hz].
  [[nodiscard]] double fs() const noexcept { return fs_; }

  // =========================================================================================================
  // Below the split
  // =========================================================================================================

  [[nodiscard]] int modes() const noexcept { return static_cast<int>(mode_.size()); }
  [[nodiscard]] int rows() const noexcept { return rows_; }
  [[nodiscard]] int bands() const noexcept { return static_cast<int>(band_.size()); }
  [[nodiscard]] int mics() const noexcept { return mics_; }
  /// Mode n's step at this rate.
  [[nodiscard]] const ModeCoeffs& mode(int n) const noexcept { return mode_[at(n)]; }
  /// Band b, its weights at this rate.
  [[nodiscard]] LiveBand band(int b) const noexcept {
    const Band& x = band_[at(b)];
    return {x.first, x.modes, x.patterns, pattern_weight_.subspan(x.start, at(x.modes) * at(x.patterns)),
            row_weight_.subspan(x.rows, at(rows_) * at(x.patterns))};
  }
  /// Row r's speed per speed of mode n: sum_p P_rp G_np, for whoever wants the board without its bands.
  [[nodiscard]] double row_weight(int r, int n) const noexcept {
    const Band& x = band_of(n);
    const double* const p = &row_weight_[x.rows + at(r) * at(x.patterns)];
    const double* const g = &pattern_weight_[x.start + at(n - x.first) * at(x.patterns)];
    double s = 0.0;
    for (int k = 0; k < x.patterns; ++k) s = fmadd(p[k], g[k], s);
    return s;
  }
  /// What microphone j hears of mode n's acceleration [Pa s^2/m] and of its speed [Pa s/m], for
  /// TwoAxisBridge::radiate's way of taking them (full_board.hpp, step 2).
  [[nodiscard]] double mic_acceleration(int j, int n) const noexcept {
    return mic_accel_[at(j) * mode_.size() + at(n)];
  }
  [[nodiscard]] double mic_velocity(int j, int n) const noexcept {
    return mic_vel_[at(j) * mode_.size() + at(n)];
  }

  // =========================================================================================================
  // The strings, and the keys' own modes
  // =========================================================================================================

  /// S, the strings of the table; their ends are 2 S (the overview).
  [[nodiscard]] int strings() const noexcept { return strings_; }
  /// The string of a key: unison 0 is the one nearest the bass. -1 for a key outside 21..108 or without such
  /// a string.
  [[nodiscard]] int string_of(int note, int unison) const noexcept {
    const int key = note - kBoardDescriptionLowNote;
    if (!ready_ || key < 0 || key >= kKeys || unison < 0 || unison >= count_[key]) return -1;
    return first_[key] + unison;
  }
  /// How many strings a key has, 0 to kMaxUnison (key 0 is A0).
  [[nodiscard]] int strings_of_key(int key) const noexcept { return count_[key]; }
  [[nodiscard]] int points() const noexcept { return points_; }
  /// The points that end i reads and pushes (W). The points of a run follow each other, unlike in the table.
  [[nodiscard]] const ReadsFour& reads(int i) const noexcept { return end_reads_[at(i)]; }
  /// Run k of the rows and the points, k < kRuns; some may be empty.
  [[nodiscard]] LiveRun run(int k) const noexcept {
    const Run& x = run_[k];
    return {x.row, x.rows, x.point, x.points, point_weight_.subspan(x.start, at(x.points) * at(x.rows))};
  }
  /// End i's speed per speed of row r: sum_j W_ij C_jr, for whoever wants the board without its points.
  [[nodiscard]] double end_weight(int i, int r) const noexcept {
    double s = 0.0;
    for (int k = 0; k < 4; ++k) {
      const int j = end_reads_[at(i)].at[k];
      for (const Run& x : run_)
        if (j >= x.point && j < x.point + x.points && r >= x.row && r < x.row + x.rows)
          s = fmadd(end_reads_[at(i)].weight[k],
                    point_weight_[x.start + at(j - x.point) * at(x.rows) + at(r - x.row)], s);
    }
    return s;
  }
  /// The modes that each key has of its own for each direction: the broad ones, then the give modes.
  [[nodiscard]] int own_modes() const noexcept { return static_cast<int>(own_.size()); }
  /// Own mode m's step, the same for every key and direction.
  [[nodiscard]] const ModeCoeffs& own_mode(int m) const noexcept { return own_[at(m)]; }
  /// End i's speed per speed of own mode m of its key and direction (L).
  [[nodiscard]] double own_weight(int i, int m) const noexcept {
    return own_weight_[at(i) * own_.size() + at(m)];
  }
  /// What microphone j hears of the acceleration of own mode m of a key and direction [Pa s^2/m]. The give
  /// modes are silent.
  [[nodiscard]] double own_mic_acceleration(int j, int direction, int key, int m) const noexcept {
    return own_mic_[((at(j) * kDirections + at(direction)) * kKeys + at(key)) * own_.size() + at(m)];
  }

  /// The largest give at rest that was left out at any key, the third direction of its strings or one that
  /// would need a source of energy [m/N], and the largest that a key has in all.
  [[nodiscard]] double give_left_out() const noexcept { return left_out_; }
  [[nodiscard]] double most_give() const noexcept { return most_give_; }

 private:
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Where a band's modes, patterns and weights lie.
  struct Band {
    int first = 0, modes = 0, patterns = 0;
    std::size_t start = 0;  ///< of its modes' weights in pattern_weight_
    std::size_t rows = 0;   ///< of its rows' weights in row_weight_
  };
  /// Where a run's rows, points and weights lie.
  struct Run {
    int row = 0, rows = 0, point = 0, points = 0;
    std::size_t start = 0;  ///< of its points' weights in point_weight_
  };
  /// An array's name with a band's number in it, "band<b>.<what>": the table's names for the bands' arrays.
  struct Name {
    char text[48] = {};
    std::size_t length = 0;
    Name(int b, std::string_view what) noexcept {
      add("band");
      if (b >= 10) text[length++] = static_cast<char>('0' + b / 10);
      text[length++] = static_cast<char>('0' + b % 10);
      add(".");
      add(what);
    }
    [[nodiscard]] std::string_view view() const noexcept { return {text, length}; }

   private:
    void add(std::string_view s) noexcept {
      for (const char c : s)
        if (length + 1 < sizeof(text)) text[length++] = c;
    }
  };
  static constexpr int kMostBands = 64;           ///< more would be a mistake in the table
  static constexpr std::size_t kMostRows = 1024;  ///< the same; one for each string's end are some 470
  [[nodiscard]] const Band& band_of(int n) const noexcept {
    std::size_t b = 0;
    while (n >= band_[b].first + band_[b].modes) ++b;
    return band_[b];
  }

  /// The run of a bridge (0 bass, 1 treble) and a direction, in the table's order of the rows.
  static constexpr int run_of(int bridge, int direction) noexcept { return 2 * direction + bridge; }
  /// Which run place i of a pair of arrays belongs to ("point.bridge" and "point.axis", say), or -1.
  static int run_of(const TableArray& bridge, const TableArray& axis, std::size_t i) noexcept {
    return bridge.byte(i) < 2 && axis.byte(i) < kDirections ? run_of(bridge.byte(i), axis.byte(i)) : -1;
  }
  static const char* invalid_rows(const ModeTable& t, std::size_t ends) noexcept;
  static const char* invalid_bands(const ModeTable& t, std::size_t modes) noexcept;
  /// Whether f and d hold n frequencies above 0 and decays that let each mode swing.
  static bool swings(const TableArray& f, const TableArray& d, std::size_t n) noexcept {
    for (std::size_t i = 0; i < n; ++i)
      if (!(f.number(i) > 0.0) || !std::isfinite(f.number(i)) || !(d.number(i) >= 0.0) ||
          !(d.number(i) / (2.0 * std::numbers::pi) < f.number(i)))
        return false;
    return true;
  }
  static bool finite(const TableArray& a) noexcept {
    for (std::size_t i = 0; i < a.rows; ++i)
      for (std::size_t j = 0; j < a.cols; ++j)
        if (!std::isfinite(a.number(i, j))) return false;
    return true;
  }

  /// One mode of the table for this rate: its step, by how much its weights grow so that it is at its level
  /// at resonance, and the same for a microphone's reading of its acceleration (full_board.hpp, step 2).
  struct Level {
    double port = 1.0, acceleration = 1.0;
  };
  static Status step_of(double freq_hz, double decay_per_s, double mass_kg, double fs, ModeRole role,
                        ModeCoeffs& c, Level& level) noexcept {
    // The table has a mode's frequency without its loss; the design wants the one at which it swings.
    const double lost = decay_per_s / (2.0 * std::numbers::pi);
    const double hz = std::sqrt((freq_hz - lost) * (freq_hz + lost));
    if (const Status s = design_resonant_mode(hz, decay_per_s, mass_kg, fs, role, c); s != Status::ok)
      return s;
    level = {};
    if (role == ModeRole::plain) {
      const double x = std::numbers::pi * hz / fs;
      level.port = std::sqrt(1.0 + 0.25 * c.stiffness / (c.mass * fs * fs));
      level.acceleration = x / std::sin(x);
    }
    return Status::ok;
  }

  void take_rows(const ModeTable& t) noexcept;
  Status take_modes(const ModeTable& t) noexcept;
  Status take_own(const ModeTable& t) noexcept;
  Status add_give(const ModeTable& t) noexcept;

  std::span<ModeCoeffs> mode_;             ///< per mode below the split
  std::span<double> more_;                 ///< per mode: what it gives too much at rest, for a weight of 1 [m/N]
  std::span<Band> band_;                   ///< per band
  std::span<double> pattern_weight_;       ///< band after band: [modes][patterns]
  std::span<double> row_weight_;           ///< band after band: [rows][patterns]
  std::span<double> point_weight_;         ///< run after run: [points][rows]
  std::span<ReadsFour> end_reads_;         ///< [2 S]
  std::span<ModeCoeffs> own_;              ///< per own mode: the broad ones, then the give modes
  std::span<double> own_weight_;           ///< [2 S][own modes]
  std::span<double> own_mic_;              ///< [mics][directions][keys][own modes] [Pa s^2/m]
  std::span<double> mic_accel_, mic_vel_;  ///< [mics][modes] [Pa s^2/m], [Pa s/m]
  std::span<double> scratch_;              ///< [strings of a key][modes], then the most patterns of a band
  Run run_[kRuns] = {};
  int rows_ = 0, points_ = 0, strings_ = 0, mics_ = 0;
  int first_[kKeys] = {}, count_[kKeys] = {};  ///< each key's first string, and how many it has
  double fs_ = 0.0;
  double left_out_ = 0.0, most_give_ = 0.0;  ///< see give_left_out()
  bool ready_ = false;
};

/// The live board seen from its rows, as BoardBlocks reads a board (BoardSource). It has no high-band
/// elements. Without the bands, so every mode on every row: for tests and for the comparison in time. The
/// board must outlive it.
class LiveRows {
 public:
  explicit LiveRows(const LiveBoard& b) noexcept : b_(b) {}
  [[nodiscard]] int modes() const noexcept { return b_.modes(); }
  [[nodiscard]] int rows() const noexcept { return b_.rows(); }
  [[nodiscard]] int mics() const noexcept { return b_.mics(); }
  [[nodiscard]] double fs_hz() const noexcept { return b_.fs(); }
  [[nodiscard]] ModeCoeffs mode(int n) const noexcept { return b_.mode(n); }
  [[nodiscard]] double weight(int i, int n) const noexcept { return b_.row_weight(i, n); }
  [[nodiscard]] double mic_acceleration(int j, int n) const noexcept { return b_.mic_acceleration(j, n); }
  [[nodiscard]] double mic_velocity(int j, int n) const noexcept { return b_.mic_velocity(j, n); }
  [[nodiscard]] int elements() const noexcept { return 0; }
  [[nodiscard]] RowElement element(int /*i*/) const noexcept { return {}; }

 private:
  const LiveBoard& b_;
};
static_assert(BoardSource<LiveRows>);

}  // namespace bdsm
