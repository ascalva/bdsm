#pragma once
// -- bdsmcore / ForkLock: a lock whose holder a forked child can tell is gone -------------------------------
// OBJECT:    ForkLock, the lock that every call which reads or steps a Python-facing engine object (a key,
// the
//            case) takes; ForkGate, which keeps every ForkLock from changing hands while fork() copies the
//            process; ForkHold, the lock's scope guard, which raises where the lock can never be had.
// INVARIANT: at most one thread of a process holds the lock; the lock of an object that was in use when
//            the process was forked is refused in the child, at once and for good, and never waited for;
//            one that was free then guards a whole object in the child, and works there as in the parent. A
//            thread that waits blocks only itself (its caller has released the GIL).
// ENFORCED:  structural: one atomic word says both that the lock is held and in which process, so a fork
//            finds it free or held, never in between, and the gate keeps it so for as long as the copy
//            takes; test: tests/cpp/test_fork_lock.cpp (the lock among threads; what a child finds, the lock
//            and what it guards copied far apart) and, on the keys and the case, test_bdsmcore_bindings.py's
//            "two_threads", "strike_during" and "getters_during" (one caller at a time, a deadlock caught by
//            a watchdog), "fork_during" (a child refuses the objects in use at the fork and uses the others),
//            "fork_idle", and "fork_often" (forks at the ends of renders); convention: the fork guard and the
//            gate are installed before the first ForkLock is taken (bdsmcore installs both as the module is
//            imported, and the import fails if it cannot).
// SEE:       ADR-0003 5.7 (pools and forks); pools/include/bdsm/pools/fork_guard.hpp (the fork epoch);
//            key_pool.hpp (the pool a key renders on, dead in a child too).
//
// Why the objects need a lock. bdsmcore's calls release Python's global lock (the GIL) while they compute,
// so that other Python threads run meanwhile; the GIL then no longer keeps two threads out of one object.
// Each object has a lock of its own instead, so that separate objects still render in parallel. It is
// taken after the GIL is released and given back before the GIL is taken again, so no thread waits for
// one while it holds the other.
//
// What a fork does to it. fork() copies the whole memory but only the calling thread. If another thread
// was rendering a key at that moment, the child's copy of the key's lock says "held", by a thread that
// does not exist there, and nobody will ever release it: a child that waited would hang for good. The
// key itself is a copy taken in the middle of a sample, half stepped. So in the child such a key is
// refused: every call that would read or step it raises RuntimeError, and the program builds a new one. A
// key that no thread was using is whole, its lock free, and the child may use it.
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
// Why a gate. The copy is not of one moment: on macOS fork() goes through the memory while the other threads
// run on. A thread that ends its render meanwhile can leave the child the key as it was before the render's
// last samples and the lock as it is after them, free: the child then goes on from a key that is part old,
// part new (in up to 2% of the forks that landed there, one check found). So no lock changes hands during a
// copy. fork() calls the gate's handlers before and after it:
//
//   the forking thread, before    shuts the gate, then waits until nobody is in it
//   a thread that takes a lock    enters the gate, changes the word, leaves; it waits while the gate is shut
//   or gives one back
//   the forking thread, after     opens the gate, in the parent for the threads that wait, in the child for
//                                 the only thread there is
//
// A word that is free when the gate shuts then stays free until the copy is done, and nothing under its lock
// moves; one that is held stays held, whatever its holder does to the object. Being in the gate takes a few
// instructions and waits for nothing, so the forking thread, which holds the GIL, waits for no thread that
// needs it.
//
// Waiting is std::atomic's wait (a system call that sleeps until the word changes). Unlike a mutex it does
// not lend a waiter's priority to the holder; a render on several threads raises its own (key_pool.hpp).

#include <atomic>
#include <cstdint>
#include <pthread.h>
#include <stdexcept>
#include <string>
#include <thread>

#include "bdsm/pools/fork_guard.hpp"

namespace bdsmcore {

/// The gate (the overview): one per process, shut while a fork copies it.
class ForkGate {
 public:
  /// Has fork() call the gate from now on, once whatever the number of calls: false where the system refuses
  /// its handlers.
  [[nodiscard]] static bool install() noexcept {
    static const bool installed = pthread_atfork(&shut, &open, &reset) == 0;
    return installed;
  }

  /// A thread in the gate, for a scope that changes one lock's word and does nothing else. The constructor
  /// waits while a fork is under way.
  class Pass {
   public:
    Pass() noexcept {
      for (;;) {
        // In first, then the look at the forks; the forking thread does its two the other way round. Both are
        // sequentially consistent, so one of the two sees the other.
        inside_.fetch_add(1);
        const int forks = forks_.load();
        if (forks == 0) return;
        inside_.fetch_sub(1);
        forks_.wait(forks);
      }
    }
    ~Pass() { inside_.fetch_sub(1); }
    Pass(const Pass&) = delete;
    Pass& operator=(const Pass&) = delete;
  };

 private:
  // fork()'s handlers. They count the forks, since two threads may fork at once.
  static void shut() noexcept {
    forks_.fetch_add(1);
    while (inside_.load() != 0) std::this_thread::yield();
  }
  static void open() noexcept {
    forks_.fetch_sub(1);
    forks_.notify_all();
  }
  /// In the child, where the copy may have caught a thread on its way in or out: neither exists there.
  static void reset() noexcept {
    inside_.store(0);
    forks_.store(0);
  }

  static inline std::atomic<int> inside_{0};  ///< the threads in the gate
  static inline std::atomic<int> forks_{0};   ///< the forks under way: shut while there is one
};

/// The lock (the overview). Not recursive: a thread that takes it twice waits for itself.
class ForkLock {
 public:
  ForkLock() noexcept = default;
  ForkLock(const ForkLock&) = delete;
  ForkLock& operator=(const ForkLock&) = delete;

  /// Takes the lock, waiting while another thread of this process holds it: true. False, at once and
  /// taking nothing, if a thread held it when this process was forked (the overview).
  [[nodiscard]] bool lock() noexcept {
    const std::uint32_t mine = held_in(bdsm::pools::fork_epoch());
    for (;;) {
      std::uint32_t seen = kFree;
      {
        const ForkGate::Pass pass;
        // Acquire on success: what the last holder did to the object happened before.
        if (word_.compare_exchange_strong(seen, mine, std::memory_order_acquire, std::memory_order_relaxed))
          return true;
      }
      if (seen != mine) return false;  // held in a process this one was forked from
      word_.wait(seen, std::memory_order_relaxed);
    }
  }
  /// Gives the lock back and wakes one waiter. Only by the thread whose lock() returned true.
  void unlock() noexcept {
    {
      const ForkGate::Pass pass;
      word_.store(kFree, std::memory_order_release);
    }
    // Free first, then the wake: a waiter woken before would find the lock held and sleep again. Leaving the
    // gate, a read-modify-write, keeps the store before notify_one's look for a waiter on every machine.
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

}  // namespace bdsmcore
