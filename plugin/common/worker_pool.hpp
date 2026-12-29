#pragma once
// -- Plugin / Worker pool: the threads of one plug-in instance, from prepare to release --------------------
// OBJECT:    WorkerPool<Groups>, what an instance runs its engine's jobs on: a real-time pool and an offline
//            one (pools/), of which at most one is in use, and beside each a second one for work that is done
//            ahead; the choice between them at each prepare; the participants each block may have; the user's
//            choice of them, which may change while blocks run; the watch over the calling thread's
//            scheduling class, and the one over blocks that are late for good; a keeper for the instrument's
//            memory and the plug-in's code; and a report of all of it. PoolReport, that report; NoGroups, the
//            workgroups of a system that has none.
// INVARIANT: a choice made here never changes a sample, only who computes it and when; the real-time workers
//            share a block only with a caller of their class, and the offline ones with an ordinary caller,
//            as poll() last saw it (a test mode breaks this on purpose); the real-time workers of both groups
//            stay asleep for a while when their host has fallen far behind, and for a moment when those of
//            the whole process have had no pause in common for a second (neither in a test mode), and no
//            worker holds a core in its class in a block that does not end; a prepare on a real-time thread
//            makes and stops no thread (but in a test mode), and waits at most for a worker on its way out of
//            the last job; begin_block, next, done, used, end_block and push make no system call, take no
//            lock and allocate nothing; the pools and the keeper live as long as the instance, so an engine
//            that is bound to the one and lends to the other never outlives them.
// ENFORCED:  test: test_worker_pool.cpp (each choice at prepare, the caps block by block, the class pending,
//            matched, wrong and changing, blocks that are late for good, instances that leave each other no
//            pause and a block that does not end, the prepare on a real-time thread, the test mode, the
//            keeper, the reports, a random life), under ThreadSanitizer and RealtimeSanitizer too;
//            tests/plugin's pool cases (the same inside the processor) and test_plugin_grand.cpp's "... its
//            memory is kept in place"; static: the audio thread's calls are BDSM_NONBLOCKING, by
//            -Werror=function-effects in those tests; convention: declared before the engine it serves.
// SEE:       ADR-0003 5.4 to 5.6 and 5.2's P6 note (the rules built here); thread_settings.hpp (the
//            preference, the test mode and plan_for); engine.hpp (set_participants, prepare's executor);
//            pools/: block_pool.hpp, participation.hpp, late_watch.hpp, caller_class.hpp, membership.hpp,
//            page_rounds.hpp (the keeper);
//            engine_processor.hpp (its owner in a plug-in); scripts/check_pool_report.py (reads the reports).
//
// An instance's threads. The host calls a plug-in from a thread of its own; everything else here is ours: up
// to seven workers, made at prepare, parked between blocks, stopped at release, and one ordinary thread that
// looks after the memory (below: memory that rests). Three others meet in this class:
//
//   the preparing thread    prepare(), release(): usually the message thread, never while a block runs
//   the audio thread        begin_block(), next(), done(), used(), end_block(), push(): the host's, a
//                           different one at any block
//   the message thread      poll(), prefer(), report(): a timer's, 50 times a second until it has seen a
//                           caller, then 2
//
// The first and the third share a lock, since a host may prepare on a thread of its own while the timer runs.
// The audio thread takes none: what it reads of theirs is atomic, or was written before its first block.
//
// A prepare, in order:
//
//   1  on a real-time thread: no pool, the engine serial, nothing else (below)
//   2  the settings read, and the plan: which pool, how many participants (plan_for)
//   3  that pool's workers stopped and started again, for this block length: a thread's period is declared
//      anew, and a worker never changes class; the second group's likewise, if the instrument has work for
//      one
//   4  the binary's code pages read, so that the first block finds them in memory, and for a live host put
//      into the keeper's hands (below: memory that rests)
//   5  the engine prepared for the pool, and its jobs bound to it (the caller's function)
//   6  the other pool's workers stopped: only now is no job bound to it any more
//
// A prepare on a real-time thread. JUCE's AU wrapper may prepare an instance from its reset(), on the render
// thread. Making threads, reading files and waiting there would break the render thread's promise, so such a
// prepare gives the engine no executor: it runs on that thread alone until the next prepare on an ordinary
// one. The workers sleep on meanwhile. The engine's own prepare still runs there, although engine.hpp asks
// for another thread: the host wants sound from the next block on, and has left no other moment for it.
//
// How many participants a block gets. next() takes the smallest of:
//
//   the user's             the preference, or this machine's automatic number: the plan's, or what prefer()
//                          has made of it since
//   the interval's width   what macOS recommends for the workers' workgroup
//   the stall detector's   1 for a while after the audio thread waited too long for a worker
//   the adaptive cap's     fewer, while workers come late or not at all (both: participation.hpp); but
//                          neither goes below what the instrument needs (next paragraph)
//   the late watch's       1 while it keeps the workers away (below: late for good)
//   the common pause's     1 while all workers of the process rest (likewise)
//   the ready workers'     one more than the highest-numbered one in the caller's class
//
// and 1 if the pool in use is not the one for this caller, or if the host has turned to a render to a file,
// or back, without a prepare. Under "auto" the engine then takes fewer for a light block (engine.hpp: threads
// on demand); a count the user set is taken as it is.
//
// An instrument that needs its threads (Engine::threads_needed). The two rules above lose a block or two to a
// worker that was held up, and then send the workers away for a while, since a caller alone is sure to have
// its core. That is right for an instrument that the caller can play alone. The piano on the live board takes
// five times as long as there is when the caller plays it alone: every block of the hold, a fifth of a second
// at first and up to 44, would be late instead of the one. So the rules lower its count to what it needs and
// no further. Where that is all it has, as for this piano on an M2 Pro, a worker that was held up costs its
// one block and nothing else. An instrument that needs five and goes best with six (Engine::threads_best())
// plays on with five until the rules have let go of it. The two rules that look after the machine (below:
// late for good) know no such floor.
//
// The user's choice, read live (thread_settings.hpp: threads_read). prefer() takes a new one while blocks
// run: it is one word that the audio thread reads at each block, so it holds from the next block on. It makes
// and stops no worker. A choice below the workers made leaves some of them asleep; one above them gets all
// there are, and the rest at the next prepare, which plans anew.
//
// The second group of threads (engine.hpp: work ahead). It is another pool of the same kind, with workers and
// a private interval of its own, on the cores that the first group leaves (plan_for). Whatever is said of the
// workers' class, of the host's workgroup and of the interval's stamps holds for it too. Only its count is
// simpler: all its ready workers, or none where the pool in use is not the one for this caller, where the
// host has turned to a render without a prepare, and while the late watch or the common pause keeps the
// workers away. The stall detector and the adaptive cap do not judge it. They ask who came to a block, and a
// worker that is still busy with the last block's rounds counts as absent although it does its work. Nor
// would it help to send such workers away for the sound's sake: what they do not do the audio thread has to.
//
// The caller's class (ADR-0003 5.6). Participants wait for one another by spinning, so a worker of a lower
// class than its caller would hold it up, and one of a higher class could starve it. The real-time pool's
// workers therefore start "pending", admitted to no block, until poll() has seen who calls: the audio thread
// leaves its name in a slot at each block (caller_class.hpp), and poll() asks the system about it.
//
//   the caller is      in the real-time pool                       in the offline pool
//   real time          its class goes to the workers, once and     wrong: one participant, and the next
//                      whenever it changes                         prepare takes the real-time pool (but
//                                                                  not for a render to a file)
//   ordinary           wrong: one participant, and the next        right
//                      prepare takes the offline pool
//
// So the first blocks on the real-time pool run on the caller alone, with the same samples, and so do all of
// them in a host that never runs its message loop: the safe side. The offline pool's workers, which may sleep
// in a block and so take no core from anybody, are there from the first block. Between two polls a host may
// change its caller unseen: for half a second at most the workers then have the last one's class.
//
// Late for good. The workers spin in a block and sleep between blocks. A host whose blocks are late has no
// time between them: it calls again at once, and the workers spin on, each on a core of its own at the
// highest priority there is, while threads that the machine cannot do without may wait for a core
// (thread_class.hpp: what this did to a Mac). So three rules look after the machine:
//
//   who looks, and when                 at what                            what follows
//   the common pause (late_watch.hpp)   a second in which the real-time    no worker in a block of any
//   before each of the engine's         workers of the whole process had   instance until all have slept for
//   blocks                              no pause in common                 10 ms at once
//   the late watch (late_watch.hpp)     this host a tenth of a second      none of this instance's in a block
//   after each of the host's blocks     behind, by late blocks without     for 10 ms at first, and up to a
//                                       such a pause between them          second if it goes on
//   each worker (block_pool.hpp)        its block, a tenth of a second     it gives its class up, waits on as
//   while it waits in a job             later than due                     an ordinary thread, and is in no
//                                                                          block until poll() has given it
//                                                                          its class again after that block
//
// While the workers are away the audio thread plays alone, the same samples, only later. The first two are
// asked between blocks and so need the end of one, which the third does not. A small overload meets the first
// alone, and keeps its workers for 100 of 101 ms: without them it would be a large one. A render's workers,
// the offline pool's, are ordinary threads that sleep while they wait: none of this is for them.
//
// The workers' workgroup (macOS). At each prepare the workers go into a private interval; a host's workgroup,
// if one comes (push), takes them from it (membership.hpp). While they are in the interval each block needs
// its start and its deadline, which next() stamps: the deadline is the host's, one block length after it
// called, also when a flood of events splits its block into several of the engine's. (A part that starts
// after that deadline is stamped with the deadline: macOS refuses an interval that starts after its end.)
//
// A warm interval (kWarmEveryS, off). macOS lets a driven interval cool down: after 100 ms without a block
// that a worker joins, the workers begin the next one on efficiency cores. Threads on demand gives light
// blocks no worker, so a loud chord after a silence begins like that, and on a quiet machine its first
// block may run slowly to its end: with a load like the piano's 10 of 25 such blocks took 1.4 ms instead of
// 1.0, and 2 of 25 with the interval kept warm (M2 Pro: docs/PROGRESS.md, P6.5's entry). One block for one
// worker in every 80 ms keeps it so. It must be a block of its own, with no work in it: a light block of
// the engine's is over before the worker that it woke has arrived, and only a block that the driver joins
// starts the interval. So done() opens an empty one and holds it until the worker is in, 10 to 20 us as a
// rule and kWarmHoldS at most, up to kWarmForS after the last block that shared its work. But it is a wake
// in silence, which ADR-0003 5.5 rules out: it is off until the real piano shows whether it is worth one.
//
// Memory that rests. macOS takes pages away that nobody has read for a while, and whoever strikes a key after
// half a minute's rest would wait until its pages are back (rt/memory_keeper.hpp). So there is a keeper here,
// memory_keeper(): an ordinary thread that reads one byte of every page of what it is given, every four
// seconds (page_rounds.hpp). The processor hands it to its engine for as long as a host plays live, and the
// engine puts its memory into its hands; step 4 above does so with the plug-in's own code, which rests as
// well. It is here because it has to stay as long as the pools do: an engine takes its memory back as it
// goes.
//
// The test mode (thread_settings.hpp). Every block gets the count the mode names, and nothing here lowers it.
// What would have is still counted: the wrong caller, the host's change of mind, a prepare on a real-time
// thread (which takes all six steps here, once the mode is known) and, on the real-time pool, the stall
// detector, the adaptive cap, the late watch, the interval's width and the process's budget. Threads on
// demand is not: under an exact count the engine does not ask the instrument (engine.hpp). Nor is the common
// pause, which is neither asked nor told of these blocks: it would send other instances' workers to sleep.
// The real-time workers get the class they declared themselves, since the caller may have none to give. What
// they do by themselves they do here too: in a block that does not end they give the class up, and poll()
// gives it back.
//
// The report. Everything here that lowers a block's participants does it silently, by design; so all of it
// is counted. A span is what runs between one full prepare and the next, or the release; a prepare on a
// real-time thread ends none. With a report folder set, each span that ran a block leaves one line of JSON in
// it, which scripts/check_pool_report.py reads: it shows whether a validator's run had threads at all.
//
// Not here: the settings' file, the timer and JUCE's workgroups (engine_processor.cpp,
// juce_workgroup_traits.hpp); the jobs (the instrument's).

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>
#include <type_traits>
#include <unistd.h>
#include <utility>

#if defined(__APPLE__)
#include <mach/mach_time.h>
#endif

#include "bdsm/config.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/caller_class.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/late_watch.hpp"
#include "bdsm/pools/page_rounds.hpp"
#include "bdsm/pools/page_touch.hpp"
#include "bdsm/pools/participation.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/pools/topology.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/memory_keeper.hpp"

#include "thread_settings.hpp"

namespace bdsm::plugin {

/// The warm interval's period (the overview) [s]: 0 is off, as ADR-0003 5.5 has it. 0.08 would keep it warm.
inline constexpr double kWarmEveryS = 0.0;
/// For how long after the last block that shared its work [s].
inline constexpr double kWarmForS = 10.0;
/// How long the block that keeps it warm waits for its worker, at most [s].
inline constexpr double kWarmHoldS = 50e-6;
/// That block's id, which no block of an engine's has.
inline constexpr std::uint64_t kWarmBlock = ~std::uint64_t{0};

// ===========================================================================================================
// The report
// ===========================================================================================================

/// The workers' workgroups now, and what they did since the last prepare (macOS; zeros elsewhere):
/// membership.hpp's GroupsReport, flattened for a report that every system can make. The two ring counts run
/// since the instance was made.
struct WorkgroupReport {
  bool any = false;                 ///< this system has workgroups
  int in_interval = 0;              ///< workers in the private interval now
  int in_host = 0;                  ///< sent into the host's; whether they got in, JUCE does not say
  int in_none = 0;                  ///< in none
  int width = 0;                    ///< the threads macOS recommends for the interval; 0: unknown
  int driver = 0;                   ///< the worker that drives it; 0: none
  bool interval_out = false;        ///< the interval was given up
  std::uint64_t started = 0;        ///< blocks run inside the interval
  std::uint64_t failures = 0;       ///< starts and finishes that failed
  std::uint64_t missed = 0;         ///< blocks its driver was not in
  std::uint64_t unstamped = 0;      ///< blocks that came without stamps
  std::uint64_t ring_changes = 0;   ///< workgroups the host delivered
  std::uint64_t ring_gave_up = 0;   ///< times the ring gave up on them
  std::uint64_t join_failures = 0;  ///< joins refused: the interval's (JUCE hides the host's)
  bool operator==(const WorkgroupReport&) const = default;
};

/// An instance's threads, as they are and since the last prepare (the overview's report). A plain value.
struct PoolReport {
  std::string format;  ///< the plug-in format, as the front end names it
  PoolPlan plan{};     ///< the plan in force, the last prepare's
  int allowed = 1;     ///< participants a block may have by the user's choice: the plan's, or prefer()'s
  int wanted = 1;      ///< and those that a prepare would plan for by the same choice
  std::uint64_t changes = 0;                   ///< choices that prefer() took, ever
  TestPool::Mode test = TestPool::Mode::none;  ///< the test mode, if one is set
  bool rendering = false;                      ///< the host prepared for a render to a file
  bool refused = false;          ///< the engine refused the prepare or the pool: no pool, whatever the plan
  int workers = 0;               ///< workers running
  int ready = 0;                 ///< of them, those a block may admit
  int realtime_workers = 0;      ///< of them, those the system runs as real time, asked now
  int class_failed = 0;          ///< of them, those whose class call failed
  int out_of_class = 0;          ///< of both groups', those that gave their class up and have not got it back
  bool pending = false;          ///< the workers wait for the caller's class
  bool unmatched = false;        ///< the real-time class was refused altogether
  bool caller_seen = false;      ///< poll() has read a caller's class since the prepare
  bool caller_realtime = false;  ///< and that caller was real time
  bool mismatch = false;         ///< the pool in use is not the one for this caller
  bool serial = false;           ///< the engine has no pool: by the plan, or by where it was prepared
  std::uint64_t mismatches = 0;  ///< spans in which a mismatch was seen, ever
  std::uint64_t prepares = 0;    ///< prepares, ever
  std::uint64_t realtime_prepares = 0;  ///< of them, those on a real-time thread: without a pool, but in a
                                        ///< test mode
  std::uint64_t lost_lines = 0;         ///< spans whose line could not be written, ever
  std::size_t pages = 0;                ///< pages of the binary read at the last prepare
  pools::RoundsReport kept{};           ///< the memory that is kept in place now, and the rounds that do it
  std::uint64_t host_blocks = 0;        ///< the host's blocks since the prepare, but for empty ones
  std::uint64_t blocks = 0;             ///< blocks of the engine on the pool, one or more per host block
  std::uint64_t full = 0;          ///< of them, those opened for all the plan's participants, whoever came
  std::uint64_t together = 0;      ///< of those, the ones every worker joined
  std::uint64_t absent = 0;        ///< workers admitted to a block that did not come, added up
  std::uint64_t late = 0;          ///< blocks whose last worker came late (participation.hpp)
  std::uint64_t rested = 0;        ///< workers that sat a block out to rest, added up
  std::uint64_t wakes = 0;         ///< wakes by the audio thread
  std::uint64_t turned = 0;        ///< host blocks after it turned to a render, or back, without a prepare
  std::uint64_t narrowed = 0;      ///< blocks for which macOS recommends fewer threads than are allowed
  std::uint64_t short_grants = 0;  ///< blocks for which the process's budget had too few workers
  std::uint64_t stalls = 0;        ///< the stall detector's firings
  std::uint64_t lowered = 0;       ///< the adaptive cap's steps down
  std::uint64_t raised = 0;        ///< and up
  std::uint64_t too_late = 0;      ///< the late watch sent the workers away: the host was far behind
  std::uint64_t no_pause = 0;      ///< and the common pause for a moment, with those of all instances
  std::uint64_t gave_up = 0;       ///< workers, of both groups, that gave their class up in a block that did
                                   ///< not end, added up
  // The second group (the overview): its workers, and what its blocks saw. A worker that is still at the last
  // block's work as the next one comes and goes counts as absent.
  int ahead_workers = 0;           ///< workers running
  int ahead_ready = 0;             ///< of them, those a block may admit
  int ahead_realtime = 0;          ///< of them, those the system runs as real time, asked now
  std::uint64_t ahead_blocks = 0;  ///< blocks opened there
  std::uint64_t ahead_joined = 0;  ///< workers that came to one, added up
  std::uint64_t ahead_absent = 0;  ///< and that did not
  std::uint64_t ahead_wakes = 0;   ///< wakes by the audio thread
  /// One worker's part. A worker that comes just as its block ends counts it as joined, and the caller as
  /// absent.
  struct Worker {
    std::uint64_t joins = 0;  ///< blocks joined
    std::uint64_t jobs = 0;   ///< jobs entered
    std::uint64_t units = 0;  ///< units run
  };
  std::array<Worker, kMostThreads> worker{};  ///< by participant; the first is the caller (its units only)
  WorkgroupReport groups{};                   ///< the workgroups
};

/// A plan's and a mode's words, as the settings write them.
[[nodiscard]] constexpr const char* name_of(TestPool::Mode m) noexcept {
  switch (m) {
    case TestPool::Mode::offline:
      return "offline";
    case TestPool::Mode::realtime:
      return "realtime";
    case TestPool::Mode::realtime_normal:
      return "realtime-normal";
    case TestPool::Mode::none:
      break;
  }
  return "none";
}
[[nodiscard]] constexpr const char* name_of(PoolKind k) noexcept {
  return k == PoolKind::realtime ? "realtime" : k == PoolKind::offline ? "offline" : "none";
}

/// `r` as one line of JSON, ending in a newline. The names are PoolReport's; scripts/check_pool_report.py
/// reads some of them.
[[nodiscard]] inline std::string json_line(const PoolReport& r) {
  std::string s = "{";
  const auto key = [&s](const char* k) {
    if (s.back() != '{') s += ", ";
    s += '"';
    s += k;
    s += "\": ";
  };
  const auto number = [&](const char* k, auto v) {
    key(k);
    s += std::to_string(v);
  };
  const auto word = [&](const char* k, const char* v) {  // ours, but for the format: made safe for JSON
    key(k);
    s += '"';
    for (; *v != '\0'; ++v) s += *v == '"' || *v == '\\' ? '\'' : *v >= 0x20 && *v < 0x7F ? *v : '?';
    s += '"';
  };
  const auto flag = [&](const char* k, bool v) {
    key(k);
    s += v ? "true" : "false";
  };
  word("format", r.format.c_str());
  word("mode", name_of(r.test));
  number("asked", r.plan.asked);
  number("allowed", r.allowed);
  number("wanted", r.wanted);
  number("changes", r.changes);
  word("pool", name_of(r.plan.pool));
  number("participants", r.plan.participants);
  flag("exactly", r.plan.exactly);
  flag("rendering", r.rendering);
  flag("refused", r.refused);
  number("workers", r.workers);
  number("ready", r.ready);
  number("realtime_workers", r.realtime_workers);
  number("class_failed", r.class_failed);
  number("out_of_class", r.out_of_class);
  flag("pending", r.pending);
  flag("unmatched", r.unmatched);
  flag("caller_seen", r.caller_seen);
  flag("caller_realtime", r.caller_realtime);
  flag("mismatch", r.mismatch);
  flag("serial", r.serial);
  number("mismatches", r.mismatches);
  number("prepares", r.prepares);
  number("realtime_prepares", r.realtime_prepares);
  number("lost_lines", r.lost_lines);
  number("pages", r.pages);
  number("kept_bytes", r.kept.bytes);
  number("kept_blocks", r.kept.blocks);
  number("keep_refused", r.kept.refused);
  number("page_rounds", r.kept.rounds);
  number("longest_round_ms", r.kept.longest_ms);
  number("host_blocks", r.host_blocks);
  number("blocks", r.blocks);
  number("full", r.full);
  number("together", r.together);
  number("absent", r.absent);
  number("late", r.late);
  number("rested", r.rested);
  number("wakes", r.wakes);
  number("turned", r.turned);
  number("narrowed", r.narrowed);
  number("short_grants", r.short_grants);
  number("stalls", r.stalls);
  number("lowered", r.lowered);
  number("raised", r.raised);
  number("too_late", r.too_late);
  number("no_pause", r.no_pause);
  number("gave_up", r.gave_up);
  if (r.plan.ahead > 0) {
    number("ahead", r.plan.ahead);
    number("ahead_workers", r.ahead_workers);
    number("ahead_ready", r.ahead_ready);
    number("ahead_realtime", r.ahead_realtime);
    number("ahead_blocks", r.ahead_blocks);
    number("ahead_joined", r.ahead_joined);
    number("ahead_absent", r.ahead_absent);
    number("ahead_wakes", r.ahead_wakes);
  }
  const auto each = [&](const char* k, auto member) {
    key(k);
    s += '[';
    for (int p = 0; p < r.plan.participants; ++p) {
      if (p > 0) s += ", ";
      s += std::to_string(r.worker[static_cast<std::size_t>(p)].*member);
    }
    s += ']';
  };
  each("joins", &PoolReport::Worker::joins);
  each("jobs", &PoolReport::Worker::jobs);
  each("units", &PoolReport::Worker::units);
  if (r.groups.any) {
    number("in_interval", r.groups.in_interval);
    number("in_host", r.groups.in_host);
    number("in_none", r.groups.in_none);
    number("width", r.groups.width);
    number("driver", r.groups.driver);
    flag("interval_out", r.groups.interval_out);
    number("started", r.groups.started);
    number("failures", r.groups.failures);
    number("missed", r.groups.missed);
    number("unstamped", r.groups.unstamped);
    number("ring_changes", r.groups.ring_changes);
    number("ring_gave_up", r.groups.ring_gave_up);
    number("join_failures", r.groups.join_failures);
  }
  s += "}\n";
  return s;
}

/// The plan in words, for the log: how many threads, why not as many as were asked for, and which pool.
[[nodiscard]] inline std::string words_of(const PoolReport& r) {
  const PoolPlan& plan = r.plan;
  std::string s = "threads: " + std::to_string(plan.participants);
  if (plan.asked > plan.participants) {
    s +=
        " of the " + std::to_string(plan.asked) + " asked for (what is left of the fast cores is the host's)";
  }
  if (plan.clusters) s += ", on more than one cluster of cores";
  if (plan.ahead > 0) s += ", and " + std::to_string(plan.ahead) + " that work ahead of them";
  if (plan.pool == PoolKind::offline) {
    s += r.rendering ? ", for a render to a file" : ", for a host that calls from an ordinary thread";
  }
  return s;
}

/// What a log should say of `now`, given the report it spoke of last: a line, or nothing if nothing that
/// matters has changed. A count of blocks never does; a rule that acted, a class refused and a workgroup lost
/// do, as they are the only sign that a user's threads are not all at work (but for the budget's grants and
/// the common pause's rests of a hundredth of a second, which only the report has).
[[nodiscard]] inline std::string news(const PoolReport& last, const PoolReport& now) {
  std::string s;
  const auto say = [&s](const std::string& text) {
    if (!s.empty()) s += "; ";
    s += text;
  };
  const bool test = now.test != TestPool::Mode::none;  // its rules are asked, and nothing follows
  // `what` happened again; `then`, what follows from it.
  const auto more = [&](std::uint64_t before, std::uint64_t after, const char* what, const char* then) {
    if (after <= before) return;
    say(std::string(what) + (test ? ", counted only" : then) + " (" + std::to_string(after) + " so far)");
  };
  if (now.prepares != last.prepares) {
    if (test) {
      say("TEST MODE " + std::string(name_of(now.test)) + ":" + std::to_string(now.plan.asked) +
          ", not for playing");
    } else if (!(now.plan == last.plan) || last.prepares == 0) {
      say(words_of(now));
    }
    if (now.refused) say("the engine refused the prepare, or its threads");
    // A prepare on a real-time thread leaves the plan and the workers as they were: nothing was asked for.
    if (!now.serial && !now.unmatched &&
        (now.workers < now.plan.participants - 1 || now.ahead_workers < now.plan.ahead)) {
      say("the system gave fewer threads");
    }
  }
  if (now.changes != last.changes && now.prepares == last.prepares) {  // else the plan above has said it
    say("threads: " + std::to_string(now.allowed) + " from now on, as the settings have changed" +
        (now.wanted > now.allowed ? " (" + std::to_string(now.wanted) + " after the next prepare)" : ""));
  }
  if (now.kept.refused > 0 && last.kept.refused == 0) {  // once: the next prepare would fare no better
    say("not all of its memory is kept in place: a first chord after a long rest may come late");
  }
  if (now.unmatched && !last.unmatched) say("the system gives the workers no real-time class: one thread");
  if (now.class_failed > last.class_failed) say("a worker was refused the caller's class");
  more(last.realtime_prepares, now.realtime_prepares, "prepared on a real-time thread",
       ": one thread until the next prepare");
  more(last.mismatches, now.mismatches, "called from another kind of thread than its pool is for",
       ": one thread until the next prepare");
  // Those below start again at a prepare, but for the ring's.
  const PoolReport& from = now.prepares == last.prepares ? last : PoolReport{};
  if (now.turned > 0 && from.turned == 0) {
    say(std::string("the host turned to a render to a file, or back, without a prepare") +
        (test ? ", counted only" : ": one thread until the next prepare"));
  }
  if (now.narrowed > 0 && from.narrowed == 0) {
    say("macOS recommends no more than " + std::to_string(now.groups.width) + " threads here" +
        (test ? ", counted only" : ""));
  }
  more(from.stalls, now.stalls, "waited too long for a worker", ": fewer threads for a while");
  more(from.lowered, now.lowered, "workers came late", ": one thread fewer for a while");
  more(from.too_late, now.too_late, "fell a tenth of a second behind", ": one thread for a while");
  if (now.gave_up > from.gave_up) {  // also in a test mode: it happened there too
    say("workers gave up their real-time class in a block that did not end (" + std::to_string(now.gave_up) +
        " so far)");
  }
  if (now.groups.interval_out && !from.groups.interval_out) say("the workers' interval was given up");
  more(from.groups.join_failures, now.groups.join_failures, "a worker could not join its workgroup", "");
  more(last.groups.ring_gave_up, now.groups.ring_gave_up, "too many workgroups from the host", "");
  more(last.lost_lines, now.lost_lines, "a report could not be written: is its folder there?", "");
  return s;
}

/// Appends `line` to the process's file in the folder `dir`, one write per line, so that instances share it.
/// False if it could not. Off the audio thread.
inline bool append_report(const std::string& dir, const std::string& line) {
  const std::string path = dir + "/bdsm-pool-" + std::to_string(static_cast<long>(getpid())) + ".jsonl";
  std::FILE* const f = std::fopen(path.c_str(), "a");
  if (f == nullptr) return false;
  const bool wrote = std::fwrite(line.data(), 1, line.size(), f) == line.size();
  return std::fclose(f) == 0 && wrote;
}

// ===========================================================================================================
// Without workgroups
// ===========================================================================================================

/// The workgroups of a system that has none: every call of Membership's that WorkerPool makes, doing nothing.
struct NoGroups {
  /// Nothing that a host could deliver.
  struct Group {};
  Status prepare(const char* /*name*/) noexcept { return Status::ok; }                 ///< nothing
  Status release() noexcept { return Status::ok; }                                     ///< nothing
  int reclaim() noexcept { return 0; }                                                 ///< nothing
  void push(const Group& /*group*/) noexcept BDSM_NONBLOCKING {}                       ///< nothing
  [[nodiscard]] bool wants_stamps() const noexcept BDSM_NONBLOCKING { return false; }  ///< never
};

// ===========================================================================================================
// WorkerPool
// ===========================================================================================================

/// What a host says when it prepares an instance.
struct PrepareInfo {
  double sample_rate_hz = 0.0;            ///< the stream's rate
  int max_block = 0;                      ///< the longest block it means to send
  bool offline = false;                   ///< it renders to a file: no deadline (isNonRealtime())
  const void* image = nullptr;            ///< an address in the binary whose pages to read first; null: none
  const char* name = "BDSM worker pool";  ///< the private interval's name, for macOS's own tools
  int ahead = 0;                          ///< workers that the instrument has work for ahead of the samples
  int needed = 1;                         ///< participants without which it cannot keep up (threads_needed)
  int best = 0;  ///< and those it goes best with, for more of which it has no use (threads_best); 0: any
};

/// An instance's threads (the overview). Groups: the workers' workgroups, Membership<...> on macOS, NoGroups
/// elsewhere. Holds: the real-time pool's hold points, for tests (block_pool.hpp). Declared before the engine
/// it serves, whose jobs wait for its workers when they go.
template <class Groups, class Holds = pools::NoHolds>
class WorkerPool {
 public:
  using Realtime = pools::RealtimePool<pools::TimedSpin, Holds>;  ///< the pool of a live host
  using Offline = pools::OfflinePool;                             ///< the pool of a render to a file
  using Group = typename Groups::Group;                           ///< a host's workgroup, as it delivers one
  /// What the engine is asked for in its next block (Engine::set_participants).
  struct Choice {
    int count = 1;                                                ///< participants
    engine::Engine::Count rule = engine::Engine::Count::at_most;  ///< a ceiling, or the number itself
    int ahead = 1;  ///< participants of the second group, at most (Engine::set_participants_ahead)
  };

  /// No workers yet: prepare() makes them.
  WorkerPool()
      : realtime_(kMostThreads),
        offline_(kMostThreads),
        realtime_ahead_(kMostThreads),
        offline_ahead_(kMostThreads) {
    if constexpr (kHasGroups) {
      (void)realtime_.set_groups(&groups_);
      (void)realtime_ahead_.set_groups(&groups_ahead_);
    }
  }
  /// release(), and the report of the last span. The engine's jobs are gone already (the class comment).
  ~WorkerPool() { release(); }
  WorkerPool(const WorkerPool&) = delete;
  WorkerPool& operator=(const WorkerPool&) = delete;

  // -- The preparing thread ---------------------------------------------------------------------------------

  /// Prepares the instance (the overview's six steps). `read_settings()` gives the ThreadSettings; it may
  /// read files, and is not called on a real-time thread (but in a test mode). `bind(pool, ahead)` prepares
  /// the engine for the pool and binds its jobs there, and its work ahead to the second pool; false if any of
  /// it was refused, and no pool is then used. It is given two Realtime* or two Offline*, since a job is
  /// compiled for its pool's way of waiting (Pool::Wait); a null one means no such pool. Returns whether it
  /// took all six steps: false on a real-time thread, where nothing else may be done either.
  template <class ReadSettings, class Bind>
  bool prepare(const PrepareInfo& info, ReadSettings&& read_settings, Bind&& bind) {
    // 1. On a real-time thread nothing below may run. A test mode does not mind, its callers being tests; but
    //    which mode is set is known only from the last prepare that read the settings.
    add(prepares_);
    const bool on_realtime = pools::own_class_is(pools::ThreadClass::realtime);
    if (on_realtime) add(realtime_prepares_);
    if (on_realtime && settings_.test.mode == TestPool::Mode::none) {
      active_.store(PoolKind::none, std::memory_order_relaxed);
      (void)bind(static_cast<Realtime*>(nullptr), static_cast<Realtime*>(nullptr));
      return false;
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    end_span();
    // 2. The settings and the plan. A caller that turned out ordinary counts as a render to a file.
    settings_ = read_settings();
    machine_ = pools::read_topology();
    offline_host_ = info.offline;
    needed_ = std::max(info.needed, 1);
    best_ = info.best;
    plan_ = plan_for(settings_, machine_, info.offline || ordinary_caller_, info.ahead, best_);
    wanted_ = plan_.participants;
    active_.store(PoolKind::none, std::memory_order_relaxed);
    // 3. The pool in use, its workers new.
    if (plan_.pool == PoolKind::realtime) start_realtime(info);
    if (plan_.pool == PoolKind::offline) {
      stop_offline();
      (void)offline_.start(pools::WorkerSetup{}, plan_.participants - 1);  // too few: the report says so
      if (plan_.ahead > 0) (void)offline_ahead_.start(pools::WorkerSetup{}, plan_.ahead);
    }
    // 4. The code's pages. Nobody waits for a render, so they may go while it runs.
    pages_ = info.image != nullptr ? pools::touch_image_pages(info.image).pages : 0;
    keep_code(info.offline ? nullptr : info.image);
    // 5. The engine.
    const bool two = plan_.ahead > 0;
    const bool bound = plan_.pool == PoolKind::offline
                           ? bind(&offline_, two ? &offline_ahead_ : nullptr)
                           : bind(plan_.pool == PoolKind::realtime ? &realtime_ : nullptr,
                                  plan_.pool == PoolKind::realtime && two ? &realtime_ahead_ : nullptr);
    refused_ = !bound;
    if (refused_) plan_.pool = PoolKind::none;
    if (refused_) plan_.participants = 1;
    if (refused_) plan_.ahead = 0;
    // 6. The pools not in use: no job is bound to them any more.
    if (plan_.pool != PoolKind::realtime) stop_realtime();
    if (plan_.pool != PoolKind::offline) stop_offline();
    begin_span(info);
    active_.store(plan_.pool, std::memory_order_release);
    return true;
  }

  /// The host lets go of the instance's resources: the workers stop. An engine still bound to a pool runs its
  /// jobs on the caller alone until the next prepare. Not on a real-time thread: it waits for the workers.
  void release() {
    const std::lock_guard<std::mutex> lock(mutex_);
    end_span();
    stop_realtime();
    stop_offline();
    keep_code(nullptr);
  }

  /// Who keeps the instrument's memory in place (the overview's "Memory that rests"): for
  /// Engine::keep_memory(). It is there as long as this is. Off the audio thread.
  [[nodiscard]] rt::MemoryKeeper& memory_keeper() noexcept { return rounds_; }

  /// The plug-in format, for the reports. Before the first prepare.
  void set_format(std::string format) {
    const std::lock_guard<std::mutex> lock(mutex_);
    format_ = std::move(format);
  }

  // -- The audio thread -------------------------------------------------------------------------------------

  /// The host's block of `n` samples begins; `offline_now`: isNonRealtime() as it is now.
  void begin_block(int n, bool offline_now) noexcept BDSM_NONBLOCKING {
    caller_.publish();
    if (n > 0) add(span_.host_blocks);
    period_s_ = n > 0 && rate_hz_ > 0.0 ? n / rate_hz_ : 0.0;
    const bool turned = offline_now != offline_host_;  // the host changed its mind without a prepare
    turned_.store(turned, std::memory_order_relaxed);
    if (turned && active_.load(std::memory_order_relaxed) != PoolKind::none) add(span_.turned);
    entry_ = pools::counter_now();
    due_ticks_ = offline_now || !plan_.rules ? 0.0 : period_s_ * ticks_per_s_;
    shared_ = false;
    entry_abs_ = abs_now();
    deadline_abs_ = entry_abs_ + static_cast<std::uint64_t>(period_s_ * abs_per_s_);
    first_ = true;
    woke_ = false;
  }

  /// The next of the engine's blocks in it: what to ask the engine for (the overview's table), and the
  /// interval's stamps.
  [[nodiscard]] Choice next() noexcept BDSM_NONBLOCKING {
    const PoolKind active = active_.load(std::memory_order_acquire);
    if (active == PoolKind::none) return Choice{};
    const bool live = active == PoolKind::realtime;
    const Allowed allowed = allowed_.load(std::memory_order_relaxed);
    // The caller is to play alone: the wrong pool, a change of the host's mind, or for the machine's sake.
    const bool watched = live && plan_.rules && allowed.count > 1;
    const std::uint64_t now = !watched || first_ ? entry_ : pools::counter_now();
    const bool rest = watched && common_->due(now);
    if (rest && !resting_) add(span_.no_pause);
    resting_ = rest;
    const bool alone =
        plan_.rules && (turned_.load(std::memory_order_relaxed) ||
                        mismatch_.load(std::memory_order_relaxed) || rest || (live && late_.away()));
    int cap = std::min<int>(allowed.count, reachable(live ? realtime_.ready_mask() : offline_.ready_mask()));
    const bool narrow = live && width_ > 0 && width_ < allowed.count;
    if (narrow) add(span_.narrowed);
    if (plan_.rules) {
      if (narrow) cap = std::min(cap, width_);
      if (live) cap = std::max(adaptive_.cap(stall_.cap(cap)), std::min(cap, needed_));
    }
    if (alone) cap = 1;
    // The second group: every worker that is ready.
    int ahead = 1;
    if (plan_.ahead > 0 && !alone && allowed.count > 1) {  // one participant: "off", read while it plays
      ahead = std::min(plan_.ahead + 1,
                       reachable(live ? realtime_ahead_.ready_mask() : offline_ahead_.ready_mask()));
    }
    if (live) {
      const std::uint64_t start = first_ ? entry_abs_ : abs_now();
      if (groups_.wants_stamps()) stamp(realtime_, start);
      if (ahead > 1 && groups_ahead_.wants_stamps()) stamp(realtime_ahead_, start);
    }
    if (watched && (cap > 1 || ahead > 1)) {
      common_->enter(now);
      entered_ = true;
    }
    first_ = false;
    cap_ = cap;
    return Choice{cap, allowed.exactly ? engine::Engine::Count::exactly : engine::Engine::Count::at_most,
                  ahead};
  }

  /// That block of the engine is over: what it left goes to the rules and the report. `opened` and `ahead`:
  /// the engine's opened_blocks() and opened_blocks_ahead() after it.
  void done(std::uint64_t opened, std::uint64_t ahead) noexcept BDSM_NONBLOCKING {
    if (std::exchange(entered_, false)) common_->leave(pools::counter_now());
    const PoolKind active = active_.load(std::memory_order_relaxed);
    if (active == PoolKind::none) return;
    const bool live = active == PoolKind::realtime;
    if (opened != opened_) {  // else no block was opened, and the pool's report is an old one
      opened_ = opened;
      judge(live ? realtime_.last_block() : offline_.last_block(), live);
    }
    if (ahead != opened_ahead_) {
      opened_ahead_ = ahead;
      count_ahead(live ? realtime_ahead_.last_block() : offline_ahead_.last_block());
    }
    if (live && cold()) warm_up();
  }

  /// How much of the time that the host's block plays is gone since it began: 1 is when it is due. For work
  /// that can wait for a block with more time. 0 where nobody waits for the block, in a render and in a test
  /// mode, and where there is no counter. Between begin_block() and end_block().
  [[nodiscard]] double used() const noexcept BDSM_NONBLOCKING {
    if (!(due_ticks_ > 0.0)) return 0.0;
    return static_cast<double>(pools::ticks_between(entry_, pools::counter_now())) / due_ticks_;
  }

  /// The host's block is over, the last of the calls in it: the late watch looks at it (the overview: late
  /// for good).
  void end_block() noexcept BDSM_NONBLOCKING {
    if (active_.load(std::memory_order_relaxed) != PoolKind::realtime) return;
    const std::uint64_t now = pools::counter_now();
    // The common pause knows when the other instances' workers slept too. In a test mode it is told of no
    // block; the watch, which is only counted there, then goes by this instance's own pauses.
    const std::uint64_t asleep = plan_.rules ? common_->asleep(now) : now;
    if (late_.after_block(entry_, now, period_s_, shared_, asleep)) add(span_.too_late);
  }

  /// The host's workgroup changed (macOS): the workers follow at the next block. On the audio thread, or on
  /// another while no audio runs.
  void push(const Group& group) noexcept BDSM_NONBLOCKING {
    groups_.push(group);
    groups_ahead_.push(group);
  }

  // -- The message thread -----------------------------------------------------------------------------------

  /// The watch over the caller's class (the overview's table), the class given back to workers that gave it
  /// up (late for good), and the workgroups no worker needs any more released. False until a caller has been
  /// seen, and once the last one's thread has ended: call it often until the first true, twice a second
  /// after.
  bool poll() {
    const std::lock_guard<std::mutex> lock(mutex_);
    (void)groups_.reclaim();
    (void)groups_ahead_.reclaim();
    const std::optional<pools::CallerClass> caller = caller_.read();
    if (!caller) return false;
    seen_ = caller;
    const bool realtime = caller->cls == pools::ThreadClass::realtime;
    // What a render's thread is says nothing of the thread that will call once the host plays again.
    if (!offline_host_ && !turned_.load(std::memory_order_relaxed)) ordinary_caller_ = !realtime;
    const PoolKind active = active_.load(std::memory_order_relaxed);
    if (active == PoolKind::none) return true;  // nothing to match
    const bool wrong = realtime != (active == PoolKind::realtime);
    if (wrong && !std::exchange(mismatch_seen_, true)) ++mismatches_;  // once a span: the log tells each
    mismatch_.store(wrong, std::memory_order_relaxed);
    const bool lost = active == PoolKind::realtime && realtime_.gave_up() + realtime_ahead_.gave_up() > 0;
    if (!plan_.rules) {  // a test mode's workers have their class from the start: only a lost one is given
      if (lost) give_class(own_values(worker_period_s_));
      return true;
    }
    if (wrong || !realtime) return true;
    if (lost || !given_ || !pools::same_class(*given_, *caller)) {
      give_class(*caller);
      given_ = caller;
    }
    return true;
  }

  /// The user's choice, read again while the instance plays (the overview). It is the settings' own again at
  /// the next prepare. Nothing in a test mode, which has its own count.
  void prefer(const ThreadPreference& choice) {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (choice == settings_.threads || !plan_.rules) return;
    settings_.threads = choice;
    // The pool stays, live or a render's: only the count is asked.
    const PoolPlan plan = plan_for(settings_, machine_, false, 0, best_);
    wanted_ = plan.participants;
    allowed_.store(allowed_by(std::min(plan.participants, plan_.participants), plan.exactly),
                   std::memory_order_relaxed);
    ++changes_;
  }

  /// How many participants a block may have now, by the user's choice and by this machine's cores
  /// (PoolReport::allowed). Any thread.
  [[nodiscard]] int allowed() const noexcept { return allowed_.load(std::memory_order_relaxed).count; }
  /// Everything the overview's report holds, now. Any thread but the audio thread.
  [[nodiscard]] PoolReport report() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return report_now();
  }
  /// What the last prepare read could not make sense of; empty: nothing.
  [[nodiscard]] std::string complaint() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return settings_.complaint;
  }

  // -- Tests ------------------------------------------------------------------------------------------------

  /// The pool of a live host itself.
  [[nodiscard]] Realtime& realtime() noexcept { return realtime_; }
  /// That of a render to a file.
  [[nodiscard]] Offline& offline() noexcept { return offline_; }
  /// The real-time workers' workgroups.
  [[nodiscard]] Groups& groups() noexcept { return groups_; }
  /// The second group's pool for a live host.
  [[nodiscard]] Realtime& realtime_ahead() noexcept { return realtime_ahead_; }
  /// And for a render.
  [[nodiscard]] Offline& offline_ahead() noexcept { return offline_ahead_; }
  /// The warm interval's period in place of kWarmEveryS (0: off), and for how long after a shared block in
  /// place of kWarmForS, from the next prepare.
  void set_warm(double every_s, double for_s) noexcept {
    warm_every_s_ = every_s;
    warm_for_s_ = for_s;
  }
  /// The late watch's values in place of LateRules' own, from the next prepare.
  void set_late_rules(const pools::LateRules& rules) noexcept { late_rules_ = rules; }
  /// A common pause of the test's own in place of the process's; it outlives this. While no block runs.
  void set_common_pause(pools::CommonPause& common) noexcept { common_ = &common; }
  /// The late watch: the audio thread's, or anybody's while no block runs.
  [[nodiscard]] const pools::LateWatch& late_watch() const noexcept { return late_; }

 private:
  static constexpr bool kHasGroups = !std::is_same_v<Groups, NoGroups>;  ///< this system has workgroups
  using Count = std::atomic<std::uint64_t>;  ///< a count the audio thread writes and a report reads

  /// What the audio thread counts in a span: PoolReport's fields of the same names.
  struct Span {
    Count host_blocks{0};                     ///< of these, by name
    Count blocks{0};                          ///< -
    Count full{0};                            ///< -
    Count together{0};                        ///< -
    Count absent{0};                          ///< -
    Count late{0};                            ///< -
    Count rested{0};                          ///< -
    Count wakes{0};                           ///< -
    Count turned{0};                          ///< -
    Count narrowed{0};                        ///< -
    Count short_grants{0};                    ///< -
    Count stalls{0};                          ///< -
    Count lowered{0};                         ///< -
    Count raised{0};                          ///< -
    Count too_late{0};                        ///< -
    Count no_pause{0};                        ///< -
    Count ahead_blocks{0};                    ///< -
    Count ahead_joined{0};                    ///< -
    Count ahead_absent{0};                    ///< -
    Count ahead_wakes{0};                     ///< -
    std::array<Count, kMostThreads> units{};  ///< Worker::units, by participant
  };

  /// The user's choice as next() takes it: one word, so that a block has either the old one or the new.
  struct Allowed {
    std::int8_t count = 1;  ///< participants
    bool exactly = false;   ///< in light blocks too
  };
  static_assert(std::atomic<Allowed>::is_always_lock_free);
  /// The two of them, from the plan's types.
  [[nodiscard]] static constexpr Allowed allowed_by(int count, bool exactly) noexcept {
    return Allowed{static_cast<std::int8_t>(count), exactly && count > 1};
  }

  /// One writer, so a load and a store do for a count.
  static void add(Count& c, std::uint64_t by = 1) noexcept BDSM_NONBLOCKING {
    c.store(c.load(std::memory_order_relaxed) + by, std::memory_order_relaxed);
  }

  /// The largest count worth asking for: worker w is participant w, so one more than the highest ready
  /// worker's number (a failed one below it leaves its place empty); 1 with none ready.
  [[nodiscard]] static int reachable(std::uint64_t ready_mask) noexcept BDSM_NONBLOCKING {
    return std::max(1, static_cast<int>(std::bit_width(ready_mask)));
  }

  BDSM_POOLS_ESCAPE_BEGIN
  /// The clock of the interval's stamps, mach_absolute_time: a register and a page the kernel shares, no
  /// system call, but not annotated so (escape.hpp, the marks' second use). 0 elsewhere.
  [[nodiscard]] static std::uint64_t abs_now() noexcept BDSM_NONBLOCKING {
#if defined(__APPLE__)
    return mach_absolute_time();
#else
    return 0;
#endif
  }
  BDSM_POOLS_ESCAPE_END

  /// The next block of a real-time pool begins at `start` and is due with the host's (the overview: the
  /// workers' workgroup).
  void stamp(Realtime& pool, std::uint64_t start) noexcept BDSM_NONBLOCKING {
    pool.set_block_timing(pools::BlockTiming{std::min(start, deadline_abs_), deadline_abs_});
  }

  /// The private interval has gone without a block that a worker joined for longer than the warm period, not
  /// too long after the last shared one; the rules leave a worker for it, and this block of the host's has
  /// woken nobody yet (the overview: a warm interval).
  [[nodiscard]] bool cold() const noexcept BDSM_NONBLOCKING {
    if (warm_ticks_ == 0 || cap_ == 1 || woke_ || !groups_.wants_stamps()) return false;
    const std::uint64_t now = pools::counter_now();
    return pools::ticks_between(last_joined_, now) > warm_ticks_ &&
           pools::ticks_between(last_shared_, now) < warm_for_ticks_;
  }
  /// A block with no work in it, for worker 1 to join: held open until it is in, or for kWarmHoldS.
  void warm_up() noexcept BDSM_NONBLOCKING {
    stamp(realtime_, abs_now());
    if (realtime_.begin_block(kWarmBlock, 2) != Status::ok) return;
    const std::uint64_t from = pools::counter_now();
    last_joined_ = from;  // or not joined: then the next try is a period away
    while (realtime_.phase(1) != pools::WorkerPhase::in_block &&
           pools::ticks_between(from, pools::counter_now()) < hold_ticks_) {
      rt::cpu_relax();
    }
    realtime_.end_block();
    add(span_.wakes, static_cast<std::uint64_t>(std::max(realtime_.last_block().wakes, 0)));
  }

  /// The engine's block `b` is over: into the counts, and on the real-time pool to the rules.
  void judge(const pools::BlockStats& b, bool live) noexcept BDSM_NONBLOCKING {
    count(b);
    shared_ = shared_ || b.admitted > 0;
    if (!live) return;  // the offline pool has no deadline and no budget, so none of the rules below
    if (b.participants > 1) last_shared_ = b.start;
    if (b.joined > 0) last_joined_ = b.start;
    woke_ = woke_ || b.wakes > 0;
    // What the budget gave; or in a test mode, which takes nothing from it, what it has left now.
    if (plan_.rules ? b.admitted < b.wanted : budget_.available() < b.wanted) add(span_.short_grants);
    if (stall_.after_block(b, period_s_)) add(span_.stalls);
    if (adaptive_.evidence(b, period_s_) && b.last_join_s > adaptive_.late_s(period_s_)) add(span_.late);
    const int step = adaptive_.after_block(b, period_s_);
    if (step < 0) add(span_.lowered);
    if (step > 0) add(span_.raised);
  }

  /// A block of the engine into the span's counts.
  void count(const pools::BlockStats& b) noexcept BDSM_NONBLOCKING {
    add(span_.blocks);
    if (b.participants == plan_.participants) {
      add(span_.full);
      if (b.joined == plan_.participants - 1) add(span_.together);
    }
    add(span_.absent, static_cast<std::uint64_t>(std::max(b.absent, 0)));
    add(span_.rested, static_cast<std::uint64_t>(std::max(b.rested, 0)));
    add(span_.wakes, static_cast<std::uint64_t>(std::max(b.wakes, 0)));
    for (std::size_t p = 0; p < span_.units.size(); ++p) add(span_.units[p], b.units[p]);
  }

  /// A block of the second group into the span's counts (the overview says why no rule judges it).
  void count_ahead(const pools::BlockStats& b) noexcept BDSM_NONBLOCKING {
    shared_ = shared_ || b.admitted > 0;
    add(span_.ahead_blocks);
    add(span_.ahead_joined, static_cast<std::uint64_t>(std::max(b.joined, 0)));
    add(span_.ahead_absent, static_cast<std::uint64_t>(std::max(b.absent, 0)));
    add(span_.ahead_wakes, static_cast<std::uint64_t>(std::max(b.wakes, 0)));
  }

  /// Step 3 for the real-time pools: their workers stopped, and new ones made, the first group's before the
  /// second one's.
  void start_realtime(const PrepareInfo& info) {
    stop_realtime();
    start_workers(realtime_, groups_, info, plan_.participants - 1);
    if (plan_.ahead > 0) start_workers(realtime_ahead_, groups_ahead_, info, plan_.ahead);
  }
  /// `workers` workers on a real-time pool that has none, in a new private interval of their own.
  void start_workers(Realtime& pool, Groups& groups, const PrepareInfo& info, int workers) {
    if constexpr (kHasGroups) {
      // Without an interval the workers run in no workgroup until the host delivers one; the report says so.
      if (plan_.workers == pools::ThreadClass::realtime) (void)groups.prepare(info.name);
    }
    pool.set_budget(plan_.rules ? &budget_ : nullptr);
    pools::WorkerSetup setup;
    setup.cls = plan_.workers;
    if (info.sample_rate_hz > 0.0 && info.max_block > 0) {
      setup.period_s = std::min(info.max_block / info.sample_rate_hz, pools::kMaxPeriodS);
    }
    worker_period_s_ = setup.period_s;
    if (pool.start(setup, workers) != Status::ok) return;  // refused: the report says so
    if (!plan_.rules && plan_.workers == pools::ThreadClass::realtime) {
      (void)pool.apply_caller_class(own_values(setup.period_s));  // the test mode asks no caller
    }
  }

  /// The class `c` for the workers of both real-time pools. Refused: they stay out of the blocks, and the
  /// report says so.
  void give_class(const pools::CallerClass& c) noexcept {
    (void)realtime_.apply_caller_class(c);
    if (plan_.ahead > 0) (void)realtime_ahead_.apply_caller_class(c);
  }

  /// The real-time pools' workers stopped, and the intervals they were in released after them.
  void stop_realtime() {
    realtime_.stop();
    (void)groups_.release();
    realtime_ahead_.stop();
    (void)groups_ahead_.release();
  }
  /// The offline pools' workers stopped.
  void stop_offline() {
    offline_.stop();
    offline_ahead_.stop();
  }

  /// The code and the constants of the binary that holds `image` go into the keeper's hands, in place of what
  /// was there; null: nothing does. A binary with more stretches of them than there are places (none has)
  /// keeps the first ones.
  void keep_code(const void* image) noexcept {
    for (rt::KeptMemory& stretch : code_) stretch.let_go();
    if (image == nullptr) return;
    pools::each_constant_range(
        image, [this, i = std::size_t{0}](const std::uint8_t* begin, std::size_t bytes) mutable {
          if (i < code_.size()) (void)code_[i++].keep(&rounds_, begin, bytes);
        });
  }

  /// The class the test mode's real-time workers declared themselves, as a caller would have it.
  [[nodiscard]] static pools::CallerClass own_values(double period_s) noexcept {
    pools::CallerClass c;
    c.cls = pools::ThreadClass::realtime;
    c.constraint = pools::pending_time_constraint(period_s);
#if defined(__linux__)
    c.policy = SCHED_FIFO;
    c.priority = pools::kPendingFifoPriority;
#endif
    return c;
  }

  /// A span begins: what the audio thread keeps from block to block starts afresh. No block runs.
  void begin_span(const PrepareInfo& info) {
    caller_.forget();
    seen_.reset();
    given_.reset();
    mismatch_.store(false, std::memory_order_relaxed);
    mismatch_seen_ = false;
    rate_hz_ = info.sample_rate_hz;
    ticks_per_s_ = pools::counter_info().hz;
    const pools::MachTimebase tb = pools::mach_timebase();
    abs_per_s_ = 1e9 * static_cast<double>(tb.denom) / static_cast<double>(tb.numer);
    if constexpr (kHasGroups) width_ = groups_.interval().width();
    stall_ = pools::StallDetector{};
    adaptive_ = pools::AdaptiveCap{};
    late_ = pools::LateWatch(ticks_per_s_, late_rules_);
    resting_ = false;
    warm_ticks_ = static_cast<std::uint64_t>(std::max(0.0, warm_every_s_) * ticks_per_s_);
    warm_for_ticks_ = static_cast<std::uint64_t>(warm_for_s_ * ticks_per_s_);
    hold_ticks_ = static_cast<std::uint64_t>(kWarmHoldS * ticks_per_s_);
    last_shared_ = 0;
    last_joined_ = 0;
    cap_ = 1;
    allowed_.store(allowed_by(plan_.participants, plan_.exactly), std::memory_order_relaxed);
    turned_.store(false, std::memory_order_relaxed);
    for (Count* c : {&span_.host_blocks,  &span_.blocks,       &span_.full,         &span_.together,
                     &span_.absent,       &span_.late,         &span_.rested,       &span_.wakes,
                     &span_.turned,       &span_.narrowed,     &span_.short_grants, &span_.stalls,
                     &span_.lowered,      &span_.raised,       &span_.too_late,     &span_.no_pause,
                     &span_.ahead_blocks, &span_.ahead_joined, &span_.ahead_absent, &span_.ahead_wakes}) {
      c->store(0, std::memory_order_relaxed);
    }
    for (Count& c : span_.units) c.store(0, std::memory_order_relaxed);
    span_open_ = true;
  }

  /// The span is over: its line, if a folder was set and a block ran. Blocks after a release belong to no
  /// span: they have no workers by then, and a line about them would read as threads that failed.
  void end_span() {
    // No block runs. If one was never left (the host's thread was ended in it), the other instances would
    // wait for it whenever their workers are to rest.
    if (std::exchange(entered_, false)) common_->leave(pools::counter_now());
    if (!std::exchange(span_open_, false)) return;
    if (settings_.report_dir.empty() || span_.host_blocks.load(std::memory_order_relaxed) == 0) return;
    if (!append_report(settings_.report_dir, json_line(report_now()))) ++lost_lines_;
  }

  /// report(), the lock held.
  [[nodiscard]] PoolReport report_now() const {
    PoolReport r;
    const auto of = [](const Count& c) { return c.load(std::memory_order_relaxed); };
    r.format = format_;
    r.plan = plan_;
    r.allowed = allowed_.load(std::memory_order_relaxed).count;
    r.wanted = wanted_;
    r.changes = changes_;
    r.test = settings_.test.mode;
    r.rendering = offline_host_;
    r.refused = refused_;
    const auto out_of_class = [&r](const auto& pool) {  // of either group
      r.out_of_class += pool.gave_up();
      for (int w = 1; w <= pool.workers(); ++w) r.gave_up += pool.worker_counts(w).gave_up;
    };
    const auto workers = [&](const auto& pool) {
      out_of_class(pool);
      r.workers = pool.workers();
      for (int w = 1; w <= r.workers; ++w) {
        if (pools::read_thread_class(pool.handle(w)).cls == pools::ThreadClass::realtime)
          ++r.realtime_workers;
      }
      r.ready = pool.ready_workers();
      r.class_failed = pool.class_failed();
      r.pending = pool.class_pending();
      r.unmatched = pool.class_unmatched();
      for (int w = 1; w <= std::min(r.workers, r.plan.participants - 1); ++w) {
        const pools::WorkerCounts c = pool.worker_counts(w);
        r.worker[static_cast<std::size_t>(w)].joins = c.joins;
        r.worker[static_cast<std::size_t>(w)].jobs = c.jobs;
      }
    };
    if (plan_.pool == PoolKind::realtime) workers(realtime_);
    if (plan_.pool == PoolKind::offline) workers(offline_);
    const auto workers_ahead = [&](const auto& pool) {
      out_of_class(pool);
      r.ahead_workers = pool.workers();
      r.ahead_ready = pool.ready_workers();
      for (int w = 1; w <= r.ahead_workers; ++w) {
        if (pools::read_thread_class(pool.handle(w)).cls == pools::ThreadClass::realtime) ++r.ahead_realtime;
      }
    };
    if (plan_.ahead > 0 && plan_.pool == PoolKind::realtime) workers_ahead(realtime_ahead_);
    if (plan_.ahead > 0 && plan_.pool == PoolKind::offline) workers_ahead(offline_ahead_);
    for (std::size_t p = 0; p < r.worker.size(); ++p) r.worker[p].units = of(span_.units[p]);
    r.caller_seen = seen_.has_value();
    r.caller_realtime = seen_ && seen_->cls == pools::ThreadClass::realtime;
    r.mismatch = mismatch_.load(std::memory_order_relaxed);
    r.serial = active_.load(std::memory_order_relaxed) == PoolKind::none;
    r.mismatches = mismatches_;
    r.prepares = of(prepares_);
    r.realtime_prepares = of(realtime_prepares_);
    r.lost_lines = lost_lines_;
    r.pages = pages_;
    r.kept = rounds_.report();
    r.host_blocks = of(span_.host_blocks);
    r.blocks = of(span_.blocks);
    r.full = of(span_.full);
    r.together = of(span_.together);
    r.absent = of(span_.absent);
    r.late = of(span_.late);
    r.rested = of(span_.rested);
    r.wakes = of(span_.wakes);
    r.turned = of(span_.turned);
    r.narrowed = of(span_.narrowed);
    r.short_grants = of(span_.short_grants);
    r.stalls = of(span_.stalls);
    r.lowered = of(span_.lowered);
    r.raised = of(span_.raised);
    r.too_late = of(span_.too_late);
    r.no_pause = of(span_.no_pause);
    r.ahead_blocks = of(span_.ahead_blocks);
    r.ahead_joined = of(span_.ahead_joined);
    r.ahead_absent = of(span_.ahead_absent);
    r.ahead_wakes = of(span_.ahead_wakes);
    if constexpr (kHasGroups) {
      const WorkgroupReport g = flattened(groups_.report());
      // Only the real-time class goes into workgroups: under another plan the workers' part is an old one's.
      if (plan_.pool == PoolKind::realtime && plan_.workers == pools::ThreadClass::realtime) r.groups = g;
      r.groups.any = true;
      r.groups.ring_changes = g.ring_changes;  // the host delivers whatever the plan is
      r.groups.ring_gave_up = g.ring_gave_up;
    }
    return r;
  }

  /// Membership's report as PoolReport holds it.
  template <class G>
  [[nodiscard]] static WorkgroupReport flattened(const G& g) {
    WorkgroupReport w;
    w.in_interval = g.in_interval;
    w.in_host = g.in_host;
    w.in_none = g.in_none;
    w.width = g.width;
    w.driver = g.driver;
    w.interval_out = g.interval_out;
    w.started = g.interval.started;
    w.failures = g.interval.start_failures + g.interval.finish_failures;
    w.missed = g.missed;
    w.unstamped = g.unstamped;
    w.ring_changes = g.ring.changes;
    w.ring_gave_up = g.ring.gave_up;
    w.join_failures = g.interval.join_failures;
    return w;
  }

  Groups groups_;            ///< the workers' workgroups: before the pool whose workers use them to their end
  Groups groups_ahead_;      ///< the second group's
  Realtime realtime_;        ///< the pool of a live host
  Offline offline_;          ///< the pool of a render to a file
  Realtime realtime_ahead_;  ///< the second group's, for a live host
  Offline offline_ahead_;    ///< and for a render to a file
  pools::PageRounds rounds_;                                ///< memory_keeper()
  std::array<rt::KeptMemory, 4> code_{};                    ///< the binary's code, in its hands
  pools::ProcessBudget& budget_ = pools::process_budget();  ///< what the process's real-time pools share
  pools::CommonPause* common_ = &pools::common_pause();     ///< and the pause that they have together

  // The preparing thread's and the message thread's, under the lock; the audio thread reads plan_ and
  // offline_host_, which change only while it does not run.
  mutable std::mutex mutex_;                 ///< between prepare(), release(), poll() and report()
  std::string format_;                       ///< set_format()
  ThreadSettings settings_;                  ///< the last prepare's settings, with prefer()'s choice since
  pools::Topology machine_;                  ///< the machine, as that prepare read it
  PoolPlan plan_;                            ///< and its plan
  int wanted_ = 1;                           ///< PoolReport::wanted
  int best_ = 0;                             ///< PrepareInfo::best
  std::uint64_t changes_ = 0;                ///< PoolReport::changes
  bool offline_host_ = false;                ///< the host prepared for a render to a file
  bool span_open_ = false;                   ///< between a prepare and the next, or the release
  bool ordinary_caller_ = false;             ///< the last caller seen of a live host was no real-time thread
  bool refused_ = false;                     ///< PoolReport::refused
  std::size_t pages_ = 0;                    ///< PoolReport::pages
  std::optional<pools::CallerClass> seen_;   ///< the last class poll() read since the prepare
  std::optional<pools::CallerClass> given_;  ///< the class the workers were given
  std::uint64_t mismatches_ = 0;             ///< PoolReport::mismatches
  bool mismatch_seen_ = false;               ///< this span has had one
  std::uint64_t lost_lines_ = 0;             ///< PoolReport::lost_lines
  Count prepares_{0};                        ///< PoolReport::prepares; a real-time thread takes no lock
  Count realtime_prepares_{0};               ///< PoolReport::realtime_prepares, likewise
  double warm_every_s_ = kWarmEveryS;        ///< set_warm()
  double warm_for_s_ = kWarmForS;            ///< likewise
  pools::LateRules late_rules_{};            ///< set_late_rules()
  double worker_period_s_ = 0.0;  ///< the longest block's length, as the real-time workers know it [s]

  // Between the message thread and the audio thread.
  std::atomic<PoolKind> active_{PoolKind::none};  ///< the pool the engine is bound to
  std::atomic<Allowed> allowed_{Allowed{}};       ///< the participants by the user's choice
  std::atomic<bool> mismatch_{false};             ///< it is not the one for this caller
  std::atomic<bool> turned_{false};  ///< the host renders to a file now but prepared to play, or the reverse
  pools::CallerSlot caller_;         ///< who calls

  // The audio thread's; written at prepare, while it does not run.
  double rate_hz_ = 0.0;              ///< the stream's rate
  int needed_ = 1;                    ///< PrepareInfo::needed
  double ticks_per_s_ = 0.0;          ///< the counter's rate; 0: there is none
  double abs_per_s_ = 0.0;            ///< the interval's clock, ticks per second
  double period_s_ = 0.0;             ///< the host's block length [s]
  std::uint64_t entry_ = 0;           ///< when it called, on the counter
  double due_ticks_ = 0.0;            ///< and how long after that the block is due; 0: whenever (used())
  bool shared_ = false;               ///< a worker of either group was admitted to one of its parts
  std::uint64_t entry_abs_ = 0;       ///< when it called, on the interval's clock
  std::uint64_t deadline_abs_ = 0;    ///< and when the block is due
  bool first_ = true;                 ///< the engine's next block is the first of the host's
  int width_ = 0;                     ///< the interval's width; 0: unknown
  pools::StallDetector stall_;        ///< the stall detector
  pools::AdaptiveCap adaptive_;       ///< the adaptive cap
  pools::LateWatch late_;             ///< the late watch
  bool entered_ = false;              ///< the common pause knows of the engine's block that runs now
  bool resting_ = false;              ///< and has sent the workers to sleep
  std::uint64_t opened_ = 0;          ///< the engine's opened_blocks() at the last one counted
  std::uint64_t opened_ahead_ = 0;    ///< and its opened_blocks_ahead()
  int cap_ = 1;                       ///< the participants next() last allowed
  bool woke_ = false;                 ///< the host's block has woken a worker
  std::uint64_t last_shared_ = 0;     ///< the counter at the last block of more than one; 0: none yet
  std::uint64_t last_joined_ = 0;     ///< and at the last one that a worker joined
  std::uint64_t warm_ticks_ = 0;      ///< the warm period on that counter; 0: off
  std::uint64_t warm_for_ticks_ = 0;  ///< kWarmForS on it
  std::uint64_t hold_ticks_ = 0;      ///< kWarmHoldS on it
  Span span_;                         ///< the counts
};

}  // namespace bdsm::plugin
