#pragma once
// -- Tests / Watchdog: a hung test ends in a report, not in a time limit ------------------------------------
// OBJECT:    Watchdog, a thread beside a test that runs jobs on worker threads. The test ticks it after each
//            job or step. When no tick has come for the timeout, the watchdog prints "BDSM watchdog: no
//            progress" with the test's name, then the test's own dump of its state, and ends the process
//            with status 3.
// INVARIANT: it ends the process only after a whole timeout in which its thread saw no tick; a tick orders
//            nothing between threads; the header needs nothing from pools/, so the protocol's own tests can
//            include it.
// ENFORCED:  structural (loop() alone ends the process; tick() is one relaxed addition; the includes are the
//            standard library's); test: scripts/mutants/run.sh, whose planted hangs count as caught by the
//            watchdog only when its report is in the log.
// SEE:       test_pool.hpp's TestPool::dump and job_fixture.hpp's SpinHarness::dump and SynthJob::dump (what
//            the tests have it print); coverage_loop.hpp (loops that end by themselves, unless a run hangs);
//            scripts/mutants (planted defects, some of which make a test hang); tests/cpp/CMakeLists.txt
//            (ctest's TIMEOUTs).
//
// What can hang. A job (core/include/bdsm/rt/job.hpp) is work shared by several threads, which wait for one
// another's counts. Those waits have no time limit, because in a correct protocol every one of them ends. A
// defect, or a mutant (a defect planted on purpose, to show that a test catches it), can leave a thread
// waiting for a count that never comes, and then the test never returns.
//
// Why not leave it to ctest's TIMEOUT. That ends the run too, but later, and it says only that the time was
// spent. The watchdog says which test hung and after how many steps, and the test's dump says where: for a
// test pool, the last job each worker saw and, when its wait policy has the pool's hooks, the claim, unit or
// wait that each participant reached last.
//
// How it works. The test counts its steps in beats_ (tick()). The watchdog's thread looks at the count every
// 20 ms and notes when it last moved; once that was longer ago than the timeout, it reports and ends the
// process. A step may therefore take as long as it needs below the timeout, and a test that never ticks must
// finish within it as a whole.
//
// Why it ends the whole process. A thread that spins for ever cannot be stopped from outside, and whoever
// joins it waits for ever as well. So the test cannot be made to fail and return: nothing after the hang
// could run.
//
// The timeout. BDSM_P3_WATCHDOG_S, in seconds, if it is set; else 300 s under ThreadSanitizer, which slows
// every memory access, and 60 s elsewhere. The mutants' runs, some of which must hang, lower it:
// scripts/mutants/run.sh to 10 s (a few rows name their own, 30 or 90 s), ctest's mutant_M6a_straggler to
// 5 s.
//
// Its users are the tests whose jobs can spin, on several threads or on one: the protocol's and its mutants',
// the pools', the clusters' and the assemblies' jobs, the engine facade's, T21 (the same bits at every thread
// count), and the plug-in's worker pool (test_worker_pool.cpp, tests/plugin/test_plugin_pool.cpp). The
// probe's cases do without it: on macOS its thread's system calls would be counted with theirs.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <thread>
#include <utility>

// BDSMTEST_WATCHDOG_TSAN is defined when this is built with ThreadSanitizer: clang answers __has_feature, GCC
// defines __SANITIZE_THREAD__.
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define BDSMTEST_WATCHDOG_TSAN 1
#endif
#endif
#if defined(__SANITIZE_THREAD__) && !defined(BDSMTEST_WATCHDOG_TSAN)
#define BDSMTEST_WATCHDOG_TSAN 1
#endif

namespace bdsmtest {

/// One watched test, or part of one: from its construction to its destruction, a stretch of `timeout_s`
/// without a tick ends the process with a report. The test owns it, usually as a local variable, and any
/// thread may tick it.
///
/// Declare it after everything its dump reads, so that it is destroyed first. When the teardown itself can
/// hang, declare it before the pool instead, and let the dump reach the pool through a pointer set once the
/// pool exists (test_mutants.cpp's Guard).
class Watchdog {
 public:
  /// Starts the watchdog's thread. `what` names the test in the report (scripts/mutants/run.sh copies the
  /// name into its table, up to the first comma). `dump` prints the test's state to the stream it is given.
  /// It runs on the watchdog's thread, beside the threads that hang, so it may read only atomics and data
  /// that nobody writes any more. `timeout_s` is in seconds.
  explicit Watchdog(std::string what, std::function<void(std::FILE*)> dump,
                    double timeout_s = default_timeout())
      : what_(std::move(what)), dump_(std::move(dump)), timeout_(timeout_s), thread_([this] { loop(); }) {}
  /// Stops watching. It waits for the thread to see the flag, which takes one poll (20 ms) at most, unless
  /// the system delays the thread.
  ~Watchdog() {
    // The join, not the flag's order, is what keeps the members alive until the thread's last read of them.
    done_.store(true, std::memory_order_release);
    thread_.join();
  }
  // Neither copied nor moved: the thread holds `this`. A function can still return one
  // (block_pool_fixture.hpp's guard()), since the returned object is built in its caller's variable.
  Watchdog(const Watchdog&) = delete;
  Watchdog& operator=(const Watchdog&) = delete;

  /// The test's progress (after each job or step). Relaxed: the watchdog needs the count alone, and a test
  /// must not get an order between its threads from being watched.
  void tick() noexcept { beats_.fetch_add(1, std::memory_order_relaxed); }

  /// The timeout [s] of a watchdog that is given none: BDSM_P3_WATCHDOG_S if it is set and not empty, else
  /// 300 under ThreadSanitizer and 60 elsewhere. A value that is not a number reads as 0, and the first poll
  /// without a tick then ends the test.
  static double default_timeout() {
#if defined(BDSMTEST_WATCHDOG_TSAN)
    constexpr int kDefault = 300;
#else
    constexpr int kDefault = 60;
#endif
    const char* v = std::getenv("BDSM_P3_WATCHDOG_S");
    return v != nullptr && *v != '\0' ? std::atoi(v) : kDefault;
  }

 private:
  /// The watchdog's thread: polls the count until the destructor stops it, or until the timeout passes
  /// without a tick.
  void loop() {
    using Clock = std::chrono::steady_clock;
    std::uint64_t seen = beats_.load(std::memory_order_relaxed);  // the count at the last look
    Clock::time_point since = Clock::now();                       // when it was last seen to move
    while (!done_.load(std::memory_order_acquire)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      const std::uint64_t now = beats_.load(std::memory_order_relaxed);
      if (now != seen) {
        seen = now;
        since = Clock::now();
      } else if (std::chrono::duration<double>(Clock::now() - since).count() > timeout_) {
        // The first words are what scripts/mutants/run.sh looks for in a log.
        std::fprintf(stderr, "BDSM watchdog: no progress for %.0f s in %s, after %llu steps: a hang\n",
                     timeout_, what_.c_str(), static_cast<unsigned long long>(now));
        dump_(stderr);
        std::fflush(nullptr);  // every stream: the test's own report so far (stdout is buffered in a file)
        // _Exit, not exit: destructors and exit handlers would wait for the threads that hang.
        std::_Exit(3);
      }
    }
  }

  std::string what_;                      ///< the test's name in the report
  std::function<void(std::FILE*)> dump_;  ///< prints the test's state (the constructor's rules)
  double timeout_;                        ///< the longest stretch without a tick [s]
  std::atomic<std::uint64_t> beats_{0};   ///< ticks so far: the test adds, the watchdog's thread reads
  std::atomic<bool> done_{false};         ///< the destructor's: the thread leaves its loop
  std::thread thread_;                    ///< the watchdog's thread; last, so that it starts with every
                                          ///< member above in place
};

}  // namespace bdsmtest
