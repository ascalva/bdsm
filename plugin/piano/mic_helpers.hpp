#pragma once
// -- Plugin / Microphones' helpers: the threads that make a filter for each new place -----------------------
// OBJECT:    MicHelpers, a few ordinary threads of an instance that work for its movable microphones: when
//            somebody has moved one, they make its new filters, piece by piece, and then sleep until the next
//            time.
// INVARIANT: they are never in an audio workgroup nor of its class; none touches the microphones before
//            start() or after stop() has returned; a wake() that comes while they are looking for work is
//            not lost.
// ENFORCED:  test: test_plugin_grand.cpp ("... a microphone that is moved"), under ThreadSanitizer in CI's
//            plug-in job where there is one; convention: whoever prepares the engine stops them first.
// SEE:       mic_placer.hpp (the work, and what a helper's loop looks like); grand_microphones.hpp (whose
//            thread is whose); ADR-0007 13.5 (how far the sound is behind the hand).
//
// Why they are here and not in the core: the core makes no threads. A render needs none (it makes each table
// before it is heard, GrandMicrophones::settle), and a host that never opens the plug-in's window hardly
// needs them either.
//
// How many. One thread makes a filter in some 50 ms on a performance core and in 140 on an efficiency core,
// and every further thread shortens that. Two are enough for the sound to follow the hand by a tenth of a
// second. macOS runs them at "utility", below everything a user waits for: they take a fast core only if
// nobody else wants it, and the audio threads never wait for them.
//
// Asleep. With nothing to do they wait for wake(). If they have something to do but cannot (all of the
// filters' tables are in use, as when a host has stopped its audio while somebody moves a microphone), they
// look again after a while, which grows to a twentieth of a second.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

#if defined(__APPLE__)
#include <pthread/qos.h>
#endif

#include "bdsm/engine/grand_microphones.hpp"
#include "bdsm/output/mic_placer.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm::plugin::piano {

/// The helpers of one instance. start(), stop() and wake() for one thread at a time.
class MicHelpers {
 public:
  static constexpr int kThreads = 2;  ///< how many (the overview)

  /// Asleep, and none made yet.
  MicHelpers() = default;
  /// stop().
  ~MicHelpers() { stop(); }
  MicHelpers(const MicHelpers&) = delete;
  MicHelpers& operator=(const MicHelpers&) = delete;

  /// They work for `mics` from now on, which must stay until stop(). Those that were there stop first.
  void start(engine::GrandMicrophones& mics) {
    stop();
    over_.store(false, std::memory_order_relaxed);
    for (int i = 0; i < kThreads; ++i) threads_.emplace_back([this, &mics] { run(mics); });
  }
  /// They have left, and will not come back: after at most one piece of work, a millisecond.
  void stop() noexcept {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      over_.store(true, std::memory_order_relaxed);
    }
    changed_.notify_all();
    for (std::thread& t : threads_) t.join();
    threads_.clear();
  }
  /// There are some.
  [[nodiscard]] bool running() const noexcept { return !threads_.empty(); }
  /// Somebody has asked for something.
  void wake() noexcept {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      ++asked_;
    }
    changed_.notify_all();
  }

 private:
  using Work = output::MicPlacer::Work;  ///< what a piece came to

  /// One helper's life.
  void run(engine::GrandMicrophones& mics) {
#if defined(__APPLE__)
    (void)pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#endif
    constexpr std::chrono::milliseconds kFirst{1}, kLast{50};
    std::chrono::milliseconds pause = kFirst;
    HeapArena room(mics.scratch_bytes());
    const std::span<std::byte> scratch = room.alloc<std::byte>(mics.scratch_bytes());
    if (room.failed()) return;
    std::unique_lock<std::mutex> lock(mutex_);
    while (!over_.load(std::memory_order_relaxed)) {
      const std::uint64_t seen = asked_;  // before the look, so that what is asked during it counts
      lock.unlock();
      Work got = Work::done;
      while (got == Work::done && !over_.load(std::memory_order_relaxed)) {
        got = mics.work(scratch.data());
        if (got == Work::done) pause = kFirst;
      }
      lock.lock();
      if (got == Work::nothing) {
        changed_.wait(lock, [&] { return over_.load(std::memory_order_relaxed) || asked_ != seen; });
      } else {
        changed_.wait_for(lock, pause, [&] { return over_.load(std::memory_order_relaxed); });
        pause = std::min(2 * pause, kLast);
      }
    }
  }

  std::mutex mutex_;                 ///< for the two below, and to sleep under
  std::condition_variable changed_;  ///< either has changed
  std::uint64_t asked_ = 0;          ///< wake()s so far
  std::atomic<bool> over_{true};     ///< they are to leave; written under the mutex, read in between pieces
  std::vector<std::thread> threads_;
};

}  // namespace bdsm::plugin::piano
