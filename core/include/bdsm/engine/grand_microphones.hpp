#pragma once
// -- Engine / GrandMicrophones: four microphones around the piano, from its strings to its outputs ---------
// OBJECT:    GrandMicrophones, everything between a piano on a computed soundboard, the small live one or the
//            full one, and its stereo sound when a player has microphones to set up: the filters that hear
//            the board, the builder and the placer that make them for any place, the knocks of the case as
//            each microphone hears them, the travel times, the desk that mixes all of it, and the outputs
//            that have the microphones before the mix.
// INVARIANT: the sound depends on the piano's events, on the rig and the parameters and on the samples at
//            which they act, never on a host's blocks or on who does the work; a microphone hears the board
//            and the case by one rule for the travel time; with settle() called after prepare the first
//            sample already has the right filters; what the audio thread calls allocates nothing, locks
//            nothing and calls no system.
// ENFORCED:  test: test_grand_microphones.cpp ("the filters' own sound at the desk", "the same bits whatever
//            the blocks and the threads", "how the travel times count", "the case at a microphone's place",
//            "asleep they cost nothing, and wake", "a place that changes while it plays", "outputs of their
//            own", "refusals"), all of them on the small live board; test_full_grand.cpp (the full one);
//            static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests where the compiler has it.
// SEE:       ADR-0007 6 and 13 (what a microphone is, and how it follows a hand); mic_rig.hpp (what is set
//            up); mic_delays.hpp (how the travel times count); live_microphones.hpp (the filters on the
//            small live board's threads); mics_in_loop.hpp (the filters inside a full piano);
//            mic_placer.hpp (tables for places); mic_desk.hpp (the mix); grand_piano.hpp (the pianos, and
//            who owns this).
//
// From a string to a loudspeaker:
//
//   the forces of the strings' ends on the bridges       the piano tells them, sample by sample
//     -> what each microphone hears of the board         a filter for its place, aim and kind [Pa]
//     +  what it hears of the case                       the knocks, softer and later with the distance [Pa]
//     -> level, pan, polarity, mute, solo                the desk
//   left and right [Pa]                                  the instrument's gain and limiter follow
//
// An output of the microphones' own (mic_rig.hpp) has the same pressures by a desk of its own, at which each
// microphone that goes there stands at level 1 all on its own side, and its polarity is the only thing that a
// player sets. So a host that gives them the mix's levels and pans has the mix again, and a microphone that
// is joined to an output, or taken off it, comes and goes as softly as by a mute. Such an output is worked
// out only when somebody asks for it: own().
//
// The travel time. A sound needs 2.9 ms for a meter. The filters hold it apart from the sound itself, as a
// number for each microphone, its way: how much later than the filters' own beginning it arrives. A player
// chooses how the ways count:
//
//   nearest first   the way of the nearest microphone that is on is taken off all of them. A far microphone
//                   is then no delay to the fingers, and the difference between two stays what it is
//   real            as far away as they stand
//   aligned         every way taken off itself: all at once
//
// and may add up to 10 ms to each, or take them away (its trim). The filters cannot give a sound earlier than
// 80 samples after its force, 1.7 ms; that is where a way of zero stands.
//
// The case. Its knocks (keys, hammers and pedals landing) don't go through the board, so no filter has them.
// The piano computes them at its two built-in microphones, 2.5 m away. The case is small against the
// distance, so what a microphone hears elsewhere is the same sound with another loudness and another delay:
//
//   p(r, t) = (r_0 / r) p_0(t - (r - r_0) / c)
//
// r the distance from the case's middle, below the keyboard, and r_0 that of the built-in one. The left
// microphone of a pair takes the left one's sound, the right one the right one's. Nearer than kNearCase the
// case is no longer small, and r stays there. All that was done to the board's sound is done to it too: the
// filter's loudness correction (MicSetting::even) and the rule for the ways.
//
// On the full soundboard. Everything so far holds for either board. But a full piano goes in blocks, which
// any of its threads may begin, and the filters hear the forces from whoever does (full_grand.hpp). So
// whatever sets them has to be there as well, and this class then has two halves: MicsInLoop with the
// filters and their delays, inside the piano; and here the rig, the tables, the case and the desk. At each
// control tick this half tells the other one what has changed, through the piano's own ring of events, so
// that it acts at that sample. The sound of the last samples lies ready for mix() when the piano comes back.
// Such ears need no waking: they work as long as they have something in them, beside the piano's own work.
// The rest of this overview is about the small live board, where the audio thread does it all.
//
// A full piano may have the metal in the bass (full_grand.hpp). Its strings then pull along themselves as
// well, and the microphones hear that by patterns of its own, which the board's file has beside the others
// (output/mic_pulls.hpp). Files with these do for every piano: whoever doesn't pull there is heard by the
// old patterns alone, bit for bit as with files that have no others.
//
// Asleep. A piano that nobody plays sleeps and costs nothing, but its microphones still ring: the filters
// hold three seconds. When those are over and nothing changes any more, the filters stop too: nobody tells
// them zeros, no thread is woken for them. A note, or a new table for a microphone, wakes them. All that is
// decided at the control ticks, so it is the same however a host cuts its blocks.
//
// Who calls what:
//
//   the preparing thread   init(), share_threads(), leave(), settle(): no audio runs, no helper is in work()
//   the message thread     arrange(), shown(), allowed()
//   helper threads         work(): one table's next piece, whenever arrange() has asked for something
//   who puts another       leave(), move_to(), share_threads(), as the audio thread has left the piano: the
//   piano into place       message thread and the helpers go on (change_over.hpp)
//   the audio thread       everything from "The audio thread" on
//
// A change of the rig. arrange() puts it into a box, which the audio thread looks into at its next tick, and
// asks the placer for the tables of the microphones that have moved. When one is ready it fades in (20 ms),
// its way glides to the new length, and shown() says where the microphone is heard now.
//
// Memory, at 48 kHz: the builder 83 MB, the filters 16 MB, and 10 MB for each of the eight tables. The two
// files, 1.0 GB for the grand of 211 cm and 1.8 GB for that of 274 cm, are read where they lie: whoever has
// them maps them, and they must stay. What the audio thread reads, the filters and the tables, somebody may
// keep in place while the piano sleeps (keep()); the builder and the files are for whoever makes a table, who
// may wait for them.
//
// Not here: the helper threads and the files (the front end's); the parameters' numbers and their glide in
// decibels (grand_piano.hpp); more than four microphones and other states of the lid (ADR-0007 13.6).

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/live_microphones.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/engine/full_grand.hpp"
#include "bdsm/engine/mic_delays.hpp"
#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/mics_in_loop.hpp"
#include "bdsm/output/gliding_delay.hpp"
#include "bdsm/output/mic_builder.hpp"
#include "bdsm/output/mic_desk.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_placer.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/output/mic_pulls.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/memory_keeper.hpp"
#include "bdsm/rt/newest.hpp"
#include "bdsm/tables/mode_table.hpp"

namespace bdsm::engine {

/// The microphones of one piano (the overview). It owns its memory; the two files' bytes and the piano must
/// outlive it, or a leave(). Neither copyable nor movable: the piano holds its address.
class GrandMicrophones {
 public:
  /// The piano on the small live board, one of the two that they can hear; the other is FullGrand.
  using LivePiano = Piano<double, LiveBodyAhead>;
  using Placer = output::MicPlacer;  ///< who makes the tables

  static constexpr int kMics = MicRig::kMics;   ///< microphones
  static constexpr int kOwn = kMicOutputs - 1;  ///< outputs of their own, besides the mix
  static constexpr int kTables = kMics + 4;     ///< the filters' tables: enough for a hand
  static constexpr double kNearCase = 0.3;      ///< nearer to the case nothing gets louder [m]
  static constexpr double kMostTrimS = 0.010;   ///< the most that a trim adds or takes [s]
  static constexpr double kFarthestS = 0.040;   ///< the longest way that is kept [s]: 13 m
  static constexpr double kGlideS = output::MicDesk::kSmoothingS;  ///< how the case's loudness glides [s]

  GrandMicrophones() noexcept = default;
  /// Lets go of the piano first.
  ~GrandMicrophones() { leave(); }
  GrandMicrophones(const GrandMicrophones&) = delete;
  GrandMicrophones& operator=(const GrandMicrophones&) = delete;

  // =========================================================================================================
  // The preparing thread: no audio runs, and no helper is in work()
  // =========================================================================================================

  /// What is wrong with two files as the microphones of the live board whose table is `live`: the name of the
  /// first array that is missing or doesn't fit ("microphones.board": they were made for another table), or
  /// null. `pulls`: three for a piano with the metal in the bass, for which files without patterns along the
  /// strings lack something. Reads the whole table for its fingerprint, some ten milliseconds.
  [[nodiscard]] static const char* misfit(std::span<const std::byte> live, std::span<const std::byte> board,
                                          std::span<const std::byte> air,
                                          output::MicPulls pulls = output::MicPulls::two) noexcept;

  /// The microphones of `piano`, which was built on `live` (whose table's file is `live_file`), set up as
  /// `rig` says, silent and without tables until settle() or work(). `ahead`: the most participants of the
  /// board's group of threads. invalid_argument for files that misfit() names something in, and for a number
  /// that MicFilters refuses; out_of_memory. Either leaves them unusable.
  Status init(LivePiano& piano, const LiveBoard& live, std::span<const std::byte> live_file,
              std::span<const std::byte> board, std::span<const std::byte> air, const MicRig& rig,
              int ahead) noexcept;
  /// The microphones of a piano on the full board, which has been made with the same strings as `live`, the
  /// small one of the same soundboard: the files belong to that one's table, and the points of the bridges
  /// are its own. For a piano with the metal in the bass they need patterns for it. All else as above.
  Status init(FullGrand& piano, const LiveBoard& live, std::span<const std::byte> live_file,
              std::span<const std::byte> board, std::span<const std::byte> air, const MicRig& rig) noexcept;
  /// The threads that make the small live board's passes work on the filters too. After that piano's
  /// bind_board_executor(); not_ready without, and for the full board, whose own threads have them anyway.
  Status share_threads() noexcept {
    return piano_ != nullptr ? mics_.share_threads(*piano_) : Status::not_ready;
  }
  /// They let go of the piano and of its threads: before it loses either. The next tick listens again. (To
  /// one on the full board only move_to() does.)
  void leave() noexcept;
  /// They hear another piano from now on, one made from the same table and with the same case, and what
  /// sounded is forgotten; the places, the tables and the desk stay. It writes 30 MB, some milliseconds. For
  /// the thread that puts another piano into the place of the one that plays (grand_piano.hpp), while the
  /// audio thread has left it; the old one must still be there. The message thread and the helpers may go on
  /// meanwhile. share_threads() again afterwards.
  void move_to(LivePiano& piano) noexcept;
  /// The same from one on the full board to another. Its executor's workers have been let go
  /// (FullGrand::unbind_executor), or are about to be.
  void move_to(FullGrand& piano) noexcept;
  /// What the audio thread hears with goes into `keeper`'s hands (rt/memory_keeper.hpp), some 100 MB, until
  /// the next init() makes it anew; null: into nobody's.
  void keep(rt::MemoryKeeper* keeper) noexcept;
  /// Every microphone has the table for where it stands, made on this thread if it isn't there yet (80 ms
  /// each), and what sounded is forgotten: the next sample is the first. For a front end after each
  /// prepare() on an ordinary thread: a project then has its microphones from its first sample on, and a
  /// render repeats. out_of_memory if there is no room to work in.
  Status settle() noexcept;

  // =========================================================================================================
  // The message thread, and the helpers
  // =========================================================================================================

  /// Set up as `rig` says. Returns at once: what needs a new table is heard when the helpers have made it,
  /// so tell them. One thread at a time.
  void arrange(const MicRig& rig) noexcept;
  /// Where microphone `mic` is heard now, if that has changed since the last call: for a picture that follows
  /// the sound. One thread at a time.
  bool shown(int mic, output::MicHeard& to) noexcept { return shown_[at(mic)].take(to); }
  /// The nearest place to `place` at which a microphone may be. Any thread.
  [[nodiscard]] output::Vec3 allowed(output::Vec3 place) const noexcept { return placer_.allowed(place); }
  /// The corners of the soundboard's outline in the piano's frame, x and y of each in a row [m]; none for a
  /// board that fills its rectangle. They lie in the board's file. Any thread.
  [[nodiscard]] TableArray outline_m() const noexcept { return builder_.outline_m(); }
  /// What the listed places need to know of this piano. Any thread.
  [[nodiscard]] PianoPlan plan() const noexcept;
  /// A helper's next piece of work (MicPlacer::work), with scratch_bytes() of its own at a multiple of 64.
  /// Any number of threads, but not the audio thread.
  Placer::Work work(std::byte* scratch) noexcept { return placer_.work(scratch); }
  /// How much scratch a helper needs.
  [[nodiscard]] std::size_t scratch_bytes() const noexcept { return builder_.scratch(); }

  // =========================================================================================================
  // The audio thread
  // =========================================================================================================

  /// Everything forgotten that sounds, all glides at their ends: the next sample is the first. The tables
  /// stay. It writes 30 MB if anything has sounded, some milliseconds.
  void reset() noexcept BDSM_NONBLOCKING;

  /// Microphone m's level, a factor; its pan, from -1 (left) to 1 (right); whether it is muted: from the next
  /// sample on, with a glide (mic_desk.hpp).
  void set_level(int m, double factor) noexcept BDSM_NONBLOCKING {
    strip_[at(m)].level = factor;
    give_strip(m);
  }
  /// The pan (set_level).
  void set_pan(int m, double pan) noexcept BDSM_NONBLOCKING {
    strip_[at(m)].pan = pan;
    give_strip(m);
  }
  /// The mute (set_level).
  void set_mute(int m, bool mute) noexcept BDSM_NONBLOCKING {
    strip_[at(m)].mute = mute;
    give_strip(m);
  }
  /// How much later microphone m is heard than the ways say, or earlier (negative) [s]: from the next tick
  /// on, with a glide, or a fade if it is more than half a millisecond (gliding_delay.hpp).
  void set_trim(int m, double seconds) noexcept BDSM_NONBLOCKING { delays_.trim[at(m)] = seconds * fs_; }

  /// A host's block begins, with so many participants of the small live board's group, the caller among them.
  /// After the pools' begin_block(), before anything else in the block. The full board has no such group.
  void begin_block(int participants) noexcept BDSM_NONBLOCKING {
    participants_ = participants, offered_ = false;
  }
  /// A control tick, before the sample it falls on: what has been set up anew, new tables, the ways, and
  /// whether to go on listening.
  void tick() noexcept BDSM_NONBLOCKING;
  /// Before the piano's process() with samples in it: they listen if it is awake. (The full piano's do so by
  /// themselves.)
  void before() noexcept BDSM_NONBLOCKING;
  /// After it: the sound of its n samples, 1 to kControlPeriod, into left and right (overwritten) [Pa].
  /// knocks[j]: the case's pressure at the piano's built-in microphone j [Pa], as it is to be heard.
  void mix(const double* const* knocks, double* left, double* right, int n) noexcept BDSM_NONBLOCKING;
  /// After mix(), its n samples once more: what goes to the microphones' own output `j`, 0 to kOwn - 1, into
  /// left and right (overwritten) [Pa].
  void own(int j, double* left, double* right, int n) noexcept BDSM_NONBLOCKING;
  /// The filters have work: a sound, or a table that fades in. Then the board's threads are worth waking.
  [[nodiscard]] bool awake() const noexcept BDSM_NONBLOCKING {
    return full_ != nullptr ? !(full_->asleep() && loop_.rests()) : listening_;
  }

  /// The filters, for reports and tests.
  [[nodiscard]] const output::MicFilters& filters() noexcept BDSM_NONBLOCKING { return its_filters(); }

 private:
  using Row = std::array<double, kControlPeriod>;  ///< a value per sample of a sub-block
  static constexpr int kSides = 2;                 ///< the piano's built-in microphones

  /// The case, as microphone m hears it.
  struct Knocks {
    output::GlidingDelay delay;  ///< its way behind the piano's own [samples]
    double gain = 0.0;           ///< the factor on the built-in microphone's pressure now
    double target = 0.0;         ///< and where it is going
    double way = 0.0;            ///< from the case to the microphone [samples]
  };

  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// The filters, wherever they are.
  [[nodiscard]] output::MicFilters& its_filters() noexcept BDSM_NONBLOCKING {
    return in_loop_ ? loop_.filters() : mics_.filters();
  }
  /// init() for either piano, which it only looks at; `piano_` or `full_` is it already.
  template <class AnyPiano>
  Status set_up(const AnyPiano& piano, const LiveBoard& live, std::span<const std::byte> live_file,
                std::span<const std::byte> board, std::span<const std::byte> air, const MicRig& rig,
                int ahead) noexcept;
  /// The plan, the builder, the filters, the placer and the case's rings, in memory of their own; init()'s
  /// parts that can fail.
  Status make(const LiveBoard& live, const ModeTable& board, const ModeTable& air, int ahead) noexcept;
  /// Where the piano's case is, and what its built-in microphones have of it.
  template <class AnyPiano>
  void find_case(const AnyPiano& piano) noexcept;
  /// Microphone m's newest table is the best one for `s`.
  [[nodiscard]] bool stands(int m, const output::MicSetting& s) const noexcept;
  /// Microphone m's strip, from the parameters and the rig, to the desk.
  void give_strip(int m) noexcept BDSM_NONBLOCKING;
  /// The rig that the box had: the switches and the travel times.
  void take_rig(const MicRig& rig) noexcept BDSM_NONBLOCKING;
  /// What the placer's boxes have: which tables are new. True if any is.
  bool look() noexcept BDSM_NONBLOCKING;
  /// Microphone m is heard at a new place, or as loud as never before: what the case is to it.
  void place_knocks(int m) noexcept BDSM_NONBLOCKING;
  /// Every way, by the rule for the travel times, to the filters, if they are here, and to the case's delays.
  void aim_ways() noexcept BDSM_NONBLOCKING;
  /// What the ears' half in a full piano has to know (MicsInLoop's kTravel, kOn and kTrim), as it is now.
  [[nodiscard]] double setting(int what) const noexcept BDSM_NONBLOCKING;
  /// Whatever of that has changed goes there: through the piano's ring; or at once, while no audio runs and
  /// the piano has caught up.
  void tell_ears(bool at_once = false) noexcept BDSM_NONBLOCKING;
  /// The filters hear the piano from its next sample on, or no longer.
  void listen(bool on) noexcept BDSM_NONBLOCKING;
  /// n samples of the case added to the microphones' rows.
  void add_knocks(const double* const* knocks, int n) noexcept BDSM_NONBLOCKING;

  // From init(); only move_to() changes whom they hear, and only the preparing thread and the one that has
  // the audio thread's part may look at that:
  bool ready_ = false;    ///< the last init() succeeded
  bool in_loop_ = false;  ///< they are a full piano's: the filters are in loop_, not in mics_
  output::MicPulls pulls_ = output::MicPulls::two;  ///< which pulls of its strings they hear
  LivePiano* piano_ = nullptr;                      ///< whom they hear, on the small live board; or null
  FullGrand* full_ = nullptr;          ///< and on the full one; both null: not ready, or it has been left
  double fs_ = 0.0;                    ///< the sample rate [Hz]
  double sound_m_s_ = 0.0;             ///< the speed of sound for the case
  output::Vec3 case_at_{};             ///< its middle, in the piano's frame [m]
  std::array<double, kSides> r0_{};    ///< the built-in microphones' distances from it [m]
  std::array<double, kSides> late_{};  ///< how late the piano gives its knocks to them already [samples]
  double most_way_ = 0.0;              ///< the longest delay that the filters keep [samples]
  double glide_ = 1.0;                 ///< the part of the way that a loudness goes in a sample
  int ring_out_ = 0;                   ///< samples after the last force in which something can still be heard
  int settle_in_ = 0;                  ///< samples in which a new table has faded in and its way is there

  // The message thread's:
  MicRig wanted_{};  ///< arrange()'s last, for settle()

  // Between the threads:
  rt::Newest<MicRig> arranged_;                            ///< to the audio thread
  std::array<rt::Newest<output::MicHeard>, kMics> shown_;  ///< from it

  // The audio thread's:
  MicDelays delays_;                             ///< which are on, their trims and ways, and how these count
  std::array<output::MicStrip, kMics> strip_{};  ///< each one's settings at the desk
  std::array<bool, kMics> in_mix_{};             ///< which go to the mix
  std::array<output::MicHeard, kMics> heard_{};  ///< what each one's newest table was made for
  std::array<bool, kMics> placed_{};             ///< it has had one
  std::array<Knocks, kMics> knocks_{};           ///< the case at each
  std::array<Row, kMics> row_{};                 ///< each one's pressure in this sub-block [Pa]
  std::int64_t time_ = 0;                        ///< samples since the last reset
  int left_ = 0;                                 ///< samples for which the filters still have work
  int participants_ = 1;                         ///< begin_block()'s
  bool offered_ = false;                         ///< they know of this block
  bool listening_ = false;                       ///< the piano tells them its forces
  bool clean_ = true;                            ///< nothing has been told since the last reset
  std::array<double, MicsInLoop::kSettings> told_{};  ///< setting()s as the ears' half has them; not a
                                                      ///< number: it has not been told yet
  bool news_ = false;  ///< it has to be told to work on, for a table or a switch

  // The memory, then what stands on it. The filters go first: their end waits for the threads.
  std::unique_ptr<HeapArena> plan_memory_;        ///< the plan's
  std::unique_ptr<HeapArena> builder_memory_;     ///< the builder's
  std::unique_ptr<HeapArena> memory_;             ///< everything else's
  rt::KeptMemory kept_;                           ///< this object, in a keeper's hands; or nothing
  std::array<std::span<double>, kSides> ring_{};  ///< the case's last samples, for the delays
  std::size_t ring_mask_ = 0;                     ///< a power of two less 1
  output::BetweenSamples between_;                ///< how the delays read them
  output::MicPlan plan_;                          ///< how the filters are cut
  output::MicBuilder builder_;                    ///< who makes a table
  output::MicDesk desk_;                          ///< levels, pans, and the sum
  std::array<output::MicDesk, kOwn> own_desk_;    ///< the outputs of their own
  LiveMicrophones mics_;                          ///< the filters, on the small live board's threads,
  MicsInLoop loop_;                               ///< or inside a full piano: one of the two is used
  output::MicPlacer placer_;                      ///< which table is made next
};

}  // namespace bdsm::engine
