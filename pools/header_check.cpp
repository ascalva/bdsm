// -- Pools / Header check: pools/'s headers compiled with the core's rules, never run -----------------------
// OBJECT:    the pools' compile-only check (pm_pools_header_check, an object never linked): each header of
//            pools/include/pm/pools compiled with the core's rules (no exceptions, no RTTI, the warning
//            set), and each call a pool makes or takes on the audio thread made from a nonblocking
//            function.
// INVARIANT: every audio-thread call of the pools is compiled inside a nonblocking function: the wait
//            policies' members (ParkWait, with and without UnitCount), the block pools' begin_block,
//            set_block_timing, run, end_block and last_block on both pools, an escape as the pools
//            write one, the fork epoch's reads, and the plain values and pure rules of topology.hpp and
//            thread_class.hpp; the functions that make system calls (start, stop, quiesce, the thread
//            and topology calls, the fork guard's install) are compiled in ordinary functions.
// ENFORCED:  static: -Werror=function-effects on this object (pools/CMakeLists.txt, wherever the compiler
//            has -Wfunction-effects: clang 20+), so a blocking call on those paths outside an escape's
//            marks fails every build that has the flag, the dev build included.
// SEE:       pools/include/pm/pools/escape.hpp (the escapes' marks); block_pool.hpp (the calls checked);
//            park_wait.hpp; pools/CMakeLists.txt; tests/cpp/test_block_pool.cpp (the same calls from a
//            nonblocking block function, run).
//
// Compiles pools/'s headers with the core's rules (pools/CMakeLists.txt): every policy's members
// instantiated inside a nonblocking function, so -Wfunction-effects sees each escape; every type a
// pool reads on the audio thread used inside one too, and the block pools' calls on the audio thread
// (begin_block, run, end_block and the rest) made from one, as a plugin's block function makes them;
// and the functions that make system calls compiled in an ordinary function, never in a nonblocking
// one (where -Wfunction-effects would reject them). -Wfunction-effects is an error here wherever the
// compiler has it (pools/CMakeLists.txt). Nothing here runs: the object is never linked.
#include <atomic>
#include <cstdint>

#include "pm/config.hpp"
#include "pm/pools/block_pool.hpp"
#include "pm/pools/escape.hpp"
#include "pm/pools/fork_guard.hpp"
#include "pm/pools/park_wait.hpp"
#include "pm/pools/thread_class.hpp"
#include "pm/pools/topology.hpp"
#include "pm/rt/executor.hpp"
#include "pm/rt/sync.hpp"

namespace {

// ParkWait, with no hooks and with the offline pool's (UnitCount), as the job code calls it.
template <class Wait>
[[maybe_unused]] void check_wait(pm::rt::Progress& progress, const std::atomic<bool>& ready,
                                 void* wait_ctx) noexcept PM_NONBLOCKING {
  Wait wait(wait_ctx);
  const pm::rt::SwitchPoint at{};
  if (wait.before_claim(at) == pm::rt::ClaimAdvice::claim) wait.unit_boundary(at);
  wait.wait_for(at, [&] { return ready.load(std::memory_order_acquire); }, progress);
  wait.signal(progress);
  wait.relax();
}
[[maybe_unused]] void check_park_wait(pm::rt::Progress& progress, const std::atomic<bool>& ready,
                                      pm::pools::ParticipantRecord& record) noexcept PM_NONBLOCKING {
  check_wait<pm::pools::ParkWait<>>(progress, ready, nullptr);
  check_wait<pm::pools::ParkWait<pm::pools::UnitCount>>(progress, ready, &record);
}

// block_pool.hpp: the caller's calls inside a nonblocking block function, as a plugin's processBlock
// makes them, on the spin pool (whose run() has no escape) and on the offline pool (whose run() has the
// rejoin wake, an escape): a block, its stamps, two jobs, its end and its statistics.
template <class Pool>
[[maybe_unused]] int check_block(Pool& pool, const pm::rt::Job& job) noexcept PM_NONBLOCKING {
  pool.set_block_timing(pm::pools::BlockTiming{1, 2});
  int ok = 0;
  if (pool.begin_block(7, pool.max_participants()) == pm::Status::ok) ++ok;
  if (pool.run(job, 1) == pm::Status::ok) ++ok;
  if (pool.run(job, pool.max_participants()) == pm::Status::ok) ++ok;
  pool.end_block();
  const pm::pools::BlockStats& stats = pool.last_block();
  return ok + stats.joined + stats.rested + static_cast<int>(stats.units[0]);
}
[[maybe_unused]] int check_block_pools(pm::pools::BlockPool<pm::rt::SpinWait>& spin,
                                       pm::pools::OfflinePool& offline,
                                       const pm::rt::Job& job) noexcept PM_NONBLOCKING {
  return check_block(spin, job) + check_block(offline, job);
}

// block_pool.hpp's lifecycle and reports (off the audio thread), in an ordinary function.
[[maybe_unused]] int check_block_pool_lifecycle() noexcept {
  pm::pools::OfflinePool pool(4);
  int n = pool.start(pm::pools::WorkerSetup{}, 3) == pm::Status::ok ? 1 : 0;
  pool.quiesce();
  n += pool.workers() + pool.class_matched() + static_cast<int>(pool.worker_counts(1).joins);
  pool.stop();
  return n + static_cast<int>(pool.dead());
}

// escape.hpp: an escape as the pools write one, RealtimeOff in a nonblocking body between the marks.
PM_POOLS_ESCAPE_BEGIN
[[maybe_unused]] void check_escape(std::atomic<std::uint32_t>& word) noexcept PM_NONBLOCKING {
  [[maybe_unused]] const pm::pools::RealtimeOff off{};
  word.notify_all();
}
PM_POOLS_ESCAPE_END

// fork_guard.hpp: the epoch's reads, as a pool's begin_block, run and quiesce make them.
[[maybe_unused]] bool check_fork_epoch(std::uint32_t born) noexcept PM_NONBLOCKING {
  return pm::pools::forked_since(born) || pm::pools::fork_epoch() == born;
}

// topology.hpp and thread_class.hpp: their values (plain copies a pool may read on the audio
// thread) and their pure rules, inside a nonblocking function.
[[maybe_unused]] int check_values(const pm::pools::Topology& topology,
                                  const pm::pools::WorkerSetup& setup) noexcept PM_NONBLOCKING {
  const pm::pools::Topology from_cpus = pm::pools::topology_from_cpus(topology.usable_cpus);
  const pm::pools::Topology from_keys =
      pm::pools::topology_from_keys([](const char* /*name*/, long long& value) {
        value = 4;
        return true;
      });
  const pm::pools::OwnClass seen{};
  const bool interactive = setup.cls == pm::pools::ThreadClass::interactive &&
                           pm::pools::check_setup(setup) == pm::Status::ok && !seen.realtime;
  const pm::pools::QosRaise raise = pm::pools::QosRaise::unsupported;
  return from_cpus.cluster_cores + from_keys.levels + (interactive ? 1 : 0) + static_cast<int>(raise);
}

// The functions that make system calls (off the audio thread), compiled with the core's rules in an
// ordinary function.
void* check_entry(void* arg) noexcept { return arg; }
[[maybe_unused]] int check_system_calls() noexcept {
  const pm::pools::Topology topology = pm::pools::read_topology();
  const pm::pools::OwnClass own = pm::pools::read_own_class();
  const bool interactive = pm::pools::own_class_is(pm::pools::ThreadClass::interactive);
  pm::pools::touch_own_stack(pm::pools::kDefaultTouchBytes);
  pm::pools::ThreadHandle thread{};
  if (pm::pools::create_thread(pm::pools::WorkerSetup{}, &check_entry, nullptr, thread) == pm::Status::ok) {
    pm::pools::join_thread(thread);
  }
  const pm::pools::ScopedInteractiveQos qos;
  const bool guarded = pm::pools::install_fork_guard() == pm::Status::ok && pm::pools::fork_guard_installed();
  return topology.levels + own.policy + (interactive ? 1 : 0) + static_cast<int>(qos.outcome()) +
         (guarded ? 1 : 0);
}

}  // namespace
