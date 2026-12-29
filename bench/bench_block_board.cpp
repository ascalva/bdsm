// -- Benchmarks / BlockBoard: the full soundboard in blocks of 32 samples, and closing its loop ------------
// OBJECT:    what the full board of ADR-0012 9 costs for each sample on one thread, whole and in its three
//            parts (BM_BlockBoard), and the same with the strings' third direction (BM_BlockBoardAlong); one
//            more look at some keys within a block (BM_BlockBoardLook); how long a table of the closed loop
//            takes to make (BM_CloseLoop).
// INVARIANT: one iteration is one block, one look, or one loop closed. The board has the sizes of the
//            Steinway B's as it was computed; its numbers are made up, and the strings are two numbers for
//            each row, not strings.
// ENFORCED:  structural: every entry runs one made board (Piano); one that does not build, or whose moves are
//            no numbers any more, is an error in the output. That the board plays what it should is
//            test_block_board.cpp's.
// SEE:       bdsm/junctions/block_board.hpp (the parts of a block), closed_loop.hpp (the loop);
//            made_loop_table.hpp (the board); bench_live_board.cpp (the live board, for comparison).
//
//   entry, argument              one iteration    what it times
//   BM_BlockBoard                32 samples       a block: kFar, kClosing, kEnd
//   BM_BlockBoardAlong           32 samples       the same on 200 points, with a rod along for every
//                                                 string of the lowest 27 keys and for every key above
//   BM_BlockBoardLook/k          one look         kAgain for the six rows of each of k keys
//   BM_CloseLoop                 one loop         LoopCloser::close
//
//   counter         what it says
//   ns_per_sample   the thread's time over 32. A sample at 48 kHz lasts 20,833 ns
//   far_ns          what passes for each sample in kFar, which helpers can do ahead of the block,
//   closing_ns      in kClosing, which waits for the strings,
//   end_ns          and in kEnd, all three by the clock on the wall: on a busy machine they are longer
//   MB              what is in the arena [10^6 bytes]: a board, its rows, a loop and a closer

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <memory>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/config.hpp"
#include "bdsm/junctions/block_board.hpp"
#include "bdsm/junctions/board_rows.hpp"
#include "bdsm/junctions/closed_loop.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

#include "made_loop_table.hpp"

namespace {

using bdsm::Status;

constexpr int kBlock = bdsm::LoopTable::kBlock;  ///< samples in a block
constexpr int kBlocks = 4;                       ///< blocks of forces, taken in turn

/// i as an index.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

/// The board of the overview, its loop closed with strings on every row, and forces that keep it moving.
struct Piano {
  bdsmtest::MadeLoop made;                  ///< the numbers
  std::unique_ptr<bdsm::HeapArena> memory;  ///< room for all below
  bdsm::BoardRows rows;                     ///< who reads what
  bdsm::LoopCloser closer;                  ///< makes the loop
  bdsm::ClosedLoop loop;                    ///< the loop
  bdsm::BlockBoard board;                   ///< the board
  std::vector<double> z;                    ///< [row][lag]: how the strings answer
  std::vector<double> pulls;                ///< [block][row][sample]: tones, one a row
  bool ready = false;                       ///< whether all of it was built
  int block = 0;                            ///< which pulls come next

  /// The size of the board; `along`: with the third direction, its 24 points, and the patterns that these add
  /// to the bands below 9 kHz, as the same piano's table of 2026-12-29 has them.
  static bdsmtest::MadeLoop::Size size(bool along) {
    bdsmtest::MadeLoop::Size size = bdsmtest::MadeLoop::grand();
    if (!along) return size;
    size.directions = 3, size.points = 200;
    constexpr int kPatterns[] = {69, 77, 86, 93, 100};
    for (std::size_t b = 0; b < std::size(kPatterns); ++b) size.bands[b].patterns = kPatterns[b];
    return size;
  }
  explicit Piano(bool along = false) : made(size(along)) {
    using namespace bdsm;
    if (made.status != Status::ok) return;
    const LoopTable& t = made.loop;
    memory = std::make_unique<HeapArena>(BoardRows::required_bytes(t) + LoopCloser::required_bytes(t) +
                                         ClosedLoop::required_bytes(t) + BlockBoard::required_bytes(t));
    const int n = t.counts().rows();
    // A resistance of 12 N s/m and a spring of 4e5 N/m on every row, for a speed that changes in sample 0.
    for (int r = 0; r < n; ++r)
      for (int l = 0; l < kBlock; ++l)
        z.push_back(12.0 * (l == 0 ? 0.5 : 1.0) + 4e5 / t.rate_hz() * (l == 0 ? 0.25 : l));
    for (int m = 0; m < kBlocks; ++m)
      for (int r = 0; r < n; ++r)
        for (int i = 0; i < kBlock; ++i)
          pulls.push_back(10.0 * std::sin(0.01 * (r % 40 + 1) * (m * kBlock + i)));
    // Along, a key above the 27th has one rod, on its middle string.
    bool empty[BoardRows::kMostRows] = {};
    for (int r = 2 * t.counts().strings; r < n; ++r) {
      const int s = r % t.counts().strings;
      empty[r] = t.note(s) - LoopTable::kLowNote >= 27 && t.unison(s) != 1;
      if (!empty[r]) continue;
      std::fill_n(z.begin() + r * kBlock, kBlock, 0.0);
      for (int m = 0; m < kBlocks; ++m) std::fill_n(pulls.begin() + (m * n + r) * kBlock, kBlock, 0.0);
    }
    if (rows.init(*memory, t) != Status::ok) return;
    rows.leave_out(empty);
    ready = closer.init(*memory, t, rows) == Status::ok && loop.init(*memory, rows) == Status::ok &&
            board.init(*memory, t, rows) == Status::ok && closer.close(loop, z.data()) == Status::ok &&
            board.use(loop) == Status::ok;
  }

  /// The next block's forces for the board. After kFar.
  void pull() {
    board.set_pulls(pulls.data() + at(block) * z.size());
    block = (block + 1) % kBlocks;
  }
};

/// Blocks one after the other. The clock is read four times in each, some tens of nanoseconds in a
/// millisecond.
void play(benchmark::State& state, bool along) {
  using Board = bdsm::BlockBoard;
  using Clock = std::chrono::steady_clock;
  bdsm::DenormalGuard guard;
  const auto piano = std::make_unique<Piano>(along);
  if (!piano->ready) {
    state.SkipWithError("the board did not build");
    return;
  }
  Clock::duration far{}, closing{}, end{};
  for (auto _ : state) {
    const Clock::time_point begun = Clock::now();
    piano->board.run(Board::kFar);
    const Clock::time_point known = Clock::now();
    piano->pull();
    piano->board.run(Board::kClosing);
    const Clock::time_point closed = Clock::now();
    piano->board.run(Board::kEnd);
    far += known - begun, closing += closed - known, end += Clock::now() - closed;
  }
  if (!std::isfinite(piano->board.moves()[0])) state.SkipWithError("the board has gone out of bounds");
  // The time of a sample in one of the parts.
  const auto each = [&](Clock::duration all) {
    return std::chrono::duration<double, std::nano>(all).count() /
           (static_cast<double>(state.iterations()) * kBlock);
  };
  state.counters["ns_per_sample"] =
      benchmark::Counter(static_cast<double>(state.iterations()) * kBlock * 1e-9,
                         benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
  state.counters["far_ns"] = each(far);
  state.counters["closing_ns"] = each(closing);
  state.counters["end_ns"] = each(end);
  state.counters["MB"] = 1e-6 * static_cast<double>(piano->memory->used());
}

/// The board of the overview.
void BM_BlockBoard(benchmark::State& state) { play(state, false); }
/// And with the third direction.
void BM_BlockBoardAlong(benchmark::State& state) { play(state, true); }

/// Looks at the rows of range(0) keys, an octave apart, each after they have pulled a little otherwise.
void BM_BlockBoardLook(benchmark::State& state) {
  using Board = bdsm::BlockBoard;
  bdsm::DenormalGuard guard;
  const auto piano = std::make_unique<Piano>();
  if (!piano->ready) {
    state.SkipWithError("the board did not build");
    return;
  }
  std::vector<int> rows;
  for (int k = 0; k < static_cast<int>(state.range(0)); ++k) {
    const bdsm::KeyRows& key = piano->rows.keys()[at(30 + 12 * k)];
    for (int i = 0; i < key.rows; ++i) rows.push_back(key.row[i]);
  }
  const int n = static_cast<int>(rows.size());
  std::vector<double> more[2] = {std::vector<double>(at(n * kBlock), 1e-3),
                                 std::vector<double>(at(n * kBlock), -1e-3)};
  piano->board.run(Board::kFar);
  piano->pull();
  piano->board.ask(rows.data(), n);
  piano->board.run(Board::kBegin);
  piano->board.run(Board::kPeek);
  std::size_t look = 0;
  for (auto _ : state) {
    piano->board.more_pull(rows.data(), n, more[look++ % 2].data());
    piano->board.run(Board::kAgain);
    double heard = piano->board.moves()[rows[0] * kBlock];
    benchmark::DoNotOptimize(heard);
  }
}

/// One loop after the other for the same strings.
void BM_CloseLoop(benchmark::State& state) {
  const auto piano = std::make_unique<Piano>();
  if (!piano->ready) {
    state.SkipWithError("the board did not build");
    return;
  }
  for (auto _ : state)
    if (piano->closer.close(piano->loop, piano->z.data()) != Status::ok) state.SkipWithError("no loop");
}

BENCHMARK(BM_BlockBoard)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockBoardAlong)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BlockBoardLook)->Arg(1)->Arg(4)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_CloseLoop)->Unit(benchmark::kMillisecond);

}  // namespace
