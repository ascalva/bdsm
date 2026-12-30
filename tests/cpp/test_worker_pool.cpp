// -- Tests / Worker pool: a plug-in instance's threads, without a host and without JUCE ---------------------
// OBJECT:    plugin/common's worker_pool.hpp and thread_settings.hpp, and the pools' caller_class.hpp and
//            page_touch.hpp: the settings' texts, their sources and the plan each gives on a machine; the
//            caller's class read from outside, while its thread lives and after; the pages of a binary read;
//            the pool chosen at each prepare, its workers' class, and the participants block by block, with a
//            stub piano or a holdable instrument as the engine; blocks that are late for good, instances
//            that leave each other no pause, and a block that does not end; the prepare on a real-time
//            thread; the test mode; the keeper of the instrument's memory; the reports; and a random life.
// INVARIANT: every wait for a thread is bounded; a case that needs real-time threads is skipped where the
//            system gives none (Linux without a real-time limit); each case that runs a pool does so under
//            the watchdog.
// ENFORCED:  test (these cases): those that make threads in the tsan label, RUN_SERIAL, each with a TIMEOUT
//            (tests/cpp/CMakeLists.txt); under ThreadSanitizer and RealtimeSanitizer in CI's jobs of those
//            names. The mutant W17 (scripts/mutants) must fail "prepares and blocks in turn on one thread".
// SEE:       worker_pool.hpp (what is tested, and its table of three threads); test_engine_jobs.cpp (the
//            engine's jobs on the pools themselves); tests/plugin (the same behind JUCE's processor).
//
// The three threads. A plug-in's instance is prepared by one thread, called by another and watched by a
// third. Here the test's own thread prepares and polls, and AudioThread (host_fixture.hpp) is the host's: a
// thread that stays, so that its class can be read while it lives.
//
// The samples. Nothing a pool decides may change one, so nearly every case ends in the same comparison: what
// the instance rendered against a serial stub given the same events (Instance::same_as_serial).
//
// The counts, on a busy machine. The rules that lower the count for a while act when a worker does not run in
// time, and on a machine full of other work that is the system's doing. So a case that expects a count of a
// live host plays on until the rules have let go of it (settled), and one that waits for a worker to do
// something plays a block at each look, since a worker only does it at a block. In a sanitizer's build nearly
// every block is late, by nature, and the late watch and the common pause would keep the workers away from
// most of them: there only the cases about the two have them.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <sys/mman.h>
#include <sys/resource.h>
#include <thread>
#include <type_traits>
#include <unistd.h>
#include <vector>
#if defined(__APPLE__)
#include <mach-o/getsect.h>
#include <mach-o/ldsyms.h>
#include <mach/mach.h>
#endif

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/engine/stub_piano.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/caller_class.hpp"
#include "bdsm/pools/late_watch.hpp"
#include "bdsm/pools/page_touch.hpp"
#include "bdsm/pools/park_wait.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/pools/topology.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/memory_keeper.hpp"
#if defined(__APPLE__)
#include "bdsm/pools/membership.hpp"
#endif

#include "block_pool_fixture.hpp"
#include "host_fixture.hpp"
#include "realtime_pool_fixture.hpp"
#include "thread_settings.hpp"
#include "two_groups.hpp"
#include "watchdog.hpp"
#include "worker_pool.hpp"

#if defined(__linux__)
#include <sys/syscall.h>
#endif

namespace {

using bdsm::Status;
using bdsm::engine::Engine;
using bdsm::engine::StubPiano;
using bdsm::plugin::kMostThreads;
using bdsm::plugin::parse_test_pool;
using bdsm::plugin::parse_threads;
using bdsm::plugin::parse_threads_read;
using bdsm::plugin::plan_for;
using bdsm::plugin::PoolKind;
using bdsm::plugin::PoolPlan;
using bdsm::plugin::PoolReport;
using bdsm::plugin::PrepareInfo;
using bdsm::plugin::resolve;
using bdsm::plugin::SettingTexts;
using bdsm::plugin::TestPool;
using bdsm::plugin::ThreadPreference;
using bdsm::plugin::ThreadSettings;
using bdsm::pools::CallerClass;
using bdsm::pools::CommonPause;
using bdsm::pools::LateRules;
using bdsm::pools::PauseRules;
using bdsm::pools::ThreadClass;
using bdsm::pools::Topology;
using bdsmtest::block_pool::HoldPoint;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::kTsan;
using bdsmtest::block_pool::realtime_granted;
using bdsmtest::block_pool::TimeBound;
using bdsmtest::block_pool::wait_until;
using bdsmtest::host::AudioThread;
using bdsmtest::host::field;
using bdsmtest::host::Folder;
using bdsmtest::host::report_lines;
using bdsmtest::rt_pool::kBoundS;
using Mode = ThreadPreference::Mode;
using Test = TestPool::Mode;

constexpr double kFs = 48000.0;
/// The bound of a wait for something that only a busy machine puts off [s]: a margin, never waited out by a
/// pass. Shorter than the watchdog's, so that the case fails with its own words.
constexpr double kPatienceS = kSlow == 1.0 ? 30.0 : 50.0;

/// The late watch's values with which it never finds anything.
LateRules no_late_rules() {
  LateRules r;
  r.late_s = 1e6;
  return r;
}

}  // namespace

// ===========================================================================================================
// The settings, and the plan
// ===========================================================================================================

// Claim: a text is a preference, a time to read it or a test mode exactly in the forms thread_settings.hpp
// names, in any case and with spaces around it, and nothing else is.
TEST_CASE("thread settings: what each text means", "[worker_pool][settings]") {
  CHECK(parse_threads("off") == ThreadPreference{Mode::off, 0});
  CHECK(parse_threads("1") == ThreadPreference{Mode::off, 0});
  CHECK(parse_threads(" Auto\n") == ThreadPreference{Mode::automatic, 0});
  for (int n = 2; n <= kMostThreads; ++n) {
    CHECK(parse_threads(std::to_string(n)) == ThreadPreference{Mode::count, n});
  }
  for (const char* text : {"", " ", "0", "9", "02", "2.0", "-2", "on", "auto 2", "two", "10"}) {
    INFO('"' << text << '"');
    CHECK_FALSE(parse_threads(text).has_value());
  }
  CHECK((parse_threads_read("start") == false && parse_threads_read(" Live ") == true));
  for (const char* text : {"", "on", "off", "auto", "true", "1", "live start"}) {
    INFO('"' << text << '"');
    CHECK_FALSE(parse_threads_read(text).has_value());
  }
  CHECK(parse_test_pool("offline:2") == TestPool{Test::offline, 2});
  CHECK(parse_test_pool("REALTIME:8 ") == TestPool{Test::realtime, 8});
  CHECK(parse_test_pool("realtime-normal:1") == TestPool{Test::realtime_normal, 1});
  CHECK(parse_test_pool("off") == TestPool{});
  for (const char* text : {"", "offline", "offline:", "offline:0", "offline:9", "offline:22", "offline: 2",
                           "realtime_normal:2", ":2", "auto", "none", "offline:2:3"}) {
    INFO('"' << text << '"');
    CHECK_FALSE(parse_test_pool(text).has_value());
  }
}

// Claim: the environment wins over the file; a source that says nothing, or nothing that can be understood,
// is passed over, and the latter named, with what could have stood there; with no source at all the
// preference is automatic, read at a prepare only, and no test mode is on.
TEST_CASE("thread settings: which source wins", "[worker_pool][settings]") {
  const ThreadSettings none = resolve({}, {}, "BDSM_PIANO");
  CHECK(none.threads == ThreadPreference{});
  CHECK(none.threads.mode == Mode::automatic);
  CHECK(none.test == TestPool{});
  CHECK_FALSE(none.live);
  CHECK((none.report_dir.empty() && none.complaint.empty()));
  const ThreadSettings both =
      resolve({"3", "", "", "/env"}, {"off", "live", "offline:2", "/file"}, "BDSM_PIANO");
  CHECK(both.threads == ThreadPreference{Mode::count, 3});
  CHECK(both.live);
  CHECK(both.test == TestPool{Test::offline, 2});
  CHECK(both.report_dir == "/env");
  CHECK(both.complaint.empty());
  CHECK_FALSE(resolve({"", "start", "", ""}, {"", "live", "", ""}, "").live);
  CHECK(resolve({"", "", "offline:2", ""}, {"", "", "realtime:3", ""}, "").test ==
        TestPool{Test::offline, 2});
  CHECK(resolve({"", "", "off", ""}, {"", "", "realtime:3", ""}, "").test ==
        TestPool{});  // it says something
  const ThreadSettings odd =
      resolve({"many", "yes", "offline", ""}, {"2", "live", "realtime:9", "/file"}, "BDSM_PIANO");
  CHECK(odd.threads == ThreadPreference{Mode::count, 2});  // the environment's was no setting
  CHECK(odd.live);                                         // nor was this
  CHECK(odd.test == TestPool{});                           // neither was
  CHECK(odd.report_dir == "/file");
  CHECK(odd.complaint ==
        "BDSM_PIANO_THREADS \"many\" is passed over: it is none of auto, off, 2 to 8; "
        "BDSM_PIANO_THREADS_READ \"yes\" is passed over: it is none of start, live; "
        "BDSM_PIANO_TEST_POOL \"offline\" is passed over: it is none of offline:N, realtime:N, "
        "realtime-normal:N (N from 1 to 8), off; "
        "the settings' test_pool \"realtime:9\" is passed over: it is none of offline:N, realtime:N, "
        "realtime-normal:N (N from 1 to 8), off");
  CHECK(resolve({}, {"on", "always", "", ""}, "BDSM_PIANO").complaint ==
        "the settings' threads \"on\" is passed over: it is none of auto, off, 2 to 8; "
        "the settings' threads_read \"always\" is passed over: it is none of start, live");
}

// Claim: the plan of thread_settings.hpp's overview, on five machines: "auto" is one cluster's cores with one
// performance core left over, a count the same without the cluster, both 1 (no pool) where nothing is left
// over; the offline pool for a render to a file, with ordinary workers; the test mode's own count and pool,
// whatever the machine; and it says how many were asked for, and whether they are more than one cluster has.
TEST_CASE("thread settings: the plan on each machine", "[worker_pool][settings]") {
  const auto machine = [](int performance, int cluster, int cpus) {
    Topology t;
    t.levels = 2;
    t.performance_cores = performance;
    t.cluster_cores = cluster;
    t.usable_cpus = cpus;
    return t;
  };
  struct Row {
    const char* what;
    Topology m;
    int automatic, two, eight;  // the participants under auto, 2 and 8
  };
  const Row rows[] = {{"an M2 Pro", machine(8, 4, 12), 4, 2, 7},
                      {"an M1", machine(4, 4, 8), 3, 2, 3},
                      {"two performance cores", machine(2, 2, 6), 1, 1, 1},
                      {"one core", machine(1, 1, 1), 1, 1, 1},
                      {"a chip with 24", machine(24, 6, 32), 6, 2, 8}};
  for (const Row& row : rows) {
    for (const bool offline : {false, true}) {
      INFO(row.what << (offline ? ", rendering to a file" : ", live"));
      const auto plan = [&](ThreadPreference p) {
        ThreadSettings s;
        s.threads = p;
        return plan_for(s, row.m, offline);
      };
      const auto check = [&](const PoolPlan& p, int want, int asked) {
        CHECK(p.participants == want);
        CHECK(p.asked == asked);
        CHECK(p.clusters == (want > row.m.cluster_cores));
        const bool exactly = asked > 0 && want > 1;
        if (want == 1) {
          CHECK((p.pool == PoolKind::none && !p.exactly && p.rules));
          return;
        }
        CHECK(p.pool == (offline ? PoolKind::offline : PoolKind::realtime));
        CHECK(p.workers == (offline ? ThreadClass::interactive : ThreadClass::realtime));
        CHECK(p.exactly == exactly);
        CHECK(p.rules);
      };
      CHECK(plan({Mode::off, 0}) == PoolPlan{});
      check(plan({Mode::automatic, 0}), row.automatic, 0);
      check(plan({Mode::count, 2}), row.two, 2);
      check(plan({Mode::count, 8}), row.eight, 8);
      for (const Test mode : {Test::offline, Test::realtime, Test::realtime_normal}) {
        for (const int n : {1, 3, 8}) {
          ThreadSettings s;
          s.threads = {Mode::off, 0};
          s.test = {mode, n};
          const PoolPlan p = plan_for(s, row.m, offline);
          CHECK(p.pool == (mode == Test::offline ? PoolKind::offline : PoolKind::realtime));
          CHECK(p.workers == (mode == Test::realtime ? ThreadClass::realtime : ThreadClass::interactive));
          CHECK((p.participants == n && p.asked == n));
          CHECK((p.exactly && !p.rules && !p.clusters));
        }
      }
    }
  }
  // The second group: what the instrument has work for, as far as the first one and the host leave cores; in
  // a test mode as many workers as the first group's at most; none under "off", and none unless it asks.
  struct Ahead {
    Topology m;
    ThreadPreference threads;
    int asks, gets;
  };
  const Ahead second[] = {
      {machine(8, 4, 12), {Mode::automatic, 0}, 3, 3},  {machine(8, 4, 12), {Mode::automatic, 0}, 4, 3},
      {machine(8, 4, 12), {Mode::automatic, 0}, 1, 1},  {machine(8, 4, 12), {Mode::automatic, 0}, 0, 0},
      {machine(8, 4, 12), {Mode::automatic, 0}, -2, 0}, {machine(8, 4, 12), {Mode::count, 2}, 3, 3},
      {machine(8, 4, 12), {Mode::count, 6}, 3, 1},      {machine(8, 4, 12), {Mode::count, 8}, 3, 0},
      {machine(8, 4, 12), {Mode::off, 0}, 3, 0},        {machine(4, 4, 8), {Mode::automatic, 0}, 3, 0},
      {machine(10, 5, 14), {Mode::automatic, 0}, 4, 4}, {machine(24, 6, 32), {Mode::automatic, 0}, 99, 7}};
  for (const Ahead& a : second) {
    for (const bool offline : {false, true}) {
      INFO(a.m.performance_cores << " cores, a count of " << a.threads.count << ", " << a.asks
                                 << " asked for");
      ThreadSettings s;
      s.threads = a.threads;
      CHECK(plan_for(s, a.m, offline, a.asks).ahead == a.gets);
      CHECK(plan_for(s, a.m, offline).ahead == 0);
    }
  }
  for (const int n : {1, 2, 4}) {
    ThreadSettings s;
    s.test = {Test::realtime, n};
    CHECK(plan_for(s, machine(2, 2, 2), false, 3).ahead == std::min(n - 1, 3));
  }
  // An instrument that says with how many it goes best: "auto" follows it as far as there are cores, a count
  // gets no more than these, and what is left over goes to the second group; fewer, "off" and the test mode
  // are the user's word.
  struct Best {
    Topology m;
    ThreadPreference threads;
    int best, gets, ahead;
  };
  const Best more[] = {{machine(8, 4, 12), {Mode::automatic, 0}, 6, 6, 1},
                       {machine(8, 4, 12), {Mode::automatic, 0}, 5, 5, 2},
                       {machine(8, 4, 12), {Mode::automatic, 0}, 3, 3, 3},
                       {machine(8, 4, 12), {Mode::automatic, 0}, 99, 7, 0},
                       {machine(8, 4, 12), {Mode::automatic, 0}, -1, 4, 3},
                       {machine(8, 4, 12), {Mode::count, 2}, 6, 2, 3},
                       {machine(8, 4, 12), {Mode::count, 8}, 6, 6, 1},
                       {machine(8, 4, 12), {Mode::count, 8}, 0, 7, 0},
                       {machine(8, 4, 12), {Mode::off, 0}, 6, 1, 0},
                       {machine(4, 4, 8), {Mode::automatic, 0}, 6, 3, 0},
                       {machine(6, 6, 8), {Mode::automatic, 0}, 6, 5, 0},
                       {machine(10, 5, 14), {Mode::automatic, 0}, 6, 6, 3},
                       {machine(24, 6, 32), {Mode::automatic, 0}, 99, 8, 3}};
  for (const Best& b : more) {
    for (const bool offline : {false, true}) {
      INFO(b.m.performance_cores << " cores, a count of " << b.threads.count << ", best with " << b.best);
      ThreadSettings s;
      s.threads = b.threads;
      const PoolPlan p = plan_for(s, b.m, offline, 3, b.best);
      CHECK((p.participants == b.gets && p.ahead == b.ahead));
      CHECK(p.clusters == (b.gets > b.m.cluster_cores));
      s.test = {Test::offline, 3};
      CHECK(plan_for(s, b.m, offline, 0, b.best).participants == 3);
    }
  }
  // Never more than the pools are built for, nor fewer than one, whatever the machine or the caller says.
  for (const bool offline : {false, true}) {
    CHECK(plan_for(ThreadSettings{}, bdsm::pools::topology_from_cpus(64), offline).participants ==
          kMostThreads);
    for (const int n : {0, 99}) {
      ThreadSettings s;
      s.test = {Test::offline, n};
      const int p = plan_for(s, bdsm::pools::topology_from_cpus(64), offline).participants;
      CHECK((p >= 1 && p <= kMostThreads));
    }
  }
}

// ===========================================================================================================
// The caller's class, and the pages
// ===========================================================================================================

// Claim: two classes are the same only if they agree in the kind, the time constraint, the policy and the
// priority.
namespace {
constexpr CallerClass class_of(ThreadClass cls, std::uint32_t period, int policy, int priority) {
  return {cls, {period, 2, 3}, policy, priority};
}
constexpr CallerClass kOne = class_of(ThreadClass::realtime, 3, 1, 2);
static_assert(bdsm::pools::same_class(kOne, kOne));
static_assert(!bdsm::pools::same_class(kOne, class_of(ThreadClass::interactive, 3, 1, 2)));
static_assert(!bdsm::pools::same_class(kOne, class_of(ThreadClass::realtime, 4, 1, 2)));
static_assert(!bdsm::pools::same_class(kOne, class_of(ThreadClass::realtime, 3, 2, 2)));
static_assert(!bdsm::pools::same_class(kOne, class_of(ThreadClass::realtime, 3, 1, 1)));
}  // namespace

// Claim: read() gives no class before a thread has published; an ordinary thread's as interactive; a
// real-time one's with its own values (macOS: its time constraint; Linux: its policy and priority, also under
// the reset-on-fork flag that rtkit sets). A second thread that publishes takes the first one's place. On
// Linux the name published is gettid()'s. Method: threads that live around the reads.
TEST_CASE("caller class: read from outside while the thread lives", "[worker_pool][fifo][tsan]") {
  bdsm::pools::CallerSlot slot;
  CHECK(slot.empty());
  CHECK_FALSE(slot.read().has_value());
  AudioThread ordinary(ThreadClass::interactive);
  ordinary.run([&] { slot.publish(); });
  CHECK_FALSE(slot.empty());
  const std::optional<CallerClass> c = slot.read();
  REQUIRE(c.has_value());
  CHECK(c->cls == ThreadClass::interactive);
  if (realtime_granted()) {
    AudioThread live(ThreadClass::realtime, 256.0 / kFs);
    live.run([&] { slot.publish(); });
    REQUIRE(live.realtime());
    std::optional<CallerClass> r = slot.read();
    REQUIRE(r.has_value());
    CHECK(r->cls == ThreadClass::realtime);
#if defined(__APPLE__)
    CHECK(r->constraint.period == bdsm::pools::mach_ticks(256.0 / kFs, bdsm::pools::mach_timebase()));
#elif defined(__linux__)
    CHECK((r->policy == SCHED_FIFO && r->priority == 2));
#endif
    CHECK_FALSE(bdsm::pools::same_class(*c, *r));
    CHECK(bdsm::pools::same_class(*r, *slot.read()));
#if defined(__linux__)
    int set = -1;
    live.run([&set] {
      sched_param param{};
      param.sched_priority = 3;
      set = sched_setscheduler(0, SCHED_RR | SCHED_RESET_ON_FORK, &param);
    });
    REQUIRE(set == 0);
    r = slot.read();
    REQUIRE(r.has_value());
    CHECK((r->cls == ThreadClass::realtime && r->policy == SCHED_RR && r->priority == 3));
#endif
    ordinary.run([&] { slot.publish(); });
    CHECK(slot.read()->cls == ThreadClass::interactive);
  }
  slot.forget();
  CHECK(slot.empty());
  CHECK_FALSE(slot.read().has_value());
#if defined(__linux__)
  CHECK(bdsm::pools::own_thread_id() == static_cast<pid_t>(syscall(SYS_gettid)));
  std::thread([&] { CHECK(bdsm::pools::own_thread_id() == static_cast<pid_t>(syscall(SYS_gettid))); }).join();
#endif
}

namespace {

/// How a caller goes: its thread is joined at once; or joined and followed by another, which macOS gives the
/// pthread_t of the last one that ended; or not joined yet.
enum class Gone { joined, replaced, unjoined };
constexpr std::array<Gone, 3> kGone{Gone::joined, Gone::replaced, Gone::unjoined};
/// Its words.
const char* words(Gone how) {
  return how == Gone::joined ? "joined" : how == Gone::replaced ? "joined, and another since" : "not joined";
}

/// `caller` goes so. What it returns must live while a test asks about the caller.
std::unique_ptr<AudioThread> end_caller(std::unique_ptr<AudioThread>& caller, Gone how) {
  caller->end();
  if (how == Gone::unjoined) return nullptr;
  caller.reset();
  if (how == Gone::joined) return nullptr;
  auto next = std::make_unique<AudioThread>(ThreadClass::interactive);
  next->run([] {});  // it is there
  return next;
}

}  // namespace

// Claim: a thread that has ended has no class, whether it was joined or not, and also when another thread has
// its name by then. Method: a caller that goes in each of the three ways.
TEST_CASE("caller class: none for a thread that has ended, whoever has its name now", "[worker_pool][tsan]") {
  for (const Gone how : kGone) {
    INFO(words(how));
    bdsm::pools::CallerSlot slot;
    auto caller = std::make_unique<AudioThread>(ThreadClass::interactive);
    caller->run([&] { slot.publish(); });
    REQUIRE(slot.read().has_value());
    const std::unique_ptr<AudioThread> next = end_caller(caller, how);
    CHECK(wait_until([&] { return !slot.read().has_value(); }, kBoundS));  // an unjoined one takes a moment
    CHECK_FALSE(slot.empty());
  }
}

#if defined(__APPLE__)

// Claim: read() leaves the count of the port's references as it was, so the calls of a session do not add up.
// Method: 100 reads between two counts.
TEST_CASE("caller class: a read keeps no reference to the thread's port", "[worker_pool]") {
  bdsm::pools::CallerSlot slot;
  slot.publish();
  const auto references = [] {
    mach_port_urefs_t n = 0;
    REQUIRE(mach_port_get_refs(mach_task_self(), pthread_mach_thread_np(pthread_self()), MACH_PORT_RIGHT_SEND,
                               &n) == KERN_SUCCESS);
    return n;
  };
  const mach_port_urefs_t before = references();
  for (int i = 0; i < 100; ++i) REQUIRE(slot.read().has_value());
  CHECK(references() == before);
}

// Claim: read() asks nothing of the port that has an ended thread's old name by now: a call on a port that is
// no thread's ends the process, and with it the host. Method: a caller that ended and that nobody has joined;
// once its name is free, ports made and dropped, 64 at a time, until one is given that name, as happens by
// itself in a program that uses ports; and a read, which ends this program if it is wrong.
TEST_CASE("caller class: an ended thread's port in other hands", "[worker_pool]") {
  bdsm::pools::CallerSlot slot;
  AudioThread caller(ThreadClass::interactive);
  mach_port_t old = MACH_PORT_NULL;
  caller.run([&] {
    slot.publish();
    old = pthread_mach_thread_np(pthread_self());
  });
  caller.end();
  const mach_port_t self = mach_task_self();
  // The system hands out the name freed last first: one freed while the 64 ports below exist would lie under
  // theirs, round after round, and never come up.
  mach_port_type_t rights = 0;
  REQUIRE(wait_until([&] { return mach_port_type(self, old, &rights) != KERN_SUCCESS; }, kPatienceS));
  std::vector<mach_port_t> ports;
  const auto drop = [&] {
    for (const mach_port_t p : ports) (void)mach_port_mod_refs(self, p, MACH_PORT_RIGHT_RECEIVE, -1);
    ports.clear();
  };
  bool taken = false;
  for (const TimeBound on(kPatienceS); !taken && on.left();) {
    drop();
    for (int i = 0; i < 64; ++i) {
      mach_port_t p = MACH_PORT_NULL;
      if (mach_port_allocate(self, MACH_PORT_RIGHT_RECEIVE, &p) != KERN_SUCCESS) break;
      ports.push_back(p);
      taken = taken || p == old;
    }
  }
  REQUIRE(taken);
  // A right to send to it, as any service's client has: without one a call fails before it is sent.
  REQUIRE(mach_port_insert_right(self, old, old, MACH_MSG_TYPE_MAKE_SEND) == KERN_SUCCESS);
  CHECK_FALSE(slot.read().has_value());
  (void)mach_port_deallocate(self, old);
  drop();
}

#endif

namespace {

/// A function of this binary's own, for its address.
int in_this_binary() { return 7; }

/// The page faults of this process so far.
long faults_so_far() {
  rusage u{};
  getrusage(RUSAGE_SELF, &u);
  return u.ru_minflt + u.ru_majflt;
}

/// The system's page size [bytes].
std::size_t page_bytes() { return static_cast<std::size_t>(sysconf(_SC_PAGESIZE)); }

}  // namespace

// Claim: touch_range counts every page that a range reaches into, wherever in a page the range begins, and it
// does read them: each page of a fresh mapping faults. Method: ranges on four pages of 4,096 bytes; a mapping
// of 64 pages that nothing has touched, its faults counted.
TEST_CASE("page touch: every page a range reaches into, wherever it begins", "[worker_pool]") {
  constexpr std::size_t kPage = 4096;
  alignas(kPage) static const std::array<std::uint8_t, 4 * kPage> memory{};
  const auto pages = [](std::size_t from, std::size_t size) {
    bdsm::pools::TouchedPages t;
    bdsm::pools::touch_range(memory.data() + from, size, kPage, t);
    CHECK(t.bytes == size);
    return t.pages;
  };
  CHECK(pages(0, 0) == 0);
  CHECK(pages(0, 1) == 1);
  CHECK(pages(0, kPage) == 1);
  CHECK(pages(0, kPage + 1) == 2);
  CHECK(pages(100, kPage - 100) == 1);
  CHECK(pages(100, kPage - 99) == 2);  // one byte into the next page
  CHECK(pages(100, kPage) == 2);
  CHECK(pages(kPage - 1, 2 * kPage) == 3);

  const std::size_t size = 64 * page_bytes();
  void* const fresh = mmap(nullptr, size, PROT_READ, MAP_PRIVATE | MAP_ANON, -1, 0);
  REQUIRE(fresh != MAP_FAILED);
  bdsm::pools::TouchedPages t;
  const long before = faults_so_far();
  bdsm::pools::touch_range(static_cast<const std::uint8_t*>(fresh), size, page_bytes(), t);
  CHECK(faults_so_far() - before >= 64);
  CHECK(t.pages == 64);
  munmap(fresh, size);
}

// Claim: touch_image_pages finds the binary that holds an address, this one by a function of its own and the
// C library by one of that; it reads all of the binary's constant segments (macOS: __TEXT and __DATA_CONST,
// and nothing else), page by page; and it reads nothing for an address no binary holds. Method: the sizes
// against the loader's own.
TEST_CASE("page touch: the binary's code and constants, page by page", "[worker_pool]") {
  const bdsm::pools::TouchedPages t =
      bdsm::pools::touch_image_pages(reinterpret_cast<const void*>(&in_this_binary));
  CHECK(in_this_binary() == 7);
  CHECK(t.bytes > 100000);
  CHECK(t.pages >= t.bytes / page_bytes());
  CHECK(t.pages <= t.bytes / page_bytes() + 8);  // the segments' last pages
#if defined(__APPLE__)
  unsigned long text = 0;
  unsigned long constants = 0;
  REQUIRE(getsegmentdata(&_mh_execute_header, "__TEXT", &text) != nullptr);
  REQUIRE(getsegmentdata(&_mh_execute_header, "__DATA_CONST", &constants) != nullptr);
  CHECK(t.bytes == text + constants);
#endif
  const bdsm::pools::TouchedPages c_library = bdsm::pools::touch_image_pages(dlsym(RTLD_DEFAULT, "getpid"));
  CHECK((c_library.pages > 0 && c_library.bytes != t.bytes));
  int on_the_stack = 0;
  CHECK(bdsm::pools::touch_image_pages(&on_the_stack).pages == 0);
  CHECK(bdsm::pools::touch_image_pages(nullptr).pages == 0);
}

// ===========================================================================================================
// An instance: a pool, and an engine on it
// ===========================================================================================================

namespace {

#if defined(__APPLE__)
using Groups = bdsm::pools::Membership<>;  // real workgroups
#else
using Groups = bdsm::plugin::NoGroups;
#endif

/// An instance without a host: what engine_processor.cpp makes of a WorkerPool and an engine. It keeps the
/// events it was given and the samples it rendered, for same_as_serial().
template <class EngineT = StubPiano, class GroupsT = Groups, class HoldsT = bdsm::pools::NoHolds>
class Instance {
 public:
  CommonPause never;  ///< a common pause that is never due, since it has no counter: before the pool
  bdsm::plugin::WorkerPool<GroupsT, HoldsT> pool;  ///< before the engine, and gone after it
  std::unique_ptr<EngineT> engine = std::make_unique<EngineT>();
  ThreadSettings settings;         ///< what a prepare reads
  int reads = 0;                   ///< how often it did
  bool offline = false;            ///< isNonRealtime()
  PoolKind kind = PoolKind::none;  ///< the pool of the last prepare
  bool two = false;                ///< and it came with a second one
  bool in_full = false;            ///< that prepare took all its steps, by its own word
  int while_bound = 0;             ///< the count next() gave while it had the engine in its hands
  int allowed_ahead = 0;           ///< the second group's count that next() gave last
  double drag_s = 0.0;             ///< each block takes so much longer, on the caller

  /// Without the late watch and the common pause in a sanitizer's build (the file's comment).
  Instance() {
    if (kSlow == 1.0) return;
    pool.set_late_rules(no_late_rules());
    pool.set_common_pause(never);
  }

  /// The host prepares it.
  void prepare(int max_block = 512, double fs = kFs) {
    played_.clear();
    fs_ = fs;
    const auto here = reinterpret_cast<const void*>(&in_this_binary);
    in_full = pool.prepare(
        PrepareInfo{fs, max_block, offline, here, "BDSM test", engine->threads_ahead(),
                    engine->threads_needed(), engine->threads_best()},
        [this] {
          ++reads;
          return settings;
        },
        [&](auto* p, auto* ahead) {
          using Pool = std::remove_pointer_t<decltype(p)>;
          constexpr bool kLive =
              std::is_same_v<Pool, typename bdsm::plugin::WorkerPool<GroupsT, HoldsT>::Realtime>;
          kind = p == nullptr ? PoolKind::none : kLive ? PoolKind::realtime : PoolKind::offline;
          while_bound = pool.next().count;
          two = ahead != nullptr;
          if (engine->prepare(fs, max_block, p, ahead) != Status::ok) return false;
          if (p == nullptr) return true;
          if constexpr (requires { engine->template bind_ahead<typename Pool::Wait>(*p); }) {
            if (ahead != nullptr && engine->template bind_ahead<typename Pool::Wait>(*ahead) != Status::ok)
              return false;
          }
          return engine->template bind_executor<typename Pool::Wait>(*p) == Status::ok;
        });
  }

  /// The host's block of n samples with a few notes in it, in `parts` calls of the engine, as a flood of
  /// events makes them. The participants of the last one; 0 if the engine opened no block.
  int block(int n = 128, int parts = 1) {
    played_.push_back(Played{{},
                             std::vector<float>(static_cast<std::size_t>(n)),
                             std::vector<float>(static_cast<std::size_t>(n))});
    Played& now = played_.back();
    int participants = 0;
    pool.begin_block(n, offline);
    bdsmtest::rt_pool::busy_counter(drag_s, bdsm::pools::counter_info().hz);
    for (int part = 0, at = 0; part < parts; ++part) {
      const int len = part + 1 < parts ? n / parts : n - at;
      now.parts.push_back({len, static_cast<std::uint32_t>(rng_())});
      push(*engine, now.parts.back());
      const auto choice = pool.next();
      engine->set_participants(choice.count, choice.rule);
      engine->set_participants_ahead(choice.ahead);
      allowed_ahead = choice.ahead;
      const std::uint64_t before = engine->opened_blocks();
      engine->process(now.l.data() + at, now.r.data() + at, len);
      pool.done(engine->opened_blocks(), engine->opened_blocks_ahead());
      participants = engine->opened_blocks() == before ? 0
                     : kind == PoolKind::offline       ? pool.offline().last_block().participants
                                                       : pool.realtime().last_block().participants;
      at += len;
    }
    pool.end_block();
    return participants;
  }
  /// `count` of them; the last one's participants.
  int blocks(int count, int n = 128) {
    int p = 0;
    for (int b = 0; b < count; ++b) p = block(n);
    return p;
  }

  /// What it rendered since the prepare is what a serial engine renders of the same events in the same
  /// blocks.
  [[nodiscard]] bool same_as_serial() const {
    auto serial = std::make_unique<EngineT>();
    if (serial->prepare(fs_, 512) != Status::ok) return false;
    for (const Played& p : played_) {
      std::vector<float> l(p.l.size());
      std::vector<float> r(p.r.size());
      int at = 0;
      for (const Part& part : p.parts) {
        push(*serial, part);
        serial->process(l.data() + at, r.data() + at, part.n);
        at += part.n;
      }
      if (l != p.l || r != p.r) return false;
    }
    return true;
  }

 private:
  /// One call of the engine: its length, and the seed of its events.
  struct Part {
    int n;
    std::uint32_t seed;
  };
  /// One of the host's blocks.
  struct Played {
    std::vector<Part> parts;
    std::vector<float> l, r;
  };

  /// The part's notes.
  static void push(EngineT& e, const Part& part) {
    if (part.n <= 0) return;
    std::mt19937 rng(part.seed);
    for (int i = 0; i < 4; ++i) {
      const std::array<std::uint8_t, 3> m{static_cast<std::uint8_t>(rng() % 3 == 0 ? 0x80 : 0x90),
                                          static_cast<std::uint8_t>(21 + rng() % 88), 90};
      (void)e.push_midi(m.data(), 3, static_cast<int>(rng() % static_cast<unsigned>(part.n)));
    }
  }

  double fs_ = kFs;             ///< the last prepare's rate
  std::mt19937 rng_{11};        ///< the parts' seeds
  std::vector<Played> played_;  ///< the blocks since the prepare
};

/// A watchdog that prints the instance's report.
template <class... T>
bdsmtest::Watchdog watch(const char* what, const Instance<T...>& x) {
  return bdsmtest::Watchdog(
      what, [&x](std::FILE* f) { std::fputs(bdsm::plugin::json_line(x.pool.report()).c_str(), f); });
}

/// A preference of a count.
ThreadSettings threads(int n) {
  ThreadSettings s;
  s.threads = {n > 1 ? Mode::count : Mode::off, n > 1 ? n : 0};
  return s;
}
/// A test mode.
ThreadSettings test_mode(Test mode, int n) {
  ThreadSettings s;
  s.test = {mode, n};
  return s;
}

/// The most participants a count gives here (plan_for), 1 if there is no pool.
int most_here(bool offline = false) {
  return plan_for(threads(kMostThreads), bdsm::pools::read_topology(), offline).participants;
}
/// As many as `n`, if this machine gives them.
int up_to(int n) { return std::min(n, most_here()); }

/// The host's thread plays `count` blocks of n samples; the last one's participants. `want` is what the count
/// set gives. A busy machine may keep a worker from running until one of the rules, rightly, lowers the count
/// for a while: then the host plays on until the count is back, or gives up after a time. One that stood
/// still for a tenth of a second may have cost workers their class, and poll() gives it back.
template <class X>
int settled(X& x, AudioThread& host, int count, int want, int n = 128) {
  int participants = 0;
  host.run([&] { participants = x.blocks(count, n); });
  const auto ruled = [&x] {
    const PoolReport r = x.pool.report();
    return r.stalls + r.lowered + r.too_late + r.no_pause + r.gave_up > 0;
  };
  for (const TimeBound on(kPatienceS); participants < want && ruled() && on.left();) {
    if (x.pool.report().out_of_class > 0) (void)x.pool.poll();
    host.run([&] { participants = x.block(n); });
  }
  return participants;
}

/// Keeps worker 1 from coming back from a block, while `hold` is set and until `until`, a time on the
/// counter (0: no time). Declared before the instance whose worker it holds, which it must outlive.
struct Held final : bdsm::pools::PoolObserver {
  std::atomic<bool> hold{false};
  std::atomic<std::uint64_t> until{0};
  void attach(int /*worker*/) noexcept override {}
  void region_open(int /*worker*/, const bdsm::pools::BlockInfo& /*b*/) noexcept BDSM_NONBLOCKING override {}
  void region_close(int worker, const bdsm::pools::BlockInfo& /*b*/) noexcept BDSM_NONBLOCKING override {
    if (worker != 1) return;
    while (hold.load() && (until.load() == 0 || bdsm::pools::counter_now() < until.load())) {
      bdsm::rt::cpu_relax();
    }
  }
  void note_park(int /*worker*/, std::uint64_t /*block*/) noexcept BDSM_NONBLOCKING override {}
  void note_wake(std::uint64_t /*block*/) noexcept BDSM_NONBLOCKING override {}
};
/// Lets the worker go when a case ends, however it ends. Declared after the instance, whose end waits for it.
struct LetGo {
  Held& held;
  ~LetGo() { held.hold = false; }
};

}  // namespace

// ===========================================================================================================
// A live host
// ===========================================================================================================

// Claim: for a live host the workers are real time and wait for the caller's class: until a poll() has seen a
// caller, every block runs on the caller alone; then they have the caller's own values (macOS: its time
// constraint, clamped; Linux: its priority) and every block gets the count set, light ones too; a caller that
// declares other values gives those to them at the next poll. The samples are the serial engine's throughout.
// Method: a real-time thread as the host's. (On Linux CI runs this case where the class is granted, and
// BDSM_P6_EXPECT_FIFO makes a refusal there a failure.)
TEST_CASE("worker pool: a live host's class goes to the workers, and then they work",
          "[worker_pool][realtime][fifo][tsan]") {
  if (std::getenv("BDSM_P6_EXPECT_FIFO") != nullptr) REQUIRE(realtime_granted());
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  const int p = up_to(3);
  if (p < 2) SKIP("too few performance cores for a pool");
  Instance<> x;
  x.settings = threads(p);
  AudioThread host(ThreadClass::realtime, 128.0 / kFs);
  bdsmtest::Watchdog wd = watch("a live host", x);
  x.prepare();
  REQUIRE(x.kind == PoolKind::realtime);
  PoolReport r = x.pool.report();
  CHECK(r.pages == bdsm::pools::touch_image_pages(reinterpret_cast<const void*>(&in_this_binary)).pages);
  CHECK(r.workers == p - 1);
  CHECK((r.pending && r.ready == 0 && !r.caller_seen));
  CHECK_FALSE(x.pool.poll());  // nobody has called yet
  int participants = 0;
  host.run([&] { participants = x.blocks(3); });
  CHECK(participants == 1);
  CHECK(x.pool.report().wakes == 0);
  CHECK(x.pool.poll());
  const auto given = [&](double period_s) {
    for (int w = 1; w < p; ++w) {
      const CallerClass c = bdsm::pools::read_thread_class(x.pool.realtime().handle(w));
      if (c.cls != ThreadClass::realtime) return false;
#if defined(__APPLE__)
      const CallerClass caller = bdsmtest::block_pool::realtime_caller(period_s, 2);
      if (!(c.constraint == bdsm::pools::clamp_time_constraint(caller.constraint))) return false;
#else
      (void)period_s;
      if (c.priority != 2) return false;
#endif
    }
    return true;
  };
  CHECK(given(128.0 / kFs));
  r = x.pool.report();
  CHECK((r.caller_seen && r.caller_realtime && !r.pending && !r.mismatch));
  CHECK(r.ready == p - 1);
  CHECK(settled(x, host, 20, p) == p);
  r = x.pool.report();
  if (r.stalls + r.lowered == 0) CHECK((r.full == 20 && r.blocks == 23));
#if defined(__APPLE__)
  host.redeclare(512.0 / kFs);
  CHECK(given(128.0 / kFs));  // not before a poll
  CHECK(x.pool.poll());
  CHECK(given(512.0 / kFs));
#endif
  host.run([&] { x.blocks(5); });
  CHECK(x.same_as_serial());
}

// Claim: an instrument with work ahead gets a second group of workers beside the first, and what holds for
// the first holds for it: pending until poll() has seen the caller, then of its class; none for a caller
// whose pool this is not, none under "off" read while it plays, none after a release; one that asks for none
// has none. Its samples are the serial ones throughout, and the report counts its blocks. Method: the
// instrument of two_groups.hpp in the hands of a real-time thread, then of an ordinary one.
TEST_CASE("worker pool: a second group for the work ahead", "[worker_pool][realtime][ahead][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (plan_for(threads(2), bdsm::pools::read_topology(), false, 1).ahead < 1)
    SKIP("too few performance cores for a second group");
  Instance<bdsmtest::two_groups::TwoGroups> x;
  x.settings = threads(2);
  x.engine->wants_ahead = 1;
  AudioThread host(ThreadClass::realtime, 128.0 / kFs);
  bdsmtest::Watchdog wd = watch("a second group", x);
  x.prepare();
  REQUIRE((x.kind == PoolKind::realtime && x.two));
  PoolReport r = x.pool.report();
  CHECK((r.plan.ahead == 1 && r.ahead_workers == 1 && r.ahead_ready == 0));
  host.run([&] { x.blocks(3); });  // nobody knows the caller yet
  CHECK(x.allowed_ahead == 1);
  CHECK(x.pool.report().ahead_wakes == 0);
  CHECK(x.pool.poll());
  r = x.pool.report();
  CHECK((r.ahead_ready == 1 && r.ahead_realtime == 1));
  host.run([&] { x.blocks(20); });
  CHECK(x.allowed_ahead == 2);
  r = x.pool.report();
  CHECK((r.ahead_blocks == 23 && r.ahead_joined + r.ahead_absent == 20));
  CHECK(bdsm::plugin::json_line(r).find("\"ahead\": 1, \"ahead_workers\": 1") != std::string::npos);
  // "off", while it plays: nobody in either group; and back.
  x.pool.prefer({Mode::off, 0});
  host.run([&] { CHECK(x.blocks(2) == 1); });
  CHECK(x.allowed_ahead == 1);
  x.pool.prefer({Mode::count, 2});
  host.run([&] { x.blocks(2); });
  CHECK(x.allowed_ahead == 2);
  // An ordinary thread calls: the group is not for it.
  x.blocks(3);
  CHECK(x.pool.poll());
  x.blocks(3);
  CHECK((x.pool.report().mismatch && x.allowed_ahead == 1));
  CHECK(x.same_as_serial());
  // The instrument has no such work any more; and a release leaves nobody.
  x.engine->wants_ahead = 0;
  host.run([&] { x.blocks(1); });
  x.pool.poll();
  x.prepare();
  CHECK_FALSE(x.two);
  CHECK((x.pool.realtime_ahead().workers() == 0 && x.pool.report().plan.ahead == 0));
  host.run([&] { x.blocks(2); });
  CHECK((x.allowed_ahead == 1 && x.same_as_serial()));
  x.engine->wants_ahead = 1;
  x.prepare();
  REQUIRE(x.pool.realtime_ahead().workers() == 1);
  x.pool.release();
  CHECK(x.pool.realtime_ahead().workers() == 0);
}

// Claim: a render to a file gets a second group from the offline pool, there from the first block; a test
// mode its own count of it; the samples are the serial ones. Method: as above, on an ordinary thread.
TEST_CASE("worker pool: a second group for a render and in the test modes", "[worker_pool][ahead][tsan]") {
  for (const auto& [settings, offline] :
       {std::pair{threads(2), true}, std::pair{test_mode(Test::offline, 3), false},
        std::pair{test_mode(Test::realtime_normal, 3), false}}) {
    const int gets = plan_for(settings, bdsm::pools::read_topology(), offline, 2).ahead;
    if (gets == 0) continue;  // too few cores for this one
    Instance<bdsmtest::two_groups::TwoGroups> x;
    x.settings = settings;
    x.offline = offline;
    INFO("mode " << bdsm::plugin::name_of(settings.test.mode));
    bdsmtest::Watchdog wd = watch("a second group for a render", x);
    x.prepare();
    const bool on_offline = x.kind == PoolKind::offline;
    CHECK((x.two && on_offline == (settings.test.mode != Test::realtime_normal)));
    CHECK((on_offline ? x.pool.offline_ahead().workers() : x.pool.realtime_ahead().workers()) == gets);
    x.blocks(30);
    CHECK(x.allowed_ahead == gets + 1);
    const PoolReport r = x.pool.report();
    CHECK((r.ahead_blocks == 30 && r.ahead_workers == gets && r.ahead_ready == gets));
    CHECK(x.same_as_serial());
  }
}

// Claim: under "auto" the stub's light blocks take one participant and wake nobody, with the workers ready
// all the while (threads on demand). Method: 200 blocks at 48 kHz on the matched pool.
TEST_CASE("worker pool: under auto a light block wakes nobody", "[worker_pool][realtime][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  Instance<> x;
  x.prepare();
  if (x.kind == PoolKind::none) SKIP("too few performance cores for a pool");
  AudioThread host(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("auto", x);
  host.run([&] { x.block(); });
  REQUIRE(x.pool.poll());
  int participants = 0;
  host.run([&] { participants = x.blocks(200); });
  CHECK(participants == 1);
  const PoolReport r = x.pool.report();
  CHECK(r.ready == r.plan.participants - 1);
  CHECK(r.blocks == 201);
  CHECK(r.wakes == 0);
  CHECK(x.same_as_serial());
}

// Claim: a choice that prefer() takes while an instance plays holds from the next block on, on either pool:
// fewer participants, one for "off", a count in light blocks too, "auto" as a ceiling once more; and never
// more than the last prepare made workers for. No worker is made, stopped or replaced for it; the report says
// what is allowed now and what a prepare would give; and the next prepare goes by the settings it reads.
// Method: the stub, whose light blocks take one participant under a ceiling and every one of a count; the
// choices one after the other, between two blocks.
TEST_CASE("worker pool: a choice read while it plays holds from the next block on",
          "[worker_pool][live][realtime][tsan]") {
  const int p = up_to(3);
  if (p < 2) SKIP("too few performance cores for a pool");
  for (const bool offline : {true, false}) {
    if (!offline && !realtime_granted()) continue;
    INFO((offline ? "a render to a file" : "a live host"));
    Instance<> x;
    x.offline = offline;
    x.settings = threads(p);
    AudioThread host(offline ? ThreadClass::interactive : ThreadClass::realtime);
    bdsmtest::Watchdog wd = watch("a choice read live", x);
    x.prepare();
    host.run([&] { x.block(); });
    REQUIRE(x.pool.poll());
    CHECK(settled(x, host, 5, p) == p);
    const auto workers = [&] {
      std::vector<pthread_t> all;
      const auto of = [&all](auto& pool) {
        for (int w = 1; w <= pool.workers(); ++w) all.push_back(pool.handle(w));
      };
      offline ? of(x.pool.offline()) : of(x.pool.realtime());
      return all;
    };
    const std::vector<pthread_t> before = workers();
    REQUIRE(before.size() == static_cast<std::size_t>(p - 1));
    std::uint64_t changes = 0;
    // `want` participants of a light block, `allowed` and `wanted` in the report.
    const auto after = [&](const ThreadPreference& choice, int want, int allowed, int wanted) {
      INFO("choice " << static_cast<int>(choice.mode) << ", " << choice.count);
      x.pool.prefer(choice);
      CHECK(settled(x, host, 5, want) == want);
      const PoolReport r = x.pool.report();
      CHECK((r.allowed == allowed && r.wanted == wanted && r.changes == ++changes));
      CHECK((r.plan.participants == p && r.workers == p - 1 && r.ready == p - 1));
      CHECK(workers() == before);
    };
    const int most = most_here();
    const int automatic = plan_for(ThreadSettings{}, bdsm::pools::read_topology(), offline).participants;
    after({Mode::off, 0}, 1, 1, 1);
    after({Mode::count, 2}, 2, 2, 2);
    after({Mode::automatic, 0}, 1, std::min(p, automatic), automatic);
    after({Mode::count, kMostThreads}, p, p, most);
    x.pool.prefer({Mode::count, kMostThreads});  // as before: no change
    CHECK(x.pool.report().changes == changes);
    CHECK(x.same_as_serial());
    x.settings = threads(2);
    x.prepare();
    host.run([&] { x.block(); });
    REQUIRE(x.pool.poll());
    CHECK(settled(x, host, 5, 2) == 2);
    const PoolReport r = x.pool.report();
    CHECK((r.allowed == 2 && r.wanted == 2 && r.plan.participants == 2 && r.changes == changes));
    CHECK(x.same_as_serial());
  }
}

// Claim: an instance prepared for one thread has nobody to wake for a larger choice until its next prepare,
// and a test mode keeps its own count whatever is chosen. Method: both, a choice of more in each.
TEST_CASE("worker pool: a choice that needs a prepare, and one in a test mode", "[worker_pool][live][tsan]") {
  Instance<> x;
  bdsmtest::Watchdog wd = watch("a choice that changes nothing", x);
  x.settings = threads(1);
  x.prepare();
  REQUIRE(x.kind == PoolKind::none);
  const ThreadPreference two{Mode::count, 2};
  x.pool.prefer(two);
  CHECK(x.block() == 0);  // no block of a pool's
  PoolReport r = x.pool.report();
  CHECK((r.allowed == 1 && r.wanted == up_to(2) && r.changes == 1 && r.workers == 0));
  x.settings = test_mode(Test::offline, 3);
  x.prepare();
  x.pool.prefer(two);
  CHECK(x.blocks(5) == 3);
  r = x.pool.report();
  CHECK((r.allowed == 3 && r.wanted == 3 && r.changes == 1 && r.full == 5));
  CHECK(x.same_as_serial());
}

// Claim: a caller that is no real-time thread gets one participant from the real-time pool, however long it
// calls, and the offline pool, with its workers ready, from the next prepare on; a real-time caller of the
// offline pool in turn gets one participant once a poll has seen it and, from the next prepare, the real-time
// pool. Method: hosts of both kinds.
TEST_CASE("worker pool: the wrong caller runs alone, and the next prepare finds the right pool",
          "[worker_pool][realtime][tsan]") {
  const int p = up_to(2);
  if (p < 2) SKIP("too few performance cores for a pool");
  Instance<> x;
  x.settings = threads(p);
  bdsmtest::Watchdog wd = watch("the wrong caller", x);
  int participants = 0;
  {
    AudioThread ordinary(ThreadClass::interactive);
    x.prepare();
    REQUIRE(x.kind == PoolKind::realtime);
    ordinary.run([&] { x.block(); });
    CHECK(x.pool.poll());
    ordinary.run([&] { participants = x.blocks(10); });
    CHECK(participants == 1);
    PoolReport r = x.pool.report();
    CHECK((r.mismatch && r.mismatches == 1 && r.caller_seen && !r.caller_realtime));
    CHECK(r.wakes == 0);
    CHECK(x.same_as_serial());
    x.prepare();
    CHECK(x.kind == PoolKind::offline);
    r = x.pool.report();
    CHECK((r.ready == p - 1 && !r.mismatch));
    CHECK(x.pool.realtime().workers() == 0);  // the pool not in use has none
    ordinary.run([&] { participants = x.blocks(10); });
    CHECK(participants == p);
    CHECK(x.pool.poll());
    CHECK(x.same_as_serial());
  }
  if (!realtime_granted()) return;
  AudioThread live(ThreadClass::realtime);
  live.run([&] { x.block(); });
  CHECK(x.pool.poll());
  live.run([&] { participants = x.blocks(10); });
  CHECK(participants == 1);
  CHECK(x.pool.report().mismatches == 2);
  x.prepare();
  CHECK(x.kind == PoolKind::realtime);
  CHECK(x.pool.offline().workers() == 0);
  live.run([&] { x.block(); });
  CHECK(x.pool.poll());
  CHECK(settled(x, live, 10, p) == p);
  CHECK(x.same_as_serial());
}

// Claim: a mismatch ends when the right caller comes back to the pool in use: the next poll sees it, and the
// workers are let in; it counts once, however often it is polled; and a prepare forgets who called. Method:
// an ordinary caller, then a real-time one, on one real-time pool.
TEST_CASE("worker pool: the wrong caller, then the right one", "[worker_pool][realtime][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (up_to(2) < 2) SKIP("too few performance cores for a pool");
  Instance<> x;
  x.settings = threads(2);
  AudioThread ordinary(ThreadClass::interactive);
  AudioThread live(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("two callers", x);
  x.prepare();
  ordinary.run([&] { x.block(); });
  CHECK((x.pool.poll() && x.pool.poll()));
  PoolReport r = x.pool.report();
  CHECK((r.mismatch && r.mismatches == 1 && !r.caller_realtime));
  live.run([&] { x.block(); });
  CHECK(x.pool.poll());
  r = x.pool.report();
  CHECK((!r.mismatch && r.caller_realtime));
  CHECK(settled(x, live, 3, 2) == 2);
  ordinary.run([&] { x.block(); });
  CHECK(x.pool.poll());
  CHECK((x.pool.report().mismatch && x.pool.report().mismatches == 1));
  x.prepare();
  CHECK_FALSE(x.pool.poll());
  CHECK_FALSE(x.pool.report().caller_seen);
  CHECK(x.same_as_serial());
}

namespace {
/// An instance whose workers' class calls a test makes fail.
using Faulty = Instance<StubPiano, Groups, bdsmtest::block_pool::TestHolds>;
/// Has the calls of these workers fail, or no longer.
void refuse(Faulty& x, const std::vector<int>& workers, bool fail) {
  for (const int w : workers) x.pool.realtime().holds().fault_at[static_cast<std::size_t>(w)] = fail;
}
}  // namespace

// Claim: a worker that the system refuses the caller's class joins no block, and its place stays empty: the
// count reaches the highest worker that is ready, and with none it is one. The report and the log say so,
// the samples are right, and a caller's new values are offered to every worker again. Method: the class calls
// of worker 1, of worker 2, and of both made to fail, under a count of three.
TEST_CASE("worker pool: workers refused their class", "[worker_pool][realtime][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (up_to(3) < 3) SKIP("too few performance cores for three participants");
  struct Row {
    std::vector<int> refused;
    int participants;
  };
  for (const Row& row : {Row{{1}, 3}, Row{{2}, 2}, Row{{1, 2}, 1}}) {
    const bool all = row.refused.size() == 2;
    INFO((all ? "both" : row.refused[0] == 1 ? "worker 1" : "worker 2") << " refused");
    Faulty x;
    x.settings = threads(3);
    AudioThread host(ThreadClass::realtime);
    bdsmtest::Watchdog wd = watch("refused workers", x);
    x.prepare();
    const PoolReport told = x.pool.report();
    refuse(x, row.refused, true);
    host.run([&] { x.block(); });
    CHECK(x.pool.poll());
    CHECK(settled(x, host, 50, row.participants) == row.participants);
    const PoolReport r = x.pool.report();
    INFO(bdsm::plugin::json_line(r));
    CHECK((r.ready == (all ? 0 : 1) && r.class_failed == static_cast<int>(row.refused.size())));
    CHECK((r.unmatched == all && !r.pending && r.short_grants == 0));
    for (const int w : row.refused) CHECK(r.worker[static_cast<std::size_t>(w)].joins == 0);
    const std::string said = bdsm::plugin::news(told, r);
    CHECK((said.find("no real-time class") != std::string::npos) == all);
    CHECK(said.find("a worker was refused the caller's class") != std::string::npos);
    refuse(x, row.refused, false);
#if defined(__APPLE__)
    host.redeclare(256.0 / kFs);
    host.run([&] { x.block(); });
    CHECK(x.pool.poll());
    CHECK(x.pool.report().ready == 2);
    CHECK(settled(x, host, 1, 3) == 3);
#endif
    CHECK(x.same_as_serial());
  }
}

// Claim: a live host whose workers cannot even take their first class has none, and says so; the next prepare
// tries again. A class once given is not given again while the caller's stays what it was. Method: every
// worker's call made to fail at a prepare; and again once the workers have the caller's class, before a poll.
TEST_CASE("worker pool: no worker takes the real-time class", "[worker_pool][realtime][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (up_to(3) < 3) SKIP("too few performance cores for three participants");
  Faulty x;
  x.settings = threads(3);
  AudioThread host(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("no worker", x);
  refuse(x, {1, 2}, true);
  const auto play = [&](int want) {
    x.prepare();
    host.run([&] { x.block(); });
    CHECK(x.pool.poll());
    CHECK(settled(x, host, 3, want) == want);
    CHECK(x.same_as_serial());
  };
  play(1);
  const PoolReport r = x.pool.report();
  CHECK((r.workers == 0 && r.unmatched && !r.serial));
  CHECK(bdsm::plugin::news(PoolReport{}, r).find("no real-time class: one thread") != std::string::npos);
  refuse(x, {1, 2}, false);
  play(3);
  refuse(x, {1, 2}, true);
  CHECK(x.pool.poll());
  CHECK(x.pool.report().ready == 2);
}

// Claim: a host that prepares and calls on one ordinary thread, as validators do, finds workers after every
// prepare: the render-thread rule asks which class the preparing thread is in, not whether it has called
// blocks. (The mutant W17 decides by the thread that called last, and this host then never gets a pool
// again.) Method: six rounds of prepare, blocks and poll on this one thread.
TEST_CASE("worker pool: prepares and blocks in turn on one thread", "[worker_pool][W17][tsan]") {
  const int p = up_to(2);
  if (p < 2) SKIP("too few performance cores for a pool");
  Instance<> x;
  x.settings = threads(p);
  bdsmtest::Watchdog wd = watch("one thread", x);
  for (int round = 0; round < 6; ++round) {
    INFO("round " << round);
    x.prepare();
    CHECK(x.reads == round + 1);
    CHECK(x.kind == (round == 0 ? PoolKind::realtime : PoolKind::offline));
    const PoolReport r = x.pool.report();
    CHECK((r.workers == p - 1 || (r.unmatched && round == 0)));  // Linux may refuse the real-time class
    CHECK(x.blocks(4) == (round == 0 ? 1 : p));
    CHECK(x.pool.poll());
    CHECK(x.same_as_serial());
    CHECK(x.pool.report().realtime_prepares == 0);
  }
}

// Claim: a prepare on a real-time thread makes no thread, stops none, reads no settings, and leaves the
// engine on the caller alone, with the serial samples; the workers of the prepare before it sleep on, and the
// next prepare on an ordinary thread uses a pool again. Method: a host whose real-time thread prepares, as
// JUCE's AU wrapper may.
TEST_CASE("worker pool: a prepare on a real-time thread leaves the threads alone",
          "[worker_pool][realtime][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  const int p = up_to(3);
  if (p < 2) SKIP("too few performance cores for a pool");
  Instance<> x;
  x.settings = threads(p);
  AudioThread host(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("a prepare on a real-time thread", x);
  x.prepare();
  CHECK(x.in_full);
  host.run([&] { x.block(); });
  REQUIRE(x.pool.poll());
  const bdsm::pools::ThreadHandle first = x.pool.realtime().handle(1);
  int participants = -1;
  host.run([&] {
    x.prepare();
    participants = x.blocks(10);
  });
  CHECK_FALSE(x.in_full);
  CHECK(x.kind == PoolKind::none);
  CHECK(participants == 0);  // the engine opened no block
  CHECK(x.reads == 1);
  CHECK(x.pool.poll());
  PoolReport r = x.pool.report();
  CHECK((r.serial && r.realtime_prepares == 1 && r.prepares == 2));
  CHECK(r.workers == p - 1);
  CHECK(pthread_equal(x.pool.realtime().handle(1), first));
  CHECK(x.same_as_serial());
  x.prepare();
  CHECK(x.kind == PoolKind::realtime);
  host.run([&] { x.block(); });
  CHECK(x.pool.poll());
  CHECK(settled(x, host, 3, p) == p);
  CHECK_FALSE(x.pool.report().serial);
  CHECK(x.same_as_serial());
}

// Claim: a test mode prepares in full on a real-time thread too, once a prepare has read that it is on, and
// counts it; and the real-time mode's workers keep the class the mode gave them, whatever a real-time
// caller's is. Method: the offline mode, prepared on this thread and then on a real-time one; the real-time
// mode, prepared for blocks of another length than the caller's.
TEST_CASE("worker pool: a test mode prepared on a real-time thread",
          "[worker_pool][test_mode][realtime][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  Instance<> x;
  x.settings = test_mode(Test::offline, 2);
  AudioThread host(ThreadClass::realtime, 128.0 / kFs);
  bdsmtest::Watchdog wd = watch("a test mode on a real-time thread", x);
  x.prepare();
  host.run([&] { x.prepare(); });
  CHECK((x.in_full && x.kind == PoolKind::offline && x.reads == 2));
  CHECK(x.pool.report().realtime_prepares == 1);
  CHECK(x.blocks(3) == 2);
  CHECK(x.same_as_serial());
  x.settings = test_mode(Test::realtime, 2);
  x.prepare(512);
  const auto worker = [&] { return bdsm::pools::read_thread_class(x.pool.realtime().handle(1)); };
  const CallerClass own = worker();
  CHECK(own.cls == ThreadClass::realtime);
  int participants = 0;
  host.run([&] { participants = x.blocks(3); });
  CHECK(participants == 2);
  CHECK(x.pool.poll());
  CHECK((x.pool.report().caller_realtime && !x.pool.report().mismatch));
  CHECK(bdsm::pools::same_class(worker(), own));
  CHECK(x.same_as_serial());
}

// ===========================================================================================================
// A render to a file, and a release
// ===========================================================================================================

// Claim: a host that renders to a file gets the offline pool, its workers ordinary and ready at once, and
// every block the count set, when an ordinary thread calls; one that turns to it (or back) without a prepare
// gets one participant until it prepares again or turns back, and those blocks are counted. The samples are
// the serial ones. Method: a host that says so before and after its prepares.
TEST_CASE("worker pool: a render to a file takes the offline pool", "[worker_pool][tsan]") {
  const int p = std::min(3, most_here(true));
  if (p < 2) SKIP("too few performance cores for a pool");
  Instance<> x;
  x.settings = threads(p);
  x.offline = true;
  bdsmtest::Watchdog wd = watch("a render to a file", x);
  x.prepare();
  REQUIRE(x.kind == PoolKind::offline);
  CHECK(x.pool.report().ready == p - 1);
  CHECK(x.blocks(20) == p);
  CHECK(x.pool.poll());
  x.offline = false;  // plays live now, and did not prepare for it
  CHECK(x.blocks(3) == 1);
  x.offline = true;
  CHECK(x.blocks(3) == p);
  CHECK(x.same_as_serial());
  x.blocks(2, 0);  // an empty block is none of the host's: nothing to share
  const PoolReport r = x.pool.report();
  CHECK((r.rendering && r.realtime_workers == 0));
  CHECK(r.full == 23);
  CHECK((r.blocks == 26 && r.host_blocks == 26));
  CHECK(r.turned == 3);
  CHECK(r.stalls + r.lowered + r.late == 0);  // the offline pool has no deadline: neither rule is asked
}

// Claim: a render to a file teaches the instance nothing about the host's live thread: when the host plays
// again it gets the real-time pool at once, as before the render, though the last thread that called was an
// ordinary one; and a live host known to call from an ordinary thread keeps the offline pool over a render.
// Method: a host that plays, bounces and plays again, of each kind; the bounce prepared for, and not.
TEST_CASE("worker pool: a bounce to a file does not cost a live host its pool",
          "[worker_pool][realtime][tsan]") {
  const int p = up_to(2);
  if (p < 2) SKIP("too few performance cores for a pool");
  AudioThread renderer(ThreadClass::interactive);
  for (const bool realtime : {true, false}) {
    if (realtime && !realtime_granted()) continue;
    AudioThread live(realtime ? ThreadClass::realtime : ThreadClass::interactive);
    for (const bool prepared : {true, false}) {
      INFO((realtime ? "a real-time host" : "an ordinary host")
           << (prepared ? ", prepared" : ", unprepared"));
      Instance<> x;
      x.settings = threads(p);
      bdsmtest::Watchdog wd = watch("a bounce", x);
      const auto play = [&](int want) {  // live: a prepare, a block that shows who calls, a poll; the count
        x.offline = false;
        x.prepare();
        live.run([&] { x.block(); });
        CHECK(x.pool.poll());
        CHECK(settled(x, live, 3, want) == want);
      };
      play(realtime ? p : 1);  // an ordinary caller is found out by its first poll
      if (!realtime) play(p);
      const PoolKind before = x.kind;
      CHECK(before == (realtime ? PoolKind::realtime : PoolKind::offline));
      x.offline = true;
      if (prepared) x.prepare();
      renderer.run([&] { x.blocks(3); });
      CHECK(x.pool.poll());
      play(p);
      CHECK(x.kind == before);
      CHECK(x.same_as_serial());
      wd.tick();
    }
  }
}

// Claim: a live host that ends its audio thread, as when the user picks another device, has the real-time
// pool again at the next prepare, although the timer has asked for the caller in between, and whoever has the
// thread's name by then; and no mismatch is counted. Method: a caller that goes in each of the three ways, a
// poll, a prepare, and a new audio thread.
TEST_CASE("worker pool: a live host that changes its device keeps its pool",
          "[worker_pool][realtime][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  const int p = up_to(3);
  if (p < 2) SKIP("too few performance cores for a pool");
  for (const Gone how : kGone) {
    INFO(words(how));
    Instance<> x;
    x.settings = threads(p);
    bdsmtest::Watchdog wd = watch("a change of device", x);
    auto host = std::make_unique<AudioThread>(ThreadClass::realtime);
    x.prepare();
    host->run([&] { x.blocks(3); });
    CHECK(x.pool.poll());
    const std::unique_ptr<AudioThread> other = end_caller(host, how);
    CHECK(wait_until([&] { return !x.pool.poll(); }, kBoundS));
    CHECK(x.pool.report().mismatches == 0);
    x.prepare();
    CHECK(x.kind == PoolKind::realtime);
    AudioThread next(ThreadClass::realtime);
    next.run([&] { x.blocks(3); });
    CHECK(x.pool.poll());
    CHECK(settled(x, next, 3, p) == p);
    CHECK(x.same_as_serial());
  }
}

// Claim: release() stops every worker, and the report counts nothing for workers that do not run; blocks
// after it, without a prepare, run on the caller alone with the serial samples; so do blocks under "off",
// which never made a thread; and a release without a prepare, or a second one, does nothing. While a prepare
// has the engine in its hands the pool of the prepare before it is not asked for.
TEST_CASE("worker pool: a released instance has no workers and still plays", "[worker_pool][tsan]") {
  Instance<> x;
  bdsmtest::Watchdog wd = watch("a release", x);
  x.pool.release();
  x.settings = threads(1);
  x.prepare();
  CHECK(x.kind == PoolKind::none);
  CHECK(x.blocks(3) == 0);
  CHECK((x.pool.report().workers == 0 && x.pool.report().serial));
  for (const Test mode : {Test::offline, Test::realtime_normal}) {
    INFO(bdsm::plugin::name_of(mode));
    x.settings = test_mode(mode, 3);
    x.prepare();
    CHECK(x.blocks(5) == 3);
    x.prepare();
    CHECK(x.while_bound == 1);
    CHECK(x.blocks(5) == 3);
    x.pool.release();
    CHECK((x.pool.offline().workers() == 0 && x.pool.realtime().workers() == 0));
    const PoolReport r = x.pool.report();
    CHECK((r.workers == 0 && r.worker[1].joins == 0 && r.worker[1].jobs == 0));
    CHECK(x.blocks(5) == 1);
    CHECK(x.same_as_serial());
    x.pool.release();
    x.prepare();
    CHECK(x.blocks(5) == 3);
    CHECK(x.same_as_serial());
  }
}

// Claim: an engine that refuses a prepare gets no pool: no worker runs for an engine that renders silence;
// and the next prepare is like any other. Method: a sample rate of 0, before and after good ones.
TEST_CASE("worker pool: an engine that refuses a prepare gets no pool", "[worker_pool][tsan]") {
  Instance<> x;
  bdsmtest::Watchdog wd = watch("a refused prepare", x);
  for (const Test mode : {Test::offline, Test::realtime_normal}) {
    x.settings = test_mode(mode, 2);
    for (int round = 0; round < 2; ++round) {
      x.prepare(512, 0.0);
      const PoolReport r = x.pool.report();
      CHECK((r.workers == 0 && r.serial && r.refused));
      CHECK((r.plan.pool == PoolKind::none && r.plan.participants == 1 && r.plan.asked == 2));
      CHECK(x.pool.offline().workers() + x.pool.realtime().workers() == 0);
      CHECK(x.blocks(2) == 0);
      x.prepare();
      CHECK(x.blocks(3) == 2);
      CHECK(x.same_as_serial());
    }
  }
}

// ===========================================================================================================
// The test mode, and the reports
// ===========================================================================================================

// Claim: in each test mode every block has the mode's count, whoever calls, whatever the host says it renders
// to and before any poll, with workers of the mode's class, and nothing taken from the process's budget;
// what would have lowered the count is counted all the same: the wrong caller, a host that turned without a
// prepare, a budget with nothing left; and each span between prepares leaves one line in the report folder,
// which is the report itself. Method: blocks long enough for every worker to come, in each mode, with the
// budget emptied beforehand.
TEST_CASE("worker pool: the test modes run every block at their count, and report it",
          "[worker_pool][test_mode][tsan]") {
  Folder folder;
  std::vector<Test> modes{Test::offline, Test::realtime_normal};
  if (realtime_granted()) modes.push_back(Test::realtime);
  std::size_t lines = 0;
  for (const Test mode : modes) {
    for (const int n : {2, 3}) {
      if (n > bdsmtest::rt_pool::rt_participants(8)) continue;
      INFO(bdsm::plugin::name_of(mode) << ':' << n);
      Instance<> x;
      x.pool.set_format("a \"test\" format");
      x.settings = test_mode(mode, n);
      x.settings.report_dir = folder.path;
      x.offline = mode == Test::realtime;  // the opposite of what the pool is for
      bdsmtest::Watchdog wd = watch("a test mode", x);
      x.prepare(4096);
      bdsm::pools::ProcessBudget& budget = bdsm::pools::process_budget();
      const int taken = budget.reserve(budget.total());
      const auto in_use = [&](auto&& f) {  // f(the pool in use)
        return mode == Test::offline ? f(x.pool.offline()) : f(x.pool.realtime());
      };
      for (int w = 1; w < n; ++w) {
        const CallerClass c =
            in_use([&](auto& pool) { return bdsm::pools::read_thread_class(pool.handle(w)); });
        CHECK(c.cls == (mode == Test::realtime ? ThreadClass::realtime : ThreadClass::interactive));
      }
      bool all = true;
      const auto done = [&] {
        const PoolReport r = x.pool.report();
        for (int w = 1; w < n; ++w) {
          if (r.worker[static_cast<std::size_t>(w)].units == 0) return false;
        }
        return true;
      };
      const TimeBound on(kPatienceS);
      int blocks = 0;
      for (; blocks < 20 || (!done() && on.left()); ++blocks) {
        all = all && x.block(4096) == n;
        wd.tick();
      }
      CHECK(all);
      CHECK(budget.available() == 0);
      CHECK(x.pool.poll());
      x.offline = !x.offline;  // the host turns, without a prepare
      CHECK(x.blocks(2, 4096) == n);
      x.offline = !x.offline;
      budget.release(taken);
      CHECK(wait_until(
          [&] { return in_use([&](auto& pool) { return bdsmtest::block_pool::all_parked(pool, n - 1); }); },
          kBoundS * kSlow));
      const PoolReport r = x.pool.report();
      CHECK((r.ready == n - 1 && r.class_failed == 0 && !r.pending));
      CHECK(r.realtime_workers == (mode == Test::realtime ? n - 1 : 0));
      // This test's thread is an ordinary one: right for the offline pool, wrong for the other, and counted.
      CHECK((r.mismatch == (mode != Test::offline) && r.mismatches == (mode != Test::offline ? 1U : 0U)));
      CHECK(r.turned == 2);
      CHECK(r.short_grants == (mode == Test::offline ? 0U : r.blocks));
      CHECK(r.blocks == static_cast<std::uint64_t>(blocks) + 2);
      CHECK((r.host_blocks == r.blocks && r.full == r.blocks));
      CHECK(x.same_as_serial());
      CHECK(report_lines(folder.path).size() == lines);  // the span is not over
      x.pool.release();
      const std::vector<std::string> now = report_lines(folder.path);
      REQUIRE(now.size() == ++lines);
      const std::string& line = now.back();
      INFO(line);
      CHECK(line + "\n" == bdsm::plugin::json_line(r));
      CHECK(line.find("\"mode\": \"" + std::string(bdsm::plugin::name_of(mode)) + "\"") != std::string::npos);
      CHECK(line.find("\"format\": \"a 'test' format\"") != std::string::npos);
      CHECK(line.find(std::string("\"pool\": \"") + (mode == Test::offline ? "offline" : "realtime") +
                      "\"") != std::string::npos);
      CHECK((field(line, "asked") == n && field(line, "participants") == n));
      CHECK((field(line, "ready") == n - 1 && field(line, "realtime_workers") == r.realtime_workers));
      CHECK(field(line, "blocks") == blocks + 2);
      CHECK(field(line, "full") == blocks + 2);
      std::string joins = "\"joins\": [0";
      std::string units = "\"units\": [" + std::to_string(r.worker[0].units);
      for (int w = 1; w < n; ++w) {
        const PoolReport::Worker& one = r.worker[static_cast<std::size_t>(w)];
        CHECK((one.joins > 0 && one.jobs > 0 && one.units > 0));
        joins += ", " + std::to_string(one.joins);
        units += ", " + std::to_string(one.units);
      }
      CHECK(line.find(joins + "]") != std::string::npos);
      CHECK(line.find(units + "]") != std::string::npos);
      x.blocks(2);  // a host that calls on after the release: no span's blocks
      x.pool.release();
      CHECK(report_lines(folder.path).size() == lines);  // each span once
    }
  }
  // A folder that is not there costs the report, which says so, and nothing else.
  Instance<> x;
  x.settings = test_mode(Test::offline, 2);
  x.settings.report_dir = folder.path + "/not/there";
  bdsmtest::Watchdog wd = watch("a folder that is not there", x);
  x.prepare();
  CHECK(x.blocks(3) == 2);
  x.pool.release();
  CHECK(report_lines(folder.path).size() == lines);
  CHECK(x.pool.report().lost_lines == 1);
}

// Claim: a prepare ends the span before it and starts its own counts: each span that ran a block leaves one
// line, with the mode, the plan, the workers and the blocks that were its own, and one without a block none.
// A block without samples is a block of the host's and none of the engine's. Method: three modes in turn on
// one instance, a different number of blocks in each.
TEST_CASE("worker pool: a line for each span between prepares", "[worker_pool][test_mode][tsan]") {
  const Folder folder;
  Instance<> x;
  bdsmtest::Watchdog wd = watch("spans", x);
  struct Row {
    Test mode;
    int n;
  };
  const std::array<Row, 3> rows{Row{Test::realtime_normal, 2}, Row{Test::offline, 2}, Row{Test::offline, 3}};
  for (std::size_t i = 0; i < rows.size(); ++i) {
    x.settings = test_mode(rows[i].mode, rows[i].n);
    x.settings.report_dir = folder.path;
    x.prepare();
    const PoolReport r = x.pool.report();
    CHECK((r.ready == rows[i].n - 1 && r.host_blocks == 0 && r.worker[0].units == 0));
    x.blocks(4 + static_cast<int>(i));
    CHECK(x.block(0) == 0);
    CHECK(report_lines(folder.path).size() == i);  // the spans before this one
  }
  x.prepare();
  const std::vector<std::string> lines = report_lines(folder.path);
  REQUIRE(lines.size() == rows.size());
  for (std::size_t i = 0; i < rows.size(); ++i) {
    INFO(lines[i]);
    CHECK(lines[i].find(std::string("\"mode\": \"") + bdsm::plugin::name_of(rows[i].mode) + "\"") !=
          std::string::npos);
    CHECK((field(lines[i], "participants") == rows[i].n && field(lines[i], "ready") == rows[i].n - 1));
    CHECK((field(lines[i], "host_blocks") == field(lines[i], "blocks") &&
           field(lines[i], "blocks") == 4 + static_cast<long>(i)));
  }
  x.pool.release();  // no block since the prepare
  CHECK(report_lines(folder.path).size() == rows.size());
}

// Claim: a report is of one moment of the instance: taken while another thread prepares and releases it, it
// shows the instance as it was before or as it is after, never with its workers half stopped. Method: a test
// mode, whose workers are ready as soon as they are made, prepared and released 200 times while a second
// thread takes reports without a pause; now and then the first waits until the second has had one.
TEST_CASE("worker pool: a report in the middle of a release", "[worker_pool][report][tsan]") {
  Instance<> x;
  x.settings = test_mode(Test::offline, 3);
  bdsmtest::Watchdog wd = watch("reports during releases", x);
  std::atomic<bool> running{true};
  std::atomic<int> with{0};     // reports of two workers, both ready
  std::atomic<int> without{0};  // and of none
  std::atomic<int> torn{0};     // of anything else
  std::thread reader([&] {
    while (running.load()) {
      const PoolReport r = x.pool.report();
      ++(r.workers == 2 && r.ready == 2 ? with : r.workers == 0 && r.ready == 0 ? without : torn);
    }
  });
  const auto one_more = [](const std::atomic<int>& kind) {
    const int before = kind.load();
    return wait_until([&] { return kind.load() > before; }, kPatienceS);
  };
  for (int i = 0; i < 200; ++i) {
    x.prepare();
    if (i % 20 == 0) CHECK(one_more(with));
    x.pool.release();
    if (i % 20 == 0) CHECK(one_more(without));
    wd.tick();
  }
  running = false;
  reader.join();
  CHECK(torn.load() == 0);
}

// Claim: the report's numbers are the pool's own records of its blocks, added up, for either pool: the
// workers that did not come, those that rested, the blocks every worker joined, the wakes, and each
// participant's units. Method: long blocks back to back until both workers have rested, one after the other,
// then short ones, some of them without worker 1; the records added up beside the report.
TEST_CASE("worker pool: the report adds up the pool's records", "[worker_pool][report][tsan]") {
  for (const Test mode : {Test::offline, Test::realtime_normal}) {
    INFO(bdsm::plugin::name_of(mode));
    Held away;
    Instance<> x;
    const LetGo at_the_end{away};
    x.pool.realtime().set_observer(&away);
    x.pool.offline().set_observer(&away);
    x.settings = test_mode(mode, 3);
    bdsmtest::Watchdog wd = watch("the records", x);
    x.prepare();
    std::uint64_t absent = 0;
    std::uint64_t rested = 0;
    std::uint64_t wakes = 0;
    std::uint64_t together = 0;
    std::array<std::uint64_t, 3> units{};
    std::vector<float> l(4096);
    std::vector<float> r(4096);
    const auto add_up = [&](const bdsm::pools::BlockStats& s) {
      absent += static_cast<std::uint64_t>(s.absent);
      rested += static_cast<std::uint64_t>(s.rested);
      wakes += static_cast<std::uint64_t>(s.wakes);
      together += s.joined == 2 ? 1U : 0U;
      for (std::size_t p = 0; p < units.size(); ++p) units[p] += s.units[p];
    };
    const auto last = [&]() -> const bdsm::pools::BlockStats& {
      return mode == Test::offline ? x.pool.offline().last_block() : x.pool.realtime().last_block();
    };
    // Nothing but blocks here: a worker that finds the next one open does not sleep, and must rest at last.
    const TimeBound on(kSlow == 1.0 ? 5.0 * kBoundS : 0.5);
    while (rested < 2 && on.left()) {
      x.pool.begin_block(4096, false);
      const auto choice = x.pool.next();
      x.engine->set_participants(choice.count, choice.rule);
      x.engine->process(l.data(), r.data(), 4096);
      x.pool.done(x.engine->opened_blocks(), 0);
      x.pool.end_block();
      add_up(last());
    }
    for (int b = 0; b < 400; ++b) {
      away.hold = b % 50 > 40;
      x.block(1 + b % 100);
      add_up(last());
    }
    away.hold = false;
    const auto in_use = [&](auto&& f) {  // f(the pool in use)
      return mode == Test::offline ? f(x.pool.offline()) : f(x.pool.realtime());
    };
    const auto parked = [&] {
      return in_use([](auto& pool) { return bdsmtest::block_pool::all_parked(pool, 2); });
    };
    CHECK(wait_until(parked, kPatienceS));  // the workers' own counts stand still from here
    const PoolReport now = x.pool.report();
    INFO(bdsm::plugin::json_line(now));
    CHECK((now.absent == absent && now.rested == rested));
    CHECK((now.wakes == wakes && now.together == together));
    CHECK((absent > 0 && now.short_grants == 0));
    if (rested == 0) WARN("no worker rested: the machine left gaps to sleep in between the blocks");
    for (std::size_t p = 0; p < units.size(); ++p) CHECK(now.worker[p].units == units[p]);
    for (int w = 1; w < 3; ++w) {
      const bdsm::pools::WorkerCounts c = in_use([w](auto& pool) { return pool.worker_counts(w); });
      const PoolReport::Worker& one = now.worker[static_cast<std::size_t>(w)];
      CHECK(one.joins > 0);
      CHECK((one.joins == c.joins && one.jobs == c.jobs));
    }
  }
}

// Claim: a line of the report is valid JSON whatever the plug-in's format is called: quotes, backslashes,
// control characters and bytes beyond ASCII are replaced. Method: a name of all of them.
TEST_CASE("thread reports: a line is JSON whatever the format's name", "[worker_pool][report]") {
  PoolReport r;
  r.format = "a \"b\" \\ \t\n\x01 \xC3\xA9";
  const std::string line = bdsm::plugin::json_line(r);
  CHECK(line.rfind("{\"format\": \"a 'b' ' ??? ??\", \"mode\": \"none\", ", 0) == 0);
  CHECK(line.find("\"joins\": [0], \"jobs\": [0], \"units\": [0]") != std::string::npos);
  CHECK(line.back() == '\n');
}

// Claim: the pool's keeper keeps what it is given in place until it is given back, whatever the pool does in
// the meantime, and the report says how much that is. Method: 64 KB, through a prepare, blocks and a release.
TEST_CASE("worker pool: a keeper for the instrument's memory", "[worker_pool][report][tsan]") {
  Instance<StubPiano> x;
  x.settings = threads(2);
  x.offline = true;  // a render's workers do as well
  bdsmtest::Watchdog wd = watch("the keeper", x);
  std::vector<std::byte> memory(64 * 1024);
  bdsm::rt::KeptMemory kept;
  const auto now = [&] { return x.pool.report().kept; };
  CHECK((now().blocks == 0 && now().bytes == 0));
  REQUIRE(kept.keep(&x.pool.memory_keeper(), memory.data(), memory.size()));
  const auto as_given = [&] {
    return now().blocks == 1 && now().bytes == memory.size() && now().refused == 0;
  };
  CHECK(as_given());
  x.prepare(256);
  x.blocks(3, 256);
  CHECK(as_given());
  CHECK(bdsm::plugin::json_line(x.pool.report())
            .find("\"kept_bytes\": 65536, \"kept_blocks\": 1, \"keep_refused\": 0, \"page_rounds\": ") !=
        std::string::npos);
  x.pool.release();
  CHECK(as_given());
  kept.let_go();
  CHECK((now().blocks == 0 && now().bytes == 0));
}

// Claim: while a host plays live the plug-in's own code is in the keeper's hands, all that a prepare reads of
// it, once however often it prepares; not after the release, nor while the host renders to a file. Method:
// this binary's code, on one thread, so that nothing here is real time.
TEST_CASE("worker pool: the plug-in's code is kept as well", "[worker_pool][report]") {
  bdsm::plugin::WorkerPool<bdsm::plugin::NoGroups> pool;
  const void* const image = reinterpret_cast<const void*>(&in_this_binary);
  const std::size_t bytes = bdsm::pools::touch_image_pages(image).bytes;
  REQUIRE(bytes > 0);
  const auto prepare = [&](bool offline) {
    (void)pool.prepare(
        {.sample_rate_hz = kFs, .max_block = 128, .offline = offline, .image = image},
        [] { return threads(1); }, [](auto*, auto*) { return true; });
  };
  prepare(false);
  CHECK(pool.report().kept.bytes == bytes);
  prepare(false);
  CHECK(pool.report().kept.bytes == bytes);
  prepare(true);
  CHECK((pool.report().kept.bytes == 0 && pool.report().kept.blocks == 0));
  prepare(false);
  CHECK(pool.report().kept.bytes == bytes);
  pool.release();
  CHECK((pool.report().kept.bytes == 0 && pool.report().kept.blocks == 0));
}

// Claim: the log hears of what changes a user's threads, in words that are true of the case: the plan, with
// the reason for fewer threads than asked and the pool's kind; each rule that acted, what follows from it,
// and under a test mode that nothing does; once, that not all of the memory is kept in place; and nothing at
// all while only counts of blocks move. Method: made-up reports, one after the other.
TEST_CASE("thread reports: what the log is told", "[worker_pool][report]") {
  using bdsm::plugin::news;
  const PoolReport none;
  PoolReport a;
  a.prepares = 1;
  a.plan = PoolPlan{PoolKind::realtime, 4, 0, false, false, ThreadClass::realtime, true};
  a.workers = 3;
  CHECK(news(none, a) == "threads: 4");
  PoolReport b = a;
  b.prepares = 2;
  b.blocks = b.host_blocks = 1000;
  CHECK(news(a, b).empty());  // the same plan
  b.plan = PoolPlan{PoolKind::realtime, 7, 8, true, true, ThreadClass::realtime, true};
  b.workers = 6;
  CHECK(news(a, b) ==
        "threads: 7 of the 8 asked for (what is left of the fast cores is the host's), on more than one "
        "cluster of "
        "cores");
  b.plan = PoolPlan{PoolKind::offline, 4, 0, false, false, ThreadClass::interactive, true};
  b.workers = 2;
  CHECK(news(a, b) ==
        "threads: 4, for a host that calls from an ordinary thread; the system gave fewer threads");
  b.workers = 3;
  b.rendering = true;
  CHECK(news(a, b) == "threads: 4, for a render to a file");
  b = a;  // prepared on a real-time thread after a release: no worker, and none asked for
  b.prepares = 2;
  b.realtime_prepares = 1;
  b.serial = true;
  b.workers = 0;
  CHECK(news(a, b) == "prepared on a real-time thread: one thread until the next prepare (1 so far)");
  b = a;  // the settings, read again while it plays
  b.changes = 1;
  b.allowed = b.wanted = 2;
  CHECK(news(a, b) == "threads: 2 from now on, as the settings have changed");
  PoolReport more = b;
  more.changes = 2;
  more.allowed = 4;
  more.wanted = 6;
  CHECK(news(b, more) == "threads: 4 from now on, as the settings have changed (6 after the next prepare)");
  more.prepares = 2;  // and prepared since: the plan says it
  more.plan.participants = 6;
  more.workers = 5;
  CHECK(news(b, more) == "threads: 6");
  b = a;
  b.mismatches = 1;
  b.turned = 5;
  b.stalls = 2;
  b.lowered = 1;
  CHECK(
      news(a, b) ==
      "called from another kind of thread than its pool is for: one thread until the next prepare (1 so "
      "far); "
      "the host turned to a render to a file, or back, without a prepare: one thread until the next prepare; "
      "waited too long for a worker: fewer threads for a while (2 so far); "
      "workers came late: one thread fewer for a while (1 so far)");
  b = a;
  b.too_late = 3;
  b.no_pause = 7;  // nothing that a user would notice
  b.gave_up = 2;
  b.out_of_class = 1;
  CHECK(news(a, b) ==
        "fell a tenth of a second behind: one thread for a while (3 so far); "
        "workers gave up their real-time class in a block that did not end (2 so far)");
  PoolReport more_of_it = b;
  more_of_it.no_pause = 70;
  more_of_it.out_of_class = 0;
  CHECK(news(b, more_of_it).empty());
  b = a;
  b.turned = 5;
  b.stalls = 2;
  b.lowered = 1;
  PoolReport c = b;
  c.turned = 500;
  c.blocks = 500;
  CHECK(news(b, c).empty());  // told once
  c.prepares = 2;             // the counts of a span begin again
  c.turned = c.lowered = 0;
  c.stalls = 1;
  CHECK(news(b, c) == "waited too long for a worker: fewer threads for a while (1 so far)");
  b = a;  // memory that nobody keeps: told once
  b.kept.refused = 1;
  CHECK(news(a, b) ==
        "not all of its memory is kept in place: a first chord after a long rest may come late");
  c = b;
  c.kept.refused = 3;
  CHECK(news(b, c).empty());
  // A test mode: its name and its own count, whatever became of it; nothing follows from a rule.
  PoolReport t;
  t.prepares = 1;
  t.test = Test::offline;
  t.plan = PoolPlan{PoolKind::none, 1, 2, true, false, ThreadClass::interactive, false};
  t.refused = true;
  CHECK(news(none, t) ==
        "TEST MODE offline:2, not for playing; the engine refused the prepare, or its threads");
  PoolReport u = t;
  u.mismatches = 1;
  u.stalls = 3;
  u.realtime_prepares = 1;
  CHECK(news(t, u) ==
        "prepared on a real-time thread, counted only (1 so far); "
        "called from another kind of thread than its pool is for, counted only (1 so far); "
        "waited too long for a worker, counted only (3 so far)");
  u = t;
  u.too_late = 1;
  u.gave_up = 1;  // the one thing that happens there too
  CHECK(news(t, u) ==
        "fell a tenth of a second behind, counted only (1 so far); "
        "workers gave up their real-time class in a block that did not end (1 so far)");
  u = t;
  u.lost_lines = 1;
  u.groups.ring_gave_up = 1;
  CHECK(news(t, u).find("too many workgroups from the host") != std::string::npos);
  CHECK(news(t, u).find("a report could not be written: is its folder there?") != std::string::npos);
}

// ===========================================================================================================
// The safety rules, and the budget
// ===========================================================================================================

namespace {

/// An instrument of eight units, some of which a test makes long: each unit takes `unit_s` on the caller, and
/// `worker_s` on a worker. Its samples are zeros.
class HoldEngine final : public Engine {
 public:
  static constexpr int kUnits = 8;
  HoldEngine() noexcept : Engine(bdsm::engine::piano::kParams) {}
  template <bdsm::rt::WaitPolicy Wait>
  Status bind_executor(bdsm::rt::Executor& executor) noexcept {
    return plan_.bind<Wait>(executor);
  }
  std::atomic<double> unit_s{20e-6};    ///< a unit's length on the caller
  std::atomic<double> worker_s{20e-6};  ///< and on a worker
  std::atomic<bool> light{false};       ///< under a ceiling it asks for one participant, its units nothing
  int needed = 1;                       ///< threads_needed(), for the next prepare
  int best = 0;                         ///< threads_best(), likewise
  [[nodiscard]] int threads_needed() const noexcept override { return needed; }
  [[nodiscard]] int threads_best() const noexcept override { return best; }

 private:
  struct Unit {
    HoldEngine* self = nullptr;
  };
  static void run_unit(void* ctx, int /*n*/, int participant) noexcept BDSM_NONBLOCKING {
    const HoldEngine& e = *static_cast<Unit*>(ctx)->self;
    if (e.light.load()) return;
    bdsmtest::rt_pool::busy_counter((participant == 0 ? e.unit_s : e.worker_s).load(), e.hz_);
  }
  Status on_prepare(double /*fs*/, int /*max_block*/) noexcept override {
    plan_.reset();
    arena_.reset();
    hz_ = bdsm::pools::counter_info().hz;
    if (executor() == nullptr) return Status::ok;
    std::array<bdsm::rt::SubBlockSpec, kUnits> specs{};
    for (std::size_t u = 0; u < specs.size(); ++u) {
      units_[u].self = this;
      specs[u].kind = bdsm::rt::SubBlockKind::plain;
      specs[u].fn = &run_unit;
      specs[u].ctx = &units_[u];
    }
    bdsm::rt::JobSpec spec;
    spec.max_participants = executor()->max_participants();
    spec.subblocks = specs;
    return plan_.init(arena_, spec);
  }
  void on_reset() noexcept BDSM_NONBLOCKING override {}
  void on_midi(const bdsm::engine::MidiMessage& /*m*/) noexcept BDSM_NONBLOCKING override {}
  void on_param(int /*index*/, float /*value*/) noexcept BDSM_NONBLOCKING override {}
  void render(const float* /*in_l*/, const float* /*in_r*/, float* out_l, float* out_r,
              int n) noexcept BDSM_NONBLOCKING override {
    if (plan_.bound()) (void)plan_.run(n, block_participants(), sample_time());
    std::fill(out_l, out_l + n, 0.0F);
    std::fill(out_r, out_r + n, 0.0F);
  }
  [[nodiscard]] bool has_jobs() const noexcept BDSM_NONBLOCKING override { return plan_.bound(); }
  int on_block_participants(int cap) noexcept BDSM_NONBLOCKING override { return light.load() ? 1 : cap; }

  double hz_ = 0.0;                   ///< the counter's rate
  std::array<Unit, kUnits> units_{};  ///< the units' contexts
  bdsm::StaticArena<bdsm::rt::JobPlan::required_bytes(
      bdsm::rt::JobPlan::Shape{.subblocks = kUnits, .max_participants = bdsm::rt::JobPlan::kMaxParticipants})>
      arena_;               ///< the plan's words
  bdsm::rt::JobPlan plan_;  ///< the job; last, so that it goes first
};

/// The host's thread does `again` until the report's `count` is no longer 0; false if that took too long.
/// `begin` is how the case prepares its instance. A busy machine may set the stall detector off meanwhile,
/// and that holds the count at one for longer each time: so until the adaptive cap has acted, a stall means a
/// fresh start.
template <class Begin, class Again>
bool until(Instance<HoldEngine>& x, AudioThread& host, Held& away, std::uint64_t PoolReport::* count,
           const Begin& begin, const Again& again) {
  for (const TimeBound on(kPatienceS); on.left();) {
    const PoolReport r = x.pool.report();
    if (r.*count > 0) return true;
    if (r.stalls > 0 && r.lowered == 0) {
      const bool hold = away.hold.exchange(false);  // a prepare waits for the workers
      begin();
      away.hold = hold;
    }
    host.run(again);
  }
  return x.pool.report().*count > 0;
}

}  // namespace

// Claim: a worker that holds the audio thread up fires the stall detector, and the blocks after it run on the
// caller alone, until the hold is over and the count comes back; in a test mode the firing is counted and the
// count stays. Method: an instrument whose units take 5 ms on a worker, for one block with a worker's unit in
// it; the units on the caller long enough that a worker gets one.
TEST_CASE("worker pool: a stall lowers the count for a while, and in a test mode does not",
          "[worker_pool][realtime][tsan]") {
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none)
    SKIP("no counter: no timed waits");
  const bool live = realtime_granted() && up_to(2) >= 2;
  for (const bool test : {false, true}) {
    if (!test && !live) continue;
    INFO((test ? "in a test mode" : "in production"));
    Instance<HoldEngine> x;
    x.settings =
        test ? test_mode(realtime_granted() ? Test::realtime : Test::realtime_normal, 2) : threads(2);
    AudioThread host(live ? ThreadClass::realtime : ThreadClass::interactive);
    bdsmtest::Watchdog wd = watch("a stall", x);
    x.prepare(256);
    host.run([&] { x.block(256); });
    REQUIRE(x.pool.poll());
    // Blocks until a worker's long unit has held the caller up.
    x.engine->worker_s = 5e-3 * kSlow;
    const TimeBound on(kPatienceS);
    while (x.pool.report().stalls == 0 && on.left()) {
      host.run([&] { x.block(256); });
      wd.tick();
    }
    REQUIRE(x.pool.report().stalls == 1);
    x.engine->worker_s = 20e-6;
    int participants = 0;
    host.run([&] { participants = x.blocks(10, 256); });
    CHECK(participants == (test ? 2 : 1));
    int blocks = 10;
    for (const TimeBound back(kPatienceS); participants < 2 && back.left(); ++blocks) {
      host.run([&] { participants = x.block(256); });
      wd.tick();
    }
    CHECK(participants == 2);
    const PoolReport r = x.pool.report();
    INFO(blocks << " blocks after the stall");
    CHECK((blocks <= 70 || r.stalls > 1 || r.lowered > 0));  // or a busy machine held the worker up again
  }
}

// Claim: an instrument that cannot keep up with fewer participants than it says keeps that many whichever
// rule acts, after a stall and under a cap that has been lowered twice; when the reason has passed all of
// them come back. Under "auto" one that goes best with six gets six, on more than one cluster of cores, and
// plays on with the five that it needs. Method: three participants by the user's count, of which the
// instrument needs two; then as many as it asks for itself, six or what the machine has, of which it needs
// all but one; units of 5 ms on the workers until a stall is counted; then, freshly prepared, worker 1 held
// away until the adaptive cap has gone down twice.
TEST_CASE("worker pool: the rules leave an instrument the threads it needs",
          "[worker_pool][realtime][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (up_to(3) < 3) SKIP("too few performance cores for three participants");
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no counter: no stamps");
  for (const bool asks : {false, true}) {
    const int all = asks ? up_to(6) : 3;
    INFO(all << " participants" << (asks ? ", as many as the instrument asks for" : ", the user's count"));
    Held away;
    Instance<HoldEngine> x;
    const LetGo at_the_end{away};
    if (!asks) x.settings = threads(all);
    x.engine->best = asks ? all : 0;
    x.engine->needed = all - 1;
    AudioThread host(ThreadClass::realtime);
    bdsmtest::Watchdog wd = watch("threads that are needed", x);
    x.pool.realtime().set_observer(&away);
    const auto one = [&] { x.block(256); };
    const auto begin = [&] {
      x.prepare(256);
      REQUIRE(x.pool.report().plan.participants == all);
      host.run(one);
      REQUIRE(x.pool.poll());
      wd.tick();
    };
    int participants = 0;
    begin();
    x.engine->worker_s = 5e-3 * kSlow;
    for (const TimeBound on(kPatienceS); x.pool.report().stalls == 0 && on.left(); wd.tick()) host.run(one);
    REQUIRE(x.pool.report().stalls > 0);
    x.engine->worker_s = 20e-6;
    host.run([&] { participants = x.blocks(5, 256); });
    CHECK(participants == all - 1);
    CHECK(settled(x, host, 1, all, 256) == all);

    begin();
    x.engine->unit_s = 60e-6;
    away.hold = true;
    for (const TimeBound on(kPatienceS); x.pool.report().lowered < 2 && on.left(); wd.tick()) host.run(one);
    REQUIRE(x.pool.report().lowered >= 2);
    host.run([&] { participants = x.blocks(5, 256); });
    CHECK(participants == all - 1);
    away.hold = false;
    CHECK(settled(x, host, 1, all, 256) == all);
    // The same number once the user has said "off" and then "auto" again, or the count, while it plays.
    x.pool.prefer({Mode::off, 0});
    CHECK(x.pool.report().allowed == 1);
    x.pool.prefer(asks ? ThreadPreference{} : threads(all).threads);
    CHECK((x.pool.report().allowed == all && x.pool.report().wanted == all));
  }
}

// Claim: a worker that comes late to a block is counted; one that stays away from eight in a row costs the
// pool a participant (the adaptive cap), also when that leaves the caller alone; and after a while the count
// is tried again, and stays if the worker comes. Method: a worker held after a block until some way into the
// next, then altogether, then no more. (The rule itself is test_participation.cpp's; here it is that the
// front end asks it, follows it and counts it.)
TEST_CASE("worker pool: a late worker, an absent one, and its return", "[worker_pool][realtime][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (up_to(2) < 2) SKIP("too few performance cores for a pool");
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no counter: no stamps");
  Held away;
  Instance<HoldEngine> x;
  const LetGo at_the_end{away};
  x.settings = threads(2);
  AudioThread host(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("a late worker", x);
  x.pool.realtime().set_observer(&away);
  x.engine->unit_s = 100e-6;  // a block of eight is evidence: it lasts 400 us at least
  const auto one = [&] { x.block(32); };
  const auto begin = [&] {
    x.prepare(256);
    host.run(one);
    REQUIRE(x.pool.poll());
    wd.tick();
  };
  begin();
  const double hz = bdsm::pools::counter_info().hz;
  const auto from_now = [hz](double seconds) {
    return bdsm::pools::counter_now() + static_cast<std::uint64_t>(seconds * hz);
  };
  away.hold = true;
  CHECK(until(x, host, away, &PoolReport::late, begin, [&] {
    away.until = from_now(1.0);
    x.block(32);
    away.until = from_now(300e-6);
    x.block(32);
  }));
  away.until = 0;
  REQUIRE(until(x, host, away, &PoolReport::lowered, begin, one));
  CHECK(x.pool.report().lowered == 1);
  CHECK(x.pool.report().raised == 0);
  away.hold = false;
  int participants = 0;
  host.run([&] { participants = x.block(32); });
  CHECK(participants == 1);
  CHECK(until(x, host, away, &PoolReport::raised, begin, [&] { x.blocks(16, 32); }));  // 256 blocks later
  CHECK(settled(x, host, 1, 2, 32) == 2);
}

// Claim: with the count lowered from three to two, no block is a full one. Method: worker 1 held until the
// cap has gone down.
TEST_CASE("worker pool: a lowered count is no full one", "[worker_pool][realtime][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (up_to(3) < 3) SKIP("too few performance cores for three participants");
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no counter: no stamps");
  Held away;
  Instance<HoldEngine> x;
  const LetGo at_the_end{away};
  x.settings = threads(3);
  AudioThread host(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("a lowered count", x);
  x.pool.realtime().set_observer(&away);
  x.engine->unit_s = 60e-6;
  const auto one = [&] { x.block(256); };
  const auto begin = [&] {
    x.prepare(256);
    host.run(one);
    REQUIRE(x.pool.poll());
    wd.tick();
  };
  begin();
  away.hold = true;
  REQUIRE(until(x, host, away, &PoolReport::lowered, begin, one));
  CHECK(x.pool.report().lowered == 1);
  const PoolReport before = x.pool.report();
  int participants = 0;
  host.run([&] { participants = x.blocks(5, 256); });
  const PoolReport after = x.pool.report();
  CHECK((participants == 2 || after.stalls + after.lowered > 1));  // or a busy machine set off another rule
  CHECK((after.blocks == before.blocks + 5 && after.full == before.full));
}

// Claim: the rules measure against the host's block, not against the engine's part of it: under a block of
// 4,096 samples a wait of 5 ms is no stall, and a worker away from half a millisecond of work is no evidence;
// and the offline pool's blocks reach neither rule, since a render has no deadline. Method: calls of 32
// samples under a host's block of 4,096 (and of 256 offline), with a worker that is slow, or away.
TEST_CASE("worker pool: the rules go by the host's block", "[worker_pool][tsan]") {
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no counter: no stamps");
  // One call of the engine for 32 samples, in a host's block of n.
  const auto part_of = [](Instance<HoldEngine>& x, int n) {
    std::array<float, 32> l{};
    std::array<float, 32> r{};
    x.pool.begin_block(n, false);
    const auto choice = x.pool.next();
    x.engine->set_participants(choice.count, choice.rule);
    x.engine->process(l.data(), r.data(), 32);
    x.pool.done(x.engine->opened_blocks(), 0);
    x.pool.end_block();
  };
  {
    Instance<HoldEngine> x;
    x.settings = test_mode(Test::realtime_normal, 2);
    bdsmtest::Watchdog wd = watch("a wait under a long block", x);
    x.prepare(4096);
    x.engine->worker_s = 5e-3;
    double waited_s = 0.0;
    const TimeBound on(kPatienceS);
    while (waited_s < 1e-3 && on.left()) {
      part_of(x, 4096);
      const auto& w = x.pool.realtime().last_block().p0;
      waited_s = std::max(w.sample_longest_s, w.job_excess_s);
    }
    CHECK(waited_s >= 1e-3);
    // None, unless the machine itself took the worker's core away for as long as a stall of such a block.
    CHECK((x.pool.report().stalls > 0) == (waited_s > bdsm::pools::StallDetector{}.threshold_s(4096 / kFs)));
  }
  for (const Test mode : {Test::realtime_normal, Test::offline}) {
    INFO(bdsm::plugin::name_of(mode));
    Held away;
    Instance<HoldEngine> x;
    const LetGo at_the_end{away};
    x.settings = test_mode(mode, 2);
    bdsmtest::Watchdog wd = watch("a worker that is away", x);
    x.pool.realtime().set_observer(&away);
    x.pool.offline().set_observer(&away);
    x.engine->unit_s = 60e-6;
    x.prepare(4096);
    away.hold = true;
    int slow = 0;  // blocks that a busy machine made long enough to be evidence
    for (int b = 0; b < 40; ++b) {
      part_of(x, mode == Test::offline ? 256 : 4096);
      if (bdsm::pools::AdaptiveCap{}.evidence(x.pool.realtime().last_block(), 4096 / kFs)) ++slow;
    }
    const PoolReport r = x.pool.report();
    CHECK(r.absent > 20);
    if (mode == Test::offline || slow == 0) CHECK((r.lowered == 0 && r.late == 0));
  }
}

// Claim: used() is the time since the host's block began, as a share of what the block plays; and 0 where
// nobody waits for the block: in a render, also in one that the host has turned to without a prepare, in a
// test mode, and in a block of no length. Method: the counter read before and after each of the two calls.
TEST_CASE("worker pool: how much of a block's time is gone", "[worker_pool]") {
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no counter: no clock");
  const auto now = [] { return static_cast<double>(bdsm::pools::counter_now()); };
  Instance<> x;
  x.settings = threads(1);
  x.prepare(512);
  for (const int n : {32, 512}) {
    const double period = n / kFs * bdsm::pools::counter_info().hz;
    for (const double part : {0.0, 0.5, 2.0}) {
      const double before = now();
      x.pool.begin_block(n, false);
      const double begun = now();
      bdsmtest::rt_pool::busy_counter(part * n / kFs, bdsm::pools::counter_info().hz);
      const double asked = now();
      const double used = x.pool.used();
      const double after = now();
      x.pool.end_block();
      CHECK(used >= 0.999 * (asked - begun) / period);
      CHECK(used <= 1.001 * (after - before) / period);
      CHECK(used >= 0.99 * part);
    }
  }
  const auto used_in = [&x](int n, bool offline_now) {
    x.pool.begin_block(n, offline_now);
    bdsmtest::rt_pool::busy_counter(1e-3, bdsm::pools::counter_info().hz);
    const double used = x.pool.used();
    x.pool.end_block();
    return used;
  };
  CHECK(used_in(512, false) > 0.0);
  CHECK(used_in(512, true) == 0.0);
  CHECK(used_in(0, false) == 0.0);
  x.offline = true;
  x.prepare(512);
  CHECK(used_in(512, true) == 0.0);
  x.offline = false;
  x.settings = test_mode(Test::realtime_normal, 1);
  x.prepare(512);
  CHECK(used_in(512, false) == 0.0);
}

// Claim: a prepare starts both rules afresh: neither the hold after a stall nor a lowered cap outlives it.
// Method: each brought about, then a prepare, a matched caller and a block.
TEST_CASE("worker pool: a prepare ends a hold and a lowered cap", "[worker_pool][realtime][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (up_to(2) < 2) SKIP("too few performance cores for a pool");
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no counter: no stamps");
  AudioThread host(ThreadClass::realtime);
  for (const bool stall : {true, false}) {
    INFO((stall ? "a hold" : "a lowered cap"));
    Held away;
    Instance<HoldEngine> x;
    const LetGo at_the_end{away};
    x.settings = threads(2);
    bdsmtest::Watchdog wd = watch("a prepare after a rule", x);
    x.pool.realtime().set_observer(&away);
    const auto one = [&] { x.block(256); };
    const auto begin = [&] {
      x.prepare(256);
      host.run(one);
      REQUIRE(x.pool.poll());
      wd.tick();
    };
    x.engine->unit_s = stall ? 20e-6 : 60e-6;
    begin();
    x.engine->worker_s = stall ? 5e-3 * kSlow : 20e-6;
    away.hold = !stall;
    REQUIRE(until(x, host, away, stall ? &PoolReport::stalls : &PoolReport::lowered, begin, one));
    x.engine->worker_s = 20e-6;
    away.hold = false;
    begin();
    int participants = 0;
    host.run([&] { participants = x.block(256); });
    CHECK(participants == 2);
  }
}

// Claim: a block of the offline pool with two wakes counts two: its workers may sleep between two jobs of a
// block, and are then woken for the second. Method: a caller whose units are long, a worker whose units are
// nothing, and blocks of several jobs until one had two wakes.
TEST_CASE("worker pool: an offline block with two wakes", "[worker_pool][tsan]") {
  Instance<HoldEngine> x;
  x.settings = test_mode(Test::offline, 2);
  bdsmtest::Watchdog wd = watch("two wakes", x);
  x.prepare(256);
  x.engine->unit_s = 4e-3;
  x.engine->worker_s = 0.0;
  const TimeBound on(kPatienceS);
  std::uint64_t wakes = 0;
  bool two = false;
  while (!two && on.left()) {
    x.block(96);
    const int now = x.pool.offline().last_block().wakes;
    wakes += static_cast<std::uint64_t>(now);
    two = now == 2;
    wd.tick();
  }
  CHECK(two);
  CHECK(x.pool.report().wakes == wakes);
}

// Claim: the instances of a process share one budget: while one instance's block holds workers, another's
// gets only what is left of it, reported as a short grant, and its samples are still right. Method: two live
// instances of three participants, one of them inside a block while the other renders, and a budget of which
// the test leaves them three workers. (So six real-time threads run at once, two hosts and four workers, on
// any machine: no test takes all of a machine's cores.)
TEST_CASE("worker pool: two instances share the process's budget", "[worker_pool][realtime][tsan]") {
  if (!realtime_granted() || up_to(3) < 3)
    SKIP("no real-time class, or too few performance cores for two pools");
  bdsm::pools::ProcessBudget& budget = bdsm::pools::process_budget();
  const int taken = budget.reserve(std::max(0, budget.total() - 3));
  Instance<HoldEngine> a;
  Instance<> b;
  a.settings = threads(3);
  b.settings = threads(3);
  AudioThread host_a(ThreadClass::realtime);
  AudioThread host_b(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("two instances", b);
  a.engine->unit_s = 4e-3;  // eight units: a's block lasts while b's run
  a.engine->worker_s = 4e-3;
  bool met = false;
  for (const TimeBound on(kPatienceS); !met && on.left();) {
    // Afresh each time: on a busy machine a rule may have taken the workers from one of them.
    a.prepare();
    b.prepare();
    host_a.run([&] { a.block(); });
    host_b.run([&] { b.block(); });
    REQUIRE((a.pool.poll() && b.pool.poll()));
    host_a.start([&] { a.blocks(3); });
    host_b.run([&] { b.blocks(20); });
    host_a.wait();
    met = b.pool.report().short_grants > 0;
    wd.tick();
  }
  budget.release(taken);
  CHECK(met);
  CHECK(b.same_as_serial());
  CHECK(budget.available() == budget.total());
}

// ===========================================================================================================
// The workers' workgroups (macOS)
// ===========================================================================================================

#if defined(__APPLE__)

namespace {

/// The stamps each block's facts carried, as worker 1 read them.
struct Stamps final : bdsm::pools::PoolObserver {
  static constexpr std::size_t kMost = 4096;
  std::array<bdsm::pools::BlockTiming, kMost> seen{};
  std::atomic<std::size_t> count{0};
  void attach(int /*participant*/) noexcept override {}
  void region_open(int participant, const bdsm::pools::BlockInfo& b) noexcept BDSM_NONBLOCKING override {
    const std::size_t i = count.load();
    if (participant != 1 || i >= kMost) return;
    seen[i] = b.timing;
    count.store(i + 1);
  }
  void region_close(int /*p*/, const bdsm::pools::BlockInfo& /*b*/) noexcept BDSM_NONBLOCKING override {}
  void note_park(int /*participant*/, std::uint64_t /*id*/) noexcept BDSM_NONBLOCKING override {}
  void note_wake(std::uint64_t /*id*/) noexcept BDSM_NONBLOCKING override {}
};

}  // namespace

// Claim: while the workers are in the private interval every block carries its stamps: its start, and the
// host's deadline, one block length after the host called; when a flood of events splits a host's block into
// several of the engine's, each has a start of its own, later than the last one's, and they share the
// deadline. The interval's driver starts it with them: none fails. A workgroup that the host delivers takes
// the workers out of the interval, and the stamps stop; a null sends them back. Method: a live host with
// blocks of one, two and four calls, and a real workgroup.
TEST_CASE("worker pool: each block's stamps drive the interval, and the host's workgroup ends that",
          "[worker_pool][workgroups][realtime][tsan]") {
  if (up_to(2) < 2) SKIP("too few performance cores for a pool");
  Stamps stamps;  // before the instance, whose worker writes to it
  Instance<> x;
  x.settings = threads(2);
  x.pool.realtime().set_observer(&stamps);
  AudioThread host(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("the stamps", x);
  x.prepare();
  host.run([&] { x.block(); });
  REQUIRE(x.pool.poll());
  CHECK(x.pool.report().groups.driver == 1);
  const double per_s = 1e9 * bdsm::pools::mach_timebase().denom / bdsm::pools::mach_timebase().numer;
  const auto length = static_cast<std::uint64_t>(480.0 / kFs * per_s);
  std::size_t checked = 0;
  const TimeBound on(kPatienceS);
  while (checked < 30 && on.left()) {
    for (const int parts : {1, 2, 4}) {
      std::size_t before = 0;
      std::uint64_t called = 0;
      std::uint64_t returned = 0;
      host.run([&] {
        // Worker 1 parked: it has written down every block before this one, and meets this one's start.
        (void)wait_until([&] { return bdsmtest::block_pool::all_parked(x.pool.realtime(), 1); }, kBoundS);
        before = stamps.count.load();
        called = mach_absolute_time();
        x.block(480, parts);
        returned = mach_absolute_time();
      });
      const std::size_t after = stamps.count.load();
      std::uint64_t last = 0;
      for (std::size_t i = before; i < after; ++i) {
        const bdsm::pools::BlockTiming& t = stamps.seen[i];
        // A part that begins after the deadline is stamped with it (the next case).
        CHECK((t.start_abs >= called && t.start_abs <= returned));
        CHECK((t.start_abs > last || t.start_abs == t.deadline_abs));
        CHECK(t.deadline_abs >= called + length);
        CHECK(t.deadline_abs <= returned + length);
        CHECK(t.deadline_abs == stamps.seen[before].deadline_abs);
        if (parts == 1) CHECK(t.deadline_abs - t.start_abs == length);  // from the host's call, to the tick
        last = t.start_abs;
        ++checked;
      }
      wd.tick();
    }
  }
  CHECK(checked >= 30);
  PoolReport r = x.pool.report();
  CHECK((r.groups.any && r.groups.in_interval == 1 && r.groups.in_host == 0));
  CHECK(r.groups.started >= 30);
  CHECK(r.groups.failures + r.groups.unstamped + r.groups.join_failures == 0);
  // The host delivers a workgroup: a real one, of this test's own.
  os_workgroup_interval_t own =
      AudioWorkIntervalCreate("BDSM test host", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
  REQUIRE(own != nullptr);
  // The worker moves at a block it wakes for, and on a busy machine it may sleep through several: so a block
  // at each look.
  const auto moved = [&](int bdsm::plugin::WorkgroupReport::* to) {
    return wait_until(
        [&] {
          host.run([&] { x.block(); });
          wd.tick();
          return x.pool.report().groups.*to == 1;
        },
        kPatienceS);
  };
  host.run([&] { x.pool.push(own); });
  CHECK(moved(&bdsm::plugin::WorkgroupReport::in_host));
  host.run([&] {
    (void)wait_until([&] { return bdsmtest::block_pool::all_parked(x.pool.realtime(), 1); }, kBoundS);
    stamps.count = 0;
    x.blocks(20);
  });
  for (std::size_t i = 0; i < stamps.count.load(); ++i) CHECK(stamps.seen[i].start_abs == 0);
  host.run([&] { x.pool.push(nullptr); });
  CHECK(moved(&bdsm::plugin::WorkgroupReport::in_interval));
  CHECK(x.pool.poll());
  r = x.pool.report();
  CHECK((r.groups.ring_changes == 2 && r.groups.ring_gave_up == 0 && r.groups.failures == 0));
  CHECK(x.same_as_serial());
  os_release(own);
}

// Claim: a flooded block that lasts longer than the host gave it keeps the workers' interval: its later
// parts, which start after the deadline, are stamped so that macOS takes them, however many there are.
// Method: host blocks of 1 ms in 2 and in 12 parts of 4 ms each; eight failures in a row would give the
// interval up.
TEST_CASE("worker pool: the parts of a block that is late already", "[worker_pool][workgroups][tsan]") {
  if (up_to(2) < 2) SKIP("too few performance cores for a pool");
  for (const int parts : {2, 12}) {
    INFO(parts << " parts");
    Instance<HoldEngine> x;
    x.settings = threads(2);
    AudioThread host(ThreadClass::realtime);
    bdsmtest::Watchdog wd = watch("a late block's parts", x);
    x.prepare(256);
    host.run([&] { x.block(256); });
    REQUIRE(x.pool.poll());
    x.engine->unit_s = 1e-3;  // eight units, two participants
    x.engine->worker_s = 1e-3;
    const TimeBound on(kPatienceS);
    const std::uint64_t before = x.pool.report().groups.started;
    while (x.pool.report().groups.started < before + static_cast<std::uint64_t>(parts) && on.left()) {
      host.run([&] { x.block(48, parts); });
      wd.tick();
    }
    x.engine->unit_s = 20e-6;
    x.engine->worker_s = 20e-6;
    host.run([&] { x.blocks(20, 256); });
    const bdsm::plugin::WorkgroupReport g = x.pool.report().groups;
    CHECK((g.started > before && g.failures == 0));
    CHECK((g.in_interval == 1 && !g.interval_out));
  }
}

// Claim: the instance lets go of what no worker needs: a poll releases a workgroup that they have left, and a
// release the interval, after its workers. Method: a workgroup delivered and taken away; the ring's own count
// of what it holds.
TEST_CASE("worker pool: the workgroups it lets go of", "[worker_pool][workgroups][tsan]") {
  Instance<> x;
  x.settings = test_mode(Test::realtime, 2);
  bdsmtest::Watchdog wd = watch("workgroups let go of", x);
  x.prepare();
  CHECK(x.pool.groups().interval().created());
  os_workgroup_interval_t own =
      AudioWorkIntervalCreate("BDSM test host", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
  REQUIRE(own != nullptr);
  const TimeBound on(kPatienceS);
  x.pool.push(own);
  while (x.pool.report().groups.in_host == 0 && on.left()) x.block();
  x.pool.push(nullptr);
  while (x.pool.report().groups.in_interval == 0 && on.left()) x.block();
  CHECK(x.pool.groups().ring().counts().in_use == 1);
  CHECK(x.pool.poll());
  CHECK(x.pool.groups().ring().counts().in_use == 0);
  x.pool.release();
  CHECK_FALSE(x.pool.groups().interval().created());
  os_release(own);
}

// Claim: until a caller is seen the workers have the period of the block length the host prepared for, up to
// the longest one the pools take; the test mode's keep it, as they have no caller to match; and ordinary
// workers have no interval. Method: the time constraints read from outside.
TEST_CASE("worker pool: the workers' own period", "[worker_pool][realtime][tsan]") {
  if (up_to(2) < 2) SKIP("too few performance cores for a pool");
  Instance<> x;
  bdsmtest::Watchdog wd = watch("the workers' period", x);
  const auto of_worker = [&] {
    return bdsm::pools::read_thread_class(x.pool.realtime().handle(1)).constraint;
  };
  for (const bool test : {false, true}) {
    x.settings = test ? test_mode(Test::realtime, 2) : threads(2);
    for (const int max_block : {64, 512, 48000 * 11}) {
      INFO((test ? "a test mode, " : "a live host, ") << max_block << " samples");
      x.prepare(max_block);
      REQUIRE(x.pool.report().workers == 1);
      const double period_s = std::min(max_block / kFs, bdsm::pools::kMaxPeriodS);
      CHECK(of_worker() == bdsm::pools::pending_time_constraint(period_s));
    }
  }
  x.settings = test_mode(Test::realtime_normal, 2);
  x.prepare();
  CHECK_FALSE(x.pool.groups().interval().created());
}

#endif

namespace {

/// Workgroups that hold nobody, and an interval that is recommended for two threads: every call WorkerPool
/// makes on Membership (membership.hpp), and the pool's own on WorkerGroups.
struct Narrow final : bdsm::pools::WorkerGroups {
  using Group = int;  ///< nothing a host could deliver
  struct Interval {
    [[nodiscard]] static int width() noexcept { return 2; }
  };
  /// Membership's report, each number another.
  struct Report {
    int in_interval = 3, in_host = 4, in_none = 5, width = 2, driver = 6;
    bool interval_out = true;
    std::uint64_t missed = 7, unstamped = 8;
    struct {
      std::uint64_t started = 9, start_failures = 10, finish_failures = 20, join_failures = 100;
    } interval;
    struct {
      std::uint64_t changes = 11, gave_up = 12, join_failures = 200;
    } ring;
  };
  static Status prepare(const char* /*name*/) noexcept { return Status::ok; }
  static Status release() noexcept { return Status::ok; }
  static int reclaim() noexcept { return 0; }
  static void push(const Group& /*group*/) noexcept BDSM_NONBLOCKING {}
  [[nodiscard]] static bool wants_stamps() noexcept BDSM_NONBLOCKING { return false; }
  [[nodiscard]] static Interval interval() noexcept { return {}; }
  [[nodiscard]] static Report report() noexcept { return {}; }
  void worker_started(int /*worker*/, bool /*realtime*/) noexcept override {}
  void workers_started(int /*workers*/) noexcept override {}
  void block_entry(int /*worker*/, const bdsm::pools::BlockInfo& /*block*/,
                   bool /*joins*/) noexcept BDSM_NONBLOCKING override {}
  void block_exit(int /*worker*/,
                  const bdsm::pools::BlockInfo& /*block*/) noexcept BDSM_NONBLOCKING override {}
  void worker_stopping(int /*worker*/) noexcept override {}
};

}  // namespace

// Claim: a block of the real-time pool has no more participants than macOS recommends threads for the
// workers' interval, and is counted; in a test mode the count stays, and the blocks are counted all the
// same. Method: an interval that recommends two, under a count of three.
TEST_CASE("worker pool: the interval's width caps the count", "[worker_pool][realtime][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (up_to(3) < 3) SKIP("too few performance cores for three participants");
  for (const bool test : {false, true}) {
    INFO((test ? "in a test mode" : "in production"));
    Instance<StubPiano, Narrow> x;
    x.settings = test ? test_mode(Test::realtime, 3) : threads(3);
    AudioThread host(ThreadClass::realtime);
    bdsmtest::Watchdog wd = watch("a narrow interval", x);
    x.prepare();
    host.run([&] { x.block(); });
    REQUIRE(x.pool.poll());
    const int want = test ? 3 : 2;
    CHECK(settled(x, host, 5, want) == want);
    PoolReport r = x.pool.report();
    CHECK((r.blocks >= 6 && r.narrowed == r.blocks && r.groups.width == 2));
    x.pool.prefer({Mode::count, 2});  // no more than the interval's: nothing to narrow, but in a test mode
    host.run([&] { x.block(); });
    const PoolReport now = x.pool.report();
    CHECK((now.blocks == r.blocks + 1 && now.narrowed == r.narrowed + (test ? 1U : 0U)));
    CHECK(x.same_as_serial());
  }
}

// Claim: the report has the workgroups' numbers, each in its place, under a plan whose workers are real time;
// under any other only the two counts of what the host delivered. Method: made-up numbers, in each test mode.
TEST_CASE("worker pool: the workgroups' numbers in the report", "[worker_pool][report][tsan]") {
  for (const Test mode : {Test::realtime, Test::offline, Test::realtime_normal}) {
    INFO(bdsm::plugin::name_of(mode));
    if (mode == Test::realtime && !realtime_granted()) continue;
    Instance<StubPiano, Narrow> x;
    x.settings = test_mode(mode, 2);
    bdsmtest::Watchdog wd = watch("made-up numbers", x);
    x.prepare();
    const bdsm::plugin::WorkgroupReport g = x.pool.report().groups;
    bdsm::plugin::WorkgroupReport want;
    if (mode == Test::realtime) {
      want.in_interval = 3;
      want.in_host = 4;
      want.in_none = 5;
      want.width = 2;
      want.driver = 6;
      want.interval_out = true;
      want.missed = 7;
      want.unstamped = 8;
      want.started = 9;
      want.failures = 30;
      want.join_failures = 100;
    }
    want.any = true;
    want.ring_changes = 11;
    want.ring_gave_up = 12;
    CHECK(g == want);
  }
}

// Claim: a warm interval is off: light blocks wake nobody for as long as they last. With a period of 80 ms
// set (the constant's other value) a light block in every 80 ms is followed by an empty one that one worker
// joins, which starts the interval: the first no sooner than that after the last block a worker joined, the
// last within the time set after the last shared one. None comes before anything was shared, for a caller
// that has no workers, while the workers are in the host's workgroup, or in a block that has woken a worker
// already; and the engine's own blocks are as without it. Method: an instrument that asks for every
// participant or for one: light blocks 1 ms apart, a loud one, light ones for 0.8 s, both ways; then light
// ones from an ordinary thread, light ones under a count of two, which wake a worker each, and light ones in
// a real workgroup. (A busy machine may bring too few of the empty blocks in a round, or their worker too
// late to be in them. So the round of a loud block and 0.8 s of light ones is played again until one had
// them, with an end; what must never happen is looked for in every round.)
TEST_CASE("worker pool: a warm interval costs one wake a period, and is off",
          "[worker_pool][realtime][tsan]") {
  STATIC_REQUIRE(bdsm::plugin::kWarmEveryS == 0.0);
#if !defined(__APPLE__)
  SKIP("the interval is macOS's");
#else
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (most_here() < 2) SKIP("too few performance cores for a pool");
  using Clock = std::chrono::steady_clock;
  const auto since = [](Clock::time_point t) {
    return std::chrono::duration<double>(Clock::now() - t).count();
  };
  constexpr double kEveryS = 0.08;
  constexpr double kForS = 0.4;
  for (const bool on : {false, true}) {
    INFO((on ? "kept warm" : "left to cool"));
    Instance<HoldEngine> x;
    if (on) x.pool.set_warm(kEveryS, kForS);
    AudioThread host(ThreadClass::realtime);
    bdsmtest::Watchdog wd = watch("a warm interval", x);
    x.engine->unit_s = 50e-6;  // a loud block lasts long enough for its workers to come
    x.prepare();
    REQUIRE(x.kind == PoolKind::realtime);
    x.engine->light = true;
    host.run([&] { x.block(); });
    REQUIRE(x.pool.poll());
    // Light blocks; when the first and the last of the empty ones came, from two moments.
    Clock::time_point loud_begins = Clock::now();
    Clock::time_point loud_ended = loud_begins;
    double first_s = 100.0;
    double last_s = 0.0;
    int played = 0;
    const auto light = [&](double seconds) {
      for (const auto from = Clock::now(); since(from) < seconds; ++played) {
        const double before_s = since(loud_ended);
        if (x.block() > 1) {
          first_s = std::min(first_s, since(loud_begins));
          last_s = std::max(last_s, before_s);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
    };
    host.run([&] { light(0.2); });
    CHECK(x.pool.report().wakes == 0);  // nothing shared yet
    // Rounds of a loud block, whose workers come, and light ones: one if the interval is left to cool, else
    // as many as it takes until one has had the empty blocks that the time allows, and their worker in time.
    bool seen = false;
    int rounds = 0;
    for (const TimeBound warm(kPatienceS); !seen && (rounds == 0 || warm.left()); ++rounds) {
      for (const TimeBound joined(kPatienceS); joined.left();) {
        x.engine->light = false;
        host.run([&] {
          loud_begins = Clock::now();
          x.block();
          loud_ended = Clock::now();
        });
        x.engine->light = true;
        if (x.pool.realtime().last_block().joined > 0) break;
      }
      const PoolReport before = x.pool.report();
      played = 0;
      first_s = 100.0;
      last_s = 0.0;
      host.run([&] { light(0.8); });
      wd.tick();
      const PoolReport after = x.pool.report();
      const std::uint64_t wakes = after.wakes - before.wakes;
      const std::uint64_t starts = after.groups.started - before.groups.started;
      INFO("round " << rounds << ": " << played << " blocks, " << wakes << " wakes, " << starts
                    << " starts, the first after " << first_s << " s, the last after " << last_s << " s");
      if (!on) {
        CHECK((wakes == 0 && starts == 0));
        seen = true;
      } else {
        CHECK(static_cast<double>(wakes) <= kForS / kEveryS + 1.0);
        if (wakes > 0) CHECK((first_s > kEveryS && last_s < kForS));
        seen = wakes >= 3 && starts >= 2;
      }
      CHECK(
          (after.blocks - before.blocks == static_cast<std::uint64_t>(played) && after.full == before.full));
    }
    INFO(rounds << " rounds of light blocks");
    CHECK(seen);
    // The wrong caller, just after a loud block of the right one.
    x.engine->light = false;
    host.run([&] { x.block(); });
    x.engine->light = true;
    x.block();
    REQUIRE(x.pool.poll());
    const PoolReport wrong = x.pool.report();
    CHECK(wrong.mismatch);
    light(0.2);
    CHECK(x.pool.report().wakes == wrong.wakes);
  }
  Instance<HoldEngine> x;
  x.settings = threads(2);
  x.pool.set_warm(kEveryS, kForS);
  x.engine->light = true;
  AudioThread host(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("a warm interval that is not wanted", x);
  x.prepare();
  host.run([&] { x.block(); });
  REQUIRE(x.pool.poll());
  const auto play = [&](int count) {
    for (int b = 0; b < count; ++b) {
      x.block();
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  };
  host.run([&] { play(200); });
  PoolReport r = x.pool.report();
  CHECK((r.wakes > 0 && r.wakes <= r.host_blocks));
  x.settings = ThreadSettings{};  // automatic: a light block has no worker
  os_workgroup_interval_t own =
      AudioWorkIntervalCreate("BDSM test host", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
  REQUIRE(own != nullptr);
  x.prepare();
  host.run([&] {
    x.pool.push(own);
    x.block();
  });
  REQUIRE(x.pool.poll());
  x.engine->light = false;
  for (const TimeBound on(kPatienceS); x.pool.report().groups.in_interval > 0 && on.left();) {
    host.run([&] { x.block(); });  // each worker moves at a block it wakes for
  }
  x.engine->light = true;
  r = x.pool.report();
  CHECK((r.groups.in_interval == 0 && r.groups.in_host == r.workers));
  host.run([&] { play(200); });
  CHECK(x.pool.report().wakes == r.wakes);
  os_release(own);
#endif
}

// ===========================================================================================================
// Late for good
// ===========================================================================================================

namespace {

/// An instrument whose job is a HoldJob: a worker can be held in the middle of a unit, and the others wait
/// for it inside the job. Its samples are zeros.
class StuckEngine final : public Engine {
 public:
  StuckEngine() noexcept : Engine(bdsm::engine::piano::kParams) {}
  template <bdsm::rt::WaitPolicy Wait>
  Status bind_executor(bdsm::rt::Executor& executor) noexcept {
    return job_ != nullptr ? job_->bind<Wait>(executor) : Status::not_ready;
  }
  /// The job, from a prepare with a pool on.
  [[nodiscard]] bdsmtest::rt_pool::HoldJob& job() noexcept { return *job_; }

 private:
  Status on_prepare(double /*fs*/, int /*max_block*/) noexcept override {
    job_.reset();
    if (executor() == nullptr) return Status::ok;
    job_ = std::make_unique<bdsmtest::rt_pool::HoldJob>(executor()->max_participants());
    return job_->init();
  }
  void on_reset() noexcept BDSM_NONBLOCKING override {}
  void on_midi(const bdsm::engine::MidiMessage& /*m*/) noexcept BDSM_NONBLOCKING override {}
  void on_param(int /*index*/, float /*value*/) noexcept BDSM_NONBLOCKING override {}
  void render(const float* /*in_l*/, const float* /*in_r*/, float* out_l, float* out_r,
              int n) noexcept BDSM_NONBLOCKING override {
    if (has_jobs()) (void)job_->run(n, block_participants());
    std::fill(out_l, out_l + n, 0.0F);
    std::fill(out_r, out_r + n, 0.0F);
  }
  [[nodiscard]] bool has_jobs() const noexcept BDSM_NONBLOCKING override {
    return job_ != nullptr && job_->bound();
  }

  std::unique_ptr<bdsmtest::rt_pool::HoldJob> job_;  ///< null: no pool
};

/// What a host's thread saw of the late watch in a row of blocks (played_on).
struct Watched {
  int with = 0;     ///< blocks begun while the workers were not away,
  int full = 0;     ///< of them, those with every participant of the first group
  int without = 0;  ///< blocks begun while they were,
  int let_in = 0;   ///< of them, those that a worker of either group was let into all the same
};
/// Blocks of `n` samples on the calling thread until the watch has found the host far behind `rows` times
/// since the prepare, and the workers are back; or for a time (then the counts tell).
template <class X>
Watched played_on(X& x, int n, std::uint64_t rows, int participants) {
  Watched w;
  const auto& watch = x.pool.late_watch();
  for (const TimeBound on(kPatienceS); (watch.found_late() < rows || watch.away()) && on.left();) {
    const bool away = watch.away();
    const int p = x.block(n);
    if (away) {
      ++w.without;
      if (p != 1 || x.allowed_ahead != 1) ++w.let_in;
    } else {
      ++w.with;
      if (p == participants) ++w.full;
    }
  }
  return w;
}

/// The late watch's values with everything five times as quick; and a full row is the next one after the last
/// however long it was in coming. On a machine whose cores others hold it may be long: the adaptive cap then
/// leaves the worker out of thousands of blocks, and to the watch each of them is a pause.
LateRules quick_late_rules() {
  LateRules r;
  r.late_s = 20e-3;
  r.pause_s = 1e-3;
  r.away_s = 2e-3;
  r.again_within_s = 1e6;
  r.most_away_s = 0.2;
  return r;
}

/// The common pause's values with everything fifty times as quick, but for the longest rest.
PauseRules quick_pauses() {
  PauseRules r;
  r.work_s = 20e-3;
  r.pause_s = 1e-3;
  r.rest_s = 1e-3;
  return r;
}

}  // namespace

// Claim: a host whose blocks are all late, one right after the other, loses the workers of both groups for a
// while each time that it has fallen far behind, each time for longer, and gets them back though the blocks
// are as late as ever; the samples are the serial ones all along. Late blocks with a pause after each, and
// blocks in time, never cost it a worker. The report has it. Method: the instrument of two_groups.hpp in the
// hands of a real-time thread that spends 0.3 ms in each block of one sample (21 us), under quick rules,
// until the watch has found four rows; then, under the watch's own rules, a hundred such blocks of 3 ms with
// 1 ms of sleep after each, and as many blocks of 512 samples. (A block that the machine itself holds up for
// a tenth of a second is a row alone. A shared machine may do that, so such blocks are counted.)
TEST_CASE("worker pool: late for good, both groups stay away for a while",
          "[worker_pool][realtime][late][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (up_to(2) < 2) SKIP("too few performance cores for a pool");
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no counter: no watch");
  Instance<bdsmtest::two_groups::TwoGroups> x;
  x.settings = threads(2);
  x.engine->wants_ahead = 1;
  x.pool.set_late_rules(quick_late_rules());
  AudioThread host(ThreadClass::realtime, 128.0 / kFs);
  bdsmtest::Watchdog wd = watch("late for good", x);
  x.prepare();
  const bool two = x.two;  // on a machine with cores for it
  host.run([&] { x.block(); });
  REQUIRE(x.pool.poll());
  // 1. Late for good.
  x.drag_s = 0.3e-3;
  Watched w;
  host.run([&] { w = played_on(x, 1, 4, 2); });
  wd.tick();
  const PoolReport r = x.pool.report();
  INFO(w.with << " blocks with the workers allowed (" << w.full << " with both participants), " << w.without
              << " without; " << bdsm::plugin::json_line(r));
  CHECK(r.too_late == 4);
  CHECK(std::abs(x.pool.late_watch().away_s() - 16e-3) < 1e-6);  // 2, 4, 8 and 16 ms
  CHECK((w.without > 0 && w.let_in == 0));
  CHECK(w.full > 0);
  const auto with = static_cast<std::uint64_t>(w.with);
  CHECK((r.wakes <= with && r.ahead_wakes <= with));
  if (two) CHECK((r.ahead_joined > 0 && r.ahead_joined + r.ahead_absent <= with));
  CHECK(x.same_as_serial());
  // 2. With pauses the workers stay: late blocks, and blocks in time.
  x.pool.set_late_rules(LateRules{});
  x.drag_s = 0.0;
  x.prepare();
  host.run([&] { x.block(); });
  REQUIRE(x.pool.poll());
  const std::uint64_t before = x.pool.report().too_late;
  std::uint64_t held_up = 0;  // blocks that took a twentieth of a second and more
  for (const bool late : {true, false}) {
    INFO((late ? "late blocks with pauses" : "blocks in time"));
    x.drag_s = late ? 3e-3 : 0.0;
    for (int k = 0; k < 100; ++k) {
      host.run([&] {
        const TimeBound soon(0.05);
        x.block(late ? 1 : 512);
        if (!soon.left()) ++held_up;
      });
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(x.pool.report().too_late <= before + held_up);
  }
  CHECK(x.pool.report().no_pause == 0);
  CHECK(settled(x, host, 1, 2, 512) == 2);
}

// Claim: when the workers of several instances have had no pause in common for a while, all of them stay
// away from the blocks until they have slept long enough at once, and come back; the instances may each be
// in time all along, so that their own late watches find nothing. With a pause after each block nobody is
// sent away. The samples are the serial ones. A block that a host never ended is taken back at the next
// prepare, since the others would wait for it. Method: one instance, and two that a real-time thread calls in
// turn, with blocks of 512 samples (10.7 ms) that take far less, one right after the other, under rules
// fifty times as quick, until there were three rests; then a hundred rounds with 1 ms of sleep after each;
// then a block begun and not ended. poll() looks after the class of the workers all along, as in the plug-in:
// a machine that stands still for a tenth of a second (a virtual one now and then) costs them that, and the
// blocks it stood still in are far too late for the late watch.
TEST_CASE("worker pool: no pause in common, and all instances' workers sleep for a moment",
          "[worker_pool][realtime][late][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (up_to(2) < 2) SKIP("too few performance cores for a pool");
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no counter: no pause");
  for (const std::size_t count : {std::size_t{1}, std::size_t{2}}) {
    INFO(count << (count == 1 ? " instance" : " instances in turn"));
    CommonPause common(bdsm::pools::counter_info().hz, quick_pauses());
    std::array<Instance<bdsmtest::two_groups::TwoGroups>, 2> all;
    AudioThread host(ThreadClass::realtime, 512.0 / kFs);
    bdsmtest::Watchdog wd = watch("no pause in common", all[0]);
    for (std::size_t i = 0; i < count; ++i) {
      all[i].settings = threads(2);
      all[i].engine->wants_ahead = 1;
      all[i].pool.set_common_pause(common);
      all[i].prepare();
      host.run([&] { all[i].block(); });
      REQUIRE(all[i].pool.poll());
    }
    std::array<int, 2> with{};            // blocks with two participants
    std::array<int, 2> without{};         // and with one, and no worker ahead
    std::array<std::uint64_t, 2> late{};  // and those that took longer than they play
    std::atomic<bool> over{false};
    host.start([&] {
      for (const TimeBound on(kPatienceS); on.left() && (common.rests() < 3 || with[count - 1] == 0);) {
        for (std::size_t i = 0; i < count; ++i) {
          const TimeBound due(512.0 / kFs);
          const int p = all[i].block(512);
          if (!due.left()) ++late[i];
          if (p == 2) ++with[i];
          if (p == 1 && all[i].allowed_ahead == 1) ++without[i];
        }
      }
      over = true;
    });
    while (!over) {
      for (std::size_t i = 0; i < count; ++i) (void)all[i].pool.poll();
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    host.wait();
    CHECK(common.busy() == 0);
    CHECK(common.rests() >= 3);
    std::uint64_t told = 0;
    for (std::size_t i = 0; i < count; ++i) {
      const PoolReport r = all[i].pool.report();
      INFO("instance " << i << ": " << with[i] << " blocks with workers, " << without[i] << " without; "
                       << bdsm::plugin::json_line(r));
      CHECK(with[i] > 0);
      CHECK(without[i] >= static_cast<int>(r.no_pause));
      if (kSlow == 1.0) CHECK(r.too_late <= late[i]);
      CHECK(all[i].same_as_serial());
      told += r.no_pause;
    }
    // Each instance that asked while they rested counts it once. If a block of the other's took so long that
    // the next rest was due behind it, this one has not asked in between and takes the two for one.
    CHECK(told + late[0] + late[1] >= common.rests());
    const std::uint64_t rests = common.rests();
    std::uint64_t stretches = 0;  // rounds as long as the rules let anybody work without a pause
    for (int k = 0; k < 100; ++k) {
      host.run([&] {
        const TimeBound stretch(quick_pauses().work_s);
        for (std::size_t i = 0; i < count; ++i) all[i].block(512);
        if (!stretch.left()) ++stretches;
      });
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(common.rests() <= rests + stretches);
    // The block that does not end, once the rules allow a worker. They look at blocks that do end: so a whole
    // one goes before each try.
    for (const TimeBound on(kPatienceS); common.busy() == 0 && on.left();) {
      (void)all[0].pool.poll();
      host.run([&] {
        all[0].block(512);
        all[0].pool.begin_block(512, false);
        (void)all[0].pool.next();
      });
    }
    CHECK(common.busy() == 1);
    all[0].prepare();
    CHECK(common.busy() == 0);
  }
}

// Claim: two instances that one host thread calls in turn, both late for good, lose their workers by their
// own late watches: the workers of each sleep while the other's block runs, and that is no pause for the
// machine. The samples are the serial ones. Method: two of the instruments above in the hands of a real-time
// thread that spends 0.3 ms in each block of one sample (21 us), one right after the other, under quick
// rules, until each watch has found its host far behind twice.
TEST_CASE("worker pool: two instances late in turn, and each loses its workers",
          "[worker_pool][realtime][late][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (up_to(2) < 2) SKIP("too few performance cores for a pool");
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no counter: no watch");
  CommonPause common(bdsm::pools::counter_info().hz);
  std::array<Instance<bdsmtest::two_groups::TwoGroups>, 2> all;
  AudioThread host(ThreadClass::realtime, 128.0 / kFs);
  bdsmtest::Watchdog wd = watch("two instances late in turn", all[0]);
  for (auto& x : all) {
    x.settings = threads(2);
    x.engine->wants_ahead = 1;
    x.pool.set_late_rules(quick_late_rules());
    x.pool.set_common_pause(common);
    x.prepare();
    host.run([&] { x.block(); });
    REQUIRE(x.pool.poll());
    x.drag_s = 0.3e-3;
  }
  host.run([&] {
    const auto found = [&](std::size_t i) { return all[i].pool.late_watch().found_late(); };
    for (const TimeBound on(kPatienceS); std::min(found(0), found(1)) < 2 && on.left();) {
      for (auto& x : all) x.block(1);
    }
  });
  CHECK(common.busy() == 0);
  for (std::size_t i = 0; i < all.size(); ++i) {
    const PoolReport r = all[i].pool.report();
    INFO("instance " << i << ": " << bdsm::plugin::json_line(r));
    CHECK(r.too_late >= 2);
    CHECK((r.wakes > 0 && r.wakes < r.host_blocks));
    CHECK(all[i].same_as_serial());
  }
}

// Claim: in a test mode the late watch is only counted, and the common pause is neither asked nor told; an
// offline pool, whose workers are ordinary threads, has nothing to do with either. Method: as above, late
// blocks for a third of a second in each, all of them at the mode's count; the common pause is one that
// would be due after a millisecond.
TEST_CASE("worker pool: late for good in a test mode, and in a render", "[worker_pool][late][tsan]") {
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no counter: no watch");
  for (const Test mode : {Test::realtime_normal, Test::offline}) {
    INFO(bdsm::plugin::name_of(mode));
    PauseRules eager;
    eager.work_s = 1e-3;
    CommonPause common(bdsm::pools::counter_info().hz, eager);
    Instance<> x;
    x.settings = test_mode(mode, 2);
    x.pool.set_late_rules(LateRules{});
    x.pool.set_common_pause(common);
    bdsmtest::Watchdog wd = watch("late in a test mode", x);
    x.prepare();
    x.drag_s = 0.3e-3;
    int blocks = 0;
    int fewer = 0;
    for (const TimeBound on(0.3); on.left(); ++blocks) fewer += x.block(1) == 2 ? 0 : 1;
    CHECK(fewer == 0);
    const PoolReport r = x.pool.report();
    INFO(blocks << " blocks; " << bdsm::plugin::json_line(r));
    CHECK((mode == Test::offline ? r.too_late == 0 : r.too_late >= 2));
    CHECK((r.no_pause == 0 && common.rests() == 0));
    CHECK(x.same_as_serial());
  }
}

// Claim: a block that does not end costs the workers that wait in it their class, in production and in the
// real-time test mode: the report says so while it lasts, and poll() gives them nothing yet. Once the block
// is over a poll gives the class back, and they are in the blocks again, on macOS in their workgroup as
// before. Method: a worker held in a unit until another one has given up (the bound: the prepare's block
// length and a tenth of a second), polls all the while.
TEST_CASE("worker pool: a block that does not end, and the class given back",
          "[worker_pool][realtime][late][tsan]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (up_to(3) < 3) SKIP("fewer than two workers: none would wait for the held one");
  for (const bool test : {false, true}) {
    INFO((test ? "in the real-time test mode" : "in production"));
    HoldPoint point;
    Instance<StuckEngine> x;
    x.settings = test ? test_mode(Test::realtime, 3) : threads(3);
    AudioThread host(ThreadClass::realtime);
    bdsmtest::Watchdog wd = watch("a block that does not end", x);
    x.prepare();
    host.run([&] { x.block(); });
    REQUIRE(x.pool.poll());
    REQUIRE(x.pool.report().ready == 2);
    const PoolReport before = x.pool.report();
    bdsmtest::rt_pool::HoldJob& job = x.engine->job();
    bdsmtest::rt_pool::HoldJob::Config held;
    held.hold_samples = 1;
    held.point = &point;
    // A worker that finds the block too old as it comes only parks: then once more, five times at most.
    bool out = false;
    for (int k = 0; k < 5 && !out; ++k) {
      job.set(held);
      point.arm();
      const int holds = job.row_holds();
      host.start([&] {
        for (const TimeBound on(kPatienceS); job.row_holds() == holds && on.left();) x.block();
      });
      REQUIRE(wait_until([&] { return point.is_holding(); }, kPatienceS));
      out = wait_until([&] { return x.pool.report().out_of_class > 0; }, 0.5 * kSlow);
      if (out) {
        CHECK(x.pool.poll());  // the block still lasts: nothing for them
        const PoolReport r = x.pool.report();
        CHECK((r.out_of_class == 1 && r.ready == 1 && r.realtime_workers == 1));
      }
      point.release();
      host.wait();
      job.set(bdsmtest::rt_pool::HoldJob::Config{});
      wd.tick();
    }
    CHECK(out);
    // poll() gives the class back as soon as a worker is out of the lost job. The worker counts what it did a
    // little later, when it leaves the block; as an ordinary thread it may have to wait for a core first.
    CHECK(wait_until(
        [&] {
          (void)x.pool.poll();
          const PoolReport r = x.pool.report();
          return r.out_of_class == 0 && r.gave_up > 0;
        },
        kPatienceS));
    const PoolReport after = x.pool.report();
    CHECK((after.ready == 2 && after.realtime_workers == 2 && after.gave_up >= 1));
    CHECK(bdsm::plugin::news(before, after).find("gave up their real-time class") != std::string::npos);
    CHECK(settled(x, host, 1, 3) == 3);
#if defined(__APPLE__)
    if (!test) CHECK(x.pool.report().groups.any);
    if (x.pool.report().groups.any) CHECK(x.pool.report().groups.in_interval == 2);
#endif
  }
}

// ===========================================================================================================
// A random life
// ===========================================================================================================

// Claim: an instance that is prepared, released, played, watched and told other things in any order never
// hangs and always renders the serial samples, with the three threads of worker_pool.hpp's overview at it at
// once. Method: for a few seconds a message thread polls, reports and now and then changes the user's choice,
// without a pause, while on random draws this thread, or the host's, prepares (the preference, the test mode,
// live or to a file), releases and delivers workgroups (macOS), and the host's (a real-time one or an
// ordinary one) plays.
TEST_CASE("worker pool: a random life", "[worker_pool][fuzz][tsan]") {
  const char* const env = std::getenv("BDSM_POOL_FUZZ_S");
  const double seconds = env != nullptr ? std::atof(env) : 2.0;
  const TimeBound on(seconds);
  std::mt19937 rng(20261222);
  const auto draw = [&rng](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
  const Folder folder;
  PauseRules often;  // a common pause that is due often
  often.work_s = 5e-3;
  often.pause_s = 1e-3;
  often.rest_s = 0.2e-3;
  often.most_rest_s = 2e-3;
  CommonPause eager_pause(bdsm::pools::counter_info().hz, often);
  Instance<> x;
  AudioThread ordinary(ThreadClass::interactive);
  std::unique_ptr<AudioThread> live;
  if (realtime_granted()) live = std::make_unique<AudioThread>(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("a random life", x);
#if defined(__APPLE__)
  std::array<os_workgroup_interval_t, 3> own{};
  for (auto& g : own) g = AudioWorkIntervalCreate("BDSM test host", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
  const auto deliver = [&](std::uint32_t a, std::uint32_t b) {
    x.pool.push(a % 3 == 0 ? nullptr : own[b % own.size()]);
  };
#endif
  std::atomic<bool> running{true};
  std::atomic<int> polls{0};
  std::thread message([&] {
    std::mt19937 choices(3);
    for (PoolReport told; running.load(); ++polls) {
      (void)x.pool.poll();
      const PoolReport now = x.pool.report();
      (void)bdsm::plugin::news(told, now);
      (void)x.pool.complaint();
      told = now;
      if (choices() % 8 == 0) {                         // last, so that a prepare may come right after it
        const int n = static_cast<int>(choices() % 5);  // off, 2 to 4, or auto
        x.pool.prefer(n == 0 ? ThreadPreference{} : threads(n).threads);
      }
      std::this_thread::sleep_for(std::chrono::microseconds(50));
    }
  });
  int rounds = 0;
  int shared = 0;
  bool same = true;
  while (same && on.left()) {
    ++rounds;
    AudioThread& host = live && draw(2) == 0 ? *live : ordinary;
    x.offline = draw(4) == 0;
    switch (draw(6)) {
      case 0:
        x.settings = threads(1);
        break;
      case 1:
        x.settings = ThreadSettings{};
        break;
      case 2: {
        const int n = 1 + draw(std::min(4, bdsmtest::rt_pool::rt_participants(4)));
        const Test mode = draw(2) == 0 ? Test::offline : Test::realtime_normal;
        x.settings = test_mode(live && draw(2) == 0 ? Test::realtime : mode, n);
        break;
      }
      default:
        x.settings = threads(2 + draw(3));
    }
    if (draw(2) == 0) x.settings.report_dir = folder.path;
    if (draw(3) == 0) {  // a late watch that acts often
      LateRules eager;
      eager.late_s = 1e-3;
      eager.away_s = 0.2e-3;
      eager.most_away_s = 2e-3;
      x.pool.set_late_rules(eager);
    } else {
      x.pool.set_late_rules(draw(2) == 0 ? LateRules{} : no_late_rules());
    }
    x.pool.set_common_pause(draw(3) == 0   ? eager_pause
                            : draw(2) == 0 ? bdsm::pools::common_pause()
                                           : x.never);
    x.drag_s = draw(4) == 0 ? 0.2e-3 : 0.0;
    if (draw(8) == 0) x.pool.release();
#if defined(__APPLE__)
    if (draw(8) == 0) deliver(rng(), rng());  // a host may, while no audio runs
#endif
    if (draw(4) == 0) {
      host.run([&] { x.prepare(1 << (5 + draw(6))); });
    } else {
      x.prepare(1 << (5 + draw(6)));
    }
    const int blocks = draw(kTsan ? 40 : 150);
    const std::uint32_t seed = static_cast<std::uint32_t>(rng());
    host.run([&] {
      std::mt19937 mine(seed);
      for (int b = 0; b < blocks; ++b) {
#if defined(__APPLE__)
        if (mine() % 40 == 0) {
          const std::uint32_t a = mine();
          deliver(a, mine());
        }
#endif
        if (x.block(static_cast<int>(mine() % 600), 1 + static_cast<int>(mine() % 3)) > 1) ++shared;
      }
    });
    same = x.same_as_serial() && x.engine->refused_blocks() == 0;
    wd.tick();
  }
  running = false;
  message.join();
  REQUIRE(same);
  WARN(rounds << " rounds, " << shared << " blocks shared, " << polls.load() << " polls; "
              << bdsm::plugin::json_line(x.pool.report()));
  CHECK(shared > 0);
  x.pool.release();
#if defined(__APPLE__)
  for (auto& g : own) os_release(g);
#endif
}
