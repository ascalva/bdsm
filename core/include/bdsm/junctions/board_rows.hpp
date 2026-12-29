#pragma once
// -- Junctions / BoardRows: where the strings' ends stand on a board in blocks ------------------------------
// OBJECT:    the rows of a board that is played in blocks (a row is one string's end in one direction): which
//            points each of them reads, which rows read each point, which strings share the give of the wood
//            around their pins, and which rows a key has; and which rows have no string at all.
// INVARIANT: a row pushes the points by the same numbers by which it reads them; a group's give is symmetric
//            to the last bit. Nothing changes after init() but who is left out, and that only at plan time.
// ENFORCED:  structural (one array of weights serves both ways); tables/loop_table.hpp, which refuses a table
//            whose give is not symmetric; test: tests/cpp/test_block_board.cpp ("every row stands where the
//            table has it", "rows without a string are in no group and in no key").
// SEE:       tables/loop_table.hpp (the file it is read from, and what a point is); block_board.hpp and
//            closed_loop.hpp (who uses it).
//
// The bridges are stiff bars. What 236 strings feel of them, each in two or three directions, can be told by
// the motion of some 200 places along them, the points: a row reads the four points around it, w_1 .. w_4 of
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
//
// Rows without a string. A table has a row for every string in every direction, but not every one of them is
// used. Along the bridge's third direction, that in which a string is stretched, a piano may have one rod for
// the three strings of a key (loop_contract.hpp), and then two rows of the three have nobody. A board with
// 236 strings has 708 rows then, and 122 of them are empty. Whoever knows that says so (leave_out). An empty
// row keeps its number, so that every array stays as it was, but it is in no group and in no key, and no
// point hears of it. So all work that goes from group to group or from point to point passes it by. The other
// rows of its group feel each other as before: a spring that nobody pulls gives nothing.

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
/// Only rows that have a string.
struct RowGroup {
  int rows = 0;                      ///< one to three
  int row[LoopTable::kUnison] = {};  ///< which, in the order of the strings
  int first_pair = 0;  ///< where its pairs of rows begin in a list of all groups' pairs: (i, j) is the
                       ///< i rows + j'th from there
  /// give[i][j]: how much row i gives under a force on row j, as the weights of a mode of 1 kg [1/kg]. No
  /// negative eigenvalue; times the table's spring_rest_m it is a give in m/N.
  double give[LoopTable::kUnison][LoopTable::kUnison] = {};
};

/// All rows of one key that have a string: string by string in the first direction, and then the same in the
/// next.
struct KeyRows {
  static constexpr int kMost = 3 * LoopTable::kUnison;  ///< three strings in three directions
  int note = 0;                                         ///< the key's MIDI note
  int rows = 0;                                         ///< how many rows it has
  int row[kMost] = {};                                  ///< which
  int first_pair = 0;  ///< where its pairs of rows begin in a list of all keys' pairs, as a group's
};

/// How much of everything the rows of a table make. The memory of all that plays them depends on it.
struct RowCounts {
  int rows = 0;       ///< the strings' ends, in every direction, with those that have no string
  int points = 0;     ///< what they read, a multiple of 8
  int groups = 0;     ///< the groups that share their own springs
  int pairs = 0;      ///< the pairs of rows (i, j) of one group, over all groups; i = j is one of them
  int keys = 0;       ///< the keys that have strings
  int key_pairs = 0;  ///< the pairs of rows of one key, over all keys
  int reach = 0;      ///< how far apart two points that one group of the table reads are at most
};

/// The rows of a board (the overview). Memory from an arena; read by any thread once init() is done.
class BoardRows {
 public:
  /// Most rows of any board.
  static constexpr int kMostRows = LoopTable::kKeys * KeyRows::kMost;

  /// How much of everything this table's rows make. All 0 for a table that is not open.
  [[nodiscard]] static RowCounts count(const LoopTable& t) noexcept;
  /// The arena bytes that init() takes for this table's rows.
  [[nodiscard]] static std::size_t required_bytes(const LoopTable& t) noexcept {
    BoardRows rows;
    ByteCount bytes;
    rows.carve(bytes, count(t));
    return bytes.bytes;
  }

  /// Takes the rows from an opened table, a string on each. invalid_argument for one that is not open,
  /// out_of_memory for an arena too small; either leaves it unusable (ready() is false). Plan time.
  Status init(Arena& arena, const LoopTable& t) noexcept;
  /// From now on the rows r with empty[r] have no string, and all others have one (the overview, "Rows
  /// without a string"). Groups, keys and readers are made anew, so whoever has made something of them has to
  /// do that again. Plan time, while nobody reads.
  void leave_out(const bool* empty) noexcept;
  /// Whether init() has succeeded.
  [[nodiscard]] bool ready() const noexcept { return counts_.points > 0; }

  /// Whether row r has no string.
  [[nodiscard]] bool left_out(int r) const noexcept BDSM_NONBLOCKING { return group_of_[at(r)] < 0; }
  /// How much of everything there is now; all 0 before init().
  [[nodiscard]] const RowCounts& counts() const noexcept BDSM_NONBLOCKING { return counts_; }
  /// How much of it there can be: every row with a string, count() of the table. For whoever takes memory.
  [[nodiscard]] const RowCounts& most() const noexcept BDSM_NONBLOCKING { return most_; }
  /// What row r reads.
  [[nodiscard]] const RowReads& reads(int r) const noexcept BDSM_NONBLOCKING { return reads_[at(r)]; }
  /// The rows with a string that read point p, in rising order.
  [[nodiscard]] std::span<const PointRow> readers(int p) const noexcept BDSM_NONBLOCKING {
    const std::size_t first = at(first_reader_[at(p)]);
    return reader_.subspan(first, at(first_reader_[at(p) + 1]) - first);
  }
  /// The groups, in the order of their first rows.
  [[nodiscard]] std::span<const RowGroup> groups() const noexcept BDSM_NONBLOCKING {
    return groups_.first(at(counts_.groups));
  }
  /// The number of the group that row r is in; -1 if it has no string.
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
    all_groups_ = arena.template alloc<RowGroup>(at(n.groups));
    all_keys_ = arena.template alloc<KeyRows>(at(n.keys));
  }

  RowCounts counts_;                ///< counts(): all 0 until init() has succeeded
  RowCounts most_;                  ///< most(), likewise
  std::span<RowReads> reads_;       ///< [row]
  std::span<int> first_reader_;     ///< [points + 1]: where a point's readers begin in reader_, and the end
  std::span<PointRow> reader_;      ///< [4 rows], point after point
  std::span<RowGroup> groups_;      ///< [group], as many as counts_ has
  std::span<int> group_of_;         ///< [row], or -1
  std::span<KeyRows> keys_;         ///< [key with strings]
  std::span<RowGroup> all_groups_;  ///< the groups of the table, as if every row had a string,
  std::span<KeyRows> all_keys_;     ///< and its keys: what leave_out() begins from
};

}  // namespace bdsm
