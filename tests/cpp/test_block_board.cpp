// -- Tests / BlockBoard: the full soundboard in blocks, against the same board done plainly -----------------
// OBJECT:    the tests of junctions/block_board.hpp and of what it stands on: the inner loops
//            (block_board_kernels.hpp), the rows (board_rows.hpp) and the closed loop (closed_loop.hpp).
// INVARIANT: what they are held against, PlainBoard (plain_block_board.hpp), shares no code with them. It has
//            every mode written out, keeps no patterns, knows no transform, and solves strings and board
//            sample by sample.
// ENFORCED:  by construction (each case names its comparison and where its tolerance comes from).
// SEE:       small_block_board.hpp (the two boards that are boards); made_loop_table.hpp (boards of any
//            size, their numbers made up); tools/bdsmtools/blocks/play.py (the plain board in Python, which
//            is held against the engine's steps there); tests/python/test_blocks.py (that the tables are
//            right).
//
// Whether a board in blocks is the board has two halves. That the table says the same as 8,000 modes stepped
// sample by sample is shown where it is made, in Python. Here it is shown that the core does with a table
// what the table says: first with numbers alone, then for a board under given forces, then with strings.
//
// The strings are the simplest that can go wrong in every way that matters (Hangers): each row's end hangs on
// a spring and moves through a resistance, and may be pulled besides. They push back at once and later, they
// hold the board down when all is quiet, and what they store and lose can be written down in a line. So the
// energy of strings and board together has to fall in every block by what the resistances take, and by no
// less. What the board's own resistances hold is so little that a board hides it among its losses; it is
// looked for on a board that has nothing else (OnlyResistances).

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/junctions/block_board.hpp"
#include "bdsm/junctions/block_board_kernels.hpp"
#include "bdsm/junctions/board_rows.hpp"
#include "bdsm/junctions/closed_loop.hpp"

#include "made_loop_table.hpp"
#include "plain_block_board.hpp"
#include "small_block_board.hpp"

namespace {

using bdsm::BlockBoard;
using bdsm::BoardRows;
using bdsm::BoardStep;
using bdsm::ClosedLoop;
using bdsm::HeapArena;
using bdsm::KeyRows;
using bdsm::LoopCloser;
using bdsm::LoopCounts;
using bdsm::LoopSpring;
using bdsm::LoopTable;
using bdsm::RowGroup;
using bdsm::Status;
using bdsmtest::MadeLoop;
using bdsmtest::SmallBlockBoard;
using bdsmtest::WideBlockBoard;

using namespace bdsmtest::blocks;

/// Whether two lists are the same bit for bit.
bool same_bits(std::span<const double> x, std::span<const double> y) {
  return x.size() == y.size() && std::memcmp(x.data(), y.data(), x.size_bytes()) == 0;
}

// ===========================================================================================================
// The inner loops
// ===========================================================================================================

using namespace bdsm::block_board_detail;

/// How many numbers of x and y differ (zeros of either sign are one).
int differing(const Numbers& x, const Numbers& y) {
  REQUIRE(x.size() == y.size());
  int n = 0;
  for (std::size_t i = 0; i < x.size(); ++i) n += x[i] == y[i] ? 0 : 1;
  return n;
}

/// `multiply` against its sums, in every size from one row, register and column on.
void check_products(std::mt19937_64& rng) {
  int wrong = 0;
  for (const int rows : {1, 2, 3, 4, 5, 6, 7, 8, 9, 17})
    for (const int registers : {1, 2, 3, 4, 5, 6, 7, 8, 9, 13})
      for (const int depth : {1, 2, 3, 4, 6, 7, 16, 17, 32})
        for (const bool add : {false, true}) {
          const int columns = registers * kLanes, a_row = depth + 1, b_row = columns + 2, c_row = columns + 3;
          const Numbers a = random_numbers(rng, rows * a_row), b = random_numbers(rng, depth * b_row);
          Numbers c = random_numbers(rng, rows * c_row), plain = c;
          multiply(rows, columns, depth, a.data(), a_row, b.data(), b_row, c.data(), c_row, add);
          for (int i = 0; i < rows; ++i)
            for (int n = 0; n < columns; ++n) {
              double sum = add ? plain[at(i * c_row + n)] : 0.0;
              for (int k = 0; k < depth; ++k)
                sum = bdsm::fmadd(a[at(i * a_row + k)], b[at(k * b_row + n)], sum);
              plain[at(i * c_row + n)] = sum;
            }
          wrong += differing(c, plain);  // also what stands between the rows
        }
  CHECK(wrong == 0);
}

/// `multiply_turned` against its sums; and it is `multiply` with a copy of a that is turned over, to the bit.
void check_turned_products(std::mt19937_64& rng) {
  int wrong = 0, other = 0;
  for (const int rows : {1, 2, 3, 4, 5, 6, 7, 8, 9, 58, 97})
    for (const int columns : {12, 24})
      for (const int depth : {1, 2, 3, 8, 24, 176}) {
        const int a_row = whole_registers(rows) + 2, b_row = columns + 2, c_row = columns + 3;
        const Numbers a = random_numbers(rng, depth * a_row), b = random_numbers(rng, depth * b_row);
        Numbers c = random_numbers(rng, rows * c_row), plain = c, copied = c, turned(at(rows * depth));
        multiply_turned(rows, columns, depth, a.data(), a_row, b.data(), b_row, c.data(), c_row);
        for (int i = 0; i < rows; ++i)
          for (int k = 0; k < depth; ++k) turned[at(i * depth + k)] = a[at(k * a_row + i)];
        multiply(rows, columns, depth, turned.data(), depth, b.data(), b_row, copied.data(), c_row);
        for (int i = 0; i < rows; ++i)
          for (int n = 0; n < columns; ++n) {
            double sum = 0.0;
            for (int k = 0; k < depth; ++k)
              sum = bdsm::fmadd(a[at(k * a_row + i)], b[at(k * b_row + n)], sum);
            plain[at(i * c_row + n)] = sum;
          }
        wrong += differing(c, plain), other += differing(c, copied);
      }
  CHECK(wrong == 0);
  CHECK(other == 0);
}

/// The two loops of a panel of modes that have its shape, against their sums. (The way back is `multiply`.)
template <int Patterns>
void check_panel(std::mt19937_64& rng) {
  constexpr int Modes = panel_modes(Patterns), row = whole_registers(Patterns);
  const int r = 11;
  const Numbers weight = random_numbers(rng, r * Modes), in = random_numbers(rng, r * row);
  Numbers heard(at(Patterns * Modes)), plain_heard = heard;
  turned_tile<Patterns, Modes / kLanes>(r, in.data(), row, weight.data(), Modes, heard.data(), Modes);
  for (int t = 0; t < Patterns; ++t)
    for (int m = 0; m < Modes; ++m) {
      double sum = 0.0;
      for (int q = 0; q < r; ++q) sum = bdsm::fmadd(in[at(q * row + t)], weight[at(q * Modes + m)], sum);
      plain_heard[at(t * Modes + m)] = sum;
    }
  CHECK(differing(heard, plain_heard) == 0);

  const Numbers into = random_numbers(rng, 2 * Patterns * Modes);
  const Numbers out = random_numbers(rng, 2 * Patterns * Modes);
  const Numbers step = random_numbers(rng, 4 * Modes);
  Numbers state = random_numbers(rng, 2 * Modes), plain_state = state;
  Numbers said(at(Modes * row), 3.0), plain_said = said;
  modes_step<Modes, Patterns>(into.data(), out.data(), step.data(), heard.data(), state.data(), said.data());
  for (int m = 0; m < Modes; ++m) {
    const double q = plain_state[at(m)], v = plain_state[at(Modes + m)];
    for (int s = 0; s < 2; ++s) {
      double sum = 0.0;
      for (int t = 0; t < Patterns; ++t)
        sum = bdsm::fmadd(into[at((s * Patterns + t) * Modes + m)], heard[at(t * Modes + m)], sum);
      sum = bdsm::fmadd(step[at(2 * s * Modes + m)], q, sum);
      plain_state[at(s * Modes + m)] = bdsm::fmadd(step[at((2 * s + 1) * Modes + m)], v, sum);
    }
    const double now_q = plain_state[at(m)], now_v = plain_state[at(Modes + m)];
    for (int t = 0; t < Patterns; ++t) {
      const double of_q = out[at(t * Modes + m)] * now_q;
      plain_said[at(m * row + t)] = bdsm::fmadd(out[at((Patterns + t) * Modes + m)], now_v, of_q);
    }
  }
  CHECK(differing(state, plain_state) == 0);
  CHECK(differing(said, plain_said) == 0);
}

/// The products with a symmetric complex matrix.
void check_symmetric(std::mt19937_64& rng) {
  for (const int strips : {1, 2, 5, 12}) {
    const int points = kStrip * strips;
    // 1. A symmetric matrix, and in tiles.
    Numbers re(at(points * points)), im(re.size());
    for (Numbers* x : {&re, &im})
      for (int p = 0; p < points; ++p)
        for (int q = 0; q <= p; ++q)
          (*x)[at(p * points + q)] = (*x)[at(q * points + p)] = random_numbers(rng, 1)[0];
    Numbers matrix(tile_at(strips, 0));
    for (int i = 0; i < strips; ++i)
      for (int j = 0; j <= i; ++j)
        for (int c = 0; c < kStrip; ++c)
          for (int q = 0; q < kStrip; ++q) {
            const std::size_t there = at((kStrip * i + q) * points + kStrip * j + c);
            matrix[tile_at(i, j) + at(2 * kStrip * c + q)] = re[there];
            matrix[tile_at(i, j) + at(2 * kStrip * c + kStrip + q)] = im[there];
          }
    // 2. The whole product, up to the rounding of some points sums.
    const Numbers x_re = random_numbers(rng, points), x_im = random_numbers(rng, points);
    const Numbers y0_re = random_numbers(rng, points), y0_im = random_numbers(rng, points);
    Numbers y_re = y0_re, y_im = y0_im, plain_re = y0_re, plain_im = y0_im;
    symmetric_product(strips, matrix.data(), x_re.data(), x_im.data(), y_re.data(), y_im.data());
    for (int p = 0; p < points; ++p)
      for (int q = 0; q < points; ++q) {
        const double a = re[at(p * points + q)], b = im[at(p * points + q)];
        plain_re[at(p)] += a * x_re[at(q)] - b * x_im[at(q)];
        plain_im[at(p)] += a * x_im[at(q)] + b * x_re[at(q)];
      }
    const double unit = std::numeric_limits<double>::epsilon();
    CHECK(apart(y_re, plain_re) < 8 * points * unit);
    CHECK(apart(y_im, plain_im) < 8 * points * unit);
    // 3. Some strips push, and some are asked: the same as the whole product with zeros elsewhere, to the
    // bit.
    std::vector<int> in, out;
    for (int s = 0; s < strips; ++s) {
      if (s % 3 != 1) in.push_back(s);
      if (s % 2 == 0 || s == strips - 1) out.push_back(s);
    }
    Numbers some_re = x_re, some_im = x_im;
    for (int p = 0; p < points; ++p)
      if (p / kStrip % 3 == 1) some_re[at(p)] = some_im[at(p)] = 0.0;
    Numbers all_re = y0_re, all_im = y0_im, few_re = y0_re, few_im = y0_im;
    symmetric_product(strips, matrix.data(), some_re.data(), some_im.data(), all_re.data(), all_im.data());
    symmetric_product_some(matrix.data(), in.data(), static_cast<int>(in.size()), out.data(),
                           static_cast<int>(out.size()), x_re.data(), x_im.data(), few_re.data(),
                           few_im.data());
    for (int p = 0; p < points; ++p) {
      const bool asked = std::find(out.begin(), out.end(), p / kStrip) != out.end();
      CHECK(few_re[at(p)] == (asked ? all_re : y0_re)[at(p)]);
      CHECK(few_im[at(p)] == (asked ? all_im : y0_im)[at(p)]);
    }
  }
}

/// Four groups of N strings, each with answers and a give of its own. The kernel goes from sample to sample;
/// here what it found is put into the equations of the whole block, every sum over the lags written out:
///
///     P = r + z * u,      u = c - give (lags * P)
template <int N>
void check_forward(std::mt19937_64& rng) {
  std::uniform_real_distribution<double> part(-1.0, 1.0);
  LoopSpring spring;
  spring.now = 0.9, spring.first = -1.1, spring.second = 0.4, spring.turn = -1.7, spring.fade = 0.8;
  spring.resistance = 0.02;
  double lags[K] = {spring.now, spring.first - spring.resistance};
  double x1 = spring.first, x2 = spring.turn * spring.first + spring.second;
  lags[2] = x2 + spring.resistance;
  for (int l = 3; l < K; ++l) {
    const double x = spring.turn * x2 - spring.fade * x1;
    lags[l] = x + (l % 2 == 0 ? spring.resistance : -spring.resistance);
    x1 = x2, x2 = x;
  }
  Answers<N> by;
  double give[kAbreast][N][N];
  alignas(16) Lanes<N> pull, move, P, u;
  for (int g = 0; g < kAbreast; ++g) {
    for (int i = 0; i < N; ++i) {
      for (int j = 0; j <= i; ++j) give[g][i][j] = give[g][j][i] = (i == j ? 1.5 : 0.4) + 0.1 * part(rng);
      for (int l = 0; l < K; ++l) by.z[l][i][g] = l == 0 ? 0.3 + 0.1 * part(rng) : 0.1 * part(rng);
      for (int m = 0; m < K; ++m)
        P[m][i][g] = pull[m][i][g] = part(rng), u[m][i][g] = move[m][i][g] = part(rng);
    }
    // settle: the answer to a unit at j, by putting x = give e - lags(0) give z(0) x into itself.
    for (int j = 0; j < N; ++j) {
      double x[N] = {};
      for (int again = 0; again < 400; ++again) {
        double next[N];
        for (int i = 0; i < N; ++i) {
          next[i] = give[g][i][j];
          for (int k = 0; k < N; ++k) next[i] -= spring.now * give[g][i][k] * by.z[0][k][g] * x[k];
        }
        for (int i = 0; i < N; ++i) x[i] = 0.5 * (x[i] + next[i]);
      }
      for (int i = 0; i < N; ++i) by.settle[i][j][g] = x[i];
    }
  }
  solve_forward<N>(by, spring, P, u);
  double worst = 0.0;
  for (int g = 0; g < kAbreast; ++g)
    for (int i = 0; i < N; ++i)
      for (int m = 0; m < K; ++m) {
        double p = pull[m][i][g], moved = move[m][i][g];
        for (int l = 0; l <= m; ++l) {
          p += by.z[l][i][g] * u[m - l][i][g];
          for (int j = 0; j < N; ++j) moved -= give[g][i][j] * lags[l] * P[m - l][j][g];
        }
        worst = std::fmax(worst, std::fmax(std::fabs(p - P[m][i][g]), std::fabs(moved - u[m][i][g])));
      }
  CAPTURE(N, worst);
  CHECK(worst < 1e-13);
}

TEST_CASE("strings behind their own springs are solved from sample to sample", "[block_board]") {
  std::mt19937_64 rng(20261227);
  check_forward<1>(rng);
  check_forward<2>(rng);
  check_forward<3>(rng);
}

TEST_CASE("the board's kernels are the sums that they stand for", "[block_board]") {
  std::mt19937_64 rng(20261227);
  check_products(rng);
  check_turned_products(rng);
  check_panel<6>(rng);
  check_panel<8>(rng);
  check_symmetric(rng);

  // The lags inside a block, in the four chains that add_lags() says.
  const Numbers lag = random_numbers(rng, K), in = random_numbers(rng, K);
  Numbers out = random_numbers(rng, K), plain = out;
  add_lags(lag.data(), in.data(), out.data());
  for (int m = 0; m < K; ++m) {
    double chain[4] = {};
    for (int l = 0; l <= m; ++l) chain[l % 4] = bdsm::fmadd(lag[at(l)], in[at(m - l)], chain[l % 4]);
    plain[at(m)] += (chain[0] + chain[1]) + (chain[2] + chain[3]);
  }
  CHECK(differing(out, plain) == 0);
}

// ===========================================================================================================
// The board under test
// ===========================================================================================================

/// A BlockBoard with its rows, a loop and a closer, in an arena of exactly the bytes that they ask for.
struct Rig {
  const LoopTable& table;  ///< the numbers
  HeapArena arena;         ///< the memory
  BoardRows rows;          ///< ...
  LoopCloser closer;       ///< ...
  ClosedLoop loop;         ///< ...
  BlockBoard board;        ///< ...

  /// The bytes of all four.
  static std::size_t bytes(const LoopTable& t) {
    return BoardRows::required_bytes(t) + LoopCloser::required_bytes(t) + ClosedLoop::required_bytes(t) +
           BlockBoard::required_bytes(t);
  }
  /// The board at rest, its loop closed with strings that answer by z.
  Rig(const LoopTable& t, const Numbers& z) : table(t), arena(bytes(t)) {
    REQUIRE(rows.init(arena, t) == Status::ok);
    REQUIRE(closer.init(arena, t, rows) == Status::ok);
    REQUIRE(loop.init(arena, rows) == Status::ok);
    REQUIRE(board.init(arena, t, rows) == Status::ok);
    CHECK(arena.used() == bytes(t));
    REQUIRE(closer.close(loop, z.data()) == Status::ok);
    REQUIRE(board.use(loop) == Status::ok);
  }

  /// [row][sample] as a list.
  [[nodiscard]] std::span<const double> signal(const double* x) const {
    return {x, at(table.counts().rows() * K)};
  }
  /// [row] as a list.
  [[nodiscard]] std::span<const double> each(const double* x) const { return {x, at(table.counts().rows())}; }
  /// The second part of a block and its end, with these pulls.
  void close(const Numbers& r) {
    board.set_pulls(r.data());
    board.run(BlockBoard::kClosing);
    board.run(BlockBoard::kEnd);
  }
};

/// What a board's numbers may be off by, as a part of the largest, where the closed loop has no say: what 32
/// lags and some hundred additions round. The largest errors found are 6e-14, and a machine without fused
/// multiply-adds rounds once more in each of them.
constexpr double kRounding = 5e-13;
/// The same for what goes through the closed loop, two transforms and a product over all points. The largest
/// errors found are 2e-13.
constexpr double kLoopRounding = 2e-12;
/// And for the moves of a board that strings hold. They push it back nearly as hard as the blow pushes it on,
/// so its moves are small beside what either does alone, and the errors belong to that. The largest are
/// 1e-12.
constexpr double kMoveRounding = 1e-11;

// ===========================================================================================================
// The rows
// ===========================================================================================================

TEST_CASE("every row stands where the table has it", "[block_board]") {
  const bool alone = GENERATE(false, true);
  const WideBlockBoard wide(48000, alone);
  const LoopTable& t = wide.loop;
  const bdsm::LoopArrays& x = t.arrays();
  const int R = t.counts().rows(), P = t.counts().points, S = t.counts().strings;
  HeapArena arena(BoardRows::required_bytes(t));
  BoardRows rows;
  REQUIRE(rows.init(arena, t) == Status::ok);
  CHECK(arena.used() == BoardRows::required_bytes(t));

  // 1. What each row reads, and who reads each point.
  int readers = 0;
  for (int p = 0; p < P; ++p) {
    std::size_t next = 0;
    const std::span<const bdsm::PointRow> of = rows.readers(p);
    for (int r = 0; r < R; ++r)
      for (int i = 0; i < 4; ++i) {
        const std::size_t there = at(4 * r + i);
        CHECK(rows.reads(r).point[i] == x.point.byte(there));
        CHECK(rows.reads(r).weight[i] == x.point_weight.number(at(r), at(i)));
        if (x.point.byte(there) != p) continue;
        REQUIRE(next < of.size());
        CHECK(of[next].row == r);
        CHECK(of[next++].weight == x.point_weight.number(at(r), at(i)));
      }
    CHECK(next == of.size());
    readers += static_cast<int>(next);
  }
  CHECK(readers == 4 * R);

  // 2. The groups: the strings of a key in one direction, or each row by itself; and how far they reach.
  std::vector<int> seen(at(R), 0);
  int pairs = 0, reach = 0;
  for (std::size_t g = 0; g < rows.groups().size(); ++g) {
    const RowGroup& group = rows.groups()[g];
    CHECK(group.rows == (alone ? 1 : 3));
    CHECK(group.first_pair == pairs);
    pairs += group.rows * group.rows;
    int low = P, high = 0;
    for (int i = 0; i < group.rows; ++i) {
      const int r = group.row[i];
      ++seen[at(r)];
      CHECK(rows.group_of(r) == static_cast<int>(g));
      CHECK(r / S == group.row[0] / S);
      CHECK(t.note(r % S) == t.note(group.row[0] % S));
      for (int j = 0; j < group.rows; ++j)
        CHECK(group.give[i][j] == x.own_spring.number(at(r), at(t.unison(group.row[j] % S))));
      low = std::min(low, rows.reads(r).point[0]), high = std::max(high, rows.reads(r).point[3]);
    }
    reach = std::max(reach, high - low);
  }
  CHECK(seen == std::vector<int>(at(R), 1));

  // 3. The keys: string by string, and then the same in the other direction.
  int key_pairs = 0;
  REQUIRE(rows.keys().size() == 4);
  for (int k = 0; k < 4; ++k) {
    const KeyRows& key = rows.keys()[at(k)];
    CHECK(key.note == t.note(3 * k));
    REQUIRE(key.rows == 6);
    for (int i = 0; i < 6; ++i) CHECK(key.row[i] == 3 * k + i % 3 + (i / 3) * S);
    CHECK(key.first_pair == key_pairs);
    key_pairs += 36;
  }
  const bdsm::RowCounts& n = rows.counts();
  CHECK(n.rows == R);
  CHECK(n.points == P);
  CHECK(n.groups == static_cast<int>(rows.groups().size()));
  CHECK(n.pairs == pairs);
  CHECK(n.keys == 4);
  CHECK(n.key_pairs == key_pairs);
  CHECK(n.reach == reach);
}

TEST_CASE("rows without a string are in no group and in no key", "[block_board]") {
  const bool alone = GENERATE(false, true);
  const WideBlockBoard wide(48000, alone);
  const LoopTable& t = wide.loop;
  const int R = t.counts().rows(), P = t.counts().points, S = t.counts().strings;
  HeapArena arena(BoardRows::required_bytes(t));
  BoardRows rows;
  REQUIRE(rows.init(arena, t) == Status::ok);
  // The second key has lost its middle string up and down, the third all of them across, the last its first
  // one both ways.
  bool empty[BoardRows::kMostRows] = {};
  const std::vector<int> gone = {4, S + 6, S + 7, S + 8, 9, S + 9};
  for (const int r : gone) empty[r] = true;
  rows.leave_out(empty);

  // 1. Nobody finds them any more: not at a point, not in a group, not in a key. The others are all there.
  std::vector<int> read(at(R), 0), grouped(at(R), 0), played(at(R), 0);
  for (int p = 0; p < P; ++p) {
    int before = -1;
    for (const bdsm::PointRow& of : rows.readers(p)) {
      CHECK(of.row > before);
      CHECK(of.weight == t.arrays().point_weight.number(at(before = of.row), at(read[at(of.row)]++)));
    }
  }
  int pairs = 0;
  for (std::size_t g = 0; g < rows.groups().size(); ++g) {
    const RowGroup& group = rows.groups()[g];
    REQUIRE(group.rows > 0);
    CHECK(group.first_pair == pairs);
    pairs += group.rows * group.rows;
    for (int i = 0; i < group.rows; ++i) {
      const int r = group.row[i];
      ++grouped[at(r)];
      CHECK(rows.group_of(r) == static_cast<int>(g));
      CHECK((r / S == group.row[0] / S && t.note(r % S) == t.note(group.row[0] % S)));
      for (int j = 0; j < group.rows; ++j)  // what they give each other is the table's
        CHECK(group.give[i][j] == t.arrays().own_spring.number(at(r), at(t.unison(group.row[j] % S))));
    }
  }
  int key_pairs = 0;
  REQUIRE(rows.keys().size() == 4);
  for (int k = 0; k < 4; ++k) {
    const KeyRows& key = rows.keys()[at(k)];
    CHECK(key.note == t.note(3 * k));
    CHECK(key.first_pair == key_pairs);
    key_pairs += key.rows * key.rows;
    for (int i = 0; i < key.rows; ++i) {
      ++played[at(key.row[i])];
      CHECK((key.row[i] % S / 3 == k && (i == 0 || key.row[i] > key.row[i - 1])));
    }
  }
  for (int r = 0; r < R; ++r) {
    CAPTURE(r);
    const int there = empty[r] ? 0 : 1;
    CHECK((read[at(r)] == 4 * there && grouped[at(r)] == there && played[at(r)] == there));
    CHECK(rows.left_out(r) == empty[r]);
    CHECK((there == 1 || rows.group_of(r) == -1));
  }
  const bdsm::RowCounts& n = rows.counts();
  CHECK((n.rows == R && n.points == P && n.keys == 4));
  CHECK((n.groups == static_cast<int>(rows.groups().size()) && n.pairs == pairs && n.key_pairs == key_pairs));
  CHECK(n.groups == (alone ? R - static_cast<int>(gone.size()) : 7));
  // A loop that is made now has the memory for all of them, for they may come back.
  HeapArena of_loop(ClosedLoop::required_bytes(t));
  ClosedLoop loop;
  REQUIRE(loop.init(of_loop, rows) == Status::ok);
  CHECK(of_loop.used() == ClosedLoop::required_bytes(t));

  // 2. If they come back, all is as the table has it.
  HeapArena other(BoardRows::required_bytes(t));
  BoardRows as_new;
  REQUIRE(as_new.init(other, t) == Status::ok);
  std::fill(std::begin(empty), std::end(empty), false);
  rows.leave_out(empty);
  REQUIRE(rows.groups().size() == as_new.groups().size());
  for (std::size_t g = 0; g < rows.groups().size(); ++g) {
    const RowGroup &one = rows.groups()[g], &two = as_new.groups()[g];
    CHECK((one.rows == two.rows && one.first_pair == two.first_pair));
    CHECK(std::equal(std::begin(one.row), std::end(one.row), std::begin(two.row)));
    CHECK(std::equal(&one.give[0][0], &one.give[0][0] + 9, &two.give[0][0]));
  }
  for (int p = 0; p < P; ++p)
    CHECK(std::equal(rows.readers(p).begin(), rows.readers(p).end(), as_new.readers(p).begin(),
                     as_new.readers(p).end(), [](const bdsm::PointRow& x, const bdsm::PointRow& y) {
                       return x.row == y.row && x.weight == y.weight;
                     }));
  for (int k = 0; k < 4; ++k)
    CHECK(std::equal(std::begin(rows.keys()[at(k)].row), std::end(rows.keys()[at(k)].row),
                     std::begin(as_new.keys()[at(k)].row)));
  CHECK((n.pairs == as_new.counts().pairs && n.key_pairs == as_new.counts().key_pairs));
}

// ===========================================================================================================
// The board and its strings
// ===========================================================================================================

/// The free moves, speeds and places of a table's board under given forces, beside the plain board's. What
/// the modes alone say may differ by `rounding`, as a part of the largest.
void check_far_part(const LoopTable& t, double rounding = kRounding) {
  const int R = t.counts().rows();
  const double T = 1.0 / t.rate_hz();
  // Strings that do not answer at all: the forces are given.
  const Numbers z(at(R * K), 0.0);
  Rig rig(t, z);
  PlainBoard plain(t);
  // Where a row would be at the block's end if nothing pulled, and how fast. The modes alone say this; the
  // way there also makes up for what the rows were off by at the block's start.
  const auto ends = [&](const double* a, const double* speeds, const double* places) {
    Numbers x(at(2 * R));
    for (int r = 0; r < R; ++r) {
      double v = speeds[r], q = places[r];
      for (int m = 0; m < K; ++m) q += T * (v + 0.5 * a[r * K + m]), v += a[r * K + m];
      x[at(r)] = v, x[at(R + r)] = q / (K * T);
    }
    return x;
  };
  std::mt19937_64 rng(1);
  double largest_end = 0.0, end_off = 0.0, largest_move = 0.0, move_off = 0.0, largest_speed = 0.0,
         speed_off = 0.0, largest_place = 0.0, place_off = 0.0, largest_d = 0.0, d_off = 0.0, e_off = 0.0;
  for (int block = 0; block < 60; ++block) {
    rig.board.run(BlockBoard::kFar);
    const Numbers end = ends(plain.a.data(), plain.speed.data(), plain.place.data());
    largest_end = std::max(largest_end, largest(end));
    end_off =
        std::max(end_off, apart(ends(rig.board.free_moves(), rig.board.speeds(), rig.board.places()), end));
    largest_move = std::max(largest_move, largest(plain.a));
    move_off = std::max(move_off, apart(rig.signal(rig.board.free_moves()), plain.a));
    largest_speed = std::max(largest_speed, largest(plain.speed));
    speed_off = std::max(speed_off, apart(rig.each(rig.board.speeds()), plain.speed));
    largest_place = std::max(largest_place, largest(plain.place));
    place_off = std::max(place_off, apart(rig.each(rig.board.places()), plain.place));
    // Noise, forces that stay for 20 blocks, forces that swing, and then nothing.
    Numbers r = random_numbers(rng, R * K);
    for (int i = 0; i < R; ++i)
      for (int m = 0; m < K; ++m) {
        const double steady = 30.0 * (block / 20 + i % 3), swinging = m % 2 == 0 ? 5.0 : -5.0;
        r[at(i * K + m)] = block < 40 ? r[at(i * K + m)] + steady + swinging : 0.0;
      }
    rig.close(r);
    plain.block(r, z);
    largest_d = std::max(largest_d, largest(plain.d));
    d_off = std::max(d_off, apart(rig.signal(rig.board.moves()), plain.d));
    e_off = std::max(e_off, apart(rig.signal(rig.board.forces()), plain.e));
  }
  CAPTURE(t.rate_hz(), R, largest_end, end_off, largest_move, move_off, largest_speed, speed_off,
          largest_place, place_off, largest_d, d_off, e_off);
  CHECK(end_off < rounding * largest_end);
  CHECK(move_off < kLoopRounding * largest_move);
  CHECK(speed_off < kLoopRounding * largest_speed);
  CHECK(place_off < kLoopRounding * largest_place);
  CHECK(d_off < kLoopRounding * largest_d);
  CHECK(e_off < 1e-12);  // the forces are the pulls, and only the references go in and out
}

TEST_CASE("the far part is the plain board's", "[block_board]") {
  const WideBlockBoard wide(GENERATE(48000, 44100), GENERATE(false, true));
  check_far_part(wide.loop);
}

TEST_CASE("the far part is the plain board's along the strings too", "[block_board]") {
  const SmallBlockBoard along(48000, true);
  check_far_part(along.loop);
}

/// Springs of different strength and a resistance on every row, somewhat like a piano's strings.
Hangers some_strings(const LoopTable& t) {
  Hangers strings(t, 12.0, 4e5);
  for (int i = 0; i < strings.rows(); ++i) strings.stiffness[at(i)] *= 1.0 + 0.1 * (i % 7);
  return strings;
}
/// A steady pull on all rows, and a blow of a millisecond on the first key's rows across the board.
void strike(Hangers& strings, int block) {
  for (int i = 0; i < strings.rows(); ++i)
    for (int m = 0; m < K; ++m) {
      const double now = block * K + m;
      strings.pull[at(i * K + m)] =
          10.0 + (i < 3 && now < 48 ? 200.0 * std::sin(bdsmtest::kPi * now / 48) : 0.0);
    }
}

/// So many blocks of a table's board with strings on it, beside the plain board with the same strings.
void check_loop(const LoopTable& t, int blocks) {
  Hangers strings = some_strings(t);
  const Numbers z = strings.answers();
  Rig rig(t, z);
  PlainBoard plain(t);
  double largest_d = 0.0, d_off = 0.0, largest_e = 0.0, e_off = 0.0;
  for (int block = 0; block < blocks; ++block) {
    strike(strings, block);
    rig.board.run(BlockBoard::kFar);
    rig.close(strings.pulls(rig.board.speeds(), rig.board.places()));
    plain.block(strings.pulls(plain.speed.data(), plain.place.data()), z);
    largest_d = std::max(largest_d, largest(plain.d));
    d_off = std::max(d_off, apart(rig.signal(rig.board.moves()), plain.d));
    largest_e = std::max(largest_e, largest(plain.e));
    e_off = std::max(e_off, apart(rig.signal(rig.board.forces()), plain.e));
  }
  CAPTURE(t.rate_hz(), t.counts().rows(), largest_d, d_off, largest_e, e_off);
  CHECK(d_off < kMoveRounding * largest_d);
  CHECK(e_off < kLoopRounding * largest_e);
}

TEST_CASE("strings and board in blocks are the loop solved sample by sample", "[block_board]") {
  const WideBlockBoard wide(GENERATE(48000, 44100), GENERATE(false, true));
  check_loop(wide.loop, 80);
}

TEST_CASE("strings along themselves are in the loop as the others are", "[block_board]") {
  const SmallBlockBoard along(48000, true);
  check_loop(along.loop, 80);
}

/// Boards of awkward sizes, their numbers made up: panels, tiles, pieces and strips that do not come out
/// even, one direction more, keys of one string and of two, a band with a single mode, one with so many
/// patterns that its way in is cut in two, a row that skips a point.
MadeLoop::Size awkward(int which) {
  MadeLoop::Size size;
  if (which == 0) {
    size.strings = {1, 2, 3, 3, 1}, size.points = 16, size.mics = 0;
    size.bands = {{5, 8, {1, 9}}, {16, 6, {17, 40, 1}}, {1, 6, {3}}};
  } else if (which == 1) {
    size.rate_hz = 44100.0, size.strings = {3, 2, 3}, size.directions = 3, size.points = 56;
    size.bands = {{51, 6, {130, 7}}, {40, 8, {16, 15, 8}}};
  } else {
    size.strings = {2, 1}, size.points = 8, size.mics = 3;
    size.bands = {{8, 6, {16}}};
  }
  return size;
}

TEST_CASE("a board of any size does what its table says", "[block_board]") {
  const int which = GENERATE(0, 1, 2);
  const MadeLoop made(awkward(which));
  CAPTURE(which, made.loop.invalid_field() == nullptr ? "" : made.loop.invalid_field());
  REQUIRE(made.status == Status::ok);
  // Made-up patterns cancel each other more than a board's do: what they leave is rounded by as much more.
  check_far_part(made.loop, 2.0 * kRounding);
  // Such a board may well give energy, so it plays with its strings for a while only.
  check_loop(made.loop, 12);
}

TEST_CASE("the answers of a key's own rows are what the board does", "[block_board]") {
  const WideBlockBoard wide(48000, GENERATE(false, true));
  const LoopTable& t = wide.loop;
  const Numbers r(at(t.counts().rows() * K), 0.0);
  Rig rig(t, some_strings(t).answers());
  using Board = BlockBoard;
  std::mt19937_64 rng(2);
  for (const KeyRows& key : rig.rows.keys()) {
    // A look at the key's rows, a pull more on all of them, and a second look: what has changed is `local`.
    rig.board.clear();
    rig.board.run(Board::kFar);
    rig.board.set_pulls(r.data());
    rig.board.ask(key.row, key.rows);
    rig.board.run(Board::kBegin);
    rig.board.run(Board::kPeek);
    for (int i = 0; i < key.rows; ++i)  // nothing has pulled so far
      CHECK(largest(std::span(rig.board.moves() + key.row[i] * K, at(K))) == 0.0);
    const Numbers more = random_numbers(rng, key.rows * K);
    rig.board.more_pull(key.row, key.rows, more.data());
    rig.board.run(Board::kAgain);
    double all = 0.0, off = 0.0;
    for (int i = 0; i < key.rows; ++i)
      for (int m = 0; m < K; ++m) {
        double d = 0.0;
        for (int j = 0; j < key.rows; ++j)
          for (int l = 0; l <= m; ++l) d += rig.loop.local(key, i, j)[l] * more[at(j * K + m - l)];
        all = std::max(all, std::fabs(d));
        off = std::max(off, std::fabs(d - rig.board.moves()[key.row[i] * K + m]));
      }
    CAPTURE(key.note, all, off);
    CHECK(all > 1e-3);
    CHECK(off < kLoopRounding * all);
  }
}

TEST_CASE("rows that pull otherwise are found by looking again", "[block_board]") {
  const int rate = GENERATE(48000, 44100);
  const WideBlockBoard wide(rate, GENERATE(false, true));
  const LoopTable& t = wide.loop;
  const int S = t.counts().strings;
  using Board = BlockBoard;
  // The loop is closed for some strings, but the second key's six and one of the last key's move through more
  // resistance than it knows of, as if felt lay on them.
  Hangers strings = some_strings(t), truly = strings;
  const std::vector<int> rows = {3, 4, 5, S + 3, S + 4, S + 5, S + 10};
  const int n = static_cast<int>(rows.size());
  constexpr double kMore = 3.0;
  for (const int r : rows) truly.resistance[at(r)] += kMore;
  const Numbers z = strings.answers(), true_z = truly.answers();
  Rig rig(t, z);
  PlainBoard plain(t);
  double largest_d = 0.0, d_off = 0.0, largest_e = 0.0, e_off = 0.0, without = 0.0;
  int looks = 0;
  for (int block = 0; block < 60; ++block) {
    strike(strings, block), strike(truly, block);
    rig.board.run(Board::kFar);
    const Numbers r = strings.pulls(rig.board.speeds(), rig.board.places());
    rig.board.set_pulls(r.data());
    rig.board.ask(rows.data(), n);
    rig.board.run(Board::kBegin);
    rig.board.run(Board::kPeek);
    // What the felt takes beside what is known, by the mean speed in every sample, until that stays the same.
    // A look is off by what the loop rounds, so there is no use in asking for more than that.
    Numbers said(at(n * K), 0.0), more(at(n * K));
    for (int look = 0;; ++look) {
      REQUIRE(look < 40);
      double change = 0.0, all = 0.0;
      for (int i = 0; i < n; ++i) {
        double v = rig.board.speeds()[rows[at(i)]];
        for (int m = 0; m < K; ++m) {
          const double d = rig.board.moves()[rows[at(i)] * K + m], pull = kMore * (v + 0.5 * d);
          v += d;
          more[at(i * K + m)] = pull - said[at(i * K + m)];
          said[at(i * K + m)] = pull;
          change = std::max(change, std::fabs(more[at(i * K + m)])), all = std::max(all, std::fabs(pull));
        }
      }
      rig.board.more_pull(rows.data(), n, more.data());
      looks = std::max(looks, look);
      if (change < 1e-13 * all || all == 0.0) break;
      rig.board.run(Board::kAgain);
    }
    rig.board.run(Board::kFinish);
    rig.board.run(Board::kEnd);
    plain.block(truly.pulls(plain.speed.data(), plain.place.data()), true_z);
    largest_d = std::max(largest_d, largest(plain.d));
    d_off = std::max(d_off, apart(rig.signal(rig.board.moves()), plain.d));
    largest_e = std::max(largest_e, largest(plain.e));
    e_off = std::max(e_off, apart(rig.signal(rig.board.forces()), plain.e));
    without = std::max(without, largest(said));
  }
  CAPTURE(rate, looks, largest_d, d_off, largest_e, e_off, without);
  CHECK(without > 0.01);  // the felt does take something
  CHECK(d_off < kMoveRounding * largest_d);
  CHECK(e_off < kLoopRounding * largest_e);
}

// ===========================================================================================================
// Any thread, any order
// ===========================================================================================================

/// Runs lists of steps on three threads, which take the units as they come; and a list of closing steps too.
///
/// The threads meet after every step by a lock and a condition. std::barrier would say the same in a line,
/// but under the thread sanitizer on macOS 27 it left all three asleep in one run of eight.
class Crew {
 public:
  static constexpr int kThreads = 3;  ///< this one and two more

  /// Every step of the list, `units(step)` units each done by `run(step, unit)`.
  template <class List, class Units, class Run>
  void all(const List& list, Units units, Run run) {
    const auto work = [&] {
      for (const auto step : list) {
        for (int unit = next_.fetch_add(1); unit < units(step); unit = next_.fetch_add(1)) run(step, unit);
        meet();
      }
    };
    std::vector<std::thread> others;
    for (int i = 1; i < kThreads; ++i) others.emplace_back(work);
    work();
    for (std::thread& other : others) other.join();
  }

 private:
  /// Waits until all threads are through with the step. The last one sets the counter back for the next.
  void meet() {
    std::unique_lock lock(mutex_);
    const int step = steps_;
    if (++here_ == kThreads) {
      here_ = 0;
      next_.store(0);
      ++steps_;
      all_here_.notify_all();
    } else {
      all_here_.wait(lock, [&] { return steps_ != step; });
    }
  }

  std::atomic<int> next_{0};          ///< the next unit
  std::mutex mutex_;                  ///< holds the two numbers below
  std::condition_variable all_here_;  ///< told when the last thread is through with a step
  int here_ = 0;                      ///< how many are through with it
  int steps_ = 0;                     ///< steps done so far
};

/// Three ways through the units of a step: in turn, backwards, and by any of three threads.
enum class Way { in_turn, backwards, by_threads };

/// A list of steps, that way.
template <class List, class Units, class Run>
void go(Way way, Crew& crew, const List& list, Units units, Run run) {
  if (way == Way::by_threads) return crew.all(list, units, run);
  for (const auto step : list)
    for (int i = 0, n = units(step); i < n; ++i) run(step, way == Way::in_turn ? i : n - 1 - i);
}

TEST_CASE("units in any order give the same bits", "[block_board][tsan]") {
  const WideBlockBoard wide(48000);
  const LoopTable& t = wide.loop;
  using Board = BlockBoard;
  Hangers strings = some_strings(t);
  const Numbers z = strings.answers();
  const std::vector<int> rows = {4, 9, 10, 20};
  std::vector<Numbers> found;
  for (const Way way : {Way::in_turn, Way::backwards, Way::by_threads}) {
    Rig rig(t, z);
    Crew crew;
    const auto run = [&](const auto& list) {
      go(
          way, crew, list, [&](BoardStep step) { return rig.board.units(step); },
          [&](BoardStep step, int unit) { rig.board.run(step, unit); });
    };
    Numbers all;
    std::mt19937_64 rng(3);
    for (int block = 0; block < 12; ++block) {
      strike(strings, block);
      run(Board::kFar);
      const Numbers r = strings.pulls(rig.board.speeds(), rig.board.places());
      const Numbers more = random_numbers(rng, static_cast<int>(rows.size()) * K);
      rig.board.set_pulls(r.data());
      if (block % 3 == 0) {
        run(Board::kClosing);
      } else {  // with rows that pull otherwise
        rig.board.ask(rows.data(), static_cast<int>(rows.size()));
        run(Board::kBegin);
        run(Board::kPeek);
        rig.board.more_pull(rows.data(), static_cast<int>(rows.size()), more.data());
        run(Board::kAgain);
        rig.board.more_pull(rows.data(), static_cast<int>(rows.size()), more.data());
        run(Board::kFinish);
      }
      run(Board::kEnd);
      for (const double* x : {rig.board.free_moves(), rig.board.moves(), rig.board.forces()})
        all.insert(all.end(), x, x + rig.signal(x).size());
    }
    found.push_back(std::move(all));
  }
  CHECK(largest(found[0]) > 1.0);
  CHECK(same_bits(found[1], found[0]));
  CHECK(same_bits(found[2], found[0]));
}

TEST_CASE("a loop's bits do not depend on who made it", "[block_board][tsan]") {
  const WideBlockBoard wide(48000, GENERATE(false, true));
  const LoopTable& t = wide.loop;
  const Numbers z = some_strings(t).answers();
  HeapArena arena(BoardRows::required_bytes(t) + LoopCloser::required_bytes(t) +
                  4 * ClosedLoop::required_bytes(t));
  BoardRows rows;
  LoopCloser closer;
  ClosedLoop loops[4];
  REQUIRE(rows.init(arena, t) == Status::ok);
  REQUIRE(closer.init(arena, t, rows) == Status::ok);
  for (ClosedLoop& loop : loops) REQUIRE(loop.init(arena, rows) == Status::ok);
  std::vector<int> steps(at(LoopCloser::steps()));
  for (int i = 0; i < LoopCloser::steps(); ++i) steps[at(i)] = i;
  REQUIRE(closer.close(loops[0], z.data()) == Status::ok);
  for (const Way way : {Way::in_turn, Way::backwards, Way::by_threads}) {
    ClosedLoop& loop = loops[1 + static_cast<int>(way)];
    Crew crew;
    REQUIRE(closer.begin(loop, z.data()) == Status::ok);
    CHECK_FALSE(loop.ready());
    go(
        way, crew, steps, [&](int step) { return closer.units(step); },
        [&](int step, int unit) { closer.run(step, unit); });
    REQUIRE(closer.finish() == Status::ok);
    REQUIRE(loop.ready());
    // Every number that a board reads.
    const std::size_t matrix = tile_at(t.counts().points / kStrip, 0);
    for (int bin = 0; bin < ClosedLoop::kBins; ++bin)
      CHECK(same_bits({loop.bin(bin), matrix}, {loops[0].bin(bin), matrix}));
    const auto same = [](const double* x, const double* y) { return same_bits({x, at(K)}, {y, at(K)}); };
    for (int r = 0; r < rows.counts().rows; ++r) CHECK(same(loop.answer(r), loops[0].answer(r)));
    for (const RowGroup& group : rows.groups())
      for (int i = 0; i < group.rows; ++i)
        for (int j = 0; j < group.rows; ++j) CHECK(loop.settle(group, i, j) == loops[0].settle(group, i, j));
    for (const KeyRows& key : rows.keys())
      for (int i = 0; i < key.rows; ++i)
        for (int j = 0; j < key.rows; ++j) CHECK(same(loop.local(key, i, j), loops[0].local(key, i, j)));
  }
}

// ===========================================================================================================
// Energy, and rest
// ===========================================================================================================

/// 20 blocks of noise on a table's board with these strings on it, and then nothing any more: what both have
/// falls from block to block.
void check_energy(const LoopTable& t, Hangers strings) {
  const int R = t.counts().rows();
  const Numbers z = strings.answers();
  Rig rig(t, z);
  std::mt19937_64 rng(4);
  double before = 0.0, first = 0.0, worst = 0.0;
  for (int block = 0; block < 400; ++block) {
    rig.board.run(BlockBoard::kFar);
    const double now = rig.board.energy() + strings.energy(rig.board.places());
    if (block == 20) first = now;
    // After 20 blocks of noise nothing pulls any more. What strings and board have falls by what the strings'
    // resistances take, or by more: the board has its own.
    if (block > 20) worst = std::max(worst, now - before);
    before = now;
    if (block < 20) strings.pull = random_numbers(rng, R * K);
    if (block == 20) strings.pull.assign(at(R * K), 0.0);
    rig.close(strings.pulls(rig.board.speeds(), rig.board.places()));
    before -= strings.lost(rig.board.speeds(), rig.board.moves());
  }
  CAPTURE(t.rate_hz(), R, first, before, worst);
  CHECK(first > 0.0);
  CHECK(before < 0.9 * first);
  // Not even rounding adds to it: what the modes and the points lose besides is more.
  CHECK(worst <= 0.0);
}

TEST_CASE("no energy comes out of strings and board", "[block_board]") {
  const WideBlockBoard wide(GENERATE(48000, 44100), GENERATE(false, true));
  // Hardly any resistance in the strings, so that little covers what might come out.
  Hangers strings = some_strings(wide.loop);
  strings.resistance.assign(at(strings.rows()), GENERATE(0.0, 0.5));
  check_energy(wide.loop, strings);
}

// Along themselves strings hold as hard as their steel is stiff, the shortest by some 4e6 N/m. There the loop
// rounds the most, and the points have a resistance of their own for it (design.py, "Along the strings").
TEST_CASE("no energy comes out along the strings", "[block_board]") {
  const SmallBlockBoard along(48000, true);
  const int S = along.loop.counts().strings;
  Hangers strings = some_strings(along.loop);
  strings.resistance.assign(at(strings.rows()), 0.0);
  for (int s = 0; s < S; ++s) strings.stiffness[at(2 * S + s)] *= 10.0;
  check_energy(along.loop, strings);
}

/// The small board with nothing left of it but resistances at its points: its modes and springs are there,
/// and neither hear nor say anything. So nothing else covers what the resistances do.
struct OnlyResistances {
  SmallBlockBoard small;  ///< the board whose numbers are written over
  LoopTable loop;         ///< and what they are for now

  /// The table for this rate, 48000 or 44100 [Hz].
  explicit OnlyResistances(int rate_hz) : small(rate_hz) {
    const std::size_t P = at(small.loop.counts().points);
    const auto none = [](std::size_t, std::size_t) { return 0.0; };
    for (int b = 0; b < small.loop.counts().bands; ++b)
      put("band" + std::to_string(b) + ".mode_weight", none);
    put("spring.points", none);
    put("row.own_spring", none);
    // 1 N moves a point at 1 cm/s, the next one at a fifth of that, and so on.
    const auto resistance = [](std::size_t p, std::size_t q) {
      return 0.01 * std::pow(0.2, std::fabs(static_cast<double>(p) - static_cast<double>(q)));
    };
    put("point.resistance", resistance);
    // The mean speed of a sample is R times the force: the speeds at its two ends change by 2, -4, 4, -4 ..
    // times R after a force of 1 (tools/bdsmtools/blocks/courses.py, RESISTOR_LAGS).
    put("point.lags", [&](std::size_t i, std::size_t q) {
      const std::size_t lag = i / P;
      return (lag == 0 ? 2.0 : lag % 2 == 1 ? -4.0 : 4.0) * resistance(i % P, q);
    });
    put("point.rest", [&](std::size_t p, std::size_t q) { return K * resistance(p, q) / rate_hz; });
    put("point.swing", [&](std::size_t p, std::size_t q) { return -2 * K * resistance(p, q); });
    REQUIRE(loop.open(small.table) == Status::ok);
  }

 private:
  /// Writes number(row, column) in the place of an array's numbers, in the file's own bytes.
  template <class Number>
  void put(const std::string& name, Number number) {
    const bdsm::TableArray a = small.table.find(name.c_str());
    INFO(name);
    REQUIRE(a.rows > 0);
    std::byte* const to = small.file.data() + (a.first - small.file.data());
    for (std::size_t i = 0; i < a.rows; ++i)
      for (std::size_t j = 0; j < a.cols; ++j) {
        const double x = number(i, j);
        std::memcpy(to + (i * a.cols + j) * sizeof x, &x, sizeof x);
      }
  }
};

TEST_CASE("the board has what the forces gave, or less", "[block_board]") {
  const int rate = GENERATE(48000, 44100);
  const OnlyResistances only(rate);
  const LoopTable& t = only.loop;
  const int R = t.counts().rows();
  const double T = 1.0 / rate;
  // Nothing answers: the forces are given, and their work is all that the board can get.
  Rig rig(t, Numbers(at(R * K), 0.0));
  std::mt19937_64 rng(5);
  const int kind = GENERATE(0, 1, 2);  // forces that stay, that swing from sample to sample, or that do both
  double before = 0.0, most = 0.0, rise = 0.0, given = 0.0, held = 0.0;
  for (int block = 0; block < 320; ++block) {
    rig.board.run(BlockBoard::kFar);
    const double now = rig.board.energy();
    // What it has, less what it had and got.
    rise = std::max(rise, now - before);
    most = std::max(most, now);
    if (block == 120) held = now / given;
    // The forces come in 100 blocks, stay for 50, and go in 150, so slowly that most of their work comes
    // back. After that nothing pulls.
    const double part = std::clamp(std::min(block / 100.0, (300 - block) / 150.0), 0.0, 1.0);
    Numbers r(at(R * K));
    for (int i = 0; i < R; ++i)
      for (int m = 0; m < K; ++m) {
        const double steady = 5.0 + i % 3, swinging = m % 2 == 0 ? 4.0 - i % 2 : i % 2 - 4.0;
        r[at(i * K + m)] = part * ((kind != 1 ? steady : 0.0) + (kind != 0 ? swinging : 0.0));
      }
    rig.close(r);
    // The work: each force times the mean speed of its row's end in that sample.
    double work = 0.0;
    for (int i = 0; i < R; ++i) {
      double speed = rig.board.speeds()[i];
      for (int m = 0; m < K; ++m) {
        const double d = rig.board.moves()[i * K + m];
        work += T * rig.board.forces()[i * K + m] * (speed + 0.5 * d);
        speed += d;
      }
    }
    before = now + work, given += work;
  }
  CAPTURE(rate, kind, most, held, rise, given);
  // It never has more than it had and got, but for what the closed loop rounds. (On a real board the modes'
  // resistances cover that: tools/bdsmtools/blocks/closing.py.)
  CHECK(rise < 1e-13 * most);
  // Forces that come in 100 equal steps lose one part in 101 on the way.
  CHECK(std::fabs(held * 101.0 / 100.0 - 1.0) < 1e-8);
  // They go in 150 steps, and all that is lost in the end is what the two ways took.
  CHECK(given < 0.02 * most);
  CHECK(before < 1e-12 * most);
}

TEST_CASE("what rests stays at rest", "[block_board]") {
  const int rate = GENERATE(48000, 44100);
  const WideBlockBoard wide(rate, rate == 44100);
  const LoopTable& t = wide.loop;
  const int R = t.counts().rows(), S = t.counts().strings;
  const bdsm::LoopArrays& x = t.arrays();
  // Strings that hold the board down with a steady force, each with its own.
  Hangers strings(t, 60.0, 4e5);
  Numbers force(at(R));
  for (int r = 0; r < R; ++r) {
    force[at(r)] = 20.0 + 3.0 * (r % 5);
    for (int m = 0; m < K; ++m) strings.pull[at(r * K + m)] = force[at(r)];
  }
  Rig rig(t, strings.answers());
  // It rings for some seconds; then only the last digits move.
  for (int block = 0; block < 12000; ++block) {
    rig.board.run(BlockBoard::kFar);
    rig.close(strings.pulls(rig.board.speeds(), rig.board.places()));
  }
  rig.board.run(BlockBoard::kFar);
  // Where the board has to be: with its give C, the places q = -C (K q + force), or (1 + C K) q = -C force.
  Numbers give(at(R * R)), left(at(R * R)), right(at(R));
  for (int r = 0; r < R; ++r)
    for (int s = 0; s < R; ++s) {
      double& c = give[at(r * R + s)];
      for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
          c += x.point_weight.number(at(r), at(i)) * x.point_weight.number(at(s), at(j)) *
               x.rest.number(x.point.byte(at(4 * r + i)), x.point.byte(at(4 * s + j)));
      if (r / S == s / S && t.note(r % S) == t.note(s % S))
        c += x.own_spring.number(at(r), at(t.unison(s % S))) * x.spring_rest_m;
      left[at(r * R + s)] = c * strings.stiffness[at(s)] + (r == s ? 1.0 : 0.0);
      right[at(r)] -= c * force[at(s)];
    }
  const Numbers solved = inverse(R, left);
  Numbers place(at(R), 0.0);
  for (int r = 0; r < R; ++r)
    for (int s = 0; s < R; ++s) place[at(r)] += solved[at(r * R + s)] * right[at(s)];
  CAPTURE(rate, largest(place), apart(rig.each(rig.board.places()), place),
          largest(rig.signal(rig.board.moves())), largest(rig.each(rig.board.speeds())));
  CHECK(largest(place) > 1e-6);
  CHECK(apart(rig.each(rig.board.places()), place) < 1e-10 * largest(place));
  // Under forces that stay it has half of force times place, whatever it is that gives way: modes, springs,
  // or the resistances.
  double kept = 0.0;
  for (int r = 0; r < R; ++r) kept += 0.5 * rig.board.forces()[r * K] * rig.board.places()[r];
  CHECK(std::fabs(rig.board.energy() / kept - 1.0) < 1e-9);
  CHECK(largest(rig.signal(rig.board.moves())) < 2e-15);
  CHECK(largest(rig.each(rig.board.speeds())) < 2e-15);
}

// ===========================================================================================================
// Before the first block, and after the last
// ===========================================================================================================

TEST_CASE("a cleared board is a new one", "[block_board]") {
  const WideBlockBoard wide(48000);
  const LoopTable& t = wide.loop;
  Hangers strings = some_strings(t);
  const Numbers z = strings.answers();
  Rig fresh(t, z), used(t, z);
  const auto blocks = [&](Rig& rig, int n) {
    Numbers all;
    for (int block = 0; block < n; ++block) {
      strike(strings, block);
      rig.board.run(BlockBoard::kFar);
      rig.close(strings.pulls(rig.board.speeds(), rig.board.places()));
      for (const double* x : {rig.board.free_moves(), rig.board.moves(), rig.board.forces()})
        all.insert(all.end(), x, x + rig.signal(x).size());
    }
    return all;
  };
  CHECK(largest(blocks(used, 7)) > 1.0);
  used.board.clear();
  CHECK(used.board.loop() == &used.loop);
  CHECK(used.board.energy() == 0.0);
  const Numbers again = blocks(used, 7), first = blocks(fresh, 7);
  CHECK(same_bits(again, first));
  // Between the far part and the closing too: the free moves are gone with the states.
  used.board.run(BlockBoard::kFar);
  used.board.clear();
  CHECK(largest(used.signal(used.board.free_moves())) == 0.0);
}

TEST_CASE("a board that cannot be is refused, and its bytes are counted exactly", "[block_board]") {
  const SmallBlockBoard small(48000), other(44100);
  const WideBlockBoard wide(48000);
  const LoopTable &t = small.loop, none;
  const Numbers z = some_strings(t).answers();
  using Board = BlockBoard;
  HeapArena arena(BoardRows::required_bytes(t) + 2 * LoopCloser::required_bytes(t) +
                  2 * ClosedLoop::required_bytes(t) + 2 * Board::required_bytes(t));
  HeapArena wide_arena(BoardRows::required_bytes(wide.loop) + LoopCloser::required_bytes(wide.loop) +
                       ClosedLoop::required_bytes(wide.loop));

  // 1. Tables that are not open, and rows that are not there or another board's.
  BoardRows rows, wide_rows, no_rows;
  LoopCloser closer, wide_closer;
  ClosedLoop loop, wide_loop;
  Board board;
  CHECK(rows.init(arena, none) == Status::invalid_argument);
  CHECK_FALSE(rows.ready());
  REQUIRE(rows.init(arena, t) == Status::ok);
  REQUIRE(wide_rows.init(wide_arena, wide.loop) == Status::ok);
  CHECK(closer.init(arena, t, no_rows) == Status::invalid_argument);
  CHECK(closer.init(arena, none, rows) == Status::invalid_argument);
  CHECK(closer.init(arena, t, wide_rows) == Status::invalid_argument);
  CHECK_FALSE(closer.ready());
  CHECK(loop.init(arena, no_rows) == Status::invalid_argument);
  CHECK(board.init(arena, t, no_rows) == Status::invalid_argument);
  CHECK(board.init(arena, none, rows) == Status::invalid_argument);
  CHECK(board.init(arena, t, wide_rows) == Status::invalid_argument);
  CHECK_FALSE(board.ready());

  // 2. Every part takes the bytes that it asks for, and with one register less there is none of it.
  const auto takes = [](std::size_t bytes, auto init, auto ready) {
    HeapArena enough(bytes), less(bytes - 16);
    CHECK(init(less) == Status::out_of_memory);
    CHECK_FALSE(ready());
    CHECK(init(enough) == Status::ok);
    CHECK(enough.used() == bytes);
  };
  {
    BoardRows x;
    takes(
        BoardRows::required_bytes(t), [&](HeapArena& a) { return x.init(a, t); }, [&] { return x.ready(); });
    LoopCloser y;
    takes(
        LoopCloser::required_bytes(t), [&](HeapArena& a) { return y.init(a, t, rows); },
        [&] { return y.ready(); });
    ClosedLoop c;
    takes(
        ClosedLoop::required_bytes(t), [&](HeapArena& a) { return c.init(a, rows); },
        [&] { return c.points() > 0; });
    Board b;
    takes(
        Board::required_bytes(t), [&](HeapArena& a) { return b.init(a, t, rows); },
        [&] { return b.ready(); });
  }

  // 3. Loops that are not made yet, for another board, or for strings that there are not.
  REQUIRE(closer.init(arena, t, rows) == Status::ok);
  REQUIRE(loop.init(arena, rows) == Status::ok);
  REQUIRE(board.init(arena, t, rows) == Status::ok);
  CHECK(board.use(loop) == Status::invalid_argument);
  CHECK(board.loop() == nullptr);
  CHECK(board.units(BoardStep::solve) == 0);
  REQUIRE(wide_closer.init(wide_arena, wide.loop, wide_rows) == Status::ok);
  REQUIRE(wide_loop.init(wide_arena, wide_rows) == Status::ok);
  REQUIRE(wide_closer.close(wide_loop, some_strings(wide.loop).answers().data()) == Status::ok);
  CHECK(board.use(wide_loop) == Status::invalid_argument);
  CHECK(closer.close(wide_loop, z.data()) == Status::invalid_argument);
  for (const double wrong :
       {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
    Numbers bad = z;
    bad[at(5 * K + 3)] = wrong;
    CHECK(closer.close(loop, bad.data()) == Status::invalid_argument);
    CHECK_FALSE(loop.ready());
  }
  const Numbers too_much(z.size(), 1e300);
  CHECK(closer.close(loop, too_much.data()) == Status::unstable);
  CHECK_FALSE(loop.ready());
  REQUIRE(closer.close(loop, z.data()) == Status::ok);
  CHECK(board.use(loop) == Status::ok);
  CHECK(board.loop() == &loop);
  // One that is refused leaves the one before.
  CHECK(board.use(wide_loop) == Status::invalid_argument);
  CHECK(board.loop() == &loop);
}

}  // namespace
