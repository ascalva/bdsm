#pragma once
// -- Junctions / ClosedLoop: the strings and the soundboard, solved together for 32 samples at once ---------
// OBJECT:    the constant table by which a board in blocks answers its strings, for strings that answer it in
//            one given way (ClosedLoop); and who makes such a table from the board's and the strings' answers
//            (LoopCloser).
// INVARIANT: a loop that is ready() holds finite numbers only, and its matrices are symmetric, so the points
//            push the strings as the strings push the points. Making one allocates nothing, reads nothing
//            that the board changes while it plays, and comes to the same bits whatever threads take its
//            units.
// ENFORCED:  test: tests/cpp/test_block_board.cpp ("strings and board in blocks are the loop solved
//            sample by sample", "the answers of a key's own rows are what the board does", "a loop's bits do
//            not depend on who made it").
// SEE:       block_board.hpp (who plays it); board_rows.hpp (rows, points, groups);
//            tools/bdsmtools/blocks/closing.py (the same in Python, and why rounding it makes no energy);
//            resonators/block_tables.hpp (how a string answers over a block); ADR-0012 9.
//
// Strings and board hang on each other. A string pulls the bridge, the bridge gives way, and because it does
// the string pulls less, within the same sample. Taken sample by sample that is an equation to be solved
// 48,000 times a second, for hundreds of strings at once. Over a block of 32 samples it is one equation as
// well, and since neither the board nor the strings change how they answer, it can be solved beforehand.
//
// The two answers. Let d(m) be the changes of a row's speed in the samples m = 0 .. 31 of a block, and g(m)
// the forces on it. Write z * d for the sum over the lags l = 0 .. m of z(l) d(m - l). Then
//
//     the board     d = a + (W h W' + y) * g
//     the strings   g = -(r + z * d)
//
// a is how the rows would move if nothing pulled in this block, r what the strings would pull if their ends
// kept their speed. h says how the points move l samples after a force on one of them, and W has the weights
// by which the rows read the points and push them (W' is W turned over). y is what the strings' own springs
// give, a small matrix for each group of rows; z is how a string answers a move of its end, a number for each
// row and lag. A string with a damper on it answers otherwise than a free one, and one that is tuned higher
// otherwise than before. That is why there is more than one such table in a piano's life.
//
// The own springs go to the strings. They belong to the rows and not to the points, so they are taken out of
// the way first. A row moves by b, what its points do, and by its own spring; seen from the points a string
// with its spring is a softer string:
//
//     g = -(q * (r + z * a) + z' * b),       q = (1 + z * y)^-1,   z' = q * z
//
// q and z' are needed as tables only here, to close the loop. Whoever plays it works out what they stand for
// sample by sample (block_board_kernels.hpp, "Strings behind their own springs"), with z itself and one small
// matrix for each group, `settle`.
//
// What is left is an equation over the points alone. With p = W' q * (r + z * a), what the points feel of
// strings that do not hear them answer, the points move by -G * p, and
//
//     G = (1 + h * s)^-1 * h,                s = W' z' W
//
// G is found lag by lag. Its first is an ordinary matrix equation, (1 + h(0) s(0)) G(0) = h(0), and every
// other follows from those before it: with u = h * s,
//
//     (1 + u(0)) G(m) = h(m) - sum over i < m of u(m - i) G(i)
//
// For 176 points and 32 lags that is three thousand million multiplications, a quarter of a second on one
// core. So it is cut into steps and units that helpers can share (LoopCloser), and it is not for a thread
// that has a block to deliver.
//
// Why spectra. G * p is a sum over the lags for every pair of points. A transform turns it into one product
// with a matrix per frequency: p, 32 samples and 32 zeros behind them, becomes 33 complex numbers for each
// point, and G so many symmetric complex matrices. The first 32 samples of what comes back are the sum over
// the lags to the last digit; what a transform of 64 wraps around falls into the 32 behind them. The table is
// stored that way, one frequency (a bin) behind the other, each in the tiles of block_board_kernels.hpp.
//
// Which numbers may be floats. A block reads the whole table, and its way from memory is what the closing
// costs. In single precision it is half as long. The error of G makes a motion that is not in the modes, and
// the resistance that the table keeps at the points pays for the energy in it (closing.py has the sum).
// Nearly all of what has to be paid comes from the top of the spectrum: the spring that stands for the modes
// above the last one rings there, and the numbers of G are largest. With all bins in floats, strings twice as
// strong as a piano's asked for 1.2e-4 of what the points give at once; with the bins from 18.75 kHz on (at
// 48 kHz) in doubles no strings that were tried asked for more than 1.3e-5, and every table has 5e-5
// (`LEAST_SHARE`). So the bins below kFloatBins are floats, and the eight at the top are doubles.
//
// A key's own rows. While a hammer lies on a string, or a damper sinks into it, that string answers otherwise
// than z says, and the difference has to be settled within the block. For that one wants to know how the rows
// of a key move if one of them pulls by 1 N more in one sample, the loop being closed: `local`, for all rows
// of each key at once.
//
// Not here: the strings' z, which belong to whoever has the strings, and when a table is exchanged for
// another (block_board.hpp, `use`).

#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/junctions/block_board_kernels.hpp"
#include "bdsm/junctions/board_rows.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/loop_table.hpp"

namespace bdsm {

/// The answers of a board in blocks to strings that answer it by one z (the overview). Memory from an arena;
/// filled by a LoopCloser, and then read by any thread.
class ClosedLoop {
 public:
  static constexpr int kBlock = LoopTable::kBlock;  ///< lags: the samples of a block
  static constexpr int kBins = kBlock + 1;          ///< frequencies of a transform of 64 real numbers
  static constexpr int kFloatBins = 25;  ///< the bins 0 .. 24 are floats, those from here on doubles

  /// The arena bytes that init() takes for a loop on this table's board.
  [[nodiscard]] static std::size_t required_bytes(const LoopTable& t) noexcept {
    ClosedLoop loop;
    ByteCount bytes;
    loop.carve(bytes, BoardRows::count(t));
    return bytes.bytes;
  }
  /// Takes the memory for a loop on the board of these rows; it is ready() once a LoopCloser has filled it.
  /// invalid_argument for rows that are not, out_of_memory for an arena too small. Plan time.
  Status init(Arena& arena, const BoardRows& rows) noexcept;

  /// Whether a LoopCloser has filled it to the end, and with finite numbers.
  [[nodiscard]] bool ready() const noexcept BDSM_NONBLOCKING { return ready_; }
  /// For how many points it is; 0 before init().
  [[nodiscard]] int points() const noexcept BDSM_NONBLOCKING { return points_; }

  /// A bin below kFloatBins: the matrix G at that frequency, in tiles.
  [[nodiscard]] const float* low(int bin) const noexcept BDSM_NONBLOCKING {
    return low_.data() + at(bin) * matrix_;
  }
  /// A bin from kFloatBins on.
  [[nodiscard]] const double* high(int bin) const noexcept BDSM_NONBLOCKING {
    return high_.data() + at(bin - kFloatBins) * matrix_;
  }
  /// z of a row, lag by lag [N s/m]: what its string pulls less, l samples after its end got faster by 1 m/s.
  [[nodiscard]] const double* answer(int row) const noexcept BDSM_NONBLOCKING {
    return answer_.data() + at(row) * at(kBlock);
  }
  /// Rows i and j of a group within one sample [1/kg]: if string j would pull by 1 N as long as its own
  /// spring kept still, by how much the springs let row i move, all of the group settled, for a spring of 1
  /// m/(N s).
  [[nodiscard]] double settle(const RowGroup& group, int i, int j) const noexcept BDSM_NONBLOCKING {
    return settle_[at(group.first_pair + i * group.rows + j)];
  }
  /// By how much row i of a key gets faster, l samples after the string at its row j has pulled by 1 N more,
  /// all strings answering [m/(N s)]. A pull goes against the speed, so for i = j the first number is
  /// negative.
  [[nodiscard]] const double* local(const KeyRows& key, int i, int j) const noexcept BDSM_NONBLOCKING {
    return local_.data() + at(key.first_pair + i * key.rows + j) * at(kBlock);
  }

 private:
  friend class LoopCloser;

  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Takes the memory from an Arena, or counts it (ByteCount).
  template <class A>
  void carve(A& arena, const RowCounts& n) noexcept {
    using namespace block_board_detail;
    matrix_ = tile_at(n.points / kStrip, 0);
    low_ = arena.template alloc<float, Arena::kMaxAlign>(at(kFloatBins) * matrix_);
    high_ = arena.template alloc<double, Arena::kMaxAlign>(at(kBins - kFloatBins) * matrix_);
    answer_ = arena.template alloc<double, Arena::kMaxAlign>(at(n.rows) * at(kBlock));
    settle_ = arena.template alloc<double, Arena::kMaxAlign>(at(n.pairs));
    local_ = arena.template alloc<double, Arena::kMaxAlign>(at(n.key_pairs) * at(kBlock));
  }

  int points_ = 0;            ///< of the board that it is for
  bool ready_ = false;        ///< whether it may be played
  std::size_t matrix_ = 0;    ///< the numbers of one bin
  std::span<float> low_;      ///< [bin][tile_at(i, j) + 8 column + row, imaginary parts 4 further on]
  std::span<double> high_;    ///< the same from bin kFloatBins on
  std::span<double> answer_;  ///< [row][lag]
  std::span<double> settle_;  ///< [pair of a group]
  std::span<double> local_;   ///< [pair of a key][lag]
};

/// Makes closed loops for one board, one at a time (the overview has the equations).
///
/// All at once: close(loop, z). Shared among helpers: begin(loop, z), then the steps 0 .. steps() - 1 one
/// after the other, the units 0 .. units(step) - 1 of each in any order on any threads, and finish().
///
/// It keeps the board's lags and has room for three tables of their size, and for q and z' of every group: 26
/// MB for 176 points and 472 rows. A piano needs one of it, however many loops it makes.
class LoopCloser {
 public:
  static constexpr int kBlock = LoopTable::kBlock;  ///< lags

  /// The arena bytes that init() takes for this table's board.
  [[nodiscard]] static std::size_t required_bytes(const LoopTable& t) noexcept {
    LoopCloser closer;
    ByteCount bytes;
    closer.carve(bytes, BoardRows::count(t));
    return bytes.bytes;
  }
  /// Takes the board's answers from the table. `rows` are this table's, and must outlive the closer.
  /// invalid_argument for a table that is not open or for the rows of another, out_of_memory for an arena too
  /// small; either leaves it unusable. Plan time.
  Status init(Arena& arena, const LoopTable& t, const BoardRows& rows) noexcept;
  /// Whether init() has succeeded.
  [[nodiscard]] bool ready() const noexcept { return rows_ != nullptr; }

  /// Makes `loop` the answers to strings that answer by z [row][lag], on this thread. invalid_argument if z
  /// has a number that is not finite or the loop is not one for this board; unstable if no finite table comes
  /// out, which strings that only take energy cannot bring about. In both cases loop.ready() is false.
  Status close(ClosedLoop& loop, const double* z) noexcept;

  /// The same in parts (the class's text). begin() has close()'s first reason to refuse, finish() its second;
  /// the loop and z must stay until finish(), and nobody may play the loop meanwhile.
  Status begin(ClosedLoop& loop, const double* z) noexcept BDSM_NONBLOCKING;
  /// How many steps there are.
  [[nodiscard]] static constexpr int steps() noexcept { return kFirstLag + 2 * kBlock + 2; }
  /// How many units a step has.
  [[nodiscard]] int units(int step) const noexcept BDSM_NONBLOCKING;
  /// One unit of a step.
  void run(int step, int unit) noexcept BDSM_NONBLOCKING;
  /// After the last step: whether the loop may be played.
  Status finish() noexcept BDSM_NONBLOCKING;

 private:
  static constexpr int kPoints = LoopTable::kPointGroup;  ///< points in a unit
  static constexpr int kFirstLag = 3;  ///< the step with which the lags begin, two for each

  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Takes the memory from an Arena, or counts it (ByteCount).
  template <class A>
  void carve(A& arena, const RowCounts& n) noexcept {
    points_ = n.points;
    // A row of h has as many zeros before and behind it as the band of s is wide.
    reach_ = n.reach;
    margin_ = block_board_detail::whole_registers<float>(n.reach);
    h_row_ = n.points + 2 * margin_;
    const std::size_t square = at(n.points) * at(n.points), lags = at(kBlock);
    h_ = arena.template alloc<double, Arena::kMaxAlign>(lags * at(n.points) * at(h_row_));
    s_ = arena.template alloc<double, Arena::kMaxAlign>(lags * at(2 * reach_ + 1) * at(n.points));
    u_ = arena.template alloc<double, Arena::kMaxAlign>(lags * square);
    g_ = arena.template alloc<double, Arena::kMaxAlign>(lags * square);
    first_ = arena.template alloc<double, Arena::kMaxAlign>(square);
    right_ = arena.template alloc<double, Arena::kMaxAlign>(square);
    work_ = arena.template alloc<double, Arena::kMaxAlign>(2 * square);
    share_ = arena.template alloc<double, Arena::kMaxAlign>(at(n.pairs) * lags);
    seen_ = arena.template alloc<double, Arena::kMaxAlign>(at(n.pairs) * lags);
    cos_ = arena.template alloc<double, Arena::kMaxAlign>(at(ClosedLoop::kBins) * lags);
    sin_ = arena.template alloc<double, Arena::kMaxAlign>(at(ClosedLoop::kBins) * lags);
    wrong_ = arena.template alloc<bool, Arena::kMaxAlign>(at(n.points / block_board_detail::kStrip));
  }

  /// h(lag) from point p to all points: the row, behind its margin.
  [[nodiscard]] double* h_at(int lag, int p) const noexcept BDSM_NONBLOCKING {
    return h_.data() + (at(lag) * at(points_) + at(p)) * at(h_row_) + margin_;
  }
  /// s(lag) from every point q to the point q + offset, |offset| <= reach_: one number for each q.
  [[nodiscard]] double* s_at(int lag, int offset) const noexcept BDSM_NONBLOCKING {
    return s_.data() + (at(lag) * at(2 * reach_ + 1) + at(offset + reach_)) * at(points_);
  }
  /// Row p of u(lag).
  [[nodiscard]] double* u_at(int lag, int p) const noexcept BDSM_NONBLOCKING {
    return u_.data() + (at(lag) * at(points_) + at(p)) * at(points_);
  }
  /// Row p of G(lag).
  [[nodiscard]] double* g_at(int lag, int p) const noexcept BDSM_NONBLOCKING {
    return g_.data() + (at(lag) * at(points_) + at(p)) * at(points_);
  }

  /// q of rows i and j of a group, lag by lag: what of a pull of string j the points feel at row i.
  [[nodiscard]] double* share(const RowGroup& group, int i, int j) const noexcept BDSM_NONBLOCKING {
    return share_.data() + at(group.first_pair + i * group.rows + j) * at(kBlock);
  }
  /// z' of rows i and j of a group, lag by lag [N s/m]: how string i answers what the points do at row j.
  [[nodiscard]] double* seen(const RowGroup& group, int i, int j) const noexcept BDSM_NONBLOCKING {
    return seen_.data() + at(group.first_pair + i * group.rows + j) * at(kBlock);
  }

  /// q and z' of one group, from the loop's z, and the loop's `settle`.
  void behind_own_springs(const RowGroup& group) noexcept BDSM_NONBLOCKING;
  /// Step 0: s, what all strings together answer at the points.
  void couple() noexcept BDSM_NONBLOCKING;
  /// Step 1: u = h * s, for eight points.
  void mix(int first) noexcept BDSM_NONBLOCKING;
  /// Step 2: (1 + u(0))^-1.
  void invert() noexcept BDSM_NONBLOCKING;
  /// First step of a lag: h(m) - sum over i < m of u(m - i) G(i), for eight points.
  void right_side(int m, int first) noexcept BDSM_NONBLOCKING;
  /// Second step of a lag: G(m), for eight points down to the diagonal, and its mirror image.
  void solve(int m, int first) noexcept BDSM_NONBLOCKING;
  /// Last step but one: the tiles of a strip, by frequency.
  void transform(int strip) noexcept BDSM_NONBLOCKING;
  /// Last step: the answers of a key's own rows.
  void answer_locally(const KeyRows& key) noexcept BDSM_NONBLOCKING;

  const BoardRows* rows_ = nullptr;  ///< the board's rows; nullptr until init() has succeeded
  ClosedLoop* out_ = nullptr;        ///< the loop that is being made
  int points_ = 0;                   ///< P
  int reach_ = 0;                    ///< how far from the diagonal s has numbers
  int margin_ = 0;                   ///< zeros before and behind a row of h
  int h_row_ = 0;                    ///< how far apart the rows of h stand
  std::span<double> h_;              ///< [lag][p][margin, q, margin]: the board's lags [m/(N s)]
  std::span<double> s_;              ///< [lag][offset][q] [N s/m]
  std::span<double> u_;              ///< [lag][p][q]
  std::span<double> g_;              ///< [lag][p][q] [m/(N s)]
  std::span<double> first_;          ///< [p][q]: (1 + u(0))^-1
  std::span<double> right_;          ///< [p][q]
  std::span<double> work_;           ///< [p][2 P], for the elimination
  std::span<double> share_;          ///< [pair of a group][lag]: q
  std::span<double> seen_;           ///< [pair of a group][lag]: z' [N s/m]
  std::span<double> cos_;            ///< [bin][lag]: cos(pi bin lag / 32)
  std::span<double> sin_;            ///< [bin][lag]: -sin(pi bin lag / 32)
  std::span<bool> wrong_;            ///< [strip]: it has a number that is not finite
  double own_lags_[kBlock] = {};     ///< how an own spring of give 1 answers, lag by lag
};

}  // namespace bdsm
