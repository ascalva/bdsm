#pragma once
// -- Pools / Fork guard: a fork epoch, so that a pool made before a fork knows it is dead -------------------
// OBJECT:    the fork epoch, a counter that a pthread_atfork child handler increments in every child
//            of fork(); install_fork_guard(), which registers that handler once (pthread_once);
//            fork_epoch() and forked_since(), which a pool reads to learn whether a fork has happened
//            since it was made.
// INVARIANT: once the guard is installed, a child of fork() reads fork_epoch() one more than its
//            parent read at the fork, and the parent's is unchanged; without a fork it never changes;
//            the child handler only increments a lock-free atomic, which is async-signal-safe, as
//            POSIX requires in the child of a multi-threaded process; the handler is registered at
//            most once, however often install_fork_guard() runs; fork_epoch() and forked_since() are
//            nonblocking.
// ENFORCED:  test: test_pool_platform.cpp's "fork guard: a child of fork() reads the epoch one more,
//            and its parent's is unchanged" (installed twice: still one per fork; a grandchild reads
//            two more) and "fork guard: not installed, a fork leaves the epoch as it was"; static: the
//            static_assert that the epoch's atomic is always lock-free; BDSM_NONBLOCKING on fork_epoch()
//            and forked_since(), checked where pools/header_check.cpp calls them from a nonblocking
//            function (clang 20+); convention: the plugin never installs it (nothing checks that).
// SEE:       ADR-0003 5.7 (bdsmcore: "A pthread_atfork child handler marks the pool dead"); the P6
//            plan's P6.1 (what a dead pool does) and P6.6 (bdsmcore installs the guard).
//
// What fork() does to a pool. POSIX fork() copies the whole address space but only the calling
// thread. In the child a pool's memory still describes its workers, but the workers do not exist:
// a quiesce() would wait for a worker "inside" a job that will never leave, a stop() would join
// threads that are not there, and a worker's state could be anything it was mid-way through. Python
// can fork a process that holds bdsmcore's pools (multiprocessing with the fork start method, no
// longer the default since Python 3.14 but still offered).
//
// The epoch. A pool remembers fork_epoch() when it is made. The child handler, registered once with
// pthread_atfork, increments the epoch in every child, before fork() returns there; so in a child
// every pool made before the fork reads forked_since(its epoch) true, and is dead. A dead pool runs
// every job at P = 1 on the caller, never wakes anyone, returns from quiesce() at once, and neither
// joins nor touches its threads (block_pool.hpp's BlockPool; the P6 plan's P6.1). A pool made in the
// child reads the child's epoch and lives. The parent's epoch never changes, so its pools are
// unaffected.
//
// Why the handler only increments an atomic. In the child of a multi-threaded process only
// async-signal-safe functions may run until exec (POSIX; pthread_atfork(3) on macOS: "only
// async-signal-safe functions are allowed on the child side of fork()"). A lock-free atomic
// increment takes no lock and allocates nothing; whatever else a dead pool does happens later, in
// its own calls, each of which reads the epoch with a plain load.
//
// Why once, and with pthread_once. Handlers cannot be removed (POSIX has no call for it), so one per
// pool would pile up; and pthread_once makes concurrent first installs safe. An install that fails
// (pthread_atfork's ENOMEM) stays failed: install_fork_guard() then reports it at every call.
//
// Who installs it: bdsmcore (the plan's step P6.6) and the tests, never the plugin. glibc removes a
// shared library's handlers when the library is unloaded; macOS has no way to remove one, so a
// handler a plug-in bundle registered would outlive the bundle once the host unloaded it, and the
// host's next fork would call into unmapped code. In the plugin the epoch stays 0, so its pools
// never think they are dead (a host that forks with a plug-in's pool running is not supported).
//
// What it does not cover. posix_spawn() and vfork() followed by exec need nothing: the child runs
// no pool. _Fork() runs no handler by design, so a pool in a _Fork() child is not marked dead: such
// a child must exec or use no pool.
//
// One epoch per image. The epoch, the once-control and the handler are inline variables and
// functions of this header-only target: a shared library that keeps its symbols to itself (as
// bdsmcore's extension does) has its own set, and images that share symbols share one. Either way
// the handler increments the epoch its own image's pools read.
//
// Not here: what a dead pool does (block_pool.hpp); bdsmcore's fork-aware locks (the P6 plan's P6.6).

#include <atomic>
#include <cstdint>
#include <pthread.h>

#include "bdsm/config.hpp"

namespace bdsm::pools {

// ===========================================================================================================
// The epoch and its handler
// ===========================================================================================================

namespace detail {

/// The fork epoch: 0 until a fork; each child of a fork made after the guard was installed reads its
/// parent's plus one, and the parent keeps its own. Incremented only by on_fork_child, in a child;
/// read relaxed (a child's increment happens on the thread that goes on running there, before fork()
/// returns, so that thread sees it, and every thread the child makes later is made after it).
inline std::atomic<std::uint32_t> fork_epoch_word{0};
static_assert(std::atomic<std::uint32_t>::is_always_lock_free,
              "the child handler may only make a lock-free atomic operation (async-signal-safe)");

/// The guard's state: 0 not installed, 1 installed, 2 pthread_atfork refused (ENOMEM). Stored once by
/// install_once (release), read by install_fork_guard and fork_guard_installed (acquire).
inline std::atomic<int> fork_guard_state{0};

/// The once-control that keeps the registration to one.
inline pthread_once_t fork_guard_once = PTHREAD_ONCE_INIT;

/// The child handler: the epoch's one increment, and nothing else (async-signal-safe).
inline void on_fork_child() noexcept { fork_epoch_word.fetch_add(1, std::memory_order_relaxed); }

/// pthread_once's routine: registers the child handler (no prepare or parent handler) and records
/// whether pthread_atfork accepted it.
inline void install_once() noexcept {
  const int error = pthread_atfork(nullptr, nullptr, &on_fork_child);
  fork_guard_state.store(error == 0 ? 1 : 2, std::memory_order_release);
}

}  // namespace detail

// ===========================================================================================================
// Installing the guard (off the audio thread; bdsmcore and the tests, never the plugin)
// ===========================================================================================================

/// Registers the child handler, once whatever the number of calls: ok once it is registered (now or
/// before); out_of_memory if pthread_atfork refused it (the guard then stays off, and every later
/// call says so); not_ready if pthread_once itself failed. Off the audio thread; never from the
/// plugin (the overview).
[[nodiscard]] inline Status install_fork_guard() noexcept {
  if (pthread_once(&detail::fork_guard_once, &detail::install_once) != 0) return Status::not_ready;
  return detail::fork_guard_state.load(std::memory_order_acquire) == 1 ? Status::ok : Status::out_of_memory;
}

/// Whether the child handler is registered (a report's line; the tests' check).
[[nodiscard]] inline bool fork_guard_installed() noexcept {
  return detail::fork_guard_state.load(std::memory_order_acquire) == 1;
}

// ===========================================================================================================
// Reading the epoch (nonblocking: a pool reads it in begin_block, run and quiesce)
// ===========================================================================================================

/// The fork epoch: what a pool stores when it is made. A relaxed load.
[[nodiscard]] inline std::uint32_t fork_epoch() noexcept BDSM_NONBLOCKING {
  return detail::fork_epoch_word.load(std::memory_order_relaxed);
}

/// True when this process is a child of a fork made since `epoch` was read (fork_epoch()) with the
/// guard installed: a pool made at `epoch` is then dead. A relaxed load and a compare.
[[nodiscard]] inline bool forked_since(std::uint32_t epoch) noexcept BDSM_NONBLOCKING {
  return fork_epoch() != epoch;
}

}  // namespace bdsm::pools
