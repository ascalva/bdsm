#pragma once
// -- Engine / MicsInLoop: the movable microphones' part inside a full piano ---------------------------------
// OBJECT:    MicsInLoop, the filters of four movable microphones as the ears of a piano on the full
//            soundboard (assemblies/loop_microphones.hpp), with what a player sets of them, kept where the
//            threads that play the piano can use it.
// INVARIANT: a change of the player's acts in the block of the piano that its sample falls into, whatever
//            the host's buffers and however many threads there are; nothing here is ever touched by two
//            threads at once, but for the sound that can be heard and the tables that somebody else makes;
//            no function on the audio path allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_full_grand.cpp ("the ears' half and the desk's half agree", "the same bits whatever
//            the blocks", "... whatever the threads", "the first sample has the right filters", "a microphone
//            that moves"); static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the
//            compiler has it.
// SEE:       grand_microphones.hpp (the other half: the rig, the case, the desk, the tables; and the model of
//            all of it); mic_delays.hpp (the rule that both halves go by); full_grand.hpp (the piano, and how
//            a change gets here); loop_microphones.hpp (the filters in blocks).
//
// Two halves. On the simplified and on the small live board the audio thread steps the piano itself, sample
// by sample, and has its microphones at hand between two samples. The full piano goes in blocks of 32, which
// any of six threads may begin (assemblies/full_player.hpp), one or two blocks away from where the audio
// thread is. What the filters go by therefore cannot be the audio thread's:
//
//   the audio thread's half (GrandMicrophones)           the ears' half (this file)
//   the rig out of its box: who is on, how the ways      hears of it by change(), in the piano's own ring of
//     count; the trims                                     events, at the sample at which it was set
//   the box that says where a new table stands: the      finds the same table in the filters, once their next
//     case's delay and loudness, and the picture           round has taken it in, and works out the delays
//   the sound of the last samples, the case, the desk    before each block tells the filters how much to
//                                                          delay, then hands them the forces
//
// Both work out the delays by the same rule from the same numbers, so they agree without talking.
//
// Two directions or three. Which points of the bridges a string's end pushes the small live board knows, for
// the directions that it has: up and down, and across. A piano with the metal in the bass pulls along its
// strings as well (full_grand.hpp), and for that the microphones' own file has points and patterns
// (output/mic_points.hpp). Whoever makes the filters then says it for all three.
//
// When nobody plays. A thread that prepares, or that puts another piano into the place of the one that
// plays, may call change(), settle() and reset() itself, after the piano's last block is done
// (FullPlayer::finish).
//
// Not here: who makes the tables and where a microphone stands; levels, pans and the case; whether anybody
// lends these ears to a piano at all (full_grand.hpp, LentEars).

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/live_microphones.hpp"
#include "bdsm/assemblies/loop_microphones.hpp"
#include "bdsm/config.hpp"
#include "bdsm/engine/mic_delays.hpp"
#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm::engine {

/// The ears' half (the overview): a full piano's ears, as EarsInLoop has them. It owns no memory: the arena
/// and the plan of the filters must outlive it. Neither copyable nor movable: the piano holds its address.
class MicsInLoop {
 public:
  using Filters = LoopMicrophones::Filters;    ///< who makes the sound
  static constexpr int kMics = MicRig::kMics;  ///< microphones
  /// How many samples behind the present one can still be read: at least what a full piano's player asks for
  /// (FullPlayer::kKept).
  static constexpr int kKept = 64 * kLoopBlock;

  // What a change() is about:
  static constexpr int kTravel = 0;                ///< how the travel times count, a MicTravel as a number
  static constexpr int kOn = 1;                    ///< kOn + m: microphone m is on (1) or off (0)
  static constexpr int kTrim = kOn + kMics;        ///< kTrim + m: its trim [samples]
  static constexpr int kSettings = kTrim + kMics;  ///< so many of them have a value that stays
  static constexpr int kListen = kSettings;        ///< to work on for so many samples, for a new table's sake

  /// Not ready until init().
  MicsInLoop() noexcept = default;
  MicsInLoop(const MicsInLoop&) = delete;
  MicsInLoop& operator=(const MicsInLoop&) = delete;

  // =========================================================================================================
  // Nobody plays
  // =========================================================================================================

  /// Arena bytes that init() takes; 0 for what it refuses.
  [[nodiscard]] static std::size_t required_bytes(const LiveBoard& b, Filters::Spec s) noexcept {
    HeapArena room(LiveMicrophones::way_bytes(2 * b.strings()));
    return take_ends(s, b, room) ? LoopMicrophones::required_bytes(s, kKept) : 0;
  }
  /// The filters `s` for a full piano that has the strings of the small live board b, silent and without
  /// tables. If `s` has inputs, they are the rows of the piano's loop, and it says which points each of them
  /// pushes. If it has none, they are the ends that the small board has. The two boards stand for one and the
  /// same, so an end of a string pushes the same four points of the bridge in both; and both count the ends
  /// alike: all strings up and down, then all of them across. What LoopMicrophones::init() says.
  Status init(Arena& arena, const LiveBoard& b, Filters::Spec s) noexcept {
    HeapArena room(LiveMicrophones::way_bytes(2 * b.strings()));
    if (!take_ends(s, b, room)) return Status::out_of_memory;
    delays_ = MicDelays{};
    return ears_.init(arena, s, kKept);
  }
  /// The filters, for whoever makes their tables, on any thread.
  [[nodiscard]] Filters& filters() noexcept BDSM_NONBLOCKING { return ears_.filters(); }
  /// Every table that has been handed over takes its place, with its delay as the rule has it, and what
  /// sounded is forgotten: the next sample is the first. The ways are known only when the filters have taken
  /// the tables in, and a delay that is set afterwards would glide there; so it takes two turns, some
  /// milliseconds each.
  void settle() noexcept {
    ears_.settle();
    aim();
    ears_.settle();
  }

  // =========================================================================================================
  // Whoever begins a block, between two messages (FullPlayerPlan::changed)
  // =========================================================================================================

  /// One of the things above is so from this block on. Anything else is ignored.
  void change(int what, double value) noexcept BDSM_NONBLOCKING {
    if (what == kTravel) {
      delays_.travel = static_cast<MicTravel>(std::clamp(static_cast<int>(value), 0, kMicTravels - 1));
    } else if (what >= kOn && what < kTrim) {
      delays_.on[at(what - kOn)] = value != 0.0;
      filters().set_on(what - kOn, value != 0.0);
    } else if (what >= kTrim && what < kSettings) {
      delays_.trim[at(what - kTrim)] = value;
    } else if (what == kListen) {
      ears_.listen_for(static_cast<int>(value));
    }
  }

  // =========================================================================================================
  // What the piano asks of its ears (assemblies/full_piano.hpp, EarsInLoop)
  // =========================================================================================================

  /// They are made for these rows.
  [[nodiscard]] bool fits(LoopRows rows) const noexcept { return ears_.fits(rows); }
  /// The next block and its forces [N], or none. The delays first, for a table may have come since the last
  /// one, and everything that the player has turned acts from here on.
  void hear(std::int64_t first, const double* forces) noexcept BDSM_NONBLOCKING {
    aim();
    ears_.hear(first, forces);
  }
  /// In how many lists they work in this block.
  [[nodiscard]] int steps() const noexcept BDSM_NONBLOCKING { return ears_.steps(); }
  /// Step `step` begins; how many units it has.
  int open(int step) noexcept BDSM_NONBLOCKING { return ears_.open(step); }
  /// Unit `unit` of it.
  void run(int step, int unit) noexcept BDSM_NONBLOCKING { ears_.run(step, unit); }
  /// What rings inside is gone; what can be heard already stays.
  void clear() noexcept BDSM_NONBLOCKING {
    aim();
    ears_.clear();
  }
  /// A new beginning, at sample 0, with every delay where it is going.
  void reset() noexcept BDSM_NONBLOCKING {
    aim();
    ears_.reset();
  }

  // =========================================================================================================
  // What is heard
  // =========================================================================================================

  /// LoopMicrophones::heard_after().
  [[nodiscard]] std::int64_t heard_after(std::int64_t blocks) const noexcept BDSM_NONBLOCKING {
    return ears_.heard_after(blocks);
  }
  /// Microphone m's sound in the samples `first` to first + n - 1 [Pa]: LoopMicrophones::sound(). For the
  /// audio thread, also while later blocks are under way.
  void sound(int m, std::int64_t first, int n, double* out) const noexcept BDSM_NONBLOCKING {
    ears_.sound(m, first, n, out);
  }
  /// They have nothing in them and nothing to do. While no block is under way.
  [[nodiscard]] bool rests() const noexcept BDSM_NONBLOCKING { return ears_.rests(); }

 private:
  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// The small board's ends into a spec without inputs. The arrays lie in `room`, and the filters read them
  /// in their init() alone. False: there is no memory for them.
  static bool take_ends(Filters::Spec& s, const LiveBoard& b, Arena& room) noexcept {
    if (s.inputs == 0) LiveMicrophones::take_way(s, b, 2 * b.strings(), room, [](int end) { return end; });
    return !room.failed();
  }
  /// The delays by the rule, to the filters, which take them with their next round.
  void aim() noexcept BDSM_NONBLOCKING {
    for (int m = 0; m < kMics; ++m) {
      delays_.has[at(m)] = filters().has_table(m);
      delays_.way[at(m)] = filters().way(m);
    }
    const auto offset = delays_.offsets();
    for (int m = 0; m < kMics; ++m) filters().set_offset(m, offset[at(m)]);
  }

  LoopMicrophones ears_;  ///< the filters, and the sound that they have made
  MicDelays delays_;      ///< what the player has set, as far as the piano's blocks have come
};

}  // namespace bdsm::engine
