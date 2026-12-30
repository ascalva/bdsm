#pragma once
// -- Junctions / LoopString: a string of the piano on the full soundboard, block after block ----------------
// OBJECT:    one string that no hammer is near, in both directions of its motion, in the words of the
//            loop's contract (loop_contract.hpp): what it will pull on its two rows in the coming 32
//            samples (pull), what it pulls otherwise than the board's loop reckons (ask), the moves of
//            its rows taken into its motion (take), and what it does between two blocks: its damper
//            presses harder or less, it goes on by other partials, it falls asleep (turn, change).
// INVARIANT: its motion is that of the engine's own string, stepped 32 times under the very moves that its
//            rows have made, to rounding, whatever its felt does and whoever was asked; r + z * d + dr,
//            dr as it says it for these moves, is what it has pulled on its rows meanwhile; falling
//            asleep only takes energy away; no function on the audio path allocates, locks or calls the
//            system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_loop_string.cpp (pulls and motion against a walk through the block by small
//            steps, in every form, asked and not; the energy; sleep and waking; the refusals);
//            test_loop_strings.cpp (all strings of a small piano against the engine's); static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       loop_contract.hpp (the letters a, d, e, r, z and dr, and the order of a block);
//            loop_strings.hpp (all strings together, and who is asked); resonators/pair_string.hpp,
//            pair_damper.hpp and own_partials.hpp (the passes); resonators/pair_body.hpp (the string
//            itself).
//
// The string hangs with its end on the bridge, and its end has a place u and a speed v in each direction.
// In a block the row changes that speed by d(m) in sample m. All else that acts on the string is its
// damper's felt, which presses with a strength c [kg/s] that stands still through a block. (A string that
// a hammer is near belongs to its key: loop_key.hpp.)
//
// What it pulls. If the row kept its speed, the string would pull on it in sample m
//
//   r(m) = p(m) + K (u + (m T + T / 2) v)
//
// p what its partials push on the row, K the spring that its end is held by (tension over length), and in
// the brackets the row's place in the middle of the sample. pull() finds this from the state at the
// block's start. To a move the string answers by z: in the same sample by its end's mass and spring,
// later by what its partials send back:
//
//   z(0) = Z,   z(l) = h(l) + K T l          (pair_body.hpp has Z, the passes' tables have h)
//
// By which partials it goes. A free string's partials are independent of each other. A felt ties them
// together. There are three ways through a block:
//
//   form      the string            its passes                              a partial and direction
//                                                                           takes, in cycles a sample
//   free      no felt touches it    head and tail by its free partials      1.0
//   pressed   under a felt          small steps, the felt's pull in each:   about twice that for each
//                                   once in pull() and once in take()       of the two
//   own       under a felt at rest  head and tail by the partials that      1.1
//                                   string and felt have together
//
// The third is only possible with the felt's full strength and has other coordinates; the change to them
// and back takes as long as some blocks. So a string waits a little after its damper has come to rest,
// and all strings of a pedal go over one after the other. loop_strings.hpp says who goes when
// (set_turns).
//
// It goes by its own law. The board closes its loop for all 32 samples at once. When it has done so for
// the last time, the moves d stand, and the string takes them as they are, with its felt as strong as it
// is in this block. Its motion at the block's end is therefore that of a string whose end has moved just
// so, and no felt hears of a move late. By free partials or by own ones that is one pass. Under a felt
// that presses with any other strength the string goes through the block a second time, now with the moves
// in its small steps (pair_damper.hpp, "press() with moves"): when it went through it in pull(), nobody
// knew them yet.
//
// What the board does not hear. To close its loop the board needs an answer from every string, and it has
// two to choose from, z for strings whose dampers are up and z for strings whose dampers are down. Often
// neither is this string's: its felt presses with half the strength, or it is held down while all others
// are damped. Let y be its own answer. Then it pulls r + y * d, which is more than the board reckons with
// by
//
//   dr = (y - z) * d
//
// ask() works out dr for moves d' that somebody has in mind. Once the board knows it, it closes its loop
// again, and what it still does not know is (y - z) * (d - d'), which is next to nothing. If nobody asks,
// it is all of dr.
//
// Even that is little, for two reasons. A bridge is hard to move: what its moves add to a string's pull is
// 2 to 6 % of it, from one piece of music to another. And y and z differ only by what a felt does. A move
// has to run along the string to the damper, which sits near the other end, and back again, before the
// bridge can feel that the felt there is not as the board believes. On a grand this takes longer than a
// block for all strings but the shortest ones that have a damper. What is back sooner are forerunners, the
// highest partials, which run fastest along a stiff string. So at any one lag y and z are less than 1 % of
// Z apart up to E4 and less than 4 % up to C6; only at the last damper, F6, it is 21 %. Whatever comes
// back after the block's end is in the string's motion, and with it in the next r. loop_strings.hpp ("Who
// is asked") has what becomes of all this in the sound.
//
// What asking costs. By its free partials or its own ones the string's answer y is known, and dr is a
// short sum. Under a felt of any other strength nobody knows it beforehand. There the string goes through
// the block with the moves d' in its small steps, which is as much work as pull() was.
//
// Sleep. While the end moves with v, the motion with the least energy that the string can have is to
// stand still in the room, straight between its ends: seen from the end, partial n then has the place 0
// and the speed -(M_n / m_n) v. A string whose motion holds less than kSilent joules beyond that is taken
// to be in that state, and sleeps. What it pushes is then known by heart, a row of numbers times v. When
// the block is over it asks how much its row's moves can have brought it at most. If that is less than
// kSilent, it sleeps on, and has cost next to nothing. If not, it goes through the block from standing
// still, and nothing of the block is lost. kSilent is 1e-20 J; the softest blow of a hammer brings a
// string some 1e-4.
//
// Not here: hammers; who is regular and who is asked; how hard a damper presses, and when it moves.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/junctions/pair_damper.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/own_partials.hpp"
#include "bdsm/resonators/pair_body.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/resonators/pair_string.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

/// A string's two lines of an array [row][32]: up and down, and across.
using LoopLines = std::array<double*, kPairDirections>;
/// The same, to read.
using LoopLinesIn = std::array<const double*, kPairDirections>;

/// What a string has to know at a block's end of the blocks to come, beside how hard its damper will
/// press.
struct LoopOutlook {
  /// The loop of the block that is over. The next block's is most likely the same one.
  LoopDampers loop = LoopDampers::down;
  bool lifting = false;  ///< a pedal is on its way that will lift the dampers: nobody goes over now
  int warned = 0;        ///< for how many blocks that has been known: who comes back when
  bool look = false;     ///< whether this string is to see if it may sleep
};

/// One string of the piano in the closed loop: the overview at the top of this file.
///
/// Life cycle: init from an arena, build from the two prepared strings that stand for its directions,
/// then block after block. In a block: pull (at the end of the block before, or again after change), then
/// ask as often as somebody wants to know, then take, then turn. It starts asleep, its ends at rest.
///
/// It owns no memory: its arrays are views of the arena, which must outlive it. One thread at a time, any
/// one. It must not move once it is built.
class LoopString {
 public:
  /// By which partials and passes it goes (the overview).
  enum class Form : std::uint8_t { free, pressed, own };

  /// What a string holds when it is taken to stand still [J].
  static constexpr double kSilent = 1e-20;
  /// Most partials that a string may have: the change to its own ones needs room on the stack.
  static constexpr int kMostPartials = 256;
  /// Blocks that a string waits at least after its damper has come to rest, for a pedal may bounce,
  static constexpr int kWait = 2;
  /// and in how many blocks after that all strings of a pedal go over to their own partials.
  static constexpr int kSpread = 10;

  /// An uninitialized string (partials() 0) until init.
  LoopString() noexcept = default;
  /// Not copyable: a copy would be a second view of the same storage.
  LoopString(const LoopString&) = delete;
  LoopString& operator=(const LoopString&) = delete;

  // ------------------------------------------------------------------------------------------------
  // Plan time
  // ------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly) for a string of `partials` partials that takes `steps` small steps
  /// a sample and has a damper or not; 0 for what init() refuses.
  [[nodiscard]] static std::size_t required_bytes(int partials, int steps, bool damped) noexcept;
  /// Numbers of scratch that build() needs for such a string.
  [[nodiscard]] static std::size_t scratch(int partials) noexcept { return OwnPartials::scratch(partials); }

  /// Carves the tables and the motion from the arena. invalid_argument for partials outside 1 to
  /// kMostPartials or steps outside 1 to kMaxTouchSteps (the arena untouched), out_of_memory if they do
  /// not fit; after a failure the string is uninitialized. Plan time.
  Status init(Arena& arena, int partials, int steps, bool damped) noexcept;
  /// Makes the tables of the string whose directions are `up` and `across` (PairBody::build says what
  /// they must have in common), for samples of `sample_s` seconds and a damper whose strength at rest is
  /// `full` [kg/s]. scratch: scratch(partials()) numbers. Then clear().
  ///
  /// invalid_argument for strings that do not fit, for a `full` that is not above 0 and finite where
  /// there is a damper, for a felt with other points than the tables take, and for too little scratch;
  /// the string must then be built again before it is used. Plan time: some milliseconds a string.
  Status build(const CBString<double>& up, const CBString<double>& across, double sample_s, double full,
               std::span<la::Dd> scratch) noexcept;

  /// z(l), l = 0 .. 31 [N s/m]: how it answers when loop `which` holds, both directions alike.
  void answers(LoopDampers which, double* z) const noexcept;
  /// h(l), the part of it that the partials push; h(0) = 0.
  [[nodiscard]] const std::array<double, kLoopBlock>& loop_answers(LoopDampers which) const noexcept
      BDSM_NONBLOCKING {
    return damped_ && which == LoopDampers::down ? own_.answers() : free_.answers();
  }
  /// In which of the kSpread blocks it goes over to its own partials, and after how many blocks of
  /// warning it comes back from them, both counted from 0. Plan time, or between two blocks.
  void set_turns(int goes_over, int comes_back) noexcept BDSM_NONBLOCKING {
    goes_over_ = goes_over;
    comes_back_ = comes_back;
  }

  // ------------------------------------------------------------------------------------------------
  // The audio path: a block
  // ------------------------------------------------------------------------------------------------
  // r, d and dr are the string's two lines in the contract's arrays, 32 numbers each.

  /// Whether it has said what it will pull in the coming block, and that still holds if its damper
  /// presses with `strength` [kg/s] and the board closes `loop`. If not: change(), then pull().
  [[nodiscard]] bool stands(double strength, LoopDampers loop) const noexcept BDSM_NONBLOCKING {
    return said_ && strength == strength_ &&
           (loop == said_for_ || !damped_ || (!asleep_ && form_ != Form::own));
  }
  /// Between turn() and the block: its damper presses with `strength` [kg/s] after all, and the board
  /// closes `loop`. `lifting` as in LoopOutlook.
  void change(double strength, LoopDampers loop, bool lifting) noexcept BDSM_NONBLOCKING;

  /// What it will pull in the coming block if its rows keep their speeds, into r [N].
  void pull(const LoopLines& r) noexcept BDSM_NONBLOCKING;
  /// Whether pull() goes through small steps. Two such strings are faster together: the other pull().
  [[nodiscard]] bool steps_through() const noexcept BDSM_NONBLOCKING {
    return form_ == Form::pressed && !asleep_;
  }
  /// a.pull(r_a) and b.pull(r_b) for two strings that step through, a sample of each in turn
  /// (pair_damper.hpp, "Two strings in turn"). The same bits.
  static void pull(LoopString& a, const LoopLines& r_a, LoopString& b,
                   const LoopLines& r_b) noexcept BDSM_NONBLOCKING;

  /// What it pulls beyond r + z * d under the moves d, if the board closes `loop`, into dr [N]. r is what
  /// pull() has said. It may be asked as often as somebody likes between pull() and take(), and its motion
  /// does not depend on it.
  void ask(LoopDampers loop, const LoopLinesIn& d, const LoopLinesIn& r,
           const LoopLines& dr) noexcept BDSM_NONBLOCKING;

  /// The block is over: its motion and its ends' under the last moves d [m/s] (the overview, "It goes by
  /// its own law").
  void take(const LoopLinesIn& d) noexcept BDSM_NONBLOCKING;
  /// Between two blocks: its damper will press with `strength` [kg/s], as far as is known. By which
  /// partials it goes on, and whether it falls asleep.
  void turn(double strength, const LoopOutlook& next) noexcept BDSM_NONBLOCKING;

  /// At rest, asleep, its ends in place, as clear() of the contract asks.
  void clear() noexcept BDSM_NONBLOCKING;

  // ------------------------------------------------------------------------------------------------
  // While a hammer is near: for its key (loop_key.hpp), which has its motion then
  // ------------------------------------------------------------------------------------------------

  /// It has said what it will pull in the coming block, by the motion that it has now.
  [[nodiscard]] bool said() const noexcept BDSM_NONBLOCKING { return said_; }
  /// Where its end in a direction is in the middle of sample m of the coming block if its row keeps its
  /// speed [m]: what the end's spring pulls by, the K term of the overview's r(m).
  [[nodiscard]] double middle(int direction, int m) const noexcept BDSM_NONBLOCKING {
    return fmadd(sample_ * (m + 0.5), speed(direction), place(direction));
  }
  /// The block is over: its ends go along with the moves d, and nothing else of it does. set_state()
  /// gives it its motion again.
  void follow(const LoopLinesIn& d) noexcept BDSM_NONBLOCKING;

  /// Has the numbers fetched that its next take() and pull() will read: for whoever is busy with another
  /// string meanwhile. Since its last visit the whole soundboard has been through the caches.
  void fetch() const noexcept BDSM_NONBLOCKING;

  // ------------------------------------------------------------------------------------------------
  // Queries, between two blocks
  // ------------------------------------------------------------------------------------------------

  /// What it holds in one direction (0 up and down, 1 across), its end's part included [J]. O(partials),
  /// and O(partials^2) by its own ones.
  [[nodiscard]] double energy(int direction) const noexcept;
  /// What it holds in both directions together [J], or a number above it by its own partials
  /// (own_partials.hpp, "Energy"): for whoever wants to know if a piano has become silent. O(partials);
  /// O(1) while it sleeps.
  [[nodiscard]] double energy_at_most() const noexcept BDSM_NONBLOCKING;
  /// Its motion by its free partials, whatever its form: into state [pair_state_size(partials())].
  void free_state(double* state) const noexcept BDSM_NONBLOCKING;
  /// Between take() and turn(): that motion itself, for whoever has something to change in it; nullptr if it
  /// sleeps or goes by its own partials.
  [[nodiscard]] double* free_motion() noexcept BDSM_NONBLOCKING {
    return asleep_ || form_ == Form::own ? nullptr : state_.data();
  }
  /// Puts it into motion: `state` by its free partials, its ends at `place` [m] with `speed` [m/s]. It is
  /// awake then, under the strength it had, and has to pull anew.
  void set_state(const double* state, const std::array<double, kPairDirections>& place,
                 const std::array<double, kPairDirections>& speed) noexcept BDSM_NONBLOCKING;

  /// Its end's place in a direction [m],
  [[nodiscard]] double place(int direction) const noexcept BDSM_NONBLOCKING {
    return place_[static_cast<std::size_t>(direction)];
  }
  /// and its speed [m/s].
  [[nodiscard]] double speed(int direction) const noexcept BDSM_NONBLOCKING {
    return speed_[static_cast<std::size_t>(direction)];
  }
  /// The coefficient with which its damper presses in the block that is coming or under way [kg/s],
  [[nodiscard]] double strength() const noexcept BDSM_NONBLOCKING { return strength_; }
  /// and that at rest.
  [[nodiscard]] double full() const noexcept BDSM_NONBLOCKING { return full_; }
  /// It has a damper.
  [[nodiscard]] bool damped() const noexcept BDSM_NONBLOCKING { return damped_; }
  /// It sleeps.
  [[nodiscard]] bool asleep() const noexcept BDSM_NONBLOCKING { return asleep_; }
  /// By which partials and passes it goes; while it sleeps, how it would go on.
  [[nodiscard]] Form form() const noexcept BDSM_NONBLOCKING { return form_; }
  /// The string's numbers,
  [[nodiscard]] const PairBody& body() const noexcept BDSM_NONBLOCKING { return body_; }
  /// and its damper's felt: without points if it has none.
  [[nodiscard]] const PairDamper<kLoopBlock>& felt() const noexcept BDSM_NONBLOCKING { return felt_; }
  /// The number of its partials (0 until init).
  [[nodiscard]] int partials() const noexcept BDSM_NONBLOCKING { return partials_; }
  /// Its small steps in a sample.
  [[nodiscard]] int steps() const noexcept BDSM_NONBLOCKING { return steps_; }

 private:
  static constexpr int kB = kLoopBlock;       ///< samples in a block
  static constexpr int kD = kPairDirections;  ///< directions
  static constexpr int kStills = 2;           ///< by free partials [0], by own ones [1]
  using Ends = std::array<double, kD>;        ///< a number for each direction
  using Block = std::array<double, kD * kB>;  ///< for each sample and direction: up, across, up, ...
  using Lines = std::array<double, kB>;       ///< a number for each sample
  /// Numbers for the pulls of a felt in a block, at the most steps that a string can take.
  static constexpr std::size_t kMostPulls = PairPulls::size(kMaxTouchSteps * kB);

  // ------------------------------------------------------------------------------------------------
  // The parts of a block
  // ------------------------------------------------------------------------------------------------

  /// Room for the pulls of a felt in a block.
  using Pulls = std::array<double, kMostPulls>;
  /// The two lines of its moves as its passes want them.
  [[nodiscard]] static Block in_turn(const LoopLinesIn& d) noexcept BDSM_NONBLOCKING;
  /// What small steps have to know of this string to take it from state_ to next_ on rows that keep their
  /// speeds (or move, if the caller adds how): what its partials push is added to `pushes`.
  [[nodiscard]] PairDamper<kB>::Block through(Block& pushes, Pulls& room) noexcept BDSM_NONBLOCKING;
  /// Takes it through the block by small steps under these moves of its rows, from state_ to next_: what
  /// its partials push is added to `pushes`.
  void go_under_felt(const Block& moves, Block& pushes) noexcept BDSM_NONBLOCKING;
  /// r from what the partials push: the ends' spring goes on top.
  void say(const Block& pushes, const LoopLines& r) const noexcept BDSM_NONBLOCKING;
  /// The ends go along with the block's moves.
  void move_ends(const Block& moves) noexcept BDSM_NONBLOCKING;
  /// Whether moves that change the ends' speeds from `speed` by `moves` can bring a string at rest more
  /// than kSilent.
  [[nodiscard]] bool reaches(const Ends& speed, const Block& moves) const noexcept BDSM_NONBLOCKING;

  // ------------------------------------------------------------------------------------------------
  // The forms
  // ------------------------------------------------------------------------------------------------

  /// How it goes on if it wakes: there is no motion to be carried over, so it goes at once by the
  /// partials that suit its damper. While a pedal is about to lift the dampers that is not by its own
  /// ones: all strings wake together, and would have to come back from them together.
  [[nodiscard]] Form asleep_form(LoopDampers loop, bool lifting) const noexcept BDSM_NONBLOCKING {
    if (!(strength_ > 0.0)) return Form::free;
    return strength_ == full_ && loop == LoopDampers::down && !lifting ? Form::own : Form::pressed;
  }
  /// From its free partials to its own ones, and back.
  void enter_own() noexcept BDSM_NONBLOCKING;
  void leave_own() noexcept BDSM_NONBLOCKING;  ///< see above
  /// The motion of a string that stands still in the room while its ends move with `speed`, into the
  /// state.
  void stand_still(const Ends& speed) noexcept BDSM_NONBLOCKING;
  /// What it holds beyond that motion, both directions together [J]; by its own partials a bound of it.
  /// It stops as soon as that is more than kSilent.
  [[nodiscard]] double beyond_rest() const noexcept BDSM_NONBLOCKING;

  // ------------------------------------------------------------------------------------------------
  // Plan time
  // ------------------------------------------------------------------------------------------------

  /// What a string that stands still pushes while its ends move at 1 m/s, by the partials of `table`.
  static Lines still_push(const PairString<kB>& table, const double* state) noexcept;

  // -- The numbers ----------------------------------------------------------------------------------
  PairBody body_;                                   ///< the string
  PairString<kB> free_;                             ///< its passes by its free partials,
  PairString<kB> own_;                              ///< and by those that it has with its felt at rest
  PairDamper<kB> felt_;                             ///< the small steps under its felt
  OwnPartials shape_;                               ///< the change from free partials to own ones
  std::array<std::span<double>, kStills> still_{};  ///< standing still, the ends at 1 m/s: the state
  std::array<Lines, kStills> still_push_{};         ///< and what it pushes then [N s/m]
  double sample_ = 0.0;                             ///< T [s]
  double full_ = 0.0;                               ///< full()
  double moving_ = 0.0;  ///< sum M_n^2 / m_n [kg]: twice what a move of 1 m/s gives the partials
  int partials_ = 0;     ///< partials()
  int steps_ = 1;        ///< steps()
  int goes_over_ = 0;    ///< set_turns()
  int comes_back_ = 0;   ///< likewise
  bool damped_ = false;  ///< damped()

  // -- The motion -----------------------------------------------------------------------------------
  /// At the block's start, laid out as pair_state.hpp says: own partials in Form::own, else free ones.
  std::span<double> state_;
  /// At the block's end, where through_ says so; else room to work in. Only a string with a damper has
  /// it.
  std::span<double> next_;
  Ends place_{};                              ///< the ends' places at the block's start [m],
  Ends place_rest_{};                         ///< what the rounding of the last addition to them left,
  Ends speed_{};                              ///< and their speeds [m/s]
  double strength_ = 0.0;                     ///< strength()
  int resting_ = 0;                           ///< for how many blocks its damper has been at rest on it
  LoopDampers said_for_ = LoopDampers::down;  ///< the loop that was expected when it said what it pulls
  Form form_ = Form::free;                    ///< form()
  bool asleep_ = true;                        ///< asleep(); state_ has no meaning then
  /// next_ has the string at the block's end as it goes by itself, on rows that keep their speeds: from
  /// pull() by small steps.
  bool through_ = false;
  bool said_ = false;  ///< it has said what it will pull from the motion that it has now
};

}  // namespace bdsm
