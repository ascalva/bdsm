#pragma once
// -- Junctions / LoopKey: a struck key of the piano on the full soundboard, block after block ---------------
// OBJECT:    one key while its hammer is near its strings, in the words of the loop's contract
//            (loop_contract.hpp): the hammer, its felts, the key's one to three strings in both
//            directions of their motion, their damper. What all that pulls on the key's rows in 32
//            samples beyond what the board's loop reckons (ask), the block's last moves taken into the
//            motion (take), and the strings' way over from the calm ones and back to them (go_in, leave).
// INVARIANT: what the key has pulled in a block is what the board was told, r + z * d + dr, to rounding,
//            whatever hammer and damper did; under the moves that it was asked with it is the engine's
//            own struck key (block_key.hpp), with every blow at its own sample; asked again with the same
//            moves it says the same; no felt pulls, and each takes energy or none; no function on the
//            audio path allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_loop_key.cpp (a small piano with hammers on a board that is solved exactly,
//            against the same keys, strings and board solved sample by sample; the key's own answers and
//            without them; the energy; refusals); static: BDSM_NONBLOCKING, by -Werror=function-effects
//            in the tests wherever the compiler has it.
// SEE:       block_key.hpp (hammer, felts and strings, small step by small step: its overview tells what
//            a blow is); loop_contract.hpp (the letters a, d, e, r, z and dr, and the order of a block);
//            loop_string.hpp (the strings while no hammer is near); loop_strings.hpp (who throws the
//            hammers, and the lists on which a struck key stands).
//
// A hammer squeezes its felt on the strings for a few thousandths of a second. How hard it pushes follows
// from where the strings are at that moment, so nothing of a blow is known beforehand, and the board's
// loop, which reckons with strings that answer like a row of fixed numbers, knows nothing of it. A struck
// key is therefore irregular from the block in which its hammer is thrown to the one in which it is
// caught: the board says how the key's rows move, the key goes through the block sample by sample under
// these moves, and says what it pulls beyond r + z * d. The board closes its loop again with that. How
// often the two go back and forth is not decided here.
//
// What it pulls. block_key.hpp follows what the key's strings push on their rows, w_q(m) on row q in
// sample m: with it goes all that hammer and damper have done to them so far, and all moves of the row
// before m. The board reckons with p_q + h * d_q instead, where p is that part of r which the partials
// push and h is that part of z (loop_string.hpp has both sums). The rest of r and z, the end's mass and
// its spring, is the same for every string, struck or not. So
//
//   dr_q(m) = w_q(m) - (p_q(m) + sum_l h(l) d_q(m - l))
//
// r may be what the strings said while they were still calm; it only has to be what the board was given.
//
// A key feels itself. When a hammer pushes its string, the string pulls on the bridge a little later, the
// bridge gives way, and the string feels that. If the key only had the moves of the board's last closing,
// it would feel its own push only after the next one, and it would take many rounds until both agree. But
// for a key's few rows the board can say beforehand how they answer, its loop closed. Let L_ij(l) be the
// change of d_i, l samples after row j has pulled one newton more. Then, with what has been told of the
// key itself taken away from the moves that the board gives,
//
//   d_i(m) = (d_i(m) as given - sum_j sum_l L_ij(l) dr_j(m - l), dr as it was last told)
//            + sum_j sum_l L_ij(l) dr_j(m - l), dr as it now comes out
//
// and the second sum grows as the key goes from sample to sample. So a key that is struck alone is right
// at once. What it does not know in time is what other irregular rows do at the same moment: that comes
// with the next closing. set_local() brings the numbers L, one set for each of the board's two loops.
// Without them a key takes the moves as they are.
//
// After the last closing. The board's moves may then still differ a little from those with which the key
// has gone through the block. A calm string goes through it anew (loop_string.hpp, "It goes by its own
// law"). For a struck key that would be as much work as being asked once more. So it does something
// simpler: it pulls what the board was told. The hammer's pushes and the felt's pulls stay what they
// were, and the strings take the difference of the moves as the loop reckons it. With the loop "up" that
// is what a free string does by itself. With the loop "down" a damper rests on the string in the board's
// reckoning, so what a resting felt would have pulled against the difference is given to the string as
// well (BlockKey::pull_more). Finally the distances between hammer and strings take in how much farther
// the strings have got by all that (BlockKey::realign). They stay distances; only the force of the felt is
// that of a motion which was off by a hair.
//
// In and out. A string has two kinds of tables, one for long calm and one for the neighborhood of a
// hammer. go_in() is for the start of the block in which the first hammer flies: the strings' motion goes
// over, and the key runs through the samples before the blow like any other string under its damper. The
// ends' places and speeds stay with the calm string objects all the time. When the hammer has been caught
// and the block is over, leave() brings the motion back.
//
//   go_in, or open     the block's start: r (go_in leaves the r that the calm strings have said)
//   ask                once or more: dr
//   take               the last moves into the motion
//   near               the hammer is still under way: open() for the next block; else leave()
//
// Up to kMostThrows hammers may fly in one block, each at its own sample. A new blow takes the hammer
// from wherever it is. In the sample of a blow the damper lifts, and it stays up for the rest of the
// block.
//
// Not here: how fast a hammer flies when a key is pressed; the knocks of key and hammer in the case
// (each catch is told, with its energy); who else is asked, and how often.

#include <array>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/junctions/block_key.hpp"
#include "bdsm/junctions/contact.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/junctions/loop_string.hpp"
#include "bdsm/resonators/block_touch.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

// ===========================================================================================================
// What a key is made from
// ===========================================================================================================

/// One string of a key.
struct LoopStringSource {
  /// The string prepared for each of its directions, up and across, with its damper's points if it has
  /// one (PairBody::build says what the two must have in common).
  std::array<const CBString<double>*, kPairDirections> direction{};
  double damper = 0.0;  ///< the strength of its damper when it rests on it [kg/s]; 0: it has none
  /// The string prepared for its own direction, along (resonators/string_along.hpp): by it the string holds
  /// the bridge. Several strings of a key may be one here, on the row of the one that has it. nullptr: this
  /// string does nothing in that direction.
  const CBString<double>* along = nullptr;
  // What its stretch needs (loud_string.hpp), if it is to have one when it is loud:
  double stretch_n = 0.0;  ///< by how much more it is pulled when it is stretched, E A - T0 [N]; 0: never
  double tension_n = 0.0;  ///< T0, the tension that it is tuned with [N]
  double length_m = 0.0;   ///< L, its speaking length [m]
};

/// The hammer of a key.
struct LoopHammerSource {
  int port = -1;         ///< the strings' interior port at which it strikes; -1: the key has no hammer
  double y0 = 0.0;       ///< the speed that a force of 1 N gives it in a small step [m/(N s)]
  ContactLaw felt;       ///< its felt,
  ContactLaw soft;       ///< and the side of it that the una corda pedal turns to the strings
  double catch_m = 0.0;  ///< it is caught on its way back when all its felts are open by so much [m]
  /// Per string: the felt's compression when hammer and string are at rest [m], negative for a gap. Only
  /// how much the strings differ in it matters: a hammer reaches some of them earlier.
  std::array<double, kLoopUnison> gap_m{};
  /// Per string and direction: how fast the felt closes per speed of the strike point (block_key.hpp's
  /// a).
  std::array<std::array<double, kPairDirections>, kLoopUnison> share{};
};

/// One key: its strings from the one nearest the bass on, and its hammer.
struct LoopKeySource {
  int unisons = 0;                                     ///< how many strings it has, 1 to kLoopUnison
  std::array<LoopStringSource, kLoopUnison> string{};  ///< the first `unisons` of them count
  int steps = 1;                                       ///< small steps that a sample has for them
  LoopHammerSource hammer;                             ///< its hammer, if it has one
};

// ===========================================================================================================
// LoopKey
// ===========================================================================================================

/// One struck key in the closed loop: the overview at the top of this file.
///
/// Life cycle: init from an arena, build from the key's source and its calm strings, which must outlive
/// it and must not move; set_local if there is a board. Then, block after block, as the overview's table
/// says.
///
/// Its rows are counted string by string, up and across of each: row q is direction q % 2 of string q /
/// 2. The arrays d, r and dr are the contract's whole ones, [row][32]; it reads and writes its own lines.
///
/// It owns no memory: its arrays are views of the arena. One thread at a time, any one.
class LoopKey {
 public:
  /// Hammer, felts and strings, small step by small step.
  using Spine = BlockKey<kLoopBlock>;
  /// Most rows of a key.
  static constexpr int kRows = kLoopUnison * kPairDirections;
  /// Most hammers thrown in one block.
  static constexpr int kMostThrows = 4;

  /// A blow: when in the block, how fast, and with which side of the felt.
  struct Throw {
    int sample = 0;          ///< before which sample the hammer is thrown, 0 to 31
    double speed = 0.0;      ///< with which speed [m/s], > 0
    bool una_corda = false;  ///< the pedal has shifted the hammer: it misses the first of several strings
  };
  /// A hammer that was caught on its way back.
  struct Catch {
    int sample = 0;       ///< after which sample of the block
    double energy = 0.0;  ///< the energy that it still had [J]
  };

  /// Without strings until init.
  LoopKey() noexcept = default;
  /// Not copyable: a copy would be a second view of the same storage.
  LoopKey(const LoopKey&) = delete;
  LoopKey& operator=(const LoopKey&) = delete;

  // ------------------------------------------------------------------------------------------------
  // Plan time
  // ------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly); 0 for a key without a hammer and for what init() refuses.
  [[nodiscard]] static std::size_t required_bytes(const LoopKeySource& key) noexcept;
  /// Carves everything from the arena. invalid_argument, the arena untouched, for a key without a hammer,
  /// without strings or with more than kLoopUnison, for a string without its two directions, and for
  /// sizes that BlockKey::init refuses; out_of_memory if it does not fit. Plan time.
  Status init(Arena& arena, const LoopKeySource& key) noexcept;
  /// Makes the tables. string[i] is the key's string i, built from the same source; row[q] is the number
  /// of its row q in the contract's arrays; sample_s: a sample [s]. The hammer is at rest, no answers of
  /// a board are known. invalid_argument for a key that init() was not made for, laws that are not
  /// valid(), a catch_m or a gap that is not finite, and what BlockKey::build refuses. Plan time.
  Status build(const LoopKeySource& key, const std::array<LoopString*, kLoopUnison>& string,
               const std::array<int, kRows>& row, double sample_s) noexcept;
  /// The contract's: L for the board's loop `which`, answers[i][j][l], rows() x rows() x 32 numbers
  /// [m/(N s)] (BoardInLoop's local()); nullptr: they are not known. Plan time.
  void set_local(LoopDampers which, const double* answers) noexcept;

  // ------------------------------------------------------------------------------------------------
  // The audio path: a block
  // ------------------------------------------------------------------------------------------------

  /// At a block's start, all hammers away: the strings come over from the calm ones, their damper
  /// pressing with `share` of its full strength. r stays what they have said; those that have not said it
  /// do so now.
  void go_in(double share, double* r) noexcept BDSM_NONBLOCKING;
  /// At the start of the next block, the hammer still near: r, what the strings pull if neither the
  /// hammer nor the damper, which presses with `share`, does anything and the rows keep their speeds. It
  /// may be called again before the block's first ask(), with another share.
  void open(double share, double* r) noexcept BDSM_NONBLOCKING;
  /// The block under the moves d, with these blows, in the order of their samples: dr. From then on the
  /// key counts as asked with these moves, until take(). If it is asked again, dr must be what the board
  /// has been told since, the numbers of the last time.
  void ask(LoopDampers loop, std::span<const Throw> throws, const double* d, const double* r,
           double* dr) noexcept BDSM_NONBLOCKING;
  /// The block is over: its last moves d into the motion and the ends' (the overview, "After the last
  /// closing"). `loop` is the loop that the board has closed. The key has been asked at least once: it is
  /// ask() that goes through the block.
  void take(LoopDampers loop, const double* d) noexcept BDSM_NONBLOCKING;
  /// Between take() and open() or leave(): string i has the motion `state` instead, by its free partials and
  /// laid out as pair_state.hpp says. Where that moves its strike point, the felt goes along. For what a
  /// block has done to the string beside hammer and damper: its stretch (loud_key.hpp).
  void give(int i, const double* state) noexcept BDSM_NONBLOCKING;
  /// Between two blocks: a hammer is on its way, to the strings or back.
  [[nodiscard]] bool near() const noexcept BDSM_NONBLOCKING { return spine_.thrown(); }
  /// Between two blocks: the calm strings have the motion again. They have to turn() and pull() anew.
  void leave() noexcept BDSM_NONBLOCKING;

  /// The hammer stops where it is and is forgotten, and so is the strings' motion.
  void clear() noexcept BDSM_NONBLOCKING;

  // ------------------------------------------------------------------------------------------------
  // Queries
  // ------------------------------------------------------------------------------------------------

  /// How many rows it has; 0 until init.
  [[nodiscard]] int rows() const noexcept BDSM_NONBLOCKING { return strings_ * kD; }
  /// The hammers caught in the block that was asked last, in their order. Valid until the next ask().
  [[nodiscard]] std::span<const Catch> catches() const noexcept BDSM_NONBLOCKING {
    return std::span<const Catch>(caught_).first(static_cast<std::size_t>(catches_));
  }
  /// What the throws of that block have brought into the key [J].
  [[nodiscard]] double brought() const noexcept BDSM_NONBLOCKING { return brought_; }
  /// From ask() to take(): the moves of row q with which the key has gone through the block, what it pulls
  /// itself in them [m/s]: 32 numbers.
  [[nodiscard]] const double* moves(int q) const noexcept BDSM_NONBLOCKING { return moves_[at(q)].data(); }
  /// Likewise: the mean force of the hammer's felt on string i in each sample [N].
  [[nodiscard]] const double* felt_force(int i) const noexcept BDSM_NONBLOCKING {
    return force_[at(i)].data();
  }
  /// Between two blocks, from go_in() to leave(): what strings, hammer and felts hold [J].
  [[nodiscard]] double energy() const noexcept;
  /// Likewise: the motion of string i, laid out as pair_state.hpp says, into state[pair_state_size()].
  void free_state(int i, double* state) const noexcept BDSM_NONBLOCKING;
  /// Hammer, felts and strings, to look at.
  [[nodiscard]] const Spine& spine() const noexcept BDSM_NONBLOCKING { return spine_; }

 private:
  static constexpr int kB = kLoopBlock;       ///< samples in a block
  static constexpr int kD = kPairDirections;  ///< directions
  /// Zeros before a row of answers, as in TimeRows: a sum may then take eight results at once.
  static constexpr int kLead = static_cast<int>(TimeRows::kLead);
  static constexpr int kLed = kLead + kB;        ///< a row of answers with its zeros
  using Lines = std::array<double, kB>;          ///< a number for each sample
  using Led = std::array<double, kLed>;          ///< the same behind zeros
  using RowLines = std::array<Lines, kRows>;     ///< and for each row
  using RowNumbers = std::array<double, kRows>;  ///< a number for each row

  /// An index, as the containers want it.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// What init() knows of a key.
  static Spine::Size size_of(const LoopKeySource& key) noexcept;
  /// Whether it has a hammer and everything that size_of() reads.
  static bool fits(const LoopKeySource& key) noexcept;
  /// Numbers that the answers of both loops take.
  static std::size_t local_size(int rows) noexcept { return at(kLoopKinds * rows * rows * kLed); }

  /// Row q's line in an array of the contract.
  template <class T>
  [[nodiscard]] T* line(T* x, int q) const noexcept BDSM_NONBLOCKING {
    return x + kB * row_[at(q)];
  }
  /// L_ij of a loop, at its first number.
  [[nodiscard]] const double* answers(LoopDampers loop, int i, int j) const noexcept BDSM_NONBLOCKING {
    return local_.data() + ((static_cast<int>(loop) * rows() + i) * rows() + j) * kLed + kLead;
  }
  /// The damper presses on all strings with this share of its full strength.
  void press(double share) noexcept BDSM_NONBLOCKING;
  /// A hammer is thrown before the next sample.
  void strike(const Throw& blow) noexcept BDSM_NONBLOCKING;
  /// A resting felt's pulls against moves that differ from the told ones by `apart` go into the strings.
  void rest_against(const RowLines& apart) noexcept BDSM_NONBLOCKING;

  Spine spine_;                                    ///< hammer, felts and strings
  std::array<LoopString*, kLoopUnison> string_{};  ///< the calm strings, which keep the ends
  std::array<int, kRows> row_{};                   ///< build()'s
  std::span<double> local_;                        ///< [loop][i][j][kLed]: L, zeros first
  std::array<bool, kLoopKinds> has_local_{};       ///< whether they are known
  /// [loop][string]: h as the loop reckons with it, zeros first; h(0) = 0.
  std::array<std::array<Led, kLoopUnison>, kLoopKinds> pushed_{};
  ContactLaw felt_, soft_;                 ///< the hammer's
  std::array<double, kLoopUnison> gap_{};  ///< likewise [m]
  double catch_m_ = 0.0;                   ///< likewise [m]
  int strings_ = 0;                        ///< how many strings it has
  bool damped_ = false;                    ///< they have a damper

  RowLines moves_{};                         ///< the d with which it went through the block [m/s]
  RowLines last_{};                          ///< the d that its strings take in the end
  std::array<Lines, kLoopUnison> force_{};   ///< felt_force()
  bool ran_ = false;                         ///< it has been asked in the block under way
  std::array<Catch, kMostThrows> caught_{};  ///< catches()
  int catches_ = 0;                          ///< how many of them there are
  double brought_ = 0.0;                     ///< brought()
};

}  // namespace bdsm
