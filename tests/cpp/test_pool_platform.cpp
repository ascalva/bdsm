// -- Tests / the pools' platform parts: the topology --------------------------------------------------------
// OBJECT:    the tests of pools/'s platform headers (the P6 plan, P6.1): topology.hpp's rules and
//            fallbacks, and read_topology() against the system's own answers.
// INVARIANT: every claim below is checked against an answer of its own: the rules on a fake sysctl
//            that records every key it is asked for, read_topology() against the system as the test
//            reads it its own way.
// ENFORCED:  test (these); no case creates a thread or forks; every case has a TIMEOUT
//            (tests/cpp/CMakeLists.txt).
// SEE:       pools/include/pm/pools/topology.hpp; ADR-0003 5.5 and 5.2's P6 note of 2026-12-20 (item
//            (g)).
//
// Why these tests. The pools size themselves by the topology, so its rules must give sane counts
// when a virtual machine hides the keys (CI's 3-vCPU macOS runner may), and must read the fastest
// tier by index, never by name (M5's tiers are "super" and "performance").
//
// How. The topology's rules run on a fake sysctl that records every key it is asked for, and
// read_topology() is compared with the same sources read the test's own way.
#include <cstddef>
#include <map>
#include <set>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "pm/config.hpp"
#include "pm/pools/topology.hpp"

#if defined(__APPLE__)
#include <sys/sysctl.h>
#elif defined(__linux__)
#include <sched.h>
#endif

namespace {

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
