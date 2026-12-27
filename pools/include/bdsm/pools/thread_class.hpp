#pragma once
// -- Pools / Thread classes: a worker's scheduling class, set at its start and read back on it --------------
// OBJECT:    ThreadClass and WorkerSetup (a worker's class, its pending period and its stack);
//            create_thread, which creates a joinable thread in its class, and join_thread; the class read
//            back on a thread itself (read_own_class, own_class_is); touch_own_stack, a worker's first act;
//            ScopedInteractiveQos, which raises the calling thread's own QoS for a scope and restores it;
//            and the real-time half: TimeConstraint (macOS's THREAD_TIME_CONSTRAINT_POLICY values, in Mach
//            ticks) with its clamp (clamp_time_constraint) and the pending declaration a worker starts with
//            (pending_time_constraint); a thread's time constraint declared on itself, set and read through
//            its port; Linux's SCHED_FIFO set through a thread's handle; CallerClass, the class of the
//            host's thread that the real-time pool's workers copy (read_thread_class); and leave_realtime,
//            with which a real-time worker gives its class up.
// INVARIANT: a thread's class is chosen when it is created or as it starts, and nothing here moves a
//            thread between the QoS and the real-time classes after it has run (ScopedInteractiveQos
//            changes only its own thread's QoS, only inside the QoS system, and restores it; the real-time
//            calls move a real-time worker's values within the real-time class), but for one way out and
//            back: a real-time worker whose block is far too late gives its class up (leave_realtime) and
//            gets it again from the calls that gave it first; no function changes the scheduling of a
//            thread that is not a pool's worker; every time constraint passed to the
//            kernel is clamped (clamp_time_constraint: 50 us <= computation <= min(constraint, 50 ms),
//            constraint >= 50 us), so a period from 0 to beyond 8,192 samples declares a value the kernel
//            takes; a setup that check_setup refuses, or a creation the system refuses, creates nothing and
//            returns its Status; nothing here runs on the audio thread.
// ENFORCED:  test: test_pool_platform.cpp's "thread classes: ..." cases and "ScopedInteractiveQos: ..."
//            cases (the interactive half); test_realtime_pool.cpp's "thread classes: the clamp ..." (pure,
//            on every platform: the bounds at 0-8,192 samples and 44.1-96 kHz, its four regimes),
//            "thread classes: time constraints for 0 to 8,192 samples at 44.1, 48 and 96 kHz, declared and
//            read back" (macOS), "thread classes: a thread's time constraint copied to the workers through
//            their ports" (macOS), "thread classes, Linux: the reset-on-fork flag beside a policy does not
//            hide the class", "realtime pool, Linux: SCHED_FIFO refused without privilege
//            (class_unmatched), matched with it" (both with SCHED_FIFO in CI's step that raises the limit),
//            "thread classes: a real-time thread that leaves its class, and gets it again",
//            and the mutants W10 and W10b (scripts/mutants: the clamp without its 50 ms cap, and without its
//            50 us floor); static: none of the functions that make system calls is declared nonblocking, so
//            -Wfunction-effects rejects a call from a nonblocking function; convention: off the audio
//            thread, and ScopedInteractiveQos only on a thread lent for a render (bdsmcore's caller), never
//            on a plugin host's thread (nothing checks either).
// SEE:       ADR-0003 5.6 (the scheduling-class rule; time constraints on macOS, SCHED_FIFO on Linux), 5.7
//            (bdsmrender's workers at user-interactive QoS), 5.8 (stacks touched before the first block) and
//            5.2's P6 note of 2026-12-20, items (c) (the caller's values, clamped) and (f) (class
//            failures); topology.hpp (how many workers); block_pool.hpp (a pool's start and
//            apply_caller_class, which use all of this).
//
// A pool's workers spin-wait on one another and on the caller, so their scheduling class matters:
// a worker in a lower class than the caller is preempted while it holds a unit the caller waits for,
// and one in a higher class can starve a caller that runs the serial solve (ADR-0003 5.6, the
// scheduling-class rule). Each pool therefore creates its workers in one class, chosen with the
// caller's in mind:
//
//   class         who uses it                          macOS                         Linux
//   realtime      the plugin's real-time pool          time constraint               SCHED_FIFO
//   interactive   bdsmrender, bdsmcore, offline bounces    user-interactive QoS          SCHED_OTHER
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
// Why a class is not changed afterwards. On macOS a thread that is given a raw priority
// (pthread_setschedparam) or a time constraint leaves the QoS system for good: "A thread so modified
// is permanently opted-out of the QOS class system" (pthread/qos.h), and on this M2 Pro under macOS
// 27 a thread given THREAD_TIME_CONSTRAINT_POLICY then read QOS_CLASS_UNSPECIFIED and was refused a
// QoS (EPERM), as was one given a raw priority (2026-12-20). So a pool that changes its workers'
// class re-creates them, and nothing in the engine ever sets a host thread's policy or priority:
// on the host's audio thread that would be permanent. A real-time worker's values may change (the
// caller's, below): it stays in the real-time class.
//
// The one way out: a worker whose block is far too late (leave_realtime). Real-time threads that spin can
// keep every core that is running to themselves. On 26 December 2026 eight of them did that to a Mac: one
// had lost its class and got no core any more, the other seven waited for it on the four slow cores at
// priority 97, and the kernel's own threads that would have started the eight fast cores stand at 95. They
// never ran, and after 91 s the kernel stopped the machine. So a real-time worker that finds its block a
// tenth of a second late goes back to the ordinary class by itself (timed_spin.hpp says when, block_pool.hpp
// what the pool does then). It can: thread_policy_set with the standard policy on macOS, SCHED_OTHER on
// Linux, neither of which asks for a privilege. On macOS it is an ordinary thread outside the QoS system
// from then on, which is where the time constraint had put it. Its class comes back through the same calls
// that gave it the caller's.
//
// The real-time class, and why it starts pending. A real-time worker must run at its caller's
// deadline: a worker with a later deadline than the host's thread loses to every other real-time
// thread under load, and the caller waits for the units it holds. The caller's class is known only
// once a block has run on it (the front end's monitor reads it, P6.5), so a worker starts with its
// class pending: a class that lets it start (and, on macOS, join a workgroup interval, P6.3), never
// yet the caller's; the pool admits no worker to a block until apply_caller_class has given the
// workers the caller's own class (block_pool.hpp). Per platform:
//
//   step              macOS                                         Linux
//   at the start      the worker declares its own time constraint,  created SCHED_FIFO at priority 1
//                     pending_time_constraint(max_block's period)   (EPERM without privilege: the
//                                                                   class cannot be matched at all)
//   the caller's      every worker given the caller's period,       every worker given the caller's
//   (off the audio    computation and constraint, clamped, set      policy and priority through its
//   thread)           through its port from the calling thread      handle (pthread_setschedparam)
//
// Why the caller's values and not max_block's (ADR-0003 5.2's P6 note, item (c)). JUCE's AU wrapper
// prepares with the host's maximum slice (the AU SDK's default is 1,156 frames, and hosts often set it
// above their I/O buffer), so a declaration from max_block can give the workers deadlines many times
// later than the host thread's. The computation is the caller's too: workers spin as long as the
// caller is in the block, and a share of one half would let a heavy block use up a worker's
// computation at half the period, after which it "may be preempted" (thread_policy.h).
//
// The clamp (item (c)), in Mach ticks:
//
//   constraint  = max(period, 50 us)
//   computation = min(max(x, constraint / 2, 50 us), min(constraint, 50 ms))     x: the requested
//
// XNU rejects a computation below 50 us or above 50 ms, or above the constraint, before it raises it
// to constraint / 2 (capped at 50 ms). The 50 us terms keep periods below 100 us valid (max_block of 4
// or less at 48 kHz, and 0, which the engine's processor passes through); the outer min keeps periods
// above 100 ms valid (8,192 samples at 44.1-48 kHz), where a lower bound would exceed the upper one,
// std::clamp's undefined case. Without the 50 ms ceiling the kernel rejects every worker above about
// 2,400 samples at 48 kHz, silently (PL1 in the P6 plan). The pending declaration asks for x = the
// period, a busy share of one, as a spinning worker's is. The constraint is the period: the caller's
// own constraint is not read (the item's formula; a caller with period 0, aperiodic, would so give its
// workers a 50 us constraint, which no audio thread seen has).
//
// Why another thread's values are set through its port. thread_policy_set takes any thread of the
// task, so the front end's message thread sets every worker's values and no worker makes the call in a
// block (ADR-0003 5.8's per-thread list). On Linux pthread_setschedparam takes any thread's handle.
//
// The scoped QoS (ScopedInteractiveQos). bdsmcore renders on Python's thread, participant 0, which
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
//   check_setup(setup), then create_thread(...)    its class: own_class_is, or for the real-time
//                                                  class on macOS declare_own_time_constraint
//                                                  touch_own_stack(setup.touch_bytes)
//                                                  the pool's own start (its blocks, its report)
//   the caller's class: declare_time_constraint    (nothing: set from outside)
//   or set_fifo, per worker, off the audio thread
//                                                  a block far too late: leave_realtime
//   the class again: as above
//   at stop: join_thread(handle)                   returns from its entry
//
// Not here: how many workers (topology.hpp); when a class failure leaves a worker out, or the pool at
// one participant (block_pool.hpp's start and apply_caller_class); the pools' parking and waking
// (block_pool.hpp; park_wait.hpp).

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <pthread.h>
#include <sched.h>
#include <unistd.h>

#include "bdsm/config.hpp"

#if defined(__APPLE__)
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_info.h>
#include <mach/thread_policy.h>
#include <pthread/qos.h>
#endif

namespace bdsm::pools {

// ===========================================================================================================
// The classes and a worker's setup
// ===========================================================================================================

/// A worker's scheduling class, chosen when the worker is created (the overview's table).
enum class ThreadClass : std::uint8_t {
  realtime = 0,     ///< the caller's real time: macOS time constraint, Linux SCHED_FIFO (pending at first)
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
/// The longest pending period check_setup accepts: 10 s, far above 8,192 samples at 8 kHz (1 s).
inline constexpr double kMaxPeriodS = 10.0;
/// Linux: the SCHED_FIFO priority a real-time worker is created at, pending (the overview's table).
inline constexpr int kPendingFifoPriority = 1;

/// How a pool's workers are made: their class, their pending period and their stack. A plain value,
/// given to the pool's start (off the audio thread) and to create_thread.
struct WorkerSetup {
  ThreadClass cls = ThreadClass::interactive;    ///< the workers' class
  std::size_t stack_bytes = kDefaultStackBytes;  ///< kMinStackBytes .. kMaxStackBytes; rounded up to pages
  std::size_t touch_bytes = kDefaultTouchBytes;  ///< touched at the worker's start; at most stack_bytes / 2
  /// The real-time class on macOS: the period a worker declares at its start while its class is pending
  /// (pending_time_constraint), max_block / the sample rate, in seconds; 0 .. kMaxPeriodS (0: the
  /// clamp's floor, 50 us). Unused by the interactive class and on Linux.
  double period_s = 0.0;
};

/// ok if create_thread can make a worker with `setup`. Refused (invalid_argument): a class outside the
/// enumeration, a stack outside kMinStackBytes .. kMaxStackBytes, a touch above half the stack, a
/// period outside 0 .. kMaxPeriodS (NaN too). Pure: a pool checks its setup before it makes a thread,
/// so a refusal makes none.
[[nodiscard]] constexpr Status check_setup(const WorkerSetup& setup) noexcept {
  if (setup.cls != ThreadClass::interactive && setup.cls != ThreadClass::realtime)
    return Status::invalid_argument;
  if (setup.stack_bytes < kMinStackBytes || setup.stack_bytes > kMaxStackBytes)
    return Status::invalid_argument;
  if (setup.touch_bytes > setup.stack_bytes / 2) return Status::invalid_argument;
  // Written so that NaN fails it ("<=" is false for NaN).
  if (!(setup.period_s >= 0.0 && setup.period_s <= kMaxPeriodS)) return Status::invalid_argument;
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
/// overview): the interactive class on macOS with user-interactive QoS on its attributes, on Linux
/// SCHED_OTHER at priority 0, given explicitly so that no creator's policy is inherited; the real-time
/// class on macOS with user-interactive QoS too (the worker declares its time constraint on itself as it
/// starts: a pool's job, block_pool.hpp), on Linux SCHED_FIFO at kPendingFifoPriority, explicitly (EPERM
/// without privilege: the class cannot be matched). On ok `out` holds the thread, which the caller joins
/// once (join_thread); otherwise `out` is left alone and no thread exists. Refused as check_setup
/// refuses, or with no entry (invalid_argument); the system's refusal as status_from_pthread maps it,
/// with its error number in `system_error` if given (0 on ok). Off the audio thread: it makes system
/// calls and may allocate.
[[nodiscard]] inline Status create_thread(const WorkerSetup& setup, ThreadEntry entry, void* arg,
                                          ThreadHandle& out, int* system_error = nullptr) noexcept {
  if (system_error != nullptr) *system_error = 0;
  const Status s = check_setup(setup);
  if (s != Status::ok) return s;
  if (entry == nullptr) return Status::invalid_argument;
  pthread_attr_t attr;
  int error = pthread_attr_init(&attr);
  if (error != 0) {
    if (system_error != nullptr) *system_error = error;
    return status_from_pthread(error);
  }
  // 1. The stack, in whole pages.
  error = pthread_attr_setstacksize(&attr, stack_size_in_pages(setup.stack_bytes));
  // 2. The class, on the attributes, so the worker starts in it (the overview: why at creation).
#if defined(__APPLE__)
  if (error == 0) error = pthread_attr_set_qos_class_np(&attr, QOS_CLASS_USER_INTERACTIVE, 0);
#elif defined(__linux__)
  const bool fifo = setup.cls == ThreadClass::realtime;
  if (error == 0) error = pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
  if (error == 0) error = pthread_attr_setschedpolicy(&attr, fifo ? SCHED_FIFO : SCHED_OTHER);
  if (error == 0) {
    sched_param param{};
    param.sched_priority = fifo ? kPendingFifoPriority : 0;  // 0: SCHED_OTHER's only priority
    error = pthread_attr_setschedparam(&attr, &param);
  }
#endif
  // 3. The thread. Its handle goes to `out` only once it exists.
  ThreadHandle made{};
  if (error == 0) error = pthread_create(&made, &attr, entry, arg);
  pthread_attr_destroy(&attr);
  if (error == 0) out = made;
  if (system_error != nullptr) *system_error = error;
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
  int policy = 0;         ///< pthread_getschedparam's policy (SCHED_OTHER, SCHED_FIFO, ...: plain_policy)
  int priority = 0;       ///< pthread_getschedparam's priority
};

/// `policy` as pthread_getschedparam gives it, without Linux's SCHED_RESET_ON_FORK. The kernel returns that
/// flag in the policy's own value, for a thread whose children are not to inherit its real-time class, so a
/// SCHED_FIFO thread that carries it would compare unequal to SCHED_FIFO and read as an ordinary one. Hosts'
/// audio threads do carry it: rtkit, which hands real time to desktop programs, asks for the flag first.
/// Elsewhere there is no such flag.
[[nodiscard]] constexpr int plain_policy(int policy) noexcept {
#if defined(__linux__)
  return policy & ~SCHED_RESET_ON_FORK;
#else
  return policy;
#endif
}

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
    c.policy = plain_policy(policy);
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
/// any values (whether they are the ones asked for is the pool's check: read_time_constraint,
/// read_thread_class). System calls: off the audio thread.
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
// The real-time class: time constraints (macOS) and SCHED_FIFO (Linux)
// ===========================================================================================================

/// A time constraint, macOS's THREAD_TIME_CONSTRAINT_POLICY values, in Mach absolute-time ticks (the
/// overview): the period between the starts of the thread's work, the computation it needs in a period,
/// and the constraint, the time from a period's start by which its work must be done. A plain value,
/// defined on every platform so that the clamp is tested everywhere; only macOS's kernel takes it.
struct TimeConstraint {
  std::uint32_t period = 0;       ///< ticks between the starts of the thread's work; 0: aperiodic
  std::uint32_t computation = 0;  ///< ticks of work it needs per period
  std::uint32_t constraint = 0;   ///< ticks from a period's start by which the work must be done
  /// Field by field.
  friend constexpr bool operator==(const TimeConstraint&, const TimeConstraint&) = default;
};

/// The kernel's bounds on a computation, in ticks: 50 us and 50 ms (XNU's minimum and maximum
/// real-time quanta), the clamp's two constants.
struct TimeConstraintLimits {
  std::uint32_t min_computation = 0;  ///< 50 us in ticks
  std::uint32_t max_computation = 0;  ///< 50 ms in ticks
};

/// The shortest computation the kernel takes: 50 us.
inline constexpr double kMinComputationS = 50e-6;
/// The longest computation the kernel takes: 50 ms.
inline constexpr double kMaxComputationS = 50e-3;

/// The clamp of the overview, with `limits` as the kernel's bounds: constraint = max(period, 50 us);
/// computation = min(max(x, constraint / 2, 50 us), min(constraint, 50 ms)), x the requested
/// computation; the period kept. The requested constraint is not read (the overview says why). Every
/// result has 50 us <= computation <= min(constraint, 50 ms) and computation >= constraint / 2 or 50 ms,
/// which the kernel takes as it is. Pure.
[[nodiscard]] constexpr TimeConstraint clamp_time_constraint(const TimeConstraint& requested,
                                                             const TimeConstraintLimits& limits) noexcept {
  TimeConstraint c;
  c.period = requested.period;
  c.constraint = std::max(requested.period, limits.min_computation);
  // The outer min keeps a constraint above 100 ms valid: there the lower bound (constraint / 2) exceeds
  // the upper (50 ms), and 50 ms is the kernel's largest computation.
  const std::uint32_t upper = std::min(c.constraint, limits.max_computation);
  const std::uint32_t lower = std::max({requested.computation, c.constraint / 2, limits.min_computation});
  c.computation = std::min(lower, upper);
  return c;
}

/// Mach absolute time's ratio to nanoseconds: ns = ticks * numer / denom (125/3 on Apple silicon, 24 MHz
/// ticks). 1/1 (nanoseconds) where there is no Mach time.
struct MachTimebase {
  std::uint32_t numer = 1;  ///< mach_timebase_info's numerator
  std::uint32_t denom = 1;  ///< its denominator
};

/// This machine's timebase (macOS: mach_timebase_info, which reads the commpage; elsewhere 1/1).
[[nodiscard]] inline MachTimebase mach_timebase() noexcept {
  MachTimebase tb;
#if defined(__APPLE__)
  mach_timebase_info_data_t info{};
  if (mach_timebase_info(&info) == KERN_SUCCESS && info.numer != 0 && info.denom != 0) {
    tb.numer = info.numer;
    tb.denom = info.denom;
  }
#endif
  return tb;
}

/// `seconds` in Mach ticks of `tb`, rounded to the nearest, clamped into 0 .. 2^32 - 1 (NaN: 0). Pure.
[[nodiscard]] constexpr std::uint32_t mach_ticks(double seconds, const MachTimebase& tb) noexcept {
  const double ticks = seconds * 1e9 * static_cast<double>(tb.denom) / static_cast<double>(tb.numer);
  if (!(ticks > 0.0)) return 0;
  if (ticks >= 4294967295.0) return 4294967295U;
  return static_cast<std::uint32_t>(ticks + 0.5);
}

/// The kernel's bounds in this machine's ticks.
[[nodiscard]] inline TimeConstraintLimits time_constraint_limits() noexcept {
  const MachTimebase tb = mach_timebase();
  return {mach_ticks(kMinComputationS, tb), mach_ticks(kMaxComputationS, tb)};
}

/// `requested` clamped with this machine's bounds (clamp_time_constraint).
[[nodiscard]] inline TimeConstraint clamp_time_constraint(const TimeConstraint& requested) noexcept {
  return clamp_time_constraint(requested, time_constraint_limits());
}

/// The time constraint a real-time worker declares as it starts, while its class is pending (the
/// overview): `period_s` (max_block / the sample rate) as its period and as the computation it asks for
/// (a busy share of one, as a spinning worker's is), clamped. A period of 0 or NaN gives the clamp's
/// floor.
[[nodiscard]] inline TimeConstraint pending_time_constraint(double period_s) noexcept {
  const std::uint32_t period = mach_ticks(period_s, mach_timebase());
  return clamp_time_constraint(TimeConstraint{period, period, 0});
}

#if defined(__APPLE__)
namespace thread_class_detail {
/// thread_policy_set of `tc` on `port` as a preemptible time constraint: the kernel's result.
[[nodiscard]] inline kern_return_t set_time_constraint(thread_act_t port, const TimeConstraint& tc) noexcept {
  thread_time_constraint_policy_data_t p{};
  p.period = tc.period;
  p.computation = tc.computation;
  p.constraint = tc.constraint;
  p.preemptible = TRUE;
  return thread_policy_set(port, THREAD_TIME_CONSTRAINT_POLICY, reinterpret_cast<thread_policy_t>(&p),
                           THREAD_TIME_CONSTRAINT_POLICY_COUNT);
}
/// thread_policy_get of `port`'s time constraint: true, and `out` set, if it has one (the kernel's
/// get_default false: the policy was set; a thread without one reads the defaults with it true).
[[nodiscard]] inline bool get_time_constraint(thread_act_t port, TimeConstraint& out) noexcept {
  thread_time_constraint_policy_data_t p{};
  mach_msg_type_number_t count = THREAD_TIME_CONSTRAINT_POLICY_COUNT;
  boolean_t get_default = FALSE;
  const kern_return_t kr = thread_policy_get(port, THREAD_TIME_CONSTRAINT_POLICY,
                                             reinterpret_cast<thread_policy_t>(&p), &count, &get_default);
  if (kr != KERN_SUCCESS || get_default != FALSE) return false;
  out = TimeConstraint{p.period, p.computation, p.constraint};
  return true;
}
/// Sets `tc` on `port` and reads it back: ok if the kernel took it and returns it as given;
/// invalid_argument if it refused the values (KERN_INVALID_ARGUMENT); not_ready otherwise.
[[nodiscard]] inline Status declare(thread_act_t port, const TimeConstraint& tc) noexcept {
  const kern_return_t kr = set_time_constraint(port, tc);
  if (kr == KERN_INVALID_ARGUMENT) return Status::invalid_argument;
  if (kr != KERN_SUCCESS) return Status::not_ready;
  TimeConstraint back;
  if (!get_time_constraint(port, back) || !(back == tc)) return Status::not_ready;
  return Status::ok;
}
}  // namespace thread_class_detail
#endif

/// macOS: declares `tc` as the calling thread's time constraint (preemptible) and reads it back: ok if
/// the kernel took it as given; invalid_argument if it refused the values; not_ready otherwise, and
/// on every other platform. Pass a clamped value (clamp_time_constraint), which the kernel takes as it
/// is. A real-time worker's own call as it starts (pending_time_constraint). A system call: off the
/// audio thread.
[[nodiscard]] inline Status declare_own_time_constraint([[maybe_unused]] const TimeConstraint& tc) noexcept {
#if defined(__APPLE__)
  return thread_class_detail::declare(pthread_mach_thread_np(pthread_self()), tc);
#else
  return Status::not_ready;
#endif
}

/// macOS: declares `tc` on thread `t` (a pool's worker) through its port, from the calling thread
/// (thread_policy_set takes any thread of the task: the overview), and reads it back; the results of
/// declare_own_time_constraint. pthread_mach_thread_np gives the port without a new reference, so
/// nothing is to be released; `t` must be a running thread. Elsewhere not_ready. Off the audio thread.
[[nodiscard]] inline Status declare_time_constraint([[maybe_unused]] ThreadHandle t,
                                                    [[maybe_unused]] const TimeConstraint& tc) noexcept {
#if defined(__APPLE__)
  return thread_class_detail::declare(pthread_mach_thread_np(t), tc);
#else
  return Status::not_ready;
#endif
}

/// macOS: thread t's time constraint, read through its port: true, and `out` set, if it has one; false
/// if it has none, and on every other platform. Off the audio thread.
[[nodiscard]] inline bool read_time_constraint([[maybe_unused]] ThreadHandle t,
                                               [[maybe_unused]] TimeConstraint& out) noexcept {
#if defined(__APPLE__)
  return thread_class_detail::get_time_constraint(pthread_mach_thread_np(t), out);
#else
  return false;
#endif
}

/// macOS: thread t's current scheduling priority (thread_info's THREAD_EXTENDED_INFO, pth_curpri): 97
/// for a real-time thread the kernel runs as such, lower once its fail-safe has demoted it while
/// thread_policy_get still reports its time constraint (read-platform 1.3 in the P6 plan); -1 if it
/// cannot be read, and on every other platform. Off the audio thread.
[[nodiscard]] inline int current_priority([[maybe_unused]] ThreadHandle t) noexcept {
#if defined(__APPLE__)
  thread_extended_info_data_t info{};
  mach_msg_type_number_t count = THREAD_EXTENDED_INFO_COUNT;
  if (thread_info(pthread_mach_thread_np(t), THREAD_EXTENDED_INFO, reinterpret_cast<thread_info_t>(&info),
                  &count) != KERN_SUCCESS) {
    return -1;
  }
  return info.pth_curpri;
#else
  return -1;
#endif
}

/// Linux: gives thread `t` (a pool's worker) `policy` (SCHED_FIFO or SCHED_RR) at `priority`, through
/// its handle, from the calling thread (pthread_setschedparam takes any thread's handle): ok, or the
/// refusal as status_from_pthread maps it (EPERM without privilege: not_ready; a priority outside the
/// policy's range: invalid_argument). Any other policy is invalid_argument, and on every other platform
/// the call is not_ready. Off the audio thread.
[[nodiscard]] inline Status set_fifo([[maybe_unused]] ThreadHandle t, [[maybe_unused]] int policy,
                                     [[maybe_unused]] int priority) noexcept {
#if defined(__linux__)
  if (policy != SCHED_FIFO && policy != SCHED_RR) return Status::invalid_argument;
  sched_param param{};
  param.sched_priority = priority;
  return status_from_pthread(pthread_setschedparam(t, policy, &param));
#else
  return Status::not_ready;
#endif
}

/// Takes the calling thread out of the real-time class: an ordinary thread from here on, which the system
/// may interrupt for any other (the overview: the one way out). macOS: the standard policy; Linux:
/// SCHED_OTHER. ok, also for a thread that was not real time; not_ready if the system refused. A system
/// call, which a real-time worker makes in a block that is lost anyway: its caller marks it as an escape.
[[nodiscard]] inline Status leave_realtime() noexcept {
#if defined(__APPLE__)
  thread_standard_policy_data_t standard{};
  const kern_return_t kr =
      thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_STANDARD_POLICY,
                        reinterpret_cast<thread_policy_t>(&standard), THREAD_STANDARD_POLICY_COUNT);
  return kr == KERN_SUCCESS ? Status::ok : Status::not_ready;
#elif defined(__linux__)
  const sched_param none{};
  return status_from_pthread(pthread_setschedparam(pthread_self(), SCHED_OTHER, &none));
#else
  return Status::not_ready;
#endif
}

/// The class of a pool's caller, as its front end's monitor reads it off the audio path (the P6 plan's
/// step P6.5), and as BlockPool::apply_caller_class gives it to the real-time pool's workers. A plain
/// value.
struct CallerClass {
  ThreadClass cls = ThreadClass::interactive;  ///< realtime: a time constraint (macOS), FIFO or RR (Linux)
  TimeConstraint constraint{};                 ///< macOS: the caller's own values, unclamped, Mach ticks
  int policy = 0;    ///< Linux: its policy, plain_policy's (SCHED_FIFO or SCHED_RR if real time)
  int priority = 0;  ///< Linux: its priority (a hint: PL8 in the P6 plan)
};

/// The class of thread `t`, read through its port or handle: macOS, real time if it has a time
/// constraint, with its values; Linux, real time under SCHED_FIFO or SCHED_RR, with its policy (plain_policy:
/// what set_fifo takes) and priority; interactive otherwise (whatever its QoS or nice value). Off the audio
/// thread.
[[nodiscard]] inline CallerClass read_thread_class([[maybe_unused]] ThreadHandle t) noexcept {
  CallerClass c;
#if defined(__APPLE__)
  if (read_time_constraint(t, c.constraint)) c.cls = ThreadClass::realtime;
#elif defined(__linux__)
  int policy = 0;
  sched_param param{};
  if (pthread_getschedparam(t, &policy, &param) == 0) {
    c.policy = plain_policy(policy);
    c.priority = param.sched_priority;
    if (c.policy == SCHED_FIFO || c.policy == SCHED_RR) c.cls = ThreadClass::realtime;
  }
#endif
  return c;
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
BDSM_NOINLINE inline void touch_own_stack(std::size_t bytes) noexcept {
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
/// class it found at the end (the overview: bdsmcore's render on Python's thread). Made and ended on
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

}  // namespace bdsm::pools
