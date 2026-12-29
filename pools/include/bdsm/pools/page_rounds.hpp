#pragma once
// -- Pools / Page rounds: an instrument's memory, read now and then so that it stays where it is ------------
// OBJECT:    PageRounds, the keeper that a live front end hands to its engine (rt/memory_keeper.hpp): an
//            ordinary thread that goes round the blocks it was given every four seconds and reads one byte of
//            each of their pages; RoundsReport, what it goes round and what it has done.
// INVARIANT: it reads and never writes; it reads a block only between keep() and let_go(), and let_go() waits
//            for the round that is under way; while it has no block its thread sleeps without an end; none of
//            its calls is for the audio thread, which never waits for it.
// ENFORCED:  test: test_pool_platform.cpp's "page rounds" cases (every page of what is kept and none of what
//            is not, by the system's own word; the thread by itself; memory that is unmapped as soon as it is
//            let go of; no more than there is room for; beside threads that write there; its thread's
//            priority), under ThreadSanitizer too; static: no call is BDSM_NONBLOCKING, so none on the
//            audio path passes -Wfunction-effects.
// SEE:       rt/memory_keeper.hpp (the interface, and why memory at rest is taken away); page_touch.hpp (how
//            a page is read); ADR-0003 5.8 (no page fault in a block); plugin/common/worker_pool.hpp (its
//            owner in a plug-in).
//
// A system that runs short of memory takes the pages that nobody has read for the longest time. What is read
// every few seconds is not among them. So somebody goes round and reads: a thread of its own, since the round
// may have to wait for a page, and an ordinary one, since nobody waits for the round.
//
//   how often          every 4 s. On an M2 Pro that was short of memory, pages were gone that had rested for
//                      16 to 30 s: four rounds at the least (27 December 2026)
//   how long           0.5 ms for the 205 MB of the piano on the small live board with four microphones,
//                      12,491 pages
//   what it costs      nothing that could be measured in the piano's blocks, not even at six rounds a second
//   a page that went   the round fetches it, on a thread that may wait for it, instead of the next blow on
//   the all the same       audio thread
//
// It is no promise. If the system needs a great deal at once, a page may go between two rounds.
//
// Why the memory is not wired. mlock() does make that promise: a wired page stays until munlock(). It was
// built first, and it cost playing time. On that Mac the same piano took these shares of the time that a
// buffer of 256 samples lasts (28 December 2026: the median, and what one buffer in ten goes beyond):
//
//   read every 4 s, or nothing done     57.7 to 58.0 %    70.3 to 70.5 %
//   wired once the piano was ready      58.0 to 58.6 %    71.9 to 72.0 %
//   wired while it was made ready       58.0 to 61.8 %    72.1 to 74.9 %
//
// The cores did the same work at the same clock and waited longer for it. Why, we do not know. Nor does
// macOS on Apple silicon wire a page that it runs as code; reading serves the plug-in's own code as well.
//
// A race on purpose. The audio thread may be writing the very byte that a round reads. Whatever the round
// gets it throws away, so page_touch.hpp reads with ThreadSanitizer off.
//
// Not here: which memory is worth it (the engine's to say); a child of fork(), in which the thread is missing
// (bdsmcore, whose process may fork, makes none of these).

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <pthread.h>

#if defined(__APPLE__)
#include <pthread/qos.h>
#else
#include <sched.h>
#endif

#include "bdsm/pools/page_touch.hpp"
#include "bdsm/rt/memory_keeper.hpp"

namespace bdsm::pools {

/// What a PageRounds goes round, and what it has done. A plain value.
struct RoundsReport {
  std::size_t bytes = 0;      ///< kept now, the blocks' sizes added up
  std::size_t blocks = 0;     ///< and how many blocks they are
  std::uint64_t refused = 0;  ///< blocks that it did not take, ever
  std::uint64_t rounds = 0;   ///< rounds done, ever
  std::size_t pages = 0;      ///< pages read in the last of them
  double longest_ms = 0.0;    ///< the longest: far above the overview's if it had to fetch pages
};

/// The keeper (the overview). Several threads may call it at once: a tuning's piano is made beside the one
/// that plays. It outlives every engine that it is handed to. Not on the audio thread: its calls take a lock
/// that a round holds from its first page to its last.
class PageRounds final : public rt::MemoryKeeper {
 public:
  static constexpr double kEveryS = 4.0;  ///< from the end of one round to the next [s] (the overview)
  /// The most blocks it takes. A piano with its microphones is five, two of them are there while one takes
  /// the other's place, and the plug-in's own code is up to four.
  static constexpr std::size_t kMostBlocks = 64;

  /// Nothing to go round, and no thread: the first keep() makes it. `every_s` in place of kEveryS is for
  /// tests.
  explicit PageRounds(double every_s = kEveryS) noexcept : every_(static_cast<std::int64_t>(1e6 * every_s)) {}
  /// The thread ends first.
  ~PageRounds() {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      ends_ = true;
    }
    changed_.notify_one();
    if (runs_) pthread_join(thread_, nullptr);
  }
  PageRounds(const PageRounds&) = delete;
  PageRounds& operator=(const PageRounds&) = delete;

  /// The block's pages are read from the next round on. It has to be readable from its first byte to its
  /// last. False, and counted, if there is no room for it or no thread to be had.
  bool keep(const void* block, std::size_t bytes) noexcept override {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      if (!runs_) runs_ = make_thread();
      if (!runs_ || count_ == block_.size()) {
        refused_.fetch_add(1, std::memory_order_relaxed);
        return false;
      }
      block_[count_++] = {static_cast<const std::uint8_t*>(block), bytes};
      bytes_.fetch_add(bytes, std::memory_order_relaxed);
      blocks_.store(count_, std::memory_order_relaxed);
    }
    changed_.notify_one();
    return true;
  }

  /// No byte of it is read any more once this has returned.
  void let_go(const void* block, std::size_t bytes) noexcept override {
    const std::lock_guard<std::mutex> lock(mutex_);
    const auto end = block_.begin() + static_cast<std::ptrdiff_t>(count_);
    const auto it = std::find(block_.begin(), end, Block{static_cast<const std::uint8_t*>(block), bytes});
    if (it == end) return;  // not one of ours
    *it = block_[--count_];
    bytes_.fetch_sub(bytes, std::memory_order_relaxed);
    blocks_.store(count_, std::memory_order_relaxed);
  }

  /// A round now, on the calling thread: for tests.
  void go_round() noexcept {
    const std::lock_guard<std::mutex> lock(mutex_);
    round();
  }

  /// What it holds, and what it has done. Any thread, and it waits for no round; its numbers may be of two
  /// moments.
  [[nodiscard]] RoundsReport report() const noexcept {
    return {.bytes = bytes_.load(std::memory_order_relaxed),
            .blocks = blocks_.load(std::memory_order_relaxed),
            .refused = refused_.load(std::memory_order_relaxed),
            .rounds = rounds_.load(std::memory_order_relaxed),
            .pages = pages_.load(std::memory_order_relaxed),
            .longest_ms = longest_ms_.load(std::memory_order_relaxed)};
  }

 private:
  /// One block to go round.
  struct Block {
    const std::uint8_t* at = nullptr;  ///< its first byte
    std::size_t bytes = 0;             ///< and its size
    bool operator==(const Block&) const = default;
  };

  /// The thread is made, and is thread_: false if the system has none to give. It is in no hurry, and has to
  /// be so from its first moment on. Made as a pool makes its workers (thread_class.hpp's create_thread), it
  /// asked for a fast core just when the real-time threads were looking for theirs. In 3 of 38 starts the two
  /// groups of the piano's threads then came to lie mixed over both clusters of cores, and stayed so: every
  /// block took 75 % of its time instead of 58, as long as the piano played (28 December 2026).
  bool make_thread() noexcept {
    pthread_attr_t attr;
    if (pthread_attr_init(&attr) != 0) return false;
    int error = 0;
#if defined(__APPLE__)
    error = pthread_attr_set_qos_class_np(&attr, QOS_CLASS_UTILITY, 0);
#else
    // As an ordinary thread, whatever the one that makes it is.
    error = pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    if (error == 0) error = pthread_attr_setschedpolicy(&attr, SCHED_OTHER);
#endif
    if (error == 0) {
      error = pthread_create(
          &thread_, &attr,
          [](void* self) -> void* {
            static_cast<PageRounds*>(self)->run();
            return nullptr;
          },
          this);
    }
    pthread_attr_destroy(&attr);
    return error == 0;
  }

  /// The thread's life: it sleeps until there is a block, then for the time between two rounds, and goes
  /// round.
  void run() noexcept {
    std::unique_lock<std::mutex> lock(mutex_);
    while (!ends_) {
      changed_.wait(lock, [this] { return ends_ || count_ > 0; });
      const bool ended = changed_.wait_for(lock, every_, [this] { return ends_; });
      if (!ended && count_ > 0) round();
    }
  }

  /// One round, the lock held: so no block of it can go meanwhile.
  void round() noexcept {
    const auto from = std::chrono::steady_clock::now();
    TouchedPages read;
    for (std::size_t i = 0; i < count_; ++i) touch_range(block_[i].at, block_[i].bytes, page_, read);
    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - from;
    pages_.store(read.pages, std::memory_order_relaxed);
    longest_ms_.store(std::max(longest_ms_.load(std::memory_order_relaxed), took.count()),
                      std::memory_order_relaxed);
    rounds_.fetch_add(1, std::memory_order_relaxed);
  }

  const std::chrono::microseconds every_;       ///< the time between two rounds
  const std::size_t page_ = page_size_bytes();  ///< the system's page [bytes]

  std::mutex mutex_;                        ///< over the next five, for the length of a round too
  std::condition_variable changed_;         ///< a block has come, or the end
  std::array<Block, kMostBlocks> block_{};  ///< the blocks: the first count_
  std::size_t count_ = 0;                   ///< how many there are
  bool ends_ = false;                       ///< the destructor has begun
  bool runs_ = false;                       ///< the thread was made
  pthread_t thread_{};                      ///< and is this one

  std::atomic<std::size_t> bytes_{0};      ///< RoundsReport::bytes
  std::atomic<std::size_t> blocks_{0};     ///< RoundsReport::blocks
  std::atomic<std::uint64_t> refused_{0};  ///< RoundsReport::refused
  std::atomic<std::uint64_t> rounds_{0};   ///< RoundsReport::rounds
  std::atomic<std::size_t> pages_{0};      ///< RoundsReport::pages
  std::atomic<double> longest_ms_{0.0};    ///< RoundsReport::longest_ms
};

}  // namespace bdsm::pools
