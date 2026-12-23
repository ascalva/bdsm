#pragma once
// -- pmcore / ForkLock: a lock whose holder a forked child can tell is gone ---------------------------------
// OBJECT:    ForkLock, the lock that every call on a Python-facing engine object (a key, the case) takes;
//            ForkHold, its scope guard, which raises where the lock can never be had.
// INVARIANT: at most one thread of a process holds the lock; the lock of an object that was in use when
//            the process was forked is refused in the child, at once and for good, and never waited for;
//            one that was free then works in the child as in the parent. A thread that waits blocks only
//            itself (its caller has released the GIL).
// ENFORCED:  structural: one atomic word says both that the lock is held and in which process, so a fork
//            finds it free or held, never in between; test: test_pmcore_bindings.py's "two_threads",
//            "strike_during" and "getters_during" (one caller at a time, a deadlock caught by a watchdog),
//            "fork_during" (a child refuses the objects in use at the fork and uses the others) and
//            "fork_idle"; convention: the fork guard is installed before the first ForkLock is taken
//            (pmcore installs it as the module is imported, and the import fails if it cannot).
// SEE:       ADR-0003 5.7 (pools and forks); pools/include/pm/pools/fork_guard.hpp (the fork epoch);
//            key_pool.hpp (the pool a key renders on, dead in a child too).
//
// Why the objects need a lock. pmcore's calls release Python's global lock (the GIL) while they compute,
// so that other Python threads run meanwhile; the GIL then no longer keeps two threads out of one object.
// Each object has a lock of its own instead, so that separate objects still render in parallel. It is
// taken after the GIL is released and given back before the GIL is taken again, so no thread waits for
// one while it holds the other.
//
// What a fork does to it. fork() copies the whole memory but only the calling thread. If another thread
// was rendering a key at that moment, the child's copy of the key's lock says "held", by a thread that
// does not exist there, and nobody will ever release it: a child that waited would hang for good. The
// key itself is a copy taken in the middle of a sample, half stepped. So in the child such a key is
// refused: every call on it raises RuntimeError, and the program builds a new one. A key that no thread
// was using is whole, its lock free, and the child may use it.
//
// Why one word, and not std::mutex. A mutex with a note beside it of who holds it would have to be two
// writes: a fork between them would find the mutex locked and no note, and the child would hang after all.
// Here the word is the lock and the note at once:
//
//   0              free
//   2 e + 1        held, by a thread of the process whose fork epoch is e
//
// The fork epoch (fork_guard.hpp) counts the forks between a process and the one that installed the guard:
// a child reads its parent's plus one. So a thread that finds the word held compares it with its own
// process's value: the same, and a thread of this process holds it, and it is worth waiting; any other, and
// the holder is in the process this one was forked from.
//
// Waiting is std::atomic's wait (a system call that sleeps until the word changes). Unlike a mutex it does
// not lend a waiter's priority to the holder; a render on several threads raises its own (key_pool.hpp).

#include <atomic>
#include <cstdint>
#include <stdexcept>
#include <string>

#include "pm/pools/fork_guard.hpp"

namespace pmcore {

/// The lock (the overview). Not recursive: a thread that takes it twice waits for itself.
class ForkLock {
 public:
  ForkLock() noexcept = default;
  ForkLock(const ForkLock&) = delete;
  ForkLock& operator=(const ForkLock&) = delete;

  /// Takes the lock, waiting while another thread of this process holds it: true. False, at once and
  /// taking nothing, if a thread held it when this process was forked (the overview).
  [[nodiscard]] bool lock() noexcept {
    const std::uint32_t mine = held_in(pm::pools::fork_epoch());
    std::uint32_t seen = kFree;
    // Acquire on success: what the last holder did to the object happened before.
    while (!word_.compare_exchange_strong(seen, mine, std::memory_order_acquire, std::memory_order_relaxed)) {
      if (seen != mine) return false;  // held in a process this one was forked from
      word_.wait(seen, std::memory_order_relaxed);
      seen = kFree;
    }
    return true;
  }
  /// Gives the lock back and wakes one waiter. Only by the thread whose lock() returned true.
  void unlock() noexcept {
    word_.store(kFree, std::memory_order_release);
    word_.notify_one();
  }

 private:
  static constexpr std::uint32_t kFree = 0;  ///< the word of a free lock
  /// The word of a lock held in the process of fork epoch `epoch`: odd, so never kFree.
  static constexpr std::uint32_t held_in(std::uint32_t epoch) noexcept { return 2U * epoch + 1U; }

  std::atomic<std::uint32_t> word_{kFree};  ///< free, or held and in which process (the overview's table)
};

/// Holds a ForkLock for a scope. The constructor throws std::runtime_error (Python's RuntimeError), holding
/// nothing, where the lock is refused: in a child of fork(), for an object that another thread was using at
/// the fork.
class ForkHold {
 public:
  /// Takes `lock`; `what` names the object in the error ("key", "case").
  ForkHold(ForkLock& lock, const char* what) : lock_(lock) {
    if (!lock.lock()) {
      throw std::runtime_error(std::string("this ") + what +
                               " was in use on another thread when the process was forked: that thread does "
                               "not exist in the child, and it left the " +
                               what + " half way through a sample; build a new one here");
    }
  }
  ~ForkHold() { lock_.unlock(); }
  ForkHold(const ForkHold&) = delete;
  ForkHold& operator=(const ForkHold&) = delete;

 private:
  ForkLock& lock_;  ///< the lock it holds
};

}  // namespace pmcore
