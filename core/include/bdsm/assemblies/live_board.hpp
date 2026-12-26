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
// Written out (LiveAtEveryString). Multiplied together, the three matrices give every mode a weight at every
// string's end, and the keys' own modes are modes like others that most strings don't feel. So a live board
// can be had as a full one with half its modes. That is of no use for playing, but a cluster steps it sample
// by sample as any board: for renders offline, and as what the form in blocks is held against.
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

  /// How many modes, all below the split.
  [[nodiscard]] int modes() const noexcept { return static_cast<int>(mode_.size()); }
  /// How many rows, in which strings and board meet.
  [[nodiscard]] int rows() const noexcept { return rows_; }
  /// How many bands of modes.
  [[nodiscard]] int bands() const noexcept { return static_cast<int>(band_.size()); }
  /// How many microphones the table has.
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
  /// Mode n as the design was given it.
  [[nodiscard]] const ModeGiven& given(int n) const noexcept { return given_[at(n)]; }
  /// Where microphone j stands [m]: x and y from the board's middle, z along its normal; three numbers.
  [[nodiscard]] const double* mic_place_m(int j) const noexcept { return mic_place_[j]; }
  /// What microphone j hears of mode n's acceleration [Pa s^2/m], for TwoAxisBridge::radiate's way of taking
  /// it (full_board.hpp, step 2).
  [[nodiscard]] double mic_acceleration(int j, int n) const noexcept {
    return mic_accel_[at(j) * mode_.size() + at(n)];
  }
  /// ... and of its speed [Pa s/m].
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
  /// How many points the strings read, on all runs together.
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
  /// End i's speed per speed of every mode below the split, through points, rows and patterns, into w:
  /// modes() numbers. O(rows x patterns + modes x patterns). It works in the board's own room, so not two at
  /// a time.
  void speeds_of_end(int i, double* w) const noexcept;
  /// The modes that each key has of its own for each direction: the broad ones, then the give modes.
  [[nodiscard]] int own_modes() const noexcept { return static_cast<int>(own_.size()); }
  /// Own mode m's step, the same for every key and direction.
  [[nodiscard]] const ModeCoeffs& own_mode(int m) const noexcept { return own_[at(m)]; }
  /// ... and as the design was given it.
  [[nodiscard]] const ModeGiven& own_given(int m) const noexcept { return given_[mode_.size() + at(m)]; }
  /// End i's speed per speed of own mode m of its key and direction (L).
  [[nodiscard]] double own_weight(int i, int m) const noexcept {
    return own_weight_[at(i) * own_.size() + at(m)];
  }
  /// What microphone j hears of the acceleration of own mode m of a key and direction [Pa s^2/m]. The give
  /// modes are silent.
  [[nodiscard]] double own_mic_acceleration(int j, int direction, int key, int m) const noexcept {
    return own_mic_[((at(j) * kDirections + at(direction)) * kKeys + at(key)) * own_.size() + at(m)];
  }

  /// The largest give at rest that was left out at any key [m/N]: the third direction of its strings, or one
  /// that would need a source of energy.
  [[nodiscard]] double give_left_out() const noexcept { return left_out_; }
  /// The largest that is missing in any direction of any key's strings [m/N], kept or not.
  [[nodiscard]] double most_give() const noexcept { return most_give_; }

 private:
  // =========================================================================================================
  // Reading the table
  // =========================================================================================================

  static constexpr int kMostBands = 64;           ///< more would be a mistake in the table
  static constexpr std::size_t kMostRows = 1024;  ///< the same; one for each string's end are some 470

  /// An array's name with a band's number in it, "band<b>.<what>": the table's names for the bands' arrays.
  struct Name {
    char text[48] = {};      ///< the letters
    std::size_t length = 0;  ///< how many
    /// The name of band b's array `what`, b < 100.
    Name(int b, std::string_view what) noexcept {
      add("band");
      if (b >= 10) text[length++] = static_cast<char>('0' + b / 10);
      text[length++] = static_cast<char>('0' + b % 10);
      add(".");
      add(what);
    }
    /// The name, for ModeTable::find.
    [[nodiscard]] std::string_view view() const noexcept { return {text, length}; }

   private:
    /// Put s at the end, as far as there is room.
    void add(std::string_view s) noexcept {
      for (const char c : s)
        if (length + 1 < sizeof(text)) text[length++] = c;
    }
  };

  /// The run of a bridge (0 bass, 1 treble) and a direction, in the table's order of the rows.
  static constexpr int run_of(int bridge, int direction) noexcept { return 2 * direction + bridge; }
  /// Which run place i of a pair of arrays belongs to ("point.bridge" and "point.axis", say), or -1.
  static int run_of(const TableArray& bridge, const TableArray& axis, std::size_t i) noexcept {
    return bridge.byte(i) < 2 && axis.byte(i) < kDirections ? run_of(bridge.byte(i), axis.byte(i)) : -1;
  }
  /// invalid_table_field() for the points and the rows, on which `ends` ends of strings stand.
  static const char* invalid_rows(const ModeTable& t, std::size_t ends) noexcept;
  /// invalid_table_field() for the bands of `modes` modes, after invalid_rows().
  static const char* invalid_bands(const ModeTable& t, std::size_t modes) noexcept;
  /// Whether f and d hold n frequencies above 0 and decays that let each mode swing.
  static bool swings(const TableArray& f, const TableArray& d, std::size_t n) noexcept {
    for (std::size_t i = 0; i < n; ++i) {
      if (!(f.number(i) > 0.0) || !std::isfinite(f.number(i))) return false;
      if (!(d.number(i) >= 0.0) || !(d.number(i) / (2.0 * std::numbers::pi) < f.number(i))) return false;
    }
    return true;
  }
  /// Whether every number of an array is one.
  static bool finite(const TableArray& a) noexcept {
    for (std::size_t i = 0; i < a.rows; ++i)
      for (std::size_t j = 0; j < a.cols; ++j)
        if (!std::isfinite(a.number(i, j))) return false;
    return true;
  }

  // =========================================================================================================
  // Building
  // =========================================================================================================

  /// How much of everything a table makes.
  struct Sizes {
    std::size_t modes = 0;     ///< below the split
    std::size_t bands = 0;     ///< of these modes
    std::size_t weights = 0;   ///< modes times patterns, over all bands
    std::size_t patterns = 0;  ///< over all bands
    std::size_t widest = 0;    ///< the most patterns of a band
    std::size_t rows = 0;      ///< where strings and board meet
    std::size_t points = 0;    ///< that the strings read
    std::size_t ends = 0;      ///< two for each string
    std::size_t own = 0;       ///< own modes of a key and direction, the give modes among them
    std::size_t mics = 0;      ///< microphones
  };
  /// The sizes of a table that invalid_table_field() has passed.
  static Sizes sizes(const ModeTable& t) noexcept;
  /// op(array, how many) for every array of the board: required_bytes() counts them, init() takes them.
  template <class Op>
  void each_array(const Sizes& z, Op&& op) noexcept {
    // The modes below the split, and their bands.
    op(mode_, z.modes), op(too_much_, z.modes), op(given_, z.modes + z.own);
    op(band_, z.bands), op(pattern_weight_, z.weights), op(row_weight_, z.rows * z.patterns);
    // The strings. The points of all runs on all rows are more than the runs' own; what is too much is
    // little.
    op(point_weight_, z.points * z.rows), op(end_reads_, z.ends);
    // The keys' own modes.
    op(own_, z.own), op(own_weight_, z.ends * z.own);
    op(own_mic_, z.mics * at(kDirections * kKeys) * z.own);
    // The microphones, and room to work in.
    op(mic_accel_, z.mics * z.modes), op(mic_vel_, z.mics * z.modes);
    op(scratch_, at(kMaxUnison) * z.modes + z.widest);
  }

  /// By how much a mode's weights grow so that it is at its level at resonance: at the strings, and where a
  /// microphone hears its acceleration (full_board.hpp, step 2).
  struct Level {
    double port = 1.0;          ///< at a string, and for a speed that is heard
    double acceleration = 1.0;  ///< for an acceleration that is heard
  };
  /// A mode m with its frequency as the table has it, without its loss: m made as the design wants it, with
  /// the one at which it swings; its step c at the rate fs, and its level. The status is mode_design.hpp's.
  static Status step_of(ModeGiven& m, double fs, ModeCoeffs& c, Level& level) noexcept {
    const double lost = m.decay_per_s / (2.0 * std::numbers::pi);
    m.freq_hz = std::sqrt((m.freq_hz - lost) * (m.freq_hz + lost));
    if (const Status s = design_resonant_mode(m.freq_hz, m.decay_per_s, m.mass_kg, fs, m.role, c);
        s != Status::ok)
      return s;
    level = {};
    if (m.role == ModeRole::plain) {
      const double x = std::numbers::pi * m.freq_hz / fs;
      level.port = std::sqrt(1.0 + 0.25 * c.stiffness / (c.mass * fs * fs));
      level.acceleration = x / std::sin(x);
    }
    return Status::ok;
  }

  /// Which strings a key has, and where each band's numbers lie.
  void take_places(const ModeTable& t) noexcept;
  /// The runs, their points' weights on the rows, and which points the strings' ends read.
  void take_rows(const ModeTable& t) noexcept;
  /// The modes below the split: their steps, their weights at their level, their give.
  Status take_modes(const ModeTable& t) noexcept;
  /// The keys' broad modes, and the step of the give modes.
  Status take_own(const ModeTable& t) noexcept;
  /// The give modes' weights, for every key and direction.
  Status add_give(const ModeTable& t) noexcept;
  /// The overview's `missing` between the `count` strings whose ends begin at `end`, whose speeds are in
  /// scratch_: count x count numbers. above: the table's row of give for them.
  void missing_give(const TableArray& give, std::size_t above, int end, int count,
                    double* missing) const noexcept;

  // =========================================================================================================
  // The board
  // =========================================================================================================

  /// Where a band's modes, patterns and weights lie.
  struct Band {
    int first = 0;          ///< its first mode
    int modes = 0;          ///< how many it has
    int patterns = 0;       ///< its patterns
    std::size_t start = 0;  ///< of its modes' weights in pattern_weight_
    std::size_t rows = 0;   ///< of its rows' weights in row_weight_
  };
  /// Where a run's rows, points and weights lie.
  struct Run {
    int row = 0;            ///< its first row
    int rows = 0;           ///< how many it has
    int point = 0;          ///< its first point
    int points = 0;         ///< how many it has
    std::size_t start = 0;  ///< of its points' weights in point_weight_
  };
  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// The band of mode n.
  [[nodiscard]] const Band& band_of(int n) const noexcept {
    std::size_t b = 0;
    while (n >= band_[b].first + band_[b].modes) ++b;
    return band_[b];
  }

  // The modes below the split.
  std::span<ModeCoeffs> mode_;        ///< per mode: its step
  std::span<double> too_much_;        ///< per mode: what it gives too much at rest, for a weight of 1 [m/N]
  std::span<ModeGiven> given_;        ///< per mode, then per own mode: what its step was made from
  std::span<Band> band_;              ///< per band
  std::span<double> pattern_weight_;  ///< band after band: [modes][patterns]
  std::span<double> row_weight_;      ///< band after band: [rows][patterns]
  std::span<double> mic_accel_, mic_vel_;  ///< [mics][modes] [Pa s^2/m], [Pa s/m]
  // The strings on their bridges.
  std::span<double> point_weight_;             ///< run after run: [points][rows]
  std::span<ReadsFour> end_reads_;             ///< [2 S]
  Run run_[kRuns] = {};                        ///< the runs
  int first_[kKeys] = {}, count_[kKeys] = {};  ///< each key's first string, and how many it has
  // The keys' own modes.
  std::span<ModeCoeffs> own_;                ///< per own mode: the broad ones, then the give modes
  std::span<double> own_weight_;             ///< [2 S][own modes]
  std::span<double> own_mic_;                ///< [mics][directions][keys][own modes] [Pa s^2/m]
  double left_out_ = 0.0, most_give_ = 0.0;  ///< see give_left_out() and most_give()
  double mic_place_[kMaxBoardMics][3] = {};  ///< the microphones' places [m]
  // Sizes, the rate, and room for init().
  int rows_ = 0, points_ = 0, strings_ = 0, mics_ = 0;
  double fs_ = 0.0;
  std::span<double> scratch_;  ///< [strings of a key][modes], then the most patterns of a band
  bool ready_ = false;
};

/// The live board seen from its rows, as BoardBlocks reads a board (BoardSource). It has no high-band
/// elements. Without the bands, so every mode on every row: for tests and for the comparison in time. The
/// board must outlive it.
class LiveRows {
 public:
  /// The rows of board b, which is ready().
  explicit LiveRows(const LiveBoard& b) noexcept : board_(b) {}
  /// BoardSource: the board's modes ...
  [[nodiscard]] int modes() const noexcept { return board_.modes(); }
  /// ... its rows ...
  [[nodiscard]] int rows() const noexcept { return board_.rows(); }
  /// ... and its microphones.
  [[nodiscard]] int mics() const noexcept { return board_.mics(); }
  /// BoardSource: the sample rate [Hz].
  [[nodiscard]] double fs_hz() const noexcept { return board_.fs(); }
  /// BoardSource: mode n's step.
  [[nodiscard]] ModeCoeffs mode(int n) const noexcept { return board_.mode(n); }
  /// BoardSource: row i's speed per speed of mode n.
  [[nodiscard]] double weight(int i, int n) const noexcept { return board_.row_weight(i, n); }
  /// BoardSource: what microphone j hears of mode n's acceleration ...
  [[nodiscard]] double mic_acceleration(int j, int n) const noexcept { return board_.mic_acceleration(j, n); }
  /// ... and of its speed.
  [[nodiscard]] double mic_velocity(int j, int n) const noexcept { return board_.mic_velocity(j, n); }
  /// BoardSource: no high-band elements.
  [[nodiscard]] int elements() const noexcept { return 0; }
  /// BoardSource: element i, never asked for.
  [[nodiscard]] RowElement element(int /*i*/) const noexcept { return {}; }

 private:
  const LiveBoard& board_;
};
static_assert(BoardSource<LiveRows>);

/// The live board with every mode at every string (the overview, "Written out"), as FullBoard::init_from
/// takes one. First come the modes below the split; then the keys' own, the present keys' one after the
/// other, each with its modes up and down and then those across. The board must outlive it, and nobody else
/// may use speeds_of_end() meanwhile.
class LiveAtEveryString {
 public:
  /// The strings of board b, which is ready().
  explicit LiveAtEveryString(const LiveBoard& b) noexcept : board_(b) {
    for (int k = 0; k < LiveBoard::kKeys; ++k)
      if (b.strings_of_key(k) > 0) key_[keys_++] = k;
  }
  /// GivenBoard: the sample rate [Hz].
  [[nodiscard]] double fs() const noexcept { return board_.fs(); }
  /// GivenBoard: the table's strings ...
  [[nodiscard]] int strings() const noexcept { return board_.strings(); }
  /// ... and which one belongs to a key.
  [[nodiscard]] int string_of(int note, int unison) const noexcept { return board_.string_of(note, unison); }
  /// GivenBoard: the modes below the split and all keys' own.
  [[nodiscard]] int modes() const noexcept {
    return board_.modes() + keys_ * LiveBoard::kDirections * board_.own_modes();
  }
  /// GivenBoard: mode n.
  [[nodiscard]] ModeGiven mode(int n) const noexcept {
    return n < board_.modes() ? board_.given(n) : board_.own_given(own_of(n).mode);
  }
  /// GivenBoard: the weights of end i, own modes of other keys and of the other direction 0.
  void weights(int i, double* w) const noexcept {
    board_.speeds_of_end(i, w);
    for (int n = board_.modes(); n < modes(); ++n) {
      const Own o = own_of(n);
      const int first = o.direction * strings() + string_of(kBoardDescriptionLowNote + o.key, 0);
      w[n] = i >= first && i < first + board_.strings_of_key(o.key) ? board_.own_weight(i, o.mode) : 0.0;
    }
  }
  /// GivenBoard: the microphones.
  [[nodiscard]] int mics() const noexcept { return board_.mics(); }
  /// GivenBoard: where one stands [m] ...
  [[nodiscard]] const double* mic_place_m(int j) const noexcept { return board_.mic_place_m(j); }
  /// ... what it hears of mode n's acceleration ...
  [[nodiscard]] double mic_acceleration(int j, int n) const noexcept {
    if (n < board_.modes()) return board_.mic_acceleration(j, n);
    const Own o = own_of(n);
    return board_.own_mic_acceleration(j, o.direction, o.key, o.mode);
  }
  /// ... and of its speed: nothing of an own mode's.
  [[nodiscard]] double mic_velocity(int j, int n) const noexcept {
    return n < board_.modes() ? board_.mic_velocity(j, n) : 0.0;
  }

 private:
  /// Whose own mode a mode is.
  struct Own {
    int key = 0, direction = 0;  ///< of a key (0 is A0) and of a direction
    int mode = 0;                ///< which of its own modes
  };
  /// ... mode n, above the split.
  [[nodiscard]] Own own_of(int n) const noexcept {
    const int own = board_.own_modes(), i = n - board_.modes(), set = i / own;
    return {key_[set / LiveBoard::kDirections], set % LiveBoard::kDirections, i % own};
  }

  const LiveBoard& board_;
  int key_[LiveBoard::kKeys] = {};  ///< the keys that have strings
  int keys_ = 0;                    ///< how many
};
static_assert(GivenBoard<LiveAtEveryString>);

}  // namespace bdsm
