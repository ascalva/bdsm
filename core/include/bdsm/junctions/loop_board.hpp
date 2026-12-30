#pragma once
// -- Junctions / LoopBoard: the full soundboard, as whoever plays it with strings gets it -------------------
// OBJECT:    all that a piano has once on the board's side: the rows, the board in blocks, the closed loops
//            for dampers up and dampers down, and who makes them; under the names of loop_contract.hpp.
// INVARIANT: the contract's. The board is played with a loop that close_loop() made without an error, or
//            with none.
// ENFORCED:  static: BoardInLoop below; test: tests/cpp/test_loop_board.cpp (the contract's laws), and for
//            all that is passed on here the tests of the parts, tests/cpp/test_block_board.cpp.
// SEE:       loop_contract.hpp (every word that is used here, and the order of a block); block_board.hpp,
//            closed_loop.hpp, board_rows.hpp (the parts); loop_strings.hpp (the other side).
//
// Nothing is worked out here. Three things are put in the contract's order:
//
//   a block   BlockBoard takes the forces of a block at its end (kEnd) and says at the beginning of the next
//             one how the rows move by themselves (kFar). Nothing lies between the two, so for the contract
//             they are one: this kFar begins with BlockBoard's kEnd.
//   loops     the contract speaks of loops by what the dampers do. Each is a ClosedLoop here, some 9 MB for a
//             grand's 176 points, and both are kept, for between two blocks the piano goes from one to the
//             other.
//   closing   to make a loop takes a LoopCloser, 26 MB more. It stays, so that a piano can be tuned again.
//
// Who has a string. The table has a row for every string in every direction, and the strings need not stand
// on all of them (board_rows.hpp, "Rows without a string"). They say so with their first word: a row whose
// answer z is 0 at every lag has nobody, for an end that a string hangs on has mass and a spring at the
// least. The board then leaves these rows out of all its work: a and d of such a row mean nothing, e is 0,
// and nobody can ask it. Who that is is part of a piano, as its table is. If a loop comes with other rows
// than the last one, there is another piano on the board, and it begins anew.
//
// When a loop is safe. What a loop is off by in its last digits could make energy. The resistances of the
// board's modes pay for it, which are part of its table: half of each is kept for this. How much it takes was
// worked out for free strings, for the same twice as strong and half as strong: less than a tenth of what is
// kept, each time (closed_loop.hpp, "What rounding does"; tools/bdsmtools/blocks/closing.py has the bound).
// So it is not worked out again here for every tuning; proof.py does it for the strings of any scene.

#include <algorithm>
#include <cstddef>

#include "bdsm/config.hpp"
#include "bdsm/junctions/block_board.hpp"
#include "bdsm/junctions/board_rows.hpp"
#include "bdsm/junctions/closed_loop.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/loop_table.hpp"

namespace bdsm {

/// The board of loop_contract.hpp (the overview).
class LoopBoard {
 public:
  using Board = BlockBoard;  ///< who does the work
  using Step = Board::Step;  ///< what run() takes

  // The lists, in the contract's words.
  static constexpr Step kFar[] = {Step::gather,       Step::patterns_in, Step::modes,
                                  Step::patterns_sum, Step::points_out,  Step::rows_free};
  static constexpr auto& kClosing = Board::kClosing;
  static constexpr auto& kBegin = Board::kBegin;
  static constexpr auto& kPeek = Board::kPeek;
  static constexpr auto& kAgain = Board::kAgain;
  static constexpr auto& kFinish = Board::kFinish;
  static constexpr Step kLong = Step::modes;  ///< half of kFar's work, in the most units

  // -- Plan time --------------------------------------------------------------------------------------------

  /// The arena bytes that init() takes for this table.
  [[nodiscard]] static std::size_t required_bytes(const LoopTable& t) noexcept {
    return BoardRows::required_bytes(t) + Board::required_bytes(t) +
           static_cast<std::size_t>(kLoopKinds) * ClosedLoop::required_bytes(t) +
           LoopCloser::required_bytes(t);
  }
  /// Takes the board from an opened table, at rest and without loops. invalid_argument for a table that is
  /// not open, out_of_memory for an arena too small; either leaves it unusable. The object must not move
  /// afterwards: its parts know each other by address.
  Status init(Arena& arena, const LoopTable& t) noexcept {
    axes_ = LoopRows{};
    if (const Status s = rows_.init(arena, t); s != Status::ok) return s;
    if (const Status s = board_.init(arena, t, rows_); s != Status::ok) return s;
    for (ClosedLoop& loop : loops_)
      if (const Status s = loop.init(arena, rows_); s != Status::ok) return s;
    if (const Status s = closer_.init(arena, t, rows_); s != Status::ok) return s;
    axes_ = {t.counts().strings, t.counts().directions};
    return Status::ok;
  }
  LoopBoard() noexcept = default;
  LoopBoard(const LoopBoard&) = delete;
  LoopBoard& operator=(const LoopBoard&) = delete;

  /// Which rows it has; none before init().
  [[nodiscard]] LoopRows rows() const noexcept BDSM_NONBLOCKING { return axes_; }

  /// Makes the loop for strings that answer by z [row][32], on this thread: some tenths of a second for a
  /// grand. Whoever plays the board meanwhile must play it with the other loop. invalid_argument if a number
  /// of z is not finite, unstable if no finite loop comes out; then this one may not be used.
  ///
  /// If other rows than before have no string (the overview, "Who has a string"), nobody may play meanwhile:
  /// the board is at rest afterwards, and the other loop has to be made again, too. At first all have one.
  Status close_loop(LoopDampers which, const double* z) noexcept {
    if (axes_.count() > 0 && z != nullptr) seat(z);
    return closer_.close(loops_[at(which)], z);
  }
  /// Whether a loop can be used.
  [[nodiscard]] bool closed(LoopDampers which) const noexcept BDSM_NONBLOCKING {
    return loops_[at(which)].ready();
  }
  /// How d at rows[i] answers, l samples later, one newton more of pull at rows[j], the loop closed:
  /// out[i][j][l], n x n x 32 numbers [m/(N s)]. The rows are all of one key; for others, or before the loop
  /// is made, invalid_argument, and nothing is written.
  Status local(LoopDampers which, const int* rows, int n, double* out) const noexcept {
    if (!closed(which)) return Status::invalid_argument;
    for (const KeyRows& key : rows_.keys()) {
      int place[KeyRows::kMost] = {};
      if (n > key.rows || !places(key, rows, n, place)) continue;
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) {
          const double* const lags = loops_[at(which)].local(key, place[i], place[j]);
          for (int l = 0; l < kLoopBlock; ++l) *out++ = lags[l];
        }
      return Status::ok;
    }
    return Status::invalid_argument;
  }

  // -- Between two blocks, on one thread --------------------------------------------------------------------

  /// The loop that the board closes from the next closing on. invalid_argument if it was not made; then the
  /// one before stays.
  Status use(LoopDampers which) noexcept BDSM_NONBLOCKING { return board_.use(loops_[at(which)]); }
  /// What the modes and the springs hold [J] (BlockBoard::energy()).
  [[nodiscard]] double energy() const noexcept BDSM_NONBLOCKING { return board_.energy(); }
  /// The board at rest. kFar has to run once before the next closing.
  void clear() noexcept BDSM_NONBLOCKING { board_.clear(); }

  // -- A block (loop_contract.hpp has the order) ------------------------------------------------------------

  /// r of all rows, [row][32] [N].
  void set_pulls(const double* r) noexcept BDSM_NONBLOCKING { board_.set_pulls(r); }
  /// The rows that kPeek and kAgain are to work out, each once.
  void ask(const int* rows, int n) noexcept BDSM_NONBLOCKING { board_.ask(rows, n); }
  /// What these rows, each once, pull beyond all that was said before in this block, more[i][32] [N].
  void more_pull(const int* rows, int n, const double* more) noexcept BDSM_NONBLOCKING {
    board_.more_pull(rows, n, more);
  }
  /// How many units a step has now.
  [[nodiscard]] int units(Step step) const noexcept BDSM_NONBLOCKING { return board_.units(step); }
  /// One of them.
  void run(Step step, int unit) noexcept BDSM_NONBLOCKING { board_.run(step, unit); }

  /// a [row][32] [m/s].
  [[nodiscard]] const double* free_moves() const noexcept BDSM_NONBLOCKING { return board_.free_moves(); }
  /// s, the forces that a takes for granted: the steady part [row] [N],
  [[nodiscard]] const double* steady() const noexcept BDSM_NONBLOCKING { return board_.steady(); }
  /// and the one that changes sign from sample to sample [row] [N].
  [[nodiscard]] const double* swinging() const noexcept BDSM_NONBLOCKING { return board_.swinging(); }
  /// d [row][32] [m/s].
  [[nodiscard]] const double* moves() const noexcept BDSM_NONBLOCKING { return board_.moves(); }
  /// e [row][32] [N].
  [[nodiscard]] const double* forces() const noexcept BDSM_NONBLOCKING { return board_.forces(); }

  /// The board itself: the rows' speeds and places as its modes have them.
  [[nodiscard]] const Board& board() const noexcept BDSM_NONBLOCKING { return board_; }

 private:
  /// Leaves the rows out that have no string by these answers z [row][32], if it has not done so yet.
  void seat(const double* z) noexcept {
    bool empty[BoardRows::kMostRows] = {};
    bool others = false;
    for (int r = 0; r < axes_.count(); ++r) {
      const double* const of = z + kLoopBlock * r;
      empty[r] = std::all_of(of, of + kLoopBlock, [](double x) noexcept { return x == 0.0; });
      others = others || empty[r] != rows_.left_out(r);
    }
    if (!others) return;
    for (ClosedLoop& loop : loops_) loop.forget();
    rows_.leave_out(empty);
    board_.cut_rows();
  }
  /// A loop's place in the list.
  static constexpr std::size_t at(LoopDampers which) noexcept { return static_cast<std::size_t>(which); }
  /// Where each of the n rows stands among a key's; whether all of them do.
  static bool places(const KeyRows& key, const int* rows, int n, int* place) noexcept {
    for (int i = 0; i < n; ++i) {
      int k = 0;
      while (k < key.rows && key.row[k] != rows[i]) ++k;
      if (k == key.rows) return false;
      place[i] = k;
    }
    return true;
  }

  LoopRows axes_;                 ///< strings and directions
  BoardRows rows_;                ///< the rows, what they read, and their groups
  Board board_;                   ///< the board
  ClosedLoop loops_[kLoopKinds];  ///< [LoopDampers]
  LoopCloser closer_;             ///< who makes them
};

static_assert(BoardInLoop<LoopBoard>, "the board keeps the contract with the strings (loop_contract.hpp)");

}  // namespace bdsm
