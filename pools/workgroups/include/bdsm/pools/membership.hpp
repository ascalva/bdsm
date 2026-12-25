#pragma once
// -- Pools / Membership: which workgroup each worker is in, and who drives the private one -----------------
// OBJECT:    Membership<RingTraits, IntervalTraits, Counter>, a real-time pool's WorkerGroups on macOS: the
//            pool's private interval (work_interval.hpp), the ring of the host's workgroups
//            (workgroup_ring.hpp), and each worker's place, one at a time: the private interval, the
//            workgroup in a slot of the ring, or none; Workgroup, that place; GroupsReport, what a front
//            end reports of it.
// INVARIANT: a worker is in one workgroup at most, and leaves one before it joins another; only a worker
//            whose real-time class was accepted joins any; it changes workgroup only between its blocks (at
//            its start, at a wake that finds the ring moved or the interval given up, and at its stop),
//            never inside a region or a job, and tries a join that failed again only when the ring has moved
//            once more; the driver starts and finishes the private interval once each per block it joins,
//            with the block's stamps, only while it is in that interval itself; that interval is not used
//            if no worker could join it at the start, and is given up if its driver cannot come back to it;
//            every worker is in none by the time its thread returns; prepare() and release() refuse while a
//            worker runs.
// ENFORCED:  test: test_workgroups.cpp's "membership: ..." cases (the whole sequence interval, ring, null,
//            ring, stop, with workers asleep through it; joins that fail; the interval given up after 8
//            failed blocks, or when its driver cannot come back; the ring giving up; the teardown orders; a
//            random life with random failures, no rule of libdispatch broken in any of them, by the fake
//            traits' record), "workgroups: the twin's bits ..." (Level 0 with the membership moving under the
//            jobs) and "workgroups: the probe ..." (nothing in a region; the named calls outside it); static:
//            block_entry, block_exit, push and wants_stamps are BDSM_NONBLOCKING, compiled from a nonblocking
//            function (pools/workgroups/header_check.cpp), and RealtimeSanitizer watches them run in CI's
//            macos-pools job; convention: declared before the pool it is given to, so that it outlives the
//            workers.
// SEE:       ADR-0003 5.6 (the AU's, the Standalone's and the VST3's workgroups), 5.8 and 5.2's P6 note, its
//            items (d), (e) and (h) (the calls a worker may make, and who drives) and its line of 2026-12-22
//            on a ring that gives up; the P6 plan's P6.3 and question 10 (the private interval as every
//            format's initial state); block_pool.hpp (WorkerGroups, the seam this implements, and the
//            worker's loop that calls it).
//
// One worker, one workgroup. macOS lets a thread be in one workgroup at a time, and a join or a leave acts on
// the thread that calls it. So each worker carries its own membership, and changes it where it may make a
// system call: at its start, at its stop, and between waking for a block and opening its region.
//
// Where a worker should be. When the pool starts, in the private interval, for every plug-in format: a VST3
// host never delivers a workgroup, and an AU host may not deliver one for a render thread that has none.
// From then on the ring's word decides, read at each wake (one load, if it has not moved):
//
//   the ring says             the worker goes to
//   interval                  the private interval; none, if that was given up, was never made, has no
//                             driver, or refuses it
//   a slot's workgroup        that workgroup; none, if the join fails (the device has gone, for one)
//
// It says "interval" while the host has delivered nothing, after a null, and from the moment it gives up
// (it is full, or was changed too often: workgroup_ring.hpp) until the next prepare.
//
// A worker parked through all this changes nothing: it follows the ring when it next wakes, in one step,
// however often the ring moved. So for a while some workers may sit in the interval and others in the host's
// workgroup. None of them works in the one it is leaving, since it changes before it takes a unit. But it
// wakes where the old one puts it, and that block may start on an efficiency core (work_interval.hpp: an
// interval must be driven).
//
// The driver. In the host's workgroup the host marks the cycles; in the private interval one of the workers
// must (work_interval.hpp), the driver, fixed when the pool starts. Its block, in the pool's calls:
//
//   block_entry(w, facts, true)     follow the ring; if in the interval: start(the facts' stamps)
//   its region: the jobs
//   block_exit(w, facts)            finish, if that start succeeded
//   park
//
// Undriven, the interval is worse than none (work_interval.hpp). So it is not used without a driver: if no
// worker could join it at the start there is none, and no worker goes there later; and if the driver cannot
// come back to it from the host's workgroup, the interval is given up, until the next prepare.
//
// One case is left: the driver is in the interval but the blocks do not admit it, while a worker they do
// admit works there undriven. It takes a call that fails for one worker alone, which was never seen:
//   - The caller's class is refused for the driver. BlockPool::apply_caller_class then leaves it out of the
//     blocks until a later call matches it.
//   - A worker numbered below the driver, whose join failed at the start, comes into the interval from the
//     host's workgroup later. A block with too few participants for both admits that one alone.
// GroupsReport::missed then rises while IntervalCounts::started stands still.
//
// The stamps are the front end's, given to the pool before each block (set_block_timing), and only wanted
// while the workers belong in the interval: wants_stamps() tells the front end. The blocks it does not cover
// meanwhile are counted, by why:
//
//   missed         the driver was not in the block: it rested, was not admitted, or slept past its end
//   unstamped      the block's facts carried no stamps
//   failed         the start returned an error (IntervalCounts::start_failures)
//
// The driver sees a block it slept through only as a gap in the blocks' numbers (BlockInfo::seq) at its next
// one, so what it missed after its last block is not counted; and a block on the caller alone (a cap of one,
// or no worker admitted) has no number and is not a missed one. None of this can change a result: wherever a
// worker is, it runs the same units, only sooner or later.
//
// Whose thread is whose. prepare() and release() run where the host prepares and releases the plug-in, with
// the pool stopped: the message thread in most hosts, another ordinary thread in some, never a real-time one
// (P6.5's rule). reclaim() is the message thread's, at any time, also while a prepare runs elsewhere. In
// these headers "the message thread" stands for all of these. push() and wants_stamps() are the audio
// thread's, and the five WorkerGroups calls the pool's. A front end's life with it:
//
//   prepareToPlay                  pool.stop(); groups.prepare(name);
//                                  pool.set_groups(&groups); pool.start(setup, workers)
//   audioWorkgroupContextChanged   groups.push(workgroup)
//   processBlock, at its entry     if (groups.wants_stamps()) pool.set_block_timing({now, now + length})
//   a timer, twice a second        groups.reclaim()
//   releaseResources               pool.stop(); groups.release()
//
// Not here: the interval's calls and errors (work_interval.hpp); the slots, the word and the handshake
// (workgroup_ring.hpp); JUCE's traits and the front end itself (the P6 plan's P6.5).

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/pools/work_interval.hpp"
#include "bdsm/pools/workgroup_ring.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"

namespace bdsm::pools {

// ===========================================================================================================
// Where a worker is, and what a front end reports
// ===========================================================================================================

/// The workgroup a worker is in.
enum class Workgroup : std::uint8_t {
  none = 0,      ///< no workgroup
  interval = 1,  ///< the pool's private interval
  host = 2,      ///< the host's, from the ring
};

/// The blocks from block `from` to the later block `to`, by their numbers on the block word (1 for the next
/// one; the numbers wrap: block_word::next_seq). Pure.
[[nodiscard]] constexpr std::uint32_t blocks_between(std::uint32_t from, std::uint32_t to) noexcept {
  return to >= from ? to - from : to + (block_word::kMaxSeq - from);
}
static_assert(blocks_between(5, 6) == 1 && blocks_between(block_word::kMaxSeq, 1) == 1 &&
              blocks_between(block_word::kMaxSeq - 1, 2) == 3);

/// What a front end reports of its workers' workgroups, a snapshot (the P6 plan's P6.5 logs its changes).
struct GroupsReport {
  int in_none = 0;                 ///< running workers in no workgroup
  int in_interval = 0;             ///< running workers in the private interval
  int in_host = 0;                 ///< running workers in the host's workgroup
  int width = 0;                   ///< PrivateInterval::width(): the threads the system recommends for it
  int driver = 0;                  ///< the private interval's driver; 0: none
  bool interval_out = false;       ///< the private interval was given up, until the next prepare
  RingOut ring_out = RingOut::no;  ///< why the ring gave up, if it has
  std::uint64_t missed = 0;        ///< blocks the driver was not in, while it was in the interval
  std::uint64_t unstamped = 0;     ///< blocks it joined there whose facts carried no stamps
  IntervalCounts interval{};       ///< the private interval's counts since prepare()
  RingCounts ring{};               ///< the ring's counts since it was made
};

// ===========================================================================================================
// Membership
// ===========================================================================================================

/// A real-time pool's workgroups (the overview). One per pool, owned by its front end and declared before
/// the pool. Each function's thread is the overview's; report() may be called from the message thread at any
/// time.
template <GroupTraits RingTraits = OsGroupTraits, IntervalTraits PrivateTraits = OsIntervalTraits,
          class Counter = HardwareCounter>
class Membership final : public WorkerGroups {
 public:
  using Ring = WorkgroupRing<RingTraits, Counter>;  ///< the host's workgroups
  using Interval = PrivateInterval<PrivateTraits>;  ///< the pool's own
  using Group = typename Ring::Group;               ///< what the host delivers
  /// The most participants whose place it keeps: the pools' own bound.
  static constexpr int kMaxParticipants = rt::JobPlan::kMaxParticipants;

  /// No interval and an empty ring; both traits are copied. Off the audio thread.
  explicit Membership(const RingTraits& ring = RingTraits{},
                      const PrivateTraits& interval = PrivateTraits{}) noexcept
      : interval_(interval), ring_(ring) {}
  /// After the pool has stopped: the interval and every workgroup of the ring released.
  ~Membership() = default;
  Membership(const Membership&) = delete;
  Membership& operator=(const Membership&) = delete;

  // -- On the message thread --------------------------------------------------------------------------------

  /// A new private interval named `name`, a ring that gave up open again (one that did not keeps the host's
  /// workgroup), and the counts of blocks at zero. Before the pool's start(), its workers stopped, no push
  /// running. ok; not_ready while a worker runs, nothing changed; out_of_memory if the system gives no
  /// interval: the workers then run in none until the host delivers a workgroup.
  [[nodiscard]] Status prepare(const char* name) noexcept {
    if (running() > 0) return Status::not_ready;
    ring_.reopen();
    ring_.reclaim();
    missed_.store(0, std::memory_order_relaxed);
    unstamped_.store(0, std::memory_order_relaxed);
    return interval_.create(name);
  }

  /// Releases the private interval, and the ring's retired workgroups; the host's current one stays (the
  /// ring's overview: across prepares). After the pool's stop(): not_ready, nothing changed, while a worker
  /// runs.
  Status release() noexcept {
    if (running() > 0) return Status::not_ready;
    ring_.reclaim();
    return interval_.release();
  }

  /// Releases the retired workgroups no worker holds back (WorkgroupRing::reclaim). About twice a second,
  /// while the pool runs or not.
  int reclaim() noexcept { return ring_.reclaim(); }

  // -- On the audio thread ----------------------------------------------------------------------------------

  /// The host delivered `group`, or null (WorkgroupRing::push). The workers follow from the next block on.
  void push(const Group& group) noexcept BDSM_NONBLOCKING { ring_.push(group); }

  /// The next block's stamps are of use: its workers belong in the private interval, and it has a driver.
  /// The front end then gives the pool the block's start and deadline (BlockPool::set_block_timing).
  [[nodiscard]] bool wants_stamps() const noexcept BDSM_NONBLOCKING {
    return ring_.target().ask == RingAsk::interval && drivable();
  }

  // -- The pool's calls (block_pool.hpp's WorkerGroups) -----------------------------------------------------

  /// Worker w's start: into the private interval, if it is real time and the interval was not given up (a
  /// pool started again without a new prepare).
  void worker_started(int w, bool realtime) noexcept override {
    running_.fetch_add(1, std::memory_order_relaxed);
    Worker& me = workers_[index(w)];
    me.runs.store(true, std::memory_order_relaxed);
    me.realtime = realtime;
    me.driving = false;
    me.last_seq = 0;
    ring_.begin_self(w);
    if (realtime && !interval_.out()) join_interval(w, me);
  }

  /// Every worker has started: the driver chosen.
  void workers_started(int workers) noexcept override { interval_.choose_driver(workers); }

  /// Worker w woke for `block`: it follows the ring, whether it joins the block or not; the driver, in the
  /// private interval, then starts it for a block it joins.
  void block_entry(int w, const BlockInfo& block, bool joins) noexcept BDSM_NONBLOCKING override {
    Worker& me = workers_[index(w)];
    if (!me.realtime) return;
    follow(w, me);
    if (w == interval_.driver()) drive(w, me, block, joins);
  }

  /// Worker w left `block`'s loop: the driver finishes what it started.
  void block_exit(int w, const BlockInfo& /*block*/) noexcept BDSM_NONBLOCKING override {
    Worker& me = workers_[index(w)];
    if (!me.driving) return;
    me.driving = false;
    interval_.finish(w);
  }

  /// Worker w's last call: out of its workgroup, whichever it is.
  void worker_stopping(int w) noexcept override {
    Worker& me = workers_[index(w)];
    leave(w, me);
    me.runs.store(false, std::memory_order_relaxed);
    running_.fetch_sub(1, std::memory_order_release);  // the last: prepare() and release() may follow
  }

  // -- Reports ----------------------------------------------------------------------------------------------

  /// The workgroup worker w is in now.
  [[nodiscard]] Workgroup place(int w) const noexcept {
    return workers_[index(w)].place.load(std::memory_order_acquire);
  }
  /// Workers between their start and the end of their stop.
  [[nodiscard]] int running() const noexcept { return running_.load(std::memory_order_acquire); }
  /// Everything a front end reports, on the message thread.
  [[nodiscard]] GroupsReport report() const noexcept {
    GroupsReport r;
    for (const Worker& w : workers_) {
      if (!w.runs.load(std::memory_order_relaxed)) continue;
      switch (w.place.load(std::memory_order_acquire)) {
        case Workgroup::none:
          ++r.in_none;
          break;
        case Workgroup::interval:
          ++r.in_interval;
          break;
        case Workgroup::host:
          ++r.in_host;
          break;
      }
    }
    r.width = interval_.width();
    r.driver = interval_.driver();
    r.interval_out = interval_.out();
    r.ring_out = ring_.out();
    r.missed = missed_.load(std::memory_order_relaxed);
    r.unstamped = unstamped_.load(std::memory_order_relaxed);
    r.interval = interval_.counts();
    r.ring = ring_.counts();
    return r;
  }
  /// The private interval and the ring themselves (tests, and a front end that reads the width).
  [[nodiscard]] Interval& interval() noexcept { return interval_; }
  [[nodiscard]] Ring& ring() noexcept { return ring_; }

 private:
  /// One worker's place, on a granule of its own: written by that worker.
  struct alignas(rt::kSharingGranule) Worker {
    std::atomic<Workgroup> place{Workgroup::none};  ///< the workgroup it is in
    std::atomic<bool> runs{false};                  ///< between its start and its stop
    bool realtime = false;                          ///< its class was accepted: it may join
    bool driving = false;                           ///< the driver: this block's start succeeded
    std::uint32_t last_seq = 0;  ///< the driver: the last block it saw in the interval; 0: none
  };

  /// Worker w's row (a pool's workers are 1 .. kMaxParticipants - 1).
  [[nodiscard]] static std::size_t index(int w) noexcept BDSM_NONBLOCKING {
    return static_cast<std::size_t>(std::clamp(w, 0, kMaxParticipants - 1));
  }
  /// One more in a count that one thread writes at a time.
  static void add(std::atomic<std::uint64_t>& n, std::uint64_t k) noexcept BDSM_NONBLOCKING {
    n.store(n.load(std::memory_order_relaxed) + k, std::memory_order_relaxed);
  }

  /// The private interval has a driver and was not given up: it is worth being in.
  [[nodiscard]] bool drivable() const noexcept BDSM_NONBLOCKING {
    return interval_.driver() != 0 && !interval_.out();
  }
  /// Worker w into the private interval, from none; it stays in none if there is no interval or the join
  /// fails.
  void join_interval(int w, Worker& me) noexcept BDSM_NONBLOCKING {
    if (interval_.join_self(w) != 0) return;
    me.place.store(Workgroup::interval, std::memory_order_release);
  }
  /// Worker w out of whichever workgroup it is in.
  void leave(int w, Worker& me) noexcept BDSM_NONBLOCKING {
    switch (me.place.load(std::memory_order_relaxed)) {
      case Workgroup::none:
        return;
      case Workgroup::interval:
        interval_.leave_self(w);
        break;
      case Workgroup::host:
        ring_.leave_self(w);
        break;
    }
    me.place.store(Workgroup::none, std::memory_order_release);
  }

  /// Worker w goes where it should be (the overview's table). Without news, one load of the ring's word and
  /// one of the interval's flag.
  void follow(int w, Worker& me) noexcept BDSM_NONBLOCKING {
    if (!ring_.changed(w)) {
      // The interval given up is the one other reason to move: everyone leaves it (ADR-0003 5.6).
      if (interval_.out() && me.place.load(std::memory_order_relaxed) == Workgroup::interval) leave(w, me);
      return;
    }
    ring_.sync_self(w, [this, w, &me](const RingTarget& to) noexcept BDSM_NONBLOCKING {
      const bool interval = to.ask == RingAsk::interval && drivable();
      // Still in the interval, and wanted there: the ring came and went while it slept.
      if (interval && me.place.load(std::memory_order_relaxed) == Workgroup::interval) return;
      leave(w, me);
      if (interval) {
        join_interval(w, me);
        // Its driver could not come back: the others leave it at their next wake, or never go there.
        if (w == interval_.driver() && me.place.load(std::memory_order_relaxed) == Workgroup::none)
          interval_.give_up();
      }
      if (to.ask == RingAsk::group && ring_.join_self(w, to.slot) == 0)
        me.place.store(Workgroup::host, std::memory_order_release);
    });
  }

  /// The driver, at block `block`: starts the interval if it is in it and joins the block (the overview), or
  /// counts why not.
  void drive(int w, Worker& me, const BlockInfo& block, bool joins) noexcept BDSM_NONBLOCKING {
    if (me.place.load(std::memory_order_relaxed) != Workgroup::interval) {
      me.last_seq = 0;  // the host's cycles, or none: no block to count
      return;
    }
    const std::uint32_t since = me.last_seq == 0 ? 1 : blocks_between(me.last_seq, block.seq);
    me.last_seq = block.seq;
    if (since > 1) add(missed_, since - 1);  // blocks that opened and closed while it slept
    if (!joins) {
      add(missed_, 1);
      return;
    }
    if (block.timing.start_abs == 0) {
      add(unstamped_, 1);
      return;
    }
    me.driving = interval_.start(w, block.timing);
  }

  Interval interval_;                               ///< the pool's private interval
  Ring ring_;                                       ///< the host's workgroups
  std::atomic<int> running_{0};                     ///< running()
  std::atomic<std::uint64_t> missed_{0};            ///< GroupsReport::missed (the driver's)
  std::atomic<std::uint64_t> unstamped_{0};         ///< GroupsReport::unstamped (the driver's)
  std::array<Worker, kMaxParticipants> workers_{};  ///< worker w's place in workers_[w]
};

}  // namespace bdsm::pools
