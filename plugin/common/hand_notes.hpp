#pragma once
// -- Plugin / HandNotes: what a hand plays in the window, on its way to the audio thread, and back ----------
// OBJECT:    HandNotes, the MIDI messages that a hand makes in a plug-in's window, passed on to the audio
//            thread; and KeysDown, which keys are down, how hard each was struck last and where the pedal is,
//            passed back to whoever draws them.
// INVARIANT: neither thread waits for the other or allocates; messages come out in their order; no key hangs:
//            if messages are lost for want of room, all keys are let go; a key that was struck while nobody
//            played is not heard later.
// ENFORCED:  test: test_plugin_window.cpp ("... the row of keys", "... notes that nobody took"); static:
//            BDSM_NONBLOCKING, where the compiler knows it.
// SEE:       bdsm/rt/spsc_queue.hpp (the queue between the two threads); engine_processor.hpp (who takes
//            them); piano/key_band.hpp and piano/stage.hpp (who makes them).
//
// A host gives its MIDI to the audio thread together with each block. The keys that the window itself draws
// are played on the message thread, and have to get across. A queue does that which has one writer and one
// reader and no lock. The audio thread empties it at the beginning of a block.
//
// When nobody plays. A host may stop calling an instrument for as long as it has nothing to do. What a hand
// strikes then would wait and sound all at once when the next block comes, perhaps minutes later. So every
// message has its time, and a key that was struck more than a fifth of a second ago is left out. Letting go
// of a key always passes, however old it is.
//
// What comes back. A window looks some thirty times a second, and between two looks a key may have been
// struck and let go again, or struck twice. So for each key there is, beside whether it is down, a count that
// goes up with every stroke, and with it in one number how hard the last stroke was: whoever finds another
// number than the last time knows that the key has been struck since, and how.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <utility>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/spsc_queue.hpp"

namespace bdsm::plugin {

/// A MIDI message of three bytes: status, and two of data.
using HandMessage = std::array<std::uint8_t, 3>;

/// The messages between the two threads (the overview). One thread sends, the message thread; one takes, the
/// audio thread.
class HandNotes {
 public:
  static constexpr std::size_t kRoom = 255;       ///< so many messages may wait
  static constexpr std::uint32_t kStaleMs = 200;  ///< a key that was struck longer ago is not heard [ms]

  /// Empty.
  HandNotes() noexcept { (void)queue_.init(memory_, kRoom); }

  /// `message`, made at `now_ms` by a clock that counts milliseconds. The message thread.
  void send(const HandMessage& message, std::uint32_t now_ms) noexcept {
    if (!queue_.push({message, now_ms})) lost_.store(true, std::memory_order_release);
  }

  /// give(message) for everything that has come, the oldest first. `clock()` is the time now, by the clock of
  /// send(); it is asked only if there is something. The audio thread.
  template <class Clock, class F>
  void take(Clock&& clock, F&& give) noexcept {
    if (lost_.exchange(false, std::memory_order_acquire)) {
      // Among what is lost may be keys that were let go. So all are, and the pedal too.
      forget();
      give(HandMessage{0xB0, 123, 0}), give(HandMessage{0xB0, 64, 0});
      return;
    }
    for (Waiting one; queue_.pop(one);) {
      const bool struck = (one.message[0] & 0xF0) == 0x90 && one.message[2] > 0;
      if (struck && clock() - one.made_ms > kStaleMs) continue;
      give(one.message);
    }
  }

  /// Nothing waits any more. The audio thread, or whoever has stopped it.
  void forget() noexcept BDSM_NONBLOCKING {
    for (Waiting one; queue_.pop(one);) {
    }
  }

 private:
  /// A message, and when it was made.
  struct Waiting {
    HandMessage message{};      ///< send()'s
    std::uint32_t made_ms = 0;  ///< likewise
  };

  StaticArena<Arena::bytes_for<Waiting>(kRoom + 1)> memory_;  ///< the queue's
  SpscQueue<Waiting> queue_;                                  ///< what waits
  std::atomic<bool> lost_{false};                             ///< there was no room for a message
};

/// Which of the 128 keys that MIDI knows are down, how each was struck, and where the sustain pedal is, as
/// the audio thread has heard it: it writes, any thread reads.
class KeysDown {
 public:
  static constexpr int kNotes = 128;  ///< MIDI's keys
  /// Key k is bit k % 64 of word k / 64.
  using Bits = std::array<std::uint64_t, 2>;

  /// What a message of the host's or of a hand's does to them. The audio thread.
  void hear(const std::uint8_t* bytes, int size) noexcept BDSM_NONBLOCKING {
    if (size != 3) return;
    // 120 and everything from 123 on lets go of all notes.
    constexpr int kPedal = 64, kSoundOff = 120, kNotesOff = 123;
    const int kind = bytes[0] & 0xF0;
    std::atomic<std::uint64_t>& word = words_[(bytes[1] & 0x7F) / 64U];
    const std::uint64_t key = std::uint64_t{1} << (bytes[1] % 64U);
    const std::uint64_t were = word.load(std::memory_order_relaxed);  // nobody else writes
    if (kind == 0x90 && bytes[2] > 0) {
      word.store(were | key, std::memory_order_relaxed);
      std::atomic<std::uint32_t>& last = struck_[bytes[1] & 0x7FU];
      const std::uint32_t strokes = last.load(std::memory_order_relaxed) >> kVelocityBits;
      last.store((strokes + 1) << kVelocityBits | (bytes[2] & kVelocityMask), std::memory_order_relaxed);
    } else if (kind == 0x80 || kind == 0x90) {
      word.store(were & ~key, std::memory_order_relaxed);
    } else if (kind == 0xB0 && bytes[1] == kPedal) {
      pedal_.store(bytes[2] & 0x7F, std::memory_order_relaxed);
    } else if (kind == 0xB0 && (bytes[1] == kSoundOff || bytes[1] >= kNotesOff)) {
      lift();
    }
  }
  /// None is down, nor the pedal. The audio thread, or whoever has stopped it.
  void clear() noexcept BDSM_NONBLOCKING {
    lift();
    pedal_.store(0, std::memory_order_relaxed);
  }
  /// Those that are down now.
  [[nodiscard]] Bits now() const noexcept {
    return {words_[0].load(std::memory_order_relaxed), words_[1].load(std::memory_order_relaxed)};
  }
  /// The pedal is: half-way or farther.
  [[nodiscard]] bool pedal() const noexcept { return pedal_value() >= 64; }
  /// How far down the pedal is: 0 up, 127 down.
  [[nodiscard]] int pedal_value() const noexcept { return pedal_.load(std::memory_order_relaxed); }
  /// How key `note` was struck last, as one number that is another one after each stroke (the overview); 0:
  /// it has not been.
  [[nodiscard]] std::uint32_t struck(int note) const noexcept {
    return struck_[static_cast<std::size_t>(note & 0x7F)].load(std::memory_order_relaxed);
  }
  /// The velocity in such a number, 1 to 127.
  [[nodiscard]] static constexpr int velocity_of(std::uint32_t struck) noexcept {
    return static_cast<int>(struck & kVelocityMask);
  }

 private:
  static constexpr unsigned kVelocityBits = 7;          ///< struck()'s lowest bits are the velocity,
  static constexpr std::uint32_t kVelocityMask = 0x7F;  ///< and those above them the count

  /// No key is down.
  void lift() noexcept BDSM_NONBLOCKING {
    for (std::atomic<std::uint64_t>& word : words_) word.store(0, std::memory_order_relaxed);
  }

  std::array<std::atomic<std::uint64_t>, 2> words_{};        ///< Bits
  std::array<std::atomic<std::uint32_t>, kNotes> struck_{};  ///< struck()
  std::atomic<int> pedal_{0};                                ///< pedal_value()
};

}  // namespace bdsm::plugin
