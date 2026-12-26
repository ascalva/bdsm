#pragma once
// -- Pools / Late watch: when real-time workers must go, for the sake of the machine ----------------------
// OBJECT:    LateWatch, which looks at the times of a front end's blocks and says when all its real-time
//            workers are to stay asleep for a while: after a tenth of a second of blocks that were all late,
//            and once in a second in which the workers had no pause; and the provisional values it goes by
//            (LateRules). Plain logic on three numbers a block, driven by tests without a thread.
// INVARIANT: of blocks that are all late the workers never see more than late_s, and two blocks, before
//            they are sent away; without any pause they work for work_s, and two blocks, at most, and
//            never for twice that with less than pause_s of pauses in it; nobody is sent away while blocks
//            are in time and leave the workers that much pause; the time away ends by itself, so that a
//            disturbance that has passed costs no more than a moment; a block without workers is never
//            held against them; the watch decides who runs, never what is computed; every member is
//            nonblocking and allocates nothing (the audio thread calls them); without a counter (a rate of
//            0) it finds nothing.
// ENFORCED:  test: test_participation.cpp's "late watch: ..." cases, on made-up times (the row on either
//            side of its length, what ends it, the time away and its doubling, the second without a pause,
//            blocks in slices, blocks without workers, a host that stops, no counter; a random life
//            against the clauses above); test_worker_pool.cpp's, in a plug-in instance's pool; static:
//            every member BDSM_NONBLOCKING, compiled inside a nonblocking function by
//            pools/header_check.cpp under -Werror=function-effects (clang 20+).
// SEE:       thread_class.hpp (what spinning real-time threads did to a Mac on 26 December 2026);
//            block_pool.hpp, "A block that is far too late" (the other half: what a worker does by itself
//            inside a block that does not end); participation.hpp (the stall detector and the adaptive cap,
//            which look after the sound and not after the machine); worker_pool.hpp (the front end that
//            asks).
//
// What this is for. A real-time worker spins while a block runs and sleeps between blocks. That is safe only
// because there is a "between". A block that is late has none after it: the host calls again at once. If
// everything is late, for whatever reason, the workers then hold their cores at the highest priority without
// a pause, and the threads of the kernel that could mend the reason may be the very ones that get no core
// (thread_class.hpp tells how a Mac stopped by it). macOS has a protection against real-time threads that
// compute for a second without sleeping. It does not work on these: they sleep for a moment in every tenth of
// a second (block_pool.hpp's rest rule), so that the protection does not take them for runaways while they
// play as they should. So whoever starts such threads has to look after them, and this is where that is done.
//
// Two findings, each at the end of a block of the host's:
//
//   finding     when                                      what the front end does
//   too late    blocks that each took longer than they    all workers stay asleep: 10 ms at first (away_s),
//               play, one after the other, late for       twice as long each time that the finding comes
//               100 ms by now (late_s)                    again within a second of their return, up to a
//                                                         second (most_away_s)
//   no pause    a second (work_s) in which the gaps       all workers stay asleep for 10 ms (away_s)
//               between the blocks came to less than
//               5 ms (pause_s) in all
//
// While the workers are away the audio thread plays alone (P = 1, no block of the pool's is opened), with the
// same samples as ever, only later. That it is late then is no wonder and is not looked at.
//
// Why the row, and why it is so strict. A single late block is a crackle, and four threads are the best
// remedy against the next one. Only when none has been in time for a tenth of a second is the sound gone
// anyway, and then the workers' cores are better spent on whatever else the machine needs. A block in time
// ends the row. So a host that cuts its buffer into slices, a heavy one among light ones, gives no false
// alarm. The row's length is the late blocks' own time (the first one's from when it should have ended). The
// host's time between them does not count: it may have stopped for a minute.
//
// Why the second finding. What the row leaves out for that host can still be a machine without a pause:
// slices late and in time by turns, and the sum of them late for good. The gaps tell. A gap below 50 us
// (least_pause_s) does not count, because a worker needs a good part of it to go to sleep and to come back. A
// block that no worker was in counts as a gap for them from its beginning to its end. As soon as the gaps
// have made 5 ms together the second begins anew. So if there is a little pause, and it comes at the wrong
// moment, two seconds may pass before the workers have had their 5 ms; that is soon enough.
//
// Why the time away is short at first and then doubles. After a disturbance that has passed (another program
// had the cores for a moment) the best is to go on as before, and quickly: one thread cannot play a heavy
// passage, so whoever waited until it was in time again might wait for the end of the piece. If the
// disturbance has not passed the workers come back for a tenth of a second at most before the row finds them
// again, and from the eighth time on they are away for ten times as long as they are there.
//
//   the worst case        the workers' share of the time       the longest stretch without a pause
//   all late, for good    100 of 110 ms, 100 of 120, ...,      100 ms and two blocks
//                         100 of 1100 ms from some 2 s on
//   never a pause         1000 of 1010 ms                      1 s and two blocks
//
// What it cannot see. It is one instance's: two of them that are each in time and together late leave gaps in
// each other's sight. A gap is the audio thread's: workers that compute ahead (engine.hpp) may use it for
// that. If they are never done, the audio thread comes to wait for them, and then its blocks are late and in
// a row. A host that computes ahead itself, or renders to a file and does not say so, gets slower where a row
// is found and loses no sample. The blocks that do not end at all are not its business but the workers' own
// (block_pool.hpp): it is asked only after a block.
//
// Not here: the clock (the caller reads the counter, timed_spin.hpp's counter_now); what "away" means for the
// caps (worker_pool.hpp).

#include <algorithm>
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/pools/timed_spin.hpp"

namespace bdsm::pools {

/// The late watch's values (the overview's table; provisional, as the other rules' of participation.hpp), all
/// in seconds.
struct LateRules {
  double late_s = 0.1;           ///< late in a row for this long: the workers go
  double away_s = 0.01;          ///< for this long the first time, and at every second without a pause
  double most_away_s = 1.0;      ///< the most that the time away doubles to
  double again_within_s = 1.0;   ///< a row found so soon after the workers' return: the time away doubles
  double work_s = 1.0;           ///< in every stretch of this length
  double pause_s = 5e-3;         ///< the workers need pauses of this much together
  double least_pause_s = 50e-6;  ///< and a gap between two blocks counts only from this length on
};

/// The late watch (the overview): after_block() once per block of the host's, away() before the next. One per
/// instance, on the audio thread. A plain object: a new one for a new start.
class LateWatch {
 public:
  /// What a block brought to light.
  enum class Finding : std::uint8_t {
    none,      ///< nothing: the workers stay as they are
    too_late,  ///< late_s of nothing but late blocks: the workers are away from now on
    no_pause,  ///< work_s without pauses: likewise, for a moment
  };

  /// A watch whose times are ticks of a counter that makes `hz` of them a second (counter_info()); 0: there
  /// is none, and the watch finds nothing.
  explicit LateWatch(double hz = 0.0, const LateRules& rules = LateRules{}) noexcept
      : hz_(hz > 0.0 ? hz : 0.0),
        late_(ticks(rules.late_s)),
        first_away_(ticks(rules.away_s)),
        most_away_(std::max(ticks(rules.most_away_s), first_away_)),
        again_within_(ticks(rules.again_within_s)),
        work_(ticks(rules.work_s)),
        pause_(ticks(rules.pause_s)),
        least_pause_(ticks(rules.least_pause_s)) {}

  /// A block of the host's is over. It began at `entry` and ended at `end` on the counter and plays for
  /// `period_s`; `shared`: a worker could take part in some of it (else they slept through it all).
  Finding after_block(std::uint64_t entry, std::uint64_t end, double period_s,
                      bool shared) noexcept BDSM_NONBLOCKING {
    if (hz_ == 0.0) return Finding::none;
    // 1. The gap before the block: the host's time, in which the workers sleep. Before the first block there
    //    was nothing but gap.
    const std::uint64_t gap = begun_ ? ticks_between(last_end_, entry) : pause_;
    begun_ = true;
    last_end_ = end;
    // 2. The workers are away: until their time is over nothing is judged, and then all of it anew.
    if (away_) {
      if (ticks_between(sent_, end) < away_for_) return Finding::none;
      away_ = false;
      late_for_ = 0;
      begin_stretch(end);
      return Finding::none;
    }
    // 3. Their pauses: enough of them, and the stretch of work begins anew.
    if (gap >= least_pause_) rested_ += gap;
    if (!shared) rested_ += ticks_between(entry, end);
    if (rested_ >= pause_) begin_stretch(end);
    // 4. The row: a block in time ends it. A late one that had workers begins it, from when it should have
    //    ended, or makes it longer by all that it took.
    const std::uint64_t took = ticks_between(entry, end);
    const std::uint64_t may = ticks(period_s);
    if (took <= may) {
      late_for_ = 0;
    } else if (shared) {
      late_for_ += late_for_ > 0 ? took : took - may;
      if (late_for_ >= late_) {
        const bool again = found_late_ > 0 && ticks_between(back_, end) < again_within_;
        away_after_row_ = again ? std::min(2 * away_after_row_, most_away_) : first_away_;
        back_ = end + away_after_row_;
        ++found_late_;
        send_away(end, away_after_row_);
        return Finding::too_late;
      }
    }
    // 5. A stretch of work as long as may be, without the pauses it needs.
    if (ticks_between(stretch_since_, end) >= work_) {
      ++found_no_pause_;
      send_away(end, first_away_);
      return Finding::no_pause;
    }
    return Finding::none;
  }

  /// The next block is to have no worker, of any group.
  [[nodiscard]] bool away() const noexcept BDSM_NONBLOCKING { return away_; }
  /// How long the last row sent them away for [s]; 0: there was none.
  [[nodiscard]] double away_s() const noexcept BDSM_NONBLOCKING {
    return hz_ > 0.0 ? static_cast<double>(away_after_row_) / hz_ : 0.0;
  }
  /// How often the blocks were found late for good.
  [[nodiscard]] std::uint64_t found_late() const noexcept BDSM_NONBLOCKING { return found_late_; }
  /// How often they were found to leave too few pauses.
  [[nodiscard]] std::uint64_t found_no_pause() const noexcept BDSM_NONBLOCKING { return found_no_pause_; }

 private:
  /// `seconds` on the counter, to the next tick below; 0 for a negative time or none (NaN).
  [[nodiscard]] std::uint64_t ticks(double seconds) const noexcept BDSM_NONBLOCKING {
    const double t = seconds * hz_;
    return t > 0.0 ? static_cast<std::uint64_t>(t) : 0;
  }
  /// The workers go at `now`, for `time` ticks.
  void send_away(std::uint64_t now, std::uint64_t time) noexcept BDSM_NONBLOCKING {
    away_ = true;
    sent_ = now;
    away_for_ = time;
  }
  /// A new stretch of work begins at `now`, without a pause so far.
  void begin_stretch(std::uint64_t now) noexcept BDSM_NONBLOCKING {
    stretch_since_ = now;
    rested_ = 0;
  }

  double hz_;                   ///< the counter's rate; 0: none
  std::uint64_t late_;          ///< the rules' times, in ticks: late_s
  std::uint64_t first_away_;    ///< away_s
  std::uint64_t most_away_;     ///< most_away_s
  std::uint64_t again_within_;  ///< again_within_s
  std::uint64_t work_;          ///< work_s
  std::uint64_t pause_;         ///< pause_s
  std::uint64_t least_pause_;   ///< least_pause_s

  bool begun_ = false;                ///< a block has been seen
  std::uint64_t last_end_ = 0;        ///< the end of the last one
  bool away_ = false;                 ///< the workers are away,
  std::uint64_t sent_ = 0;            ///< since this time
  std::uint64_t away_for_ = 0;        ///< and for this long
  std::uint64_t late_for_ = 0;        ///< the row's length; 0: the last block was in time
  std::uint64_t away_after_row_ = 0;  ///< how long the last full row sent them away for,
  std::uint64_t back_ = 0;            ///< and when that was over
  std::uint64_t stretch_since_ = 0;   ///< the stretch of work since the last pauses were enough
  std::uint64_t rested_ = 0;          ///< the pauses in it
  std::uint64_t found_late_ = 0;      ///< rows found
  std::uint64_t found_no_pause_ = 0;  ///< stretches without a pause found
};

}  // namespace bdsm::pools
