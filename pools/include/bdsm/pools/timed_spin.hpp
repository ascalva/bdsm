#pragma once
// -- Pools / Timed spin: the real-time pool's wait policy, SpinWait with participant 0's waits timed --------
// OBJECT:    the duration counter (counter_now(): CNTVCT_EL0 on arm64, the TSC on x86-64 Linux) and what it
//            is on this machine (CounterInfo, read once per process off the audio thread), with the spin
//            count that replaces it where no counter is usable (spin_rate()); the wait sites a timed spin
//            tells apart (WaitSite, wait_site()); WaitClock, one participant's record of its units and, for
//            participant 0, its waits; ClassBound, how old a block may get before a real-time worker gives
//            its class up; Patience, how long a participant waits in vain; and BasicTimedSpin / TimedSpin,
//            the real-time pool's wait policy: SpinWait's spin, which reads the counter only in a wait that
//            has outlasted kLazyChecks checks, then times participant 0's waits on units another participant
//            has claimed, by site, and ends a real-time worker's spin once its block is too old, or sooner
//            where nobody needs it.
// INVARIANT: a timed spin waits exactly as SpinWait does (it returns once done() holds, a cpu_relax between
//            checks; before that only from a wait for work, wait_work, in a job that can spare whoever waits,
//            with the advice to leave), so a job's bits under it are SpinWait's: it adds no allocation, and
//            no acquire or release on any protocol word (its own state is per participant, written relaxed by
//            its owner); a wait that ends within kLazyChecks checks reads no counter; only participant 0's
//            waits at the three waiting sites are timed, and every participant's units are counted; no worker
//            with a bound spins in its real-time class in a block older than that (kAgeEvery spins more at
//            most), and one that has given its class up claims nothing more in that block, as one whose
//            patience is over; until a class is given up there is no escape and no system call; counter_now()
//            and every policy member are nonblocking; the counter measures durations only, never a time
//            another clock is compared with.
// ENFORCED:  static: wait_site()'s switch over rt::Switch has no default, so -Wswitch (an error under
//            BDSM_WERROR) fails the build when the job code gains a switch point this file has not
//            classified; static_assert(rt::WaitPolicy<TimedSpin>) and its kRealtime; every member is
//            compiled inside a nonblocking function by pools/header_check.cpp under
//            -Werror=function-effects (clang 20+); test: test_realtime_pool.cpp's "timed spin: ..." cases
//            (a wait held for a set time shows in participant 0's record for its site, to the counter's
//            resolution; waits shorter than the lazy threshold read no counter, by a counting counter; the
//            counter's rate against steady_clock; the job-scope excess; the spin-count fallback; a wait in a
//            block that gets too old, with a bound and without; a wait in vain, with a patience and without),
//            and the real-time pool's identity, TSan and RealtimeSanitizer cases, which run every job under
//            it;
//            P3.2's protocol mutants (M5, M6a/b, M7, M8, M9, M14, M22a/b) caught under it as under
//            SpinWait (scripts/mutants/run.sh); review: it orders nothing (ThreadSanitizer's evidence for
//            SpinWait carries over only if it adds no edge).
// SEE:       ADR-0003 5.2's P6 note of 2026-12-20, items (b) (the real-time pool runs TimedSpin) and (k)
//            (the stall measure); 5.2 (the stall detector), 5.3 (spinning); rt/sync.hpp (SpinWait, the
//            WaitPolicy concept, the switch points); block_pool.hpp (the pool that owns the records and
//            reads them after each block); participation.hpp (what the records decide); thread_class.hpp
//            (leave_realtime, and why it exists); late_watch.hpp (the front end's side of a late block).
//
// What a timed spin is for. The plugin's real-time pool runs its jobs under a pure spin: a participant
// that waits for another's unit spins on the protocol's words, with no system call (ADR-0003 5.3). The
// front end must still notice when such a wait goes wrong: a worker that holds a unit and is descheduled
// leaves participant 0, the audio thread, spinning for as long as the system keeps that worker off a
// core, and the block can miss its deadline. ADR-0003 5.2 calls that a stall, and its stall detector
// drops the participant cap to 1 when one is seen (participation.hpp). A timed spin is SpinWait's spin
// plus the measurement the detector needs: participant 0's waits on units another participant has
// claimed, timed, by site.
//
// The duration counter. A wait's length is read from a counter register, not from a clock call:
//
//   machine           counter                    rate                           read by
//   Apple silicon     CNTVCT_EL0 (virtual)       CNTFRQ_EL0: 24 MHz             mrs, after an isb
//   arm64 Linux       CNTVCT_EL0                 CNTFRQ_EL0                     mrs, after an isb
//   x86-64 Linux      the TSC, when invariant    against CLOCK_MONOTONIC, once  rdtsc
//
// A register read is a few nanoseconds and never enters the kernel; a clock call can (a Linux clock
// source without vDSO support turns clock_gettime into a system call, PL10 in the P6 plan). The counter
// measures durations only: on Apple silicon mach_absolute_time is this counter plus an offset that sleep
// and wake change, so a counter stamp is never passed where a mach_absolute_time stamp is expected (the
// P6 plan's rule on two clocks; block_pool.hpp's BlockTiming carries those). PR #20's facts step read
// both CI runners: macos-15's 3-vCPU VM reads CNTVCT_EL0 and CNTFRQ_EL0 (24 MHz), and ubuntu-24.04's
// KVM guests have an invariant TSC at 2.7 GHz (CPUID and the kernel's constant_tsc and nonstop_tsc).
//
// The fallback: spin counts. Where no counter is usable (an x86-64 CPU whose TSC is not invariant, or
// another architecture), the pools count spins instead: a timed wait counts its checks, each one
// done() and a cpu_relax, and the pool converts the count to seconds at the block's end with
// spin_rate(), the checks per second measured once per process. It is coarse (a spin's length varies
// with the core's clock and its neighbours), and the job-scope excess (below) needs the job's start,
// which only a counter gives, so in the fallback that site records its waits but no excess. Reported:
// the pool's statistics say which clock they were measured with.
//
// Lazy timing. Most of participant 0's waits are short: S1's per-sample synchronization makes several
// per sample on its critical path, a few hundred nanoseconds each. Reading a counter at every wait
// would cost each of them; so a wait first checks done() kLazyChecks times (64: about 1-2 us of isb on
// Apple silicon, an estimate the P6 plan's benchmark measures), and reads the counter only once those
// checks have failed, then again when the wait ends. The unread first checks are not counted, which the
// stall threshold (at least 250 us) affords. A short wait so costs exactly what SpinWait's does.
//
// What is timed, by site. Participant 0's waits on units another participant has claimed are 5.2's
// stall condition (the protocol's R6 and R8c leave participant 0 waiting only on units that run). Their
// normal lengths differ by site, so each site keeps its own measure (5.2's P6 note, item (k)):
//
//   site            switch point                 normal length                  measure kept
//   sample scope    wait_count, wait_capture     one unit's per-sample work     the longest single wait
//                                                (the board's radiate, at most
//                                                about 15 us at 48 kHz)
//   job scope       wait_subblock                about participant 0's own      the wait in excess of
//                                                busy time in the job (LPT)     that busy time
//   (every site)                                                                the total, reported only
//
// The job-scope site is participant 0's wait for the job's sub-block units (other clusters' drivers,
// trailing units, plain units): those started with the job, and under LPT's balance a unit on a worker
// that runs ends within about the time participant 0 itself was busy in the job. So the excess, the
// wait less that busy time, is what a descheduled holder adds. The busy time is the time from the job's
// start (the policy's construction, which the job code makes as the participant enters the job) to the
// wait's first counter read, less the sample-scope waits timed meanwhile. The plans' per-unit cost
// estimates replace it once they are calibrated (the P6 plan's question 2(e)). A wait for work, wait_work,
// is not timed: it is a worker's, and participant 0's only while that sees the workers in and needs nothing
// (rt/list_job.hpp). The total is kept for reports and never decides anything: a slow but progressing unit
// and a descheduled holder look alike in it.
//
// No wait without an end. A worker that waits in a job waits for others: for a unit that one of them holds,
// or for the audio thread to come with more work. If the system takes that other thread off its core, the
// wait lasts as long as that does, and all this time the worker holds a core of its own at the highest
// priority there is, perhaps the very core that the other thread would need, or one that the kernel needs
// (thread_class.hpp: what this did to a Mac). So the wait of a real-time worker has a bound (ClassBound):
// the age of its block. Not the length of the one wait, because where seven threads take turns on four cores
// each wait is short, and yet nothing moves on. The age is looked at when a wait has outlasted the lazy
// checks, and every 1,024 spins from there (kAgeEvery: 10 to 40 us). Those who hold the cores are those who
// spin, so those who have to look do look.
//
//   the block is           a real-time worker that waits
//   younger than that      spins, as before
//   older                  gives its class up (leave_realtime: a system call), tells the pool, and waits on
//                          as an ordinary thread, which lets others run between two looks (sched_yield).
//                          What it holds it finishes; it claims nothing more (rt::ClaimAdvice::leave), so
//                          that the audio thread need not wait for an ordinary thread again
//
// The block is lost by then in any case: the bound is a tenth of a second past the time it was due
// (block_pool.hpp's PoolTiming::give_up_s). So nothing is lost by a system call either. The audio thread
// itself has no bound. It is one thread, the host's, whose class nobody here may touch, and it cannot go
// without the units it waits for; but the threads that hold them now find cores. In case the class is given
// back while such a wait still goes on, the worker gives it up again every tenth of a second (kGiveUpAgainS).
// Where no counter is usable the spins of the worker's long waits in the block stand for the block's age.
//
// Nobody waits in vain for long. That bound is for the worst that can happen, a computer that stands still.
// A smaller mishap is more frequent: one thread loses its core in the middle of a unit. In a job whose every
// step needs all of the one before it (rt/list_job.hpp) the others then have nothing to do, and spin until
// that one unit is done, perhaps on the very core that its thread could go on with. One core less in use is
// what helps it, and no more than one: when it comes back there is work for everybody again. So whoever waits
// for work and for nothing else (wait_work) has a patience (Patience), and the workers go home one after the
// other: the first after half a millisecond, each further one after twice as long as the one before it. When
// one such wait has lasted so long, it returns without done(), and the advice at the next claim is to leave;
// the pool then parks the worker until the next block (block_pool.hpp), which wakes it as it always does.
//
//   five workers wait; the audio thread is away, in a unit      0.5 ms   1 ms   2 ms   4 ms   8 ms
//   so many of them are still there                             4        3      2      1      0
//
// An ordinary wait of this kind is as long as somebody else's unit, 0.3 ms at the most, and nearly always
// much shorter: with a first patience of 0.1 ms nobody went home either, in 12,000 buffers of 128 samples of
// a full piano (six threads, an M2 Pro, 2026-12-29). If a wait is longer all the same, or if the thread that
// waits has been off its own core for so long, one worker goes home without need, and the block goes on with
// the rest.
//
// The audio thread waits for the others' units because it needs them (wait_count), and has no patience to
// lose. Only while it does no more than see the workers in (rt/list_job.hpp) it waits as they do, at
// wait_work, with a patience of its own: a tenth of a millisecond, for its sound is there and its host waits.
//
// Only jobs that go ahead of the audio thread (rt::JobKind::ahead) can spare anybody. In a job that goes
// sample by sample all of them wait for the audio thread now and then, and a worker may hold units at
// wait_work that others need. The pool says before each job which kind it is.
//
// Units. Every participant counts the units it begins (at unit_boundary's unit_begin), for the pool's
// reports and the exit's checker; participant 0 alone times its waits.
//
// No edge. A timed spin's state is a WaitClock per participant (the pool's record) and the policy
// object on the participant's stack, both written by their owner alone with relaxed stores; it makes no
// acquire or release on a protocol word and calls nothing that synchronizes. (A worker that gives its class
// up says so in the pool's mask, which the job code never reads.) So ThreadSanitizer sees
// exactly SpinWait's edges under it, and the protocol's evidence under SpinWait (above all the mutant
// M5, a completion count stored relaxed, which only TSan catches) carries over (5.2's P6 note, item (b)).
//
// Not here: the pool that owns the records, resets them per block and reads them after end_block
// (block_pool.hpp); the decisions made from them (participation.hpp); the job code that calls the policy
// (rt/job.hpp).

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sched.h>

#include "bdsm/config.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/rt/sync.hpp"

#if defined(__x86_64__)
#include <cpuid.h>
#endif

namespace bdsm::pools {

// ===========================================================================================================
// The duration counter
// ===========================================================================================================

/// What measures durations on this machine (the overview's table).
enum class CounterSource : std::uint8_t {
  none = 0,             ///< no usable counter: the pools count spins instead (the fallback)
  virtual_counter = 1,  ///< arm64's CNTVCT_EL0, at CNTFRQ_EL0
  tsc = 2,              ///< x86-64's time-stamp counter, invariant (CPUID, or the kernel's flags)
};

/// The counter now, in its ticks: CNTVCT_EL0 after an isb on arm64 (the isb keeps the read from running
/// ahead of the loads before it, as macOS's own mach_absolute_time does), rdtsc on x86-64, 0 elsewhere.
/// Durations only (the overview). A register read: no system call, nonblocking.
[[nodiscard]] inline std::uint64_t counter_now() noexcept BDSM_NONBLOCKING {
#if defined(__aarch64__)
  std::uint64_t v = 0;
  __asm__ __volatile__("isb\n\tmrs %0, cntvct_el0" : "=r"(v) : : "memory");
  return v;
#elif defined(__x86_64__)
  return __builtin_ia32_rdtsc();
#else
  return 0;
#endif
}

/// The counter on this machine (counter_info()): its source and rate. A plain value.
struct CounterInfo {
  CounterSource source = CounterSource::none;  ///< none: spin counts replace it
  double hz = 0.0;                             ///< ticks per second; 0 for none
};

namespace counter_detail {

/// Nanoseconds on CLOCK_MONOTONIC (the calibrations' reference). A clock call: off the audio thread.
[[nodiscard]] inline std::int64_t monotonic_ns() noexcept {
  timespec t{};
  clock_gettime(CLOCK_MONOTONIC, &t);
  return static_cast<std::int64_t>(t.tv_sec) * 1'000'000'000 + static_cast<std::int64_t>(t.tv_nsec);
}

/// The counter and CLOCK_MONOTONIC read together.
struct ClockPair {
  std::uint64_t ticks = 0;  ///< the counter (counter_now())
  std::int64_t ns = 0;      ///< the middle of the two clock reads around it
};

/// The counter between two reads of the clock, the closest pair of 16 tries: a thread that loses its core
/// between two reads (a loaded machine, a virtual one) would shift a single pair by all the time it was
/// away. Off the audio thread.
[[nodiscard]] inline ClockPair read_clock_pair() noexcept {
  ClockPair best;
  std::int64_t closest = 0;
  for (int i = 0; i < 16; ++i) {
    const std::int64_t before = monotonic_ns();
    const std::uint64_t ticks = counter_now();
    const std::int64_t after = monotonic_ns();
    if (i == 0 || after - before < closest) {
      closest = after - before;
      best = ClockPair{ticks, before + (after - before) / 2};
    }
  }
  return best;
}

/// The counter's rate against CLOCK_MONOTONIC over `ns` nanoseconds, busy: ticks per second. Off the
/// audio thread.
[[nodiscard]] inline double measured_hz(std::int64_t ns) noexcept {
  const ClockPair a = read_clock_pair();
  while (monotonic_ns() - a.ns < ns) {
  }
  const ClockPair b = read_clock_pair();
  return static_cast<double>(b.ticks - a.ticks) * 1e9 / static_cast<double>(b.ns - a.ns);
}

#if defined(__aarch64__)
/// CNTFRQ_EL0: the virtual counter's rate in Hz (0 if the register says nothing).
[[nodiscard]] inline std::uint64_t arm_counter_hz() noexcept {
  std::uint64_t f = 0;
  __asm__ __volatile__("mrs %0, cntfrq_el0" : "=r"(f));
  return f;
}
#endif

#if defined(__x86_64__)
/// The TSC runs at one rate in every power state (the P6 plan: CPUID's invariant-TSC bit, leaf
/// 0x80000007 EDX bit 8, or the kernel's constant_tsc and nonstop_tsc flags, which a hypervisor that
/// hides the bit may still set). Reads /proc/cpuinfo: off the audio thread.
[[nodiscard]] inline bool tsc_invariant() noexcept {
  unsigned a = 0, b = 0, c = 0, d = 0;
  if (__get_cpuid(0x80000000U, &a, &b, &c, &d) != 0 && a >= 0x80000007U &&
      __get_cpuid(0x80000007U, &a, &b, &c, &d) != 0 && (d & (1U << 8U)) != 0) {
    return true;
  }
#if defined(__linux__)
  std::FILE* f = std::fopen("/proc/cpuinfo", "r");
  if (f == nullptr) return false;
  char line[4096];
  bool constant = false, nonstop = false;
  while (std::fgets(line, sizeof line, f) != nullptr) {
    if (std::strncmp(line, "flags", 5) != 0) continue;
    constant = std::strstr(line, " constant_tsc") != nullptr;
    nonstop = std::strstr(line, " nonstop_tsc") != nullptr;
    break;
  }
  std::fclose(f);
  return constant && nonstop;
#else
  return false;
#endif
}
#endif

/// The counter on this machine, measured (counter_info() keeps it).
[[nodiscard]] inline CounterInfo probe_counter() noexcept {
  CounterInfo c;
#if defined(__aarch64__)
  const std::uint64_t hz = arm_counter_hz();
  if (hz != 0) {
    c.source = CounterSource::virtual_counter;
    c.hz = static_cast<double>(hz);
  }
#elif defined(__x86_64__)
  if (tsc_invariant()) {
    const double hz = measured_hz(10'000'000);  // the TSC's rate, over 10 ms
    if (hz > 1e6) {  // a rate the counter could have; anything else is a broken measurement
      c.source = CounterSource::tsc;
      c.hz = hz;
    }
  }
#endif
  return c;
}

/// Checks per second of a spin loop as the pools spin (an atomic load and a cpu_relax), over 2 ms of
/// CLOCK_MONOTONIC: the fallback's conversion. At least 1. Off the audio thread.
[[nodiscard]] inline double probe_spin_rate() noexcept {
  std::atomic<std::uint32_t> word{0};
  std::uint64_t spins = 0;
  const std::int64_t n0 = monotonic_ns();
  std::int64_t n1 = n0;
  while (n1 - n0 < 2'000'000) {
    for (int i = 0; i < 256; ++i) {
      if (word.load(std::memory_order_relaxed) != 0) ++spins;  // never: a check as a wait makes one
      rt::cpu_relax();
    }
    spins += 256;
    n1 = monotonic_ns();
  }
  const double rate = static_cast<double>(spins) * 1e9 / static_cast<double>(n1 - n0);
  return rate >= 1.0 ? rate : 1.0;
}

}  // namespace counter_detail

/// The counter on this machine, measured once per process at the first call (a function-local static:
/// a thread-safe initialization, which may wait on another thread's) and kept. Off the audio thread:
/// a pool reads it at its construction. On x86-64 the first call takes about 10 ms (the TSC's rate).
[[nodiscard]] inline CounterInfo counter_info() noexcept {
  static const CounterInfo info = counter_detail::probe_counter();
  return info;
}

/// The fallback's rate: checks per second of the pools' spin loop, measured once per process at the
/// first call (2 ms) and kept. Off the audio thread.
[[nodiscard]] inline double spin_rate() noexcept {
  static const double rate = counter_detail::probe_spin_rate();
  return rate;
}

// ===========================================================================================================
// The wait sites
// ===========================================================================================================

/// How a timed spin treats a wait, by its switch point (the overview's table).
enum class WaitSite : std::uint8_t {
  none = 0,    ///< not a wait on a claimed unit (wait_work), or not a wait at all: never timed
  sample = 1,  ///< a sample-scope wait (wait_count, wait_capture): the longest single wait is kept
  job = 2,     ///< the job-scope wait (wait_subblock): the excess over participant 0's busy time is kept
};

/// The site of switch point `s`. The switch has no default: a switch point that the job code adds fails
/// the build (-Wswitch, an error under BDSM_WERROR) until it is classified here.
[[nodiscard]] constexpr WaitSite wait_site(rt::Switch s) noexcept {
  switch (s) {
    case rt::Switch::wait_count:
    case rt::Switch::wait_capture:
      return WaitSite::sample;
    case rt::Switch::wait_subblock:
      return WaitSite::job;
    case rt::Switch::wait_work:  // for whatever there may be to do: nobody's unit
    case rt::Switch::claim_unit:
    case rt::Switch::claim_subblock:
    case rt::Switch::unit_begin:
    case rt::Switch::unit_end:
      return WaitSite::none;
  }
  return WaitSite::none;
}

/// The ticks from one read of the counter to a later one on the same thread; 0 if the later one reads
/// lower. A thread that moves between two reads to a core whose counter runs a few ticks behind (a
/// virtual machine's TSC) would otherwise give a difference that wraps to centuries: a stall that never
/// was, or a spin cap passed at once.
[[nodiscard]] constexpr std::uint64_t ticks_between(std::uint64_t from,
                                                    std::uint64_t to) noexcept BDSM_NONBLOCKING {
  return to > from ? to - from : 0;
}

// ===========================================================================================================
// WaitClock: one participant's record of its units and waits
// ===========================================================================================================

/// How old a block may get before a real-time worker gives its class up (the overview: no wait without an
/// end). A worker's own, written on its thread, but for `after`, `gave_up` and `bit`, which its pool sets
/// before the thread starts.
struct ClassBound {
  /// The age: counter ticks since the block's start, or in the fallback spins in the block's long waits. 0:
  /// no bound, which is the caller's and an ordinary worker's.
  std::uint64_t after = 0;
  /// The counter at the start of the block that the worker is in; in the fallback, its spins there so far.
  std::uint64_t start = 0;
  std::atomic<std::uint64_t>* gave_up = nullptr;  ///< the pool's mask of the workers without their class
  std::uint64_t bit = 0;                          ///< this worker's bit there
  bool out = false;  ///< it has given its class up in this block, and claims nothing more in it
};

/// How long a participant waits in vain for something to do before it goes (the overview: nobody waits in
/// vain for long). Its own, as its ClassBound is; `most` is set before any job, `spared` on its thread before
/// each job.
struct Patience {
  std::uint64_t most = 0;  ///< so long may one such wait last [ticks]; 0: as long as it takes
  bool spared = false;     ///< the job that it is in goes ahead, and can spare it
  bool over = false;       ///< it has waited so long in this block, and waits for work no more in it
};

/// One participant's record for its pool's current block (the overview): the units it began and, for
/// participant 0, its timed waits. JobCall::wait_ctx points to it: a block pool hands each participant
/// its own (block_pool.hpp's ParticipantRecord holds it). The two flags are the pool's, set before any
/// job runs and never changed while one does; the counts are their owner's, relaxed, reset by the owner
/// for each block (participant 0's by begin_block, on the caller), and read by the caller after the
/// block's end. Durations are in the pool's ticks: counter ticks, or spins where spin_clock is set. The
/// record holds the participant's bound and its patience too. Not padded: an owner keeps it on a granule of
/// its own (ParticipantRecord does), or shares a line it alone writes.
struct WaitClock {
  bool timed = false;       ///< its waits are timed: participant 0's record (the pool sets it)
  bool spin_clock = false;  ///< durations in spins (the fallback), not counter ticks (the pool sets it)
  std::atomic<std::uint32_t> units{0};  ///< units begun in the block (every participant)
  std::atomic<std::uint32_t> waits{0};  ///< timed waits in the block: those that outlasted the lazy checks
  std::atomic<std::uint64_t> sample_longest{0};  ///< the longest single sample-scope wait, ticks
  std::atomic<std::uint64_t> job_excess{0};      ///< the largest job-scope excess of any job in it, ticks
  std::atomic<std::uint64_t> total{0};           ///< every timed wait in it, ticks (reported only)
  ClassBound bound;   ///< a real-time worker's: when it gives its class up; without one for all others
  Patience patience;  ///< when it goes home; without an end where the pool sets none

  /// For a new block: the counts at zero, the participant in its class and with all its patience (its owner,
  /// between blocks or before its first job).
  void reset() noexcept BDSM_NONBLOCKING {
    bound.out = patience.over = false;
    units.store(0, std::memory_order_relaxed);
    waits.store(0, std::memory_order_relaxed);
    sample_longest.store(0, std::memory_order_relaxed);
    job_excess.store(0, std::memory_order_relaxed);
    total.store(0, std::memory_order_relaxed);
  }
};

// ===========================================================================================================
// The timed spin
// ===========================================================================================================

/// The checks a wait makes before it reads the counter: 64 (the overview's lazy timing; provisional,
/// the P6 plan's question 11(b), measured by bdsm_pool_bench at 16, 64 and 256).
inline constexpr std::uint32_t kLazyChecks = 64;
/// The spins between two looks at the counter in a worker's wait, for the block's age and for the wait's own:
/// 1,024, some 10 to 40 us of cpu_relax.
inline constexpr std::uint32_t kAgeEvery = 1024;
/// How long a worker that has given its class up waits before it gives it up again [s], in case somebody has
/// given it back meanwhile.
inline constexpr double kGiveUpAgainS = 0.1;

/// The production counter: counter_now(). A test's counter (one that counts its reads) has the same
/// static now().
struct HardwareCounter {
  /// The counter now (counter_now()).
  [[nodiscard]] static std::uint64_t now() noexcept BDSM_NONBLOCKING { return counter_now(); }
};

/// SpinWait's spin with participant 0's waits timed (the overview). Counter: where the time comes from
/// (HardwareCounter; tests count the reads with their own); Lazy: the checks before a wait reads it. A
/// participant constructs one per job from JobCall::wait_ctx, its WaitClock (null: nothing is counted or
/// timed, and it is SpinWait); called only from the job code's nonblocking functions, on that
/// participant's thread.
template <class Counter = HardwareCounter, std::uint32_t Lazy = kLazyChecks>
class BasicTimedSpin {
 public:
  static constexpr bool kSerial = false;        ///< any number of participants
  static constexpr bool kRealtime = true;       ///< no blocking call: the real-time pool's policy
  static constexpr std::uint32_t kLazy = Lazy;  ///< the checks before a wait reads the counter

  /// The participant's record (null: none). Participant 0's record is timed: the job's start is read
  /// here, as the participant enters the job (the overview's busy time); no other read is made.
  explicit BasicTimedSpin(void* wait_ctx) noexcept : clock_(static_cast<WaitClock*>(wait_ctx)) {
    if (clock_ != nullptr && clock_->timed && !clock_->spin_clock) job_start_ = Counter::now();
  }

  /// Claim, as SpinWait has it; but whoever has given its class up, or whose patience is over, is to leave
  /// the job (the overview), if it can.
  [[nodiscard]] rt::ClaimAdvice before_claim(const rt::SwitchPoint& /*at*/) noexcept BDSM_NONBLOCKING {
    const bool leave = clock_ != nullptr && (clock_->bound.out || clock_->patience.over);
    return leave ? rt::ClaimAdvice::leave : rt::ClaimAdvice::claim;
  }

  /// At a unit's start, one more unit in the record (its owner's relaxed load and store).
  void unit_boundary(const rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    if (clock_ == nullptr || at.what != rt::Switch::unit_begin) return;
    bump(clock_->units);
  }

  /// Spins until done() holds, a cpu_relax between checks, as SpinWait does; done() makes the acquire
  /// loads (R7). A wait still unmet after Lazy checks, at a timed site on participant 0, is timed from
  /// then until it ends; a real-time worker's looks at the age of its block from then on, and one at
  /// wait_work returns without done() when the participant's patience is over, if its job can spare it (the
  /// overview).
  template <class Done>
  void wait_for(const rt::SwitchPoint& at, Done&& done,
                rt::Progress& /*progress*/) noexcept BDSM_NONBLOCKING {
    // 1. The lazy checks: a wait met within them reads no counter and costs what SpinWait's does.
    for (std::uint32_t i = 0; i < Lazy; ++i) {
      if (done()) return;
      rt::cpu_relax();
    }
    // 2. An untimed wait (a worker's, or a site that is not a wait on a claimed unit): SpinWait's spin, with
    //    a bound where the participant has one.
    const WaitSite site = wait_site(at.what);
    if (clock_ == nullptr || !clock_->timed || at.participant != 0 || site == WaitSite::none) {
      const bool may_go = clock_ != nullptr && at.what == rt::Switch::wait_work && clock_->patience.spared &&
                          clock_->patience.most > 0;
      if (may_go || (clock_ != nullptr && clock_->bound.after > 0)) {
        spin_to_an_end(done, may_go);
      } else {
        while (!done()) rt::cpu_relax();
      }
      return;
    }
    // 3. Timed: in spins (the fallback), or between two counter reads.
    if (clock_->spin_clock) {
      std::uint64_t spins = 0;
      while (!done()) {
        rt::cpu_relax();
        ++spins;
      }
      record(site, spins, 0);
      return;
    }
    const std::uint64_t t0 = Counter::now();
    while (!done()) rt::cpu_relax();
    record(site, ticks_between(t0, Counter::now()), t0);
  }

  /// Nothing: a spinning waiter sees the store itself (SpinWait's).
  void signal(rt::Progress& /*progress*/) noexcept BDSM_NONBLOCKING {}

  /// The spin hint (rt::cpu_relax).
  void relax() noexcept BDSM_NONBLOCKING { rt::cpu_relax(); }

 private:
  /// The wait of a participant with a bound, or (`may_go`) with a patience: SpinWait's spin, with a look at
  /// the counter at once and then every kAgeEvery spins. When its patience is over it returns, without
  /// done(), and so does every later wait of this kind in the block, at once. It does so too in a block that
  /// is too old: whoever can go need not give its class up, for a parked thread holds no core. If it cannot
  /// go, it waits on as an ordinary thread then.
  template <class Done>
  void spin_to_an_end(Done& done, bool may_go) noexcept BDSM_NONBLOCKING {
    ClassBound& bound = clock_->bound;
    bool old = bound.out;  // it has given its class up in this block before: what the counter says is idle
    const std::uint64_t began = old || clock_->spin_clock ? 0 : Counter::now();
    std::uint64_t now = began, waited = 0;
    for (;;) {
      old = old || too_old(*clock_, now);
      if (may_go && (old || clock_->patience.over || waited > clock_->patience.most)) {
        clock_->patience.over = true;
        return;
      }
      if (old) break;
      for (std::uint32_t i = 0; i < kAgeEvery; ++i) {
        if (done()) return;
        rt::cpu_relax();
      }
      if (clock_->spin_clock) {
        bound.start += kAgeEvery;
        waited += kAgeEvery;
      } else {
        now = Counter::now();
        waited = ticks_between(began, now);
      }
    }
    wait_out_of_class(done);
  }

  /// `clock`'s block is older at `now` (the counter; not read in the fallback) than its worker's bound. Never
  /// so without a bound.
  [[nodiscard]] static bool too_old(const WaitClock& clock, std::uint64_t now) noexcept BDSM_NONBLOCKING {
    const ClassBound& bound = clock.bound;
    if (bound.after == 0) return false;
    return (clock.spin_clock ? bound.start : ticks_between(bound.start, now)) > bound.after;
  }

  BDSM_POOLS_ESCAPE_BEGIN
  /// The rest of a wait in a block that is too old (the overview; a named escape of the real-time path, in a
  /// block that is lost): the class given up, first of all and again every kGiveUpAgainS, and a yield between
  /// two looks. The pool's mask only after the class has gone: block_pool.hpp's apply_caller_class clears a
  /// worker's bit before it gives the class, so the two can meet in any order and the bit is never clear
  /// while the class is gone for good.
  template <class Done>
  BDSM_NOINLINE void wait_out_of_class(Done& done) noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const RealtimeOff off{};
    ClassBound& bound = clock_->bound;
    for (;;) {
      (void)leave_realtime();
      bound.gave_up->fetch_or(bound.bit, std::memory_order_release);
      bound.out = true;
      const std::int64_t until =
          counter_detail::monotonic_ns() + static_cast<std::int64_t>(kGiveUpAgainS * 1e9);
      while (counter_detail::monotonic_ns() < until) {
        if (done()) return;
        sched_yield();
      }
    }
  }
  BDSM_POOLS_ESCAPE_END

  /// One more in a count its owner alone writes (a relaxed load and store: no read-modify-write).
  template <class T>
  static void bump(std::atomic<T>& n) noexcept BDSM_NONBLOCKING {
    n.store(static_cast<T>(n.load(std::memory_order_relaxed) + 1), std::memory_order_relaxed);
  }
  /// `n` raised to `v` if `v` is larger (its owner alone writes it).
  static void raise_to(std::atomic<std::uint64_t>& n, std::uint64_t v) noexcept BDSM_NONBLOCKING {
    if (v > n.load(std::memory_order_relaxed)) n.store(v, std::memory_order_relaxed);
  }

  /// A timed wait of `ticks` at `site`, whose timing began at `t0` (counter ticks; 0 in the fallback):
  /// counted, added to the total, and kept as the site's measure (the overview's table).
  void record(WaitSite site, std::uint64_t ticks, std::uint64_t t0) noexcept BDSM_NONBLOCKING {
    bump(clock_->waits);
    clock_->total.store(clock_->total.load(std::memory_order_relaxed) + ticks, std::memory_order_relaxed);
    if (site == WaitSite::sample) {
      raise_to(clock_->sample_longest, ticks);
      sample_waited_ += ticks;  // not busy time: the job-scope excess subtracts it
      return;
    }
    // The job scope: the wait less participant 0's busy time in the job so far (the time since the job's
    // start less its timed sample-scope waits). The fallback has no start: no excess is kept there.
    if (clock_->spin_clock) return;
    const std::uint64_t since = ticks_between(job_start_, t0);
    const std::uint64_t busy = since > sample_waited_ ? since - sample_waited_ : 0;
    raise_to(clock_->job_excess, ticks > busy ? ticks - busy : 0);
  }

  WaitClock* clock_;                 ///< the participant's record; null: nothing counted or timed
  std::uint64_t job_start_ = 0;      ///< participant 0: the counter as it entered the job
  std::uint64_t sample_waited_ = 0;  ///< participant 0: this job's timed sample-scope waits, ticks
};

/// The real-time pool's policy: the hardware counter, 64 lazy checks.
using TimedSpin = BasicTimedSpin<>;
static_assert(rt::WaitPolicy<TimedSpin>);
static_assert(TimedSpin::kRealtime && !TimedSpin::kSerial);

}  // namespace bdsm::pools
