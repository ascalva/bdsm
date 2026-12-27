#pragma once
// -- Pools / Late watch: when real-time workers must go, for the sake of the machine ----------------------
// OBJECT:    CommonPause, one for the process, which sees to it that all its real-time workers sleep at the
//            same time for some milliseconds in every second; LateWatch, one per front end, which sends that
//            front end's workers to sleep for a while when its host has fallen far behind; and the
//            provisional values the two go by (PauseRules, LateRules). Plain logic on the times of blocks,
//            driven by tests without a thread.
// INVARIANT: if every front end asks CommonPause before each block and keeps to the answer, no block of the
//            process begins with workers when they have worked for work_s without any pause in common, nor
//            when they have for twice that, and two blocks, with less than pause_s of them; from then on none
//            has workers until all have slept for rest_s at once, or most_rest_s have passed, and all of it
//            begins anew; nobody is sent to sleep by it as long as the blocks of all front ends together
//            leave pause_s of pauses in every work_s, also when several threads end such a pause at the same
//            moment. A front end's workers are sent away by its LateWatch when its host is late_s behind
//            through blocks of its own that were all late, one after the other, with less than pause_s of
//            pauses in common between them, and at no other time; the time away ends by itself. Both decide
//            who runs, never what is computed; every member is nonblocking and allocates nothing (audio
//            threads call them); CommonPause may be asked by any number of threads at once; without a counter
//            (a rate of 0) neither finds anything, and a counter that begins anew begins them anew.
// ENFORCED:  test: test_participation.cpp's "common pause: ..." and "late watch: ..." cases, on made-up
//            times (both sides of every value, blocks of several front ends side by side and one after the
//            other, a host that stops, a counter that begins anew, no counter; random lives against plain
//            models of the clauses above; CommonPause on four threads, and on three that begin at once, under
//            ThreadSanitizer too);
//            test_worker_pool.cpp's, in plug-in instances' pools; static: every member BDSM_NONBLOCKING,
//            compiled inside a nonblocking function by pools/header_check.cpp under
//            -Werror=function-effects (clang 20+).
// SEE:       thread_class.hpp (what spinning real-time threads did to a Mac on 26 December 2026);
//            block_pool.hpp, "A block that is far too late" (the other half: what a worker does by itself
//            inside a block that does not end); participation.hpp (the stall detector and the adaptive cap,
//            which look after the sound and not after the machine); worker_pool.hpp (the front end that
//            asks).
//
// What this is for. A real-time worker spins while a block runs and sleeps between blocks. That is safe only
// because there is a "between". A host that is late has none: it calls again at once. If it stays late, for
// whatever reason, the workers hold their cores at the highest priority without a pause, and the threads of
// the kernel that could mend the reason may be the very ones that get no core (thread_class.hpp tells how a
// Mac stopped by it). macOS has a protection against real-time threads that compute for a second without
// sleeping. It does not work on these: they sleep for a moment in every tenth of a second (block_pool.hpp's
// rest rule), so that the protection does not take them for runaways while they play as they should. So
// whoever starts such threads has to look after them, and this is where that is done.
//
//                 asked by, and when        finds                           what follows
//   CommonPause   every front end of the    a second (work_s) in which      no worker of the process in any
//                 process, before each of   the workers of the process      block until all have slept for
//                 its blocks                slept at the same time for      10 ms at once (rest_s), or for a
//                                           less than 5 ms (pause_s)        second (most_rest_s)
//   LateWatch     its own front end, after  the host 100 ms behind          none of its own in any block for
//                 each of its host's        (late_s) through late blocks,   10 ms (away_s), and twice as long
//                 blocks                    one after the other, with       each time that it comes again
//                                           less than 5 ms of such pauses   within a second of their return,
//                                           between them                    up to a second (most_away_s)
//
// While the workers are away the audio thread plays alone (P = 1, no block of the pool's is opened), with the
// same samples as ever, only later. That it is late then is no wonder and is not looked at.
//
// Why the pause must be one in common. What the machine needs in trouble is little: a core for some
// milliseconds. A worker's own sleep does not always give it one. Take two instances that one host thread
// calls in turn. The workers of each sleep while the other's block runs, half of the time, and yet there is
// no moment without four spinning threads. So what counts is the time in which no block with workers is open
// anywhere in the process. A pause below 20 us (least_pause_s) does not count, because a worker needs a good
// part of it to go to sleep and to come back. As soon as the pauses have made 5 ms together the second begins
// anew. So if there is a little pause, and it comes at the wrong moment, two seconds may pass before the
// workers have had their 5 ms; that is soon enough. The late watch goes by the same pauses: what lies between
// two blocks of its own is none while another instance's workers spin (asleep(), a clock for just this).
//
// Why lateness alone sends nobody away. A late block is a crackle, and four threads are the best remedy
// against the next one: the audio thread takes two or three times as long by itself, and would make ten lost
// blocks of one. And the machine does not mind late blocks as such. After one the thread of an audio device
// sleeps until the next period begins, which is pause enough. So the workers stay as long as there are
// pauses, and in a small overload without any (a host that computes some way ahead of what is heard has none
// while it catches up) they go for 10 ms in a second. Only a host that is a tenth of a second behind and has
// no pause has lost the sound anyway, but for one that computes further ahead than that. Then more is wrong
// than a heavy chord, and the cores are better spent on whatever else the machine needs. A block in time ends
// the row. So a host that cuts its buffer into slices, a heavy one among light ones, gives no false alarm.
//
// Why the time away is short at first and then doubles. After a disturbance that has passed (another program
// had the cores for a moment) the best is to go on as before, and quickly: whoever waited until one thread
// was in time again might wait for the end of the piece. If the disturbance has not passed, the row fills
// again as soon as the workers are back, and in the end they are away for much longer than they are there.
//
//   blocks late for good, no pause     the workers' share of the time     the longest stretch without a pause
//   a twentieth too long               1000 of 1010 ms                    1 s and a block
//   half too long                      300 of 1300 ms, after 3.7 s        300 ms and a block
//   the same, two instances in turn    600 of 1600 ms, after 6.2 s        600 ms and a block of each
//   six times as long as they play     120 of 1120 ms, after 2.4 s        120 ms and a block
//
// What they cannot see. Other processes, and other binaries in this one: a host that keeps each of its
// plug-ins in a process of its own has a CommonPause in each, and one that loads the same plug-in as VST3 and
// as Audio Unit has two. Workers that compute ahead (engine.hpp) after their block is over, in what counts as
// a pause here: the plan makes only as many as the first group leaves fast cores (plan_for), and if they are
// never done the audio thread comes to wait for them, and then its blocks are late. A host that renders to a
// file and does not say so: it gets slower where something is found, and loses no sample. Whose fault it is:
// if the others leave no pause, an instance that is in time itself loses its workers for the 10 ms as well;
// and where one thread calls several in turn, each of them in time by itself and only all together too slow,
// no late watch finds anything, and the common pause alone acts. The blocks that do not end at all are not
// their business but the workers' own (block_pool.hpp): both are asked only between blocks.
//
// Not here: the clock (the caller reads the counter, timed_spin.hpp's counter_now); what "away" means for the
// caps (worker_pool.hpp).

#include <algorithm>
#include <atomic>
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/pools/timed_spin.hpp"

namespace bdsm::pools {

/// `seconds` on a counter of `hz` ticks a second, to the next tick below; 0 for a negative time or none
/// (NaN).
[[nodiscard]] constexpr std::uint64_t ticks_of(double seconds, double hz) noexcept BDSM_NONBLOCKING {
  const double t = seconds * hz;
  return t > 0.0 ? static_cast<std::uint64_t>(t) : 0;
}

// ===========================================================================================================
// The pause that all workers of a process have in common
// ===========================================================================================================

/// The common pause's values (the overview's table; provisional, as the other rules' of participation.hpp),
/// all in seconds.
struct PauseRules {
  double work_s = 1.0;           ///< in every stretch of this length
  double pause_s = 5e-3;         ///< the workers need common pauses of this much together,
  double least_pause_s = 20e-6;  ///< of which each counts only from this length on;
  double rest_s = 0.01;          ///< else they all sleep until they have for this long at once,
  double most_rest_s = 1.0;      ///< or this long has passed: somebody's block may never end
};

/// The common pause (the overview): due() before a block, then enter() and leave() around it if it is to have
/// workers. One for all front ends of a process (common_pause()); tests make their own. Any number of audio
/// threads may call it at once: every member is a few atomic loads and stores and one read-modify-write at
/// most, no loop, so it never waits.
///
/// Several threads may end the same pause, since a host wakes all of its threads for the same moment. The
/// first one in has yet to write down that the pause was enough when the second already sees it in its block.
/// So enter() says that a new stretch has begun before it lets itself be seen (busy_), and due() looks at
/// that a second time before it sends anybody to sleep.
class CommonPause {
 public:
  /// Times are ticks of a counter that makes `hz` of them a second (counter_info()); 0: there is none, and no
  /// rest is ever due.
  explicit CommonPause(double hz = 0.0, const PauseRules& rules = PauseRules{}) noexcept
      : hz_(hz > 0.0 ? hz : 0.0),
        work_(ticks_of(rules.work_s, hz_)),
        pause_(ticks_of(rules.pause_s, hz_)),
        least_pause_(ticks_of(rules.least_pause_s, hz_)),
        rest_(ticks_of(rules.rest_s, hz_)),
        most_rest_(ticks_of(rules.most_rest_s, hz_)) {}
  CommonPause(const CommonPause&) = delete;
  CommonPause& operator=(const CommonPause&) = delete;

  /// A block that could have workers begins at `now`: it is to have none, because they all have to rest.
  [[nodiscard]] bool due(std::uint64_t now) noexcept BDSM_NONBLOCKING {
    if (hz_ == 0.0) return false;
    // 1. A counter far behind the times noted here has begun anew, as it may while the machine sleeps.
    if (idle_since_.load() > now + work_ || since_.load() > now + work_) {
      idle_since_.store(now);
      begin_stretch(now);
      resting_.store(false);
    }
    // 2. They rest already: until everybody has slept for long enough at once, or it has taken too long. (Or
    //    until another thread has found that it is over, just now: then this block has workers too.)
    if (resting_.load()) {
      const bool slept = busy_.load() == 0 && ticks_between(idle_since_.load(), now) >= rest_;
      const bool over = slept || ticks_between(rest_from_.load(), now) >= most_rest_;
      if (!over) return resting_.load();
      begin_stretch(now);
      resting_.store(false);
      return false;
    }
    // 3. The stretch is over without the pauses it needs, the one that may just be ending among them. If that
    //    one has ended meanwhile, on another thread, and was enough, the stretch is a new one by now.
    if (ticks_between(since_.load(), now) < work_) return false;
    if (enough(now) || ticks_between(since_.load(), now) < work_) return false;
    rest_from_.store(now);
    if (!resting_.exchange(true)) rests_.fetch_add(1);
    return true;
  }

  /// The block has workers, from `now` on. The first one in ends the pause, and is alone in counting it: the
  /// next first one comes only after this one has left.
  void enter(std::uint64_t now) noexcept BDSM_NONBLOCKING {
    if (hz_ != 0.0 && enough(now)) since_.store(now);  // said before it can be seen (the class comment)
    if (busy_.fetch_add(1) != 0 || hz_ == 0.0) return;
    const std::uint64_t pause = counted(ticks_between(idle_since_.load(), now));
    slept_.store(slept_.load() + pause);
    const std::uint64_t rested = rested_.load() + pause;
    if (rested >= pause_) {
      begin_stretch(now);
    } else {
      rested_.store(rested);
    }
  }
  /// It is over at `now`, and its workers go to sleep. (Of two that leave at once the earlier time may stay:
  /// the pause is then taken for longer by what lay between their two reads of the counter.)
  void leave(std::uint64_t now) noexcept BDSM_NONBLOCKING {
    idle_since_.store(now);
    busy_.fetch_sub(1);
  }

  /// A clock that goes on only while the workers of all front ends sleep, read at `now`: all pauses so far
  /// that count, the one that lasts among them. (Where threads meet at a pause's end the clock may leave this
  /// one out, for good or for some nanoseconds: a late watch then takes one pause too few, or one twice.)
  /// Without a counter it is `now` itself: nothing is known of the others then.
  [[nodiscard]] std::uint64_t asleep(std::uint64_t now) const noexcept BDSM_NONBLOCKING {
    if (hz_ == 0.0) return now;
    const std::uint64_t so_far = slept_.load();  // first: else a pause that ends just now is in it twice
    return busy_.load() == 0 ? so_far + counted(ticks_between(idle_since_.load(), now)) : so_far;
  }

  /// How often a rest was due.
  [[nodiscard]] std::uint64_t rests() const noexcept BDSM_NONBLOCKING { return rests_.load(); }
  /// The blocks with workers that are open now.
  [[nodiscard]] int busy() const noexcept BDSM_NONBLOCKING { return busy_.load(); }

 private:
  /// A pause of `length` ticks as it counts: not at all if it is too short.
  [[nodiscard]] std::uint64_t counted(std::uint64_t length) const noexcept BDSM_NONBLOCKING {
    return length >= least_pause_ ? length : 0;
  }
  /// All workers sleep, and with the pause that lasts until `now` the stretch has what it needs.
  [[nodiscard]] bool enough(std::uint64_t now) const noexcept BDSM_NONBLOCKING {
    return busy_.load() == 0 && rested_.load() + counted(ticks_between(idle_since_.load(), now)) >= pause_;
  }
  /// A new stretch begins at `now`, without a pause so far.
  void begin_stretch(std::uint64_t now) noexcept BDSM_NONBLOCKING {
    since_.store(now);
    rested_.store(0);
  }

  double hz_;                  ///< the counter's rate; 0: none
  std::uint64_t work_;         ///< the rules' times, in ticks: work_s
  std::uint64_t pause_;        ///< pause_s
  std::uint64_t least_pause_;  ///< least_pause_s
  std::uint64_t rest_;         ///< rest_s
  std::uint64_t most_rest_;    ///< most_rest_s

  std::atomic<int> busy_{0};                  ///< blocks with workers that are open
  std::atomic<std::uint64_t> idle_since_{0};  ///< when the last one of them ended
  std::atomic<std::uint64_t> since_{0};       ///< the stretch: since the last pauses were enough
  std::atomic<std::uint64_t> rested_{0};      ///< the pauses in it
  std::atomic<std::uint64_t> slept_{0};       ///< and all there have been
  std::atomic<bool> resting_{false};          ///< everybody is to sleep,
  std::atomic<std::uint64_t> rest_from_{0};   ///< since this time
  std::atomic<std::uint64_t> rests_{0};       ///< how often that was so
};

/// The one of this process, or rather of this binary in it. The first call measures the counter
/// (counter_info()), so it is made off the audio thread.
[[nodiscard]] inline CommonPause& common_pause() noexcept {
  static CommonPause pause(counter_info().hz);
  return pause;
}

// ===========================================================================================================
// The watch over one host that is far behind
// ===========================================================================================================

/// The late watch's values (the overview's table; provisional likewise), all in seconds.
struct LateRules {
  double late_s = 0.1;           ///< behind by this much through late blocks alone: the workers go
  double pause_s = 5e-3;         ///< unless all had pauses of this much together between those blocks,
  double least_pause_s = 20e-6;  ///< of which each counts only from this length on
  double away_s = 0.01;          ///< they are away for this long the first time,
  double again_within_s = 1.0;   ///< twice as long if they had to go again so soon after their return,
  double most_away_s = 1.0;      ///< and this long at the most
};

/// The late watch (the overview): after_block() once per block of the host's, away() before the next. One per
/// front end, on the audio thread. A plain object: a new one for a new start.
class LateWatch {
 public:
  /// A watch whose times are ticks of a counter that makes `hz` of them a second (counter_info()); 0: there
  /// is none, and the watch finds nothing.
  explicit LateWatch(double hz = 0.0, const LateRules& rules = LateRules{}) noexcept
      : hz_(hz > 0.0 ? hz : 0.0),
        late_(ticks_of(rules.late_s, hz_)),
        pause_(ticks_of(rules.pause_s, hz_)),
        least_pause_(ticks_of(rules.least_pause_s, hz_)),
        first_away_(ticks_of(rules.away_s, hz_)),
        again_within_(ticks_of(rules.again_within_s, hz_)),
        most_away_(std::max(ticks_of(rules.most_away_s, hz_), first_away_)) {}

  /// A block of the host's is over. It began at `entry` and ended at `end` on the counter and plays for
  /// `period_s`; `shared`: a worker could take part in some of it (else they slept through it all). `asleep`:
  /// CommonPause::asleep() at `end`, by which the workers of the other front ends are known; `end` itself
  /// where there are none. True: the workers are away from now on.
  bool after_block(std::uint64_t entry, std::uint64_t end, double period_s, bool shared,
                   std::uint64_t asleep) noexcept BDSM_NONBLOCKING {
    if (hz_ == 0.0) return false;
    // 1. The pause before the block: the host's time. Before the first block there was nothing else. A
    //    counter behind the last block's end has begun anew, as it may while the machine sleeps; so does the
    //    watch.
    if (end < last_end_) {
      away_ = false;
      begin_row();
    }
    const std::uint64_t gap = ticks_between(last_end_, entry);
    const std::uint64_t took = ticks_between(entry, end);
    const std::uint64_t may = ticks_of(period_s, hz_);
    const std::uint64_t all_slept = ticks_between(last_asleep_, asleep);
    last_end_ = end;
    last_asleep_ = asleep;
    // 2. The workers are away: until their time is over nothing is judged, and then all of it anew.
    if (away_) {
      if (ticks_between(sent_, end) < away_for_) return false;
      away_ = false;
      begin_row();
      return false;
    }
    // 3. What ends the row: pauses enough, or a block in time. A pause is what lies between two blocks, or a
    //    block without workers, as far as the others' workers slept too.
    const std::uint64_t own = (gap >= least_pause_ ? gap : 0) + (shared ? 0 : took);
    rested_ += std::min(own, all_slept);
    if (rested_ >= pause_ || took <= may) begin_row();
    // 4. What makes it longer: a late block that had workers, by as much as it was late.
    if (took <= may || !shared) return false;
    behind_ += took - may;
    if (behind_ < late_) return false;
    const bool again = found_late_ > 0 && ticks_between(back_, end) < again_within_;
    away_for_ = again ? std::min(2 * away_for_, most_away_) : first_away_;
    away_ = true;
    sent_ = end;
    back_ = end + away_for_;
    ++found_late_;
    return true;
  }

  /// The next block is to have no worker, of any group.
  [[nodiscard]] bool away() const noexcept BDSM_NONBLOCKING { return away_; }
  /// How long the last full row sent them away for [s]; 0: there was none.
  [[nodiscard]] double away_s() const noexcept BDSM_NONBLOCKING {
    return hz_ > 0.0 ? static_cast<double>(away_for_) / hz_ : 0.0;
  }
  /// How often the host was found far behind.
  [[nodiscard]] std::uint64_t found_late() const noexcept BDSM_NONBLOCKING { return found_late_; }

 private:
  /// The row begins anew, with nothing in it.
  void begin_row() noexcept BDSM_NONBLOCKING {
    behind_ = 0;
    rested_ = 0;
  }

  double hz_;                   ///< the counter's rate; 0: none
  std::uint64_t late_;          ///< the rules' times, in ticks: late_s
  std::uint64_t pause_;         ///< pause_s
  std::uint64_t least_pause_;   ///< least_pause_s
  std::uint64_t first_away_;    ///< away_s
  std::uint64_t again_within_;  ///< again_within_s
  std::uint64_t most_away_;     ///< most_away_s

  std::uint64_t last_end_ = 0;     ///< the end of the last block,
  std::uint64_t last_asleep_ = 0;  ///< and where the clock of the common pauses stood then
  std::uint64_t behind_ = 0;       ///< the row: by how much its blocks were late, together,
  std::uint64_t rested_ = 0;       ///< and the pauses between them
  bool away_ = false;              ///< the workers are away,
  std::uint64_t sent_ = 0;         ///< since this time
  std::uint64_t away_for_ = 0;     ///< and for this long (the last full row's, when they are back)
  std::uint64_t back_ = 0;         ///< when that is over, or was
  std::uint64_t found_late_ = 0;   ///< full rows so far
};

}  // namespace bdsm::pools
