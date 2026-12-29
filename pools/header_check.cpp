// -- Pools / Header check: pools/'s headers compiled with the core's rules, never run -----------------------
// OBJECT:    the pools' compile-only check (bdsm_pools_header_check, an object never linked): each header of
//            pools/include/bdsm/pools compiled with the core's rules (no exceptions, no RTTI, the warning
//            set), and each call a pool makes or takes on the audio thread made from a nonblocking
//            function.
// INVARIANT: every audio-thread call of the pools is compiled inside a nonblocking function: the wait
//            policies' members (ParkWait, with and without UnitCount, and TimedSpin, with the counter), the
//            block pools' begin_block, set_block_timing, run, end_block, last_block and their class and
//            readiness reports on the three pools (the spin pool, RealtimePool<TimedSpin> and OfflinePool),
//            the stall detector's, the adaptive cap's, the late watch's and the common pause's members and
//            the budget's, an escape as the pools write one, the fork epoch's reads, the caller's name put in
//            its slot, the CPU a thread is on and its group of cores, and the plain values and pure rules of
//            topology.hpp and thread_class.hpp (the clamp among them);
//            the functions that make system calls (start, stop, quiesce, apply_caller_class, the
//            thread, class and topology calls, the way out of the real-time class among them, the caller's
//            class read, the page touch, the wiring of memory, the counter's measurement, the fork guard's
//            install) are compiled in ordinary functions.
// ENFORCED:  static: -Werror=function-effects on this object (pools/CMakeLists.txt, wherever the compiler
//            has -Wfunction-effects: clang 20+), so a blocking call on those paths outside an escape's
//            marks fails every build that has the flag, the dev build included.
// SEE:       pools/include/bdsm/pools/escape.hpp (the escapes' marks); block_pool.hpp (the calls checked);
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

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/caller_class.hpp"
#include "bdsm/pools/core_group.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/fork_guard.hpp"
#include "bdsm/pools/late_watch.hpp"
#include "bdsm/pools/page_rounds.hpp"
#include "bdsm/pools/page_touch.hpp"
#include "bdsm/pools/park_wait.hpp"
#include "bdsm/pools/participation.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/pools/topology.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

namespace {

/// One wait policy, every member of it that the job code calls.
template <class Wait>
[[maybe_unused]] void check_wait(bdsm::rt::Progress& progress, const std::atomic<bool>& ready,
                                 void* wait_ctx) noexcept BDSM_NONBLOCKING {
  Wait wait(wait_ctx);
  const bdsm::rt::SwitchPoint at{};
  if (wait.before_claim(at) == bdsm::rt::ClaimAdvice::claim) wait.unit_boundary(at);
  wait.wait_for(at, [&] { return ready.load(std::memory_order_acquire); }, progress);
  wait.signal(progress);
  wait.relax();
}
/// ParkWait, with no hooks and with the offline pool's (UnitCount), as the job code calls it.
[[maybe_unused]] void check_park_wait(bdsm::rt::Progress& progress, const std::atomic<bool>& ready,
                                      bdsm::pools::ParticipantRecord& record) noexcept BDSM_NONBLOCKING {
  check_wait<bdsm::pools::ParkWait<>>(progress, ready, nullptr);
  check_wait<bdsm::pools::ParkWait<bdsm::pools::UnitCount>>(progress, ready, &record.clock);
}

/// timed_spin.hpp: the counter and TimedSpin (with and without a record), as the job code calls it.
[[maybe_unused]] std::uint64_t check_timed_spin(bdsm::rt::Progress& progress, const std::atomic<bool>& ready,
                                                bdsm::pools::WaitClock& clock) noexcept BDSM_NONBLOCKING {
  check_wait<bdsm::pools::TimedSpin>(progress, ready, nullptr);
  check_wait<bdsm::pools::TimedSpin>(progress, ready, &clock);
  check_wait<bdsm::pools::BasicTimedSpin<bdsm::pools::HardwareCounter, 16>>(progress, ready, &clock);
  clock.reset();
  return bdsm::pools::counter_now() +
         static_cast<std::uint64_t>(bdsm::pools::wait_site(bdsm::rt::Switch::wait_count));
}

/// block_pool.hpp: the caller's calls inside a nonblocking block function, as a plugin's processBlock makes
/// them: a block, its stamps, two jobs, its end and its statistics.
template <class Pool>
[[maybe_unused]] int check_block(Pool& pool, const bdsm::rt::Job& job) noexcept BDSM_NONBLOCKING {
  pool.set_block_timing(bdsm::pools::BlockTiming{1, 2});
  int ok = 0;
  if (pool.begin_block(7, pool.max_participants()) == bdsm::Status::ok) ++ok;
  if (pool.run(job, 1) == bdsm::Status::ok) ++ok;
  if (pool.run(job, pool.max_participants()) == bdsm::Status::ok) ++ok;
  pool.end_block();
  const bdsm::pools::BlockStats& stats = pool.last_block();
  return ok + stats.joined + stats.rested + static_cast<int>(stats.units[0]);
}
/// Those calls on the spin pool and the real-time pool (whose run() has no escape) and on the offline pool
/// (whose run() has the rejoin wake, an escape), and the reports of the workers' classes.
[[maybe_unused]] int check_block_pools(bdsm::pools::BlockPool<bdsm::rt::SpinWait>& spin,
                                       bdsm::pools::RealtimePool<bdsm::pools::TimedSpin>& realtime,
                                       bdsm::pools::OfflinePool& offline,
                                       const bdsm::rt::Job& job) noexcept BDSM_NONBLOCKING {
  const int ready = realtime.ready_workers() + realtime.gave_up() + static_cast<int>(realtime.ready_mask()) +
                    (realtime.class_pending() ? 1 : 0) + (realtime.class_unmatched() ? 1 : 0);
  return check_block(spin, job) + check_block(realtime, job) + check_block(offline, job) + ready;
}

/// participation.hpp and the budget: the front end's calls after each block, on the audio thread.
[[maybe_unused]] int check_participation(bdsm::pools::StallDetector& stall,
                                         bdsm::pools::AdaptiveCap& adaptive,
                                         bdsm::pools::ProcessBudget& budget,
                                         const bdsm::pools::BlockStats& stats) noexcept BDSM_NONBLOCKING {
  const bool fired = stall.after_block(stats, 0.003);
  const int moved = adaptive.after_block(stats, 0.003);
  const int granted = budget.reserve(3);
  budget.release(granted);
  return stall.cap(4) + adaptive.cap(4) + moved + (fired ? 1 : 0) + granted +
         (adaptive.bad(stats, 0.003) ? 1 : 0) + static_cast<int>(stall.threshold_s(0.003) > 0.0);
}

/// late_watch.hpp: the front end's calls before, around and after a block, and what its report asks.
[[maybe_unused]] int check_late_watch(bdsm::pools::CommonPause& common,
                                      bdsm::pools::LateWatch& watch) noexcept BDSM_NONBLOCKING {
  if (!common.due(1)) {
    common.enter(1);
    common.leave(2);
  }
  const bool found = watch.after_block(1, 2, 0.003, true, common.asleep(2));
  return (found ? 1 : 0) + (watch.away() ? 1 : 0) + static_cast<int>(watch.away_s()) +
         static_cast<int>(watch.found_late() + common.rests()) + common.busy();
}

/// block_pool.hpp's lifecycle and reports (off the audio thread), in an ordinary function.
[[maybe_unused]] int check_block_pool_lifecycle() noexcept {
  bdsm::pools::OfflinePool pool(4);
  int n = pool.start(bdsm::pools::WorkerSetup{}, 3) == bdsm::Status::ok ? 1 : 0;
  pool.quiesce();
  n += pool.workers() + pool.class_matched() + static_cast<int>(pool.worker_counts(1).joins);
  pool.stop();
  bdsm::pools::RealtimePool<bdsm::pools::TimedSpin> realtime(4);
  bdsm::pools::WorkerSetup setup{};
  setup.cls = bdsm::pools::ThreadClass::realtime;
  setup.period_s = 128.0 / 48000.0;
  realtime.set_budget(&bdsm::pools::process_budget());
  if (realtime.start(setup, 3) == bdsm::Status::ok) ++n;
  if (realtime.apply_caller_class(bdsm::pools::read_thread_class(pthread_self())) == bdsm::Status::ok) ++n;
  n += realtime.class_failed() + static_cast<int>(realtime.counter().hz > 0.0);
  realtime.stop();
  return n + static_cast<int>(pool.dead());
}

BDSM_POOLS_ESCAPE_BEGIN
/// escape.hpp: an escape as the pools write one, RealtimeOff in a nonblocking body between the marks.
[[maybe_unused]] void check_escape(std::atomic<std::uint32_t>& word) noexcept BDSM_NONBLOCKING {
  [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
  word.notify_all();
}
BDSM_POOLS_ESCAPE_END

/// fork_guard.hpp: the epoch's reads, as a pool's begin_block, run and quiesce make them.
[[maybe_unused]] bool check_fork_epoch(std::uint32_t born) noexcept BDSM_NONBLOCKING {
  return bdsm::pools::forked_since(born) || bdsm::pools::fork_epoch() == born;
}

/// core_group.hpp: where a thread is, as a pool asks for every job that the thread takes part in.
[[maybe_unused]] int check_core_group(const bdsm::pools::CoreGroups& groups) noexcept BDSM_NONBLOCKING {
  return groups.count() + groups.of(bdsm::pools::current_cpu()) + groups.here();
}

/// topology.hpp and thread_class.hpp: their values (plain copies a pool may read on the audio thread) and
/// their pure rules, inside a nonblocking function.
[[maybe_unused]] int check_values(const bdsm::pools::Topology& topology,
                                  const bdsm::pools::WorkerSetup& setup) noexcept BDSM_NONBLOCKING {
  const bdsm::pools::Topology from_cpus = bdsm::pools::topology_from_cpus(topology.usable_cpus);
  const bdsm::pools::Topology from_keys =
      bdsm::pools::topology_from_keys([](const char* /*name*/, long long& value) {
        value = 4;
        return true;
      });
  const bdsm::pools::OwnClass seen{};
  const bool interactive = setup.cls == bdsm::pools::ThreadClass::interactive &&
                           bdsm::pools::check_setup(setup) == bdsm::Status::ok && !seen.realtime;
  const bdsm::pools::QosRaise raise = bdsm::pools::QosRaise::unsupported;
  const bdsm::pools::TimeConstraint clamped = bdsm::pools::clamp_time_constraint(
      bdsm::pools::TimeConstraint{24000, 24000, 0}, bdsm::pools::TimeConstraintLimits{1200, 1200000});
  const bdsm::pools::CallerClass caller{};
  return from_cpus.cluster_cores + from_keys.levels + (interactive ? 1 : 0) + static_cast<int>(raise) +
         static_cast<int>(clamped.computation) + caller.priority +
         static_cast<int>(bdsm::pools::mach_ticks(1e-3, bdsm::pools::MachTimebase{125, 3}));
}

/// The entry of the thread that check_system_calls() creates: it returns at once.
void* check_entry(void* arg) noexcept { return arg; }
/// The functions that make system calls (off the audio thread), compiled with the core's rules in an ordinary
/// function.
[[maybe_unused]] int check_system_calls() noexcept {
  const bdsm::pools::Topology topology = bdsm::pools::read_topology();
  const bdsm::pools::OwnClass own = bdsm::pools::read_own_class();
  const bool interactive = bdsm::pools::own_class_is(bdsm::pools::ThreadClass::interactive);
  bdsm::pools::touch_own_stack(bdsm::pools::kDefaultTouchBytes);
  bdsm::pools::ThreadHandle thread{};
  if (bdsm::pools::create_thread(bdsm::pools::WorkerSetup{}, &check_entry, nullptr, thread) ==
      bdsm::Status::ok) {
    bdsm::pools::join_thread(thread);
  }
  const bdsm::pools::ScopedInteractiveQos qos;
  const bool guarded =
      bdsm::pools::install_fork_guard() == bdsm::Status::ok && bdsm::pools::fork_guard_installed();
  const bdsm::pools::TimeConstraint pending = bdsm::pools::pending_time_constraint(1e-3);
  bdsm::pools::TimeConstraint read{};
  const bool declared = bdsm::pools::declare_own_time_constraint(pending) == bdsm::Status::ok &&
                        bdsm::pools::read_time_constraint(pthread_self(), read);
  const int priority = bdsm::pools::current_priority(pthread_self());
  const bdsm::Status fifo = bdsm::pools::set_fifo(pthread_self(), SCHED_FIFO, 1);
  const bdsm::Status out = bdsm::pools::leave_realtime();
  const bdsm::pools::CounterInfo counter = bdsm::pools::counter_info();
  return topology.levels + own.policy + (interactive ? 1 : 0) + static_cast<int>(qos.outcome()) +
         (guarded ? 1 : 0) + (declared ? 1 : 0) + priority + static_cast<int>(fifo) + static_cast<int>(out) +
         static_cast<int>(counter.source) + static_cast<int>(bdsm::pools::spin_rate() > 0.0) +
         bdsm::pools::common_pause().busy();
}

/// caller_class.hpp: the audio thread leaves its name.
[[maybe_unused]] void check_caller_name(bdsm::pools::CallerSlot& slot) noexcept BDSM_NONBLOCKING {
  slot.publish();
}
/// And another thread reads its class; page_touch.hpp's calls and page_rounds.hpp's, off the audio thread as
/// well.
[[maybe_unused]] bool check_caller_read(bdsm::pools::CallerSlot& slot) noexcept {
  const auto c = slot.read();
  slot.forget();
  bdsm::pools::PageRounds rounds;
  const bool kept = rounds.keep(&slot, sizeof(slot));
  rounds.go_round();
  if (kept) rounds.let_go(&slot, sizeof(slot));
  return slot.empty() && c.has_value() && bdsm::pools::same_class(*c, *c) &&
         bdsm::pools::touch_image_pages(&slot).pages > 0 && rounds.report().blocks == 0;
}

}  // namespace
