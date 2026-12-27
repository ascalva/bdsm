#pragma once
// -- Tables / LoopTable: the full soundboard's numbers for blocks of 32 samples, from a .bdsmt file ---------
// OBJECT:    a view of one block table: how many points, bands, modes and microphones the full board has when
//            it goes from block to block, and where in the file the numbers of each lie.
// INVARIANT: open() accepts only a table that has every array of LoopArrays, in shapes that belong together,
//            with finite numbers, symmetric where the board's answers are, with nothing in the columns that
//            nobody plays, and with indices that point inside. What is played in single precision is the
//            same number as a float. So whoever copies the numbers out needs no checks of his own. The
//            table is neither changed nor kept: the caller's bytes must outlive the view.
// ENFORCED:  test: test_loop_table.cpp (tables that the Python tool made, their parts put together again; and
//            the same with every array left out, cut short, or given a number that cannot be).
// SEE:       tools/bdsmtools/blocks/table.py (the writer; every array with its unit and meaning) and play.py
//            beside it (what each is used for, in forty lines); mode_table.hpp (the file's layout);
//            assemblies/full_board.hpp (the same board, stepped sample by sample).
//
// The full soundboard has some 8,000 modes, and each of the 236 strings meets it with the two directions of
// its end: 472 rows. Stepped sample by sample every row pushes every mode. Over 32 samples at once it can be
// had with a fraction of the work, and every mode that is played keeps its frequency and its decay. (Those
// above a table's last band are part of its spring: no string has a partial up there.) The Python tool finds
// the numbers for that; this file knows how they are ordered:
//
//   row      one direction of one string's end. Row s is string s up and down, row S + s the same string
//            across, S strings in all, key by key from the bass.
//   point    the bridges are stiff bars, so some 180 places along them carry the motion of all rows. A row
//            reads four points of its bridge, in rising order, and pushes them by the same weights.
//   band     modes of 1.8 kHz. They bend the bridges in some 100 patterns, and in time, over a block, in 12.
//   narrow   300 Hz of a band. Its modes run so much alike for 32 samples that 6 or 8 mixtures of the band's
//   band     patterns in time are enough.
//   mode     its state after a block from the one before, and how the narrow band's patterns push that state
//            and show it.
//   spring   everything above the last mode gives way as a spring does. One matrix over the points says how
//            much; and what a string's pin gives way by itself, which no point can carry, is a small matrix
//            for each key. The microphones hear of it what each row's force makes of it.
//
// And for the forces of the block itself, `lags`: how the points move l = 0 .. 31 samples after a push,
// modes, spring and all. With it the loop between strings and board is closed (who plays the board does that;
// the table knows nothing of strings but where they stand).
//
// A table holds for one sample rate, rate_hz(), and for no other.
//
// How the numbers are read. The view hands out TableArrays, whose number(i, j) copies one number out of the
// file. Those marked (f) below are played in single precision; the file has them as doubles that lose nothing
// as floats, and a table where one would is refused: the proof that the board gives no energy was made for
// the numbers in the file.
//
// Plan time only: nothing here is for the audio thread, and nothing allocates. Not here: how a block goes
// (the board's own class), and which strings the piano has. Nor does this file read what the table says of
// itself to people and tools: where its points stand, and from where to where its bands go.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

#include "bdsm/config.hpp"
#include "bdsm/tables/mode_table.hpp"

namespace bdsm {

/// How the spring's answer to a force goes on from sample to sample. `spring_lags` says how much faster a
/// mode of the spring moves l samples after 1 N. It swings and dies away as any mode does, so from the second
/// sample on each number follows from the two before it; and its resistance leaves a speed behind that turns
/// its sign in every sample:
///
///     lags(l) = x(l) + resistance (-1)^l  for l > 0,      x(l) = turn x(l - 1) - fade x(l - 2)  for l > 2
///
/// So what all forces of a block so far do in a sample is a few numbers carried along, and no sum over them.
struct LoopSpring {
  double now = 0.0;         ///< lags(0): what a force does in its own sample [m/(N s)]
  double first = 0.0;       ///< x(1)
  double second = 0.0;      ///< x(2) - turn x(1)
  double turn = 0.0;        ///< [1]
  double fade = 0.0;        ///< [1]
  double resistance = 0.0;  ///< [m/(N s)]
};

/// How many of everything a block table has (the overview's words).
struct LoopCounts {
  int strings = 0;     ///< S
  int directions = 0;  ///< of a string's end: up and down, across, and perhaps a third
  int points = 0;      ///< P, a multiple of 8
  int bands = 0;       ///< B
  int narrow = 0;      ///< narrow bands, over all bands
  int modes = 0;       ///< N
  int mics = 0;        ///< M, microphones
  /// The rows: every string's end in every direction.
  [[nodiscard]] int rows() const noexcept { return strings * directions; }
};

/// One band of modes.
struct LoopBand {
  int first = 0;            ///< its first mode
  int modes = 0;            ///< how many it has
  int patterns = 0;         ///< r, in how many patterns they bend the bridges
  int first_narrow = 0;     ///< its first narrow band
  int narrow = 0;           ///< and how many it has
  TableArray point_weight;  ///< [P][r] (f): how each point moves with a pattern
  TableArray mode_weight;   ///< [modes][r] (f): how much of each pattern a mode has [kg^-1/2]
};

/// One narrow band.
struct LoopNarrow {
  int band = 0;      ///< the band that it lies in
  int first = 0;     ///< its first mode
  int modes = 0;     ///< how many it has
  int patterns = 0;  ///< t, its patterns in time: 6 or 8
};

/// Where the numbers of a block table lie. N modes, P points, S strings, B bands, J narrow bands, M
/// microphones, K = 32 samples; T is the time of a sample.
struct LoopArrays {
  // The rows.
  TableArray point;         ///< [rows][4], bytes: the points that a row reads, rising
  TableArray point_weight;  ///< [rows][4]: and by what numbers; its force goes in by the same
  TableArray own_spring;    ///< [rows][3]: how a row gives under a force on string 0, 1, 2 of its key in the
                            ///< same direction [1/kg]; 0 where there is no such string
  TableArray arc_m;         ///< [S]: where a string stands along its bridge [m]
  // Patterns in time, band below band and narrow band below narrow band.
  TableArray time_in;   ///< [B K][12]: a band's patterns of the 32 forces of a block
  TableArray time_out;  ///< [B (K + 2)][12]: of the speeds at the 33 edges of its samples and, last, of the
                        ///< place at its start over K T
  TableArray mix_in;    ///< [J 12][8]: a narrow band's patterns, made of its band's; columns from t on are 0
  TableArray mix_out;   ///< [J 12][8]: the same for what comes out, zeros too
  // The modes, for unit mass. Their state is (Omega q, v), and |state|^2 / 2 is their energy [J].
  TableArray freq_hz;      ///< [N], as in the whole board's table
  TableArray decay_per_s;  ///< [N], the same
  TableArray block_step;   ///< [N][4]: the state after a block from the one before, row by row
  TableArray turn_per_s;   ///< [N]: Omega
  TableArray into;         ///< [N][16] (f): how the patterns in time push Omega q (8 numbers) and v
                           ///< (8) [m/(N s)]; from its narrow band's t on both have zeros
  TableArray out;          ///< [N][16] (f): with which patterns these two are seen, laid out alike
  TableArray course;       ///< [N][33] (f): the change of speed 0 .. 31 samples after 1 N, and the speed
                           ///< at a block's start under forces of 1 N that change their sign every
                           ///< sample
  TableArray resistance;   ///< [N]: what of `lags` is this mode's resistance [T]
  TableArray hear_acceleration;  ///< [N]: a microphone's number for the whole board's mode, times this
  TableArray hear_velocity;      ///< [N]: the same for what it hears of the mode's speed
  // The microphones.
  TableArray mic_place_m;           ///< [M][3]
  TableArray mic_distance_m;        ///< [M]
  TableArray mic_acceleration;      ///< [M][N]: pressure per change of speed over T [Pa s^2/m]
  TableArray mic_velocity;          ///< [M][N]: and per mean speed of a sample [Pa s/m]
  TableArray mic_row_acceleration;  ///< [M][rows]: the same for what each row's force makes of the spring,
  TableArray mic_row_velocity;      ///< as if it pushed one mode of the spring's step, of 1 kg, by itself
  // The spring: modes that all take one step.
  TableArray spring_points;    ///< [P][P] (f): what the points have of them [1/kg]; symmetric
  TableArray spring_time_in;   ///< [K][2]: their patterns in time, in ...
  TableArray spring_time_out;  ///< [K + 2][2]: ... and out
  TableArray spring_into;      ///< [2][2]: state x pattern [m/(N s)]
  TableArray spring_out;       ///< [2][2]: the same for how it is seen
  TableArray spring_step;      ///< [2][2]: the state after a block
  TableArray spring_lags;     ///< [K]: change of speed l samples after 1 N, for 1 kg, its resistance included
  LoopSpring spring_in_time;  ///< the same lags, one from the other
  double spring_turn_per_s = 0.0;     ///< Omega
  double spring_resistance = 0.0;     ///< [T]
  double spring_rest_m = 0.0;         ///< the place under a steady force of 1 N
  double spring_swing_m_per_s = 0.0;  ///< the speed at a block's start under 1 N that swings
  // All of the board, as the points have it. All symmetric.
  TableArray lags;   ///< [K P][P]: change of speed l samples after a force [m/(N s)], lag below lag
  TableArray rest;   ///< [P][P]: the place under steady forces [m/N]
  TableArray swing;  ///< [P][P]: the speed at a block's start under swinging ones [m/(N s)]
  TableArray point_resistance;  ///< [P][P]: what of `lags` is resistance [m/(N s)]
};

/// A block table in the caller's memory, checked (the overview). A value: copy it freely, as long as the
/// file's bytes stay.
class LoopTable {
 public:
  static constexpr int kBlock = 32;           ///< K, samples in a block
  static constexpr int kEdges = kBlock + 2;   ///< rows of time_out: the edges of its samples, and the place
  static constexpr int kTimePatterns = 12;    ///< in time, of a band
  static constexpr int kMostNarrow = 8;       ///< in time, that a narrow band has room for
  static constexpr int kReads = 4;            ///< points that a row reads
  static constexpr int kUnison = 3;           ///< strings that a key may have
  static constexpr int kPointGroup = 8;       ///< the points come in groups of so many
  static constexpr int kMostPoints = 248;     ///< a point's number is a byte
  static constexpr int kMostBands = 64;       ///< more would be a mistake in the table
  static constexpr int kMostModes = 1 << 20;  ///< and so would these, or as many microphones
  static constexpr int kKeys = 88;            ///< keys, A0 to C8
  static constexpr int kLowNote = 21;         ///< the MIDI note of the first
  /// How well LoopSpring has to give back the spring's lags, as a part of the largest. The tables made so far
  /// come to 3e-14.
  static constexpr double kLagsExact = 1e-11;

  /// Whether the table is one for blocks, and not a whole or a live board's.
  [[nodiscard]] static bool is_loop(const ModeTable& t) noexcept {
    return t.find("block.samples").first != nullptr;
  }

  /// View the table. invalid_argument, and an empty view, unless everything is there and belongs together;
  /// then invalid_field() names the first array that is wrong. O(the table).
  Status open(const ModeTable& t) noexcept {
    *this = LoopTable{};
    invalid_ = look(t);
    if (invalid_ == nullptr) return Status::ok;
    const char* const wrong = invalid_;
    *this = LoopTable{};
    invalid_ = wrong;
    return Status::invalid_argument;
  }
  /// After open(): the first array that is missing, of the wrong shape or holds what cannot be; or nullptr.
  [[nodiscard]] const char* invalid_field() const noexcept { return invalid_; }

  /// How many of everything there are; all 0 before open().
  [[nodiscard]] const LoopCounts& counts() const noexcept { return counts_; }
  /// The one sample rate that the numbers hold for [Hz].
  [[nodiscard]] double rate_hz() const noexcept { return rate_hz_; }
  /// Where the numbers lie.
  [[nodiscard]] const LoopArrays& arrays() const noexcept { return arrays_; }
  /// Band b (b < counts().bands, unchecked).
  [[nodiscard]] const LoopBand& band(int b) const noexcept { return band_[b]; }
  /// Narrow band j (j < counts().narrow, unchecked).
  [[nodiscard]] LoopNarrow narrow(int j) const noexcept {
    const int first = whole(narrow_first_, j);
    return {narrow_band_.byte(at(j)), first, whole(narrow_first_, j + 1) - first,
            narrow_patterns_.byte(at(j))};
  }

  // -- The strings: which piano the table belongs to --------------------------------------------------------

  /// The MIDI note of string s (s < counts().strings, unchecked).
  [[nodiscard]] int note(int s) const noexcept { return note_.byte(at(s)); }
  /// Which string of its key it is: 0 is the one nearest the bass.
  [[nodiscard]] int unison(int s) const noexcept { return unison_.byte(at(s)); }
  /// The bridge that it stands on: 0 the bass bridge, 1 the treble bridge.
  [[nodiscard]] int bridge(int s) const noexcept { return bridge_.byte(at(s)); }
  /// How many strings the key of this note has: 0 for a key that the table does not know. A piano can play
  /// on the board if it has as many on every key.
  [[nodiscard]] int strings_of(int note) const noexcept {
    const int key = note - kLowNote;
    return key < 0 || key >= kKeys ? 0 : count_[key];
  }
  /// A key's string `unison`, or -1 if there is none.
  [[nodiscard]] int string_of(int note, int unison) const noexcept {
    return unison < 0 || unison >= strings_of(note) ? -1 : first_[note - kLowNote] + unison;
  }

 private:
  // =========================================================================================================
  // Looking at the table
  // =========================================================================================================

  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Entry i of an array of whole numbers, which look() has passed.
  static int whole(const TableArray& a, int i) noexcept { return static_cast<int>(a.number(at(i))); }

  /// Whether a has r x c bytes.
  static bool bytes(const TableArray& a, std::size_t r, std::size_t c) noexcept {
    return a.first != nullptr && !a.numbers && a.rows == r && a.cols == c;
  }
  /// Whether every number of a is one.
  static bool finite(const TableArray& a) noexcept {
    for (std::size_t i = 0; i < a.rows; ++i)
      for (std::size_t j = 0; j < a.cols; ++j)
        if (!std::isfinite(a.number(i, j))) return false;
    return true;
  }
  /// Whether no number of a changes when it is made a float.
  static bool singles(const TableArray& a) noexcept {
    for (std::size_t i = 0; i < a.rows; ++i)
      for (std::size_t j = 0; j < a.cols; ++j) {
        // One that is too large for a float must not get that far: the conversion would be undefined.
        const double x = a.number(i, j);
        if (std::fabs(x) > static_cast<double>(std::numeric_limits<float>::max())) return false;
        if (static_cast<double>(static_cast<float>(x)) != x) return false;
      }
    return true;
  }
  /// Whether a has zeros in the columns from .. to - 1 of the rows row .. row + rows - 1.
  static bool zeros(const TableArray& a, std::size_t row, std::size_t rows, std::size_t from,
                    std::size_t to) noexcept {
    for (std::size_t i = row; i < row + rows; ++i)
      for (std::size_t j = from; j < to; ++j)
        if (a.number(i, j) != 0.0) return false;
    return true;
  }
  /// Whether a holds matrices of a.cols columns, one below the other, that are their own mirror images bit
  /// for bit: half of each is played for both halves.
  static bool symmetric(const TableArray& a) noexcept {
    for (std::size_t first = 0; first < a.rows; first += a.cols)
      for (std::size_t i = 0; i < a.cols; ++i)
        for (std::size_t j = 0; j < i; ++j)
          if (a.number(first + i, j) != a.number(first + j, i)) return false;
    return true;
  }
  /// Whether a holds n + 1 whole numbers that rise from 0 to `end`: the first of each of n parts, and the
  /// end.
  static bool parts(const TableArray& a, std::size_t end) noexcept {
    if (a.first == nullptr || !a.numbers || a.cols != 1 || a.rows < 2) return false;
    double before = -1.0;
    for (std::size_t i = 0; i < a.rows; ++i) {
      const double x = a.number(i);
      if (!(x > before) || x != std::floor(x)) return false;
      before = x;
    }
    return a.number(0) == 0.0 && before == static_cast<double>(end);
  }

  /// "band<b>.<what>", the name of an array of band b < 100, for ModeTable::find.
  struct BandName {
    char text[32] = {};      ///< the letters
    std::size_t length = 0;  ///< how many
    /// The name of band b's array `what`.
    BandName(int b, std::string_view what) noexcept {
      add("band");
      if (b >= 10) text[length++] = static_cast<char>('0' + b / 10);
      text[length++] = static_cast<char>('0' + b % 10);
      add(".");
      add(what);
    }
    /// The name.
    [[nodiscard]] std::string_view view() const noexcept { return {text, length}; }

   private:
    /// Put s at the end, as far as there is room.
    void add(std::string_view s) noexcept {
      for (const char c : s)
        if (length + 1 < sizeof(text)) text[length++] = c;
    }
  };

  /// Take the array `name` of r x c finite numbers into `to`: nullptr, or the name if it is not that.
  static const char* take(const ModeTable& t, const char* name, std::size_t r, std::size_t c,
                          TableArray& to) noexcept {
    to = t.find(name);
    return to.is(r, c) && finite(to) ? nullptr : name;
  }
  /// The same for numbers that are played as floats.
  static const char* take_singles(const ModeTable& t, const char* name, std::size_t r, std::size_t c,
                                  TableArray& to) noexcept {
    const char* const wrong = take(t, name, r, c, to);
    return wrong != nullptr || singles(to) ? wrong : name;
  }
  /// The same for matrices of c x c numbers, r / c of them one below the other, that are symmetric.
  static const char* take_symmetric(const ModeTable& t, const char* name, std::size_t r, std::size_t c,
                                    TableArray& to) noexcept {
    const char* const wrong = take(t, name, r, c, to);
    return wrong != nullptr || symmetric(to) ? wrong : name;
  }

  /// Fills the view from t, part by part; the name of the first array that is wrong, or nullptr.
  const char* look(const ModeTable& t) noexcept {
    const TableArray samples = t.find("block.samples"), rate = t.find("block.rate_hz");
    if (!samples.is(1, 1) || samples.number(0) != kBlock) return "block.samples";
    if (!rate.is(1, 1) || !std::isfinite(rate.number(0)) || !(rate.number(0) > 0.0)) return "block.rate_hz";
    rate_hz_ = rate.number(0);
    if (const char* wrong = look_at_strings(t)) return wrong;
    if (const char* wrong = look_at_rows(t)) return wrong;
    if (const char* wrong = look_at_bands(t)) return wrong;
    if (const char* wrong = look_at_modes(t)) return wrong;
    return look_at_the_rest(t);
  }

  /// The strings: key by key from the bass, each key's own in order and at most kUnison of them.
  const char* look_at_strings(const ModeTable& t) noexcept {
    note_ = t.find("string.note"), unison_ = t.find("string.unison"), bridge_ = t.find("string.bridge");
    const std::size_t S = note_.rows;
    if (S == 0 || S > at(kKeys * kUnison) || !note_.is_bytes(S)) return "string.note";
    if (!unison_.is_bytes(S)) return "string.unison";
    if (!bridge_.is_bytes(S)) return "string.bridge";
    for (std::size_t s = 0; s < S; ++s) {
      const int key = note_.byte(s) - kLowNote;
      if (key < 0 || key >= kKeys || (s > 0 && note_.byte(s) < note_.byte(s - 1))) return "string.note";
      if (count_[key] == 0) first_[key] = static_cast<int>(s);
      if (unison_.byte(s) != count_[key] || ++count_[key] > kUnison) return "string.unison";
      if (bridge_.byte(s) > 1) return "string.bridge";
    }
    counts_.strings = static_cast<int>(S);
    return take(t, "string.arc_m", S, 1, arrays_.arc_m);
  }

  /// The points, and what every row reads of them.
  const char* look_at_rows(const ModeTable& t) noexcept {
    const std::size_t P = t.find("point.rest").rows, S = at(counts_.strings);
    if (P == 0 || P > at(kMostPoints) || P % at(kPointGroup) != 0) return "point.rest";
    counts_.points = static_cast<int>(P);
    TableArray& point = arrays_.point;
    point = t.find("row.point");
    const std::size_t R = point.rows;
    if ((R != 2 * S && R != 3 * S) || !bytes(point, R, at(kReads))) return "row.point";
    counts_.directions = static_cast<int>(R / S);
    for (std::size_t i = 0; i < R * at(kReads); ++i) {
      const bool rises = i % at(kReads) == 0 || point.byte(i) > point.byte(i - 1);
      if (point.byte(i) >= P || !rises) return "row.point";
    }
    if (const char* wrong = take(t, "row.point_weight", R, at(kReads), arrays_.point_weight)) return wrong;
    if (const char* wrong = take(t, "row.own_spring", R, at(kUnison), arrays_.own_spring)) return wrong;
    // What a string gives under a force on another of its key, that one gives under a force on it.
    for (int r = 0; r < counts_.rows(); ++r) {
      const int s = r % counts_.strings;
      const int u = unison(s), first = r - u, strings = strings_of(note(s));
      for (int w = 0; w < kUnison; ++w) {
        const double mirrored = w < strings ? arrays_.own_spring.number(at(first + w), at(u)) : 0.0;
        if (arrays_.own_spring.number(at(r), at(w)) != mirrored) return "row.own_spring";
      }
    }
    return nullptr;
  }

  /// The bands, their patterns along the bridges and in time, and the narrow bands in them.
  const char* look_at_bands(const ModeTable& t) noexcept {
    const TableArray first = t.find("band.first_mode"), patterns = t.find("band.patterns");
    // The file's directory may say anything of how long an array is; one with numbers lies in the file.
    const std::size_t N = t.find("mode.freq_hz").rows, P = at(counts_.points);
    if (N == 0 || N > at(kMostModes) || !t.find("mode.freq_hz").is(N, 1)) return "mode.freq_hz";
    if (!parts(first, N) || first.rows > at(kMostBands) + 1) return "band.first_mode";
    const std::size_t B = first.rows - 1;
    counts_.modes = static_cast<int>(N), counts_.bands = static_cast<int>(B);
    if (!patterns.is(B, 1)) return "band.patterns";
    narrow_first_ = t.find("narrow.first_mode");
    if (!parts(narrow_first_, N)) return "narrow.first_mode";
    const std::size_t J = narrow_first_.rows - 1;
    counts_.narrow = static_cast<int>(J);
    narrow_band_ = t.find("narrow.band"), narrow_patterns_ = t.find("narrow.patterns");
    if (!narrow_band_.is_bytes(J)) return "narrow.band";
    if (!narrow_patterns_.is_bytes(J)) return "narrow.patterns";
    for (std::size_t b = 0; b < B; ++b) {
      LoopBand& x = band_[b];
      const double r = patterns.number(b);
      if (!(r >= 1.0) || r > static_cast<double>(P) || r != std::floor(r)) return "band.patterns";
      x.patterns = static_cast<int>(r);
      x.first = static_cast<int>(first.number(b));
      x.modes = static_cast<int>(first.number(b + 1)) - x.first;
      x.point_weight = t.find(BandName(static_cast<int>(b), "point_weight").view());
      x.mode_weight = t.find(BandName(static_cast<int>(b), "mode_weight").view());
      if (!x.point_weight.is(P, at(x.patterns)) || !finite(x.point_weight) || !singles(x.point_weight))
        return "band<b>.point_weight";
      if (!x.mode_weight.is(at(x.modes), at(x.patterns)) || !finite(x.mode_weight) || !singles(x.mode_weight))
        return "band<b>.mode_weight";
    }
    // Every narrow band lies in one band, and those of a band follow each other: with both kinds of parts
    // rising from 0 to N, it is enough that each narrow band's modes are in the band it names.
    for (int j = 0; j < counts_.narrow; ++j) {
      const LoopNarrow n = narrow(j);
      if (n.band >= counts_.bands || (j > 0 && n.band < narrow(j - 1).band)) return "narrow.band";
      LoopBand& x = band_[n.band];
      if (n.first < x.first || n.first + n.modes > x.first + x.modes) return "narrow.first_mode";
      if (n.patterns != 6 && n.patterns != kMostNarrow) return "narrow.patterns";
      if (x.narrow++ == 0) x.first_narrow = j;
    }
    LoopArrays& a = arrays_;
    constexpr std::size_t W = kTimePatterns, Q = kMostNarrow;
    if (const char* wrong = take(t, "band.time_in", B * at(kBlock), W, a.time_in)) return wrong;
    if (const char* wrong = take(t, "band.time_out", B * at(kEdges), W, a.time_out)) return wrong;
    if (const char* wrong = take(t, "narrow.mix_in", J * W, Q, a.mix_in)) return wrong;
    if (const char* wrong = take(t, "narrow.mix_out", J * W, Q, a.mix_out)) return wrong;
    for (std::size_t j = 0; j < J; ++j) {
      const std::size_t used = narrow_patterns_.byte(j);
      if (!zeros(a.mix_in, j * W, W, used, Q)) return "narrow.mix_in";
      if (!zeros(a.mix_out, j * W, W, used, Q)) return "narrow.mix_out";
    }
    return nullptr;
  }

  /// The modes, and what the microphones hear of them.
  const char* look_at_modes(const ModeTable& t) noexcept {
    LoopArrays& a = arrays_;
    const std::size_t N = at(counts_.modes), M = t.find("mic.distance_m").rows;
    if (M > at(kMostModes)) return "mic.distance_m";
    counts_.mics = static_cast<int>(M);
    constexpr std::size_t Q = 2 * kMostNarrow;
    if (const char* wrong = take(t, "mode.freq_hz", N, 1, a.freq_hz)) return wrong;
    if (const char* wrong = take(t, "mode.decay_per_s", N, 1, a.decay_per_s)) return wrong;
    if (const char* wrong = take(t, "mode.block_step", N, 4, a.block_step)) return wrong;
    if (const char* wrong = take(t, "mode.turn_per_s", N, 1, a.turn_per_s)) return wrong;
    if (const char* wrong = take_singles(t, "mode.into", N, Q, a.into)) return wrong;
    if (const char* wrong = take_singles(t, "mode.out", N, Q, a.out)) return wrong;
    for (int j = 0; j < counts_.narrow; ++j) {
      const LoopNarrow n = narrow(j);
      for (const std::size_t state : {at(0), at(kMostNarrow)}) {
        const std::size_t from = state + at(n.patterns), to = state + at(kMostNarrow);
        if (!zeros(a.into, at(n.first), at(n.modes), from, to)) return "mode.into";
        if (!zeros(a.out, at(n.first), at(n.modes), from, to)) return "mode.out";
      }
    }
    if (const char* wrong = take_singles(t, "mode.course", N, at(kBlock) + 1, a.course)) return wrong;
    if (const char* wrong = take(t, "mode.resistance", N, 1, a.resistance)) return wrong;
    for (std::size_t n = 0; n < N; ++n) {
      if (!(a.freq_hz.number(n) > 0.0)) return "mode.freq_hz";
      if (!(a.turn_per_s.number(n) > 0.0)) return "mode.turn_per_s";
      if (!(a.resistance.number(n) > 0.0)) return "mode.resistance";  // or nothing covers the rounding
    }
    if (const char* wrong = take(t, "mode.hear_acceleration", N, 1, a.hear_acceleration)) return wrong;
    if (const char* wrong = take(t, "mode.hear_velocity", N, 1, a.hear_velocity)) return wrong;
    if (const char* wrong = take(t, "mic.distance_m", M, 1, a.mic_distance_m)) return wrong;
    if (const char* wrong = take(t, "mic.place_m", M, 3, a.mic_place_m)) return wrong;
    if (const char* wrong = take(t, "mic.acceleration", M, N, a.mic_acceleration)) return wrong;
    if (const char* wrong = take(t, "mic.velocity", M, N, a.mic_velocity)) return wrong;
    const std::size_t R = at(counts_.rows());
    if (const char* wrong = take(t, "mic.row_acceleration", M, R, a.mic_row_acceleration)) return wrong;
    return take(t, "mic.row_velocity", M, R, a.mic_row_velocity);
  }

  /// The spring, and the whole board at the points.
  const char* look_at_the_rest(const ModeTable& t) noexcept {
    LoopArrays& a = arrays_;
    const std::size_t P = at(counts_.points);
    constexpr std::size_t K = kBlock;
    if (const char* wrong = take_symmetric(t, "spring.points", P, P, a.spring_points)) return wrong;
    if (!singles(a.spring_points)) return "spring.points";
    if (const char* wrong = take(t, "spring.time_in", K, 2, a.spring_time_in)) return wrong;
    if (const char* wrong = take(t, "spring.time_out", at(kEdges), 2, a.spring_time_out)) return wrong;
    if (const char* wrong = take(t, "spring.into", 2, 2, a.spring_into)) return wrong;
    if (const char* wrong = take(t, "spring.out", 2, 2, a.spring_out)) return wrong;
    if (const char* wrong = take(t, "spring.block_step", 2, 2, a.spring_step)) return wrong;
    if (const char* wrong = take(t, "spring.lags", K, 1, a.spring_lags)) return wrong;
    TableArray one;
    if (const char* wrong = take(t, "spring.turn_per_s", 1, 1, one)) return wrong;
    a.spring_turn_per_s = one.number(0);
    if (!(a.spring_turn_per_s > 0.0)) return "spring.turn_per_s";
    if (const char* wrong = take(t, "spring.resistance", 1, 1, one)) return wrong;
    a.spring_resistance = one.number(0);
    if (!(a.spring_resistance > 0.0)) return "spring.resistance";
    if (const char* wrong = take(t, "spring.rest", 1, 1, one)) return wrong;
    a.spring_rest_m = one.number(0);
    if (!lags_go_on(a)) return "spring.lags";
    if (const char* wrong = take(t, "spring.swing", 1, 1, one)) return wrong;
    a.spring_swing_m_per_s = one.number(0);
    if (const char* wrong = take_symmetric(t, "point.lags", K * P, P, a.lags)) return wrong;
    if (const char* wrong = take_symmetric(t, "point.rest", P, P, a.rest)) return wrong;
    if (const char* wrong = take_symmetric(t, "point.swing", P, P, a.swing)) return wrong;
    return take_symmetric(t, "point.resistance", P, P, a.point_resistance);
  }

  /// Finds a.spring_in_time, and says whether it gives back a.spring_lags: whether these are the answer of
  /// one mode with a resistance.
  bool lags_go_on(LoopArrays& a) const noexcept {
    // 1. A resistance R gives the mean speed R f in the sample of the force f and none after it. So the speed
    //    at the end of that sample is 2 R f, and from then on it turns its sign: it changes by 4 R f, back
    //    and forth.
    LoopSpring s;
    s.resistance = 4.0 * a.spring_resistance / rate_hz_;
    double x[kBlock] = {};
    for (int l = 0; l < kBlock; ++l)
      x[l] = a.spring_lags.number(at(l)) - (l % 2 == 0 ? s.resistance : -s.resistance);
    // 2. The two numbers that come closest to x(l + 2) = turn x(l + 1) - fade x(l) in the whole block.
    double aa = 0.0, ab = 0.0, bb = 0.0, ac = 0.0, bc = 0.0;
    for (int l = 1; l + 2 < kBlock; ++l) {
      aa += x[l + 1] * x[l + 1], ab += x[l + 1] * x[l], bb += x[l] * x[l];
      ac += x[l + 1] * x[l + 2], bc += x[l] * x[l + 2];
    }
    const double det = aa * bb - ab * ab;
    if (det > 0.0) {
      s.turn = (ac * bb - bc * ab) / det;
      s.fade = (ac * ab - bc * aa) / det;
    }
    s.now = a.spring_lags.number(0);
    s.first = x[1];
    s.second = x[2] - s.turn * x[1];
    a.spring_in_time = s;
    // 3. The way through the block with them.
    double largest = 0.0, worst = 0.0, one = x[1], two = x[2];
    for (int l = 3; l < kBlock; ++l) {
      const double next = s.turn * two - s.fade * one;
      worst = std::fmax(worst, std::fabs(next - x[l]));
      one = two, two = next;
    }
    for (const double& number : x) largest = std::fmax(largest, std::fabs(number));
    return worst <= kLagsExact * largest;
  }

  // =========================================================================================================
  // The view
  // =========================================================================================================

  LoopCounts counts_;                          ///< how many of everything
  double rate_hz_ = 0.0;                       ///< the sample rate [Hz]
  LoopArrays arrays_;                          ///< where the numbers lie
  LoopBand band_[kMostBands] = {};             ///< the bands, counts_.bands of them
  TableArray narrow_first_;                    ///< [J + 1]: each narrow band's first mode, and N
  TableArray narrow_band_, narrow_patterns_;   ///< [J], bytes: its band; its patterns in time
  TableArray note_, unison_, bridge_;          ///< [S], bytes: see note(), unison(), bridge()
  int first_[kKeys] = {}, count_[kKeys] = {};  ///< each key's first string, and how many it has
  const char* invalid_ = nullptr;              ///< see invalid_field()
};

}  // namespace bdsm
