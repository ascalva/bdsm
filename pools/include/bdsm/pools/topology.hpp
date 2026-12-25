#pragma once
// -- Pools / Topology: the machine's core tiers and the CPUs a pool may use, read off the audio thread ------
// OBJECT:    Topology, the counts a pool sizes itself by: the core tiers (performance levels), the
//            cores of the fastest tier, the cores of one of its clusters (the cores that share an L2
//            cache), and the CPUs this thread may run on; read_topology(), which reads them from the
//            system (macOS: sysctl by name; Linux: the calling thread's affinity mask), and the two
//            pure rules it applies (topology_from_keys, topology_from_cpus), which tests drive too.
// INVARIANT: 1 <= levels; 1 <= cluster_cores <= performance_cores <= usable_cpus; tiers are read by
//            index (level 0, the fastest by sysctl's definition), never by name; a key that is
//            missing or out of range gives its fallback, and from_sysctl is true only when all three
//            performance-level keys were read; nothing here runs on the audio thread.
// ENFORCED:  structural: every count is clamped into its range before it is stored; test:
//            test_pool_platform.cpp's "topology: each key's rule and fallback, level 0 by index (a
//            fake sysctl)" (the 3-vCPU VM's missing keys, values out of range, and a reader that
//            fails the test if a tier is ever read by name or above level 0) and "topology:
//            read_topology() on this machine, against the system's own answers"; convention: off
//            the audio thread (sysctl and sched_getaffinity are system calls; read_topology is not
//            nonblocking, so -Wfunction-effects rejects a call from a nonblocking function).
// SEE:       ADR-0003 5.5 (the caps: one performance cluster, a core left to the host, never
//            efficiency cores) and 5.2's P6 note of 2026-12-20, item (g) (performance level 0, read
//            by index); 5.6 (Linux's SCHED_FIFO pool, which the usable CPUs cap); 5.7 (bdsmrender's
//            default, one performance cluster).
//
// What a pool needs to know about the machine, and why each count is read the way it is.
//
// Apple silicon has tiers of cores: on an M2 Pro, 8 performance cores in two clusters of 4 (each
// cluster shares one L2 cache) and 4 efficiency cores. ADR-0003 5.5 caps a real-time pool at one
// performance cluster (fork-joins across clusters cost about 3 times as much) and keeps workers off
// efficiency cores; bdsmrender's default is one performance cluster too (5.7). macOS describes the
// tiers through sysctl:
//
//   key                          meaning                                       here (M2 Pro)
//   hw.nperflevels               the number of core types                       2
//   hw.perflevel0.physicalcpu    the cores of level 0, the fastest type         8
//   hw.perflevel0.cpusperl2      the cores sharing one L2 cache at level 0      4
//   hw.ncpu                      every CPU                                      12
//
// Level 0 is the fastest tier by sysctl's definition ("Lower values of N indicate higher-performance
// core types"), so the pools read level 0 by its index and never by its name: M5 Pro and Max call
// their two tiers "super" and "performance" and have no efficiency cores, so a reading by name would
// break there (the P6 note's item (g)). Nothing here reads level 1 or any tier's name.
//
// The fallbacks. A key can be missing: a macOS virtual machine, such as CI's 3-vCPU runner, may
// report no performance levels. Each count then falls back on its own:
//
//   count               read from                    fallback when missing or out of range
//   usable_cpus         hw.ncpu                      1
//   levels              hw.nperflevels               1 (one tier)
//   performance_cores   hw.perflevel0.physicalcpu    usable_cpus (every CPU is a performance core)
//   cluster_cores       hw.perflevel0.cpusperl2      performance_cores (one cluster)
//
// and from_sysctl says whether all three performance-level keys were read, so a report can say that
// the counts are a virtual machine's guesses. macOS has no CPU affinity on Apple silicon, so every CPU
// is usable.
//
// Linux has no performance levels a pool reads (CI's Linux is x86-64 virtual machines). There the
// count that matters is the CPUs this thread may run on: sched_getaffinity's mask, which cpusets and
// taskset narrow, and which a thread passes on to the threads it creates. The P6 plan caps a
// SCHED_FIFO pool (ADR-0003 5.6's Linux pool) at the usable CPUs less one (its step P6.2), since more
// spinning real-time participants than usable CPUs livelock, and hardware_concurrency() counts CPUs
// the thread may not use. Every count is then that one: one level, every usable CPU a performance
// core, one cluster.
//
// Not here: the caps themselves (the front ends': ADR-0003 5.5's "a core left to the host", the
// workgroup's width, the process-wide budget); the workers' scheduling class.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "bdsm/config.hpp"

#if defined(__APPLE__)
#include <sys/sysctl.h>
#include <sys/types.h>
#elif defined(__linux__)
#include <sched.h>
#include <unistd.h>
#else
#include <unistd.h>
#endif

namespace bdsm::pools {

// ===========================================================================================================
// Topology
// ===========================================================================================================

/// The machine as a pool sizes itself by: counts of tiers, cores and CPUs, each at least 1, and
/// cluster_cores <= performance_cores <= usable_cpus. A plain value, read once off the audio thread
/// (read_topology) and copied freely.
struct Topology {
  int levels = 1;             ///< the core tiers (hw.nperflevels); 1 when the key is missing, and on Linux
  int performance_cores = 1;  ///< the cores of tier 0, the fastest (hw.perflevel0.physicalcpu)
  int cluster_cores = 1;      ///< the tier-0 cores that share one L2 cache (hw.perflevel0.cpusperl2)
  int usable_cpus = 1;        ///< the CPUs this thread may run on (macOS: hw.ncpu; Linux: its affinity)
  bool from_sysctl = false;   ///< all three performance-level keys were read (false: fallbacks, a VM)
};

/// The largest count any field holds: far above any machine this runs on, and small enough that a
/// sum of counts stays an int.
inline constexpr int kMaxTopologyCount = 4096;

// ===========================================================================================================
// The rules, pure (tests drive them with keys of their own)
// ===========================================================================================================

/// A count read from the system, clamped to 1 .. kMaxTopologyCount, or `fallback` when it was not
/// read (`read` false) or is below 1.
[[nodiscard]] constexpr int topology_count(bool read, long long value, int fallback) noexcept {
  if (!read || value < 1) return fallback;
  return value > kMaxTopologyCount ? kMaxTopologyCount : static_cast<int>(value);
}

/// macOS's rule (the overview's table): the topology from integer keys read by name. `read(name,
/// value)` returns true and the key's value, or false when the key is missing; it is asked for
/// hw.ncpu, hw.nperflevels, hw.perflevel0.physicalcpu and hw.perflevel0.cpusperl2 only. Each count
/// falls back on its own, and the result keeps Topology's ordering (a performance tier larger than
/// the machine is cut to the machine, a cluster larger than its tier to the tier).
template <class Read>
[[nodiscard]] Topology topology_from_keys(Read&& read) noexcept {
  Topology t;
  long long v = 0;
  // 1. Every CPU (macOS has no affinity on Apple silicon, so every one is usable).
  bool ok = read("hw.ncpu", v);
  t.usable_cpus = topology_count(ok, v, 1);
  // 2. The tiers, and tier 0 by its index: the fastest, whatever its name.
  ok = read("hw.nperflevels", v);
  const bool have_levels = ok && v >= 1;
  t.levels = topology_count(ok, v, 1);
  ok = read("hw.perflevel0.physicalcpu", v);
  const bool have_cores = ok && v >= 1;
  t.performance_cores = std::min(topology_count(ok, v, t.usable_cpus), t.usable_cpus);
  // 3. One cluster of tier 0: the cores that share its L2 cache (4 on an M2 Pro, 6 on an M4 Max).
  ok = read("hw.perflevel0.cpusperl2", v);
  const bool have_cluster = ok && v >= 1;
  t.cluster_cores = std::min(topology_count(ok, v, t.performance_cores), t.performance_cores);
  t.from_sysctl = have_levels && have_cores && have_cluster;
  return t;
}

/// Linux's rule: one level, and every count the CPUs this thread may run on (clamped to 1 ..
/// kMaxTopologyCount).
[[nodiscard]] constexpr Topology topology_from_cpus(long long usable_cpus) noexcept {
  Topology t;
  t.usable_cpus = topology_count(true, usable_cpus, 1);
  t.levels = 1;
  t.performance_cores = t.usable_cpus;
  t.cluster_cores = t.usable_cpus;
  t.from_sysctl = false;
  return t;
}

// ===========================================================================================================
// Reading the system (off the audio thread)
// ===========================================================================================================

#if defined(__APPLE__)
/// One integer sysctl by name, 4 or 8 bytes wide: true and its value, or false when the key is
/// missing or of another size. A system call.
[[nodiscard]] inline bool sysctl_integer(const char* name, long long& value) noexcept {
  unsigned char bytes[8] = {};
  std::size_t size = sizeof bytes;
  if (sysctlbyname(name, bytes, &size, nullptr, 0) != 0) return false;
  // The value's own width, little-endian as on every Apple silicon Mac: copied, never cast, so no
  // alignment is assumed.
  if (size == sizeof(std::int32_t)) {
    std::int32_t v32 = 0;
    std::memcpy(&v32, bytes, sizeof v32);
    value = v32;
    return true;
  }
  if (size == sizeof(std::int64_t)) {
    std::int64_t v64 = 0;
    std::memcpy(&v64, bytes, sizeof v64);
    value = v64;
    return true;
  }
  return false;
}
#endif

/// The CPUs the calling thread may run on: Linux, its affinity mask (sched_getaffinity), or the
/// online CPUs if the mask cannot be read; macOS, hw.ncpu; elsewhere the online CPUs. At least 1.
/// System calls: off the audio thread.
[[nodiscard]] inline int usable_cpu_count() noexcept {
#if defined(__APPLE__)
  long long v = 0;
  return topology_count(sysctl_integer("hw.ncpu", v), v, 1);
#elif defined(__linux__)
  // The mask is per thread, narrowed by cpusets and taskset, and the threads a pool creates inherit
  // the creator's: so it is read on the thread that will create them. A kernel whose CPU mask is
  // larger than cpu_set_t (1,024 CPUs) fails the call (EINVAL); the online count stands in.
  cpu_set_t set;
  CPU_ZERO(&set);
  if (sched_getaffinity(0, sizeof set, &set) == 0) return topology_count(true, CPU_COUNT(&set), 1);
  return topology_count(true, sysconf(_SC_NPROCESSORS_ONLN), 1);
#else
  return topology_count(true, sysconf(_SC_NPROCESSORS_ONLN), 1);
#endif
}

/// The machine's topology (the overview): macOS by sysctl, with each key's fallback; Linux and
/// elsewhere from the CPUs the calling thread may run on. Off the audio thread: it makes system
/// calls. Call it on the thread that will create the pool's workers (on Linux they inherit its
/// affinity).
[[nodiscard]] inline Topology read_topology() noexcept {
#if defined(__APPLE__)
  return topology_from_keys(
      [](const char* name, long long& value) noexcept { return sysctl_integer(name, value); });
#else
  return topology_from_cpus(usable_cpu_count());
#endif
}

}  // namespace bdsm::pools
