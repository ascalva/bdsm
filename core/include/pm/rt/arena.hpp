#pragma once
// Bump arena: all audio-path memory is carved from one block sized when a plan
// is built. Allocation never throws; on overflow it returns an empty span and
// sets failed(), which plan building turns into Status::out_of_memory.
//
// Arena is the interface every component's init() takes; StaticArena and HeapArena own
// the storage. Nothing is destroyed through an Arena*, so Arena has no virtual destructor
// (no vtable: the static-arena firmware links no heap release code).
//
// Every allocation is kAlign-aligned (one cache line, 64 bytes). A type aligned to the sharing
// granule (rt::kSharingGranule, 128 bytes: a claim word, a participant's count) gets granules of
// its own (ADR-0003 5.2): its allocation counts the padding its first object can need, so
// bytes_for, and every required_bytes summed from it, stays exact wherever the allocation falls.
// StaticArena's and HeapArena's storage is 128-aligned, so where that padding goes depends on
// the allocations before it alone, not on the storage's address.

#include <cstddef>
#include <cstdint>
#include <new>
#include <span>
#include <type_traits>

#include "pm/config.hpp"

namespace pm {

class Arena {
 public:
  static constexpr std::size_t kAlign = kCacheLine;
  /// The largest alignment a type may ask of alloc: the sharing granule.
  static constexpr std::size_t kMaxAlign = rt::kSharingGranule;

  Arena(const Arena&) = delete;
  Arena& operator=(const Arena&) = delete;

  /// Bytes one allocation of n objects of T consumes: n sizeof(T) rounded up to the alignment,
  /// and for a type aligned beyond kAlign also the most padding its first object can need
  /// (alignof(T) - kAlign), which the allocation consumes whether it needs it or not.
  template <class T>
  static constexpr std::size_t bytes_for(std::size_t n) noexcept {
    const std::size_t rounded = (n * sizeof(T) + kAlign - 1) / kAlign * kAlign;
    if constexpr (alignof(T) > kAlign) {
      return n == 0 ? 0 : rounded + (alignof(T) - kAlign);
    } else {
      return rounded;
    }
  }

  /// n value-initialized (zeroed) objects, 64-byte aligned, or alignof(T)-aligned for a type
  /// aligned beyond that (at most kMaxAlign); exactly bytes_for<T>(n) bytes are consumed. A
  /// request larger than the space left fails, also one whose byte count n sizeof(T) would
  /// overflow std::size_t (it used to wrap to a small block and hand out n objects past its end).
  template <class T>
  std::span<T> alloc(std::size_t n) noexcept {
    static_assert(std::is_trivially_destructible_v<T>, "arena objects are never destroyed");
    static_assert(alignof(T) <= kMaxAlign, "the arena aligns to at most the sharing granule");
    if (n == 0) return {};
    const std::size_t left = capacity_ - used_;  // used_ <= capacity_ always
    if (base_ == nullptr || n > left / sizeof(T) || bytes_for<T>(n) > left) {
      failed_ = true;
      return {};
    }
    const std::size_t need = bytes_for<T>(n);
    std::byte* p = base_ + used_;
    if constexpr (alignof(T) > kAlign) {
      // p is kAlign-aligned, so this skips at most alignof(T) - kAlign bytes, which need counts.
      const auto addr = reinterpret_cast<std::uintptr_t>(p);
      p += (alignof(T) - addr % alignof(T)) % alignof(T);
    }
    used_ += need;
    T* first = reinterpret_cast<T*>(p);
    for (std::size_t i = 0; i < n; ++i) ::new (static_cast<void*>(first + i)) T();
    return {first, n};
  }

  [[nodiscard]] bool failed() const noexcept { return failed_; }
  [[nodiscard]] std::size_t used() const noexcept { return used_; }
  [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }

  /// Forget all allocations (the caller guarantees nothing still points into them).
  void reset() noexcept {
    used_ = 0;
    failed_ = false;
  }

 protected:
  // Only the owning arenas below construct and destroy one.
  Arena() noexcept = default;
  Arena(void* buffer, std::size_t bytes) noexcept { reset_storage(buffer, bytes); }
  ~Arena() = default;

  void reset_storage(void* buffer, std::size_t bytes) noexcept {
    // Align the start; the usable capacity shrinks by the padding.
    auto addr = reinterpret_cast<std::uintptr_t>(buffer);
    const std::uintptr_t aligned = (addr + kAlign - 1) & ~(static_cast<std::uintptr_t>(kAlign) - 1);
    const std::size_t pad = static_cast<std::size_t>(aligned - addr);
    if (buffer == nullptr || bytes < pad) {
      base_ = nullptr;
      capacity_ = 0;
    } else {
      base_ = reinterpret_cast<std::byte*>(aligned);
      capacity_ = (bytes - pad) / kAlign * kAlign;
    }
    used_ = 0;
    failed_ = false;
  }

 private:
  std::byte* base_ = nullptr;
  std::size_t capacity_ = 0;
  std::size_t used_ = 0;
  bool failed_ = false;
};

/// Arena over a static buffer (embedded targets), 128-aligned.
template <std::size_t Bytes>
class StaticArena final : public Arena {
 public:
  StaticArena() noexcept { reset_storage(storage_, Bytes); }

 private:
  alignas(kMaxAlign) std::byte storage_[Bytes];
};

#if !defined(PM_EMBEDDED)
/// Arena owning one heap block, 128-aligned, allocated at construction (off the audio thread).
class HeapArena final : public Arena {
 public:
  explicit HeapArena(std::size_t bytes) noexcept {
    if (bytes > 0) {
      block_ = ::operator new(bytes, std::align_val_t{kMaxAlign}, std::nothrow);
      bytes_ = block_ != nullptr ? bytes : 0;
    }
    reset_storage(block_, bytes_);
  }
  HeapArena(const HeapArena&) = delete;
  HeapArena& operator=(const HeapArena&) = delete;
  ~HeapArena() {
    if (block_ != nullptr) ::operator delete(block_, std::align_val_t{kMaxAlign});
  }

 private:
  void* block_ = nullptr;
  std::size_t bytes_ = 0;
};
#endif

}  // namespace pm
