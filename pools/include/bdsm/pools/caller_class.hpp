#pragma once
// -- Pools / Caller class: who calls a pool's blocks, and in what scheduling class --------------------------
// OBJECT:    CallerSlot, through which the thread that runs a pool's blocks (a plug-in's audio thread) says
//            who it is, once per block, and another thread (the front end's message thread) reads its
//            scheduling class; same_class, which compares two classes.
// INVARIANT: publish() makes no system call, takes no lock and never waits; read() touches nothing of a
//            thread that has ended, and gives no class (nullopt) for it, joined or not, whoever has its name
//            by then; nor when no thread has published yet.
// ENFORCED:  static: publish() is BDSM_NONBLOCKING, compiled inside a nonblocking function by
//            pools/header_check.cpp under -Werror=function-effects; test: test_worker_pool.cpp's "caller
//            class" cases (an ordinary and a real-time caller; one that has ended and was joined or not, its
//            name given to another thread, or its port's to another port; no port reference kept; the
//            published name against gettid() on Linux), under the sanitizers too.
// SEE:       thread_class.hpp (CallerClass, and how a class is read); block_pool.hpp
//            (apply_caller_class, which gives it to the workers); ADR-0003 5.6 (the scheduling-class rule)
//            and 5.2's P6 note, item (c); plugin/common/worker_pool.hpp (the monitor that reads it).
//
// Why the class is read from outside. A pool's workers must run in their caller's scheduling class, with its
// own time constraint (ADR-0003 5.6): a plug-in's audio thread belongs to the host, which sets that class and
// does not tell. Reading it is a system call, which the audio thread may not make. So the audio thread leaves
// its name in a slot as it runs each block, and the message thread asks the system about that name when it
// comes round.
//
// Why the name must outlive the thread. A host may end its audio thread at any moment (the user picks another
// device), just as the message thread is about to ask. What the audio thread leaves behind must be safe to
// ask about after it has gone, and must not pass for a newer thread's:
//
//   macOS   its pthread_t, by which the system finds it, and its number (pthread_threadid_np), which no other
//           thread gets while the system runs. The number is needed because the next thread the process makes
//           is given the pthread_t of the last one that ended.
//   Linux   its thread id, the number the kernel knows it by. The kernel gives these out in turn, so one
//           comes back only after all the others. A pthread_t would not do: glibc's pthread_getschedparam
//           reads the thread's own memory, which may be unmapped by then, and what it reads there may be old
//           (it keeps the class it set itself, not one that rtkit gave the thread since).
//
// macOS: asking about a thread that may be gone. pthread_mach_thread_np looks a pthread_t up in the process's
// list of threads by its value, never through it, and gives no port for one that is not there. But a thread
// that has ended and that nobody has joined yet is still in the list, with its port's old name, and that name
// may be any port's by then. A Mach call on a port that is not a thread's can end the process, and with it
// the host. pthread_kill with no signal is safe to ask: the kernel answers that there is no such thread. So
// still_runs() asks that first, then compares the number, and read() asks it again after it has the class.
//
// Linux: a thread id without a system call. gettid() is a system call in glibc, and a value kept from a first
// call would need storage per thread, which a library loaded at run time may have to allocate at first use.
// But the C library keeps the id in the thread's own memory, and pthread_getcpuclockid gives it out, folded
// into the number of the thread's processor-time clock: the kernel's own form for such a clock, the id's
// complement above three bits for the clock's kind. For the thread itself that is one read and a little
// arithmetic. (The form is the kernel's interface to the C library, but no manual has it: the test compares
// the result with gettid().) On musl, whose sched_getscheduler always fails, read() gives no class.
//
// Not here: what the front end does with the class (worker_pool.hpp); the workers' own (block_pool.hpp).

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <optional>

#if defined(__APPLE__)
#include <mach/mach.h>
#include <mach/thread_info.h>
#include <pthread.h>
#include <signal.h>
#elif defined(__linux__)
#include <pthread.h>
#include <sched.h>
#include <sys/types.h>
#include <time.h>
#endif

#include "bdsm/config.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/thread_class.hpp"

namespace bdsm::pools {

/// The same class, with the same values: nothing to give the workers anew. Pure.
[[nodiscard]] constexpr bool same_class(const CallerClass& a, const CallerClass& b) noexcept {
  return a.cls == b.cls && a.constraint == b.constraint && a.policy == b.policy && a.priority == b.priority;
}

#if defined(__linux__)
BDSM_POOLS_ESCAPE_BEGIN
/// The calling thread's id, as gettid() gives it, without a system call (the overview); 0 if it cannot be
/// had. Marked because pthread_getcpuclockid carries no annotation that says it does not block (escape.hpp,
/// the marks' second use).
[[nodiscard]] inline pid_t own_thread_id() noexcept BDSM_NONBLOCKING {
  clockid_t clock = 0;
  if (pthread_getcpuclockid(pthread_self(), &clock) != 0) return 0;
  return static_cast<pid_t>(~(clock >> 3));
}
BDSM_POOLS_ESCAPE_END
#endif

/// The caller of a pool's blocks, as it names itself (the overview). One per front end, written by one
/// thread at a time and read by any. Atomics only: no lifetime of its own to mind.
class CallerSlot {
 public:
  /// On the thread that runs the blocks, at each block's start. A reader that meets the parts of two threads
  /// (macOS) finds that they do not match, and has no class until it reads again.
  void publish() noexcept BDSM_NONBLOCKING {
#if defined(__APPLE__)
    number_.store(own_number(), std::memory_order_relaxed);
#endif
    name_.store(own_name(), std::memory_order_relaxed);
  }

  /// No thread has published since the last forget().
  [[nodiscard]] bool empty() const noexcept { return name_.load(std::memory_order_relaxed) == Name{}; }
  /// Forgets the name, with no block running: the next block's caller may be another thread.
  void forget() noexcept { name_.store(Name{}, std::memory_order_relaxed); }

  /// The class of the thread that ran the last block, asked of the system now; nullopt if none has run or it
  /// has ended. Off the audio thread: system calls.
  [[nodiscard]] std::optional<CallerClass> read() const noexcept {
    const Name name = name_.load(std::memory_order_relaxed);
    if (name == Name{}) return std::nullopt;
#if defined(__APPLE__)
    const std::uint64_t number = number_.load(std::memory_order_relaxed);
    if (!still_runs(name, number)) return std::nullopt;
    const CallerClass c = read_thread_class(name);
    if (!still_runs(name, number)) return std::nullopt;  // it ended meanwhile: the class may be another's
    return c;
#elif defined(__linux__)
    const int policy = sched_getscheduler(name);
    sched_param param{};
    if (policy < 0 || sched_getparam(name, &param) != 0) return std::nullopt;  // ESRCH: it has ended
    CallerClass c;
    c.policy = plain_policy(policy);
    c.priority = param.sched_priority;
    if (c.policy == SCHED_FIFO || c.policy == SCHED_RR) c.cls = ThreadClass::realtime;
    return c;
#else
    return std::nullopt;
#endif
  }

 private:
#if defined(__APPLE__)
  using Name = pthread_t;  ///< what names a thread here (the overview's table); null: none
#elif defined(__linux__)
  using Name = pid_t;  ///< its thread id; 0: none
#else
  using Name = int;  ///< none anywhere else
#endif
  static_assert(std::atomic<Name>::is_always_lock_free);

#if defined(__APPLE__)
  /// The thread `name` runs, and is the one with this `number` (the overview: asking about a thread that may
  /// be gone). System calls.
  [[nodiscard]] static bool still_runs(Name name, std::uint64_t number) noexcept {
    const thread_act_t port = pthread_mach_thread_np(name);
    if (port == MACH_PORT_NULL || pthread_kill(name, 0) == ESRCH) return false;
    thread_identifier_info_data_t who{};
    mach_msg_type_number_t count = THREAD_IDENTIFIER_INFO_COUNT;
    return thread_info(port, THREAD_IDENTIFIER_INFO, reinterpret_cast<thread_info_t>(&who), &count) ==
               KERN_SUCCESS &&
           who.thread_id == number;
  }
#endif

  BDSM_POOLS_ESCAPE_BEGIN
  /// The calling thread's name. Marked because pthread_self, a register read, carries no annotation that says
  /// it does not block (escape.hpp, the marks' second use).
  [[nodiscard]] static Name own_name() noexcept BDSM_NONBLOCKING {
#if defined(__APPLE__)
    return pthread_self();
#elif defined(__linux__)
    return own_thread_id();
#else
    return Name{};
#endif
  }
#if defined(__APPLE__)
  /// The calling thread's number, which the C library keeps in the thread's own memory: no system call, no
  /// lock. Marked as own_name() is.
  [[nodiscard]] static std::uint64_t own_number() noexcept BDSM_NONBLOCKING {
    std::uint64_t number = 0;
    (void)pthread_threadid_np(nullptr, &number);
    return number;
  }
#endif
  BDSM_POOLS_ESCAPE_END

  std::atomic<Name> name_{};  ///< the thread that ran the last block
#if defined(__APPLE__)
  std::atomic<std::uint64_t> number_{0};  ///< and its number (the overview)
#endif
};

}  // namespace bdsm::pools
