#pragma once
// -- Junctions / The loop's contract: how the strings and the full soundboard play together in blocks -------
// OBJECT:    the words between a piano's strings (loop_strings.hpp) and its full soundboard (block_board.hpp)
//            when both go 32 samples at a time and the loop between them is closed once for all 32: what each
//            says to the other, in which units, with which sign, and when. With it each side can be written
//            and tested without the other, and whoever plays both (assemblies/full_piano.hpp) knows what
//            may run on several threads.
// INVARIANT: the strings are given exactly the moves that the board makes, the same numbers, bit for bit, and
//            every string goes by its own law under them. (Only what a loud string's stretch does is
//            reckoned under moves that are expected beforehand: loud_key.hpp.) The board is given exactly
//            the forces that the strings exert under these moves, but for the echo that "After the last
//            closing" names, which is 0 for every string that answers as the closed loop has it. All bits
//            are the same whoever runs a unit, in whatever order, on however many threads.
// ENFORCED:  static: BoardInLoop and StringsInLoop below, which each side asserts of itself; test: each
//            side's own (its laws under made-up numbers of the other's) and the join's (the books of both).
//            That a side reads the other's arrays only while they hold is a convention: "Whose is what".
// SEE:       block_board.hpp, loop_strings.hpp (the two sides); assemblies/full_piano.hpp (the join);
//            cluster_blocks.hpp (the same strings on a bridge that is solved sample by sample); tables/
//            loop_table.hpp (the board's numbers); ADR-0021 (why the loop is closed once a block).
//
// The two sides. A string ends on the bridge, and its end moves with it: up and down, across and, if the
// board's table knows it, along the string (resonators/string_along.hpp). Each end in one direction is a row.
// The board says how its rows move, the strings with what forces they pull on them, and each needs the
// other's answer: in the very sample, not in the next one. Solved sample by sample that is a system of
// equations over all rows, 48,000 times a second. But the board answers linearly, and so do all strings
// except the few that a hammer or a moving felt is at. So 32 samples can be solved in one go: each side says
// what it would do if the other did nothing, and how it answers; the board, which has the larger part, closes
// the loop.
//
// The letters. Everything is about one block, whose samples are m = 0 .. 31 and last T each. v and u are the
// row's speed and place at the block's start. A sum over the lags l = 0 .. m inside the block is written *:
//
//   d(m)  the change of the row's speed in sample m [m/s]. As in the engine's step half of it comes at the
//         sample's beginning and half at its end, so the row's mean speed in the sample is v(m) + d(m) / 2,
//         v(m) the speed that it had before.
//   e(m)  the force of the string on the row in sample m, its mean [N]
//   s(m)  the row's reference [N]: a force that the board takes for granted. Most of what a string does to
//   the
//         bridge is the same in the next block, so the board reckons with the mean force of the last one, and
//         its modes hear only what is new (block_board.hpp, "Rest, and the way back to the modes"). Two
//         numbers for each row: steady + swinging in the even samples, steady - swinging in the odd ones
//   a(m)  the d(m) that there would be if in this block the rows had their references and nothing else
//   r(m)  the string's pull, -e(m), if the row kept the speed v through the block, d = 0. Its place goes on
//         with that speed.
//   z(l)  how much more the string pulls l samples after a unit change of the row's speed [N s/m]. It holds
//         what the end's own spring takes up from then on, too.
//   dr(m) what a string pulls beyond r + z * d, because it answers otherwise than its z says ("Regular rows")
//   Y(l)  how much the speed of one row changes l samples after a force on another [m/(N s)]; only the board
//         knows it, in a form of its own
//
//   the board       d = a + Y * (e - s)
//   the strings     e = -(r + z * d + dr)
//   closed, dr = 0  d = a - G * (r + s + z * a),  G = (1 + Y * z)^-1 * Y
//
// G is a constant as long as the strings answer alike, so it is made at plan time. But a felt that rests on a
// string changes its answers. So there are two loops, one for strings whose dampers are all up and one for
// strings whose dampers are all down (LoopDampers), and before each block the strings say which is nearer.
//
// Regular rows. A row is regular if its string answers as the loop in use says. The others are irregular: a
// struck key's, a string under a felt that moves, a held string while all others are damped. Their dr depends
// on d, so it is had by asking: the board closes the loop without it, the irregular strings go through the
// block under those moves and say what they pull more, and the board closes again. In the sample of a move
// itself every string answers alike, since neither a hammer nor a damper reaches the bridge within the sample
// in which it pushes (ADR-0016). So dr(m) depends on the moves before m only, and asking settles quickly.
// Which of the irregular strings are asked, and how often, is the join's to choose. A struck key always is.
// It can also be asked ahead of the closing, by moves that it reckons itself from a, s and its own rows' part
// of the closed loop. What it pulls beyond r + z * d is then a part of its r, and for the board its rows are
// regular ones (loud_key.hpp, "A struck key").
//
// After the last closing. The last closing changes the moves once more, and nobody asks again. The strings
// take these moves as they are. If one of them answers otherwise than the loop has it, by y instead of z, and
// was last asked about the moves d', it has then pulled (y - z) * (d - d') more than the board was told; if
// nobody asked it, (y - z) * d. The board never hears of that. It is an echo of the block's own moves, thrown
// back by a felt within the same 32 samples, and it is small (loop_string.hpp, "What the board does not
// hear"). What comes back later is in the next block's r. A struck key does it the other way round. What it
// told the board stands, and what it would rather have pulled is made up at its felt (loop_key.hpp, "After
// the last closing").
//
// A block, as the join goes through it. "One" is a step of one thread, between two lists; "all" is a list of
// units that any threads may take:
//
//   one   the events: hammers thrown, dampers' strengths. The strings choose the loop: choose_loop(),
//         use_loop(); board.use(). strings.give_free_moves(a, s), for strings so loud that they have to
//         know in time how the bridge will move (loud_key.hpp)
//   all   strings, LoopPhase::pulls                                                              r
//   one   board.set_pulls(r)
//   all   board, kClosing, one list after the other                                              d, e
//   one   if irregular() > 0, instead: kBegin; ask(rows, n); kPeek: d at those rows
//   all     strings, LoopPhase::deviation                                                        dr
//   one     more_pull(rows, n, what is new in dr)
//   all     kAgain, if they are to be asked once more, or kFinish: d, e of all rows              d, e
//   one   d and e stand: whatever listens can have them. strings.give_moves(d), give_forces(e); what the
//         control layer knows of the next block
//   all   board, kFar, one list after the other; at the same time the strings' LoopPhase::finish,
//         beside whichever of them                                            the next block's a and r
//
// So nothing of the last part waits for the next block's events, and it may still run when this block's sound
// has long been handed over.
//
// The rows' motion. The strings know their ends' speeds and places from the moves alone: the sum of all d
// since the start, and what follows from it. The board knows them from its modes. That the two never drift
// apart is the board's to see to: in the first move of a block it leads each row back to the speed that its
// modes have, and over the block to their place. That goes into a, so the strings need not know of it.
//
// Whose is what. Every array is [row][32] in double, its rows one after the other on cache lines of their
// own, and belongs to the side that writes it. It is handed over by pointer and holds
//
//   r        from the end of pulls to the end of the block's last closing
//   dr       from the end of deviation to the next deviation; only the irregular rows' lines have a meaning
//   a, s     from the end of kFar to the end of the block's last closing; s is [row]
//   d, e     from the end of a closing to the beginning of the next one; the last ones to the next block's.
//            After kPeek and kAgain only the asked rows' lines of d have a meaning.
//   more     what more_pull() is told belongs to the join: [i][32] for the i-th row of its list, to the end
//            of the list that follows
//
// What a side keeps inside, and with how many digits, is its own matter (ADR-0021).
//
// Threads. A list is over when all its units are; only then does the next step begin. A unit writes places
// that no other unit of its list reads or writes, and a sum over what several units wrote is made by one unit
// or one thread, in an order that does not change. Nothing here allocates, locks or calls the system once the
// plan is made (BDSM_NONBLOCKING).
//
// Not here: how either side goes through its block; how the lists are given to threads (rt/list_job.hpp).

#include <concepts>
#include <cstddef>

#include "bdsm/config.hpp"

namespace bdsm {

// ===========================================================================================================
// Sizes
// ===========================================================================================================

inline constexpr int kLoopBlock = 32;  ///< samples in a block: a control tick (kControlPeriod)
inline constexpr int kLoopUnison = 3;  ///< strings that a key may have
inline constexpr int kLoopAxes = 3;    ///< directions that a string's end may have: up, across, along
inline constexpr int kLoopKeyRows = kLoopUnison * kLoopAxes;  ///< rows that a key may have
static_assert(kLoopBlock == kControlPeriod, "a block is what lies between two control ticks");

/// Which rows there are. Row `axis * strings + s` is the end of string s in that direction: first all strings
/// up and down, then all across, then, if the board has it, all along. The strings go key by key from the
/// bass, a key's from the one nearest the bass on.
struct LoopRows {
  int strings = 0;  ///< S, unisons counted one by one
  int axes = 0;     ///< directions, 1 to kLoopAxes
  /// All of them.
  [[nodiscard]] constexpr int count() const noexcept { return strings * axes; }
  /// The row of string s in direction `axis`.
  [[nodiscard]] constexpr int row(int s, int axis) const noexcept { return axis * strings + s; }
  /// Numbers in an array [row][32].
  [[nodiscard]] constexpr std::size_t numbers() const noexcept {
    return static_cast<std::size_t>(count()) * static_cast<std::size_t>(kLoopBlock);
  }
  /// The same rows.
  friend constexpr bool operator==(const LoopRows&, const LoopRows&) = default;
};

/// For which strings a closed loop is made (the overview's "The letters").
enum class LoopDampers : int {
  up = 0,   ///< no felt touches any string
  down = 1  ///< every string that has a damper has it on, with its full force
};
inline constexpr int kLoopKinds = 2;  ///< how many of them there are

/// The strings' three lists in a block (the overview's table).
enum class LoopPhase : int {
  pulls,      ///< what is still missing of r: most of it was made by the block before, in `finish`
  deviation,  ///< those that are asked go through the block under the moves they were given: dr
  finish      ///< all strings take the block's last moves into their states, and make the next block's r
};
inline constexpr int kLoopPhases = 3;  ///< how many of them there are

// ===========================================================================================================
// What each side offers
// ===========================================================================================================

/// The board. `which` is a loop, `x` an array of numbers, `rows` a list of n rows, `out` room for an answer,
/// `step` one of its own steps.
///
///   rows()                     which rows it has
///   close_loop(which, z)       plan time: makes the loop for strings that answer by z [row][32]. An error if
///                              the loop would not be safe with them (what rounding could add in it is more
///                              than the board's resistance takes away)
///   local(which, rows, n, out) plan time: how d at rows[i] answers, l samples later, one newton more of pull
///                              at rows[j], the loop closed: out[i][j][l], n x n x 32 numbers [m/(N s)]
///   use(which)                 one thread, before the block's first list: the loop it closes from now on
///   set_pulls(r)               one thread: r of all rows
///   ask(rows, n)               one thread, after kBegin: the rows that kPeek and kAgain are to work out
///   more_pull(rows, n, more)   one thread, before kAgain and kFinish: what these rows pull beyond all that
///                              was said before, more[i][32]
///   units(step), run(step, u)  a list, and a unit of it. The lists go in the order of kFar, kClosing,
///                              kBegin, kPeek, kAgain and kFinish, arrays of steps; kLong is the step of
///                              kFar with the most work
///   free_moves(), moves(), forces()   a, d, e
///   steady(), swinging()       s, a number for each row; all 0 if the board takes nothing for granted
///   energy()                   one thread, between two blocks: what its modes and springs hold [J]. Now and
///                              then the join asks it on the audio path, so it must do nothing but sums
///   clear()                    at rest, between two blocks; kFar has to run once after it
template <class B>
concept BoardInLoop = requires(B& b, const B& c, LoopDampers which, const double* x, const int* rows, int n,
                               double* out, typename B::Step step) {
  { c.rows() } noexcept -> std::same_as<LoopRows>;
  { b.close_loop(which, x) } -> std::same_as<Status>;
  c.local(which, rows, n, out);
  { b.use(which) } noexcept;
  { b.set_pulls(x) } noexcept;
  { b.ask(rows, n) } noexcept;
  { b.more_pull(rows, n, x) } noexcept;
  { c.units(step) } noexcept -> std::same_as<int>;
  { b.run(step, n) } noexcept;
  { B::kFar[0] } -> std::convertible_to<typename B::Step>;
  { B::kClosing[0] } -> std::convertible_to<typename B::Step>;
  { B::kBegin[0] } -> std::convertible_to<typename B::Step>;
  { B::kPeek[0] } -> std::convertible_to<typename B::Step>;
  { B::kAgain[0] } -> std::convertible_to<typename B::Step>;
  { B::kFinish[0] } -> std::convertible_to<typename B::Step>;
  { B::kLong } -> std::convertible_to<typename B::Step>;
  { c.free_moves() } noexcept -> std::same_as<const double*>;
  { c.steady() } noexcept -> std::same_as<const double*>;
  { c.swinging() } noexcept -> std::same_as<const double*>;
  { c.moves() } noexcept -> std::same_as<const double*>;
  { c.forces() } noexcept -> std::same_as<const double*>;
  { c.energy() } -> std::same_as<double>;
  { b.clear() } noexcept;
};

/// The strings, with their hammers and dampers. `which` is a loop, `x` an array of numbers, `out` room for an
/// answer, `phase` a list, `n` a key or a unit.
///
///   rows()                     which rows they stand on
///   answers(which, out)        plan time: z of all rows, [row][32]
///   rows_of(key, rows)         plan time: the rows of a key into rows[0 .. kLoopKeyRows - 1]; how many
///   set_local(key, which, x)   plan time: the board's local() for them. With it a struck key feels in the
///                              very sample what the bridge makes of its own push, and need not be asked
///                              twice for that
///   choose_loop()              one thread, after the block's events: which loop is nearer to these strings
///   use_loop(which)            one thread: the one that the board uses, so that they know who is irregular
///   begin(phase)               one thread: how many units the list has
///   run_unit(phase, u)         a unit
///   pulls()                    r
///   irregular(), irregular_rows()   after begin(pulls): how many irregular rows are asked, and which
///   rows_of_unit(u, first, n)  which stretch of that list unit u of `deviation` has
///   deviations()               dr
///   give_free_moves(a, steady, swinging)   one thread, before begin(pulls): a and s
///   give_moves(d)              one thread, before `deviation` and `finish`: the moves to go by
///   give_forces(e)             one thread, before `finish`: the forces that go with the last moves
///   energy()                   what strings, hammers and felts hold [J], between two blocks
///   clear()                    at rest, between two blocks
template <class S>
concept StringsInLoop = requires(S& s, const S& c, LoopDampers which, LoopPhase phase, const double* x,
                                 double* out, int n, int* rows, int& first, int& count) {
  { c.rows() } noexcept -> std::same_as<LoopRows>;
  c.answers(which, out);
  { c.rows_of(n, rows) } noexcept -> std::same_as<int>;
  s.set_local(n, which, x);
  { c.choose_loop() } noexcept -> std::same_as<LoopDampers>;
  { s.use_loop(which) } noexcept;
  { s.begin(phase) } noexcept -> std::same_as<int>;
  { s.run_unit(phase, n) } noexcept;
  { c.pulls() } noexcept -> std::same_as<const double*>;
  { c.irregular() } noexcept -> std::same_as<int>;
  { c.irregular_rows() } noexcept -> std::same_as<const int*>;
  { c.rows_of_unit(n, first, count) } noexcept;
  { c.deviations() } noexcept -> std::same_as<const double*>;
  { s.give_free_moves(x, x, x) } noexcept;
  { s.give_moves(x) } noexcept;
  { s.give_forces(x) } noexcept;
  { c.energy() } -> std::same_as<double>;
  { s.clear() } noexcept;
};

}  // namespace bdsm
