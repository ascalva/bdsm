#pragma once
// -- Tests / Run guard: a program with real-time threads ends by itself -------------------------------------
// OBJECT:    RunGuard, which ends a program that plays blocks on real-time threads, and every thread with it,
//            once the blocks are far behind: one is late by more than a tenth of a second, one does not end
//            for two seconds, or a run takes twenty times as long as it should; and kMostRealtimeThreads, how
//            many such threads a program may have at once.
// INVARIANT: a program that calls block() after each of its blocks plays no further one after a block that
//            was late by more than kLateS: it ends with a word on stderr, its files written out, and a status
//            of its own (kLateStatus); a block without an end ends it as well (watchdog.hpp, status 3); as
//            long as all is well, block() waits for nobody and allocates nothing.
// ENFORCED:  test: test_pool_platform.cpp's "run guard: ..." case, on children that end as promised; review:
//            each of the programs named below has one.
// SEE:       thread_class.hpp (what spinning real-time threads did to a Mac on 26 December 2026);
//            block_pool.hpp, "A block that is far too late" (the workers' own bound); late_watch.hpp (the
//            same care inside a plug-in, which must not end its host); watchdog.hpp (the thread that looks
//            after a block without an end).
//
// Why a program needs one. A real-time thread that does not sleep gives its core to nobody, not even to those
// threads of the kernel that wake the Mac's fast cores (thread_class.hpp tells of the day this stopped a
// Mac). If the blocks of a program are late once, such a thread has no pause any more, and then nothing from
// outside may be able to end it. So it has to end by itself. For a program of our own the surest way is the
// simplest: it ends as a whole, and the system takes the threads away with it.
//
// The rules for every program of ours with real-time threads:
//
//   1. It gets out by itself. A block that is late by more than 100 ms, or a run that is over its time, ends
//      it; and no thread waits for another one without an end.
//   2. No small sleeps in a wait. They look harmless, and are what turns off macOS's own protection, which
//      takes the class from a thread that has not slept for a second. A wait spins, for a bounded time, and
//      then parks until the next block or gives up its class. Between two blocks everybody sleeps, before a
//      late one too, all at the same time and long enough for others to run (200 us).
//   3. Six real-time threads on a Mac at most, never one for every fast core; seven for the live board's two
//      groups. One such program at a time.
//
// How the three ends work together. A block that has ended late is seen by block(), on the thread that plays,
// which ends the program at once: it is real time itself and has a core. A block that does not end is seen by
// the watchdog, an ordinary thread, which would not get a core among real-time threads that spin. It gets one
// because the pool's workers give up their class by themselves a tenth of a second after the block should
// have ended; then only the playing thread is left.
//
// Who has one: bdsm_threads (bench/bdsm_threads/crew.hpp), bdsm_pools_live and bdsm_pools_claims
// (bench/bdsm_pools/live_host.hpp), bdsm_pool_bench, bdsm_workgroup_bench, and the plug-in's live test
// (tests/plugin/test_plugin_live.cpp). The tests of the pools have none. A test may play blocks that are late
// on purpose, and on a busy runner all of them may be; it has four real-time threads at most (max_p() in
// block_pool_fixture.hpp), whose workers have the pool's bound, and a watchdog. Under ctest a status of
// kLateStatus counts as skipped and not as failed: the machine was late, not the program wrong.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <utility>

#include "watchdog.hpp"

namespace bdsmtest {

#if defined(__APPLE__)
/// The most real-time threads a program starts at once, the one that plays among them (rule 3).
inline constexpr int kMostRealtimeThreads = 6;
/// The same for a program with two groups of workers, as the live board has.
inline constexpr int kMostInTwoGroups = 7;
#else
/// Linux keeps a share of every second for ordinary threads (sched_rt_runtime_us): no limit of ours.
inline constexpr int kMostRealtimeThreads = std::numeric_limits<int>::max();
inline constexpr int kMostInTwoGroups = std::numeric_limits<int>::max();  ///< likewise
#endif

/// One run of blocks under guard: make it before the first block, call block() after every one, and let it go
/// after the last.
class RunGuard {
 public:
  static constexpr double kLateS = 0.1;  ///< a block may be as late as this [s]
#if defined(BDSMTEST_WATCHDOG_TSAN)
  static constexpr double kStuckS = 5.0;  ///< and last as long as this [s]; ThreadSanitizer slows everything
#else
  static constexpr double kStuckS = 2.0;  ///< and last as long as this [s]
#endif
  static constexpr double kOver = 20.0;   ///< a run may take this many times as long as its blocks play,
  static constexpr double kSlackS = 2.0;  ///< and so much more [s]: a load may be too heavy on purpose
  static constexpr int kLateStatus = 4;   ///< the status of a program that block() ended

  /// A run of the program `who` whose blocks play for `planned_s` seconds together.
  RunGuard(const std::string& who, double planned_s)
      : who_(who),
        most_s_(kOver * planned_s + kSlackS),
        from_(Clock::now()),
        stuck_(who + ": a block that does not end", [](std::FILE*) {}, kStuckS) {}

  /// A block is over, `late_s` seconds after it should have been (0 or less: in time). Does not return if
  /// that is too late, or the run too long. On the thread that plays.
  void block(double late_s) {
    stuck_.tick();
    if (late_s > kLateS) end("a block was late by", 1e3 * late_s);
    const double took_s = std::chrono::duration<double>(Clock::now() - from_).count();
    if (took_s > most_s_) end("the run was to be over long ago, and has taken", 1e3 * took_s);
  }

 private:
  using Clock = std::chrono::steady_clock;  ///< a run's length is read on it

  /// The program's end, with a word. _Exit, not exit: destructors and exit handlers would wait for the
  /// threads that are behind.
  [[noreturn]] void end(const char* why, double ms) const {
    std::fprintf(stderr, "%s: %s %.0f ms: the program ends (tests/cpp/run_guard.hpp)\n", who_.c_str(), why,
                 ms);
    std::fflush(nullptr);
    std::_Exit(kLateStatus);
  }

  std::string who_;         ///< the program's name, for the word
  double most_s_;           ///< the longest the run may take [s]
  Clock::time_point from_;  ///< its beginning
  Watchdog stuck_;          ///< ends the program at a block that does not end
};

}  // namespace bdsmtest
