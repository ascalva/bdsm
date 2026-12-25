#pragma once
// -- Pools / Private interval: the real-time workers' own workgroup, told of each block's deadline ----------
// OBJECT:    PrivateInterval<Traits>: one workgroup interval of the pool's own (AudioToolbox's
//            AudioWorkIntervalCreate), which each real-time worker joins on itself and which one of them,
//            the driver, starts and finishes once per block with the block's own times; OsIntervalTraits,
//            the system's calls behind it; the concept IntervalTraits they and the tests' fakes meet; and
//            IntervalCounts, what it reports.
// INVARIANT: only a worker whose join returned 0 leaves, starts or finishes the interval, each with its own
//            token on its own thread; one worker at most is the driver, fixed once the workers have started;
//            a start carries the block's own mach_absolute_time stamps, never the duration counter's; every
//            start that succeeded is finished before the next, and a failed call is followed by the finish
//            that closes whatever it left open; kMaxFailures failed blocks in a row, or give_up(), take
//            every worker out until the next create(); the interval is released off the audio thread, never
//            while a worker is in it, and never while it is started: one that nothing could finish is
//            abandoned, not released.
// ENFORCED:  test: test_workgroups.cpp's "private interval: ..." cases, on the system's own intervals (the
//            platform's rules as this file states them; one start and one finish per block, from the driver,
//            with the block's stamps; a time constraint declared again keeps the members in) and on fake
//            traits that record each call, its thread and every rule of libdispatch it would break (the
//            driver never a worker whose join failed; a finish after a failed start; the teardown orders,
//            1,000 times each; a clock 10 s behind the counter); the mutants W11 (a join's failure ignored)
//            and W16 (the start stamped with the counter), checked patches of this file (scripts/mutants)
//            that those cases must fail; static: join_self, leave_self, start and finish are BDSM_NONBLOCKING
//            and compiled from a nonblocking function (pools/workgroups/header_check.cpp), and
//            RealtimeSanitizer watches them run (CI's macos-pools job); convention: create() and release()
//            on the message thread with no worker running (Membership refuses them otherwise).
// SEE:       ADR-0003 5.6 (macOS, VST3: the private interval, Q6), 5.2's P6 note of 2026-12-20, items (e)
//            (the calls a worker may make besides its park) and (h) (the driver fixed at prepare), 5.8;
//            membership.hpp (who calls this, and when); workgroup_ring.hpp (the host's workgroups);
//            block_pool.hpp (WorkerGroups, the seam; BlockTiming, the stamps); os/workgroup_object.h,
//            os/workgroup_interval.h and AudioToolbox/AudioWorkInterval.h (Apple's contracts).
//
// What a workgroup is for. macOS schedules threads one at a time: it cannot see that a host's audio thread
// and a synth's workers are one piece of work that must be done by one deadline. A workgroup says so. Its
// members are threads; a workgroup interval adds the timing: the member that leads the work tells the
// system when each cycle began and when it is due, and the scheduler places the members together and keeps
// the cores they need awake. Under load this decides where the workers run: of the host study's runs with
// workers in an interval none put more than 5% of the work on efficiency cores, against 23 of 133 for
// real-time workers in no workgroup (ADR-0003 3.7).
//
// Why an interval of the pool's own. An AU is handed its host's workgroup, which its workers join
// (workgroup_ring.hpp). A VST3 plug-in is not: Steinberg's interface has no way to pass it. So the workers
// join an interval the pool makes for itself, and one of them plays the part of the member that leads: it
// starts the interval as each block begins and finishes it as the block ends (ADR-0003 5.6; Q6). It is also
// where every format's workers begin, before a host has delivered anything (the P6 plan's question 10).
//
// Who calls what, and when:
//
//   thread             call                       when
//   message thread     create(name)               at prepare, before the pool's start()
//   each worker        join_self(w)               at its start, once it is real time; back from the ring
//   the starting       choose_driver(workers)     when every worker has started (and joined, or failed to)
//   thread
//   the driver         start(w, timing)           as it enters a block, before its region opens
//   the driver         finish(w)                  as it leaves the block, before it parks
//   each worker        leave_self(w)              before it joins another workgroup, and at its stop
//   message thread     release()                  after the pool's stop()
//
// These are the calls ADR-0003 5.8 allows a worker besides its park. They are system calls, documented as
// real-time safe. At the median on an M2 Pro with macOS 27 (bdsm_workgroup_bench, 2026-12-22) a start takes
// about 3 us, a finish 2.5, a join 1-2 and a leave 0.8; in a pool's block the driver's start takes 1.5-2 us
// and its finish, after its last unit, 6-8. create() takes 70-125 ms the first time in a process, a few
// microseconds after that.
//
// The driver. A start or a finish from a thread that is not a member ends the process (the header promises
// an error code; libdispatch crashes), so only a worker whose join returned 0 may drive, and choosing one
// anew in each block, among the workers that happened to arrive, would need a wait or a race. The driver is
// therefore fixed when the workers have started: the lowest-numbered one whose join succeeded. A block
// admits the lowest-numbered workers, so whenever it admits one it admits the driver, unless a worker before
// the driver is real time too and only its join failed. A block the driver misses (it rested, slept through
// it, or was not admitted) runs without the interval, and Membership counts it. So does every block after the
// caller's class fails to take on that one worker (BlockPool::apply_caller_class then leaves it out), until a
// later call matches it.
//
// An interval must be driven. One that nobody starts is worse than none: on a quiet M2 Pro its members ran
// on the efficiency cores in 10 runs of 10, workers in no workgroup in 7 of 10, and workers in an interval
// driven in every block in none (2026-12-22; three workers, blocks of 128 samples). So the front end stamps
// every block that Membership's wants_stamps() asks for. An idle stretch matters too, as when a quiet patch
// runs on the caller alone and the workers sleep. After up to 80 ms without a start nothing changes; after
// 100 ms or more the workers' next block starts on the efficiency cores, and at times the one after it: the
// last worker is in after 31-42 us instead of 9-16. One block in every 80 ms that the driver joins prevents
// it (to wake it is not enough: a block of a few microseconds is over before it arrives); that is the front
// end's (worker_pool.hpp). The first block after the pool's start begins there too. In the host's
// workgroup, which the host drives whether the workers work or not, an idle stretch changes nothing.
//
// The stamps, and the two clocks. The interval is created on OS_CLOCK_MACH_ABSOLUTE_TIME, so its start and
// its deadline are mach_absolute_time ticks: the front end reads the clock as processBlock begins, adds the
// block's length, and the pair travels to the driver in the block's facts (block_pool.hpp's BlockTiming).
// The pools' duration counter must never stand in for them, though it ticks at the same rate:
// mach_absolute_time is that counter plus an offset that sleep and wake change, and either can be ahead (46.8
// days apart on the Mac this was written on). libdispatch refuses a start later than now (EINVAL), so a
// counter stamp that is ahead fails every block; one that is behind is accepted, with a deadline long gone,
// which is worse.
//
// What can go wrong, and what follows (libdispatch's rules, as measured on macOS 27):
//
//   call      error    why
//   join      EALREADY the thread is in a workgroup already; there is no nesting
//             EINVAL   the workgroup was cancelled; or, on some systems, the thread is not real time (below)
//   start     EINVAL   the start is in the future, the deadline before the start, the interval started
//                      already or cancelled
//             EBUSY    another member is in a start or a finish at this moment
//   finish    EINVAL   the interval is not started; or the kernel refused, and it is started still
//             EBUSY    as above
//
// Only the driver starts and finishes the interval, so it knows whether it is open: from a start that
// returned 0 until a finish that returned 0. No error says that it is closed, EINVAL least of all: after the
// kernel's refusal libdispatch counts the interval as started, and releasing it would end the process.
//
// A failed start leaves the interval as it was, which is open if the block before could not finish it. So
// after a failed start the driver calls finish at once, which closes it; if nothing was open, that finish
// gives the EINVAL expected of it, which is not counted. That block runs without the interval, and the next
// starts afresh. A block whose start or finish failed counts as failed; kMaxFailures of them in a row mean
// that the interval does not work here, and every worker leaves it until the next prepare makes a new one.
// The scheduling is then what it is without a workgroup; the bits are the same.
//
// Which threads may join. ADR-0003 5.6 has it that only a time-constraint (real-time) thread may:
// XNU refuses any other for the workgroup type it calls CoreAudio's. But an ordinary thread joined an
// interval from AudioWorkIntervalCreate on macOS 15 (CI's virtual machine) and on 27, where threads of every
// class joined that and the output device's own workgroup (2026-12-22; 5.2's P6 note says so since). So a
// join that succeeded does not show that the thread is real time. The rule is kept all the same, by the
// caller: only a worker whose time constraint was accepted joins (Membership's worker_started).
//
// What ends the process. libdispatch aborts on the misuses it can detect: a start or a finish by a thread
// that is not a member; a leave with another thread's token, twice, or from another workgroup; the last
// reference dropped while the interval is started; a thread that exits while it is a member (each confirmed
// in a process of its own on macOS 27). Inside a host that is the host's crash. So each worker keeps its own
// token and its own mark of membership, and every call here that needs a member checks that mark first.
//
// Taking it down, in this order: the driver finishes what is open; each worker leaves, on its own thread,
// before it exits; then the message thread releases the interval. release() refuses while a worker is in it.
// An interval that is still open when every worker has gone (its last finish failed, and the driver's one
// more try as it left) has nobody left to finish it, and releasing it would end the process: it is
// abandoned, a few hundred bytes and a kernel object, and counted.
//
// Not here: when a worker joins, leaves or drives (membership.hpp); the host's workgroups
// (workgroup_ring.hpp); the stamps' reading in processBlock, and what the front end does with width() (the
// P6 plan's P6.5). Apple's private ways to a VST3 host's interval are not used (ADR-0003 5.6).

#include <AudioToolbox/AudioWorkInterval.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <os/clock.h>
#include <os/workgroup.h>

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"

namespace bdsm::pools {

// ===========================================================================================================
// The system's calls behind an interval, and what stands in for them in tests
// ===========================================================================================================

/// What a PrivateInterval asks of its traits: a handle (default-constructed: none), a token per member, and
/// the calls on them. create, max_parallel_threads and release run on the message thread; join, leave,
/// start and finish on a worker, nonblocking. join, start and finish return 0 or an errno, as the system's
/// do.
template <class T>
concept IntervalTraits =
    std::copy_constructible<T> && std::default_initializable<typename T::Token> &&
    std::equality_comparable<typename T::Handle> &&
    requires(T& t, typename T::Handle h, typename T::Token& token, const char* name, std::uint64_t at) {
      { t.create(name) } noexcept -> std::same_as<typename T::Handle>;
      { t.max_parallel_threads(h) } noexcept -> std::same_as<int>;
      { t.join(h, token) } noexcept -> std::same_as<int>;
      { t.leave(h, token) } noexcept;
      { t.start(h, at, at) } noexcept -> std::same_as<int>;
      { t.finish(h) } noexcept -> std::same_as<int>;
      { t.release(h) } noexcept;
    };

/// The system's own: AudioWorkIntervalCreate on the mach_absolute_time clock, libdispatch's os_workgroup_*
/// calls, os_release. The production traits, since the interval is the pool's own handle.
struct OsIntervalTraits {
  using Handle = os_workgroup_interval_t;   ///< a reference this side owns (create to release); null: none
  using Token = os_workgroup_join_token_s;  ///< a member's proof of its join: 40 bytes, no heap

  /// A new interval named `name`, or null. On the message thread: 70-125 ms the first time in a process.
  [[nodiscard]] static Handle create(const char* name) noexcept {
    return AudioWorkIntervalCreate(name, OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
  }
  /// How many threads the system recommends for work shared in it, judged by the hardware and not by the
  /// load: 8 on an M2 Pro, its performance cores, for this interval and for the output device's workgroup
  /// alike (2026-12-21). On the message thread: its first call in a process is a system call.
  [[nodiscard]] static int max_parallel_threads(Handle h) noexcept {
    return os_workgroup_max_parallel_threads(h, nullptr);
  }

  // The four calls a worker makes (ADR-0003 5.2's P6 note, item (e)), documented as real-time safe but not
  // annotated, so that -Wfunction-effects needs the marks: their second use in escape.hpp, without
  // RealtimeOff, so that RealtimeSanitizer stays on and would report a free or a lock inside one.
  BDSM_POOLS_ESCAPE_BEGIN
  /// The calling thread joins; `token` is its proof. 0, or an errno (the overview's table).
  [[nodiscard]] static int join(Handle h, Token& token) noexcept BDSM_NONBLOCKING {
    return os_workgroup_join(h, &token);
  }
  /// The calling thread, a member by `token`, leaves. Anything else ends the process.
  static void leave(Handle h, Token& token) noexcept BDSM_NONBLOCKING { os_workgroup_leave(h, &token); }
  /// A cycle began at `start_abs` and is due at `deadline_abs`, in mach_absolute_time ticks. From a member.
  /// Where the kernel itself refuses, the system returns -1 and leaves the reason in errno: the reason here.
  [[nodiscard]] static int start(Handle h, std::uint64_t start_abs,
                                 std::uint64_t deadline_abs) noexcept BDSM_NONBLOCKING {
    const int error = os_workgroup_interval_start(h, start_abs, deadline_abs, nullptr);
    return error == -1 ? errno : error;
  }
  /// The cycle is done. From a member.
  [[nodiscard]] static int finish(Handle h) noexcept BDSM_NONBLOCKING {
    return os_workgroup_interval_finish(h, nullptr);
  }
  BDSM_POOLS_ESCAPE_END

  /// Drops this side's reference; the last one frees the interval. On the message thread.
  static void release(Handle h) noexcept { os_release(h); }
};
static_assert(IntervalTraits<OsIntervalTraits>);

// ===========================================================================================================
// What an interval reports
// ===========================================================================================================

/// An interval's counts since its create(), a snapshot (each count its writer's relaxed store).
struct IntervalCounts {
  std::uint64_t joins = 0;            ///< joins that returned 0
  std::uint64_t join_failures = 0;    ///< joins that returned an error
  std::uint64_t started = 0;          ///< starts that returned 0: blocks run inside the interval
  std::uint64_t finished = 0;         ///< finishes that returned 0 at a block's end
  std::uint64_t start_failures = 0;   ///< starts that returned an error: blocks run without it
  std::uint64_t finish_failures = 0;  ///< finishes at a block's end that returned an error
  std::uint64_t einval = 0;           ///< of the failed starts and finishes: EINVAL
  std::uint64_t ebusy = 0;            ///< EBUSY
  std::uint64_t other = 0;            ///< any other error
  int last_error = 0;                 ///< the latest failed call's error, a join's included; 0: none
  int abandoned = 0;                  ///< intervals left unreleased, still started (the overview), ever
};

// ===========================================================================================================
// PrivateInterval
// ===========================================================================================================

/// The pool's own workgroup interval (the overview). One per real-time pool, owned by its front end
/// (Membership holds it); its members are the pool's workers, by participant index (1 ..). Each function's
/// thread is the overview's table; the reports may be read from any thread.
template <IntervalTraits Traits = OsIntervalTraits>
class PrivateInterval {
 public:
  using Handle = typename Traits::Handle;  ///< the traits' handle
  using Token = typename Traits::Token;    ///< a member's token
  /// The most participants whose membership it keeps: the pools' own bound.
  static constexpr int kMaxParticipants = rt::JobPlan::kMaxParticipants;
  /// Failed blocks in a row after which every worker stays out until the next create() (ADR-0003 5.6's
  /// "repeated failures"; the P6 plan's number).
  static constexpr int kMaxFailures = 8;

  /// No interval yet: create() makes one. `traits` is copied.
  explicit PrivateInterval(const Traits& traits = Traits{}) noexcept : traits_(traits) {}
  /// release(): after the pool's stop(), so that no worker is in it.
  ~PrivateInterval() { release(); }
  PrivateInterval(const PrivateInterval&) = delete;
  PrivateInterval& operator=(const PrivateInterval&) = delete;

  // -- On the message thread, no worker running -------------------------------------------------------------

  /// A new interval named `name`, in place of the last one, with its counts at zero, no driver, and every
  /// worker let back in; and its width read. not_ready while a worker is in the old one (nothing changes);
  /// out_of_memory if the system gives none (the workers then run without an interval).
  Status create(const char* name) noexcept {
    const Status s = release();
    if (s != Status::ok) return s;
    out_.store(false, std::memory_order_relaxed);
    failed_in_a_row_ = 0;
    for (std::atomic<std::uint64_t>* n :
         {&started_, &finished_, &start_failures_, &finish_failures_, &einval_, &ebusy_, &other_}) {
      n->store(0, std::memory_order_relaxed);
    }
    for (Member& m : members_) {
      m.joins.store(0, std::memory_order_relaxed);
      m.join_failures.store(0, std::memory_order_relaxed);
    }
    last_error_.store(0, std::memory_order_relaxed);
    handle_ = traits_.create(name);
    if (handle_ == Handle{}) return Status::out_of_memory;
    width_.store(traits_.max_parallel_threads(handle_), std::memory_order_relaxed);
    return Status::ok;
  }

  /// Releases the interval (the overview: taking it down), or abandons it if it is still started. ok, also
  /// when there was none; not_ready, and nothing changed, while a worker is in it.
  Status release() noexcept {
    if (members() > 0) return Status::not_ready;
    driver_.store(0, std::memory_order_relaxed);
    if (handle_ == Handle{}) return Status::ok;
    if (open_) {
      abandoned_.store(abandoned_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
      open_ = false;
    } else {
      traits_.release(handle_);
    }
    handle_ = Handle{};
    width_.store(0, std::memory_order_relaxed);
    return Status::ok;
  }

  /// The driver: the lowest-numbered of workers 1 .. `workers` that is a member, 0 if none is. Once every
  /// worker has started and none has entered a block (BlockPool's start() calls it there through
  /// Membership); fixed from then on.
  int choose_driver(int workers) noexcept {
    int driver = 0;
    for (int w = std::min(workers, kMaxParticipants - 1); w >= 1; --w) {
      if (member(w)) driver = w;
    }
    driver_.store(driver, std::memory_order_release);
    return driver;
  }

  // -- On a worker, on itself, outside every region ---------------------------------------------------------

  /// Worker w joins, in no workgroup before. 0, or the error (the overview's table), counted; ENOENT
  /// without an interval. Its thread is real time already (the overview: which threads may join).
  [[nodiscard]] int join_self(int w) noexcept BDSM_NONBLOCKING {
    if (handle_ == Handle{}) return ENOENT;
    Member& me = members_[index(w)];
    const int error = traits_.join(handle_, me.token);
    if (error != 0) {
      bump(me.join_failures);
      last_error_.store(error, std::memory_order_relaxed);
      return error;
    }
    bump(me.joins);
    me.in.store(true, std::memory_order_release);
    return 0;
  }

  /// Worker w leaves with its own token; nothing if it is not a member. The driver, if its last finish
  /// failed, tries once more first: once it has gone no one finishes the interval.
  void leave_self(int w) noexcept BDSM_NONBLOCKING {
    Member& me = members_[index(w)];
    if (!me.in.load(std::memory_order_relaxed)) return;
    if (open_mine(w) && traits_.finish(handle_) == 0) open_ = false;
    traits_.leave(handle_, me.token);
    // Release: whoever reads the mark cleared (release(), on the message thread) also sees open_.
    me.in.store(false, std::memory_order_release);
  }

  /// Worker w, the driver, starts the interval for a block: `timing` is the block's own (its facts'
  /// stamps, mach_absolute_time ticks). True if it is started; finish() then ends it. False, and the block
  /// runs without it, on an error (counted; then the finish that closes what may be open: the overview) or
  /// for any worker that is not the driver and a member.
  bool start(int w, const BlockTiming& timing) noexcept BDSM_NONBLOCKING {
    if (w != driver() || !member(w)) return false;
    const int error = traits_.start(handle_, timing.start_abs, timing.deadline_abs);
    if (error == 0) {
      open_ = true;
      bump(started_);
      return true;
    }
    bump(start_failures_);
    count(error);
    // It may be open still, from a block whose finish failed: this finish closes it. With nothing open it
    // says EINVAL, as it should.
    const int closing = traits_.finish(handle_);
    if (closing == 0) {
      open_ = false;
    } else if (open_ || closing != EINVAL) {
      count(closing);
    }
    block_failed();
    return false;
  }

  /// The driver finishes the block it started (start() returned true); nothing for any other worker, or
  /// with nothing started. An error, whichever it is, is counted and leaves the interval open (the
  /// overview): the next start finds it so, fails, and closes it.
  void finish(int w) noexcept BDSM_NONBLOCKING {
    if (!open_mine(w)) return;
    const int error = traits_.finish(handle_);
    if (error == 0) {
      open_ = false;
      failed_in_a_row_ = 0;
      bump(finished_);
      return;
    }
    bump(finish_failures_);
    count(error);
    block_failed();
  }

  /// Nobody can drive the interval any more (Membership: its driver could not come back to it), so every
  /// worker leaves it until the next create(), as after kMaxFailures failed blocks: undriven it is worse
  /// than none (the overview).
  void give_up() noexcept BDSM_NONBLOCKING { out_.store(true, std::memory_order_relaxed); }

  // -- Reports (any thread: relaxed reads) ------------------------------------------------------------------

  /// An interval exists (create() to release()). The message thread's.
  [[nodiscard]] bool created() const noexcept { return !(handle_ == Handle{}); }
  /// How many threads the system recommends for the interval's work (max_parallel_threads), read by
  /// create(); 0 without an interval. The front end's cap takes it into account (P6.5). The message
  /// thread's.
  [[nodiscard]] int width() const noexcept BDSM_NONBLOCKING { return width_.load(std::memory_order_relaxed); }
  /// The driver's participant index (choose_driver); 0: none.
  [[nodiscard]] int driver() const noexcept BDSM_NONBLOCKING {
    return driver_.load(std::memory_order_acquire);
  }
  /// Worker w is a member now.
  [[nodiscard]] bool member(int w) const noexcept BDSM_NONBLOCKING {
    return members_[index(w)].in.load(std::memory_order_acquire);
  }
  /// The members now.
  [[nodiscard]] int members() const noexcept {
    int n = 0;
    for (const Member& m : members_) n += m.in.load(std::memory_order_acquire) ? 1 : 0;
    return n;
  }
  /// It was given up, after kMaxFailures failed blocks in a row or by give_up(): every worker leaves, until
  /// the next create().
  [[nodiscard]] bool out() const noexcept BDSM_NONBLOCKING { return out_.load(std::memory_order_relaxed); }
  /// The counts since create().
  [[nodiscard]] IntervalCounts counts() const noexcept {
    IntervalCounts c;
    for (const Member& m : members_) {
      c.joins += m.joins.load(std::memory_order_relaxed);
      c.join_failures += m.join_failures.load(std::memory_order_relaxed);
    }
    c.started = started_.load(std::memory_order_relaxed);
    c.finished = finished_.load(std::memory_order_relaxed);
    c.start_failures = start_failures_.load(std::memory_order_relaxed);
    c.finish_failures = finish_failures_.load(std::memory_order_relaxed);
    c.einval = einval_.load(std::memory_order_relaxed);
    c.ebusy = ebusy_.load(std::memory_order_relaxed);
    c.other = other_.load(std::memory_order_relaxed);
    c.last_error = last_error_.load(std::memory_order_relaxed);
    c.abandoned = abandoned_.load(std::memory_order_relaxed);
    return c;
  }
  /// The traits (tests reach their fakes through them).
  [[nodiscard]] Traits& traits() noexcept { return traits_; }

 private:
  /// One worker's membership, on a granule of its own: written by that worker.
  struct alignas(rt::kSharingGranule) Member {
    Token token{};                                ///< its proof of its join, for its leave
    std::atomic<bool> in{false};                  ///< it is a member: its join returned 0, it has not left
    std::atomic<std::uint64_t> joins{0};          ///< IntervalCounts::joins, its share
    std::atomic<std::uint64_t> join_failures{0};  ///< IntervalCounts::join_failures, its share
  };

  /// Worker w's row (a pool's workers are 1 .. kMaxParticipants - 1).
  [[nodiscard]] static std::size_t index(int w) noexcept BDSM_NONBLOCKING {
    return static_cast<std::size_t>(std::clamp(w, 0, kMaxParticipants - 1));
  }
  /// One more in a count that one thread writes at a time (no read-modify-write).
  static void bump(std::atomic<std::uint64_t>& n) noexcept BDSM_NONBLOCKING {
    n.store(n.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
  }
  /// The interval is started and worker w is the member that must finish it. The driver is asked first:
  /// open_ is that worker's alone.
  [[nodiscard]] bool open_mine(int w) const noexcept BDSM_NONBLOCKING {
    return w == driver() && open_ && member(w);
  }
  /// A failed start's or finish's error, by kind.
  void count(int error) noexcept BDSM_NONBLOCKING {
    bump(error == EINVAL ? einval_ : error == EBUSY ? ebusy_ : other_);
    last_error_.store(error, std::memory_order_relaxed);
  }
  /// The driver's block failed: after kMaxFailures in a row, everyone out.
  void block_failed() noexcept BDSM_NONBLOCKING {
    if (++failed_in_a_row_ >= kMaxFailures) out_.store(true, std::memory_order_relaxed);
  }

  [[no_unique_address]] Traits traits_;  ///< the calls
  // Written on the message thread while no worker runs (create, release), then only read.
  Handle handle_{};  ///< the interval; none before create()
  // The driver's own, on its thread (read by the message thread once the driver has left).
  bool open_ = false;        ///< started: a start returned 0, and no finish has since
  int failed_in_a_row_ = 0;  ///< failed blocks since the last that succeeded
  // Read from any thread.
  std::atomic<int> width_{0};     ///< width()
  std::atomic<int> driver_{0};    ///< driver()
  std::atomic<bool> out_{false};  ///< out()
  // Counts: the driver's, and the latest error of any worker.
  std::atomic<std::uint64_t> started_{0};           ///< IntervalCounts::started
  std::atomic<std::uint64_t> finished_{0};          ///< IntervalCounts::finished
  std::atomic<std::uint64_t> start_failures_{0};    ///< IntervalCounts::start_failures
  std::atomic<std::uint64_t> finish_failures_{0};   ///< IntervalCounts::finish_failures
  std::atomic<std::uint64_t> einval_{0};            ///< IntervalCounts::einval
  std::atomic<std::uint64_t> ebusy_{0};             ///< IntervalCounts::ebusy
  std::atomic<std::uint64_t> other_{0};             ///< IntervalCounts::other
  std::atomic<int> last_error_{0};                  ///< IntervalCounts::last_error
  std::atomic<int> abandoned_{0};                   ///< IntervalCounts::abandoned (the message thread's)
  std::array<Member, kMaxParticipants> members_{};  ///< worker w's membership in members_[w]
};

}  // namespace bdsm::pools
