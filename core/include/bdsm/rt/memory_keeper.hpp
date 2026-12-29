#pragma once
// -- Runtime / Memory keeper: whoever sees to it that memory at rest stays where it is ----------------------
// OBJECT:    MemoryKeeper, the interface of whoever sees to it that the system leaves a block of memory in
//            place while nobody plays from it; KeptMemory, one block in a keeper's hands for as long as the
//            object is there.
// INVARIANT: what a keeper has taken it is given back once, at the same address and in the same size, and
//            before the memory is freed; a keeper reads what it has and never writes there; one that cannot
//            take a block leaves everything as it was, and the block serves all the same; no sample depends
//            on who keeps what.
// ENFORCED:  structural (KeptMemory gives back what it has before it takes something else, and when it
//            goes); test: test_rt.cpp's "kept memory: ..." cases, with a keeper that writes down what it is
//            asked for, and test_grand_change.cpp's "what a piano plays from is kept ..."; convention:
//            who frees a block lets go of it first (HeapArena does), and nothing here is called on the audio
//            thread.
// SEE:       ADR-0003 5.8 (no page fault in a block) and ADR-0021 9 (why a whole piano needs a keeper);
//            arena.hpp (HeapArena::keep, the largest user); engine/engine.hpp (Engine::keep_memory: how a
//            front end says who keeps); pools/include/bdsm/pools/page_rounds.hpp (the plug-ins' keeper).
//
// Memory is lent. The system notices which pages of it are read, and when it runs short it takes away those
// that have rested the longest: it presses them together, or writes them to the disk. Whoever reads such a
// page next has to wait until it is back.
//
// A piano is full of memory at rest. A string that nobody plays is asleep, and none of its numbers is read
// until its key is struck. So a player who comes back to a corner of the keyboard after half a minute may
// find all that belongs to these keys gone, and it is fetched in the middle of their first buffer. On an M2
// Pro that was short of memory, pages that nobody had read for 16 to 30 s were gone; ten keys struck together
// then had 250 to 520 pages fetched, at 5 to 8 us each: 1 to 4 ms, where a buffer of 128 samples lasts 2.7
// (27 December 2026, on a prototype of the full soundboard).
//
// Somebody has to see to it that these pages do not count as unused, and the core cannot: it asks the system
// for nothing, and has no thread of its own. So the front end brings a keeper, and whoever builds an
// instrument puts the blocks into its hands that the instrument plays from. A keeper may refuse a block. That
// is memory like any other then, and the piano plays as it would without a keeper.
//
//   who                         what
//   the front end               makes a keeper, and names it to its engine (Engine::keep_memory)
//   the engine, off the audio   puts the piano's memory into the keeper's hands when it is built, and takes
//   thread                      it back before it is freed
//   the audio thread            nothing
//
// Not here: how a block is kept in place (pools/: page_rounds.hpp); which memory is worth keeping (each
// owner's to say, such as engine/grand_microphones.hpp).

#include <cstddef>
#include <utility>

namespace bdsm::rt {

/// Whoever keeps blocks of memory in place. Off the audio thread; several threads may call it at once, each
/// for blocks of its own. It must outlive every KeptMemory that names it.
class MemoryKeeper {
 public:
  /// From now on the keeper sees to it that [block, block + bytes) stays in place, also while nobody plays
  /// from it, until let_go(). It may read the block at any time and on any thread, also while the audio
  /// thread writes there; so every byte of it has to be readable for as long. False, and nothing has changed,
  /// if it does not take the block; no let_go() follows then.
  virtual bool keep(const void* block, std::size_t bytes) noexcept = 0;
  /// The block may be taken away again, and the keeper does not touch it any more once this has returned. For
  /// exactly what keep() was given and has agreed to, once.
  virtual void let_go(const void* block, std::size_t bytes) noexcept = 0;

 protected:
  /// For the classes that are one.
  MemoryKeeper() noexcept = default;
  /// Not virtual: nobody deletes a keeper by this name.
  ~MemoryKeeper() = default;
  MemoryKeeper(const MemoryKeeper&) = delete;
  MemoryKeeper& operator=(const MemoryKeeper&) = delete;
};

/// One block in the hands of a keeper, for as long as this object is there (the overview). It does not own
/// the memory: whoever does lets go of it here first. One thread at a time; not the audio thread.
class KeptMemory {
 public:
  /// Nothing, in nobody's hands.
  KeptMemory() noexcept = default;
  /// Not copyable: a block is given back once.
  KeptMemory(const KeptMemory&) = delete;
  KeptMemory& operator=(const KeptMemory&) = delete;
  /// Given back.
  ~KeptMemory() { let_go(); }

  /// [block, block + bytes) goes into `keeper`'s hands, and what was kept here until now is given back first.
  /// Nothing happens if that is the same block in the same hands. Null, or no block, or none of its bytes:
  /// nothing is kept. True if the block is kept now; a keeper that has refused it is asked again next time.
  bool keep(MemoryKeeper* keeper, const void* block, std::size_t bytes) noexcept {
    if (keeper_ != nullptr && keeper == keeper_ && block == block_ && bytes == bytes_) return true;
    let_go();
    if (keeper == nullptr || block == nullptr || bytes == 0 || !keeper->keep(block, bytes)) return false;
    keeper_ = keeper, block_ = block, bytes_ = bytes;
    return true;
  }
  /// What is kept is given back; nothing if there is nothing.
  void let_go() noexcept {
    if (keeper_ != nullptr) keeper_->let_go(block_, bytes_);
    keeper_ = nullptr, block_ = nullptr, bytes_ = 0;
  }
  /// The block is in a keeper's hands.
  [[nodiscard]] bool kept() const noexcept { return keeper_ != nullptr; }
  /// This one for that one; no keeper is asked.
  void swap(KeptMemory& other) noexcept {
    std::swap(keeper_, other.keeper_), std::swap(block_, other.block_), std::swap(bytes_, other.bytes_);
  }

 private:
  MemoryKeeper* keeper_ = nullptr;  ///< whose hands; null: nobody's, and then the next two say nothing
  const void* block_ = nullptr;     ///< the block's first byte
  std::size_t bytes_ = 0;           ///< and its size
};

}  // namespace bdsm::rt
