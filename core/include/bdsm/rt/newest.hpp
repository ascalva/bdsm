#pragma once
// -- Runtime / Newest: a value that one thread writes and another reads, of which only the newest counts ----
// OBJECT:    Newest<T>, a box for one value. The writer puts values in as often as it likes; the reader takes
//            the last one out, if there is one that it has not seen.
// INVARIANT: what take() gives is a value as put() was given it, whole, and no older than the newest that was
//            in the box when take() began. Neither side ever waits for the other: each call is one copy and
//            one exchange of an atomic word. There is one writer and one reader at a time; another thread may
//            take over either side once it has seen what the one before it did.
// ENFORCED:  test: test_newest.cpp's "only the newest is taken out" and "values stay whole between two
//            threads", under ThreadSanitizer too; static: BDSM_NONBLOCKING, by -Werror=function-effects in
//            the tests where the compiler has it.
// SEE:       spsc_queue.hpp (for messages that all count); output/mic_placer.hpp (its user).
//
// Three places for a value. One is the writer's, one the reader's, and the middle one belongs to nobody:
//
//   the writer   writes its own place, and exchanges it for the middle one, which is now fresh
//   the reader   if the middle one is fresh, exchanges its own place for it, and reads that
//
// So the writer always has a place that nobody reads, and the reader one that nobody writes. A value that is
// still in the middle when the next one comes goes back to the writer unread, and is written over.

#include <atomic>
#include <type_traits>

#include "bdsm/config.hpp"

namespace bdsm::rt {

/// A box for the newest value (the overview).
template <class T>
class Newest {
  static_assert(std::is_trivially_copyable_v<T>, "a copy on the audio thread must call nothing");

 public:
  /// The writer's: `x` takes the place of whatever has not been taken yet.
  void put(const T& x) noexcept BDSM_NONBLOCKING {
    slot_[back_] = x;
    // Release: the value is there when the reader sees the word. Acquire: the reader is through with the
    // place that comes back.
    back_ = middle_.exchange(back_ | kFresh, std::memory_order_acq_rel) & kWhich;
  }

  /// As new: empties the box. Not while another thread uses it.
  void clear() noexcept BDSM_NONBLOCKING {
    back_ = 0, front_ = 2;
    middle_.store(1, std::memory_order_relaxed);
  }

  /// Whether there is a value that take() has not given yet. For any thread. Once true it stays so until the
  /// next take().
  [[nodiscard]] bool fresh() const noexcept BDSM_NONBLOCKING {
    return (middle_.load(std::memory_order_relaxed) & kFresh) != 0;
  }
  /// The reader's: the newest value into `to`. False if none has come since the last one, and `to` stays as
  /// it was.
  bool take(T& to) noexcept BDSM_NONBLOCKING {
    if (!fresh()) return false;
    // Release: the reader is through with its place. Acquire: put()'s release.
    front_ = middle_.exchange(front_, std::memory_order_acq_rel) & kWhich;
    to = slot_[front_];
    return true;
  }

 private:
  static constexpr unsigned kWhich = 3;  ///< the bits of middle_ that say which place
  static constexpr unsigned kFresh = 4;  ///< and the one that says that the reader has not seen it

  T slot_[3] = {};                   ///< the three places
  unsigned back_ = 0;                ///< which one is the writer's
  unsigned front_ = 2;               ///< which one is the reader's
  std::atomic<unsigned> middle_{1};  ///< which one is nobody's, and kFresh
};

}  // namespace bdsm::rt
