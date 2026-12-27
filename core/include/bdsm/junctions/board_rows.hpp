#pragma once
// -- Junctions / BoardRows: where the strings' ends stand on a board in blocks ------------------------------
// OBJECT:    the rows of a board that is played in blocks (a row is one string's end in one direction): which
//            points each of them reads, which rows read each point, which strings share the give of the wood
//            around their pins, and which rows a key has.
// INVARIANT: a row pushes the points by the same numbers by which it reads them; a group's give is symmetric
//            to the last bit. Nothing changes after init().
// ENFORCED:  structural (one array of weights serves both ways); tables/loop_table.hpp, which refuses a table
//            whose give is not symmetric; test: tests/cpp/test_block_board.cpp ("every row stands where the
//            table has it").
// SEE:       tables/loop_table.hpp (the file it is read from, and what a point is); block_board.hpp and
//            closed_loop.hpp (who uses it).
//
// The bridges are stiff bars. What 236 strings feel of them, each in two directions, can be told by the
// motion of some 200 places along them, the points: a row reads the four points around it, w_1 .. w_4 of
// each, and a string's force goes to the same four points by the same numbers. That is what makes the
// exchange fair: the work that a string does on its row is the work that arrives at the points.
//
//     row's motion  = sum_i w_i (motion of point p_i)           force on point p_i += w_i (string's force)
//
// What the points cannot carry is the give of the wood right around a string's pin. It is a spring of each
// string's own, beside the points. On a bridge of solid wood the strings of one key stand so close that a
// pull on one moves the others' pins too, so these springs are one small matrix for the strings of a key in
// one direction: a RowGroup. A table in which they do not feel each other (the glued plate's) has a group for
// every row, and then every sum over a group has one term.
//
// The rows are numbered as everywhere in the full board: row = direction x strings + string.

#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/loop_table.hpp"

namespace bdsm {

/// Stands in for an Arena to find out how much a component carves: it takes the same calls, hands out nothing
/// and counts the bytes. So required_bytes() and init() can run the same lines, and agree.
struct ByteCount {
  std::size_t bytes = 0;  ///< what an arena would have used
  /// Counts n objects of type T, and returns an empty span.
  template <class T, std::size_t Align = alignof(T)>
  std::span<T> alloc(std::size_t n) noexcept {
    bytes += Arena::bytes_for<T, Align>(n);
    return {};
  }
};

/// Four points that a row reads, side by side on its bridge, and by what numbers.
struct RowReads {
  int point[LoopTable::kReads] = {};      ///< rising
  double weight[LoopTable::kReads] = {};  ///< they add up to 1 if the bridge moves as a whole
};

/// A row that reads some point.
struct PointRow {
  int row = 0;          ///< which
  double weight = 0.0;  ///< and by what number
};

/// Rows whose strings feel each other's own springs: those of one key in one direction, or one row alone.
struct RowGroup {
  int rows = 0;                      ///< one to three
  int row[LoopTable::kUnison] = {};  ///< which, in the order of the strings
  int first_pair = 0;  ///< where its pairs of rows begin in a list of all groups' pairs: (i, j) is the
                       ///< i rows + j'th from there
  /// give[i][j]: how much row i gives under a force on row j, as the weights of a mode of 1 kg [1/kg]. No
  /// negative eigenvalue; times the table's spring_rest_m it is a give in m/N.
  double give[LoopTable::kUnison][LoopTable::kUnison] = {};
};

/// All rows of one key: string by string in the first direction, and then the same in the next.
struct KeyRows {
  static constexpr int kMost = 3 * LoopTable::kUnison;  ///< three strings in three directions
  int note = 0;                                         ///< the key's MIDI note
  int rows = 0;                                         ///< how many rows it has
  int row[kMost] = {};                                  ///< which
  int first_pair = 0;  ///< where its pairs of rows begin in a list of all keys' pairs, as a group's
};

/// How much of everything the rows of a table make. The memory of all that plays them depends on it.
struct RowCounts {
  int rows = 0;       ///< the strings' ends, in every direction
  int points = 0;     ///< what they read, a multiple of 8
  int groups = 0;     ///< the groups that share their own springs
  int pairs = 0;      ///< the pairs of rows (i, j) of one group, over all groups; i = j is one of them
  int keys = 0;       ///< the keys that have strings
  int key_pairs = 0;  ///< the pairs of rows of one key, over all keys
  int reach = 0;      ///< how far apart two points that one group reads are at most
};

/// The rows of a board (the overview). Memory from an arena; read by any thread once init() is done.
class BoardRows {
 public:
  /// How much of everything this table's rows make. All 0 for a table that is not open.
  [[nodiscard]] static RowCounts count(const LoopTable& t) noexcept;
  /// The arena bytes that init() takes for this table's rows.
  [[nodiscard]] static std::size_t required_bytes(const LoopTable& t) noexcept {
    BoardRows rows;
    ByteCount bytes;
    rows.carve(bytes, count(t));
    return bytes.bytes;
  }

  /// Takes the rows from an opened table. invalid_argument for one that is not open, out_of_memory for an
  /// arena too small; either leaves it unusable (ready() is false). Plan time.
  Status init(Arena& arena, const LoopTable& t) noexcept;
  /// Whether init() has succeeded.
  [[nodiscard]] bool ready() const noexcept { return counts_.points > 0; }

  /// How much of everything there is; all 0 before init().
  [[nodiscard]] const RowCounts& counts() const noexcept BDSM_NONBLOCKING { return counts_; }
  /// What row r reads.
  [[nodiscard]] const RowReads& reads(int r) const noexcept BDSM_NONBLOCKING { return reads_[at(r)]; }
  /// The rows that read point p, in rising order.
  [[nodiscard]] std::span<const PointRow> readers(int p) const noexcept BDSM_NONBLOCKING {
    const std::size_t first = at(first_reader_[at(p)]);
    return reader_.subspan(first, at(first_reader_[at(p) + 1]) - first);
  }
  /// The groups, in the order of their first rows.
  [[nodiscard]] std::span<const RowGroup> groups() const noexcept BDSM_NONBLOCKING { return groups_; }
  /// The number of the group that row r is in.
  [[nodiscard]] int group_of(int r) const noexcept BDSM_NONBLOCKING { return group_of_[at(r)]; }
  /// The keys that have strings, from the bass up.
  [[nodiscard]] std::span<const KeyRows> keys() const noexcept BDSM_NONBLOCKING { return keys_; }

 private:
  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Takes the memory from an Arena, or counts it (ByteCount).
  template <class A>
  void carve(A& arena, const RowCounts& n) noexcept {
    reads_ = arena.template alloc<RowReads>(at(n.rows));
    first_reader_ = arena.template alloc<int>(at(n.points) + 1);
    reader_ = arena.template alloc<PointRow>(LoopTable::kReads * at(n.rows));
    groups_ = arena.template alloc<RowGroup>(at(n.groups));
    group_of_ = arena.template alloc<int>(at(n.rows));
    keys_ = arena.template alloc<KeyRows>(at(n.keys));
  }

  RowCounts counts_;             ///< all 0 until init() has succeeded
  std::span<RowReads> reads_;    ///< [row]
  std::span<int> first_reader_;  ///< [points + 1]: where a point's readers begin in reader_, and the end
  std::span<PointRow> reader_;   ///< [4 rows], point after point
  std::span<RowGroup> groups_;   ///< [group]
  std::span<int> group_of_;      ///< [row]
  std::span<KeyRows> keys_;      ///< [key with strings]
};

}  // namespace bdsm
