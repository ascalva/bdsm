#pragma once
// -- Pools / Participation: the front end's decisions after each block of the real-time pool ----------------
// OBJECT:    StallDetector, which drops the participant cap to 1 for a while when participant 0 waited too
//            long on a unit another participant had claimed (ADR-0003 5.2's stall), restores it by a probe
//            and backs off on repeats; AdaptiveCap, which lowers the cap by one when admitted workers are
//            absent or late in too many blocks, and tries a step up again later, backing off on repeats
//            (5.4); and the provisional values both use (StallRules, AdaptiveRules). Plain logic on a
//            block's statistics (block_pool.hpp's BlockStats), driven by tests without a plugin.
// INVARIANT: neither ever raises the cap above the ceiling a caller passes, nor lowers it below 1; a block
//            at P = 1 (or one that admitted no worker) is no evidence for either; the stall detector fires
//            only on participant 0's longest sample-scope wait or its job-scope excess, never on the total;
//            the adaptive cap counts only admitted workers that were absent or late, never rests, budget
//            exclusions, heavy work or workers still at work for an earlier block; blocks with fewer
//            participants than the last firing's (or fall's) use up neither rule's backoff; every decision
//            changes who runs, never what is computed (the pool's exactness: the same bits at every cap);
//            every member is nonblocking and allocates nothing (the front end calls them on the audio
//            thread, after end_block).
// ENFORCED:  test: test_participation.cpp's cases on synthetic statistics (each rule's threshold at both
//            sides, the hold and its probe, the doubling at its last block and past it, its ceiling, the
//            reset after clean blocks; the window of evidence, the step down and the step up with its
//            backoff; blocks that are no evidence; both backoffs under a load that alternates light and
//            heavy blocks) and test_realtime_pool.cpp's cases that drive both from a real pool's blocks (a
//            held unit fires the detector, a slow but progressing one does not; absent and late workers
//            lower the cap, rests, budget exclusions and work that outlasts its block do not; the twin's
//            bits while they move the cap); static: every member BDSM_NONBLOCKING, compiled inside a
//            nonblocking function by pools/header_check.cpp under -Werror=function-effects (clang 20+).
// SEE:       ADR-0003 5.2 (the stall detector), 5.4 (late and absent workers, the adaptation) and 5.2's P6
//            note of 2026-12-20, item (k) (the measure, the evidence, the backoff); the P6 plan's question
//            11(b) (provisional values, re-tuned from the sessions of record and at A9); timed_spin.hpp
//            (participant 0's waits); block_pool.hpp (BlockStats, the joins and absences).
//
// What the front end decides after each block, and why here. The plugin's real-time pool runs its
// workers by pure spinning, so a worker the system takes off its core costs the audio thread the time it
// waits (ADR-0003 5.2, 5.4). Two rules watch for that from each block's statistics and lower the
// participant cap the front end asks for next: the stall detector (a worker that held a unit too long)
// and the adaptive cap (workers that came late or not at all). Both are JUCE-free logic, kept beside the
// pool so tests drive them with synthetic statistics and with a real pool's blocks; the front end (P6.5)
// calls after_block after each end_block and takes cap() as the ceiling of the next block's P. They act
// on the real-time pool only: the offline pool has no deadline and runs every block at its count, as
// bdsmrender does (5.7), and the test mode counts but never acts (the P6 plan's question 5). Every value
// here is provisional (question 11(b)): every firing is reported, and they are re-tuned from the
// measurements of record and at A9 in Live. They never change the bits.
//
// The stall detector (5.2; item (k)). A block fires it when participant 0's longest single sample-scope
// wait, or its largest job-scope excess (timed_spin.hpp), exceeded the threshold
//
//   threshold = max(25% of the period, 250 us)
//
// never the total, which counts a slow but progressing unit like a descheduled holder. The worst
// per-sample synchronization measured in 20 s without a stall was 35-65 us, and the stalls the detector
// exists for were 255-657 us per sample (the P6 plan's read-p3 5.1-5.2). On a firing the cap drops to 1
// for a hold of `hold` blocks, after which it is restored, and the next test block (below) is the probe.
// Blocks at P = 1 carry no evidence (nothing waits in them), so without the probe the cap would never
// learn whether the cause has passed. A firing within the first 64 test blocks after a restore doubles the
// hold, up to 16,384 blocks (about 44 s at 128 samples and 48 kHz), and 4,096 clean test blocks reset it to
// 64: without the doubling, a worker the system keeps descheduled would swing the cap about every 65
// blocks.
//
//   state              cap()      after a block
//   held (k left)      1          k - 1; at 0 restored, the count of test blocks started
//   restored           ceiling    an evidence block that fires: held for `hold` (doubled first if it is
//                                 among the first 64 test blocks); a clean test block: one more toward
//                                 the reset
//
// What a test block is. Threads on demand choose P below the cap in light blocks (the front end, P6.5), so
// after a restore most blocks may have fewer participants than the block that fired, and they say nothing
// of its cause: a worker descheduled at P = 4 is not in a block at P = 2. A test block is an evidence block
// with at least the participants of the block that fired last. Were every block counted, as the P6 plan
// words it ("a firing within 64 blocks of a restore"), a light stretch would use up the 64 after most
// restores, few firings would be repeats, and the hold would stay short: in a simulated load of 100 light
// blocks for every 20 heavy ones, each of which stalls, that count let the detector fire 1,670 times in a
// million blocks, its hold never past 512, against 69 times when every block was heavy (P6.2's check). With
// test blocks counted it fires 68 times in either load. A firing with fewer participants than the last
// one's is another stall, not a repeat: it keeps the hold, and its participants are the ones to test from
// then on.
//
// The adaptive cap (5.4; item (k)). Evidence comes only from blocks that admitted a worker and lasted at
// least the late threshold,
//
//   late threshold = max(100 us, 10% of the period)
//
// since in a shorter block a worker on time could not have joined. In such a block an admitted worker
// is absent if it neither joined nor rested by end_block, and late if it joined more than the late
// threshold after the block's start (measured: a join's p50 11 us, its maximum 24-27 us). Rests and
// workers the budget did not admit are neither: the pool counts them apart. Nor is a worker that is still
// at work for an earlier block, in a job that goes ahead of the caller: its join counts from when it came out
// of there, and if it does not come out before the block ends it is not absent (block_pool.hpp, "Still at
// work"). Otherwise a full piano whose work fills nine tenths of the time would lose its sixth thread for
// being busy, and with five it falls behind for good (seen on 2026-12-30). A block with an absent or late
// worker is a bad block; 8 bad blocks in the last 64 evidence blocks lower the cap by one (never below 1) and
// clear the window. After a wait of `retry` more blocks (256 at first) one step up is tried; if the cap falls
// again within the first 64 test blocks after that step, the wait doubles, up to 16,384. A test block here is
// an evidence block with at least the participants of the block that lowered the cap last, for the stall
// detector's reason: only such a block puts the raised cap to the test. Once no step down is left, 4,096 test
// blocks without a fall reset the wait to 256; while one is left the wait keeps its length, since it guards a
// cap that has not been tried again yet.
//
// The wait itself counts evidence blocks and blocks of one: at a cap of 1 every block is a block of one,
// which gives no evidence, so a wait that counted evidence alone, as the P6 plan words it, would never end
// there, and the pool would stay at one participant for good. The cap is never lowered because the work is
// heavy: a heavy but balanced block has every worker on time and fires nothing.
//
// Not here: the measurements (timed_spin.hpp, block_pool.hpp's end_block); threads on demand and the
// thread preference, which choose P below these ceilings (the front end, P6.5); the budget
// (block_pool.hpp's ProcessBudget, reserved in begin_block).

#include <algorithm>
#include <bit>
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"

namespace bdsm::pools {

// ===========================================================================================================
// The provisional values
// ===========================================================================================================

/// The stall detector's values (the overview; provisional, the P6 plan's question 11(b)).
struct StallRules {
  double share = 0.25;               ///< the threshold's share of the period
  double floor_s = 250e-6;           ///< the threshold's floor: 250 us
  std::uint32_t hold = 64;           ///< blocks at a cap of 1 after a firing, at first
  std::uint32_t max_hold = 16384;    ///< the most a hold doubles to
  std::uint32_t repeat_within = 64;  ///< a firing among this many test blocks after a restore: a repeat
  std::uint32_t reset_after = 4096;  ///< clean test blocks since the restore that reset the hold
};

/// The adaptive cap's values (the overview; provisional, the P6 plan's question 11(b)).
struct AdaptiveRules {
  double late_share = 0.10;          ///< the late threshold's share of the period
  double late_floor_s = 100e-6;      ///< the late threshold's floor: 100 us
  std::uint32_t window = 64;         ///< the evidence blocks looked back on (at most 64)
  std::uint32_t bad_to_lower = 8;    ///< bad blocks in the window that lower the cap by one
  std::uint32_t retry = 256;         ///< the wait after a fall before one step up is tried, at first, blocks
  std::uint32_t max_retry = 16384;   ///< the most the wait doubles to
  std::uint32_t repeat_within = 64;  ///< a fall among this many test blocks after a step up: a repeat
  std::uint32_t reset_after = 4096;  ///< test blocks at the ceiling, without a fall, that reset the wait
};

/// A block is evidence for the pool's rules: it ran at P > 1 and admitted a worker (a block of one, or
/// one that admitted none, has nothing to wait on and no worker to be late).
[[nodiscard]] constexpr bool admitted_workers(const BlockStats& s) noexcept {
  return s.participants > 1 && s.admitted > 0;
}

/// One more in `n`, which stays at its largest value: a count of test blocks that wrapped would make an old
/// restore or step up look like a recent one.
constexpr void count_test_block(std::uint32_t& n) noexcept {
  if (n != ~std::uint32_t{0}) ++n;
}

// ===========================================================================================================
// StallDetector
// ===========================================================================================================

/// The stall detector (the overview): after_block once per block, cap() for the next. One per real-time
/// pool, on the caller's thread (the audio thread). A plain object: copy it to save its state.
class StallDetector {
 public:
  /// A detector with `rules` (the overview's values by default).
  explicit StallDetector(const StallRules& rules = StallRules{}) noexcept
      : rules_(rules), hold_(std::max<std::uint32_t>(rules.hold, 1)) {}

  /// The threshold for a block of `period_s` seconds: max(share x period, floor).
  [[nodiscard]] double threshold_s(double period_s) const noexcept BDSM_NONBLOCKING {
    return std::max(rules_.share * period_s, rules_.floor_s);
  }

  /// The block just ended (its statistics `s`, its period `period_s`): counts down a hold, or, at the
  /// restored cap, fires on an evidence block whose participant 0 waited past the threshold. Returns
  /// whether it fired.
  bool after_block(const BlockStats& s, double period_s) noexcept BDSM_NONBLOCKING {
    ++blocks_;
    // 1. Held: the cap is 1 until the hold runs out (every block counts: the hold is time, not evidence).
    if (left_ > 0) {
      if (--left_ == 0) tested_ = 0;
      return false;
    }
    // 2. Restored: only a block with a worker in it is evidence, and of those only one with at least the
    //    last firing's participants puts the restored cap to the test (the overview).
    if (!admitted_workers(s)) return false;
    const bool tests = s.participants >= fired_at_;
    if (tests) count_test_block(tested_);
    const double limit = threshold_s(period_s);
    if (s.p0.sample_longest_s > limit || s.p0.job_excess_s > limit) {
      // 3. Fired. After an earlier firing (the cap has then been restored since) and soon, it is a repeat:
      //    the cause has not passed, so the hold doubles.
      if (firings_ > 0 && tests && tested_ <= rules_.repeat_within) {
        hold_ = std::min(hold_ * 2, std::max(rules_.max_hold, rules_.hold));
      }
      fired_at_ = s.participants;
      left_ = hold_;
      ++firings_;
      return true;
    }
    // 4. Clean: enough test blocks since the restore reset the hold.
    if (tested_ >= rules_.reset_after) hold_ = std::max<std::uint32_t>(rules_.hold, 1);
    return false;
  }

  /// The cap for the next block: 1 while held, `ceiling` otherwise (at least 1).
  [[nodiscard]] int cap(int ceiling) const noexcept BDSM_NONBLOCKING {
    return left_ > 0 ? 1 : std::max(ceiling, 1);
  }

  /// The detector holds the cap at 1 now.
  [[nodiscard]] bool held() const noexcept BDSM_NONBLOCKING { return left_ > 0; }
  /// The hold a firing gives now (doubled by repeats, reset by clean blocks).
  [[nodiscard]] std::uint32_t hold() const noexcept BDSM_NONBLOCKING { return hold_; }
  /// Blocks left in the current hold (0: restored).
  [[nodiscard]] std::uint32_t left() const noexcept BDSM_NONBLOCKING { return left_; }
  /// Firings so far (each reported by the front end).
  [[nodiscard]] std::uint64_t firings() const noexcept BDSM_NONBLOCKING { return firings_; }
  /// Blocks seen so far.
  [[nodiscard]] std::uint64_t blocks() const noexcept BDSM_NONBLOCKING { return blocks_; }

 private:
  StallRules rules_;           ///< the values
  std::uint32_t hold_;         ///< the hold the next firing gives
  std::uint32_t left_ = 0;     ///< blocks left in the hold (0: restored)
  std::uint32_t tested_ = 0;   ///< test blocks since the last restore (or the start)
  int fired_at_ = 0;           ///< the participants of the block that fired last (0: none has)
  std::uint64_t firings_ = 0;  ///< firings so far
  std::uint64_t blocks_ = 0;   ///< blocks so far
};

// ===========================================================================================================
// AdaptiveCap
// ===========================================================================================================

/// The adaptive cap (the overview): after_block once per block, cap(ceiling) for the next. One per
/// real-time pool, on the caller's thread. A plain object.
class AdaptiveCap {
 public:
  /// The cap's rules (the overview's values by default; the window clamped into 1 .. 64).
  explicit AdaptiveCap(const AdaptiveRules& rules = AdaptiveRules{}) noexcept
      : rules_(rules), retry_(std::max<std::uint32_t>(rules.retry, 1)) {
    rules_.window = std::clamp<std::uint32_t>(rules_.window, 1, 64);
  }

  /// The late threshold for a block of `period_s` seconds: max(late share x period, floor).
  [[nodiscard]] double late_s(double period_s) const noexcept BDSM_NONBLOCKING {
    return std::max(rules_.late_share * period_s, rules_.late_floor_s);
  }

  /// A bad block: an admitted worker absent, or one that took longer than the late threshold to join. False
  /// for a block that is no evidence (admitted none, too short, or without the counter's stamps).
  [[nodiscard]] bool bad(const BlockStats& s, double period_s) const noexcept BDSM_NONBLOCKING {
    if (!evidence(s, period_s)) return false;
    return s.absent > 0 || s.last_join_s > late_s(period_s);
  }

  /// An evidence block: it admitted a worker, carries the counter's stamps, and lasted the late threshold.
  [[nodiscard]] bool evidence(const BlockStats& s, double period_s) const noexcept BDSM_NONBLOCKING {
    return admitted_workers(s) && s.timed && s.duration_s >= late_s(period_s);
  }

  /// The block just ended: an evidence block goes into the window, and 8 bad ones in it lower the cap; an
  /// evidence block or a block of one counts toward the wait, after which a step up is tried (the
  /// overview). Returns -1 if it lowered the cap, +1 if it raised it, 0 otherwise.
  int after_block(const BlockStats& s, double period_s) noexcept BDSM_NONBLOCKING {
    const bool is_evidence = evidence(s, period_s);
    if (is_evidence) {
      ++evidence_;
      // 1. A test block: at least the participants of the block that lowered the cap last (the overview).
      const bool tests = s.participants >= fell_at_;
      if (tests) count_test_block(tested_);
      // 2. The window: the last `window` evidence blocks, one bit each.
      const bool is_bad = s.absent > 0 || s.last_join_s > late_s(period_s);
      window_ = (window_ << 1U) | (is_bad ? 1U : 0U);
      if (rules_.window < 64) window_ &= (std::uint64_t{1} << rules_.window) - 1;
      // 3. Too many bad blocks: one step down, the window cleared; a fall soon after a step up doubles
      //    the wait before the next.
      if (static_cast<std::uint32_t>(std::popcount(window_)) >= rules_.bad_to_lower) {
        if (stepped_up_ && tests && tested_ <= rules_.repeat_within) {
          retry_ = std::min(retry_ * 2, std::max(rules_.max_retry, rules_.retry));
        }
        fell_at_ = s.participants;
        ++down_;
        ++lowered_;
        window_ = 0;
        tested_ = 0;
        waited_ = 0;
        stepped_up_ = false;
        return -1;
      }
      // 4. Long at the ceiling without a fall: the wait resets. With a step still down it keeps its
      //    length: it guards the caps not tried again yet.
      if (stepped_up_ && down_ == 0 && tested_ >= rules_.reset_after)
        retry_ = std::max<std::uint32_t>(rules_.retry, 1);
    }
    // 5. Lowered: the wait, in evidence blocks and blocks of one (at a cap of 1 there are no others), then
    //    one step up is tried.
    if (down_ == 0 || (!is_evidence && s.participants != 1)) return 0;
    if (++waited_ < retry_) return 0;
    --down_;
    ++raised_;
    tested_ = 0;
    waited_ = 0;
    stepped_up_ = true;
    return 1;
  }

  /// The cap for the next block: `ceiling` less the steps down, at least 1.
  [[nodiscard]] int cap(int ceiling) const noexcept BDSM_NONBLOCKING {
    return std::max(1, ceiling - static_cast<int>(std::min<std::uint32_t>(down_, 64)));
  }

  /// Steps below the ceiling now.
  [[nodiscard]] std::uint32_t down() const noexcept BDSM_NONBLOCKING { return down_; }
  /// The wait after a fall before a step up, now: evidence blocks and blocks of one.
  [[nodiscard]] std::uint32_t retry() const noexcept BDSM_NONBLOCKING { return retry_; }
  /// Bad blocks in the window now.
  [[nodiscard]] int bad_in_window() const noexcept BDSM_NONBLOCKING { return std::popcount(window_); }
  /// Times it lowered and raised the cap (each reported by the front end).
  [[nodiscard]] std::uint64_t lowered() const noexcept BDSM_NONBLOCKING { return lowered_; }
  [[nodiscard]] std::uint64_t raised() const noexcept BDSM_NONBLOCKING { return raised_; }
  /// Evidence blocks so far.
  [[nodiscard]] std::uint64_t evidence_blocks() const noexcept BDSM_NONBLOCKING { return evidence_; }

 private:
  AdaptiveRules rules_;         ///< the values (window clamped)
  std::uint32_t retry_;         ///< the wait after a fall, in blocks (evidence, or of one)
  std::uint64_t window_ = 0;    ///< the last evidence blocks, newest in bit 0: 1 bad
  std::uint32_t down_ = 0;      ///< steps below the ceiling
  std::uint32_t tested_ = 0;    ///< test blocks since the last step (down or up)
  int fell_at_ = 0;             ///< the participants of the block that lowered the cap last (0: none has)
  std::uint32_t waited_ = 0;    ///< blocks counted toward the next step up since the last step
  bool stepped_up_ = false;     ///< the last step was up (a fall soon after it backs off)
  std::uint64_t lowered_ = 0;   ///< steps down so far
  std::uint64_t raised_ = 0;    ///< steps up so far
  std::uint64_t evidence_ = 0;  ///< evidence blocks so far
};

}  // namespace bdsm::pools
