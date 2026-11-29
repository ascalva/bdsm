#pragma once
// Wait-free single-producer single-consumer ring buffer over arena memory.
// Used for control messages (MIDI, parameter changes) into the audio thread.

#include <atomic>
#include <cstddef>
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

  /// Capacity is rounded up to a power of two; one slot stays empty.
  Status init(Arena& arena, std::size_t capacity) noexcept {
    std::size_t n = 2;
    while (n < capacity + 1) n <<= 1;
    slots_ = arena.alloc<T>(n);
    if (slots_.empty()) return Status::out_of_memory;
    mask_ = n - 1;
    head_.store(0, std::memory_order_relaxed);
    tail_.store(0, std::memory_order_relaxed);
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
