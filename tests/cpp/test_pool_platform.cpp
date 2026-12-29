// -- Tests / the pools' platform parts: topology, thread classes, page rounds, the fork guard ---------------
// OBJECT:    the tests of pools/'s platform headers (the P6 plan, P6.1): topology.hpp's rules and
//            fallbacks and read_topology() against the system's own answers; core_group.hpp's groups on
//            machines of several kinds; thread_class.hpp's
//            interactive class read back on the worker itself whoever creates it, its refusals, the
//            stack touch, and ScopedInteractiveQos; page_rounds.hpp's reading against the system's own
//            word on which pages are in memory; fork_guard.hpp's epoch in forked children; and
//            run_guard.hpp's ends of a program, in children too.
// INVARIANT: every claim below is checked on the thread or in the process it is about: a worker's class
//            on the worker, as a worker reads it at its start; a child's epoch in the child; a child the
//            test waits for and that runs past 10 s is killed, and the test fails; between fork and
//            _exit a child only reads atomics, forks and waits (the run guard's, forked from a process with
//            one thread, make one more, or wait for a lock, and print).
// ENFORCED:  test (these); the cases that create threads or fork are in the tsan label, RUN_SERIAL,
//            with a TIMEOUT (tests/cpp/CMakeLists.txt); no case spins, so none needs a watchdog.
// SEE:       pools/include/bdsm/pools/{topology,core_group,thread_class,page_rounds,fork_guard}.hpp; ADR-0003
//            5.5-5.8 and 5.2's P6 note of 2026-12-20 (items (f), (g)).
//
// Why these tests. The pools size themselves by the topology, so its rules must give sane counts
// when a virtual machine hides the keys (CI's 3-vCPU macOS runner may), and must read the fastest
// tier by index, never by name (M5's tiers are "super" and "performance"). A worker in the wrong
// class is a priority inversion (ADR-0003 5.6), so the class is read back on the worker itself, as a
// worker reports it to its pool (libpthread refuses to set another thread's QoS, so the class is
// given at creation); and a raw priority or a time constraint opts a thread out of QoS for good,
// which ScopedInteractiveQos must never cause. A pool from before a fork must know it is dead, so the
// epoch is read in real children.
//
// How. The topology's rules run on a fake sysctl that records every key it is asked for. Threads are
// made with create_thread, or with raw pthread attributes for the creators of other classes; each
// thread records what it reads, and the test asserts after joining it (Catch2's assertions are not
// made from other threads). Forks: the child exits with a code that says what it read.
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <set>
#include <signal.h>
#include <string>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/pools/core_group.hpp"
#include "bdsm/pools/fork_guard.hpp"
#include "bdsm/pools/page_rounds.hpp"
#include "bdsm/pools/page_touch.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/topology.hpp"
#include "bdsm/rt/memory_keeper.hpp"

#include "run_guard.hpp"

#if defined(__APPLE__)
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#include <pthread/qos.h>
#include <sys/sysctl.h>
#endif

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(realtime_sanitizer)
#define BDSMTEST_PLATFORM_SANITIZED 1
#endif
#endif
#if (defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)) && !defined(BDSMTEST_PLATFORM_SANITIZED)
#define BDSMTEST_PLATFORM_SANITIZED 1
#endif

namespace {

using bdsm::Status;
using bdsm::pools::OwnClass;
using bdsm::pools::QosRaise;
using bdsm::pools::ThreadClass;
using bdsm::pools::Topology;
using bdsm::pools::WorkerSetup;

// ===========================================================================================================
// Helpers
// ===========================================================================================================

/// Topology's ordering and ranges (its INVARIANT), for any result.
void check_ordering(const Topology& t) {
  CHECK(t.levels >= 1);
  CHECK(t.cluster_cores >= 1);
  CHECK(t.cluster_cores <= t.performance_cores);
  CHECK(t.performance_cores <= t.usable_cpus);
  CHECK(t.usable_cpus <= bdsm::pools::kMaxTopologyCount);
  CHECK(t.levels <= bdsm::pools::kMaxTopologyCount);
}

/// A fake sysctl: the keys it holds, and every key it was asked for.
struct FakeSysctl {
  std::map<std::string, long long> keys;
  std::set<std::string> asked;
  bool read(const char* name, long long& value) {
    asked.insert(name);
    const auto it = keys.find(name);
    if (it == keys.end()) return false;
    value = it->second;
    return true;
  }
  Topology topology() {
    return bdsm::pools::topology_from_keys(
        [this](const char* name, long long& value) { return read(name, value); });
  }
};

/// The four keys topology_from_keys may read: tier 0 by its index, never a name, never tier 1.
const std::set<std::string> kAllowedKeys = {"hw.ncpu", "hw.nperflevels", "hw.perflevel0.physicalcpu",
                                            "hw.perflevel0.cpusperl2"};

/// Runs `body` on a new thread made with raw pthread attributes (`configure` sets them), and joins it.
/// The thread records; the caller asserts after the join (which orders the records before it).
template <class Configure, class Body>
bool on_raw_thread(Configure&& configure, Body&& body) {
  struct Ctx {
    Body* body;
  } ctx{&body};
  pthread_attr_t attr;
  if (pthread_attr_init(&attr) != 0) return false;
  configure(attr);
  pthread_t thread{};
  const int error = pthread_create(
      &thread, &attr,
      [](void* p) -> void* {
        (*static_cast<Ctx*>(p)->body)();
        return nullptr;
      },
      &ctx);
  pthread_attr_destroy(&attr);
  if (error != 0) return false;
  pthread_join(thread, nullptr);
  return true;
}

/// What a worker made by create_thread reads on itself.
struct WorkerSeen {
  Status created = Status::not_ready;  ///< create_thread's result
  bool ran = false;                    ///< the entry ran
  OwnClass own{};                      ///< read_own_class() on the worker
  bool in_interactive = false;         ///< own_class_is(interactive) on the worker
  int independent_policy = -1;         ///< pthread_getschedparam's policy, read by the test itself
  int independent_priority = -1;       ///< and its priority
  unsigned independent_qos = 0;        ///< macOS: qos_class_self(), read by the test itself
  std::size_t stack_size = 0;          ///< the worker's stack as the system reports it
};

/// The entry of the workers below: records what the worker reads on itself.
void* record_worker(void* arg) noexcept {
  auto& seen = *static_cast<WorkerSeen*>(arg);
  seen.ran = true;
  seen.own = bdsm::pools::read_own_class();
  seen.in_interactive = bdsm::pools::own_class_is(ThreadClass::interactive);
  sched_param param{};
  int policy = 0;
  if (pthread_getschedparam(pthread_self(), &policy, &param) == 0) {
    seen.independent_policy = policy;
    seen.independent_priority = param.sched_priority;
  }
#if defined(__APPLE__)
  seen.independent_qos = static_cast<unsigned>(qos_class_self());
  seen.stack_size = pthread_get_stacksize_np(pthread_self());
#elif defined(__linux__)
  pthread_attr_t attr;
  if (pthread_getattr_np(pthread_self(), &attr) == 0) {
    pthread_attr_getstacksize(&attr, &seen.stack_size);
    pthread_attr_destroy(&attr);
  }
#endif
  return nullptr;
}

/// Makes one worker with `setup` on the calling thread, lets it record, joins it.
WorkerSeen make_worker(const WorkerSetup& setup) {
  WorkerSeen seen;
  bdsm::pools::ThreadHandle thread{};
  seen.created = bdsm::pools::create_thread(setup, &record_worker, &seen, thread);
  if (seen.created == Status::ok) bdsm::pools::join_thread(thread);
  return seen;
}

/// The checks every interactive worker passes, wherever it was made.
void check_interactive(const WorkerSeen& seen, const WorkerSetup& setup) {
  REQUIRE(seen.created == Status::ok);
  REQUIRE(seen.ran);
  CHECK(seen.in_interactive);
  CHECK_FALSE(seen.own.realtime);
  CHECK(seen.own.policy == seen.independent_policy);
  CHECK(seen.own.priority == seen.independent_priority);
  CHECK(seen.stack_size >= setup.stack_bytes);
#if defined(__APPLE__)
  CHECK(seen.own.qos == static_cast<int>(QOS_CLASS_USER_INTERACTIVE));
  CHECK(seen.independent_qos == static_cast<unsigned>(QOS_CLASS_USER_INTERACTIVE));
  CHECK(seen.own.qos_relative == 0);
#elif defined(__linux__)
  CHECK(seen.independent_policy == SCHED_OTHER);
  CHECK(seen.independent_priority == 0);
#endif
}

#if defined(__APPLE__)
/// Gives the calling thread a time constraint (2.9 ms period, 1.5 ms computation), as a real-time
/// creator would have: true if the kernel accepted it.
bool set_own_time_constraint() {
  mach_timebase_info_data_t timebase{};
  if (mach_timebase_info(&timebase) != KERN_SUCCESS || timebase.numer == 0) return false;
  const double ticks_per_ms = 1e6 * static_cast<double>(timebase.denom) / static_cast<double>(timebase.numer);
  thread_time_constraint_policy_data_t policy{};
  policy.period = static_cast<std::uint32_t>(2.9 * ticks_per_ms);
  policy.computation = static_cast<std::uint32_t>(1.5 * ticks_per_ms);
  policy.constraint = static_cast<std::uint32_t>(2.9 * ticks_per_ms);
  policy.preemptible = TRUE;
  return thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
                           reinterpret_cast<thread_policy_t>(&policy),
                           THREAD_TIME_CONSTRAINT_POLICY_COUNT) == KERN_SUCCESS;
}

/// The calling thread's QoS and relative priority.
std::pair<unsigned, int> own_qos() {
  qos_class_t qos = QOS_CLASS_UNSPECIFIED;
  int relative = 0;
  pthread_get_qos_class_np(pthread_self(), &qos, &relative);
  return {static_cast<unsigned>(qos), relative};
}

/// What a thread records around a ScopedInteractiveQos (macOS): its QoS before, inside and after the
/// scope, whether it is real time, and its priority.
struct QosSeen {
  std::pair<unsigned, int> before{}, inside{}, after{};
  QosRaise outcome = QosRaise::unsupported;
  bool realtime_before = false, realtime_after = false;
  int priority_before = -1, priority_after = -1;
};

/// Records `s` around one ScopedInteractiveQos on the calling thread.
void through_scope(QosSeen& s) {
  s.before = own_qos();
  s.realtime_before = bdsm::pools::own_time_constraint_set();
  s.priority_before = bdsm::pools::read_own_class().priority;
  {
    const bdsm::pools::ScopedInteractiveQos scope;
    s.outcome = scope.outcome();
    s.inside = own_qos();
  }
  s.after = own_qos();
  s.realtime_after = bdsm::pools::own_time_constraint_set();
  s.priority_after = bdsm::pools::read_own_class().priority;
}
#endif

/// Makes the calling thread real time, as a real-time creator is (macOS: a time constraint; Linux:
/// SCHED_FIFO at priority 1): true if the system allowed it; `refusal` holds Linux's error, else 0.
bool make_self_realtime(int& refusal) {
  refusal = 0;
#if defined(__APPLE__)
  return set_own_time_constraint() && bdsm::pools::own_time_constraint_set();
#elif defined(__linux__)
  sched_param param{};
  param.sched_priority = 1;
  refusal = pthread_setschedparam(pthread_self(), SCHED_FIFO, &param);
  return refusal == 0;
#else
  return false;
#endif
}

/// Uses `bytes` of the calling thread's stack below this call, a store every 512 bytes: the test's own
/// way down the stack, independent of touch_own_stack's.
[[gnu::noinline]] void use_stack(std::size_t bytes) {
  auto* p = static_cast<volatile unsigned char*>(__builtin_alloca(bytes));
  for (std::size_t i = 0; i < bytes; i += 512) p[i] = 1;
}

/// A forked child's exit status: 0-255 as it exited; -1 if a signal ended it; -2 if it ran past
/// `limit_s` (then it is killed); -3 if waitpid failed.
int wait_child(pid_t pid, double limit_s = 10.0) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double>(limit_s);
  for (;;) {
    int status = 0;
    const pid_t r = waitpid(pid, &status, WNOHANG);
    if (r == pid) return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    if (r < 0 && errno != EINTR) return -3;
    if (std::chrono::steady_clock::now() > deadline) {
      kill(pid, SIGKILL);
      waitpid(pid, &status, 0);
      return -2;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

}  // namespace

// ===========================================================================================================
// Topology
// ===========================================================================================================

// Claim: each count follows its key with the overview's fallback, the ordering holds for any values,
// and tier 0 is read by its index alone. Method: topology_from_keys on a fake sysctl, from a full
// Apple silicon set to none at all; the fake also holds tier 1's keys and each tier's name, and the
// test fails if any key outside the four is asked for.
TEST_CASE("topology: each key's rule and fallback, level 0 by index (a fake sysctl)", "[topology]") {
  SECTION("an M2 Pro: two tiers, 8 performance cores in clusters of 4, 12 CPUs") {
    FakeSysctl s;
    s.keys = {{"hw.ncpu", 12},
              {"hw.nperflevels", 2},
              {"hw.perflevel0.physicalcpu", 8},
              {"hw.perflevel0.cpusperl2", 4},
              {"hw.perflevel1.physicalcpu", 4},
              {"hw.perflevel1.cpusperl2", 4}};
    const Topology t = s.topology();
    CHECK(t.levels == 2);
    CHECK(t.performance_cores == 8);
    CHECK(t.cluster_cores == 4);
    CHECK(t.usable_cpus == 12);
    CHECK(t.from_sysctl);
    check_ordering(t);
    for (const std::string& key : s.asked) CHECK(kAllowedKeys.count(key) == 1);
  }
  SECTION("an M5 Pro's tiers, named super and performance, no efficiency cores: tier 0 by index") {
    FakeSysctl s;
    s.keys = {{"hw.ncpu", 18},
              {"hw.nperflevels", 2},
              {"hw.perflevel0.physicalcpu", 6},
              {"hw.perflevel0.cpusperl2", 6},
              {"hw.perflevel1.physicalcpu", 12},
              {"hw.perflevel1.cpusperl2", 6}};
    const Topology t = s.topology();
    CHECK(t.performance_cores == 6);
    CHECK(t.cluster_cores == 6);
    CHECK(t.usable_cpus == 18);
    CHECK(t.from_sysctl);
    check_ordering(t);
    for (const std::string& key : s.asked) CHECK(kAllowedKeys.count(key) == 1);
    CHECK(s.asked.count("hw.perflevel0.name") == 0);
    CHECK(s.asked.count("hw.perflevel1.physicalcpu") == 0);
  }
  SECTION("a 3-vCPU virtual machine with no performance-level keys: one tier, one cluster, every CPU") {
    FakeSysctl s;
    s.keys = {{"hw.ncpu", 3}};
    const Topology t = s.topology();
    CHECK(t.levels == 1);
    CHECK(t.performance_cores == 3);
    CHECK(t.cluster_cores == 3);
    CHECK(t.usable_cpus == 3);
    CHECK_FALSE(t.from_sysctl);
    check_ordering(t);
  }
  SECTION("no key at all: every count 1") {
    FakeSysctl s;
    const Topology t = s.topology();
    CHECK(t.levels == 1);
    CHECK(t.performance_cores == 1);
    CHECK(t.cluster_cores == 1);
    CHECK(t.usable_cpus == 1);
    CHECK_FALSE(t.from_sysctl);
    CHECK(s.asked == kAllowedKeys);
  }
  SECTION("the levels key alone: tier 0's counts fall back to every CPU, one cluster") {
    FakeSysctl s;
    s.keys = {{"hw.ncpu", 4}, {"hw.nperflevels", 1}};
    const Topology t = s.topology();
    CHECK(t.levels == 1);
    CHECK(t.performance_cores == 4);
    CHECK(t.cluster_cores == 4);
    CHECK_FALSE(t.from_sysctl);
    check_ordering(t);
  }
  SECTION("values out of range: below 1 falls back, above the machine is cut to it") {
    FakeSysctl low;
    low.keys = {{"hw.ncpu", 0},
                {"hw.nperflevels", -1},
                {"hw.perflevel0.physicalcpu", 0},
                {"hw.perflevel0.cpusperl2", 99}};
    const Topology a = low.topology();
    CHECK(a.usable_cpus == 1);
    CHECK(a.levels == 1);
    CHECK(a.performance_cores == 1);
    CHECK(a.cluster_cores == 1);
    CHECK_FALSE(a.from_sysctl);
    check_ordering(a);
    FakeSysctl high;
    high.keys = {{"hw.ncpu", 4},
                 {"hw.nperflevels", 2},
                 {"hw.perflevel0.physicalcpu", 8},
                 {"hw.perflevel0.cpusperl2", 16}};
    const Topology b = high.topology();
    CHECK(b.performance_cores == 4);
    CHECK(b.cluster_cores == 4);
    CHECK(b.from_sysctl);  // every key was read; the values were cut to keep the ordering
    check_ordering(b);
    FakeSysctl huge;
    huge.keys = {{"hw.ncpu", 1LL << 40}, {"hw.nperflevels", 1LL << 40}};
    const Topology c = huge.topology();
    CHECK(c.usable_cpus == bdsm::pools::kMaxTopologyCount);
    CHECK(c.levels == bdsm::pools::kMaxTopologyCount);
    check_ordering(c);
  }
  SECTION("Linux's rule: one level, every count the usable CPUs") {
    const Topology t = bdsm::pools::topology_from_cpus(6);
    CHECK(t.levels == 1);
    CHECK(t.performance_cores == 6);
    CHECK(t.cluster_cores == 6);
    CHECK(t.usable_cpus == 6);
    CHECK_FALSE(t.from_sysctl);
    for (const long long bad : {0LL, -3LL}) {
      const Topology u = bdsm::pools::topology_from_cpus(bad);
      CHECK(u.usable_cpus == 1);
      check_ordering(u);
    }
    STATIC_REQUIRE(bdsm::pools::topology_from_cpus(3).cluster_cores == 3);  // a constant expression
  }
}

// Claim: read_topology() gives what the system itself answers, by the rules above. Method: the test
// reads the same sources its own way (sysctlbyname on macOS, sched_getaffinity on Linux) and compares.
TEST_CASE("topology: read_topology() on this machine, against the system's own answers", "[topology]") {
  const Topology t = bdsm::pools::read_topology();
  INFO("levels " << t.levels << ", performance cores " << t.performance_cores << ", cluster cores "
                 << t.cluster_cores << ", usable CPUs " << t.usable_cpus << ", from sysctl "
                 << t.from_sysctl);
  check_ordering(t);
#if defined(__APPLE__)
  const auto key = [](const char* name) {
    int value = -1;
    std::size_t size = sizeof value;
    return sysctlbyname(name, &value, &size, nullptr, 0) == 0 ? value : -1;
  };
  CHECK(t.usable_cpus == key("hw.ncpu"));
  const int levels = key("hw.nperflevels");
  const int cores = key("hw.perflevel0.physicalcpu");
  const int cluster = key("hw.perflevel0.cpusperl2");
  CHECK(t.from_sysctl == (levels >= 1 && cores >= 1 && cluster >= 1));
  if (t.from_sysctl) {
    CHECK(t.levels == levels);
    CHECK(t.performance_cores == cores);
    CHECK(t.cluster_cores == cluster);
  } else {
    WARN("no performance-level keys here (a virtual machine?): the fallbacks are in use");
  }
#elif defined(__linux__)
  cpu_set_t set;
  CPU_ZERO(&set);
  REQUIRE(sched_getaffinity(0, sizeof set, &set) == 0);
  CHECK(t.usable_cpus == CPU_COUNT(&set));
  CHECK(t.levels == 1);
  CHECK(t.performance_cores == t.usable_cpus);
  CHECK_FALSE(t.from_sysctl);
#endif
  CHECK(bdsm::pools::usable_cpu_count() == t.usable_cpus);
}

// ===========================================================================================================
// The groups of fast cores
// ===========================================================================================================

// Claim: the slow CPUs have the first numbers and count as group 0, then comes one group of fast ones after
// the other; and whatever number is asked for, the answer is a group that there is. Where all CPUs are alike,
// or nobody has asked the system, there is one. Method: the counts of some machines, and this one.
TEST_CASE("core groups: the slow CPUs first, then group after group", "[topology]") {
  using bdsm::pools::CoreGroups;
  /// The groups of CPU 0 to the last one, one digit each.
  const auto groups = [](const Topology& t) {
    const CoreGroups g(t);
    std::string of;
    for (int cpu = 0; cpu < t.usable_cpus; ++cpu) of += static_cast<char>('0' + g.of(cpu));
    return std::to_string(g.count()) + ": " + of;
  };
  const auto machine = [](int levels, int fast, int in_a_group, int all) {
    return Topology{levels, fast, in_a_group, all, true};
  };
  CHECK(groups(machine(2, 4, 4, 8)) == "1: 00000000");                    // an M2
  CHECK(groups(machine(2, 8, 4, 12)) == "2: 000000001111");               // an M2 Pro
  CHECK(groups(machine(2, 16, 4, 24)) == "4: 000000000000111122223333");  // an M2 Ultra
  CHECK(groups(machine(2, 10, 6, 14)) == "2: 00000000001111");            // groups of 6 and 4
  CHECK(groups(machine(1, 8, 8, 8)) == "1: 00000000");                    // one kind of core
  CHECK(groups(machine(1, 6, 2, 6)) == "3: 001122");                      // the same in pairs
  CHECK(groups(bdsm::pools::topology_from_cpus(5)) == "1: 00000");        // Linux
  const CoreGroups pro(machine(2, 8, 4, 12)), unknown;
  CHECK((pro.of(-1) == 0 && pro.of(12) == 1 && pro.of(1 << 20) == 1));  // no CPUs
  CHECK((unknown.count() == 1 && unknown.of(7) == 0 && unknown.here() == 0));
  // This machine: where this thread is now.
  const CoreGroups mine(bdsm::pools::read_topology());
  const int here = mine.here();
  CHECK((here >= 0 && here < mine.count()));
#if defined(__APPLE__) || defined(__linux__)
  CHECK(bdsm::pools::current_cpu() >= 0);
#endif
}

// ===========================================================================================================
// Thread classes
// ===========================================================================================================

// Claim: a worker made by create_thread in the interactive class reads that class on itself
// (macOS: user-interactive QoS, relative priority 0, no time constraint; Linux: SCHED_OTHER at
// priority 0), with at least the stack it asked for, whoever creates it: the class is set at creation,
// not inherited. Method: workers made from the test's thread and (macOS) from a thread at utility QoS;
// each records on itself, and the test checks after the join. (A real-time creator, which a system may
// refuse, is the next case's.)
TEST_CASE("thread classes: an interactive worker reads back its class on itself, whoever creates it",
          "[thread_class][tsan]") {
  const WorkerSetup setup{};
  SECTION("made from the test's thread") { check_interactive(make_worker(setup), setup); }
  SECTION("with a smaller stack, the smallest accepted") {
    const WorkerSetup small{ThreadClass::interactive, bdsm::pools::kMinStackBytes,
                            bdsm::pools::kMinStackBytes / 2};
    check_interactive(make_worker(small), small);
  }
#if defined(__APPLE__)
  SECTION("made from a thread at utility QoS: the worker is still user-interactive") {
    WorkerSeen seen;
    unsigned creator_qos = 0;
    REQUIRE(on_raw_thread([](pthread_attr_t& a) { pthread_attr_set_qos_class_np(&a, QOS_CLASS_UTILITY, 0); },
                          [&] {
                            creator_qos = own_qos().first;
                            seen = make_worker(setup);
                          }));
    CHECK(creator_qos == static_cast<unsigned>(QOS_CLASS_UTILITY));
    check_interactive(seen, setup);
  }
#endif
}

// Claim: a worker made by a real-time thread is interactive, not real time: the class is set at
// creation, never inherited (macOS: the creator's time constraint is not passed on; Linux:
// PTHREAD_EXPLICIT_SCHED overrides the creator's SCHED_FIFO). Method: a creator that makes itself real
// time (macOS: a time constraint; Linux: SCHED_FIFO at priority 1), then a worker, which records on
// itself. Skipped where the system refuses the creator real time (Linux without RLIMIT_RTPRIO, as on
// CI's runners): a case of its own, since a skip anywhere in a case reports the whole case skipped.
TEST_CASE("thread classes: a worker made by a real-time thread is interactive, not real time",
          "[thread_class][tsan]") {
  const WorkerSetup setup{};
  WorkerSeen seen;
  bool creator_realtime = false;
  int refusal = 0;
  REQUIRE(on_raw_thread([](pthread_attr_t& /*a*/) {},
                        [&] {
                          creator_realtime = make_self_realtime(refusal);
                          if (creator_realtime) seen = make_worker(setup);
                        }));
  if (!creator_realtime) SKIP("the system refused the creator real time here (error " << refusal << ")");
  check_interactive(seen, setup);
}

// Claim: check_setup and create_thread refuse what thread_class.hpp documents, create nothing then,
// and leave the handle alone; the error mapping and the page rounding are as documented. Method:
// each refused setup through both, with a sentinel handle.
TEST_CASE("thread classes: setups and creations refused as documented", "[thread_class]") {
  using bdsm::pools::check_setup;
  using bdsm::pools::kMaxStackBytes;
  using bdsm::pools::kMinStackBytes;
  CHECK(check_setup(WorkerSetup{}) == Status::ok);
  STATIC_REQUIRE(check_setup(WorkerSetup{}) == Status::ok);  // a constant expression: a pool may check early
  // The real-time class is accepted since P6.2 (its pending period checked instead: below).
  CHECK(check_setup({ThreadClass::realtime, bdsm::pools::kDefaultStackBytes, bdsm::pools::kDefaultTouchBytes,
                     0.0}) == Status::ok);
  CHECK(check_setup({ThreadClass::realtime, bdsm::pools::kDefaultStackBytes, bdsm::pools::kDefaultTouchBytes,
                     bdsm::pools::kMaxPeriodS}) == Status::ok);
  const WorkerSetup refused[] = {
      {ThreadClass::realtime, bdsm::pools::kDefaultStackBytes, bdsm::pools::kDefaultTouchBytes, -1e-3},
      {ThreadClass::realtime, bdsm::pools::kDefaultStackBytes, bdsm::pools::kDefaultTouchBytes,
       bdsm::pools::kMaxPeriodS * 2.0},
      {ThreadClass::realtime, bdsm::pools::kDefaultStackBytes, bdsm::pools::kDefaultTouchBytes, std::nan("")},
      {static_cast<ThreadClass>(7), bdsm::pools::kDefaultStackBytes, bdsm::pools::kDefaultTouchBytes},
      {ThreadClass::interactive, kMinStackBytes - 1, 0},
      {ThreadClass::interactive, kMaxStackBytes + 1, 0},
      {ThreadClass::interactive, 0, 0},
      {ThreadClass::interactive, bdsm::pools::kDefaultStackBytes, bdsm::pools::kDefaultStackBytes / 2 + 1},
  };
  for (const WorkerSetup& s : refused) {
    CHECK(check_setup(s) == Status::invalid_argument);
    WorkerSeen seen;
    bdsm::pools::ThreadHandle sentinel{};
    std::memset(&sentinel, 0x5A, sizeof sentinel);
    bdsm::pools::ThreadHandle handle = sentinel;
    CHECK(bdsm::pools::create_thread(s, &record_worker, &seen, handle) == Status::invalid_argument);
    CHECK(std::memcmp(&handle, &sentinel, sizeof handle) == 0);
    CHECK_FALSE(seen.ran);
  }
  CHECK(check_setup({ThreadClass::interactive, kMinStackBytes, kMinStackBytes / 2}) == Status::ok);
  CHECK(check_setup({ThreadClass::interactive, kMaxStackBytes, 0}) == Status::ok);
  bdsm::pools::ThreadHandle handle{};
  CHECK(bdsm::pools::create_thread(WorkerSetup{}, nullptr, nullptr, handle) == Status::invalid_argument);

  CHECK(bdsm::pools::status_from_pthread(0) == Status::ok);
  CHECK(bdsm::pools::status_from_pthread(EAGAIN) == Status::out_of_memory);
  CHECK(bdsm::pools::status_from_pthread(ENOMEM) == Status::out_of_memory);
  CHECK(bdsm::pools::status_from_pthread(EINVAL) == Status::invalid_argument);
  CHECK(bdsm::pools::status_from_pthread(EPERM) == Status::not_ready);

  const long page = sysconf(_SC_PAGESIZE);
  REQUIRE(page > 0);
  const auto p = static_cast<std::size_t>(page);
  for (const std::size_t bytes :
       {std::size_t{1}, p - 1, p, p + 1, bdsm::pools::kDefaultStackBytes, kMinStackBytes + 3}) {
    const std::size_t rounded = bdsm::pools::stack_size_in_pages(bytes);
    CHECK(rounded % p == 0);
    CHECK(rounded >= bytes);
    CHECK(rounded < bytes + p);
  }
  CHECK(bdsm::pools::stack_size_in_pages(bdsm::pools::kDefaultStackBytes) == bdsm::pools::kDefaultStackBytes);
}

// Claim: touch_own_stack maps touch_bytes of a worker's stack, so that the worker's later use of its
// stack to that depth faults no page. Method: a worker touches its setup's bytes, then uses its stack
// to one page less than that depth with a function of the test's own (use_stack: a store every 512
// bytes, not touch_own_stack's stride, so a touch that skipped pages is caught), while the page faults
// are counted: Linux per thread (getrusage(RUSAGE_THREAD)), macOS for the task (task_events_info;
// the test's only other thread is blocked in join). The use must fault 0 pages; here the touch faulted
// 16 (256 KB of 16 KB pages) and the use 0 (2026-12-20). A touch that writes only its deepest byte
// fails it. Under the sanitizers the counts are printed, not checked: their runtimes keep shadow
// memory and threads of their own.
TEST_CASE("thread classes: a worker's stack touched at its start", "[thread_class][tsan]") {
  struct Touch {
    bool ran = false;
    long faults_touch = -1, faults_use = -1;
  } touch;
  const auto faults = []() -> long {
#if defined(__linux__)
    rusage ru{};
    if (getrusage(RUSAGE_THREAD, &ru) != 0) return -1;
    return ru.ru_minflt + ru.ru_majflt;
#elif defined(__APPLE__)
    task_events_info_data_t events{};
    mach_msg_type_number_t count = TASK_EVENTS_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_EVENTS_INFO, reinterpret_cast<task_info_t>(&events), &count) !=
        KERN_SUCCESS)
      return -1;
    return events.faults;
#else
    return -1;
#endif
  };
  struct Ctx {
    Touch* touch;
    long (*faults)();
  } ctx{&touch, +faults};
  bdsm::pools::ThreadHandle thread{};
  REQUIRE(bdsm::pools::create_thread(
              WorkerSetup{},
              [](void* arg) noexcept -> void* {
                auto& c = *static_cast<Ctx*>(arg);
                c.faults();  // the reader's own first use, outside the counts
                const long f0 = c.faults();
                bdsm::pools::touch_own_stack(bdsm::pools::kDefaultTouchBytes);
                const long f1 = c.faults();
                use_stack(bdsm::pools::kDefaultTouchBytes - 16 * 1024);  // a page's margin for its frame
                const long f2 = c.faults();
                c.touch->faults_touch = f1 - f0;
                c.touch->faults_use = f2 - f1;
                c.touch->ran = true;
                return nullptr;
              },
              &ctx, thread) == Status::ok);
  bdsm::pools::join_thread(thread);
  REQUIRE(touch.ran);
  INFO("page faults: the touch " << touch.faults_touch << ", the use after it " << touch.faults_use);
#if defined(BDSMTEST_PLATFORM_SANITIZED)
  WARN("the touch faulted " << touch.faults_touch << " pages, the use after it " << touch.faults_use
                            << " (sanitized: not checked)");
#else
  CHECK(touch.faults_use == 0);
#endif
}

// Claim: ScopedInteractiveQos raises a QoS thread below user-interactive for its scope and restores
// the class and relative priority it found; it leaves a user-interactive thread and a thread outside
// the QoS system as they are (a real-time thread: the next case); on Linux it does nothing. Method:
// one thread of each kind, made with raw attributes, records its class before, inside and after the
// scope.
TEST_CASE(
    "ScopedInteractiveQos: raises a lower QoS for its scope and restores it; leaves an interactive thread "
    "and one outside QoS alone",
    "[thread_class][tsan]") {
#if defined(__APPLE__)
  SECTION("utility QoS, relative priority -3: raised, then restored exactly") {
    QosSeen s;
    REQUIRE(on_raw_thread([](pthread_attr_t& a) { pthread_attr_set_qos_class_np(&a, QOS_CLASS_UTILITY, -3); },
                          [&] { through_scope(s); }));
    CHECK(s.before == std::pair<unsigned, int>{QOS_CLASS_UTILITY, -3});
    CHECK(s.outcome == QosRaise::raised);
    CHECK(s.inside.first == static_cast<unsigned>(QOS_CLASS_USER_INTERACTIVE));
    CHECK(s.after == s.before);
  }
  SECTION("default QoS (a thread made without a QoS): raised, then restored") {
    QosSeen s;
    REQUIRE(on_raw_thread([](pthread_attr_t& /*a*/) {}, [&] { through_scope(s); }));
    CHECK(s.outcome == QosRaise::raised);
    CHECK(s.inside.first == static_cast<unsigned>(QOS_CLASS_USER_INTERACTIVE));
    CHECK(s.after == s.before);
  }
  SECTION("already user-interactive: left as it is") {
    QosSeen s;
    REQUIRE(on_raw_thread(
        [](pthread_attr_t& a) { pthread_attr_set_qos_class_np(&a, QOS_CLASS_USER_INTERACTIVE, 0); },
        [&] { through_scope(s); }));
    CHECK(s.outcome == QosRaise::already);
    CHECK(s.inside == s.before);
    CHECK(s.after == s.before);
  }
  SECTION("a thread given a raw priority (outside the QoS system): left alone, its priority kept") {
    QosSeen s;
    int set_error = -1;
    REQUIRE(on_raw_thread([](pthread_attr_t& /*a*/) {},
                          [&] {
                            sched_param param{};
                            param.sched_priority = 40;
                            set_error = pthread_setschedparam(pthread_self(), SCHED_OTHER, &param);
                            through_scope(s);
                          }));
    REQUIRE(set_error == 0);
    CHECK(s.outcome == QosRaise::left_alone);
    CHECK(s.priority_before == 40);
    CHECK(s.priority_after == 40);
    CHECK(s.after == s.before);
  }
#else
  int policy_before = -1, policy_after = -1;
  QosRaise outcome = QosRaise::raised;
  REQUIRE(on_raw_thread([](pthread_attr_t& /*a*/) {},
                        [&] {
                          policy_before = bdsm::pools::read_own_class().policy;
                          {
                            const bdsm::pools::ScopedInteractiveQos scope;
                            outcome = scope.outcome();
                          }
                          policy_after = bdsm::pools::read_own_class().policy;
                        }));
  CHECK(outcome == QosRaise::unsupported);
  CHECK(policy_after == policy_before);
#endif
}

#if defined(__APPLE__)
// Claim: ScopedInteractiveQos leaves a real-time thread alone: still real time after the scope, its QoS
// as it was. Method: a thread that gives itself a time constraint, then the scope. Skipped where the
// kernel refuses the time constraint (a case of its own, so that a refusal skips only this claim).
TEST_CASE("ScopedInteractiveQos: leaves a real-time thread alone", "[thread_class][tsan]") {
  QosSeen s;
  bool realtime = false;
  REQUIRE(on_raw_thread([](pthread_attr_t& /*a*/) {},
                        [&] {
                          realtime = set_own_time_constraint();
                          through_scope(s);
                        }));
  if (!realtime) SKIP("the kernel refused the time constraint here");
  INFO("QoS read on a real-time thread: " << s.before.first);
  CHECK(s.realtime_before);
  CHECK(s.outcome == QosRaise::left_alone);
  CHECK(s.realtime_after);
  CHECK(s.after == s.before);
}
#endif

// ===========================================================================================================
// Page rounds
// ===========================================================================================================

/// Memory that nobody has touched yet: whole pages between two that nobody may read, so that whoever reads a
/// byte too far ends this program. It is unmapped at the end, and reading it then does the same.
class Fresh {
 public:
  explicit Fresh(std::size_t pages) : bytes_(pages * kPage) {
    void* const at = mmap(nullptr, bytes_ + 2 * kPage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (at == MAP_FAILED) return;
    map_ = static_cast<std::byte*>(at);
    (void)mprotect(map_, kPage, PROT_NONE);
    (void)mprotect(map_ + kPage + bytes_, kPage, PROT_NONE);
  }
  ~Fresh() {
    if (map_ != nullptr) munmap(map_, bytes_ + 2 * kPage);
  }
  Fresh(const Fresh&) = delete;
  Fresh& operator=(const Fresh&) = delete;

  /// The first byte; null: the system gave no memory.
  [[nodiscard]] std::byte* data() const { return map_ == nullptr ? nullptr : map_ + kPage; }
  /// How many there are.
  [[nodiscard]] std::size_t size() const { return bytes_; }
  /// The pages that are in memory, by the system's own word: none until somebody reads or writes them.
  [[nodiscard]] std::size_t in_memory() const {
#if defined(__APPLE__)
    std::vector<char> page(bytes_ / kPage);
#else
    std::vector<unsigned char> page(bytes_ / kPage);
#endif
    if (mincore(data(), bytes_, page.data()) != 0) return 0;
    return static_cast<std::size_t>(std::count_if(page.begin(), page.end(), [](auto p) { return p & 1; }));
  }

  static inline const std::size_t kPage = bdsm::pools::page_size_bytes();  ///< the system's page [bytes]

 private:
  std::size_t bytes_;         ///< between the two pages at the ends
  std::byte* map_ = nullptr;  ///< all of it, from the first page on that nobody may read
};

/// `done` within ten seconds, asked every millisecond.
template <class Done>
bool comes_true(Done&& done) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (!done()) {
    if (std::chrono::steady_clock::now() > until) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return true;
}

// Claim: a round reads each page of every block that is kept, and no page of one that was let go of; the
// report has the blocks, their bytes and the pages read. Method: three blocks of 64 pages that nobody has
// touched, of which the system says after the round which are in memory.
TEST_CASE("page rounds: every page of what is kept, and no other", "[rounds]") {
  const Fresh a(64), b(64), c(64);
  REQUIRE((a.data() != nullptr && b.data() != nullptr && c.data() != nullptr));
  bdsm::pools::PageRounds rounds(3600.0);  // its thread does not come round in this test
  {
    bdsm::rt::KeptMemory first, second, third;
    REQUIRE((first.keep(&rounds, a.data(), a.size()) && second.keep(&rounds, b.data(), b.size()) &&
             third.keep(&rounds, c.data(), c.size())));
    second.let_go();
    REQUIRE((a.in_memory() == 0 && b.in_memory() == 0 && c.in_memory() == 0));
    rounds.go_round();
    CHECK((a.in_memory() == 64 && c.in_memory() == 64));
    CHECK(b.in_memory() == 0);
    const bdsm::pools::RoundsReport r = rounds.report();
    CHECK((r.blocks == 2 && r.bytes == a.size() + c.size() && r.refused == 0));
    CHECK((r.rounds == 1 && r.pages == 128 && r.longest_ms > 0.0));
  }
  CHECK((rounds.report().blocks == 0 && rounds.report().bytes == 0));
}

// Claim: its thread goes round by itself, stops when nothing is kept any more, and goes on with the next
// block. Method: a millisecond between two rounds; the count of them, which stands still in between.
TEST_CASE("page rounds: the thread goes by itself, as long as there is a block", "[rounds][tsan]") {
  const Fresh memory(64);
  REQUIRE(memory.data() != nullptr);
  bdsm::pools::PageRounds rounds(1e-3);
  bdsm::rt::KeptMemory kept;
  REQUIRE(kept.keep(&rounds, memory.data(), memory.size()));
  REQUIRE(comes_true([&] { return rounds.report().rounds >= 3; }));
  CHECK(memory.in_memory() == 64);
  kept.let_go();
  const std::uint64_t done = rounds.report().rounds;
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  CHECK(rounds.report().rounds == done);
  REQUIRE(kept.keep(&rounds, memory.data(), memory.size()));
  CHECK(comes_true([&] { return rounds.report().rounds > done; }));
}

// Claim: once let_go() has returned nothing reads the block, so its memory may go at once, whoever goes round
// at that moment. Method: three threads that map memory, have it kept, let go of it and unmap it, a few
// hundred times, each with a round of its own now and then, and the keeper's thread, which hardly pauses. A
// byte read too late ends this program.
TEST_CASE("page rounds: memory may go as soon as it is let go of", "[rounds][tsan]") {
  bdsm::pools::PageRounds rounds(20e-6);
  std::vector<std::thread> threads;
  for (int i = 0; i < 3; ++i)
    threads.emplace_back([&rounds] {
      for (int k = 0; k < 300; ++k) {
        const Fresh memory(16);
        bdsm::rt::KeptMemory kept;  // goes before the memory does
        (void)kept.keep(&rounds, memory.data(), memory.size());
        if (k % 3 == 0) rounds.go_round();
      }
    });
  for (std::thread& t : threads) t.join();
  const bdsm::pools::RoundsReport r = rounds.report();
  CHECK((r.blocks == 0 && r.bytes == 0 && r.refused == 0));
  CHECK(r.rounds >= 300);
}

// Claim: it takes as many blocks as there is room for; one more is refused and counted, and there is room
// again when another has gone. Method: that many bytes of one page.
TEST_CASE("page rounds: no more than there is room for", "[rounds]") {
  constexpr std::size_t kRoom = bdsm::pools::PageRounds::kMostBlocks;
  const Fresh page(1);
  REQUIRE(page.data() != nullptr);
  bdsm::pools::PageRounds rounds(3600.0);
  std::array<bdsm::rt::KeptMemory, kRoom> kept;
  for (std::size_t i = 0; i < kRoom; ++i) REQUIRE(kept[i].keep(&rounds, page.data() + i, 1));
  bdsm::rt::KeptMemory one_more;
  CHECK_FALSE(one_more.keep(&rounds, page.data() + kRoom, 1));
  CHECK((rounds.report().blocks == kRoom && rounds.report().refused == 1));
  kept[7].let_go();
  CHECK(one_more.keep(&rounds, page.data() + kRoom, 1));
  CHECK((rounds.report().blocks == kRoom && rounds.report().bytes == kRoom && rounds.report().refused == 1));
}

// Claim: a round changes nothing of what others write there meanwhile, and ThreadSanitizer, which is told
// that this race is meant, does not stop a test over it. Method: a thread that writes the very bytes that the
// rounds read, 300 times over, beside 300 rounds.
TEST_CASE("page rounds: beside a thread that writes there", "[rounds][tsan]") {
  constexpr int kTimes = 300;
  const Fresh memory(64);
  REQUIRE(memory.data() != nullptr);
  bdsm::pools::PageRounds rounds(20e-6);
  bdsm::rt::KeptMemory kept;
  REQUIRE(kept.keep(&rounds, memory.data(), memory.size()));
  std::thread writer([&memory] {
    for (int k = 1; k <= kTimes; ++k)
      for (std::size_t at = 0; at < memory.size(); at += Fresh::kPage)
        memory.data()[at] = static_cast<std::byte>(k & 0xFF);
  });
  for (int k = 0; k < kTimes; ++k) rounds.go_round();
  writer.join();
  std::size_t right = 0;
  for (std::size_t at = 0; at < memory.size(); at += Fresh::kPage)
    right += memory.data()[at] == static_cast<std::byte>(kTimes & 0xFF) ? 1 : 0;
  CHECK(right == 64);
}

#if defined(__APPLE__)
/// The threads of this program, by their names in the kernel, and the priority that each has by its class.
std::map<mach_port_t, int> priorities() {
  std::map<mach_port_t, int> found;
  thread_act_array_t threads = nullptr;
  mach_msg_type_number_t count = 0;
  if (task_threads(mach_task_self(), &threads, &count) != KERN_SUCCESS) return found;
  for (mach_msg_type_number_t i = 0; i < count; ++i) {
    thread_extended_info_data_t info{};
    mach_msg_type_number_t size = THREAD_EXTENDED_INFO_COUNT;
    if (thread_info(threads[i], THREAD_EXTENDED_INFO, reinterpret_cast<thread_info_t>(&info), &size) ==
        KERN_SUCCESS)
      found[threads[i]] = info.pth_priority;
    mach_port_deallocate(mach_task_self(), threads[i]);
  }
  vm_deallocate(mach_task_self(), reinterpret_cast<vm_address_t>(threads), count * sizeof(thread_act_t));
  return found;
}

// Claim: its thread is slower than an ordinary one from its first moment on, and does not ask for a fast core
// just when the real-time threads look for theirs (page_rounds.hpp, make_thread()). Method: twenty keepers,
// and the kernel's word on the thread that each has made, as soon as keep() is back. An ordinary thread has
// 31 there, one that is made as a pool's worker 46 or 47.
TEST_CASE("page rounds: its thread is in no hurry, from the first moment on", "[rounds]") {
  constexpr int kUtility = 20;  // what macOS gives a thread of QOS_CLASS_UTILITY
  const Fresh memory(1);
  REQUIRE(memory.data() != nullptr);
  for (int k = 0; k < 20; ++k) {
    const std::map<mach_port_t, int> before = priorities();
    bdsm::pools::PageRounds rounds(3600.0);
    bdsm::rt::KeptMemory kept;
    REQUIRE(kept.keep(&rounds, memory.data(), memory.size()));
    int made = 0;
    int highest = 0;
    for (const auto& [thread, priority] : priorities()) {
      if (before.contains(thread)) continue;
      ++made;
      highest = std::max(highest, priority);
    }
    CHECK(made == 1);
    CHECK(highest <= kUtility);
  }
}
#endif

// ===========================================================================================================
// The fork guard
// ===========================================================================================================

// Claim: without the guard, a child reads the epoch its parent had (the plugin's case: its pools
// never think they are dead). Method: a child that exits 0 only if it reads the parent's epoch. The
// guard cannot be removed once installed, so this runs first in a process, as ctest runs every case
// (each in a process of its own); in a process that has installed it already it is skipped.
TEST_CASE("fork guard: not installed, a fork leaves the epoch as it was", "[fork][tsan]") {
  if (bdsm::pools::fork_guard_installed())
    SKIP("this process installed the guard already (run cases one by one)");
  const std::uint32_t before = bdsm::pools::fork_epoch();
  const pid_t pid = fork();
  REQUIRE(pid >= 0);
  if (pid == 0) _exit(bdsm::pools::fork_epoch() == before && !bdsm::pools::forked_since(before) ? 0 : 1);
  CHECK(wait_child(pid) == 0);
  CHECK(bdsm::pools::fork_epoch() == before);
}

// Claim: with the guard installed (by any number of calls, one handler), a child reads the epoch one
// more than its parent did, and forked_since() true; a grandchild reads two more; the parent's epoch
// never changes. Method: a child that checks its own epoch, forks a grandchild that checks its own,
// and exits with a code that says which check failed; the parent waits (10 s bound) and checks its
// own epoch after.
TEST_CASE("fork guard: a child of fork() reads the epoch one more, and its parent's is unchanged",
          "[fork][tsan]") {
  REQUIRE(bdsm::pools::install_fork_guard() == Status::ok);
  REQUIRE(bdsm::pools::install_fork_guard() == Status::ok);  // a second call registers nothing more
  REQUIRE(bdsm::pools::fork_guard_installed());
  const std::uint32_t before = bdsm::pools::fork_epoch();
  const pid_t pid = fork();
  REQUIRE(pid >= 0);
  if (pid == 0) {
    // The child: only atomic reads, fork, waitpid and _exit (async-signal-safe).
    if (bdsm::pools::fork_epoch() != before + 1) _exit(1);
    if (!bdsm::pools::forked_since(before)) _exit(2);
    const pid_t grandchild = fork();
    if (grandchild < 0) _exit(3);
    if (grandchild == 0) _exit(bdsm::pools::fork_epoch() == before + 2 ? 0 : 4);
    int status = 0;
    if (waitpid(grandchild, &status, 0) != grandchild || !WIFEXITED(status)) _exit(5);
    if (bdsm::pools::fork_epoch() != before + 1) _exit(6);  // the grandchild's fork left the child's alone
    _exit(WEXITSTATUS(status));
  }
  const int status = wait_child(pid);
  INFO(
      "the child's code: 0 every check passed; 1 its epoch, 2 forked_since, 3 the grandchild's fork, 4 the "
      "grandchild's epoch, 5 its wait, 6 the child's epoch after it; -1 a signal, -2 past 10 s");
  CHECK(status == 0);
  CHECK(bdsm::pools::fork_epoch() == before);
  CHECK_FALSE(bdsm::pools::forked_since(before));
}

// ===========================================================================================================
// The run guard
// ===========================================================================================================

// Claim: a program under the run guard ends by itself, each time with the status that says why: at a block
// that is late by more than a tenth of a second, at the one with which all so far have taken half a minute
// longer than they play, wherever in the run that is, and at a block that does not end; and it goes on while
// its blocks are in time, or late by a little less. Method: a child for each, forked from this process of one
// thread, whose words go nowhere. Nobody waits for half a minute: the blocks of the late run play for 10 s
// less than nothing each, so that the third one is the one too many.
TEST_CASE("run guard: a program that is far behind ends by itself", "[run_guard][fork][tsan]") {
  using bdsmtest::RunGuard;
  const auto status_of = [](void (*program)()) {
    std::fflush(nullptr);
    const pid_t pid = fork();
    REQUIRE(pid >= 0);
    if (pid == 0) {
      if (std::freopen("/dev/null", "w", stderr) == nullptr) _exit(9);
      program();
      _exit(0);
    }
    return wait_child(pid);
  };
  CHECK(status_of([] {
          RunGuard guard("a test", 2.5e-3);
          for (int b = 0; b < 100; ++b) guard.block(b % 2 == 0 ? -1.0 : 0.999 * RunGuard::kLateS);
        }) == 0);
  CHECK(status_of([] {
          RunGuard guard("a test", 2.5e-3);
          guard.block(1.001 * RunGuard::kLateS);
        }) == RunGuard::kLateStatus);
  CHECK(status_of([] {
          RunGuard guard("a test", -RunGuard::kBehindS / 3.0);
          for (int b = 0; b < 2; ++b) guard.block(0.0);
        }) == 0);
  CHECK(status_of([] {
          RunGuard guard("a test", -RunGuard::kBehindS / 3.0);
          for (int b = 0; b < 3; ++b) guard.block(0.0);
        }) == RunGuard::kLateStatus);
  CHECK(status_of([] {
          RunGuard guard("a test", 2.5e-3);
          guard.block(0.0);
          for (;;) pause();
        }) == 3);
}

// Claim: of two programs that ask to be alone the second waits until the first has ended, however that comes
// about; and to ask again waits for nobody. Method: two children and a lock file of the test's own. The first
// says through a pipe that it is alone, and then nobody else can have the lock; the second says so only once
// the first has been killed.
TEST_CASE("run guard: one program with real-time threads at a time", "[run_guard][fork][tsan]") {
  std::string path = "/tmp/bdsm-one-program-XXXXXX";
  const int file = mkstemp(path.data());
  REQUIRE(file >= 0);
  std::array<int, 2> told{};
  REQUIRE(pipe(told.data()) == 0);
  /// A child that asks twice, says `word` and stays.
  const auto program = [&](char word) {
    std::fflush(nullptr);
    const pid_t pid = fork();
    REQUIRE(pid >= 0);
    if (pid == 0) {
      if (std::freopen("/dev/null", "w", stderr) == nullptr) _exit(9);
      bdsmtest::one_program_at_a_time("a test", path.c_str());
      bdsmtest::one_program_at_a_time("a test", path.c_str());
      if (write(told[1], &word, 1) != 1) _exit(8);
      for (;;) pause();
    }
    return pid;
  };
  /// What a child says within so many milliseconds; '-': nothing.
  const auto heard = [&](int ms) {
    pollfd p{told[0], POLLIN, 0};
    char word = '-';
    if (poll(&p, 1, ms) == 1 && read(told[0], &word, 1) != 1) word = '?';
    return word;
  };
  const pid_t first = program('1');
  CHECK(heard(10'000) == '1');
  CHECK(flock(file, LOCK_EX | LOCK_NB) != 0);
  const pid_t second = program('2');
  CHECK(heard(200) == '-');
  kill(first, SIGKILL);
  CHECK(wait_child(first) == -1);
  CHECK(heard(10'000) == '2');
  kill(second, SIGKILL);
  CHECK(wait_child(second) == -1);
  CHECK(flock(file, LOCK_EX | LOCK_NB) == 0);
  for (const int f : {file, told[0], told[1]}) close(f);
  unlink(path.c_str());
}
