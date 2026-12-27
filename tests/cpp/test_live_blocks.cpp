// -- Tests / LiveBlocks: the live board in blocks of four, against the board that goes sample by sample -----
// OBJECT:    the tests of bdsm/assemblies/live_blocks.hpp: the rows' speeds, the microphones and the energy
//            of a live board in blocks, with 0 to 2 blocks of look-ahead, held against the engine's own
//            bank and against the same step worked out with 32 digits.
// INVARIANT: both sides start from one state and get the same forces; what is compared is what a string or a
//            listener meets, the rows' speeds and the sound.
// ENFORCED:  by construction (each case names its bound, and what was measured on 2026-12-25 beside it).
// SEE:       ADR-0012 6.1, 9 (tests 6 to 8) and A.2 (what the blocks have to keep); live_blocks.hpp;
//            made_live_board.hpp (the boards); exact/dd.hpp (the 32 digits); test_board_blocks.cpp (the same
//            for the simplified board).
//
// Why it matters. With look-ahead the modes hear of a push five to twelve samples after it was made. That is
// no delay only if what the rows were told in the meantime, from tables, is exactly what the modes would have
// said. An entry of a table that is wrong, or a push that goes missing between two blocks, gives a board that
// sounds right for a while.
//
// The board here has 84 modes in three bands, 26 rows and 7 strings, with sizes that fill nothing evenly;
// one case has the real board's size.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <random>
#include <span>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/live_blocks.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/arena.hpp"

#include "exact/dd.hpp"
#include "made_live_board.hpp"

// A build with a sanitizer (clang's spelling, then GCC's) takes some 70 times as long, and what it looks for
// shows in the first blocks: there every run is a twentieth as long, and no board has the real one's size.
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define BDSMTEST_LIVE_BLOCKS_SANITIZED 1
#endif
#endif
#if (defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)) && \
    !defined(BDSMTEST_LIVE_BLOCKS_SANITIZED)
#define BDSMTEST_LIVE_BLOCKS_SANITIZED 1
#endif

namespace {

#if defined(BDSMTEST_LIVE_BLOCKS_SANITIZED)
constexpr int kShorter = 20;  ///< runs are this many times shorter than the claims say
#else
constexpr int kShorter = 1;
#endif

using bdsm::LiveBlockAudit;
using bdsm::LiveBlocks;
using bdsm::LiveBoard;
using bdsm::LiveRows;
using bdsm::Status;
using bdsmtest::MadeLive;
using bdsmtest::exact::dd;
constexpr double kTwoPi = 2.0 * bdsmtest::kPi;
constexpr int kB = LiveBlocks::kSamples;

// ===========================================================================================================
// Boards
// ===========================================================================================================

/// A made live board at a sample rate, and the engine's bank of its modes with a port for every row.
struct Made {
  std::vector<std::byte> file;
  bdsm::ModeTable table;
  std::unique_ptr<bdsm::HeapArena> memory, of_bank;
  LiveBoard board;
  bdsm::ModalBank<double> bank;

  explicit Made(unsigned seed, double fs = 48000.0, const MadeLive::Size& size = {})
      : file(MadeLive(seed, size).table().file()) {
    REQUIRE(table.open(file) == Status::ok);
    memory = std::make_unique<bdsm::HeapArena>(LiveBoard::required_bytes(table));
    REQUIRE(board.init(*memory, table, fs) == Status::ok);
    of_bank = std::make_unique<bdsm::HeapArena>(
        bdsm::ModalBank<double>::required_bytes(board.modes(), board.rows(), 0));
    REQUIRE(bank.init(*of_bank, board.modes(), board.rows(), fs, 0) == Status::ok);
    for (int n = 0; n < board.modes(); ++n) {
      bank.set_mode(n, board.mode(n));
      for (int r = 0; r < board.rows(); ++r) bank.set_weight(r, n, board.row_weight(r, n));
    }
    bank.prepare();
  }
  /// A random state, some millimetres a second.
  void stir(unsigned seed) {
    std::mt19937_64 rng(seed);
    std::normal_distribution<double> g;
    for (int n = 0; n < bank.modes(); ++n) {
      const double omega = std::sqrt(bank.stiffness(n) / bank.mass(n));
      bank.set_state(n, 1e-3 * g(rng) / omega, 1e-3 * g(rng));
    }
  }
  /// The bank through a sample of forces, and what microphone j hears of it, as TwoAxisBridge::radiate does.
  void step(const double* f, std::vector<double>& sound) {
    std::vector<double> before(static_cast<std::size_t>(bank.modes()));
    for (int n = 0; n < bank.modes(); ++n) before[static_cast<std::size_t>(n)] = bank.velocity(n);
    bank.free_pass(nullptr);
    bank.apply(f);
    for (std::size_t j = 0; j < sound.size(); ++j) {
      sound[j] = 0.0;
      for (int n = 0; n < bank.modes(); ++n) {
        const double v0 = before[static_cast<std::size_t>(n)], v1 = bank.velocity(n);
        const int mic = static_cast<int>(j);
        sound[j] += board.mic_acceleration(mic, n) * (v1 - v0) * board.fs() +
                    0.5 * board.mic_velocity(mic, n) * (v1 + v0);
      }
    }
  }
};

/// Blocks of a board, with the memory they lie in.
struct Blocks {
  bdsm::HeapArena memory;
  LiveBlocks blocks;
  Blocks(const LiveBoard& b, int ahead) : memory(LiveBlocks::required_bytes(b, ahead)) {
    REQUIRE(blocks.init(memory, b, ahead) == Status::ok);
  }
  LiveBlocks* operator->() { return &blocks; }
  /// The whole pass; the next block begins.
  template <bool Audit = false>
  void begin() {
    blocks.pass<Audit>();
    blocks.begin();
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
  void next(std::span<double> f) {
    const double s = t / fs, level = std::exp(-3.0 * s);
    const bool click = t % 4801 == 7;
    for (std::size_t i = 0; i < f.size(); ++i)
      f[i] = level * (std::sin(kTwoPi * (55.0 + 37.0 * static_cast<double>(i)) * s) + 0.05 * g(rng) +
                      (click ? 3.0 * g(rng) : 0.0));
    ++t;
  }
};

/// The largest differences between blocks and bank, each over the largest value of its kind.
struct Apart {
  double still = 0.0, flow = 0.0, sound = 0.0;
};
Apart against_the_bank(Made& made, int ahead, int samples) {
  made.stir(5);
  Blocks blocks(made.board, ahead);
  blocks->load(made.bank);
  Forces forces(9, made.board.fs());
  const auto rows = static_cast<std::size_t>(made.board.rows());
  std::vector<double> a(rows), f(rows), p(static_cast<std::size_t>(made.board.mics()));
  Apart worst, most;
  for (int k = 0; k < samples / kB; ++k) {
    blocks.begin();
    for (int m = 0; m < kB; ++m) {
      forces.next(f);
      blocks->free_moves(a.data());
      blocks->push(f.data());
      made.step(f.data(), p);
      for (std::size_t i = 0; i < rows; ++i) {
        const int r = static_cast<int>(i);
        const double free = made.bank.flow_free(r) - made.bank.flow_now(r);
        most.flow = std::max(most.flow, std::fabs(made.bank.flow_end(r)));
        worst.still = std::max(worst.still, std::fabs(a[i] - free));
        worst.flow = std::max(worst.flow, std::fabs(blocks->flow(r) - made.bank.flow_end(r)));
      }
      for (std::size_t j = 0; j < p.size(); ++j) {
        most.sound = std::max(most.sound, std::fabs(p[j]));
        worst.sound = std::max(worst.sound, std::fabs(blocks->pressure(static_cast<int>(j)) - p[j]));
      }
    }
  }
  return {worst.still / most.flow, worst.flow / most.flow, p.empty() ? 0.0 : worst.sound / most.sound};
}

}  // namespace

// ===========================================================================================================
// Against the bank
// ===========================================================================================================

// Claim: over a second of forces the rows' speeds, their free moves and the sound at the microphones are the
// bank's to rounding, with none, one and two blocks of look-ahead, at three sample rates. Method: from a
// random state, tones, noise and clicks on every row. Measured, as a share of the largest value: free moves
// 8e-16, speeds 4e-15, sound 8e-15.
TEST_CASE("live blocks: the bank's step, sample by sample", "[live_blocks]") {
  const int ahead = GENERATE(0, 1, 2);
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  Made made(1, fs);
  const Apart x = against_the_bank(made, ahead, static_cast<int>(fs) / kShorter);
  CAPTURE(ahead, fs, x.still, x.flow, x.sound);
  CHECK(x.still < 1e-14);
  CHECK(x.flow < 1e-14);
  CHECK(x.sound < 1e-13);
}

// Claim: the same without a microphone, with one, three and four of them; and for a board as large as the
// real one, 2,383 modes on 128 rows. Method: as before, a tenth of a second, the large one a hundredth.
// Measured: speeds 2e-15, sound 4e-15.
TEST_CASE("live blocks: any number of microphones, and the real board's size", "[live_blocks]") {
  const int ahead = GENERATE(0, 1, 2);
  for (const int mics : {0, 1, 3, 4}) {
    MadeLive::Size size;
    size.mics = mics;
    Made made(2, 48000.0, size);
    const Apart x = against_the_bank(made, ahead, 4800 / kShorter);
    CAPTURE(ahead, mics, x.flow, x.sound);
    CHECK(x.flow < 1e-14);
    CHECK(x.sound < 1e-13);
  }
  if (kShorter > 1) return;
  Made made(3, 48000.0, MadeLive::of_record());
  REQUIRE((made.board.modes() == 2383 && made.board.rows() == 128));
  const Apart x = against_the_bank(made, ahead, 480);
  CAPTURE(ahead, x.still, x.flow, x.sound);
  CHECK(x.flow < 1e-14);
  CHECK(x.sound < 1e-13);
}

// ===========================================================================================================
// Against the exact step
// ===========================================================================================================

namespace {

/// The board in numbers of 32 digits: v+ = v - c_q (q + h v) - delta v + y0 u, q+ = q + h (v + v+), for the
/// mode's coefficients and the bands' weights taken as exact.
struct ExactBoard {
  const LiveBoard& b;
  double h;
  std::vector<dd> w, q, v;  ///< [modes][rows]: sum_p G P; the state
  ExactBoard(const LiveBoard& board, const bdsm::ModalBank<double>& state) : b(board), h(0.5 / board.fs()) {
    for (int k = 0; k < b.bands(); ++k) {
      const bdsm::LiveBand x = b.band(k);
      const auto patterns = static_cast<std::size_t>(x.patterns);
      for (std::size_t n = 0; n < static_cast<std::size_t>(x.modes); ++n)
        for (std::size_t r = 0; r < static_cast<std::size_t>(b.rows()); ++r) {
          dd s;
          for (std::size_t p = 0; p < patterns; ++p)
            s += dd(x.weight[n * patterns + p]) * x.row_weight[r * patterns + p];
          w.push_back(s);
        }
    }
    for (int n = 0; n < b.modes(); ++n) q.push_back(state.position(n)), v.push_back(state.velocity(n));
  }
  void step(std::span<const double> f) {
    for (std::size_t n = 0; n < q.size(); ++n) {
      const bdsm::ModeCoeffs& c = b.mode(static_cast<int>(n));
      dd u;
      for (std::size_t r = 0; r < f.size(); ++r)
        if (f[r] != 0.0) u += w[n * f.size() + r] * f[r];
      const dd v1 = v[n] + (q[n] + v[n] * h) * -c.c_q + v[n] * -c.delta + u * c.y0;
      q[n] = q[n] + (v[n] + v1) * h;
      v[n] = v1;
    }
  }
  [[nodiscard]] double speed(int r) const {
    dd s;
    for (std::size_t n = 0; n < v.size(); ++n)
      s += w[n * static_cast<std::size_t>(b.rows()) + static_cast<std::size_t>(r)] * v[n];
    return s.hi;
  }
};

/// How far blocks and bank are from the exact step: the largest error of the blocks at any row as a share of
/// the row's largest speed, and the root mean squares of both errors over rows and samples, blocks' over
/// bank's.
struct Errors {
  double worst = 0.0, ratio = 0.0;
};
Errors against_the_exact(Made& made, int ahead, int samples) {
  made.stir(6);
  Blocks blocks(made.board, ahead);
  blocks->load(made.bank);
  ExactBoard exact(made.board, made.bank);
  Forces forces(3, made.board.fs());
  const auto rows = static_cast<std::size_t>(made.board.rows());
  std::vector<double> a(rows), f(rows), most(rows), worst(rows), none;
  double of_blocks = 0.0, of_bank = 0.0;
  for (int k = 0; k < samples; ++k) {
    if (k % kB == 0) blocks.begin();
    forces.next(f);
    blocks->free_moves(a.data());
    blocks->push(f.data());
    made.step(f.data(), none);
    exact.step(f);
    if (k % 7 != 0) continue;
    for (std::size_t s = 0; s < rows; ++s) {
      const int i = static_cast<int>(s);
      const double x = exact.speed(i), y = blocks->flow(i) - x, z = made.bank.flow_end(i) - x;
      of_blocks += y * y, of_bank += z * z;
      most[s] = std::max(most[s], std::fabs(x)), worst[s] = std::max(worst[s], std::fabs(y));
    }
  }
  Errors e;
  for (std::size_t s = 0; s < rows; ++s) e.worst = std::max(e.worst, worst[s] / most[s]);
  e.ratio = std::sqrt(of_blocks / of_bank);
  return e;
}

}  // namespace

// Claim (ADR-0012's test 7, for the board alone): over one second every row's speed stays within 1e-11 of its
// peak of the exact step's. Method: a random state and a second of forces on all rows, compared at every
// seventh sample. Measured: 2.4e-15. The errors of a board so small are its luck: over eight boards those of
// the blocks were 0.66 to 1.30 times the bank's, 0.99 in the mean.
TEST_CASE("live blocks: a second of the exact step", "[live_blocks]") {
  const int ahead = GENERATE(0, 1, 2);
  Made made(4);
  const Errors e = against_the_exact(made, ahead, 48000 / kShorter);
  CAPTURE(ahead, e.worst, e.ratio);
  CHECK(e.worst < 1e-11);
  CHECK(e.ratio < 2.0);
}

// Claim: at the real board's size the blocks are nearer to the exact step than the bank is, which adds 2,383
// modes at every row in one go, where the blocks add 64 at a time. Method: as before, 160 samples of 32
// digits for 295,000 weights. Measured: 0.53 times the bank's error, 0.57 with look-ahead.
TEST_CASE("live blocks: at the real size, nearer to the exact step than the bank", "[live_blocks]") {
  if (kShorter > 1) return;
  const int ahead = GENERATE(0, 1, 2);
  Made made(3, 48000.0, MadeLive::of_record());
  const Errors e = against_the_exact(made, ahead, 160);
  CAPTURE(ahead, e.worst, e.ratio);
  CHECK(e.worst < 1e-11);
  CHECK(e.ratio < 0.8);
}

// ===========================================================================================================
// Energy, order, edges
// ===========================================================================================================

// Claim (ADR-0012's test 6, for the board alone): over every block of pushes the board's energy changes by
// their work less what the modes lose, within 1e-13 of the larger of the energy and the gross work. A block
// begins with exactly the energy that the last one left, and the audit changes no bit. With look-ahead the
// books come a block later. Measured: 7e-16.
TEST_CASE("live blocks: every block closes its energy balance", "[live_blocks][T3]") {
  const int ahead = GENERATE(0, 1, 2);
  Made made(5);
  made.stir(7);
  Blocks audited(made.board, ahead), plain(made.board, ahead);
  audited->load(made.bank);
  plain->load(made.bank);
  const double start = made.bank.energy();
  Forces forces(2, 48000.0);
  const auto rows = static_cast<std::size_t>(made.board.rows());
  std::vector<double> a(rows), b(rows), f(rows);
  double worst = 0.0, last = start;
  int books = 0;
  bool same = true, joined = true;
  constexpr int kBlocks = 9600 / kShorter / kB;
  for (int k = 0; k < kBlocks; ++k) {
    audited.begin<true>();
    plain.begin();
    const LiveBlockAudit& u = audited->audit();
    if (k > ahead) {
      worst = std::max(worst, std::fabs(u.after - u.before - (u.port_work - u.dissipated)) /
                                  std::max(u.after, u.gross_work));
      joined = joined && (books == 0 ? std::fabs(u.before / start - 1.0) < 1e-14 : u.before == last);
      last = u.after;
      ++books;
    } else {
      joined = joined && u.gross_work == 0.0 && u.after == 0.0;
    }
    for (int m = 0; m < kB; ++m) {
      forces.next(f);
      audited->free_moves(a.data());
      plain->free_moves(b.data());
      audited->push<true>(f.data());
      plain->push(f.data());
      for (int i = 0; i < made.board.rows(); ++i) same = same && audited->flow(i) == plain->flow(i);
    }
  }
  CAPTURE(ahead, worst);
  CHECK(books == kBlocks - 1 - ahead);
  CHECK(worst < 1e-13);
  CHECK((joined && same));
}

// Claim (ADR-0012's test 8, for the board alone): which thread runs a piece of the pass, and when, changes no
// bit. Method: one board's pass whole; another's bands and units backwards; a third's on four threads, the
// bands' first pieces, then all units, then the bands' last pieces.
TEST_CASE("live blocks: the pieces in any order and on any thread", "[live_blocks][tsan]") {
  Made made(6);
  Blocks x(made.board, 1), y(made.board, 1), z(made.board, 1);
  REQUIRE((x->bands() == 3 && x->units() == 4 && x->units_of_band(2) == 2 && x->band_of(3) == 2));
  const auto on_threads = [](int pieces, auto&& piece) {
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
      threads.emplace_back([&, t] {
        for (int p = t; p < pieces; p += 4) piece(p);
      });
    for (std::thread& t : threads) t.join();
  };
  Forces forces(1, 48000.0);
  const auto rows = static_cast<std::size_t>(made.board.rows());
  std::vector<double> a(rows), f(rows);
  bool same = true;
  for (int k = 0; k < 40; ++k) {
    x->pass();
    for (int b = 2; b >= 0; --b) y->prepare(b);
    for (int p = 3; p >= 0; --p) y->unit(p);
    for (int b = 2; b >= 0; --b) y->finish(b);
    y->join();
    on_threads(3, [&](int b) { z->prepare(b); });
    on_threads(4, [&](int p) { z->unit(p); });
    on_threads(3, [&](int b) { z->finish(b); });
    z->join();
    for (Blocks* b : {&x, &y, &z}) (*b)->begin();
    for (int m = 0; m < kB; ++m) {
      forces.next(f);
      for (Blocks* b : {&x, &y, &z}) (*b)->free_moves(a.data()), (*b)->push(f.data());
      for (int i = 0; i < made.board.rows(); ++i)
        same = same && x->flow(i) == y->flow(i) && x->flow(i) == z->flow(i);
      same = same && x->pressure(1) == y->pressure(1) && x->pressure(1) == z->pressure(1);
    }
  }
  for (Blocks* b : {&x, &y, &z}) (*b)->settle();
  for (int n = 0; n < made.board.modes(); ++n)
    same = same && x->position(n) == y->position(n) && x->velocity(n) == z->velocity(n);
  CHECK(same);
}

// Claim: at the end of any block the modes can be asked where they stand, settle(), and go on from there as
// if nobody had asked. A board that is asked after every block, half of the times after the next pass has
// been done, and one that is never asked stay as near to the bank as each other; and their modes are where
// the bank's are. Method: 0.1 s. Measured: 1.3e-15 of the motion.
TEST_CASE("live blocks: the state at a block's edge", "[live_blocks]") {
  const int ahead = GENERATE(0, 1, 2);
  Made made(7);
  made.stir(8);
  Blocks asked(made.board, ahead), never(made.board, ahead);
  asked->load(made.bank);
  never->load(made.bank);
  CHECK((asked->position(80) == made.bank.position(80) && asked->velocity(3) == made.bank.velocity(3)));
  CHECK(std::fabs(asked->energy() / made.bank.energy() - 1.0) < 1e-14);
  Forces forces(4, 48000.0);
  const auto rows = static_cast<std::size_t>(made.board.rows());
  std::vector<double> a(rows), f(rows), none;
  double most = 0.0, worst = 0.0, off = 0.0, motion = 0.0;
  for (int k = 0; k < 4800 / kShorter / kB; ++k) {
    asked.begin();
    never.begin();
    for (int m = 0; m < kB; ++m) {
      forces.next(f);
      for (Blocks* b : {&asked, &never}) (*b)->free_moves(a.data()), (*b)->push(f.data());
      made.step(f.data(), none);
      for (int i = 0; i < made.board.rows(); ++i) {
        most = std::max(most, std::fabs(made.bank.flow_end(i)));
        for (Blocks* b : {&asked, &never})
          worst = std::max(worst, std::fabs((*b)->flow(i) - made.bank.flow_end(i)));
      }
    }
    if (k % 2 == 1) asked->pass();  // the next block's pass is done, and then nobody wants it
    asked->settle();
    for (int n = 0; n < made.board.modes(); ++n) {
      const double omega = std::sqrt(made.bank.stiffness(n) / made.bank.mass(n));
      motion = std::max(motion, std::fabs(made.bank.velocity(n)));
      off = std::max(off, std::fabs(asked->velocity(n) - made.bank.velocity(n)));
      off = std::max(off, omega * std::fabs(asked->position(n) - made.bank.position(n)));
    }
  }
  never->settle();
  for (int n = 0; n < made.board.modes(); ++n)
    off = std::max(off, std::fabs(never->velocity(n) - made.bank.velocity(n)));
  CAPTURE(ahead, worst / most, off / motion);
  CHECK(worst < 1e-14 * most);
  CHECK(off < 1e-14 * motion);
  // Silence again: nothing of the past is left in any table's sums.
  never->clear();
  never.begin();
  const std::vector<double> nothing(rows);
  for (int m = 0; m < kB; ++m) {
    never->free_moves(a.data()), never->push(nothing.data());
    for (int i = 0; i < made.board.rows(); ++i)
      CHECK((a[static_cast<std::size_t>(i)] == 0.0 && never->flow(i) == 0.0));
  }
  CHECK(never->energy() == 0.0);
}

// Claim: blocks are made of a board that is ready and for a look-ahead of 0, 1 or 2, in memory of the size
// that is asked for; anything else is refused and leaves nothing behind.
TEST_CASE("live blocks: what init refuses", "[live_blocks]") {
  Made made(8);
  const LiveBoard none;
  LiveBlocks x;
  CHECK_FALSE(x.ready());
  bdsm::HeapArena memory(2 * LiveBlocks::required_bytes(made.board, 1));
  CHECK(LiveBlocks::required_bytes(none, 0) == 0);
  CHECK(x.init(memory, none, 0) == Status::invalid_argument);
  for (const int ahead : {-1, 3}) {
    CHECK(LiveBlocks::required_bytes(made.board, ahead) == 0);
    CHECK(x.init(memory, made.board, ahead) == Status::invalid_argument);
  }
  CHECK(x.init(memory, made.board, 1) == Status::ok);
  CHECK((x.ready() && x.rows() == 26 && x.modes() == 84 && x.mics() == 2 && x.ahead() == 1));
  bdsm::HeapArena small(LiveBlocks::required_bytes(made.board, 1) / 2);
  CHECK(x.init(small, made.board, 1) == Status::out_of_memory);
  CHECK_FALSE(x.ready());
}
