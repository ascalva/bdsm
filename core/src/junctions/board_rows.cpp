// -- Junctions / BoardRows, plan time: the rows taken from a block table ------------------------------------
// OBJECT:    BoardRows::count and init.
// INVARIANT: every row is in one group and in one key; a point's readers are its rows in rising order; the
//            pairs of all groups, and those of all keys, are numbered without a gap.
// ENFORCED:  test: tests/cpp/test_block_board.cpp ("every row stands where the table has it").
// SEE:       board_rows.hpp (what a row, a point, a group is); tables/loop_table.hpp (the table).
//
// The table is checked when it is opened, so the numbers are taken as they are: points in range and rising,
// weights finite, the give symmetric.

#include "bdsm/junctions/board_rows.hpp"

#include <algorithm>

namespace bdsm {
namespace {

/// i as an index.
constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

/// The i-th of the four points that row r reads.
int point_of(const LoopTable& t, int r, int i) noexcept {
  return t.arrays().point.byte(at(r * LoopTable::kReads + i));
}

/// Whether the strings of a key feel each other's own springs in this table: whether anything stands beside
/// the give of a string under its own force.
bool strings_share(const LoopTable& t) noexcept {
  const LoopCounts& n = t.counts();
  for (int r = 0; r < n.rows(); ++r)
    for (int u = 0; u < LoopTable::kUnison; ++u)
      if (u != t.unison(r % n.strings) && t.arrays().own_spring.number(at(r), at(u)) != 0.0) return true;
  return false;
}

}  // namespace

/// The same walk over keys and directions as init(), counting.
RowCounts BoardRows::count(const LoopTable& t) noexcept {
  const LoopCounts& n = t.counts();
  RowCounts c;
  if (n.points == 0) return c;
  c.rows = n.rows();
  c.points = n.points;
  const bool share = strings_share(t);
  for (int note = LoopTable::kLowNote; note < LoopTable::kLowNote + LoopTable::kKeys; ++note) {
    const int strings = t.strings_of(note);
    if (strings == 0) continue;
    ++c.keys;
    c.key_pairs += strings * n.directions * strings * n.directions;
    c.groups += n.directions * (share ? 1 : strings);
    c.pairs += n.directions * strings * (share ? strings : 1);
    for (int d = 0; d < n.directions; ++d) {
      int low = n.points, high = 0;  // of the points that the rows of a group read
      for (int u = 0; u < strings; ++u) {
        if (u == 0 || !share) low = n.points, high = 0;
        const int r = d * n.strings + t.string_of(note, u);
        low = std::min(low, point_of(t, r, 0));
        high = std::max(high, point_of(t, r, LoopTable::kReads - 1));
        c.reach = std::max(c.reach, high - low);
      }
    }
  }
  return c;
}

/// The rows, then the points' readers, then groups and keys.
Status BoardRows::init(Arena& arena, const LoopTable& t) noexcept {
  *this = BoardRows{};
  const LoopCounts& n = t.counts();
  const RowCounts c = count(t);
  if (c.points == 0) return Status::invalid_argument;
  carve(arena, c);
  if (arena.failed()) {
    *this = BoardRows{};
    return Status::out_of_memory;
  }

  // 1. What every row reads.
  for (int r = 0; r < c.rows; ++r)
    for (int i = 0; i < LoopTable::kReads; ++i) {
      reads_[at(r)].point[i] = point_of(t, r, i);
      reads_[at(r)].weight[i] = t.arrays().point_weight.number(at(r), at(i));
    }

  // 2. Who reads every point: how many first, and from that where each point's readers begin; then the rows
  //    in their order, each behind those that are there.
  for (const RowReads& row : reads_)
    for (const int p : row.point) ++first_reader_[at(p) + 1];
  for (int p = 0; p < c.points; ++p) first_reader_[at(p) + 1] += first_reader_[at(p)];
  for (int r = 0; r < c.rows; ++r)
    for (int i = 0; i < LoopTable::kReads; ++i) {
      int& next = first_reader_[at(reads_[at(r)].point[i])];
      reader_[at(next++)] = {r, reads_[at(r)].weight[i]};
    }
  // Every beginning now stands at its end, which is the next one's beginning: one place back.
  for (int p = c.points; p > 0; --p) first_reader_[at(p)] = first_reader_[at(p) - 1];
  first_reader_[0] = 0;

  // 3. The keys.
  int k = 0, pairs = 0;
  for (int note = LoopTable::kLowNote; note < LoopTable::kLowNote + LoopTable::kKeys; ++note) {
    if (t.strings_of(note) == 0) continue;
    KeyRows& key = keys_[at(k++)];
    key.note = note;
    for (int d = 0; d < n.directions; ++d)
      for (int u = 0; u < t.strings_of(note); ++u) key.row[key.rows++] = d * n.strings + t.string_of(note, u);
    key.first_pair = pairs;
    pairs += key.rows * key.rows;
  }

  // 4. The groups, in the order of their first rows.
  const bool share = strings_share(t);
  pairs = 0;
  for (int r = 0, g = 0; r < c.rows; ++g) {
    RowGroup& group = groups_[at(g)];
    const int s = r % n.strings;
    group.rows = share ? t.strings_of(t.note(s)) : 1;
    group.first_pair = pairs;
    pairs += group.rows * group.rows;
    for (int i = 0; i < group.rows; ++i) {
      group.row[i] = r + i;
      group_of_[at(r + i)] = g;
      for (int j = 0; j < group.rows; ++j)
        group.give[i][j] = t.arrays().own_spring.number(at(r + i), at(t.unison(s + j)));
    }
    r += group.rows;
  }
  counts_ = c;
  return Status::ok;
}

}  // namespace bdsm
