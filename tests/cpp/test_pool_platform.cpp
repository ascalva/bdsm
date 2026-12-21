// -- Tests / the pools' platform parts: the topology and the fork guard -------------------------------------
// OBJECT:    the tests of pools/'s platform headers (the P6 plan, P6.1): topology.hpp's rules and
//            fallbacks and read_topology() against the system's own answers; fork_guard.hpp's epoch
//            in forked children.
// INVARIANT: every claim below is checked where it is about: the rules on a fake sysctl, read_topology()
//            against the system as the test reads it its own way, a child's epoch in the child; a child
//            the test waits for and that runs past 10 s is killed, and the test fails; between fork and
//            _exit a child only reads atomics, forks and waits.
// ENFORCED:  test (these); the cases that fork are in the tsan label, RUN_SERIAL, with a TIMEOUT
//            (tests/cpp/CMakeLists.txt); no case spins, so none needs a watchdog.
// SEE:       pools/include/pm/pools/{topology,fork_guard}.hpp; ADR-0003 5.5, 5.7 and 5.2's P6 note of
//            2026-12-20 (item (g)).
//
// Why these tests. The pools size themselves by the topology, so its rules must give sane counts
// when a virtual machine hides the keys (CI's 3-vCPU macOS runner may), and must read the fastest
// tier by index, never by name (M5's tiers are "super" and "performance"). A pool from before a fork
// must know it is dead, so the epoch is read in real children.
//
// How. The topology's rules run on a fake sysctl that records every key it is asked for, and
// read_topology() is compared with the same sources read the test's own way. Forks: the child exits
// with a code that says what it read.
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <signal.h>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#include <catch2/catch_test_macros.hpp>

#include "pm/config.hpp"
#include "pm/pools/fork_guard.hpp"
#include "pm/pools/topology.hpp"

#if defined(__APPLE__)
#include <sys/sysctl.h>
#elif defined(__linux__)
#include <sched.h>
#endif

namespace {

using pm::Status;
using pm::pools::Topology;

// ===========================================================================================================
// Helpers
// ===========================================================================================================

/// Topology's ordering and ranges (its INVARIANT), for any result.
void check_ordering(const Topology& t) {
  CHECK(t.levels >= 1);
  CHECK(t.cluster_cores >= 1);
  CHECK(t.cluster_cores <= t.performance_cores);
  CHECK(t.performance_cores <= t.usable_cpus);
  CHECK(t.usable_cpus <= pm::pools::kMaxTopologyCount);
  CHECK(t.levels <= pm::pools::kMaxTopologyCount);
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
    return pm::pools::topology_from_keys(
        [this](const char* name, long long& value) { return read(name, value); });
  }
};

/// The four keys topology_from_keys may read: tier 0 by its index, never a name, never tier 1.
const std::set<std::string> kAllowedKeys = {"hw.ncpu", "hw.nperflevels", "hw.perflevel0.physicalcpu",
                                            "hw.perflevel0.cpusperl2"};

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
    CHECK(c.usable_cpus == pm::pools::kMaxTopologyCount);
    CHECK(c.levels == pm::pools::kMaxTopologyCount);
    check_ordering(c);
  }
  SECTION("Linux's rule: one level, every count the usable CPUs") {
    const Topology t = pm::pools::topology_from_cpus(6);
    CHECK(t.levels == 1);
    CHECK(t.performance_cores == 6);
    CHECK(t.cluster_cores == 6);
    CHECK(t.usable_cpus == 6);
    CHECK_FALSE(t.from_sysctl);
    for (const long long bad : {0LL, -3LL}) {
      const Topology u = pm::pools::topology_from_cpus(bad);
      CHECK(u.usable_cpus == 1);
      check_ordering(u);
    }
    STATIC_REQUIRE(pm::pools::topology_from_cpus(3).cluster_cores == 3);  // a constant expression
  }
}

// Claim: read_topology() gives what the system itself answers, by the rules above. Method: the test
// reads the same sources its own way (sysctlbyname on macOS, sched_getaffinity on Linux) and compares.
TEST_CASE("topology: read_topology() on this machine, against the system's own answers", "[topology]") {
  const Topology t = pm::pools::read_topology();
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
  CHECK(pm::pools::usable_cpu_count() == t.usable_cpus);
}

// ===========================================================================================================
// The fork guard
// ===========================================================================================================

// Claim: without the guard, a child reads the epoch its parent had (the plugin's case: its pools
// never think they are dead). Method: a child that exits 0 only if it reads the parent's epoch. The
// guard cannot be removed once installed, so this runs first in a process, as ctest runs every case
// (each in a process of its own); in a process that has installed it already it is skipped.
TEST_CASE("fork guard: not installed, a fork leaves the epoch as it was", "[fork][tsan]") {
  if (pm::pools::fork_guard_installed())
    SKIP("this process installed the guard already (run cases one by one)");
  const std::uint32_t before = pm::pools::fork_epoch();
  const pid_t pid = fork();
  REQUIRE(pid >= 0);
  if (pid == 0) _exit(pm::pools::fork_epoch() == before && !pm::pools::forked_since(before) ? 0 : 1);
  CHECK(wait_child(pid) == 0);
  CHECK(pm::pools::fork_epoch() == before);
}

// Claim: with the guard installed (by any number of calls, one handler), a child reads the epoch one
// more than its parent did, and forked_since() true; a grandchild reads two more; the parent's epoch
// never changes. Method: a child that checks its own epoch, forks a grandchild that checks its own,
// and exits with a code that says which check failed; the parent waits (10 s bound) and checks its
// own epoch after.
TEST_CASE("fork guard: a child of fork() reads the epoch one more, and its parent's is unchanged",
          "[fork][tsan]") {
  REQUIRE(pm::pools::install_fork_guard() == Status::ok);
  REQUIRE(pm::pools::install_fork_guard() == Status::ok);  // a second call registers nothing more
  REQUIRE(pm::pools::fork_guard_installed());
  const std::uint32_t before = pm::pools::fork_epoch();
  const pid_t pid = fork();
  REQUIRE(pid >= 0);
  if (pid == 0) {
    // The child: only atomic reads, fork, waitpid and _exit (async-signal-safe).
    if (pm::pools::fork_epoch() != before + 1) _exit(1);
    if (!pm::pools::forked_since(before)) _exit(2);
    const pid_t grandchild = fork();
    if (grandchild < 0) _exit(3);
    if (grandchild == 0) _exit(pm::pools::fork_epoch() == before + 2 ? 0 : 4);
    int status = 0;
    if (waitpid(grandchild, &status, 0) != grandchild || !WIFEXITED(status)) _exit(5);
    if (pm::pools::fork_epoch() != before + 1) _exit(6);  // the grandchild's fork left the child's alone
    _exit(WEXITSTATUS(status));
  }
  const int status = wait_child(pid);
  INFO(
      "the child's code: 0 every check passed; 1 its epoch, 2 forked_since, 3 the grandchild's fork, 4 the "
      "grandchild's epoch, 5 its wait, 6 the child's epoch after it; -1 a signal, -2 past 10 s");
  CHECK(status == 0);
  CHECK(pm::pools::fork_epoch() == before);
  CHECK_FALSE(pm::pools::forked_since(before));
}
