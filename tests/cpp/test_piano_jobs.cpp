// -- Tests / Piano through jobs: the whole instrument on several threads against itself on one --------------
// OBJECT:    piano.hpp's job paths (its overview's "Through jobs" and "In blocks"; the latter's is
//            junctions/cluster_blocks_job.hpp): what bind_executor() binds, and what process() gives with an
//            executor bound.
// INVARIANT: a performance through jobs has the serial performance's bits (Level 0, signed zeros included):
//            both channels, every recording, every state of the piano and its energy books, after every call,
//            whatever the threads do and however many there are; no process() call allocates on any of its
//            threads, or frees on a worker's; the binding refuses what it cannot take, and no call of it
//            leaves a piano that sounds different.
// ENFORCED:  test: this file, in the default test run; the cases with threads carry the label tsan and run
//            alone, under a watchdog, and CI runs them under ThreadSanitizer too.
// SEE:       test_assembly_process.cpp (the same check of the one-key assemblies); test_piano.cpp and
//            test_cluster_blocks.cpp (whether the serial piano is right, sample by sample and in blocks);
//            t21/records.hpp (the records compared); turns.hpp (threads that take turns in a chosen order);
//            rt_probe.hpp (how a thread's allocations are counted).
//
// How the path is checked. Two pianos built from one spec play the same events in calls of the same random
// lengths. One steps serially; the other is bound to an executor. After every call the two must agree on bit
// patterns: in what they wrote, and in what they are (T21's records: every bank's and string's modes, the
// cluster's vectors, the contacts, the network, the bridge's carries, the dampers). A thread that read a
// value before it was written, or a balance booked out of order, shows as a different bit within the call
// that did it.
//
// What a job path can get wrong here is where it hands work over, so each call asks for something else: other
// recordings or none, one channel or none, audited or not, another cap on its threads. Each writes to the
// next stretch of one long buffer, as a host's blocks do, so a hook that still held the last call's pointers
// would write where this one does not.
//
// The performance is short (3,600 samples) and dense: a loud chord, both pedals, strikes on a hammer still in
// flight, keys let go under the pedal, all sound off, a silent key. Twelve keys carry most cases: single
// strings, pairs and triples, at the host rate and in sub-steps, damped and undamped. All 88 play in one.
//
// A piano whose strings go in blocks of 16 samples has a job of another kind, so it goes through all this
// too. It plays the dense performance, in which several hammers are nearly always on their strings, and a
// quieter one, in which the last hammer comes back and the strings ring on alone. And because its driver
// goes from one kind of phase to another several times a sample, a few of its samples are gone through in
// every order in which two threads can share them ("In chosen orders").

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/assembly_process.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "job_fixture.hpp"
#include "piano_jobs_fixture.hpp"
#include "rt_probe.hpp"
#include "t21/run_check.hpp"
#include "test_pool.hpp"
#include "turns.hpp"
#include "watchdog.hpp"

namespace {

using namespace bdsmtest::piano_jobs;  // NOLINT(google-build-using-namespace): the fixture is this file's
using bdsmtest::turns::SeededOrder;
using bdsmtest::turns::TurnPool;
using bdsmtest::turns::TurnWait;

/// A piano on the simplified board, and everything it writes.
template <class T>
using Twin = TwinOn<OnStandin<T>>;

/// The lockstep of a performance on such a piano (piano_jobs_fixture.hpp).
template <class T, class Wait, class Tick>
void play(const bdsm::PianoSpec& spec, bdsm::rt::Executor& ex, int max_cap, std::uint64_t seed, Tick&& tick,
          Music music = Music::dense) {
  play_on<OnStandin<T>, Wait>(spec, ex, max_cap, seed, tick, music, [](Twin<T>&) {});
}

}  // namespace

// ===========================================================================================================
// The bits
// ===========================================================================================================

// Claim: a performance through jobs has the serial piano's bits with one thread doing all the work, whatever
// path it takes: the serial executor under SerialSync (no atomics at all) and under SpinWait, and an executor
// of eight whose other seven never come (the caller claims every unit itself, the output unit last). With the
// board whole and split into ranges of its modes and ports; with a piano that has no network, no case, no
// pickups and one mic, where the output unit has less to do; and with one built for the most threads there
// can be. Method: play(), float and double. Exact.
TEMPLATE_TEST_CASE("a performance through jobs has the serial piano's bits, one thread", "[piano][job]",
                   float, double) {
  using bdsm::rt::SerialSync;
  using bdsm::rt::SpinWait;
  const auto none = [] {};
  bdsm::rt::SerialExecutor serial;
  bdsmtest::job::LoneExecutor lone(8);
  play<TestType, SerialSync>(*piano_of(kTwelve, 1), serial, 1, 11, none);
  play<TestType, SpinWait>(*piano_of(kTwelve, 8, {4, 5}), serial, 1, 12, none);
  play<TestType, SpinWait>(*piano_of(kTwelve, 8), lone, 8, 13, none);
  play<TestType, SpinWait>(*piano_of(kTwelve, 8, {7, 3}), lone, 8, 14, none);
  auto bare = piano_of(kTwelve, 8);
  bare->fdn = false;
  bare->case_noise = false;
  bare->pickups = false;
  bare->board.mic_count = 1;
  play<TestType, SpinWait>(*bare, lone, 8, 15, none);
  constexpr int kMost = bdsm::rt::JobPlan::kMaxParticipants;
  bdsmtest::job::LoneExecutor most(kMost);
  play<TestType, SpinWait>(*piano_of(kTwelve, kMost), most, kMost, 16, none);
}

// Claim: the same with threads, at every number of them from 2 to 4 (or to BDSM_P3_MAX_P, 8 at most; never
// more than the machine has cores), with every disturbance the test pool can make: workers late, absent,
// delayed inside units and between them, claiming in another order. No race (ThreadSanitizer), no hang (the
// watchdog). At odd counts the caller flushes subnormals to zero, which the workers take from it; at even
// ones the board is split. The workers took units, and one of them the output unit; none allocated or freed
// inside a block. When the piano goes, the pool's workers have left the last job. Method: play(), float and
// double, the workers under a probe. Exact.
TEMPLATE_TEST_CASE("a performance through jobs has the serial piano's bits, several threads",
                   "[piano][job][tsan]", float, double) {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int max_p = std::min(8, bdsmtest::pool::max_spin_p());
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  std::uint64_t trailed = 0;  // output units a worker took
  for (int P = 2; P <= max_p; ++P) {
    INFO("P " << P);
    bdsmtest::rt::Probe probe({.seccomp = false});  // the workers' allocations; joined before it ends
    {
      typename Pool::Options o;
      o.workers = P - 1;
      o.controls = bdsmtest::pool::all_controls(900U + static_cast<std::uint64_t>(P));
      o.probe = &probe;
      Pool pool(o);  // before the pianos, which quiesce it as they go
      bdsmtest::Watchdog wd("the piano through jobs", [&pool](std::FILE* f) { pool.dump(f); });
      std::optional<bdsm::DenormalGuard> flush;
      if (P % 2 == 1) flush.emplace();
      play<TestType, typename Pool::Wait>(
          *piano_of(kTwelve, 8, P % 2 == 0 ? bdsm::BoardRanges{4, 4} : bdsm::BoardRanges{}), pool, P,
          20U + static_cast<std::uint64_t>(P), [&wd] { wd.tick(); });
      CHECK(pool.quiesced());  // the bound piano is gone
      std::uint64_t units = 0;
      for (int w = 1; w < P; ++w) {
        const bdsmtest::pool::Counts& c = pool.counts(w);
        std::uint64_t in_phases = 0;
        for (const auto& n : c.phase_units) in_phases += n.load(std::memory_order_relaxed);
        units += c.units.load(std::memory_order_relaxed);
        trailed += c.units.load(std::memory_order_relaxed) - in_phases;
      }
      CHECK(units > 0);
    }
    for (int w = 1; w < P; ++w) {
      INFO(probe.describe(w));
      const bdsmtest::rt::ThreadCounts c = probe.counts(w);
      CHECK(c.regions > 0);
      if (bdsmtest::rt::Probe::counts_allocations()) CHECK((c.allocations == 0 && c.frees == 0));
    }
  }
  CHECK(trailed > 0);
}

// Claim: the same with waits that park their threads (HookedParkWait), which is how the plug-in's pool will
// wait. Method: play() at P = 3, double.
TEST_CASE("a performance through jobs has the serial piano's bits, waits that park", "[piano][job][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedParkWait>;
  typename Pool::Options o;
  o.workers = 2;
  o.controls = bdsmtest::pool::all_controls(950);
  Pool pool(o);
  bdsmtest::Watchdog wd("the piano through jobs, parking", [&pool](std::FILE* f) { pool.dump(f); });
  play<double, typename Pool::Wait>(*piano_of(kTwelve, 3, {4, 4}), pool, 3, 41, [&wd] { wd.tick(); });
}

// Claim: the whole piano too: 88 keys, the pedal down, ten of them struck at velocity 127 at one sample,
// a chord as large as two hands play. Method: lockstep() of 1,000 samples at four threads (or the cores there
// are), the board split in fours. Exact.
TEST_CASE("all 88 keys through jobs have the serial piano's bits", "[piano][job][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int P = std::min(4, bdsmtest::pool::max_spin_p());
  if (P < 2) SKIP("one core: no worker to run beside the caller");
  constexpr int kSamples = 1000;
  typename Pool::Options o;
  o.workers = P - 1;
  o.controls = bdsmtest::pool::all_controls(960);
  Pool pool(o);
  bdsmtest::Watchdog wd("the whole piano through jobs", [&pool](std::FILE* f) { pool.dump(f); });
  const auto spec = piano_of({}, P, {4, 4});
  Twin<double> a(*serial_of(*spec), kSamples);
  Twin<double> b(*spec, kSamples);
  REQUIRE(b->template bind_executor<typename Pool::Wait>(pool) == bdsm::Status::ok);
  std::vector<At> script = {cc(0, kSustain, 127)};
  for (const int note : {28, 35, 40, 47, 52, 59, 64, 71, 76, 83}) script.push_back(on(100, note, 127));
  const Covered cov = lockstep(a, b, pool, P, script, 0, kSamples, 97, 61, [&wd] { wd.tick(); });
  CHECK(cov.throws == 1);
  CHECK(cov.catches > 0);
  CHECK(a->solver_failures() == 0);
}

// Claim: the piano falls asleep through jobs at the sample at which it does without them, sleeps as it does
// (a call to a sleeping piano is no job), and the next note finds it in jobs again. Method: lockstep() over
// one soft note let go at once, with everything below -10 dB of full scale taken for silence instead of -110,
// so that it sleeps within a second. In blocks and without. Exact.
TEST_CASE("a piano falls asleep and wakes through jobs as it does without them", "[piano][job]") {
  constexpr int kQuiet = 48000, kAfter = 600;
  const bool blocks = GENERATE(false, true);
  CAPTURE(blocks);
  const auto spec = blocks ? blocks_of({60, 84}, 4) : piano_of({60, 84}, 4);
  spec->sleep_bound_dbfs = -10.0;
  bdsmtest::job::LoneExecutor lone(4);
  Twin<double> a(*serial_of(*spec), kQuiet + kAfter), b(*spec, kQuiet + kAfter);
  REQUIRE(b->bind_executor<bdsm::rt::SpinWait>(lone) == bdsm::Status::ok);
  const std::vector<At> script = {on(0, 60, 20), off(200, 60), on(kQuiet + 100, 84, 90)};
  const auto none = [] {};
  (void)lockstep(a, b, lone, 4, script, 0, kQuiet, 480, 21, none);
  CHECK(b->asleep());
  CHECK(b->books().slept > 0.0);
  (void)lockstep(a, b, lone, 4, script, kQuiet, kAfter, 97, 22, none);
  CHECK_FALSE(b->asleep());
  CHECK(b->energy() > 0.0);
}

// ===========================================================================================================
// In blocks
// ===========================================================================================================

// Claim: a piano whose strings go in blocks gives through jobs the bits that it gives without them, one
// thread doing all the work: the strings' visits at each block's start, the struck keys in every sample, the
// outputs behind them; wherever a call cuts a block, and wherever the piano goes into its blocks and out of
// them. Method: play(), both performances, float and double, SerialSync and an executor whose other threads
// never come. Exact.
TEMPLATE_TEST_CASE("a performance in blocks has the serial piano's bits through jobs, one thread",
                   "[piano][job][blocks]", float, double) {
  using bdsm::rt::SerialSync;
  using bdsm::rt::SpinWait;
  const auto none = [] {};
  bdsm::rt::SerialExecutor serial;
  bdsmtest::job::LoneExecutor lone(8);
  play<TestType, SerialSync>(*blocks_of(kTwelve, 1), serial, 1, 71, none, Music::with_rests);
  play<TestType, SerialSync>(*blocks_of(kTwelve, 1), serial, 1, 73, none);
  play<TestType, SpinWait>(*blocks_of(kTwelve, 8), lone, 8, 72, none, Music::with_rests);
  play<TestType, SpinWait>(*blocks_of(kTwelve, 8), lone, 8, 74, none);
}

// Claim: the same with threads, at every number of them from 2 to 4 (or to BDSM_P3_MAX_P, 8 at most; never
// more than the machine has cores), with every disturbance the test pool can make. At odd counts the caller
// flushes subnormals to zero. The workers took units of every sort: strings' visits, shares of the struck
// keys, the outputs; none allocated or freed inside a block. Method: as "... several threads" above, double,
// the quieter performance at odd counts and the dense one at even ones.
TEST_CASE("a performance in blocks has the serial piano's bits through jobs, several threads",
          "[piano][job][blocks][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int max_p = std::min(8, bdsmtest::pool::max_spin_p());
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  std::uint64_t visits = 0, shares = 0, trailed = 0;  // what the workers took of each sort
  for (int P = 2; P <= max_p; ++P) {
    INFO("P " << P);
    bdsmtest::rt::Probe probe({.seccomp = false});  // the workers' allocations; joined before it ends
    {
      typename Pool::Options o;
      o.workers = P - 1;
      o.controls = bdsmtest::pool::all_controls(970U + static_cast<std::uint64_t>(P));
      o.probe = &probe;
      Pool pool(o);
      bdsmtest::Watchdog wd("the piano in blocks through jobs", [&pool](std::FILE* f) { pool.dump(f); });
      std::optional<bdsm::DenormalGuard> flush;
      if (P % 2 == 1) flush.emplace();
      play<double, typename Pool::Wait>(
          *blocks_of(kTwelve, P), pool, P, 80U + static_cast<std::uint64_t>(P), [&wd] { wd.tick(); },
          P % 2 == 0 ? Music::dense : Music::with_rests);
      CHECK(pool.quiesced());  // the bound piano is gone
      for (int w = 1; w < P; ++w) {
        const bdsmtest::pool::Counts& c = pool.counts(w);
        std::uint64_t in_phases = 0;
        for (std::size_t k = 0; k < c.phase_units.size(); ++k) {
          const std::uint64_t n = c.phase_units[k].load(std::memory_order_relaxed);
          in_phases += n;
          (k == 0 ? visits : shares) += n;  // the kinds of cluster_blocks_job.hpp
        }
        trailed += c.units.load(std::memory_order_relaxed) - in_phases;
      }
    }
    for (int w = 1; w < P; ++w) {
      INFO(probe.describe(w));
      const bdsmtest::rt::ThreadCounts c = probe.counts(w);
      CHECK(c.regions > 0);
      if (bdsmtest::rt::Probe::counts_allocations()) CHECK((c.allocations == 0 && c.frees == 0));
    }
  }
  CHECK(visits > 0);
  CHECK(shares > 0);
  CHECK(trailed > 0);
}

// Claim: the same with waits that park their threads, which is how the plug-in's pool waits.
TEST_CASE("a performance in blocks has the serial piano's bits through jobs, waits that park",
          "[piano][job][blocks][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedParkWait>;
  typename Pool::Options o;
  o.workers = 2;
  o.controls = bdsmtest::pool::all_controls(951);
  Pool pool(o);
  bdsmtest::Watchdog wd("the piano in blocks, parking", [&pool](std::FILE* f) { pool.dump(f); });
  play<double, typename Pool::Wait>(*blocks_of(kTwelve, 3), pool, 3, 42, [&wd] { wd.tick(); });
}

// Claim: and the whole piano, ten notes ringing under the pedal and every damper down. Method: lockstep() of
// 4,000 samples at four threads (or the cores there are), a strike at the start, the pedal up in the middle.
TEST_CASE("all 88 keys in blocks have the serial piano's bits through jobs", "[piano][job][blocks][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int P = std::min(4, bdsmtest::pool::max_spin_p());
  if (P < 2) SKIP("one core: no worker to run beside the caller");
  constexpr int kSamples = 4000;
  typename Pool::Options o;
  o.workers = P - 1;
  o.controls = bdsmtest::pool::all_controls(990);
  Pool pool(o);
  bdsmtest::Watchdog wd("the whole piano in blocks through jobs", [&pool](std::FILE* f) { pool.dump(f); });
  const auto spec = blocks_of({}, P);
  Twin<double> a(*serial_of(*spec), kSamples);
  Twin<double> b(*spec, kSamples);
  REQUIRE(b->template bind_executor<typename Pool::Wait>(pool) == bdsm::Status::ok);
  std::vector<At> script = {cc(0, kSustain, 127), cc(2600, kSustain, 0)};
  for (const int note : {28, 35, 40, 47, 52, 59, 64, 71, 76, 83}) script.push_back(on(100, note, 100));
  const Covered cov = lockstep(a, b, pool, P, script, 0, kSamples, kLongInBlocks, 62, [&wd] { wd.tick(); });
  CHECK(cov.throws == 1);
  CHECK((cov.blocks > 3 && cov.left > 1));
}

// ===========================================================================================================
// In chosen orders
// ===========================================================================================================

// Claim: a job in blocks leaves the serial piano's bits in every order in which its threads can share it:
// whatever moment a worker comes at, whoever finishes a phase last, whoever stays away. Method: every_order()
// of a few samples about a block's edge, two threads with two turns taken, which is what a missing wait needs
// to show (turns.hpp), three with one. Two struck keys whose strings close and open their blocks; a hammer
// that is caught, so that its strings go back to the others at the edge; a job of a single sample. (One turn
// under a sanitizer, where a run takes longer.) Exact.
TEST_CASE("a few samples in blocks have the serial piano's bits in every order",
          "[piano][job][blocks][turns]") {
  constexpr int kTwo = bdsm::t21::kSanitized ? 1 : 2;
  const auto two = blocks_of({48, 60, 84}, 2), three = blocks_of({48, 60, 84}, 3);
  every_order<OnStandin<double>>("two blows across an edge", *two, two_blows(), 15, 3, 2, kTwo);
  every_order<OnStandin<double>>("two blows across an edge", *three, two_blows(), 15, 3, 3, 1);
  every_order<OnStandin<double>>("a block's first sample", *two, two_blows(), 16, 1, 2, kTwo);
  const auto [script, at] = caught_before_an_edge<OnStandin<double>>(*two);
  REQUIRE_FALSE(script.empty());
  every_order<OnStandin<double>>("a hammer caught before an edge", *two, script, at - 1, 5, 2, kTwo);
}

// Claim: the same over whole performances, in orders that a seed draws, in which workers come late, or not at
// all, or hold a claimed unit until everybody else has finished. Method: play() on the turns pool at 2, 3, 5
// and 8 threads, whatever the machine's cores.
TEST_CASE("a performance in blocks has the serial piano's bits in drawn orders",
          "[piano][job][blocks][turns]") {
  const auto none = [] {};
  for (const int P : {2, 3, 5, 8}) {
    INFO("P " << P);
    const auto seed = 700U + static_cast<std::uint64_t>(P);
    TurnPool pool(P, std::make_unique<SeededOrder>(seed));
    play<double, TurnWait>(*blocks_of(kTwelve, P), pool, P, seed, none,
                           P % 2 == 0 ? Music::dense : Music::with_rests);
    std::uint64_t by_workers = 0;
    for (int p = 1; p < P; ++p) by_workers += pool.units(p);
    CHECK(by_workers > 1000);
    CHECK(pool.straggler_units() == 0);
  }
}

// ===========================================================================================================
// The binding
// ===========================================================================================================

namespace {

/// All that a call can ask for and still be a job: every recording and the books; in blocks the outputs and
/// their parts.
Asked everything(bool blocks) {
  Asked all;
  all.recordings = (1U << kRecordings) - 1U;
  all.note = 60;
  if (blocks) all = asked_in_blocks(3);
  return all;
}
/// One call of it.
void call_for_a_job(Twin<double>& p, const std::vector<At>& script, std::size_t at, int n, const Asked& asked,
                    bool blocks) {
  if (blocks)
    p.call<false>(script, at, n, asked);
  else
    p.call<true>(script, at, n, asked);
}

}  // namespace

// Claim: the binding refuses as piano.hpp says, changing nothing, and process() runs through jobs exactly
// while an executor is bound. Refused: a piano not built (not_ready), one whose spec asks for no job path, an
// executor with more threads than the spec's bound, SerialSync on several (invalid_argument); a cap unbound
// (not_ready) or outside 1 to the executor's threads (invalid_argument). A call outside the executor's block
// has its job refused and runs serially with the same bits, and last_job_status() says so. Unbinding and
// building again leave it serial, and it binds again. Method: a serial twin beside it, jobs counted by the
// serial executor's generation; in blocks and without.
TEST_CASE("binding a piano: refusals, the cap, a call outside a block, unbinding, init()", "[piano][job]") {
  using bdsm::rt::SerialSync;
  using bdsm::rt::SpinWait;
  bdsm::rt::SerialExecutor serial;
  bdsmtest::job::LoneExecutor lone(4);
  bdsmtest::job::LoneExecutor big(5);
  {
    auto idle = std::make_unique<bdsm::Piano<double>>();
    CHECK(idle->bind_executor<SerialSync>(serial) == bdsm::Status::not_ready);
    CHECK_FALSE(idle->executor_bound());
    CHECK(idle->set_job_participants(1) == bdsm::Status::not_ready);
  }
  {
    Twin<double> none(*piano_of({60, 84}, 0), 1);
    CHECK(none->bind_executor<SerialSync>(serial) == bdsm::Status::invalid_argument);
    CHECK_FALSE(none->executor_bound());
  }
  constexpr int kSamples = 400;
  const bool blocks = GENERATE(false, true);
  CAPTURE(blocks);
  const auto spec = blocks ? blocks_of({60, 84}, 4) : piano_of({60, 84}, 4);
  Twin<double> a(*serial_of(*spec), kSamples);
  Twin<double> b(*spec, kSamples);
  CHECK(b->bind_executor<SpinWait>(big) == bdsm::Status::invalid_argument);
  CHECK(b->bind_executor<SerialSync>(lone) == bdsm::Status::invalid_argument);
  CHECK_FALSE(b->executor_bound());
  REQUIRE(b->bind_executor<SpinWait>(lone) == bdsm::Status::ok);
  CHECK(b->executor_bound());
  CHECK(b->job_participants() == 4);
  CHECK(b->set_job_participants(0) == bdsm::Status::invalid_argument);
  CHECK(b->set_job_participants(5) == bdsm::Status::invalid_argument);
  CHECK(b->set_job_participants(3) == bdsm::Status::ok);
  CHECK(b->job_participants() == 3);
  REQUIRE(lone.begin_block(1, 4) == bdsm::Status::ok);
  b->process(nullptr, 0, nullptr, nullptr, 32);
  lone.end_block();
  CHECK(lone.last_participants() == 3);  // the cap is the job's
  b->reset();
  REQUIRE(b->bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  CHECK(b->job_participants() == 1);

  const std::vector<At> script = {on(0, 60, 100), on(5, 84, 100)};
  const Asked all = everything(blocks);
  std::size_t at = 0;
  // Both pianos n samples on, b's in a block or not; the jobs that ran.
  const auto step = [&](int n, bool in_block) {
    const std::uint64_t before = serial.generation();
    call_for_a_job(a, script, at, n, all, blocks);
    if (in_block) REQUIRE(serial.begin_block(at + 1, 1) == bdsm::Status::ok);
    call_for_a_job(b, script, at, n, all, blocks);
    if (in_block) serial.end_block();
    at += static_cast<std::size_t>(n);
    REQUIRE(first_difference(a, b).empty());
    REQUIRE(own_state(*a.piano) == own_state(*b.piano));
    return serial.generation() - before;
  };
  CHECK(step(75, true) == 4);  // cut at the event at 5 and at the ticks at 32 and 64
  CHECK(b->last_job_status() == bdsm::Status::ok);
  CHECK(step(40, false) == 0);
  CHECK(b->last_job_status() == bdsm::Status::not_ready);
  CHECK(step(20, true) == 2);  // from 115: to the tick at 128, and on
  CHECK(b->last_job_status() == bdsm::Status::ok);
  b->unbind_executor();
  CHECK_FALSE(b->executor_bound());
  CHECK(step(30, true) == 0);
  REQUIRE(b->bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  CHECK(step(30, true) > 0);
  a.build(*serial_of(*spec));
  b.build(*spec);  // while bound: init() lets go of the executor first
  CHECK_FALSE(b->executor_bound());
  CHECK(step(50, true) == 0);
  REQUIRE(b->bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  CHECK(step(50, true) > 0);
}

// Claim: a piano whose init() ran out of memory holds no executor and reads nothing of its last arena; built
// again it plays as at first. Method: a bound, sounding piano built into arenas of 1/4, 1/2, 3/4 and all but
// one byte of what it needs, its old arena gone; then built well and played, against its first bits. Under
// AddressSanitizer a read of the freed arena fails the run.
TEST_CASE("a piano whose init() failed holds no executor", "[piano][job]") {
  bdsmtest::job::LoneExecutor lone(4);
  constexpr int kSamples = 200;
  const bool blocks = GENERATE(false, true);
  CAPTURE(blocks);
  const auto spec = blocks ? blocks_of({60, 84}, 4) : piano_of({60, 84}, 4, {4, 4});
  const std::vector<At> script = {on(0, 60, 100), on(5, 84, 100)};
  std::unique_ptr<bdsm::HeapArena> arena;
  auto piano = std::make_unique<bdsm::Piano<double>>();
  const auto sound = [&] {
    auto room = std::make_unique<bdsm::HeapArena>(bdsm::Piano<double>::required_bytes(*spec));
    REQUIRE(piano->init(*room, *spec) == bdsm::Status::ok);
    arena = std::move(room);
    REQUIRE(piano->bind_executor<bdsm::rt::SpinWait>(lone) == bdsm::Status::ok);
    bdsm::TimedMidi m[2];
    for (int i = 0; i < 2; ++i) {
      m[i].offset = static_cast<std::int32_t>(script[static_cast<std::size_t>(i)].time);
      m[i].size = 3;
      std::copy(std::begin(script[static_cast<std::size_t>(i)].bytes),
                std::end(script[static_cast<std::size_t>(i)].bytes), std::begin(m[i].bytes));
    }
    std::vector<float> out(kSamples);
    REQUIRE(lone.begin_block(1, 4) == bdsm::Status::ok);
    piano->process(m, 2, out.data(), nullptr, kSamples);
    lone.end_block();
    REQUIRE(piano->last_job_status() == bdsm::Status::ok);
    return out;
  };
  const std::vector<float> first = sound();
  CHECK(std::any_of(first.begin(), first.end(), [](float x) { return x != 0.0F; }));
  const std::size_t used = arena->used();
  for (const std::size_t room : {used / 4, used / 2, used - used / 4, used - 1}) {
    INFO("an arena of " << room << " bytes for a piano of " << used);
    bdsm::HeapArena small(room);
    CHECK(piano->init(small, *spec) != bdsm::Status::ok);
    arena.reset();
    CHECK_FALSE(piano->ready());
    CHECK_FALSE(piano->executor_bound());
    CHECK(piano->bind_executor<bdsm::rt::SpinWait>(lone) == bdsm::Status::not_ready);
    std::vector<float> out(kSamples, 1.0F);
    piano->process(nullptr, 0, out.data(), nullptr, kSamples);
    CHECK(std::all_of(out.begin(), out.end(), [](float x) { return x == 0.0F; }));
    const std::vector<float> again = sound();
    CHECK(std::memcmp(again.data(), first.data(), first.size() * sizeof(float)) == 0);
  }
}

// Claim: the same where init() refuses the spec: nothing is built, and still the piano is not ready and holds
// no executor, which may then go, and so may the last arena. Method: a bound, sounding piano; a spec refused
// by itself (its gain), by the case's (a sample rate of its own) or by the strings' table (one row short),
// through both forms of init(); the executor's quiesce() calls counted, the last arena freed.
TEST_CASE("a piano whose init() refused its spec holds no executor", "[piano][job]") {
  using Double = bdsm::Piano<double>;
  const bool blocks = GENERATE(false, true);
  CAPTURE(blocks);
  const auto spec = blocks ? blocks_of({60, 84}, 4) : piano_of({60, 84}, 4);
  enum class Bad { gain, table };
  for (const Bad bad : {Bad::gain, Bad::table}) {
    INFO("refused: " << (bad == Bad::gain ? "the output's gain" : "a table with a row too few"));
    bdsmtest::job::LoneExecutor lone(4);
    auto arena = std::make_unique<bdsm::HeapArena>(Double::required_bytes(*spec));
    auto piano = std::make_unique<Double>();
    REQUIRE(piano->init(*arena, *spec) == bdsm::Status::ok);
    REQUIRE(piano->bind_executor<bdsm::rt::SpinWait>(lone) == bdsm::Status::ok);
    CHECK(piano->set_job_participants(2) == bdsm::Status::ok);
    REQUIRE(lone.begin_block(1, 4) == bdsm::Status::ok);
    piano->process(nullptr, 0, nullptr, nullptr, 64);
    lone.end_block();
    const int before = lone.quiesces();
    auto wrong = std::make_unique<bdsm::PianoSpec>(*spec);
    bdsm::HeapArena room(Double::required_bytes(*spec));
    if (bad == Bad::gain) {
      wrong->output_gain = -1.0;
      CHECK(piano->init(room, *wrong) == bdsm::Status::invalid_argument);
    } else {
      bdsm::HeapArena table_arena(bdsm::PianoStringTable::required_bytes(*spec));
      bdsm::PianoStringTable table;
      REQUIRE(bdsm::make_piano_strings(*piano_of({60}, 4), table_arena, table) == bdsm::Status::ok);
      CHECK(piano->init(room, *spec, table) == bdsm::Status::invalid_argument);
    }
    arena.reset();
    CHECK_FALSE(piano->ready());
    CHECK_FALSE(piano->executor_bound());
    CHECK(piano->job_participants() == 1);
    CHECK(piano->set_job_participants(1) == bdsm::Status::not_ready);
    CHECK(lone.quiesces() > before);
    const int let_go = lone.quiesces();
    piano.reset();
    CHECK(lone.quiesces() == let_go);  // the executor might have been gone
  }
}

// Claim: with threads, a refused init() waits until no worker is inside the last job, so that the arena it
// ran in may go. Method: fifty times, a piano of two keys plays a block on the test pool, whose workers are
// made late on purpose, is refused a spec, and its arena is freed at once. Under ThreadSanitizer or
// AddressSanitizer a late worker's look at it fails the run.
TEST_CASE("a refused init() waits for the pool's workers", "[piano][job][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int P = std::min(4, bdsmtest::pool::max_spin_p());
  if (P < 2) SKIP("one core: no worker to run beside the caller");
  typename Pool::Options o;
  o.workers = P - 1;
  o.controls = bdsmtest::pool::all_controls(970);
  Pool pool(o);
  bdsmtest::Watchdog wd("a refused init()", [&pool](std::FILE* f) { pool.dump(f); });
  const bool blocks = GENERATE(false, true);
  CAPTURE(blocks);
  const auto spec = blocks ? blocks_of({60, 84}, P) : piano_of({60, 84}, P, {4, 4});
  auto wrong = std::make_unique<bdsm::PianoSpec>(*spec);
  wrong->output_gain = -1.0;
  auto piano = std::make_unique<bdsm::Piano<double>>();
  for (std::uint64_t i = 0; i < 50; ++i) {
    wd.tick();
    auto arena = std::make_unique<bdsm::HeapArena>(bdsm::Piano<double>::required_bytes(*spec));
    REQUIRE(piano->init(*arena, *spec) == bdsm::Status::ok);
    REQUIRE(piano->template bind_executor<typename Pool::Wait>(pool) == bdsm::Status::ok);
    REQUIRE(pool.begin_block(i + 1, P) == bdsm::Status::ok);
    piano->process(nullptr, 0, nullptr, nullptr, 40);
    pool.end_block();
    REQUIRE(piano->last_job_status() == bdsm::Status::ok);
    bdsm::HeapArena none(64);
    REQUIRE(piano->init(none, *wrong) == bdsm::Status::invalid_argument);
    REQUIRE(pool.quiesced());
    arena.reset();
  }
}

namespace {

/// The lone executor, but it takes only every other job.
class FickleExecutor final : public bdsm::rt::Executor {
 public:
  int ran = 0, refused = 0;  ///< jobs
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override {
    return lone_.max_participants();
  }
  [[nodiscard]] bdsm::Status begin_block(std::uint64_t id, int p) noexcept BDSM_NONBLOCKING override {
    return lone_.begin_block(id, p);
  }
  void end_block() noexcept BDSM_NONBLOCKING override { lone_.end_block(); }
  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job, int p) noexcept BDSM_NONBLOCKING override {
    if ((ran + refused) % 2 == 1) {
      ++refused;
      return bdsm::Status::not_ready;
    }
    ++ran;
    return lone_.run(job, p);
  }
  void quiesce() noexcept override { lone_.quiesce(); }

 private:
  bdsmtest::job::LoneExecutor lone_{4};
};

}  // namespace

// Claim: a call in which any job was refused says so, though its last job ran, and has the serial bits all
// the same: the refused job's samples ran serially. Method: an executor that refuses every other job; calls
// of one to three jobs beside a serial twin.
TEST_CASE("a job refused inside a process() call is not hidden by the next", "[piano][job]") {
  constexpr int kSamples = 640;
  const bool blocks = GENERATE(false, true);
  CAPTURE(blocks);
  const auto spec = blocks ? blocks_of({60, 84}, 4) : piano_of({60, 84}, 4);
  FickleExecutor ex;
  Twin<double> a(*serial_of(*spec), kSamples);
  Twin<double> b(*spec, kSamples);
  REQUIRE(b->bind_executor<bdsm::rt::SpinWait>(ex) == bdsm::Status::ok);
  const std::vector<At> script = {on(0, 60, 100), on(5, 84, 100), on(200, 60, 90), off(350, 84)};
  const Asked all = everything(blocks);
  int hidden = 0;  // calls with a refusal before a job that ran
  for (std::size_t at = 0; at < kSamples; at += 40) {
    const int refused = ex.refused, jobs = ex.ran + ex.refused;
    REQUIRE(ex.begin_block(at + 1, 4) == bdsm::Status::ok);
    call_for_a_job(a, script, at, 40, all, blocks);
    call_for_a_job(b, script, at, 40, all, blocks);
    ex.end_block();
    INFO("the call at " << at << ": " << ex.ran + ex.refused - jobs << " jobs, " << ex.refused - refused
                        << " refused");
    REQUIRE(first_difference(a, b).empty());
    REQUIRE(own_state(*a.piano) == own_state(*b.piano));
    CHECK(b->last_job_status() == (ex.refused > refused ? bdsm::Status::not_ready : bdsm::Status::ok));
    hidden += ex.refused > refused && (ex.ran + ex.refused) % 2 == 1 ? 1 : 0;
  }
  CHECK(hidden > 0);
}

// Claim: a spec's job path is refused by name where it cannot be, and costs no memory where it is not asked
// for; required_bytes() counts what it carves, to the byte: what a piano has to spare is the same with a job
// path and without; in blocks nearly so. Method: the bounds of max_participants and board_ranges, each just
// inside and just outside; the bytes of a piano with and without; what init() used against what
// required_bytes() said.
TEST_CASE("the job path in a piano's spec: its bounds and its memory", "[piano][job]") {
  const auto name_of = [](const bdsm::PianoSpec& s) {
    const char* f = bdsm::invalid_field(s);
    return std::string(f == nullptr ? "" : f);
  };
  const auto spec = piano_of({60, 84}, 0);
  CHECK(name_of(*spec).empty());
  for (const int p : {-1, bdsm::rt::JobPlan::kMaxParticipants + 1}) {
    spec->max_participants = p;
    CHECK(name_of(*spec) == "max_participants");
  }
  spec->max_participants = bdsm::rt::JobPlan::kMaxParticipants;
  CHECK(name_of(*spec).empty());
  for (const bdsm::BoardRanges& r : {bdsm::BoardRanges{0, 1}, bdsm::BoardRanges{1, 0},
                                     bdsm::BoardRanges{bdsm::BoardRanges::kMax + 1, 1}}) {
    spec->board_ranges = r;
    CHECK(name_of(*spec) == "board_ranges");
  }
  spec->board_ranges = {};
  spec->blocks = GENERATE(false, true);
  CAPTURE(spec->blocks);
  std::size_t last = 0, spare = 0;
  for (const int p : {0, 1, 8}) {
    spec->max_participants = p;
    const std::size_t bytes = bdsm::Piano<double>::required_bytes(*spec);
    INFO(p << " participants: " << bytes << " bytes");
    CHECK(bytes > last);
    last = bytes;
    bdsm::HeapArena arena(bytes);
    auto piano = std::make_unique<bdsm::Piano<double>>();
    REQUIRE(piano->init(arena, *spec) == bdsm::Status::ok);
    REQUIRE(arena.used() <= bytes);
    if (p == 0) spare = bytes - arena.used();
    REQUIRE(bytes - arena.used() >= spare);
    // In blocks a piece is counted for every string, and there are fewer (cluster_blocks.hpp).
    CHECK(bytes - arena.used() - spare <= (spec->blocks ? 4096U : 0U));
  }
}
