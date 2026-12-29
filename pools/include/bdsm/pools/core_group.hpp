#pragma once
// -- Pools / CoreGroups: which of the fast cores' groups a thread is on, for work that comes again ----------
// OBJECT:    the groups of a machine's fast cores that have a cache each, by the numbers of its CPUs
//            (CoreGroups), and the CPU that the calling thread runs on now (current_cpu()).
// INVARIANT: a group is one of 0 .. count() - 1, whatever the system says; 0 if there is only one, or nobody
//            can tell. here() and current_cpu() may be called from an audio thread: they neither block nor
//            enter the kernel.
// ENFORCED:  structural (of() keeps its answer in range); test: test_pool_platform.cpp ("core groups"), and
//            test_block_pool.cpp (that a pool says to each participant where it is); static:
//            BDSM_NONBLOCKING.
// SEE:       topology.hpp (the counts, read once off the audio thread); block_pool.hpp (who asks here, for
//            every job that a thread takes part in); core's rt/list_job.hpp, "Two ends" (what the answer is
//            for); ADR-0003 3.7 (what it costs to hand data from one group to the other).
//
// The fast cores of an Apple silicon Mac share their L2 cache in groups: an M2 Pro has two groups of four
// cores with 16 MB each. What a thread has read stays near its own group, and a thread on the other group
// has to fetch it anew. So whoever gives out work that comes again with the same numbers does well to give it
// to the group that had it last time. For that one has to know where a thread is; macOS lets nobody choose.
//
// The system numbers its CPUs from 0: the slow cores first, if there are any, then the groups of fast ones,
// one behind the other. On an M2 Pro:
//
//   CPU     0 1 2 3   4 5 6 7   8 9 10 11
//           slow      group 0   group 1
//
// A thread on a slow core counts as one of group 0. The order of the numbers is what macOS does (powermetrics
// lists them so), and not what it promises; on a Mac of two chips (an Ultra) nobody has looked yet. If a
// machine counts otherwise the answers are wrong. That costs time and nothing else: nothing but speed may
// hang on them.
//
// Where all CPUs are alike to a pool, as on Linux (topology.hpp), there is one group, and nobody asks the
// system.

#include <algorithm>
#include <cstddef>

#include "bdsm/config.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/topology.hpp"

#if defined(__APPLE__)
#include <pthread.h>
#elif defined(__linux__)
#include <sched.h>
#endif

namespace bdsm::pools {

BDSM_POOLS_ESCAPE_BEGIN
/// The number of the CPU that the calling thread runs on now, or -1 if the system does not say. It may be on
/// another one a moment later. A register is read on Apple silicon; on Linux memory that the kernel shows to
/// every process (the vDSO).
[[nodiscard]] inline int current_cpu() noexcept BDSM_NONBLOCKING {
#if defined(__APPLE__)
  std::size_t cpu = 0;
  return pthread_cpu_number_np(&cpu) == 0 ? static_cast<int>(cpu) : -1;
#elif defined(__linux__)
  return sched_getcpu();
#else
  return -1;
#endif
}
BDSM_POOLS_ESCAPE_END

/// The groups of a machine's fast cores (the overview). A plain value: made off the audio thread, from the
/// topology that was read there.
class CoreGroups {
 public:
  /// One group: for whoever has not asked the system.
  constexpr CoreGroups() noexcept = default;
  /// Those of a machine.
  constexpr explicit CoreGroups(const Topology& t) noexcept
      : slow_(t.levels > 1 ? t.usable_cpus - t.performance_cores : 0),
        cores_(t.cluster_cores),
        count_((t.performance_cores + t.cluster_cores - 1) / t.cluster_cores) {}

  /// How many there are, at least 1.
  [[nodiscard]] constexpr int count() const noexcept BDSM_NONBLOCKING { return count_; }
  /// The group of CPU `cpu`, 0 .. count() - 1: 0 for a slow core and for a CPU that nobody knows (-1).
  [[nodiscard]] constexpr int of(int cpu) const noexcept BDSM_NONBLOCKING {
    return cpu < slow_ ? 0 : std::min((cpu - slow_) / cores_, count_ - 1);
  }
  /// The group that the calling thread is on now.
  [[nodiscard]] int here() const noexcept BDSM_NONBLOCKING { return count_ > 1 ? of(current_cpu()) : 0; }

 private:
  int slow_ = 0;   ///< so many CPUs come before the first fast one
  int cores_ = 1;  ///< of a group
  int count_ = 1;  ///< groups
};

}  // namespace bdsm::pools
