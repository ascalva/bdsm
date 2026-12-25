// -- Pools / Workgroups header check: the three headers compiled with the core's rules, never run ----------
// OBJECT:    the workgroups' compile-only check (bdsm_pools_workgroups_header_check, an object never linked):
//            work_interval.hpp, workgroup_ring.hpp and membership.hpp compiled with the core's rules (no
//            exceptions, no RTTI, the warning set), on the system's own traits.
// INVARIANT: every call the audio thread makes (Membership's push and wants_stamps, the ring's push and
//            target) and every call a worker makes once per block (block_entry and block_exit, and below
//            them join_self, leave_self, sync_self, start and finish) is compiled inside a nonblocking
//            function; the message thread's calls (prepare, reclaim, release, create, clear, report) and
//            the workers' start and stop are compiled in ordinary ones.
// ENFORCED:  static: -Werror=function-effects on this object (pools/workgroups/CMakeLists.txt, wherever the
//            compiler has -Wfunction-effects: Apple clang 21 here, clang 20+), so an unmarked call on those
//            paths fails every macOS build, the dev build included.
// SEE:       pools/header_check.cpp (the same for bdsm::pools); escape.hpp (the marks); tests/cpp/
//            test_workgroups.cpp (the same calls, run).
//
// The production types are instantiated whole (Membership<> and the two classes it is made of), so that
// every member compiles, used or not; then the calls are made as their callers make them: the audio thread's
// from a nonblocking function, as a plugin's block function would, and the workers' through the seam the
// pool uses (WorkerGroups).
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/membership.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/pools/work_interval.hpp"
#include "bdsm/pools/workgroup_ring.hpp"

template class bdsm::pools::PrivateInterval<>;
template class bdsm::pools::WorkgroupRing<>;
template class bdsm::pools::Membership<>;

namespace {

// The audio thread's calls: a delivery, and the stamps a block needs, given to the pool before the block.
[[maybe_unused]] void check_audio_thread(bdsm::pools::Membership<>& groups,
                                         bdsm::pools::RealtimePool<bdsm::pools::TimedSpin>& pool,
                                         os_workgroup_t delivered, std::uint64_t entry,
                                         std::uint64_t length) noexcept BDSM_NONBLOCKING {
  groups.push(delivered);
  if (groups.wants_stamps()) pool.set_block_timing(bdsm::pools::BlockTiming{entry, entry + length});
}

// A worker's calls around a block, as the pool makes them (through the seam) and as Membership does.
[[maybe_unused]] void check_worker_block(bdsm::pools::WorkerGroups& groups,
                                         const bdsm::pools::BlockInfo& block) noexcept BDSM_NONBLOCKING {
  groups.block_entry(1, block, true);
  groups.block_exit(1, block);
}
[[maybe_unused]] int check_worker_calls(bdsm::pools::PrivateInterval<>& interval,
                                        bdsm::pools::WorkgroupRing<>& ring) noexcept BDSM_NONBLOCKING {
  int errors = interval.join_self(1);
  if (interval.start(1, bdsm::pools::BlockTiming{1, 2})) interval.finish(1);
  interval.leave_self(1);
  if (ring.changed(1)) {
    ring.sync_self(1, [&](const bdsm::pools::RingTarget& to) noexcept BDSM_NONBLOCKING {
      ring.leave_self(1);
      if (to.ask == bdsm::pools::RingAsk::group) errors += ring.join_self(1, to.slot);
    });
  }
  return errors + interval.driver() + static_cast<int>(ring.target().slot) +
         static_cast<int>(ring.out() == bdsm::pools::RingOut::no) + static_cast<int>(interval.out());
}

// A front end's life with them, off the audio thread.
[[maybe_unused]] int check_message_thread() noexcept {
  bdsm::pools::Membership<> groups;  // declared before the pool: it outlives the workers
  bdsm::pools::RealtimePool<bdsm::pools::TimedSpin> pool(4);
  bdsm::pools::WorkerSetup setup{};
  setup.cls = bdsm::pools::ThreadClass::realtime;
  setup.period_s = 128.0 / 48000.0;
  int ok = groups.prepare("bdsm header check") == bdsm::Status::ok ? 1 : 0;
  if (pool.set_groups(&groups) == bdsm::Status::ok && pool.start(setup, 3) == bdsm::Status::ok) ++ok;
  ok += groups.reclaim();
  const bdsm::pools::GroupsReport report = groups.report();
  pool.stop();
  if (groups.release() == bdsm::Status::ok) ++ok;
  return ok + report.in_interval + report.width + static_cast<int>(groups.place(1));
}

}  // namespace
