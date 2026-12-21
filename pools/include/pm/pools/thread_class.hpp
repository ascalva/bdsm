#pragma once
// -- Pools / Thread classes: a worker's scheduling class, set when it is created and read back on it --------
// OBJECT:    ThreadClass and WorkerSetup (a worker's class and stack); create_thread, which creates a
//            joinable thread in its class, and join_thread; the class read back on a thread itself
//            (read_own_class, own_class_is); touch_own_stack, a worker's first act; and
//            ScopedInteractiveQos, which raises the calling thread's own QoS for a scope and restores
//            it. This is the non-real-time half: the interactive class, user-interactive QoS on macOS
//            and SCHED_OTHER on Linux, both set at creation.
// INVARIANT: a thread's class is chosen when it is created, and nothing here changes it afterwards:
//            no function changes another thread's scheduling, and none moves a thread between the
//            real-time and the QoS classes (ScopedInteractiveQos changes only its own thread's QoS,
//            only inside the QoS system, and restores it); a setup that check_setup refuses, or a
//            creation the system refuses, creates nothing and returns its Status; the real-time class
//            is refused (the plan's step P6.2 builds it); nothing here runs on the audio thread.
// ENFORCED:  test: test_pool_platform.cpp's "thread classes: an interactive worker reads back its
//            class on itself, whoever creates it", "thread classes: a worker made by a real-time
//            thread is interactive, not real time", "thread classes: setups and creations refused as
//            documented", "thread classes: a worker's stack touched at its start",
//            "ScopedInteractiveQos: raises a lower QoS for its scope and restores it; leaves an
//            interactive thread and one outside QoS alone" and "ScopedInteractiveQos: leaves a
//            real-time thread alone"; static: none of these functions is declared nonblocking, so
//            -Wfunction-effects rejects a call from a nonblocking function; convention: off the audio
//            thread, and ScopedInteractiveQos only on a thread lent for a render (pmcore's caller),
//            never on a plugin host's thread (nothing checks either).
// SEE:       ADR-0003 5.6 (the scheduling-class rule; workers of their own class for the non-real-time
//            callers), 5.7 (pmrender's workers at user-interactive QoS), 5.8 (stacks touched before the
//            first block) and 5.2's P6 note of 2026-12-20, item (f) (class failures); topology.hpp
//            (how many workers); the P6 plan's P6.2 (the real-time half: time constraints, SCHED_FIFO).
//
// A pool's workers spin-wait on one another and on the caller, so their scheduling class matters:
// a worker in a lower class than the caller is preempted while it holds a unit the caller waits for,
// and one in a higher class can starve a caller that runs the serial solve (ADR-0003 5.6, the
// scheduling-class rule). Each pool therefore creates its workers in one class, chosen with the
// caller's in mind:
//
//   class         who uses it                          macOS                         Linux
//   realtime      the plugin's real-time pool          time constraint (P6.2)        SCHED_FIFO (P6.2)
//   interactive   pmrender, pmcore, offline bounces    user-interactive QoS          SCHED_OTHER
//
// This header builds the interactive class; create_thread refuses the real-time one until P6.2.
//
// Why user-interactive QoS on macOS. QoS (quality of service) is how macOS ranks ordinary threads,
// and on Apple silicon it also steers them between core tiers: QOS_CLASS_USER_INTERACTIVE "is a
// request to run with nearly all available system CPU and I/O bandwidth even under contention"
// (sys/qos.h). A thread created without a QoS attribute gets QOS_CLASS_DEFAULT (sys/qos.h), and
// default-QoS threads touched efficiency cores in 90 of 136 runs of the host study (ADR-0003 5.7).
//
// Why at creation. The QoS is set on the thread's attributes (pthread_attr_set_qos_class_np), so the
// worker never runs a moment at another class, and the creator can choose it: libpthread refuses to
// set another thread's QoS (EPERM), so creation is the only time it can.
//
// Why SCHED_OTHER explicitly on Linux. A new thread inherits its creator's policy by default
// (PTHREAD_INHERIT_SCHED), so a pool made from a SCHED_FIFO thread would make real-time workers
// that spin. With PTHREAD_EXPLICIT_SCHED the workers are SCHED_OTHER whoever creates them, which
// needs no privilege. (Linux threads also inherit the creator's nice value and CPU affinity, which
// stay as they are.)
//
// Why a class is never changed afterwards. On macOS a thread that is given a raw priority
// (pthread_setschedparam) or a time constraint leaves the QoS system for good: "A thread so modified
// is permanently opted-out of the QOS class system" (pthread/qos.h), and on this M2 Pro under macOS
// 27 a thread given THREAD_TIME_CONSTRAINT_POLICY then read QOS_CLASS_UNSPECIFIED and was refused a
// QoS (EPERM), as was one given a raw priority (2026-12-20). So a pool that changes its workers'
// class re-creates them, and nothing in the engine ever sets a host thread's policy or priority:
// on the host's audio thread that would be permanent.
//
// The scoped QoS (ScopedInteractiveQos). pmcore renders on Python's thread, participant 0, which
// runs the serial solve while the user-interactive workers wait for it; if that thread is at default
// QoS it can land on an efficiency core. The helper raises the calling thread's own QoS to
// user-interactive for a scope (a render, not a block) and restores the class it found, on the same
// thread. It leaves alone a thread already at user-interactive, a real-time thread (time constraint
// set) and a thread outside the QoS system (QoS unspecified), so it never moves a thread between
// classes. Linux has no QoS: it does nothing there.
//
// The stack. A worker's stack is created at stack_bytes (512 KB by default, a whole number of pages:
// macOS refuses any other size) and the worker touches touch_bytes of it (256 KB) before its first
// block (touch_own_stack), so no first-touch page fault, a kernel entry, lands in a block (ADR-0003
// 5.8). touch_bytes is at most half the stack, so the touch never reaches the guard page.
//
// The order a pool is meant to use them in (what matters is that the touch comes before any block):
//
//   creator (off the audio thread)                 the new worker, on itself
//   check_setup(setup), then create_thread(...)    own_class_is(setup.cls): reported to the pool
//                                                  touch_own_stack(setup.touch_bytes)
//                                                  the pool's own start (its blocks, its report)
//   at stop: join_thread(handle)                   returns from its entry
//
// Not here: how many workers (topology.hpp); when a class fails or cannot be matched (the pools, with
// P6.2's real-time half); the pools' parking and waking (the block pool; park_wait.hpp).

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <pthread.h>
#include <sched.h>
#include <unistd.h>

#include "pm/config.hpp"

#if defined(__APPLE__)
#include <mach/mach.h>
#include <mach/thread_policy.h>
#include <pthread/qos.h>
#endif

namespace pm::pools {

// ===========================================================================================================
// The classes and a worker's setup
// ===========================================================================================================

/// A worker's scheduling class, chosen when the worker is created (the overview's table).
enum class ThreadClass : std::uint8_t {
  realtime = 0,     ///< the caller's real time: macOS time constraint, Linux SCHED_FIFO (refused until P6.2)
  interactive = 1,  ///< the non-real-time pools': macOS user-interactive QoS, Linux SCHED_OTHER
};

/// A worker's stack by default: 512 KB, macOS's default for a secondary thread, the stack the test
/// pool's workers (std::thread) run the jobs on there.
inline constexpr std::size_t kDefaultStackBytes = 512 * 1024;
/// The stack a worker touches at its start by default: 256 KB, as the tests' probe touches.
inline constexpr std::size_t kDefaultTouchBytes = 256 * 1024;
/// The smallest stack check_setup accepts: 64 KB, above every system's minimum (16 KB on macOS,
/// PTHREAD_STACK_MIN on Linux, which glibc no longer gives as a constant).
inline constexpr std::size_t kMinStackBytes = 64 * 1024;
/// The largest stack check_setup accepts: 64 MB, far above what a worker needs.
inline constexpr std::size_t kMaxStackBytes = 64 * 1024 * 1024;

/// How a pool's workers are made: their class and their stack. A plain value, given to the pool's
/// start (off the audio thread) and to create_thread.
struct WorkerSetup {
  ThreadClass cls = ThreadClass::interactive;    ///< the workers' class
  std::size_t stack_bytes = kDefaultStackBytes;  ///< kMinStackBytes .. kMaxStackBytes; rounded up to pages
  std::size_t touch_bytes = kDefaultTouchBytes;  ///< touched at the worker's start; at most stack_bytes / 2
};

/// ok if create_thread can make a worker with `setup`. Refused (invalid_argument): the real-time
/// class (P6.2 builds it), a class outside the enumeration, a stack outside kMinStackBytes ..
/// kMaxStackBytes, a touch above half the stack. Pure: a pool checks its setup before it makes a
/// thread, so a refusal makes none.
[[nodiscard]] constexpr Status check_setup(const WorkerSetup& setup) noexcept {
  if (setup.cls != ThreadClass::interactive) return Status::invalid_argument;
  if (setup.stack_bytes < kMinStackBytes || setup.stack_bytes > kMaxStackBytes)
    return Status::invalid_argument;
  if (setup.touch_bytes > setup.stack_bytes / 2) return Status::invalid_argument;
  return Status::ok;
}

// ===========================================================================================================
// Creating and joining a worker (off the audio thread)
// ===========================================================================================================

/// A worker thread as the system names it: joined once with join_thread, or, in a pool that a fork
/// left dead, forgotten (the thread does not exist in the child: fork_guard.hpp).
using ThreadHandle = pthread_t;
/// A worker's entry: called once on the new thread with the argument given to create_thread; its
/// return value is discarded.
using ThreadEntry = void* (*)(void* arg);

/// The Status for a pthread error code: 0 ok; EAGAIN or ENOMEM (no resources for another thread)
/// out_of_memory; EINVAL invalid_argument; anything else (EPERM: a class the caller may not give)
/// not_ready.
[[nodiscard]] constexpr Status status_from_pthread(int error) noexcept {
  if (error == 0) return Status::ok;
  if (error == EAGAIN || error == ENOMEM) return Status::out_of_memory;
  if (error == EINVAL) return Status::invalid_argument;
  return Status::not_ready;
}

/// A stack size rounded up to a whole number of pages (sysconf's page size, 16 KB on Apple
/// silicon), which macOS's pthread_attr_setstacksize requires.
[[nodiscard]] inline std::size_t stack_size_in_pages(std::size_t bytes) noexcept {
  const long page = sysconf(_SC_PAGESIZE);
  const std::size_t p = page > 0 ? static_cast<std::size_t>(page) : 4096;
  return (bytes + p - 1) / p * p;
}

/// Creates a joinable thread that runs entry(arg) in setup's class, with setup's stack (the
/// overview): macOS, user-interactive QoS on its attributes; Linux, SCHED_OTHER at priority 0, given
/// explicitly so that no creator's policy is inherited. On ok `out` holds the thread, which the
/// caller joins once (join_thread); otherwise `out` is left alone and no thread exists. Refused as
/// check_setup refuses, or with no entry (invalid_argument); the system's refusal as
/// status_from_pthread maps it. Off the audio thread: it makes system calls and may allocate.
[[nodiscard]] inline Status create_thread(const WorkerSetup& setup, ThreadEntry entry, void* arg,
                                          ThreadHandle& out) noexcept {
  const Status s = check_setup(setup);
  if (s != Status::ok) return s;
  if (entry == nullptr) return Status::invalid_argument;
  pthread_attr_t attr;
  int error = pthread_attr_init(&attr);
  if (error != 0) return status_from_pthread(error);
  // 1. The stack, in whole pages.
  error = pthread_attr_setstacksize(&attr, stack_size_in_pages(setup.stack_bytes));
  // 2. The class, on the attributes, so the worker starts in it (the overview: why at creation).
#if defined(__APPLE__)
  if (error == 0) error = pthread_attr_set_qos_class_np(&attr, QOS_CLASS_USER_INTERACTIVE, 0);
#elif defined(__linux__)
  if (error == 0) error = pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
  if (error == 0) error = pthread_attr_setschedpolicy(&attr, SCHED_OTHER);
  if (error == 0) {
    sched_param param{};
    param.sched_priority = 0;  // SCHED_OTHER's only priority
    error = pthread_attr_setschedparam(&attr, &param);
  }
#endif
  // 3. The thread. Its handle goes to `out` only once it exists.
  ThreadHandle made{};
  if (error == 0) error = pthread_create(&made, &attr, entry, arg);
  pthread_attr_destroy(&attr);
  if (error == 0) out = made;
  return status_from_pthread(error);
}

/// Waits until `thread` has returned from its entry, then releases it. Each handle create_thread
/// gave is joined once; never in a child of fork(), where the thread does not exist. Off the audio
/// thread: it blocks.
inline void join_thread(ThreadHandle thread) noexcept { pthread_join(thread, nullptr); }

// ===========================================================================================================
// The class read back, on the thread itself
// ===========================================================================================================

/// The calling thread's scheduling as the classes see it: what a worker reads back at its start, and
/// what tests and reports print. Plain values; 0 where a platform has no such thing.
struct OwnClass {
  bool realtime = false;  ///< a real-time policy: macOS time constraint set; Linux SCHED_FIFO or SCHED_RR
  int qos = 0;            ///< macOS: the QoS class (qos_class_t: 0x21 user-interactive, 0 unspecified)
  int qos_relative = 0;   ///< macOS: the QoS's relative priority (0 or below)
  int policy = 0;         ///< pthread_getschedparam's policy (SCHED_OTHER, SCHED_FIFO, ...)
  int priority = 0;       ///< pthread_getschedparam's priority
};

#if defined(__APPLE__)
/// macOS: whether the calling thread has a time-constraint policy (real time). thread_policy_get
/// leaves get_default false only for a thread whose policy was set; any other thread reads the
/// defaults with get_default true. pthread_mach_thread_np gives the thread's port without a new
/// reference, so nothing is to be released. A system call.
[[nodiscard]] inline bool own_time_constraint_set() noexcept {
  thread_time_constraint_policy_data_t policy{};
  mach_msg_type_number_t count = THREAD_TIME_CONSTRAINT_POLICY_COUNT;
  boolean_t get_default = FALSE;
  const kern_return_t kr =
      thread_policy_get(pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
                        reinterpret_cast<thread_policy_t>(&policy), &count, &get_default);
  return kr == KERN_SUCCESS && get_default == FALSE;
}
#endif

/// The calling thread's class, read from the system (OwnClass). System calls: off the audio thread.
[[nodiscard]] inline OwnClass read_own_class() noexcept {
  OwnClass c;
  int policy = 0;
  sched_param param{};
  if (pthread_getschedparam(pthread_self(), &policy, &param) == 0) {
    c.policy = policy;
    c.priority = param.sched_priority;
  }
#if defined(__APPLE__)
  qos_class_t qos = QOS_CLASS_UNSPECIFIED;
  int relative = 0;
  if (pthread_get_qos_class_np(pthread_self(), &qos, &relative) == 0) {
    c.qos = static_cast<int>(qos);
    c.qos_relative = relative;
  }
  c.realtime = own_time_constraint_set();
#elif defined(__linux__)
  c.realtime = c.policy == SCHED_FIFO || c.policy == SCHED_RR;
#endif
  return c;
}

/// True when the calling thread is in `cls` as create_thread makes it: interactive, macOS
/// user-interactive QoS and no time constraint, Linux SCHED_OTHER; realtime, a real-time policy of
/// any values (P6.2 adds whether they are the caller's). What a worker checks at its start and
/// reports to its pool. System calls: off the audio thread.
[[nodiscard]] inline bool own_class_is(ThreadClass cls) noexcept {
  const OwnClass c = read_own_class();
  switch (cls) {
    case ThreadClass::interactive:
#if defined(__APPLE__)
      return !c.realtime && c.qos == static_cast<int>(QOS_CLASS_USER_INTERACTIVE);
#elif defined(__linux__)
      return c.policy == SCHED_OTHER;
#else
      return !c.realtime;
#endif
    case ThreadClass::realtime:
      return c.realtime;
  }
  return false;
}

// ===========================================================================================================
// The stack, touched at a worker's start
// ===========================================================================================================

/// Touches `bytes` of the calling thread's stack below this call, a store per 4 KB (the smallest
/// page here; 16 KB pages are touched four times), so the pages are mapped before the worker's first
/// block and no first-touch page fault lands in one (ADR-0003 5.8). Out of line, so its frame and the
/// alloca'd bytes are gone when it returns. `bytes` must stay well inside the thread's stack: a
/// worker passes its setup's touch_bytes, at most half its stack (check_setup). Off the audio thread
/// (it faults the pages in).
PM_NOINLINE inline void touch_own_stack(std::size_t bytes) noexcept {
  if (bytes == 0) return;
  auto* p = static_cast<volatile unsigned char*>(__builtin_alloca(bytes));
  for (std::size_t i = 0; i < bytes; i += 4096) p[i] = 0;
  p[bytes - 1] = 0;
}

// ===========================================================================================================
// ScopedInteractiveQos: the calling thread's own QoS raised for a scope
// ===========================================================================================================

/// What a ScopedInteractiveQos did (for reports and tests).
enum class QosRaise : std::uint8_t {
  raised = 0,       ///< below user-interactive: raised for the scope, restored at its end
  already = 1,      ///< at user-interactive already: left as it is
  left_alone = 2,   ///< a real-time thread, or one outside the QoS system: never moved between classes
  refused = 3,      ///< the system refused the raise: left as it was
  unsupported = 4,  ///< not macOS (no QoS): nothing done
};

/// Raises the calling thread's own QoS to user-interactive for this object's scope and restores the
/// class it found at the end (the overview: pmcore's render on Python's thread). Made and ended on
/// the same thread; one per render, never per block. It leaves alone a thread already at
/// user-interactive, a real-time thread and a thread outside the QoS system (outcome() says which),
/// and does nothing on Linux. Not copyable: it restores once. Off the audio thread (system calls).
class ScopedInteractiveQos {
 public:
  /// Reads the thread's class and raises its QoS if it is a QoS thread below user-interactive.
  ScopedInteractiveQos() noexcept {
#if defined(__APPLE__)
    owner_ = pthread_self();
    // 1. A real-time thread stays real time: QoS is another class (the overview). On macOS 27 a time
    //    constraint also leaves the QoS unspecified, so step 2 would leave it alone too (2026-12-20);
    //    this check does not rely on that.
    if (own_time_constraint_set()) {
      outcome_ = QosRaise::left_alone;
      return;
    }
    // 2. A thread outside the QoS system (a raw priority opts out for good) reads unspecified, and a
    //    QoS cannot be set on it; nor is one guessed for a thread whose class cannot be read.
    qos_class_t found = QOS_CLASS_UNSPECIFIED;
    int relative = 0;
    if (pthread_get_qos_class_np(owner_, &found, &relative) != 0 || found == QOS_CLASS_UNSPECIFIED) {
      outcome_ = QosRaise::left_alone;
      return;
    }
    // 3. Nothing is above user-interactive.
    if (found == QOS_CLASS_USER_INTERACTIVE) {
      outcome_ = QosRaise::already;
      return;
    }
    // 4. The raise, remembered so the end of the scope restores the class and its relative priority.
    if (pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0) != 0) {
      outcome_ = QosRaise::refused;
      return;
    }
    saved_ = found;
    saved_relative_ = relative;
    outcome_ = QosRaise::raised;
#endif
  }
  /// Restores the QoS it raised, on the thread that made it (another thread's QoS cannot be set, so
  /// on any other thread it does nothing).
  ~ScopedInteractiveQos() {
#if defined(__APPLE__)
    if (outcome_ == QosRaise::raised && pthread_equal(owner_, pthread_self()) != 0) {
      pthread_set_qos_class_self_np(saved_, saved_relative_);
    }
#endif
  }
  ScopedInteractiveQos(const ScopedInteractiveQos&) = delete;
  ScopedInteractiveQos& operator=(const ScopedInteractiveQos&) = delete;

  /// What the constructor did.
  [[nodiscard]] QosRaise outcome() const noexcept { return outcome_; }

 private:
#if defined(__APPLE__)
  pthread_t owner_{};                          ///< the thread whose QoS it raised
  qos_class_t saved_ = QOS_CLASS_UNSPECIFIED;  ///< the QoS it found, restored at the end
  int saved_relative_ = 0;                     ///< that QoS's relative priority
  QosRaise outcome_ = QosRaise::left_alone;    ///< set by the constructor
#else
  QosRaise outcome_ = QosRaise::unsupported;  ///< no QoS on this platform
#endif
};

}  // namespace pm::pools
