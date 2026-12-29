// -- Tests / Engine jobs: an instrument behind the facade, its keys shared among a pool's threads -----------
// OBJECT:    the stub piano (stub_piano.hpp) on the pools made for the front ends, the real-time one
//            (RealtimePool<TimedSpin>) and the offline one (OfflinePool): the serial render's bits at every
//            count of participants, block size and split; one wake per block at most at a fixed count, and
//            none where there is nothing to share; the job's life across pools that come and go; and the
//            per-thread probe over the facade's blocks, from the first one on.
// INVARIANT: every wait for a thread is bounded, and so is every loop that runs on until a worker has taken
//            part: by a time, the probe's by 200 blocks; each case that runs a pool does so under the
//            watchdog, but the probe's, which only its TIMEOUT ends if it hangs (its counts on macOS are the
//            whole process's, a watchdog's thread included).
// ENFORCED:  test (these cases), in the tsan label, RUN_SERIAL, each with a TIMEOUT (tests/cpp/
//            CMakeLists.txt), under ThreadSanitizer and RealtimeSanitizer too in CI's jobs of those names:
//            process() is the nonblocking function that RealtimeSanitizer polices, on the audio thread, and
//            the units on the workers.
// SEE:       test_engine.cpp (the facade and the job on one thread); engine_fixture.hpp (the scores);
//            realtime_pool_fixture.hpp and block_pool_fixture.hpp (the pools under test);
//            test_realtime_pool.cpp (the pool's own checks); the P6 plan's P6.4 (artifacts/m3/p6/P6-plan.md,
//            gitignored).
//
// What can go wrong between an instrument and a pool, and what sees it here:
// - a unit reads or writes what another one does, or the mix does not keep the key order: the sum's bits
//   differ from the serial render's ("[W13]": the mutant W13 mixes the units in the order they finished). The
//   output would not show it, a float beside the sum's double, so these cases compare what the rounding drops
//   (engine_fixture.hpp's null test); and ThreadSanitizer reports a race;
// - the facade leaves the executor's block open, so that every later one is refused and runs on one thread;
//   or opens none, so that every job is refused and the stub renders serially. The bits are right both times:
//   the wakes show it, and the refused blocks the first ("[W14]": the mutant W14 removes process()'s
//   end_block);
// - the audio thread or a worker allocates or calls the system inside a block: the probe.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/stub_piano.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#include "block_pool_fixture.hpp"
#include "engine_fixture.hpp"
#include "realtime_pool_fixture.hpp"
#include "rt_probe.hpp"
#include "two_groups.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::Status;
using bdsm::engine::Engine;
using bdsm::engine::StubPiano;
using bdsm::pools::OfflinePool;
using bdsmtest::block_pool::all_parked;
using bdsmtest::block_pool::guard;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::kTsan;
using bdsmtest::block_pool::TimeBound;
using bdsmtest::block_pool::wait_until;
using bdsmtest::engine::busy_score;
using bdsmtest::engine::first_difference;
using bdsmtest::engine::kFs;
using bdsmtest::engine::play;
using bdsmtest::engine::sidechain;
using bdsmtest::engine::Stereo;
using bdsmtest::engine::Timed;
using bdsmtest::rt_pool::idle_before;
using bdsmtest::rt_pool::kBoundS;
using bdsmtest::rt_pool::rt_participants;
using bdsmtest::rt_pool::rt_timing;
using bdsmtest::rt_pool::RtPool;

/// The largest block of a stream.
constexpr int kLargestBlock = 4096;

/// Starts `workers` workers on either pool: of the real-time class where the system grants it, for the
/// real-time pool; interactive for the offline one.
bool start(RtPool& pool, int workers) {
  bool realtime = false;
  return bdsmtest::rt_pool::start_workers(pool, workers, realtime);
}
bool start(OfflinePool& pool, int workers) {
  return pool.start(bdsm::pools::WorkerSetup{}, workers) == Status::ok && pool.ready_workers() == workers;
}

/// A stub piano with its job on `pool`: a prepare for it, and the job bound.
template <class Pool>
void prepare_on(StubPiano& piano, Pool& pool) {
  REQUIRE(piano.prepare(kFs, kLargestBlock, &pool) == Status::ok);
  REQUIRE(piano.bind_executor<typename Pool::Wait>(pool) == Status::ok);
}

/// The serial render of a score, in blocks of 512.
Stereo serial(const std::vector<Timed>& score, const Stereo& side) {
  auto piano = std::make_unique<StubPiano>();
  REQUIRE(piano->prepare(kFs, 512) == Status::ok);
  const auto nothing = [](int /*n*/) {};
  return play(*piano, score, side, [] { return 512; }, nothing, nothing);
}

/// The same samples, bit for bit, on both channels.
void check_same(const Stereo& a, const Stereo& b) {
  CHECK(first_difference(a.l, b.l) == b.l.size());
  CHECK(first_difference(a.r, b.r) == b.r.size());
}

/// What the blocks of a run met.
struct Met {
  std::uint64_t blocks = 0;        ///< blocks of samples
  std::uint64_t shared = 0;        ///< of them, opened for more than one participant
  std::uint64_t worker_units = 0;  ///< units the workers played
};

/// The piano on a pool of `p` participants, one of the counts 1 .. `counts`, against its serial render, down
/// to the low bits of its sums (a null test per stream): in blocks of p, p + counts, p + 2 counts ...
/// samples, up to 4,096 (every eighth of them under ThreadSanitizer), shuffled, so that the counts between
/// them see every size; before each block a new choice of participants, exact three times in four, a ceiling
/// otherwise (under which the light stub takes one). More streams, for up to 10 s (five times that in a slow
/// build), until the workers have played a unit.
template <class Pool>
Met same_bits(Pool& pool, int p, int counts) {
  INFO("P = " << p);
  Met met;
  auto piano = std::make_unique<StubPiano>();
  prepare_on(*piano, pool);
  bdsmtest::Watchdog wd = guard("the stub's job against its serial render", pool);
  const TimeBound on(5.0 * kBoundS * kSlow);
  std::uint64_t seed = 6400U + static_cast<std::uint64_t>(p);
  do {
    std::mt19937 rng(static_cast<std::uint32_t>(seed));
    std::vector<int> sizes;
    for (int n = p; n <= kLargestBlock; n += kTsan ? 8 * counts : counts) sizes.push_back(n);
    std::shuffle(sizes.begin(), sizes.end(), rng);
    const std::uint64_t total = std::accumulate(sizes.begin(), sizes.end(), std::uint64_t{0});
    const bdsmtest::engine::NullTest take = bdsmtest::engine::null_test(seed, total);
    std::size_t next = 0;
    const Stereo got = play(
        *piano, take.score, take.side, [&] { return sizes[next++]; },
        [&](int /*n*/) {
          const int count = 1 + static_cast<int>(rng() % static_cast<unsigned>(p));
          piano->set_participants(count, rng() % 4 == 0 ? Engine::Count::at_most : Engine::Count::exactly);
        },
        [&](int /*n*/) {
          const bdsm::pools::BlockStats& b = pool.last_block();
          ++met.blocks;
          if (b.participants > 1) ++met.shared;
          for (std::size_t w = 1; w < static_cast<std::size_t>(p); ++w) met.worker_units += b.units[w];
          wd.tick();
        });
    check_same(got, take.low);
    REQUIRE(piano->refused_blocks() == 0);
    ++seed;
    REQUIRE(piano->prepare(kFs, kLargestBlock, &pool) == Status::ok);  // the next stream starts afresh
    REQUIRE(piano->bind_executor<typename Pool::Wait>(pool) == Status::ok);
  } while (p > 1 && met.worker_units == 0 && on.left());
  CHECK(met.blocks > 0);
  if (p > 1) {
    CHECK(met.shared > 0);
    CHECK(met.worker_units > 0);
  }
  return met;
}

}  // namespace

// Claim: the stub's job has the serial render's bits on the real-time pool, the sum's own and not only the
// output's, at every count of participants up to rt_participants(8) (realtime_pool_fixture.hpp), for
// every block size up to 4,096 between them (an eighth of the sizes under ThreadSanitizer) and any split,
// with a new choice of participants before every block; and the workers played some of it. Method: same_bits
// per count.
TEST_CASE("engine jobs: the serial render's bits on the real-time pool",
          "[engine_jobs][identity][W13][tsan]") {
  const int counts = rt_participants(8);
  for (int p = 1; p <= counts; ++p) {
    RtPool pool(p, rt_timing());
    REQUIRE(start(pool, p - 1));
    const Met m = same_bits(pool, p, counts);
    WARN("the real-time pool, P = " << p << ": " << m.blocks << " blocks, " << m.shared
                                    << " of them shared; the workers played " << m.worker_units << " units");
  }
}

// Claim: and on the offline pool, whose participants park when they wait, at every count up to max_p()
// (BDSM_P3_MAX_P, or 4), more than the cores included. Method: as above.
TEST_CASE("engine jobs: the serial render's bits on the offline pool", "[engine_jobs][identity][W13][tsan]") {
  const int counts = bdsmtest::block_pool::max_p();
  for (int p = 1; p <= counts; ++p) {
    OfflinePool pool(p);
    REQUIRE(start(pool, p - 1));
    const Met m = same_bits(pool, p, counts);
    WARN("the offline pool, P = " << p << ": " << m.blocks << " blocks, " << m.shared
                                  << " of them shared; the workers played " << m.worker_units << " units");
  }
}

// Claim: at a fixed count of participants every block opens on the pool, wakes its workers and is closed
// again, although the stub's light blocks alone would ask for one participant: none of 48 is refused, none
// makes two wakes, and 24 or more make one. A block left open (the mutant W14) would refuse every later one:
// they would run on one thread with the right bits and no wake. Method: blocks of 128 samples at P = 2 and
// min(4, cores), each begun once every worker is parked by its own word.
//
// Why not 48 wakes. These blocks last a few microseconds, so a worker that one of them woke may arrive after
// its end. It finds nothing new and waits again, as the same park, by its own word "parked" all the while;
// but on Linux it first looks for news for 4 us, awake. A block that begins just then needs no wake and
// makes none (once in 48 blocks on a CI runner, 2026-12-22). Each such block follows a wake that no other one
// follows, so they are half of all blocks at most.
TEST_CASE("engine jobs: at a fixed count the blocks wake the workers, and none is refused",
          "[engine_jobs][W14][tsan]") {
  const int top = rt_participants(4);
  if (top < 2) SKIP("one core: no worker can run beside the caller");
  std::vector<int> ps{2};
  if (top > 2) ps.push_back(top);
  for (const int p : ps) {
    INFO("P = " << p);
    RtPool pool(p, rt_timing());
    REQUIRE(start(pool, p - 1));
    auto piano = std::make_unique<StubPiano>();
    prepare_on(*piano, pool);
    piano->set_participants(p, Engine::Count::exactly);
    bdsmtest::Watchdog wd = guard("one wake per block", pool);
    std::array<float, 128> l{};
    std::array<float, 128> r{};
    int wakes = 0;
    int most = 0;  // of one block
    int shared = 0;
    for (int b = 0; b < 48; ++b) {
      REQUIRE(wait_until([&] { return all_parked(pool, p - 1); }, kBoundS * kSlow));
      const std::uint64_t before = pool.last_block().id;
      piano->process(l.data(), r.data(), 128);
      const bdsm::pools::BlockStats& s = pool.last_block();
      if (b == 0 || s.id != before) {  // a block of its own
        wakes += s.wakes;
        most = std::max(most, s.wakes);
        if (s.participants == p) ++shared;
      }
      wd.tick();
    }
    INFO(wakes << " wakes, at most " << most << " in one block");
    CHECK((most == 1 && wakes >= 24));
    CHECK(shared == 48);
    CHECK(piano->refused_blocks() == 0);
  }
}

// Claim: the participants may be chosen on another thread while the engine renders, as a plug-in's message
// thread might: every block takes one choice or the next, none is refused, and the bits are the serial
// render's. Method: a thread that changes the choice all through a stream; under ThreadSanitizer a race on it
// would be reported.
TEST_CASE("engine jobs: the choice of participants made on another thread", "[engine_jobs][tsan]") {
  const std::uint64_t total = kTsan ? 48000 : 192000;
  const auto score = busy_score(8, total);
  const Stereo side = sidechain(total);
  const Stereo ref = serial(score, side);
  OfflinePool pool(3);
  REQUIRE(start(pool, 2));
  auto piano = std::make_unique<StubPiano>();
  prepare_on(*piano, pool);
  bdsmtest::Watchdog wd = guard("the choice made on another thread", pool);
  std::atomic<bool> playing{true};
  std::thread chooser([&] {
    for (int i = 0; playing.load(std::memory_order_relaxed); ++i) {
      piano->set_participants(1 + i % 3, i % 2 == 0 ? Engine::Count::exactly : Engine::Count::at_most);
      std::this_thread::sleep_for(std::chrono::microseconds(20));
    }
  });
  std::array<bool, 4> met{};
  const Stereo got = play(
      *piano, score, side, [] { return 256; }, [](int /*n*/) {},
      [&](int /*n*/) {
        met[static_cast<std::size_t>(pool.last_block().participants)] = true;
        wd.tick();
      });
  playing = false;
  chooser.join();
  check_same(got, ref);
  CHECK(piano->refused_blocks() == 0);
  CHECK((met[1] && !met[0]));
}

// Claim: nobody is woken where there is nothing to share: for the stub before its job is bound, whatever
// count is fixed, and for its light blocks under a ceiling (threads on demand), whose blocks open for the
// audio thread alone. Method: the workers' own counts after 50 blocks of each, 88 keys sounding.
TEST_CASE("engine jobs: no worker is woken where there is nothing to share", "[engine_jobs][tsan]") {
  const int p = rt_participants(4);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  RtPool pool(p, rt_timing());
  REQUIRE(start(pool, p - 1));
  auto piano = std::make_unique<StubPiano>();
  REQUIRE(piano->prepare(kFs, 256, &pool) == Status::ok);
  piano->set_participants(p, Engine::Count::exactly);
  bdsmtest::Watchdog wd = guard("nothing to share", pool);
  std::array<float, 256> l{};
  std::array<float, 256> r{};
  const auto blocks = [&] {
    for (int key = StubPiano::kLowestKey; key <= StubPiano::kHighestKey; ++key) {
      const std::array<std::uint8_t, 3> on{0x90, static_cast<std::uint8_t>(key), 100};
      REQUIRE(piano->push_midi(on.data(), 3, 0));
    }
    for (int b = 0; b < 50; ++b) piano->process(l.data(), r.data(), 256);
    REQUIRE(piano->sounding_keys() == StubPiano::kKeys);
    wd.tick();
  };
  blocks();
  CHECK(pool.published() == 0);  // not one job
  REQUIRE(piano->bind_executor<bdsm::pools::TimedSpin>(pool) == Status::ok);
  piano->set_participants(p);
  blocks();
  CHECK(pool.published() > 0);  // jobs, for the audio thread alone
  CHECK(pool.last_block().participants == 1);
  for (int w = 1; w < p; ++w) {
    const bdsm::pools::WorkerCounts c = pool.worker_counts(w);
    CHECK(c.joins + c.declines + c.jobs == 0);
  }
  CHECK(piano->refused_blocks() == 0);
}

// Claim: an instrument's work ahead has blocks of its own on the second executor (engine.hpp, "The second
// group of threads"): opened behind the first group's and closed behind it, with an id and a count of their
// own, for as many as the front end allows and the instrument wants; none before the work is bound, none for
// a block without samples. A block that the second executor refuses is counted, runs there with one
// participant and is not closed, and the first group's goes on. One executor for both groups is refused.
// Method: two executors that write down what they are asked.
TEST_CASE("engine jobs: the second group's blocks", "[engine_jobs][ahead]") {
  using Spin = bdsm::rt::SpinWait;
  bdsmtest::two_groups::Log log;
  bdsmtest::two_groups::LoggedExecutor now("now", 4, log);
  bdsmtest::two_groups::LoggedExecutor ahead("ahead", 3, log);
  bdsmtest::two_groups::TwoGroups piano;
  std::array<float, 64> l{};
  std::array<float, 64> r{};
  const auto block = [&](int n = 64) {
    piano.process(l.data(), r.data(), n);
    return log.text();
  };
  CHECK(piano.prepare(kFs, 64, &now, &now) == Status::invalid_argument);
  REQUIRE(piano.prepare(kFs, 64, &now, &ahead) == Status::ok);
  CHECK(piano.bind_ahead<Spin>(now) == Status::invalid_argument);
  CHECK(block().empty());  // nothing is bound yet
  REQUIRE(piano.bind_executor<Spin>(now) == Status::ok);
  CHECK(block() == "now 0:4, now ends");
  REQUIRE(piano.bind_ahead<Spin>(ahead) == Status::ok);
  CHECK(block() == "now 1:4, ahead 0:3, now ends, ahead ends");
  piano.set_participants(3);
  piano.set_participants_ahead(2);
  CHECK(block() == "now 2:3, ahead 1:2, now ends, ahead ends");
  piano.set_participants_ahead(0);  // counts as 1
  CHECK(block() == "now 3:3, ahead 2:1, now ends, ahead ends");
  piano.set_participants_ahead(99);  // no more than the executor has
  piano.asleep = true;               // the instrument needs nobody
  CHECK(block() == "now 4:1, ahead 3:1, now ends, ahead ends");
  piano.asleep = false;
  CHECK(block(0).empty());
  ahead.refuses = true;
  CHECK(block() == "now 5:3, now ends");
  CHECK((piano.refused_blocks_ahead() == 1 && piano.refused_blocks() == 0));
  ahead.refuses = false;
  now.refuses = true;
  CHECK(block() == "ahead 4:3, ahead ends");
  CHECK((piano.refused_blocks_ahead() == 1 && piano.refused_blocks() == 1));
  now.refuses = false;
  CHECK((piano.opened_blocks() == 6 && piano.opened_blocks_ahead() == 5));
  REQUIRE(piano.prepare(kFs, 64, &now) == Status::ok);  // without the second one
  REQUIRE(piano.bind_executor<Spin>(now) == Status::ok);
  CHECK(block() == "now 6:3, now ends");
}

// Claim: two groups of real threads give an instrument's samples the serial render's bits, whatever the
// blocks and whatever counts either group has in them; and the workers of both did some of it. Method: the
// instrument of two_groups.hpp on two real-time pools, against one without executors in the same blocks:
// 1 to 300 samples, new counts before each; until workers of both have done a unit, for 10 s at most (five
// times that in a slow build).
TEST_CASE("engine jobs: two groups of threads, the serial render's bits",
          "[engine_jobs][identity][ahead][tsan]") {
  const int cores = rt_participants(4);
  if (cores < 3) SKIP("fewer than three cores: no room for a worker in each group");
  RtPool now(2, rt_timing());
  RtPool ahead(cores - 1, rt_timing());
  REQUIRE(start(now, 1));
  REQUIRE(start(ahead, cores - 2));
  auto piano = std::make_unique<bdsmtest::two_groups::TwoGroups>();
  auto alone = std::make_unique<bdsmtest::two_groups::TwoGroups>();
  bdsmtest::Watchdog wd = guard("two groups of threads", ahead);
  std::mt19937 rng(41);
  const TimeBound on(5.0 * kBoundS * kSlow);
  for (int stream = 0;
       stream < 3 || (on.left() && (piano->due().by_workers() == 0 || piano->later().by_workers() == 0));
       ++stream) {
    REQUIRE(piano->prepare(kFs, 300, &now, &ahead) == Status::ok);
    REQUIRE(piano->bind_executor<RtPool::Wait>(now) == Status::ok);
    REQUIRE(piano->bind_ahead<RtPool::Wait>(ahead) == Status::ok);
    REQUIRE(alone->prepare(kFs, 300) == Status::ok);
    for (int b = 0; b < 400; ++b) {
      const int n = 1 + static_cast<int>(rng() % 300);
      Stereo got{std::vector<float>(static_cast<std::size_t>(n)),
                 std::vector<float>(static_cast<std::size_t>(n))};
      Stereo want = got;
      piano->set_participants(1 + static_cast<int>(rng() % 2));
      piano->set_participants_ahead(1 + static_cast<int>(rng() % static_cast<unsigned>(cores - 1)));
      piano->process(got.l.data(), got.r.data(), n);
      alone->process(want.l.data(), want.r.data(), n);
      REQUIRE((got.l == want.l && got.r == want.r));
      wd.tick();
    }
  }
  CHECK(piano->refused_blocks() + piano->refused_blocks_ahead() == 0);
  CHECK(piano->due().by_workers() > 0);
  CHECK(piano->later().by_workers() > 0);
}

// Claim: an engine outlives the pools it is given in turn, if a prepare() without each comes before that pool
// goes: its job runs on the real-time pool, on it again without workers (as a plug-in's releaseResources()
// leaves it), on the offline pool, and then serially, with the serial render's bits each time. Method: one
// piano, one score, those executors in turn; each pool destroyed once the piano is prepared without it.
TEST_CASE("engine jobs: one engine on pools that come and go", "[engine_jobs][lifecycle][tsan]") {
  const std::uint64_t total = kTsan ? 48000 : 192000;
  const auto score = busy_score(77, total);
  const Stereo side = sidechain(total);
  const Stereo ref = serial(score, side);
  auto piano = std::make_unique<StubPiano>();
  std::mt19937 rng(5);
  // Each render under a watchdog of the pool it runs on, whose own count of jobs shows that they ran there.
  const auto render = [&](auto& pool) {
    bdsmtest::Watchdog wd = guard("pools that come and go", pool);
    const std::uint64_t before = pool.published();
    const Stereo out = play(
        *piano, score, side, [&] { return 1 + static_cast<int>(rng() % 700); },
        [&](int /*n*/) { piano->set_participants(4, Engine::Count::exactly); },
        [&](int /*n*/) { wd.tick(); });
    CHECK(pool.published() - before >= total / 32);
    return out;
  };
  {
    const int p = rt_participants(4);
    RtPool rt(p, rt_timing());
    REQUIRE(start(rt, p - 1));
    prepare_on(*piano, rt);
    check_same(render(rt), ref);
    rt.stop();
    prepare_on(*piano, rt);
    check_same(render(rt), ref);
    OfflinePool off(4);
    REQUIRE(start(off, 3));
    prepare_on(*piano, off);
    check_same(render(off), ref);
    REQUIRE(piano->prepare(kFs, 512) == Status::ok);
  }
  const auto nothing = [](int /*n*/) {};
  check_same(play(*piano, score, side, [] { return 100; }, nothing, nothing), ref);
  CHECK(piano->refused_blocks() == 0);
}

namespace {

using bdsmtest::rt::Probe;
using bdsmtest::rt::ThreadCounts;
using bdsmtest::rt_pool::RtRun;

/// A pool as an engine sees it, with the probe's marks between: begin_block, once the pool has opened the
/// block, waits until every worker has joined it (so that none is parking) and then opens the macOS window
/// and the audio thread's region; end_block closes them before the pool closes the block. So the region
/// spans the facade's sub-blocks: the events, the ticks, the instrument and its jobs. The marks are escapes
/// of the tests (the probe reads clocks and counters), under RealtimeOff.
class ProbedPool final : public bdsm::rt::Executor {
 public:
  ProbedPool(RtPool& pool, Probe& probe) noexcept : pool_(pool), probe_(probe) {}

  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override {
    return pool_.max_participants();
  }
  [[nodiscard]] Status begin_block(std::uint64_t id, int participants) noexcept BDSM_NONBLOCKING override {
    const Status s = pool_.begin_block(id, participants);
    if (s == Status::ok) open(id, participants);
    return s;
  }
  void end_block() noexcept BDSM_NONBLOCKING override {
    close();
    pool_.end_block();
  }
  [[nodiscard]] Status run(const bdsm::rt::Job& job, int participants) noexcept BDSM_NONBLOCKING override {
    return pool_.run(job, participants);
  }
  void quiesce() noexcept override { pool_.quiesce(); }
  /// Times a worker was not in its block 5 s after it opened. After the first no block waits any more
  /// (RtRun::late says why), nor for a worker without its class (RtRun::spoiled).
  [[nodiscard]] int late() const noexcept { return late_; }

 private:
  BDSM_POOLS_ESCAPE_BEGIN
  /// The workers waited for, then the marks opened.
  void open(std::uint64_t id, int participants) noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    ++joined_;
    const TimeBound on(late_ == 0 ? 5.0 : 0.0);
    for (int w = 1; w < participants; ++w) {
      while (pool_.worker_counts(w).joins < joined_ && pool_.gave_up() == 0 && on.left()) {
        bdsm::rt::cpu_relax();
      }
      if (pool_.worker_counts(w).joins < joined_) ++late_;
    }
    id_ = static_cast<long>(id);
    probe_.begin_window();
    region_.emplace(id_);
  }
  /// The marks closed.
  void close() noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const bdsm::pools::RealtimeOff off{};
    region_.reset();
    probe_.end_window(id_);
  }
  BDSM_POOLS_ESCAPE_END

  RtPool& pool_;                         ///< the pool
  Probe& probe_;                         ///< the probe
  std::optional<Probe::Region> region_;  ///< the audio thread's, while a block is open
  std::uint64_t joined_ = 0;             ///< blocks opened: each worker has joined as many
  long id_ = 0;                          ///< the open block's id
  int late_ = 0;                         ///< late()
};

/// One fresh instance: a probe, a pool of `p` participants and a stub piano on it, run from its first block
/// by a thread that plays the audio thread: 48 blocks of 128 samples, more (200 at most) until every worker
/// has run a job, every second one after an idle time in which the workers park (idle_before), with notes and
/// parameter changes in each; the output against a serial piano's, given the same. It ends early, spoiled, if
/// a worker gives its class up (realtime_pool_fixture.hpp: an instance that the machine spoils).
RtRun probe_instance(int p) {
  RtRun out;
  Probe probe;
#if defined(__linux__)
  if (Probe::exact_syscalls()) REQUIRE(probe.supervisor_running());
#endif
  constexpr int kBlock = 128;
  constexpr int kMostBlocks = 200;
  std::vector<std::array<float, 2 * kBlock>> got(kMostBlocks);
  // Block b's events, for the probed piano and the serial one alike.
  const auto push = [](StubPiano& piano, int b) {
    for (int i = 0; i < 6; ++i) {
      const std::array<std::uint8_t, 3> m{static_cast<std::uint8_t>(i % 3 == 2 ? 0x80 : 0x90),
                                          static_cast<std::uint8_t>(21 + (b * 17 + i * 31) % 88), 100};
      (void)piano.push_midi(m.data(), 3, (b * 5 + i * 23) % kBlock);
    }
    (void)piano.set_param(bdsmtest::engine::pp::output_gain_db, static_cast<float>(-(b % 12)), b % kBlock);
  };
  {
    bdsmtest::rt_pool::ProbeObserver obs(probe);
    RtPool pool(p, rt_timing());  // after the probe; joined before it ends
    pool.set_observer(&obs);
    REQUIRE(start(pool, p - 1));
    for (int w = 1; w < p; ++w) REQUIRE(obs.attached(w));
    ProbedPool probed(pool, probe);
    auto piano = std::make_unique<StubPiano>();
    REQUIRE(piano->prepare(kFs, kBlock, &probed) == Status::ok);
    REQUIRE(piano->bind_executor<bdsm::pools::TimedSpin>(probed) == Status::ok);
    piano->set_participants(p, Engine::Count::exactly);
    std::vector<std::int64_t> units(static_cast<std::size_t>(p), 0);
    std::atomic<int> blocks{0};
    int awake = 0;  // idle times that a worker did not park in
    // The workers park before block one, past their wait's start (system calls a window would count).
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    REQUIRE(probe.spawn(0, [&] {
      const auto entered_all = [&] {
        for (int w = 1; w < p; ++w) {
          if (pool.worker_counts(w).jobs == 0) return false;
        }
        return true;
      };
      for (int b = 0; pool.gave_up() == 0 && (b < 48 || (b < kMostBlocks && !entered_all())); ++b) {
        push(*piano, b);
        if (probed.late() + awake == 0 && !idle_before(pool, p - 1, b)) ++awake;
        float* const block = got[static_cast<std::size_t>(b)].data();
        piano->process(block, block + kBlock, kBlock);
        for (std::size_t q = 0; q < units.size(); ++q) units[q] += pool.last_block().units[q];
        blocks.store(b + 1);
      }
    }));
    probe.join_all();
    out.blocks = blocks.load();
    out.refused = static_cast<int>(piano->refused_blocks());
    out.late = probed.late() + awake;
    out.spoiled = pool.gave_up() > 0;
    out.units = units;
    for (int q = 0; q < p; ++q) out.entered.push_back(q == 0 ? 0 : pool.worker_counts(q).jobs);
  }
  auto reference = std::make_unique<StubPiano>();
  REQUIRE(reference->prepare(kFs, kBlock) == Status::ok);
  out.identical = true;
  for (int b = 0; b < out.blocks; ++b) {
    std::array<float, 2 * kBlock> want{};
    push(*reference, b);
    reference->process(want.data(), want.data() + kBlock, kBlock);
    out.identical = out.identical && want == got[static_cast<std::size_t>(b)];
  }
  for (int q = 0; q < p; ++q) {
    out.threads.push_back(probe.counts(q));
    out.text.push_back(probe.describe(q));
  }
  out.window = probe.window();
  return out;
}

}  // namespace

// Claim: the facade's blocks on a real-time pool pass the per-thread checks (rt_probe.hpp) from block one of
// a fresh instance, at P = 2 and min(4, cores): between the block's opening and its close, over the events,
// the ticks, the instrument and its jobs, nothing allocates or frees on any thread, and no thread calls the
// system or takes a page fault (on macOS the task's counts over the windows, a call or fault that recurs in
// its block in every fresh instance); outside, at most one wake per block on the audio thread and one park
// per worker; and the serial render's bits. Method: probe_instance, twice and more
// (realtime_pool_fixture.hpp's run_rt_instances judges the windows).
TEST_CASE("engine jobs: the probe from block one, over the facade's blocks",
          "[engine_jobs][probe][rt][tsan]") {
  const int top = rt_participants(4);
  if (top < 2) SKIP("one core: no worker can run beside the caller");
  std::vector<int> ps{2};
  if (top > 2) ps.push_back(top);
  for (const int p : ps) {
    INFO("P = " << p);
    const bdsmtest::rt_pool::RtRuns all =
        bdsmtest::rt_pool::run_rt_instances([p] { return probe_instance(p); });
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
        CHECK(c.attached);
        CHECK(c.regions == run->blocks);
        if (Probe::counts_allocations()) CHECK((c.allocations == 0 && c.frees == 0));
        CHECK(c.wakes_in_region + c.parks_in_region + c.extra_wakes + c.extra_parks == 0);
        CHECK((q == 0 ? c.wakes : c.parks) > 0);
        CHECK((q == 0 ? c.parks : c.wakes) == 0);
        if (q > 0) CHECK(run->entered[i] > 0);
        if (Probe::exact_syscalls() && c.syscalls >= 0) CHECK(c.syscalls == 0);
        if (is_fresh && Probe::exact_faults() && c.faults >= 0) CHECK(c.faults == 0);
      }
    }
    if (Probe::task_wide_counts() && fresh.window.measured) {
      if (Probe::exact_syscalls() && all.calls_recur) CHECK(fresh.window.syscalls == 0);
      if (Probe::exact_faults() && all.faults_recur) CHECK(fresh.window.faults == 0);
    }
    std::int64_t by_workers = 0;
    for (std::size_t q = 1; q < fresh.units.size(); ++q) by_workers += fresh.units[q];
    std::printf(
        "[P6.4 real time] P = %d: a fresh instance of %d blocks: windows %ld, system calls %ld, faults %ld; "
        "the "
        "workers played %lld units, the caller %lld\n",
        p, fresh.blocks, fresh.window.windows, fresh.window.syscalls, fresh.window.faults,
        static_cast<long long>(by_workers), static_cast<long long>(fresh.units[0]));
  }
}
