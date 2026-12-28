#pragma once
// -- Runtime / SpscQueue: a wait-free ring that passes messages from one thread to one other ----------------
// OBJECT:    a fixed-capacity ring buffer of trivially copyable messages, its slots carved from an
//            arena, through which one producer thread passes messages to one consumer thread:
//            DESIGN.md's queue for control messages (MIDI, parameter changes) into the audio thread.
// INVARIANT: messages come out in the order they went in, each once; push and pop never block,
//            allocate or loop (wait-free: a bounded number of steps each); with N = 2^k slots the
//            queue holds at most N - 1 messages (one slot stays empty, so that full and empty
//            differ); after a failed init the capacity is 0, and push and pop touch no memory.
// ENFORCED:  test: test_rt.cpp's "spsc queue preserves order and reports full and empty" and "a
//            failed spsc queue init leaves an empty queue" (one thread); static: push and pop are
//            BDSM_NONBLOCKING, checked by -Werror=function-effects where the tests instantiate them;
//            the order between the two threads, argued below: test_spsc_queue.cpp, which runs both at
//            once, also under ThreadSanitizer.
// SEE:       DESIGN.md's source tree (rt/: "arena, SPSC queue, denormal guard") and "Rules";
//            arena.hpp (where the slots come from); engine.hpp (the facade, which queues its events
//            in a single-threaded queue of its own); newest.hpp (if only the newest message counts).
//
// The ring has N = mask + 1 slots, N a power of two, and two indices: head, the next slot the
// consumer reads, and tail, the next slot the producer writes. Each index is written by one thread
// only (head by the consumer, tail by the producer), so neither needs a read-modify-write:
//
//   empty    head == tail
//   full     (tail + 1) & mask == head      (one slot stays empty, so full and empty differ)
//
// The producer writes the slot, then stores tail with release; the consumer loads tail with acquire
// before it reads the slot, so it sees the message whole. The consumer stores head with release after
// it has read the slot; the producer loads head with acquire before it writes a slot again, so it
// never overwrites a message the consumer is still reading. Each thread loads its own index relaxed:
// only it writes that index.
//
// Who uses it: a plug-in, for the notes that a hand plays in its window (plugin/common/hand_notes.hpp). The
// engine facade (engine.hpp) queues its MIDI and parameter events in its own fixed array, single-threaded
// (one thread drives the engine).
//
// Not here: the arena that owns the slots (arena.hpp).

#include <atomic>
#include <cstddef>
#include <limits>
#include <span>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

// ===========================================================================================================
// SpscQueue
// ===========================================================================================================

/// Wait-free single-producer single-consumer ring buffer over arena memory, for messages of type T
/// copied by value. Life cycle: init (off the audio thread, from an arena), then push from one thread
/// and pop from one other, each as often as it likes. The queue owns no memory: its slots are a view
/// of the arena, which must outlive it. Exactly one producer thread and one consumer thread: a
/// second producer (or consumer) would race on tail (or head).
template <class T>
class SpscQueue {
  static_assert(std::is_trivially_copyable_v<T>, "messages are copied by value");

 public:
  /// An empty queue of capacity 0 until init: push and pop return false.
  SpscQueue() noexcept = default;

  /// Capacity is rounded up to a power of two; one slot stays empty. A failed init, also a
  /// re-init, leaves an empty queue of capacity 0: push and pop return false and touch no
  /// memory. A capacity of a quarter of the address space or more is out_of_memory.
  ///
  /// Precisely: the slot count N is the smallest power of two above `capacity` (at least 2), and the
  /// queue then holds up to N - 1 >= capacity messages (capacity() reports N - 1: a request of 15
  /// gets 15, one of 4 gets 7). out_of_memory when the arena cannot carve N slots, or when capacity
  /// is SIZE_MAX / 4 or more. Plan time, off the audio thread, with neither side running.
  Status init(Arena& arena, std::size_t capacity) noexcept {
    // 1. Empty first, so that every failure below leaves a queue that touches no memory.
    slots_ = {};
    mask_ = 0;
    head_.store(0, std::memory_order_relaxed);
    tail_.store(0, std::memory_order_relaxed);
    // 2. Refuse a capacity near the size_t range before counting: capacity + 1 would wrap (a queue
    //    of 1 for SIZE_MAX), or the doubling below would overflow into an endless loop.
    if (capacity >= (std::numeric_limits<std::size_t>::max() >> 2)) return Status::out_of_memory;
    // 3. N: the smallest power of two that holds capacity messages and the empty slot.
    std::size_t n = 2;
    while (n < capacity + 1) n <<= 1;
    const std::span<T> slots = arena.alloc<T>(n);
    if (slots.empty()) return Status::out_of_memory;
    slots_ = slots;
    mask_ = n - 1;
    return Status::ok;
  }

  /// Producer side. False if full.
  /// Copies v into the next slot and publishes it (the overview's release on tail); false, writing
  /// nothing, when the queue is full or not initialized. Wait-free, real-time safe.
  bool push(const T& v) noexcept BDSM_NONBLOCKING {
    const std::size_t t = tail_.load(std::memory_order_relaxed);  // its own index
    const std::size_t next = (t + 1) & mask_;
    // Full: the slot after tail is the one the consumer reads next. The acquire pairs with pop's
    // release on head, so the slot written below is one the consumer has finished reading. With
    // mask 0 (no init) next == 0 == head: false, and the empty span is never touched.
    if (next == head_.load(std::memory_order_acquire)) return false;
    slots_[t] = v;
    tail_.store(next, std::memory_order_release);  // the message, then the index that shows it
    return true;
  }

  /// Consumer side. False if empty.
  /// Copies the oldest message into out and frees its slot; false, leaving out alone, when the queue
  /// is empty (or not initialized). Wait-free, real-time safe.
  bool pop(T& out) noexcept BDSM_NONBLOCKING {
    const std::size_t h = head_.load(std::memory_order_relaxed);  // its own index
    // The acquire pairs with push's release on tail: the slot holds the whole message.
    if (h == tail_.load(std::memory_order_acquire)) return false;
    out = slots_[h];
    head_.store((h + 1) & mask_, std::memory_order_release);  // the read, then the slot freed
    return true;
  }

  /// The most messages the queue holds at once: N - 1 for N slots (0 before init or after a failed
  /// one).
  [[nodiscard]] std::size_t capacity() const noexcept { return slots_.empty() ? 0 : mask_; }

 private:
  std::span<T> slots_;    ///< the N slots, carved from the arena by init (empty before it)
  std::size_t mask_ = 0;  ///< N - 1: an index wraps as (i + 1) & mask_
  /// The next slot the consumer reads (written by the consumer only). Each index is 64-byte aligned
  /// (kCacheLine), on a 64-byte line of its own, so that the two threads' stores do not share one;
  /// on Apple silicon, whose lines are 128 bytes (rt::kSharingGranule), the two can still share one,
  /// depending on where the queue lies.
  alignas(kCacheLine) std::atomic<std::size_t> head_{0};
  alignas(kCacheLine) std::atomic<std::size_t> tail_{0};  ///< the next slot the producer writes
};

}  // namespace bdsm
