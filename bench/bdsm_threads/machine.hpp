#pragma once
// -- Bench / bdsm_threads: the machine a number was measured on ---------------------------------------------
// OBJECT:    what the threaded runner reads of the machine beside its numbers: a counter for durations, the
//            clock a core runs at, the 1-minute load, the process's CPU time, the CPU a thread runs on and
//            the group of cores that CPU is in; and an audio thread as a host makes one: its class, and a
//            sleep until its next block.
// INVARIANT: nothing here judges or adapts: every value is read and reported. A value the system does not
//            give reads as absent (a CPU of -1, a load of -1), never as a guess.
// ENFORCED:  test: ctest's bdsm_threads_smoke builds and runs it on every CI platform; review: its numbers
// are
//            report only.
// SEE:       crew.hpp (the participants), main.cpp (the runs); pools/include/bdsm/pools/{thread_class.hpp,
//            topology.hpp, timed_spin.hpp} (the classes, the core counts and the counter read here);
//            ADR-0003 3.7 (what placement and class do to these numbers).
//
// Why the CPU matters. An Apple silicon Mac has groups of cores that share an L2 cache: on an M2 Pro one of
// four efficiency cores and two of four performance cores. A job whose participants all run in one group
// hands its cache lines over about three times faster than one that spans two (ADR-0003 3.7), and an
// efficiency core takes about three times as long over the same work, so a run's time says little without
// where its threads ran. The system tells a thread its CPU's index (pthread_cpu_number_np, a register read).
// The indices follow powermetrics' order: the efficiency cores first, then the performance groups.
//
// Why the clock matters. A core runs faster while fewer of the cores around it are busy: an M2 Pro's
// performance cores were read at 3.39 GHz with little else running, and at 3.24 with four or more of them
// busy. So the same code can take 5% longer at four participants than at one through no fault of its own, and
// a speed-up read off two times holds that loss. A run's report gives the clock beside its times, so that
// they can be compared in cycles as well.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <pthread.h>
#include <stdlib.h>  // getloadavg (BSD and glibc)
#include <string>
#include <sys/resource.h>
#include <thread>

#if defined(__APPLE__)
#include <mach/mach_time.h>
#elif defined(__linux__)
#include <sched.h>
#endif

#include "bdsm/config.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/pools/topology.hpp"

namespace bdsmbench {

// ===========================================================================================================
// Time, load, CPU time
// ===========================================================================================================

/// The pools' duration counter (timed_spin.hpp), in microseconds; steady_clock where the machine has none
/// that may be used. One per process, made off the audio thread (its first use probes the counter).
class Stopwatch {
 public:
  Stopwatch() noexcept {
    const bdsm::pools::CounterInfo c = bdsm::pools::counter_info();
    counter_ = c.source != bdsm::pools::CounterSource::none;
    us_per_tick_ = counter_ ? 1e6 / c.hz : 1e-3;
  }
  /// The counter now, in its ticks.
  [[nodiscard]] std::uint64_t now() const noexcept BDSM_NONBLOCKING {
    return counter_ ? bdsm::pools::counter_now() : clock_ns();
  }
  /// The microseconds from tick a to tick b (0 if b is not after a: two cores' reads may cross).
  [[nodiscard]] double us(std::uint64_t a, std::uint64_t b) const noexcept BDSM_NONBLOCKING {
    return b > a ? static_cast<double>(b - a) * us_per_tick_ : 0.0;
  }
  /// One tick, in microseconds: the shortest duration it can tell from none.
  [[nodiscard]] double resolution_us() const noexcept { return us_per_tick_; }

 private:
  BDSM_POOLS_ESCAPE_BEGIN
  /// steady_clock's nanoseconds: a vDSO read, no lock, though the library does not say so.
  static std::uint64_t clock_ns() noexcept BDSM_NONBLOCKING {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
  }
  BDSM_POOLS_ESCAPE_END

  bool counter_ = false;      ///< the pools' counter serves (else steady_clock)
  double us_per_tick_ = 0.0;  ///< microseconds per tick of whichever serves
};

/// The process's stopwatch.
[[nodiscard]] inline const Stopwatch& stopwatch() noexcept {
  static const Stopwatch w;
  return w;
}

/// The cycles core_clock_us() lasts: a chain of instructions that each wait for the one before, a cycle each.
inline constexpr int kClockChain = 8192;

/// How long the calling thread's core takes over kClockChain cycles, in microseconds (2.5 at 3.3 GHz), so
/// that kClockChain over it is the core's clock in MHz (the overview). 0 where no such instruction is known
/// here.
[[nodiscard]] inline double core_clock_us(const Stopwatch& watch) noexcept BDSM_NONBLOCKING {
#if defined(__aarch64__) || defined(__x86_64__)
  std::uint64_t x = 1;
  const std::uint64_t y = 0x5bd1e995;
  const std::uint64_t t0 = watch.now();
  for (int i = 0; i < kClockChain / 8; ++i)
#if defined(__aarch64__)
    __asm__ __volatile__(
        "eor %0, %0, %1\n\teor %0, %0, %1\n\teor %0, %0, %1\n\teor %0, %0, %1\n\t"
        "eor %0, %0, %1\n\teor %0, %0, %1\n\teor %0, %0, %1\n\teor %0, %0, %1"
        : "+r"(x)
        : "r"(y));
#else
    __asm__ __volatile__(
        "xorq %1, %0\n\txorq %1, %0\n\txorq %1, %0\n\txorq %1, %0\n\t"
        "xorq %1, %0\n\txorq %1, %0\n\txorq %1, %0\n\txorq %1, %0"
        : "+r"(x)
        : "r"(y)
        : "cc");
#endif
  return watch.us(t0, watch.now());
#else
  (void)watch;
  return 0.0;
#endif
}

/// The 1-minute load average, -1 if the system does not say.
[[nodiscard]] inline double load_1m() noexcept {
  double load[1] = {-1.0};
  return getloadavg(load, 1) == 1 ? load[0] : -1.0;
}

/// The CPU time every thread of this process has used so far, in seconds (user and system).
[[nodiscard]] inline double process_cpu_s() noexcept {
  rusage u{};
  if (getrusage(RUSAGE_SELF, &u) != 0) return 0.0;
  const auto s = [](const timeval& t) {
    return static_cast<double>(t.tv_sec) + 1e-6 * static_cast<double>(t.tv_usec);
  };
  return s(u.ru_utime) + s(u.ru_stime);
}

// ===========================================================================================================
// Where a thread runs
// ===========================================================================================================

/// The CPUs a report tells apart: more than any machine this runs on has.
inline constexpr int kCpus = 256;
/// The most groups of cores told apart: the efficiency cores and seven groups of performance cores.
inline constexpr int kGroups = 8;

BDSM_POOLS_ESCAPE_BEGIN
/// The CPU the calling thread runs on now (0 .. kCpus - 1), or -1 where the system does not say. A register
/// read on Apple silicon, the vDSO on Linux.
[[nodiscard]] inline int cpu_now() noexcept BDSM_NONBLOCKING {
  int cpu = -1;
#if defined(__APPLE__)
  std::size_t n = 0;
  if (pthread_cpu_number_np(&n) == 0) cpu = static_cast<int>(n);
#elif defined(__linux__)
  cpu = sched_getcpu();
#endif
  return cpu >= 0 && cpu < kCpus ? cpu : -1;
}
BDSM_POOLS_ESCAPE_END

/// The machine's cores in groups that share a cache: group 0 the efficiency cores (none on a machine of one
/// tier), then the performance groups in index order.
class Cores {
 public:
  Cores() noexcept : topology_(bdsm::pools::read_topology()) {
    efficiency_ = topology_.levels > 1 ? topology_.usable_cpus - topology_.performance_cores : 0;
  }
  /// CPU `cpu`'s group: 0 for an efficiency core, 1 .. for the performance groups; -1 for an unknown CPU.
  [[nodiscard]] int group(int cpu) const noexcept {
    if (cpu < 0) return -1;
    if (cpu < efficiency_) return 0;
    return std::min(1 + (cpu - efficiency_) / topology_.cluster_cores, kGroups - 1);
  }
  /// The machine in words, for a report's head.
  [[nodiscard]] std::string text() const {
    std::string s = std::to_string(topology_.usable_cpus) + " CPUs";
    if (efficiency_ > 0)
      s += ": " + std::to_string(efficiency_) + " efficiency, " +
           std::to_string(topology_.performance_cores) + " performance in groups of " +
           std::to_string(topology_.cluster_cores);
    return s;
  }
  [[nodiscard]] const bdsm::pools::Topology& topology() const noexcept { return topology_; }

 private:
  bdsm::pools::Topology topology_;  ///< the counts the system gives
  int efficiency_ = 0;              ///< the CPUs below the performance cores' indices
};

/// This machine's.
[[nodiscard]] inline const Cores& cores() noexcept {
  static const Cores c;
  return c;
}

// ===========================================================================================================
// A host's audio thread
// ===========================================================================================================

/// The class of a host's audio thread whose blocks come every `period_s` seconds: on macOS a time constraint
/// of the period, half of it computation; on Linux SCHED_FIFO at priority 1 (as tests/cpp/pool_bench.cpp).
[[nodiscard]] inline bdsm::pools::CallerClass audio_class(double period_s) noexcept {
  bdsm::pools::CallerClass c;
  c.cls = bdsm::pools::ThreadClass::realtime;
  const std::uint32_t t = bdsm::pools::mach_ticks(period_s, bdsm::pools::mach_timebase());
  c.constraint = bdsm::pools::TimeConstraint{t, t / 2, t};
#if defined(__linux__)
  c.policy = SCHED_FIFO;
#endif
  c.priority = 1;
  return c;
}

/// Gives the calling thread class `c`; false where the system refused it (Linux without the privilege).
[[nodiscard]] inline bool take_class(const bdsm::pools::CallerClass& c) noexcept {
#if defined(__APPLE__)
  return bdsm::pools::declare_own_time_constraint(bdsm::pools::clamp_time_constraint(c.constraint)) ==
         bdsm::Status::ok;
#else
  return bdsm::pools::set_fifo(pthread_self(), c.policy, c.priority) == bdsm::Status::ok;
#endif
}

/// The clock an audio thread's blocks are due by: mach_absolute_time's ticks on macOS (the clock of the
/// workgroups' intervals too), steady_clock's nanoseconds elsewhere.
[[nodiscard]] inline std::uint64_t due_now() noexcept {
#if defined(__APPLE__)
  return mach_absolute_time();
#else
  return static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch() /
                                    std::chrono::nanoseconds(1));
#endif
}
/// `seconds` in due_now()'s ticks.
[[nodiscard]] inline std::uint64_t due_ticks(double seconds) noexcept {
#if defined(__APPLE__)
  return bdsm::pools::mach_ticks(seconds, bdsm::pools::mach_timebase());
#else
  return static_cast<std::uint64_t>(seconds * 1e9);
#endif
}
/// Sleeps until due_now() reaches `due`, as a host's audio thread waits for its device.
inline void sleep_until(std::uint64_t due) noexcept {
#if defined(__APPLE__)
  mach_wait_until(due);
#else
  std::this_thread::sleep_until(
      std::chrono::steady_clock::time_point(std::chrono::duration_cast<std::chrono::steady_clock::duration>(
          std::chrono::nanoseconds(static_cast<std::int64_t>(due)))));
#endif
}

}  // namespace bdsmbench
