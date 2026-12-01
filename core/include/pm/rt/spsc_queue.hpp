#pragma once
// Wait-free single-producer single-consumer ring buffer over arena memory.
// Used for control messages (MIDI, parameter changes) into the audio thread.

#include <atomic>
#include <cstddef>
#include <limits>
#include <span>
#include <type_traits>

#include "pm/config.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

template <class T>
class SpscQueue {
  static_assert(std::is_trivially_copyable_v<T>, "messages are copied by value");

 public:
  SpscQueue() noexcept = default;

  /// Capacity is rounded up to a power of two; one slot stays empty. A failed init, also a
  /// re-init, leaves an empty queue of capacity 0: push and pop return false and touch no
  /// memory. A capacity of a quarter of the address space or more is out_of_memory.
  Status init(Arena& arena, std::size_t capacity) noexcept {
    slots_ = {};
    mask_ = 0;
    head_.store(0, std::memory_order_relaxed);
    tail_.store(0, std::memory_order_relaxed);
    if (capacity >= (std::numeric_limits<std::size_t>::max() >> 2)) return Status::out_of_memory;
    std::size_t n = 2;
    while (n < capacity + 1) n <<= 1;
    const std::span<T> slots = arena.alloc<T>(n);
    if (slots.empty()) return Status::out_of_memory;
    slots_ = slots;
    mask_ = n - 1;
    return Status::ok;
  }

  /// Producer side. False if full.
  bool push(const T& v) noexcept PM_NONBLOCKING {
    const std::size_t t = tail_.load(std::memory_order_relaxed);
    const std::size_t next = (t + 1) & mask_;
    if (next == head_.load(std::memory_order_acquire)) return false;
    slots_[t] = v;
    tail_.store(next, std::memory_order_release);
    return true;
  }

  /// Consumer side. False if empty.
  bool pop(T& out) noexcept PM_NONBLOCKING {
    const std::size_t h = head_.load(std::memory_order_relaxed);
    if (h == tail_.load(std::memory_order_acquire)) return false;
    out = slots_[h];
    head_.store((h + 1) & mask_, std::memory_order_release);
    return true;
  }

  [[nodiscard]] std::size_t capacity() const noexcept { return slots_.empty() ? 0 : mask_; }

 private:
  std::span<T> slots_;
  std::size_t mask_ = 0;
  alignas(kCacheLine) std::atomic<std::size_t> head_{0};
  alignas(kCacheLine) std::atomic<std::size_t> tail_{0};
};

}  // namespace pm
