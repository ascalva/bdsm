// -- Tests / Workgroups (macOS): the private interval, the ring of the host's, and each worker's place ------
// OBJECT:    the tests of the P6 plan's step P6.3: pools/workgroups' three headers (work_interval.hpp,
//            workgroup_ring.hpp and membership.hpp) and the seam the real-time pool calls them through
//            (block_pool.hpp's WorkerGroups). They cover the platform's own rules, asked of real
//            intervals; one start and one finish per block; the driver; errors, teardown and the clock on
//            the pretend libdispatch; the ring's handshake, one step at a time and with every thread
//            running; device changes with real workgroups; the serial twin's bits while the membership
//            moves; and the probe's per-thread checks.
// INVARIANT: no case may end the process: what the system would answer by crashing is asked of the fakes
//            only, which count it; every wait for a thread is bounded; what depends on the macOS version or
//            on full cores is reported, not checked.
// ENFORCED:  test (these cases), on macOS in every build of the tests; the threaded ones in the tsan label,
//            RUN_SERIAL, each with a TIMEOUT (tests/cpp/CMakeLists.txt), under the watchdog where a pool
//            runs, but for the probe's case (its counts are the whole process's, a watchdog's thread
//            included); and all of them under RealtimeSanitizer with -Werror=function-effects in CI's
//            macos-pools job.
// SEE:       workgroup_fakes.hpp (the pretend libdispatch, the log of calls); realtime_pool_fixture.hpp (the
//            pool under test, the probe's run); the P6 plan's P6.3 "Tests" and "Mutants"
//            (artifacts/m3/p6/P6-plan.md, gitignored); ADR-0003 5.6 and 5.8.
//
// What these tests show, and how. A workgroup changes no sound: it tells macOS which threads belong together
// and when their work is due. So most of what can go wrong is a broken rule, and most rules are the kind
// that end the host's process. Three means, then:
// - the system itself, for what it really does: joins, starts and finishes on intervals made with
//   AudioWorkIntervalCreate, every call noted in a log (LoggedIntervalTraits), never one it would crash on;
// - a pretend libdispatch (workgroup_fakes.hpp) that knows the rules and counts each breach, for everything
//   that must not happen: made to fail at chosen calls, at random ones, and with its clock moved;
// - the pool's own evidence once more with the workers in workgroups: the serial twin's bits, and the probe's
//   per-thread checks, where the named calls (ADR-0003 5.8) may appear outside a region and nothing inside.
//
// The mutants these cases must fail (scripts/mutants), each tagged with its name: W11, a failed join taken
// for a good one, so that a worker outside the interval may be chosen to drive it ("[W11]"); W12, a slot
// released while a worker is in it ("[W12]"); W15, the workgroup a delivery replaces released there and then,
// on the audio thread ("[W15]": the fakes see the thread; "[W15rt]": RealtimeSanitizer sees the free); W16,
// the interval's start stamped with the duration counter ("[W16]").
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mach/mach_time.h>
#include <memory>
#include <objc/runtime.h>
#include <optional>
#include <os/object.h>
#include <os/workgroup.h>
#include <pthread.h>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/membership.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/pools/work_interval.hpp"
#include "bdsm/pools/workgroup_ring.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "block_pool_fixture.hpp"
#include "job_fixture.hpp"
#include "realtime_pool_fixture.hpp"
#include "rt_probe.hpp"
#include "watchdog.hpp"
#include "workgroup_fakes.hpp"

namespace {

using bdsm::Status;
using bdsm::pools::BlockInfo;
using bdsm::pools::BlockTiming;
using bdsm::pools::GroupsReport;
using bdsm::pools::OsGroupTraits;
using bdsm::pools::OsIntervalTraits;
using bdsm::pools::PrivateInterval;
using bdsm::pools::RingAsk;
using bdsm::pools::RingOut;
using bdsm::pools::RingTarget;
using bdsm::pools::TimedSpin;
using bdsm::pools::Workgroup;
using bdsm::pools::WorkgroupRing;
using bdsmtest::block_pool::env_int;
using bdsmtest::block_pool::guard;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::kTsan;
using bdsmtest::block_pool::wait_until;
using bdsmtest::job::Shape;
using bdsmtest::job::SynthJob;
using bdsmtest::job::Twin;
using bdsmtest::rt_pool::kBoundS;
using bdsmtest::rt_pool::realtime_setup;
using bdsmtest::rt_pool::rt_caller;
using bdsmtest::rt_pool::rt_participants;
using bdsmtest::rt_pool::rt_timing;
using bdsmtest::rt_pool::RtPool;
using bdsmtest::rt_pool::RtTestPool;
using bdsmtest::workgroups::ActAs;
using bdsmtest::workgroups::Call;
using bdsmtest::workgroups::CallLog;
using bdsmtest::workgroups::FakeDispatch;
using bdsmtest::workgroups::FakeGroup;
using bdsmtest::workgroups::FakeGroupTraits;
using bdsmtest::workgroups::FakeIntervalTraits;
using bdsmtest::workgroups::FakeThread;
using bdsmtest::workgroups::LoggedGroupTraits;
using bdsmtest::workgroups::LoggedIntervalTraits;
using bdsmtest::workgroups::mark_audio_thread;
using bdsmtest::workgroups::MovedCounter;
using bdsmtest::workgroups::Odds;
using bdsmtest::workgroups::Rule;
using bdsmtest::workgroups::What;
using bdsmtest::workgroups::WorkerMarks;

// The production code on two worlds: the pretend libdispatch, and the system's own calls. In both every join,
// leave, start and finish is noted, and the ring's clock can be moved.
using FakeGroups = bdsm::pools::Membership<LoggedGroupTraits<FakeGroupTraits>,
                                           LoggedIntervalTraits<FakeIntervalTraits>, MovedCounter>;
using OsGroups = bdsm::pools::Membership<LoggedGroupTraits<OsGroupTraits>,
                                         LoggedIntervalTraits<OsIntervalTraits>, MovedCounter>;

// A parking pool takes no workgroups: its workers are not real time (block_pool.hpp's set_groups).
template <class Pool>
concept TakesGroups = requires(Pool& p, bdsm::pools::WorkerGroups* g) { p.set_groups(g); };
static_assert(TakesGroups<RtPool> && !TakesGroups<bdsm::pools::OfflinePool>);

/// FakeDispatch::breaches() when no rule was broken (compared, so that a failure prints them).
const std::string no_breach;

/// The period of the blocks here: 128 samples at 48 kHz.
constexpr double kPeriodS = 128.0 / 48000.0;

/// mach_absolute_time ticks in `seconds`.
std::uint64_t ticks(double seconds) { return bdsm::pools::mach_ticks(seconds, bdsm::pools::mach_timebase()); }

/// A real-time thread of the test's own, joined at its end: `fn` runs on it once its time constraint is set.
template <class Fn>
void on_realtime_thread(Fn&& fn) {
  std::thread t([&fn] {
    const Status s = bdsm::pools::declare_own_time_constraint(bdsm::pools::pending_time_constraint(kPeriodS));
    if (s == Status::ok) fn();
    CHECK(s == Status::ok);
  });
  t.join();
}

// ===========================================================================================================
// Rig: a real-time pool whose workers are in workgroups, and its blocks
// ===========================================================================================================

/// One real-time pool with its workgroups and the log of their calls, and a caller's blocks on it. Groups:
/// FakeGroups or OsGroups. The members' order is a front end's: the workgroups outlive the pool.
template <class Groups, class Pool = RtPool>
struct Rig {
  CallLog log;                       ///< every join, leave, start and finish
  WorkerMarks marks;                 ///< tells the fakes and the log which worker calls
  Groups groups;                     ///< the code under test
  Pool pool;                         ///< the pool
  std::uint64_t id = 0;              ///< the next block's id
  std::vector<BlockTiming> stamps;   ///< each block's stamps, by id (0: none were wanted)
  std::vector<int> caps;             ///< each block's participants, by id
  std::vector<std::uint64_t> joins;  ///< the blocks worker w has had to join so far

  /// A pool of `p` participants on `ring` and `interval`, whose calls are noted here; `inner`: a further
  /// observer.
  template <class RingBase, class IntervalBase>
  Rig(int p, const RingBase& ring, const IntervalBase& interval, std::uint64_t seed = 1,
      std::size_t calls = 1U << 16U)
      : log(calls),
        marks(seed),
        groups(LoggedGroupTraits<RingBase>{ring, &log}, LoggedIntervalTraits<IntervalBase>{interval, &log}),
        pool(p, rt_timing()),
        joins(static_cast<std::size_t>(p), 0) {
    pool.set_observer(&marks);
    REQUIRE(pool.set_groups(&groups) == Status::ok);
  }
  /// Lets go of any worker a failed case left held, or the pool's stop would wait for it for ever.
  ~Rig() {
    if constexpr (requires { pool.holds().before_count_at; }) {
      for (bdsmtest::block_pool::HoldPoint& h : pool.holds().before_count_at) h.release();
    }
  }
  Rig(const Rig&) = delete;
  Rig& operator=(const Rig&) = delete;

  /// A prepare and a start, as a front end's prepareToPlay: every worker real time, its class given.
  void start(int workers) {
    REQUIRE(groups.prepare("bdsm tests") == Status::ok);
    start_pool(workers);
  }
  /// The pool's start alone: its workgroups as the last prepare, and what came since, left them.
  void start_pool(int workers) {
    REQUIRE(pool.start(realtime_setup(kPeriodS), workers) == Status::ok);
    REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
    std::fill(joins.begin(), joins.end(), 0);  // the pool counts from its start
  }

  /// Opens a block at `cap` participants, stamped with `now` and a period if its workers want stamps, and
  /// waits until every ready worker the cap has a share for is in it. False if one was too late.
  bool open(int cap, std::uint64_t now) {
    BlockTiming t;
    if (groups.wants_stamps()) t = BlockTiming{now, now + ticks(kPeriodS)};
    pool.set_block_timing(t);
    stamps.push_back(t);
    caps.push_back(cap);
    REQUIRE(pool.begin_block(id++, cap) == Status::ok);
    const std::uint64_t ready = pool.ready_mask();
    bool all = true;
    const bdsmtest::block_pool::TimeBound on(kBoundS * kSlow);
    for (int w = 1; w < cap; ++w) {
      if ((ready >> static_cast<unsigned>(w) & 1U) == 0) continue;
      std::uint64_t& n = joins[static_cast<std::size_t>(w)];
      ++n;
      while (pool.worker_counts(w).joins < n && on.left()) bdsm::rt::cpu_relax();
      if (pool.worker_counts(w).joins < n) {
        n = pool.worker_counts(w).joins;  // late, and counted: not waited for again
        all = false;
      }
    }
    return all;
  }
  /// One whole block (open, then its end), on the clock `now()` of its world.
  bool block(int cap, std::uint64_t now) {
    const bool all = open(cap, now);
    pool.end_block();
    return all;
  }
  /// Every worker is parked again: its last block's calls are made and noted.
  bool settled() {
    return wait_until([&] { return bdsmtest::block_pool::all_parked(pool, pool.workers()); },
                      kBoundS * kSlow);
  }
  /// The calls noted so far of one kind, in order.
  std::vector<Call> calls(What what) const {
    std::vector<Call> out;
    for (const Call& c : log.calls()) {
      if (c.what == what) out.push_back(c);
    }
    return out;
  }
};

/// A rig on `world`'s fakes.
struct FakeRig : Rig<FakeGroups> {
  FakeRig(int p, FakeDispatch& world, std::uint64_t seed = 1)
      : Rig<FakeGroups>(p, FakeGroupTraits{&world}, FakeIntervalTraits{&world}, seed) {}
};
/// A rig on the system's own workgroups.
struct OsRig : Rig<OsGroups> {
  explicit OsRig(int p) : Rig<OsGroups>(p, OsGroupTraits{}, OsIntervalTraits{}) {}
};

/// The host delivers `g`, from the audio thread, which the calling thread plays.
template <class Groups, class Group>
void deliver(Groups& groups, Group g) {
  FakeThread audio;
  audio.audio = true;
  const ActAs as(audio);
  groups.push(g);
}

/// Waits, up to the tests' bound, until the ring has a slot for one more delivery. A host delivers a few
/// workgroups a second at most, these tests one every few blocks; so on a busy machine, where the test's
/// message thread may go without a core for a while, the ring would fill and give up, which is not their
/// subject.
template <class Groups>
bool has_room(Groups& groups) {
  return wait_until([&] { return groups.ring().counts().in_use < Groups::Ring::kSlots; }, kBoundS * kSlow);
}

/// The message thread's timer: a thread that calls groups.reclaim() over and over, `pause` apart, until
/// stop() or its own end, so that a check that fails and leaves the case joins it too. Declared after the
/// groups.
template <class Groups>
class Reclaimer {
 public:
  Reclaimer(Groups& groups, std::chrono::microseconds pause)
      : thread_([this, &groups, pause] {
          while (!done_.load(std::memory_order_relaxed)) {
            groups.reclaim();
            if (pause.count() > 0) std::this_thread::sleep_for(pause);
          }
        }) {}
  ~Reclaimer() { stop(); }
  Reclaimer(const Reclaimer&) = delete;
  Reclaimer& operator=(const Reclaimer&) = delete;
  /// No call after this returns.
  void stop() {
    done_.store(true, std::memory_order_relaxed);
    if (thread_.joinable()) thread_.join();
  }

 private:
  std::atomic<bool> done_{false};  ///< stop() was called (before the thread, which reads it)
  std::thread thread_;             ///< the timer's thread
};

/// Workers 1 .. n are all in `where`.
template <class Groups>
bool all_in(const Groups& groups, int n, Workgroup where) {
  for (int w = 1; w <= n; ++w) {
    if (groups.place(w) != where) return false;
  }
  return true;
}

}  // namespace

// ===========================================================================================================
// The platform's rules, asked of the system
// ===========================================================================================================

// Claim: what work_interval.hpp's table says of the system holds here: a real-time thread joins an interval
// made with AudioWorkIntervalCreate, a second join gives EALREADY; a start in the future, one with its
// deadline before it, a second start and a finish without a start each give EINVAL; a start in the past is
// taken, however long ago; a time constraint set again from another thread leaves the member in and its
// starts working; a cancelled interval refuses starts and joins, and lets its members leave. Whether a
// thread that is not real time may join depends on the macOS version (EINVAL by XNU's source; macOS 27 lets
// it): reported. So are the width the system gives, and create()'s time.
TEST_CASE("private interval: what the system allows, and what it refuses", "[workgroups][platform][tsan]") {
  OsIntervalTraits os;
  const auto before = std::chrono::steady_clock::now();
  const os_workgroup_interval_t interval = OsIntervalTraits::create("bdsm tests: the platform");
  const double made_ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count();
  REQUIRE(interval != nullptr);
  const int width = OsIntervalTraits::max_parallel_threads(interval);
  CHECK(width >= 1);

  int ordinary = -1;
  std::thread([&] {
    os_workgroup_join_token_s token{};
    ordinary = os.join(interval, token);
    if (ordinary == 0) os.leave(interval, token);
  }).join();
  CHECK((ordinary == 0 || ordinary == EINVAL));

  std::atomic<pthread_t> member{};
  std::atomic<int> stage{0};    // the worker's: 1 a member and waiting, 3 done, -1 refused
  std::atomic<bool> go{false};  // the test's: set before the join whatever happened, so that the worker ends
  std::array<int, 14> got{};
  std::thread worker([&] {
    if (bdsm::pools::declare_own_time_constraint(bdsm::pools::pending_time_constraint(kPeriodS)) !=
        Status::ok) {
      stage.store(-1);
      return;
    }
    member.store(pthread_self());
    os_workgroup_join_token_s token{}, second{};
    const std::uint64_t period = ticks(kPeriodS), second_ticks = ticks(1.0);
    got[0] = os.join(interval, token);
    got[1] = os.join(interval, second);
    if (got[0] != 0) {
      stage.store(-1);
      return;  // no member: a start would end the process
    }
    const std::uint64_t now = mach_absolute_time();
    got[2] = os.finish(interval);
    got[3] = os.start(interval, now + 10 * second_ticks, now + 20 * second_ticks);
    got[4] = os.start(interval, now, now - 1);
    got[5] = os.start(interval, now, now + period);
    got[6] = os.start(interval, now, now + period);
    got[7] = os.finish(interval);
    got[8] = os.start(interval, now - std::min(now, 10 * second_ticks), now);
    if (got[8] == 0) got[8] = os.finish(interval);
    // The front end gives the workers the caller's constraint through their ports, meanwhile.
    stage.store(1);
    while (!go.load()) std::this_thread::sleep_for(std::chrono::microseconds(100));
    got[9] = os.join(interval, second);
    const std::uint64_t again = mach_absolute_time();
    got[10] = os.start(interval, again, again + period);
    got[11] = os.finish(interval);
    os_workgroup_cancel(interval);
    got[12] = os.start(interval, again, again + period);
    os.leave(interval, token);
    got[13] = os.join(interval, token);
    stage.store(3);
  });
  const bool waiting = wait_until([&] { return stage.load() != 0; }, kBoundS * kSlow) && stage.load() == 1;
  CHECK(waiting);
  if (waiting) {
    CHECK(bdsm::pools::declare_time_constraint(
              member.load(), bdsm::pools::pending_time_constraint(kPeriodS / 2)) == Status::ok);
  }
  go.store(true);
  worker.join();
  os_release(interval);
  REQUIRE(stage.load() == 3);
  CHECK(got[0] == 0);         // a real-time thread joins
  CHECK(got[1] == EALREADY);  // once
  CHECK(got[2] == EINVAL);    // nothing to finish
  CHECK(got[3] == EINVAL);    // a start in the future
  CHECK(got[4] == EINVAL);    // a deadline before the start
  CHECK(got[5] == 0);         // a start
  CHECK(got[6] == EINVAL);    // started already
  CHECK(got[7] == 0);         // a finish
  CHECK(got[8] == 0);         // 10 s ago is past enough
  CHECK(got[9] == EALREADY);  // still a member after a new time constraint
  CHECK(got[10] == 0);        // and its starts
  CHECK(got[11] == 0);        // and finishes work
  CHECK(got[12] == EINVAL);   // cancelled: no start
  CHECK(got[13] == EINVAL);   // and no join
  std::printf(
      "[P6.3 platform] AudioWorkIntervalCreate %.1f ms (slow only the first time in a process); width %d; "
      "a join from a thread that is not real time: %s\n",
      made_ms, width, ordinary == 0 ? "accepted" : "EINVAL");
}

// Claim: the fakes break off where the system would, and count it: each rule broken once on purpose is
// counted once, and a call libdispatch refuses with an error gets that error, uncounted. Without this the
// cases below could pass on fakes that see nothing. Method: each misuse on a fresh FakeDispatch, every part
// played from this thread (ActAs).
TEST_CASE("the fakes keep libdispatch's rules", "[workgroups][fakes]") {
  FakeDispatch world;
  FakeThread a, b, audio, worker;
  audio.audio = true;
  FakeThread* token = nullptr;
  std::array<long, bdsmtest::workgroups::kRules> seen{};
  // Rule r was broken once more since the last call, and no other was.
  auto only = [&](Rule r) {
    std::array<long, bdsmtest::workgroups::kRules> now{};
    bool right = true;
    for (std::size_t i = 0; i < now.size(); ++i) {
      now[i] = world.broken(static_cast<Rule>(i));
      right = right && now[i] - seen[i] == (static_cast<Rule>(i) == r ? 1 : 0);
    }
    seen = now;
    return right;
  };
  FakeGroup* g = world.create();
  {
    const ActAs as(a);
    const std::uint64_t now = world.now();
    CHECK(world.start(g, now, now + 1) == EINVAL);
    CHECK(only(Rule::start_by_outsider));
    CHECK(world.finish(g) == EINVAL);
    CHECK(only(Rule::finish_by_outsider));
    world.leave(g, token);
    CHECK(only(Rule::leave_without_join));
    // What the system refuses politely.
    REQUIRE(world.join(g, token) == 0);
    FakeThread* second = nullptr;
    CHECK(world.join(g, second) == EALREADY);
    CHECK(world.finish(g) == EINVAL);
    CHECK(world.start(g, world.now() + ticks(1.0), world.now() + ticks(2.0)) == EINVAL);
    CHECK(world.start(g, now, now - 1) == EINVAL);
    CHECK(world.start(g, now, now + 1) == 0);
    CHECK(world.start(g, now, now + 1) == EINVAL);
    CHECK(world.finish(g) == 0);
  }
  {
    const ActAs as(b);  // another thread's token
    world.leave(g, token);
    CHECK(only(Rule::leave_without_join));
  }
  {
    const ActAs as(a);
    a.in_region = true;
    const std::uint64_t now = world.now();
    CHECK(world.start(g, now, now + 1) == 0);
    a.in_region = false;
    CHECK(only(Rule::called_in_region));
    world.leave(g, token);
  }
  world.release(g);  // the last reference, the interval still started
  CHECK(only(Rule::released_while_started));
  world.release(g);
  CHECK(world.broken(Rule::released_twice) == 1);
  FakeGroup* h = world.host_create();
  FakeGroup* k = world.host_create();
  (void)only(Rule::count_);  // from here on, counted afresh
  {
    const ActAs as(a);
    CHECK(world.join(h, token) == 0);  // the host's, never ours
    CHECK(only(Rule::join_after_release));
    world.leave(h, token);
    CHECK(only(Rule::leave_after_release));
  }
  worker.worker = 1;
  for (FakeThread* const realtime : {&audio, &worker}) {
    world.retain(k);
    const ActAs as(*realtime);
    world.release(k);
    CHECK(only(Rule::released_in_real_time));
  }
  world.retain(k);
  {
    const ActAs as(a);
    CHECK(world.join(k, token) == 0);
    world.release(k);
    CHECK(only(Rule::released_while_joined));
    world.leave(k, token);
    CHECK(only(Rule::leave_after_release));
  }
  {
    FakeThread gone;
    const ActAs as(gone);
    world.retain(k);
    CHECK(world.join(k, token) == 0);
  }
  CHECK(only(Rule::exit_as_member));
  world.host_release(h);
  {
    const ActAs as(b);
    FakeThread* t = nullptr;
    CHECK(world.join(h, t) == EINVAL);  // freed: nobody holds it
    CHECK(only(Rule::used_after_free));
  }
}

// ===========================================================================================================
// The private interval: the driver, the blocks, the errors, the teardown, the clock
// ===========================================================================================================

namespace {

/// The starts and finishes of a run, matched with its blocks: every start noted carries the stamps of one of
/// the rig's blocks, in order, and lies in its past with its deadline after it; every start that succeeded
/// is followed by one finish before the next start; all from worker `driver`, none in a region. Returns the
/// blocks whose start succeeded.
template <class R>
int check_drive(const R& rig, int driver) {
  std::vector<Call> drive;
  for (const Call& c : rig.log.calls()) {
    CHECK_FALSE(c.in_region);
    if (c.what == What::start || c.what == What::finish) drive.push_back(c);
  }
  std::size_t block = 0;
  int started = 0;
  bool open = false;
  for (const Call& c : drive) {
    CHECK(c.worker == driver);
    if (c.what == What::finish) {
      if (c.error == 0) open = false;
      continue;
    }
    CHECK_FALSE((open && c.error == 0));  // a start that succeeds finds the interval finished
    while (block < rig.stamps.size() && rig.stamps[block].start_abs != c.start_abs) ++block;
    const bool found = block < rig.stamps.size();
    CHECK(found);  // the block's own stamp, and the blocks in order
    if (!found) break;
    CHECK(c.start_abs != 0);
    CHECK(c.deadline_abs == rig.stamps[block].deadline_abs);
    CHECK(c.deadline_abs > c.start_abs);
    CHECK(c.start_abs <= c.now);
    CHECK(rig.caps[block] > 1);
    ++block;
    if (c.error == 0) {
      open = true;
      ++started;
    }
  }
  CHECK_FALSE(open);
  return started;
}

}  // namespace

// Claim: on real intervals, in every block the workers run in, the driver, worker 1, starts the interval once
// with the block's own stamps (in the past, the deadline after them) and finishes it once, outside its
// region; in a block at P = 1 nobody does; every worker joins once, at its start, and leaves once, at its
// stop, on its own thread; and a time constraint given to the workers anew mid-run, through their ports,
// changes none of it. Method: 240 blocks at P = min(4, cores), every fifth at P = 1, on a pool whose calls
// are noted, each block waited for by every worker; the constraint halved after the 120th.
TEST_CASE("private interval: one start and one finish per block, from the driver, with the block's stamps",
          "[workgroups][interval][tsan]") {
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  OsRig rig(p);
  rig.start(p - 1);
  CHECK(all_in(rig.groups, p - 1, Workgroup::interval));
  CHECK(rig.groups.interval().driver() == 1);
  CHECK(rig.groups.interval().width() >= 1);
  CHECK(rig.groups.wants_stamps());
  bdsmtest::Watchdog wd = guard("the private interval", rig.pool);
  int late = 0, shared = 0;
  for (int b = 0; b < 240; ++b) {
    const int cap = b % 5 == 4 ? 1 : p;
    if (cap > 1) ++shared;
    if (b == 120) {
      REQUIRE(rig.pool.apply_caller_class(bdsmtest::block_pool::realtime_caller(kPeriodS / 2, 1)) ==
              Status::ok);
    }
    if (!rig.block(cap, mach_absolute_time())) ++late;
    wd.tick();
  }
  REQUIRE(rig.settled());
  const GroupsReport running = rig.groups.report();
  rig.pool.stop();
  CHECK(all_in(rig.groups, p - 1, Workgroup::none));
  CHECK(rig.groups.release() == Status::ok);
  CHECK(late == 0);
  REQUIRE(rig.log.complete());
  const int started = check_drive(rig, 1);
  CHECK(started == shared);
  CHECK(rig.calls(What::start).size() == static_cast<std::size_t>(shared));
  CHECK(rig.calls(What::finish).size() == static_cast<std::size_t>(shared));
  const std::vector<Call> joins = rig.calls(What::join), leaves = rig.calls(What::leave);
  CHECK(joins.size() == static_cast<std::size_t>(p - 1));
  CHECK(leaves.size() == static_cast<std::size_t>(p - 1));
  for (int w = 1; w < p; ++w) {
    auto of = [w](const Call& c) { return c.worker == w && c.error == 0; };
    CHECK(std::count_if(joins.begin(), joins.end(), of) == 1);
    CHECK(std::count_if(leaves.begin(), leaves.end(), of) == 1);
  }
  CHECK(running.in_interval == p - 1);
  CHECK(running.interval.started == static_cast<std::uint64_t>(shared));
  CHECK(running.interval.finished == static_cast<std::uint64_t>(shared));
  CHECK(running.interval.start_failures + running.interval.finish_failures == 0);
  CHECK(running.missed == 0);
  CHECK(running.unstamped == 0);
}

// Claim (W11's case): the driver is the lowest-numbered worker whose join succeeded, never one whose join
// failed, whichever joins fail; if all do there is none, no stamps are wanted, and no block is driven; and no
// rule of libdispatch is broken. Under W11 (a failed join taken for a good one) worker 1 drives an interval
// it is not in: a start by an outsider, which ends a host's process. Method: every set of failing workers
// out of 1 .. 3 (fewer cores: fewer workers) on the fakes, 12 blocks each.
TEST_CASE("private interval: the driver is the lowest worker whose join succeeded (W11's case)",
          "[workgroups][interval][W11][tsan]") {
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  const int workers = p - 1;
  for (unsigned failing = 0; failing < 1U << static_cast<unsigned>(workers); ++failing) {
    INFO("failing joins: workers' bits " << failing);
    FakeDispatch world;
    int lowest = 0;
    for (int w = workers; w >= 1; --w) {
      const bool fails = (failing >> static_cast<unsigned>(w - 1) & 1U) != 0;
      world.fail_joins(w, fails ? EINVAL : 0);
      if (!fails) lowest = w;
    }
    FakeRig rig(p, world);
    rig.start(workers);
    CHECK(rig.groups.interval().driver() == lowest);
    CHECK(rig.groups.wants_stamps() == (lowest != 0));
    bdsmtest::Watchdog wd = guard("W11's case", rig.pool);
    int late = 0;
    for (int b = 0; b < 12; ++b) {
      if (!rig.block(p, world.now())) ++late;
      wd.tick();
    }
    REQUIRE(rig.settled());
    const GroupsReport r = rig.groups.report();
    rig.pool.stop();
    CHECK(rig.groups.release() == Status::ok);
    CHECK(late == 0);
    CHECK(check_drive(rig, lowest) == (lowest != 0 ? 12 : 0));
    CHECK(r.interval.joins == static_cast<std::uint64_t>(workers - std::popcount(failing)));
    CHECK(r.interval.join_failures == static_cast<std::uint64_t>(std::popcount(failing)));
    CHECK(r.in_none == std::popcount(failing));
    CHECK(world.breaches() == no_breach);
    CHECK(world.held_by_us() == 0);
  }
}

// Claim: a worker that is not real time joins nothing: one whose class call failed is in no workgroup and is
// never the driver, though the system might have let it join (macOS 27 does), and interactive workers (the
// test mode realtime-normal) join nothing at all. Method: worker 1's class call made to fail (TestHolds),
// then a start with the interactive class.
TEST_CASE("private interval: only a worker whose real-time class was accepted joins",
          "[workgroups][interval][class][tsan]") {
  const int p = rt_participants(3);
  if (p < 3) SKIP("fewer than 3 participants: a worker that fails and one that does not");
  FakeDispatch world;
  Rig<FakeGroups, RtTestPool> rig(p, FakeGroupTraits{&world}, FakeIntervalTraits{&world});
  const bdsmtest::Watchdog wd = guard("only real-time workers join", rig.pool);
  rig.pool.holds().fault_at[1].store(true);
  REQUIRE(rig.groups.prepare("bdsm tests") == Status::ok);
  REQUIRE(rig.pool.start(realtime_setup(), 2) == Status::ok);
  CHECK(rig.pool.class_failed() == 1);
  CHECK(rig.groups.place(1) == Workgroup::none);
  CHECK(rig.groups.place(2) == Workgroup::interval);
  CHECK(rig.groups.interval().driver() == 2);
  CHECK(rig.calls(What::join).size() == 1);
  rig.pool.stop();
  rig.pool.holds().clear_faults();
  rig.log.clear();
  REQUIRE(rig.groups.prepare("bdsm tests") == Status::ok);
  REQUIRE(rig.pool.start(bdsm::pools::WorkerSetup{}, 2) == Status::ok);
  for (int b = 0; b < 20; ++b) CHECK(rig.block(3, world.now()));
  REQUIRE(rig.settled());
  CHECK(all_in(rig.groups, 2, Workgroup::none));
  CHECK_FALSE(rig.groups.wants_stamps());
  rig.pool.stop();
  CHECK(rig.calls(What::join).empty());
  CHECK(rig.calls(What::start).empty());
  CHECK(rig.groups.release() == Status::ok);
  CHECK(world.breaches() == no_breach);
}

// Claim: a failed call leaves nothing open behind it. A finish that fails, with EBUSY or with EINVAL (the
// kernel's refusal, not the word that nothing was started), leaves the interval started; the next block's
// start then fails (EINVAL), the driver finishes at once, and the block after that runs inside the interval
// again. A start that fails for a reason of its own is followed by a finish too, which finds nothing open.
// Each block makes at most one start and one finish, and every failure is counted by its error. Method: the
// fakes made to fail the finish of block 3, with either error, and the start of block 6.
TEST_CASE("private interval: a failed call is followed by the finish that closes what it left",
          "[workgroups][interval][errors][tsan]") {
  if (rt_participants(2) < 2) SKIP("one core: no worker can run beside the caller");
  const int refusal = GENERATE(EBUSY, EINVAL);
  INFO("the finish refused with " << refusal);
  FakeDispatch world;
  FakeRig rig(2, world);
  rig.start(1);
  bdsmtest::Watchdog wd = guard("an interval's errors", rig.pool);
  // Each block's calls, in order: a start as its error (0: none), a finish as 100 + its error.
  std::vector<std::vector<int>> per_block;
  for (int b = 0; b < 10; ++b) {
    if (b == 3) world.fail_finishes(1, refusal);
    if (b == 6) world.fail_starts(1, EBUSY);
    REQUIRE(rig.block(2, world.now()));
    REQUIRE(rig.settled());
    std::vector<int> calls;
    for (const Call& c : rig.log.calls()) {
      if (c.what == What::start) calls.push_back(c.error);
      if (c.what == What::finish) calls.push_back(100 + c.error);
    }
    per_block.push_back(calls);
    rig.log.clear();
    wd.tick();
  }
  const std::vector<int> good{0, 100};
  for (const std::size_t b : {0U, 1U, 2U, 5U, 7U, 8U, 9U}) CHECK(per_block[b] == good);
  CHECK(per_block[3] == std::vector<int>{0, 100 + refusal});  // the finish fails: still started
  CHECK(per_block[4] == std::vector<int>{EINVAL, 100});       // so the start fails, and the finish closes it
  CHECK(per_block[6] == std::vector<int>{EBUSY, 100 + EINVAL});  // nothing was open: the finish says so
  const GroupsReport r = rig.groups.report();
  CHECK(r.interval.started == 8);
  CHECK(r.interval.finished == 7);
  CHECK(r.interval.start_failures == 2);
  CHECK(r.interval.finish_failures == 1);
  CHECK(r.interval.ebusy == (refusal == EBUSY ? 2 : 1));
  CHECK(r.interval.einval == (refusal == EBUSY ? 1 : 2));
  CHECK(r.interval.other == 0);
  CHECK_FALSE(r.interval_out);
  rig.pool.stop();
  CHECK(rig.groups.release() == Status::ok);
  CHECK(world.breaches() == no_breach);
  CHECK(world.held_by_us() == 0);
}

// Claim: 8 failed blocks in a row, no fewer, take every worker out of the interval at its next wake, and no
// stamps are wanted any more; the next prepare puts them back. Blocks that fail with good ones between them
// never do. Method: 7 failing starts and a good block, then 8, on the fakes; then a new prepare.
TEST_CASE("private interval: eight failed blocks in a row take every worker out until the next prepare",
          "[workgroups][interval][errors][tsan]") {
  const int p = rt_participants(3);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  constexpr int kMax = PrivateInterval<>::kMaxFailures;
  FakeDispatch world;
  FakeRig rig(p, world);
  rig.start(p - 1);
  bdsmtest::Watchdog wd = guard("eight failed blocks", rig.pool);
  // A block at a time: a failure injected for one block is taken by that block's start.
  auto blocks = [&](int n) {
    for (int b = 0; b < n; ++b) {
      REQUIRE(rig.block(p, world.now()));
      REQUIRE(rig.settled());
      wd.tick();
    }
  };
  for (int round = 0; round < 3; ++round) {
    world.fail_starts(kMax - 1, EINVAL);
    blocks(kMax - 1);
    CHECK_FALSE(rig.groups.interval().out());
    blocks(1);  // a good one: counted afresh
    CHECK(rig.groups.report().interval.started == static_cast<std::uint64_t>(round + 1));
  }
  world.fail_starts(kMax, EINVAL);
  blocks(kMax);
  CHECK(rig.groups.interval().out());
  CHECK_FALSE(rig.groups.wants_stamps());
  // The driver finds out in the block it fails, and leaves at its next wake; another worker may have entered
  // that block after it, and left already.
  CHECK(rig.groups.place(1) == Workgroup::interval);
  blocks(1);
  CHECK(all_in(rig.groups, p - 1, Workgroup::none));
  const std::uint64_t starts = rig.groups.report().interval.started;
  blocks(5);
  CHECK(rig.groups.report().interval.started == starts);
  CHECK(rig.groups.report().interval_out);
  rig.pool.stop();
  // The next prepare: a new interval, and every worker in it.
  rig.start(p - 1);
  CHECK_FALSE(rig.groups.interval().out());
  CHECK(all_in(rig.groups, p - 1, Workgroup::interval));
  CHECK(rig.groups.wants_stamps());
  blocks(3);
  CHECK(rig.groups.report().interval.started == 3);  // counted since the prepare
  rig.pool.stop();
  CHECK(rig.groups.release() == Status::ok);
  CHECK(world.breaches() == no_breach);
  CHECK(world.held_by_us() == 0);
}

// Claim: whatever the order things are taken down in, no rule is broken: a stop between blocks; a stop inside
// a block with the interval started (the driver finishes, then leaves, before its thread exits); a stop in
// the middle of a block that a worker has just been admitted to, and may be entering; a release while the
// workers run, which is refused and changes nothing. Afterwards nobody is a member and nothing of ours is
// held. Method: 1,000 cycles of each on the fakes (100 under a sanitizer or in a debug build), with 0-3
// blocks before each stop, a new prepare each time.
TEST_CASE("private interval: every teardown order, a thousand times, breaks no rule",
          "[workgroups][interval][teardown][tsan]") {
  const int p = rt_participants(3);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  const int cycles = kSlow > 1.0 ? 100 : 1000;
  FakeDispatch world;
  std::mt19937 rng(63);
  std::array<int, 4> done{};
  int open_at_stop = 0;  // stops of the second kind that found the interval started
  {
    FakeRig rig(p, world);
    bdsmtest::Watchdog wd = guard("the teardown orders", rig.pool);
    for (int c = 0; c < 4 * cycles; ++c) {
      const auto order = static_cast<std::size_t>(c % 4);
      INFO("cycle " << c << ", order " << order);
      rig.start(p - 1);
      rig.log.clear();
      rig.stamps.clear();
      for (unsigned b = rng() % 4; b > 0; --b) REQUIRE(rig.block(p, world.now()));
      switch (order) {
        case 0:  // between blocks
          rig.pool.stop();
          break;
        case 1: {  // inside a block, everyone in it, the interval started
          REQUIRE(rig.open(p, world.now()));
          const bdsm::pools::IntervalCounts now = rig.groups.report().interval;
          if (now.started > now.finished) ++open_at_stop;
          rig.pool.stop();
          rig.pool.end_block();
          break;
        }
        case 2: {  // just after a block opened: its workers on their way in
          rig.pool.set_block_timing(BlockTiming{world.now(), world.now() + ticks(kPeriodS)});
          REQUIRE(rig.pool.begin_block(1'000'000U + static_cast<unsigned>(c), p) == Status::ok);
          const unsigned spins = rng() % 2000;
          for (unsigned i = 0; i < spins; ++i) bdsm::rt::cpu_relax();
          rig.pool.stop();
          rig.pool.end_block();
          break;
        }
        default:  // a release, and a prepare, with the workers in the interval: refused
          CHECK(rig.groups.release() == Status::not_ready);
          CHECK(rig.groups.prepare("too early") == Status::not_ready);
          CHECK(rig.groups.interval().release() == Status::not_ready);
          CHECK(all_in(rig.groups, p - 1, Workgroup::interval));
          rig.pool.stop();
          break;
      }
      CHECK(all_in(rig.groups, p - 1, Workgroup::none));
      CHECK(world.members() == 0);
      CHECK(rig.groups.release() == Status::ok);
      REQUIRE(world.held_by_us() == 0);
      REQUIRE(world.breaches() == no_breach);
      ++done[order];
      wd.tick();
    }
  }
  for (const int n : done) CHECK(n == cycles);
  // Not each time: a caller that loses its core here for the spin cap (50 ms) finds its workers gone.
  CHECK(open_at_stop > 0);
}

// Claim: an interval that nothing could finish is abandoned, not released: with every finish failing from the
// last block on, the driver's one more try as it leaves included, the interval is still started when the
// workers have gone, also when the error is EINVAL; releasing it would end the process, so release() lets it
// go unreleased and counts it, and the next prepare starts with a new one. If that last try succeeds, it is
// released like any other.
TEST_CASE("private interval: one that nothing could finish is abandoned, never released started",
          "[workgroups][interval][teardown][tsan]") {
  if (rt_participants(2) < 2) SKIP("one core: no worker can run beside the caller");
  const int refusal = GENERATE(EBUSY, EINVAL);
  INFO("the finishes refused with " << refusal);
  FakeDispatch world;
  FakeRig rig(2, world);
  const bdsmtest::Watchdog wd = guard("an interval nothing could finish", rig.pool);
  rig.start(1);
  REQUIRE(rig.block(2, world.now()));
  REQUIRE(rig.settled());
  world.fail_finishes(1, refusal);  // the block's; the try at the driver's leave succeeds
  REQUIRE(rig.block(2, world.now()));
  rig.pool.stop();
  CHECK(rig.groups.release() == Status::ok);
  CHECK(rig.groups.report().interval.abandoned == 0);
  CHECK(world.held_by_us() == 0);
  rig.start(1);
  world.fail_finishes(2, refusal);  // that one too
  REQUIRE(rig.block(2, world.now()));
  rig.pool.stop();
  CHECK(rig.groups.release() == Status::ok);
  CHECK(rig.groups.report().interval.abandoned == 1);
  CHECK(world.held_by_us() == 1);  // on purpose
  CHECK_FALSE(rig.groups.interval().created());
  rig.start(1);
  REQUIRE(rig.block(2, world.now()));
  REQUIRE(rig.settled());
  CHECK(rig.groups.report().interval.started == 1);
  rig.pool.stop();
  CHECK(rig.groups.release() == Status::ok);
  CHECK(world.held_by_us() == 1);
  CHECK(world.breaches() == no_breach);
}

// Claim (W16's case): the start's stamps are the block's own, on mach_absolute_time, whatever the duration
// counter reads: with that clock 10 s behind the counter, as after a sleep the counter ran through, and with
// it 10 s ahead, no start fails. Under W16 (the start stamped with counter_now()) every start in the first
// case lies in the future: EINVAL, and after 8 blocks the workers are out of the interval, on every Mac that
// has slept so. Method: 40 blocks each on the fakes, stamped by their clock.
TEST_CASE("private interval: no start fails when the clock is not the counter (W16's case)",
          "[workgroups][interval][clock][W16][tsan]") {
  if (rt_participants(2) < 2) SKIP("one core: no worker can run beside the caller");
  for (const double offset_s : {-10.0, 10.0}) {
    INFO("the clock less the counter: " << offset_s << " s");
    FakeDispatch world;
    const auto offset = static_cast<std::int64_t>(ticks(10.0));
    world.set_clock_offset(offset_s < 0.0 ? -offset : offset);
    FakeRig rig(2, world);
    rig.start(1);
    bdsmtest::Watchdog wd = guard("W16's case", rig.pool);
    for (int b = 0; b < 40; ++b) {
      REQUIRE(rig.block(2, world.now()));
      wd.tick();
    }
    REQUIRE(rig.settled());
    const GroupsReport r = rig.groups.report();
    rig.pool.stop();
    CHECK(rig.groups.release() == Status::ok);
    CHECK(r.interval.start_failures == 0);
    CHECK(r.interval.started == 40);
    CHECK_FALSE(r.interval_out);
    CHECK(check_drive(rig, 1) == 40);
    CHECK(world.breaches() == no_breach);
  }
}

// ===========================================================================================================
// The ring: one step at a time
// ===========================================================================================================

namespace {

/// The ring alone on fakes, with its audio thread, its message thread and one worker all played from the
/// test's thread (ActAs), so that each step of the handshake can be put between any two others.
struct RingSteps {
  using Ring = WorkgroupRing<FakeGroupTraits, MovedCounter>;
  FakeDispatch world;                  ///< the pretend libdispatch
  Ring ring{FakeGroupTraits{&world}};  ///< the ring under test
  FakeThread audio, message, worker;   ///< the parts

  RingSteps() {
    audio.audio = true;
    worker.worker = 1;
  }
  /// The host delivers `g`, a second after the last delivery (the rate rule out of the way) unless `at_once`.
  void push(FakeGroup* g, bool at_once = false) {
    if (!at_once) MovedCounter::pass(1.0);
    const ActAs as(audio);
    ring.push(g);
  }
  /// The message thread looks once: the slots released.
  int reclaim() {
    const ActAs as(message);
    return ring.reclaim();
  }
  /// Slots holding a workgroup.
  int in_use() const { return ring.counts().in_use; }
};

BDSM_POOLS_ESCAPE_BEGIN
/// Worker 1 follows the ring as Membership does (leave, then join the slot named, if one is), with `between`
/// run after it has read the word and before it leaves or joins: where the audio thread and the message
/// thread may do anything. An escape of the tests: `between` may do what a worker may not.
template <class Between>
void follow(RingSteps& s, Between&& between) {
  const ActAs as(s.worker);
  s.ring.sync_self(1, [&](const RingTarget& to) noexcept BDSM_NONBLOCKING {
    between();
    s.ring.leave_self(1);
    if (to.ask == RingAsk::group) (void)s.ring.join_self(1, to.slot);
  });
}
BDSM_POOLS_ESCAPE_END

}  // namespace

// Claim: what a delivery does. A workgroup goes into a free slot with a reference of the ring's own, and the
// word names it; the same one again changes nothing; another takes its place and retires it; null names no
// slot, and null again changes nothing. The audio thread drops no reference in any of it (W15: under that
// mutant the replaced workgroup is released at once). The message thread releases the retired slots, never
// the current one. A workgroup that comes back is a new delivery. Method: the ring stepped on fakes.
TEST_CASE("workgroup ring: deliveries, repeats, null, and who releases (W15's case)",
          "[workgroups][ring][W15]") {
  RingSteps s;
  FakeGroup* a = s.world.host_create();
  FakeGroup* b = s.world.host_create();
  CHECK(s.ring.target().ask == RingAsk::interval);
  CHECK_FALSE(s.ring.changed(1));
  s.push(nullptr);  // nothing delivered yet, and nothing now
  CHECK_FALSE(s.ring.changed(1));
  s.push(a);
  CHECK(s.ring.target().ask == RingAsk::group);
  CHECK(s.ring.changed(1));
  CHECK(a->ours.load() == 1);
  const int first = s.ring.target().slot;
  s.push(a);
  CHECK(s.ring.target().slot == first);
  CHECK(a->ours.load() == 1);
  CHECK(s.reclaim() == 0);  // the current one stays
  s.push(b);
  CHECK(s.ring.target().slot != first);
  CHECK(a->ours.load() == 1);  // retired, not released: the message thread does that
  CHECK(b->ours.load() == 1);
  CHECK(s.in_use() == 2);
  CHECK(s.reclaim() == 1);
  CHECK(a->ours.load() == 0);
  s.push(nullptr);
  CHECK(s.ring.target().ask == RingAsk::interval);
  s.push(nullptr);
  CHECK(s.reclaim() == 1);
  CHECK(s.in_use() == 0);
  s.push(a);
  s.push(b);
  s.push(a);  // back again: a third delivery, its own slot
  CHECK(a->ours.load() == 2);
  CHECK(s.reclaim() == 2);
  CHECK(a->ours.load() == 1);
  const bdsm::pools::RingCounts c = s.ring.counts();
  CHECK(c.changes == 6);
  CHECK(c.repeats == 3);
  CHECK(c.dropped == 0);
  CHECK(c.reclaimed == 4);
  CHECK(s.ring.clear());
  CHECK(s.world.held_by_us() == 0);
  CHECK(s.world.breaches() == no_breach);
}

// Claim: the handshake, at each of its steps. Between a worker's reading the word and its join, the audio
// thread may move the ring on and the message thread may look: the slot the worker is about to join is not
// released, and the join and the later leave find it held. A slot a worker is in is not released, however
// often the ring moves (W12: under that mutant it is, and the worker's leave comes after the release). Once
// the worker has left, it is. A worker that announced itself for another slot only delays a release. Method:
// the ring stepped on fakes, the audio and message threads' moves made inside the worker's sync.
TEST_CASE("workgroup ring: no slot is released while a worker is in it, or about to be (W12's case)",
          "[workgroups][ring][W12]") {
  RingSteps s;
  std::vector<FakeGroup*> g;
  for (int i = 0; i < 6; ++i) g.push_back(s.world.host_create());
  {
    const ActAs as(s.worker);
    s.ring.begin_self(1);
  }
  s.push(g[0]);
  int released = -1;
  follow(s, [&] {  // the word is read, and names g[0]: now the ring moves on
    s.push(g[1]);
    s.push(g[2]);
    released = s.reclaim();
  });
  CHECK(released == 0);  // the worker is announced: every retired slot waits
  CHECK(s.worker.in == g[0]);
  CHECK(s.ring.changed(1));
  CHECK(s.reclaim() == 1);  // g[1], which nobody joined; g[0] has the worker in it
  CHECK(g[0]->ours.load() == 1);
  CHECK(g[1]->ours.load() == 0);
  for (int i = 3; i < 6; ++i) {  // asleep in g[0] while the ring moves on
    s.push(g[static_cast<std::size_t>(i)]);
    CHECK(s.reclaim() == 1);
  }
  CHECK(s.in_use() == 2);
  follow(s, [&] { released = s.reclaim(); });  // awake: from g[0] to the current one, in one step
  CHECK(released == 0);
  CHECK(s.worker.in == g[5]);
  CHECK(s.reclaim() == 1);
  CHECK(g[0]->ours.load() == 0);
  CHECK(s.in_use() == 1);
  CHECK_FALSE(s.ring.clear());  // a worker is in it
  s.push(nullptr);
  follow(s, [] {});
  CHECK(s.worker.in == nullptr);
  CHECK(s.reclaim() == 1);
  CHECK(s.ring.clear());
  CHECK(s.world.held_by_us() == 0);
  CHECK(s.world.breaches() == no_breach);
}

// Claim: the ring gives up when it has no slot left, and when it is changed more than 8 times within a
// second; not at the 8th, nor for any number of changes a second apart. It then asks for the private
// interval, as after a null, with the slot it named retired; drops whatever is delivered, keeping no
// reference to it, even with room again; and takes workgroups again after reopen(), from "none delivered". A
// ring that has not given up keeps its workgroup across a reopen(). Method: the ring stepped on fakes, its
// clock moved.
TEST_CASE("workgroup ring: full, or hurried, it gives up until it is reopened", "[workgroups][ring]") {
  using Ring = RingSteps::Ring;
  RingSteps s;
  std::vector<FakeGroup*> g;
  for (int i = 0; i < 2 * Ring::kSlots; ++i) g.push_back(s.world.host_create());
  // Full: no reclaim while every slot is taken in turn.
  for (int i = 0; i < Ring::kSlots; ++i) s.push(g[static_cast<std::size_t>(i)]);
  CHECK(s.in_use() == Ring::kSlots);
  CHECK(s.ring.out() == RingOut::no);
  s.push(nullptr);  // null needs no slot
  CHECK(s.ring.out() == RingOut::no);
  s.push(g[Ring::kSlots]);
  CHECK(s.ring.out() == RingOut::full);
  CHECK(s.ring.target().ask == RingAsk::interval);
  CHECK(s.reclaim() == Ring::kSlots);
  s.push(g[0]);  // there is room again, but it is dropped
  CHECK(s.ring.target().ask == RingAsk::interval);
  CHECK(s.in_use() == 0);
  CHECK(s.ring.counts().dropped == 2);
  s.ring.reopen();
  CHECK(s.ring.out() == RingOut::no);
  CHECK(s.ring.target().ask == RingAsk::interval);
  // Hurried: the 9th change within a second, a null among them, and a slot's workgroup current.
  for (int i = 0; i < Ring::kMaxChanges; ++i)
    s.push(i == 3 ? nullptr : g[static_cast<std::size_t>(i)], i > 0);
  CHECK(s.ring.out() == RingOut::no);
  CHECK(s.ring.target().ask == RingAsk::group);
  s.push(g[1], true);
  CHECK(s.ring.out() == RingOut::hurry);
  CHECK(s.ring.target().ask == RingAsk::interval);
  CHECK(s.reclaim() == Ring::kMaxChanges - 1);  // every slot they took, the current one's too
  CHECK(s.in_use() == 0);
  CHECK(s.ring.counts().gave_up == 2);
  s.ring.reopen();
  s.push(g[1], true);  // its count starts afresh
  CHECK(s.ring.target().ask == RingAsk::group);
  const int slot = s.ring.target().slot;
  s.ring.reopen();
  CHECK(s.ring.target().slot == slot);
  // Slower than that, any number of times.
  for (int i = 0; i < 100; ++i) {
    MovedCounter::pass(1.0 / Ring::kMaxChanges);
    s.push(g[static_cast<std::size_t>(2 + i % 3)], true);
    s.reclaim();
  }
  CHECK(s.ring.out() == RingOut::no);
  CHECK(s.ring.clear());
  CHECK(s.world.held_by_us() == 0);
  CHECK(s.world.breaches() == no_breach);
}

// ===========================================================================================================
// The membership: where each worker is, block by block
// ===========================================================================================================

// Claim: the whole life of a membership: the private interval at the start; the host's workgroup from the
// first block after it is delivered; the interval again after a null; another workgroup; none after the stop.
// Each worker changes at its wake, outside its regions, by one leave and one join; the interval is driven in
// exactly the blocks the workers are in it for. Workers asleep through blocks at P = 1 follow nothing: they
// hold the slot they went to sleep in, and only that one, while the ring moves 40 times; the slots that came
// and went are released meanwhile, and the ring never fills. Method: P = min(4, cores) on fakes, each block
// waited for by every worker.
TEST_CASE("membership: the interval, a workgroup, null, another, the stop, with workers asleep through some",
          "[workgroups][membership][W12][tsan]") {
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  const int n = p - 1;
  FakeDispatch world;
  std::vector<FakeGroup*> g;
  for (int i = 0; i < 48; ++i) g.push_back(world.host_create());
  {
    FakeRig rig(p, world);
    rig.start(n);
    bdsmtest::Watchdog wd = guard("the membership's life", rig.pool);
    auto blocks = [&](int cap, int count) {
      for (int b = 0; b < count; ++b) {
        REQUIRE(rig.block(cap, world.now()));
        wd.tick();
      }
      if (cap > 1) REQUIRE(rig.settled());
    };
    blocks(p, 5);
    CHECK(all_in(rig.groups, n, Workgroup::interval));
    CHECK(rig.groups.report().interval.started == 5);
    MovedCounter::pass(1.0);
    deliver(rig.groups, g[0]);
    CHECK_FALSE(rig.groups.wants_stamps());
    CHECK(all_in(rig.groups, n, Workgroup::interval));  // until each wakes
    blocks(p, 5);
    CHECK(all_in(rig.groups, n, Workgroup::host));
    CHECK(g[0]->members.load() == n);
    CHECK(rig.groups.report().interval.started == 5);  // the host drives its own
    MovedCounter::pass(1.0);
    deliver<FakeGroups, FakeGroup*>(rig.groups, nullptr);
    CHECK(rig.groups.wants_stamps());
    blocks(p, 5);
    CHECK(all_in(rig.groups, n, Workgroup::interval));
    CHECK(rig.groups.report().interval.started == 10);
    CHECK(rig.groups.reclaim() == 1);
    CHECK(g[0]->ours.load() == 0);
    MovedCounter::pass(1.0);
    deliver(rig.groups, g[1]);
    blocks(p, 1);
    CHECK(g[1]->members.load() == n);
    // Asleep: 40 changes through blocks at P = 1.
    for (int i = 2; i < 42; ++i) {
      MovedCounter::pass(1.0);
      deliver(rig.groups, g[static_cast<std::size_t>(i)]);
      blocks(1, 2);
      CHECK(rig.groups.reclaim() == (i == 2 ? 0 : 1));  // g[1] has the sleepers; the one before this has none
      CHECK(rig.groups.ring().counts().in_use == 2);
    }
    CHECK(rig.groups.ring().out() == RingOut::no);
    CHECK(g[1]->members.load() == n);
    blocks(p, 1);  // awake: from g[1] straight to the current one
    CHECK(g[41]->members.load() == n);
    CHECK(rig.groups.reclaim() == 1);
    CHECK(g[1]->ours.load() == 0);
    const GroupsReport r = rig.groups.report();
    CHECK(r.in_host == n);
    CHECK(r.missed == 0);
    CHECK(r.unstamped == 0);
    CHECK(r.ring.joins == static_cast<std::uint64_t>(3 * n));  // g[0], g[1], g[41]: none of the 39 between
    CHECK(r.interval.joins == static_cast<std::uint64_t>(2 * n));
    rig.pool.stop();
    CHECK(all_in(rig.groups, n, Workgroup::none));
    CHECK(world.members() == 0);
    CHECK(rig.groups.release() == Status::ok);
    for (const Call& c : rig.log.calls()) CHECK_FALSE(c.in_region);
    CHECK(check_drive(rig, 1) == 10);
    CHECK(world.held_by_us() == 1);  // the host's current one, kept for the next prepare
  }
  CHECK(world.held_by_us() == 0);
  CHECK(world.breaches() == no_breach);
}

// Claim: a workgroup delivered before a re-prepare is joined after it, without a new delivery (the system
// calls the observer only when the context changes): the workers start in the interval, and their first wake
// takes them there. A ring that gave up sends the workers back to the interval, driven from the next block
// on, and they stay there whatever is delivered, and through a start of the pool alone, until the next
// prepare, which opens the ring again. Method: on fakes, with a restart after a delivery, and after the ring
// filled one without a prepare and one with it.
TEST_CASE("membership: across a restart, and after the ring gave up", "[workgroups][membership][tsan]") {
  const int p = rt_participants(3);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  const int n = p - 1;
  FakeDispatch world;
  std::vector<FakeGroup*> g;
  for (int i = 0; i < 24; ++i) g.push_back(world.host_create());
  FakeRig rig(p, world);
  bdsmtest::Watchdog wd = guard("restarts", rig.pool);
  auto blocks = [&](int count) {
    for (int b = 0; b < count; ++b) {
      REQUIRE(rig.block(p, world.now()));
      wd.tick();
    }
    REQUIRE(rig.settled());
  };
  MovedCounter::pass(1.0);
  deliver(rig.groups, g[0]);  // before any prepare, even
  rig.start(n);
  CHECK(all_in(rig.groups, n, Workgroup::interval));
  CHECK_FALSE(rig.groups.wants_stamps());
  blocks(2);
  CHECK(g[0]->members.load() == n);
  rig.pool.stop();
  CHECK(rig.groups.release() == Status::ok);
  CHECK(g[0]->ours.load() == 1);
  rig.start(n);
  CHECK(all_in(rig.groups, n, Workgroup::interval));
  blocks(1);
  CHECK(g[0]->members.load() == n);
  // Filled: no reclaim.
  for (int i = 1; i <= FakeGroups::Ring::kSlots; ++i) {
    MovedCounter::pass(1.0);
    deliver(rig.groups, g[static_cast<std::size_t>(i)]);
  }
  CHECK(rig.groups.ring().out() == RingOut::full);
  CHECK(rig.groups.wants_stamps());
  CHECK(all_in(rig.groups, n, Workgroup::host));  // until each wakes
  CHECK(rig.groups.report().interval.started == 0);
  blocks(3);
  CHECK(all_in(rig.groups, n, Workgroup::interval));
  CHECK(rig.groups.report().interval.started == 3);
  CHECK(rig.groups.reclaim() == FakeGroups::Ring::kSlots);  // nobody is in any of the host's
  MovedCounter::pass(1.0);
  deliver(rig.groups, g[20]);
  blocks(3);
  CHECK(all_in(rig.groups, n, Workgroup::interval));  // there still, though the ring has room again
  CHECK(g[20]->ours.load() == 0);
  const GroupsReport gave_up = rig.groups.report();
  CHECK(gave_up.ring_out == RingOut::full);
  CHECK(gave_up.in_interval == n);
  CHECK(gave_up.interval.started == 6);
  CHECK(gave_up.missed + gave_up.unstamped == 0);
  rig.pool.stop();
  rig.start_pool(n);
  blocks(2);
  CHECK(all_in(rig.groups, n, Workgroup::interval));
  CHECK(rig.groups.ring().out() == RingOut::full);
  CHECK(rig.groups.report().interval.started == 8);
  rig.pool.stop();
  rig.start(n);
  CHECK(rig.groups.ring().out() == RingOut::no);
  blocks(2);
  CHECK(all_in(rig.groups, n, Workgroup::interval));
  CHECK(rig.groups.wants_stamps());
  MovedCounter::pass(1.0);
  deliver(rig.groups, g[21]);
  blocks(1);
  CHECK(g[21]->members.load() == n);
  rig.pool.stop();
  CHECK(rig.groups.release() == Status::ok);
  CHECK(world.members() == 0);
  CHECK(world.breaches() == no_breach);
}

// Claim: a host that renders in two workgroups in turn, another one before every block, does not make the
// workers leave and join for ever: at the ring's 9th change within a second they go to the private interval,
// all of them, and stay there, also once that second is over; it is driven in every block from that one on,
// and no worker is in a workgroup of the host's any more. Method: on fakes, a delivery before each block,
// until 20 blocks have run since the ring gave up, a second passing on its clock after the 10th; for up to
// 10 s (a machine that takes a second over eight blocks changes too slowly for the ring to give up).
TEST_CASE("membership: a host that changes workgroups at every block ends in the interval",
          "[workgroups][membership][tsan]") {
  const int p = rt_participants(3);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  const int n = p - 1;
  FakeDispatch world;
  FakeGroup* a = world.host_create();
  FakeGroup* b = world.host_create();
  FakeRig rig(p, world);
  bdsmtest::Watchdog wd = guard("a workgroup before every block", rig.pool);
  MovedCounter::pass(1.0);
  rig.start(n);
  int in_host = 0;  // blocks in the host's workgroups
  int since = 0;    // blocks since the ring gave up
  const bdsmtest::block_pool::TimeBound on(5.0 * kBoundS * kSlow);
  while (since < 20 && on.left()) {
    if (since == 10) MovedCounter::pass(1.0);  // from here on the rate alone would let every change through
    deliver(rig.groups, (in_host + since) % 2 == 0 ? a : b);
    const bool gave_up = rig.groups.ring().out() != RingOut::no;
    REQUIRE(rig.block(p, world.now()));
    REQUIRE(rig.settled());
    REQUIRE(all_in(rig.groups, n, gave_up ? Workgroup::interval : Workgroup::host));
    REQUIRE(rig.groups.wants_stamps() == gave_up);
    rig.groups.reclaim();  // the message thread runs: the ring never fills
    ++(gave_up ? since : in_host);
    wd.tick();
  }
  REQUIRE(since == 20);
  CHECK(in_host >= FakeGroups::Ring::kMaxChanges);  // as many as that are allowed
  const GroupsReport r = rig.groups.report();
  CHECK(r.ring_out == RingOut::hurry);
  CHECK(r.ring.gave_up == 1);  // once, for good
  CHECK(r.ring.dropped == 20);
  CHECK(r.ring.joins == static_cast<std::uint64_t>(in_host * n));
  CHECK(r.interval.joins == static_cast<std::uint64_t>(2 * n));  // at the start, and once more
  CHECK(r.interval.started == 20);
  CHECK(r.missed + r.unstamped == 0);
  CHECK(world.held_by_us() == 1);  // the interval, and nothing of the host's
  rig.pool.stop();
  CHECK(rig.groups.release() == Status::ok);
  for (const Call& c : rig.log.calls()) CHECK_FALSE(c.in_region);
  CHECK(world.breaches() == no_breach);
}

// Claim: a join that fails leaves the worker in no workgroup, counted, and is not tried again at every block,
// only once the ring has moved; the others are where they should be, and the driver drives without it. A
// workgroup whose every join fails (a device gone) leaves them all in none, and a null takes them back.
// Method: on fakes at P = 3, worker 2's joins made to fail while a workgroup and then a null are delivered;
// then a cancelled workgroup, and a null.
TEST_CASE("membership: a join that fails is counted, and tried again only when the ring moves",
          "[workgroups][membership][errors][tsan]") {
  const int p = rt_participants(3);
  if (p < 3) SKIP("fewer than 3 participants: a worker that fails and one that does not");
  FakeDispatch world;
  FakeGroup* a = world.host_create();
  FakeGroup* gone = world.host_create();
  FakeRig rig(3, world);
  rig.start(2);
  bdsmtest::Watchdog wd = guard("failed joins", rig.pool);
  auto blocks = [&](int count) {
    for (int b = 0; b < count; ++b) REQUIRE(rig.block(3, world.now()));
    REQUIRE(rig.settled());
    wd.tick();
  };
  blocks(1);
  world.fail_joins(2, EINVAL);
  MovedCounter::pass(1.0);
  deliver(rig.groups, a);
  blocks(6);
  CHECK(rig.groups.place(1) == Workgroup::host);
  CHECK(rig.groups.place(2) == Workgroup::none);
  CHECK(rig.groups.report().ring.join_failures == 1);  // one try, not one per block
  MovedCounter::pass(1.0);
  deliver<FakeGroups, FakeGroup*>(rig.groups, nullptr);
  blocks(6);
  CHECK(rig.groups.place(1) == Workgroup::interval);
  CHECK(rig.groups.place(2) == Workgroup::none);
  CHECK(rig.groups.report().interval.join_failures == 1);
  CHECK(rig.groups.report().interval.started == 7);  // the first block, and these six
  world.fail_joins(2, 0);
  FakeDispatch::cancel(gone);  // the device has gone: every join fails
  MovedCounter::pass(1.0);
  deliver(rig.groups, gone);
  blocks(2);
  CHECK(all_in(rig.groups, 2, Workgroup::none));
  CHECK(rig.groups.report().ring.join_failures == 3);
  MovedCounter::pass(1.0);
  deliver<FakeGroups, FakeGroup*>(rig.groups, nullptr);
  blocks(2);
  CHECK(all_in(rig.groups, 2, Workgroup::interval));
  CHECK(rig.groups.report().interval.started == 9);
  rig.pool.stop();
  CHECK(rig.groups.release() == Status::ok);
  CHECK(world.breaches() == no_breach);
}

// Claim: the private interval is not used without a driver, since an undriven one is worse than none
// (work_interval.hpp). If its driver cannot come back from the host's workgroup, the interval is given up:
// the others leave it at their next wake, no stamps are wanted, the report says so, and neither a later null
// nor a start of the pool alone takes anyone there, until the next prepare puts every worker back. If no
// worker could join it at the start there is no driver, and none goes there later, though its join would work
// by then: not at a null, nor when the ring gives up. Method: on fakes at P = 3, worker 1's joins made to
// fail as a null calls the workers back; then every join at a start, followed by a null, and by one change
// after another until the ring gives up.
TEST_CASE("membership: an interval without a driver is given up, or never used",
          "[workgroups][membership][errors][tsan]") {
  const int p = rt_participants(3);
  if (p < 3) SKIP("fewer than 3 participants: a driver that fails and a worker that does not");
  FakeDispatch world;
  FakeGroup* a = world.host_create();
  FakeGroup* b = world.host_create();
  FakeRig rig(3, world);
  bdsmtest::Watchdog wd = guard("an interval without a driver", rig.pool);
  // The ring moves, a second after the last time, and `count` blocks follow.
  auto then = [&](FakeGroup* g, int count) {
    MovedCounter::pass(1.0);
    deliver(rig.groups, g);
    for (int i = 0; i < count; ++i) REQUIRE(rig.block(3, world.now()));
    REQUIRE(rig.settled());
    wd.tick();
  };
  rig.start(2);
  then(a, 2);
  CHECK(all_in(rig.groups, 2, Workgroup::host));
  world.fail_joins(1, EINVAL);
  then(nullptr, 2);  // worker 2 may be in it for the first of these blocks, not for the second
  CHECK(all_in(rig.groups, 2, Workgroup::none));
  CHECK(rig.groups.report().interval_out);
  CHECK(rig.groups.report().interval.started == 0);
  CHECK_FALSE(rig.groups.wants_stamps());
  world.fail_joins(1, 0);
  then(a, 1);
  CHECK(all_in(rig.groups, 2, Workgroup::host));
  then(nullptr, 1);
  CHECK(all_in(rig.groups, 2, Workgroup::none));
  rig.pool.stop();
  rig.start_pool(2);  // the pool alone: given up still
  CHECK(all_in(rig.groups, 2, Workgroup::none));
  rig.pool.stop();
  rig.start(2);
  CHECK(all_in(rig.groups, 2, Workgroup::interval));
  CHECK(rig.groups.wants_stamps());
  REQUIRE(rig.block(3, world.now()));
  REQUIRE(rig.settled());
  CHECK(rig.groups.report().interval.started == 1);
  rig.pool.stop();
  // No driver from the start.
  for (const int w : {1, 2}) world.fail_joins(w, EINVAL);
  rig.start(2);
  CHECK(rig.groups.interval().driver() == 0);
  for (const int w : {1, 2}) world.fail_joins(w, 0);
  then(a, 1);
  CHECK(all_in(rig.groups, 2, Workgroup::host));
  then(nullptr, 2);
  CHECK(all_in(rig.groups, 2, Workgroup::none));
  CHECK_FALSE(rig.groups.wants_stamps());
  then(a, 1);
  CHECK(all_in(rig.groups, 2, Workgroup::host));
  for (int i = 0; i <= FakeGroups::Ring::kSlots; ++i) deliver(rig.groups, i % 2 == 0 ? b : a);
  CHECK(rig.groups.ring().out() != RingOut::no);
  REQUIRE(rig.block(3, world.now()));
  REQUIRE(rig.settled());
  CHECK(all_in(rig.groups, 2, Workgroup::none));  // the interval has no driver
  CHECK_FALSE(rig.groups.wants_stamps());
  CHECK(rig.groups.report().interval.joins == 0);
  rig.pool.stop();
  CHECK(rig.groups.release() == Status::ok);
  CHECK(world.breaches() == no_breach);
}

// Claim: the blocks the interval does not cover are counted by why: unstamped, when the front end gave no
// stamps; missed, when the driver was not in the block: it was held while whole blocks went by, which it
// sees as a gap at its next one, or it was not admitted (a budget with room for one worker, and the driver
// the second). Every other block it drove. Method: on fakes at P = 2, 3 blocks without stamps, then 5 while
// the worker is held on its way back to the word; then at P = 3, worker 1's join made to fail, so that
// worker 2 drives, and 4 blocks under a budget of one.
TEST_CASE("membership: blocks outside the interval are counted: unstamped, and missed",
          "[workgroups][membership][counts][tsan]") {
  if (rt_participants(2) < 2) SKIP("one core: no worker can run beside the caller");
  const int p = std::max(rt_participants(3), 2);
  FakeDispatch world;
  bdsm::pools::ProcessBudget budget(1);  // it outlives the pool
  Rig<FakeGroups, RtTestPool> rig(p, FakeGroupTraits{&world}, FakeIntervalTraits{&world});
  rig.start(1);
  bdsmtest::Watchdog wd = guard("missed blocks", rig.pool);
  for (int b = 0; b < 6; ++b) REQUIRE(rig.block(2, world.now()));
  for (int b = 0; b < 3; ++b) {  // a front end that gives none
    REQUIRE(rig.pool.begin_block(rig.id++, 2) == Status::ok);
    ++rig.joins[1];
    REQUIRE(wait_until([&] { return rig.pool.worker_counts(1).joins >= rig.joins[1]; }, kBoundS * kSlow));
    rig.pool.end_block();
  }
  REQUIRE(rig.settled());
  CHECK(rig.groups.report().unstamped == 3);
  CHECK(rig.groups.report().missed == 0);
  // Held as it wakes, before it reads the word again, the worker sees none of the next 5 blocks.
  rig.pool.holds().before_count_at[1].arm();
  for (int b = 0; b < 5; ++b) {
    rig.pool.set_block_timing(BlockTiming{world.now(), world.now() + ticks(kPeriodS)});
    REQUIRE(rig.pool.begin_block(rig.id++, 2) == Status::ok);
    REQUIRE(wait_until([&] { return rig.pool.holds().before_count_at[1].is_holding(); }, kBoundS * kSlow));
    rig.pool.end_block();
  }
  rig.pool.holds().before_count_at[1].release();
  REQUIRE(rig.settled());
  REQUIRE(rig.block(2, world.now()));
  REQUIRE(rig.settled());
  const GroupsReport r = rig.groups.report();
  CHECK(r.missed == 5);
  CHECK(r.unstamped == 3);
  CHECK(r.interval.started == 7);
  wd.tick();
  rig.pool.stop();
  if (p > 2) {
    world.fail_joins(1, EINVAL);
    rig.start(2);
    CHECK(rig.groups.interval().driver() == 2);
    REQUIRE(rig.block(3, world.now()));
    REQUIRE(rig.settled());
    rig.pool.set_budget(&budget);
    for (int b = 0; b < 4; ++b) {
      rig.pool.set_block_timing(BlockTiming{world.now(), world.now() + ticks(kPeriodS)});
      const std::uint64_t declined = rig.pool.worker_counts(2).declines;
      REQUIRE(rig.pool.begin_block(rig.id++, 3) == Status::ok);
      REQUIRE(wait_until([&] { return rig.pool.worker_counts(2).declines > declined; }, kBoundS * kSlow));
      rig.pool.end_block();
      REQUIRE(rig.settled());
    }
    CHECK(rig.groups.report().missed == 4);
    CHECK(rig.groups.report().interval.started == 1);
    rig.pool.stop();
  }
  CHECK(rig.groups.release() == Status::ok);
  CHECK(world.breaches() == no_breach);
}

// ===========================================================================================================
// Real workgroups: the device changes while the workers run jobs
// ===========================================================================================================

namespace {

/// What device_changes met.
struct DeviceRun {
  std::uint64_t blocks = 0;     ///< blocks of jobs
  std::uint64_t delivered = 0;  ///< workgroups delivered, null not counted
  int nulls = 0;                ///< nulls delivered
  int repeats = 0;              ///< the current one delivered again
  bool identical = true;        ///< the jobs' bits were the serial twin's after every block
  int refused = 0;              ///< calls that failed (the pool's, or the audio thread's own on its interval)
                                ///< and waits that ran out
  GroupsReport report{};        ///< the workgroups' report at the end of the blocks
};

/// Simulated device changes on real workgroups (made with AudioWorkIntervalCreate): a test audio thread, real
/// time and, as a host's, inside an interval of its own that it starts and finishes around each block, runs a
/// pool of `p` participants, and before one block in four delivers a new workgroup, a null or the current one
/// again, a second apart on the ring's clock. As soon as a workgroup is delivered the "host" drops its own
/// reference (on the message thread, played by the test's), so that from then on the ring's is the only one:
/// if the audio thread or a worker released it, that would free it there. The message thread reclaims every
/// 200 us. Each block runs jobs whose bits are compared with the serial twin's; one block in eight, the first
/// among them, waits until every worker is in it, so that the workers follow whatever else the machine does.
DeviceRun device_changes(int p, int blocks, std::uint64_t seed) {
  DeviceRun out;
  constexpr std::size_t kGroups = 64;
  std::vector<os_workgroup_interval_t> made;
  for (std::size_t i = 0; i < kGroups; ++i) {
    made.push_back(AudioWorkIntervalCreate("bdsm tests: a device", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr));
    REQUIRE(made.back() != nullptr);
  }
  const os_workgroup_interval_t host = OsIntervalTraits::create("bdsm tests: the host");
  REQUIRE(host != nullptr);
  std::atomic<std::size_t> delivered{0};  // workgroups 0 .. delivered - 1 are the ring's alone to keep
  std::atomic<bool> done{false};
  {
    OsRig rig(p);
    rig.start(p - 1);
    const Shape shape{3, true, true, p};
    SynthJob job(shape);
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<TimedSpin>(rig.pool) == Status::ok);
    Twin twin(shape);
    bdsmtest::Watchdog wd = guard("device changes", rig.pool, &job);
    std::vector<int> lengths;
    lengths.reserve(static_cast<std::size_t>(blocks) * 3);
    std::vector<decltype(job.digest())> digests;
    digests.reserve(static_cast<std::size_t>(blocks));
    std::thread audio([&] {
      mark_audio_thread();
      (void)bdsm::pools::declare_own_time_constraint(bdsm::pools::pending_time_constraint(kPeriodS));
      os_workgroup_join_token_s token{};
      const bool in_host = OsIntervalTraits::join(host, token) == 0;
      if (!in_host) ++out.refused;
      std::mt19937_64 rng(seed);
      os_workgroup_t current = nullptr;
      std::size_t next = 0;
      for (int b = 0; b < blocks; ++b) {
        if (b % 4 == 3) {
          if (!has_room(rig.groups)) ++out.refused;
          MovedCounter::pass(1.0);
          const unsigned what = static_cast<unsigned>(rng() % 8);
          if (what == 0) {
            rig.groups.push(nullptr);
            current = nullptr;
            ++out.nulls;
          } else if (what == 1 && current != nullptr) {
            rig.groups.push(current);  // the ring still holds it: the address is its own
            ++out.repeats;
          } else if (next < kGroups) {
            current = made[next];
            rig.groups.push(current);
            delivered.store(++next, std::memory_order_release);
          }
        }
        BlockTiming t;
        const std::uint64_t now = mach_absolute_time();
        const bool cycle = in_host && OsIntervalTraits::start(host, now, now + ticks(kPeriodS)) == 0;
        if (!cycle) ++out.refused;
        if (rig.groups.wants_stamps()) t = BlockTiming{now, now + ticks(kPeriodS)};
        rig.pool.set_block_timing(t);
        std::array<std::uint64_t, 64> joins{};
        for (int w = 1; w < p; ++w) joins[static_cast<std::size_t>(w)] = rig.pool.worker_counts(w).joins;
        if (rig.pool.begin_block(static_cast<std::uint64_t>(b), p) != Status::ok) ++out.refused;
        for (int w = 1; w < p && b % 8 == 0; ++w) {
          const std::uint64_t before = joins[static_cast<std::size_t>(w)];
          if (!wait_until([&] { return rig.pool.worker_counts(w).joins > before; }, kBoundS * kSlow))
            ++out.refused;
        }
        for (int j = 0; j < 3; ++j) {
          const int n = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(job.left_in_tick()));
          if (job.run(n, p) != Status::ok) ++out.refused;
          lengths.push_back(n);
        }
        rig.pool.end_block();
        if (cycle && OsIntervalTraits::finish(host) != 0) ++out.refused;
        digests.push_back(job.digest());
        wd.tick();
        // Idle time, as between a host's callbacks: the workers park, and wake for the next block.
        if (b % 2 == 0) std::this_thread::sleep_for(std::chrono::microseconds(100));
      }
      if (in_host) OsIntervalTraits::leave(host, token);
      done.store(true, std::memory_order_release);
    });
    std::size_t dropped = 0;
    while (!done.load(std::memory_order_acquire)) {
      for (; dropped < delivered.load(std::memory_order_acquire); ++dropped) os_release(made[dropped]);
      rig.groups.reclaim();
      std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    audio.join();
    for (; dropped < kGroups; ++dropped) os_release(made[dropped]);
    CHECK(rig.settled());
    rig.groups.reclaim();
    out.report = rig.groups.report();
    out.blocks = static_cast<std::uint64_t>(blocks);
    out.delivered = delivered.load();
    std::size_t k = 0;
    for (const auto& digest : digests) {
      for (int j = 0; j < 3; ++j) twin.run(lengths[k++]);
      out.identical = out.identical && digest == twin.job.digest();
    }
    rig.pool.stop();
    CHECK(rig.groups.release() == Status::ok);
    for (const Call& c : rig.log.calls()) {
      CHECK_FALSE(c.in_region);
      CHECK(c.error == 0);
    }
  }
  os_release(host);
  return out;
}

}  // namespace

/// libmalloc's hook: while set, it is called at every call of the heap in the process; its arguments say
/// which.
extern "C" {
extern void (*malloc_logger)(std::uint32_t, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t,
                             std::uint32_t);
}

namespace {

pthread_t g_heap_thread{};  ///< heap_calls' thread
int g_heap_calls = 0;       ///< its calls of the heap

/// The calls of the heap that `f` makes on this thread. RealtimeSanitizer is off meanwhile: it would end the
/// process at the first one it sees.
template <class F>
int heap_calls(F&& f) {
  [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
  g_heap_thread = pthread_self();
  g_heap_calls = 0;
  malloc_logger = [](std::uint32_t, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t,
                     std::uint32_t) {
    if (pthread_equal(pthread_self(), g_heap_thread) != 0) ++g_heap_calls;
  };
  f();
  malloc_logger = nullptr;
  return g_heap_calls;
}

/// Empties the method cache of `g`'s class, as it is when the process starts: a class that gains a method
/// begins anew.
void forget_methods(os_workgroup_t g) {
  static int serial = 0;
  const std::string name = "bdsm_test_nothing_" + std::to_string(serial++);
  REQUIRE(class_addMethod(object_getClass(reinterpret_cast<id>(g)), sel_registerName(name.c_str()),
                          reinterpret_cast<IMP>(+[](id, SEL) {}), "v@:"));
}

}  // namespace

// Claim: once the ring has been through a prepare, the audio thread's first reference to a workgroup of any
// kind takes nothing from the heap (the ring's overview: a retain is a message, and a class's first message
// allocates). Method: the class's method cache emptied, then the first push() of such a workgroup into a new
// ring, with every call of the heap on this thread counted: without reopen(), which shows that the count sees
// it, and with it. A system that needs no such call, or a sanitizer's heap that hides it, gives a warning.
TEST_CASE("workgroup ring: after a prepare the first reference takes nothing from the heap",
          "[workgroups][ring][first]") {
  const os_workgroup_interval_t interval = OsIntervalTraits::create("bdsm tests: a device");
  REQUIRE(interval != nullptr);
  const std::array<os_workgroup_t, 3> kinds{
      interval, os_workgroup_parallel_create("bdsm tests: a parallel one", nullptr),
      os_workgroup_create_with_workgroup("bdsm tests: one made from another", interval)};
  for (const os_workgroup_t g : kinds) {
    REQUIRE(g != nullptr);
    INFO(object_getClassName(reinterpret_cast<id>(g)));
    const auto first_push = [g](bool prepared) {
      WorkgroupRing<OsGroupTraits, MovedCounter> ring{OsGroupTraits{}};
      forget_methods(g);
      if (prepared) ring.reopen();
      MovedCounter::pass(1.0);
      const int calls = heap_calls([&] { ring.push(g); });
      CHECK(ring.counts().in_use == 1);
      CHECK(ring.clear());
      return calls;
    };
    if (first_push(false) == 0) WARN("a first reference takes nothing from the heap here, or none is seen");
    CHECK(first_push(true) == 0);
  }
  for (const os_workgroup_t g : kinds) os_release(g);
}

// Claim: a real workgroup whose last reference is the ring's is freed by reclaim(), on the thread that calls
// it, never by the push() that replaces or withdraws it. RealtimeSanitizer reports a free under push(), which
// is nonblocking: in CI's macos-pools job this case passes on the ring and W15 is reported (mutant_W15_free,
// tests/cpp/CMakeLists.txt). Method: the ring alone, on one thread, so that nobody else holds a reference:
// two workgroups delivered, the host's reference to each dropped at once, then a null.
TEST_CASE("workgroup ring: a real workgroup is freed by reclaim(), never under push() (W15's free)",
          "[workgroups][ring][devices][W15rt]") {
  WorkgroupRing<OsGroupTraits, MovedCounter> ring{OsGroupTraits{}};
  ring.reopen();  // as at a prepare: else the first retain goes to the heap, and the report may name that
  for (int i = 0; i < 2; ++i) {
    const os_workgroup_interval_t g = OsIntervalTraits::create("bdsm tests: a device");
    REQUIRE(g != nullptr);
    MovedCounter::pass(1.0);
    ring.push(g);
    os_release(g);
  }
  CHECK(ring.counts().in_use == 2);
  MovedCounter::pass(1.0);
  ring.push(nullptr);
  CHECK(ring.counts().in_use == 2);
  CHECK(ring.reclaim() == 2);
  CHECK(ring.clear());
}

// Claim: with real workgroups delivered, replaced and withdrawn while the workers run jobs, no join, leave,
// start or finish fails, none is made inside a region, the jobs give the serial twin's bits, and nothing is
// freed on the audio thread or on a worker, though the ring's reference is the only one left to each
// workgroup soon after it is delivered (RealtimeSanitizer, in CI's macos-pools job, reports any free made
// under push() or a worker's per-block calls). Method: device_changes at P = 2 and min(4, cores).
TEST_CASE("workgroup ring: device changes on real workgroups while the workers run jobs",
          "[workgroups][ring][devices][tsan]") {
  const int top = rt_participants(4);
  if (top < 2) SKIP("one core: no worker can run beside the caller");
  std::vector<int> ps{2};
  if (top > 2) ps.push_back(top);
  for (const int p : ps) {
    INFO("P = " << p);
    const DeviceRun r = device_changes(p, 240, 0x6D0U + static_cast<std::uint64_t>(p));
    CHECK(r.refused == 0);
    CHECK(r.identical);
    CHECK(r.delivered > 20);
    CHECK(r.nulls > 0);
    CHECK(r.repeats > 0);
    CHECK(r.report.ring.joins > 0);
    CHECK(r.report.ring.join_failures == 0);
    CHECK(r.report.ring.repeats >= static_cast<std::uint64_t>(r.repeats));
    CHECK(r.report.ring.reclaimed > 0);
    CHECK(r.report.ring_out == RingOut::no);
    CHECK(r.report.interval.join_failures == 0);
    CHECK(r.report.interval.start_failures + r.report.interval.finish_failures == 0);
    CHECK(r.report.interval.started > 0);
    WARN("device changes at P = " << p << ": " << r.blocks << " blocks, " << r.delivered << " workgroups, "
                                  << r.nulls << " nulls, " << r.repeats << " repeats; joins "
                                  << r.report.ring.joins << ", reclaimed " << r.report.ring.reclaimed
                                  << ", the interval driven in " << r.report.interval.started << " blocks");
  }
}

// Claim: a real workgroup that was cancelled (its device gone) counts as a failed join, EINVAL: the workers
// are in none, the interval is not driven, the jobs run all the same; a null takes them back to the interval.
// Method: a cancelled workgroup from AudioWorkIntervalCreate delivered between blocks.
TEST_CASE("membership: a cancelled workgroup counts as a failed join",
          "[workgroups][membership][devices][tsan]") {
  const int p = rt_participants(3);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  OsRig rig(p);
  const bdsmtest::Watchdog wd = guard("a cancelled workgroup", rig.pool);
  rig.start(p - 1);
  const os_workgroup_interval_t gone =
      AudioWorkIntervalCreate("bdsm tests: gone", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
  REQUIRE(gone != nullptr);
  os_workgroup_cancel(gone);
  for (int b = 0; b < 3; ++b) CHECK(rig.block(p, mach_absolute_time()));
  MovedCounter::pass(1.0);
  rig.groups.push(gone);
  for (int b = 0; b < 5; ++b) CHECK(rig.block(p, mach_absolute_time()));
  REQUIRE(rig.settled());
  CHECK(all_in(rig.groups, p - 1, Workgroup::none));
  CHECK(rig.groups.report().ring.join_failures == static_cast<std::uint64_t>(p - 1));
  CHECK(rig.groups.report().interval.started == 3);
  MovedCounter::pass(1.0);
  rig.groups.push(nullptr);
  for (int b = 0; b < 3; ++b) CHECK(rig.block(p, mach_absolute_time()));
  REQUIRE(rig.settled());
  CHECK(all_in(rig.groups, p - 1, Workgroup::interval));
  CHECK(rig.groups.report().interval.started == 6);
  rig.pool.stop();
  CHECK(rig.groups.release() == Status::ok);
  os_release(gone);
}

// Claim: with real workgroups too, a ring that filled sends the workers back from the host's workgroup to the
// private interval, which is driven in every block from then on, whatever is delivered, until the next
// prepare opens the ring again; no call fails or is misplaced on the way, and what the ring kept is released
// by the message thread. Method: one more workgroup than there are slots, a second apart on the ring's clock,
// with no reclaim; blocks; a restart, and one more workgroup.
TEST_CASE("membership: a full ring of real workgroups sends the workers back to the private interval",
          "[workgroups][membership][devices][tsan]") {
  const int p = rt_participants(3);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  OsRig rig(p);
  const bdsmtest::Watchdog wd = guard("a full ring of real workgroups", rig.pool);
  rig.start(p - 1);
  auto blocks = [&](int count) {
    for (int b = 0; b < count; ++b) CHECK(rig.block(p, mach_absolute_time()));
    REQUIRE(rig.settled());
  };
  auto push_new = [&] {
    const os_workgroup_interval_t g = OsIntervalTraits::create("bdsm tests: a device");
    REQUIRE(g != nullptr);
    MovedCounter::pass(1.0);
    rig.groups.push(g);
    os_release(g);  // the ring's reference is the last, or, once it has given up, there is none
  };
  push_new();
  blocks(2);
  CHECK(all_in(rig.groups, p - 1, Workgroup::host));
  for (int i = 0; i < OsGroups::Ring::kSlots; ++i) push_new();
  CHECK(rig.groups.ring().out() == RingOut::full);
  CHECK(rig.groups.wants_stamps());
  blocks(3);
  CHECK(all_in(rig.groups, p - 1, Workgroup::interval));
  CHECK(rig.groups.report().interval.started == 3);
  CHECK(rig.groups.reclaim() == OsGroups::Ring::kSlots);
  push_new();  // room again, but the ring stays shut
  blocks(3);
  CHECK(all_in(rig.groups, p - 1, Workgroup::interval));
  CHECK(rig.groups.report().interval.started == 6);
  rig.pool.stop();
  rig.start(p - 1);
  blocks(3);
  CHECK(all_in(rig.groups, p - 1, Workgroup::interval));
  CHECK(rig.groups.report().interval.started == 3);
  push_new();  // open again
  blocks(1);
  CHECK(all_in(rig.groups, p - 1, Workgroup::host));
  rig.pool.stop();
  CHECK(rig.groups.release() == Status::ok);
  for (const Call& c : rig.log.calls()) {
    CHECK(c.error == 0);
    CHECK_FALSE(c.in_region);
  }
}

// ===========================================================================================================
// Level 0: the twin's bits; the probe; the random life
// ===========================================================================================================

namespace {

/// What an identity run met.
struct MovingRun {
  int blocks = 0;                   ///< blocks of jobs
  int moved = 0;                    ///< deliveries that changed the ring
  int together = 0;                 ///< blocks two workers joined (one, where there is only one)
  int mixed = 0;                    ///< blocks after which the workers were not all in the same place
  int prepares = 0;                 ///< prepares: the first, and one more whenever the interval was given up
  std::uint64_t driven = 0;         ///< blocks the interval was driven in, over all of them
  std::uint64_t failed_joins = 0;   ///< joins that failed, the interval's and the ring's
  std::uint64_t failed_starts = 0;  ///< the interval's starts that failed
  std::uint64_t failed_finishes = 0;  ///< and its finishes

  /// What the workgroups counted since the last prepare, added (`last`: the ring's counts too, which no
  /// prepare resets).
  void add(const GroupsReport& r, bool last) {
    driven += r.interval.started;
    failed_joins += r.interval.join_failures + (last ? r.ring.join_failures : 0);
    failed_starts += r.interval.start_failures;
    failed_finishes += r.interval.finish_failures;
  }
  /// Everything the case is about has happened at P = p: workers took part; with two or more of them they
  /// were apart after a block, a join failed, the interval was driven, and a start or a finish failed.
  [[nodiscard]] bool all_seen(int p) const {
    if (p == 1) return moved > 0;
    if (p == 2) return moved > 0 && together > 0;
    return moved > 0 && together > 0 && mixed > 0 && failed_joins > 0 && driven > 0 &&
           failed_starts + failed_finishes > 0;
  }
};

/// 400 blocks of jobs at P = p, and more, up to 10 s of them, until MovingRun::all_seen: on fakes that fail a
/// tenth of the joins and a twentieth of the starts and finishes, the ring moved before one block in three (a
/// workgroup, a null, the same again), blocks at a random P one time in four, workers resting every 5 ms, a
/// new prepare whenever the interval was given up (its driver's joins fail too), and a message thread that
/// reclaims all the while: after every job the serial twin's bits.
MovingRun moving_identity(int p, std::uint64_t seed) {
  INFO("P = " << p << ", seed " << seed);
  MovingRun out;
  FakeDispatch world;
  std::vector<FakeGroup*> g;
  for (int i = 0; i < 8; ++i) g.push_back(world.host_create());
  world.set_odds(Odds{100, 50, 50});
  int abandoned = 0;  // intervals let go unreleased, on purpose
  {
    // As Rig, with rests: a front end's own timing.
    WorkerMarks marks(seed);
    FakeGroups groups(LoggedGroupTraits<FakeGroupTraits>{FakeGroupTraits{&world}, nullptr},
                      LoggedIntervalTraits<FakeIntervalTraits>{FakeIntervalTraits{&world}, nullptr});
    bdsm::pools::PoolTiming timing = rt_timing(true);
    timing.rest_after_s = 5e-3;
    timing.rest_min_s = 1e-3;
    RtPool pool(p, timing);
    pool.set_observer(&marks);
    REQUIRE(pool.set_groups(&groups) == Status::ok);
    auto prepare = [&] {
      ++out.prepares;
      REQUIRE(groups.prepare("bdsm tests") == Status::ok);
      REQUIRE(pool.start(realtime_setup(kPeriodS), p - 1) == Status::ok);
      if (p > 1) REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
    };
    prepare();
    const Shape shape{3, true, true, p};
    SynthJob job(shape);
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
    Twin twin(shape);
    bdsmtest::Watchdog wd = guard("identity with the membership moving", pool, &job);
    Reclaimer message(groups, std::chrono::microseconds(50));
    std::mt19937_64 rng(seed);
    auto draw = [&rng](int k) { return static_cast<int>(rng() % static_cast<std::uint64_t>(k)); };
    auto seen = [&] {
      MovingRun so_far = out;
      so_far.add(groups.report(), true);
      return so_far.all_seen(p);
    };
    const bdsmtest::block_pool::TimeBound on(5.0 * kBoundS * kSlow);
    for (int b = 0; b < 400 || (!seen() && on.left()); ++b) {
      if (groups.interval().out()) {
        out.add(groups.report(), false);
        pool.stop();
        prepare();
      }
      if (b % 3 == 1) {
        REQUIRE(has_room(groups));
        MovedCounter::pass(1.0);
        const std::uint64_t before = groups.ring().counts().changes;
        const int what = draw(10);
        deliver(groups, what < 3 ? nullptr : g[static_cast<std::size_t>(what - 2)]);
        if (groups.ring().counts().changes > before) ++out.moved;
      }
      const int bp = draw(4) == 0 ? 1 + draw(p) : p;
      BlockTiming t;
      if (groups.wants_stamps()) t = BlockTiming{world.now(), world.now() + ticks(kPeriodS)};
      pool.set_block_timing(t);
      REQUIRE(pool.begin_block(static_cast<std::uint64_t>(b), bp) == Status::ok);
      const int jobs = 1 + draw(3);
      for (int k = 0; k < jobs; ++k) {
        const int len = 1 + draw(job.left_in_tick());
        REQUIRE(job.run(len, bp) == Status::ok);
        twin.run(len);
        REQUIRE(job.digest() == twin.job.digest());
      }
      pool.end_block();
      if (pool.last_block().joined >= std::min(2, p - 1) && p > 1) ++out.together;
      bool same = true;
      for (int w = 2; w < p; ++w) same = same && groups.place(w) == groups.place(1);
      if (!same) ++out.mixed;
      ++out.blocks;
      if (b % 8 == 0) std::this_thread::sleep_for(std::chrono::microseconds(200));
      wd.tick();
    }
    message.stop();
    out.add(groups.report(), true);
    pool.stop();
    CHECK(groups.release() == Status::ok);
    CHECK(world.members() == 0);
    abandoned = groups.report().interval.abandoned;  // that release may have let one go
  }
  CHECK(world.held_by_us() == abandoned);
  CHECK(world.breaches() == no_breach);
  return out;
}

}  // namespace

// Claim: Level 0 with the workers in workgroups: whatever the membership does under the jobs, their bits are
// the serial twin's. Workers in the interval, in a workgroup and in none, in one block; joins, starts and
// finishes failing at random; the ring moved every third block and reclaimed all the while; and no rule of
// libdispatch broken in any of it. Method: moving_identity at every P up to rt_participants(8), or (4)
// under ThreadSanitizer; each of these is checked to have happened at every P of 3 or more.
TEST_CASE("workgroups: the twin's bits at every P with the membership moving and calls failing",
          "[workgroups][identity][tsan]") {
  const int top = rt_participants(kTsan ? 4 : 8);
  for (int p = 1; p <= top; ++p) {
    const MovingRun r = moving_identity(p, 630U + static_cast<std::uint64_t>(p));
    WARN("identity at P = " << p << ", the membership moving: " << r.blocks << " blocks, " << r.prepares
                            << " prepares, " << r.moved << " changes, " << r.together
                            << " blocks with workers together, " << r.mixed
                            << " with them apart; the interval"
                            << " driven in " << r.driven << "; failed joins " << r.failed_joins << ", starts "
                            << r.failed_starts << ", finishes " << r.failed_finishes);
    CHECK(r.all_seen(p));
  }
}

// Claim: the per-thread checks of a real-time pool (rt_probe.hpp) hold with its workers in the private
// interval: from block one in a fresh instance at P = 2 and min(4, cores), nothing in a region (no
// allocation or free; on macOS no system call and no page fault of the task over participant 0's windows),
// at most one wake per block on the audio thread and one park per worker; and the calls a worker may make
// besides (ADR-0003 5.8: a join at its start, the driver's start and finish once each per block, a leave at
// its stop) are made, on real intervals, all of them outside the regions. Method: run_rt_instances with the
// workgroups around the pool: twice and more, the windows judged as the pool's own case judges them.
TEST_CASE("workgroups: the probe from block one, the named calls outside every region",
          "[workgroups][probe][rt][tsan]") {
  using bdsmtest::rt::Probe;
  const int top = rt_participants(4);
  if (top < 2) SKIP("one core: no worker can run beside the caller");
  std::vector<int> ps{2};
  if (top > 2) ps.push_back(top);
  for (const int p : ps) {
    INFO("P = " << p);
    // One instance with the workgroups around its pool, and the checks every instance must pass.
    auto instance = [p] {
      CallLog log(1U << 14U);
      std::unique_ptr<WorkerMarks> marks;
      OsGroups groups(LoggedGroupTraits<OsGroupTraits>{OsGroupTraits{}, &log},
                      LoggedIntervalTraits<OsIntervalTraits>{OsIntervalTraits{}, &log});
      bdsmtest::rt_pool::RtHooks hooks;
      hooks.observer = [&](bdsm::pools::PoolObserver* probes) -> bdsm::pools::PoolObserver* {
        marks = std::make_unique<WorkerMarks>(1, probes);
        return marks.get();
      };
      hooks.before_start = [&](RtPool& pool) {
        REQUIRE(groups.prepare("bdsm tests: the probe") == Status::ok);
        REQUIRE(pool.set_groups(&groups) == Status::ok);
      };
      hooks.before_block = [&](RtPool& pool) {
        const std::uint64_t now = mach_absolute_time();
        if (groups.wants_stamps()) pool.set_block_timing(BlockTiming{now, now + ticks(kPeriodS)});
      };
      const bdsmtest::rt_pool::RtRun run = bdsmtest::rt_pool::run_rt_instance(p, hooks);
      CHECK(groups.release() == Status::ok);
      if (run.spoiled) return run;  // the machine took a core away for long: run_rt_instances makes it again
      CHECK(run.refused == 0);
      CHECK(run.late == 0);
      CHECK(run.identical);
      std::array<int, 6> made{};
      REQUIRE(log.complete());
      for (const Call& c : log.calls()) {
        CHECK_FALSE(c.in_region);
        CHECK(c.error == 0);
        if (c.what == What::start || c.what == What::finish) CHECK(c.worker == 1);
        ++made[static_cast<std::size_t>(c.what)];
      }
      CHECK(made[static_cast<std::size_t>(What::join)] == p - 1);
      CHECK(made[static_cast<std::size_t>(What::leave)] == p - 1);
      CHECK(made[static_cast<std::size_t>(What::start)] == run.blocks);
      CHECK(made[static_cast<std::size_t>(What::finish)] == run.blocks);
      for (int q = 0; q < p; ++q) {
        const bdsmtest::rt::ThreadCounts& c = run.threads[static_cast<std::size_t>(q)];
        INFO(run.text[static_cast<std::size_t>(q)]);
        CHECK(c.attached);
        if (Probe::counts_allocations()) CHECK((c.allocations == 0 && c.frees == 0));
        CHECK(c.wakes_in_region + c.parks_in_region + c.extra_wakes + c.extra_parks == 0);
        CHECK(c.regions == run.blocks);
      }
      return run;
    };
    const bdsmtest::rt_pool::RtRuns all = bdsmtest::rt_pool::run_rt_instances(instance);
    const bdsmtest::rt::WindowCounts &first = all.runs[0].window, &fresh = all.fresh().window;
    if (Probe::exact_syscalls()) CHECK_FALSE(all.calls_recur);
    if (Probe::exact_faults()) CHECK_FALSE(all.faults_recur);
    std::printf(
        "[P6.3 real time] P = %d, in the private interval: a fresh instance of %d blocks: windows %ld, "
        "system calls %ld, faults %ld (the instance before it: %ld and %ld); %zu instances\n",
        p, all.fresh().blocks, fresh.windows, fresh.syscalls, fresh.faults, first.syscalls, first.faults,
        all.runs.size());
  }
}

namespace {

/// What random_life did, by operation.
struct LifeCounts {
  int prepares = 0, starts = 0, stops = 0, stops_in_block = 0, blocks = 0, deliveries = 0, refused = 0;
  int cancels = 0, reclaims = 0, abandoned = 0;
  int full = 0, hurried = 0;  ///< times the ring gave up, by why
};

/// A front end's life in random order, for `steps` steps on fakes that fail calls at random: prepares and
/// starts, stops between blocks and inside them, blocks at a random P with the stamps the workgroups ask
/// for, deliveries of workgroups, nulls and repeats, some of them cancelled and all of them dropped by the
/// host when it likes, now and then twenty at a stretch, so that the ring gives up; reclaims from this thread
/// and, on every other seed, from one that does nothing else (a host may prepare on another thread than the
/// message thread, whose timer reclaims meanwhile), and calls made at the wrong time, which are refused.
/// Checks after each step what must hold between steps, and at the end that no rule was broken and nothing of
/// ours is left.
LifeCounts random_life(std::uint64_t seed, int steps, int p) {
  INFO("seed " << seed);
  LifeCounts n;
  FakeDispatch world;
  std::mt19937_64 rng(seed);
  auto draw = [&rng](int k) { return static_cast<int>(rng() % static_cast<std::uint64_t>(k)); };
  std::vector<FakeGroup*> hosts;  // workgroups the host still holds
  FakeGroup* current = nullptr;
  std::uint64_t abandoned = 0;
  {
    FakeRig rig(p, world, seed);
    FakeGroups& groups = rig.groups;
    bdsmtest::Watchdog wd = guard("a random life", rig.pool);
    std::optional<Reclaimer<FakeGroups>> message;
    if (seed % 2 == 0) message.emplace(groups, std::chrono::microseconds(20));
    world.set_odds(Odds{draw(3) * 60, draw(3) * 60, draw(3) * 200});  // finishes fail up to 2 in 5
    bool running = false, open = false;
    for (int i = 0; i < steps; ++i) {
      INFO("step " << i);
      const int op = draw(100);
      if (op < 6) {  // a prepare and a start; refused while the workers run
        const Status want = running ? Status::not_ready : Status::ok;
        REQUIRE(groups.prepare("bdsm tests") == want);
        ++n.prepares;
        if (running) {
          ++n.refused;
          REQUIRE(rig.pool.set_groups(&groups) == Status::not_ready);
        } else if (!open) {
          REQUIRE(rig.pool.start(realtime_setup(kPeriodS), p - 1) == Status::ok);
          REQUIRE(rig.pool.apply_caller_class(rt_caller()) == Status::ok);
          running = true;
          ++n.starts;
        }
      } else if (op < 11) {  // a stop, inside a block too; then, one time in two, a release
        rig.pool.stop();
        if (running) ++n.stops;
        if (running && open) ++n.stops_in_block;
        running = false;
        REQUIRE(world.members() == 0);
        if (draw(2) == 0) REQUIRE(groups.release() == Status::ok);
      } else if (op < 14 && running) {  // a release at the wrong time
        REQUIRE(groups.release() == Status::not_ready);
        ++n.refused;
      } else if (op < 60) {  // a block, or its end
        if (open) {
          rig.pool.end_block();
          open = false;
        } else {
          BlockTiming t;
          if (groups.wants_stamps()) t = BlockTiming{world.now(), world.now() + ticks(kPeriodS)};
          rig.pool.set_block_timing(t);
          REQUIRE(rig.pool.begin_block(rig.id++, 1 + draw(p)) == Status::ok);
          open = true;
          ++n.blocks;
          for (int k = draw(600); k > 0; --k) bdsm::rt::cpu_relax();
        }
      } else if (op < 85) {  // a delivery: a new workgroup, one of the host's, the current one, or null
        // One in 60 is twenty new ones, a second apart or all at once: the ring fills, or is hurried.
        const bool stretch = draw(60) == 0;
        const double apart_s = stretch ? draw(2) : 0.5 * std::min(draw(4), 1);
        const std::uint64_t gave_up = groups.ring().counts().gave_up;
        for (int left = stretch ? 20 : 1; left > 0; --left) {
          MovedCounter::pass(apart_s);
          const int what = stretch ? 1 : draw(6);
          if (what == 0) {
            current = nullptr;
          } else if (what < 4 || hosts.empty()) {
            current = world.host_create();
            hosts.push_back(current);
            if (draw(8) == 0) {
              FakeDispatch::cancel(current);
              ++n.cancels;
            }
          } else if (what == 4) {
            current = hosts[static_cast<std::size_t>(draw(static_cast<int>(hosts.size())))];
          }
          deliver(groups, current);
          ++n.deliveries;
        }
        if (groups.ring().counts().gave_up > gave_up)
          ++(groups.ring().out() == RingOut::full ? n.full : n.hurried);
      } else if (op < 92 && !hosts.empty()) {  // the host drops one, as when a device goes
        const auto k = static_cast<std::size_t>(draw(static_cast<int>(hosts.size())));
        if (hosts[k] != current) {  // the one it still renders in stays its own
          world.host_release(hosts[k]);
          hosts.erase(hosts.begin() + static_cast<std::ptrdiff_t>(k));
        }
      } else {
        groups.reclaim();
        ++n.reclaims;
      }
      // Between steps: a running worker is where the log says one can be, and the counts agree.
      const GroupsReport r = groups.report();
      REQUIRE(r.in_none + r.in_interval + r.in_host == (running ? p - 1 : 0));
      if (!running) REQUIRE(all_in(groups, p - 1, Workgroup::none));
      REQUIRE(world.breaches() == no_breach);
      wd.tick();
    }
    if (open) rig.pool.end_block();
    rig.pool.stop();
    message.reset();
    CHECK(groups.release() == Status::ok);
    abandoned = static_cast<std::uint64_t>(groups.report().interval.abandoned);
    n.abandoned = static_cast<int>(abandoned);
  }
  CHECK(world.members() == 0);
  // Nothing of ours is left but what release() let go on purpose.
  CHECK(static_cast<std::uint64_t>(world.held_by_us()) == abandoned);
  CHECK(world.breaches() == no_breach);
  return n;
}

}  // namespace

// Claim: no order of a front end's calls breaks a rule or leaves anything behind: random_life's operations in
// random order, with calls failing at random and, on every other seed, a message thread reclaiming all the
// while, break none of libdispatch's rules or the pools' own, are refused only where the headers say so, and
// end with no member and no reference of ours but the intervals abandoned on purpose. Method:
// BDSM_P6_FUZZ_SEEDS seeds (24) of BDSM_P6_FUZZ_STEPS steps (2,000; 500 under ThreadSanitizer) at P = min(4,
// cores - 1).
TEST_CASE("workgroups: a random life, with calls failing at random, breaks no rule",
          "[workgroups][lifecycle][fuzz][tsan]") {
  const int seeds = env_int("BDSM_P6_FUZZ_SEEDS", 24);
  const int steps = env_int("BDSM_P6_FUZZ_STEPS", kTsan ? 500 : 2000);
  const int p = std::min(4, std::max(2, bdsmtest::block_pool::max_spin_p() - 1));
  LifeCounts all;
  for (int s = 0; s < seeds; ++s) {
    const LifeCounts n = random_life(6300U + static_cast<std::uint64_t>(s), steps, p);
    all.prepares += n.prepares;
    all.starts += n.starts;
    all.stops += n.stops;
    all.stops_in_block += n.stops_in_block;
    all.blocks += n.blocks;
    all.deliveries += n.deliveries;
    all.refused += n.refused;
    all.cancels += n.cancels;
    all.reclaims += n.reclaims;
    all.abandoned += n.abandoned;
    all.full += n.full;
    all.hurried += n.hurried;
  }
  WARN("random lives at P = " << p << ": prepares " << all.prepares << ", starts " << all.starts << ", stops "
                              << all.stops << " (inside a block " << all.stops_in_block << "), blocks "
                              << all.blocks << ", deliveries " << all.deliveries << " (cancelled "
                              << all.cancels << "), the ring full " << all.full << " times and hurried "
                              << all.hurried << ", reclaims " << all.reclaims << ", refused " << all.refused
                              << ", intervals abandoned " << all.abandoned);
  CHECK(all.starts > 0);
  CHECK(all.stops > 0);
  CHECK(all.stops_in_block > 0);
  CHECK(all.blocks > 0);
  CHECK(all.deliveries > 0);
  CHECK(all.full > 0);
  CHECK(all.hurried > 0);
  CHECK(all.refused > 0);
}

// Claim: the ring under load: an audio thread that delivers a workgroup before every other block, workers
// that follow it at every wake, and two threads that reclaim without pause (the message thread's timer, and a
// prepare's on another thread) break no rule and lose no slot: every reference taken is dropped, once. Under
// ThreadSanitizer the handshake's accesses to the slots are free of races (it models the ring's atomics:
// there is no fence in it). A delivery is skipped while every slot is in use, where the ring would give up.
// Method: 3,000 blocks at P = min(4, cores) on fakes (800 in a slow build), 32 workgroups in turn; and more,
// up to 10 s of them, until more workgroups were delivered than there are slots and a worker joined one: on a
// busy machine the other threads may wait that long for a core.
TEST_CASE("workgroup ring: an audio thread, its workers and a message thread, all at full speed",
          "[workgroups][ring][stress][tsan]") {
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  const int blocks = kSlow > 1.0 ? 800 : 3000;
  FakeDispatch world;
  std::vector<FakeGroup*> g;
  for (int i = 0; i < 32; ++i) g.push_back(world.host_create());
  std::uint64_t delivered = 0;  // the audio thread's, as the next; read once it has stopped
  int ran = 0;                  // blocks run
  GroupsReport r;
  {
    FakeRig rig(p, world);
    rig.start(p - 1);
    bdsmtest::Watchdog wd = guard("the ring at full speed", rig.pool);
    Reclaimer timer(rig.groups, std::chrono::microseconds(0));
    Reclaimer preparer(rig.groups, std::chrono::microseconds(0));
    std::thread audio([&] {
      mark_audio_thread();
      const bdsm::rt::Job nop{[](const bdsm::rt::JobCall&) noexcept BDSM_NONBLOCKING {}, nullptr};
      auto short_of_it = [&] {
        return delivered <= static_cast<std::uint64_t>(FakeGroups::Ring::kSlots) ||
               rig.groups.ring().counts().joins == 0;
      };
      const bdsmtest::block_pool::TimeBound on(5.0 * kBoundS * kSlow);
      for (int b = 0; b < blocks || (short_of_it() && on.left()); ++b) {
        if (b >= blocks) std::this_thread::sleep_for(std::chrono::microseconds(100));  // the others' turn
        if (b % 2 == 0 && rig.groups.ring().counts().in_use < FakeGroups::Ring::kSlots) {
          MovedCounter::pass(1.0);
          rig.groups.push(g[static_cast<std::size_t>(delivered++ % 32)]);
        }
        (void)rig.pool.begin_block(static_cast<std::uint64_t>(b), p);
        (void)rig.pool.run(nop, p);
        for (int i = 0; i < 200; ++i) bdsm::rt::cpu_relax();
        rig.pool.end_block();
        ++ran;
        wd.tick();
      }
    });
    audio.join();
    timer.stop();
    preparer.stop();
    r = rig.groups.report();
    rig.pool.stop();
    CHECK(rig.groups.release() == Status::ok);
  }
  CHECK(r.ring.changes == delivered);
  CHECK(delivered > static_cast<std::uint64_t>(FakeGroups::Ring::kSlots));
  CHECK(r.ring_out == RingOut::no);
  CHECK(r.ring.joins > 0);
  CHECK(world.members() == 0);
  CHECK(world.held_by_us() == 0);
  CHECK(world.breaches() == no_breach);
  WARN("the ring at full speed, P = " << p << ": " << r.ring.changes << " deliveries in " << ran
                                      << " blocks, " << r.ring.joins << " joins, " << r.ring.reclaimed
                                      << " slots reclaimed while it ran");
}

// ===========================================================================================================
// Placement (reported, never checked)
// ===========================================================================================================

namespace {

/// The processors the workers' blocks ran on, read as each region opens (pthread_cpu_number_np: no system
/// call), and passed on to the marks.
class CpuNotes final : public bdsm::pools::PoolObserver {
 public:
  static constexpr std::size_t kCpus = 64;  ///< processors counted
  void attach(int /*w*/) noexcept override {}
  void region_open(int /*w*/, const BlockInfo& /*b*/) noexcept BDSM_NONBLOCKING override { note(); }
  void region_close(int /*w*/, const BlockInfo& /*b*/) noexcept BDSM_NONBLOCKING override {}
  void note_park(int /*w*/, std::uint64_t /*id*/) noexcept BDSM_NONBLOCKING override {}
  void note_wake(std::uint64_t /*id*/) noexcept BDSM_NONBLOCKING override {}
  /// "cpu 4: 120, cpu 5: 118, ...": worker blocks by processor.
  [[nodiscard]] std::string text() const {
    std::string s;
    for (std::size_t c = 0; c < kCpus; ++c) {
      const long n = on_[c].load();
      if (n > 0) s += (s.empty() ? "cpu " : ", cpu ") + std::to_string(c) + ": " + std::to_string(n);
    }
    return s;
  }

 private:
  BDSM_POOLS_ESCAPE_BEGIN
  /// The calling worker's processor, counted (the call carries no annotation).
  void note() noexcept BDSM_NONBLOCKING {
    std::size_t cpu = 0;
    if (pthread_cpu_number_np(&cpu) == 0 && cpu < kCpus) on_[cpu].fetch_add(1, std::memory_order_relaxed);
  }
  BDSM_POOLS_ESCAPE_END
  std::array<std::atomic<long>, kCpus> on_{};  ///< worker blocks, by processor
};

}  // namespace

// Claim: none that can fail: where the workers' blocks ran, in the private interval and in no workgroup, for
// a real-time caller that sleeps between blocks of 128 samples, as a host's does. Placement is the system's
// (ADR-0003 3.7 measured it under load; A9 checks it in Live); a virtual machine shows one kind of processor.
// Method: 300 blocks each way at P = min(4, cores), the processors counted as the regions open.
TEST_CASE("workgroups: where the workers ran, in the interval and in none (reported)",
          "[workgroups][placement][report][tsan]") {
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  for (const bool grouped : {true, false}) {
    CpuNotes notes;
    WorkerMarks marks(1, &notes);
    bdsm::pools::Membership<> groups;  // the production workgroups, nothing noted
    RtPool pool(p, rt_timing());
    pool.set_observer(&marks);
    if (grouped) {
      REQUIRE(groups.prepare("bdsm tests: placement") == Status::ok);
      REQUIRE(pool.set_groups(&groups) == Status::ok);
    }
    REQUIRE(pool.start(realtime_setup(kPeriodS), p - 1) == Status::ok);
    REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
    bdsmtest::Watchdog wd = guard("placement", pool);
    double last_join_s = 0.0;
    int joined = 0;
    on_realtime_thread([&] {
      const bdsm::rt::Job nop{[](const bdsm::rt::JobCall&) noexcept BDSM_NONBLOCKING {}, nullptr};
      std::uint64_t due = mach_absolute_time();
      for (int b = 0; b < 300; ++b) {
        due += ticks(kPeriodS);
        mach_wait_until(due);
        const std::uint64_t now = mach_absolute_time();
        if (groups.wants_stamps()) pool.set_block_timing(BlockTiming{now, now + ticks(kPeriodS)});
        (void)pool.begin_block(static_cast<std::uint64_t>(b), p);
        (void)pool.run(nop, p);
        bdsmtest::rt_pool::busy_counter(200e-6, bdsm::pools::counter_info().hz);
        pool.end_block();
        if (pool.last_block().joined == p - 1) {
          last_join_s += pool.last_block().last_join_s;
          ++joined;
        }
        wd.tick();
      }
    });
    std::printf(
        "[P6.3 placement] P = %d, the workers in %s: %s; all of them in %d of 300 blocks, the last "
        "after %.1f us on average\n",
        p, grouped ? "the private interval" : "no workgroup", notes.text().c_str(), joined,
        joined > 0 ? 1e6 * last_join_s / joined : 0.0);
    pool.stop();
    CHECK(groups.release() == Status::ok);
  }
}
