// Compiles pools/'s headers with the core's rules (pools/CMakeLists.txt): every policy's members
// instantiated inside a nonblocking function, so -Wfunction-effects sees each escape; every type a
// pool reads on the audio thread used inside one too; and the functions that make system calls
// compiled in an ordinary function, never in a nonblocking one (where -Wfunction-effects would
// reject them). Nothing here runs: the object is never linked.
#include <atomic>
#include <cstdint>

#include "pm/config.hpp"
#include "pm/pools/escape.hpp"
#include "pm/pools/park_wait.hpp"
#include "pm/pools/topology.hpp"
#include "pm/rt/sync.hpp"

namespace {

[[maybe_unused]] void check_park_wait(pm::rt::Progress& progress,
                                      const std::atomic<bool>& ready) noexcept PM_NONBLOCKING {
  pm::pools::ParkWait<> wait(nullptr);
  const pm::rt::SwitchPoint at{};
  if (wait.before_claim(at) == pm::rt::ClaimAdvice::claim) wait.unit_boundary(at);
  wait.wait_for(at, [&] { return ready.load(std::memory_order_acquire); }, progress);
  wait.signal(progress);
  wait.relax();
}

// escape.hpp: an escape as the pools write one, RealtimeOff in a nonblocking body between the marks.
PM_POOLS_ESCAPE_BEGIN
[[maybe_unused]] void check_escape(std::atomic<std::uint32_t>& word) noexcept PM_NONBLOCKING {
  [[maybe_unused]] const pm::pools::RealtimeOff off{};
  word.notify_all();
}
PM_POOLS_ESCAPE_END

// topology.hpp: its values (plain copies a pool may read on the audio thread) and its pure rules,
// inside a nonblocking function.
[[maybe_unused]] int check_values(const pm::pools::Topology& topology) noexcept PM_NONBLOCKING {
  const pm::pools::Topology from_cpus = pm::pools::topology_from_cpus(topology.usable_cpus);
  const pm::pools::Topology from_keys =
      pm::pools::topology_from_keys([](const char* /*name*/, long long& value) {
        value = 4;
        return true;
      });
  return from_cpus.cluster_cores + from_keys.levels;
}

// The functions that make system calls (off the audio thread), compiled with the core's rules in an
// ordinary function.
[[maybe_unused]] int check_system_calls() noexcept {
  const pm::pools::Topology topology = pm::pools::read_topology();
  return topology.levels + pm::pools::usable_cpu_count();
}

}  // namespace
