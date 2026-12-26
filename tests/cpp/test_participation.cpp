// -- Tests / Participation: the stall detector, the adaptive cap and the budget, on synthetic statistics ---
// OBJECT:    the front end's decisions after each block (pools/include/bdsm/pools/participation.hpp's
//            StallDetector and AdaptiveCap; late_watch.hpp's LateWatch) and the process-wide budget
//            (block_pool.hpp's ProcessBudget), driven with block statistics and times written by hand, so
//            each rule is seen at both sides of its threshold, through its hold or wait, its doubling, its
//            ceiling and its reset.
// INVARIANT: what the rules promise (participation.hpp's header): the cap never above the ceiling given,
//            never below 1; blocks at P = 1, blocks that admitted none, and (for the adaptive cap) blocks
//            shorter than the late threshold or without the counter's stamps are no evidence; the stall
//            detector fires on the longest sample-scope wait or the job-scope excess, never on the total;
//            the adaptive cap counts absences and late joins only; the late watch sends the workers away
//            before they have worked for longer than it allows without a pause, or in vain, and never else;
//            the budget's grants never exceed its total, from any number of threads.
// ENFORCED:  test: the cases below (Catch2), each claim with its method above it; the threaded one
//            (the budget from three threads) in the tsan label, RUN_SERIAL, with a TIMEOUT
//            (tests/cpp/CMakeLists.txt).
// SEE:       pools/include/bdsm/pools/participation.hpp and late_watch.hpp (the rules, their values and why);
//            pools/include/bdsm/pools/block_pool.hpp (BlockStats, ProcessBudget); test_realtime_pool.cpp
//            (the same rules driven by a real pool's blocks).
//
// Why synthetic statistics. A real pool's blocks show whether the rules fire on what happens (the
// real-time pool's tests do that); they cannot place a wait exactly at a threshold, or run 16,384 blocks
// of holds in a test's time. Here each block's statistics are a plain value the test writes, so a rule's
// every edge is reached in microseconds: the threshold's two sides (by one microsecond), the hold's last
// block, the doubling at the 64th test block after a restore or a step up and its absence at the 65th, the
// ceiling of the doubling, the reset after 4,096 clean blocks, the way back from a cap of 1, where no block
// gives evidence, a load that alternates light and heavy blocks, and the blocks that must not count. The
// values are participation.hpp's defaults, the P6 plan's provisional ones (its question 11(b)). The late
// watch reads times instead of statistics: here they are ticks of a made-up counter, a microsecond each.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <random>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/late_watch.hpp"
#include "bdsm/pools/participation.hpp"

namespace {

using bdsm::pools::AdaptiveCap;
using bdsm::pools::AdaptiveRules;
using bdsm::pools::BlockStats;
using bdsm::pools::LateRules;
using bdsm::pools::LateWatch;
using bdsm::pools::ProcessBudget;
using bdsm::pools::StallDetector;
using bdsm::pools::StallRules;

/// A period of 128 samples at 48 kHz: 2.667 ms (the stall threshold's share, 25%, is 667 us there; the
/// late threshold's, 10%, is 267 us).
constexpr double kPeriodS = 128.0 / 48000.0;

/// A block at P = 4 with 3 workers admitted and joined at the start, lasting the whole period, its
/// participant 0 waits short: evidence for both rules, and clean.
BlockStats clean_block() {
  BlockStats s;
  s.participants = 4;
  s.wanted = 3;
  s.admitted = 3;
  s.joined = 3;
  s.seq = 1;
  s.timed = true;
  s.start = 1000;
  s.end = 2000;
  s.duration_s = kPeriodS;
  s.join_s.fill(-1.0);
  for (int w = 1; w <= 3; ++w) s.join_s[static_cast<std::size_t>(w)] = 10e-6;
  s.last_join_s = 10e-6;
  s.p0.sample_longest_s = 20e-6;
  s.p0.job_excess_s = 0.0;
  s.p0.total_s = 200e-6;
  s.p0.waits = 12;
  return s;
}

/// A clean block at P = p >= 2, its p - 1 workers admitted and joined at the start.
BlockStats clean_block_at(int p) {
  BlockStats s = clean_block();
  s.participants = p;
  s.wanted = s.admitted = s.joined = p - 1;
  s.join_s.fill(-1.0);
  for (int w = 1; w < p; ++w) s.join_s[static_cast<std::size_t>(w)] = 10e-6;
  return s;
}

/// A block of one: no worker, nothing waited on.
BlockStats single_block() {
  BlockStats s;
  s.participants = 1;
  s.timed = true;
  s.duration_s = kPeriodS;
  s.last_join_s = -1.0;
  return s;
}

}  // namespace

// ===========================================================================================================
// The stall detector
// ===========================================================================================================

// Claim: the threshold is max(25% of the period, 250 us), and a block fires when participant 0's longest
// sample-scope wait or its job-scope excess exceeds it, by a microsecond, and not when it is a
// microsecond under; never on the total alone, however large; never on a block at P = 1, nor on one that
// admitted no worker. Method: one detector per check, each fed one block.
TEST_CASE("stall detector: the threshold's two sides, by site; never on the total; no evidence at P = 1",
          "[participation][stall]") {
  const StallDetector d;
  CHECK(d.threshold_s(kPeriodS) == 0.25 * kPeriodS);
  CHECK(d.threshold_s(512e-6) == 250e-6);  // the floor: 25% of 512 us is 128 us
  const double limit = d.threshold_s(kPeriodS);
  auto fires = [](const BlockStats& s) {
    StallDetector x;
    return x.after_block(s, kPeriodS);
  };
  BlockStats s = clean_block();
  CHECK_FALSE(fires(s));
  s.p0.sample_longest_s = limit + 1e-6;
  CHECK(fires(s));
  s.p0.sample_longest_s = limit - 1e-6;
  CHECK_FALSE(fires(s));
  s = clean_block();
  s.p0.job_excess_s = limit + 1e-6;
  CHECK(fires(s));
  s.p0.job_excess_s = limit - 1e-6;
  CHECK_FALSE(fires(s));
  s = clean_block();
  s.p0.total_s = 100.0 * limit;  // a slow but progressing unit: every wait short, their total long
  CHECK_FALSE(fires(s));
  BlockStats one = single_block();
  one.p0.sample_longest_s = 10.0 * limit;  // impossible at P = 1, and not evidence even so
  CHECK_FALSE(fires(one));
  BlockStats none = clean_block();
  none.admitted = 0;  // a pending class or the budget: no worker in the block
  none.joined = 0;
  none.p0.sample_longest_s = 10.0 * limit;
  CHECK_FALSE(fires(none));
}

// Claim: a firing holds the cap at 1 for 64 blocks of any kind, then restores it; a firing within 64
// blocks of a restore doubles the hold, up to 16,384 (at the 64th it still does, at the 65th no more); one
// later than that keeps the hold as it is; 4,096 clean evidence blocks at the restored cap reset it to 64;
// the cap is the ceiling given whenever it is not held. Method: one detector, fed firing and clean blocks
// (all at P = 4, so every evidence block is a test block) in the order of each claim, its hold and cap read
// after each; a fresh detector for each side of the 64th block.
TEST_CASE("stall detector: the hold and its probe, the doubling to its ceiling, the reset after clean blocks",
          "[participation][stall]") {
  StallDetector d;
  BlockStats bad = clean_block();
  bad.p0.sample_longest_s = 1.0;
  const BlockStats ok = clean_block();
  const BlockStats one = single_block();
  CHECK(d.cap(4) == 4);
  REQUIRE(d.after_block(bad, kPeriodS));
  CHECK(d.held());
  CHECK(d.hold() == 64);
  // 1. Held for 64 blocks, whatever they are (blocks at P = 1 among them: the hold is time).
  for (int b = 0; b < 63; ++b) {
    CHECK(d.cap(4) == 1);
    CHECK_FALSE(d.after_block(b % 2 == 0 ? one : bad, kPeriodS));
  }
  CHECK(d.cap(4) == 1);
  CHECK_FALSE(d.after_block(ok, kPeriodS));  // the 64th: restored after it
  CHECK_FALSE(d.held());
  CHECK(d.cap(4) == 4);
  CHECK(d.cap(0) == 1);  // never below 1
  // 2. A firing within 64 blocks of the restore (the probe's): the hold doubles, each time, to 16,384.
  std::uint32_t expect = 64;
  for (int round = 0; round < 12; ++round) {
    for (int b = 0; b < 10; ++b) REQUIRE_FALSE(d.after_block(ok, kPeriodS));  // 10 clean blocks restored
    REQUIRE(d.after_block(bad, kPeriodS));
    expect = std::min<std::uint32_t>(expect * 2, 16384);
    CHECK(d.hold() == expect);
    CHECK(d.left() == expect);
    while (d.held()) d.after_block(one, kPeriodS);
  }
  CHECK(d.hold() == 16384);
  // 3. A firing more than 64 blocks after the restore: the hold kept, not doubled.
  for (int b = 0; b < 100; ++b) REQUIRE_FALSE(d.after_block(ok, kPeriodS));
  REQUIRE(d.after_block(bad, kPeriodS));
  CHECK(d.hold() == 16384);
  while (d.held()) d.after_block(one, kPeriodS);
  // 4. 4,096 clean evidence blocks at the restored cap reset the hold to 64 (blocks at P = 1 are no
  //    evidence and do not count toward it).
  for (int b = 0; b < 4095; ++b) REQUIRE_FALSE(d.after_block(ok, kPeriodS));
  for (int b = 0; b < 100; ++b) REQUIRE_FALSE(d.after_block(one, kPeriodS));
  CHECK(d.hold() == 16384);
  REQUIRE_FALSE(d.after_block(ok, kPeriodS));
  CHECK(d.hold() == 64);
  CHECK(d.firings() == 14);
  // 5. The edge: the 64th block after the restore fires, a repeat; the 65th, none.
  for (const auto& [clean, hold] : {std::pair{63, 128U}, std::pair{64, 64U}}) {
    INFO(clean << " clean blocks between the restore and the firing");
    StallDetector e;
    REQUIRE(e.after_block(bad, kPeriodS));
    while (e.held()) e.after_block(one, kPeriodS);
    for (int b = 0; b < clean; ++b) REQUIRE_FALSE(e.after_block(ok, kPeriodS));
    REQUIRE(e.after_block(bad, kPeriodS));
    CHECK(e.hold() == hold);
  }
}

// Claim: only test blocks (at least the participants of the block that fired last) count toward a repeat
// and toward the reset, so the backoff works under threads on demand, whose light blocks run below the cap:
// however many light blocks follow a restore, the next firing of a heavy one doubles the hold; clean light
// blocks never reset it; a firing with fewer participants than the last one's is another stall and keeps
// the hold. Were every block counted, as the P6 plan words it, the hold would seldom double. Method: by
// hand at P = 4 and 2; then a front end's loop, 100 light blocks (P = 1, 2 or 3) for every 20 heavy ones (P
// = the cap, 4), each heavy block a stall: 200,000 blocks fire at most 40 times (8 doublings, then once per
// 16,384 blocks; with every block counted, 336 times, the hold at 512 at most).
TEST_CASE("stall detector: light blocks neither use up the backoff nor reset it", "[participation][stall]") {
  BlockStats bad = clean_block();
  bad.p0.sample_longest_s = 1.0;
  const BlockStats light = clean_block_at(2);
  BlockStats light_bad = light;
  light_bad.p0.sample_longest_s = 1.0;
  auto until_restored = [](StallDetector& d) {
    while (d.held()) d.after_block(single_block(), kPeriodS);
  };
  StallDetector d;
  REQUIRE(d.after_block(bad, kPeriodS));
  until_restored(d);
  for (int b = 0; b < 1000; ++b) REQUIRE_FALSE(d.after_block(light, kPeriodS));
  REQUIRE(d.after_block(bad, kPeriodS));
  CHECK(d.hold() == 128);  // a repeat: the first block since the restore at P = 4
  until_restored(d);
  for (int b = 0; b < 5000; ++b) REQUIRE_FALSE(d.after_block(light, kPeriodS));
  CHECK(d.hold() == 128);  // no reset: P = 4 has not been tested
  // Another stall, at P = 2: the hold kept. From then on blocks at P = 2 test.
  REQUIRE(d.after_block(light_bad, kPeriodS));
  CHECK(d.hold() == 128);
  until_restored(d);
  REQUIRE(d.after_block(light_bad, kPeriodS));
  CHECK(d.hold() == 256);
  until_restored(d);
  for (int b = 0; b < 4096; ++b) REQUIRE_FALSE(d.after_block(light, kPeriodS));
  CHECK(d.hold() == 64);
  // The front end's loop.
  for (const int light_p : {1, 2, 3}) {
    INFO("light blocks at P = " << light_p);
    StallDetector loop;
    for (int b = 0; b < 200000; ++b) {
      const int p = std::min(b % 120 >= 100 ? 4 : light_p, loop.cap(4));
      BlockStats s = p == 1 ? single_block() : clean_block_at(p);
      if (p == 4) s.p0.sample_longest_s = 1.0;
      loop.after_block(s, kPeriodS);
    }
    CHECK(loop.hold() == 16384);
    CHECK(loop.firings() <= 40);
  }
}

// ===========================================================================================================
// The adaptive cap
// ===========================================================================================================

// Claim: evidence is a block that admitted a worker, carries the counter's stamps and lasted at least the
// late threshold, max(100 us, 10% of the period); in it an admitted worker that is absent, or that joined
// more than the late threshold after the start, makes the block bad; rests and workers the budget left
// out make no block bad, nor does heavy but balanced work. Method: one block per claim.
TEST_CASE(
    "adaptive cap: what is evidence, what is late or absent; rests, budget exclusions, heavy blocks not",
    "[participation][adaptive]") {
  const AdaptiveCap a;
  CHECK(a.late_s(kPeriodS) == 0.10 * kPeriodS);
  CHECK(a.late_s(512e-6) == 100e-6);
  const double late = a.late_s(kPeriodS);
  BlockStats s = clean_block();
  CHECK(a.evidence(s, kPeriodS));
  CHECK_FALSE(a.bad(s, kPeriodS));
  // Late: one worker joined a microsecond past the threshold; on time a microsecond under.
  s.join_s[2] = late + 1e-6;
  s.last_join_s = late + 1e-6;
  CHECK(a.bad(s, kPeriodS));
  s.join_s[2] = late - 1e-6;
  s.last_join_s = late - 1e-6;
  CHECK_FALSE(a.bad(s, kPeriodS));
  // Absent: admitted, neither joined nor rested.
  s = clean_block();
  s.joined = 2;
  s.absent = 1;
  s.join_s[3] = -1.0;
  CHECK(a.bad(s, kPeriodS));
  // A rest is not an absence: the pool counts it apart (admitted = joined + rested).
  s = clean_block();
  s.joined = 2;
  s.rested = 1;
  s.absent = 0;
  s.join_s[3] = -1.0;
  CHECK_FALSE(a.bad(s, kPeriodS));
  // The budget granted one of three: the others were never admitted, so nothing is absent.
  s = clean_block();
  s.wanted = 3;
  s.admitted = 1;
  s.joined = 1;
  CHECK(a.evidence(s, kPeriodS));
  CHECK_FALSE(a.bad(s, kPeriodS));
  // Heavy but balanced: a long block, every worker on time, participant 0's waits long in total.
  s = clean_block();
  s.duration_s = 10.0 * kPeriodS;
  s.p0.total_s = 5.0 * kPeriodS;
  CHECK_FALSE(a.bad(s, kPeriodS));
  // No evidence: shorter than the late threshold (a worker on time could not have joined), no stamps,
  // a block of one, none admitted.
  s = clean_block();
  s.duration_s = late - 1e-6;
  s.absent = 3;
  s.joined = 0;
  CHECK_FALSE(a.evidence(s, kPeriodS));
  CHECK_FALSE(a.bad(s, kPeriodS));
  s = clean_block();
  s.timed = false;
  CHECK_FALSE(a.evidence(s, kPeriodS));
  CHECK_FALSE(a.evidence(single_block(), kPeriodS));
  s = clean_block();
  s.admitted = 0;
  CHECK_FALSE(a.evidence(s, kPeriodS));
}

// Claim: 8 bad blocks in the last 64 evidence blocks lower the cap by one (7 do not), and clear the
// window; 256 evidence blocks later one step up is tried; a fall within 64 evidence blocks of that step
// doubles the wait, up to 16,384 (at the 64th it still does, at the 65th no more); 4,096 evidence blocks at
// the ceiling without a fall reset it to 256, and none do while a step is still down; the cap never falls
// below 1 and is never above the ceiling; blocks that are no evidence change nothing. Method: one cap, fed
// bad and clean evidence blocks (all at P = 4, so each is a test block, and non-evidence among them), its
// steps and wait read after each phase; a fresh cap for each side of the 64th block.
TEST_CASE("adaptive cap: the window, the step down and up, the doubling to its ceiling, the reset",
          "[participation][adaptive]") {
  AdaptiveCap a;
  const BlockStats ok = clean_block();
  BlockStats bad = clean_block();
  bad.absent = 1;
  bad.joined = 2;
  const BlockStats one = single_block();
  // 1. Seven bad blocks spread over 64 (blocks 1, 10, .. 55: still in the window at the 65th): no fall;
  //    the eighth inside the window: one step down.
  for (int b = 0; b < 64; ++b) REQUIRE(a.after_block(b % 9 == 1 ? bad : ok, kPeriodS) == 0);
  CHECK(a.bad_in_window() == 7);
  CHECK(a.down() == 0);
  for (int b = 0; b < 100; ++b) REQUIRE(a.after_block(one, kPeriodS) == 0);  // no evidence: nothing moves
  CHECK(a.bad_in_window() == 7);
  CHECK(a.after_block(bad, kPeriodS) == -1);
  CHECK(a.down() == 1);
  CHECK(a.cap(4) == 3);
  CHECK(a.bad_in_window() == 0);  // cleared
  // 2. 256 evidence blocks later, one step up.
  for (int b = 0; b < 255; ++b) REQUIRE(a.after_block(ok, kPeriodS) == 0);
  CHECK(a.after_block(ok, kPeriodS) == 1);
  CHECK(a.down() == 0);
  CHECK(a.cap(4) == 4);
  // 3. A fall within 64 evidence blocks of the step up: the wait doubles, each time, to 16,384.
  std::uint32_t expect = 256;
  for (int round = 0; round < 8; ++round) {
    int moved = 0;
    for (int b = 0; b < 8 && moved == 0; ++b) moved = a.after_block(bad, kPeriodS);
    REQUIRE(moved == -1);
    expect = std::min<std::uint32_t>(expect * 2, 16384);
    CHECK(a.retry() == expect);
    for (std::uint32_t b = 1; b < expect; ++b) REQUIRE(a.after_block(ok, kPeriodS) == 0);
    REQUIRE(a.after_block(ok, kPeriodS) == 1);
  }
  CHECK(a.retry() == 16384);
  // 4. Two steps down at the longest wait: each step up comes after a full wait, though more than 4,096
  //    clean blocks pass at the cap between; then 4,096 at the ceiling reset the wait.
  for (int fall = 0; fall < 2; ++fall) {
    for (int b = 0; b < 7; ++b) REQUIRE(a.after_block(bad, kPeriodS) == 0);
    REQUIRE(a.after_block(bad, kPeriodS) == -1);
  }
  CHECK(a.down() == 2);
  for (const std::uint32_t left : {1U, 0U}) {
    for (int b = 1; b < 16384; ++b) REQUIRE(a.after_block(ok, kPeriodS) == 0);
    REQUIRE(a.after_block(ok, kPeriodS) == 1);
    CHECK(a.down() == left);
    CHECK(a.retry() == 16384);
  }
  for (int b = 0; b < 4095; ++b) REQUIRE(a.after_block(ok, kPeriodS) == 0);
  CHECK(a.retry() == 16384);
  REQUIRE(a.after_block(ok, kPeriodS) == 0);
  CHECK(a.retry() == 256);
  // 5. The edge: the 8th bad block is the 64th after the step up, a repeat; the 65th, none.
  for (const auto& [clean, retry] : {std::pair{56, 512U}, std::pair{57, 256U}}) {
    INFO(clean << " clean blocks between the step up and the 8 bad ones");
    AdaptiveCap e;
    for (int b = 0; b < 8; ++b) e.after_block(bad, kPeriodS);
    for (int b = 0; b < 256; ++b) e.after_block(ok, kPeriodS);
    REQUIRE(e.down() == 0);
    for (int b = 0; b < clean; ++b) REQUIRE(e.after_block(ok, kPeriodS) == 0);
    for (int b = 0; b < 7; ++b) REQUIRE(e.after_block(bad, kPeriodS) == 0);
    REQUIRE(e.after_block(bad, kPeriodS) == -1);
    CHECK(e.retry() == retry);
  }
  // 6. Down to 1 and no further; never above the ceiling.
  AdaptiveCap low;
  for (int fall = 0; fall < 6; ++fall) {
    for (int b = 0; b < 8; ++b) low.after_block(bad, kPeriodS);
  }
  CHECK(low.down() == 6);
  CHECK(low.cap(4) == 1);
  CHECK(low.cap(8) == 2);
  CHECK(AdaptiveCap{}.cap(3) == 3);
}

// Claim: a cap lowered to 1 comes back: there every block is a block of one, which gives no evidence, and
// the wait counts those too, so the step up is tried after 256 blocks (a wait that counted evidence alone
// would never end). The probe falling again within 64 evidence blocks doubles the wait; blocks of one do
// not count as evidence for that, nor toward the reset. Blocks that are neither (none admitted at P > 1)
// do not count toward the wait. Method: a loop as a front end runs it, a ceiling of 2, each block's
// participants the cap just given: every block at 2 bad, then clean.
TEST_CASE("adaptive cap: at a cap of one the wait still ends, and the step up is the probe",
          "[participation][adaptive]") {
  constexpr int kCeiling = 2;
  AdaptiveCap a;
  bool bad_now = true;
  auto step = [&] {
    if (a.cap(kCeiling) == 1) return a.after_block(single_block(), kPeriodS);
    BlockStats s = clean_block();
    s.participants = 2;
    s.wanted = s.admitted = 1;
    s.joined = bad_now ? 0 : 1;
    s.absent = bad_now ? 1 : 0;
    s.last_join_s = bad_now ? -1.0 : 10e-6;
    return a.after_block(s, kPeriodS);
  };
  // Counts the blocks until the cap moves, at most `limit`.
  auto until_moved = [&](int limit, int want) {
    for (int b = 1; b <= limit; ++b) {
      const int moved = step();
      if (moved != 0) {
        CHECK(moved == want);
        return b;
      }
    }
    return 0;
  };
  CHECK(until_moved(100, -1) == 8);
  CHECK(a.cap(kCeiling) == 1);
  CHECK(until_moved(100000, 1) == 256);  // blocks of one alone
  CHECK(a.cap(kCeiling) == 2);
  // Still bad: the probe falls again after 8 blocks, and the wait doubles each time.
  for (std::uint32_t want = 512; want <= 4096; want *= 2) {
    CHECK(until_moved(100, -1) == 8);
    CHECK(a.retry() == want);
    CHECK(until_moved(100000, 1) == static_cast<int>(want));
  }
  // Clean from here: no fall; the reset counts evidence blocks only, not blocks of one among them.
  bad_now = false;
  for (int b = 0; b < 4095; ++b) {
    REQUIRE(step() == 0);
    if (b % 4 == 0) REQUIRE(a.after_block(single_block(), kPeriodS) == 0);
  }
  CHECK(a.retry() == 4096);
  REQUIRE(step() == 0);
  CHECK(a.retry() == 256);
  CHECK(a.down() == 0);
  // Lowered, with the pool admitting nobody at P > 1 (a pending class, no budget): no evidence and no
  // block of one, so the wait stands still.
  bad_now = true;
  CHECK(until_moved(100, -1) == 8);
  BlockStats none = clean_block();
  none.admitted = none.joined = 0;
  for (int b = 0; b < 1000; ++b) REQUIRE(a.after_block(none, kPeriodS) == 0);
  CHECK(a.down() == 1);
}

// Claim: only test blocks (at least the participants of the block that lowered the cap last) count toward a
// repeat, so the wait backs off under threads on demand too: a worker that is always absent at P = 4, in a
// load of 100 light blocks for every 20 heavy ones, makes the cap fall ever more rarely, whatever P the
// light blocks have. Were every evidence block counted, as the P6 plan words it, the wait would stay at 256
// (light blocks at P = 2 or 3). Method: a front end's loop, a ceiling of 4, light blocks at P = 1, 2 or 3,
// heavy ones at the cap, bad whenever they run at 4: in 200,000 blocks the cap falls at most 40 times (556
// with every evidence block counted), and the wait reaches 16,384.
TEST_CASE("adaptive cap: light blocks do not use up the backoff", "[participation][adaptive]") {
  for (const int light_p : {1, 2, 3}) {
    INFO("light blocks at P = " << light_p);
    AdaptiveCap a;
    for (int b = 0; b < 200000; ++b) {
      const int p = std::min(b % 120 >= 100 ? 4 : light_p, a.cap(4));
      BlockStats s = p == 1 ? single_block() : clean_block_at(p);
      if (p == 4) {
        s.joined = 2;
        s.absent = 1;
      }
      a.after_block(s, kPeriodS);
    }
    CHECK(a.retry() == 16384);
    CHECK(a.lowered() <= 40);
  }
}

// Claim: a narrower window counts only its own blocks (the rules' window clamped into 1 .. 64). Method: a
// window of 16 with 8 to lower: 8 bad blocks spread over 20 evidence blocks do not lower it, 8 within 16 do.
TEST_CASE("adaptive cap: a window of its own size", "[participation][adaptive]") {
  AdaptiveRules rules;
  rules.window = 16;
  AdaptiveCap a(rules);
  BlockStats bad = clean_block();
  bad.absent = 1;
  const BlockStats ok = clean_block();
  for (int b = 0; b < 20; ++b) REQUIRE(a.after_block(b % 5 < 2 ? bad : ok, kPeriodS) == 0);  // 8 in 20
  CHECK(a.bad_in_window() < 8);
  int moved = 0;
  for (int b = 0; b < 8; ++b) moved += a.after_block(bad, kPeriodS);
  CHECK(moved == -1);
}

// ===========================================================================================================
// The late watch
// ===========================================================================================================

namespace {

using Finding = LateWatch::Finding;

/// A host's blocks for a LateWatch, on a counter of a million ticks a second that the test moves.
struct Blocks {
  static constexpr double kHz = 1e6;              ///< the counter: microseconds
  static constexpr std::uint64_t kPeriod = 2500;  ///< each block plays for 2.5 ms
  LateWatch watch{kHz};                           ///< the watch under test
  std::uint64_t now = 5'000'000;                  ///< the counter

  /// A block that begins `gap` after the last one's end and takes `took`; workers could take part if
  /// `shared`.
  Finding block(std::uint64_t gap, std::uint64_t took, bool shared = true) {
    const std::uint64_t entry = now + gap;
    now = entry + took;
    return watch.after_block(entry, now, static_cast<double>(kPeriod) / kHz, shared);
  }
  /// Blocks one after the other without a gap, each taking `took`, until the watch finds something, `most` at
  /// most: how many there were, and what it found.
  std::pair<int, Finding> until_found(std::uint64_t took, int most) {
    for (int k = 1; k <= most; ++k) {
      if (const Finding f = block(0, took); f != Finding::none) return {k, f};
    }
    return {most, Finding::none};
  }
  /// The same blocks while the workers are away: how many there are until they are back.
  int until_back(std::uint64_t took) {
    int k = 0;
    while (watch.away()) {
      REQUIRE(block(0, took) == Finding::none);
      ++k;
    }
    return k;
  }
};

}  // namespace

// Claim: blocks that all take longer than they play are found once they are late for 100 ms, counted from
// when the first of them should have ended, and not a block earlier; a block in time in between begins the
// count anew, also one that takes just as long as it plays; a single block that is late for that long is
// found at its end. Method: blocks of 2.5 ms on a counter of microseconds, without a gap. With 5 ms each the
// first is late by 2.5 ms and every other one by all its 5: 100 ms are reached by the twenty-first (2.5 + 20
// x 5 = 102.5).
TEST_CASE("late watch: a tenth of a second of nothing but late blocks sends the workers away",
          "[participation][late]") {
  {
    Blocks b;
    const auto [blocks, found] = b.until_found(5000, 100);
    CHECK(blocks == 21);
    CHECK(found == Finding::too_late);
    CHECK(b.watch.away());
    CHECK(b.watch.found_late() == 1);
    CHECK(b.watch.found_no_pause() == 0);
  }
  for (const std::uint64_t in_time : {Blocks::kPeriod, std::uint64_t{100}}) {
    INFO("a block of " << in_time << " us between the late ones");
    Blocks b;
    for (int row = 0; row < 4; ++row) {
      for (int k = 0; k < 20; ++k) REQUIRE(b.block(0, 5000) == Finding::none);
      REQUIRE(b.block(0, in_time) == Finding::none);
      REQUIRE_FALSE(b.watch.away());
    }
  }
  {
    Blocks b;  // one block: late by 99.9 ms, and by 100
    CHECK(b.block(0, Blocks::kPeriod + 99'900) == Finding::none);
    CHECK(b.block(0, 100) == Finding::none);
    CHECK(b.block(0, Blocks::kPeriod + 100'000) == Finding::too_late);
  }
}

// Claim: the workers are back after 10 ms the first time, and after twice as long each time that the next row
// is full within a second of their return, up to a second; a row that comes later finds them away for 10 ms
// again. While they are away nothing is found, however late the blocks are, and what they were late by is not
// held against the next row. Method: the late blocks of the case above for good; then 1.5 s in time, with
// gaps.
TEST_CASE("late watch: the time away doubles while the rows go on, and begins anew after a second in time",
          "[participation][late]") {
  Blocks b;
  for (const double away_ms : {10.0, 20.0, 40.0, 80.0, 160.0, 320.0, 640.0, 1000.0, 1000.0}) {
    INFO("away for " << away_ms << " ms");
    const auto [blocks, found] = b.until_found(5000, 100);
    REQUIRE(found == Finding::too_late);
    CHECK(blocks == 21);
    CHECK(b.watch.away_s() == away_ms / 1e3);
    CHECK(b.until_back(5000) == static_cast<int>(away_ms / 5.0));
  }
  for (int k = 0; k < 600; ++k) REQUIRE(b.block(1000, 1500) == Finding::none);
  CHECK(b.until_found(5000, 100).second == Finding::too_late);
  CHECK(b.watch.away_s() == 0.01);
  CHECK(b.watch.found_late() == 10);
  CHECK(b.watch.found_no_pause() == 0);
}

// Claim: a second in which the gaps between the blocks come to less than 5 ms is found too, though every
// block is in time, or every other one: the slices of a buffer that is late as a whole. It sends the workers
// away for 10 ms, every time. Gaps of 50 us count, shorter ones do not. Method: blocks of 2.4 ms without
// gaps, with a gap of 49 us and of 50 us each (417 blocks make 5 ms of them 4 times a second), and late and
// light ones by turns.
TEST_CASE("late watch: a second without a pause sends the workers away for a moment",
          "[participation][late]") {
  for (const std::uint64_t gap : {std::uint64_t{0}, std::uint64_t{49}}) {
    INFO("gaps of " << gap << " us");
    Blocks b;
    for (int round = 0; round < 3; ++round) {
      const std::uint64_t from = b.now;
      Finding f = Finding::none;
      while (f == Finding::none && b.now - from < 3'000'000) f = b.block(gap, 2400);
      REQUIRE(f == Finding::no_pause);
      CHECK(b.now - from >= 1'000'000);
      CHECK(b.now - from <= 1'000'000 + 2 * (2400 + gap));  // the first block's end begins the first stretch
      CHECK(b.watch.away());
      const std::uint64_t sent = b.now;
      (void)b.until_back(2400);
      CHECK(b.now - sent >= 10'000);
      CHECK(b.now - sent <= 10'000 + 2400);
    }
    CHECK(b.watch.found_no_pause() == 3);
    CHECK(b.watch.found_late() == 0);
  }
  {
    Blocks b;
    for (int k = 0; k < 4000; ++k) REQUIRE(b.block(50, 2400) == Finding::none);
  }
  {
    Blocks b;  // a heavy slice and a light one: late as a whole, and no row
    Finding f = Finding::none;
    int blocks = 0;
    for (; f == Finding::none && blocks < 2000; ++blocks) f = b.block(0, blocks % 2 == 0 ? 5000 : 1000);
    CHECK(f == Finding::no_pause);
    CHECK(b.now - 5'000'000 <= 1'010'000);
  }
}

// Claim: a block that no worker could take part in is a pause for them: it fills no row, however late it is,
// and counts against the second without a pause; a host that stops for a while gives them one too, and its
// late blocks before and after it are not one long lateness; and without a counter nothing is ever found.
// Method: late blocks without workers for 10 s; the same between late ones with workers (20 of these fill no
// row, and the 21st does); twenty late blocks before a pause of a minute, and one after it.
TEST_CASE("late watch: blocks without workers, a host that stops, no counter", "[participation][late]") {
  {
    Blocks b;
    for (int k = 0; k < 2000; ++k) REQUIRE(b.block(0, 5000, false) == Finding::none);
  }
  {
    Blocks b;
    for (int k = 0; k < 20; ++k) {
      REQUIRE(b.block(0, 5000) == Finding::none);
      REQUIRE(b.block(0, 5000, false) == Finding::none);
    }
    CHECK(b.block(0, 5000) == Finding::too_late);
  }
  {
    Blocks b;
    for (int k = 0; k < 19; ++k) REQUIRE(b.block(0, 5000) == Finding::none);
    CHECK(b.block(60'000'000, 5000) == Finding::none);  // the twentieth: 97.5 ms
    CHECK(b.block(0, 5000) == Finding::too_late);
  }
  {
    LateWatch none;
    std::uint64_t now = 0;
    for (int k = 0; k < 1000; ++k, now += 10'000)
      REQUIRE(none.after_block(now, now + 10'000, 2.5e-3, true) == Finding::none);
    CHECK_FALSE(none.away());
    CHECK(none.away_s() == 0.0);
  }
}

// Claim: whatever a host does, the workers never begin a block after 100 ms of late ones, nor after a second
// and a block without a pause, nor after twice that with less than 5 ms of pauses in it; and they are never
// sent away while the blocks are in time and leave them that. Method: a thousand stretches of blocks of one
// kind each (light, nearly full, late, late and in time by turns, with a very long one now and then), with
// gaps or without, some with single blocks that have no worker; against a plain model of the clauses, which
// keeps the row's sum and a list of the pauses; and, in the light stretches, that nothing is found once what
// came before them is over.
TEST_CASE("late watch: a random life, against a model of its promises", "[participation][late][fuzz]") {
  constexpr std::uint64_t kWork = 1'000'000 + 200'000 + 1200;  // a second, the longest block and a gap
  std::mt19937_64 rng(20261226);
  const auto pick = [&rng](std::uint64_t from, std::uint64_t to) { return from + rng() % (to - from + 1); };
  Blocks b;
  struct Pause {
    std::uint64_t at, length;
  };
  std::vector<Pause> pauses;    // the workers' pauses, newest last
  std::uint64_t row = 0;        // how late the blocks have been, one after the other
  std::uint64_t awake = b.now;  // since when the workers have not been away
  std::uint64_t findings = 0, light_blocks = 0;
  for (int stretch = 0; stretch < 1000; ++stretch) {
    const int kind = static_cast<int>(rng() % 5);
    const bool gaps = kind == 0 || rng() % 3 == 0;
    const bool some_alone = rng() % 2 == 0;
    const int length = kind == 0 ? 600 : 1 + static_cast<int>(rng() % 1500);
    int quiet_from = -1;  // a light stretch: the block from which on nothing may be found
    for (int k = 0; k < length; ++k) {
      std::uint64_t took = 0;
      switch (kind) {
        case 0:
          took = pick(100, 2000);
          break;
        case 1:
          took = pick(2300, 2500);
          break;
        case 2:
          took = pick(2501, 9000);
          break;
        case 3:
          took = pick(200, 5000);
          break;
        default:
          took = rng() % 50 == 0 ? pick(50'000, 200'000) : pick(1000, 3000);
          break;
      }
      const std::uint64_t gap = gaps ? pick(300, 1200) : rng() % 60;
      const bool shared = !some_alone || rng() % 10 != 0;
      const bool away = b.watch.away();
      const std::uint64_t entry = b.now + gap;
      if (gap >= 50) pauses.push_back({b.now, gap});
      if (shared && !away) {  // the promises, as the block begins
        CHECK(row < 100'000);
        const std::uint64_t last = pauses.empty() ? 0 : pauses.back().at + pauses.back().length;
        CHECK(entry - std::max(last, awake) < kWork);
        std::uint64_t rested = 0;
        std::uint64_t since = entry;
        for (auto p = pauses.rbegin(); p != pauses.rend() && rested < 5000; ++p) {
          rested += p->length;
          since = p->at;
        }
        const std::uint64_t from = std::max(rested >= 5000 ? since : std::uint64_t{0}, awake);
        CHECK(entry - from < 2 * kWork);
      }
      const Finding f = b.block(gap, took, shared);
      if (!shared || away) pauses.push_back({entry, took});
      if (away || f != Finding::none) {
        row = 0;
        awake = b.now;
      } else if (took <= Blocks::kPeriod) {
        row = 0;
      } else if (shared) {
        row += row > 0 ? took : took - Blocks::kPeriod;
      }
      if (f != Finding::none) ++findings;
      if (kind == 0) {
        ++light_blocks;
        if (quiet_from < 0 && !b.watch.away() && k > 20) quiet_from = k;
        if (quiet_from >= 0) REQUIRE(f == Finding::none);
      }
      while (pauses.size() > 4000) pauses.erase(pauses.begin(), pauses.begin() + 2000);
    }
  }
  WARN("the late watch's random life: " << findings << " findings (" << b.watch.found_late() << " rows, "
                                        << b.watch.found_no_pause() << " without a pause), " << light_blocks
                                        << " light blocks");
  CHECK(findings == b.watch.found_late() + b.watch.found_no_pause());
  CHECK(b.watch.found_late() > 100);
  CHECK(b.watch.found_no_pause() > 50);
}

// ===========================================================================================================
// The budget
// ===========================================================================================================

// Claim: a reservation grants at most what is left and at most what it asks; a release returns it; 0 or
// less asks for nothing. Method: one budget of 3, by hand.
TEST_CASE("budget: grants, releases, never beyond its total", "[participation][budget]") {
  ProcessBudget b(3);
  CHECK(b.total() == 3);
  CHECK(b.reserve(2) == 2);
  CHECK(b.reserve(2) == 1);
  CHECK(b.reserve(5) == 0);
  CHECK(b.available() == 0);
  b.release(1);
  CHECK(b.reserve(0) == 0);
  CHECK(b.reserve(-1) == 0);
  CHECK(b.reserve(3) == 1);
  b.release(2);
  b.release(1);
  b.release(0);
  CHECK(b.available() == 3);
  CHECK(ProcessBudget(-2).total() == 0);
  CHECK(ProcessBudget(-2).available() == 0);
  CHECK(bdsm::pools::process_budget().total() >= 0);
}

// Claim: from three threads reserving and releasing at once, the sum of the grants held never exceeds
// the total, every thread is granted some (no reservation waits or starves for good), and the count
// returns to its total. Method: three threads, 200,000 reserve-release pairs each, wanting 1-3, the held
// sum in one atomic checked after each grant (its maximum kept).
TEST_CASE("budget: three threads at once never hold more than its total", "[participation][budget][tsan]") {
  ProcessBudget b(4);
  std::atomic<int> held{0};
  std::atomic<int> most{0};
  std::atomic<long> granted{0};
  std::atomic<bool> over{false};
  constexpr int kRounds = 200000;
  std::vector<std::thread> threads;
  for (int t = 0; t < 3; ++t) {
    threads.emplace_back([&, t] {
      long mine = 0;
      for (int i = 0; i < kRounds; ++i) {
        const int g = b.reserve(1 + (i + t) % 3);
        const int now = held.fetch_add(g, std::memory_order_acq_rel) + g;
        if (now > b.total()) over.store(true, std::memory_order_relaxed);
        for (int m = most.load(std::memory_order_relaxed); now > m && !most.compare_exchange_weak(m, now);) {
        }
        mine += g;
        held.fetch_sub(g, std::memory_order_acq_rel);
        b.release(g);
      }
      granted.fetch_add(mine, std::memory_order_relaxed);
      CHECK(mine > 0);
    });
  }
  for (std::thread& t : threads) t.join();
  INFO("most held at once " << most.load() << ", granted in all " << granted.load());
  CHECK_FALSE(over.load());
  CHECK(most.load() <= 4);
  CHECK(b.available() == 4);
}
