#pragma once
// -- Assemblies / LiveBoard: the soundboard for live playing, from its table to numbers at one sample rate --
// OBJECT:    the live board of ADR-0012 at one sample rate: every mode of the full board below the split
//            (10 kHz), in bands that move a few nodes each; how the shared points of the bridges read those
//            nodes, and each string's end the points; and for every key and direction the few modes of its
//            own that stand for all that lies above the split.
// INVARIANT: a string pushes and reads through one and the same numbers, so no table can make energy; at rest
//            a key's strings give way as the full board's do, but for the third direction of three strings
//            and for directions that would need a source of energy; every mode is at its level at its own
//            resonance. The object is not changed after init().
// ENFORCED:  test: test_live_board.cpp (a small board worked out by hand: the points, the modes' level, the
//            give at rest; what a damaged table does); structural (one weight for the push and the answer).
// SEE:       ADR-0012 3 and Appendix A.1 (the form, and why power is preserved); tables/mode_table.hpp (the
//            file); full_board.hpp (the board that this one stands for, and a mode's level);
//            live_blocks.hpp (its modes in time).
//
// The full board (full_board.hpp) has a pair of ports for every string and lets each push on every mode.
// But a bridge is a stiff bar: even at 10 kHz it moves as a wave some 10 cm long, and its strings stand 6 mm
// apart. So the live board knows the bridges' motion at some 170 shared points, and a string reads the smooth
// curve through the four points next to it. Slow modes bend the bridges even less, so each band of modes has
// a coarser row of its own, its nodes, which the points read in the same way:
//
//   speed of string end i      v_i = sum_j W_ij u_j  +  sum_m L_im l_m      four points; its key's own modes
//   speed of point j           u_j = sum_b sum_k P^b_jk x^b_k               four nodes of each band b
//   speed of node k of band b  x^b_k = sum_n G^b_nk nu_n                    all modes n of the band
//
// A push goes back through the same numbers: point j gets W_ij F_i, node k then P^b_jk f_j, mode n then
// G^b_nk e_k. So what the strings give is what the modes get, whatever the numbers are (ADR-0012 A.1).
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
// The rows. As on the full board, row s is string s up and down and row S + s across, S strings in all, in
// the table's order: key by key from the bass.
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

/// Where something reads a coarser row: four of its places with their weights, a place that is not used with
/// the weight 0.
struct ReadsFour {
  std::uint16_t at[4] = {};  ///< which places
  double weight[4] = {};     ///< and how much of each
};

/// One band of the live board's modes, as LiveBoard gives it: views into the board.
struct LiveBand {
  int first = 0;                      ///< its first mode
  int modes = 0;                      ///< how many it has
  int nodes = 0;                      ///< its nodes
  std::span<const double> weight;     ///< [modes][nodes]: a node's speed per speed of the mode (G)
  std::span<const ReadsFour> points;  ///< per shared point: the four nodes it reads (P)
};

/// The live board at one sample rate (the overview). Made in an arena, read by those who step it.
class LiveBoard {
 public:
  static constexpr int kKeys = kBoardDescriptionKeys;  ///< keys, A0 to C8
  static constexpr int kDirections = 2;                ///< of a string's end: up and down, and across
  static constexpr int kGiveModes = 2;                 ///< modes that carry what is missing at rest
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
  /// near the end of double's range. Any of them leaves the board not ready(). O(modes x nodes + strings x
  /// modes).
  Status init(Arena& arena, const ModeTable& t, double fs) noexcept;

  /// init() has succeeded (and no later one failed).
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// The sample rate it was made for [Hz].
  [[nodiscard]] double fs() const noexcept { return fs_; }

  // =========================================================================================================
  // Below the split
  // =========================================================================================================

  [[nodiscard]] int modes() const noexcept { return static_cast<int>(mode_.size()); }
  [[nodiscard]] int points() const noexcept { return points_; }
  [[nodiscard]] int bands() const noexcept { return static_cast<int>(band_.size()); }
  [[nodiscard]] int mics() const noexcept { return mics_; }
  /// Mode n's step at this rate.
  [[nodiscard]] const ModeCoeffs& mode(int n) const noexcept { return mode_[at(n)]; }
  /// Band b, its weights at this rate.
  [[nodiscard]] LiveBand band(int b) const noexcept {
    const Band& x = band_[at(b)];
    return {x.first, x.modes, x.nodes, node_weight_.subspan(x.start, at(x.modes) * at(x.nodes)),
            std::span<const ReadsFour>(point_reads_).subspan(at(b) * at(points_), at(points_))};
  }
  /// Point j's speed per speed of mode n: sum_k P_jk G_nk, for whoever wants the board without its bands.
  [[nodiscard]] double point_weight(int j, int n) const noexcept {
    const Band& x = band_of(n);
    const ReadsFour& r = point_reads_[at(static_cast<int>(&x - band_.data())) * at(points_) + at(j)];
    const double* g = &node_weight_[x.start + at(n - x.first) * at(x.nodes)];
    double s = 0.0;
    for (int k = 0; k < 4; ++k) s = fmadd(r.weight[k], g[r.at[k]], s);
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

  /// S, the strings of the table; the rows are 2 S (the overview).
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
  /// The points that row i reads and pushes (W).
  [[nodiscard]] const ReadsFour& reads(int i) const noexcept { return string_reads_[at(i)]; }
  /// The modes that each key has of its own for each direction: the broad ones, then the give modes.
  [[nodiscard]] int own_modes() const noexcept { return static_cast<int>(own_.size()); }
  /// Own mode m's step, the same for every key and direction.
  [[nodiscard]] const ModeCoeffs& own_mode(int m) const noexcept { return own_[at(m)]; }
  /// Row i's speed per speed of own mode m of its key and direction (L).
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
  /// Where a band's modes, nodes and weights lie.
  struct Band {
    int first = 0, modes = 0, nodes = 0;
    std::size_t start = 0;  ///< of its weights in node_weight_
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
  static constexpr int kMostBands = 64;  ///< more would be a mistake in the table
  [[nodiscard]] const Band& band_of(int n) const noexcept {
    std::size_t b = 0;
    while (n >= band_[b].first + band_[b].modes) ++b;
    return band_[b];
  }

  /// Whether `which` ([rows x 4] bytes, each below `places`) and `value` (as many finite numbers) say where
  /// rows read.
  static bool reads_ok(const TableArray& which, const TableArray& value, std::size_t rows,
                       std::size_t places) noexcept {
    if (which.first == nullptr || which.numbers || which.rows != rows || which.cols != 4 ||
        !value.is(rows, 4))
      return false;
    for (std::size_t i = 0; i < 4 * rows; ++i)
      if (which.byte(i) >= places || !std::isfinite(value.number(i / 4, i % 4))) return false;
    return true;
  }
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

  /// Copy where rows read out of the table.
  static void take(const TableArray& which, const TableArray& value, std::span<ReadsFour> out) noexcept {
    for (std::size_t i = 0; i < out.size(); ++i)
      for (std::size_t k = 0; k < 4; ++k) {
        out[i].at[k] = which.byte(4 * i + k);
        out[i].weight[k] = value.number(i, k);
      }
  }

  Status take_modes(const ModeTable& t) noexcept;
  Status take_own(const ModeTable& t) noexcept;
  Status add_give(const ModeTable& t) noexcept;

  std::span<ModeCoeffs> mode_;         ///< per mode below the split
  std::span<double> more_;             ///< per mode: what it gives too much at rest, for a weight of 1 [m/N]
  std::span<Band> band_;               ///< per band
  std::span<double> node_weight_;      ///< band after band: [modes][nodes]
  std::span<ReadsFour> point_reads_;   ///< [bands][points]
  std::span<ReadsFour> string_reads_;  ///< [2 S]
  std::span<ModeCoeffs> own_;          ///< per own mode: the broad ones, then the give modes
  std::span<double> own_weight_;       ///< [2 S][own modes]
  std::span<double> own_mic_;          ///< [mics][directions][keys][own modes] [Pa s^2/m]
  std::span<double> mic_accel_, mic_vel_;  ///< [mics][modes] [Pa s^2/m], [Pa s/m]
  std::span<double> scratch_;              ///< [strings of a key][modes]
  int points_ = 0, strings_ = 0, mics_ = 0;
  int first_[kKeys] = {}, count_[kKeys] = {};  ///< each key's first string, and how many it has
  double fs_ = 0.0;
  double left_out_ = 0.0, most_give_ = 0.0;  ///< see give_left_out()
  bool ready_ = false;
};

/// The live board seen from its shared points, as BoardBlocks reads a board (BoardSource): its rows are the
/// points, and it has no high-band elements. Without the bands, so every mode on every point: for tests and
/// for the comparison in time. The board must outlive it.
class LivePoints {
 public:
  explicit LivePoints(const LiveBoard& b) noexcept : b_(b) {}
  [[nodiscard]] int modes() const noexcept { return b_.modes(); }
  [[nodiscard]] int rows() const noexcept { return b_.points(); }
  [[nodiscard]] int mics() const noexcept { return b_.mics(); }
  [[nodiscard]] double fs_hz() const noexcept { return b_.fs(); }
  [[nodiscard]] ModeCoeffs mode(int n) const noexcept { return b_.mode(n); }
  [[nodiscard]] double weight(int i, int n) const noexcept { return b_.point_weight(i, n); }
  [[nodiscard]] double mic_acceleration(int j, int n) const noexcept { return b_.mic_acceleration(j, n); }
  [[nodiscard]] double mic_velocity(int j, int n) const noexcept { return b_.mic_velocity(j, n); }
  [[nodiscard]] int elements() const noexcept { return 0; }
  [[nodiscard]] RowElement element(int /*i*/) const noexcept { return {}; }

 private:
  const LiveBoard& b_;
};
static_assert(BoardSource<LivePoints>);

}  // namespace bdsm
