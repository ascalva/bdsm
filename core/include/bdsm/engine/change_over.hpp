#pragma once
// -- Engine / ChangeOver: one instrument goes and another takes its place, while the audio thread runs ------
// OBJECT:    ChangeOver, what the audio thread and a thread that has made another instrument agree on: whose
//            the place of the instrument is, how the sound of the old one ends, and what becomes of what the
//            player does until the new one is there.
// INVARIANT: at every moment the place belongs to one of the two threads or to none, and whoever gets it sees
//            all that the other one did in it; the sound ends without a step; a message that arrives in
//            between reaches the new instrument, in its order, and if there were more than could wait, no key
//            and no pedal stays down for it; the audio thread never waits, and allocates nothing.
// ENFORCED:  test: test_grand_change.cpp ("a change: before, in and after it", "... asleep it goes at once",
//            "... more messages than can wait", "... a reset or a prepare in the middle", "... two threads",
//            the last also under ThreadSanitizer, and "T5 a change" for the allocations);
//            test_grand_microphones.cpp (the same on the live board, with its microphones); static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests where the compiler has it.
// SEE:       grand_piano.hpp ("Another piano while it plays": its one user, and the whole sequence);
//            curves.hpp (smoothstep); ADR-0014 4 (every change of an instrument while it plays).
//
// A piano cannot be tuned in the middle of a buffer. A string's tension is in the frequency of every one of
// its modes, and in the matrices that couple it to its neighbours: it is quicker to build a piano than to
// mend one, and that takes a second. So another one is built, beside the one that plays, and then the two
// are exchanged. The exchange is no work for the audio thread either: workers have to leave the old piano's
// jobs, which means to wait for them, and a hundred megabytes are to be freed. The audio thread therefore
// lets go of its instrument for some milliseconds, and plays silence meanwhile. A word between the two
// threads says whose it is:
//
//   whose    who may touch the instrument                    who moves the word on, and when
//   audio    the audio thread                                the other one: a new instrument is ready (ask)
//   asked    the audio thread, which lets it fade out        the audio thread: nothing sounds now (leave)
//   other    the other thread, which exchanges it            that thread: the new one is there (give_back)
//   back     nobody                                          the audio thread: it plays on (take_up)
//
// Each move is a release store, and whoever acts on it has read it with acquire: so the one that gets the
// instrument sees everything that was done to it before, and the instrument itself needs no atomics.
//
// The end of the sound. Cut off, a chord would click. From the first control tick on that sees `asked` it is
// multiplied by a weight that goes from 1 to 0 in kFadeS without a corner at either end,
//
//   w_k = 1 - smoothstep((k + 1) / L)        k = 0 .. L - 1, L = kFadeS in samples, whole ticks
//
// so the last sample is 0. An instrument that is silent already goes at once.
//
// What the player does meanwhile. From the moment on that the audio thread is asked the old instrument gets
// no message any more: a hammer that it threw now would be heard for a few milliseconds only. The messages
// wait, and the new one gets them all at its first sample. So a note is late by what is left of the change,
// some 50 ms at the most where the other thread is quick, and none is lost. Before them the new one is told
// how the pedals stand, since the player's foot has not moved. A key that is held down over a change stays
// silent until it is struck again; its release then finds a key that is up, and does nothing.
//
// There is room for kMostMessages. If more should come, the first ones are kept, and behind them the new
// instrument is told to let every key and every pedal go: a note that is missing is a pity, one that never
// ends is a fault.
//
// Not here: what is exchanged, and how a parameter reaches the new one (grand_piano.cpp); the thread that
// makes it (the front end's).

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/control/curves.hpp"

namespace bdsm::engine {

/// The change from one instrument to another (the overview): one object for the life of an engine. Of the
/// word any thread may ask; everything else is the audio thread's, or the preparing thread's while no audio
/// runs. Neither copyable nor movable.
class ChangeOver {
 public:
  static constexpr double kFadeS = 0.030;    ///< how long the old instrument takes to fade out [s]
  static constexpr int kMostMessages = 512;  ///< messages that can wait: some milliseconds of a whole chord
                                             ///< with every controller moving, or 0.3 s of one alone

  // =========================================================================================================
  // While no audio runs
  // =========================================================================================================

  /// Nothing is under way, and the instrument is the audio thread's, at this sample rate [Hz].
  void prepare(double fs) noexcept {
    const double ticks = std::ceil(kFadeS * fs / kControlPeriod);
    length_ = kControlPeriod * static_cast<int>(ticks);
    phase_ = Phase::plays, sample_ = 0;
    forget();
    whose_.store(Whose::audio, std::memory_order_release);
  }

  // =========================================================================================================
  // The other thread
  // =========================================================================================================

  /// Another instrument is ready: the audio thread is to leave the one it has. False if it has been asked
  /// already, or the last change is not over.
  [[nodiscard]] bool ask() noexcept {
    Whose now = Whose::audio;
    return whose_.compare_exchange_strong(now, Whose::asked, std::memory_order_acq_rel);
  }
  /// The audio thread has left it: it is the caller's until give_back().
  [[nodiscard]] bool has_left() const noexcept {
    return whose_.load(std::memory_order_acquire) == Whose::other;
  }
  /// The new one stands in the place, and the caller touches it no more.
  void give_back() noexcept { whose_.store(Whose::back, std::memory_order_release); }

  // =========================================================================================================
  // The audio thread
  // =========================================================================================================

  /// It is to leave.
  [[nodiscard]] bool asked() const noexcept BDSM_NONBLOCKING {
    return whose_.load(std::memory_order_acquire) == Whose::asked;
  }
  /// The old instrument is fading out.
  [[nodiscard]] bool fading() const noexcept BDSM_NONBLOCKING { return phase_ == Phase::fades; }
  /// There is none to play: it has been left, and the next one not been taken up.
  [[nodiscard]] bool gone() const noexcept BDSM_NONBLOCKING { return phase_ == Phase::gone; }
  /// Messages and parameters are for the next one.
  [[nodiscard]] bool waits() const noexcept BDSM_NONBLOCKING { return phase_ != Phase::plays || asked(); }
  /// The next one is in its place, and to be taken up.
  [[nodiscard]] bool is_back() const noexcept BDSM_NONBLOCKING {
    return whose_.load(std::memory_order_acquire) == Whose::back;
  }

  /// The fade begins with the next sample, which is on a control tick.
  void begin_fade() noexcept BDSM_NONBLOCKING { phase_ = Phase::fades, sample_ = 0; }
  /// The next n samples of it on every row (the overview's w), 1 to kControlPeriod. An instrument whose rows
  /// are not all there at once calls it for some after the others. Then pass().
  void fade(std::span<double* const> rows, int n) const noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < n; ++i) {
      const double w = 1.0 - smoothstep(static_cast<double>(sample_ + i + 1) / length_);
      for (double* const row : rows) row[i] *= w;
    }
  }
  /// Those n samples have gone by, on every row that is heard.
  void pass(int n) noexcept BDSM_NONBLOCKING { sample_ += n; }
  /// The fade is over: the last sample was 0.
  [[nodiscard]] bool faded() const noexcept BDSM_NONBLOCKING { return sample_ >= length_; }

  /// Nothing sounds any more: the instrument is the other thread's.
  void leave() noexcept BDSM_NONBLOCKING {
    phase_ = Phase::gone;
    whose_.store(Whose::other, std::memory_order_release);
  }
  /// The audio thread plays the next one. What has waited for it is read afterwards: pedals(), messages(),
  /// lost(); then forget().
  void take_up() noexcept BDSM_NONBLOCKING {
    phase_ = Phase::plays;
    whose_.store(Whose::audio, std::memory_order_release);
  }

  /// A pedal as the old instrument had it when it was left: the message that brings the next one there. At
  /// most ControlSpec::kMaxPedals.
  void keep_pedal(const TimedMidi& m) noexcept BDSM_NONBLOCKING {
    if (pedal_count_ < ControlSpec::kMaxPedals) pedal_[at(pedal_count_++)] = m;
  }
  /// A message that arrives while waits().
  void keep(const TimedMidi& m) noexcept BDSM_NONBLOCKING {
    if (count_ < kMostMessages)
      message_[at(count_++)] = m;
    else
      lost_ = true;
  }
  /// How many messages wait.
  [[nodiscard]] int kept() const noexcept BDSM_NONBLOCKING { return count_; }
  /// Whatever was kept after the first `count` messages had been sent before those: it goes in front of them,
  /// in its own order. For an instrument that has messages itself which it has not played yet, and hands them
  /// back when it is left.
  void put_last_first(int count) noexcept BDSM_NONBLOCKING {
    std::rotate(message_.begin(), message_.begin() + count, message_.begin() + count_);
  }
  /// The pedals that were kept.
  [[nodiscard]] std::span<const TimedMidi> pedals() const noexcept BDSM_NONBLOCKING {
    return {pedal_.data(), at(pedal_count_)};
  }
  /// The messages that were kept, the first one first.
  [[nodiscard]] std::span<const TimedMidi> messages() const noexcept BDSM_NONBLOCKING {
    return {message_.data(), at(count_)};
  }
  /// There were more.
  [[nodiscard]] bool lost() const noexcept BDSM_NONBLOCKING { return lost_; }
  /// Nothing waits any more, and nothing sounds that would have to fade: after a take_up(), and at a reset of
  /// the instrument, whose pedals are up again.
  void forget() noexcept BDSM_NONBLOCKING {
    pedal_count_ = count_ = 0;
    lost_ = false;
    if (phase_ == Phase::fades) sample_ = length_;
  }

 private:
  /// Whose the instrument is (the overview's table).
  enum class Whose : std::uint8_t {
    audio,  ///< the audio thread's
    asked,  ///< still, but it is to leave
    other,  ///< the thread's that exchanges it
    back,   ///< to be taken up
  };
  /// What the audio thread is at.
  enum class Phase : std::uint8_t {
    plays,  ///< its instrument
    fades,  ///< that one out
    gone,   ///< it has none
  };
  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

  std::atomic<Whose> whose_{Whose::audio};  ///< the word
  static_assert(std::atomic<Whose>::is_always_lock_free);

  // The audio thread's:
  Phase phase_ = Phase::plays;                              ///< what it is at
  int length_ = kControlPeriod;                             ///< the fade's length L [samples]
  int sample_ = 0;                                          ///< how many of them are over
  int pedal_count_ = 0;                                     ///< pedals that were kept
  int count_ = 0;                                           ///< messages that wait
  bool lost_ = false;                                       ///< and more came
  std::array<TimedMidi, ControlSpec::kMaxPedals> pedal_{};  ///< the pedals
  std::array<TimedMidi, kMostMessages> message_{};          ///< the messages
};

}  // namespace bdsm::engine
