#pragma once
// -- Tests / Memory keeper: one that only writes down what it is given --------------------------------------
// OBJECT:    NotingKeeper, a rt::MemoryKeeper for the tests of whoever puts memory into a keeper's hands: it
//            asks no system, it knows what it holds, and it counts what nobody may do to it.
// INVARIANT: `holds` has each block that was taken and not yet given back, by its address; `wrong` counts a
//            block taken twice and one given back that it doesn't hold, or in another size; a block that is
//            given back is still there, or reading it here is caught by AddressSanitizer.
// ENFORCED:  test: whoever uses it compares `holds` with what should be kept, and `wrong` with 0.
// SEE:       core/include/bdsm/rt/memory_keeper.hpp (the interface); test_rt.cpp, test_grand_change.cpp and
//            test_grand_microphones.cpp (its users).

#include <cstddef>
#include <map>

#include "bdsm/rt/memory_keeper.hpp"

namespace bdsmtest {

/// The keeper (the overview). One thread at a time.
class NotingKeeper final : public bdsm::rt::MemoryKeeper {
 public:
  /// Taken, unless it is told to refuse; twice the same address is wrong.
  bool keep(const void* block, std::size_t bytes) noexcept override {
    ++asked;
    if (refuses) return false;
    if (!holds.emplace(block, bytes).second) ++wrong;
    return true;
  }
  /// Given back: what it holds, in the size it was given, and memory that is still there.
  void let_go(const void* block, std::size_t bytes) noexcept override {
    const auto it = holds.find(block);
    if (block == nullptr || it == holds.end() || it->second != bytes) {
      ++wrong;
      return;
    }
    const auto* const bytes_of = static_cast<const volatile std::byte*>(block);
    (void)bytes_of[0], (void)bytes_of[bytes - 1];
    holds.erase(it);
  }
  /// The sizes of all that it holds, added up.
  [[nodiscard]] std::size_t bytes() const {
    std::size_t sum = 0;
    for (const auto& [block, size] : holds) sum += size;
    return sum;
  }

  std::map<const void*, std::size_t> holds;  ///< what it has: each block's address and size
  int asked = 0;                             ///< calls of keep()
  int wrong = 0;                             ///< calls that should not have been (the header)
  bool refuses = false;                      ///< every keep() is refused from now on
};

}  // namespace bdsmtest
