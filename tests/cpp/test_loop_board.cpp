// -- Tests / LoopBoard: the full soundboard in blocks, under the names that its strings know it by ----------
// OBJECT:    the tests of junctions/loop_board.hpp: that the board of block_board.hpp does what
//            junctions/loop_contract.hpp asks of a board.
// INVARIANT: the laws that are tried here are the contract's own, and those that test_loop_contract.cpp tries
//            on a board of the tests'. That the numbers are the table's is test_block_board.cpp's; that the
//            table's are the engine's is tried here once from end to end.
// ENFORCED:  by construction (each case names its comparison and where its tolerance comes from).
// SEE:       junctions/loop_contract.hpp (the words, and the order of a block); plain_block_board.hpp (the
//            plain board, and the strings); dense_board.hpp (the engine's modes under the same contract);
//            small_block_board.hpp, made_loop_table.hpp (the boards that are played).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/junctions/loop_board.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/rt/arena.hpp"

#include "dense_board.hpp"
#include "made_loop_table.hpp"
#include "plain_block_board.hpp"
#include "small_block_board.hpp"

namespace {

using bdsm::HeapArena;
using bdsm::LoopBoard;
using bdsm::LoopDampers;
using bdsm::LoopRows;
using bdsm::LoopTable;
using bdsm::Status;
using bdsmtest::DenseBoard;
using bdsmtest::SmallBlockBoard;
using bdsmtest::WideBlockBoard;

using namespace bdsmtest::blocks;

/// What two ways to the same numbers may differ by, as a part of the largest: what some hundred additions
/// round. The closed loop is the same both times.
constexpr double kRounding = 5e-13;
/// What a board may differ by from one that is solved sample by sample (test_block_board.cpp has the same
/// bounds): the forces, and the moves of a board that strings hold.
constexpr double kLoopRounding = 2e-12;
constexpr double kMoveRounding = 1e-11;

/// A board in an arena of exactly the bytes that it asks for.
struct Rig {
  HeapArena arena;  ///< the memory
  LoopBoard board;  ///< the board

  explicit Rig(const LoopTable& t) : arena(LoopBoard::required_bytes(t)) {
    REQUIRE(board.init(arena, t) == Status::ok);
    CHECK(arena.used() == LoopBoard::required_bytes(t));
  }
  /// All units of a row of steps.
  template <class Steps>
  void run(const Steps& steps) {
    for (const auto step : steps)
      for (int u = 0; u < board.units(step); ++u) board.run(step, u);
  }
  /// A signal of all rows as a list.
  [[nodiscard]] Numbers copy(const double* x) const { return {x, x + board.rows().numbers()}; }
};

/// Strings with a resistance and a spring on every row; and the same with felt on them.
Hangers free_strings(const LoopTable& t) { return {t, 12.0, 4e5}; }
Hangers damped_strings(const LoopTable& t) { return {t, 15.0, 6e5}; }

TEST_CASE("loop board: whoever is asked, the last closing knows all that is pulled", "[loop_board]") {
  const WideBlockBoard wide(48000);
  const LoopTable& t = wide.loop;
  using Board = LoopBoard;
  const LoopRows all_rows{t.counts().strings, t.counts().directions};
  const Numbers z = free_strings(t).answers();
  // The second key's middle string and the last key's first, both ways.
  const std::vector<int> rows = {4, all_rows.row(4, 1), 9, all_rows.row(9, 1)};
  const int n = static_cast<int>(rows.size());
  Rig asked(t), told(t);
  for (Rig* rig : {&asked, &told}) {
    CHECK(rig->board.rows() == all_rows);
    REQUIRE(rig->board.close_loop(LoopDampers::up, z.data()) == Status::ok);
    REQUIRE(rig->board.use(LoopDampers::up) == Status::ok);
    rig->run(Board::kFar);
  }
  std::mt19937_64 rng(3);
  for (int block = 0; block < 5; ++block) {
    CAPTURE(block);
    Numbers r = random_numbers(rng, all_rows.count() * K);
    for (double& x : r) x *= 5.0;
    const Numbers first = random_numbers(rng, n * K);
    Numbers second = random_numbers(rng, n * K);
    for (double& x : second) x *= 0.1;
    // Asked in two steps, the rows named after the first list, as the contract has it.
    asked.board.set_pulls(r.data());
    asked.run(Board::kBegin);
    asked.board.ask(rows.data(), n);
    asked.run(Board::kPeek);
    asked.board.more_pull(rows.data(), n, first.data());
    asked.run(Board::kAgain);
    asked.board.more_pull(rows.data(), n, second.data());
    asked.run(Board::kFinish);
    // The same with all of it said at the start.
    Numbers sum = r;
    for (int i = 0; i < n; ++i)
      for (int m = 0; m < K; ++m)
        sum[at(rows[at(i)] * K + m)] += first[at(i * K + m)] + second[at(i * K + m)];
    told.board.set_pulls(sum.data());
    told.run(Board::kClosing);
    const Numbers d = asked.copy(asked.board.moves()), e = asked.copy(asked.board.forces());
    CHECK(apart(d, told.copy(told.board.moves())) < kRounding * largest(d));
    CHECK(apart(e, told.copy(told.board.forces())) < kRounding * largest(e));
    // The strings' law, with the moves that they are given: to the last digits, whatever the loop rounds.
    Numbers law(e.size());
    for (int i = 0; i < all_rows.count(); ++i)
      for (int m = 0; m < K; ++m) {
        double pull = sum[at(i * K + m)];
        for (int l = 0; l <= m; ++l) pull += z[at(i * K + l)] * d[at(i * K + m - l)];
        law[at(i * K + m)] = -pull;
      }
    CHECK(apart(e, law) < 1e-13 * largest(e));
    asked.run(Board::kFar), told.run(Board::kFar);
    const Numbers a = asked.copy(asked.board.free_moves());
    CHECK(apart(a, told.copy(told.board.free_moves())) < kRounding * largest(a));
  }
  CHECK(std::fabs(asked.board.energy() - told.board.energy()) < kRounding * told.board.energy());
}

TEST_CASE("loop board: a pull more after a whole closing does what the local answers say", "[loop_board]") {
  const WideBlockBoard wide(44100);
  const LoopTable& t = wide.loop;
  using Board = LoopBoard;
  const int S = t.counts().strings;
  Rig rig(t);
  REQUIRE(rig.board.close_loop(LoopDampers::down, damped_strings(t).answers().data()) == Status::ok);
  REQUIRE(rig.board.use(LoopDampers::down) == Status::ok);
  rig.run(Board::kFar);
  std::mt19937_64 rng(4);
  const Numbers r = random_numbers(rng, 2 * S * K);
  rig.board.set_pulls(r.data());
  rig.run(Board::kClosing);
  const Numbers before = rig.copy(rig.board.moves());
  // Of the third key two strings, one of them both ways, in no order; row S + 7 pulls 2 N more in sample 4.
  const int rows[] = {S + 7, 8, 7};
  Numbers local(at(3 * 3 * K));
  REQUIRE(rig.board.local(LoopDampers::down, rows, 3, local.data()) == Status::ok);
  Numbers more(at(K), 0.0);
  more[4] = 2.0;
  rig.board.more_pull(rows, 1, more.data());
  rig.run(Board::kFinish);
  double most = 0.0, off = 0.0;
  for (int i = 0; i < 3; ++i)
    for (int m = 0; m < K; ++m) {
      const double change = rig.board.moves()[rows[i] * K + m] - before[at(rows[i] * K + m)];
      const double said = m < 4 ? 0.0 : 2.0 * local[at(i * 3 * K + m - 4)];
      most = std::max(most, std::fabs(said)), off = std::max(off, std::fabs(change - said));
    }
  CAPTURE(most, off);
  CHECK(most > 1e-3);
  CHECK(off < kLoopRounding * most);
}

// Strings that are so loud that they are stretched need their moves before the loop is closed (loud_key.hpp).
// They have them from what the board says when a block begins: a, the references that are in it, and L.
TEST_CASE("loop board: a key that sounds alone knows its moves before the loop is closed", "[loop_board]") {
  const WideBlockBoard wide(48000);
  const LoopTable& t = wide.loop;
  using Board = LoopBoard;
  const int S = t.counts().strings;
  const std::vector<int> rows = {7, 8, S + 7, S + 8};  // two strings of the third key; nobody else is there
  const int n = static_cast<int>(rows.size());
  Numbers z = free_strings(t).answers();
  for (int row = 0; row < 2 * S; ++row)
    if (std::find(rows.begin(), rows.end(), row) == rows.end()) std::fill_n(z.begin() + row * K, K, 0.0);
  Rig rig(t);
  REQUIRE(rig.board.close_loop(LoopDampers::up, z.data()) == Status::ok);
  REQUIRE(rig.board.use(LoopDampers::up) == Status::ok);
  Numbers local(at(n * n * K));
  REQUIRE(rig.board.local(LoopDampers::up, rows.data(), n, local.data()) == Status::ok);
  rig.run(Board::kFar);
  std::mt19937_64 rng(6);
  double most = 0.0, off = 0.0, granted = 0.0;
  for (int block = 0; block < 6; ++block) {
    // They pull steadily, and otherwise as they like.
    const Numbers wild = random_numbers(rng, n * K);
    Numbers r(at(2 * S * K), 0.0), push(at(n * K)), move(at(n * K));
    for (int j = 0; j < n; ++j) {
      const int row = rows[at(j)];
      const double *const a = rig.board.free_moves() + row * K, *const answer = z.data() + row * K;
      const double steady = rig.board.steady()[row], swinging = rig.board.swinging()[row];
      granted = std::max(granted, std::fabs(steady));
      for (int m = 0; m < K; ++m) {
        r[at(row * K + m)] = 3.0 + j + wild[at(j * K + m)];
        double sum = r[at(row * K + m)] + steady + (m % 2 == 0 ? swinging : -swinging);
        for (int l = 0; l <= m; ++l) sum += answer[l] * a[m - l];
        push[at(j * K + m)] = sum;
      }
    }
    for (int i = 0; i < n; ++i)
      for (int m = 0; m < K; ++m) {
        double sum = rig.board.free_moves()[rows[at(i)] * K + m];
        for (int j = 0; j < n; ++j)
          for (int l = 0; l <= m; ++l) sum += local[at((i * n + j) * K + l)] * push[at(j * K + m - l)];
        move[at(i * K + m)] = sum;
      }
    rig.board.set_pulls(r.data());
    rig.run(Board::kClosing);
    for (int i = 0; i < n; ++i)
      for (int m = 0; m < K; ++m) {
        const double d = rig.board.moves()[rows[at(i)] * K + m];
        most = std::max(most, std::fabs(d)), off = std::max(off, std::fabs(d - move[at(i * K + m)]));
      }
    rig.run(Board::kFar);
  }
  CAPTURE(most, off, granted);
  CHECK(granted > 1.0);
  CHECK(off < kMoveRounding * most);
}

TEST_CASE("loop board: the loop may change from one block to the next", "[loop_board]") {
  const WideBlockBoard wide(48000);
  const LoopTable& t = wide.loop;
  using Board = LoopBoard;
  Hangers strings[] = {free_strings(t), damped_strings(t)};
  const Numbers z[] = {strings[0].answers(), strings[1].answers()};
  constexpr LoopDampers kWhich[] = {LoopDampers::up, LoopDampers::down};
  Rig rig(t);
  PlainBoard plain(t);
  for (std::size_t i = 0; i < 2; ++i) REQUIRE(rig.board.close_loop(kWhich[i], z[i].data()) == Status::ok);
  rig.run(Board::kFar);
  double largest_d = 0.0, d_off = 0.0, largest_e = 0.0, e_off = 0.0;
  for (int block = 0; block < 60; ++block) {
    const std::size_t which = block / 7 % 2;  // felts fall and rise
    Hangers& now = strings[which];
    for (std::size_t i = 0; i < now.pull.size(); ++i) now.pull[i] = block < 3 ? 40.0 : 10.0;
    REQUIRE(rig.board.use(kWhich[which]) == Status::ok);
    const Numbers r = now.pulls(rig.board.board().speeds(), rig.board.board().places());
    rig.board.set_pulls(r.data());
    rig.run(Board::kClosing);
    plain.block(now.pulls(plain.speed.data(), plain.place.data()), z[which]);
    largest_d = std::max(largest_d, largest(plain.d)), largest_e = std::max(largest_e, largest(plain.e));
    d_off = std::max(d_off, apart(rig.copy(rig.board.moves()), plain.d));
    e_off = std::max(e_off, apart(rig.copy(rig.board.forces()), plain.e));
    rig.run(Board::kFar);
  }
  CAPTURE(largest_d, d_off, largest_e, e_off);
  CHECK(d_off < kMoveRounding * largest_d);
  CHECK(e_off < kLoopRounding * largest_e);
  // At rest again, a board answers nothing with nothing.
  rig.board.clear();
  rig.run(Board::kFar);
  CHECK(largest(rig.copy(rig.board.free_moves())) == 0.0);
  CHECK(rig.board.energy() == 0.0);
}

/// The engine's full board from the whole table of the four keys: its modes step sample by sample, and every
/// sample is solved for all rows at once, as the piano's clusters would do it.
struct EngineBoard {
  std::vector<std::byte> file = bdsmtest::data_file("small_board.bdsmt");  ///< the table
  bdsm::ModeTable table;                                                   ///< its arrays
  std::unique_ptr<HeapArena> plan, memory;                                 ///< what the next two stand in
  bdsm::FullBoard board;               ///< the modes that the engine steps
  bdsm::TwoAxisBridge<double> bridge;  ///< and the bank that has them
  std::unique_ptr<DenseBoard> rows;    ///< the same under the contract

  explicit EngineBoard(double rate_hz) {
    REQUIRE(table.open(file) == Status::ok);
    plan = std::make_unique<HeapArena>(bdsm::FullBoard::required_bytes(table, rate_hz));
    REQUIRE(board.init(*plan, table, rate_hz) == Status::ok);
    const bdsm::BoardDescription d = board.description();
    memory = std::make_unique<HeapArena>(bdsm::TwoAxisBridge<double>::required_bytes(d));
    REQUIRE(bridge.init(*memory, d, rate_hz) == Status::ok);
    REQUIRE(bridge.board().set_sleep(0.0) == Status::ok);
    rows = std::make_unique<DenseBoard>(bridge.board(), LoopRows{d.segments, 2});
  }
};

/// Strings on a board of the contract: they know where their ends are from the moves alone.
template <class B>
struct Played {
  B& board;                 ///< the board
  Hangers strings;          ///< the strings, and what pulls them
  Numbers speed, place;     ///< [row]: of their ends, at the block's start
  Numbers moves;            ///< all d so far
  double most_joule = 0.0;  ///< the most that the board had

  Played(B& b, const Hangers& h) : board(b), strings(h), speed(at(h.rows())), place(speed) {
    const Numbers z = h.answers();
    REQUIRE(board.close_loop(LoopDampers::up, z.data()) == Status::ok);
    board.use(LoopDampers::up);
    run(B::kFar);
  }
  /// All units of a row of steps.
  template <class Steps>
  void run(const Steps& steps) {
    for (const auto step : steps)
      for (int u = 0; u < board.units(step); ++u) board.run(step, u);
  }
  /// One block.
  void block() {
    const Numbers r = strings.pulls(speed.data(), place.data());
    board.set_pulls(r.data());
    run(B::kClosing);
    const double* const d = board.moves();
    moves.insert(moves.end(), d, d + r.size());
    for (int i = 0; i < strings.rows(); ++i)
      for (int m = 0; m < K; ++m) {
        const double move = d[i * K + m];
        place[at(i)] += strings.sample_s * (speed[at(i)] + 0.5 * move), speed[at(i)] += move;
      }
    run(B::kFar);
    most_joule = std::max(most_joule, board.energy());
  }
};

TEST_CASE("loop board: strings on it do what they do on the engine's own full board", "[loop_board]") {
  const int rate = GENERATE(48000, 44100);
  const SmallBlockBoard small(rate);
  const LoopTable& t = small.loop;
  EngineBoard engine(rate);
  Rig rig(t);
  REQUIRE(rig.board.rows() == engine.rows->rows());
  const Hangers strings = free_strings(t);
  Played<LoopBoard> ours(rig.board, strings);
  Played<DenseBoard> theirs(*engine.rows, strings);
  // Every row is pulled by a swell of 330 Hz that dies away, each by its own strength: low enough for the
  // spring that stands for the highest modes at 44.1 kHz, and near the board's own modes.
  std::mt19937_64 rng(5);
  const Numbers strength = random_numbers(rng, strings.rows());
  for (int block = 0; block < 40; ++block) {
    for (int i = 0; i < strings.rows(); ++i)
      for (int m = 0; m < K; ++m) {
        const double now = (block * K + m) * strings.sample_s;
        const double pull = 10.0 * strength[at(i)] * std::sin(2.0 * bdsmtest::kPi * 330.0 * now) *
                            std::exp(-40.0 * now) * (1.0 - std::exp(-2e3 * now));
        ours.strings.pull[at(i * K + m)] = theirs.strings.pull[at(i * K + m)] = pull;
      }
    ours.block(), theirs.block();
  }
  const double off = apart(ours.moves, theirs.moves) / largest(theirs.moves);
  const double places = apart(ours.place, theirs.place) / largest(theirs.place);
  const double energy = std::fabs(ours.most_joule / theirs.most_joule - 1.0);
  CAPTURE(rate, off, places, energy);
  // What the table leaves out: four points in each direction carry what the keys do, but not quite how the
  // strings of a key differ (small_block_board.py). The Python tool's own test allows as much.
  CHECK(off < 1e-2);
  CHECK(places < 1e-2);
  CHECK(energy < 1e-2);
}

/// Three keys of three, two and three strings, with three directions, and strings on them: along, a key has
/// one rod, on its second string; and one string is missing up and down, too.
struct Sparse {
  bdsmtest::MadeLoop made{size()};  ///< the board's numbers, made up
  LoopRows rows{8, 3};              ///< its rows
  Hangers strings{made.loop, 12.0, 4e5};
  std::vector<int> gone{16, 18, 19, 21, 23, 6};  ///< the rows without a string

  /// The size of the board.
  static bdsmtest::MadeLoop::Size size() {
    bdsmtest::MadeLoop::Size size;
    size.strings = {3, 2, 3}, size.directions = 3, size.points = 56;
    size.bands = {{51, 6, {130, 7}}, {40, 8, {16, 15, 8}}};
    return size;
  }
  Sparse() {
    REQUIRE(made.status == Status::ok);
    for (const int r : gone) strings.resistance[at(r)] = strings.stiffness[at(r)] = 0.0;
  }
  /// Whether row r has no string.
  [[nodiscard]] bool empty(int r) const { return std::find(gone.begin(), gone.end(), r) != gone.end(); }
  /// New pulls of the strings' own.
  void pull(std::mt19937_64& rng) {
    strings.pull = random_numbers(rng, rows.count() * K);
    for (const int r : gone) std::fill_n(strings.pull.begin() + r * K, K, 0.0);
  }
  /// An array [row][sample] without the rows that have no string.
  [[nodiscard]] Numbers there(Numbers x) const {
    for (const int r : gone) std::fill_n(x.begin() + r * K, K, 0.0);
    return x;
  }
};

TEST_CASE("loop board: rows without a string are left out, and the others do the same", "[loop_board]") {
  using Board = LoopBoard;
  Sparse sparse;
  const LoopTable& t = sparse.made.loop;
  const Numbers z = sparse.strings.answers();
  // The plain board solves for all rows, with nobody on some of them.
  Rig rig(t);
  PlainBoard plain(t);
  REQUIRE(rig.board.close_loop(LoopDampers::up, z.data()) == Status::ok);
  REQUIRE(rig.board.use(LoopDampers::up) == Status::ok);
  for (int r = 0; r < sparse.rows.count(); ++r)
    CHECK(rig.board.board().rows().left_out(r) == sparse.empty(r));
  rig.run(Board::kFar);
  std::mt19937_64 rng(6);
  double largest_d = 0.0, d_off = 0.0, largest_e = 0.0, e_off = 0.0;
  // The second key's two strings both ways, and its rod; and one that is not there.
  const std::vector<int> asked = {3, 11, 4, 12, 20, 19};
  for (int block = 0; block < 12; ++block) {
    sparse.pull(rng);
    // In every other block a part of the second key's pulls is only told when it is asked.
    Numbers told = sparse.strings.pulls(plain.speed.data(), plain.place.data());
    Numbers more(asked.size() * at(K), 0.0);
    Numbers r = sparse.strings.pulls(rig.board.board().speeds(), rig.board.board().places());
    for (std::size_t i = 0; block % 2 == 1 && i + 1 < asked.size(); ++i)
      for (int m = 0; m < K; ++m) {
        more[i * at(K) + at(m)] = 0.3 * sparse.strings.pull[at(asked[i] * K + m)];
        r[at(asked[i] * K + m)] -= more[i * at(K) + at(m)];
      }
    rig.board.set_pulls(r.data());
    if (block % 2 == 0) {
      rig.run(Board::kClosing);
    } else {
      rig.run(Board::kBegin);
      rig.board.ask(asked.data(), static_cast<int>(asked.size()));
      rig.run(Board::kPeek);
      rig.board.more_pull(asked.data(), static_cast<int>(asked.size()), more.data());
      rig.run(Board::kFinish);
    }
    plain.block(told, z);
    const Numbers d = sparse.there(rig.copy(rig.board.moves())), e = rig.copy(rig.board.forces());
    largest_d = std::max(largest_d, largest(plain.d)), largest_e = std::max(largest_e, largest(plain.e));
    d_off = std::max(d_off, apart(d, sparse.there(rig.copy(plain.d.data()))));
    e_off = std::max(e_off, apart(e, plain.e));
    for (const int gone : sparse.gone)  // nobody pulls there: exactly nothing
      CHECK(std::all_of(e.begin() + gone * K, e.begin() + (gone + 1) * K, [](double x) { return x == 0.0; }));
    rig.run(Board::kFar);
  }
  CAPTURE(largest_d, d_off, largest_e, e_off);
  CHECK(d_off < kMoveRounding * largest_d);
  CHECK(e_off < kLoopRounding * largest_e);
  // They can say how a key's rows answer, but not one that nobody is on.
  Numbers out(at(2 * 2 * K), 7.0);
  const int there[] = {4, 20}, not_there[] = {4, 19};
  CHECK(rig.board.local(LoopDampers::up, not_there, 2, out.data()) == Status::invalid_argument);
  CHECK(out == Numbers(at(2 * 2 * K), 7.0));
  CHECK(rig.board.local(LoopDampers::up, there, 2, out.data()) == Status::ok);
  CHECK(out[0] < 0.0);
}

TEST_CASE("loop board: another piano on it begins anew", "[loop_board]") {
  using Board = LoopBoard;
  Sparse sparse;
  const LoopTable& t = sparse.made.loop;
  const Numbers some = sparse.strings.answers(), every = Hangers(t, 12.0, 4e5).answers();
  Rig used(t), fresh(t);
  const auto play = [&sparse](Rig& rig, int blocks) {
    std::mt19937_64 rng(7);
    Numbers moves;
    rig.run(Board::kFar);
    for (int block = 0; block < blocks; ++block) {
      sparse.pull(rng);
      const Numbers& r = sparse.strings.pull;
      rig.board.set_pulls(r.data());
      rig.run(Board::kClosing);
      moves.insert(moves.end(), rig.board.moves(), rig.board.moves() + r.size());
      rig.run(Board::kFar);
    }
    return moves;
  };
  // First the piano with rows that have no string. Both of its loops leave the same rows out, so the second
  // one does not touch the first.
  REQUIRE(used.board.close_loop(LoopDampers::up, some.data()) == Status::ok);
  REQUIRE(used.board.close_loop(LoopDampers::down, some.data()) == Status::ok);
  CHECK(used.board.closed(LoopDampers::up));
  REQUIRE(used.board.use(LoopDampers::up) == Status::ok);
  (void)play(used, 5);
  CHECK(used.board.energy() > 0.0);
  // Then one with a string on every row: nothing is left of the first, not even its other loop.
  REQUIRE(used.board.close_loop(LoopDampers::down, every.data()) == Status::ok);
  CHECK(used.board.closed(LoopDampers::down));
  CHECK_FALSE(used.board.closed(LoopDampers::up));
  CHECK(used.board.use(LoopDampers::up) == Status::invalid_argument);
  CHECK(used.board.units(Board::Step::solve) == 0);  // there is no loop to play it with, as at first
  CHECK(used.board.energy() == 0.0);
  REQUIRE(used.board.use(LoopDampers::down) == Status::ok);
  REQUIRE(fresh.board.close_loop(LoopDampers::down, every.data()) == Status::ok);
  REQUIRE(fresh.board.use(LoopDampers::down) == Status::ok);
  CHECK(play(used, 5) == play(fresh, 5));
}

TEST_CASE("loop board: a loop that failed leaves nothing behind for a piano with fewer strings",
          "[loop_board]") {
  using Board = LoopBoard;
  Sparse sparse;
  const LoopTable& t = sparse.made.loop;
  const std::size_t numbers = at(sparse.rows.count() * K);
  Rig rig(t);
  // Strings that answer a sample late, and then beyond all measure: from lag to lag the loop runs away.
  Numbers late(numbers, 1e300);
  for (std::size_t i = 0; i < numbers; i += at(K)) late[i] = 0.0;
  CHECK(rig.board.close_loop(LoopDampers::up, late.data()) == Status::unstable);
  CHECK_FALSE(rig.board.closed(LoopDampers::up));
  CHECK(rig.board.close_loop(LoopDampers::up, sparse.strings.answers().data()) == Status::ok);
  CHECK(rig.board.closed(LoopDampers::up));
  // Nor does a board mind that nobody is on it at all: it plays, and nothing pushes it.
  REQUIRE(rig.board.close_loop(LoopDampers::up, Numbers(numbers, 0.0).data()) == Status::ok);
  REQUIRE(rig.board.use(LoopDampers::up) == Status::ok);
  for (int block = 0; block < 3; ++block) {
    rig.run(Board::kFar);
    rig.board.set_pulls(Numbers(numbers, 0.0).data());
    rig.run(Board::kClosing);
    CHECK(largest(rig.copy(rig.board.forces())) == 0.0);
  }
  CHECK(rig.board.energy() == 0.0);
}

TEST_CASE("loop board: a loop that is not there is not used", "[loop_board]") {
  const WideBlockBoard wide(48000);
  const LoopTable& t = wide.loop;
  Rig rig(t);
  Numbers z = free_strings(t).answers(), out(at(4 * K), 7.0);
  const int one_key[] = {0, 1}, two_keys[] = {2, 3};
  CHECK_FALSE(rig.board.closed(LoopDampers::up));
  CHECK(rig.board.use(LoopDampers::up) == Status::invalid_argument);
  CHECK(rig.board.local(LoopDampers::up, one_key, 2, out.data()) == Status::invalid_argument);
  z[5] = std::numeric_limits<double>::quiet_NaN();
  CHECK(rig.board.close_loop(LoopDampers::up, z.data()) == Status::invalid_argument);
  CHECK_FALSE(rig.board.closed(LoopDampers::up));
  z[5] = z[4];
  REQUIRE(rig.board.close_loop(LoopDampers::up, z.data()) == Status::ok);
  CHECK(rig.board.closed(LoopDampers::up));
  CHECK_FALSE(rig.board.closed(LoopDampers::down));
  CHECK(rig.board.use(LoopDampers::up) == Status::ok);
  CHECK(rig.board.use(LoopDampers::down) == Status::invalid_argument);
  CHECK(rig.board.local(LoopDampers::up, two_keys, 2, out.data()) == Status::invalid_argument);
  CHECK(out == Numbers(at(4 * K), 7.0));
  CHECK(rig.board.local(LoopDampers::up, one_key, 2, out.data()) == Status::ok);
  CHECK(out[0] < 0.0);  // a string that pulls more brings its own end down with it
  // Too little memory, and no table.
  HeapArena small(LoopBoard::required_bytes(t) - bdsm::Arena::kMaxAlign);
  LoopBoard none;
  CHECK(none.init(small, t) == Status::out_of_memory);
  CHECK(none.rows() == LoopRows{});
  CHECK(none.init(rig.arena, LoopTable{}) == Status::invalid_argument);
}

}  // namespace
