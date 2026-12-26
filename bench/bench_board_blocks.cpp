// -- Benchmarks / BoardBlocks: a soundboard's modes in blocks, against the board that goes sample by sample -
// OBJECT:    what a soundboard costs per sample on one thread: as the engine steps it today, the bank
//            with its microphones (BM_BoardBySample), and in blocks of 1 to 32 samples (BM_BoardInBlocks),
//            whole and the part of it that only one thread can do (BM_BoardInBlocksSpine).
// INVARIANT: one iteration is one control tick, 32 samples, at every block length. All forms of a board have
//            the same modes, weights and forces, and give the same speeds and sound; the forces come from a
//            table, and nobody solves for them.
// ENFORCED:  structural: the bank is made from the source that the blocks read; an entry that does not build
//            is an error in the output, not a number. That the forms agree is test_board_blocks.cpp's.
// SEE:       bdsm/assemblies/board_blocks.hpp (the blocks, and what they should cost); ADR-0017 4 (the times
//            that a test program gave on 2026-12-23); bench_board.cpp (the bank alone, and how it is made).
//
// What to compare. In a piano the spine, everything but the parts, runs on the thread that solves the bridge.
// The parts run on any thread, beside the strings, once in a block. So for one thread the block length with
// the smallest BM_BoardInBlocks is the best, and for several the smaller BM_BoardInBlocksSpine counts more. A
// board that goes sample by sample is all spine.
//
//   entry, arguments             one iteration  what it times
//   BM_BoardBySample/b           32 samples     ModalBank's free_pass and apply, and the microphones' sums
//                                               as TwoAxisBridge::radiate makes them
//   BM_BoardInBlocks/b/B         32 samples     32 / B blocks: every part, begin, and B times free_moves
//                                               and push
//   BM_BoardInBlocksSpine/b/B    32 samples     the same without the parts
//
//   b    the board                                       modes  rows  elements
//   0    the piano's simplified board as it is           81     32    32
//   1    one with as many modes as ADR-0017 counted      227    32    32
//        with, those of the thin plate
//   2    the size of ADR-0012's live board               1884   132   0
//
// Two microphones each. The boards 1 and 2 have modes and weights made up here; only their sizes matter.
//
//   counter         what it says
//   ns_per_sample   the time over 32. A sample at 48 kHz lasts 20,833 ns

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/board_blocks.hpp"
#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

namespace {

constexpr double kFs = 48000.0;              ///< the sample rate [Hz]
constexpr int kTick = bdsm::kControlPeriod;  ///< samples in an iteration
constexpr int kForces = 64;                  ///< samples of forces in the table, taken in turn

// -- The boards ---------------------------------------------------------------------------------------------

/// A board as its numbers: what BoardBlocks reads (a BoardSource) and a bank is made from.
struct Board {
  std::vector<bdsm::ModeCoeffs> c;
  std::vector<double> w;       ///< rows x modes
  std::vector<double> ra, rv;  ///< microphones x modes
  std::vector<bdsm::RowElement> e;
  int n = 0, r = 0, j = 0;

  [[nodiscard]] int modes() const { return n; }
  [[nodiscard]] int rows() const { return r; }
  [[nodiscard]] int mics() const { return j; }
  [[nodiscard]] int elements() const { return static_cast<int>(e.size()); }
  [[nodiscard]] double fs_hz() const { return kFs; }
  [[nodiscard]] bdsm::ModeCoeffs mode(int i) const { return c[static_cast<std::size_t>(i)]; }
  [[nodiscard]] double weight(int i, int k) const { return w[static_cast<std::size_t>(i * n + k)]; }
  [[nodiscard]] double mic_acceleration(int i, int k) const {
    return ra[static_cast<std::size_t>(i * n + k)];
  }
  [[nodiscard]] double mic_velocity(int i, int k) const { return rv[static_cast<std::size_t>(i * n + k)]; }
  [[nodiscard]] bdsm::RowElement element(int i) const { return e[static_cast<std::size_t>(i)]; }
};

/// The piano's simplified board, read off its bridge.
bool simple(Board& b) {
  const bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  bdsm::HeapArena memory(bdsm::StandinBoard::required_bytes(spec));
  bdsm::StandinBoard made;
  if (made.init(memory, spec) != bdsm::Status::ok) return false;
  const bdsm::BoardDescription d = made.description();
  bdsm::HighBandElement el[64];
  const int ne = bdsm::default_high_band(d, kFs, el);
  bdsm::HeapArena more(bdsm::TwoAxisBridge<double>::required_bytes(d, ne));
  bdsm::TwoAxisBridge<double> bridge;
  if (bridge.init(more, d, kFs, std::span<const bdsm::HighBandElement>(el, static_cast<std::size_t>(ne))) !=
      bdsm::Status::ok)
    return false;
  const bdsm::BridgeSource<double> s(bridge, d);
  b.n = s.modes(), b.r = s.rows(), b.j = s.mics();
  for (int k = 0; k < b.n; ++k) b.c.push_back(s.mode(k));
  for (int i = 0; i < b.r; ++i)
    for (int k = 0; k < b.n; ++k) b.w.push_back(s.weight(i, k));
  for (int i = 0; i < b.j; ++i)
    for (int k = 0; k < b.n; ++k)
      b.ra.push_back(s.mic_acceleration(i, k)), b.rv.push_back(s.mic_velocity(i, k));
  for (int k = 0; k < s.elements(); ++k) b.e.push_back(s.element(k));
  return true;
}
/// A board made up: modes from 40 Hz to top_hz, their weights at random, the elements given.
bool made_up(Board& b, int modes, int rows, double top_hz, const std::vector<bdsm::RowElement>& e) {
  std::mt19937_64 rng(1);
  std::normal_distribution<double> g;
  b.n = modes, b.r = rows, b.j = 2, b.e = e;
  for (int k = 0; k < modes; ++k) {
    const double f = 40.0 + (top_hz - 40.0) * k / modes;
    bdsm::ModeCoeffs c;
    if (bdsm::design_resonant_mode(f, 0.06 * f, 4.0, kFs, c) != bdsm::Status::ok) return false;
    b.c.push_back(c);
  }
  for (int i = 0; i < rows * modes; ++i) b.w.push_back(g(rng));
  for (int i = 0; i < 2 * modes; ++i) b.ra.push_back(1e-3 * g(rng)), b.rv.push_back(1e-2 * g(rng));
  return true;
}
/// Board b of the overview's table; null where it was not made.
std::unique_ptr<Board> make(std::int64_t b) {
  auto x = std::make_unique<Board>();
  if (!simple(*x)) return nullptr;
  if (b == 0) return x;
  auto y = std::make_unique<Board>();
  const bool ok = b == 1 ? made_up(*y, 227, 32, 1500.0, x->e) : made_up(*y, 1884, 132, 10000.0, {});
  return ok ? std::move(y) : nullptr;
}

/// kForces samples of forces for every row [N]: tones of 55 Hz up, one a row.
std::vector<double> forces(int rows) {
  std::vector<double> e;
  for (int t = 0; t < kForces; ++t)
    for (int i = 0; i < rows; ++i) e.push_back(std::sin(6.2831853 * (55.0 + 37.0 * i) * t / kFs));
  return e;
}

/// The time of a sample: the iteration's over its 32 samples.
benchmark::Counter per_sample(const benchmark::State& state) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * kTick * 1e-9,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

// -- Sample by sample ---------------------------------------------------------------------------------------

/// Today's form of board range(0): the bank's two passes and, for each microphone, two sums over the modes'
/// speeds. Not timed: the building.
void BM_BoardBySample(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const std::unique_ptr<Board> b = make(state.range(0));
  if (b == nullptr) {
    state.SkipWithError("the board was not made");
    return;
  }
  bdsm::HeapArena memory(bdsm::ModalBank<double>::required_bytes(b->n, b->r, b->elements()));
  bdsm::ModalBank<double> bank;
  if (bank.init(memory, b->n, b->r, kFs, b->elements()) != bdsm::Status::ok) {
    state.SkipWithError("the bank did not build");
    return;
  }
  for (int k = 0; k < b->n; ++k) {
    bank.set_mode(k, b->mode(k));
    for (int i = 0; i < b->r; ++i) bank.set_weight(i, k, b->weight(i, k));
  }
  for (int k = 0; k < b->elements(); ++k) (void)bank.set_element(k, b->element(k).row, b->element(k).c);
  bank.prepare();
  std::vector<double> now, before;  // the microphones' weights on the speeds after and before a sample
  for (int i = 0; i < b->j * b->n; ++i) {
    const auto k = static_cast<std::size_t>(i);
    now.push_back(b->ra[k] * kFs + 0.5 * b->rv[k]), before.push_back(b->ra[k] * kFs - 0.5 * b->rv[k]);
  }
  double carry[4] = {}, p[4] = {};
  const std::vector<double> e = forces(b->r);
  std::size_t t = 0;
  for (auto _ : state) {
    for (int m = 0; m < kTick; ++m) {
      bank.free_pass(nullptr);
      bank.apply(&e[t * static_cast<std::size_t>(b->r)]);
      t = (t + 1) % kForces;
      for (int i = 0; i < b->j; ++i) {
        double x = 0.0, y = 0.0;
        for (int k = 0; k < b->n; ++k) {
          const auto at = static_cast<std::size_t>(i * b->n + k);
          const double v = bank.velocity(k);
          x = bdsm::fmadd(now[at], v, x), y = bdsm::fmadd(before[at], v, y);
        }
        p[i] = x - carry[i], carry[i] = y;
      }
    }
    benchmark::DoNotOptimize(p[0]);
  }
  state.counters["ns_per_sample"] = per_sample(state);
}
BENCHMARK(BM_BoardBySample)->Arg(0)->Arg(1)->Arg(2)->Unit(benchmark::kMicrosecond);

// -- In blocks ----------------------------------------------------------------------------------------------

/// Board b in blocks of B samples, for the benchmark's iterations. With whole, blocks as a piano runs them;
/// without, begin() finds the parts' shares of the first block again and again, whose numbers do as well.
template <int B>
void in_blocks(benchmark::State& state, const Board& b, bool whole) {
  bdsm::HeapArena memory(bdsm::BoardBlocks<B>::required_bytes(b.n, b.r, b.j, b.elements()));
  auto x = std::make_unique<bdsm::BoardBlocks<B>>();
  if (x->init(memory, b) != bdsm::Status::ok) {
    state.SkipWithError("the blocks did not build");
    return;
  }
  const std::vector<double> e = forces(b.r);
  std::vector<double> a(static_cast<std::size_t>(b.r));
  std::size_t t = 0;
  const auto block = [&](bool parts) {
    if (parts)
      for (int p = 0; p < x->parts(); ++p) x->part(p);
    x->begin();
    for (int m = 0; m < B; ++m) {
      x->free_moves(a.data());
      x->push(&e[t * static_cast<std::size_t>(b.r)]);
      t = (t + 1) % kForces;
    }
  };
  block(true);
  for (auto _ : state) {
    for (int k = 0; k < kTick / B; ++k) block(whole);
    benchmark::DoNotOptimize(x->flow(0));
  }
  state.counters["ns_per_sample"] = per_sample(state);
}
/// in_blocks for board range(0) and B = range(1).
void run(benchmark::State& state, bool whole) {
  bdsm::DenormalGuard guard;
  const std::unique_ptr<Board> b = make(state.range(0));
  if (b == nullptr) {
    state.SkipWithError("the board was not made");
    return;
  }
  switch (state.range(1)) {
    case 1:
      in_blocks<1>(state, *b, whole);
      break;
    case 2:
      in_blocks<2>(state, *b, whole);
      break;
    case 4:
      in_blocks<4>(state, *b, whole);
      break;
    case 8:
      in_blocks<8>(state, *b, whole);
      break;
    case 16:
      in_blocks<16>(state, *b, whole);
      break;
    default:
      in_blocks<32>(state, *b, whole);
      break;
  }
}

/// Board range(0) in blocks of range(1) samples: every part, the parts' sum, and the samples.
void BM_BoardInBlocks(benchmark::State& state) { run(state, true); }
/// The same without the parts: what stays for the one thread that solves the bridge.
void BM_BoardInBlocksSpine(benchmark::State& state) { run(state, false); }
BENCHMARK(BM_BoardInBlocks)
    ->ArgsProduct({{0, 1}, {1, 2, 4, 8, 16, 32}})
    ->ArgsProduct({{2}, {1, 4, 16}})
    ->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BoardInBlocksSpine)
    ->ArgsProduct({{0, 1}, {1, 2, 4, 8, 16, 32}})
    ->ArgsProduct({{2}, {1, 4, 16}})
    ->Unit(benchmark::kMicrosecond);

}  // namespace
