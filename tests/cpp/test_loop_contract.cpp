// -- Tests / the loop's contract: its two laws, tried on a board that can be checked by hand ----------------
// OBJECT:    the letters of junctions/loop_contract.hpp as equations between numbers: a, r, z, d and e of
//            a block on the tests' own board (dense_board.hpp), with strings that are only made-up numbers.
// INVARIANT: d = a + Y * e with the board's answers Y measured one by one, and e = -(r + z * d + dr); a
//            closing after somebody was asked is the closing that would have been with those pulls from the
//            start; a closed loop's local answers are what d does after one newton more; and a block begins
//            where the last closing ended, however often the loop was closed.
// ENFORCED:  this file. The two sides that the piano is played with are held against the same words in
//            tests of their own.
// SEE:       junctions/loop_contract.hpp (the letters, their signs and units); dense_board.hpp.

#include <cmath>
#include <cstddef>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"

#include "dense_board.hpp"

using bdsm::kLoopBlock;
using bdsm::LoopDampers;
using bdsm::LoopRows;
using bdsm::Status;
using bdsmtest::DenseBoard;

namespace {

constexpr double kFs = 48000.0;
constexpr LoopRows kRows{4, 2};  ///< four strings, up and across
constexpr int kModes = 9;

/// The place of [row][m] in the contract's arrays.
std::size_t at(int row, int m) { return static_cast<std::size_t>(row * kLoopBlock + m); }

/// A small bank with a port for every row, its modes and shapes drawn, moving.
struct Host {
  bdsm::HeapArena arena{1 << 18};
  bdsm::ModalBank<double> bank;
  std::mt19937_64 rng;

  explicit Host(unsigned seed) : rng(seed) {
    REQUIRE(bank.init(arena, kModes, kRows.count(), kFs) == Status::ok);
    for (int n = 0; n < kModes; ++n) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(80.0 * std::pow(1.9, n), 20.0 + 60.0 * n, 2.0, kFs, c) ==
              Status::ok);
      bank.set_mode(n, c);
      for (int r = 0; r < kRows.count(); ++r) bank.set_weight(r, n, draw());
    }
    bank.prepare();
    REQUIRE(bank.set_sleep(0.0) == Status::ok);
    stir();
  }
  /// Between -1 and 1.
  double draw() { return std::uniform_real_distribution<double>(-1.0, 1.0)(rng); }
  /// Every mode at a drawn place and speed.
  void stir() {
    std::vector<double> q, v;
    for (int n = 0; n < kModes; ++n) q.push_back(1e-6 * draw()), v.push_back(1e-3 * draw());
    bank.set_states([&](int n) { return q[static_cast<std::size_t>(n)]; },
                    [&](int n) { return v[static_cast<std::size_t>(n)]; });
  }
  /// Numbers for a block, [row][32].
  std::vector<double> block(double size) {
    std::vector<double> x(kRows.numbers());
    for (double& y : x) y = size * draw();
    return x;
  }
  /// Answers as strings have them: a resistance at once, then a push that dies away and turns its sign.
  std::vector<double> answers() {
    std::vector<double> z(kRows.numbers());
    for (int r = 0; r < kRows.count(); ++r) {
      const double at_once = 40.0 + 30.0 * draw(), later = 6.0 * draw(), turn = 0.3 + 0.2 * draw();
      for (int l = 0; l < kLoopBlock; ++l)
        z[at(r, l)] = l == 0 ? at_once : later * std::cos(turn * l) / (l + 1);
    }
    return z;
  }
};

/// All units of a row of steps.
template <class Steps>
void run(DenseBoard& board, const Steps& steps) {
  for (const auto step : steps)
    for (int u = 0; u < board.units(step); ++u) board.run(step, u);
}

/// The largest difference of two blocks over the largest number of the first.
double apart(const double* x, const double* y) {
  double most = 0.0, off = 0.0;
  for (std::size_t i = 0; i < kRows.numbers(); ++i) {
    most = std::fmax(most, std::fabs(x[i]));
    off = std::fmax(off, std::fabs(x[i] - y[i]));
  }
  return off / most;
}

}  // namespace

TEST_CASE("loop contract: rows are counted direction by direction", "[loop][contract]") {
  CHECK(kRows.count() == 8);
  CHECK(kRows.row(3, 0) == 3);
  CHECK(kRows.row(0, 1) == 4);
  CHECK(kRows.numbers() == 8 * 32);
  CHECK(kRows == LoopRows{4, 2});
  CHECK_FALSE(kRows == LoopRows{4, 3});
}

TEST_CASE("loop contract: a closed block obeys the board's law and the strings'", "[loop][contract]") {
  for (unsigned seed = 1; seed <= 5; ++seed) {
    Host host(seed);
    // The board's answers Y(l), measured: one newton on one row in the first of 32 samples, from rest.
    std::vector<std::vector<double>> answer(static_cast<std::size_t>(kRows.count()));
    for (int j = 0; j < kRows.count(); ++j) {
      host.bank.clear();
      auto& y = answer[static_cast<std::size_t>(j)];
      y.resize(kRows.numbers());
      std::vector<double> force(static_cast<std::size_t>(kRows.count()), 0.0);
      force[static_cast<std::size_t>(j)] = 1.0;
      for (int l = 0; l < kLoopBlock; ++l) {
        host.bank.free_pass(nullptr);
        host.bank.apply(l == 0 ? force.data() : nullptr);
        for (int i = 0; i < kRows.count(); ++i) y[at(i, l)] = host.bank.flow_end(i) - host.bank.flow_now(i);
      }
    }
    host.stir();
    DenseBoard board(host.bank, kRows);
    const std::vector<double> z = host.answers();
    REQUIRE(board.close_loop(LoopDampers::down, z.data()) == Status::ok);
    board.use(LoopDampers::down);
    run(board, DenseBoard::kFar);
    for (int block = 0; block < 3; ++block) {
      const std::vector<double> r = host.block(5.0);
      board.set_pulls(r.data());
      run(board, DenseBoard::kClosing);
      const double *a = board.free_moves(), *d = board.moves(), *e = board.forces();
      // The forces that a takes for granted.
      const auto s = [&](int row, int m) {
        return board.steady()[row] + (m % 2 == 0 ? board.swinging()[row] : -board.swinging()[row]);
      };
      std::vector<double> by_board(kRows.numbers()), by_strings(kRows.numbers());
      for (int i = 0; i < kRows.count(); ++i)
        for (int m = 0; m < kLoopBlock; ++m) {
          double move = a[at(i, m)], pull = r[at(i, m)];
          for (int l = 0; l <= m; ++l) {
            pull += z[at(i, l)] * d[at(i, m - l)];
            for (int j = 0; j < kRows.count(); ++j)
              move += answer[static_cast<std::size_t>(j)][at(i, l)] * (e[at(j, m - l)] - s(j, m - l));
          }
          by_board[at(i, m)] = move;
          by_strings[at(i, m)] = -pull;
        }
      CHECK(apart(d, by_board.data()) < 1e-11);
      CHECK(apart(e, by_strings.data()) < 1e-12);
      run(board, DenseBoard::kFar);
    }
  }
}

TEST_CASE("loop contract: whoever is asked, the last closing knows all that is pulled", "[loop][contract]") {
  Host host(7);
  DenseBoard board(host.bank, kRows);
  const std::vector<double> up = host.answers(), down = host.answers();
  REQUIRE(board.close_loop(LoopDampers::up, up.data()) == Status::ok);
  REQUIRE(board.close_loop(LoopDampers::down, down.data()) == Status::ok);
  const std::vector<double> r = host.block(5.0), first = host.block(1.0), second = host.block(0.1);
  const int rows[] = {1, 5};  // a string in both directions
  board.use(LoopDampers::up);
  run(board, DenseBoard::kFar);
  board.set_pulls(r.data());
  run(board, DenseBoard::kBegin);
  board.ask(rows, 2);
  run(board, DenseBoard::kPeek);
  board.more_pull(rows, 2, first.data());
  run(board, DenseBoard::kAgain);
  board.more_pull(rows, 2, second.data());
  run(board, DenseBoard::kFinish);
  const std::vector<double> d(board.moves(), board.moves() + kRows.numbers());
  const std::vector<double> e(board.forces(), board.forces() + kRows.numbers());
  // The same with all of it said at the start.
  std::vector<double> all = r;
  for (int i = 0; i < 2; ++i)
    for (int m = 0; m < kLoopBlock; ++m) all[at(rows[i], m)] += first[at(i, m)] + second[at(i, m)];
  Host again(7);
  DenseBoard other(again.bank, kRows);
  REQUIRE(other.close_loop(LoopDampers::up, up.data()) == Status::ok);
  other.use(LoopDampers::up);
  run(other, DenseBoard::kFar);
  other.set_pulls(all.data());
  run(other, DenseBoard::kClosing);
  CHECK(apart(d.data(), other.moves()) < 1e-13);
  CHECK(apart(e.data(), other.forces()) < 1e-13);
  // Both have come to the same state, however often the first one was asked.
  run(board, DenseBoard::kFar);
  run(other, DenseBoard::kFar);
  CHECK(apart(board.free_moves(), other.free_moves()) < 1e-13);
  CHECK(std::fabs(board.energy() - other.energy()) < 1e-13 * board.energy());
}

TEST_CASE("loop contract: local answers are what one newton more does", "[loop][contract]") {
  Host host(11);
  DenseBoard board(host.bank, kRows);
  const std::vector<double> z = host.answers();
  REQUIRE(board.close_loop(LoopDampers::up, z.data()) == Status::ok);
  const int rows[] = {2, 6, 3};
  std::vector<double> local(3 * 3 * static_cast<std::size_t>(kLoopBlock));
  board.local(LoopDampers::up, rows, 3, local.data());
  board.use(LoopDampers::up);
  run(board, DenseBoard::kFar);
  const std::vector<double> r = host.block(5.0);
  board.set_pulls(r.data());
  run(board, DenseBoard::kClosing);
  const std::vector<double> before(board.moves(), board.moves() + kRows.numbers());
  // Row 6 pulls 2 N more in sample 4.
  std::vector<double> more(static_cast<std::size_t>(kLoopBlock), 0.0);
  more[4] = 2.0;
  board.more_pull(rows + 1, 1, more.data());
  run(board, DenseBoard::kFinish);
  double most = 0.0, off = 0.0;
  for (int i = 0; i < 3; ++i)
    for (int m = 0; m < kLoopBlock; ++m) {
      const double change = board.moves()[at(rows[i], m)] - before[at(rows[i], m)];
      const double said =
          m < 4 ? 0.0 : 2.0 * local[static_cast<std::size_t>((i * 3 + 1) * kLoopBlock + m - 4)];
      most = std::fmax(most, std::fabs(said));
      off = std::fmax(off, std::fabs(change - said));
    }
  CHECK(most > 0.0);
  CHECK(off < 1e-12 * most);
}
