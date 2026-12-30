#pragma once
// -- Junctions / LoopStrings: the strings' side of the closed loop, all of them together --------------------
// OBJECT:    every string of the piano (loop_string.hpp), and every key whose hammer is near its strings
//            (loop_key.hpp), in the words of the loop's contract (loop_contract.hpp): how strongly each
//            key's damper presses, which hammers are thrown and when, which of the board's two loops
//            suits them all better, which strings have to be asked, and the work of a block cut into
//            units that any threads may take.
// INVARIANT: r, dr and all motions have the same bits whoever runs the units, in whatever order. On a
//            board that solves exactly what it is told, and with everybody asked until nobody has
//            anything new to say, strings that are not stretched and their hammers are the engine's,
//            solved with the board sample by sample, to rounding. A string's motion is written by one
//            unit of a list alone. No function on the audio path allocates, locks or calls the system
//            (BDSM_NONBLOCKING).
// ENFORCED:  test: test_loop_strings.cpp (against strings and a small board solved sample by sample;
//            shuffled units; which loop and who is asked; a pedal; clear; refusals), test_loop_key.cpp
//            (the same with hammers); static: StringsInLoop below, and BDSM_NONBLOCKING by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       loop_string.hpp (one string, and its three ways through a block); loop_key.hpp (a struck
//            key); loop_contract.hpp (the letters and the order of a block); block_board.hpp (the other
//            side); assemblies/full_piano.hpp (both together); rt/list_job.hpp (who gives the units to
//            threads).
//
// A block, as this side sees it. The contract's table has it in full; here is what happens in each step.
//
//   events      set_damper(): how hard a key's damper presses from the next block on; strike(): a hammer
//               is thrown in it
//   the loop    choose_loop(), use_loop()
//   pulls       r. Most strings have said it at the end of the block before. The list holds only those
//               for whom something has changed since: their damper's strength, or the loop. And the
//               strings of a key whose hammer is thrown go over to it
//   deviation   dr of the strings that are asked and of the struck keys, under the moves of the board's
//               last closing. The hammers fly in this list: it has to be run at least once in a block in
//               which irregular() is not 0
//   finish      every string takes the block's last moves in, looks how it goes on, and says what it will
//               pull in the next block. If its hammer has been caught it is a calm one again
//
// Which loop. The board can close its loop for strings whose dampers are all up, or all down. If one
// damper at least rests on its strings, the choice falls on "down": then the strings at rest are regular,
// and may go by the partials that they have together with their felts, which is the cheapest way. Only
// when all have left their strings, or none of them presses with its full force, it falls on "up".
// Strings without dampers, in the treble, are regular with either. A struck key is with neither, so it
// has no say in it.
//
// Who is asked. An irregular string answers the bridge's moves otherwise than the board's loop has it. To
// ask it means to go through the block with it once more, and to close the loop once more. Struck keys
// are always asked, for nobody can know beforehand what a hammer does. When that is, and who else is asked,
// is for one of three rules to say (Asks):
//
//   ahead    nobody but the struck keys. If several are struck at once whose strings can be stretched, these
//            are asked ahead of the closing, in the list of `pulls`, by moves that they reckon themselves
//            (loud_key.hpp, "A struck key"). The board closes its loop once then, and the block is one like
//            any other. So the piano plays unless somebody says otherwise
//   struck   the same keys, but all of them after a closing
//   all      every irregular string is asked, after a closing: for renders, which have the time
//
// Whichever rule holds, every string goes by its own law under the moves that the bridge has made in the
// end: no felt hears of a move late. The rule only decides whether the bridge hears, in the very block,
// what an irregular string makes of these moves, and that is little (loop_string.hpp, "What the board does
// not hear"). For nine playings of two seconds on a grand at 48 kHz: how far the forces on the bridges are
// from those of three looks at everybody, in roots of the mean squares; and how many instructions a block
// takes in all, beside those of the first line.
//
//                                               all              struck
//   an etude with much pedal                    -133 dB   1.0    -133 dB   1.0
//   a slow piece                                -161      1.0    -130      1.0
//   ten notes that ring in the pedal            -145      1.0    -144      1.0
//   ten notes held without it                   -127      1.2    -118      1.0
//   the same, as hard as can be                 -126      1.2    -107      1.0
//   ten notes, the pedal up and down            -147      1.7    -112      1.3
//   a cluster, the pedal up and down            -150      1.6    -111      1.2
//   the etude, its pedal halfway                -131      2.0    -107      1.4
//   the etude, its pedal a little less down     -124      2.0    -102      1.4
//
// (Why "all" is not better than that: a hammer's blow comes into the forces only with the last closing,
// and the strings that were asked before have not heard of it. With a second look it is -200 dB or less.)
//
// So notes that are held without the pedal cost nothing more by "struck", and a pedal that stands in
// between costs the felts' second way through the block. By "all" both cost another closing for all rows
// as well, and the second a third way through the block.
//
// What becomes of the energy. What the bridge does not hear is a force that a string has felt and the
// bridge has not. Its work comes from nowhere, or goes there. In these playings the work of all such
// forces, added up block by block without its sign, is less than three millionths of what the piano loses
// in the same time, and in no block do strings, hammers, felts and board together hold more than before
// but for what the hammers have brought. Nor does it add up: ten notes that are held for twenty seconds
// die away as if everybody had been asked twice, each of their strings to 3e-4 dB until it has lost 60.
//
// With the metal. If strings are stretched, one look after a closing is no longer that good, for of the
// other struck keys that closing does not know what their stretches pull. A key that is struck by itself
// misses nothing by that. So it is asked after the closing, by `ahead` too. Of several each misses something
// either way, and asked ahead they are as near to the truth or nearer (loud_key.hpp, "A struck key"),
// without the second closing, and that in just those blocks that have most to do. On the same grand, how far
// the forces on the bridges are from those of two looks at everybody; and what a block takes, in the mean
// over the four in a row that take most:
//
//                                               struck               ahead
//   a dense piece                               -38 dB   1.00        -38 dB   0.94
//   low notes, as hard as can be, one by one    -74                  -74
//   ten of them at once                         -44                  -53
//   twenty keys at once, the pedal halfway      -47                  -56
//   clusters                                    -46                  -57
//
// (That was measured on ten of the piano's strings, when more were stretched, down to 30 dB below the
// loudest. Over all rows, and with the limits of loud_key.hpp and "How many may be loud", what is asked
// ahead lies at -32 dB in the dense piece, at -52 and -55 with ten keys at once and at -51 with twenty. With
// 30 dB it was -31, -52, -47 and -53 there.)
//
// What one look gets wrong at low and middle notes lies high up, by either rule: in the first tenth of a
// second of a hard blow a microphone hears up to 3 dB too much above 9 kHz, in thirds of an octave that lie
// 40 dB and more below the loudest one.
//
// In the top octaves such numbers say little. How a string takes a blow while it still rings depends on its
// phase, and that on how hard it has been struck before. There one look is another throw of the dice, by
// either rule: a C7 that is struck six times in the pedal is louder or softer than with eight looks by 4 dB
// in any 33 ms, in roots of the mean squares. So it is with eight looks, too, if the blows fall up to 2 ms
// later. In the mean over ten such turns nothing is left of it that is more than chance: 0.35 dB after the
// closing, with an error of 0.29, and ahead of it 0.02 with an error of 0.42.
//
// A pedal goes down. While dampers rest, their strings go by partials that they have only then. Before
// the dampers lift, every string has to change back to its free partials, and that takes the square of
// their number. For all strings at once it would take longer than a block lasts. So whoever moves the
// pedal says beforehand what is coming (Lift), and the strings change a few at a time, over kWayBack
// blocks. After the dampers have come down they go over again, over LoopString::kSpread blocks. In both
// cases the work is dealt out so that all blocks take about the same time: turns() has the rule. Without
// a warning it still works, only one block is then a long one.
//
// The units. A unit of `finish` is a run of neighbouring keys with about as many partials as any other
// unit's, for it is partials that take the time. No key is cut, for its strings may share a rod (below).
// There are at most kMostUnits of them, enough to fill the gaps that the board's lists leave. The other two
// lists change from block to block: strings in fours for `pulls`, sixteen rows for `deviation`. A struck key
// is a unit by itself in every list, and stands before all others, for it is the dearest. The one thread that
// makes these lists reads a small record of each key that nobody else writes. The strings themselves lie in
// the caches of whoever has had them last.
//
// The strings along themselves. A string also holds the bridge in its own direction, as a stiff rod with
// partials of its own (resonators/string_along.hpp). If the board knows that direction, a third row for each
// string, and the keys' sources have such rods, they play in the same loop. Neither hammer nor felt touches
// them there, so they are always regular, with either loop: they take their moves and say what they will pull
// at the end of every block, each in the unit of its key, and nobody asks them anything. A rod is a
// LoopString without a damper. That has two directions and the rod but one, so both are the same: they get
// the same moves, move alike and write the same pull. A row that has no rod says nothing, r = 0 and z = 0,
// and gets no force. (While a key is struck whose strings can be stretched, its rows along are asked all the
// same: not for the rods, but for what the stretches pull there.)
//
// The strings that are stretched. A string that swings far is stretched by its own swing, pulls harder by it,
// and rings along itself (loud_string.hpp). If the keys' sources have the numbers for that, loud_key.hpp does
// what is to be done for a key, and here it is only put where it belongs:
//
//   pulls       a calm key with a loud string is a unit by itself: its strings say what is missing of r, and
//               then the loud ones add what their stretches pull. That takes the moves that the bridge would
//               make by itself, so give_free_moves() has to come before. The same holds for a struck key that
//               is asked ahead: its hammer flies here, and everything that it pulls beyond is added to r
//   deviation   any other struck key's strings are stretched as soon as it has been asked
//   finish      a loud string takes in what its stretch has done to it, and its ledger is kept: that takes
//               the board's forces, give_forces(). A quiet one that is awake and goes by its free partials
//               glides, and leans on the bridge: what that pulls is in r before the block ends. One in kLooks
//               of these is looked at. While a string leans it neither sleeps nor goes over to its own
//               partials; a damper that rests on it soon puts an end to that
//
// How loud each string is stands in a list of its own. The one thread between two lists finds there which
// keys have loud strings, and how loud the loudest is, for that sets a floor for all others. A key whose
// strings may be stretched counts its rows along as its own: struck, it pulls on them, too.
//
// How many may be loud. Most of what the metal costs are passes. All strings of the piano at once would need
// 1.5 ms of them a block on one core of an M2 Pro, more than twice what a block lasts. So together they may
// take kMostWork, 0.2 ms: first the strings under a hammer, which get their passes whatever the others have,
// and then the loudest. If more than that are above the floor, it rises until they fit in, at once, and
// comes down again by a hundredth a block. Whoever finds no room keeps the mean of its stretch
// (loud_key.hpp). What that does, against a piano with passes for every string, thirds of an octave in
// quarter seconds, rms: nothing in a passage or a chord, which have room for all who are above the floor;
// 0.76 dB for 0.62 in a dense piece in the pedal; 0.20 for 0.03 with twenty keys at full force and the pedal
// halfway, and there a tenth of all work is saved.
//
// Not here: how fast a hammer flies for a key pressed, and the noise of its catch
// (assemblies/full_piano.hpp); how a pedal's way becomes a damper's strength (assemblies/dampers.hpp);
// when the lists are run, and how often is asked (assemblies/full_piano.hpp).

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/junctions/loop_key.hpp"
#include "bdsm/junctions/loop_string.hpp"
#include "bdsm/junctions/loud_key.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

/// All strings of the piano in the closed loop: the overview at the top of this file.
///
/// Life cycle: init from an arena, build from the prepared strings, set_local from the board, then block
/// after block in the contract's order. It starts at rest, every damper on its strings.
///
/// It owns no memory: its arrays are views of the arena, which must outlive it. What is marked "one
/// thread" is called between two lists, by any one thread at a time; run_unit() by any threads at once,
/// each with a unit of its own. It must not move once it is built.
class LoopStrings {
 public:
  /// Which irregular strings are asked before the board closes its loop for the last time, and when (the
  /// overview, "Who is asked").
  enum class Asks : std::uint8_t {
    ahead,   ///< those of struck keys, and no other: ahead of any closing if several can be stretched
    struck,  ///< those of struck keys, and no other: after a closing
    all      ///< all of them, after a closing
  };
  /// What is known of a pedal that lifts the dampers (the overview, "A pedal goes down").
  enum class Lift : std::uint8_t {
    none,    ///< nothing: they stay as they are
    coming,  ///< it is on its way there
    soon     ///< it lifts them, or can do so within kNotice blocks from the next one's start
  };

  static constexpr int kNotice = 5;             ///< blocks of notice that Lift::soon stands for
  static constexpr int kWayBack = kNotice + 1;  ///< blocks in which all strings leave their own partials
  static constexpr int kMostUnits = 96;         ///< units of `finish` at the most
  static constexpr int kStringsAUnit = 4;       ///< strings in a unit of `pulls`
  static constexpr int kRowsAUnit = 16;         ///< rows in a unit of `deviation`
  static constexpr int kLooks = 8;              ///< in one of so many blocks a string sees if it may sleep
  /// The passes of all strings may take so much of a block (LoudString::work()), unless hammers need more.
  static constexpr double kMostWork = 2600.0;

  /// Without strings until init.
  LoopStrings() noexcept = default;
  /// Not copyable: a copy would be a second view of the same storage.
  LoopStrings(const LoopStrings&) = delete;
  LoopStrings& operator=(const LoopStrings&) = delete;

  // ------------------------------------------------------------------------------------------------
  // Plan time
  // ------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly) for these keys on a board with rows in `axes` directions; 0 for what
  /// init() refuses.
  [[nodiscard]] static std::size_t required_bytes(std::span<const LoopKeySource> keys,
                                                  int axes = kPairDirections) noexcept;
  /// Numbers of scratch that build() needs for them.
  [[nodiscard]] static std::size_t scratch(std::span<const LoopKeySource> keys) noexcept;

  /// Carves all strings from the arena, all keys with a hammer, and the arrays of the contract. axes: the
  /// directions in which the board has a row for each string, 2 (up and across) or 3 (along as well).
  /// invalid_argument, with the arena untouched, for no keys, a key without strings or with more than
  /// kLoopUnison, a string without a direction, dampers on some strings of a key only, other axes, a string
  /// along itself or a stretch on a board that has two, and what LoopString::init, LoopKey::init or
  /// LoudKey::init refuses; out_of_memory if they do not fit. After a failure there are no strings. Plan
  /// time.
  Status init(Arena& arena, std::span<const LoopKeySource> keys, int axes = kPairDirections) noexcept;
  /// Makes all tables, for samples of `sample_s` seconds, from the keys that init() was given. scratch:
  /// scratch(keys) numbers. Then every damper rests, and clear().
  ///
  /// The error of the first string or key that cannot be built (LoopString::build, LoopKey::build), and
  /// invalid_argument for other keys than init's; then all must be built again before use. Plan time:
  /// some milliseconds a string, on one thread.
  Status build(std::span<const LoopKeySource> keys, double sample_s, std::span<la::Dd> scratch) noexcept;

  /// The contract's: the rows, every string in each direction that the board has.
  [[nodiscard]] LoopRows rows() const noexcept BDSM_NONBLOCKING {
    return {.strings = strings(), .axes = axes_};
  }
  /// The contract's: z of all rows, [row][32], when loop `which` holds. Plan time.
  void answers(LoopDampers which, double* out) const noexcept;
  /// The contract's: the rows of a key on which its hammer and its felts can be felt at once, string by
  /// string, up and across of each; and if its strings can be stretched, those along that it holds, behind
  /// them. Returns how many.
  int rows_of(int key, int* out) const noexcept;
  /// The contract's: how the board answers these rows, its loop `which` closed (BoardInLoop's local()).
  /// Nothing happens for a key without a hammer whose strings are never stretched. Plan time.
  void set_local(int key, LoopDampers which, const double* answers) noexcept;

  // ------------------------------------------------------------------------------------------------
  // Events: one thread, between two lists
  // ------------------------------------------------------------------------------------------------

  /// From the next block on the damper of `key` presses with this share of its full strength, 0 (lifted)
  /// to 1 (at rest). Nothing happens if the key has none.
  ///
  /// It may be told at any time between begin(pulls) and the next one. If it is told before `finish`
  /// begins, the strings say at once what they will pull under it. If later, they have to say it twice.
  void set_damper(int key, double share) noexcept BDSM_NONBLOCKING {
    Key& of = key_[static_cast<std::size_t>(key)];
    if (of.damped) of.share = of.then = share;
  }
  /// The hammer of `key` is thrown before sample `sample` (0 to 31) of the coming block, with `speed` > 0
  /// [m/s]. In that sample its damper lifts, and it stays up until set_damper() says otherwise: so the
  /// damper of the block's start is told first. una_corda: the pedal has shifted the hammer (LoopKey's
  /// Throw). Between begin(finish) of the block before and begin(pulls) of this one.
  ///
  /// False, and nothing is thrown, for a key without a hammer, a sample outside the block or before the
  /// key's last one, a speed that is not above 0 and finite, and for more than LoopKey::kMostThrows blows
  /// of one key in a block.
  bool strike(int key, int sample, double speed, bool una_corda = false) noexcept BDSM_NONBLOCKING;
  /// Once in every block, before `finish` begins: what is known of a pedal that lifts the dampers.
  void expect_dampers(Lift lift) noexcept BDSM_NONBLOCKING;
  /// Who is asked and when, from the next block on. At first the struck keys, after a closing
  /// (Asks::struck).
  void ask(Asks who) noexcept BDSM_NONBLOCKING { asks_ = who; }

  // ------------------------------------------------------------------------------------------------
  // A block, as the contract has it
  // ------------------------------------------------------------------------------------------------

  /// One thread, after the events: which loop is nearer to these strings (the overview, "Which loop").
  [[nodiscard]] LoopDampers choose_loop() const noexcept BDSM_NONBLOCKING;
  /// One thread: the loop that the board closes from the next block on.
  void use_loop(LoopDampers which) noexcept BDSM_NONBLOCKING { loop_ = which; }

  /// One thread: makes the list of a phase, and returns how many units it has.
  int begin(LoopPhase phase) noexcept BDSM_NONBLOCKING;
  /// Any thread: unit `unit` of the phase that was begun last.
  void run_unit(LoopPhase phase, int unit) noexcept BDSM_NONBLOCKING;

  /// r, [row][32] [N].
  [[nodiscard]] const double* pulls() const noexcept BDSM_NONBLOCKING { return r_.data(); }
  /// After begin(pulls): how many rows are asked in this block, and which. A string's two stand together,
  /// and all rows of a struck key. One that is asked ahead is not among them.
  [[nodiscard]] int irregular() const noexcept BDSM_NONBLOCKING { return irregular_; }
  /// See irregular().
  [[nodiscard]] const int* irregular_rows() const noexcept BDSM_NONBLOCKING { return irregular_row_.data(); }
  /// The stretch of irregular_rows() that unit `unit` of `deviation` has: `count` of them from `first`
  /// on.
  void rows_of_unit(int unit, int& first, int& count) const noexcept BDSM_NONBLOCKING;
  /// dr, [row][32] [N]: the lines of the rows that were asked. The others keep old numbers.
  [[nodiscard]] const double* deviations() const noexcept BDSM_NONBLOCKING { return dr_.data(); }

  /// One thread, before begin(pulls): how the rows would move in the coming block by themselves, the
  /// contract's a, [row][32] [m/s], and the references under which they would, the two parts of its s, [row]
  /// [N]. Only loud strings read them, and keys that are asked ahead. These and what the next two are given
  /// stay the board's, and must stand still while a list runs.
  void give_free_moves(const double* a, const double* steady,
                       const double* swinging) noexcept BDSM_NONBLOCKING {
    a_ = a;
    steady_ = steady;
    swinging_ = swinging;
  }
  /// One thread, before `deviation` and before `finish`: the rows' moves to go by, [row][32] [m/s].
  void give_moves(const double* d) noexcept BDSM_NONBLOCKING { d_ = d; }
  /// One thread, before `finish`: the forces of the last closing, the contract's e, [row][32] [N]. Only a
  /// loud string's ledger reads them.
  void give_forces(const double* e) noexcept BDSM_NONBLOCKING { e_ = e; }

  /// The keys whose strings are their hammers' in the block under way, in the order of their numbers.
  /// After the block's last `deviation`, or after `pulls` if nobody is asked in that, their
  /// hammer(key).catches() tells which hammers were caught in it on their way back, for the noise that this
  /// makes. One thread, from begin(pulls) to the next one.
  [[nodiscard]] std::span<const int> struck_keys() const noexcept BDSM_NONBLOCKING {
    return struck_key_.first(static_cast<std::size_t>(struck_));
  }
  /// What the hammers thrown in the block have brought [J], at the same time.
  [[nodiscard]] double brought() const noexcept BDSM_NONBLOCKING;

  /// The contract's: every string at rest and asleep, its ends in place, every hammer away and none
  /// thrown. The dampers stay where they are. One thread, between two blocks. It ends a motion that is no
  /// number any more.
  void clear() noexcept BDSM_NONBLOCKING;

  // ------------------------------------------------------------------------------------------------
  // Queries, between two blocks
  // ------------------------------------------------------------------------------------------------

  /// What all strings hold, the hammers and the felts, and the stretches of the strings [J].
  [[nodiscard]] double energy() const noexcept;
  /// The same or a number above it (LoopString::energy_at_most), in a time that a block has: for whoever
  /// wants to know whether the piano may sleep. The strings are asked from the bass on, and no more of
  /// them when it is above `enough`: then the number only says that it is. Infinity with a hammer near or a
  /// string that is loud or leans.
  [[nodiscard]] double energy_at_most(double enough) const noexcept BDSM_NONBLOCKING;
  /// How many strings there are (0 until init),
  [[nodiscard]] int strings() const noexcept BDSM_NONBLOCKING { return static_cast<int>(string_.size()); }
  /// how many keys,
  [[nodiscard]] int keys() const noexcept BDSM_NONBLOCKING { return static_cast<int>(key_.size()); }
  /// a key's first string, which its others follow,
  [[nodiscard]] int first_string(int key) const noexcept BDSM_NONBLOCKING {
    return key_[static_cast<std::size_t>(key)].first;
  }
  /// how many it has,
  [[nodiscard]] int strings_of(int key) const noexcept BDSM_NONBLOCKING {
    return key_[static_cast<std::size_t>(key)].strings;
  }
  /// and a string. While a hammer is near it only has its ends; its motion is with hammer().
  [[nodiscard]] const LoopString& string(int s) const noexcept BDSM_NONBLOCKING {
    return string_[static_cast<std::size_t>(s)].string;
  }
  /// The hammer of a key is near its strings.
  [[nodiscard]] bool struck(int key) const noexcept BDSM_NONBLOCKING {
    return near_[static_cast<std::size_t>(key)];
  }
  /// The key with its hammer; without strings if it has none.
  [[nodiscard]] const LoopKey& hammer(int key) const noexcept BDSM_NONBLOCKING {
    return hammer_[static_cast<std::size_t>(key)].key;
  }
  /// The stretch of a key's strings; without strings if they have none.
  [[nodiscard]] const LoudKey& stretch(int key) const noexcept BDSM_NONBLOCKING {
    return loud_.empty() ? kNoStretch : loud_[static_cast<std::size_t>(key)].key;
  }
  /// String s along itself, both of whose directions are that one; nullptr if it has no part of its own
  /// there.
  [[nodiscard]] const LoopString* along(int s) const noexcept BDSM_NONBLOCKING;
  /// The motion of string s, wherever it is: LoopString::free_state.
  void free_state(int s, double* state) const noexcept BDSM_NONBLOCKING;
  /// Puts string s into motion: LoopString::set_state, and it may be loud at once. Not while a hammer is
  /// near.
  void set_state(int s, const double* state, const std::array<double, kPairDirections>& place,
                 const std::array<double, kPairDirections>& speed) noexcept BDSM_NONBLOCKING;

  /// How many strings go which way in the coming block.
  struct Census {
    int asleep = 0;   ///< they sleep,
    int free = 0;     ///< no felt touches them,
    int pressed = 0;  ///< they go by small steps under a felt,
    int own = 0;      ///< by their own partials with it,
    int struck = 0;   ///< or a hammer is near
    int loud = 0;     ///< Of all these, their stretch counts,
    int leaning = 0;  ///< or its mean does.
  };
  [[nodiscard]] Census census() const noexcept;  ///< counts them; O(strings)

 private:
  /// A string on cache lines of its own: its neighbour may be another thread's.
  struct alignas(rt::kSharingGranule) String {
    LoopString string;  ///< the string
  };
  /// A string along itself likewise, a rod (the overview, "The strings along themselves").
  struct alignas(rt::kSharingGranule) Rod {
    LoopString string;  ///< the rod, in both of its directions
    int row = 0;        ///< the row that it holds
  };
  /// A struck key likewise.
  struct alignas(rt::kSharingGranule) Hammer {
    LoopKey key;  ///< the key
  };
  /// The stretch of a key's strings likewise.
  struct alignas(rt::kSharingGranule) Loud {
    LoudKey key;  ///< without strings for a key that has none
  };
  /// What the one thread between two lists has to know of a key. The units only read it.
  struct Key {
    double share = 1.0;    ///< with what share of its full strength its damper presses when the coming
                           ///< block starts,
    double then = 1.0;     ///< and when it ends: 0 if a hammer is thrown in it
    double told = kNever;  ///< the share that its strings have last been told
    int first = 0;         ///< its first string,
    int strings = 0;       ///< and how many it has
    int rows = 0;          ///< how many rows_of() it has
    int throws = 0;        ///< hammers thrown in the coming block, or in the one under way
    bool damped = false;   ///< it has a damper
    bool in = false;       ///< in the block under way its strings are its hammer's,
    bool anew = false;     ///< and they have to say at its start what they pull: they have just gone over to
                           ///< the hammer, or their damper presses otherwise than they had been told
  };
  /// No share equals it: these strings have to say anew what they pull.
  static constexpr double kNever = std::numeric_limits<double>::quiet_NaN();
  static constexpr int kNoRod = -1;  ///< in rod_of_
  static const LoudKey kNoStretch;   ///< for a piano whose strings are never stretched

  /// What init() refuses.
  static bool fits(std::span<const LoopKeySource> keys, int axes) noexcept;
  /// Deals out the blocks in which each string changes its partials when a pedal moves.
  void turns() noexcept;
  /// Cuts the keys into the units of `finish`.
  void cut() noexcept;

  int begin_pulls() noexcept BDSM_NONBLOCKING;   ///< begin(), phase by phase
  int begin_finish() noexcept BDSM_NONBLOCKING;  ///< likewise
  /// Between two lists: how loud a string has to be in the next block to be worth a pass: the overview's
  /// "How many may be loud".
  [[nodiscard]] double find_floor() noexcept BDSM_NONBLOCKING;
  void pulls_unit(int unit) noexcept BDSM_NONBLOCKING;      ///< run_unit(), phase by phase
  void deviation_unit(int unit) noexcept BDSM_NONBLOCKING;  ///< likewise
  void finish_unit(int unit) noexcept BDSM_NONBLOCKING;     ///< likewise
  void finish_key(int k) noexcept BDSM_NONBLOCKING;         ///< the unit of a struck key in it,
  /// and a calm key in another one. `waiting`: whoever waits to write its r (say()); returns who does then.
  int finish_calm(int k, int waiting) noexcept BDSM_NONBLOCKING;
  void struck_unit(int k) noexcept BDSM_NONBLOCKING;  ///< that of one in `pulls`,
  void loud_unit(int k) noexcept BDSM_NONBLOCKING;    ///< and of a calm key with loud strings there
  /// The rod on string s's row in `finish`, if there is one: the block's moves into it,
  void take_rod(int s) noexcept BDSM_NONBLOCKING;
  /// and how it goes on.
  void go_on_rod(int s) noexcept BDSM_NONBLOCKING;
  /// The rows of a key across: rows_of() without those along.
  int rows_across(int key, int* out) const noexcept BDSM_NONBLOCKING;
  /// A string of this key is loud.
  [[nodiscard]] bool is_loud(const Key& key) const noexcept BDSM_NONBLOCKING {
    bool loud = false;
    for (int s = key.first; s < key.first + key.strings; ++s)
      loud = loud || level_[static_cast<std::size_t>(s)] > 0.0;
    return loud;
  }

  /// Whether the strings of a key that no hammer is near are asked in the coming block (the overview,
  /// "Who is asked").
  [[nodiscard]] bool asked(const Key& key) const noexcept BDSM_NONBLOCKING;
  /// Whether key k, which is struck in the block under way, is asked ahead of the closing.
  [[nodiscard]] bool ahead(int k) const noexcept BDSM_NONBLOCKING {
    return asks_ == Asks::ahead && several_ && stretch(k).strings() > 0;
  }
  /// The hammers thrown at key k in the block under way.
  [[nodiscard]] std::span<const LoopKey::Throw> blows(int k) const noexcept BDSM_NONBLOCKING {
    return throw_.subspan(static_cast<std::size_t>(k * LoopKey::kMostThrows),
                          static_cast<std::size_t>(key_[static_cast<std::size_t>(k)].throws));
  }
  /// The key of string s.
  [[nodiscard]] const Key& key_of(int s) const noexcept BDSM_NONBLOCKING {
    return key_[static_cast<std::size_t>(key_of_[static_cast<std::size_t>(s)])];
  }
  /// Has string s write its r. If it steps through and `waiting` is no string, it is not done yet and has
  /// to wait for another one that does, for two are faster together. Returns who waits now, or -1.
  int say(int waiting, int s) noexcept BDSM_NONBLOCKING;
  /// The last one that waits, if any, writes its r alone.
  void say_last(int waiting) noexcept BDSM_NONBLOCKING;

  /// The two lines of string s in an array [row][32].
  [[nodiscard]] LoopLines lines(std::span<double> x, int s) const noexcept BDSM_NONBLOCKING {
    return {x.data() + kLoopBlock * rows().row(s, 0), x.data() + kLoopBlock * rows().row(s, 1)};
  }
  /// The same, to read.
  [[nodiscard]] LoopLinesIn lines(const double* x, int s) const noexcept BDSM_NONBLOCKING {
    return {x + kLoopBlock * rows().row(s, 0), x + kLoopBlock * rows().row(s, 1)};
  }

  /// A rod's line, for each of its two directions the same.
  [[nodiscard]] LoopLines lines(std::span<double> x, const Rod& of) const noexcept BDSM_NONBLOCKING {
    double* const line = x.data() + kLoopBlock * of.row;
    return {line, line};
  }
  /// The same, to read.
  [[nodiscard]] LoopLinesIn lines(const double* x, const Rod& of) const noexcept BDSM_NONBLOCKING {
    return {x + kLoopBlock * of.row, x + kLoopBlock * of.row};
  }

  std::span<String> string_;         ///< [s]
  std::span<Rod> rod_;               ///< the strings along themselves, string by string
  std::span<int> rod_of_;            ///< [s]: which of them is on string s's row, kNoRod if none
  std::span<Hammer> hammer_;         ///< [k]: hammer()
  std::span<Loud> loud_;             ///< [k]: stretch(); empty if no key has one
  std::span<double> level_;          ///< [s]: how loud each string has been of late (LoudKey::level())
  std::span<double> work_;           ///< [s]: what a pass of it takes (LoudString::work()); 0: it has none
  std::span<Key> key_;               ///< [k]
  std::span<LoopKey::Throw> throw_;  ///< [k][kMostThrows]: the blows of the coming block
  std::span<bool> near_;             ///< [k]: struck(); written by the unit that the key has
  std::span<int> key_of_;            ///< [s]: whose string it is
  std::span<int> unit_;              ///< [u]: the first key of unit u of `finish`; behind the last: keys()
  std::span<double> r_;              ///< [row][32]: pulls()
  std::span<double> dr_;             ///< [row][32]: deviations()
  std::span<double> reckoned_;       ///< [row][32]: the moves by which keys go that are asked ahead [m/s];
                                     ///< empty if no strings can be stretched
  std::span<int> irregular_row_;     ///< irregular_rows(): first the calm strings', then the struck keys'
  std::span<int> listed_string_;     ///< the strings in the list of `pulls`
  std::span<int> listed_key_;        ///< and the struck keys in it
  std::span<int> loud_key_;          ///< and the calm keys with loud strings
  std::span<int> struck_key_;        ///< struck_keys()
  std::span<int> asked_key_;         ///< those of them that are asked in `deviation`

  const double* a_ = nullptr;             ///< give_free_moves(),
  const double* steady_ = nullptr;        ///< likewise,
  const double* swinging_ = nullptr;      ///< and likewise
  const double* d_ = nullptr;             ///< give_moves()
  const double* e_ = nullptr;             ///< give_forces()
  double floor_ = 0.0;                    ///< find_floor()'s: below it nobody is loud,
  double cap_ = 0.0;                      ///< and what of that is there because there is no room
  LoopOutlook outlook_{};                 ///< what the strings are told in the `finish` that was begun last
  LoopDampers loop_ = LoopDampers::down;  ///< the loop in use,
  LoopDampers told_loop_ =
      LoopDampers::down;        ///< and that for which the strings have last said what they pull
  Asks asks_ = Asks::struck;    ///< ask()
  Lift lift_ = Lift::none;      ///< expect_dampers(),
  int warned_ = 0;              ///< and for how many blocks it has said `soon`, kWayBack at most
  int irregular_ = 0;           ///< irregular(),
  int calm_irregular_ = 0;      ///< and how many of them, the first, are calm strings'
  int listed_ = 0;              ///< strings in the list of `pulls`,
  int listed_keys_ = 0;         ///< struck keys,
  int loud_keys_ = 0;           ///< and calm ones with loud strings
  int struck_ = 0;              ///< struck keys in this block,
  int asked_keys_ = 0;          ///< and how many of them are asked in `deviation`
  int units_ = 0;               ///< units of `finish` with calm strings
  int blocks_ = 0;              ///< blocks since clear(), modulo kLooks: who looks if it may sleep
  int axes_ = kPairDirections;  ///< directions that the board has: rows()
  bool several_ = false;        ///< more than one key that can be stretched is struck in this block
};
static_assert(StringsInLoop<LoopStrings>);

}  // namespace bdsm
