#pragma once
// -- Plugin / BlockGate: a host's blocks kept out of an instance while it is rebuilt ------------------------
// OBJECT:    BlockGate, through which every block of a host's goes into an instance; BlockGate::Visit, a
//            block's way through it; and BlockGate::Closed, the gate kept closed by somebody who prepares or
//            stops the instance.
// INVARIANT: while anybody has been told that the gate is closed, no visitor is inside; a visitor never
//            waits, takes no lock and makes no system call; the gate opens when the last one who closed it
//            has gone.
// ENFORCED:  test: tests/cpp/test_block_gate.cpp (the count, the wait and its end, and both sides at full
//            speed, under ThreadSanitizer too), tests/plugin (the same behind JUCE's processor); static:
//            BDSM_NONBLOCKING, where the compiler knows it.
// SEE:       engine_processor.hpp (who closes it, and when).
//
// A host's blocks and its other calls come on different threads. A block must not run while the instance is
// being prepared, since that takes the engine apart, and the audio thread must not wait until it is over,
// since that may take seconds. So a block that finds the gate closed is silent and goes back, and whoever
// closes the gate waits for the block that is inside.
//
// Why not JUCE's own. juce::AudioProcessor has suspendProcessing(), a flag which its wrappers look at under a
// lock that they hold round every block; setting the flag takes that lock. But the wrapper for Audio Units
// also calls a prepare with the same lock in hand, and a prepare has to wait for one that is under way
// already, such as the timer's. If that one then sets the flag, each waits for the other, for ever. Here
// there is no lock: whoever closes the gate waits for blocks alone, and a block waits for nobody.
//
// The two counts. One is of those who are inside, the other of those who keep the gate closed. Each side
// writes its own first, and then reads the other's:
//
//      a block                                    whoever closes the gate
//   1  inside + 1                                 closed + 1
//   2  closed > 0? inside - 1, silence, back      wait until inside = 0
//   3  plays                                      rebuilds
//   4  inside - 1                                 closed - 1
//
// If both come at the same moment, one of them at least reads what the other has written: either the block
// turns back, or it is waited for. That needs one order of the steps 1 and 2 of both sides which both threads
// agree on, so these are sequentially consistent. With acquire and release alone, each side could still read
// the other's count as it was before, and both would go on. Step 4 releases what was done in step 3, and
// step 2 acquires it: a block finds the engine as the prepare has left it, and the other way round.
//
// Why counts and not flags. An instance may be released while the timer prepares it: the gate is then open
// again when both have gone, whichever goes first. And a host may reset an instance on one thread while a
// block runs on another; it should not, but the gate at least counts them right.

#include <atomic>
#include <chrono>
#include <optional>
#include <thread>

#include "bdsm/config.hpp"

namespace bdsm::plugin {

/// The gate (the overview). One for each instance.
class BlockGate {
 public:
  class Visit;
  class Closed;

  BlockGate() = default;  ///< open
  BlockGate(const BlockGate&) = delete;
  BlockGate& operator=(const BlockGate&) = delete;

  /// Somebody keeps it closed, or tries to. It may be otherwise a moment later: for tests and reports.
  [[nodiscard]] bool closed() const noexcept { return closed_.load(std::memory_order_acquire) > 0; }

 private:
  std::atomic<int> inside_{0};  ///< visitors inside, and those who are about to turn back
  std::atomic<int> closed_{0};  ///< those who keep it closed
  static_assert(std::atomic<int>::is_always_lock_free);
};

/// A visitor, from its first act to its last: inside until it goes, if the gate was open.
class BlockGate::Visit {
 public:
  /// In, or turned back at once.
  [[nodiscard]] explicit Visit(BlockGate& gate) noexcept BDSM_NONBLOCKING : gate_(gate) {
    gate_.inside_.fetch_add(1, std::memory_order_seq_cst);
    in_ = gate_.closed_.load(std::memory_order_seq_cst) == 0;
    if (!in_) leave();
  }
  /// Out. Whoever has waited for it sees all that it has done inside.
  ~Visit() {
    if (in_) leave();
  }
  Visit(const Visit&) = delete;
  Visit& operator=(const Visit&) = delete;
  /// It is inside.
  [[nodiscard]] explicit operator bool() const noexcept BDSM_NONBLOCKING { return in_; }

 private:
  /// One fewer.
  void leave() noexcept BDSM_NONBLOCKING { gate_.inside_.fetch_sub(1, std::memory_order_release); }

  BlockGate& gate_;  ///< whose
  bool in_ = false;  ///< it was open
};

/// The gate closed, for as long as this lives.
class BlockGate::Closed {
 public:
  /// Closes it, and returns when nobody is inside any more, however long that takes. Every block has an end.
  [[nodiscard]] explicit Closed(BlockGate& gate) : Closed(gate, std::nullopt) {}
  /// The same, but no longer than `longest`. If somebody still is inside then, it is false, and the gate is
  /// again as it was before.
  [[nodiscard]] Closed(BlockGate& gate, std::chrono::milliseconds longest)
      : Closed(gate, std::optional<std::chrono::milliseconds>(longest)) {}
  /// Open again, unless somebody else keeps it closed.
  ~Closed() {
    if (closed_) open();
  }
  Closed(const Closed&) = delete;
  Closed& operator=(const Closed&) = delete;
  /// It is closed, and nobody inside.
  [[nodiscard]] explicit operator bool() const noexcept { return closed_; }

 private:
  using Clock = std::chrono::steady_clock;
  /// How long it sleeps between two looks: a block takes some milliseconds, what follows a good deal longer.
  static constexpr std::chrono::milliseconds kStep{1};

  /// Both; without `longest` there is no limit.
  Closed(BlockGate& gate, std::optional<std::chrono::milliseconds> longest) : gate_(gate) {
    gate_.closed_.fetch_add(1, std::memory_order_seq_cst);
    const Clock::time_point begun = Clock::now();
    while (gate_.inside_.load(std::memory_order_seq_cst) > 0) {
      if (longest && Clock::now() - begun >= *longest) {
        closed_ = false;
        open();
        return;
      }
      std::this_thread::sleep_for(kStep);
    }
  }
  /// One fewer who keeps it closed.
  void open() noexcept { gate_.closed_.fetch_sub(1, std::memory_order_release); }

  BlockGate& gate_;     ///< whose
  bool closed_ = true;  ///< it has not given up
};

}  // namespace bdsm::plugin
