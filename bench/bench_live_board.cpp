// -- Benchmarks / LiveBoard: the board for live playing, its pass over the modes and its samples ------------
// OBJECT:    what the live board of ADR-0012 costs per sample on one thread, in blocks of four samples. Its
//            modes below the split, pushed at the rows: whole (BM_LiveBoardInBlocks), the pass over the modes
//            (BM_LiveBoardPass), and what the samples ask for (BM_LiveBoardSamples); and the same board
//            sample by sample as the engine's bank steps it (BM_LiveBoardBySample). Then the whole board
//            under a grand's strings: BM_LiveBody, BM_LiveBodyPass and BM_LiveBodySamples likewise, and the
//            samples if other threads do what comes later (BM_LiveBodyAlone).
// INVARIANT: one iteration is one control tick, 32 samples. All forms have the same modes, weights and
//            forces, which come from a table. The strings here are two numbers for each end, not strings.
// ENFORCED:  structural: every form is made of one LiveBoard; an entry that does not build is an error in the
//            output, not a number. That the forms agree is test_live_blocks.cpp's and test_live_body.cpp's.
// SEE:       bdsm/assemblies/live_blocks.hpp, live_body.hpp (the forms); ADR-0012 7 (the time there is);
//            made_live_board.hpp (the board); bench_board_blocks.cpp (the simplified board, and one of this
//            size without bands); bdsm_threads/board.hpp (its passes on threads of their own).
//
// What to compare. With look-ahead (1, 2) the pass for a block runs while the samples of the one or two
// blocks before it are solved. On cores of its own only the larger of BM_LiveBodyPass, shared out, and what
// the strings' threads do beside BM_LiveBodySamples counts. Without (0) everything is one thread's, one after
// the other, and that is the cheaper form for a single thread.
//
//   entry, argument            one iteration  what it times
//   BM_LiveBoardBySample       32 samples     ModalBank's free_pass and apply, without microphones
//   BM_LiveBoardInBlocks/l     32 samples     8 blocks: the pass, begin, 4 times free_moves and push
//   BM_LiveBoardPass/l         32 samples     8 passes, each with a begin after it
//   BM_LiveBoardSamples/l      32 samples     8 times begin, then 4 times free_moves and push
//   BM_LiveBody/l              32 samples     8 blocks: the pass, begin, 4 samples
//   BM_LiveBodyPass/l          32 samples     8 passes, each with a begin after it
//   BM_LiveBodySamples/l       32 samples     8 times begin, then 4 samples
//   BM_LiveBodyAlone/l         32 samples     the same without the sums that come later
//
//   l    blocks of look-ahead, 0 to 2
//
// The board has the size of the one made of the full table of record on 2026-12-25, with weights made up
// here: 2,383 modes in 8 bands, 128 rows, 216,336 products of modes and patterns, 184 points, 236 strings, 16
// modes of its own for each key and direction. Two microphones.
//
//   counter         what it says
//   ns_per_sample   the time over 32. A sample at 48 kHz lasts 20,833 ns

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/live_blocks.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/live_body.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "made_live_board.hpp"

namespace {

constexpr double kFs = 48000.0;              ///< the sample rate [Hz]
constexpr int kTick = bdsm::kControlPeriod;  ///< samples in an iteration
constexpr int kForces = 64;                  ///< samples of forces in the table, taken in turn
constexpr int kB = bdsm::LiveBlocks::kSamples;

/// The board of the overview, with its table and the memory it lies in.
struct Board {
  std::vector<std::byte> file;
  bdsm::ModeTable table;
  std::unique_ptr<bdsm::HeapArena> memory;
  bdsm::LiveBoard board;
  bool made = false;

  Board() : file(bdsmtest::MadeLive(1, bdsmtest::MadeLive::of_record()).table().file()) {
    if (table.open(file) != bdsm::Status::ok) return;
    memory = std::make_unique<bdsm::HeapArena>(bdsm::LiveBoard::required_bytes(table));
    made = board.init(*memory, table, kFs) == bdsm::Status::ok;
  }
};

/// kForces samples of forces for every row [N]: tones of 55 Hz up, one a row.
std::vector<double> forces(int rows) {
  std::vector<double> f;
  for (int t = 0; t < kForces; ++t)
    for (int i = 0; i < rows; ++i) f.push_back(std::sin(6.2831853 * (55.0 + 37.0 * i) * t / kFs));
  return f;
}

/// The time of a sample: the iteration's over its 32 samples.
benchmark::Counter per_sample(const benchmark::State& state) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * kTick * 1e-9,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

/// The board as a bank with a port for every row. Not timed: the building.
void BM_LiveBoardBySample(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const Board b;
  const int modes = b.board.modes(), rows = b.board.rows();
  bdsm::HeapArena memory(bdsm::ModalBank<double>::required_bytes(modes, rows, 0));
  bdsm::ModalBank<double> bank;
  if (!b.made || bank.init(memory, modes, rows, kFs, 0) != bdsm::Status::ok) {
    state.SkipWithError("the board did not build");
    return;
  }
  for (int n = 0; n < modes; ++n) {
    bank.set_mode(n, b.board.mode(n));
    for (int r = 0; r < rows; ++r) bank.set_weight(r, n, b.board.row_weight(r, n));
  }
  bank.prepare();
  const std::vector<double> f = forces(rows);
  std::size_t t = 0;
  for (auto _ : state) {
    for (int m = 0; m < kTick; ++m) {
      bank.free_pass(nullptr);
      bank.apply(&f[t * static_cast<std::size_t>(rows)]);
      t = (t + 1) % kForces;
    }
    benchmark::DoNotOptimize(bank.flow_end(0));
  }
  state.counters["ns_per_sample"] = per_sample(state);
}

/// The board in blocks with range(0) blocks of look-ahead. pass, samples: what is run in the iterations; what
/// is left out keeps the numbers of the first blocks, which cost the same.
void in_blocks(benchmark::State& state, bool pass, bool samples) {
  bdsm::DenormalGuard guard;
  const Board b;
  const int ahead = static_cast<int>(state.range(0));
  bdsm::HeapArena memory(bdsm::LiveBlocks::required_bytes(b.board, ahead));
  bdsm::LiveBlocks x;
  if (!b.made || x.init(memory, b.board, ahead) != bdsm::Status::ok) {
    state.SkipWithError("the blocks did not build");
    return;
  }
  const auto rows = static_cast<std::size_t>(x.rows());
  const std::vector<double> f = forces(x.rows());
  std::vector<double> a(rows);
  std::size_t t = 0;
  const auto block = [&](bool with_pass, bool with_samples) {
    if (with_pass) x.pass();
    x.begin();
    if (!with_samples) return;
    for (int m = 0; m < kB; ++m) {
      x.free_moves(a.data());
      x.push(&f[t * rows]);
      t = (t + 1) % kForces;
    }
  };
  for (int k = 0; k < 8; ++k) block(true, true);
  for (auto _ : state) {
    for (int k = 0; k < kTick / kB; ++k) block(pass, samples);
    benchmark::DoNotOptimize(x.flow(0));
  }
  state.counters["ns_per_sample"] = per_sample(state);
}
void BM_LiveBoardInBlocks(benchmark::State& state) { in_blocks(state, true, true); }
void BM_LiveBoardPass(benchmark::State& state) { in_blocks(state, true, false); }
void BM_LiveBoardSamples(benchmark::State& state) { in_blocks(state, false, true); }

/// A sample of the body without what its forces do later, as if other threads did that: the numbers are those
/// of a board that forgets it, the cost is the same. r: by seats.
void sample_alone(bdsm::LiveBody& x, const double* r) {
  for (int c = 0; c < x.chunks(); ++c) x.gather(c, r);
  x.solve();
  x.offer();
  for (int c = 0; c < x.chunks(); ++c) x.spread(c);
  x.heard();
}
/// The whole board under strings. later: with what comes later; else sample_alone().
void body(benchmark::State& state, bool pass, bool samples, bool later) {
  bdsm::DenormalGuard guard;
  const Board b;
  const int ahead = static_cast<int>(state.range(0));
  bdsm::HeapArena memory(bdsm::LiveBody::required_bytes(b.board, ahead));
  bdsm::LiveBody x;
  const std::vector<double> z(static_cast<std::size_t>(2 * b.board.strings()), 5.0);  // [N s/m]
  if (!b.made || x.init(memory, b.board, ahead) != bdsm::Status::ok ||
      x.take_strings(z.data()) != bdsm::Status::ok) {
    state.SkipWithError("the body did not build");
    return;
  }
  const std::size_t ends = z.size(), seats = static_cast<std::size_t>(x.seats());
  const std::vector<double> r = forces(x.rows());
  std::vector<double> by_seats(kForces * seats);
  for (std::size_t s = 0; s < kForces; ++s)
    for (std::size_t i = 0; i < ends; ++i)
      by_seats[s * seats + static_cast<std::size_t>(x.seat_of(static_cast<int>(i)))] = r[s * ends + i];
  std::size_t t = 0;
  const auto block = [&](bool with_pass, bool with_samples) {
    if (with_pass) x.pass();
    x.begin();
    for (int m = 0; with_samples && m < kB; ++m) {
      if (later)
        x.sample(&r[t * ends]);
      else
        sample_alone(x, &by_seats[t * seats]);
      t = (t + 1) % kForces;
    }
  };
  for (int k = 0; k < 8; ++k) block(true, true);
  for (auto _ : state) {
    for (int k = 0; k < kTick / kB; ++k) {
      if (!pass) x.join();  // or begin() would run the pass: a block with the last pass's numbers
      block(pass, samples);
    }
    benchmark::DoNotOptimize(x.flow(0));
  }
  state.counters["ns_per_sample"] = per_sample(state);
}
void BM_LiveBody(benchmark::State& state) { body(state, true, true, true); }
void BM_LiveBodyPass(benchmark::State& state) { body(state, true, false, true); }
void BM_LiveBodySamples(benchmark::State& state) { body(state, false, true, true); }
void BM_LiveBodyAlone(benchmark::State& state) { body(state, false, true, false); }

BENCHMARK(BM_LiveBoardBySample)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_LiveBoardInBlocks)->Arg(0)->Arg(1)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_LiveBoardPass)->Arg(0)->Arg(1)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_LiveBoardSamples)->Arg(0)->Arg(1)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_LiveBody)->DenseRange(0, 2)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_LiveBodyPass)->Arg(0)->Arg(1)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_LiveBodySamples)->DenseRange(0, 2)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_LiveBodyAlone)->DenseRange(0, 2)->Unit(benchmark::kMicrosecond);

}  // namespace
