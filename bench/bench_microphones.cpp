// -- Benchmarks / Microphones: what the microphones' filters cost, at rest and while one moves --------------
// OBJECT:    output/mic_filters.hpp with the sizes of the piano's live board: the whole of it on one thread
//            (BM_MicFilters), the part of it that the audio thread does itself (BM_MicFiltersAudio), and the
//            transform behind it (BM_RealFft); output/mic_builder.hpp, which makes the filters' tables
//            (BM_MicBuilder), and output/mic_level.hpp, which tells how loud one is (BM_MicLevel).
// INVARIANT: one iteration of the filters is a block of their longest layer, 3584 samples, so every iteration
//            does the same work; the forces come from a table and are never zero.
// ENFORCED:  by nothing here: no test reads the counters. That the filters are right is for
//            test_mic_filters.cpp to show, and test_mic_builder.cpp shows it of their tables.
// SEE:       mic_filters.hpp (what is done when, and by whom); mic_plan.hpp (the sizes); ADR-0007 13 (what
//            the times mean for playing live).
//
//   entry, arguments           one iteration   what it times
//   BM_MicFilters/m/v          3584 samples    put, begin, every piece of a round, take: m microphones, of
//                                              which v move all the time
//   BM_MicFiltersAudio/m       3584 samples    the same without the pieces, which other threads can do
//   BM_MicFiltersRows/n        3584 samples    BM_MicFilters/1/0 for a piano that goes in blocks of 32 and
//                                              has its forces input by input: put in one sample at a time
//                                              (n = 1), or as they lie (n = 32)
//   BM_RealFft/n               1 transform     forward() of n samples of eight signals
//   BM_MicBuilder/v            1 table         a new place's table, at rest (0) or while the hand moves (1),
//                                              from made-up files that are smaller than the real ones
//   BM_MicBuilderAlong/v       1 table         the same with the patterns for the pulls along the strings
//   BM_MicLevel                1 table         loudness_of() and scale(): what a level that stays costs more
//
// A microphone that moves gets its next table as soon as the last one has faded in, so its layers hear two
// tables nearly all the time. That is more than a hand can ask for: a table takes some 40 ms to make, and
// its fade 20 ms.
//
//   counter           what it says
//   ns_per_sample     the time for one sample of all microphones. A sample at 48 kHz lasts 20,833 ns
//   core_share_48k    the same as a share of one core
//
// The numbers in the tables are noise: only how many there are matters.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/config.hpp"
#include "bdsm/output/mic_builder.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_level.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

#include "mic_files_fixture.hpp"

namespace {

using bdsm::output::MicFilters;
using bdsm::output::MicPlan;

constexpr double kFs = 48000.0;  ///< the sample rate [Hz]
constexpr int kBlock = 3584;     ///< samples of an iteration
constexpr int kInputs = 472;     ///< strings' ends on the live board, two directions each
constexpr std::array<int, 5> kRun{0, 21, 92, 113,
                                  184};  ///< its points: bass and treble bridge, up and across
constexpr std::array<int, 4> kPatterns{20, 68, 20, 68};  ///< the patterns of each run
constexpr int kAll = 176;                                ///< all patterns

std::size_t at(int i) { return static_cast<std::size_t>(i); }

/// The live piano's filters with noise in their tables.
struct Live {
  explicit Live(int mics) : plan_memory(MicPlan::required_bytes(cut())), tables(mics + 4) {
    std::mt19937 g(1);
    std::uniform_real_distribution<double> d(-1.0, 1.0);
    ok = plan.init(plan_memory, cut()) == bdsm::Status::ok;
    pattern.resize(at(kRun[4]) * at(kAll));
    // The runs' patterns take turns, as their order from slow to fast has them.
    std::vector<int> run_of;
    for (int i = 0; i < 68; ++i)
      for (int r = 0; r < 4; ++r)
        if (i < kPatterns[at(r)]) run_of.push_back(r);
    for (int q = 0; q < kAll; ++q)
      for (int p = kRun[at(run_of[at(q)])]; p < kRun[at(run_of[at(q)] + 1)]; ++p)
        pattern[at(p) * at(kAll) + at(q)] = d(g);
    // Every string's end pushes four neighbors, all in one run.
    for (int i = 0; i < kInputs; ++i) {
      int first = i * kRun[4] / kInputs, r = 0;
      while (first >= kRun[at(r + 1)]) ++r;
      first = std::min(first, kRun[at(r + 1)] - 4);
      for (int k = 0; k < 4; ++k) point.push_back(first + k), weight.push_back(d(g));
    }
    MicFilters::Spec s;
    s.plan = &plan, s.inputs = kInputs, s.points = kRun[4], s.point = point, s.point_weight = weight;
    s.pattern = pattern, s.run = kRun, s.mics = mics, s.tables = tables;
    s.most_delay = 1500, s.most_block = 256;
    memory = std::make_unique<bdsm::HeapArena>(MicFilters::required_bytes(s));
    ok = ok && filters.init(*memory, s) == bdsm::Status::ok;
    if (!ok) return;
    for (int t = 0; t < tables; ++t) {
      double* const x = filters.numbers(t);
      for (std::size_t i = 0; i < plan.numbers(); ++i) x[i] = 1e-3 * d(g);
    }
    for (int m = 0; m < mics; ++m) filters.hand_over(filters.borrow(), m, 100.0 * m, 0);
    force.resize(at(kForces * kInputs)), line.resize(at(kInputs));
    for (double& x : force) x = d(g);
    // The last fade is over after two of the longest blocks.
    for (int i = 0; i < 3; ++i) block(0, true);
  }
  static MicPlan::Spec cut() {
    MicPlan::Spec s;
    s.sample_rate = kFs, s.patterns = {kAll, 144, 96, 48};
    return s;
  }
  /// One iteration; `moving` microphones get every table that is free. Without `pieces` the rounds are begun
  /// and not worked out.
  void block(int moving, bool pieces) {
    for (int i = 0; i < kBlock; ++i) {
      filters.put(&force[at(next * kInputs)]);
      next = (next + 1) % kForces;
      if (!filters.full()) continue;
      if (const int t = moving > 0 ? filters.borrow() : MicFilters::kNone; t != MicFilters::kNone) {
        ++turn;
        filters.hand_over(t, turn % moving, 10.0 * (turn % 3), 0);
      }
      filters.begin();
      if (pieces) filters.run();
      std::array<double*, MicFilters::kMostMics> to{};
      for (std::size_t m = 0; m < to.size(); ++m) to[m] = out[m].data();
      filters.take(to.data(), filters.tick());
    }
  }
  /// One iteration for a piano that goes in blocks of kRow samples. The table's forces are read as
  /// [block][input][sample] and put in `n` samples at a time, 1 or kRow.
  void rows(int n) {
    for (int i = 0; i < kBlock; i += kRow) {
      const double* const x = &force[at(next * kInputs)];
      next = (next + kRow) % kForces;
      if (n == kRow) {
        filters.put(x, kRow);
      } else {
        for (int t = 0; t < kRow; ++t) {
          for (int k = 0; k < kInputs; ++k) line[at(k)] = x[k * kRow + t];
          filters.put(line.data());
        }
      }
      if (!filters.full()) continue;
      filters.begin();
      filters.run();
      std::array<double*, MicFilters::kMostMics> to{};
      for (std::size_t m = 0; m < to.size(); ++m) to[m] = out[m].data();
      filters.take(to.data(), filters.tick());
    }
  }
  static constexpr int kForces = 64;  ///< samples of forces in the table
  static constexpr int kRow = 32;     ///< samples in a block of the full piano

  bdsm::HeapArena plan_memory;
  MicPlan plan;
  int tables;
  std::vector<double> pattern, weight, force, line;
  std::vector<int> point;
  std::unique_ptr<bdsm::HeapArena> memory;
  MicFilters filters;
  std::array<std::array<double, 64>, MicFilters::kMostMics> out{};
  int next = 0, turn = 0;
  bool ok = false;
};

/// The counters of the overview, from the time of all iterations.
void count(benchmark::State& state, double samples) {
  state.SetItemsProcessed(static_cast<std::int64_t>(static_cast<double>(state.iterations()) * samples));
  using benchmark::Counter;
  state.counters["ns_per_sample"] =
      Counter(samples * 1e-9, Counter::kIsIterationInvariantRate | Counter::kInvert);
  state.counters["core_share_48k"] =
      Counter(samples / kFs, Counter::kIsIterationInvariantRate | Counter::kInvert);
}

}  // namespace

static void BM_MicFilters(benchmark::State& state) {
  Live x(static_cast<int>(state.range(0)));
  if (!x.ok) return state.SkipWithError("the filters were refused");
  const bdsm::DenormalGuard guard;
  for (auto _ : state) {
    x.block(static_cast<int>(state.range(1)), true);
    benchmark::DoNotOptimize(x.out[0].data());
  }
  count(state, kBlock);
}
BENCHMARK(BM_MicFilters)
    ->Args({1, 0})
    ->Args({1, 1})
    ->Args({2, 0})
    ->Args({4, 0})
    ->Args({4, 1})
    ->Unit(benchmark::kMillisecond);

static void BM_MicFiltersAudio(benchmark::State& state) {
  Live x(static_cast<int>(state.range(0)));
  if (!x.ok) return state.SkipWithError("the filters were refused");
  const bdsm::DenormalGuard guard;
  for (auto _ : state) {
    x.block(0, false);
    benchmark::DoNotOptimize(x.out[0].data());
  }
  count(state, kBlock);
}
BENCHMARK(BM_MicFiltersAudio)->Arg(1)->Arg(4)->Unit(benchmark::kMillisecond);

static void BM_MicFiltersRows(benchmark::State& state) {
  Live x(1);
  if (!x.ok) return state.SkipWithError("the filters were refused");
  const bdsm::DenormalGuard guard;
  for (auto _ : state) {
    x.rows(static_cast<int>(state.range(0)));
    benchmark::DoNotOptimize(x.out[0].data());
  }
  count(state, kBlock);
}
BENCHMARK(BM_MicFiltersRows)->Arg(1)->Arg(Live::kRow)->Unit(benchmark::kMillisecond);

static void BM_RealFft(benchmark::State& state) {
  using Fft = bdsm::output::RealFft<double>;
  const int n = static_cast<int>(state.range(0));
  bdsm::HeapArena memory(Fft::required_bytes(n));
  Fft fft;
  if (fft.init(memory, n) != bdsm::Status::ok) return state.SkipWithError("no such transform");
  std::mt19937 g(2);
  std::uniform_real_distribution<double> d(-1.0, 1.0);
  std::vector<double> x(at(n) * at(Fft::kLanes)), re(at(fft.bins()) * at(Fft::kLanes)), im(re),
      work(fft.work());
  for (double& v : x) v = d(g);
  for (auto _ : state) {
    fft.forward(x.data(), re.data(), im.data(), work.data());
    benchmark::DoNotOptimize(re.data());
    benchmark::ClobberMemory();
  }
  state.SetItemsProcessed(state.iterations() * n * Fft::kLanes);
}
BENCHMARK(BM_RealFft)->Arg(128)->Arg(256)->Arg(1024)->Arg(8192);

namespace {

/// A builder with files that have as many patterns, frequencies and cells as the piano's, and fewer waves,
/// sources and channels. How long a real table takes is in ADR-0007 13; this is for comparing one commit with
/// the next. For three pulls there are 48 patterns along the strings more, as the Steinway B has them.
struct Tables {
  /// Makes the files and gets the builder ready; ok says whether that went well.
  explicit Tables(bdsm::output::MicPulls pulls) {
    using mic_fixture::MadeBand;
    using mic_fixture::MadeGrid;
    std::vector<double> hz, decay;
    for (int m = 0; m < 256; ++m) hz.push_back(40.0 + 11.0 * m), decay.push_back(0.07 * hz.back());
    const mic_fixture::MadeModes modes(hz, decay, 72, 71);
    MadeBand(0, 80, 300, 72).put(board), MadeBand(1, 112, 700, 73).put(board),
        MadeBand(2, 144, 1200, 74).put(board);
    modes.put(board);
    MadeGrid grids[2] = {MadeGrid(0, modes, 0, 40, 600, 24, 75), MadeGrid(1, modes, 20, 236, 900, 96, 76)};
    if (pulls == bdsm::output::MicPulls::three) {
      MadeBand(0, 32, 300, 77).put_answers(board, "along_");
      MadeBand(1, 48, 700, 78).put_answers(board, "along_");
      MadeBand(2, 48, 1200, 79).put_answers(board, "along_");
      mic_fixture::MadeModes(hz, decay, 24, 80).put_moves(board, "mode.along");
      board.numbers("along.layers", 4, 1, {48, 48, 32, 16});
      for (MadeGrid& grid : grids) grid.add_along(24, 0, 81);
    }
    for (const MadeGrid& grid : grids) grid.put(air);
    for (bdsmtest::MadeTable* const t : {&board, &air}) {
      t->numbers("microphones.version", 1, 1, {1.0});
      t->bytes("microphones.board", std::vector<std::uint8_t>(32, 7));
      t->numbers("board.size_m", 2, 1, {mic_fixture::kBoardLong, mic_fixture::kBoardWide});
    }
    board.numbers("layer.patterns", 4, 1, {144, 128, 96, 48});
    air.numbers("air.sound_m_s", 1, 1, {343.0});
    air.numbers("air.absorb_per_m", 1, 1, {0.1});
    const std::vector<double> walls = mic_fixture::box_piano().corner;
    air.numbers("wall.corner", walls.size() / 9, 9, walls);
    board_bytes = board.file(), air_bytes = air.file();
    bdsm::ModeTable b, a;
    if (b.open(board_bytes) != bdsm::Status::ok || a.open(air_bytes) != bdsm::Status::ok) return;
    if (bdsm::output::MicBuilder::missing(b, a, pulls) != nullptr) return;
    MicPlan::Spec cut;
    cut.sample_rate = kFs, cut.patterns = bdsm::output::MicBuilder::patterns(b, pulls);
    plan_memory = std::make_unique<bdsm::HeapArena>(MicPlan::required_bytes(cut));
    if (plan.init(*plan_memory, cut) != bdsm::Status::ok) return;
    memory = std::make_unique<bdsm::HeapArena>(bdsm::output::MicBuilder::required_bytes(b, a, plan, pulls));
    if (builder.init(*memory, b, a, plan, pulls) != bdsm::Status::ok) return;
    room = std::make_unique<bdsm::HeapArena>(builder.scratch());
    scratch = room->alloc<std::byte>(builder.scratch()).data();
    table.resize(plan.numbers());
    ok = scratch != nullptr;
  }
  bdsmtest::MadeTable board, air;                 ///< what is in the files
  std::vector<std::byte> board_bytes, air_bytes;  ///< the files, which the builder reads each time
  std::unique_ptr<bdsm::HeapArena> plan_memory, memory, room;  ///< the plan's, the builder's, the scratch
  MicPlan plan;                                                ///< the filters'
  bdsm::output::MicBuilder builder;                            ///< the one that is measured
  std::byte* scratch = nullptr;                                ///< in `room`
  std::vector<double> table;                                   ///< where the tables go
  bool ok = false;                                             ///< everything was accepted
};

}  // namespace

/// The whole table on one thread, from files that `x` holds.
static void build_tables(benchmark::State& state, Tables& x) {
  if (!x.ok) return state.SkipWithError("the made-up files were refused");
  bdsm::output::MicRequest r;
  r.place = {0.9, 0.7, 0.3}, r.aim = {0.3, -0.2, -0.9}, r.pressure = 0.5, r.moving = state.range(0) != 0;
  for (auto _ : state) {
    benchmark::DoNotOptimize(x.builder.build(r, x.table, x.scratch));
    benchmark::ClobberMemory();
  }
  state.SetItemsProcessed(state.iterations());
}

/// At rest, and while the hand moves.
static void BM_MicBuilder(benchmark::State& state) {
  static Tables x(bdsm::output::MicPulls::two);  // made once: it takes a second
  build_tables(state, x);
}
BENCHMARK(BM_MicBuilder)->Arg(0)->Arg(1)->Unit(benchmark::kMillisecond);

/// The same with the pulls along the strings.
static void BM_MicBuilderAlong(benchmark::State& state) {
  static Tables x(bdsm::output::MicPulls::three);
  build_tables(state, x);
}
BENCHMARK(BM_MicBuilderAlong)->Arg(0)->Arg(1)->Unit(benchmark::kMillisecond);

/// Of a table that lies in the cache, as a new one does. It has the plan of the piano, unlike
/// BM_MicBuilder's.
static void BM_MicLevel(benchmark::State& state) {
  MicPlan::Spec cut;
  cut.patterns = {kAll, 144, 96, 48};
  bdsm::HeapArena memory(MicPlan::required_bytes(cut));
  MicPlan plan;
  if (plan.init(memory, cut) != bdsm::Status::ok) return state.SkipWithError("the plan was refused");
  std::vector<double> table(plan.numbers(), 1e-3);
  for (auto _ : state) {
    double loud = bdsm::output::loudness_of(plan, table);
    benchmark::DoNotOptimize(loud);
    bdsm::output::scale(table, 1.0);
    benchmark::ClobberMemory();
  }
  state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_MicLevel)->Unit(benchmark::kMillisecond);
