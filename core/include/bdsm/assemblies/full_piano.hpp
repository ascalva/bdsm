#pragma once
// -- Assemblies / FullPiano: a whole piano on its full soundboard, in blocks of 32 samples ------------------
// OBJECT:    a piano whose strings and soundboard meet in a closed loop (junctions/loop_contract.hpp):
//            the player's side (control_layer.hpp), all strings with their hammers and dampers
//            (loop_strings.hpp), the board, the knocks on the case (case_ahead.hpp), and ears that hear
//            what the strings do to the bridges. A block of 32 samples is a chain of lists of units that
//            any threads may work through together (rt/list_job.hpp), with a little for one thread
//            between two lists. Its second half goes in two such rows, side by side.
// INVARIANT: the same music gives the same bits, whoever runs the units, in whatever order. The strings
//            get exactly the moves that the board makes, and the board gets the forces that the strings
//            exert, as the contract has it: but for the echo of a block's own moves that a felt throws
//            back within the block and that nobody asked about. Strings, hammers, felts and board never
//            hold more than the hammers have brought, less what they had when they were caught. What a
//            piano leaves out when it falls asleep could not have been heard. No function on the audio
//            path allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_full_piano.cpp (the engine's piano on the same small board; units in any order
//            and on several threads; the books; all sound off; sleep and staying awake; which list has
//            what; refusals);
//            static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has
//            it.
// SEE:       loop_contract.hpp (the letters r, d, e, dr, and a block as strings and board see it: read it
//            first); piano.hpp (the engine's piano, which goes sample by sample or on a small board);
//            ADR-0021 (why the loop is closed once a block, and what that costs).
//
// The engine's piano (piano.hpp) solves strings and bridge in every sample. On a board with 8,000 modes
// that takes ten times as long as the music lasts. Here strings and board go 32 samples at a time, and
// what they do to each other in between is found all at once. The physics is the same; what differs is
// the bookkeeping, and this file is the bookkeeper. It works out nothing itself. It says who is next.
//
// A block
// -------
// "One" is what one thread does between two lists; the others are lists, and all threads share their
// units. In the end there are two rows of lists, `after` and `beside`, and neither waits for the other.
//
//   one       the player's events of these 32 samples: hammers thrown, dampers, pedals. The strings
//             choose which of the board's two loops suits them
//   heads     r, the strings' pulls: most said it in the block before; now those whose hammer is thrown
//             or whose damper went otherwise than was known then. With the metal, too, those that swing far
//             enough to be stretched, and struck keys that are asked ahead (loud_key.hpp)
//   closing   the board closes the loop: how all rows move, d, and with what forces, e. Rows whose string
//             does not answer as the loop has it are asked in between (below)
//   one       d and e stand. The ears get the forces, the case hears of the hammers that were caught, and
//             the strings of what is known of the next block: dampers that will press otherwise, a pedal
//             on its way
//   after     the board's modes take the forces and say how the rows would move next
//   beside    the case makes its sound, the ears theirs; then the strings take the moves and say how they
//             will pull next
//
// The last two need nothing of the next block's events. So they may still run when this block's sound has
// long been handed over, and they are the greater half of the work. They can go side by side because all that
// they read of each other stands by then: d and e, which the board has written in the closing and does not
// touch again before the next one (loop_contract.hpp, "Whose is what"). In a single row every thread would
// wait at the end of each of the board's six lists; so it has something else to do there (rt/list_job.hpp,
// "Two rows").
//
// Three ways through the closing. Which one a block takes depends on how many rows have to be asked:
//
//   calm      nobody, or only struck keys that have been asked ahead, among the heads. The loop is closed,
//             and that is all
//   few       up to LoopRounds::few (few_along on a board with three directions). The board works out the
//             moves of those rows alone, their strings go through the block under them and say what they
//             pull more, dr, and the loop is closed for all
//   many      more. To close it for all rows twice is no more work then, and simpler
//
// LoopRounds says who is asked, when, and how often. Struck keys always are, and once is enough: what a
// second look would change in the forces is less than a millionth of them. With the metal it is up to three
// hundredths, and in the top octaves up to a third, which is no more than chance does there
// (loop_strings.hpp, "With the metal"). Keys that are struck at once are then asked ahead of the closing,
// unless somebody says otherwise: that is as good, and it saves the second closing where a block has most to
// do. Whether the strings under other felts than the loop has are asked as well is a matter of what a
// computer has time for. They go by their own laws in any case, and what the bridge does not hear of them is
// small (loop_strings.hpp, "Who is asked"). So whoever plays leaves them alone, and that is what happens if
// nobody says otherwise. A render has the time to ask them all, and twice, which leaves only rounding; or
// with the metal three times, for the strings at the top.
//
// Who listens
// -----------
// The ears are whatever turns the forces on the bridges into sound: the microphones' filters
// (output/mic_filters.hpp) in the plug-in, two plain sums in a test. They get the forces of a block as
// soon as these stand, and may do their work in steps: the first lists of the row `beside`, the first of
// all together with the case. So they cost time but make nobody wait. When their last step is over, and the
// case has made its samples, the block can be heard. That is what NextList::result says, and it is why they
// come before the strings.
//
// How late is the sound? A block is played when all its events are known, that is, when its last sample
// has been. Whoever asks for a buffer that ends in the middle of a block therefore cannot have the forces
// of that block's first samples. But no microphone hears a force at once. The filters' first sound comes
// 72 samples after its force, they work in rounds of 64, and round T makes what is heard up to sample 64
// T + 63 from the forces before sample 64 T. All those are known as soon as sample 64 T has come. So with
// these microphones the piano adds no delay of its own, however a host cuts the time. What the case does
// has to wait as long then: its least delay is 64 samples (FullPianoPlan::case_delay), which its distance
// has anyway or nearly. FullPlayer finds that number by itself (full_player.hpp).
//
// Asleep
// ------
// While all is quiet the piano looks twenty times a second at what strings and board still hold. No sound
// that this energy can make is louder than a certain level, so below `silent_j` everything may be put to
// rest (loop_sources.hpp, "When such a piano is silent": for a grand some 12 seconds after the last
// key). The ears go on, for they still ring with what they have heard, and so does the case, which hears
// the pedals. The next throw wakes the piano: from rest, in its own block, at its own sample, and nothing
// of it is lost.
//
// But a piano that sleeps has no work for its threads, and that has a price when the next chord comes.
// macOS puts threads that have been idle for some seconds on slow cores, and moves them to fast ones only
// after a millisecond or more. So the first buffer after a rest may be late, one of 128 samples by up to
// 1.3 ms, however quick the piano is otherwise (M2 Pro, 2026-12-28). Whoever plays live can have it stay
// awake: for some minutes after it has fallen silent, or for as long as a song runs (linger_for()). It then
// goes on being worked out although nobody could hear it, a quarter of a buffer's time on six threads, and
// nobody hears a difference.
//
// All sound off (MIDI controller 120) puts strings, board, case and ears to rest as well, at the
// beginning of the block that it falls into. Hammers that are thrown behind it in the same block are
// heard. Sound that can be heard already is not taken back, for somebody may be listening to it just now:
// so with the microphones' filters it is silent 32 to 64 samples behind the block's first one, 1.3 ms at
// the most.
//
// Threads
// -------
//   the preparing thread   init(), and nobody plays
//   the audio thread       between two blocks: control(), clear(), reset(), set_rounds()
//   any threads            unit() and unit_beside(), as many at a time as there are units in the open lists
//   one of them            begin(), when no unit is running; next(), when none of the first row's is, and
//                          next_beside(), when none of the second's is
//
// rt::ListJob does exactly that, and full_player.hpp puts the two together for a host. play() does a
// block on the calling thread alone. begin() takes the block's messages all at once. Its pieces open(),
// pass(), message() and go() are for the player, who has other things to do between two messages.
//
// Not here: the threads, a host's buffers and its messages (full_player.hpp); the microphones; what keys
// that are held down silently do; a new tuning while notes ring.

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <utility>
#include <vector>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/case_ahead.hpp"
#include "bdsm/assemblies/loop_sources.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/junctions/loop_key.hpp"
#include "bdsm/junctions/loop_strings.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/list_job.hpp"
#include "bdsm/rt/memory_keeper.hpp"

namespace bdsm {

// ===========================================================================================================
// Who listens
// ===========================================================================================================

/// The ears of a piano (the overview, "Who listens"). `first` is a sample's number since the reset,
/// `forces` an array [row][32] of the contract, `n` a step or a unit.
///
///   fits(rows)           they are made for the forces on these rows
///   hear(first, forces)  one thread: the forces on all rows in the block that begins at sample `first`
///                        [N]. They stay to the end of the block's last list. nullptr: the piano sleeps,
///                        all are 0
///   steps()              one thread, after it: in how many lists the ears want to work, one after the
///                        other
///   open(n)              one thread: step n begins, and everything before it is done. Returns how many
///                        units it has, 0 or more. The board and the case may be at work meanwhile
///   run(n, u)            any thread: unit u of step n. It shares nothing with the other units of its
///                        step, nor with anything that the piano does meanwhile
///   clear()              one thread, between two blocks: nothing that was heard before sounds any more,
///                        but for the sound that can be heard already. That may be being read meanwhile
///   reset()              one thread, and nobody reads: as if nothing had been heard ever. The next block
///                        begins at sample 0
template <class E>
concept EarsInLoop =
    requires(E& e, const E& c, LoopRows rows, std::int64_t first, const double* forces, int n) {
      { c.fits(rows) } noexcept -> std::same_as<bool>;
      { e.hear(first, forces) } noexcept;
      { c.steps() } noexcept -> std::same_as<int>;
      { e.open(n) } noexcept -> std::same_as<int>;
      { e.run(n, n) } noexcept;
      { e.clear() } noexcept;
      { e.reset() } noexcept;
    };

/// Nobody: for whoever only wants the piano to go.
struct NoEars {
  [[nodiscard]] bool fits(LoopRows /*rows*/) const noexcept { return true; }                ///< any
  void hear(std::int64_t /*first*/, const double* /*forces*/) noexcept BDSM_NONBLOCKING {}  ///< nothing
  [[nodiscard]] int steps() const noexcept BDSM_NONBLOCKING { return 0; }                   ///< none
  int open(int /*step*/) noexcept BDSM_NONBLOCKING { return 0; }                            ///< nothing
  void run(int /*step*/, int /*unit*/) noexcept BDSM_NONBLOCKING {}                         ///< nothing
  void clear() noexcept BDSM_NONBLOCKING {}                                                 ///< nothing
  void reset() noexcept BDSM_NONBLOCKING {}                                                 ///< nothing
};
static_assert(EarsInLoop<NoEars>);

// ===========================================================================================================
// What a piano is made from
// ===========================================================================================================

/// Which strings are asked in a block, how often, and how (the overview, "Three ways through the
/// closing").
struct LoopRounds {
  static constexpr int kMostLooks = 8;  ///< more change nothing any more

  /// Who is asked, and when: the struck keys, several at once ahead of the closing, for playing; everybody
  /// for a render. Without the metal `ahead` and `struck` are the same.
  LoopStrings::Asks asks = LoopStrings::Asks::ahead;
  /// How often whoever is asked is asked, 1 to kMostLooks: once for playing, twice for a render. More is
  /// for tests.
  int looks = 1;
  /// Up to so many rows are asked by themselves, 0 or more. It changes the work, not the sound. Which way is
  /// the shorter one depends on how many points of the board the rows read, and so on which keys they are.
  /// On a grand's board both take equally long at some 50 rows for keys spread evenly over the whole
  /// compass, and at 120 to 250 for keys as hands strike them. Near these numbers they differ by a few
  /// percent of a closing.
  int few = 96;
  /// The same for a board that has the third direction, where a key has up to nine rows and not six.
  int few_along = 160;
};

/// What FullPiano::init() needs beside the board and the ears. What it points to may go afterwards.
struct FullPianoPlan {
  const PianoSpec* piano = nullptr;         ///< the piano; its board and all that stands for one don't count
  const PianoStringTable* table = nullptr;  ///< the numbers of its strings
  std::span<const VirtualMicSpec> mics{};   ///< where the case is heard: one or two places (case_ahead.hpp)
  int case_delay = kLoopBlock;              ///< the least delay of the case (the overview, "Who listens"),
  int case_kept = kLoopBlock;               ///< and how far back its sound can be read (case_ahead.hpp)
  /// So many samples of a block the case may leave to the next ones when many keys land at once, 0 or more;
  /// it is heard case_delay + case_spare samples late at least. For playing, with microphones that are as
  /// far away: CaseAhead::kUsualSpare. For a render 0: it has the time (case_ahead.hpp, "Many keys at
  /// once").
  int case_spare = 0;
  LoopRounds rounds{};  ///< who is asked, and how often
  /// The strings hold the bridge in their own direction, too (loop_sources.hpp, "The strings along
  /// themselves"). It takes a board whose rows have that direction. Without it such a board plays as well,
  /// and nothing pulls there.
  bool along = false;
  /// Strings that swing far are stretched, and pull by that on themselves and on the bridge: the metal in the
  /// bass (loop_sources.hpp, "Their stretch"; loud_key.hpp). Not without `along`.
  bool metal = false;
  /// Strings and board may be put to rest when they hold no more than this together [J]; 0: they never
  /// are, but by clear(). LoopSources::silent_energy() has the number for a piano, a board and how loud
  /// somebody listens.
  double silent_j = 0.0;
};

// ===========================================================================================================
// The piano
// ===========================================================================================================

/// The whole piano (the overview). `Board` and `Ears` are the caller's and must outlive it; it owns all
/// other memory. It must not move once it is built.
template <BoardInLoop Board, EarsInLoop Ears = NoEars>
class FullPiano {
 public:
  using Strings = LoopStrings;                    ///< the strings' side of the loop
  static constexpr int kBlock = kLoopBlock;       ///< samples in a block
  static constexpr int kKeys = PianoSpec::kKeys;  ///< 88

  /// Not ready until init().
  FullPiano() noexcept = default;
  FullPiano(const FullPiano&) = delete;
  FullPiano& operator=(const FullPiano&) = delete;

  // =========================================================================================================
  // Plan time
  // =========================================================================================================

  /// Builds the piano on `board`, which has just been made or cleared, and lets `ears` hear it. The
  /// board's two loops are made for its strings. Then reset(). That the board is one for this piano, with
  /// its sample rate and a place for every string of every key, is for whoever has the board's table to
  /// see to (LoopSources::fits()); here only the rows are counted.
  ///
  /// invalid_argument for a plan without a piano or a table, for a piano that invalid_field() names
  /// something in, for a board or ears with other rows than this piano has strings, for rounds and delays
  /// out of range; what LoopSources, LoopStrings, CaseAhead, ControlLayer and the board say otherwise;
  /// out_of_memory. After any of them it is not ready(). Two seconds for a grand, most of it for the
  /// strings' own partials and the loops; plan time.
  Status init(const FullPianoPlan& plan, Board& board, Ears& ears) noexcept;
  /// init() has succeeded. Before that there is nothing to play.
  [[nodiscard]] bool ready() const noexcept BDSM_NONBLOCKING { return ready_; }
  /// All the memory that it owns goes into `keeper`'s hands (rt/memory_keeper.hpp), until the next init()
  /// makes it anew; null: into nobody's. Off the audio thread.
  void keep(rt::MemoryKeeper* keeper) noexcept {
    if (memory_ != nullptr) (void)memory_->keep(keeper);
  }

  // =========================================================================================================
  // A block
  // =========================================================================================================

  /// One thread, while no unit is running: the next block begins. `messages` are those that fall into it,
  /// `count` of them, in order, with offsets from its first sample; nobody reads them after the return.
  /// Returns the first list: how many units it has, and whether the block can be heard already.
  rt::NextList begin(const TimedMidi* messages, int count) noexcept BDSM_NONBLOCKING;
  /// The same in pieces, for whoever has more to do in a block than to play: to turn one of control()'s
  /// parameters between two messages, for instance. open(); then pass() up to the sample of each event,
  /// and there message() or whatever it is; then go(), which returns the first list. The bits are
  /// begin()'s.
  void open() noexcept BDSM_NONBLOCKING;
  /// The next `samples` samples of the block bring nothing. Less than 0 counts as none, and more than it
  /// has left as all of them.
  void pass(int samples) noexcept BDSM_NONBLOCKING;
  /// A message at the present sample; its offset does not count.
  void message(const TimedMidi& message) noexcept BDSM_NONBLOCKING;
  /// The rest of the block brings nothing either.
  rt::NextList go() noexcept BDSM_NONBLOCKING;
  /// One thread, when all units of the open list are done: what comes behind it, and the next list. 0
  /// units: this row is over. NextList::beside, once in every block: the second row begins, with a list of
  /// so many units. The block is over when both rows are.
  rt::NextList next() noexcept BDSM_NONBLOCKING;
  /// Any thread: unit `unit` of the open list.
  void unit(int unit) noexcept BDSM_NONBLOCKING;
  /// The same for the second row, whatever the first one does meanwhile: one thread, when all units of its
  /// open list are done. NextList::result: the block can be heard. 0 units: this row is over.
  rt::NextList next_beside() noexcept BDSM_NONBLOCKING;
  /// Any thread: unit `unit` of the second row's open list.
  void unit_beside(int unit) noexcept BDSM_NONBLOCKING;
  /// The whole block on this thread.
  void play(const TimedMidi* messages, int count) noexcept BDSM_NONBLOCKING {
    const DenormalGuard small_numbers;  // near zero is zero, as in every job (rt/denormal.hpp)
    for (rt::NextList list = begin(messages, count);; list = next()) {
      for (int u = 0; u < list.units; ++u) unit(u);
      for (int units = list.beside; units > 0; units = next_beside().units)
        for (int u = 0; u < units; ++u) unit_beside(u);
      if (list.units == 0) return;
    }
  }

  // =========================================================================================================
  // Between two blocks: one thread
  // =========================================================================================================

  /// All that sounds is silent: strings, hammers, board, case and ears at rest, but for what can be heard
  /// already. Keys, pedals and dampers stay as they are, and time goes on.
  void clear() noexcept BDSM_NONBLOCKING;
  /// As after init(): also the keys and pedals up, every damper on its strings, empty books, and sample
  /// 0. What was turned since stays: the control layer's parameters and the rounds.
  void reset() noexcept BDSM_NONBLOCKING;
  /// From now on the piano stays awake for `seconds` more when it could fall asleep, unless a hammer is
  /// thrown meanwhile: then its time begins anew at the next silence (the overview, "Asleep"). 0, as after
  /// init(): it falls asleep at once. Infinity: never, and one that sleeps now wakes, at rest. A shorter
  /// time leaves it asleep, and one that follows infinity counts from this call at the earliest. Less than
  /// 0, or not a number, is 0. It holds for good, also over clear() and reset(), after which there is
  /// silence. To a piano that never sleeps it says nothing. Also between two messages of a block.
  void linger_for(double seconds) noexcept BDSM_NONBLOCKING;
  /// Who is asked from now on, and how often. False, and nothing changes, for numbers out of range.
  bool set_rounds(const LoopRounds& rounds) noexcept BDSM_NONBLOCKING {
    if (rounds.looks < 1 || rounds.looks > LoopRounds::kMostLooks) return false;
    if (rounds.few < 0 || rounds.few_along < 0) return false;
    rounds_ = rounds;
    strings_.ask(rounds.asks);
    return true;
  }
  /// The player's side, for its parameters and pedal curves, and for questions.
  [[nodiscard]] ControlLayer& control() noexcept BDSM_NONBLOCKING { return control_; }
  /// The same, to ask only.
  [[nodiscard]] const ControlLayer& control() const noexcept BDSM_NONBLOCKING { return control_; }

  /// What has come and gone since the reset [J].
  struct Books {
    double thrown = 0.0;  ///< the hammers' energy at their throws, less what each throw took away
    double caught = 0.0;  ///< what they had left when they were caught
    double slept = 0.0;   ///< what was put to rest because nobody could have heard it, at the most
  };
  /// The books.
  [[nodiscard]] const Books& books() const noexcept BDSM_NONBLOCKING { return books_; }
  /// What strings, hammers, felts and board hold now [J]. It never exceeds thrown - caught of the books.
  /// Plain and slow: for tests and reports, not for the audio thread.
  [[nodiscard]] double energy() const noexcept { return ready_ ? strings_.energy() + board_->energy() : 0.0; }
  /// The strings and the board are at rest, and no unit has anything to do with them until the next
  /// throw.
  [[nodiscard]] bool asleep() const noexcept BDSM_NONBLOCKING { return asleep_; }
  /// The first sample of the coming block, counted from the reset.
  [[nodiscard]] std::int64_t time() const noexcept BDSM_NONBLOCKING { return control_.now(); }

  /// The strings,
  [[nodiscard]] const Strings& strings() const noexcept BDSM_NONBLOCKING { return strings_; }
  /// and which of them, or which key of LoopStrings, a MIDI note has: -1 for a key that is not there.
  [[nodiscard]] int key_of(int note) const noexcept BDSM_NONBLOCKING {
    return note >= 0 && note < ControlSpec::kMaxKeys ? key_of_note_[at(note)] : -1;
  }
  /// The case. Its sound may be read by the ears while a later block is under way (CaseAhead::sound).
  [[nodiscard]] const CaseAhead& knocks() const noexcept BDSM_NONBLOCKING { return case_; }

 private:
  using Step = typename Board::Step;  ///< a step of the board

  /// Where a block is: the stretch of the overview's table that the open list belongs to. A stage has one
  /// list or several, one after the other.
  enum class Stage : std::uint8_t {
    over,     ///< nowhere: no block is under way
    rest,     ///< the board has been put to rest, and has to say anew how its rows would move: not at all
    heads,    ///< the strings' pulls, as far as they are not said
    closing,  ///< the loop is closed for all rows: for good if nobody is asked, else a first time ("many")
    begin,    ///< it is closed as far as all ways of asking have in common ("few"),
    peek,     ///< and for the rows that are asked
    asking,   ///< their strings go through the block under those moves
    again,    ///< and once more, if the plan has several looks: the moves with what they have said
    finish,   ///< the loop is closed for good, for all rows
    after     ///< the board makes what the next block needs of it; the second row has the rest
  };
  /// What stands in an open list, in the order of its units: the dearest first, so that nobody begins
  /// with it when the others are done.
  struct List {
    int knocks = 0;                      ///< the case: 1 or 0,
    int heard = 0;                       ///< units of the ears' step `ear`,
    int said = 0;                        ///< of the strings' `phase`,
    int moved = 0;                       ///< and of the board's `step`
    int ear = 0;                         ///< see above
    LoopPhase phase = LoopPhase::pulls;  ///< likewise
    Step step = Board::kLong;            ///< likewise
    /// All of them.
    [[nodiscard]] int units() const noexcept { return knocks + heard + said + moved; }
  };
  /// The control layer's calls (ControlSink) in the block that begins.
  struct Player : ControlSink {
    /// For `p`.
    explicit Player(FullPiano& p) noexcept : piano(p) {}
    /// A hammer is thrown.
    void on_throw(const HammerThrow& t) noexcept BDSM_NONBLOCKING {
      piano.thrown(t, static_cast<int>(t.time - piano.start_));
    }
    /// The dampers and pedals at the block's start.
    void on_tick(const ControlFrame& f) noexcept BDSM_NONBLOCKING { piano.tick(f); }
    /// Everything has to be silent.
    void on_sound_off(std::int64_t /*time*/) noexcept BDSM_NONBLOCKING { piano.sound_off(); }
    FullPiano& piano;  ///< whose
  };

  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

  // -- Plan time ------------------------------------------------------------------------------------

  /// init()'s parts that can fail, after `ready_` was taken back.
  Status make(const FullPianoPlan& plan) noexcept;
  /// Which of the strings' keys each note and each damper has.
  void find_keys(const LoopSources& sources, const ControlSpec& control) noexcept;
  /// The board's two loops for these strings, and what each struck key has to know of them. `z`: room for
  /// [row][32] numbers.
  Status close_loops(double* z) noexcept;

  // -- The events, on one thread --------------------------------------------------------------------

  /// A hammer is thrown before sample `sample` of the block that begins.
  void thrown(const HammerThrow& t, int sample) noexcept BDSM_NONBLOCKING;
  /// The dampers and pedals at its start.
  void tick(const ControlFrame& f) noexcept BDSM_NONBLOCKING;
  /// "All sound off" in it.
  void sound_off() noexcept BDSM_NONBLOCKING;
  /// Every so many blocks: whether strings and board may be put to rest (the overview, "Asleep").
  void look() noexcept BDSM_NONBLOCKING;
  /// Strings and board at rest, which has to be the board's next work. There is silence now.
  void still() noexcept BDSM_NONBLOCKING;
  /// It is never to fall asleep.
  [[nodiscard]] bool lingers_for_ever() const noexcept BDSM_NONBLOCKING {
    return linger_looks_ == std::numeric_limits<double>::infinity();
  }
  /// The piano falls asleep if it may, now that it is at rest, and need not linger any longer.
  void sleep_if_it_may() noexcept BDSM_NONBLOCKING {
    asleep_ = silent_j_ > 0.0 && !(lingered_ < linger_looks_);
  }
  /// What is known of a pedal that will lift the dampers, at the end of a block.
  [[nodiscard]] Strings::Lift coming_lift() const noexcept BDSM_NONBLOCKING;

  // -- The way through a block, on one thread -------------------------------------------------------

  /// The first list of a block whose events are all known.
  rt::NextList first_list() noexcept BDSM_NONBLOCKING;
  /// The first row's next list that has any units, and all that one thread has to do on the way there.
  rt::NextList go_on() noexcept BDSM_NONBLOCKING;
  /// Opens the next list of the stage; false if it has no more.
  bool open_list() noexcept BDSM_NONBLOCKING;
  /// The board's step `i` out of `steps` in the open list, if there are so many.
  template <class Steps>
  bool open_step(const Steps& steps, int i) noexcept BDSM_NONBLOCKING;
  /// The one list of a phase of the strings.
  bool open_phase(LoopPhase phase, int i) noexcept BDSM_NONBLOCKING;
  /// Behind the last list of a stage: what one thread does there, and on to the next stage.
  void leave() noexcept BDSM_NONBLOCKING;
  /// The first list of a stage comes next.
  void enter(Stage stage) noexcept BDSM_NONBLOCKING {
    stage_ = stage;
    list_number_ = 0;
  }
  /// The strings choose the loop, and say what they pull.
  void enter_heads() noexcept BDSM_NONBLOCKING;
  /// The moves and forces of the block stand.
  void closed() noexcept BDSM_NONBLOCKING;
  /// The ears get the forces of the block under way, or nullptr. With that the second row can begin.
  void let_hear(const double* forces) noexcept BDSM_NONBLOCKING;

  /// Unit `unit` of a list, whichever row has it.
  void run(const List& list, int unit) noexcept BDSM_NONBLOCKING;
  /// Unit `unit` of the strings that are asked: they go through the block under the moves that they were
  /// given, and what they pull beyond all that the board was told is put down for it.
  void ask_unit(int unit) noexcept BDSM_NONBLOCKING;

  // -- For good, from init() ------------------------------------------------------------------------
  Board* board_ = nullptr;                    ///< the board
  Ears* ears_ = nullptr;                      ///< who listens
  std::unique_ptr<HeapArena> memory_;         ///< the strings', the case's, and the two arrays below
  Strings strings_;                           ///< all strings
  CaseAhead case_;                            ///< the knocks
  ControlLayer control_;                      ///< the player
  std::array<std::int8_t, kKeys> note_of_{};  ///< [the strings' key]: which key of the 88 it is
  std::array<std::int8_t, ControlSpec::kMaxKeys> key_of_note_{};       ///< key_of()
  std::array<std::int8_t, ControlSpec::kMaxDampers> key_of_damper_{};  ///< the same for a damper
  int dampers_ = 0;                                                    ///< how many the control layer has
  double silent_j_ = 0.0;                                              ///< FullPianoPlan::silent_j
  int look_every_ = 1;                                                 ///< blocks from one look() to the next
  bool ready_ = false;                                                 ///< ready()

  // -- The block under way: written by one thread between two lists, read by the units --------------
  Stage stage_ = Stage::over;  ///< where it is,
  int list_number_ = 0;        ///< how many lists of the stage have been opened,
  List list_;                  ///< and the last of them
  std::int64_t start_ = 0;     ///< the block's first sample, from open() or begin() on
  int ear_steps_ = 0;          ///< in how many lists the ears work
  int beside_ = 0;             ///< units of the second row's first list, until it has been opened
  int asked_rows_ = 0;         ///< how many rows are asked in this block,
  int look_ = 0;               ///< and how often they have been
  std::span<double> known_;    ///< [place in the list of asked rows][32]: dr as the board has it
  std::span<double> more_;     ///< the same places: what is new in it

  // -- Its second row, on a granule of its own: the first one's steps write beside it ---------------
  alignas(rt::kSharingGranule) int aside_lists_ = 0;  ///< how many lists it has, the empty ones among them,
  int aside_number_ = 0;                              ///< how many of them have been opened,
  List aside_;                                        ///< and the last of these

  // -- From block to block --------------------------------------------------------------------------
  alignas(rt::kSharingGranule) LoopRounds rounds_;  ///< set_rounds()
  bool asleep_ = false;                             ///< asleep()
  bool silent_ = false;        ///< a look() has found that it could sleep, and no hammer was thrown since
  double held_j_ = 0.0;        ///< what strings and board held then, at the most [J]
  double linger_looks_ = 0.0;  ///< so many looks more it stays awake then: linger_for()
  double lingered_ = 0.0;      ///< so many of them are over
  bool board_rests_ = false;   ///< the board has been cleared, and its far part has not run since
  bool cleared_ = false;  ///< in the block that begins everything was cleared, and nothing has come since
  int look_in_ = 1;       ///< blocks to the next look()
  Books books_;           ///< books()
};

// ===========================================================================================================
// Plan time
// ===========================================================================================================

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
Status FullPiano<Board, Ears>::init(const FullPianoPlan& plan, Board& board, Ears& ears) noexcept {
  ready_ = false;
  board_ = &board;
  ears_ = &ears;
  if (const Status s = make(plan); s != Status::ok) return s;
  ready_ = true;
  reset();
  return Status::ok;
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
Status FullPiano<Board, Ears>::make(const FullPianoPlan& plan) noexcept {
  // 1. The strings and hammers as the engine has them. They are needed only here.
  if (plan.piano == nullptr || plan.table == nullptr || !(plan.silent_j >= 0.0) || !set_rounds(plan.rounds))
    return Status::invalid_argument;
  const PianoSpec& piano = *plan.piano;
  if (invalid_field(piano) != nullptr) return Status::invalid_argument;
  HeapArena engine_strings(LoopSources::required_bytes(piano, *plan.table, plan.along));
  LoopSources sources;
  if (const Status s = sources.init(engine_strings, piano, *plan.table, plan.along, plan.metal);
      s != Status::ok)
    return s;

  // 2. The memory.
  std::size_t strings = 0;
  for (const LoopKeySource& key : sources.keys()) strings += at(key.unisons);
  // The board says in how many directions its strings are felt.
  const LoopRows rows{.strings = static_cast<int>(strings), .axes = board_->rows().axes};
  const std::size_t of_strings = Strings::required_bytes(sources.keys(), rows.axes);
  if (rows != board_->rows() || !ears_->fits(rows) || of_strings == 0) return Status::invalid_argument;
  memory_.reset(new (std::nothrow) HeapArena(
      of_strings +
      CaseAhead::required_bytes(piano, plan.mics, plan.case_delay, plan.case_kept, plan.case_spare) +
      2 * Arena::bytes_for<double, Arena::kMaxAlign>(rows.numbers())));
  if (memory_ == nullptr) return Status::out_of_memory;
  known_ = memory_->template alloc<double, Arena::kMaxAlign>(rows.numbers());
  more_ = memory_->template alloc<double, Arena::kMaxAlign>(rows.numbers());

  // 3. Everybody, and the loops between strings and board.
  if (const Status s = control_.configure(piano.control, piano.fs); s != Status::ok) return s;
  if (const Status s =
          case_.init(*memory_, piano, plan.mics, plan.case_delay, plan.case_kept, plan.case_spare);
      s != Status::ok)
    return s;
  if (const Status s = strings_.init(*memory_, sources.keys(), rows.axes); s != Status::ok) return s;
  if (memory_->failed()) return Status::out_of_memory;
  const std::size_t digits = Strings::scratch(sources.keys());
  HeapArena room(Arena::bytes_for<la::Dd>(digits) + Arena::bytes_for<double>(rows.numbers()));
  const std::span<la::Dd> scratch = room.alloc<la::Dd>(digits);
  const std::span<double> z = room.alloc<double>(rows.numbers());
  if (room.failed()) return Status::out_of_memory;
  if (const Status s = strings_.build(sources.keys(), 1.0 / piano.fs, scratch); s != Status::ok) return s;
  if (const Status s = close_loops(z.data()); s != Status::ok) return s;

  // 4. Who is whose, and when it looks whether it may sleep.
  linger_looks_ = 0.0;
  find_keys(sources, piano.control);
  silent_j_ = piano.sleep ? plan.silent_j : 0.0;
  look_every_ = std::max(static_cast<int>(std::ceil(piano.sleep_hold_s * piano.fs / kBlock)), 1);
  return Status::ok;
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::find_keys(const LoopSources& sources, const ControlSpec& control) noexcept {
  key_of_note_.fill(-1);
  for (std::size_t k = 0; k < sources.keys().size(); ++k) {
    const int key = sources.key(static_cast<int>(k));
    note_of_[k] = static_cast<std::int8_t>(key);
    key_of_note_[at(PianoSpec::kLowestNote + key)] = static_cast<std::int8_t>(k);
  }
  dampers_ = control.num_dampers;
  for (int d = 0; d < dampers_; ++d)
    key_of_damper_[at(d)] = static_cast<std::int8_t>(key_of(control.damper_key[d]));
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
Status FullPiano<Board, Ears>::close_loops(double* z) noexcept {
  std::array<int, kLoopKeyRows> rows{};
  std::array<double, at(kLoopKeyRows * kLoopKeyRows * kBlock)> answers{};
  for (const LoopDampers which : {LoopDampers::up, LoopDampers::down}) {
    strings_.answers(which, z);
    if (const Status s = board_->close_loop(which, z); s != Status::ok) return s;
    for (int k = 0; k < strings_.keys(); ++k) {
      const int n = strings_.rows_of(k, rows.data());
      (void)board_->local(which, rows.data(), n, answers.data());
      strings_.set_local(k, which, answers.data());
    }
  }
  return Status::ok;
}

// ===========================================================================================================
// Between two blocks
// ===========================================================================================================

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::clear() noexcept BDSM_NONBLOCKING {
  if (!ready_) return;
  still();
  sleep_if_it_may();
  case_.clear();
  ears_->clear();
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::reset() noexcept BDSM_NONBLOCKING {
  if (!ready_) return;
  control_.reset();
  still();
  sleep_if_it_may();
  case_.reset();
  ears_->reset();
  books_ = Books{};
  cleared_ = false;
  start_ = 0;
  stage_ = Stage::over;
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::still() noexcept BDSM_NONBLOCKING {
  strings_.clear();
  board_->clear();
  board_rests_ = true;
  look_in_ = look_every_;
  silent_ = true;
  held_j_ = lingered_ = 0.0;
}

/// Declared in the class. The time is counted in looks, for the piano falls asleep only at one of them.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::linger_for(double seconds) noexcept BDSM_NONBLOCKING {
  if (!ready_) return;
  if (lingers_for_ever()) lingered_ = 0.0;
  linger_looks_ = std::fmax(seconds, 0.0) * control_.fs() / (static_cast<double>(look_every_) * kBlock);
  if (lingers_for_ever()) asleep_ = false;
}

// ===========================================================================================================
// The events
// ===========================================================================================================

/// Declared in the class. The key's damper lifts at that sample, which the strings know by themselves.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::thrown(const HammerThrow& t, int sample) noexcept BDSM_NONBLOCKING {
  const int k = key_of(t.key);
  if (k < 0 || !strings_.strike(k, sample, t.speed_mps, t.una_corda)) return;
  asleep_ = silent_ = cleared_ = false;
  case_.key_landed(t.key, t.speed_mps, sample);
}

/// Declared in the class. A block begins on a control tick, always: this comes once, at its first sample,
/// but behind what is thrown there. Such a key's damper is up in the frame, too, unless the key was let
/// go in the very sample in which it was pressed: then the damper begins to come down a block after the
/// engine's.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::tick(const ControlFrame& f) noexcept BDSM_NONBLOCKING {
  for (int d = 0; d < dampers_; ++d)
    if (const int k = key_of_damper_[at(d)]; k >= 0) strings_.set_damper(k, f.engagement[d]);
  case_.pedals(f);
}

/// Declared in the class. A host that stops sends it on all sixteen channels: once is enough.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::sound_off() noexcept BDSM_NONBLOCKING {
  if (!cleared_) clear();
  cleared_ = true;
}

/// Declared in the class. The strings are asked first, and they stop as soon as it is too much: while the
/// piano sounds that is after the first one. What the board holds takes a pass over all its modes, a
/// third of a millisecond. So it is asked only when the strings are silent; then they all sleep, and the
/// block has the time. While the piano lingers it has not, but once is enough: only a hammer brings new
/// energy. And if it is to stay awake for ever nobody has to be asked.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::look() noexcept BDSM_NONBLOCKING {
  if (asleep_ || !(silent_j_ > 0.0) || --look_in_ > 0) return;
  look_in_ = look_every_;
  if (lingers_for_ever()) return;
  if (!silent_) {
    double held = strings_.energy_at_most(silent_j_);
    if (!(held <= silent_j_)) return;  // so written that what is no number is loud
    held += board_->energy();
    if (!(held <= silent_j_)) return;
    silent_ = true, held_j_ = held, lingered_ = 0.0;
  } else {
    lingered_ += 1.0;
  }
  if (lingered_ < linger_looks_) return;
  books_.slept += held_j_;
  still();
  asleep_ = true;
}

/// Declared in the class. A pedal moves smoothly to where the last message has sent it, so there are some
/// blocks between the message and the moment when the first damper lifts: enough for the strings to get
/// ready (loop_strings.hpp, "A pedal goes down"). `soon` has to be said kNotice blocks before. But the
/// player may press the pedal in the very next sample. So it is also said when the pedal is where a
/// sudden press would lift the dampers within that time: somewhere on its way, that is, or not all the
/// way up. If that is so even for a pedal that is up, because it moves fast or bites early, no warning
/// helps, and only what the pedal is really about to do counts; otherwise the strings would be on the
/// alert for ever.
template <BoardInLoop Board, EarsInLoop Ears>
LoopStrings::Lift FullPiano<Board, Ears>::coming_lift() const noexcept BDSM_NONBLOCKING {
  Strings::Lift lift = Strings::Lift::none;
  const ControlSpec& spec = control_.spec();
  for (int i = 0; i < spec.num_pedals; ++i) {
    const PedalSpec& pedal = spec.pedals[i];
    if (pedal.role != PedalRole::lift) continue;
    // What is left of its way when the time of notice is over.
    const double samples = pedal.smoothing_s * control_.fs();
    const double left = samples > 0.0 ? std::exp(-Strings::kNotice * kBlock / samples) : 0.0;
    const double now = control_.pedal_position(i), goal = control_.pedal_value(i) / 127.0;
    const double farthest = pedal.curve.lift(1.0 - left) > 0.0 ? goal : 1.0;
    const double then = farthest + (now - farthest) * left;
    if (pedal.curve.lift(std::fmax(now, then)) > 0.0) return Strings::Lift::soon;
    if (pedal.curve.lift(goal) > 0.0) lift = Strings::Lift::coming;
  }
  return lift;
}

// ===========================================================================================================
// The way through a block
// ===========================================================================================================

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
rt::NextList FullPiano<Board, Ears>::begin(const TimedMidi* messages, int count) noexcept BDSM_NONBLOCKING {
  if (!ready_) return {.units = 0, .result = true};
  open();
  Player player(*this);
  control_.process(messages, count, kBlock, player);
  return first_list();
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::open() noexcept BDSM_NONBLOCKING {
  start_ = control_.now();
  cleared_ = false;
  look();
}

/// Declared in the class. The control layer leaves a tick that is due now to the samples that come behind
/// it.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::pass(int samples) noexcept BDSM_NONBLOCKING {
  const int left = static_cast<int>(start_ + kBlock - control_.now());
  Player player(*this);
  if (ready_) control_.process(nullptr, 0, std::clamp(samples, 0, left), player);
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::message(const TimedMidi& message) noexcept BDSM_NONBLOCKING {
  Player player(*this);
  if (ready_) control_.process(&message, 1, 0, player);
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
rt::NextList FullPiano<Board, Ears>::go() noexcept BDSM_NONBLOCKING {
  if (!ready_) return {.units = 0, .result = true};
  pass(kBlock);
  return first_list();
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
rt::NextList FullPiano<Board, Ears>::first_list() noexcept BDSM_NONBLOCKING {
  if (board_rests_) {
    enter(Stage::rest);
  } else {
    enter_heads();
  }
  return go_on();
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
rt::NextList FullPiano<Board, Ears>::next() noexcept BDSM_NONBLOCKING {
  return go_on();
}

/// Declared in the class. Some lists have nothing in them: they are passed over.
template <BoardInLoop Board, EarsInLoop Ears>
rt::NextList FullPiano<Board, Ears>::go_on() noexcept BDSM_NONBLOCKING {
  int units = 0;
  while (units == 0 && stage_ != Stage::over) {
    // Here the last list that was opened is over.
    if (open_list())
      units = list_.units();
    else
      leave();
  }
  return {.units = units, .beside = std::exchange(beside_, 0)};
}

/// Declared in the class. The ears' steps, and the case with the first of them; then, but in a sleeping
/// piano, the strings. When they begin the block can be heard, and also if there is nothing for them to do.
template <BoardInLoop Board, EarsInLoop Ears>
rt::NextList FullPiano<Board, Ears>::next_beside() noexcept BDSM_NONBLOCKING {
  while (aside_number_ < aside_lists_) {
    const int i = aside_number_++;
    const bool last = aside_number_ == aside_lists_;  // the strings'
    aside_ = List{};
    if (last && !asleep_) {
      aside_.phase = LoopPhase::finish;
      aside_.said = strings_.begin(LoopPhase::finish);
    } else if (!last) {
      aside_.knocks = i == 0 ? 1 : 0;
      if (i < ear_steps_) aside_.heard = ears_->open(aside_.ear = i);
    }
    if (aside_.units() > 0) return {.units = aside_.units(), .result = last};
  }
  return {.units = 0, .result = true};
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
bool FullPiano<Board, Ears>::open_list() noexcept BDSM_NONBLOCKING {
  const int i = list_number_++;
  list_ = List{};
  switch (stage_) {
    case Stage::over:
      return false;
    case Stage::rest:
      return open_step(Board::kFar, i);
    case Stage::heads:
      return open_phase(LoopPhase::pulls, i);
    case Stage::closing:
      return open_step(Board::kClosing, i);
    case Stage::begin:
      return open_step(Board::kBegin, i);
    case Stage::peek:
      return open_step(Board::kPeek, i);
    case Stage::asking:
      return open_phase(LoopPhase::deviation, i);
    case Stage::again:
      return open_step(Board::kAgain, i);
    case Stage::finish:
      return open_step(Board::kFinish, i);
    case Stage::after:
      return !asleep_ && open_step(Board::kFar, i);
  }
  return false;
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
template <class Steps>
bool FullPiano<Board, Ears>::open_step(const Steps& steps, int i) noexcept BDSM_NONBLOCKING {
  if (at(i) >= std::size(steps)) return false;
  list_.step = steps[at(i)];
  list_.moved = board_->units(list_.step);
  return true;
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
bool FullPiano<Board, Ears>::open_phase(LoopPhase phase, int i) noexcept BDSM_NONBLOCKING {
  if (i > 0) return false;
  list_.phase = phase;
  list_.said = strings_.begin(phase);
  return true;
}

/// Declared in the class: the overview's table, "one".
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::leave() noexcept BDSM_NONBLOCKING {
  switch (stage_) {
    case Stage::over:
      return;
    case Stage::rest:
      board_rests_ = false;
      if (!asleep_) return enter_heads();
      let_hear(nullptr);
      return enter(Stage::after);
    case Stage::heads: {
      board_->set_pulls(strings_.pulls());
      asked_rows_ = strings_.irregular();
      look_ = 0;
      const int few = strings_.rows().axes == kLoopAxes ? rounds_.few_along : rounds_.few;
      // Only the way for few can ask a second time.
      return enter(asked_rows_ > 0 && (asked_rows_ <= few || rounds_.looks > 1) ? Stage::begin
                                                                                : Stage::closing);
    }
    case Stage::begin:
      board_->ask(strings_.irregular_rows(), asked_rows_);
      return enter(Stage::peek);
    case Stage::closing:
      if (asked_rows_ == 0) return closed();
      [[fallthrough]];
    case Stage::peek:
    case Stage::again:
      strings_.give_moves(board_->moves());
      return enter(Stage::asking);
    case Stage::asking:
      board_->more_pull(strings_.irregular_rows(), asked_rows_, more_.data());
      return enter(++look_ < rounds_.looks ? Stage::again : Stage::finish);
    case Stage::finish:
      return closed();
    case Stage::after:
      return enter(Stage::over);
  }
}

/// Declared in the class. While everything sleeps, the block goes by without strings and board.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::enter_heads() noexcept BDSM_NONBLOCKING {
  if (asleep_) {
    let_hear(nullptr);
    return enter(Stage::after);
  }
  const LoopDampers which = strings_.choose_loop();
  strings_.use_loop(which);
  (void)board_->use(which);  // both were made by init()
  strings_.give_free_moves(board_->free_moves(), board_->steady(), board_->swinging());
  enter(Stage::heads);
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::closed() noexcept BDSM_NONBLOCKING {
  // 1. The sound of the block: what the bridges feel, and what falls on the case.
  let_hear(board_->forces());
  for (const int k : strings_.struck_keys())
    for (const LoopKey::Catch& c : strings_.hammer(k).catches()) {
      case_.hammer_landed(note_of_[at(k)], c.energy, c.sample);
      books_.caught += c.energy;
    }
  books_.thrown += strings_.brought();
  // 2. What is known of the next block. (Its first message may change it: then tick() says so, and the
  //    strings that are concerned say anew what they pull.)
  for (int d = 0; d < dampers_; ++d)
    if (const int k = key_of_damper_[at(d)]; k >= 0) strings_.set_damper(k, control_.engagement_now(d));
  strings_.expect_dampers(coming_lift());
  // 3. The moves of this one.
  strings_.give_moves(board_->moves());
  strings_.give_forces(board_->forces());
  enter(Stage::after);
}

/// Declared in the class. The second row's first list is found out here and opened by whatever comes behind
/// this step: until then nobody runs a unit of it, so the case may still hear of what has landed on it.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::let_hear(const double* forces) noexcept BDSM_NONBLOCKING {
  ears_->hear(start_, forces);
  ear_steps_ = ears_->steps();
  aside_lists_ = std::max(ear_steps_, 1) + 1;  // the case has one in any case, and the strings the last
  aside_number_ = 0;
  beside_ = next_beside().units;
}

// ===========================================================================================================
// The units
// ===========================================================================================================

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::unit(int unit) noexcept BDSM_NONBLOCKING {
  run(list_, unit);
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::unit_beside(int unit) noexcept BDSM_NONBLOCKING {
  run(aside_, unit);
}

/// Declared in the class.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::run(const List& list, int unit) noexcept BDSM_NONBLOCKING {
  if (unit < list.knocks) return case_.run();
  unit -= list.knocks;
  if (unit < list.heard) return ears_->run(list.ear, unit);
  unit -= list.heard;
  if (unit >= list.said) return board_->run(list.step, unit - list.said);
  if (list.phase == LoopPhase::deviation) return ask_unit(unit);
  strings_.run_unit(list.phase, unit);
}

/// Declared in the class. The strings write dr into lines of their own rows, the board wants the lines of
/// the rows that are asked, one behind the other, and only what is new in them.
template <BoardInLoop Board, EarsInLoop Ears>
void FullPiano<Board, Ears>::ask_unit(int unit) noexcept BDSM_NONBLOCKING {
  strings_.run_unit(LoopPhase::deviation, unit);
  int first = 0, count = 0;
  strings_.rows_of_unit(unit, first, count);
  for (int i = first; i < first + count; ++i) {
    const double* const now = strings_.deviations() + kBlock * strings_.irregular_rows()[i];
    double* const known = known_.data() + kBlock * i;
    double* const more = more_.data() + kBlock * i;
    for (int m = 0; m < kBlock; ++m) {
      more[m] = look_ == 0 ? now[m] : now[m] - known[m];
      known[m] = now[m];
    }
  }
}

}  // namespace bdsm
