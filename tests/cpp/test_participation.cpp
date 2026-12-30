// -- Tests / Participation: the stall detector, the adaptive cap and the budget, on synthetic statistics ---
// OBJECT:    the front end's decisions around each block (pools/include/bdsm/pools/participation.hpp's
//            StallDetector and AdaptiveCap; late_watch.hpp's CommonPause and LateWatch) and the process-wide
//            budget (block_pool.hpp's ProcessBudget), driven with block statistics and times written by hand,
//            so each rule is seen at both sides of its threshold, through its hold or wait, its doubling, its
//            ceiling and its reset.
// INVARIANT: what the rules promise (participation.hpp's header): the cap never above the ceiling given,
//            never below 1; blocks at P = 1, blocks that admitted none, and (for the adaptive cap) blocks
//            shorter than the late threshold or without the counter's stamps are no evidence; the stall
//            detector fires on the longest sample-scope wait or the job-scope excess, never on the total;
//            the adaptive cap counts absences and late joins only; the common pause and the late watch keep
//            each promise of late_watch.hpp's header, whatever the front ends do; the budget's grants never
//            exceed its total, from any number of threads.
// ENFORCED:  test: the cases below (Catch2), each claim with its method above it; the threaded ones
//            (the budget from three threads, the common pause from four, and from three that begin at once)
//            in the tsan label, RUN_SERIAL, with a TIMEOUT (tests/cpp/CMakeLists.txt).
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
// values are participation.hpp's defaults, the P6 plan's provisional ones (its question 11(b)). The common
// pause and the late watch read times instead of statistics: here they are ticks of a made-up counter, a
// microsecond each, so that half a minute of blocks passes in no time.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/late_watch.hpp"
#include "bdsm/pools/participation.hpp"
#include "bdsm/pools/timed_spin.hpp"

namespace {

using bdsm::pools::AdaptiveCap;
using bdsm::pools::AdaptiveRules;
using bdsm::pools::BlockStats;
using bdsm::pools::CommonPause;
using bdsm::pools::LateRules;
using bdsm::pools::LateWatch;
using bdsm::pools::PauseRules;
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
  // Nor is a worker that was at work for an earlier block all through this one.
  s = clean_block();
  s.joined = 1;
  s.at_work = 2;
  s.absent = 0;
  s.join_s[2] = s.join_s[3] = -1.0;
  CHECK(a.evidence(s, kPeriodS));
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
// The common pause
// ===========================================================================================================

namespace {

/// The made-up counter of the cases on times: a million ticks a second, so that a tick is a microsecond.
constexpr double kHz = 1e6;
/// Where it stands as a case begins.
constexpr std::uint64_t kStart = 5'000'000;
/// Each block of a host's plays for 2.5 ms.
constexpr std::uint64_t kPeriod = 2500;

/// One thread's blocks for a CommonPause, one after the other.
struct InTurn {
  CommonPause common{kHz};     ///< the rule under test
  std::uint64_t now = kStart;  ///< the counter

  /// A block that begins `gap` after the last one's end and takes `took`; true: it had workers.
  bool block(std::uint64_t gap, std::uint64_t took) {
    now += gap;
    const bool with = !common.due(now);
    if (with) common.enter(now);
    now += took;
    if (with) common.leave(now);
    return with;
  }
};

}  // namespace

// Claim: a block that begins when the workers have worked for a second without a pause of 20 us has none, nor
// has any other before they have slept for 10 ms at once; then the second begins anew. Method: blocks of 2.4
// ms on a counter of microseconds, one right after the other, and with pauses of 19 us; with pauses of 20 us,
// 413 in a second, which make 8 ms.
TEST_CASE("common pause: a second without one, and nobody has workers for 10 ms", "[participation][late]") {
  constexpr std::uint64_t kTook = 2400;
  for (const std::uint64_t gap : {std::uint64_t{0}, std::uint64_t{19}}) {
    INFO("pauses of " << gap << " us");
    InTurn t;
    REQUIRE(t.block(0, kTook));
    for (std::uint64_t round = 1; round <= 3; ++round) {
      const std::uint64_t from = t.now - kTook;  // the second begins with a block
      while (t.now - from < 3'000'000 && t.block(gap, kTook)) {
      }
      const std::uint64_t alone = t.now - kTook;  // the first block without workers
      CHECK(alone - from >= 1'000'000);
      CHECK(alone - from < 1'000'000 + kTook + gap);
      CHECK(t.common.rests() == round);
      while (t.now - alone < 3'000'000 && !t.block(gap, kTook)) {
      }
      const std::uint64_t asleep = t.now - kTook - (alone - gap);  // until the first one that has them again
      CHECK(asleep >= 10'000);
      CHECK(asleep < 10'000 + kTook + gap);
    }
  }
  InTurn t;
  for (int k = 0; k < 4000; ++k) REQUIRE(t.block(20, kTook));
  CHECK(t.common.rests() == 0);
}

// Claim: it is 5 ms of pauses that count in the second, the one before the block that asks among them, and
// not a microsecond less. Method: a second of blocks with so many pauses of 0.1 ms in it, all of them early,
// and then a block after a last pause.
TEST_CASE("common pause: how much of it is enough", "[participation][late]") {
  struct Second {
    int pauses;          ///< of 100 us each
    std::uint64_t last;  ///< the pause before the block that asks [us]
    bool enough;
  };
  for (const Second s :
       {Second{50, 0, true}, Second{49, 0, false}, Second{49, 99, false}, Second{49, 100, true}}) {
    INFO(s.pauses << " pauses of 100 us, and a last one of " << s.last);
    InTurn t;
    REQUIRE(t.block(0, 1000));
    for (int k = 0; k < s.pauses; ++k) REQUIRE(t.block(100, 1000));
    while (t.now - kStart < 1'000'000) REQUIRE(t.block(0, 1000));
    CHECK(t.block(s.last, 1000) == s.enough);
    CHECK(t.common.rests() == (s.enough ? 0U : 1U));
  }
}

// Claim: two instances that one thread calls in turn, each of them in time, are found if they leave no pause
// together; their own late watches find nothing. Method: 5,000 periods of 2.5 ms, two blocks in each. Blocks
// of 1.3 ms take 2.6 ms of every 2.5: the thread is late as a whole, and in its 13 s there are twelve rests,
// of eight blocks each. Blocks of 1.2 ms leave 0.1 ms in every period, 40 ms in a second.
TEST_CASE("common pause: two instances in turn, each in time by itself", "[participation][late]") {
  for (const std::uint64_t took : {std::uint64_t{1300}, std::uint64_t{1200}}) {
    INFO("blocks of " << took << " us");
    InTurn t;
    std::array<LateWatch, 2> watches{LateWatch(kHz), LateWatch(kHz)};
    int without = 0;
    for (std::size_t k = 0; k < 10'000; ++k) {
      const std::uint64_t period = kStart + k / 2 * kPeriod;  // when the device asks for it
      const std::uint64_t gap = period > t.now ? period - t.now : 0;
      const std::uint64_t entry = t.now + gap;
      const bool with = t.block(gap, took);
      without += with ? 0 : 1;
      REQUIRE_FALSE(watches[k % 2].after_block(entry, t.now, static_cast<double>(kPeriod) / kHz, with,
                                               t.common.asleep(t.now)));
    }
    CHECK(t.common.rests() == (took == 1300 ? 12U : 0U));
    CHECK(without == (took == 1300 ? 12 * 8 : 0));
  }
}

// Claim: a host that stops gives the workers their pause; if somebody's block never ends the others have
// workers again after a second of rest, for a second at a time; a counter that begins anew begins the second
// anew, and ends a rest; without a counter nobody ever rests. Method: blocks of 1 ms on the made-up counter,
// one right after the other but where it says so.
TEST_CASE("common pause: a host that stops, a block without an end, a counter that begins anew, none",
          "[participation][late]") {
  /// Blocks until so much time has passed; how many of them had no workers.
  const auto play = [](InTurn& t, std::uint64_t us) {
    int without = 0;
    for (const std::uint64_t from = t.now; t.now - from < us;) without += t.block(0, 1000) ? 0 : 1;
    return without;
  };
  {
    InTurn t;
    CHECK(play(t, 900'000) == 0);
    t.now += 60'000'000;  // a minute
    CHECK(play(t, 1'000'000) == 0);
    CHECK_FALSE(t.block(0, 1000));
  }
  {
    InTurn t;
    REQUIRE_FALSE(t.common.due(t.now));
    t.common.enter(t.now);  // and never leaves
    for (int round = 0; round < 3; ++round) {
      CHECK(play(t, 1'000'000) == 0);
      CHECK(play(t, 1'000'000) == 1000);
    }
    CHECK(t.common.busy() == 1);
  }
  {
    InTurn t;
    CHECK(play(t, 900'000) == 0);
    t.now = 1000;
    CHECK(play(t, 1'000'000) == 0);
    CHECK_FALSE(t.block(0, 1000));  // a rest,
    t.now = 0;
    CHECK(play(t, 1'000'000) == 0);  // which is over at once
    CHECK(t.common.rests() == 1);
  }
  {
    CommonPause none;
    for (std::uint64_t now = 0; now < 10'000'000; now += 1000) {
      REQUIRE_FALSE(none.due(now));
      none.enter(now);
      REQUIRE(none.busy() == 1);
      none.leave(now + 1000);
    }
    CHECK(none.rests() == 0);
    CHECK(none.busy() == 0);
  }
}

namespace {

/// What a CommonPause promises, in plain words over a list of all the pauses that the workers had in common.
/// It is told of every event and says what must not be (broken).
class PauseModel {
 public:
  /// The longest time from a front end's block to its next one: the model's slack.
  static constexpr std::uint64_t kLongest = 260'000;

  /// A block begins at `t`, and the rule has said whether it may have workers.
  void begins(std::uint64_t t, bool with) {
    const std::uint64_t pause = open_ == 0 ? t - idle_since_ : 0;
    if (with) {
      const bool slept = open_ == 0 && pause >= 10'000;
      if (resting_ && !slept) {
        if (t - rest_from_ < 1'000'000) broken = "workers in a block while all of them were to sleep";
        anew_ = t;  // it took too long: all of it begins anew
        ++given_up;
      }
      if (resting_ && slept) ++slept_out;
      resting_ = false;
      if (open_ == 0 && pause >= 20) pauses_.push_back({idle_since_, t});
      look_back(t);
      ++open_;
    } else if (!resting_) {
      if (rested_within_second(t, pause) >= 5000) broken = "sent to sleep although there were pauses";
      resting_ = true;
      rest_from_ = t;
      ++rests;
    }
  }
  /// A block with workers ends.
  void ends(std::uint64_t t) {
    if (--open_ == 0) idle_since_ = t;
  }

  const char* broken = nullptr;  ///< the promise that was not kept
  std::uint64_t rests = 0;       ///< how often all were sent to sleep:
  std::uint64_t slept_out = 0;   ///< until they had slept,
  std::uint64_t given_up = 0;    ///< or until it took too long

 private:
  struct Pause {
    std::uint64_t from, to;
  };
  /// A block with workers begins at `t`: how long have they worked with no pause, and with too few?
  void look_back(std::uint64_t t) {
    const std::uint64_t last = pauses_.empty() ? 0 : pauses_.back().to;
    if (t - std::max(last, anew_) >= 1'000'000) broken = "a second of work without a pause";
    std::uint64_t rested = 0;
    std::uint64_t since = 0;
    for (auto p = pauses_.rbegin(); p != pauses_.rend() && rested < 5000; ++p) {
      rested += p->to - p->from;
      since = p->to;
    }
    if (t - std::max(since, anew_) >= 2 * (1'000'000 + kLongest)) broken = "two seconds with too few pauses";
  }
  /// The pauses that count in the second before `t`, the one that lasts until then among them.
  [[nodiscard]] std::uint64_t rested_within_second(std::uint64_t t, std::uint64_t pause) const {
    std::uint64_t rested = pause >= 20 ? std::min(pause, std::uint64_t{1'000'000}) : 0;
    for (auto p = pauses_.rbegin(); p != pauses_.rend() && p->to + 1'000'000 > t; ++p) {
      rested += p->from + 1'000'000 > t ? p->to - p->from : 0;
    }
    return rested;
  }

  std::vector<Pause> pauses_;     ///< the pauses that count, newest last
  int open_ = 0;                  ///< blocks with workers that are open
  std::uint64_t idle_since_ = 0;  ///< when the last one of them ended
  bool resting_ = false;          ///< all are to sleep,
  std::uint64_t rest_from_ = 0;   ///< since then
  std::uint64_t anew_ = 0;        ///< when a rest last took too long
};

}  // namespace

// Claim: whatever the front ends of a process do, CommonPause keeps its promises (late_watch.hpp's INVARIANT,
// clause by clause in PauseModel). Method: four front ends whose blocks overlap as they fall, for six
// hundred stretches of half a second in which each has blocks of one kind: light ones with pauses, heavy ones
// without, some of them very long, or hardly any at all; and, seldom, one that lasts for three seconds.
TEST_CASE("common pause: a random life of four front ends, against a model of its promises",
          "[participation][late][fuzz]") {
  /// A front end: what it does next, and when.
  struct Front {
    int kind = 0;            ///< of this stretch's blocks
    std::uint64_t next = 0;  ///< its next event: the end of its block, or the next one's begin
    bool in = false;         ///< it is in a block
    bool with = false;       ///< which has workers
  };
  std::mt19937_64 rng(20261226);
  const auto pick = [&rng](std::uint64_t from, std::uint64_t to) { return from + rng() % (to - from + 1); };
  CommonPause common(kHz);
  PauseModel model;
  std::array<Front, 4> fronts;
  for (Front& f : fronts) f.next = kStart + pick(0, 1000);
  std::uint64_t with = 0;
  std::uint64_t without = 0;
  std::uint64_t light = 0;  // blocks of stretches in which nobody was busy without pauses
  for (int stretch = 0; stretch < 600; ++stretch) {
    const std::uint64_t from =
        std::min_element(fronts.begin(), fronts.end(), [](const Front& a, const Front& b) {
          return a.next < b.next;
        })->next;
    const bool all_light = stretch % 4 == 0;
    for (Front& f : fronts) f.kind = all_light ? static_cast<int>(rng() % 2) : static_cast<int>(rng() % 5);
    for (;;) {
      Front& f = *std::min_element(fronts.begin(), fronts.end(),
                                   [](const Front& a, const Front& b) { return a.next < b.next; });
      if (f.next - from >= 500'000) break;
      const std::uint64_t t = f.next;
      if (f.in) {
        if (f.with) {
          common.leave(t);
          model.ends(t);
        }
        f.in = false;
        f.next += f.kind == 0 ? pick(100'000, 200'000) : f.kind == 1 ? pick(300, 1200) : rng() % 40;
        continue;
      }
      f.with = !common.due(t);
      model.begins(t, f.with);
      REQUIRE(std::string(model.broken == nullptr ? "" : model.broken).empty());
      if (f.with) common.enter(t);
      ++(f.with ? with : without);
      if (all_light) ++light;
      f.in = true;
      f.next += f.kind <= 1                         ? pick(100, 800)
                : f.kind == 2                       ? pick(1000, 2500)
                : rng() % 200 == 0                  ? pick(10'000, 60'000)
                : !all_light && rng() % 20'000 == 0 ? 3'000'000
                                                    : pick(200, 5000);
    }
  }
  WARN("the common pause's random life: " << with << " blocks with workers, " << without << " without, "
                                          << model.rests << " rests, " << model.given_up
                                          << " of them given up; " << light << " light blocks");
  CHECK(common.rests() == model.rests);
  CHECK(model.slept_out > 50);
  CHECK(model.given_up > 0);
  CHECK(light > 10'000);
}

// Claim: any number of threads may ask at once, and nobody is left in or out. Method: four threads, each in
// blocks of 20 to 100 us without a pause, on the real counter and under rules a few hundred times as quick,
// for a third of a second; ThreadSanitizer looks on in its build.
TEST_CASE("common pause: four threads at once", "[participation][late][tsan]") {
  const bdsm::pools::CounterInfo& counter = bdsm::pools::counter_info();
  if (counter.source == bdsm::pools::CounterSource::none) SKIP("no usable counter here");
  PauseRules quick;
  quick.work_s = 2e-3;
  quick.pause_s = 50e-6;
  quick.least_pause_s = 5e-6;
  quick.rest_s = 100e-6;
  quick.most_rest_s = 5e-3;
  CommonPause common(counter.hz, quick);
  std::array<std::atomic<int>, 2> blocks{};  // without workers, and with
  std::vector<std::thread> threads;
  for (unsigned id = 0; id < 4; ++id) {
    threads.emplace_back([&, id] {
      std::minstd_rand rng(id + 1);
      const std::uint64_t from = bdsm::pools::counter_now();
      const std::uint64_t run = bdsm::pools::ticks_of(0.33, counter.hz);
      while (bdsm::pools::counter_now() - from < run) {
        const std::uint64_t begin = bdsm::pools::counter_now();
        const bool with = !common.due(begin);
        if (with) common.enter(begin);
        const std::uint64_t took = bdsm::pools::ticks_of(20e-6 + 1e-6 * (rng() % 80), counter.hz);
        while (bdsm::pools::counter_now() - begin < took) {
        }
        if (with) common.leave(bdsm::pools::counter_now());
        blocks[with ? 1 : 0].fetch_add(1, std::memory_order_relaxed);
      }
    });
  }
  for (std::thread& t : threads) t.join();
  WARN("four threads: " << blocks[1] << " blocks with workers, " << blocks[0] << " without, "
                        << common.rests() << " rests");
  CHECK(common.busy() == 0);
  CHECK(common.rests() > 0);
  CHECK(blocks[0] > 0);
  CHECK(blocks[1] > 0);
}

// Claim: the clock of the pauses stands still while any block has workers, whoever's it is, and goes on while
// none has, but for pauses below 20 us; a pause without a counter gives back the time it is asked with.
// Method: two blocks that overlap, a pause of 19 us and one of 20, a block without workers, each with the
// reading that belongs to it; then readings of a pause without a counter, inside a block and after it.
TEST_CASE("common pause: a clock that goes on while all sleep", "[participation][late]") {
  CommonPause common(kHz);
  std::uint64_t now = kStart;
  common.enter(now);
  const std::uint64_t zero = common.asleep(now);
  const auto read = [&] { return common.asleep(now) - zero; };
  now += 1000;
  common.enter(now);  // a second one
  now += 1000;
  common.leave(now);
  now += 1000;
  CHECK(read() == 0);
  common.leave(now);
  now += 19;
  CHECK(read() == 0);
  common.enter(now);
  now += 500;
  common.leave(now);
  now += 20;
  CHECK(read() == 20);  // it lasts
  now += 4000;          // a block without workers: nobody enters
  CHECK(read() == 4020);
  common.enter(now);
  now += 700;
  CHECK(read() == 4020);
  CommonPause none;
  none.enter(1000);
  CHECK(none.asleep(1500) == 1500);
  none.leave(2000);
  CHECK(none.asleep(2000) == 2000);
}

// Claim: threads that end the same long pause at the same moment, as a host's threads do when it begins to
// play, all have their workers: nobody finds that a second has gone by without a pause while another one is
// just writing down that there was one. Method: again and again three threads that begin a block of some
// microseconds each at once, or a few microseconds apart, after a silence of a minute; not one rest may be
// due. (Without enter()'s word before it is seen, and due()'s second look, 6 to 45 of the 3,000 starts had
// one.)
TEST_CASE("common pause: three threads that begin at once after a silence", "[participation][late][tsan]") {
  const bdsm::pools::CounterInfo& counter = bdsm::pools::counter_info();
  if (counter.source == bdsm::pools::CounterSource::none) SKIP("no usable counter here");
  constexpr int kThreads = 3;
  constexpr int kStarts = 3000;
  /// One start: the pause's state is a minute old, on a counter that this moves on by a minute.
  std::vector<std::unique_ptr<CommonPause>> starts;
  for (int k = 0; k < kStarts; ++k) starts.push_back(std::make_unique<CommonPause>(counter.hz));
  const std::uint64_t minute = bdsm::pools::ticks_of(60.0, counter.hz);
  std::atomic<int> here{0};  // threads that have come to a start, over all starts
  std::vector<std::thread> threads;
  for (unsigned id = 0; id < kThreads; ++id) {
    threads.emplace_back([&, id] {
      std::minstd_rand rng(id + 1);
      for (int k = 0; k < kStarts; ++k) {
        const std::uint64_t apart = bdsm::pools::ticks_of(1e-6 * (rng() % 3), counter.hz);
        const std::uint64_t took = bdsm::pools::ticks_of(1e-6 * (1 + rng() % 5), counter.hz);
        here.fetch_add(1);
        for (int looks = 0; here.load() < kThreads * (k + 1); ++looks) {
          if (looks > 2000) std::this_thread::yield();
        }
        for (const std::uint64_t from = bdsm::pools::counter_now();
             bdsm::pools::counter_now() - from < apart;) {
        }
        CommonPause& common = *starts[static_cast<std::size_t>(k)];
        const std::uint64_t begin = minute + bdsm::pools::counter_now();
        if (common.due(begin)) continue;
        common.enter(begin);
        while (minute + bdsm::pools::counter_now() - begin < took) {
        }
        common.leave(minute + bdsm::pools::counter_now());
      }
    });
  }
  for (std::thread& t : threads) t.join();
  const auto rests = std::count_if(starts.begin(), starts.end(),
                                   [](const std::unique_ptr<CommonPause>& c) { return c->rests() > 0; });
  CHECK(rests == 0);
  CHECK(std::all_of(starts.begin(), starts.end(),
                    [](const std::unique_ptr<CommonPause>& c) { return c->busy() == 0; }));
}

// ===========================================================================================================
// The late watch
// ===========================================================================================================

namespace {

/// A host's blocks for a LateWatch, on the made-up counter.
struct Blocks {
  LateWatch watch{kHz};           ///< the watch under test
  std::uint64_t now = kStart;     ///< the counter,
  std::uint64_t asleep = kStart;  ///< and the clock of the pauses that all workers of the process had

  /// A block that begins `gap` after the last one's end and takes `took`; workers could take part if
  /// `shared`. While these slept another instance's were awake for `others`. True: they are sent away.
  bool block(std::uint64_t gap, std::uint64_t took, bool shared = true, std::uint64_t others = 0) {
    const std::uint64_t entry = now + gap;
    now = entry + took;
    asleep += gap + (shared ? 0 : took) - others;
    return watch.after_block(entry, now, static_cast<double>(kPeriod) / kHz, shared, asleep);
  }
  /// Such blocks one after the other until the workers are sent away: how many there were; 0: `most` of them,
  /// and nobody was.
  int until_found(std::uint64_t took, int most = 2000, std::uint64_t gap = 0) {
    for (int k = 1; k <= most; ++k) {
      if (block(gap, took)) return k;
    }
    return 0;
  }
  /// The same blocks while the workers are away: how many there are until they are back.
  int until_back(std::uint64_t took) {
    int k = 0;
    for (; watch.away() && k < 100'000; ++k) REQUIRE_FALSE(block(0, took));
    return k;
  }
};

}  // namespace

// Claim: the workers are sent away by the block with which the host has fallen 100 ms behind, by late blocks
// alone, and by no earlier one: what counts is by how much each was late, not how long it took. A block in
// time begins the count anew, also one that takes just as long as it plays. A single block that is late by
// that much is enough. Method: blocks of 2.5 ms on a counter of microseconds, one right after the other. If
// they take 5 ms, each is late by 2.5, and the 40th fills the row; if they take 2.625, the 800th does.
TEST_CASE("late watch: a host that is a tenth of a second behind loses its workers",
          "[participation][late]") {
  for (const auto& [took, blocks] : {std::pair{5000, 40}, std::pair{2625, 800}, std::pair{15'000, 8}}) {
    INFO("blocks that take " << took << " us");
    Blocks b;
    CHECK(b.until_found(static_cast<std::uint64_t>(took)) == blocks);
    CHECK(b.watch.away());
    CHECK(b.watch.found_late() == 1);
  }
  for (const std::uint64_t in_time : {kPeriod, std::uint64_t{100}}) {
    INFO("a block of " << in_time << " us between the late ones");
    Blocks b;
    for (int row = 0; row < 4; ++row) {
      for (int k = 0; k < 39; ++k) REQUIRE_FALSE(b.block(0, 5000));
      REQUIRE_FALSE(b.block(0, in_time));
    }
    CHECK_FALSE(b.watch.away());
  }
  Blocks b;
  CHECK_FALSE(b.block(0, kPeriod + 99'999));
  CHECK_FALSE(b.block(0, 100));
  CHECK(b.block(0, kPeriod + 100'000));
}

// Claim: nobody is sent away while the host leaves pauses of 5 ms together in a row, however late its blocks
// are; pauses below 20 us do not count, and a block that no worker could take part in is a pause too. Method:
// blocks of 5 ms, 40 to a row, so that 39 pauses lie in it: 128 us each make 4.99 ms, 129 us make 5.03. Then
// blocks of 2.6 ms, 1,000 to a row, with pauses of 19 and of 20 us. Then late blocks without workers, alone
// and between the others.
TEST_CASE("late watch: with pauses between them late blocks send nobody away", "[participation][late]") {
  CHECK(Blocks{}.until_found(5000, 2000, 128) == 40);
  CHECK(Blocks{}.until_found(5000, 2000, 129) == 0);
  CHECK(Blocks{}.until_found(2600, 20'000, 19) == 1000);
  CHECK(Blocks{}.until_found(2600, 20'000, 20) == 0);
  Blocks alone;
  for (int k = 0; k < 2000; ++k) REQUIRE_FALSE(alone.block(0, 5000, false));
  for (int row = 0; row < 4; ++row) {
    for (int k = 0; k < 39; ++k) REQUIRE_FALSE(alone.block(0, 5000));
    REQUIRE_FALSE(alone.block(0, 5000, false));
  }
  CHECK(alone.until_found(5000) == 40);
}

// Claim: what lies between two blocks is a pause only as far as the workers of the other instances slept in
// it too: a host thread that calls two late instances in turn leaves the machine none, and each of them loses
// its workers. Method: blocks of 3.75 ms, 80 to a row, and between them as long a block of another
// instance's. Its workers are awake for all of it; then they sleep for 63 us of each, which makes 4.98 ms in
// the 79 pauses of a row, and for 64, which makes 5.06; then all the time.
TEST_CASE("late watch: another instance's block is no pause", "[participation][late]") {
  constexpr std::uint64_t kTook = 3750;
  for (const auto& [slept, blocks] : {std::pair{std::uint64_t{0}, 80}, std::pair{std::uint64_t{63}, 80},
                                      std::pair{std::uint64_t{64}, 0}, std::pair{kTook, 0}}) {
    INFO("the other's workers sleep for " << slept << " us of each of its blocks");
    Blocks b;
    int k = 1;
    while (k <= 2000 && !b.block(kTook, kTook, true, kTook - slept)) ++k;
    CHECK((k <= 2000 ? k : 0) == blocks);
  }
}

// Claim: the workers are back after 10 ms the first time, and after twice as long each time that the next row
// is full within a second of their return, up to a second; else after 10 ms again. While they are away
// nothing is found, however late the blocks are, and what they were late by is not held against the next row.
// Method: late blocks for good; then 1.5 s in time, and late ones again; then a single block that fills a row
// a second after the last return, and a microsecond earlier.
TEST_CASE("late watch: the time away doubles while the rows go on, and begins anew after a second",
          "[participation][late]") {
  Blocks b;
  for (const double away_ms : {10.0, 20.0, 40.0, 80.0, 160.0, 320.0, 640.0, 1000.0, 1000.0}) {
    INFO("away for " << away_ms << " ms");
    REQUIRE(b.until_found(5000) == 40);
    CHECK(b.watch.away_s() == away_ms / 1e3);
    CHECK(b.until_back(5000) == static_cast<int>(away_ms / 5.0));
  }
  for (int k = 0; k < 600; ++k) REQUIRE_FALSE(b.block(1000, 1500));
  for (const std::uint64_t early : {std::uint64_t{0}, std::uint64_t{1}}) {
    INFO("the second row is full a second after the return, less " << early << " us");
    REQUIRE(b.until_found(5000) == 40);
    CHECK(b.watch.away_s() == 0.01);
    const std::uint64_t back = b.now + 10'000;
    (void)b.until_back(5000);
    const std::uint64_t took = kPeriod + 100'000;
    REQUIRE(b.block(back + 1'000'000 - early - took - b.now, took));
    CHECK(b.watch.away_s() == (early == 0 ? 0.01 : 0.02));
    (void)b.until_back(5000);
    for (int k = 0; k < 600; ++k) REQUIRE_FALSE(b.block(1000, 1500));
  }
  CHECK(b.watch.found_late() == 13);
}

// Claim: a host that stops for a while begins a new row; so does a counter that begins anew, and it ends the
// time away; without a counter nothing is ever found. Method: 39 late blocks, a minute, and late ones again;
// the same with the counter set back; the counter set back while the workers are away for a second.
TEST_CASE("late watch: a host that stops, a counter that begins anew, none", "[participation][late]") {
  for (const bool set_back : {false, true}) {
    INFO((set_back ? "the counter set back" : "a minute's pause"));
    Blocks b;
    CHECK(b.until_found(5000, 39) == 0);
    if (set_back) b.now = 1000;
    REQUIRE_FALSE(b.block(set_back ? 0 : 60'000'000, 5000));  // the first of a new row
    CHECK(b.until_found(5000) == 39);
  }
  {
    LateRules once;
    once.away_s = 1.0;
    Blocks b;
    b.watch = LateWatch(kHz, once);
    CHECK(b.until_found(5000) == 40);
    REQUIRE_FALSE(b.block(0, 5000));
    REQUIRE(b.watch.away());
    b.now = 1000;
    REQUIRE_FALSE(b.block(0, 5000));
    CHECK_FALSE(b.watch.away());
    CHECK(b.until_found(5000) == 39);  // that block was the row's first
  }
  LateWatch none;
  std::uint64_t now = 0;
  for (int k = 0; k < 1000; ++k, now += 10'000)
    REQUIRE_FALSE(none.after_block(now, now + 10'000, 2.5e-3, true, now + 10'000));
  CHECK_FALSE(none.away());
  CHECK(none.away_s() == 0.0);
}

// Claim: whatever a host does, the late watch keeps its promises: it sends the workers away only after late
// blocks one after the other that add up to 100 ms with less than 5 ms of pauses between them; it lets no
// such row come to 200 ms; and it lets the workers back with the first block that ends after their time away.
// (Not to 100: where the pauses come to 5 ms the count begins anew, and what came before is forgotten.)
// Method: two thousand stretches of blocks of one kind each (in time, late, late and in time by turns, with
// a very long one now and then), with pauses, without, or with the blocks of another instance between them,
// some with single blocks that have no worker. Behind each block a look back over the list of all of them.
TEST_CASE("late watch: a random life, against its promises", "[participation][late][fuzz]") {
  struct Block {
    std::uint64_t took;
    std::uint64_t rest;  ///< the pause before it, or in it if it has no worker, as it counts
    bool shared;
  };
  std::mt19937_64 rng(20261226);
  const auto pick = [&rng](std::uint64_t from, std::uint64_t to) { return from + rng() % (to - from + 1); };
  Blocks b;
  std::vector<Block> past;  // since the workers were last away
  /// By how much the host fell behind in the late blocks at the list's end that have less than 5 ms of pauses
  /// between them.
  const auto behind = [&past] {
    std::uint64_t late = 0;
    std::uint64_t rested = 0;
    for (auto p = past.rbegin(); p != past.rend() && p->took > kPeriod && rested < 5000; ++p) {
      if (p->shared) late += p->took - kPeriod;
      rested += p->rest;
    }
    return late;
  };
  std::uint64_t away_from = 0;
  std::uint64_t away_blocks = 0;
  std::uint64_t longest_row = 0;
  std::uint64_t found_beside = 0;  // full rows with another instance's blocks between
  for (int stretch = 0; stretch < 2000; ++stretch) {
    const int kind = static_cast<int>(rng() % 4);
    const auto between =
        rng() % 4;  // the blocks: 0 pauses, 1 another instance's blocks, else next to nothing
    const bool some_alone = rng() % 2 == 0;
    const int length = 1 + static_cast<int>(rng() % 300);
    for (int k = 0; k < length; ++k) {
      const std::uint64_t took = kind == 0         ? pick(100, 2500)
                                 : kind == 1       ? pick(2501, 9000)
                                 : kind == 2       ? pick(200, 5000)
                                 : rng() % 50 == 0 ? pick(50'000, 200'000)
                                                   : pick(1000, 3000);
      const std::uint64_t gap = between == 0 ? pick(10, 300) : between == 1 ? pick(500, 4000) : rng() % 30;
      const std::uint64_t others = between == 1 ? gap - rng() % 100 : 0;
      const bool shared = !some_alone || rng() % 10 != 0;
      const bool away = b.watch.away();
      const bool found = b.block(gap, took, shared, others);
      if (away) {
        ++away_blocks;
        REQUIRE_FALSE(found);
        const auto time = static_cast<std::uint64_t>(b.watch.away_s() * kHz + 0.5);
        REQUIRE((time >= 10'000 && time <= 1'000'000));
        REQUIRE(b.watch.away() == (b.now - away_from < time));
        past.clear();
        continue;
      }
      const std::uint64_t alone = shared ? 0 : took;
      past.push_back({took, std::min((gap >= 20 ? gap : 0) + alone, gap + alone - others), shared});
      const std::uint64_t row = behind();
      REQUIRE(b.watch.away() == found);
      if (found) {
        REQUIRE(row >= 100'000);
        away_from = b.now;
        if (between == 1) ++found_beside;
      } else {
        REQUIRE(row < 200'000);
        longest_row = std::max(longest_row, row);
      }
    }
  }
  WARN("the late watch's random life: " << b.watch.found_late() << " full rows, " << found_beside
                                        << " of them with another instance's blocks between, " << away_blocks
                                        << " blocks while away, the longest row that was let go "
                                        << static_cast<double>(longest_row) / 1e3 << " ms");
  CHECK(b.watch.found_late() > 100);
  CHECK(found_beside > 20);
  CHECK(away_blocks > 1000);
}

// Claim: the table of late_watch.hpp's overview: what the two rules together make of blocks that are late for
// good and leave no pause, one instance's or two in turn. Method: the blocks of 30 s, which take so many
// times as long as they play with the workers and three times as long without; the workers' share of the time
// from the tenth second on, their longest stretch, and when they were first sent away for a second.
TEST_CASE("late for good: the workers' share of the time, and their longest stretch",
          "[participation][late]") {
  struct Load {
    double takes;       ///< a block with workers, in periods
    std::size_t count;  ///< the instances that the host calls in turn
    double share;       ///< of the time, with workers: the table's
    double longest_s;   ///< and without a pause, but for a block of each
    double after_s;     ///< until the workers are away for a second at a time; 0: never
  };
  for (const Load load : {Load{1.05, 1, 1000.0 / 1010.0, 1.0, 0.0}, Load{1.5, 1, 300.0 / 1300.0, 0.3, 3.7},
                          Load{6.0, 1, 120.0 / 1120.0, 0.12, 2.4}, Load{1.5, 2, 600.0 / 1600.0, 0.6, 6.2}}) {
    INFO(load.count << " instances, blocks that take " << load.takes << " times as long as they play");
    InTurn t;
    std::vector<LateWatch> watches(load.count, LateWatch(kHz));
    const auto with_took = static_cast<std::uint64_t>(load.takes * static_cast<double>(kPeriod));
    std::uint64_t worked = 0;   // from the tenth second on
    std::uint64_t stretch = 0;  // the one that lasts
    std::uint64_t longest = 0;
    std::uint64_t at_most = 0;  // since when a watch sends its workers away for a second
    while (t.now - kStart < 30'000'000) {
      for (LateWatch& watch : watches) {
        const std::uint64_t entry = t.now;
        const bool with = !watch.away() && !t.common.due(entry);
        if (with) t.common.enter(entry);
        t.now += with ? with_took : 3 * with_took;
        if (with) t.common.leave(t.now);
        (void)watch.after_block(entry, t.now, static_cast<double>(kPeriod) / kHz, with,
                                t.common.asleep(t.now));
        stretch = with ? stretch + with_took : 0;
        longest = std::max(longest, stretch);
        if (with && entry - kStart >= 10'000'000) worked += with_took;
        if (at_most == 0 && watch.away_s() == 1.0) at_most = t.now - kStart;
      }
    }
    const double share = static_cast<double>(worked) / 20e6;
    const double longest_s = static_cast<double>(longest) / kHz;
    const double after_s = static_cast<double>(at_most) / kHz;
    INFO("with workers for " << 100.0 * share << "% of the time, for " << 1e3 * longest_s
                             << " ms at a stretch, away for a second at a time after " << after_s << " s");
    CHECK(std::abs(share - load.share) < 0.02);
    CHECK(longest_s >= load.longest_s);
    CHECK(longest_s < load.longest_s + static_cast<double>(load.count * with_took) / kHz);
    CHECK(std::abs(after_s - load.after_s) < 0.05);
  }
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
