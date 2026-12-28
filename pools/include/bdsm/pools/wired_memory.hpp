#pragma once
// -- Pools / Wired memory: an instrument's memory, held in place by the system ------------------------------
// OBJECT:    WiredMemory, the keeper that a live front end hands to its engine (rt/memory_keeper.hpp): it has
//            the system wire the blocks that the engine plays from, so that no page of them is taken away
//            while nobody reads it; WiredReport, how much is wired and what was refused.
// INVARIANT: a block that keep() has agreed to stays in memory until let_go(); one that the system refuses is
//            used like any other memory, and is counted; the report's bytes are those of the blocks that are
//            wired now; no system call but mlock and munlock, and none on the audio thread.
// ENFORCED:  test: test_pool_platform.cpp ("wired memory: what is kept the system says is wired", "... a
//            block that cannot be wired is counted, and nothing else", "... two blocks on one page", "...
//            from several threads"); static: neither call is BDSM_NONBLOCKING, so none on the audio path
//            passes -Wfunction-effects.
// SEE:       rt/memory_keeper.hpp (the interface, and why memory at rest is taken away); ADR-0003 5.8 (no
//            page fault in a block); page_touch.hpp (the binary's own code, which cannot be wired);
//            plugin/common/worker_pool.hpp (its owner in a plug-in).
//
// Wired is what the systems call a page that stays where it is: mlock() asks for it and munlock() lets it go.
// The page is fetched first if it is not there. On an M2 Pro 100 MB took 4 ms, and 6 where nobody had written
// them yet, which then need no fault of their own (28 December 2026).
//
// What it costs is that nobody else can have that memory, also while the piano is silent. So a front end
// wires what it plays live, and lets go of it when its host does (Engine::keep_memory with null).
//
// Both systems have a limit, and beyond it they refuse:
//
//   macOS   vm.user_wire_limit for each process and vm.global_user_wire_limit for all of them: four fifths of
//           the 32 GB on that Mac
//   Linux   ulimit -l for each process, 8 MB or less where nobody has set it. Whoever plays live there sets
//           it where the real-time priority is set too: "@audio - memlock unlimited" in
//           /etc/security/limits.conf
//
// The program's own code cannot be wired on Apple silicon: macOS refuses that for pages that may be executed.
// So they may go again after a long rest; page_touch.hpp reads them before the first block.
//
// Blocks that share a page. The system counts whole pages, and two blocks on the heap may meet on one. macOS
// counts how often a page has been wired, so each of them can be let go by itself. Linux does not: there the
// page of both is free as soon as one of them goes. At most one page at each end of a block is lost by that.
//
// Not here: who is worth it (the engine's to say); huge pages.

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <sys/mman.h>

#include "bdsm/rt/memory_keeper.hpp"

namespace bdsm::pools {

/// What a WiredMemory holds, and what it was refused. A plain value.
struct WiredReport {
  std::size_t bytes = 0;          ///< wired now, the blocks' sizes added up
  std::size_t blocks = 0;         ///< and how many blocks they are
  std::uint64_t refused = 0;      ///< blocks that the system would not wire, ever
  std::size_t refused_bytes = 0;  ///< the last of them's size
  int error = 0;                  ///< and why, as errno has it; 0: none was refused
};

/// The keeper (the overview). Several threads may call it at once: a tuning's piano is made beside the one
/// that plays. It outlives every engine that it is handed to. Not on the audio thread: mlock() and munlock()
/// are system calls, and the first may have pages to fetch.
class WiredMemory final : public rt::MemoryKeeper {
 public:
  WiredMemory() noexcept = default;

  /// The block's pages are wired: false if the system refuses, which it does for the whole block.
  bool keep(const void* block, std::size_t bytes) noexcept override {
    if (mlock(block, bytes) != 0) {
      error_.store(errno, std::memory_order_relaxed);
      refused_bytes_.store(bytes, std::memory_order_relaxed);
      refused_.fetch_add(1, std::memory_order_relaxed);
#if !defined(__APPLE__)
      // Linux may have marked the pages before it ran out of memory for them, and says so all the same.
      (void)munlock(block, bytes);
#endif
      return false;
    }
    bytes_.fetch_add(bytes, std::memory_order_relaxed);
    blocks_.fetch_add(1, std::memory_order_relaxed);
    return true;
  }

  /// They may be taken away again.
  void let_go(const void* block, std::size_t bytes) noexcept override {
    (void)munlock(block, bytes);
    bytes_.fetch_sub(bytes, std::memory_order_relaxed);
    blocks_.fetch_sub(1, std::memory_order_relaxed);
  }

  /// What is wired, and what was refused. Any thread; while another one is in keep() its numbers may be of
  /// two moments.
  [[nodiscard]] WiredReport report() const noexcept {
    return {.bytes = bytes_.load(std::memory_order_relaxed),
            .blocks = blocks_.load(std::memory_order_relaxed),
            .refused = refused_.load(std::memory_order_relaxed),
            .refused_bytes = refused_bytes_.load(std::memory_order_relaxed),
            .error = error_.load(std::memory_order_relaxed)};
  }

 private:
  std::atomic<std::size_t> bytes_{0};          ///< WiredReport::bytes
  std::atomic<std::size_t> blocks_{0};         ///< WiredReport::blocks
  std::atomic<std::uint64_t> refused_{0};      ///< WiredReport::refused
  std::atomic<std::size_t> refused_bytes_{0};  ///< WiredReport::refused_bytes
  std::atomic<int> error_{0};                  ///< WiredReport::error
};

}  // namespace bdsm::pools
