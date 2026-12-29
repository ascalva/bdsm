#pragma once
// -- Output / MicPlacer: microphones that follow a hand -----------------------------------------------------
// OBJECT:    MicPlacer, which stands between somebody who moves microphones and the filters that play them.
//            It takes every new place, has the builder make a table for the newest one, sets its level, and
//            hands it to the filters. The work is shared by as many helper threads as there are.
// INVARIANT: every microphone ends where it was put last, with a table as good as the builder can make it. A
//            place that is overtaken by a newer one before its turn costs nothing. ask() never waits. A table
//            is the same to the last bit whichever helpers made it.
// ENFORCED:  test: test_mic_placer.cpp's "the last place counts", "a microphone at rest gets a better table,
//            and gives way to the hand", "a hand that never stops is followed", "a microphone at rest waits
//            for a moving one, but not for ever", "every table goes back", "a render takes over from helpers
//            that have left" and "as loud as the usual one", and under ThreadSanitizer "helpers, a hand and
//            the audio thread at once"; static: ask() and heard() are BDSM_NONBLOCKING.
// SEE:       mic_builder.hpp (the work, in phases of pieces); mic_filters.hpp (who plays the tables);
//            mic_level.hpp (the level); rt/newest.hpp (how a new place gets here); ADR-0007 6 and 13.
//
// What goes on when somebody drags a microphone. The mouse sends sixty places a second or more, and a table
// takes the builder some fifty milliseconds. So most places are never worked on. When a table is ready, the
// placer takes the newest place that it has been given, and forgets those before it. The filters fade from
// table to table, and the sound follows the hand some tens of milliseconds behind.
//
// Two tables for a place. The first one is rough above 3.7 kHz, because it takes the builder less time. If
// the hand has not moved on when it is done, the same place is worked on once more, at leisure, and the
// better table fades in. As soon as the hand moves that work is dropped.
//
// Several microphones take turns. New places come first; a microphone at rest gets its better table when
// nobody moves, or at the latest after kPatience tables for others.
//
// Helpers. The placer has no threads. Whoever has time to spare calls work() again and again, each with a
// scratch space of its own:
//
//   while (!over)
//     switch (placer.work(scratch)) {
//       case MicPlacer::Work::done:    break;                     // go on at once
//       case MicPlacer::Work::wait:    sleep a little; break;     // others have the last pieces in hand
//       case MicPlacer::Work::nothing: wait to be told; break;    // whoever calls ask() tells
//     }
//
// Each call does one piece of a phase, a millisecond of work or less. All helpers read one atomic word:
//
//   turn_ =  phase | how many pieces it has | which one comes next
//
// To take a piece is to add one to it. Whoever ends the last piece of a phase opens the next phase, and
// whoever ends the last piece of all hands over the table. With no table under way the word says so; the
// first helper that comes changes it to "choosing", looks for the next place, and opens the first phase.
// Nobody but this one helper touches what is not atomic, so nothing needs a lock.
//
// The level. If a microphone's `even` is set, its table is made louder or softer until the instrument is as
// loud in it as in the usual microphone, an omni one meter before the open side. A microphone that is turned
// away from the instrument is made louder by kMostGain at most.
//
// Who may call what:
//
//   ask(), heard()   one thread at a time for each microphone: the window's, or the audio thread
//   allowed()        any thread
//   work()           any thread but the audio thread, any number of them
//   make()           a render, which wants each table from a known sample on; not while others are in work()
//
// Not here: the helper threads; turning a microphone on and off (MicFilters::set_on()); panorama and mix.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/output/mic_builder.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_ways.hpp"
#include "bdsm/rt/newest.hpp"

namespace bdsm::output {

/// What the player sets for one microphone.
struct MicSetting {
  Vec3 place;                     ///< where it is, in the piano's frame [m]
  Vec3 aim{0.0, 0.0, -1.0};       ///< the way it points, of any length but zero
  MicKind kind = MicKind::ideal;  ///< which one
  double pressure = 1.0;          ///< for the ideal kind: 1 an omni, 0.5 a cardioid, 0 a figure-8
  bool even = true;               ///< as loud as the usual one, wherever it is

  /// Whether nothing differs.
  friend constexpr bool operator==(const MicSetting&, const MicSetting&) noexcept = default;
};

/// What a microphone's newest table was made for.
struct MicHeard {
  MicSetting setting;  ///< as it was asked for, but for the place, which is the nearest allowed one
  bool best = false;   ///< false: made while the hand moved, and a better one follows
  double gain = 1.0;   ///< how much louder than in reality, for `even`
  double way = 0.0;    ///< how much later than the filters' own beginning its sound arrives [samples]
};

/// Takes places, gives tables (the overview). It owns no memory; the builder and the filters must outlive it.
class MicPlacer {
 public:
  static constexpr int kPatience = 8;        ///< tables for others while a better one waits
  static constexpr double kMostGain = 16.0;  ///< `even` makes nothing louder than this: 24 dB

  /// What a helper has done.
  enum class Work : std::uint8_t {
    done,    ///< a piece: there may be more
    wait,    ///< nothing: what is left of the phase is in other hands, or all tables are in use
    nothing  ///< nothing: every microphone has its table
  };

  // -- Plan time --------------------------------------------------------------------------------------------

  /// Ready for places. The builder and the filters must be ready, for the same plan, and one table free: the
  /// usual microphone's is made in it, on this thread, to know its level. `scratch` is builder.scratch()
  /// bytes. invalid_argument if one of these is not so. Not while a helper is in work(). Forgets everything
  /// that was asked for before.
  Status init(MicBuilder& builder, MicFilters& filters, std::byte* scratch) noexcept;
  /// init() has succeeded.
  [[nodiscard]] bool ready() const noexcept { return builder_ != nullptr; }
  /// The microphone that sets the level: an omni one meter before the middle of the open side, at a height
  /// between a sitting and a standing listener's ears. A good place to begin.
  [[nodiscard]] MicSetting usual() const noexcept;

  // -- The player's side ------------------------------------------------------------------------------------

  /// Microphone `mic` shall be like this. What was asked before and is not begun yet is forgotten. The same
  /// as last time is no work, so it may be called over and over. Nothing happens for a microphone that does
  /// not exist or a number that is not finite.
  void ask(int mic, const MicSetting& s) noexcept BDSM_NONBLOCKING;
  /// What the filters have been given last for a microphone, if that has changed since the last call.
  bool heard(int mic, MicHeard& to) noexcept BDSM_NONBLOCKING;
  /// The nearest place to `place` at which a microphone may be: for the one who draws it.
  [[nodiscard]] Vec3 allowed(Vec3 place) const noexcept { return builder_->allowed(place); }

  // -- The helpers' side ------------------------------------------------------------------------------------

  /// One piece of whatever there is to do. `scratch` is builder.scratch() bytes at a multiple of 64 that no
  /// other thread uses.
  Work work(std::byte* scratch) noexcept;
  /// For a render: the best table for microphone `mic`, made on this thread, to be heard from sample `from`
  /// on (MicFilters::hand_over()). Not while a helper is in work(); a table that helpers have left half done
  /// is begun again when they come back. False if no table is free or ask() would not have taken the setting.
  bool make(int mic, const MicSetting& s, std::int64_t from, std::byte* scratch) noexcept;

 private:
  static constexpr int kMics = MicFilters::kMostMics;  ///< room for so many
  static constexpr int kNobody = -1;                   ///< no microphone

  /// turn_, taken apart.
  struct Turn {
    static constexpr int kIdle = 14;            ///< a phase that says: no table is under way
    static constexpr int kChoosing = 15;        ///< ... one helper is looking for the next place
    static constexpr int kMostPieces = 0x3fff;  ///< the most pieces that a phase can have
    int phase = kIdle;                          ///< one of the builder's, or one of the two above
    int pieces = 0;                             ///< how many it has
    int next = 0;                               ///< the next one that nobody has taken

    Turn() noexcept = default;
    /// A phase of which nothing is taken yet.
    Turn(int phase_, int pieces_) noexcept : phase(phase_), pieces(pieces_) {}
    /// From the word.
    explicit Turn(std::uint32_t w) noexcept
        : phase(static_cast<int>(w >> 28)),
          pieces(static_cast<int>((w >> 14) & 0x3fff)),
          next(static_cast<int>(w & 0x3fff)) {}
    /// Into the word. A piece is taken by adding one to it.
    [[nodiscard]] std::uint32_t word() const noexcept {
      return static_cast<std::uint32_t>(phase) << 28 | static_cast<std::uint32_t>(pieces) << 14 |
             static_cast<std::uint32_t>(next);
    }
  };
  /// The table under way.
  struct Job {
    int mic = kNobody;              ///< whose it is
    int table = MicFilters::kNone;  ///< which of the filters' tables it is written in
    MicSetting setting;             ///< what for
    bool best = false;              ///< not a rough one
  };
  /// What is still to be done for a microphone.
  struct Wish {
    MicSetting setting;  ///< the last one that a helper has seen
    bool known = false;  ///< there has been one
    bool rough = false;  ///< it has no table at all yet
    bool best = false;   ///< it has no table made at leisure
  };

  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Whether ask() takes this.
  [[nodiscard]] bool usable(int mic, const MicSetting& s) const noexcept BDSM_NONBLOCKING;
  /// What the builder is asked for.
  [[nodiscard]] static MicRequest request(const Job& job) noexcept;

  // The one helper's that chooses or that ends a phase:
  /// Chooses the next place and opens its first phase.
  Work begin_next() noexcept;
  /// New places from the boxes.
  void look_for_wishes() noexcept;
  /// Whose turn it is, into job_; false if nobody wants anything.
  bool choose() noexcept;
  /// A phase of the builder's for all.
  void open(int phase) noexcept;
  /// The next phase after `phase`, or the end.
  void end_phase(int phase) noexcept;
  /// The table is written: its level, and to the filters.
  void hand_over(std::int64_t from) noexcept;
  /// No table is under way any more: the next helper may choose.
  void step_back() noexcept { turn_.store(Turn().word(), std::memory_order_release); }
  /// Whether the hand has moved on from the place that the best table is being made for. For any helper while
  /// it holds a piece.
  [[nodiscard]] bool overtaken() const noexcept { return job_.best && asked_[at(job_.mic)].fresh(); }

  // For good:
  MicBuilder* builder_ = nullptr;  ///< who makes the tables; null before init()
  MicFilters* filters_ = nullptr;  ///< who plays them
  double usual_ = 0.0;             ///< the usual microphone's loudness [Pa]

  // Between the player and the helpers:
  std::array<rt::Newest<MicSetting>, kMics> asked_;  ///< from ask()
  std::array<rt::Newest<MicHeard>, kMics> heard_;    ///< to heard()
  std::array<MicSetting, kMics> last_asked_{};       ///< ask()'s own: what is in the box or was
  std::array<bool, kMics> has_asked_{};              ///< ... and whether there was anything

  // Among the helpers:
  std::atomic<std::uint32_t> turn_{0};  ///< the word of the overview; Turn().word() after init()
  std::atomic<int> left_{0};            ///< pieces of the phase that are not done
  Job job_;                             ///< written by one helper before a phase is open, read by all in it
  std::array<Wish, kMics> wish_{};      ///< the one helper's
  int last_mic_ = 0;                    ///< the one helper's: who had the last turn
  int passed_over_ = 0;                 ///< ... and how often a better table has had to wait since
};

}  // namespace bdsm::output
