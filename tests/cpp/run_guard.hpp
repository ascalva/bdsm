#pragma once
// -- Tests / Run guard: a program with real-time threads ends by itself -------------------------------------
// OBJECT:    RunGuard, which ends a program that plays blocks on real-time threads, and every thread with it,
//            once the blocks are far behind: one is late by more than a tenth of a second, one does not end
//            for two seconds, or all of them together have taken half a minute longer than they play;
//            realtime_threads_fit(), how many such threads a program may have here; and
//            one_program_at_a_time(), which makes it wait for the others to end.
// INVARIANT: a program that calls block() after each of its blocks plays no further one after a block that
//            was late by more than kLateS: it ends with a word on stderr, its files written out, and a status
//            of its own (kLateStatus); a block without an end ends it as well (watchdog.hpp, status 3), and
//            so does a worker that does not come out of the last one, if the guard is kept until all have; as
//            long as all is well, block() waits for nobody and allocates nothing. From
//            one_program_at_a_time() to its end a program is the only one that has returned from it.
// ENFORCED:  test: test_pool_platform.cpp's "run guard: ..." cases, on children that end as promised; review:
//            each of the programs named below has one, and asks to be alone.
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
//   1. It gets out by itself. A block that is late by more than 100 ms ends it, and so does the block with
//      which all of them together have taken 30 s longer than they play. (A load may be too heavy on purpose,
//      and each block then begins later than planned; no single one is late by much, but the run grows longer
//      and longer.) And no thread waits for another one without an end.
//   2. No small sleeps in a wait. They look harmless, and are what turns off macOS's own protection, which
//      takes the class from a thread that has not slept for a second. A wait spins, for a bounded time, and
//      then parks until the next block or gives up its class. Between two blocks everybody sleeps, before a
//      late one too, all at the same time and long enough for others to run: for 200 us, or, where the host
//      under measurement calls again at once (bench/bdsm_pools/live_host.hpp), for 5 ms in every half second.
//   3. Six real-time threads on a Mac at most, never one for every fast core; seven for the live board's two
//      groups. One such program at a time. Each asks before its first such thread (realtime_threads_fit,
//      one_program_at_a_time).
//
// How the three ends work together. A block that has ended late is seen by block(), on the thread that plays,
// which ends the program at once: it is real time itself and has a core. A block that does not end is seen by
// the watchdog, an ordinary thread, which would not get a core among real-time threads that spin. It gets one
// because the pool's workers give up their class by themselves a tenth of a second after the block should
// have ended; then only the playing thread is left.
//
// Who has one: bdsm_threads (bench/bdsm_threads/crew.hpp), bdsm_pools_live and bdsm_pools_claims
// (bench/bdsm_pools/live_host.hpp), bdsm_pool_bench, bdsm_workgroup_bench, and the plug-in's live test
// (tests/plugin/test_plugin_live.cpp). The tests of the pools have none, and do not ask to be alone. A test
// may play blocks that are late on purpose, and on a busy runner all of them may be; it has four real-time
// threads at most (max_p() in block_pool_fixture.hpp), whose workers have the pool's bound, and a watchdog;
// ctest runs them one at a time (RUN_SERIAL). Under ctest a status of kLateStatus counts as skipped and not
// as failed: the machine was late, not the program wrong.
//
// Whoever makes a guard keeps it until the workers have left the last block's jobs (the pool's quiesce() or
// stop()). That wait has no end of its own either: were a worker stuck in a job, the program would hang
// there, and every later one would wait for its lock.

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <limits>
#include <string>
#include <sys/file.h>

#include "bdsm/pools/topology.hpp"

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

/// Whether a program may start `threads` real-time threads here, the one that plays among them, in one group
/// of workers or in two (rule 3). Each needs a CPU of its own, since they spin. Where there are slow cores
/// too, a fast one has to be left, but for two threads. And there are never more than a program may have.
[[nodiscard]] inline bool realtime_threads_fit(int threads, int groups = 1) {
  const bdsm::pools::Topology here = bdsm::pools::read_topology();
  if (threads > here.usable_cpus) return false;
  if (here.levels > 1 && threads > 2 && threads >= here.performance_cores) return false;
  return threads <= (groups > 1 ? kMostInTwoGroups : kMostRealtimeThreads);
}

/// The file whose lock a program with real-time threads holds while it runs (rule 3).
inline constexpr const char* kOneProgramLock = "/tmp/bdsm-realtime.lock";

/// Waits, asleep, until no other program of ours is between this call and its end; `who` calls it before its
/// first real-time thread. The lock is the system's, which takes it back when the program ends, however it
/// ends. Where the file cannot be opened (a sandbox) the program says so and goes on.
inline void one_program_at_a_time(const char* who, const char* path = kOneProgramLock) {
  static int held = -1;  // the open file, for as long as the program lives
  if (held >= 0) return;
  const int file = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0666);
  if (file < 0) {
    std::fprintf(stderr, "%s: cannot open %s, and so cannot see whether it is alone\n", who, path);
    return;
  }
  if (flock(file, LOCK_EX | LOCK_NB) != 0) {
    std::fprintf(stderr, "%s: waits for another program with real-time threads to end (%s)\n", who, path);
    while (flock(file, LOCK_EX) != 0 && errno == EINTR) {
    }
  }
  held = file;
}

/// One run of blocks under guard: make it before the first block, call block() after every one, and let it go
/// after the last, when the pool's quiesce() or stop() has returned (the overview).
class RunGuard {
 public:
  static constexpr double kLateS = 0.1;  ///< a block may be as late as this [s]
#if defined(BDSMTEST_WATCHDOG_TSAN)
  static constexpr double kStuckS = 5.0;  ///< and last as long as this [s]; ThreadSanitizer slows everything
#else
  static constexpr double kStuckS = 2.0;  ///< and last as long as this [s]
#endif
  static constexpr double kBehindS = 30.0;  ///< the blocks may last so much longer than they play [s]
  static constexpr int kLateStatus = 4;     ///< the status of a program that block() ended

  /// A run of the program `who`, whose blocks play for `period_s` seconds each.
  RunGuard(const std::string& who, double period_s)
      : who_(who),
        period_s_(period_s),
        from_(Clock::now()),
        stuck_(who + ": a block that does not end", [](std::FILE*) {}, kStuckS) {}

  /// A block is over, `late_s` seconds after it should have been (0 or less: in time). Does not return if
  /// that is too late, or if this block and those before it have taken far too long. On the thread that
  /// plays.
  void block(double late_s) {
    stuck_.tick();
    if (late_s > kLateS) end("a block was late by", 1e3 * late_s);
    played_s_ += period_s_;
    const double behind_s = std::chrono::duration<double>(Clock::now() - from_).count() - played_s_;
    if (behind_s > kBehindS) end("the run is behind its blocks by", 1e3 * behind_s);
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
  double period_s_;         ///< a block plays for so long [s]
  double played_s_ = 0.0;   ///< all blocks so far together [s]
  Clock::time_point from_;  ///< the run's beginning
  Watchdog stuck_;          ///< ends the program at a block that does not end
};

}  // namespace bdsmtest
