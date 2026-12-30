// -- Tests / the full piano: strings, board, case and ears together, held against the engine's piano --------
// OBJECT:    the tests of assemblies/full_piano.hpp and assemblies/loop_sources.hpp: a piano with four
//            keys on the small board, once in blocks of the closed loop and once as the engine plays it.
// INVARIANT: the reference is the engine's own piano on the engine's own full board, with the same
//            messages. On a board that has the same modes and is solved exactly (dense_board.hpp), and
//            with everybody asked until nobody has anything new to say, the two differ by rounding only.
// ENFORCED:  by construction.
// SEE:       assemblies/full_piano.hpp (its overview: a block, who listens, asleep); full_piano_rig.hpp
//            (the engine's side); loop_rig.hpp and test_loop_key.cpp (strings and hammers without a
//            player); test_loop_board.cpp (the board); test_case_ahead.cpp (the case).
//
// What could go wrong, and which case would show it.
//
//   a string that is another one's, a hammer with    "the engine's piano, on the same modes"
//   the wrong felt, a damper or pedal a block late,
//   a force that nobody hears
//   strings and table that do not fit each other     "on the board that is played"
//   somebody who is not asked; a way through the     "who is asked, and how"
//   closing that leaves something out
//   strings that hear too late of a damper or a      "what it says in time"
//   pedal; an array that is read when it is over
//   a unit that needs another one of its list; a     "whoever does the units"
//   list that begins too early
//   energy out of nothing; a joule forgotten         "the books"
//   a piano that falls asleep while it sounds, or    "it falls asleep, and wakes up as new"
//   loses the note that wakes it
//   a piano that is to stay awake and does not, or   "it can stay awake"
//   for longer than that
//   something that goes on after "all sound off"     "all sound off, clear and reset"
//   a string that pulls along itself where it has    "the strings along themselves"
//   no part, or on a board that does not know it
//   a stretch that brings energy, that depends on    "the metal"
//   who does the units, or that stays after a reset
//   ears that hear a block twice, or never; a        every case: the Listener and Played::block() look
//   result that is not there yet
//   a piano made of nonsense; an allocation          "refusals, memory, and nothing allocates"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <numeric>
#include <random>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/case_ahead.hpp"
#include "bdsm/assemblies/full_piano.hpp"
#include "bdsm/assemblies/loop_sources.hpp"
#include "bdsm/assemblies/piano_sleep.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/loop_board.hpp"
#include "bdsm/junctions/loop_strings.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/list_job.hpp"

#include "dense_board.hpp"
#include "full_piano_rig.hpp"
#include "rt_probe.hpp"
#include "small_block_board.hpp"
#include "small_full_piano.hpp"
#include "test_pool.hpp"

namespace {

using namespace fullrig;
using bdsm::FullPiano;
using bdsm::FullPianoPlan;
using bdsm::LoopBoard;
using bdsm::LoopRounds;
using bdsm::LoopRows;
using bdsm::LoopSources;
using bdsm::LoopStrings;
using bdsm::rt::NextList;
using bdsmtest::DenseBoard;
using Asks = LoopStrings::Asks;

// ===========================================================================================================
// The small piano in blocks
// ===========================================================================================================

/// Ears that keep all forces, and watch how they are treated: hear() once a block, in the order of time;
/// all units of their steps once, one step after the other; and the forces standing still meanwhile. How
/// much they have to do changes from block to block.
class Listener {
 public:
  /// Room for so many blocks of so many rows, and work in up to `most_steps` lists.
  explicit Listener(int blocks, int most_steps = 0, int rows = 24)
      : numbers_(at(rows) * 32),
        kept_(at(blocks) * numbers_),
        ran_(at(kMostSteps * kUnits)),
        most_(most_steps) {}

  [[nodiscard]] bool fits(LoopRows rows) const noexcept { return rows.numbers() == numbers_; }
  void hear(std::int64_t first, const double* forces) noexcept BDSM_NONBLOCKING {
    expect(first == at_ * kB && all_done());
    forces_ = forces;
    if (std::size_t from = static_cast<std::size_t>(at_) * numbers_; from + numbers_ <= kept_.size())
      for (std::size_t i = 0; i < numbers_; ++i) kept_[from + i] = forces != nullptr ? forces[i] : 0.0;
    slept_ += forces == nullptr;
    ++at_;
    steps_ = static_cast<int>(at_ % (most_ + 1)), opened_ = 0;
    for (int& n : ran_) n = 0;
  }
  [[nodiscard]] int steps() const noexcept BDSM_NONBLOCKING { return steps_; }
  /// How many units step `step` has.
  [[nodiscard]] static int units(int step) noexcept BDSM_NONBLOCKING { return 1 + (step + 1) % kUnits; }
  int open(int step) noexcept BDSM_NONBLOCKING {
    // One step after the other, and the one before is over.
    expect(step == opened_ && step < steps_);
    for (int u = 0; step > 0 && u < units(step - 1); ++u) expect(ran_[at((step - 1) * kUnits + u)] == 1);
    ++opened_;
    return units(step);
  }
  void run(int step, int unit) noexcept BDSM_NONBLOCKING {
    expect(step == opened_ - 1);
    ++ran_[at(step * kUnits + unit)];  // nobody else has this unit
    const std::size_t from = static_cast<std::size_t>(at_ - 1) * numbers_;
    if (forces_ == nullptr || from + numbers_ > kept_.size()) return;
    for (std::size_t i = at(unit); i < numbers_; i += at(units(step))) expect(forces_[i] == kept_[from + i]);
  }
  void clear() noexcept BDSM_NONBLOCKING { ++clears_; }
  void reset() noexcept BDSM_NONBLOCKING { at_ = 0, slept_ = 0, steps_ = opened_ = 0; }

  /// Everything that the last hear() has announced is done, each unit once.
  [[nodiscard]] bool all_done() const noexcept BDSM_NONBLOCKING {
    for (int n = 0; n < steps_; ++n)
      for (int u = 0; u < units(n); ++u)
        if (ran_[at(n * kUnits + u)] != 1) return false;
    return true;
  }
  /// The forces of block k, [row][32].
  [[nodiscard]] std::span<const double> block(std::int64_t k) const {
    return std::span(kept_).subspan(static_cast<std::size_t>(k) * numbers_, numbers_);
  }
  /// Those of all blocks so far.
  [[nodiscard]] std::span<const double> all() const {
    return std::span(kept_).first(static_cast<std::size_t>(at_) * numbers_);
  }
  [[nodiscard]] std::int64_t blocks() const noexcept { return at_; }
  [[nodiscard]] std::int64_t slept() const noexcept { return slept_; }
  [[nodiscard]] int clears() const noexcept { return clears_; }
  [[nodiscard]] int wrong() const noexcept { return wrong_.load(); }

  static constexpr int kMostSteps = 8, kUnits = 5;

 private:
  void expect(bool x) noexcept BDSM_NONBLOCKING { wrong_.fetch_add(x ? 0 : 1, std::memory_order_relaxed); }
  std::size_t numbers_;  ///< of a block
  std::vector<double> kept_;
  std::vector<int> ran_;  ///< [step][unit]: how often in this block. Plain: a data race shows
  int most_;
  const double* forces_ = nullptr;
  std::int64_t at_ = 0, slept_ = 0;
  int steps_ = 0, opened_ = 0, clears_ = 0;
  std::atomic<int> wrong_{0};
};
static_assert(bdsm::EarsInLoop<Listener>);

/// The engine's modes, every block solved sample by sample: nothing is left out.
struct Dense {
  using Board = DenseBoard;
  Bridge modes;
  Board board;
  explicit Dense(const Small& small)
      : modes(small.board.board, small.fs), board(modes.bridge.board(), LoopRows{12, 2}) {}
};
/// The board that is played, with rows along the strings.
struct Held {
  using Board = LoopBoard;
  bdsmtest::SmallBlockBoard table{48000, true};
  bdsm::HeapArena arena;
  Board board;
  explicit Held(const Small& small) : arena(Board::required_bytes(table.loop)) {
    REQUIRE(LoopSources::fits(*small.spec, table.loop));
    REQUIRE(board.init(arena, table.loop) == Status::ok);
  }
};
/// The board that is played, but it says that it holds more than it does: as if it rang on for ever.
struct Ringing {
  struct Board : LoopBoard {
    double more = 1.0;  ///< [J]
    [[nodiscard]] double energy() const noexcept BDSM_NONBLOCKING { return LoopBoard::energy() + more; }
  };
  bdsmtest::SmallBlockBoard table;
  bdsm::HeapArena arena;
  Board board;
  explicit Ringing(const Small& small)
      : table(static_cast<int>(small.fs)), arena(Board::required_bytes(table.loop)) {
    REQUIRE(board.init(arena, table.loop) == Status::ok);
  }
};
/// The board that is played, but it keeps to the contract and no more: what it hands out lies at another
/// place every time, and what it handed out the time before is spoiled then. And it counts who closes the
/// loop before it knows how it moves by itself.
struct Wandering {
  struct Board : LoopBoard {
    void clear() noexcept BDSM_NONBLOCKING {
      LoopBoard::clear();
      knows_ = false;
    }
    void run(Step step, int unit) noexcept BDSM_NONBLOCKING {
      knows_ = knows_ || step == Step::rows_free;
      early_ += step == Step::pushes && !knows_;
      LoopBoard::run(step, unit);
    }
    [[nodiscard]] int early() const noexcept { return early_; }
    [[nodiscard]] const double* moves() const noexcept BDSM_NONBLOCKING {
      return moves_.next(LoopBoard::moves());
    }
    [[nodiscard]] const double* forces() const noexcept BDSM_NONBLOCKING {
      return forces_.next(LoopBoard::forces());
    }

   private:
    /// One array of the board's.
    struct Copies {
      std::array<std::array<double, 24 * 32>, 2> at{};
      std::size_t now = 0;
      const double* next(const double* of) noexcept BDSM_NONBLOCKING {
        at[now].fill(std::numeric_limits<double>::quiet_NaN());
        now = 1 - now;
        std::copy_n(of, at[now].size(), at[now].begin());
        return at[now].data();
      }
    };
    mutable Copies moves_, forces_;
    bool knows_ = false;
    int early_ = 0;
  };
  bdsmtest::SmallBlockBoard table;
  bdsm::HeapArena arena;
  Board board;
  explicit Wandering(const Small& small)
      : table(static_cast<int>(small.fs)), arena(Board::required_bytes(table.loop)) {
    REQUIRE(board.init(arena, table.loop) == Status::ok);
  }
};
/// A piano on one of them.
template <class On>
struct Played {
  On on;
  Listener ears;
  FullPiano<typename On::Board, Listener> piano;
  std::mt19937_64 rng{7};
  bool shuffled = false;  ///< the units of each list in any order, and the two rows of lists mixed
  int late = 0;           ///< steps after which the result was told too early or too late

  Played(const Small& small, const FullPianoPlan& plan, int blocks, int ear_steps = 0)
      : on(small), ears(blocks, ear_steps, on.board.rows().count()) {
    REQUIRE(piano.init(plan, on.board, ears) == Status::ok);
  }
  /// One of the two rows of lists in a block.
  struct Row {
    std::vector<int> units;  ///< what is left of the open list, the next one last; none: the row is over
    std::vector<int> lists;  ///< how many units each of its lists had
  };
  /// Opens a list of n units in the row; 0: it is over.
  void open(Row& row, int n) {
    if (n > 0) row.lists.push_back(n);
    row.units.resize(at(n));
    std::iota(row.units.rbegin(), row.units.rend(), 0);
    if (shuffled) std::shuffle(row.units.begin(), row.units.end(), rng);
  }
  /// The next block of the score: all of the first row and then the second, or both mixed. How many units
  /// each of its lists had, the first row's and then the second's.
  std::vector<int> block(const Score& score) {
    const std::vector<bdsm::TimedMidi> now = score.in(piano.time(), kB);
    const std::int64_t before = ears.blocks();
    Row first, second;
    // Behind a list of the first row, which knows nothing of the sound, but when the second one begins: once.
    const auto go_on = [&](const NextList& list) {
      late += list.result || (list.beside > 0 && !second.lists.empty());
      if (list.beside > 0) open(second, list.beside);
      open(first, list.units);
    };
    go_on(piano.begin(now.data(), static_cast<int>(now.size())));
    while (!first.units.empty() || !second.units.empty()) {
      const bool aside = first.units.empty() || (shuffled && !second.units.empty() && rng() % 2 == 0);
      Row& row = aside ? second : first;
      const int u = row.units.back();
      row.units.pop_back();
      aside ? piano.unit_beside(u) : piano.unit(u);
      if (!row.units.empty()) continue;
      if (!aside) {
        go_on(piano.next());
        continue;
      }
      // The block can be heard when the ears have had their last step and the case has made its samples.
      const NextList list = piano.next_beside();
      const bool can_be_heard =
          ears.blocks() == before + 1 && ears.all_done() && piano.knocks().time() == piano.time();
      late += list.result != can_be_heard;
      open(second, list.units);
    }
    late += second.lists.empty();
    first.lists.insert(first.lists.end(), second.lists.begin(), second.lists.end());
    return first.lists;
  }
};

// ===========================================================================================================
// The engine's piano
// ===========================================================================================================

// Claim: with the same messages both pianos sound the same, to rounding: the board at two microphones,
// the case with all its knocks, and the books of the hammers. Method: the engine's piano on the table's
// board; ours on the same modes, everybody asked eight times; its forces go through the same modes once
// more, and the same microphones hear them.
TEST_CASE("full piano: the engine's piano, on the same modes", "[full_piano]") {
  const Small small(GENERATE(48000.0, 44100.0));
  const Score score = a_short_piece();
  EnginePiano engine(*small.spec, small.strings, small.board.board);
  FullPianoPlan plan = small.plan();
  plan.rounds = {.asks = Asks::all, .looks = LoopRounds::kMostLooks};
  Played<Dense> ours(small, plan, kBlocks);
  Radiator board(small.board.board, small.fs);
  std::array<std::vector<double>, 2> knocks;
  for (std::vector<double>& x : knocks) x.resize(at(kBlocks * kB));
  for (int k = 0; k < kBlocks; ++k) {
    engine.play(score, kB);
    for (int j = 0; j < 2; ++j) ours.piano.knocks().sound(j, k * kB, kB, knocks[at(j)].data() + k * kB);
    ours.block(score);
    board.block(ours.ears.block(k).data());
  }
  std::array<double, 2> off{}, case_off{};
  for (std::size_t j = 0; j < 2; ++j) {
    const double loud = largest(engine.board[j]), knock = largest(engine.knocks[j]);
    CHECK(loud > 1e-3);
    CHECK(knock > 1e-3);
    off[j] = apart(engine.board[j], board.heard[j]) / loud;
    // The case is heard as late as it is far; ours not before the least delay of a block.
    const int behind =
        ours.piano.knocks().delay(static_cast<int>(j)) - engine.piano->case_delay(static_cast<int>(j));
    REQUIRE(behind >= 0);
    case_off[j] = apart(std::span(engine.knocks[j]).first(at(kBlocks * kB - behind)),
                        std::span(knocks[j]).subspan(at(behind))) /
                  knock;
    std::printf("[join] microphone %zu: the case %d samples behind the board, here %d\n", j,
                engine.piano->case_delay(static_cast<int>(j)),
                ours.piano.knocks().delay(static_cast<int>(j)));
  }
  std::printf("[join] %g Hz: board off by %.2g and %.2g, case %.2g and %.2g; thrown %.4g J, caught %.4g J\n",
              small.fs, off[0], off[1], case_off[0], case_off[1], ours.piano.books().thrown,
              ours.piano.books().caught);
  CHECK(std::fmax(off[0], off[1]) < 1e-9);
  CHECK(std::fmax(case_off[0], case_off[1]) < 1e-5);
  const bdsm::PianoBooks& theirs = engine.piano->books();
  CHECK(std::fabs(ours.piano.books().thrown - theirs.thrown) < 1e-9 * theirs.thrown);
  CHECK(std::fabs(ours.piano.books().caught - theirs.caught) < 1e-9 * theirs.thrown);
  CHECK(theirs.caught > 0.0);
  CHECK((ours.ears.wrong() == 0 && ours.late == 0 && ours.ears.blocks() == kBlocks));
}

/// How far two pressures are apart, over the loudest of the first, for the louder microphone.
double off_by(const std::array<std::vector<double>, 2>& want, const std::array<std::vector<double>, 2>& x) {
  double most = 0.0;
  for (std::size_t j = 0; j < 2; ++j) most = std::fmax(most, apart(want[j], x[j]) / largest(want[j]));
  return most;
}
/// The piece on a piano, and what its forces sound like on the engine's modes.
template <class On>
std::array<std::vector<double>, 2> sound_of(Played<On>& p, const Small& small, const Score& score,
                                            int blocks) {
  Radiator board(small.board.board, small.fs);
  for (int k = 0; k < blocks; ++k) {
    p.block(score);
    board.block(p.ears.block(k).data());
  }
  return board.heard;
}

// Claim: on the board that is played, from its table for blocks, the piano sounds like the engine's on
// the whole table. Method: the same piece as above; what may differ is what the table leaves out: how the
// strings of one key differ in where they stand (small_block_board.hpp). test_loop_board.cpp allows as
// much for strings alone.
TEST_CASE("full piano: on the board that is played", "[full_piano]") {
  const Small small(GENERATE(48000.0, 44100.0));
  const Score score = a_short_piece();
  EnginePiano engine(*small.spec, small.strings, small.board.board);
  for (int k = 0; k < kBlocks; ++k) engine.play(score, kB);
  Played<Tabled> ours(small, small.plan(), kBlocks);
  const double off = off_by(engine.board, sound_of(ours, small, score, kBlocks));
  std::printf("[join] %g Hz: on the board in blocks off by %.2g\n", small.fs, off);
  CHECK(off < 3e-2);
  CHECK((ours.ears.wrong() == 0 && ours.late == 0));
}

// ===========================================================================================================
// The loop's rounds
// ===========================================================================================================

// Claim: a sound for which every string is asked once is right to a millionth, and so it is if only struck
// keys are asked, which is what happens unless somebody says otherwise; and whether the rows that are asked
// are few or many makes no difference on a board that is solved exactly, and only a rounding on the other
// one. Method: the piece above, against eight looks.
TEST_CASE("full piano: who is asked, and how", "[full_piano]") {
  const Small small(48000.0);
  const Score score = a_short_piece();
  const auto play = [&]<class On>(std::type_identity<On>, const LoopRounds& rounds) {
    FullPianoPlan plan = small.plan();
    plan.rounds = rounds;
    Played<On> piano(small, plan, kBlocks);
    std::array<std::vector<double>, 2> heard = sound_of(piano, small, score, kBlocks);
    CHECK((piano.ears.wrong() == 0 && piano.late == 0));
    return heard;
  };
  const std::type_identity<Dense> dense;
  const std::type_identity<Tabled> tabled;
  const auto exact = play(dense, {.asks = Asks::all, .looks = 8});
  const auto once = play(dense, {.asks = Asks::all}), twice = play(dense, {.asks = Asks::all, .looks = 2});
  const auto struck = play(dense, {.asks = Asks::struck});
  const double all = off_by(exact, once), again = off_by(exact, twice), alone = off_by(exact, struck);
  std::printf("[join] asked once off by %.2g, twice %.2g, only struck keys %.2g\n", all, again, alone);
  CHECK(all < 1e-6);
  CHECK(again < 0.1 * all);
  CHECK(alone < 2e-6);
  CHECK(play(dense, {}) == struck);
  CHECK(play(dense, {.asks = Asks::all, .few = 0}) == once);
  const auto few = play(tabled, {.asks = Asks::all}), many = play(tabled, {.asks = Asks::all, .few = 0});
  const double ways = off_by(few, many);
  std::printf("[join] few or many: %.2g\n", ways);
  CHECK(ways < 1e-9);
}

// Claim: the piano works no more than it has to, for it says in time what it knows. (1) What the control
// layer knows of the dampers and of a pedal on its way reaches the strings a block before it counts: so
// no string has to say its pulls anew but one whose hammer is thrown, however the pedal moves; and before
// a pedal lifts the first damper, the strings have come back from their own partials, a few in every
// block and not all at once. (2) Up to LoopRounds::few rows are asked by themselves, and no more; on a
// board with rows along the strings up to LoopRounds::few_along. (3) After reset() a piano does what a new
// one does, although a pedal was down. (4) It keeps none of the board's arrays longer than the contract
// allows. Method: how many units each list of a block has; on a board that spoils what is out of date.
// Nobody listens here, so the second row has two lists: the case, and the strings.
TEST_CASE("full piano: what it says in time", "[full_piano]") {
  using Board = LoopBoard;
  constexpr std::size_t kAfter = std::size(Board::kFar) + 2, kCalm = std::size(Board::kClosing) + kAfter;
  constexpr std::size_t kAsked = std::size(Board::kClosing) + 1 + std::size(Board::kFinish) + kAfter;
  static_assert(std::size(Board::kBegin) + std::size(Board::kPeek) == std::size(Board::kClosing));
  static_assert(kCalm + 1 <
                kAsked);  // so the number of a block's lists tells if there was one more, the pulls
  const Small small(48000.0);
  constexpr int kDown = 200, kUp = 300;  // blocks
  const Score score({on(10, 45, 90), on(11, 60, 90), on(12, 76, 90), on(13, 93, 90), off(1600, 45),
                     off(1600, 60), off(1600, 76), off(1600, 93), cc(kDown * kB + 5, 64, 127),
                     cc(kUp * kB + 21, 64, 0)});
  FullPianoPlan plan = small.plan();
  plan.rounds.asks = Asks::all;  // the rule by which there is more to say
  Played<Tabled> p(small, plan, 400);

  // 1. A pedal goes down and comes up again under strings that ring. The top key has no damper.
  const int damped = p.piano.strings().strings() - 3;
  const auto by_own = [&] {
    int n = 0;
    for (int i = 0; i < p.piano.strings().strings(); ++i) {
      const bdsm::LoopString& string = p.piano.strings().string(i);
      n += !string.asleep() && string.form() == bdsm::LoopString::Form::own;
    }
    return n;
  };
  int again = 0, asked = 0, at_once = 0, left_in = 0;
  for (int k = 0; k < 400; ++k) {
    const int before = by_own();
    if (k == kDown) CHECK(before == damped);
    const std::size_t lists = p.block(score).size();
    if (k > 2) again += lists != kCalm && lists != kAsked;
    asked += lists == kAsked;
    if (k >= kDown && k < kUp) at_once = std::max(at_once, before - by_own()), left_in += by_own() < before;
  }
  std::printf(
      "[join] a pedal: %d of %d strings leave their own partials in one block at the most, in %d blocks; "
      "strings asked in %d blocks\n",
      at_once, damped, left_in, asked);
  CHECK(again == 0);
  CHECK(asked > 20);
  CHECK((at_once > 0 && at_once <= damped / 2));

  // 2. One key, three strings in two directions: six rows. Each board has its own limit, and the other one
  //    says nothing about it.
  const auto with = [&]<class On>(std::type_identity<On>, int few, int few_along) {
    plan.rounds.few = few, plan.rounds.few_along = few_along;
    Played<On> one(small, plan, 1);
    return one.block(Score({on(3, 60, 90)}));
  };
  const std::type_identity<Tabled> two;
  const std::type_identity<Held> three;
  const std::vector<int> as_few = with(two, 6, 0), as_many = with(two, 5, 100);
  CHECK(as_few != as_many);
  CHECK((with(two, 7, 0) == as_few && with(two, 0, 100) == as_many));
  const std::vector<int> few_of_three = with(three, 0, 6), many_of_three = with(three, 100, 5);
  CHECK(few_of_three != many_of_three);
  CHECK((with(three, 0, 7) == few_of_three && with(three, 100, 0) == many_of_three));

  // 3. A reset while the pedal is down.
  plan.rounds.few = LoopRounds{}.few, plan.rounds.few_along = LoopRounds{}.few_along;
  Played<Tabled> fresh(small, plan, 20);
  p.piano.reset();
  for (int k = 0; k < kDown + 50; ++k) p.block(score);
  CHECK(p.piano.control().engagement_now(0) == 0.0);
  p.piano.reset();
  for (int k = 0; k < 20; ++k) CHECK(p.block(score) == fresh.block(score));

  // 4. A board that spoils what is out of date.
  const Score piece = a_short_piece();
  Played<Wandering> strict(small, small.plan(), kBlocks);
  Played<Tabled> usual(small, small.plan(), kBlocks);
  for (int k = 0; k < kBlocks; ++k) strict.block(piece), usual.block(piece);
  CHECK(std::equal(usual.ears.all().begin(), usual.ears.all().end(), strict.ears.all().begin()));
  strict.piano.clear();
  for (int k = 0; k < 3; ++k) strict.block(piece);
  CHECK(strict.on.board.early() == 0);
}

// ===========================================================================================================
// The units
// ===========================================================================================================

// Claim: the forces have the same bits whoever does the units of a list, in whatever order, however the two
// rows of lists come between each other, and however many lists the ears work in, by all rules of who is
// asked. Method: the piece in order, the first row of every block before the second; shuffled; and on threads
// that come and go (rt/list_job.hpp).
template <class On>
void whoever_does_the_units(const Small& small, const FullPianoPlan& plan, const Score& score) {
  const int blocks = bdsmtest::pool::kTsan ? 220 : kBlocks;
  Played<On> plain(small, plan, blocks);
  for (int k = 0; k < blocks; ++k) plain.block(score);
  const std::span<const double> want = plain.ears.all();
  CHECK(largest(want) > 1.0);

  Played<On> shuffled(small, plan, blocks, Listener::kMostSteps);
  shuffled.shuffled = true;
  for (int k = 0; k < blocks; ++k) shuffled.block(score);
  CHECK(std::equal(want.begin(), want.end(), shuffled.ears.all().begin()));
  CHECK((shuffled.ears.wrong() == 0 && shuffled.late == 0));

  // On threads: the job's rounds are the blocks, two of them allowed at a time.
  struct Rounds {
    Played<On> p;
    std::vector<std::vector<bdsm::TimedMidi>> messages;
  } on_threads{{small, plan, blocks, 3}, {}};
  for (int k = 0; k < blocks; ++k) on_threads.messages.push_back(score.in(k * kB, kB));
  bdsm::rt::ListSpec spec;
  spec.ctx = &on_threads;
  spec.begin = [](void* c, int) noexcept BDSM_NONBLOCKING {
    auto& r = *static_cast<Rounds*>(c);
    const std::vector<bdsm::TimedMidi>& now = r.messages[static_cast<std::size_t>(r.p.piano.time() / kB)];
    return r.p.piano.begin(now.data(), static_cast<int>(now.size()));
  };
  spec.next = [](void* c, int) noexcept BDSM_NONBLOCKING { return static_cast<Rounds*>(c)->p.piano.next(); };
  spec.unit = [](void* c, int u, int) noexcept BDSM_NONBLOCKING { static_cast<Rounds*>(c)->p.piano.unit(u); };
  spec.next_beside = [](void* c, int) noexcept BDSM_NONBLOCKING {
    return static_cast<Rounds*>(c)->p.piano.next_beside();
  };
  spec.unit_beside = [](void* c, int u, int) noexcept BDSM_NONBLOCKING {
    static_cast<Rounds*>(c)->p.piano.unit_beside(u);
  };
  spec.max_participants = std::min(4, bdsmtest::pool::max_spin_p());
  using Wait = bdsmtest::pool::HookedParkWait;
  bdsmtest::pool::TestPool<Wait> pool(
      {.workers = spec.max_participants - 1, .controls = bdsmtest::pool::all_controls(3)});
  bdsm::rt::ListJob job;
  REQUIRE(job.init(spec) == Status::ok);
  REQUIRE(job.bind<Wait>(pool) == Status::ok);
  const auto numbers = static_cast<std::ptrdiff_t>(want.size() / at(blocks));
  for (int k = 0; k + 2 <= blocks; k += 2) {
    REQUIRE(pool.begin_block(static_cast<std::uint64_t>(k + 1), spec.max_participants) == Status::ok);
    REQUIRE(job.allow(2, spec.max_participants) == Status::ok);
    REQUIRE(job.work_until(static_cast<std::uint64_t>(k + 1)) == Status::ok);
    // The first of the two can be heard: its forces stand.
    const auto from = want.begin() + k * numbers;
    if (!std::equal(from, from + numbers, on_threads.p.ears.block(k).begin())) FAIL("block " << k);
    pool.end_block();
  }
  job.finish();
  job.unbind();
  CHECK(on_threads.p.ears.blocks() == blocks);
  CHECK(std::equal(want.begin(), want.end(), on_threads.p.ears.all().begin()));
  CHECK((on_threads.p.ears.wrong() == 0));
}
TEST_CASE("full piano: whoever does the units", "[full_piano][tsan]") {
  const Small small(48000.0);
  FullPianoPlan plan = small.plan();
  plan.rounds.asks = GENERATE(Asks::ahead, Asks::struck, Asks::all);
  // Where no string can be stretched the first two are the same.
  if (plan.rounds.asks != Asks::ahead) whoever_does_the_units<Tabled>(small, plan, a_short_piece());
  // And with loud strings that are stretched.
  plan.along = plan.metal = true;
  whoever_does_the_units<Held>(small, plan, a_hard_piece());
}

// ===========================================================================================================
// Energy
// ===========================================================================================================

// Claim: from one block to the next strings, hammers, felts and board together never gain more than the
// hammers have brought in it, less what they had when they were caught. Method: the books at every
// block's end, on both boards, by all rules of who is asked; what may come on top is rounding.
TEST_CASE("full piano: the books", "[full_piano]") {
  const Small small(48000.0);
  const Score score = a_short_piece();
  const auto most_gain = [&]<class On>(std::type_identity<On>, Asks who) {
    FullPianoPlan plan = small.plan();
    plan.rounds.asks = who;
    Played<On> p(small, plan, 0);
    double before = 0.0, came = 0.0, most = 0.0, gain = 0.0;
    for (int k = 0; k < kBlocks; ++k) {
      p.block(score);
      const double now = p.piano.energy(), in = p.piano.books().thrown - p.piano.books().caught;
      gain = std::fmax(gain, (now - before) - (in - came));
      most = std::fmax(most, now);
      before = now, came = in;
    }
    CHECK(p.piano.books().thrown > 0.4);
    CHECK(p.piano.books().caught > 0.1);
    CHECK(p.piano.books().slept == 0.0);
    CHECK(most > 0.03);
    CHECK(before < 0.1 * most);
    return gain / most;
  };
  const double gains[] = {most_gain(std::type_identity<Dense>{}, Asks::all),
                          most_gain(std::type_identity<Dense>{}, Asks::struck),
                          most_gain(std::type_identity<Tabled>{}, Asks::all),
                          most_gain(std::type_identity<Tabled>{}, Asks::struck)};
  std::printf("[join] the most that comes from nowhere in a block, of the most there is:");
  for (const double gain : gains) std::printf(" %.2g", gain);
  std::printf("\n");
  for (const double gain : gains) CHECK(gain < 1e-13);
}

// ===========================================================================================================
// The strings along themselves
// ===========================================================================================================

// Claim: a piano whose strings hold their bridge along themselves plays like any other: nothing comes from
// nowhere, the bits are the same whoever does the units, and after a reset it plays as new. It pulls in that
// direction where loop_sources.hpp says, by each string of the key below B2 and by one of each key above,
// and nowhere else; and a board with that direction plays without such strings too, and is not pulled there.
// Method: the piece on the board with three rows a string, with and without, and once more in any order.
TEST_CASE("full piano: the strings along themselves", "[full_piano]") {
  const Small small(48000.0);
  const Score score = a_short_piece();
  FullPianoPlan plan = small.plan();
  Played<Held> without(small, plan, kBlocks);
  plan.along = true;
  Played<Held> with(small, plan, kBlocks), shuffled(small, plan, kBlocks, Listener::kMostSteps);
  shuffled.shuffled = true;

  // 1. The books, as above.
  double before = 0.0, came = 0.0, most = 0.0, gain = 0.0;
  for (int k = 0; k < kBlocks; ++k) {
    for (Played<Held>* p : {&with, &without, &shuffled}) p->block(score);
    const double now = with.piano.energy(), in = with.piano.books().thrown - with.piano.books().caught;
    gain = std::fmax(gain, (now - before) - (in - came));
    most = std::fmax(most, now);
    before = now, came = in;
  }
  CHECK(gain < 1e-13 * most);
  CHECK(before < 0.1 * most);
  const std::vector<double> want(with.ears.all().begin(), with.ears.all().end());
  CHECK(std::equal(want.begin(), want.end(), shuffled.ears.all().begin()));

  // 2. Who pulls. The keys are 45, 60, 76 and 93 with three strings each, and the last twelve rows are those
  //    along the strings.
  std::array<double, 36> pulls{}, silent{};
  double across = 0.0, apart_by = 0.0;
  for (std::size_t i = 0; i < want.size(); ++i) {
    const std::size_t row = i / 32 % 36;
    const double other = without.ears.all()[i];
    pulls[row] = std::fmax(pulls[row], std::fabs(want[i]));
    silent[row] = std::fmax(silent[row], std::fabs(other));
    if (row < 24)
      across = std::fmax(across, std::fabs(other)),
      apart_by = std::fmax(apart_by, std::fabs(want[i] - other));
  }
  for (int s = 0; s < 12; ++s) {
    CAPTURE(s);
    const bool has = s < 3 || s % 3 == 1;
    CHECK((pulls[at(24 + s)] > 1e-6 * across) == has);
    CHECK((pulls[at(24 + s)] == 0.0) == !has);
    CHECK((with.piano.strings().along(s) != nullptr) == has);
    CHECK(silent[at(24 + s)] == 0.0);
    CHECK(without.piano.strings().along(s) == nullptr);
  }
  const double loudest = *std::max_element(pulls.begin() + 24, pulls.end());
  std::printf(
      "[join] strings along themselves: they pull with %.2g of the largest force up and across, which "
      "they change by %.2g\n",
      loudest / across, apart_by / across);

  // 3. A clear ends their motion as well, and from the beginning it plays as new.
  with.piano.clear();
  CHECK(with.piano.energy() == 0.0);
  with.piano.reset();
  for (int k = 0; k < 90; ++k) with.block(score);
  CHECK(std::equal(with.ears.all().begin(), with.ears.all().end(), want.begin()));
  for (const Played<Held>* p : {&with, &without, &shuffled}) CHECK(p->ears.wrong() + p->late == 0);

  // 4. A board that does not know the direction.
  Tabled two(small);
  Listener ears(0);
  FullPiano<LoopBoard, Listener> none;
  CHECK(none.init(plan, two.board, ears) == Status::invalid_argument);
  CHECK_FALSE(none.ready());
}

// ===========================================================================================================
// The metal in the bass
// ===========================================================================================================

// Claim: a piano whose loud strings are stretched never holds more than its hammers have brought, and in no
// block more than in the one before, but for what the hammers bring in it. The stretch is there: it changes
// what the strings pull. The bits are the same whoever does the units, and after a reset it plays as new.
// Method: hard blows, and soft ones after them, on the board with three rows a string; the same without a
// stretch; in any order.
TEST_CASE("full piano: the metal", "[full_piano]") {
  const Small small(48000.0);
  const Score score = a_hard_piece();
  FullPianoPlan plan = small.plan();
  plan.along = true;
  Played<Held> without(small, plan, kBlocks);
  plan.metal = true;
  Played<Held> with(small, plan, kBlocks), shuffled(small, plan, kBlocks, Listener::kMostSteps);
  shuffled.shuffled = true;

  // 1. The books, and who is loud.
  double before = 0.0, came = 0.0, most = 0.0, gain = -1.0, above = -1.0;
  int loud = 0;
  for (int k = 0; k < kBlocks; ++k) {
    for (Played<Held>* p : {&with, &without, &shuffled}) p->block(score);
    const double now = with.piano.energy(), in = with.piano.books().thrown - with.piano.books().caught;
    gain = std::fmax(gain, (now - before) - (in - came));
    above = std::fmax(above, now - in);
    most = std::fmax(most, now);
    before = now, came = in;
    loud += with.piano.strings().census().loud > 0;
    CHECK(without.piano.strings().census().loud == 0);
  }
  std::printf(
      "[join] the metal: strings are loud in %d of %d blocks; the most that comes from nowhere in a block is "
      "%.2g of the most there is, and in all %.2g\n",
      loud, kBlocks, gain / most, above / most);
  CHECK(gain < 1e-13 * most);
  CHECK(above < 1e-13 * most);
  CHECK(loud > kBlocks / 2);
  CHECK(before < 0.1 * most);
  const std::vector<double> want(with.ears.all().begin(), with.ears.all().end());
  CHECK(std::equal(want.begin(), want.end(), shuffled.ears.all().begin()));

  // 2. What it changes, across the strings (rows 0 to 23) and along them, before the first soft note.
  std::array<double, 2> all{}, by_stretch{};
  for (std::size_t i = 0; i < at(12000 / kB * 36 * kB); ++i) {
    const std::size_t along = i / 32 % 36 < 24 ? 0 : 1;
    all[along] = std::fmax(all[along], std::fabs(without.ears.all()[i]));
    by_stretch[along] = std::fmax(by_stretch[along], std::fabs(want[i] - without.ears.all()[i]));
  }
  std::printf(
      "[join] the metal: it changes what they pull by up to %.3g N of %.3g N across, and %.3g N of %.3g N "
      "along the strings\n",
      by_stretch[0], all[0], by_stretch[1], all[1]);
  for (std::size_t along = 0; along < 2; ++along) CHECK(by_stretch[along] > 0.01 * all[along]);

  // 3. From the beginning it plays as new.
  with.piano.clear();
  CHECK(with.piano.energy() == 0.0);
  CHECK(with.piano.strings().census().loud == 0);
  with.piano.reset();
  for (int k = 0; k < 90; ++k) with.block(score);
  CHECK(std::equal(with.ears.all().begin(), with.ears.all().end(), want.begin()));
  for (const Played<Held>* p : {&with, &without, &shuffled}) CHECK(p->ears.wrong() + p->late == 0);
}

// Claim: with the metal, and unless somebody says otherwise, keys that are struck at once are asked ahead of
// the closing. That takes fewer lists, and every key is as loud on the bridge as if everybody had been asked
// eight times. And without the metal that rule changes no bit. Method: hard blows on several keys at once,
// while another one rings; how loud the strings of a key are together, up, in every 33 ms of the first third
// of a second. (Force by force the two part sooner. A stretched string sounds higher the harder it has been
// struck, so a blow that is off by a hundredth of itself is out of phase after some hundred swings.)
TEST_CASE("full piano: the metal, and when struck keys are asked", "[full_piano]") {
  const Small small(48000.0);
  const Score score = a_hard_piece();
  FullPianoPlan plan = small.plan();
  plan.along = true;
  constexpr int kWindow = 50, kWindows = 10, kKeys = 4;
  std::size_t lists = 0;  // that all blocks had when it was played last
  const auto forces = [&](const LoopRounds& rounds, bool metal) {
    plan.rounds = rounds, plan.metal = metal, lists = 0;
    Played<Held> p(small, plan, kBlocks);
    for (int k = 0; k < kBlocks; ++k) lists += p.block(score).size();
    CHECK(p.ears.wrong() + p.late == 0);
    return std::vector<double>(p.ears.all().begin(), p.ears.all().end());
  };
  // Of each key in each window; on that board every key has the room of three strings.
  const auto loudness = [&](const std::vector<double>& x) {
    std::array<double, at(kWindows * kKeys)> all{};
    for (int k = 0; k < kWindows * kWindow; ++k)
      for (int key = 0; key < kKeys; ++key)
        for (int m = 0; m < kB; ++m) {
          double sum = 0.0;
          for (int s = 3 * key; s < 3 * key + 3; ++s) sum += x[at((k * 36 + s) * kB + m)];
          all[at(k / kWindow * kKeys + key)] += sum * sum;
        }
    return all;
  };
  const auto truth = loudness(forces({.asks = Asks::all, .looks = LoopRounds::kMostLooks}, true));
  const auto off = [&](const std::vector<double>& x) {  // [dB] at the most
    const auto now = loudness(x);
    double most = 0.0;
    for (std::size_t i = 0; i < now.size(); ++i)
      most = std::fmax(most, std::fabs(10.0 * std::log10(now[i] / truth[i])));
    return most;
  };
  const std::vector<double> played = forces({}, true);
  const std::size_t once = lists;
  const double ahead = off(played), after = off(forces({.asks = Asks::struck}, true));
  std::printf(
      "[join] the metal: in 33 ms a key is too loud or too soft by %.3f dB at the most if keys struck at "
      "once "
      "are asked ahead of the closing, by %.3f after it; %zu lists, and %zu\n",
      ahead, after, once, lists);
  CHECK(once < lists);
  CHECK(forces({.asks = Asks::ahead}, true) == played);
  CHECK((ahead < 0.1 && after < 0.1));
  CHECK(forces({.asks = Asks::ahead}, false) == forces({.asks = Asks::struck}, false));
}

// ===========================================================================================================
// Silence
// ===========================================================================================================

/// The loudest sound that an energy can make at the small board's microphones, per its square root
/// [Pa/sqrt(J)] (piano_sleep.hpp has the proof).
double loudness(const Small& small) {
  const bdsm::BoardDescription d = small.board.board.description();
  return std::fmax(bdsm::board_loudness(d, 0, small.fs), bdsm::board_loudness(d, 1, small.fs));
}
/// The same for a board in blocks, worked out from its table without any thought for time or memory: the
/// modes, and the spring as a matrix over all rows, whose equations are solved by elimination. `spring`: or
/// the modes alone.
double loudness(const bdsm::LoopTable& t, bool spring = true) {
  const bdsm::LoopArrays& a = t.arrays();
  const std::size_t R = at(t.counts().rows()), S = at(t.counts().strings);
  // How fast row r goes when the mode of 1 kg under row q has the speed 1.
  std::vector<double> gives(R * R);
  for (std::size_t r = 0; r < R; ++r)
    for (std::size_t q = 0; q < R; ++q) {
      double& sum = gives[r * R + q];
      for (std::size_t i = 0; i < 4; ++i)
        for (std::size_t j = 0; j < 4; ++j)
          sum += a.point_weight.number(r, i) *
                 a.spring_points.number(a.point.byte(4 * r + i), a.point.byte(4 * q + j)) *
                 a.point_weight.number(q, j);
      const int one = static_cast<int>(r % S), other = static_cast<int>(q % S);
      if (r / S == q / S && t.note(one) == t.note(other)) sum += a.own_spring.number(r, at(t.unison(other)));
    }
  double loudest = 0.0;
  for (std::size_t m = 0; m < at(t.counts().mics); ++m) {
    double both = 0.0;
    for (const double side : {0.5, -0.5}) {
      double squares = 0.0;
      for (std::size_t n = 0; n < at(t.counts().modes); ++n) {
        const double h = a.mic_acceleration.number(m, n) * t.rate_hz() + side * a.mic_velocity.number(m, n);
        squares += h * h;
      }
      // Elimination with h as one more column: what each step takes away is a square of its own.
      std::vector<double> left = gives, h(R);
      for (std::size_t r = 0; r < R; ++r)
        h[r] = a.mic_row_acceleration.number(m, r) * t.rate_hz() + side * a.mic_row_velocity.number(m, r);
      for (std::size_t k = 0; spring && k < R; ++k) {
        squares += h[k] * h[k] / left[k * R + k];
        for (std::size_t r = k + 1; r < R; ++r) {
          const double share = left[r * R + k] / left[k * R + k];
          h[r] -= share * h[k];
          for (std::size_t q = k; q < R; ++q) left[r * R + q] -= share * left[k * R + q];
        }
      }
      both += std::sqrt(2.0 * squares);
    }
    loudest = std::fmax(loudest, both);
  }
  return loudest;
}

// Claim: when strings and board hold no more than a given energy, they are put to rest. What the piano
// reckons that they hold is never less than it is, and not much more; so a piano that goes on is no
// louder from then on than that energy can be, and what is left out no louder than twice that. Asleep,
// nobody has work but the case and the ears. A note wakes it, and sounds to the bit as on a new piano.
// Method: two notes that are let go; a twin that never sleeps; a new piano that is given only the last
// note.
TEST_CASE("full piano: it falls asleep, and wakes up as new", "[full_piano]") {
  const Small small(48000.0);
  constexpr int kLast = 1400, kMore = 200;  // blocks: the last note comes in the first of these
  const Score score(
      {on(10, 45, 90), on(500, 60, 40), off(9000, 45), off(9000, 60), on(kLast * kB + 19, 76, 90)});
  FullPianoPlan plan = small.plan();
  Played<Tabled> awake(small, plan, kLast);
  plan.silent_j = 1e-7;
  Played<Tabled> tired(small, plan, kLast + kMore, 3), fresh(small, plan, kMore);
  CHECK(tired.piano.asleep());  // it has not been played yet
  CHECK_FALSE(awake.piano.asleep());
  Radiator goes_on(small.board.board, small.fs), stops(small.board.board, small.fs);
  int fell = -1;
  double held = 0.0;
  for (int k = 0; k < kLast; ++k) {
    if (fell < 0) held = awake.piano.energy();
    awake.block(score), tired.block(score);
    if (k > 0 && fell < 0 && tired.piano.asleep()) fell = k;
    CHECK(tired.piano.knocks().time() == tired.piano.time());
    goes_on.block(awake.ears.block(k).data());
    stops.block(tired.ears.block(k).data());
  }
  const double slept = tired.piano.books().slept;
  std::printf("[join] asleep after %.3g s: it held %.3g J, and reckoned with %.3g J\n", fell * kB / small.fs,
              held, slept);
  REQUIRE((fell > 0 && fell < kLast - 200));
  CHECK((slept >= held && slept < 3.0 * held && slept <= plan.silent_j));
  CHECK(fell % static_cast<int>(std::ceil(small.spec->sleep_hold_s * small.fs / kB)) ==
        0);  // it looks now and then
  CHECK(tired.piano.energy() == 0.0);
  CHECK(tired.ears.slept() == kLast - fell);
  const double most = loudness(small) * std::sqrt(slept);
  for (std::size_t j = 0; j < 2; ++j) {
    const std::span<const double> on_and_on = goes_on.heard[j], quiet = stops.heard[j];
    const std::size_t from = at(fell * kB);
    CHECK(apart(on_and_on.first(from), quiet.first(from)) == 0.0);
    CHECK(largest(on_and_on.subspan(from)) <= most);
    CHECK(apart(on_and_on.subspan(from), quiet.subspan(from)) <= 2.0 * most);
    CHECK(largest(on_and_on.subspan(from)) < 1e-2 * largest(on_and_on.first(from)));
  }

  // How much it may hold, if what is left out is to be no louder than its spec's bound.
  const bdsmtest::SmallBlockBoard table(48000);
  const double quiet_pa = std::pow(10.0, small.spec->sleep_bound_dbfs / 20.0) / small.spec->mic_gain_per_pa;
  const double silent = LoopSources::silent_energy(*small.spec, table.loop);
  const double most_heard = loudness(table.loop), of_modes = loudness(table.loop, false);
  std::printf("[join] at most %.4g Pa are heard per root of a joule, %.4g of them from the modes alone\n",
              most_heard, of_modes);
  CHECK(std::fabs(2.0 * most_heard * std::sqrt(silent) / quiet_pa - 1.0) < 1e-9);
  CHECK(of_modes < 0.98 * most_heard);  // so that the spring's part is seen to be there
  CHECK(std::fabs(LoopSources::silent_energy(*small.spec, table.loop, 10.0) / silent - 0.01) < 1e-12);
  CHECK((LoopSources::silent_energy(*small.spec, table.loop, 0.0) == 0.0 &&
         LoopSources::silent_energy(*small.spec, bdsm::LoopTable{}) == 0.0));

  // Asleep nobody has anything to do but the case and the ears.
  tired.piano.reset();
  for (int k = 0; k < 8; ++k) {
    const std::vector<int> lists = tired.block(Score({}));
    int theirs = 0;
    for (int n = 0; n < tired.ears.steps(); ++n) theirs += tired.ears.units(n);
    // In the first block the board, which was cleared, says that nothing moves.
    if (k > 0)
      CHECK((std::accumulate(lists.begin(), lists.end(), 0) == theirs + 1 &&
             std::ssize(lists) == std::max(tired.ears.steps(), 1)));
  }

  // A board that rings on keeps the piano awake when all strings are silent.
  Played<Ringing> rings(small, plan, kLast);
  for (int k = 0; k < kLast; ++k) rings.block(score);
  CHECK((!rings.piano.asleep() && rings.piano.strings().energy_at_most(plan.silent_j) < plan.silent_j));
  rings.on.board.more = 0.0;
  for (int k = 0; k < 100 && !rings.piano.asleep(); ++k) rings.block(Score({}));
  CHECK(rings.piano.asleep());

  // The note that wakes it, and the same note on a piano that has played nothing.
  tired.piano.reset();
  for (int k = 0; k < kLast; ++k) tired.block(score);
  REQUIRE(tired.piano.asleep());
  const Score last({on(19, 76, 90)});
  int differ = 0;
  for (int k = 0; k < kMore; ++k) {
    tired.block(score), fresh.block(last);
    const std::span<const double> a = tired.ears.block(kLast + k), b = fresh.ears.block(k);
    differ += !std::equal(a.begin(), a.end(), b.begin());
    CHECK_FALSE(tired.piano.asleep());
  }
  CHECK(differ == 0);
  CHECK(largest(fresh.ears.all()) > 1.0);
  CHECK(tired.late + tired.ears.wrong() == 0);
}

// Claim: a piano that is to linger falls asleep so much later than one that is not, to the look, and books
// what it held when it fell silent. Until then it plays what one plays that never sleeps, to the bit. After
// a hammer, a clear() and a reset() its time begins anew. For ever is for ever; whoever sleeps when that is
// said wakes, at rest, and plays the next note as a new piano does; and a time that follows it counts from
// then on. Nothing less than a time is none. A piano that never sleeps does not begin to. Method: two notes
// that are let go; the piano without lingering tells at which look there is silence.
TEST_CASE("full piano: it can stay awake", "[full_piano]") {
  const Small small(48000.0);
  constexpr int kMost = 1800, kLooks = 3;
  constexpr double kForEver = std::numeric_limits<double>::infinity();
  const int every = static_cast<int>(std::ceil(small.spec->sleep_hold_s * small.fs / kB));
  const double looks_s = kLooks * every * kB / small.fs;
  const Score score({on(10, 45, 90), on(500, 60, 40), off(9000, 45), off(9000, 60)});
  FullPianoPlan plan = small.plan();
  Played<Tabled> awake(small, plan, kMost);
  plan.silent_j = 1e-7;
  Played<Tabled> tired(small, plan, kMost), lingers(small, plan, kMost), never(small, plan, kMost);
  // The first block in which it sleeps, from now on; `most` if in none.
  const auto falls_asleep = [](Played<Tabled>& p, const Score& s, int most) {
    for (int k = 0; k < most; ++k) {
      p.block(s);
      if (p.piano.asleep()) return k;
    }
    return most;
  };

  // 1. As long as it is told, to the look; and until then nothing is missing.
  awake.piano.linger_for(0.0);
  lingers.piano.linger_for(looks_s), never.piano.linger_for(kForEver);
  CHECK((lingers.piano.asleep() && !never.piano.asleep()));  // before the first note
  tired.block(score), lingers.block(score);
  const int silent = 1 + falls_asleep(tired, score, kMost - 1);
  REQUIRE((silent > 1 && silent < kMost - 8 * every));
  CHECK(1 + falls_asleep(lingers, score, kMost - 1) == silent + kLooks * every);
  CHECK((lingers.piano.books().slept == tired.piano.books().slept && tired.piano.books().slept > 0.0));
  int differ = 0;
  for (int k = 0; k < kMost; ++k) {
    awake.block(score), never.block(score);
    const auto same = [&](const Played<Tabled>& p) {
      const std::span<const double> a = awake.ears.block(k), b = p.ears.block(k);
      return std::equal(a.begin(), a.end(), b.begin());
    };
    differ += !same(never) || (k < silent + kLooks * every && !same(lingers));
  }
  CHECK(differ == 0);
  CHECK((never.ears.slept() == 0 && !never.piano.asleep() && !awake.piano.asleep()));

  // 2. A hammer in between: silence has to come again, and then all of the time.
  std::array<int, 2> fell{};
  for (const bool waits : {false, true}) {
    Played<Tabled> p(small, plan, 0);
    p.piano.linger_for(looks_s);
    for (int k = 0; k < silent + every / 2; ++k) p.block(score);
    CHECK_FALSE(p.piano.asleep());
    const std::int64_t now = p.piano.time();
    const Score more({on(now + 3, 60, 90), off(now + 2000, 60)});
    p.block(more), p.block(more);
    if (!waits) p.piano.linger_for(-1.0);
    fell[at(waits)] = falls_asleep(p, more, 4 * kMost);
  }
  CHECK((fell[0] > 2 * every && fell[1] == fell[0] + kLooks * every));

  // 3. After a clear() and a reset() there is silence, and the time begins.
  Played<Tabled> p(small, plan, 0);
  p.piano.linger_for(looks_s);
  for (const bool anew : {false, true}) {
    for (int k = 0; k < 40; ++k) p.block(score);
    if (anew) {
      p.piano.reset();
    } else {
      p.piano.clear();
    }
    CHECK_FALSE(p.piano.asleep());
    CHECK(p.piano.energy() == 0.0);
    CHECK(falls_asleep(p, Score({}), kMost) == kLooks * every - 1);
    p.piano.reset();
    CHECK_FALSE(p.piano.asleep());
  }

  // 4. Woken at rest: nothing moves, and the next note is a new piano's.
  Played<Tabled> woken(small, plan, 400), fresh(small, plan, 400);
  CHECK(falls_asleep(woken, Score({}), 1) == 0);
  woken.piano.linger_for(kForEver);
  CHECK_FALSE(woken.piano.asleep());
  for (int k = 0; k < 200; ++k) woken.block(Score({}));
  CHECK((!woken.piano.asleep() && woken.ears.slept() == 1 && largest(woken.ears.all()) == 0.0));
  const std::int64_t now = woken.piano.time();
  differ = 0;
  for (int k = 0; k < 100; ++k) {
    woken.block(Score({on(now + 19, 76, 90)})), fresh.block(Score({on(19, 76, 90)}));
    const std::span<const double> a = woken.ears.block(201 + k), b = fresh.ears.block(k);
    differ += !std::equal(a.begin(), a.end(), b.begin());
  }
  CHECK((differ == 0 && largest(fresh.ears.block(50)) > 0.0));

  // 5. After for ever: the whole time from the word on, or none.
  for (const double then : {looks_s, std::numeric_limits<double>::quiet_NaN()}) {
    never.piano.clear();
    never.piano.linger_for(kForEver);
    for (int k = 0; k < 2 * every + every / 2; ++k) never.block(Score({}));
    CHECK_FALSE(never.piano.asleep());
    never.piano.linger_for(then);
    const int after = falls_asleep(never, Score({}), kMost);
    const int least = then == looks_s ? (kLooks - 1) * every : 0;
    CHECK((after >= least && after < least + every));
  }
}

// Claim: "all sound off" silences everything from the block on that it falls into, once, however often it
// is sent; a note behind it in the same block is heard, and sounds as on a new piano; one before it is
// not, and none between two of them. It does so every time, whatever has come since. A clear() between
// two blocks does the same. reset() is a new beginning: the same piece to the bit. Method: the forces
// against those of other pianos.
TEST_CASE("full piano: all sound off, clear and reset", "[full_piano]") {
  const Small small(48000.0);
  constexpr int kOff = 100;
  std::vector<Message> notes = {on(10, 45, 90), on(500, 60, 40), on(kOff * kB + 3, 45, 90)};
  for (int channel = 0; channel < 16; ++channel) {
    Message m = cc(kOff * kB + 7, 120, 0);
    m.bytes[0] = static_cast<std::uint8_t>(0xB0 + channel);
    notes.push_back(m);
  }
  notes.push_back(on(kOff * kB + 11, 76, 90));
  const Score score(notes);
  const FullPianoPlan plan = small.plan();
  Played<Tabled> p(small, plan, 400), fresh(small, plan, 400);
  const int clears = p.ears.clears();
  for (int k = 0; k < 200; ++k) p.block(score);
  CHECK(p.ears.clears() == clears + 1);
  // On a new piano: the keys that are down lift their dampers, so they have to be pressed there as well,
  // but without a sound. The third note's hammer is thrown and taken away again.
  const Score same({on(3, 45, 90), on(3, 60, 90), cc(7, 120, 0), on(11, 76, 90)});
  int differ = 0;
  for (int k = 0; k < 100; ++k) {
    fresh.block(same);
    const std::span<const double> a = p.ears.block(kOff + k), b = fresh.ears.block(k);
    differ += !std::equal(a.begin(), a.end(), b.begin());
  }
  CHECK(differ == 0);
  CHECK(largest(p.ears.block(kOff + 3)) > 0.0);

  // Another one, and in the same block a note and one more.
  const Score again(
      {cc(200 * kB + 2, 120, 0), on(200 * kB + 5, 60, 90), cc(200 * kB + 9, 120, 0), on(210 * kB, 60, 90)});
  CHECK(p.piano.energy() > 0.0);
  for (int k = 0; k < 10; ++k) p.block(again);
  CHECK(p.ears.clears() == clears + 3);
  CHECK(p.piano.energy() == 0.0);
  CHECK(largest(p.ears.block(205)) == 0.0);

  // Between two blocks.
  for (int k = 0; k < 5; ++k) p.block(again);
  CHECK(p.piano.energy() > 0.0);
  p.piano.clear();
  CHECK(p.piano.energy() == 0.0);
  for (int k = 0; k < 20; ++k) p.block(again);
  CHECK((largest(p.ears.block(214)) > 0.0 && largest(p.ears.block(225)) == 0.0));
  CHECK(p.piano.time() == 235 * kB);

  // Two of them with nothing between but the thump of a pedal that lands, which only the case has heard.
  // The pedal stays down.
  const Score thump({cc(236 * kB, 120, 0), cc(238 * kB, 64, 127), cc(290 * kB, 120, 0)});
  const auto case_now = [&] {
    std::array<double, kB> sound{};
    p.piano.knocks().sound(0, p.piano.time() - kB, kB, sound.data());
    return largest(sound);
  };
  const int so_far = p.ears.clears();
  for (int k = 235; k < 290; ++k) p.block(thump);
  CHECK(case_now() > 0.0);
  for (int k = 0; k < 10; ++k) p.block(thump);
  CHECK((case_now() == 0.0 && p.ears.clears() == so_far + 2));

  // From the beginning, dampers and all.
  const std::vector<double> before(p.ears.all().begin(), p.ears.all().begin() + 90 * 768);
  p.piano.reset();
  CHECK((p.piano.time() == 0 && p.ears.blocks() == 0));
  CHECK(p.piano.books().thrown == 0.0);
  for (int k = 0; k < 90; ++k) p.block(score);
  CHECK(std::equal(before.begin(), before.end(), p.ears.all().begin()));
  CHECK(p.ears.wrong() + p.late == 0);
}

// ===========================================================================================================
// What cannot be
// ===========================================================================================================

// Claim: a plan that is none is refused and leaves no piano, which then does nothing; the sources of the
// strings take the bytes that they say; a board of another piano is told apart; and playing allocates
// nothing.
TEST_CASE("full piano: refusals, memory, and nothing allocates", "[full_piano][rt]") {
  const Small small(48000.0);
  const FullPianoPlan good = small.plan();
  Dense on(small);
  Listener ears(0);
  FullPiano<DenseBoard, Listener> piano;

  // 1. Before init() there is nothing to play.
  CHECK_FALSE(piano.ready());
  CHECK((piano.begin(nullptr, 0).units == 0 && piano.next().units == 0 && piano.begin(nullptr, 0).result));
  CHECK((piano.begin(nullptr, 0).beside == 0 && piano.next_beside().units == 0));
  piano.clear(), piano.reset();
  CHECK(piano.energy() == 0.0);
  CHECK(ears.clears() == 0);

  // 2. Plans that are none.
  const auto refused = [&](auto&& change) {
    REQUIRE(piano.init(good, on.board, ears) == Status::ok);
    FullPianoPlan bad = good;
    change(bad);
    CHECK(piano.init(bad, on.board, ears) == Status::invalid_argument);
    CHECK_FALSE(piano.ready());
    CHECK(piano.begin(nullptr, 0).units == 0);
  };
  refused([](FullPianoPlan& p) { p.piano = nullptr; });
  refused([](FullPianoPlan& p) { p.table = nullptr; });
  refused([](FullPianoPlan& p) { p.mics = {}; });
  refused([](FullPianoPlan& p) { p.case_delay = kB - 1; });
  refused([](FullPianoPlan& p) { p.case_spare = -1; });
  refused([](FullPianoPlan& p) { p.rounds.looks = 0; });
  refused([](FullPianoPlan& p) { p.rounds.looks = LoopRounds::kMostLooks + 1; });
  refused([](FullPianoPlan& p) { p.rounds.few = -1; });
  refused([](FullPianoPlan& p) { p.silent_j = -1.0; });
  refused([](FullPianoPlan& p) { p.silent_j = std::numeric_limits<double>::quiet_NaN(); });
  refused([](FullPianoPlan& p) { p.metal = true; });  // without the strings along themselves
  auto other = small_piano(48000.0);
  other->damper_strength = -1.0;
  refused([&](FullPianoPlan& p) { p.piano = other.get(); });
  other = small_piano(48000.0);
  other->keys[60 - 21].present = false;  // so the board has more rows than the piano has strings
  refused([&](FullPianoPlan& p) { p.piano = other.get(); });
  // Ears for another piano.
  struct Others : bdsm::NoEars {
    [[nodiscard]] bool fits(LoopRows rows) const noexcept { return rows.count() == 25; }
  } others;
  FullPiano<DenseBoard, Others> deaf;
  CHECK(deaf.init(good, on.board, others) == Status::invalid_argument);
  CHECK_FALSE(deaf.ready());
  REQUIRE(piano.init(good, on.board, ears) == Status::ok);
  CHECK_FALSE(piano.set_rounds({.looks = 0}));
  CHECK_FALSE(piano.set_rounds({.few = -1}));
  CHECK_FALSE(piano.set_rounds({.few_along = -1}));
  CHECK(piano.set_rounds({.looks = 2}));
  CHECK((piano.key_of(45) == 0 && piano.key_of(93) == 3 && piano.key_of(46) == -1 && piano.key_of(-1) == -1));

  // 3. The strings' sources.
  const std::size_t bytes = LoopSources::required_bytes(*small.spec, small.strings.table);
  bdsm::HeapArena enough(bytes), little(bytes - bdsm::Arena::kMaxAlign);
  LoopSources sources;
  REQUIRE(sources.init(enough, *small.spec, small.strings.table) == Status::ok);
  CHECK(enough.used() == bytes);
  CHECK((sources.keys().size() == 4 && sources.key(0) == 45 - 21 && sources.key(3) == 93 - 21));
  CHECK(sources.init(little, *small.spec, small.strings.table) == Status::out_of_memory);
  CHECK(sources.keys().empty());
  // With the strings along themselves it takes more, and says how much; without, as much as before.
  const std::size_t more = LoopSources::required_bytes(*small.spec, small.strings.table, true);
  bdsm::HeapArena for_all(more);
  CHECK(more > bytes);
  REQUIRE(sources.init(for_all, *small.spec, small.strings.table, true) == Status::ok);
  CHECK(for_all.used() == more);
  for (const bdsm::LoopKeySource& key : sources.keys())
    for (int i = 0; i < key.unisons; ++i)
      CHECK((key.string[at(i)].along != nullptr) == (&key == &sources.keys()[0] || i == 1));
  // With the numbers of their stretch, no more: they stand in the keys.
  CHECK(sources.keys()[0].string[0].stretch_n == 0.0);
  bdsm::HeapArena for_loud(more);
  REQUIRE(sources.init(for_loud, *small.spec, small.strings.table, true, true) == Status::ok);
  CHECK(for_loud.used() == more);
  for (const bdsm::LoopKeySource& key : sources.keys())
    for (int i = 0; i < key.unisons; ++i) {
      const bdsm::LoopStringSource& s = key.string[at(i)];
      // Its steel resists far more than its tension; both are those of piano strings.
      CHECK(s.stretch_n > 50.0 * s.tension_n);
      CHECK((s.tension_n > 300.0 && s.tension_n < 1500.0 && s.length_m > 0.05 && s.length_m < 2.1));
    }
  CHECK(sources.init(for_loud, *small.spec, small.strings.table, false, true) == Status::invalid_argument);
  const auto nobody = piano_of({}, 48000.0);
  CHECK(sources.init(enough, *nobody, small.strings.table) == Status::invalid_argument);

  // 4. Whose board it is.
  const bdsmtest::SmallBlockBoard at_48(48000), at_44(44100);
  CHECK(LoopSources::fits(*small.spec, at_48.loop));
  CHECK_FALSE(LoopSources::fits(*small.spec, at_44.loop));
  CHECK_FALSE(LoopSources::fits(*other, at_48.loop));
  CHECK_FALSE(LoopSources::fits(*piano_of({45, 60, 76, 93, 94}, 48000.0), at_48.loop));

  // 5. Nothing allocates, whatever happens.
  FullPianoPlan sleepy = good;
  sleepy.silent_j = 1.0;  // so it sleeps as soon as no hammer is near
  Played<Tabled> p(small, sleepy, 0, 3);
  std::vector<std::vector<bdsm::TimedMidi>> messages;
  const Score score = a_short_piece();
  for (int k = 0; k < kBlocks; ++k) messages.push_back(score.in(k * kB, kB));
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  for (int k = 0; k < kBlocks; ++k) {
    const std::vector<bdsm::TimedMidi>& now = messages[at(k)];
    p.piano.play(now.data(), static_cast<int>(now.size()));
    if (k == 300) p.piano.clear();
    if (k == 500) (void)p.piano.set_rounds({.asks = Asks::all, .looks = 2});
  }
  const std::int64_t slept = p.ears.slept();
  p.piano.reset();
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
  CHECK(slept > 100);
  CHECK(p.ears.wrong() == 0);
}

}  // namespace
