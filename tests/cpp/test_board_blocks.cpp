// -- Tests / BoardBlocks: the soundboard in blocks of samples, against the board that goes sample by sample -
// OBJECT:    the tests of bdsm/assemblies/board_blocks.hpp: the rows' speeds, the microphones, the elements'
//            drives and the energy of a board in blocks, held against the engine's own bank and against the
//            same step worked out with 32 digits.
// INVARIANT: both sides start from one state and get the same forces; what is compared is what a string or a
//            listener meets, the rows' speeds and the sound.
// ENFORCED:  by construction (each case names its bound, and what was measured on 2026-12-25 beside it).
// SEE:       ADR-0017 3.2, 9 (LV1 to LV3) and A.3, A.4 (what blocks have to keep); board_blocks.hpp;
//            exact/dd.hpp (the 32 digits); test_modal_bank.cpp (the bank); test_bridge.cpp (the bridge).
//
// Why it matters. In exact arithmetic a board in blocks is the board. Nothing in its code looks like the
// bank's, though: tables of powers and of answers stand where the bank has one line for each mode. A table
// with a wrong entry gives a board that sounds right and is not. And the bridge's motion is what all strings
// feel, so its rounding is everybody's.
//
// Three comparisons:
//   - with the bank, sample by sample for a second: no more than rounding apart;
//   - with the exact step, 32 digits: the blocks are nearer to it than the bank is, which is what ADR-0017
//     asks of a new form of the step;
//   - of a board's energy at the two edges of a block with the work and the losses in between.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <thread>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/board_blocks.hpp"
#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"

#include "exact/dd.hpp"

// A build with a sanitizer (clang's spelling, then GCC's) takes some 70 times as long, and what it looks for
// shows in the first blocks: there every run is a twentieth as long, and the largest board has fewer modes.
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define BDSMTEST_BOARD_BLOCKS_SANITIZED 1
#endif
#endif
#if (defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)) && \
    !defined(BDSMTEST_BOARD_BLOCKS_SANITIZED)
#define BDSMTEST_BOARD_BLOCKS_SANITIZED 1
#endif

namespace {

#if defined(BDSMTEST_BOARD_BLOCKS_SANITIZED)
constexpr int kShorter = 20;  ///< runs are this many times shorter than the claims say
#else
constexpr int kShorter = 1;
#endif

using bdsm::BoardBlockAudit;
using bdsm::BoardBlocks;
using bdsm::BridgeSource;
using bdsm::ModeCoeffs;
using bdsm::RowElement;
using bdsm::Status;
using bdsmtest::exact::dd;  // not la::Dd, which the blocks' tables are made with: a mistake there must show
constexpr double kTwoPi = 2.0 * std::numbers::pi;

// ===========================================================================================================
// Boards
// ===========================================================================================================

/// The piano's simplified board with its high band, at one sample rate: 81 modes, 32 rows, 32 elements, 2
/// microphones.
template <class T>
struct SimpleBoard {
  std::unique_ptr<bdsm::HeapArena> memory, more;
  bdsm::StandinBoard made;
  bdsm::BoardDescription d;
  bdsm::TwoAxisBridge<T> bridge;

  explicit SimpleBoard(double fs) {
    const bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
    memory = std::make_unique<bdsm::HeapArena>(bdsm::StandinBoard::required_bytes(spec));
    REQUIRE(made.init(*memory, spec) == Status::ok);
    d = made.description();
    bdsm::HighBandElement e[64];
    const int n = bdsm::default_high_band(d, fs, e);
    more = std::make_unique<bdsm::HeapArena>(bdsm::TwoAxisBridge<T>::required_bytes(d, n));
    REQUIRE(
        bridge.init(*more, d, fs, std::span<const bdsm::HighBandElement>(e, static_cast<std::size_t>(n))) ==
        Status::ok);
  }
};

/// A board of any size made up here, as BoardBlocks reads it and as a bank: modes from 40 Hz up, all with one
/// loss factor (a soundboard's is some 0.02), random weights.
struct MadeBoard {
  int n = 0, r = 0;
  double fs = 48000.0;
  std::vector<ModeCoeffs> c;
  std::vector<double> w, ra, rv;  ///< rows x modes; one microphone
  std::vector<RowElement> e;

  MadeBoard(int modes, int rows, double top_hz, double rate, unsigned seed, double loss = 0.02)
      : n(modes), r(rows), fs(rate) {
    std::mt19937_64 rng(seed);
    std::normal_distribution<double> g;
    for (int i = 0; i < n; ++i) {
      const double f = 40.0 * std::pow(top_hz / 40.0, (i + 0.5) / n);
      ModeCoeffs m;
      REQUIRE(bdsm::design_resonant_mode(f, 0.5 * loss * kTwoPi * f, 2.0, fs, m) == Status::ok);
      c.push_back(m);
      ra.push_back(1e-3 * g(rng)), rv.push_back(1e-2 * g(rng));
    }
    for (int i = 0; i < n * r; ++i) w.push_back(g(rng));
  }
  [[nodiscard]] int modes() const { return n; }
  [[nodiscard]] int rows() const { return r; }
  [[nodiscard]] int mics() const { return 1; }
  [[nodiscard]] int elements() const { return static_cast<int>(e.size()); }
  [[nodiscard]] double fs_hz() const { return fs; }
  [[nodiscard]] ModeCoeffs mode(int i) const { return c[static_cast<std::size_t>(i)]; }
  [[nodiscard]] double weight(int i, int k) const { return w[static_cast<std::size_t>(i * n + k)]; }
  [[nodiscard]] double mic_acceleration(int, int i) const { return ra[static_cast<std::size_t>(i)]; }
  [[nodiscard]] double mic_velocity(int, int i) const { return rv[static_cast<std::size_t>(i)]; }
  [[nodiscard]] RowElement element(int i) const { return e[static_cast<std::size_t>(i)]; }
};
static_assert(bdsm::BoardSource<MadeBoard>);

/// The engine's bank of such a board, with the memory it lies in.
struct MadeBank {
  bdsm::HeapArena memory;
  bdsm::ModalBank<double> bank;
  explicit MadeBank(const MadeBoard& b)
      : memory(bdsm::ModalBank<double>::required_bytes(b.n, b.r, b.elements())) {
    REQUIRE(bank.init(memory, b.n, b.r, b.fs, b.elements()) == Status::ok);
    for (int i = 0; i < b.n; ++i) {
      bank.set_mode(i, b.mode(i));
      for (int r = 0; r < b.r; ++r) bank.set_weight(r, i, b.weight(r, i));
    }
    for (int k = 0; k < b.elements(); ++k)
      REQUIRE(bank.set_element(k, b.element(k).row, b.element(k).c) == Status::ok);
    bank.prepare();
  }
};

/// Blocks of B samples of board s, with the memory they lie in.
template <int B>
struct Blocks {
  std::unique_ptr<bdsm::HeapArena> memory;
  std::unique_ptr<BoardBlocks<B>> board = std::make_unique<BoardBlocks<B>>();

  template <class S>
  explicit Blocks(const S& s) {
    memory = std::make_unique<bdsm::HeapArena>(
        BoardBlocks<B>::required_bytes(s.modes(), s.rows(), s.mics(), s.elements()));
    REQUIRE(board->init(*memory, s) == Status::ok);
  }
  BoardBlocks<B>* operator->() { return board.get(); }
  /// Every part and the parts' sum: the next block begins.
  template <bool Audit = false>
  void begin() {
    for (int p = 0; p < board->parts(); ++p) board->template part<Audit>(p);
    board->begin();
  }
};

/// What strings do to a bridge, for a test: a tone of its own on every row, dying away, a click now and then
/// and a little noise; 0.1 N or so.
struct Forces {
  std::mt19937_64 rng;
  std::normal_distribution<double> g;
  double fs;
  int t = 0;
  Forces(unsigned seed, double rate) : rng(seed), fs(rate) {}
  void next(std::span<double> e) {
    const double s = t / fs, level = std::exp(-3.0 * s);
    const bool click = t % 4801 == 7;
    for (std::size_t i = 0; i < e.size(); ++i)
      e[i] = level * (std::sin(kTwoPi * (55.0 + 37.0 * static_cast<double>(i)) * s) + 0.05 * g(rng) +
                      (click ? 3.0 * g(rng) : 0.0));
    ++t;
  }
};

/// A random state for the modes of a bank, some millimetres a second.
template <class T>
void stir(bdsm::ModalBank<T>& bank, unsigned seed) {
  std::mt19937_64 rng(seed);
  std::normal_distribution<double> g;
  for (int n = 0; n < bank.modes(); ++n) {
    const double omega = std::sqrt(bank.stiffness(n) / bank.mass(n));
    bank.set_state(n, 1e-3 * g(rng) / omega, 1e-3 * g(rng));
  }
  for (int k = 0; k < bank.elements(); ++k) bank.set_element_state(k, 1e-8 * g(rng), 1e-4 * g(rng));
}

// ===========================================================================================================
// Against the bank
// ===========================================================================================================

/// The largest differences between blocks and bank, each over the largest value of its kind.
struct Apart {
  double still = 0.0, flow = 0.0, sound = 0.0, drive = 0.0;
};
template <int B>
Apart against_the_bank(double fs, double seconds) {
  SimpleBoard<double> s(fs);
  bdsm::ModalBank<double>& bank = s.bridge.board();
  stir(bank, 5);
  s.bridge.prime_radiation();
  Blocks<B> blocks(BridgeSource<double>(s.bridge, s.d));
  blocks->load(bank);
  Forces forces(9, fs);
  std::vector<double> a(32), e(32);
  double p[2];
  Apart worst, most;
  for (int k = 0; k < static_cast<int>(seconds * fs) / B; ++k) {
    blocks.begin();
    for (int m = 0; m < B; ++m) {
      forces.next(e);
      blocks->free_moves(a.data());
      bank.free_pass(nullptr);
      for (int i = 0; i < 32; ++i)
        worst.still = std::max(
            worst.still, std::fabs(a[static_cast<std::size_t>(i)] - (bank.flow_free(i) - bank.flow_now(i))));
      blocks->push(e.data());
      bank.apply(e.data());
      s.bridge.radiate(p);
      for (int i = 0; i < 32; ++i) {
        most.flow = std::max(most.flow, std::fabs(bank.flow_end(i)));
        worst.flow = std::max(worst.flow, std::fabs(blocks->flow(i) - bank.flow_end(i)));
        most.drive = std::max(most.drive, std::fabs(bank.element_drive(i)));
        worst.drive = std::max(worst.drive, std::fabs(blocks->element_drive()[static_cast<std::size_t>(i)] -
                                                      bank.element_drive(i)));
      }
      for (int j = 0; j < 2; ++j) {
        most.sound = std::max(most.sound, std::fabs(p[j]));
        worst.sound = std::max(worst.sound, std::fabs(blocks->pressure(j) - p[j]));
      }
    }
  }
  return {worst.still / most.flow, worst.flow / most.flow, worst.sound / most.sound,
          worst.drive / most.drive};
}

// Claim: over a second of forces on the piano's own simplified board, the rows' speeds, their free moves, the
// sound at the microphones and the high band's drives are the bank's to rounding, at every block length and
// sample rate. Measured, as a share of the largest value: free moves 2e-16, speeds 3e-15, sound 7e-14
// (radiate takes one large sum from another, where the blocks take none). The drives are the bank's bit for
// bit, since the elements go sample by sample in its own arithmetic.
TEMPLATE_TEST_CASE_SIG("board blocks: the bank's step, sample by sample", "[board_blocks]", ((int B), B), 1,
                       2, 4, 8, 16, 32) {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  const Apart x = against_the_bank<B>(fs, 1.0 / kShorter);
  CAPTURE(B, fs, x.still, x.flow, x.sound, x.drive);
  CHECK(x.still < 1e-15);
  CHECK(x.flow < 1e-14);
  CHECK(x.sound < 3e-13);
  CHECK(x.drive == 0.0);
}

// The same for a bridge whose bank holds float: the blocks take its coefficients as they are and work in
// double.
TEST_CASE("board blocks: a board of single precision", "[board_blocks]") {
  SimpleBoard<float> s(48000.0);
  bdsm::ModalBank<float>& bank = s.bridge.board();
  stir(bank, 5);
  Blocks<16> blocks(BridgeSource<float>(s.bridge, s.d));
  blocks->load(bank);
  Forces forces(9, 48000.0);
  std::vector<double> a(32), e(32);
  double worst = 0.0, most = 0.0;
  for (int k = 0; k < 60; ++k) {
    blocks.begin();
    for (int m = 0; m < 16; ++m) {
      forces.next(e);
      blocks->free_moves(a.data());
      blocks->push(e.data());
      bank.free_pass(nullptr);
      bank.apply(e.data());
      for (int i = 0; i < 32; ++i) {
        most = std::max(most, std::fabs(bank.flow_end(i)));
        worst = std::max(worst, std::fabs(blocks->flow(i) - bank.flow_end(i)));
      }
    }
  }
  CAPTURE(worst / most);
  CHECK(worst < 1e-5 * most);
}

// Claim: other sizes too: more rows than one strip of sums holds, a last part that is not full, modes on both
// sides of the angle below which they go by differences, an element that shares its row with another. Method:
// a board made up of 300 modes to 12 kHz on 132 rows, the live board's number, against a bank of the same
// modes.
TEMPLATE_TEST_CASE_SIG("board blocks: a board of many rows", "[board_blocks]", ((int B), B), 1, 4, 16) {
  MadeBoard made(kShorter > 1 ? 44 : 300, 132, 12000.0, 48000.0, 3);
  for (const int row : {5, 131, 5}) {
    RowElement x;
    x.row = row;
    REQUIRE(bdsm::design_bilinear_mode(0.002, 90.0, 4e6, made.fs, x.c) == Status::ok);
    made.e.push_back(x);
  }
  MadeBank of(made);
  bdsm::ModalBank<double>& bank = of.bank;
  stir(bank, 8);
  Blocks<B> blocks(made);
  blocks->load(bank);
  Forces forces(4, made.fs);
  std::vector<double> a(132), e(132);
  double worst = 0.0, most = 0.0;
  for (int k = 0; k < 4800 / kShorter / B; ++k) {
    blocks.begin();
    for (int m = 0; m < B; ++m) {
      forces.next(e);
      blocks->free_moves(a.data());
      blocks->push(e.data());
      bank.free_pass(nullptr);
      bank.apply(e.data());
      for (int i = 0; i < made.r; ++i) {
        most = std::max(most, std::fabs(bank.flow_end(i)));
        worst = std::max(worst, std::fabs(blocks->flow(i) - bank.flow_end(i)));
      }
    }
  }
  CAPTURE(B, worst / most);
  CHECK(worst < 1e-14 * most);  // measured: 2e-15
}

// ===========================================================================================================
// Against the exact step
// ===========================================================================================================

/// The bank's step for every mode in numbers of 32 digits: v+ = v - c_q (q + h v) - delta v + y0 u, q+ = q +
/// h (v + v+), from coefficients, weights and forces taken as exact. The rows' speeds, without elements.
struct ExactBoard {
  const bdsm::ModalBank<double>& bank;
  double h;
  std::vector<dd> q, v;
  explicit ExactBoard(const bdsm::ModalBank<double>& b) : bank(b), h(0.5 * b.step()) {
    for (int n = 0; n < b.modes(); ++n) q.push_back(b.position(n)), v.push_back(b.velocity(n));
  }
  void step(std::span<const double> e) {
    for (std::size_t n = 0; n < q.size(); ++n) {
      const int i = static_cast<int>(n);
      dd u;
      for (std::size_t r = 0; r < e.size(); ++r) u += dd(bank.weight(static_cast<int>(r), i)) * e[r];
      const dd v1 = v[n] + (q[n] + v[n] * h) * -bank.c_q(i) + v[n] * -bank.delta(i) + u * bank.y0(i);
      q[n] = q[n] + (v[n] + v1) * h;
      v[n] = v1;
    }
  }
  [[nodiscard]] double speed(int r) const {
    dd s;
    for (std::size_t n = 0; n < v.size(); ++n) s += v[n] * bank.weight(r, static_cast<int>(n));
    return s.hi;
  }
};

// Claim (ADR-0017 LV1, for the board alone): the rows' speeds of the blocks are no further from the exact
// step's than the bank's are, in the mean over starts at most 1.1 times as far. Method: the simplified board
// without its elements, 8 random states with their own forces, 20 ms each; the error is the root of the sum
// of squares over rows and samples. Measured: 0.87 times for single samples, 0.47 in blocks of 4, 0.39 of 8,
// 0.36 of 16, 0.46 of 32; where products and sums round apart (x86-64 without its fused instruction): 0.90,
// 0.51, 0.38, 0.37 and 0.50. (With the products of A^B and the state rounded: there 1.29 and 0.72 for the
// first two.)
TEMPLATE_TEST_CASE_SIG("board blocks: nearer to the exact step than the bank", "[board_blocks]", ((int B), B),
                       1, 4, 8, 16, 32) {
  double ratio = 0.0;
  constexpr int kStarts = kShorter > 1 ? 2 : 8;
  for (unsigned start = 0; start < kStarts; ++start) {
    const bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
    bdsm::HeapArena memory(bdsm::StandinBoard::required_bytes(spec));
    bdsm::StandinBoard made;
    REQUIRE(made.init(memory, spec) == Status::ok);
    const bdsm::BoardDescription d = made.description();
    bdsm::HeapArena more(bdsm::TwoAxisBridge<double>::required_bytes(d));
    bdsm::TwoAxisBridge<double> bridge;
    REQUIRE(bridge.init(more, d, 48000.0) == Status::ok);
    bdsm::ModalBank<double>& bank = bridge.board();
    stir(bank, 100 + start);
    ExactBoard exact(bank);
    Blocks<B> blocks(BridgeSource<double>(bridge, d));
    blocks->load(bank);
    Forces forces(200 + start, 48000.0);
    std::vector<double> a(32), e(32);
    double of_blocks = 0.0, of_bank = 0.0;
    for (int k = 0; k < 960 / B; ++k) {
      blocks.begin();
      for (int m = 0; m < B; ++m) {
        forces.next(e);
        blocks->free_moves(a.data());
        blocks->push(e.data());
        bank.free_pass(nullptr);
        bank.apply(e.data());
        exact.step(e);
        for (int i = 0; i < 32; ++i) {
          const double x = exact.speed(i), y = blocks->flow(i) - x, z = bank.flow_end(i) - x;
          of_blocks += y * y, of_bank += z * z;
        }
      }
    }
    ratio += std::sqrt(of_blocks / of_bank) / kStarts;
  }
  CAPTURE(B, ratio);
  CHECK(ratio < 1.1);
  if (B > 1) CHECK(ratio < 0.8);
}

// Claim: the same for modes that ring on, as a cymbal's would. A soundboard's die within some hundred blocks,
// and what is wrong in the last digit of the map over a block dies with them; here it would add up in every
// block and leave the mode a little ahead or behind. Method: 40 modes with a loss factor of 1e-5 swing for a
// second by themselves; the error is that of the last tenth. Measured: 0.92, 0.43 and 0.30 times the bank's
// in blocks of 1, 4 and 16; where products and sums round apart 0.75, 0.34 and 0.24. (Without what the map's
// rounding left over 33, 21 and 7. So too, where they round apart, if it is added to products that have been
// rounded: 22, 10 and 4.)
TEMPLATE_TEST_CASE_SIG("board blocks: modes that ring on", "[board_blocks]", ((int B), B), 1, 4, 16) {
  const MadeBoard made(40, 3, 12000.0, 48000.0, 21, 1e-5);
  MadeBank of(made);
  stir(of.bank, 22);
  ExactBoard exact(of.bank);
  Blocks<B> blocks(made);
  blocks->load(of.bank);
  const double e[3] = {};
  double a[3], of_blocks = 0.0, of_bank = 0.0;
  constexpr int kSamples = 48000 / kShorter / 32 * 32;
  for (int k = 0; k < kSamples / B; ++k) {
    blocks.begin();
    for (int m = 0; m < B; ++m) {
      blocks->free_moves(a);
      blocks->push(e);
      of.bank.free_pass(nullptr);
      of.bank.apply(e);
      exact.step(e);
      if (k * B < kSamples / 10 * 9) continue;
      for (int i = 0; i < 3; ++i) {
        const double x = exact.speed(i), y = blocks->flow(i) - x, z = of.bank.flow_end(i) - x;
        of_blocks += y * y, of_bank += z * z;
      }
    }
  }
  const double ratio = std::sqrt(of_blocks / of_bank);
  CAPTURE(B, ratio);
  CHECK(ratio < 1.1);
}

// ===========================================================================================================
// Energy, order, edges
// ===========================================================================================================

// Claim (LV3, for the board alone): over every block the board's energy changes by the work of the forces
// less what modes and elements lose, within 1e-13 of the larger of the energy and the gross work; and the
// state that the tail gives at a block's end is the one that the samples give one by one, within 1e-14 of the
// motion (the root of the energy that the difference of the two holds). Measured: 3e-15 and 4e-16. And the
// audit changes no bit.
TEMPLATE_TEST_CASE_SIG("board blocks: every block closes its energy balance", "[board_blocks][T3]",
                       ((int B), B), 1, 4, 8, 16, 32) {
  SimpleBoard<double> s(48000.0);
  stir(s.bridge.board(), 6);
  Blocks<B> audited(BridgeSource<double>(s.bridge, s.d)), plain(BridgeSource<double>(s.bridge, s.d));
  audited->load(s.bridge.board());
  plain->load(s.bridge.board());
  Forces forces(2, 48000.0);
  std::vector<double> a(32), b(32), e(32);
  double before = 0.0, worst = 0.0, gap = 0.0, element = 0.0, all = 0.0;
  bool same = true;
  for (int k = 0; k <= 9600 / kShorter / B; ++k) {
    audited.template begin<true>();
    plain.begin();
    const double now = audited->energy();
    if (k > 0) {
      const BoardBlockAudit& u = audited->audit();
      const double off = now - before - (u.port_work - u.dissipated);
      worst = std::max(worst, std::fabs(off) / std::max(now, u.gross_work));
      gap = std::max(gap, std::sqrt(u.state_gap / now));
      element += u.element_dissipated, all += u.dissipated;
    }
    before = now;
    for (int m = 0; m < B; ++m) {
      forces.next(e);
      audited->free_moves(a.data());
      plain->free_moves(b.data());
      audited->template push<true>(e.data());
      plain->push(e.data());
      for (int i = 0; i < 32; ++i) same = same && audited->flow(i) == plain->flow(i);
    }
  }
  CAPTURE(B, worst, gap);
  CHECK(worst < 1e-13);
  CHECK((gap > 0.0 && gap < 1e-14));
  CHECK((element > 0.0 && element < all));
  CHECK(same);
}

// Claim (LV4, for the board alone): which thread runs a part, and when, changes no bit. Method: one board's
// parts in order, another's backwards, a third's on a thread each.
TEST_CASE("board blocks: the parts in any order and on any thread", "[board_blocks][tsan]") {
  const MadeBoard made(150, 40, 6000.0, 48000.0, 12);
  Blocks<8> x(made), y(made), z(made);
  Forces forces(1, 48000.0);
  std::vector<double> a(40), e(40);
  REQUIRE(x->parts() == 5);
  bool same = true;
  for (int k = 0; k < 40; ++k) {
    for (int p = 0; p < 5; ++p) x->part(p);
    for (int p = 4; p >= 0; --p) y->part(p);
    std::vector<std::thread> threads;
    for (int p = 0; p < 5; ++p) threads.emplace_back([&z, p] { z->part(p); });
    for (std::thread& t : threads) t.join();
    for (Blocks<8>* b : {&x, &y, &z}) (*b)->begin();
    for (int m = 0; m < 8; ++m) {
      forces.next(e);
      for (Blocks<8>* b : {&x, &y, &z}) (*b)->free_moves(a.data()), (*b)->push(e.data());
      for (int i = 0; i < 40; ++i) same = same && x->flow(i) == y->flow(i) && x->flow(i) == z->flow(i);
      same = same && x->pressure(0) == y->pressure(0) && x->pressure(0) == z->pressure(0);
    }
  }
  for (int n = 0; n < made.n; ++n)
    same = same && x->position(n) == y->position(n) && x->velocity(n) == z->velocity(n);
  CHECK(same);
}

// Claim (LV2 and A.4, for the board alone): what a string's end sums up from the rows' moves stays with the
// rows, and the rows with the modes. Over ten seconds the sum of all moves of a row is its speed, and at
// every control tick the speeds carried from the forces are found where the modes have them. Method: the
// moves are summed with their rounding, so that the test adds none of its own. Measured, as shares of the
// largest speed: 3.3e-16 and 2.3e-16. (A board that forgets at a tick what it last told the rows: 2.4e-15 for
// the first. One that drops the rounding instead of carrying it: 6.0e-16 for the second. Speeds made anew by
// plain sums, 2.6e-16, are too close to be told apart here.)
TEST_CASE("board blocks: the sum of a row's moves is its speed, and the modes'", "[board_blocks]") {
  SimpleBoard<double> s(48000.0);
  Blocks<16> blocks(BridgeSource<double>(s.bridge, s.d));
  Forces forces(3, 48000.0);
  std::vector<double> a(32), e(32);
  std::vector<dd> total(32);
  double most = 0.0, worst = 0.0, correction = 0.0;
  for (int k = 0; k < 30000 / kShorter; ++k) {
    if (forces.t > 96000) forces.t = 0;  // struck again every two seconds
    blocks.begin();
    correction = std::max(correction, blocks->correction());
    for (int m = 0; m < 16; ++m) {
      forces.next(e);
      blocks->free_moves(a.data());
      blocks->push(e.data());
      for (int i = 0; i < 32; ++i) {
        dd& x = total[static_cast<std::size_t>(i)];
        x += blocks->move(i);
        most = std::max(most, std::fabs(x.hi));
      }
    }
  }
  for (int i = 0; i < 32; ++i)
    worst = std::max(worst, std::fabs(total[static_cast<std::size_t>(i)].hi - blocks->flow(i)));
  const double moves = worst / most * 1e16, carried = correction / most * 1e16;
  CAPTURE(moves, carried);
  CHECK(moves < 10.0);
  CHECK((carried > 0.0 && carried < (bdsm::kFastFma<double> ? 4.5 : 10.0)));  // products that round: more
}

// Claim: a board can stop at a block's edge and go on, in blocks or in the bank. Method: after 9 blocks one
// board is settled and goes on, a second one's state is given to a bank and taken back, a third runs through;
// 11 blocks more agree within rounding. (Nine, an odd number: the ones that stopped make their rows' speeds
// anew at other blocks than the third from there on.) Measured: 3e-16.
TEST_CASE("board blocks: stopping at an edge, and the state to a bank and back", "[board_blocks]") {
  SimpleBoard<double> s(48000.0);
  stir(s.bridge.board(), 7);
  const BridgeSource<double> source(s.bridge, s.d);
  Blocks<16> through(source), settled(source), carried(source);
  for (Blocks<16>* b : {&through, &settled, &carried}) (*b)->load(s.bridge.board());
  Forces forces(6, 48000.0);
  std::vector<double> a(32), e(32);
  double worst = 0.0, most = 0.0;
  for (int k = 0; k < 20; ++k) {
    if (k == 9) {
      for (Blocks<16>* b : {&settled, &carried}) {
        for (int p = 0; p < (*b)->parts(); ++p) (*b)->finish(p);
        (*b)->settle();
      }
      const double energy = carried->energy();
      carried->store(s.bridge.board());
      CHECK(std::fabs(s.bridge.board().energy() - energy) < 1e-14 * energy);
      carried->clear();
      CHECK(carried->energy() == 0.0);
      carried->load(s.bridge.board());
    }
    for (Blocks<16>* b : {&through, &settled, &carried}) b->begin();
    for (int m = 0; m < 16; ++m) {
      forces.next(e);
      for (Blocks<16>* b : {&through, &settled, &carried}) (*b)->free_moves(a.data()), (*b)->push(e.data());
      for (int i = 0; i < 32; ++i) {
        most = std::max(most, std::fabs(through->flow(i)));
        worst = std::max({worst, std::fabs(settled->flow(i) - through->flow(i)),
                          std::fabs(carried->flow(i) - through->flow(i))});
      }
    }
  }
  CAPTURE(worst / most);
  CHECK(worst < 1e-14 * most);

  // A state may also be put in the place of a running one, after any block.
  for (int k = 0; k < 3; ++k) {
    through.begin();
    for (int m = 0; m < 16; ++m) through->free_moves(a.data()), through->push(e.data());
  }
  stir(s.bridge.board(), 19);
  through->load(s.bridge.board());
  through.begin();
  for (int i = 0; i < 32; ++i) {
    const double f = s.bridge.board().flow_end(i);
    CHECK(std::fabs(through->flow(i) - f) < 1e-14 * std::fabs(f) + 1e-18);
  }
}

// Claim: blocks in which nothing moves need not be made, if the board is told how many have gone by: what it
// does afterwards has the same bits, those blocks included in which it makes the rows' speeds anew. Method:
// for every place in a control tick, two boards at rest, one of which makes the empty blocks and the other
// passes them over; then the same forces on both, for two ticks. A third one is not told, and its last digits
// differ: else the count would be for nothing.
TEMPLATE_TEST_CASE_SIG("board blocks: blocks at rest need not be made", "[board_blocks]", ((int B), B), 1, 4,
                       16) {
  constexpr int kTick = bdsm::kControlPeriod / B;
  SimpleBoard<double> s(48000.0);
  const BridgeSource<double> source(s.bridge, s.d);
  Blocks<B> made(source), passed(source), untold(source);
  std::vector<double> a(32), e(32);
  int differ = 0, untold_differs = 0;
  for (int k = 0; k < kTick; ++k) {
    for (Blocks<B>* b : {&made, &passed, &untold}) (*b)->clear(), b->begin();
    std::fill(e.begin(), e.end(), 0.0);
    for (int block = 0; block < k; ++block) {
      for (int m = 0; m < B; ++m) made->free_moves(a.data()), made->push(e.data());
      made.begin();
    }
    passed->stay_at_rest(k);
    Forces forces(6, 48000.0);
    for (int block = 0; block < 2 * kTick; ++block) {
      if (block > 0)
        for (Blocks<B>* b : {&made, &passed, &untold}) b->begin();
      for (int m = 0; m < B; ++m) {
        forces.next(e);
        for (Blocks<B>* b : {&made, &passed, &untold}) (*b)->free_moves(a.data()), (*b)->push(e.data());
        for (int i = 0; i < 32; ++i) {
          differ += passed->flow(i) != made->flow(i) ? 1 : 0;
          untold_differs += untold->flow(i) != made->flow(i) ? 1 : 0;
        }
        for (int j = 0; j < made->mics(); ++j) differ += passed->pressure(j) != made->pressure(j) ? 1 : 0;
      }
    }
  }
  CHECK(differ == 0);
  CHECK(untold_differs > 0);
}

// Claim: what is no board is refused, and an arena too small is said to be so.
TEST_CASE("board blocks: what they refuse", "[board_blocks]") {
  const MadeBoard good(20, 6, 3000.0, 48000.0, 1);
  const std::size_t bytes = BoardBlocks<8>::required_bytes(20, 6, 1, 1);
  const auto init = [bytes](const MadeBoard& b, std::size_t less = 0) {
    bdsm::HeapArena memory(bytes - less);
    BoardBlocks<8> x;
    const Status s = x.init(memory, b);
    CHECK(x.ready() == (s == Status::ok));
    return s;
  };
  CHECK(init(good) == Status::ok);
  CHECK(init(good, bytes / 2) == Status::out_of_memory);
  const auto refused = [&](auto&& change) {
    MadeBoard b = good;
    change(b);
    CHECK(init(b) == Status::invalid_argument);
  };
  refused([](MadeBoard& b) { b.n = 0; });
  refused([](MadeBoard& b) { b.r = 0; });
  refused([](MadeBoard& b) { b.fs = 0.0; });
  refused([](MadeBoard& b) { b.fs = std::nan(""); });
  refused([](MadeBoard& b) { b.c[3].c_q = -1.0; });
  refused([](MadeBoard& b) { b.c[3].delta = 2.5; });
  refused([](MadeBoard& b) { b.c[3].y0 = 0.0; });
  refused([](MadeBoard& b) { b.c[3].mass = std::nan(""); });
  refused([](MadeBoard& b) { b.w[7] = std::nan(""); });
  refused([](MadeBoard& b) { b.ra[7] = std::nan(""); });
  RowElement x;
  REQUIRE(bdsm::design_bilinear_mode(0.002, 90.0, 4e6, 48000.0, x.c) == Status::ok);
  x.row = 6;
  refused([&x](MadeBoard& b) { b.e.push_back(x); });
}

}  // namespace
