// -- Tests / Real-time pool: TimedSpin's records, the workers' class, the budget, the block's records -------
// OBJECT:    the tests of the P6 plan's step P6.2: timed_spin.hpp (the counter, TimedSpin's records by
//            site, its lazy reads, the bound and the patience of a worker's wait), thread_class.hpp's
//            real-time half (the clamp; time constraints declared and read back on macOS, copied to the
//            workers through their ports; SCHED_FIFO refused or matched on Linux; the way out of the class
//            and back), and
//            block_pool.hpp's RealtimePool<TimedSpin> (the class pending, matched, failed and unmatched;
//            given up in a block that is far too late; the budget; the block's stamps and participant 0's
//            waits; the stall detector and the adaptive cap on a real pool's blocks; the serial twin's bits
//            through all of it; the probe's per-thread checks from block one; RealtimeSanitizer around a
//            block function; the lifecycle fuzz with class failures); and, of step P6.3, the seam the
//            workers' workgroups are called through (WorkerGroups), on every system: the workgroups
//            themselves are macOS's (test_workgroups.cpp).
// INVARIANT: every job the pool runs gives its serial twin's bits, whoever joins it and whatever cap the
//            rules choose; every wait these tests make for a thread is bounded (the watchdog, wait_until's
//            limits), and a worker they hold is released however the test ends (OnExit), so a defect ends in
//            a failure, never a hang; a timing bound is a margin (reported; a check whose outcome full cores,
//            as on CI's runners, or a machine seen to be busy can change is then reported, not failed).
// ENFORCED:  test (these cases); the threaded ones in the tsan label, RUN_SERIAL, with a TIMEOUT
//            (tests/cpp/CMakeLists.txt), each under the watchdog where anything spins; static: this file
//            compiles under -Werror=function-effects, so the pool calls it makes from nonblocking functions
//            (a block function, job functions, the observer's hooks) must be nonblocking.
// SEE:       pools/include/bdsm/pools/{timed_spin.hpp, thread_class.hpp, block_pool.hpp, participation.hpp};
//            tests/cpp/block_pool_fixture.hpp (the hold points, the observer, the lifecycle fuzz);
//            tests/cpp/realtime_pool_fixture.hpp (the pool under test, the probe's run);
//            tests/cpp/job_fixture.hpp (the synthetic job and its twin); tests/cpp/rt_probe.hpp (the probe);
//            the P6 plan's P6.2 "Level 0", "Real-time checks", "Tests" and "Mutants"
//            (artifacts/m3/p6/P6-plan.md, gitignored).
//
// What these tests show. The real-time pool is P6.1's block pool with three additions, and each gets its
// evidence here:
// - TimedSpin, the policy its jobs run: it must wait exactly as SpinWait waits (the twin's bits; P3.2's
//   protocol mutants are run under it by scripts/mutants/run.sh), read the counter only in waits past its
//   lazy checks (a counting counter), and put a wait held for a set time into participant 0's record for
//   its site (a wait held by another thread; a unit held on a worker through the pool);
// - the workers' class: real-time workers start pending and the pool admits none; the caller's class,
//   given through each worker's port (macOS) or handle (Linux), makes them ready; a worker whose call
//   fails stays out, counted; a class that cannot be matched at all leaves every worker out; and all of
//   it may change while the caller's blocks run;
// - the block that does not end: no worker holds a core in its class in one for longer than the bound. Those
//   that wait in the job give the class up, those between two jobs park, and the class comes back when it is
//   given again; and the worst case, for GitHub's Mac alone ("[.worst-case]"): a real-time thread of ours on
//   every core, and how long an ordinary one goes without, with the guard and without it;
// - the worker that waits in vain: in a job that can spare it, it goes home until the next block, which finds
//   it there again; in a job that cannot, it stays. And the caller that has all it needs does not wait for a
//   worker that is stuck;
// - the block's records and the rules that read them: the counter's stamps (start, joins, end) and
//   participant 0's waits; the stall detector fires on a held unit at a sample-scope site and at the
//   job-scope site, not on a slow but progressing unit; the adaptive cap falls for absent and late
//   workers, not for rests, budget exclusions or short blocks, nor for workers still busy with a job that
//   outlasts its block; the budget never grants beyond its total.
// And the real-time evidence the P6 plan asks of the real-time instantiation: the probe's per-thread
// checks from block one in a fresh instance, RealtimeSanitizer around a block function at P = 1, 2 and
// min(4, the cores) (the rtsan build runs every case under it: the workers' in-block loop is nonblocking
// now), and the lifecycle fuzz with random class failures and pending periods.
//
// Workers of the real-time class need a system that grants it: macOS does to any thread; Linux needs a
// real-time limit (CI's runners refuse it without `sudo prlimit`, the P6 plan's question 8(b)). Where
// the class is refused, cases that need real-time workers run the pool with interactive ones (the test
// mode realtime-normal, question 8(a)) and say so; the Linux FIFO cases, the class cases and the lifecycle
// fuzz run again in CI's step that raises the limit ("[fifo],[class]"). Where the class is granted on
// Linux, a pool keeps one CPU free of its SCHED_FIFO threads, so the cases that make real-time workers
// choose P with rt_participants().
//
// The mutants this file catches, each tagged with its name (scripts/mutants): W8, begin_block's wake
// outside RealtimeOff, which RealtimeSanitizer reports on Linux ("[W8]", run under the rtsan build by
// tests/cpp/CMakeLists.txt as an expected failure there); W9, a worker whose class call failed still
// admitted ("[W9]"); W10 and W10b, the clamp without its 50 ms ceiling or its 50 us floor ("[W10]"); W18, a
// worker's wait without its bound ("[W18]"); W19, nobody with any patience ("[W19]").
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/late_watch.hpp"
#include "bdsm/pools/participation.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/list_job.hpp"
#include "bdsm/rt/sync.hpp"

#include "block_pool_fixture.hpp"
#include "host_fixture.hpp"
#include "job_fixture.hpp"
#include "realtime_pool_fixture.hpp"
#include "rt_probe.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::Status;
using bdsm::pools::BlockStats;
using bdsm::pools::CallerClass;
using bdsm::pools::ClassBound;
using bdsm::pools::Patience;
using bdsm::pools::PoolTiming;
using bdsm::pools::ProcessBudget;
using bdsm::pools::RealtimePool;
using bdsm::pools::ThreadClass;
using bdsm::pools::TimeConstraint;
using bdsm::pools::TimedSpin;
using bdsm::pools::WaitClock;
using bdsm::pools::WorkerCounts;
using bdsm::pools::WorkerPhase;
using bdsm::pools::WorkerSetup;
using bdsm::rt::JobKind;
using bdsmtest::block_pool::all_parked;
using bdsmtest::block_pool::cores;
using bdsmtest::block_pool::env_int;
using bdsmtest::block_pool::guard;
using bdsmtest::block_pool::HoldPoint;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::kTsan;
using bdsmtest::block_pool::max_spin_p;
using bdsmtest::block_pool::most_realtime_workers;
using bdsmtest::block_pool::OnExit;
using bdsmtest::block_pool::realtime_granted;
using bdsmtest::block_pool::Recorder;
using bdsmtest::block_pool::TestHolds;
using bdsmtest::block_pool::TimeBound;
using bdsmtest::block_pool::wait_until;
using bdsmtest::job::Shape;
using bdsmtest::job::SynthJob;
using bdsmtest::job::Twin;
using bdsmtest::rt_pool::busy_counter;
using bdsmtest::rt_pool::HoldJob;
using bdsmtest::rt_pool::kBoundS;
using bdsmtest::rt_pool::realtime_setup;
using bdsmtest::rt_pool::rt_caller;
using bdsmtest::rt_pool::rt_participants;
using bdsmtest::rt_pool::rt_timing;
using bdsmtest::rt_pool::RtPool;
using bdsmtest::rt_pool::RtTestPool;
using bdsmtest::rt_pool::start_workers;

// ===========================================================================================================
// The workers' workgroups, as the pool calls them
// ===========================================================================================================

namespace {

/// The pool's two seams in one record: what each worker calls on its workgroups (WorkerGroups) and on the
/// observer (PoolObserver), in the order it makes the calls. One counter over all threads says what came
/// before what. Each thread writes its own row (row 0: start()'s thread); read once the pool has stopped.
class SeamLog final : public bdsm::pools::WorkerGroups, public bdsm::pools::PoolObserver {
 public:
  /// One call.
  struct Event {
    char what = ' ';       ///< a letter, named where it is noted (below)
    long at = 0;           ///< its place among all calls
    std::uint64_t id = 0;  ///< the block's id; workers_started: its argument
  };
  /// What a worker's row says of its lives, one per start().
  struct Lives {
    bool in_order = true;       ///< every call came where the seam's contract has it (read_row)
    std::string starts;         ///< one letter per life: S real time, s not
    std::vector<long> started;  ///< each life's worker_started, its place among all calls
    std::vector<long> entered;  ///< each life's first block entry's
    std::uint64_t joined = 0;   ///< blocks entered and joined
    std::uint64_t outside = 0;  ///< blocks entered and not joined
  };

  void worker_started(int w, bool realtime) noexcept override { note(w, realtime ? 'S' : 's', 0); }
  void workers_started(int workers) noexcept override { note(0, 'A', static_cast<std::uint64_t>(workers)); }
  void block_entry(int w, const bdsm::pools::BlockInfo& b, bool joins) noexcept BDSM_NONBLOCKING override {
    note(w, joins ? 'E' : 'e', b.id);
  }
  void block_exit(int w, const bdsm::pools::BlockInfo& b) noexcept BDSM_NONBLOCKING override {
    note(w, 'X', b.id);
  }
  void worker_stopping(int w) noexcept override { note(w, 'T', 0); }
  void attach(int w) noexcept override { note(w, 'a', 0); }
  void region_open(int w, const bdsm::pools::BlockInfo& b) noexcept BDSM_NONBLOCKING override {
    note(w, '(', b.id);
  }
  void region_close(int w, const bdsm::pools::BlockInfo& b) noexcept BDSM_NONBLOCKING override {
    note(w, ')', b.id);
  }
  void note_park(int w, std::uint64_t id) noexcept BDSM_NONBLOCKING override { note(w, 'p', id); }
  void note_wake(std::uint64_t /*id*/) noexcept BDSM_NONBLOCKING override {}

  /// Row w's calls.
  [[nodiscard]] std::vector<Event> row(int w) const {
    const Row& r = rows_[static_cast<std::size_t>(w)];
    return {r.events.begin(), r.events.begin() + static_cast<std::ptrdiff_t>(std::min(r.n, kCalls))};
  }
  /// Every call was kept.
  [[nodiscard]] bool complete() const {
    return std::all_of(rows_.begin(), rows_.end(), [](const Row& r) { return r.n <= kCalls; });
  }
  /// Worker w's row, read in order. In each life: the attach, worker_started; then, between parks, block
  /// entries of increasing ids, each joined one followed by its region's opening, its close and block_exit,
  /// all of the same id; last worker_stopping, and nothing after it but another life.
  [[nodiscard]] Lives read_row(int w) const {
    Lives out;
    char after = 'T';      // the call before this one, a park or a block not joined read as '-'
    std::uint64_t id = 0;  // the last entry's block, plus 1; 0: none in this life
    for (const Event& e : row(w)) {
      bool right = false;
      switch (e.what) {
        case 'a':
          right = after == 'T';
          id = 0;
          break;
        case 'S':
        case 's':
          right = after == 'a';
          out.starts += e.what;
          out.started.push_back(e.at);
          break;
        case 'E':
        case 'e':
          right = (after == 'S' || after == 's' || after == '-' || after == 'X') && e.id + 1 > id;
          if (id == 0) out.entered.push_back(e.at);
          id = e.id + 1;
          ++(e.what == 'E' ? out.joined : out.outside);
          break;
        case '(':
          right = after == 'E' && e.id + 1 == id;
          break;
        case ')':
          right = after == '(' && e.id + 1 == id;
          break;
        case 'X':
          right = after == ')' && e.id + 1 == id;
          break;
        default:  // a park, or worker_stopping: outside any block
          right = after == 'S' || after == 's' || after == '-' || after == 'X';
          break;
      }
      out.in_order = out.in_order && right;
      after = e.what == 'p' || e.what == 'e' ? '-' : e.what;
    }
    out.in_order = out.in_order && after == 'T';
    return out;
  }

 private:
  static constexpr std::size_t kCalls = 1024;  ///< calls kept per row
  /// One thread's calls, on a granule of its own.
  struct alignas(bdsm::rt::kSharingGranule) Row {
    std::array<Event, kCalls> events{};  ///< the first kCalls of them
    std::size_t n = 0;                   ///< how many were made
  };
  /// One more call, from the row's own thread.
  void note(int w, char what, std::uint64_t id) noexcept BDSM_NONBLOCKING {
    Row& r = rows_[static_cast<std::size_t>(std::clamp(w, 0, 7))];
    const long at = 1 + made_.fetch_add(1, std::memory_order_seq_cst);
    if (r.n < kCalls) r.events[r.n] = Event{what, at, id};
    ++r.n;
  }
  std::atomic<long> made_{0};  ///< calls made, over all threads
  std::array<Row, 8> rows_{};  ///< by participant
};

}  // namespace

// Claim: the seam's contract (block_pool.hpp's WorkerGroups), on every system. Each worker calls
// worker_started once per start(), after its attach, saying whether it is real time; start() then calls
// workers_started once, after every worker's and before any block; each block a worker wakes for is entered
// once, before its region opens if it joins it, and left once after the region has closed; a block it is not
// admitted to is entered as one it does not join; worker_stopping is its last call, also when stop() comes
// inside a block. set_groups is refused while workers run, and a pool without groups calls nothing. Method:
// P = min(3, cores), a log on both seams: 12 blocks, 4 under a budget of one worker, a stop inside a block;
// then a start with interactive workers, 3 blocks and a stop; then one without groups.
TEST_CASE("realtime pool: the workers' groups are called by each worker around its blocks, never in a region",
          "[rt_pool][groups][tsan]") {
  const int p = rt_participants(3);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  const int workers = p - 1;
  auto log = std::make_unique<SeamLog>();  // before the pool: it outlives the workers
  ProcessBudget budget(1);
  RtPool pool(p, rt_timing());
  pool.set_observer(log.get());
  REQUIRE(pool.set_groups(log.get()) == Status::ok);
  bdsmtest::Watchdog wd = guard("the workers' groups", pool);
  std::uint64_t id = 0;
  std::array<std::uint64_t, 3> joined{}, declined{};  // each worker's, over both lives
  // One block, left open, that every worker below the cap handles: it joins it, or is left out of it.
  auto open = [&] {
    std::array<WorkerCounts, 3> before{};
    for (int w = 1; w < p; ++w) before[static_cast<std::size_t>(w)] = pool.worker_counts(w);
    REQUIRE(pool.begin_block(id++, p) == Status::ok);
    REQUIRE(wait_until(
        [&] {
          for (int w = 1; w < p; ++w) {
            const WorkerCounts now = pool.worker_counts(w), then = before[static_cast<std::size_t>(w)];
            if (now.joins + now.declines == then.joins + then.declines) return false;
          }
          return true;
        },
        kBoundS * kSlow));
    wd.tick();
  };
  auto stop = [&] {
    pool.stop();
    pool.end_block();
    for (int w = 1; w < p; ++w) {
      joined[static_cast<std::size_t>(w)] += pool.worker_counts(w).joins;
      declined[static_cast<std::size_t>(w)] += pool.worker_counts(w).declines;
    }
  };
  bool realtime = false;
  REQUIRE(start_workers(pool, workers, realtime));
  CHECK(pool.set_groups(nullptr) == Status::not_ready);
  for (int b = 0; b < 12; ++b) {
    open();
    pool.end_block();
  }
  pool.set_budget(&budget);
  for (int b = 0; b < 4; ++b) {
    open();
    pool.end_block();
  }
  pool.set_budget(nullptr);
  open();
  stop();  // inside the block
  REQUIRE(pool.start(WorkerSetup{}, workers) == Status::ok);
  for (int b = 0; b < 3; ++b) {
    open();
    pool.end_block();
  }
  stop();
  REQUIRE(pool.set_groups(nullptr) == Status::ok);
  pool.set_observer(nullptr);
  REQUIRE(pool.start(WorkerSetup{}, workers) == Status::ok);
  open();
  pool.end_block();
  pool.stop();
  // The log: nothing of the last life, and the contract kept in the others.
  REQUIRE(log->complete());
  const std::vector<SeamLog::Event> all_started = log->row(0);
  REQUIRE(all_started.size() == 2);
  for (int w = 1; w < p; ++w) {
    INFO("worker " << w);
    const SeamLog::Lives r = log->read_row(w);
    CHECK(r.in_order);
    REQUIRE(r.starts == (realtime ? "Ss" : "ss"));
    REQUIRE(r.entered.size() == 2);
    for (std::size_t life = 0; life < 2; ++life) {
      CHECK(all_started[life].id == static_cast<std::uint64_t>(workers));
      CHECK(r.started[life] < all_started[life].at);
      CHECK(all_started[life].at < r.entered[life]);
    }
    CHECK(r.joined == joined[static_cast<std::size_t>(w)]);
    CHECK(r.outside == declined[static_cast<std::size_t>(w)]);
  }
  if (p > 2) CHECK(declined[2] == 4);
}

// ===========================================================================================================
// Blocks of a HoldJob, a counting counter, and TimedSpin driven directly
// ===========================================================================================================

/// A block of one HoldJob job at P = p on `pool` (nonblocking: as a plugin's block function).
template <class Pool>
Status hold_block(Pool& pool, HoldJob& job, std::uint64_t id, int p, int n) noexcept BDSM_NONBLOCKING {
  const Status b = pool.begin_block(id, p);
  if (b != Status::ok) return b;
  const Status r = job.run(n, p);
  pool.end_block();
  return r;
}

/// A counter that counts its reads (the lazy timing's test): the hardware counter, one more read each time.
struct CountingCounter {
  static inline std::atomic<std::uint64_t> reads{0};  ///< reads so far (relaxed)
  /// The counter now, and one more read.
  [[nodiscard]] static std::uint64_t now() noexcept BDSM_NONBLOCKING {
    reads.fetch_add(1, std::memory_order_relaxed);
    return bdsm::pools::counter_now();
  }
};

/// A switch point at `what` for participant `p`.
bdsm::rt::SwitchPoint at(bdsm::rt::Switch what, int p = 0) {
  bdsm::rt::SwitchPoint s;
  s.what = what;
  s.participant = p;
  return s;
}

/// A WaitClock on a granule of its own, timed like participant 0's (or not).
struct alignas(bdsm::rt::kSharingGranule) PaddedClock {
  WaitClock clock;  ///< the record
};

}  // namespace

// ===========================================================================================================
// The counter and TimedSpin
// ===========================================================================================================

// Claim: the counter is usable on the machines P6 runs on (Apple silicon's CNTVCT_EL0, x86-64 Linux's
// invariant TSC: PR #20's facts), it only grows, and its rate agrees with the clock to 0.5% over 200 ms, as
// does the rate the x86-64 calibration measures over 10 ms. Method: the counter and CLOCK_MONOTONIC read
// as pairs (read_clock_pair: a thread that loses its core between two reads does not shift them) 200 ms
// apart, and measured_hz(), against counter_info()'s rate; 1,000 successive reads never decrease. Where no
// counter is usable the case says so (the fallback has its own case).
TEST_CASE("timed spin: the counter's rate against the clock; it never decreases", "[timed_spin][counter]") {
  const bdsm::pools::CounterInfo info = bdsm::pools::counter_info();
  if (info.source == bdsm::pools::CounterSource::none)
    SKIP("no usable counter here: the spin-count fallback runs");
  INFO("counter source " << static_cast<int>(info.source) << " at " << info.hz << " Hz");
  CHECK(info.hz > 1e6);
  std::uint64_t prev = bdsm::pools::counter_now();
  for (int i = 0; i < 1000; ++i) {
    const std::uint64_t now = bdsm::pools::counter_now();
    REQUIRE(now >= prev);
    prev = now;
  }
  const auto a = bdsm::pools::counter_detail::read_clock_pair();
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  const auto b = bdsm::pools::counter_detail::read_clock_pair();
  const double measured = static_cast<double>(b.ticks - a.ticks) * 1e9 / static_cast<double>(b.ns - a.ns);
  const double calibrated = bdsm::pools::counter_detail::measured_hz(10'000'000);
  INFO("measured " << measured << " Hz over " << 1e-9 * static_cast<double>(b.ns - a.ns) << " s, "
                   << calibrated << " Hz over 10 ms");
  CHECK(std::abs(measured / info.hz - 1.0) < 0.005);
  CHECK(std::abs(calibrated / info.hz - 1.0) < 0.005);
  // The fallback's rate: a check at least every 100 us, which any build on any machine makes. (GitHub's
  // slowest runner made 84,577 a second under the address sanitizer on 2026-12-25; this Mac makes 4e7 to 9e7
  // in release.)
  CHECK(bdsm::pools::spin_rate() > 1e4);
}

// Claim: a wait met within the lazy checks reads no counter (the overview's lazy timing), whatever the
// site; a timed record reads it once as the job starts and twice for a wait past the checks; a worker's
// wait, a wait at wait_work, and any wait on an untimed record or a null one read none. Method:
// BasicTimedSpin<CountingCounter> with done() predicates met after k checks, the reads counted around
// each wait.
TEST_CASE("timed spin: waits shorter than the lazy checks read no counter", "[timed_spin][lazy]") {
  using Spin = bdsm::pools::BasicTimedSpin<CountingCounter, 64>;
  bdsm::rt::Progress progress;
  PaddedClock timed;
  timed.clock.timed = true;
  PaddedClock untimed;
  auto reads = [] { return CountingCounter::reads.load(std::memory_order_relaxed); };
  auto wait_k = [&](Spin& s, bdsm::rt::Switch what, int p, int k) {
    int calls = 0;
    const std::uint64_t r0 = reads();
    s.wait_for(at(what, p), [&] { return ++calls > k; }, progress);
    return reads() - r0;
  };
  std::uint64_t r0 = reads();
  Spin s0(&timed.clock);
  CHECK(reads() - r0 == 1);  // the job's start, on participant 0's record
  for (const auto what :
       {bdsm::rt::Switch::wait_count, bdsm::rt::Switch::wait_capture, bdsm::rt::Switch::wait_subblock}) {
    INFO("site " << static_cast<int>(what));
    CHECK(wait_k(s0, what, 0, 0) == 0);   // met at once
    CHECK(wait_k(s0, what, 0, 10) == 0);  // met within the checks
    CHECK(wait_k(s0, what, 0, 63) == 0);  // the last check that reads nothing
    CHECK(wait_k(s0, what, 0, 64) == 2);  // past them: timed, two reads
    CHECK(wait_k(s0, what, 0, 5000) == 2);
    CHECK(wait_k(s0, what, 1, 5000) == 0);  // a worker's wait: never timed
  }
  CHECK(wait_k(s0, bdsm::rt::Switch::wait_work, 0, 5000) == 0);  // not a wait on a claimed unit
  CHECK(timed.clock.waits.load() == 6);
  r0 = reads();
  Spin s1(&untimed.clock);
  Spin s2(nullptr);
  CHECK(reads() == r0);
  CHECK(wait_k(s1, bdsm::rt::Switch::wait_count, 0, 5000) == 0);
  CHECK(wait_k(s2, bdsm::rt::Switch::wait_count, 0, 5000) == 0);
  CHECK(untimed.clock.waits.load() == 0);
  // Units: every participant's, at unit_begin only.
  s1.unit_boundary(at(bdsm::rt::Switch::unit_begin, 2));
  s1.unit_boundary(at(bdsm::rt::Switch::unit_end, 2));
  s1.unit_boundary(at(bdsm::rt::Switch::unit_begin, 2));
  s2.unit_boundary(at(bdsm::rt::Switch::unit_begin, 0));
  CHECK(untimed.clock.units.load() == 2);
}

namespace {

/// A counter that steps back 1,000 ticks at every read (a thread moved between two reads to a core whose
/// counter runs behind).
struct SteppingBackCounter {
  static inline std::uint64_t at = 1'000'000'000;  ///< the next read's value, plus 1,000
  /// The counter now: 1,000 ticks before the last read.
  static std::uint64_t now() noexcept BDSM_NONBLOCKING { return at -= 1000; }
};

}  // namespace

// Claim: a difference of two counter reads never wraps: read lower the second time, it is 0 ticks, so a
// thread moved to a core whose counter runs behind gives a wait of 0, never one of centuries that would
// fire the stall detector. Method: ticks_between at both sides of equality and at the counter's ends;
// BasicTimedSpin on a counter that steps back at every read, waits at both sites past the lazy checks.
TEST_CASE("timed spin: a counter that steps back between two reads gives no wait", "[timed_spin][counter]") {
  using bdsm::pools::ticks_between;
  CHECK(ticks_between(5, 9) == 4);
  CHECK(ticks_between(9, 9) == 0);
  CHECK(ticks_between(9, 5) == 0);
  CHECK(ticks_between(0, ~std::uint64_t{0}) == ~std::uint64_t{0});
  CHECK(ticks_between(~std::uint64_t{0}, 0) == 0);
  bdsm::rt::Progress progress;
  PaddedClock c;
  c.clock.timed = true;
  bdsm::pools::BasicTimedSpin<SteppingBackCounter, 64> spin(&c.clock);
  for (const auto what : {bdsm::rt::Switch::wait_count, bdsm::rt::Switch::wait_subblock}) {
    int calls = 0;
    spin.wait_for(at(what, 0), [&] { return ++calls > 500; }, progress);
  }
  CHECK(c.clock.waits.load() == 2);
  CHECK(c.clock.sample_longest.load() == 0);
  CHECK(c.clock.job_excess.load() == 0);
  CHECK(c.clock.total.load() == 0);
}

namespace {

/// A counter that stands where the test sets it, and counts its reads.
struct SetCounter {
  static inline std::atomic<std::uint64_t> at{0};     ///< what the next reads give
  static inline std::atomic<std::uint64_t> reads{0};  ///< reads so far
  /// The set value, and one more read.
  static std::uint64_t now() noexcept BDSM_NONBLOCKING {
    reads.fetch_add(1, std::memory_order_relaxed);
    return at.load(std::memory_order_relaxed);
  }
};

}  // namespace

// Claim: a worker's wait has an end where its record has a bound (timed_spin.hpp: no wait without an end).
// The counter is read once as the wait passes its lazy checks, then once every kAgeEvery spins. The first
// read that finds the block older than the bound ends the worker's class: its bit is set in the pool's mask,
// it is to leave the job at its next claim, and the wait still returns only once done() holds. Every later
// wait in that block gives the class up again at once. A young block changes nothing, and without a bound the
// counter is not even read. In the fallback the block's age is the spins of its long waits, added up over
// them. Method: BasicTimedSpin on a counter that stands where the test sets it, moved by done() after a set
// number of checks. The waits run on a thread of the test's own, an ordinary one: for it, leaving the class
// changes nothing that could be seen here (the pool's cases below see a real-time class go).
TEST_CASE("timed spin: a wait in a block that gets too old ends the worker's class, only with a bound",
          "[timed_spin][too_late]") {
  using Spin = bdsm::pools::BasicTimedSpin<SetCounter, 64>;
  using bdsm::pools::kAgeEvery;
  constexpr std::uint64_t kStart = 5'000;  // the block's start, in ticks
  constexpr std::uint64_t kAfter = 1'000;  // the bound
  constexpr std::uint64_t kBit = 1U << 2U;
  std::thread worker([] {
    bdsm::rt::Progress progress;
    std::atomic<std::uint64_t> mask{0};
    const auto reads = [] { return SetCounter::reads.load(std::memory_order_relaxed); };
    // A wait at wait_work on participant 2 that ends at check `last`, the counter moved to `to` at check
    // `move`.
    const auto wait = [&](Spin& s, std::uint64_t last, std::uint64_t move, std::uint64_t to) {
      std::uint64_t calls = 0;
      s.wait_for(
          at(bdsm::rt::Switch::wait_work, 2),
          [&] {
            ++calls;
            if (calls == move) SetCounter::at.store(to, std::memory_order_relaxed);
            return calls >= last;
          },
          progress);
      return calls;
    };
    const auto claims = [&](Spin& s) {
      return s.before_claim(at(bdsm::rt::Switch::claim_unit, 2)) == bdsm::rt::ClaimAdvice::claim;
    };
    PaddedClock c;
    c.clock.bound = ClassBound{kAfter, kStart, &mask, kBit};
    Spin s(&c.clock);
    // 1. Met within the lazy checks: no read, in however old a block.
    SetCounter::at = kStart + 10 * kAfter;
    std::uint64_t r0 = reads();
    CHECK(wait(s, 64, 0, 0) == 64);
    CHECK(reads() == r0);
    CHECK(claims(s));
    // 2. A block that is old, but not older than the bound: a read past the lazy checks and one every
    //    kAgeEvery spins, and nothing else.
    SetCounter::at = kStart + kAfter;
    r0 = reads();
    CHECK(wait(s, 64 + 3 * kAgeEvery + 1, 0, 0) == 64 + 3 * kAgeEvery + 1);
    CHECK(reads() - r0 == 4);
    CHECK(mask.load() == 0);
    CHECK_FALSE(c.clock.bound.out);
    CHECK(claims(s));
    // 3. It gets too old while the wait lasts: seen at the next look; the wait goes on until done() holds.
    r0 = reads();
    CHECK(wait(s, 64 + 5 * kAgeEvery, 64 + 10, kStart + kAfter + 1) == 64 + 5 * kAgeEvery);
    CHECK(reads() - r0 == 2);
    CHECK(mask.load() == kBit);
    CHECK(c.clock.bound.out);
    CHECK_FALSE(claims(s));  // it is to leave the job
    // 4. The next wait in the same block gives the class up again at once, without a look at the counter: the
    //    bit cleared meanwhile, as by apply_caller_class, is set again.
    mask.store(0);
    r0 = reads();
    CHECK(wait(s, 70, 0, 0) == 70);
    CHECK(reads() == r0);
    CHECK(mask.load() == kBit);
    // 5. A policy built for the next job of that block is to leave it too; in the next block, all is as new.
    Spin next(&c.clock);
    CHECK_FALSE(claims(next));
    mask.store(0);
    c.clock.bound.out = false;
    c.clock.bound.start = SetCounter::at.load();
    CHECK(claims(next));
    CHECK(wait(next, 64 + 2 * kAgeEvery, 0, 0) == 64 + 2 * kAgeEvery);
    CHECK(mask.load() == 0);
    // 6. No bound (the caller's record, an ordinary worker's): no read, in however old a block.
    PaddedClock free;
    Spin unbound(&free.clock);
    r0 = reads();
    CHECK(wait(unbound, 64 + 5 * kAgeEvery, 0, 0) == 64 + 5 * kAgeEvery);
    CHECK(reads() == r0);
    CHECK_FALSE(free.clock.bound.out);
    CHECK(claims(unbound));
    // 7. The fallback: no read at all. The spins of three waits of two looks each make the block's age; the
    //    bound of five looks is passed in the third.
    PaddedClock f;
    f.clock.spin_clock = true;
    f.clock.bound = ClassBound{5 * kAgeEvery - 1, 0, &mask, kBit};
    Spin counted(&f.clock);
    r0 = reads();
    for (int k = 0; k < 2; ++k) {
      CHECK(wait(counted, 64 + 2 * kAgeEvery + 1, 0, 0) == 64 + 2 * kAgeEvery + 1);
      CHECK(mask.load() == 0);
    }
    CHECK(wait(counted, 64 + 2 * kAgeEvery + 1, 0, 0) == 64 + 2 * kAgeEvery + 1);
    CHECK(mask.load() == kBit);
    CHECK(f.clock.bound.out);
    CHECK(reads() == r0);
  });
  worker.join();
}

// Claim: a worker's wait for work, in a job that can spare it, ends when its patience is over, whether or not
// there is anything to do (timed_spin.hpp: nobody waits in vain for long); the worker is to leave then, and
// so is every policy that is built for it in that block, whose waits for work end at once. The patience is
// that of one wait, not of several together, and a new block brings a new one. A worker that waits for
// anything else, or in a job that cannot spare it, waits as long as it takes. The same holds for participant
// 0, and its wait for work is not among those that are timed. In a block that is too old a worker that can go
// goes at once and keeps its class. In the fallback the wait's spins are its length. Method: BasicTimedSpin
// on a counter that stands where the test sets it, moved by done() after a set number of checks.
TEST_CASE("timed spin: a worker that waits in vain goes home, from a job that can spare it",
          "[timed_spin][patience][W19]") {
  using Spin = bdsm::pools::BasicTimedSpin<SetCounter, 64>;
  using bdsm::pools::kAgeEvery;
  using bdsm::rt::Switch;
  constexpr std::uint64_t kNow = 7'000, kMost = 500;   // the counter as each wait begins; the patience
  constexpr std::uint64_t kLong = 64 + 5 * kAgeEvery;  // so many checks a wait makes that ends by itself
  bdsm::rt::Progress progress;
  // A wait of participant `who` that ends at check `last` at the latest, the counter moved to `to` at check
  // 70. How many checks it has made.
  const auto wait = [&](Spin& s, std::uint64_t to, Switch what = Switch::wait_work,
                        std::uint64_t last = 64 + 5 * kAgeEvery, int who = 2) {
    SetCounter::at = kNow;
    std::uint64_t calls = 0;
    s.wait_for(
        at(what, who),
        [&] {
          if (++calls == 70) SetCounter::at.store(to, std::memory_order_relaxed);
          return calls >= last;
        },
        progress);
    return calls;
  };
  const auto leaves = [&](Spin& s) {
    return s.before_claim(at(Switch::claim_unit, 2)) == bdsm::rt::ClaimAdvice::leave;
  };
  PaddedClock c;
  c.clock.patience = Patience{kMost, true};
  Spin s(&c.clock);
  // 1. As long as its patience, twice: it waits on until there is something. Without reads if that is soon.
  for (int k = 0; k < 2; ++k) CHECK(wait(s, kNow + kMost) == kLong);
  const std::uint64_t reads = SetCounter::reads.load();
  CHECK(wait(s, kNow + 2 * kMost, Switch::wait_work, 64) == 64);
  CHECK(SetCounter::reads.load() == reads);
  CHECK_FALSE((leaves(s) || c.clock.patience.over));
  // 2. In a job that cannot spare it, and for anything but work, as long as it takes.
  c.clock.patience.spared = false;
  CHECK(wait(s, kNow + 2 * kMost) == kLong);
  c.clock.patience.spared = true;
  for (const Switch what : {Switch::wait_count, Switch::wait_capture, Switch::wait_subblock})
    CHECK(wait(s, kNow + 2 * kMost, what) == kLong);
  CHECK_FALSE((leaves(s) || c.clock.patience.over));
  // 3. Longer: it goes at the next look, and from then on after the lazy checks, until the block is over. For
  //    anything but work it still waits.
  CHECK(wait(s, kNow + kMost + 1) == 64 + kAgeEvery);
  CHECK((leaves(s) && c.clock.patience.over));
  Spin next(&c.clock);
  CHECK(leaves(next));
  CHECK(wait(next, kNow) == 64);
  CHECK(wait(next, kNow, Switch::wait_count) == kLong);
  c.clock.reset();
  CHECK_FALSE((leaves(next) || c.clock.patience.over));
  CHECK(wait(next, kNow) == kLong);
  // 4. Participant 0: its wait for a unit of somebody else's is timed and lasts; the one for work has an end.
  PaddedClock first;
  first.clock.timed = true;
  first.clock.patience = Patience{kMost, true};
  Spin caller(&first.clock);
  CHECK(wait(caller, kNow + 2 * kMost, Switch::wait_count, kLong, 0) == kLong);
  CHECK((first.clock.waits.load() == 1 && !first.clock.patience.over));
  CHECK(wait(caller, kNow + kMost + 1, Switch::wait_work, kLong, 0) == 64 + kAgeEvery);
  CHECK((first.clock.waits.load() == 1 && first.clock.patience.over));
  // 5. A block that is too old: whoever can go goes, and nobody's class is given up for it.
  std::atomic<std::uint64_t> mask{0};
  c.clock.bound = ClassBound{100, kNow - 101, &mask, 4};
  CHECK(wait(next, kNow) == 64);
  CHECK((leaves(next) && c.clock.patience.over && !c.clock.bound.out && mask.load() == 0));
  // 6. The fallback: three looks of kAgeEvery spins each.
  PaddedClock f;
  f.clock.spin_clock = true;
  f.clock.patience = Patience{3 * kAgeEvery - 1, true};
  Spin counted(&f.clock);
  for (int k = 0; k < 2; ++k)
    CHECK(wait(counted, kNow, Switch::wait_work, 64 + 3 * kAgeEvery) == 64 + 3 * kAgeEvery);
  CHECK_FALSE(leaves(counted));
  CHECK(wait(counted, kNow) == 64 + 3 * kAgeEvery);
  CHECK((leaves(counted) && f.clock.patience.over));
}

namespace {

/// One timed wait on participant 0's record, and what the counter's stamps outside the policy say of it, in
/// ticks, so that the checks hold whatever core either thread loses meanwhile.
struct TimedWait {
  std::uint64_t sample_longest = 0, job_excess = 0, total = 0;  ///< the record's
  std::uint32_t waits = 0;                                      ///< its timed waits
  std::uint64_t wait_most = 0;  ///< from just before the wait to just after it: no measure is longer
  std::uint64_t busy_most = 0;  ///< from just before the policy was built until it had begun to time the wait
  std::uint64_t busy_least = 0;  ///< from just after it was built to just before the wait
};
/// A wait at `what`, after `busy_s` of participant 0's own work in the job (the policy is built that long
/// before it), held for `hold_s` from the moment TimedSpin has begun to time it: the wait's 65th check, the
/// first after its 64 lazy ones and the counter read that follows them, starts the hold, and the holder,
/// another thread, ends it once the counter says hold_s has passed since.
TimedWait held_wait(bdsm::rt::Switch what, double hold_s, double busy_s) {
  using bdsm::pools::counter_now;
  PaddedClock c;
  c.clock.timed = true;
  bdsm::rt::Progress progress;
  std::atomic<std::uint64_t> until{0};  // when the holder ends the wait; 0: the hold has not begun
  std::atomic<bool> done{false};
  const double hz = bdsm::pools::counter_info().hz;
  const auto hold = static_cast<std::uint64_t>(hold_s * hz);
  std::thread holder([&] {  // made first: a thread's creation is not the job's busy time
    std::uint64_t end = 0;
    while ((end = until.load(std::memory_order_acquire)) == 0) bdsm::rt::cpu_relax();
    while (counter_now() < end) bdsm::rt::cpu_relax();
    done.store(true, std::memory_order_release);
  });
  const std::uint64_t before = counter_now();
  TimedSpin spin(&c.clock);  // the job's start
  const std::uint64_t built = counter_now();
  busy_counter(busy_s, hz);  // participant 0's own work before the wait
  std::uint32_t checks = 0;
  std::uint64_t timed_by = 0;  // the counter at the 65th check: the policy's own read came before it
  const std::uint64_t begun = counter_now();
  spin.wait_for(
      at(what, 0),
      [&] {
        if (++checks == TimedSpin::kLazy + 1) {
          timed_by = counter_now();
          until.store(timed_by + hold, std::memory_order_release);
        }
        return done.load(std::memory_order_acquire);
      },
      progress);
  const std::uint64_t over = counter_now();
  holder.join();
  TimedWait out;
  out.sample_longest = c.clock.sample_longest.load();
  out.job_excess = c.clock.job_excess.load();
  out.total = c.clock.total.load();
  out.waits = c.clock.waits.load();
  out.wait_most = over - begun;
  out.busy_most = timed_by - before;
  out.busy_least = begun - built;
  return out;
}

}  // namespace

// Claim: a wait held for a set time shows in participant 0's record for its site, to the counter's
// resolution: at wait_count and wait_capture as the longest single wait, at wait_subblock as the excess over
// the busy time before it, never as the other site's measure; no shorter than the hold, which begins once
// the wait is timed, and no longer than the wait was. Method: held_wait() at each site with a 5 ms hold; the
// job site also with 2 ms of busy time first (the excess is the wait less that), and with a hold shorter
// than the busy time (no excess). Every bound is the counter's own stamp around the policy's, so a thread
// that loses its core breaks none; 1 us is allowed for two cores' counters a few ticks apart (a virtual
// machine's).
TEST_CASE("timed spin: a wait held for a set time shows in participant 0's record for its site",
          "[timed_spin][records][tsan]") {
  const bdsm::pools::CounterInfo info = bdsm::pools::counter_info();
  if (info.source == bdsm::pools::CounterSource::none)
    SKIP("no usable counter here: the spin-count fallback runs");
  if (cores() < 2) SKIP("one core: the holder needs a core of its own");
  using bdsm::pools::ticks_between;
  const double hold_s = 5e-3;
  const auto ticks = [&info](double seconds) { return static_cast<std::uint64_t>(seconds * info.hz); };
  const std::uint64_t skew = ticks(1e-6);
  for (const auto what : {bdsm::rt::Switch::wait_count, bdsm::rt::Switch::wait_capture}) {
    INFO("site " << static_cast<int>(what));
    const TimedWait w = held_wait(what, hold_s, 0.0);
    CHECK(w.waits == 1);
    CHECK(w.sample_longest + skew >= ticks(hold_s));
    CHECK(w.sample_longest <= w.wait_most + skew);
    CHECK(w.job_excess == 0);
    CHECK(w.total == w.sample_longest);
  }
  for (const double busy_s : {0.0, 2e-3}) {
    INFO("the job site after " << 1e3 * busy_s << " ms of busy time");
    const TimedWait j = held_wait(bdsm::rt::Switch::wait_subblock, hold_s, busy_s);
    CHECK(j.waits == 1);
    CHECK(j.sample_longest == 0);
    CHECK(j.job_excess + j.busy_most + skew >= ticks(hold_s));
    CHECK(j.job_excess <= ticks_between(j.busy_least, j.wait_most) + skew);
    CHECK(j.total + skew >= ticks(hold_s));
    CHECK(j.total <= j.wait_most + skew);
  }
  // A wait shorter than the busy time before it: no excess (unless the wait was stretched past it).
  const TimedWait n = held_wait(bdsm::rt::Switch::wait_subblock, 1e-3, 3e-3);
  CHECK(n.waits == 1);
  if (n.wait_most + skew < n.busy_least) CHECK(n.job_excess == 0);
}

// ===========================================================================================================
// The workers' class
// ===========================================================================================================

namespace {

/// The kernel's bounds (50 us, 50 ms) in this machine's ticks, and the periods the plan names: 0, 1, 2
/// and 4 samples, and 32 to 8,192 by powers of two, at 44.1, 48 and 96 kHz.
std::vector<double> plan_periods() {
  std::vector<double> out;
  for (const double rate : {44100.0, 48000.0, 96000.0}) {
    for (const int n : {0, 1, 2, 4, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192}) out.push_back(n / rate);
  }
  return out;
}

}  // namespace

// Claim: the clamp (thread_class.hpp) gives, for every period the plan names, a constraint of max(period,
// 50 us) and a computation in [max(constraint / 2 or 50 ms, 50 us), min(constraint, 50 ms)], which the
// kernel takes as it is; the requested computation is kept where it fits; the four regimes (below 100 us,
// the half rule, the 50 ms ceiling, beyond 100 ms) are each reached. Pure: on every platform, with
// Apple silicon's timebase (125/3) and with nanoseconds (1/1). The mutants W10 (no 50 ms ceiling) and
// W10b (no 50 us floor) fail it.
TEST_CASE("thread classes: the clamp at 0-8,192 samples and 44.1-96 kHz, its bounds and regimes",
          "[thread_class][clamp][W10]") {
  for (const bdsm::pools::MachTimebase tb :
       {bdsm::pools::MachTimebase{125, 3}, bdsm::pools::MachTimebase{1, 1}}) {
    const bdsm::pools::TimeConstraintLimits lim{bdsm::pools::mach_ticks(50e-6, tb),
                                                bdsm::pools::mach_ticks(50e-3, tb)};
    int floor = 0, half = 0, ceiling = 0, beyond = 0;
    for (const double period_s : plan_periods()) {
      const std::uint32_t period = bdsm::pools::mach_ticks(period_s, tb);
      for (const std::uint32_t x : {0U, period / 4, period / 2, period, period * 2}) {
        INFO("timebase " << tb.numer << "/" << tb.denom << ", period " << period_s * 1e6 << " us, x " << x);
        const TimeConstraint c = bdsm::pools::clamp_time_constraint(TimeConstraint{period, x, 12345}, lim);
        CHECK(c.period == period);
        CHECK(c.constraint == std::max(period, lim.min_computation));
        CHECK(c.computation >= lim.min_computation);  // W10b: none below 50 us
        CHECK(c.computation <= lim.max_computation);  // W10: none above 50 ms
        CHECK(c.computation <= c.constraint);
        CHECK(c.computation >=
              std::min(c.constraint / 2, lim.max_computation));  // what the kernel would raise it to
        if (x >= c.constraint / 2 && x >= lim.min_computation &&
            x <= std::min(c.constraint, lim.max_computation)) {
          CHECK(c.computation == x);  // a request that fits is kept
        }
        if (period < 2 * lim.min_computation)
          ++floor;
        else if (c.constraint / 2 > lim.max_computation)
          ++beyond;
        else if (c.computation == lim.max_computation)
          ++ceiling;
        else
          ++half;
      }
    }
    CHECK(floor > 0);
    CHECK(half > 0);
    CHECK(ceiling > 0);
    CHECK(beyond > 0);
  }
  // The pending declaration: the period, a busy share of one, clamped.
  const TimeConstraint p = bdsm::pools::pending_time_constraint(128.0 / 48000.0);
  const TimeConstraint q = bdsm::pools::clamp_time_constraint(TimeConstraint{p.period, p.period, 0});
  CHECK(p == q);
  CHECK(bdsm::pools::pending_time_constraint(0.0) == bdsm::pools::pending_time_constraint(std::nan("")));
}

#if defined(__APPLE__)
// Claim: every pending declaration the plan names (0, 1, 2, 4 and 32-8,192 samples at 44.1, 48 and
// 96 kHz) is accepted by the kernel and reads back as declared. Method: each on a fresh thread
// (declare_own_time_constraint, whose read-back compares), so no thread carries two. The mutants W10 and
// W10b fail the declarations of 4,096 and 8,192 samples, and of periods below 50 us.
TEST_CASE(
    "thread classes: time constraints for 0 to 8,192 samples at 44.1, 48 and 96 kHz, declared and read back",
    "[thread_class][time_constraint][W10]") {
  for (const double period_s : plan_periods()) {
    INFO("period " << period_s * 1e6 << " us");
    const TimeConstraint tc = bdsm::pools::pending_time_constraint(period_s);
    Status got = Status::not_ready;
    TimeConstraint back{};
    std::thread t([&] {
      got = bdsm::pools::declare_own_time_constraint(tc);
      (void)bdsm::pools::read_time_constraint(pthread_self(), back);
    });
    t.join();
    CHECK(got == Status::ok);
    CHECK(back == tc);
  }
  // An invalid value (a computation of 0) is refused by the kernel, and the thread keeps none.
  Status bad = Status::ok;
  bool has = true;
  std::thread t([&] {
    bad = bdsm::pools::declare_own_time_constraint(TimeConstraint{0, 0, 0});
    TimeConstraint none{};
    has = bdsm::pools::read_time_constraint(pthread_self(), none);
  });
  t.join();
  CHECK(bad == Status::invalid_argument);
  CHECK_FALSE(has);
}

// Claim: a thread's own time constraint, read through its port (read_thread_class), is copied to every
// worker through their ports (apply_caller_class), clamped, and reads back on each; before that the pool
// is pending and admits no worker (P = 1 for the word: the twin's bits, no join); after it, blocks at P =
// 3 admit both workers. Method: a test thread declares 128 samples at 48 kHz with computation a quarter
// (the clamp raises it to half); the pool's workers pending at 1,156 samples.
TEST_CASE("thread classes: a thread's time constraint copied to the workers through their ports",
          "[thread_class][time_constraint][rt_pool][tsan]") {
  if (max_spin_p() < 3) SKIP("fewer than 3 cores: two spinning workers beside the caller");
  const bdsm::pools::MachTimebase tb = bdsm::pools::mach_timebase();
  const std::uint32_t period = bdsm::pools::mach_ticks(128.0 / 48000.0, tb);
  CallerClass caller;
  std::thread host([&] {
    (void)bdsm::pools::declare_own_time_constraint(TimeConstraint{period, period / 4, period});
    caller = bdsm::pools::read_thread_class(pthread_self());
  });
  host.join();
  REQUIRE(caller.cls == ThreadClass::realtime);
  CHECK(caller.constraint.period == period);
  RtPool pool(3, rt_timing());
  REQUIRE(pool.start(realtime_setup(), 2) == Status::ok);
  CHECK(pool.class_pending());
  CHECK(pool.class_matched() == 2);  // the pending declaration took
  CHECK(pool.ready_workers() == 0);
  TimeConstraint pending{};
  REQUIRE(bdsm::pools::read_time_constraint(pool.handle(1), pending));
  CHECK(pending == bdsm::pools::pending_time_constraint(1156.0 / 48000.0));
  const Shape shape{3, true, true, 3};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard("time constraints copied", pool, &job);
  std::mt19937_64 rng(31);
  // 1. Pending: blocks at P = 3 admit none (no word); the jobs run on the caller alone.
  for (std::uint64_t b = 0; b < 20; ++b) {
    REQUIRE(pool.begin_block(b, 3) == Status::ok);
    const int n = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(job.left_in_tick()));
    REQUIRE(job.run(n, 3) == Status::ok);
    twin.run(n);
    pool.end_block();
    REQUIRE(job.digest() == twin.job.digest());
    CHECK(pool.last_block().admitted == 0);
    CHECK(pool.last_block().seq == 0);
    wd.tick();
  }
  for (int w = 1; w <= 2; ++w) CHECK(pool.worker_counts(w).joins == 0);
  // 2. The caller's class, through each worker's port.
  REQUIRE(pool.apply_caller_class(caller) == Status::ok);
  CHECK_FALSE(pool.class_pending());
  CHECK(pool.ready_workers() == 2);
  const TimeConstraint want = bdsm::pools::clamp_time_constraint(caller.constraint);
  CHECK(want.computation == period / 2);  // the half rule raised the quarter
  for (int w = 1; w <= 2; ++w) {
    TimeConstraint got{};
    REQUIRE(bdsm::pools::read_time_constraint(pool.handle(w), got));
    CHECK(got == want);
  }
  // 3. Matched: blocks at P = 3 admit both, until each has joined (bounded).
  std::uint64_t b = 100;
  const bool joined = wait_until(
      [&] {
        REQUIRE(pool.begin_block(b++, 3) == Status::ok);
        const int n = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(job.left_in_tick()));
        REQUIRE(job.run(n, 3) == Status::ok);
        twin.run(n);
        pool.end_block();
        REQUIRE(job.digest() == twin.job.digest());
        CHECK(pool.last_block().admitted == 2);
        wd.tick();
        return pool.worker_counts(1).joins > 0 && pool.worker_counts(2).joins > 0;
      },
      kBoundS * kSlow);
  CHECK(joined);
}
#endif

// Claim: a real-time thread can leave its class by itself and be given it again (thread_class.hpp: the one
// way out): in between it reads as an ordinary thread, and on macOS the kernel runs it as one, below the
// real-time threads' priority of 97, so it holds no core against anybody. For a thread that is not real time
// the call is ok and changes nothing. Method: a thread of the test's own takes a time constraint (macOS), or
// is given SCHED_FIFO where the real-time limit allows it (Linux: CI's "[fifo]" step), leaves the class, and
// is given it again through its port or handle, as apply_caller_class gives it to a worker.
TEST_CASE("thread classes: a real-time thread that leaves its class, and gets it again",
          "[thread_class][rt_pool][class][fifo]") {
  const CallerClass caller = rt_caller();
  const auto give = [&caller]([[maybe_unused]] bdsm::pools::ThreadHandle t) {
#if defined(__APPLE__)
    return bdsm::pools::declare_time_constraint(t, bdsm::pools::clamp_time_constraint(caller.constraint));
#else
    return bdsm::pools::set_fifo(t, caller.policy, caller.priority);
#endif
  };
  Status ordinary = Status::not_ready, taken = Status::not_ready, left = Status::not_ready;
  CallerClass before, during, after, again;
  int priority_during = -1, priority_after = -1, priority_again = -1;
  std::atomic<int> step{0};  // 1: the thread has left its class; 2: it has been given it again
  std::thread host([&] {
    ordinary = bdsm::pools::leave_realtime();
    before = bdsm::pools::read_thread_class(pthread_self());
    taken = give(pthread_self());
    during = bdsm::pools::read_thread_class(pthread_self());
    priority_during = bdsm::pools::current_priority(pthread_self());
    left = bdsm::pools::leave_realtime();
    after = bdsm::pools::read_thread_class(pthread_self());
    priority_after = bdsm::pools::current_priority(pthread_self());
    step.store(1, std::memory_order_release);
    if (!wait_until([&] { return step.load(std::memory_order_acquire) == 2; }, kBoundS * kSlow)) return;
    again = bdsm::pools::read_thread_class(pthread_self());
    priority_again = bdsm::pools::current_priority(pthread_self());
  });
  const bool out = wait_until([&] { return step.load(std::memory_order_acquire) == 1; }, kBoundS * kSlow);
  const Status given = give(host.native_handle());
  step.store(2, std::memory_order_release);
  host.join();
  REQUIRE(out);
  CHECK(ordinary == Status::ok);
  CHECK(before.cls == ThreadClass::interactive);
  CHECK(left == Status::ok);
  CHECK(after.cls == ThreadClass::interactive);
  if (std::getenv("BDSM_P6_EXPECT_FIFO") != nullptr) REQUIRE(taken == Status::ok);
  if (taken != Status::ok) {
    WARN("the real-time class refused here (no real-time limit): only an ordinary thread's call is checked");
    return;
  }
  CHECK(during.cls == ThreadClass::realtime);
  CHECK(given == Status::ok);
  CHECK(again.cls == ThreadClass::realtime);
#if defined(__APPLE__)
  CHECK(priority_during >= 97);
  CHECK(priority_after < 97);
  CHECK(priority_again >= 97);
#endif
}

// Claim: a worker whose class call fails stays out of every block, one participant fewer, counted
// (class_failed); the others are admitted (the mask skips it), but none numbered from P up, whose index
// no job of the block's cap has a share for; if every worker's call fails the class cannot be matched:
// class_unmatched is set, no worker is ready, every block runs at P = 1 for the word, and a later call
// that succeeds admits them again. Method: a RealtimePool of min(4, the cores) participants, 3 at least,
// with the tests' fault point on one worker, worker 2 of 3 (so that a failed one sits among ready ones) or
// worker 1 of 2: its pending call (start) and its caller's call (apply_caller_class) fail (an invalid value
// the kernel refuses). Blocks at P, P - 1 and 2 in turn, against a model of the ready workers: the failed
// worker never joins, each other one does, in blocks with a share for it. Then another worker faulted
// instead; then every worker: none is ready, and the workers sleep; then none. The mutant W9 (a failed
// worker admitted) fails it. Where the system refuses the real-time class (Linux without the limit raised)
// the workers are interactive ones, the first fault their class's read-back, and the case says so.
TEST_CASE("realtime pool: a worker whose class call fails stays out, counted; none matched leaves all out",
          "[rt_pool][class][W9][tsan]") {
  const int p = rt_participants(4);
  if (p < 3) SKIP("fewer than 3 participants: no failed worker beside an admitted one");
  const int workers = p - 1;
  const int failed = workers >= 3 ? 2 : 1;
  const int other = failed == 1 ? 2 : 1;
  // The model: the ready workers as bits (worker w: bit w), and what a block at P = bp admits of them.
  std::uint64_t ready = 0;
  auto all_but = [workers](int out) {
    std::uint64_t m = 0;
    for (int w = 1; w <= workers; ++w) m |= w == out ? 0 : std::uint64_t{1} << static_cast<unsigned>(w);
    return m;
  };
  auto admits = [&ready](int bp) {
    return std::popcount(ready & ((std::uint64_t{1} << static_cast<unsigned>(bp)) - 1));
  };
  RtTestPool pool(p, rt_timing());
  pool.holds().fault_at[static_cast<std::size_t>(failed)].store(true);
  const bool realtime = realtime_granted();
  REQUIRE(pool.start(realtime ? realtime_setup() : WorkerSetup{}, workers) == Status::ok);
  if (realtime) {
    CHECK(pool.class_pending());
    CHECK(pool.class_failed() == 1);  // its pending declaration was refused
    REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
  } else {
    WARN("the system refuses the real-time class here: the fault is the interactive read-back's");
  }
  ready = all_but(failed);
  CHECK(pool.class_failed() == 1);
  CHECK(pool.class_matched() == workers - 1);
  CHECK(pool.ready_workers() == workers - 1);
  CHECK(pool.ready_mask() == ready);
  const Shape shape{3, true, true, p};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard("class failure", pool, &job);
  std::mt19937_64 rng(41);
  std::uint64_t id = 0;
  // One block at P = bp with one job, against the twin; it must admit what the model says. A machine that
  // stood still for more than a tenth of a second in the block before has made the workers give their class
  // up (rule 1 of the guard; GitHub's Macs do that now and then): they get it back first, but for the failed
  // one, whose call fails again.
  auto block = [&](int bp) {
    INFO("block " << id << " at P = " << bp);
    if (ready != 0 && pool.gave_up() != 0) {
      REQUIRE(wait_until([&] { return all_parked(pool, workers); }, kBoundS * kSlow));
      REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
    }
    const int want = admits(bp);
    REQUIRE(pool.begin_block(id++, bp) == Status::ok);
    CHECK(pool.admitted() == want);
    const int n = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(job.left_in_tick()));
    REQUIRE(job.run(n, bp) == Status::ok);
    twin.run(n);
    pool.end_block();
    REQUIRE(job.digest() == twin.job.digest());
    CHECK(pool.last_block().wanted == want);
    CHECK(pool.last_block().admitted == want);
    CHECK((pool.last_block().seq != 0) == (want > 0));  // none admitted: no word changed
    wd.tick();
  };
  for (int k = 0; k < 200; ++k) {
    block(p);
    if (k % 4 == 1) block(p - 1);  // the last worker is participant P - 1: no share in a job of P - 1
    if (k % 4 == 3) block(2);
  }
  // More until every worker but the failed has joined one, within the bound.
  auto others_joined = [&] {
    for (int w = 1; w <= workers; ++w) {
      if (w != failed && pool.worker_counts(w).joins == 0) return false;
    }
    return true;
  };
  for (const TimeBound on(kBoundS * kSlow); on.left() && !others_joined();) block(p);
  const WorkerCounts cf = pool.worker_counts(failed);
  INFO("worker " << failed << " of " << workers << ": joins " << cf.joins << ", declines " << cf.declines);
  CHECK(cf.joins == 0);  // W9: it joins
  CHECK(job.units_run(failed) == 0);
  for (int w = 1; w <= workers; ++w) {
    INFO("worker " << w);
    if (w != failed) CHECK(pool.worker_counts(w).joins > 0);
  }
  if (realtime) {
    // The other worker faulted instead.
    pool.holds().clear_faults();
    pool.holds().fault_at[static_cast<std::size_t>(other)].store(true);
    REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
    ready = all_but(other);
    CHECK(pool.ready_mask() == ready);
    for (int k = 0; k < 20; ++k) {
      for (int bp = 2; bp <= p; ++bp) block(bp);
    }
    // Every worker faulted: the class cannot be matched at all. The workers are left asleep, not stopped:
    // blocks may be running.
    auto joins = [&] {
      std::uint64_t n = 0;
      for (int w = 1; w <= workers; ++w) n += pool.worker_counts(w).joins;
      return n;
    };
    for (int w = 1; w <= workers; ++w) pool.holds().fault_at[static_cast<std::size_t>(w)].store(true);
    CHECK(pool.apply_caller_class(rt_caller()) == Status::not_ready);
    ready = 0;
    CHECK(pool.class_unmatched());
    CHECK_FALSE(pool.class_pending());
    CHECK(pool.class_failed() == workers);
    CHECK(pool.workers() == workers);
    CHECK(pool.ready_workers() == 0);
    const std::uint64_t joined = joins();
    for (int k = 0; k < 20; ++k) block(p);
    CHECK(joins() == joined);
    // None faulted: matched again.
    pool.holds().clear_faults();
    REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
    ready = all_but(0);
    CHECK_FALSE(pool.class_unmatched());
    CHECK(pool.ready_workers() == workers);
    for (int k = 0; k < 20; ++k) block(p);
  }
  pool.holds().clear_faults();
}

// Claim: apply_caller_class and set_budget may be called while the caller's blocks run (a front end's
// monitor, off the audio thread): nothing of the caller's is touched, also when every worker's class call
// fails, and the jobs keep the twin's bits. Method: a caller thread runs blocks of one job at random P
// back to back, each checked against the twin; meanwhile the owner applies the caller's class, with no
// worker, some workers or every worker made to fail, and attaches or detaches a budget, 200 times (50
// under ThreadSanitizer, which would report a race with the caller's state).
TEST_CASE("realtime pool: the class and the budget changed while the caller's blocks run",
          "[rt_pool][class][budget][tsan]") {
  if (!realtime_granted()) SKIP("the system refuses the real-time class here: there is no class to apply");
  if (rt_participants(3) < 3) SKIP("fewer than 3 participants: two spinning workers beside the caller");
  RtTestPool pool(3, rt_timing());
  REQUIRE(pool.start(realtime_setup(), 2) == Status::ok);
  const Shape shape{3, true, true, 3};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  Twin twin(shape);
  ProcessBudget budget(1);
  bdsmtest::Watchdog wd = guard("the class changed under blocks", pool, &job);
  std::atomic<bool> done{false};
  std::atomic<long> blocks{0};
  std::atomic<int> errors{0};
  std::thread caller([&] {
    std::mt19937_64 rng(61);
    for (std::uint64_t b = 0; !done.load(std::memory_order_relaxed); ++b) {
      const int p = 1 + static_cast<int>(rng() % 3);
      const int n = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(job.left_in_tick()));
      if (pool.begin_block(b, p) != Status::ok || job.run(n, p) != Status::ok) errors.fetch_add(1);
      pool.end_block();
      if (!bdsmtest::block_pool::twin_run(twin, n)) errors.fetch_add(1);
      if (job.digest() != twin.job.digest()) errors.fetch_add(1);
      if (pool.last_block().admitted > p - 1) errors.fetch_add(1);
      blocks.fetch_add(1);
      wd.tick();
    }
  });
  std::mt19937_64 rng(62);
  const int changes = kTsan ? 50 : 200;
  int all_failed = 0;
  int statuses_wrong = 0;
  for (int k = 0; k < changes; ++k) {
    const unsigned fail = static_cast<unsigned>(rng() % 4);  // bit w - 1: worker w's call fails
    for (int w = 1; w <= 2; ++w)
      pool.holds().fault_at[static_cast<std::size_t>(w)].store(((fail >> (w - 1)) & 1U) != 0);
    if (fail == 3) ++all_failed;
    if (pool.apply_caller_class(rt_caller()) != (fail == 3 ? Status::not_ready : Status::ok))
      ++statuses_wrong;
    pool.set_budget(rng() % 2 == 0 ? &budget : nullptr);
    std::this_thread::sleep_for(std::chrono::microseconds(200));
  }
  done.store(true);
  caller.join();
  pool.holds().clear_faults();
  INFO(blocks.load() << " blocks, " << all_failed << " of " << changes << " changes matched no worker");
  CHECK(errors.load() == 0);
  CHECK(statuses_wrong == 0);
  CHECK(all_failed > 0);
  CHECK(blocks.load() > 0);
  CHECK(budget.available() == budget.total());  // every grant came back
}

#if defined(__linux__)
// Claim: a thread's class is its policy, whatever SCHED_RESET_ON_FORK says beside it (plain_policy: the
// kernel returns the flag in the policy's value, and rtkit makes only threads that carry it real time, so a
// host's audio thread may): SCHED_OTHER with the flag reads interactive, SCHED_FIFO with it real time with
// the plain policy and its priority, and a pool's worker takes that class. Method: a thread of the test's
// own, which may not clear the flag again, sets each on itself and reads its class; SCHED_FIFO only where
// the real-time limit allows it (CI's "[fifo]" step, where BDSM_P6_EXPECT_FIFO makes a refusal a failure).
TEST_CASE("thread classes, Linux: the reset-on-fork flag beside a policy does not hide the class",
          "[thread_class][rt_pool][class][fifo]") {
  int other_set = -1, fifo_set = -1;
  bdsm::pools::OwnClass own{};
  bool own_interactive = false;
  CallerClass other{}, fifo{};
  std::thread host([&] {
    sched_param param{};
    other_set = pthread_setschedparam(pthread_self(), SCHED_OTHER | SCHED_RESET_ON_FORK, &param);
    own = bdsm::pools::read_own_class();
    own_interactive = bdsm::pools::own_class_is(ThreadClass::interactive);
    other = bdsm::pools::read_thread_class(pthread_self());
    param.sched_priority = 7;
    fifo_set = pthread_setschedparam(pthread_self(), SCHED_FIFO | SCHED_RESET_ON_FORK, &param);
    if (fifo_set == 0) fifo = bdsm::pools::read_thread_class(pthread_self());
  });
  host.join();
  REQUIRE(other_set == 0);
  CHECK(own.policy == SCHED_OTHER);
  CHECK_FALSE(own.realtime);
  CHECK(own_interactive);
  CHECK(other.cls == ThreadClass::interactive);
  CHECK(other.policy == SCHED_OTHER);
  if (std::getenv("BDSM_P6_EXPECT_FIFO") != nullptr) REQUIRE(fifo_set == 0);
  if (fifo_set != 0) {
    WARN("SCHED_FIFO refused here (no real-time limit): only SCHED_OTHER with the flag is checked");
    return;
  }
  CHECK(fifo.cls == ThreadClass::realtime);
  CHECK(fifo.policy == SCHED_FIFO);
  CHECK(fifo.priority == 7);
  if (rt_participants(2) < 2) return;
  RtPool pool(2, rt_timing());
  REQUIRE(pool.start(realtime_setup(), 1) == Status::ok);
  REQUIRE(pool.apply_caller_class(fifo) == Status::ok);
  const CallerClass worker = bdsm::pools::read_thread_class(pool.handle(1));
  CHECK(worker.policy == SCHED_FIFO);
  CHECK(worker.priority == 7);
}

// Claim: on Linux, without the real-time limit, the real-time class cannot be matched at all: start()
// returns not_ready with class_unmatched and no worker, and the pool runs every block on the caller with
// the twin's bits (P = 1 for the word); with the limit raised (CI's "[fifo]" step, the P6 plan's question
// 8(b)), FIFO workers are made, pending, then matched to a FIFO caller's policy and priority through their
// handles, and blocks at P = 2 and 3 run with them; with the limit or without, a pool that would put a FIFO
// participant on every usable CPU is refused (invalid_argument: one stays free). Method: the caller makes
// itself SCHED_FIFO at priority 10 if it may; the pool's workers pending at priority 1, then given the
// caller's class. BDSM_P6_EXPECT_FIFO (that CI step sets it) makes a refusal a failure, so the step cannot
// pass on the unprivileged half.
TEST_CASE("realtime pool, Linux: SCHED_FIFO refused without privilege (class_unmatched), matched with it",
          "[rt_pool][class][fifo][tsan]") {
  sched_param param{};
  param.sched_priority = 10;
  const bool privileged = pthread_setschedparam(pthread_self(), SCHED_FIFO, &param) == 0;
  if (std::getenv("BDSM_P6_EXPECT_FIFO") != nullptr) REQUIRE(privileged);
  {
    RtPool crowded(bdsm::pools::read_topology().usable_cpus + 1, rt_timing());
    CHECK(crowded.start(realtime_setup(), most_realtime_workers() + 1) == Status::invalid_argument);
    CHECK_FALSE(crowded.class_unmatched());
    CHECK(crowded.workers() == 0);
  }
  const int p = std::min(rt_participants(3), most_realtime_workers() + 1);
  if (p < 2) SKIP("fewer than 3 usable CPUs: no real-time worker beside the caller with one left free");
  RtPool pool(3, rt_timing());
  const Status started = pool.start(realtime_setup(), p - 1);
  const Shape shape{3, true, true, 3};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard("SCHED_FIFO", pool, &job);
  std::mt19937_64 rng(51);
  auto blocks = [&](int bp, int count, std::uint64_t first) {
    for (int b = 0; b < count; ++b) {
      REQUIRE(pool.begin_block(first + static_cast<std::uint64_t>(b), bp) == Status::ok);
      const int n = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(job.left_in_tick()));
      REQUIRE(job.run(n, bp) == Status::ok);
      twin.run(n);
      pool.end_block();
      REQUIRE(job.digest() == twin.job.digest());
      wd.tick();
    }
  };
  if (!privileged) {
    WARN("SCHED_FIFO refused here (no real-time limit): class_unmatched, P = 1, reported");
    CHECK(started == Status::not_ready);
    CHECK(pool.class_unmatched());
    CHECK(pool.workers() == 0);
    blocks(3, 50, 0);
    CHECK(pool.last_block().admitted == 0);
    return;
  }
  REQUIRE(started == Status::ok);
  CHECK(pool.class_pending());
  const CallerClass caller = bdsm::pools::read_thread_class(pthread_self());
  REQUIRE(caller.cls == ThreadClass::realtime);
  CHECK(caller.policy == SCHED_FIFO);
  CHECK(caller.priority == 10);
  for (int w = 1; w < p; ++w) {
    const CallerClass pending = bdsm::pools::read_thread_class(pool.handle(w));
    CHECK(pending.policy == SCHED_FIFO);
    CHECK(pending.priority == bdsm::pools::kPendingFifoPriority);
  }
  REQUIRE(pool.apply_caller_class(caller) == Status::ok);
  for (int w = 1; w < p; ++w) {
    const CallerClass matched = bdsm::pools::read_thread_class(pool.handle(w));
    CHECK(matched.policy == SCHED_FIFO);
    CHECK(matched.priority == 10);
  }
  for (int bp = 2; bp <= p; ++bp) blocks(bp, 200, static_cast<std::uint64_t>(1000 * bp));
  // More until every worker has joined one, within the bound.
  auto all_joined = [&] {
    for (int w = 1; w < p; ++w) {
      if (pool.worker_counts(w).joins == 0) return false;
    }
    return true;
  };
  std::uint64_t more = 100000;
  for (const TimeBound on(kBoundS * kSlow); on.left() && !all_joined();) blocks(p, 1, more++);
  for (int w = 1; w < p; ++w) CHECK(pool.worker_counts(w).joins > 0);
  param.sched_priority = 0;
  pthread_setschedparam(pthread_self(), SCHED_OTHER, &param);
}
#endif

// ===========================================================================================================
// The block's records, and the rules on a real pool's blocks
// ===========================================================================================================

namespace {

/// The jobs these cases run: a control tick's 32 samples (a job never crosses a tick, rule R10), so the
/// job's sample time stays on a tick's start.
constexpr int kHoldSamples = bdsm::kControlPeriod;
/// The period these cases give the rules: 32 samples at 48 kHz, 667 us (the stall threshold there is
/// max(167 us, 250 us) = 250 us; the late threshold max(67 us, 100 us) = 100 us).
constexpr double kHoldPeriodS = kHoldSamples / 48000.0;

/// Runs HoldJob jobs of kHoldSamples at P = p on `pool`, a block each, until `want()` is true after one (a
/// worker took the held unit), for at most kBoundS (x kSlow); returns the statistics of the last block, and
/// whether `want` held.
template <class Pool, class Want>
std::pair<BlockStats, bool> hold_until(Pool& pool, HoldJob& job, int p, std::uint64_t& id, Want&& want) {
  const TimeBound on(kBoundS * kSlow);
  do {
    REQUIRE(hold_block(pool, job, id++, p, kHoldSamples) == Status::ok);
    if (want()) return {pool.last_block(), true};
  } while (on.left());
  return {pool.last_block(), false};
}

/// The most held blocks a case tries for one that shows the hold (hold_shown).
constexpr int kHoldTries = 10;
/// Held blocks (hold_until, a worker having held a unit once `holds()` has grown), until `shows`
/// says one's statistics show the hold, at most kHoldTries; returns the last. A caller that loses its core
/// while the worker holds the unit waits less for it, so one held block may show nothing.
template <class Pool, class Count, class Shows>
BlockStats hold_shown(Pool& pool, HoldJob& job, int p, std::uint64_t& id, Count&& holds, Shows&& shows) {
  BlockStats out;
  for (int t = 0; t < kHoldTries; ++t) {
    const int before = holds();
    const auto [s, held] = hold_until(pool, job, p, id, [&] { return holds() > before; });
    REQUIRE(held);
    out = s;
    if (shows(out)) break;
  }
  return out;
}

/// The sum of one of the workers' counts.
template <class Pool>
std::uint64_t sum_of(const Pool& pool, int workers, std::uint64_t WorkerCounts::* count) {
  std::uint64_t n = 0;
  for (int w = 1; w <= workers; ++w) n += pool.worker_counts(w).*count;
  return n;
}

/// The serial twin of a HoldJob run: the same jobs on SerialExecutor.
struct HoldTwin {
  bdsm::rt::SerialExecutor ex;  ///< one participant
  HoldJob job;                  ///< the twin's job
  explicit HoldTwin(int max_participants) : job(max_participants) {
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<bdsm::rt::SerialSync>(ex) == Status::ok);
  }
  /// One job of n samples.
  void run(int n) {
    REQUIRE(ex.begin_block(0, 1) == Status::ok);
    REQUIRE(job.run(n, 1) == Status::ok);
    ex.end_block();
  }
};

}  // namespace

// Claim: a block's records through the pool: the counter's stamps (end after start, the duration
// between, each worker that joined at or after the start, the latest join its maximum, -1 for the
// others); every participant's units under TimedSpin (none under SpinWait, which counts nothing); a unit
// held on a worker for 3 ms at a sample-scope site in participant 0's sample_longest, and on the plain
// unit in its job_excess (2 ms and 1.5 ms at least: the hold less the time before participant 0 waited);
// the serial twin's bits throughout. Method: HoldJob on a RealtimePool<TimedSpin> at P = min(4, cores),
// jobs of 32 samples until a worker took the held unit (bounded), then the block's statistics; the first
// of at most 10 held blocks that shows the hold counts.
TEST_CASE("realtime pool: the block's stamps, units and participant 0's waits through the pool",
          "[rt_pool][records][tsan]") {
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no usable counter here");
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  RtPool pool(p, rt_timing());
  bool realtime = false;
  REQUIRE(start_workers(pool, p - 1, realtime));
  HoldJob job(p);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  HoldTwin twin(p);
  bdsmtest::Watchdog wd = guard("the block's records", pool);
  std::uint64_t id = 0;
  // 1. Plain blocks: the stamps and the units.
  for (int k = 0; k < 50; ++k) {
    REQUIRE(hold_block(pool, job, id++, p, kHoldSamples) == Status::ok);
    twin.run(kHoldSamples);
    const BlockStats& s = pool.last_block();
    REQUIRE(s.timed);
    CHECK(s.end > s.start);
    CHECK(s.duration_s > 0.0);
    std::uint64_t units = 0;
    for (int q = 0; q < p; ++q) units += s.units[static_cast<std::size_t>(q)];
    CHECK(units >= static_cast<std::uint64_t>(kHoldSamples) *
                       HoldJob::kRows);  // every row unit, and the plain one, counted by someone
    double latest = -1.0;
    for (int w = 1; w < p; ++w) {
      const double j = s.join_s[static_cast<std::size_t>(w)];
      CHECK(j >= -1.0);
      if (j >= 0.0) latest = std::max(latest, j);
    }
    CHECK(s.last_join_s == latest);
    CHECK(s.join_s[0] == -1.0);
    wd.tick();
  }
  REQUIRE(job.digest() == twin.job.digest());
  // 2. A row unit held 3 ms on a worker: participant 0's longest sample-scope wait.
  HoldJob::Config c;
  c.sample_hold_s = 3e-3;
  c.hold_samples = 1;
  job.set(c);
  const BlockStats rs = hold_shown(
      pool, job, p, id, [&] { return job.row_holds(); },
      [](const BlockStats& s) { return s.p0.sample_longest_s >= 2e-3; });
  INFO("held row: sample_longest " << rs.p0.sample_longest_s * 1e3 << " ms, total " << rs.p0.total_s * 1e3
                                   << " ms, waits " << rs.p0.waits);
  CHECK(rs.p0.sample_longest_s >= 2e-3);
  CHECK(rs.p0.waits >= 1);
  CHECK(rs.p0.total_s >= rs.p0.sample_longest_s);
  // 3. The plain unit held 3 ms on a worker: participant 0's job-scope excess.
  c = HoldJob::Config{};
  c.sub_hold_s = 3e-3;
  job.set(c);
  const BlockStats ss = hold_shown(
      pool, job, p, id, [&] { return job.sub_holds(); },
      [](const BlockStats& s) { return s.p0.job_excess_s >= 1.5e-3; });
  INFO("held plain unit: job_excess " << ss.p0.job_excess_s * 1e3 << " ms, total " << ss.p0.total_s * 1e3
                                      << " ms");
  CHECK(ss.p0.job_excess_s >= 1.5e-3);  // the hold less participant 0's busy time (its 32 samples)
  job.set(HoldJob::Config{});
  // The bits: every job above on the pool against the same jobs on the twin.
  HoldTwin replay(p);
  for (std::uint64_t k = 0; k < id; ++k) replay.run(kHoldSamples);
  CHECK(job.digest() == replay.job.digest());
  // 4. SpinWait counts nothing and times nothing: the same blocks on a spin pool's records.
  bdsm::pools::BlockPool<bdsm::rt::SpinWait> spin(p, rt_timing());
  REQUIRE(spin.start(WorkerSetup{}, p - 1) == Status::ok);
  HoldJob sj(p);
  REQUIRE(sj.init() == Status::ok);
  REQUIRE(sj.bind<bdsm::rt::SpinWait>(spin) == Status::ok);
  for (int k = 0; k < 10; ++k)
    REQUIRE(hold_block(spin, sj, static_cast<std::uint64_t>(k), p, kHoldSamples) == Status::ok);
  CHECK(spin.last_block().units[0] == 0);
  CHECK(spin.last_block().p0.waits == 0);
  CHECK(spin.last_block().timed);  // the stamps are the pool's, whatever the policy
  if (!realtime) WARN("the system refuses the real-time class here: interactive workers (realtime-normal)");
}

// Claim: a stop() inside an open block loses none of the block's statistics: the workers that had joined it
// count as joined, with the units they ran and their joins' stamps, though no worker runs any more when
// end_block reads their records; the block's later jobs run on the caller alone, with the twin's bits.
// Method: HoldJob at P = min(4, cores), a row unit held 200 us on a worker in every sample, so that workers
// take units; jobs in one block until a worker held one, stop(), one more job, end_block(). If the machine
// stops the caller for a twentieth of a second before that, the workers leave the block, as they should: then
// the scene begins again in another one.
TEST_CASE("realtime pool: a stop inside a block keeps the block's records", "[rt_pool][records][tsan]") {
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  RtPool pool(p, rt_timing());
  bool realtime = false;
  REQUIRE(start_workers(pool, p - 1, realtime));
  HoldJob job(p);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  HoldTwin twin(p);
  bdsmtest::Watchdog wd = guard("a stop inside a block", pool);
  HoldJob::Config c;
  c.sample_hold_s = 200e-6;
  c.hold_samples = kHoldSamples;
  job.set(c);
  // How often a worker has left a block before its end: idle past the spin cap, or the block far too late.
  const auto left = [&] {
    return sum_of(pool, p - 1, &WorkerCounts::early_parks) + sum_of(pool, p - 1, &WorkerCounts::too_late);
  };
  std::uint64_t id = 0, known = 0;
  REQUIRE(pool.begin_block(id, p) == Status::ok);
  int jobs = 0;
  for (const TimeBound on(kBoundS * kSlow); on.left() && job.row_holds() == 0; ++jobs) {
    if (const std::uint64_t now = left(); now != known) {
      known = now;
      pool.end_block();
      REQUIRE(wait_until([&] { return all_parked(pool, p - 1); }, kBoundS * kSlow));
      if (pool.gave_up() != 0) REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
      REQUIRE(pool.begin_block(++id, p) == Status::ok);
    }
    REQUIRE(job.run(kHoldSamples, p) == Status::ok);
  }
  REQUIRE(job.row_holds() > 0);
  pool.stop();
  REQUIRE(job.run(kHoldSamples, p) == Status::ok);
  pool.end_block();
  const BlockStats& s = pool.last_block();
  std::uint64_t units = 0;
  for (int w = 1; w < p; ++w) units += s.units[static_cast<std::size_t>(w)];
  CHECK(s.admitted == p - 1);
  CHECK(s.joined >= 1);
  CHECK(units >= 1);
  CHECK(s.joined + s.rested + s.absent == s.admitted);
  if (s.timed) CHECK(s.last_join_s >= 0.0);
  for (int k = 0; k < jobs + 1; ++k) twin.run(kHoldSamples);
  CHECK(job.digest() == twin.job.digest());
}

// Claim: the stall detector fires on a unit held on a worker at a sample-scope site and at the job-scope
// site, and not on a slow but progressing unit (100 us in each of 32 samples: each wait short, their
// total up to 3.2 ms) nor on a balanced block (participant 0 as busy as the worker's unit). A thread that
// loses its core in such a block makes one wait long, and then the detector is right to fire, as it does in
// many blocks on a loaded machine (15 of 20 beside other builds, 2026-12-22). So its answer is held against
// each block's own longest wait, and the blocks go on until three of each kind had none past the threshold:
// the slow ones with twice the threshold in all, on which a detector that judged the total would fire.
// Such blocks may not come where the pool's threads fill the cores, nor where other programs leave the worker
// so little of them that it held the unit in fewer than half of the blocks: reported, not judged. Method:
// HoldJob at P = min(4, cores) with each configuration, jobs until a worker took the held unit, the detector
// fed that block (period 32 samples at 48 kHz).
TEST_CASE("realtime pool: the stall detector fires on a held unit at either site, not on slow progress",
          "[rt_pool][stall][tsan]") {
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no usable counter here");
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  const bool full = p >= cores();
  RtPool pool(p, rt_timing());
  bool realtime = false;
  REQUIRE(start_workers(pool, p - 1, realtime));
  HoldJob job(p);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  bdsmtest::Watchdog wd = guard("the stall detector", pool);
  std::uint64_t id = 0;
  // Fires: the held row (3 ms), the held plain unit (3 ms).
  for (const bool sample_site : {true, false}) {
    INFO((sample_site ? "a held row unit" : "a held plain unit"));
    HoldJob::Config c;
    if (sample_site) {
      c.sample_hold_s = 3e-3;
      c.hold_samples = 1;
    } else {
      c.sub_hold_s = 3e-3;
    }
    job.set(c);
    bdsm::pools::StallDetector d;
    (void)hold_shown(
        pool, job, p, id, [&] { return sample_site ? job.row_holds() : job.sub_holds(); },
        [&](const BlockStats& s) { return d.after_block(s, kHoldPeriodS); });
    CHECK(d.firings() == 1);
    CHECK(d.cap(p) == 1);
    wd.tick();
  }
  // Does not fire: 100 us in each of 32 samples; and a balanced block. `quiet`: blocks with no wait past the
  // threshold.
  const double limit = bdsm::pools::StallDetector{}.threshold_s(kHoldPeriodS);
  struct Kind {
    int blocks = 0, fired = 0, quiet = 0;
  };
  Kind slow, balanced;
  const auto judge = [&](Kind& kind, double least_total_s) {
    const BlockStats& s = pool.last_block();
    const bool long_wait = s.p0.sample_longest_s > limit || s.p0.job_excess_s > limit;
    INFO("longest waits " << 1e6 * s.p0.sample_longest_s << " us (samples), " << 1e6 * s.p0.job_excess_s
                          << " us (job); in all " << 1e6 * s.p0.total_s << " us");
    bdsm::pools::StallDetector d;
    const bool fired = d.after_block(s, kHoldPeriodS);
    CHECK(fired == long_wait);
    ++kind.blocks;
    if (fired) ++kind.fired;
    if (!long_wait && s.p0.total_s >= least_total_s) ++kind.quiet;
  };
  constexpr int kQuiet = 3;
  // The blocks the workers have joined, over all of them.
  const auto joins = [&pool, p] {
    std::uint64_t n = 0;
    for (int w = 1; w < p; ++w) n += pool.worker_counts(w).joins;
    return n;
  };
  const TimeBound on(kBoundS * kSlow), longest(5.0 * kBoundS * kSlow);
  for (int k = 0; k < 20 || ((slow.quiet < kQuiet || balanced.quiet < kQuiet) && on.left()) ||
                  (slow.blocks == 0 && longest.left());
       ++k) {
    HoldJob::Config c;
    c.sample_hold_s = 100e-6;
    c.hold_samples = kHoldSamples;
    job.set(c);
    const int r0 = job.row_holds();
    // Until there has been one slow block, the job begins once a worker is in its block, or after 20 ms (x
    // kSlow). Participant 0 alone is through it in a few microseconds, so a worker that has to wait for its
    // core comes too late to hold a unit: at background priority 22 of 60 runs had no slow block at all
    // (2026-12-23). It waits spinning, to have its own core when the worker comes. After that block the
    // workers come as they can, so that a machine which starves them still shows as one (`rare`, below).
    const std::uint64_t before = joins();
    REQUIRE(pool.begin_block(id++, p) == Status::ok);
    if (slow.blocks == 0) {
      for (const TimeBound wait(20e-3 * kSlow); joins() == before && wait.left();) bdsm::rt::cpu_relax();
    }
    REQUIRE(job.run(kHoldSamples, p) == Status::ok);
    pool.end_block();
    // Only a block in which the worker held in at least a quarter of the samples is a slow one.
    if (job.row_holds() - r0 >= 8) judge(slow, 2.0 * limit);
    c = HoldJob::Config{};
    c.main_busy_s = 40e-6;   // 32 samples: 1.28 ms of participant 0's own work
    c.sub_busy_s = 1.28e-3;  // the plain unit as long, wherever it runs
    job.set(c);
    REQUIRE(hold_block(pool, job, id++, p, kHoldSamples) == Status::ok);
    judge(balanced, 0.0);
    wd.tick();
  }
  job.set(HoldJob::Config{});
  // Six of these programs at once at background priority: the worker held the unit in 1 block of 156.
  const bool rare = 2 * slow.blocks < balanced.blocks;
  WARN("stall detector at P = " << p << ": slow but progressing blocks " << slow.blocks << ", fired "
                                << slow.fired << ", " << slow.quiet
                                << " without a long wait; balanced blocks " << balanced.blocks << ", fired "
                                << balanced.fired << ", " << balanced.quiet << " without"
                                << (full   ? " (the pool fills the cores: reported)"
                                    : rare ? " (the worker seldom ran: reported)"
                                           : ""));
  if (!full && !rare) {
    CHECK(slow.quiet >= kQuiet);
    CHECK(balanced.quiet >= kQuiet);
  }
  CHECK(slow.blocks > 0);  // coverage
}

namespace {

/// The control of the case below: a thread of the test's own, made and classed as the pool's workers are,
/// asleep on a word of its own and woken in each block (the workers, awake between back-to-back blocks, need
/// no wake in most). Where it comes late too, the machine keeps such threads waiting for a core, whoever
/// wakes them.
class Control {
 public:
  /// Starts the thread: real time as start_workers makes the workers (rt_caller's class), or interactive.
  explicit Control(bool realtime) {
    const WorkerSetup setup = realtime ? realtime_setup() : WorkerSetup{};
    REQUIRE(bdsm::pools::create_thread(setup, &Control::entry, this, thread_) == Status::ok);
    if (!realtime) return;
    const CallerClass c = rt_caller();
#if defined(__linux__)
    CHECK(bdsm::pools::set_fifo(thread_, c.policy, c.priority) == Status::ok);
#else
    const TimeConstraint tc = bdsm::pools::clamp_time_constraint(c.constraint);
    CHECK(bdsm::pools::declare_time_constraint(thread_, tc) == Status::ok);
#endif
  }
  Control(const Control&) = delete;
  Control& operator=(const Control&) = delete;
  /// Ends the thread and joins it.
  ~Control() {
    stop_.store(true, std::memory_order_relaxed);
    wake();
    bdsm::pools::join_thread(thread_);
  }

  /// The test's thread, once a block has begun: wakes the control.
  void wake() noexcept {
    woken_ = bdsm::pools::counter_now();
    word_.fetch_add(1, std::memory_order_release);
    word_.notify_one();
  }
  /// The test's thread, after the block: whether the control has run since the last wake, within `ticks` of
  /// the counter.
  [[nodiscard]] bool in_time(std::uint64_t ticks) const noexcept {
    return seen_.load(std::memory_order_acquire) == word_.load(std::memory_order_relaxed) &&
           ran_.load(std::memory_order_relaxed) - woken_ <= ticks;
  }

 private:
  /// The thread: for each wake it sees, when it ran.
  static void* entry(void* self) noexcept {
    Control& c = *static_cast<Control*>(self);
    for (std::uint32_t last = 0;;) {
      c.word_.wait(last, std::memory_order_acquire);
      last = c.word_.load(std::memory_order_acquire);
      if (c.stop_.load(std::memory_order_relaxed)) return nullptr;
      c.ran_.store(bdsm::pools::counter_now(), std::memory_order_relaxed);
      c.seen_.store(last, std::memory_order_release);
    }
  }

  std::atomic<std::uint32_t> word_{0};  ///< the wakes so far: what the thread sleeps on
  std::atomic<std::uint32_t> seen_{0};  ///< the last wake it saw
  std::atomic<std::uint64_t> ran_{0};   ///< the counter when it saw it
  std::atomic<bool> stop_{false};       ///< the next wake ends it
  std::uint64_t woken_ = 0;             ///< the counter at the last wake (the test's thread's own)
  bdsm::pools::ThreadHandle thread_{};  ///< the thread
};

}  // namespace

// Claim: the adaptive cap falls by one for an admitted worker that is absent (held through the block, on
// its way back to the word) or late (held so until 1 ms into the block), 8 such blocks in the window; and
// does not fall for heavy but balanced blocks, blocks shorter than the late threshold, rests, or workers
// the budget did not admit. Method: a RealtimePool<TimedSpin, TestHolds> at P = min(4, cores), the tests'
// hold point before a worker counts itself (before_count) for worker 1, which it passes each time it goes
// back to the word: blocks bring it there, as a rule the first, and the block judged begins once it is held.
// 8 blocks with an absent worker and 8 with a late one; then 20 heavy ones, 20 short ones (of which those
// that stayed short count), 20 under the budget and 200 with rests. Each kind is fed to a cap of its own
// (period 1 ms: the late threshold 100 us).
//
// Whose doing a late worker is. A machine with more to run than cores to give keeps a worker waiting for its
// core, and the cap is then right to fall: at background priority on a busy Mac it did in each of 460 runs
// (2026-12-23). So each "not" is judged twice:
// - by the blocks in which every admitted worker was in time or rested, by the joins' own stamps, on any
//   machine: what lowers that cap is a rest, the budget or the heavy work (it takes 8 such blocks to show:
//   with fewer, the report says so);
// - by all its blocks, where a late worker is taken for the pool's doing: not where the pool's threads fill
//   the cores, and not where the Control, which no pool wakes, was late as well. (On that Mac it was late to
//   2 of the 240 blocks at most in 100 runs at normal priority, where no cap fell, and to 128 or more in 259
//   at background priority, where one fell each time.)
TEST_CASE(
    "realtime pool: the adaptive cap falls for absent and late workers, not for rests, the budget or heavy "
    "work",
    "[rt_pool][adaptive][tsan]") {
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no usable counter here");
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  const bool full = p >= cores();
  constexpr double kPeriod = 1e-3;
  const double hz = bdsm::pools::counter_info().hz;
  RtTestPool pool(p, rt_timing());
  TestHolds& h = pool.holds();
  OnExit release_held{[&h] { h.before_count_at[1].release(); }};
  bool realtime = false;
  REQUIRE(start_workers(pool, p - 1, realtime));
  bdsmtest::Watchdog wd = guard("the adaptive cap", pool);
  std::uint64_t id = 0;
  const bdsm::rt::Job nop{[](const bdsm::rt::JobCall&) noexcept BDSM_NONBLOCKING {}, nullptr};
  Control control(realtime);
  // A block of `busy` seconds of the caller's work, one job at P.
  auto block = [&](double busy, int bp) {
    REQUIRE(pool.begin_block(id++, bp) == Status::ok);
    control.wake();
    REQUIRE(pool.run(nop, bp) == Status::ok);
    busy_counter(busy, hz);
    pool.end_block();
    wd.tick();
    return pool.last_block();
  };
  auto parked_all = [&] {
    return wait_until([&] { return bdsmtest::block_pool::all_parked(pool, p - 1); }, kBoundS * kSlow);
  };
  // Worker 1 held on its way back to the word: blocks bring it there, woken for one, or joining and leaving
  // it. One block may not be enough. The worker may have counted itself as a sleeper just before the hold was
  // armed; if it then loses its core until the block is over, it finds the word closed and sleeps on, as it
  // should (there is nothing left to join), and only the next block wakes it. When this case ran one block
  // and waited, that wait ran out on CI (2026-12-23), and the worker, held at last as the pool stopped, was
  // never released.
  auto hold_worker = [&] {
    REQUIRE(parked_all());
    h.before_count_at[1].arm();
    bool held = false;
    int blocks = 0;
    for (const TimeBound on(kBoundS * kSlow); !held && (blocks < 5 || on.left()); ++blocks) {
      (void)block(500e-6, p);
      held = wait_until([&] { return h.before_count_at[1].is_holding(); }, 20e-3 * kSlow);
    }
    INFO("worker 1 is not on its way back to the word after " << blocks << " blocks");
    REQUIRE(held);
  };
  // 1. Absent: worker 1 held through the block.
  {
    bdsm::pools::AdaptiveCap a;
    int bad = 0;
    for (int k = 0; k < 8; ++k) {
      hold_worker();
      const BlockStats s = block(500e-6, p);
      h.before_count_at[1].release();
      CHECK(s.absent >= 1);
      CHECK(s.join_s[1] == -1.0);
      if (a.bad(s, kPeriod)) ++bad;
      a.after_block(s, kPeriod);
    }
    CHECK(bad == 8);
    CHECK(a.cap(p) == p - 1);
  }
  // 2. Late: worker 1 held until 1 ms into the block (the late threshold is 100 us), then released.
  {
    bdsm::pools::AdaptiveCap a;
    for (int k = 0; k < 8; ++k) {
      hold_worker();
      REQUIRE(pool.begin_block(id++, p) == Status::ok);
      REQUIRE(pool.run(nop, p) == Status::ok);
      busy_counter(1e-3, hz);
      h.before_count_at[1].release();
      busy_counter(2e-3, hz);  // the late worker joins meanwhile
      pool.end_block();
      const BlockStats s = pool.last_block();
      INFO("worker 1 joined " << s.join_s[1] * 1e6 << " us after the start");
      CHECK((s.join_s[1] >= 0.9e-3 || s.absent >= 1));
      a.after_block(s, kPeriod);
      wd.tick();
    }
    CHECK(a.cap(p) == p - 1);
  }
  // 3. Not: heavy balanced blocks (3 ms each), blocks shorter than the late threshold, workers left out by
  //    the budget, rests (rest_after 1 ms in back-to-back blocks).
  const double late_s = bdsm::pools::AdaptiveCap{}.late_s(kPeriod);
  // Every worker the block admitted joined it in time or rested. Counted from the joins, not from the block's
  // `absent`, so a pool that counts a rest, or a worker the budget left out, as an absence too is caught.
  // (One that counted a rest as an absence only would show no block with a rest.)
  auto in_time = [p, late_s](const BlockStats& s) {
    int there = s.rested;
    for (int w = 1; w < p; ++w) {
      const double join_s = s.join_s[static_cast<std::size_t>(w)];
      if (join_s >= 0.0 && join_s <= late_s) ++there;
    }
    return there == s.admitted;
  };
  // A kind of block, and the two caps that judge it (the claim's second paragraph).
  struct Kind {
    bdsm::pools::AdaptiveCap all;   ///< fed every block
    bdsm::pools::AdaptiveCap fair;  ///< fed those in time
    int with_rest = 0;              ///< blocks that a worker sat out to rest
  };
  int control_late = 0;  // the kinds' blocks that the control came late to
  auto run = [&](int count, auto&& next) {
    Kind k;
    for (int b = 0; b < count; ++b) {
      const BlockStats s = next();
      if (!control.in_time(static_cast<std::uint64_t>(late_s * hz))) ++control_late;
      k.all.after_block(s, kPeriod);
      if (in_time(s)) k.fair.after_block(s, kPeriod);
      if (s.rested > 0) ++k.with_rest;
    }
    return k;
  };
  REQUIRE(parked_all());
  const Kind heavy = run(20, [&] { return block(3e-3, p); });
  bdsm::pools::AdaptiveCap shortb;
  int stayed_short = 0;  // a caller that loses its core makes a long block of a short one: not this claim's
  for (int k = 0; k < 20; ++k) {
    const BlockStats s = block(20e-6, p);
    if (s.duration_s >= late_s) continue;
    ++stayed_short;
    CHECK_FALSE(shortb.evidence(s, kPeriod));
    shortb.after_block(s, kPeriod);
  }
  CHECK(stayed_short > 0);    // coverage
  CHECK(shortb.down() == 0);  // no evidence at all, whatever the load
  ProcessBudget budget(1);
  pool.set_budget(&budget);
  const Kind budgeted = run(20, [&] {
    const BlockStats s = block(500e-6, p);
    CHECK(s.admitted <= 1);
    CHECK(s.wanted == p - 1);
    return s;
  });
  pool.set_budget(nullptr);
  CHECK(budget.available() == 1);
  pool.stop();
  PoolTiming resting = rt_timing(true);
  resting.rest_after_s = 1e-3;
  resting.rest_min_s = 1e-3;  // longer than a rest here: no sleep between blocks spares a worker its rests
  RtPool rests(p, resting);
  REQUIRE(start_workers(rests, p - 1, realtime));
  const Kind rested = run(200, [&] {
    REQUIRE(rests.begin_block(id++, p) == Status::ok);
    control.wake();
    REQUIRE(rests.run(nop, p) == Status::ok);
    busy_counter(300e-6, hz);
    rests.end_block();
    wd.tick();
    return rests.last_block();
  });
  CHECK(rested.with_rest > 0);  // coverage: the rests happened
  // The verdicts. The machine kept threads waiting if the control was late in as many blocks as fall to one
  // of p - 1 threads when 8 lower the cap. It is counted over all three kinds, since 20 blocks are too few
  // to see a busy machine, and so excuses a kind rather too soon than too late.
  const bool kept_waiting = control_late >= (8 + p - 2) / (p - 1);
  const auto judge = [&](const char* what, const Kind& k) {
    WARN("adaptive cap at P = " << p << ", " << what << ": steps down " << k.all.lowered() << " by all "
                                << k.all.evidence_blocks() << " blocks, " << k.fair.lowered() << " by the "
                                << k.fair.evidence_blocks() << " in time"
                                << (k.fair.evidence_blocks() < 8 ? " (too few to show anything)" : "") << "; "
                                << k.with_rest << " with a rest; the control was late to " << control_late
                                << " of 240"
                                << (kept_waiting ? " (a busy machine: all blocks reported)"
                                    : full       ? " (the pool fills the cores: all blocks reported)"
                                                 : ""));
    CHECK(k.fair.lowered() == 0);
    if (!kept_waiting && !full) CHECK(k.all.lowered() == 0);
  };
  judge("heavy blocks", heavy);
  judge("workers left out by the budget", budgeted);
  judge("rests", rested);
}

namespace {

/// A job whose workers stay in it until the test lets them out. The caller leaves it at once.
struct StayIn {
  /// Where worker w is held, while the test has it armed.
  std::array<HoldPoint, bdsm::rt::JobPlan::kMaxParticipants> hold{};
  /// The counter as worker w was about to leave the job.
  std::array<std::atomic<std::uint64_t>, bdsm::rt::JobPlan::kMaxParticipants> left{};

  /// The job's function; its context is the StayIn.
  static void enter(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
    if (call.participant == 0) return;
    StayIn& me = *static_cast<StayIn*>(call.ctx);
    const auto w = static_cast<std::size_t>(call.participant);
    me.hold[w].pass();
    me.left[w].store(bdsm::pools::counter_now(), std::memory_order_relaxed);
  }
};

}  // namespace

// Claim: a worker that is still in an earlier block's job when a block begins has done nothing wrong if that
// job goes ahead of the caller. Its time to join counts from when it came out of there, and if it does not
// come out before the block ends it counts as at work, not as absent. A job of the other kind is over when
// the caller leaves it: a worker that is still in there is late or absent as ever. So the adaptive cap falls
// for the second and not for the first. Method: a RealtimePool at P = min(4, cores) whose jobs hold their
// workers until the test lets them go. Three blocks belong together: one with such a job, one that passes
// beside the workers from its start to its end, and one that they come out into, a millisecond after its
// start. Eight times for each kind of job. What a join must be less than is read from the job's own stamps,
// so a machine that is slow to run a worker cannot spoil the case.
TEST_CASE("realtime pool: a worker still at work for an earlier block is neither late nor absent",
          "[rt_pool][adaptive][tsan]") {
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no usable counter here");
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  constexpr double kPeriod = 1e-3;  // the late threshold: 100 us
  const double hz = bdsm::pools::counter_info().hz;
  PoolTiming timing = rt_timing();
  timing.rest_after_s = 60.0;  // nobody rests here
  RtPool pool(p, timing);
  StayIn stay;
  const auto let_go = [&stay] {
    for (HoldPoint& h : stay.hold) h.release();
  };
  OnExit release_held{let_go};
  bool realtime = false;
  REQUIRE(start_workers(pool, p - 1, realtime));
  bdsmtest::Watchdog wd = guard("still at work", pool);
  const bdsm::rt::Job nop{[](const bdsm::rt::JobCall&) noexcept BDSM_NONBLOCKING {}, nullptr};
  std::uint64_t id = 0;
  // Every worker, w = 1 .. p - 1.
  const auto each = [p](auto&& is_so) {
    for (int w = 1; w < p; ++w) {
      if (!is_so(w, static_cast<std::size_t>(w))) return false;
    }
    return true;
  };
  for (const JobKind kind : {JobKind::ahead, JobKind::step}) {
    const bool goes_ahead = kind == JobKind::ahead;
    INFO("a job that " << (goes_ahead ? "goes ahead of the caller" : "is over when the caller leaves it"));
    bdsm::pools::AdaptiveCap cap;  // it judges the blocks that passed beside the workers
    for (int round = 0; round < 8; ++round) {
      // 1. The job's own block: all go in, and the caller leaves.
      for (HoldPoint& h : stay.hold) h.arm();
      REQUIRE(pool.begin_block(id++, p) == Status::ok);
      REQUIRE(pool.run(bdsm::rt::Job{&StayIn::enter, &stay, kind}, p) == Status::ok);
      REQUIRE(wait_until([&] { return each([&](int, std::size_t i) { return stay.hold[i].is_holding(); }); },
                         kBoundS * kSlow));
      pool.end_block();
      const BlockStats own = pool.last_block();
      CHECK(own.joined == p - 1);
      CHECK((own.at_work == 0 && own.absent == 0));  // it is this block's own work
      // 2. A block that begins and ends while they are in there.
      REQUIRE(pool.begin_block(id++, p) == Status::ok);
      REQUIRE(pool.run(nop, p) == Status::ok);
      busy_counter(300e-6, hz);
      pool.end_block();
      const BlockStats beside = pool.last_block();
      CHECK((beside.joined == 0 && beside.rested == 0));
      CHECK(beside.at_work == (goes_ahead ? p - 1 : 0));
      CHECK(beside.absent == (goes_ahead ? 0 : p - 1));
      CHECK(cap.evidence(beside, kPeriod));
      cap.after_block(beside, kPeriod);
      // 3. A block that they come out into.
      std::array<std::uint64_t, bdsm::rt::JobPlan::kMaxParticipants> joins{};
      (void)each([&](int w, std::size_t i) {
        joins[i] = pool.worker_counts(w).joins;
        return true;
      });
      REQUIRE(pool.begin_block(id++, p) == Status::ok);
      REQUIRE(pool.run(nop, p) == Status::ok);
      busy_counter(1e-3, hz);
      let_go();
      REQUIRE(wait_until(
          [&] { return each([&](int w, std::size_t i) { return pool.worker_counts(w).joins > joins[i]; }); },
          kBoundS * kSlow));
      pool.end_block();
      const BlockStats into = pool.last_block();
      CHECK(into.joined == p - 1);
      (void)each([&](int w, std::size_t i) {
        const std::uint64_t joined_at = pool.record(w).join.load();
        const double after_start = static_cast<double>(joined_at - into.start) / hz;
        const double after_job = static_cast<double>(joined_at - stay.left[i].load()) / hz;
        INFO("worker " << w << " joined " << after_start * 1e6 << " us after the start, " << after_job * 1e6
                       << " us after it had left the job: " << into.join_s[i] * 1e6);
        CHECK(after_start >= 0.9e-3);
        if (goes_ahead)
          CHECK((into.join_s[i] >= 0.0 && into.join_s[i] <= after_job + 1e-9));
        else
          CHECK(std::abs(into.join_s[i] - after_start) <= 1e-9);
        CHECK(into.last_join_s >= into.join_s[i]);
        return true;
      });
      wd.tick();
      REQUIRE(wait_until([&] { return all_parked(pool, p - 1); }, kBoundS * kSlow));
    }
    CHECK(cap.lowered() == (goes_ahead ? 0U : 1U));
  }
}

// Claim: the budget, shared by three real-time pools on three callers, never has more workers admitted at
// once than its total, and each block wants only what its P needs (min(P - 1, the ready workers)) and is
// admitted what is left of it; every grant comes back, also from a pool destroyed inside a block. Method:
// first by hand, one thread the caller of three pools of 3 participants (interactive workers:
// realtime-normal), their blocks open at once: a budget of 3 grants 2, 1 and 0. Then three callers, each
// its own pool, 300 blocks at random P with a job each: every caller adds what its block admitted
// (BlockPool::admitted()) to a shared count after begin_block and takes it back before end_block returns
// the grant, so the count never exceeds what the budget has out, and its maximum must stay within the
// total. Last, one pool destroyed between begin_block and end_block.
TEST_CASE("realtime pool: the budget across three pools on three callers never exceeds its total",
          "[rt_pool][budget][tsan]") {
  if (cores() < 3) SKIP("fewer than 3 cores");
  const bdsm::rt::Job nop{[](const bdsm::rt::JobCall&) noexcept BDSM_NONBLOCKING {}, nullptr};
  // 1. By hand: three blocks open at once, then one closed and another begun.
  {
    ProcessBudget budget(3);
    std::array<std::unique_ptr<RtPool>, 3> pools;
    for (auto& q : pools) {
      q = std::make_unique<RtPool>(3, rt_timing());
      REQUIRE(q->start(WorkerSetup{}, 2) == Status::ok);
      q->set_budget(&budget);
    }
    for (const auto& [k, want] : {std::pair{0U, 2}, std::pair{1U, 1}, std::pair{2U, 0}}) {
      INFO("pool " << k);
      REQUIRE(pools[k]->begin_block(0, 3) == Status::ok);
      CHECK(pools[k]->admitted() == want);
    }
    CHECK(budget.available() == 0);
    pools[0]->end_block();
    CHECK(pools[0]->admitted() == 0);  // outside a block
    CHECK(budget.available() == 2);
    pools[2]->end_block();
    REQUIRE(pools[2]->begin_block(1, 3) == Status::ok);
    CHECK(pools[2]->admitted() == 2);
    pools[2]->end_block();
    pools[1]->end_block();
    CHECK(pools[1]->last_block().wanted == 2);
    CHECK(pools[1]->last_block().admitted == 1);
    CHECK(budget.available() == 3);
  }
  // 2. From three threads.
  ProcessBudget budget(std::min(3, cores() - 1));
  std::atomic<int> held{0};  // the workers admitted now, by every caller's word
  std::atomic<int> most{0};
  std::atomic<int> errors{0};
  std::atomic<long> granted{0};
  std::atomic<long> left_out{0};
  auto drive = [&](int seed) {
    RtPool pool(3, rt_timing());
    if (pool.start(WorkerSetup{}, 2) != Status::ok) {
      errors.fetch_add(1);
      return;
    }
    pool.set_budget(&budget);
    std::mt19937_64 rng(static_cast<std::uint64_t>(seed));
    for (int b = 0; b < 300; ++b) {
      const int bp = 1 + static_cast<int>(rng() % 3);
      if (pool.begin_block(static_cast<std::uint64_t>(b), bp) != Status::ok) errors.fetch_add(1);
      const int mine = pool.admitted();
      const int now = held.fetch_add(mine) + mine;
      for (int m = most.load(); now > m && !most.compare_exchange_weak(m, now);) {
      }
      if (pool.run(nop, bp) != Status::ok) errors.fetch_add(1);
      bdsmtest::block_pool::busy_for(20e-6);  // blocks long enough to overlap the other callers'
      held.fetch_sub(mine);
      pool.end_block();
      const BlockStats& s = pool.last_block();
      if (s.wanted != std::min(bp - 1, 2) || s.admitted != mine || mine > s.wanted) errors.fetch_add(1);
      granted.fetch_add(mine);
      left_out.fetch_add(s.wanted - mine);
    }
    pool.set_budget(nullptr);
  };
  {
    std::vector<std::thread> callers;
    for (int t = 0; t < 3; ++t) callers.emplace_back(drive, 70 + t);
    for (std::thread& t : callers) t.join();
  }
  WARN("the budget from three callers: total " << budget.total() << ", most admitted at once " << most.load()
                                               << ", granted " << granted.load() << ", left out "
                                               << left_out.load());
  CHECK(errors.load() == 0);
  CHECK(most.load() <= budget.total());
  CHECK(budget.available() == budget.total());
  CHECK(granted.load() > 0);
  // A pool destroyed with a block open returns the block's workers.
  {
    RtPool pool(3, rt_timing());
    REQUIRE(pool.start(WorkerSetup{}, 2) == Status::ok);
    pool.set_budget(&budget);
    REQUIRE(pool.begin_block(0, 3) == Status::ok);
    CHECK(budget.available() == budget.total() - 2);
  }
  CHECK(budget.available() == budget.total());
}

// Claim: where no counter is usable (forced here with PoolTiming::spin_clock), the pool runs on spin
// counts: its blocks carry no stamps (timed false, no joins), participant 0's timed waits are counted in
// spins and converted at spin_rate() (a 3 ms hold shows as at least 0.3 ms: the conversion is coarse, and
// coarser under a sanitizer, which slows a wait's checks more than spin_rate()'s own: a fifth of that
// there), the job-scope excess is not kept, the spin cap is a spin count (workers leave a block on it), and
// the jobs keep the twin's bits. Method: HoldJob on a RealtimePool<TimedSpin> with spin_clock and a 2 ms
// spin cap, the first of at most 10 held blocks that shows the hold; then blocks of two jobs, the second
// only once a worker has parked early (bounded).
TEST_CASE("realtime pool: the spin-count fallback where no counter is usable", "[rt_pool][fallback][tsan]") {
  const int p = rt_participants(3);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  PoolTiming t = rt_timing();
  t.spin_clock = true;
  t.spin_cap_s = 2e-3;
  RtPool pool(p, t);
  CHECK(pool.spin_clock());
  CHECK(pool.counter().source == bdsm::pools::CounterSource::none);
  bool realtime = false;
  REQUIRE(start_workers(pool, p - 1, realtime));
  HoldJob job(p);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  bdsmtest::Watchdog wd = guard("the fallback", pool);
  std::uint64_t id = 0;
  int jobs = 0;
  HoldJob::Config c;
  c.sample_hold_s = 3e-3;
  c.hold_samples = 1;
  job.set(c);
  const double least = 0.3e-3 / kSlow;
  const BlockStats s = hold_shown(
      pool, job, p, id, [&] { return job.row_holds(); },
      [least](const BlockStats& b) { return b.p0.sample_longest_s >= least; });
  jobs += static_cast<int>(id);
  CHECK_FALSE(s.timed);
  CHECK(s.start == 0);
  CHECK(s.end == 0);
  CHECK(s.last_join_s == -1.0);
  CHECK(s.p0.sample_longest_s >= least);
  CHECK(s.p0.job_excess_s == 0.0);
  job.set(HoldJob::Config{});
  // The spin cap in spins: a pause between two jobs of a block sends the workers into early parks.
  auto early = [&pool, p] {
    std::uint64_t n = 0;
    for (int w = 1; w < p; ++w) n += pool.worker_counts(w).early_parks;
    return n;
  };
  for (int k = 0; k < 5; ++k) {
    const std::uint64_t before = early();
    REQUIRE(pool.begin_block(id++, p) == Status::ok);
    REQUIRE(job.run(kHoldSamples, p) == Status::ok);
    CHECK(wait_until([&] { return early() > before; }, kBoundS * kSlow));
    REQUIRE(job.run(kHoldSamples, p) == Status::ok);
    jobs += 2;
    pool.end_block();
    wd.tick();
  }
  HoldTwin twin(p);
  for (int k = 0; k < jobs; ++k) twin.run(kHoldSamples);
  CHECK(job.digest() == twin.job.digest());
}

// ===========================================================================================================
// A block that is far too late: no worker holds a core in it for good
// ===========================================================================================================

namespace {

/// Blocks of a HoldJob on a thread of their own, a host's audio thread, up to the one in which a worker is
/// held at the job's hold point: that block gets later and later until the test lets the worker go
/// (release(), or the end of the scope, so that a failed REQUIRE leaves no thread behind).
template <class Pool>
class HeldBlock {
 public:
  /// Arms `point` and starts the blocks at P = p on `pool`, their ids from `id` up, which counts on.
  HeldBlock(Pool& pool, HoldJob& job, HoldPoint& point, int p, std::uint64_t& id) : point_(point) {
    HoldJob::Config c;
    c.hold_samples = 1;
    c.point = &point;
    job.set(c);
    point.arm();
    host_ = std::thread([this, &pool, &job, &id, p] {
      const int before = job.row_holds();
      const TimeBound on(kBoundS * kSlow);
      do {
        if (hold_block(pool, job, id++, p, kHoldSamples) != Status::ok) failed_ = true;
        ++jobs_;
      } while (!failed_ && job.row_holds() == before && on.left());
    });
  }
  HeldBlock(const HeldBlock&) = delete;
  HeldBlock& operator=(const HeldBlock&) = delete;
  ~HeldBlock() { release(); }

  /// Waits until a worker is held (bounded); whether one is.
  [[nodiscard]] bool held() const {
    return wait_until([this] { return point_.is_holding(); }, kBoundS * kSlow);
  }
  /// Lets the worker go and waits for the block's end.
  void release() {
    point_.release();
    if (host_.joinable()) host_.join();
  }
  /// The jobs run, and whether a call of theirs failed (after release()).
  [[nodiscard]] int jobs() const { return jobs_; }
  [[nodiscard]] bool failed() const { return failed_; }

 private:
  HoldPoint& point_;     ///< where the worker is held
  std::thread host_;     ///< the caller's thread
  int jobs_ = 0;         ///< its jobs (its own until release())
  bool failed_ = false;  ///< a call was refused (its own until release())
};

/// The class of worker w of `pool`, read from outside, is the real-time one.
template <class Pool>
bool is_realtime(const Pool& pool, int w) {
  return bdsm::pools::read_thread_class(pool.handle(w)).cls == ThreadClass::realtime;
}
/// Every worker that `pool` calls ready has the real-time class: none was given up without the pool knowing.
template <class Pool>
bool ready_are_realtime(const Pool& pool, int workers) {
  for (int w = 1; w <= workers; ++w) {
    if ((pool.ready_mask() >> static_cast<unsigned>(w) & 1U) != 0 && !is_realtime(pool, w)) return false;
  }
  return true;
}

/// The bound that the next cases give a real-time worker: realtime_setup's period and this. Their blocks are
/// stuck for as long as it takes, so nothing depends on its length.
constexpr double kShortGiveUpS = 4e-3;

}  // namespace

// Claim: a block that is stuck does not hold the cores (block_pool.hpp: a block that is far too late; the Mac
// that stopped on 26 December 2026). With one worker held in a unit, every other one that waits for it inside
// the job gives its real-time class up once the bound is over: seen from outside, it is an ordinary thread
// while the block is still stuck, and the pool knows (gave_up()). The held one keeps its class: it does not
// wait. To give the class again while the block is stuck changes nothing for those inside it. Once the unit
// is over the block ends as any other, with its twin's bits. A worker without its class is in no later block,
// until apply_caller_class gives it back; then it joins again. The same holds in the fallback, where a wait
// counts its spins. Method: HoldJob at P = min(4, the cores) on a host's thread, the first row unit that a
// worker takes held at a point until every other worker has given up, or for half a second (without the bound
// they wait for good: the mutant W18). A worker that got no core until the bound was over finds the block too
// late as it comes, and only parks: then the block is tried again, three times. In the end the pool is
// stopped after such a block, and nobody is left who gave the class up.
TEST_CASE("realtime pool: a block far too late: the workers that wait give up their class, and get it again",
          "[rt_pool][too_late][class][fifo][W18][tsan]") {
  const int p = rt_participants(4);
  if (p < 3) SKIP("fewer than two workers beside the caller: none would wait for the held one");
  if (!realtime_granted()) SKIP("the real-time class refused here: ordinary workers have no bound");
  for (const bool spins : {false, true}) {
    if (!spins && bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) continue;
    INFO((spins ? "the fallback: the block's age in spins" : "the block's age by the counter"));
    PoolTiming t = rt_timing();
    t.give_up_s = kShortGiveUpS;
    t.spin_clock = spins;
    HoldPoint point;
    RtPool pool(p, t);
    bool realtime = false;
    REQUIRE(start_workers(pool, p - 1, realtime));
    REQUIRE(realtime);
    HoldJob job(p);
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
    bdsmtest::Watchdog wd = guard("a block far too late", pool);
    std::uint64_t id = 0;
    int jobs = 0;
    // 1. The stuck block: every worker but the held one out of its class, while it lasts.
    bool out = false;
    for (int k = 0; k < 3 && !out; ++k) {
      REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);  // all of them ready, also after a try
      REQUIRE(pool.ready_workers() == p - 1);
      HeldBlock block(pool, job, point, p, id);
      REQUIRE(block.held());
      out = wait_until([&] { return pool.gave_up() == p - 2; }, 0.5 * kSlow);
      if (out) {
        CHECK(pool.ready_workers() == 1);
        for (int w = 1; w < p; ++w) {
          INFO("worker " << w);
          CHECK(is_realtime(pool, w) == ((pool.ready_mask() >> static_cast<unsigned>(w) & 1U) != 0));
#if defined(__APPLE__)
          if (!is_realtime(pool, w)) CHECK(bdsm::pools::current_priority(pool.handle(w)) < 97);
#endif
        }
        // The class, given while the block is still stuck, does not go to those that are still inside it.
        REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
        CHECK(pool.gave_up() == p - 2);
        CHECK(pool.ready_workers() == 1);
        CHECK(ready_are_realtime(pool, p - 1));
        int in_class = 0;
        for (int w = 1; w < p; ++w) in_class += is_realtime(pool, w) ? 1 : 0;
        CHECK(in_class == 1);
      }
      block.release();
      CHECK_FALSE(block.failed());
      jobs += block.jobs();
      REQUIRE(wait_until([&] { return all_parked(pool, p - 1); }, kBoundS * kSlow));
      wd.tick();
    }
    CHECK(out);
    // 2. The next blocks: without the workers that gave up. The held one may be among them by now: it had
    //    more of the job to wait for after its unit, in a block as old.
    const int left = pool.ready_workers();
    CHECK(left + pool.gave_up() == p - 1);
    CHECK(sum_of(pool, p - 1, &WorkerCounts::gave_up) >= static_cast<std::uint64_t>(pool.gave_up()));
    CHECK(ready_are_realtime(pool, p - 1));
    job.set(HoldJob::Config{});
    for (int b = 0; b < 20; ++b, ++jobs) {
      REQUIRE(hold_block(pool, job, id++, p, kHoldSamples) == Status::ok);
      CHECK(pool.last_block().admitted <= left);  // fewer if this machine makes one of these blocks as late
    }
    // 3. The class again, and every worker in the blocks again.
    REQUIRE(wait_until([&] { return all_parked(pool, p - 1); }, kBoundS * kSlow));
    REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
    CHECK(pool.gave_up() == 0);
    CHECK(pool.ready_workers() == p - 1);
    for (int w = 1; w < p; ++w) CHECK(is_realtime(pool, w));
    std::array<std::uint64_t, 4> joins{};
    for (int w = 1; w < p; ++w) joins[static_cast<std::size_t>(w)] = pool.worker_counts(w).joins;
    const auto all_joined = [&] {
      for (int w = 1; w < p; ++w) {
        if (pool.worker_counts(w).joins == joins[static_cast<std::size_t>(w)]) return false;
      }
      return true;
    };
    for (const TimeBound on(kBoundS * kSlow); on.left() && !all_joined(); ++jobs)
      REQUIRE(hold_block(pool, job, id++, p, kHoldSamples) == Status::ok);
    CHECK(all_joined());
    HoldTwin twin(p);
    for (int k = 0; k < jobs; ++k) twin.run(kHoldSamples);
    CHECK(job.digest() == twin.job.digest());
    // 4. Such a block once more, and then no worker any more: none of them waits for its class.
    {
      HeldBlock block(pool, job, point, p, id);
      REQUIRE(block.held());
      (void)wait_until([&] { return pool.gave_up() > 0; }, 0.5 * kSlow);
    }
    pool.stop();
    CHECK(pool.gave_up() == 0);
    CHECK(pool.ready_workers() == 0);
  }
}

// Claim: only a wait inside a job costs a worker its class. A worker that is between two jobs when its block
// gets far too late can leave the block: it parks, keeps the class, and joins the next block. Method: blocks
// of one job whose caller then does nothing more until every worker has parked (the spin cap, 50 ms and more,
// is longer than the bound), then closes them. A block whose job itself outlasted the bound, on a machine
// that took the caller's core, is not judged: another is run, ten at most.
TEST_CASE("realtime pool: a block far too late: a worker between two jobs parks and keeps its class",
          "[rt_pool][too_late][class][fifo][tsan]") {
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none)
    SKIP("no usable counter here: between two jobs only the spin cap ends a worker's stay");
  const int p = rt_participants(3);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  if (!realtime_granted()) SKIP("the real-time class refused here: ordinary workers have no bound");
  PoolTiming t = rt_timing();
  t.give_up_s = kShortGiveUpS;
  t.spin_cap_s = 1.0;
  RtPool pool(p, t);
  bool realtime = false;
  REQUIRE(start_workers(pool, p - 1, realtime));
  REQUIRE(realtime);
  HoldJob job(p);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  bdsmtest::Watchdog wd = guard("a block far too late, between two jobs", pool);
  bool judged = false;
  for (std::uint64_t id = 0; id < 10 && !judged; ++id) {
    const std::uint64_t left_before = sum_of(pool, p - 1, &WorkerCounts::too_late);
    REQUIRE(pool.begin_block(id, p) == Status::ok);
    REQUIRE(job.run(kHoldSamples, p) == Status::ok);
    const bool parked = wait_until(
        [&] {
          return sum_of(pool, p - 1, &WorkerCounts::too_late) - left_before ==
                     static_cast<std::uint64_t>(pool.ready_workers()) &&
                 all_parked(pool, p - 1);
        },
        kBoundS * kSlow);
    pool.end_block();
    wd.tick();
    if (pool.gave_up() != 0) {  // the job itself was too late: its workers waited in it
      REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
      continue;
    }
    judged = true;
    CHECK(parked);
    CHECK(sum_of(pool, p - 1, &WorkerCounts::early_parks) == 0);
    CHECK(pool.ready_workers() == p - 1);
    for (int w = 1; w < p; ++w) CHECK(is_realtime(pool, w));
    REQUIRE(hold_block(pool, job, id + 1000, p, kHoldSamples) == Status::ok);
    CHECK(pool.last_block().admitted == p - 1);
  }
  CHECK(judged);
}

namespace {

/// Rounds of two lists on a pool: the first has a unit for every participant, each of whom waits in it until
/// all are there; worker 1 may stay in its own until every other worker has parked, or for a while. The
/// second list has units for whoever is left.
struct StuckRound {
  static constexpr int kSecond = 40;  ///< units of the second list
  const RtPool& pool;
  const int p;               ///< participants
  const double hz;           ///< of the counter
  bool stuck = false;        ///< worker 1 stays in its unit
  bool others_home = false;  ///< it has seen the others parked
  int list = 0;
  std::atomic<int> here{0};                  ///< who has come to the first list
  std::array<std::atomic<int>, 4> second{};  ///< units of the second list, by participant

  /// As a job's spec.
  bdsm::rt::ListSpec spec() {
    bdsm::rt::ListSpec s;
    s.ctx = this;
    s.max_participants = p;
    s.begin = [](void* c, int) noexcept BDSM_NONBLOCKING {
      auto& r = *static_cast<StuckRound*>(c);
      r.list = 0, r.here = 0;
      for (auto& n : r.second) n = 0;
      return bdsm::rt::NextList{r.p, false};
    };
    s.next = [](void* c, int) noexcept BDSM_NONBLOCKING {
      return bdsm::rt::NextList{++static_cast<StuckRound*>(c)->list == 1 ? kSecond : 0, false};
    };
    s.unit = [](void* c, int, int who) noexcept BDSM_NONBLOCKING { static_cast<StuckRound*>(c)->unit(who); };
    return s;
  }

 private:
  /// Every worker but the first is parked.
  [[nodiscard]] bool parked() const noexcept BDSM_NONBLOCKING {
    for (int w = 2; w < p; ++w)
      if (pool.phase(w) != WorkerPhase::parked) return false;
    return true;
  }
  void unit(int who) noexcept BDSM_NONBLOCKING {
    if (list == 1) {
      ++second[static_cast<std::size_t>(who)];
      return;
    }
    ++here;
    while (here < p) bdsm::rt::cpu_relax();  // under the watchdog
    if (!stuck || who != 1) return;
    const std::uint64_t from = bdsm::pools::counter_now();
    const auto most = static_cast<std::uint64_t>(kBoundS * kSlow * hz);
    while (!(others_home = parked()) && bdsm::pools::counter_now() - from < most) bdsm::rt::cpu_relax();
  }
};

/// Rounds of one list with a unit for each of `threads` threads, who wait in it until all are there. The
/// round's result is there from the beginning, so that the caller needs nothing. But worker 1 stays in its
/// unit until the caller has left, or for `most` ticks of the counter.
struct LeftRound {
  const int threads;
  const std::uint64_t most;
  std::atomic<int> here{0};       ///< who has come
  std::atomic<bool> left{false};  ///< the caller has left the job
  bool in_time = false;           ///< worker 1 has seen that before its time was over

  /// As a job's spec, for one participant more than there are threads.
  bdsm::rt::ListSpec spec() {
    bdsm::rt::ListSpec s;
    s.ctx = this;
    s.max_participants = threads + 1;
    s.begin = [](void* c, int) noexcept BDSM_NONBLOCKING {
      auto& r = *static_cast<LeftRound*>(c);
      r.here = 0, r.left = false;
      return bdsm::rt::NextList{r.threads, true};
    };
    s.next = [](void*, int) noexcept BDSM_NONBLOCKING { return bdsm::rt::NextList{0, false}; };
    s.unit = [](void* c, int, int who) noexcept BDSM_NONBLOCKING { static_cast<LeftRound*>(c)->unit(who); };
    return s;
  }

 private:
  void unit(int who) noexcept BDSM_NONBLOCKING {
    ++here;
    while (here < threads) bdsm::rt::cpu_relax();  // under the watchdog
    if (who != 1) return;
    const std::uint64_t from = bdsm::pools::counter_now();
    while (!(in_time = left.load()) && bdsm::pools::counter_now() - from < most) bdsm::rt::cpu_relax();
  }
};

/// A job in which every worker waits for work that never comes, until the caller lets it go: when all of them
/// have been sent home by their policy, or `hold` ticks of the counter after the last has come.
struct IdleJob {
  std::uint64_t hold;
  std::atomic<int> here{0}, sent{0};  ///< workers that have come, and that have been sent home
  std::atomic<bool> over{false};
  /// The job function.
  static void run(const bdsm::rt::JobCall& call) noexcept BDSM_NONBLOCKING {
    auto& j = *static_cast<IdleJob*>(call.ctx);
    if (call.participant == 0) {
      while (j.here < call.participants - 1) bdsm::rt::cpu_relax();  // under the watchdog
      const std::uint64_t from = bdsm::pools::counter_now();
      while (j.sent < call.participants - 1 && bdsm::pools::counter_now() - from < j.hold)
        bdsm::rt::cpu_relax();
      j.over = true;
      return;
    }
    TimedSpin spin(call.wait_ctx);
    bdsm::rt::Progress progress;
    ++j.here;
    spin.wait_for(
        at(bdsm::rt::Switch::wait_work, call.participant), [&j]() noexcept { return j.over.load(); },
        progress);
    if (!j.over) ++j.sent;
  }
};

}  // namespace

// Claim: when one worker is stuck in a unit of a list, the others, for whom there is nothing to do before it
// is done, do not hold their cores for long (block_pool.hpp: a worker that waits in vain): each leaves the
// job and the block when its own patience is over, and parks. The round is finished by those who are left,
// every unit once. The next block fetches them back with its one wake, and between two wakes nobody parks
// twice. In a job that does not go ahead every worker waits as long as it takes. The same in the fallback.
// Method: StuckRound at P = min(4, the cores) with interactive workers, the first of whom has a patience of
// 2 ms; IdleJob as a job of each kind, held five times as long as the longest patience where nobody is to go.
TEST_CASE("realtime pool: a worker that waits in vain goes home until the next block",
          "[rt_pool][patience][W19][tsan]") {
  const bdsm::pools::CounterInfo counter = bdsm::pools::counter_info();
  if (counter.source == bdsm::pools::CounterSource::none) SKIP("no usable counter to hold a unit by");
  const int p = std::min(4, bdsmtest::block_pool::max_spin_p());
  if (p < 3) SKIP("fewer than two workers beside the caller: none would wait for the one that is stuck");
  constexpr double kPatienceS = 2e-3;
  for (const bool spins : {false, true}) {
    INFO((spins ? "the fallback: the wait in spins" : "the wait by the counter"));
    PoolTiming t = rt_timing();
    t.patience_s = kPatienceS;
    t.spin_clock = spins;
    RtPool pool(p, t);
    REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
    StuckRound round{.pool = pool, .p = p, .hz = counter.hz};
    bdsm::rt::ListJob job;
    REQUIRE((job.init(round.spec()) == Status::ok && job.bind<TimedSpin>(pool) == Status::ok));
    bdsmtest::Watchdog wd = guard("a worker that waits in vain", pool);
    std::uint64_t id = 0, in_vain = 0;
    for (int k = 0; k < 6; ++k) {
      REQUIRE(wait_until([&] { return all_parked(pool, p - 1); }, kBoundS * kSlow));
      std::array<std::uint64_t, 4> parks{};
      for (int w = 1; w < p; ++w) parks[static_cast<std::size_t>(w)] = pool.worker_counts(w).parks;
      round.stuck = k % 2 == 0;
      REQUIRE(pool.begin_block(id++, p) == Status::ok);
      REQUIRE(job.allow(1, p) == Status::ok);
      job.finish();
      pool.end_block();
      CHECK(pool.last_block().wakes == 1);
      REQUIRE(wait_until([&] { return all_parked(pool, p - 1); }, kBoundS * kSlow));
      int done = 0;
      for (const auto& n : round.second) done += n;
      CHECK(done == StuckRound::kSecond);
      if (round.stuck) {
        CHECK(round.others_home);
        for (int w = 2; w < p; ++w) CHECK(round.second[static_cast<std::size_t>(w)] == 0);
        CHECK(sum_of(pool, p - 1, &WorkerCounts::in_vain) >= in_vain + static_cast<std::uint64_t>(p - 2));
      }
      for (int w = 1; w < p; ++w) {
        INFO("worker " << w);
        CHECK(pool.worker_counts(w).parks - parks[static_cast<std::size_t>(w)] == 1);
      }
      in_vain = sum_of(pool, p - 1, &WorkerCounts::in_vain);  // a busy machine may send somebody home as well
      wd.tick();
    }
    job.unbind();
    for (const JobKind kind : {JobKind::step, JobKind::tick, JobKind::ahead}) {
      const double hold_s =
          kind == JobKind::ahead ? kBoundS * kSlow : 5.0 * bdsm::pools::patience_of(p - 1, kPatienceS);
      IdleJob idle{.hold = static_cast<std::uint64_t>(hold_s * counter.hz)};
      REQUIRE(pool.begin_block(id++, p) == Status::ok);
      REQUIRE(pool.run({&IdleJob::run, &idle, kind, bdsm::rt::fp_control_copy()}, p) == Status::ok);
      pool.end_block();
      pool.quiesce();
      INFO("kind " << static_cast<int>(kind));
      CHECK(idle.sent == (kind == JobKind::ahead ? p - 1 : 0));
      wd.tick();
    }
  }
}

// Claim: a pool's workers do not go home all at once: the first real-time worker's patience is half a
// millisecond, whatever the block's length, and each further one's twice that of the one before it; the
// caller, whose sound is there when it has a patience at all, waits a fifth of the first one's. Ordinary
// workers wait for ever, unless the timing says otherwise. Method: the numbers of patience_of, and those in
// the records of pools that have been started and have run nothing.
TEST_CASE("realtime pool: how long each participant waits in vain", "[rt_pool][patience][fifo]") {
  using bdsm::pools::patience_of;
  const double first[] = {0.1e-3, 0.5e-3, 1e-3, 2e-3, 4e-3, 8e-3};
  for (int w = 0; w < 6; ++w) {
    CHECK(std::fabs(patience_of(w, 0.5e-3) - first[w]) < 1e-12);
    CHECK(patience_of(w, 0.0) == 0.0);
  }
  CHECK(patience_of(63, 0.5e-3) == bdsm::pools::kMaxTimingS);
  const bdsm::pools::CounterInfo counter = bdsm::pools::counter_info();
  if (counter.source == bdsm::pools::CounterSource::none) SKIP("no usable counter to tell a pool's times by");
  // Every record of a pool with these workers holds the time that follows from the first worker's.
  const auto follow_from = [&](double first_s, const WorkerSetup& setup, int p, double timing_s) {
    PoolTiming t = rt_timing();
    t.patience_s = timing_s;
    RtPool pool(p, t);
    REQUIRE(pool.start(setup, p - 1) == Status::ok);
    for (int w = 0; w < p; ++w) {
      INFO("participant " << w << " of " << p);
      const double s = static_cast<double>(pool.record(w).clock.patience.most) / counter.hz;
      CHECK(std::fabs(s - patience_of(w, first_s)) < 1e-6);
    }
  };
  const int p = std::min(4, bdsmtest::block_pool::max_spin_p());
  follow_from(0.0, WorkerSetup{}, p, 0.0);
  follow_from(2e-3, WorkerSetup{}, p, 2e-3);
  if (!realtime_granted()) return;
  follow_from(0.5e-3, realtime_setup(64.0 / 48000.0), rt_participants(4), 0.0);
  follow_from(0.5e-3, realtime_setup(1024.0 / 48000.0), rt_participants(4), 0.0);
  follow_from(3e-3, realtime_setup(64.0 / 48000.0), rt_participants(4), 3e-3);
}

// Claim: a caller that has all it needs and only sees its workers in (rt/list_job.hpp) does not wait for one
// that is stuck in a unit: its own patience over, it leaves, while that worker still has the unit. When it
// needs the round's end it waits for it. The same in the fallback. Method: LeftRound on a pool that has one
// worker fewer than the caller asks for, so that it has somebody to wait for until the end; the first
// worker's patience is 2 ms, the caller's a fifth of that.
TEST_CASE("realtime pool: the caller does not wait for a stuck worker when it has all it needs",
          "[rt_pool][patience][W19][tsan]") {
  const bdsm::pools::CounterInfo counter = bdsm::pools::counter_info();
  if (counter.source == bdsm::pools::CounterSource::none) SKIP("no usable counter to hold a unit by");
  const int threads = std::min(3, bdsmtest::block_pool::max_spin_p());
  if (threads < 2) SKIP("one core: no worker can run beside the caller");
  for (const bool spins : {false, true}) {
    INFO((spins ? "the fallback: the wait in spins" : "the wait by the counter"));
    PoolTiming t = rt_timing();
    t.patience_s = 2e-3;
    t.spin_clock = spins;
    RtPool pool(threads + 1, t);
    REQUIRE(pool.start(WorkerSetup{}, threads - 1) == Status::ok);
    LeftRound round{.threads = threads, .most = static_cast<std::uint64_t>(kBoundS * kSlow * counter.hz)};
    bdsm::rt::ListJob job;
    REQUIRE((job.init(round.spec()) == Status::ok && job.bind<TimedSpin>(pool) == Status::ok));
    bdsmtest::Watchdog wd = guard("the caller and a stuck worker", pool);
    for (std::uint64_t r = 1; r <= 5; ++r) {
      REQUIRE(wait_until([&] { return all_parked(pool, threads - 1); }, kBoundS * kSlow));
      REQUIRE(pool.begin_block(r, threads + 1) == Status::ok);
      REQUIRE(job.allow(1, threads + 1) == Status::ok);
      CHECK((job.has_result(r) && job.work_until_joined(r) == Status::ok));
      CHECK((pool.record(0).clock.patience.over && !job.done()));
      round.left = true;
      job.finish();
      pool.end_block();
      CHECK((job.done() && round.in_time));
      if (!round.in_time) break;  // it has waited until the worker's time was over: once is enough
      wd.tick();
    }
    job.unbind();
  }
}

// Claim: a block that is late, but not by as much, changes nothing; and an ordinary worker, which the system
// can interrupt for anybody, has no bound at all, however late its block. Method: HoldJob with a row unit
// held for 10 ms on a worker, under the default bound (a tenth of a second past the period); and, with
// interactive workers under the shortest bound, for 30 ms, thirty times that. A block of the first kind that
// took longer than the bound, from before it began until every worker slept again, is this machine's doing:
// in it a worker may be right to give up its class. It does not count, and the class is given back.
TEST_CASE("realtime pool: a block that is late, or has ordinary workers, leaves every worker its class",
          "[rt_pool][too_late][class][fifo][tsan]") {
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no usable counter here");
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  for (const bool ordinary : {false, true}) {
    INFO((ordinary ? "ordinary workers, the shortest bound" : "real-time workers, the default bound"));
    if (!ordinary && !realtime_granted()) continue;
    PoolTiming t = rt_timing();
    if (ordinary) t.give_up_s = bdsm::pools::kMinGiveUpS;
    RtPool pool(p, t);
    if (ordinary) {
      REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);
    } else {
      bool realtime = false;
      REQUIRE(start_workers(pool, p - 1, realtime));
      REQUIRE(realtime);
    }
    HoldJob job(p);
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
    bdsmtest::Watchdog wd = guard("a block that is late", pool);
    HoldJob::Config c;
    c.hold_samples = 1;
    c.sample_hold_s = ordinary ? 30e-3 : 10e-3;
    job.set(c);
    const double bound_s = realtime_setup().period_s + bdsm::pools::kGiveUpS;
    std::uint64_t id = 0, left = 0, lost = 0;  // blocks left and classes given up in blocks that do not count
    int judged = 0;                            // blocks that count and in which a worker held the unit
    for (const TimeBound on(3 * kBoundS * kSlow); judged < 3 && on.left();) {
      const int before = job.row_holds();
      const auto began = std::chrono::steady_clock::now();
      REQUIRE(hold_block(pool, job, id++, p, kHoldSamples) == Status::ok);
      REQUIRE(wait_until([&] { return all_parked(pool, p - 1); }, kBoundS * kSlow));
      const std::chrono::duration<double> lasted = std::chrono::steady_clock::now() - began;
      wd.tick();
      if (!ordinary && lasted.count() >= bound_s) {
        left = sum_of(pool, p - 1, &WorkerCounts::too_late);
        lost = sum_of(pool, p - 1, &WorkerCounts::gave_up);
        REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
        continue;
      }
      CHECK(pool.gave_up() == 0);
      CHECK(pool.ready_workers() == p - 1);
      CHECK(sum_of(pool, p - 1, &WorkerCounts::too_late) == left);
      CHECK(sum_of(pool, p - 1, &WorkerCounts::gave_up) == lost);
      if (job.row_holds() > before) ++judged;
    }
    CHECK(judged == 3);
  }
}

// Claim: the caller's class may be given again at any moment, also while workers give theirs up (the front
// end's thread knows nothing of the block): none is lost. Whatever the order, a worker that the pool calls
// ready has the class, one more call at rest brings every worker back, and the jobs keep the twin's bits.
// Method: a host's thread runs 200 blocks (60 in a slow build) with a row unit held for 0 to 6 ms on a
// worker, under a bound of 2 ms, while the test's thread calls apply_caller_class every 0 to 2 ms.
TEST_CASE("realtime pool: a block far too late: the class given again and again while workers give it up",
          "[rt_pool][too_late][class][fifo][tsan]") {
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  if (!realtime_granted()) SKIP("the real-time class refused here: ordinary workers have no bound");
  PoolTiming t = rt_timing();
  t.give_up_s = bdsm::pools::kMinGiveUpS;
  RtPool pool(p, t);
  REQUIRE(pool.start(realtime_setup(1e-3), p - 1) == Status::ok);
  REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
  HoldJob job(p);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  bdsmtest::Watchdog wd = guard("the class given again and again", pool);
  const int blocks = kSlow > 1.0 ? 60 : 200;
  std::atomic<bool> over{false};
  std::atomic<int> refused{0};
  std::thread host([&] {
    std::mt19937_64 rng(71);
    for (int b = 0; b < blocks; ++b) {
      HoldJob::Config c;
      c.hold_samples = 1;
      c.sample_hold_s = 1e-3 * static_cast<double>(rng() % 7);
      job.set(c);
      if (hold_block(pool, job, static_cast<std::uint64_t>(b), p, kHoldSamples) != Status::ok)
        refused.fetch_add(1);
    }
    over.store(true, std::memory_order_release);
  });
  std::mt19937_64 rng(72);
  int given = 0, not_given = 0;
  while (!over.load(std::memory_order_acquire)) {
    if (pool.apply_caller_class(rt_caller()) == Status::ok) {
      ++given;
    } else {
      ++not_given;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(rng() % 2000));
    wd.tick();
  }
  host.join();
  CHECK(refused.load() == 0);
  CHECK(not_given == 0);
  REQUIRE(wait_until([&] { return all_parked(pool, p - 1); }, kBoundS * kSlow));
  CHECK(ready_are_realtime(pool, p - 1));
  const std::uint64_t gave_up = sum_of(pool, p - 1, &WorkerCounts::gave_up);
  WARN("the class given " << given << " times in " << blocks << " blocks; given up " << gave_up << " times, "
                          << sum_of(pool, p - 1, &WorkerCounts::too_late) << " blocks left too late, "
                          << job.row_holds() << " units held");
  if (p > 2 && job.row_holds() > 0) CHECK(gave_up > 0);
  REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
  CHECK(pool.gave_up() == 0);
  CHECK(pool.ready_workers() == p - 1);
  for (int w = 1; w < p; ++w) CHECK(is_realtime(pool, w));
  HoldTwin twin(p);
  for (int k = 0; k < blocks; ++k) twin.run(kHoldSamples);
  CHECK(job.digest() == twin.job.digest());
}

// ===========================================================================================================
// The worst case: a real-time thread of ours on every core
// ===========================================================================================================

#if defined(__APPLE__)
namespace {

/// An ordinary thread that would like to run all the time, as some of the system do that keep a Mac alive. It
/// notes how long it had to go without a whole millisecond on a core, and how much of the time it had one.
class Canary {
 public:
  Canary() : thread_([this] { sing(); }) {}
  Canary(const Canary&) = delete;
  Canary& operator=(const Canary&) = delete;
  ~Canary() { stop(); }
  /// It ends; then longest_s and share stand.
  void stop() {
    over_.store(true, std::memory_order_relaxed);
    if (thread_.joinable()) thread_.join();
  }
  double longest_s = 0.0;  ///< the longest time without a whole millisecond on a core [s]
  double share = 0.0;      ///< of its life, the part it spent on one

 private:
  /// Its thread: it looks at the clock again and again. Two looks more than 0.1 ms apart: it was away.
  void sing() {
    using Clock = std::chrono::steady_clock;
    const auto seconds = [](Clock::duration d) { return std::chrono::duration<double>(d).count(); };
    const Clock::time_point born = Clock::now();
    Clock::time_point fed = born;     // the last whole millisecond ended then
    Clock::time_point since = born;   // it has been on a core since then
    Clock::time_point before = born;  // its last look
    double on_core_s = 0.0;
    while (!over_.load(std::memory_order_relaxed)) {
      const Clock::time_point now = Clock::now();
      if (seconds(now - before) > 1e-4) {
        since = now;
      } else {
        on_core_s += seconds(now - before);
      }
      before = now;
      if (seconds(now - since) < 1e-3) continue;
      longest_s = std::max(longest_s, seconds(now - fed));
      fed = since = now;
    }
    longest_s = std::max(longest_s, seconds(Clock::now() - fed));
    share = on_core_s / seconds(Clock::now() - born);
  }

  std::atomic<bool> over_{false};  ///< stop()
  std::thread thread_;             ///< last: it uses the rest
};

/// What the caller's thread does in the worst case.
struct Worst {
  const char* what;  ///< in words
  double takes;      ///< each block takes so many times as long as it plays; 0: one that does not end
  double at_most_s;  ///< with the guard an ordinary thread goes without a core for no longer
};

/// Three seconds with a real-time thread of ours on each of `p` cores, all there are: one block that does not
/// end, a worker keeping a unit all the while, or block after block that takes longer than it plays, one
/// right after the other. The workers park between two blocks then, and once in fifty blocks the caller
/// sleeps for five microseconds: enough for macOS to leave every one of them its class for good, as it left
/// it to the program that stopped the Mac. With the guard, which is the pool's bound, the common pause and
/// the late watch, or without. The canary stands beside it.
void all_cores(int p, const Worst& worst, bool guarded, Canary& canary) {
  constexpr double kRunS = 3.0;
  constexpr double kPeriod128S = 128.0 / 48000.0;
  const double hz = bdsm::pools::counter_info().hz;
  PoolTiming t;  // as the plug-in has it, rests and all
  bdsm::pools::LateRules late;
  bdsm::pools::PauseRules pause;
  if (!guarded) t.give_up_s = late.late_s = pause.work_s = 60.0;  // far longer than the run
  RtPool pool(p, t);
  REQUIRE(pool.start(realtime_setup(kPeriod128S), p - 1) == Status::ok);
  REQUIRE(pool.apply_caller_class(rt_caller()) == Status::ok);
  REQUIRE(pool.ready_workers() == p - 1);
  HoldJob job(p);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  HoldJob::Config c;
  if (worst.takes == 0.0) {
    c.hold_samples = 1;
    c.sample_hold_s = kRunS;
  } else {
    c.main_busy_s = worst.takes * kPeriod128S;
  }
  job.set(c);
  bdsm::pools::LateWatch watch(hz, late);
  bdsm::pools::CommonPause common(hz, pause);
  bdsmtest::host::AudioThread host(ThreadClass::realtime, kPeriod128S);
  bdsmtest::Watchdog wd = guard("the worst case", pool);
  bool refused = false;
  host.run([&] {
    const std::uint64_t from = bdsm::pools::counter_now();
    const std::uint64_t run = bdsm::pools::ticks_of(kRunS, hz);
    for (std::uint64_t id = 0; bdsm::pools::counter_now() - from < run && !refused; ++id) {
      const std::uint64_t entry = bdsm::pools::counter_now();
      const bool with = !common.due(entry) && !watch.away();
      if (with) common.enter(entry);
      refused = hold_block(pool, job, id, with ? p : 1, 1) != Status::ok;
      const std::uint64_t end = bdsm::pools::counter_now();
      if (with) common.leave(end);
      (void)watch.after_block(entry, end, kPeriod128S, with && pool.last_block().admitted > 0,
                              common.asleep(end));
      if (id % 50 == 49) std::this_thread::sleep_for(std::chrono::microseconds(5));
    }
  });
  canary.stop();
  CHECK_FALSE(refused);
  CHECK(host.realtime());
  WARN(worst.what << (guarded ? ", with the guard" : ", without it")
                  << ": an ordinary thread went without a core for " << 1e3 * canary.longest_s
                  << " ms at most, and had one for " << 100.0 * canary.share
                  << "% of the time; the class given up " << sum_of(pool, p - 1, &WorkerCounts::gave_up)
                  << " times, the host far behind " << watch.found_late() << " times, no pause in common "
                  << common.rests() << " times");
}

}  // namespace

// Claim: with a real-time thread of ours on every core of the machine an ordinary thread, on which the system
// may depend, waits for a core not much longer than the guard says: a tenth of a second and the length of a
// block when one block does not end; 0.3 s when all blocks take half as long again as they play, which is
// when the host is a tenth of a second behind; a second when they are too long by a twentieth, so that it
// takes far longer to fall behind and the common pause comes first. Reported beside it, without a judgment,
// is the same without the guard. A block without an end is then stopped by macOS, which takes the class after
// a second; blocks that are late one after the other by nobody, since everybody's short sleep between them
// keeps the class (thread_class.hpp: this has stopped a Mac). Method: all_cores() on all cores, a canary
// beside it, some 0.4 s more allowed than that. GitHub's Macs are virtual ones, which now and then stand
// still for a while by themselves. That can only make the canary's wait longer, so there are three tries at
// most, and one within the bound is enough. What is judged comes first: the rest may stop the machine.
//
// Hidden, and refused anywhere but on GitHub's machines (CI's step names it): it may stop the one it runs on.
TEST_CASE("realtime pool: the worst case, a real-time thread of ours on every core", "[.worst-case]") {
  const char* const github = std::getenv("GITHUB_ACTIONS");
  if (github == nullptr || std::string(github) != "true") SKIP("only on a machine of GitHub's");
  if (bdsm::pools::counter_info().source == bdsm::pools::CounterSource::none) SKIP("no usable counter here");
  const int cores = bdsmtest::block_pool::cores();
  const int p = rt_participants(cores);
  if (p < cores || p < 2) SKIP("more cores than threads: they would not all be taken");
  constexpr std::array kWorst{Worst{"a block that does not end", 0.0, 0.5},
                              Worst{"every block too long by a half", 1.5, 0.7},
                              Worst{"every block too long by a twentieth", 1.05, 1.4}};
  for (const Worst& worst : kWorst) {
    INFO(worst.what);
    double longest_s = worst.at_most_s;
    for (int k = 0; k < 3 && longest_s >= worst.at_most_s; ++k) {
      Canary canary;
      all_cores(p, worst, true, canary);
      longest_s = canary.longest_s;
    }
    CHECK(longest_s < worst.at_most_s);
  }
  for (const Worst& worst : kWorst) {
    Canary canary;
    all_cores(p, worst, false, canary);
  }
}
#endif

// ===========================================================================================================
// Level 0: the twin's bits under RealtimePool<TimedSpin>, with everything that leaves a worker out
// ===========================================================================================================

namespace {

/// Rules that act often, so the cap moves block by block (a stall on any timed wait; a fall on one block with
/// a worker absent or more than 10 us late, about every second join here; short holds and waits): the
/// identity check's, not the front end's.
bdsm::pools::StallRules eager_stall() {
  bdsm::pools::StallRules r;
  r.share = 0.0;
  r.floor_s = 0.0;
  r.hold = 3;
  r.max_hold = 12;
  r.reset_after = 40;
  return r;
}
bdsm::pools::AdaptiveRules eager_adaptive() {
  bdsm::pools::AdaptiveRules r;
  r.late_share = 0.0;
  r.late_floor_s = 10e-6;
  r.window = 8;
  r.bad_to_lower = 1;
  r.retry = 5;
  r.max_retry = 40;
  r.reset_after = 60;
  return r;
}

/// What an identity configuration met, in blocks: each way a worker is left out, and blocks with several
/// workers in them, so that the bits checked are the pool's at work and not a serial run's.
struct RtCoverage {
  int pending = 0;            ///< at P > 1 while the class was pending: none admitted
  int together = 0;           ///< joined by two workers (by the one there is, at P = 2 and 3)
  int rested = 0;             ///< sat out by a resting worker
  int absent = 0;             ///< an admitted worker neither joined nor rested
  int left_out = 0;           ///< the budget granted fewer workers than the block wanted
  int lowered = 0;            ///< run at a cap the rules had lowered
  std::uint64_t firings = 0;  ///< the stall detector's firings
  std::uint64_t falls = 0;    ///< the adaptive cap's steps down
  std::uint64_t rises = 0;    ///< and up again
};

/// One identity configuration at P = p (the claim below): what its blocks met. There are 400, and more until
/// the scheduler has done its part of the coverage: workers together, resting and absent, both ways of the
/// cap and, if `fire`, a firing of the stall detector. It gives up after 2,000 blocks and 10 s (x kSlow),
/// both: a starved machine takes longer than that for the 400 alone. (At background priority on a busy Mac 3
/// of 60 runs had met no rest within the 400 at some P, 2026-12-23: a worker rests after 5 ms without a park
/// of 1 ms, and there most parks last longer.)
RtCoverage rt_identity(int p, std::uint64_t seed, bool fire) {
  INFO("P = " << p << ", seed " << seed);
  RtCoverage n;
  auto rec = std::make_unique<Recorder>();
  // A rest every 5 ms: only a park of 1 ms counts as blocking, which the gaps between the blocks here are
  // not, so a worker's short sleeps there spare it no rest.
  PoolTiming timing = rt_timing(true);
  timing.rest_after_s = 5e-3;
  timing.rest_min_s = 1e-3;
  ProcessBudget budget(p - 1);  // it outlives the pool
  RtTestPool pool(p, timing);
  OnExit release_held{[&pool] { pool.holds().before_count_at[1].release(); }};
  pool.set_observer(rec.get());
  // Worker 2's class fails (if there is a worker 2): it never joins.
  if (p > 2) pool.holds().fault_at[2].store(true);
  const bool realtime = pool.start(realtime_setup(), p - 1) == Status::ok;
  if (!realtime) {
    REQUIRE(pool.start(WorkerSetup{}, p - 1) == Status::ok);  // the system refuses real time: realtime-normal
  }
  const Shape shape{3, true, true, p};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  Twin twin(shape);
  // A second plan on the pool: in each sample of its jobs a worker holds the first row unit it takes for
  // 20 us, so participant 0 waits past the lazy checks and the stall detector has something to fire on.
  HoldJob stalls(p);
  REQUIRE(stalls.init() == Status::ok);
  REQUIRE(stalls.bind<TimedSpin>(pool) == Status::ok);
  HoldTwin stalls_twin(p);
  HoldJob::Config held;
  held.sample_hold_s = 20e-6;
  held.hold_samples = kHoldSamples;
  stalls.set(held);
  bdsmtest::Watchdog wd = guard("real-time identity", pool, &job);
  std::mt19937_64 rng(seed);
  // A random number in 0 .. k - 1.
  auto draw = [&rng](int k) { return static_cast<int>(rng() % static_cast<std::uint64_t>(k)); };
  bdsm::pools::StallDetector stall(eager_stall());
  bdsm::pools::AdaptiveCap adaptive(eager_adaptive());
  const double period = 64.0 / 48000.0;
  bool applied = !realtime;
  const auto met_all = [&] {
    return p == 1 || (n.together > 0 && n.rested > 0 && n.absent > 0 && n.lowered > 0 &&
                      adaptive.lowered() > 0 && adaptive.raised() > 0 && (!fire || stall.firings() > 0));
  };
  int b = 0;
  for (const TimeBound on(5.0 * kBoundS * kSlow); b < 400 || (!met_all() && (b < 2000 || on.left())); ++b) {
    // Pending for the first 30 blocks, then the caller's class (worker 2's call fails again); at P = 1
    // there is no worker to give it to (not_ready).
    if (!applied && b == 30) {
      REQUIRE(pool.apply_caller_class(rt_caller()) == (p > 1 ? Status::ok : Status::not_ready));
      applied = true;
    }
    // The workers ready now: every one but the failed, none while the class is pending.
    const int ready = applied && p > 1 ? p - 1 - (p > 2 ? 1 : 0) : 0;
    // The budget for blocks 150-249, of which the test holds a random part, as another pool's block would.
    if (b == 150) pool.set_budget(&budget);
    if (b == 250) pool.set_budget(nullptr);
    const bool budgeted = b >= 150 && b < 250;
    const int elsewhere = budgeted ? budget.reserve(draw(p)) : 0;
    // The cap: in every third block the rules', which see those blocks alone, as a front end's do; else P;
    // one block in eight at a random P. In every 8th block (every third of them the rules') worker 1 is held
    // on its way back to the word until the jobs are done, and every 12th, the rules', runs a job with held
    // units.
    const bool governed = b % 3 == 0;
    const bool hold = b % 8 == 4 && p > 1;
    const bool stall_job = b % 12 == 6;
    if (hold) pool.holds().before_count_at[1].arm();
    const int ruled = std::min(stall.cap(p), adaptive.cap(p));
    const int bp = draw(8) == 0 ? 1 + draw(p) : governed ? ruled : p;
    if (governed && bp == ruled && ruled < p) ++n.lowered;
    REQUIRE(pool.begin_block(static_cast<std::uint64_t>(b), bp) == Status::ok);
    const int jobs = 1 + draw(3);
    for (int k = 0; k < jobs; ++k) {
      const int len = 1 + draw(job.left_in_tick());
      const int cap = draw(3) == 0 ? 1 + draw(p) : p;  // a job's own cap, above the block's at times
      REQUIRE(job.run(len, cap) == Status::ok);
      twin.run(len);
      REQUIRE(job.digest() == twin.job.digest());
    }
    if (stall_job) {
      REQUIRE(stalls.run(kHoldSamples, bp) == Status::ok);
      stalls_twin.run(kHoldSamples);
      REQUIRE(stalls.digest() == stalls_twin.job.digest());
    }
    if (hold) pool.holds().before_count_at[1].release();
    pool.end_block();
    budget.release(elsewhere);
    const BlockStats& s = pool.last_block();
    REQUIRE(s.joined + s.rested + s.absent == s.admitted);
    CHECK(s.wanted <= ready);
    if (bp == p) CHECK(s.wanted == ready);
    CHECK(s.admitted == (budgeted ? std::min(s.wanted, p - 1 - elsewhere) : s.wanted));
    if (p > 2) CHECK(s.join_s[2] == -1.0);  // the failed worker never joins
    if (!applied && bp > 1) ++n.pending;
    if (ready > 0 && s.joined >= std::min(2, ready)) ++n.together;
    if (s.rested > 0) ++n.rested;
    if (s.absent > 0) ++n.absent;
    if (s.admitted < s.wanted) ++n.left_out;
    if (governed) {
      stall.after_block(s, period);
      adaptive.after_block(s, period);
    }
    wd.tick();
  }
  pool.holds().clear_faults();
  if (p > 2) CHECK(pool.worker_counts(2).joins == 0);
  n.firings = stall.firings();
  n.falls = adaptive.lowered();
  n.rises = adaptive.raised();
  WARN("real-time identity at P = " << p << (realtime ? "" : " (realtime-normal)") << ": of " << b
                                    << " blocks, pending " << n.pending << ", workers together " << n.together
                                    << ", with a rest " << n.rested << ", an absence " << n.absent
                                    << ", left out by the budget " << n.left_out
                                    << ", at a cap the rules lowered " << n.lowered << "; stall firings "
                                    << n.firings << ", steps down " << n.falls << ", up " << n.rises);
  if (p > 1) {
    if (realtime) CHECK(n.pending > 0);
    CHECK(n.together > 0);
    CHECK(n.rested > 0);
    CHECK(n.absent > 0);
    CHECK(n.left_out > 0);
    CHECK(n.lowered > 0);
    CHECK(n.falls > 0);
    CHECK(n.rises > 0);
  }
  return n;
}

}  // namespace

// Claim: Level 0 under the real-time instantiation: the serial twin's bits at P = 1 to rt_participants(8)
// (realtime_pool_fixture.hpp) under RealtimePool<TimedSpin>, with a worker whose class failed (worker 2), the
// class pending for the first 30 blocks, a worker held through every 8th block, workers resting every 5 ms, a
// budget another pool holds a random part of for 100 blocks, random caps per block and per job, and the stall
// detector and the adaptive cap (with eager values) choosing every third block's cap, on units held on a
// worker and on workers late or absent. Each of these happened, and blocks with two workers in them, at every
// P above 1 (the stall detector's firings at one P at least). Method: rt_identity at each P, 400 blocks or,
// on a busy machine, as many as that takes; its counts from the blocks' own statistics, against a model of
// the ready workers and the budget.
TEST_CASE("realtime pool: the twin's bits at every P with workers failed, pending, late, resting, budgeted",
          "[rt_pool][identity][tsan]") {
  const int top = rt_participants(kTsan ? 4 : 8);
  std::uint64_t firings = 0;
  for (int p = 1; p <= top; ++p) {
    const bool fire = p == top && firings == 0;  // the last P has to show one if none did
    firings += rt_identity(p, 900U + static_cast<std::uint64_t>(p), fire).firings;
  }
  if (top > 1) CHECK(firings > 0);
}

// ===========================================================================================================
// The real-time evidence: the probe, RealtimeSanitizer, the wake
// ===========================================================================================================

namespace {

using bdsmtest::rt::Probe;
using bdsmtest::rt::ThreadCounts;
using bdsmtest::rt_pool::RtRun;
using bdsmtest::rt_pool::run_rt_instance;

}  // namespace

// Claim: where page faults are counted by thread, an instance with faults is judged at once if the kernel
// moved no page of memory while it ran; if it did, a fresh one is judged in its place, and so on; and the
// last of them is judged whatever the kernel did, so that a fault which comes again each time is found.
// Method: made-up instances and made-up books of the kernel's, no thread.
TEST_CASE("realtime pool: a page fault that may be the kernel's is looked for in a fresh instance",
          "[rt_pool][probe][judge]") {
  // An instance has `faults` page faults, and the kernel moves `moved` pages while it runs.
  struct Made {
    long faults = 0;
    std::uint64_t moved = 0;
  };
  struct Case {
    const char* name;
    std::vector<Made> made;  // in the order they are run, the first of the process first
    std::size_t runs;        // how many of them are run, with at most three more
    long judged;             // the faults of the one that is judged
  };
  const std::vector<Case> cases{
      {"no fault, a quiet kernel", {{0, 0}, {0, 0}}, 2, 0},
      {"no fault, a busy kernel", {{0, 9}, {0, 9}}, 2, 0},
      {"a fault in the first instance only", {{198, 9}, {0, 0}}, 2, 0},
      {"a fault, a quiet kernel", {{0, 0}, {1, 0}}, 2, 1},
      {"a fault, a busy kernel, then none", {{0, 0}, {1, 9}, {0, 9}}, 3, 0},
      {"faults, a busy kernel, then a quiet one", {{0, 0}, {1, 9}, {2, 9}, {3, 0}}, 4, 3},
      {"a fault each time, a busy kernel", {{1, 9}, {1, 9}, {2, 9}, {3, 9}, {4, 9}}, 5, 4},
  };
  for (const Case& c : cases) {
    INFO(c.name);
    std::size_t next = 0;
    std::uint64_t books = 1000;
    const auto instance = [&] {
      const Made& m = c.made.at(next++);  // throws if more are run than the case expects
      books += m.moved;
      RtRun run;
      run.threads.resize(2);
      run.threads[1].faults = m.faults;  // the other thread's are not counted: -1
      return run;
    };
    const bdsmtest::rt_pool::RtRuns all =
        bdsmtest::rt_pool::run_counted_by_thread(instance, 3, [&] { return books; });
    CHECK(all.runs.size() == c.runs);
    CHECK(all.fresh().faults() == c.judged);
    CHECK(all.runs.front().moved == c.made.front().moved);
  }
}

// Claim: where calls are counted for the whole process, a call of the measured code is told from those of
// another thread, however many of an instance's windows the other thread is in: as many instances are
// compared as it takes, three where nobody disturbs them, and the end comes if there is a call in every
// window. Method: made-up instances of 42 blocks, no thread. In each block the other thread has a call with
// the chance `share`; the measured code has one in block 17, or none. The numbers are drawn from seeds, 200
// for every share: chance may leave a block in one of a thousand.
TEST_CASE("realtime pool: a call of the measured code is told from another thread's",
          "[rt_pool][probe][judge]") {
  constexpr long kBlocks = 42;
  constexpr int kTimes = 200;
  for (const double share : {0.0, 0.03, 0.1, 0.4, 0.7}) {
    for (const bool ours : {false, true}) {
      CAPTURE(share, ours);
      int found = 0;
      std::size_t most = 0;
      for (unsigned seed = 1; seed <= kTimes; ++seed) {
        std::mt19937 rng(seed);
        const auto instance = [&] {
          RtRun run;
          run.window.windows = kBlocks;
          for (long b = 0; b < kBlocks; ++b) {
            const bool another = static_cast<double>(rng()) < share * 4294967296.0;
            if (another || (ours && b == 17)) run.window.call_blocks[0] |= std::uint64_t{1} << b;
          }
          return run;
        };
        const bdsmtest::rt_pool::RtRuns all = bdsmtest::rt_pool::run_counted_by_process(instance, 2);
        found += all.calls_recur;
        CHECK_FALSE(all.faults_recur);
        most = std::max(most, all.runs.size());
      }
      if (ours) CHECK(found == kTimes);
      if (!ours) CHECK(found <= 1);
      // Undisturbed: the first of the process, the one that is judged, and for a call two that it is compared
      // with.
      if (share == 0.0) CHECK(most == (ours ? 4 : 2));
      CHECK(most < 2 + bdsmtest::rt_pool::kMostInstances);
      WARN("another thread in " << 100.0 * share << " % of the windows, " << (ours ? "a" : "no")
                                << " call of ours: found " << found << " of " << kTimes << " times, " << most
                                << " instances at most");
    }
  }
  const auto always = [] {
    RtRun run;
    run.window.windows = kBlocks;
    run.window.call_blocks[0] = (std::uint64_t{1} << kBlocks) - 1;
    return run;
  };
  const bdsmtest::rt_pool::RtRuns all = bdsmtest::rt_pool::run_counted_by_process(always, 2);
  CHECK((all.calls_recur && all.runs.size() == 2 + bdsmtest::rt_pool::kMostInstances));
}

// Claim: an instance that the machine spoils is made again until one is whole, and one that is spoiled each
// time comes back as such after kMostSpoiled more. Method: made-up instances, no thread.
TEST_CASE("realtime pool: an instance that the machine spoils is made again, a few times at most",
          "[rt_pool][probe][judge]") {
  using bdsmtest::rt_pool::kMostSpoiled;
  for (const int spoiled : {0, 1, kMostSpoiled, kMostSpoiled + 1, 100}) {
    INFO("the first " << spoiled << " are spoiled");
    int made = 0;
    const RtRun run = bdsmtest::rt_pool::unspoiled([&] {
      RtRun r;
      r.spoiled = made++ < spoiled;
      return r;
    });
    CHECK(made == 1 + std::min(spoiled, kMostSpoiled));
    CHECK(run.spoiled == (spoiled > kMostSpoiled));
  }
}

namespace {

/// TimedSpin on an audio thread that loses its core in the middle of a job, as on a machine that is not alone
/// on its hardware: at the next unit of its own cluster after `pool` has been set, participant 0 stands still
/// until every worker of that pool has given its class up. All of them wait in the job then, since a job is
/// open as long as the caller's cluster is (job.hpp).
class LosesItsCore : public bdsm::pools::TimedSpin {
  using Base = bdsm::pools::TimedSpin;

 public:
  using Base::Base;

  /// Where it happens next, once (null: nowhere): set by the test, between two blocks.
  static inline std::atomic<const RtPool*> pool{nullptr};

  /// TimedSpin's, and the standstill.
  void unit_boundary(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    Base::unit_boundary(at);
    const bool own = at.participant == 0 && at.cluster == 0 && at.sample >= 0;
    if (!own || at.what != bdsm::rt::Switch::unit_begin) return;
    const RtPool* const p = pool.exchange(nullptr, std::memory_order_relaxed);
    if (p == nullptr) return;
    // One to four seconds at most, where the workers need an eighth of one: they give up when the block is
    // 24 + 100 ms old.
    for (int i = 0; i < 100'000'000 && p->gave_up() < p->workers(); ++i) bdsm::rt::cpu_relax();
  }
};

}  // namespace

// Claim: if a thread of the probe's run loses its core for so long that the workers give their class up, the
// run ends with that block, waits for nobody, and says that it is spoiled; its samples are the serial twin's
// all the same; and run_rt_instances returns whole instances only. Method: LosesItsCore in the second block
// of the first instance, as GitHub's Mac had it (2026-12-29), at P = min(4, the cores).
TEST_CASE("realtime pool: an instance whose audio thread loses its core ends there and is made again",
          "[rt_pool][probe][rt][tsan]") {
  if (!realtime_granted()) SKIP("the real-time class is not granted: no worker gives it up");
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  std::size_t made = 0;
  RtRun first;
  double took_s = 0.0;
  const bdsmtest::rt_pool::RtRuns all = bdsmtest::rt_pool::run_rt_instances([&] {
    const bool loses = made++ == 0;
    int blocks = 0;
    bdsmtest::rt_pool::RtHooks hooks;
    hooks.before_block = [&](RtPool& pool) {
      if (loses && blocks++ == 1) LosesItsCore::pool.store(&pool, std::memory_order_relaxed);
    };
    const auto began = std::chrono::steady_clock::now();
    const RtRun run = run_rt_instance<LosesItsCore>(p, hooks);
    LosesItsCore::pool.store(nullptr, std::memory_order_relaxed);  // that pool is gone, whatever happened
    if (loses) {
      first = run;
      took_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    }
    return run;
  });
  CHECK(first.spoiled);
  CHECK((first.blocks >= 2 && first.blocks < 48));
  CHECK((first.late == 0 && first.refused == 0));
  CHECK(first.identical);
  CHECK(made > all.runs.size());
  for (const RtRun& run : all.runs) {
    CHECK_FALSE(run.spoiled);
    CHECK((run.late == 0 && run.refused == 0 && run.blocks >= 48));
    CHECK(run.identical);
  }
  WARN("the audio thread without its core: the instance ended after "
       << first.blocks << " blocks and " << took_s << " s; " << made << " made, " << all.runs.size()
       << " of them whole and kept");
}

// Claim: the real-time instantiation's per-thread checks (the probe, rt_probe.hpp), from block one in a
// fresh instance at P = 2 and min(4, the cores): nothing in a region (no allocation or free; on Linux no
// system call and, in a fresh instance, no page fault), per block id at most one wake on the audio thread
// and one park per worker, both outside regions; on macOS the task's counts over participant 0's windows
// (after the wake, every worker in, closed before end_block), judged where a block recurs in every fresh
// instance (as test_pool.cpp judges them); the twin's bits. Method: run_rt_instances: twice and more.
TEST_CASE("realtime pool: the probe from block one in a fresh instance at P = 2 and min(4, the cores)",
          "[rt_pool][probe][rt][tsan]") {
  const int top = rt_participants(4);
  if (top < 2) SKIP("one core: no worker can run beside the caller");
  std::vector<int> ps{2};
  if (top > 2) ps.push_back(top);
  for (const int p : ps) {
    INFO("P = " << p);
    const bdsmtest::rt_pool::RtRuns all =
        bdsmtest::rt_pool::run_rt_instances([p] { return run_rt_instance(p); });
    const RtRun& fresh = all.fresh();
    for (const RtRun* run : {&all.runs[0], &fresh}) {
      const bool is_fresh = run == &fresh;
      INFO((is_fresh ? "a fresh instance" : "the first instance") << ", " << run->blocks << " blocks");
      CHECK(run->refused == 0);
      CHECK(run->late == 0);
      CHECK(run->identical);
      for (int q = 0; q < p; ++q) {
        const auto i = static_cast<std::size_t>(q);
        const ThreadCounts& c = run->threads[i];
        INFO(run->text[i]);
        CHECK(c.attached == (q > 0 || true));
        if (Probe::counts_allocations()) CHECK((c.allocations == 0 && c.frees == 0));
        CHECK(c.wakes_in_region == 0);
        CHECK(c.parks_in_region == 0);
        CHECK(c.extra_wakes == 0);
        CHECK(c.extra_parks == 0);
        if (q == 0) {
          CHECK(c.regions == run->blocks);
          CHECK(c.parks == 0);
          CHECK(c.wakes >= 1);
        } else {
          CHECK(c.regions == run->blocks);
          CHECK(c.wakes == 0);
          CHECK(c.parks > 0);
          CHECK(run->entered[i] > 0);
        }
        if (Probe::exact_syscalls() && c.syscalls >= 0) CHECK(c.syscalls == 0);
        if (is_fresh && Probe::exact_faults() && c.faults >= 0) CHECK(c.faults == 0);
      }
    }
    if (Probe::task_wide_counts() && fresh.window.measured) {
      if (Probe::exact_syscalls() && all.calls_recur) CHECK(fresh.window.syscalls == 0);
      if (Probe::exact_faults() && all.faults_recur) CHECK(fresh.window.faults == 0);
    }
    std::printf(
        "[P6.2 real time] P = %d: fresh instance %d blocks; windows %ld, system calls %ld, faults %ld\n", p,
        fresh.blocks, fresh.window.windows, fresh.window.syscalls, fresh.window.faults);
  }
}

namespace {

/// The plugin's call shape (as test_pool.cpp's process_block): one nonblocking function that opens the
/// block, runs its jobs and ends it. In the rtsan build RealtimeSanitizer checks everything it calls
/// (begin_block's wake excepted: the escape, under ScopedDisabler) and, on the workers, the in-block loop
/// and every job function they run.
Status rt_block(RtPool& pool, SynthJob& job, const int* lengths, int jobs, int p,
                std::uint64_t id) noexcept BDSM_NONBLOCKING {
  const Status s = pool.begin_block(id, p);
  if (s != Status::ok) return s;
  Status r = Status::ok;
  for (int j = 0; j < jobs && r == Status::ok; ++j) r = job.run(lengths[j], p);
  pool.end_block();
  return r;
}

}  // namespace

// Claim: under RealtimeSanitizer (the rtsan build runs every case so), the real-time pool's block from a
// nonblocking block function at P = 1, 2 and min(4, the cores: 3 on CI's macOS runner) makes no blocking
// call outside its one escape, on the audio thread or in a worker's in-block loop and jobs; elsewhere it is
// the same call shape's identity check. Method: 120 blocks of 1-4 jobs at each P (up to the cores), more
// until every worker ran a job (within kBoundS x kSlow).
TEST_CASE(
    "realtime pool: RealtimeSanitizer around a nonblocking block function at P = 1, 2 and min(4, cores)",
    "[rt_pool][rtsan][tsan]") {
  std::vector<int> ps;
  for (const int p : {1, 2, rt_participants(4)}) {
    if (p <= rt_participants(4) && (ps.empty() || p > ps.back())) ps.push_back(p);
  }
  for (const int p : ps) {
    INFO("P = " << p);
    RtPool pool(p, rt_timing());
    bool realtime = false;
    REQUIRE(start_workers(pool, p - 1, realtime));
    const Shape shape{3, true, true, p};
    SynthJob job(shape);
    REQUIRE(job.init() == Status::ok);
    REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
    Twin twin(shape);
    std::mt19937 rng(static_cast<unsigned>(81 + p));
    std::array<int, 4> lengths{};
    bdsmtest::Watchdog wd = guard("RealtimeSanitizer, the real-time pool", pool, &job);
    auto workers_ran = [&] {
      for (int w = 1; w < p; ++w) {
        if (pool.worker_counts(w).jobs == 0) return false;
      }
      return true;
    };
    int b = 0;
    const TimeBound on(kBoundS * kSlow);
    for (; b < 120 || ((b < 2400 || on.left()) && !workers_ran()); ++b) {
      const int jobs = 1 + static_cast<int>(rng() % 4U);
      int left = job.left_in_tick();
      for (int j = 0; j < jobs; ++j) {
        lengths[static_cast<std::size_t>(j)] = 1 + static_cast<int>(rng() % static_cast<unsigned>(left));
        left -= lengths[static_cast<std::size_t>(j)];
        if (left == 0) left = bdsm::kControlPeriod;
      }
      REQUIRE(rt_block(pool, job, lengths.data(), jobs, p, static_cast<std::uint64_t>(b)) == Status::ok);
      for (int j = 0; j < jobs; ++j) twin.run(lengths[static_cast<std::size_t>(j)]);
      REQUIRE(job.digest() == twin.job.digest());
      wd.tick();
    }
    CHECK(workers_ran());
  }
}

// Claim (the mutant W8's case): with idle time between blocks, every worker parked (its phase, the
// sleeper count) and 20 ms more, begin_block certainly wakes, from the nonblocking block function; its
// wake is the one escape, so RealtimeSanitizer reports nothing. Under W8 (the wake outside RealtimeOff)
// the rtsan build on Linux reports the futex call (RealtimeSanitizer intercepts syscall; on macOS it does
// not intercept __ulock_wake, so there W8 is not seen). Method: 20 such blocks at P = min(3, cores), each
// counted as woken (last_block().wakes).
TEST_CASE("realtime pool: the wake from a block function after every worker parked (W8's case)",
          "[rt_pool][rtsan][W8][tsan]") {
  const int p = rt_participants(3);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  RtPool pool(p, rt_timing());
  bool realtime = false;
  REQUIRE(start_workers(pool, p - 1, realtime));
  const Shape shape{3, true, true, p};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<TimedSpin>(pool) == Status::ok);
  Twin twin(shape);
  bdsmtest::Watchdog wd = guard("W8's case", pool, &job);
  int woken = 0;
  for (int b = 0; b < 20; ++b) {
    REQUIRE(wait_until([&] { return bdsmtest::block_pool::all_parked(pool, p - 1); }, kBoundS * kSlow));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const int n = 8;
    REQUIRE(rt_block(pool, job, &n, 1, p, static_cast<std::uint64_t>(b)) == Status::ok);
    twin.run(n);
    REQUIRE(job.digest() == twin.job.digest());
    if (pool.last_block().wakes > 0) ++woken;
    wd.tick();
  }
  CHECK(woken == 20);
}

#if defined(__APPLE__)
namespace {

/// What a back-to-back run left (priority_run).
struct PriorityRun {
  int lowest = 1000;         ///< the lowest current priority read of any worker
  std::uint64_t blocks = 0;  ///< the blocks run
  std::uint64_t rests = 0;   ///< the workers' rests that blocked
  long samples = 0;          ///< the reads of each worker's priority
};

/// Real-time workers at P = p in back-to-back 1,024-sample blocks for `seconds`, with the caller's class
/// for that period: each block one job that does nothing and 21.3 ms of the caller's own work, the workers
/// spinning in it. Their current priorities are read every 50 ms from a thread of its own: read by the
/// caller between two blocks, the reads would hold the next block back past the library's 4 us poll, the
/// workers would sleep there, and no run could ever show a demotion.
PriorityRun priority_run(int p, const PoolTiming& timing, double seconds) {
  PriorityRun out;
  RtPool pool(p, timing);
  REQUIRE(pool.start(realtime_setup(1024.0 / 48000.0), p - 1) == Status::ok);
  REQUIRE(pool.apply_caller_class(bdsmtest::block_pool::realtime_caller(1024.0 / 48000.0, 1)) == Status::ok);
  const double hz = bdsm::pools::counter_info().hz;
  const bdsm::rt::Job nop{[](const bdsm::rt::JobCall&) noexcept BDSM_NONBLOCKING {}, nullptr};
  std::atomic<bool> done{false};
  std::thread watcher([&] {
    while (!done.load()) {
      for (int w = 1; w < p; ++w) {
        const int now = bdsm::pools::current_priority(pool.handle(w));
        if (now >= 0) out.lowest = std::min(out.lowest, now);
      }
      ++out.samples;
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
  });
  const auto t0 = std::chrono::steady_clock::now();
  bool ok = true;
  while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < seconds) {
    ok = pool.begin_block(out.blocks++, p) == Status::ok && ok;
    ok = pool.run(nop, p) == Status::ok && ok;
    busy_counter(1024.0 / 48000.0, hz);
    pool.end_block();
  }
  done.store(true);
  watcher.join();
  CHECK(ok);
  for (int w = 1; w < p; ++w) out.rests += pool.worker_counts(w).rests;
  return out;
}

}  // namespace

// Claim: real-time workers in back-to-back 1,024-sample blocks (no idle between them: only the rest rule
// makes a worker block) keep their real-time priority, 97, read from thread_info's current priority, which
// the kernel's fail-safe lowers for a thread that computes for about a second without blocking (ADR-0003
// 3.7) while thread_policy_get still reports the time constraint. The control: with the rest rule off the
// same run loses it, so the reading does show a demotion and it is the rule that prevents one. Method:
// priority_run at P = min(3, cores) with the production timing for BDSM_P6_PRIORITY_S seconds (10 by default;
// the plan's 60 s run is made by hand), then with rest_after 60 s for 4 s, up to three times until a worker
// lost its priority. In CI (the CI variable set), where the VM's vCPUs can be taken from the guest, both are
// reported, not checked. So are the control and the number of rests in a sanitizer's or a debug build: there
// the caller's slower calls between two blocks can outlast the library's 4 us poll, and the workers sleep in
// that gap on their own (measured under ThreadSanitizer: 6-8 times a second, at most 0.8 s of processor time
// apart; on a crowded Mac so often that no rest was due in 10 s), so nothing is demoted with or without the
// rule.
TEST_CASE("realtime pool, macOS: back-to-back blocks keep every worker at real-time priority 97",
          "[rt_pool][priority][tsan]") {
  const int p = std::min(3, max_spin_p());
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  const double seconds = static_cast<double>(env_int("BDSM_P6_PRIORITY_S", 10));
  const bool ci = std::getenv("CI") != nullptr;
  const PriorityRun with = priority_run(p, PoolTiming{}, seconds);
  PoolTiming never;
  never.rest_after_s = 60.0;
  const bool quick = kSlow <= 1.0;    // the build is
  const bool control = !ci && quick;  // the control is checked, not only reported
  PriorityRun without = priority_run(p, never, 4.0);
  for (int k = 0; k < 2 && control && without.lowest >= 97; ++k) without = priority_run(p, never, 4.0);
  const char* note = "";
  if (ci) {
    note = " (CI: reported, not checked)";
  } else if (!control) {
    note = " (a slow build: the control and the rests reported, not checked)";
  }
  WARN("priority run at P = " << p << ": " << seconds << " s, " << with.blocks << " blocks back to back, "
                              << with.samples << " samples, rests " << with.rests << ", lowest priority "
                              << with.lowest << "; without the rest rule, 4 s: rests " << without.rests
                              << ", lowest priority " << without.lowest << note);
  if (quick) CHECK(with.rests > 0);
  CHECK(without.rests == 0);
  if (!ci) CHECK(with.lowest >= 97);
  if (control) CHECK(without.lowest < 97);  // a worker that never blocks is demoted
}
#endif

// ===========================================================================================================
// The lifecycle fuzz on the real-time pool
// ===========================================================================================================

// Claim: the lifecycle fuzz (block_pool_fixture.hpp) on RealtimePool<TimedSpin> with real-time workers,
// random pending periods, random class failures (a fifth of the workers' calls, at start and at
// apply_caller_class) and apply_caller_class among the calls: refusals as documented, no hang, the twin's
// bits, the statistics consistent with the model (pending blocks admit none; failed workers are never
// admitted). Where the system refuses the real-time class (Linux without the limit raised) the workers are
// interactive ones, their class's read-back made to fail as often, and the case says so: either way workers
// start, fail, are admitted and join, which it checks. Method: BDSM_P6_FUZZ_SEEDS seeds (3) of
// BDSM_P6_FUZZ_STEPS steps (2,000; 600 under TSan), the pool of min(4, cores - 1) participants so a core
// stays the caller's.
TEST_CASE("realtime pool: the lifecycle fuzz with class failures and pending periods",
          "[rt_pool][lifecycle][fuzz][fifo][tsan]") {
  const int seeds = env_int("BDSM_P6_FUZZ_SEEDS", 3);
  const int steps = env_int("BDSM_P6_FUZZ_STEPS", kTsan ? 600 : 2000);
  const int max = std::min(4, std::max(1, max_spin_p() - 1));
  const bool realtime = realtime_granted();
  if (!realtime) WARN("the system refuses the real-time class here: interactive workers, no caller's class");
  bdsmtest::block_pool::FuzzCounts all;
  for (int s = 0; s < seeds; ++s) {
    INFO("fuzz seed " << s);
    const bdsmtest::block_pool::FuzzCounts n = bdsmtest::block_pool::lifecycle_fuzz<RtTestPool>(
        "lifecycle fuzz, RealtimePool<TimedSpin>", 970U + static_cast<std::uint64_t>(s), steps, max,
        rt_timing(), realtime, true);
    all.starts += n.starts;
    all.starts_refused += n.starts_refused;
    all.worker_starts += n.worker_starts;
    all.faults += n.faults;
    all.begins += n.begins;
    all.admitted += n.admitted;
    all.joined += n.joined;
    all.jobs += n.jobs;
    all.applied += n.applied;
  }
  WARN("real-time lifecycle fuzz at P up to "
       << max << ": starts " << all.starts << " (with workers " << all.worker_starts << "; refused "
       << all.starts_refused << "), class calls made to fail " << all.faults << ", blocks " << all.begins
       << " (admitted a worker " << all.admitted << ", joined " << all.joined << "), jobs " << all.jobs
       << ", caller classes applied " << all.applied);
  CHECK(all.starts > 0);
  CHECK(all.begins > 0);
  CHECK(all.jobs > 0);
  if (max > 1) {
    CHECK(all.worker_starts > 0);
    CHECK(all.faults > 0);
    CHECK(all.admitted > 0);
    CHECK(all.joined > 0);
    if (realtime) CHECK(all.applied > 0);
  }
}
