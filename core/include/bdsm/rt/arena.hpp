#pragma once
// -- Runtime / Arena: the one block of memory a plan carves all its parts from ------------------------------
// OBJECT:    a bump allocator over one block of memory, sized when a plan is built, from which every
//            component's init() carves the arrays the audio path touches; Arena is the interface
//            those init()s take, StaticArena (a static buffer, for the Cortex-M7) and HeapArena
//            (one heap block) own the storage, and SubArena carves again inside a block another
//            arena handed out (a cluster's job plan, rebuilt at every prepare()).
// INVARIANT: an allocation of n objects of T consumes exactly bytes_for<T>(n) bytes wherever it
//            falls, so a required_bytes summed from bytes_for is exact; each block is aligned to
//            kAlign (64 bytes), or to alignof(T) or what the caller asks for where that is more (at most
//            kMaxAlign, the 128-byte sharing granule), and its objects are value-initialized; a request that
//            does not fit, or whose byte count overflows, returns an empty span, sets failed() and
//            consumes nothing; no object is ever destroyed, and nothing is freed one by one; a heap block
//            that somebody keeps in place is given back before it is freed.
// ENFORCED:  static: alloc's static_asserts (T trivially destructible; alignof(T) <= kMaxAlign);
//            test: test_rt.cpp's "arena hands out zeroed, aligned blocks and reports overflow",
//            "static arena works without the heap", "arena refuses a request whose byte count
//            overflows", "the arena keeps its 64-byte alignment and gives a granule-aligned type
//            granules of its own", "both arenas' storage is 128-aligned, so a granule block's padding
//            depends on the blocks before it", "a required_bytes summed from bytes_for is exact with
//            granule-aligned blocks", "the arena refuses a granule-aligned request that does not
//            fit, or whose byte count overflows", "a sub-arena carves inside its block, exactly
//            as the arenas do" and "kept memory: a heap arena's block is given back before it is freed";
//            the components' own exactness checks, such as test_modal_bank.cpp's
//            "ModalBank::required_bytes is exactly what init uses".
// SEE:       DESIGN.md "Rules" (all memory from an arena sized when the plan compiles); ADR-0003 5.2
//            (the 128-byte granule: why the protocol's words need it) and 5.8 (memory touched at
//            prepare()); config.hpp (kCacheLine, kSharingGranule); job.hpp (the largest user of the
//            128-byte path); memory_keeper.hpp (who keeps a heap block in place).
//
// Bump arena: all audio-path memory is carved from one block sized when a plan
// is built. Allocation never throws; on overflow it returns an empty span and
// sets failed(), which plan building turns into Status::out_of_memory.
//
// How it works. The arena keeps a base address, a capacity and a count of bytes used. alloc<T>(n)
// hands out the next bytes_for<T>(n) bytes, value-initializes n objects of T there, and advances
// the count; nothing is ever given back except all at once (reset()). So the audio path never
// allocates, and a component's required_bytes(...) says exactly how large an arena its init needs
// (it sums bytes_for over the allocations its init makes, in any order).
//
// Arena is the interface every component's init() takes; StaticArena and HeapArena own
// the storage, and SubArena carves again inside a block one of them handed out, for a part a
// component rebuilds at plan time. Nothing is destroyed through an Arena*, so Arena has no virtual
// destructor (no vtable: the static-arena firmware links no heap release code).
//
// Alignment, and the 128-byte path. Every allocation is kAlign-aligned (one cache line, 64 bytes). A
// type aligned to the sharing granule (rt::kSharingGranule, 128 bytes: a claim word, a participant's
// count) gets granules of its own (ADR-0003 5.2), so that no other thread's word shares its cache line
// on Apple silicon. Its first object must then start on a 128-byte boundary, and the bump pointer,
// always 64-aligned, is either on one or 64 bytes short of one. So its allocation counts the padding
// its first object can need (alignof(T) - kAlign = 64 bytes), whether it needs it or not: the padding
// comes first when it is needed, and the 64 bytes go unused after the objects when it is not. Each
// allocation therefore consumes exactly bytes_for, and every required_bytes summed from it stays exact
// wherever the allocation falls. StaticArena's and HeapArena's storage is 128-aligned, so where that
// padding goes depends on the allocations before it alone, not on the storage's address.
// The same goes for an array of plain numbers of which several threads write parts of whole granules:
// alloc<double, kMaxAlign>(n) begins it on a granule, so that no part shares a line with the next one.
// (Why not trust the allocator: on a heap with frees in between, macOS's allocator put about half of
// the blocks of 64, 320 and 448 bytes asked for at 64-byte alignment at 64 mod 128; PROGRESS.md, P3.2.)
//
// Why every object is value-initialized. The components start from a defined state (zero for the
// plain types they carve), and the pages are written now, at plan time, so no first-touch page fault
// lands in an audio block later (ADR-0003 5.8). Pages that nobody reads for a while the system may take away
// again; a HeapArena may therefore be put into the hands of whoever keeps it in place (keep()).
//
// Not here: who sizes the arena (each component's required_bytes); the plan swap that replaces one
// (DESIGN.md's Tier C).

#include <cstddef>
#include <cstdint>
#include <new>
#include <span>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/rt/memory_keeper.hpp"

namespace bdsm {

// ===========================================================================================================
// Arena: the interface every init() takes
// ===========================================================================================================

/// One block of memory and the bytes used of it. Not constructible itself (its constructors are
/// protected): StaticArena and HeapArena below own the storage, and SubArena views a block of one. Plan time
/// only: init()s carve from it off the audio thread, one thread at a time (it has no synchronization); the
/// audio path only uses what was carved. The objects it hands out live as long as the arena's storage and are
/// never destroyed.
class Arena {
 public:
  /// The alignment of every allocation, in bytes: one cache line (kCacheLine, 64).
  static constexpr std::size_t kAlign = kCacheLine;
  /// The largest alignment a type may ask of alloc: the sharing granule.
  static constexpr std::size_t kMaxAlign = rt::kSharingGranule;

  /// Not copyable: a copy would hand out the same bytes twice.
  Arena(const Arena&) = delete;
  Arena& operator=(const Arena&) = delete;

  /// Bytes one allocation of n objects of T consumes: n sizeof(T) rounded up to the alignment,
  /// and where the first object is to be aligned beyond kAlign (Align: a power of two, the type's own
  /// alignment by default) also the most padding that can need (Align - kAlign), which the allocation
  /// consumes whether it needs it or not. 0 for n == 0. Always a multiple of kAlign, so the bump pointer
  /// stays kAlign-aligned. A constant expression: components sum it in their required_bytes. It does not
  /// guard against overflow; alloc checks the count before it computes it.
  template <class T, std::size_t Align = alignof(T)>
  static constexpr std::size_t bytes_for(std::size_t n) noexcept {
    const std::size_t rounded = (n * sizeof(T) + kAlign - 1) / kAlign * kAlign;
    if constexpr (Align > kAlign) {
      return n == 0 ? 0 : rounded + (Align - kAlign);
    } else {
      return rounded;
    }
  }

  /// n value-initialized (zeroed) objects, the first of them 64-byte aligned, or Align-aligned where that
  /// is more (at most kMaxAlign); exactly bytes_for<T, Align>(n) bytes are consumed. A
  /// request larger than the space left fails, also one whose byte count n sizeof(T) would
  /// overflow std::size_t (it used to wrap to a small block and hand out n objects past its end).
  ///
  /// A failure returns an empty span, sets failed() (it stays set until reset()) and consumes
  /// nothing, so a component carves on and checks failed() once at the end. n == 0 returns an empty
  /// span and is no failure. Plan time: the audio path only uses what was carved.
  template <class T, std::size_t Align = alignof(T)>
  std::span<T> alloc(std::size_t n) noexcept {
    static_assert(std::is_trivially_destructible_v<T>, "arena objects are never destroyed");
    static_assert(Align <= kMaxAlign, "the arena aligns to at most the sharing granule");
    static_assert(Align >= alignof(T) && (Align & (Align - 1)) == 0, "no alignment for this type");
    if (n == 0) return {};
    // 1. Refuse what does not fit, consuming nothing. The count is checked first, so that a byte
    //    count n sizeof(T) that would overflow std::size_t is refused before bytes_for computes it.
    const std::size_t left = capacity_ - used_;  // used_ <= capacity_ always
    if (base_ == nullptr || n > left / sizeof(T) || bytes_for<T, Align>(n) > left) {
      failed_ = true;
      return {};
    }
    const std::size_t need = bytes_for<T, Align>(n);
    std::byte* p = base_ + used_;
    // 2. Aligned beyond kAlign: skip to that alignment (0 or 64 bytes for the granule).
    if constexpr (Align > kAlign) {
      // p is kAlign-aligned, so this skips at most Align - kAlign bytes, which need counts.
      const auto addr = reinterpret_cast<std::uintptr_t>(p);
      p += (Align - addr % Align) % Align;
    }
    // 3. Consume exactly need, whatever was skipped: the next allocation starts kAlign-aligned, and
    //    a required_bytes summed from bytes_for stays exact.
    used_ += need;
    // 4. Value-initialize every object (the overview: a defined state, and the pages touched now).
    T* first = reinterpret_cast<T*>(p);
    for (std::size_t i = 0; i < n; ++i) ::new (static_cast<void*>(first + i)) T();
    return {first, n};
  }

  /// An allocation has failed since construction or the last reset(): a component's init returns
  /// out_of_memory when it sees this after carving.
  [[nodiscard]] bool failed() const noexcept { return failed_; }
  /// Bytes consumed so far (a sum of bytes_for, in the allocations' order).
  [[nodiscard]] std::size_t used() const noexcept { return used_; }
  /// The usable bytes: the storage after aligning its start to kAlign, rounded down to a multiple of
  /// kAlign (0 for no storage).
  [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }

  /// Forget all allocations (the caller guarantees nothing still points into them).
  /// Clears failed() too. The memory is not cleared now: the next alloc value-initializes what it
  /// hands out. Plan time (a component re-initialized on the same arena: Cluster::init's doc).
  void reset() noexcept {
    used_ = 0;
    failed_ = false;
  }

 protected:
  // Only the arenas below construct and destroy one.
  /// No storage: every alloc fails.
  Arena() noexcept = default;
  /// The arena over `bytes` bytes at `buffer` (reset_storage).
  Arena(void* buffer, std::size_t bytes) noexcept { reset_storage(buffer, bytes); }
  /// Not virtual: nothing is destroyed through an Arena* (the overview: no vtable, so the static
  /// firmware links no heap release code).
  ~Arena() = default;

  /// Takes `bytes` bytes at `buffer` as the storage, with nothing used: the start aligned up to
  /// kAlign and the capacity rounded down to a multiple of it. A null buffer, or one too short to
  /// reach an aligned start, gives no storage (capacity 0: every alloc fails).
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
  std::byte* base_ = nullptr;  ///< the first usable byte, kAlign-aligned; null: no storage
  std::size_t capacity_ = 0;   ///< usable bytes from base_, a multiple of kAlign
  std::size_t used_ = 0;       ///< bytes consumed, a multiple of kAlign; never above capacity_
  bool failed_ = false;        ///< an allocation failed since construction or the last reset()
};

// ===========================================================================================================
// The owning arenas
// ===========================================================================================================

/// Arena over a static buffer (embedded targets), 128-aligned.
/// Bytes bytes inside the object itself, so it needs no heap: the Cortex-M7's firmware declares one
/// statically. Its capacity is Bytes rounded down to a multiple of kAlign.
template <std::size_t Bytes>
class StaticArena final : public Arena {
 public:
  /// The arena over its own storage: Bytes bytes, 128-aligned, nothing used.
  StaticArena() noexcept { reset_storage(storage_, Bytes); }

 private:
  alignas(kMaxAlign) std::byte storage_[Bytes];  ///< 128-aligned: the 128-byte path's padding is fixed
};

/// An arena over a block that another arena handed out: for a component that keeps no arena after
/// its init() and must still carve a part of itself again at plan time. Its init() carves the block
/// at the most that part can need; each rebuild carves the part from a SubArena over the block anew
/// (a cluster's job plan: Cluster::init() carves the block, every Cluster::prepare() builds the plan
/// in it). It owns nothing: the block's owner keeps it alive. Its start is aligned up to kAlign, as
/// every arena's; a block carved as 128-byte granules starts on one, so the 128-byte path's padding
/// inside it depends on its own allocations alone, as in the two arenas above. Plan time. Test:
/// test_rt.cpp's "a sub-arena carves inside its block, exactly as the arenas do".
class SubArena final : public Arena {
 public:
  /// The arena over `block`, nothing used; an empty block gives no storage (every alloc fails).
  explicit SubArena(std::span<std::byte> block) noexcept : Arena(block.data(), block.size()) {}
};

#if !defined(BDSM_EMBEDDED)
/// Arena owning one heap block, 128-aligned, allocated at construction (off the audio thread).
/// A block that cannot be allocated leaves an arena with no storage (capacity 0), so the init that
/// carves from it returns out_of_memory. The block is freed when the arena is destroyed. Not on the
/// Cortex-M7 (BDSM_EMBEDDED), which has no heap arena.
class HeapArena final : public Arena {
 public:
  /// Allocates `bytes` bytes, aligned to kMaxAlign, without throwing; 0 bytes allocates nothing.
  explicit HeapArena(std::size_t bytes) noexcept {
    if (bytes > 0) {
      block_ = ::operator new(bytes, std::align_val_t{kMaxAlign}, std::nothrow);
      bytes_ = block_ != nullptr ? bytes : 0;
    }
    reset_storage(block_, bytes_);
  }
  /// Not copyable: the block has one owner.
  HeapArena(const HeapArena&) = delete;
  HeapArena& operator=(const HeapArena&) = delete;
  /// Whoever keeps the block gets it back; then it is freed with the alignment it was allocated with.
  ~HeapArena() {
    kept_.let_go();
    if (block_ != nullptr) ::operator delete(block_, std::align_val_t{kMaxAlign});
  }

  /// `keeper` keeps the whole block in place while nobody reads it (memory_keeper.hpp), from now on until
  /// another one is named or the arena goes; null: nobody does. False if nobody does now, which changes
  /// nothing for those whose memory it is. Any time at which the audio thread is not in this memory.
  bool keep(rt::MemoryKeeper* keeper) noexcept { return kept_.keep(keeper, block_, bytes_); }

 private:
  void* block_ = nullptr;  ///< the heap block (null: none)
  std::size_t bytes_ = 0;  ///< its size in bytes (0: none)
  rt::KeptMemory kept_;    ///< and whose hands it is in
};
#endif

}  // namespace bdsm
