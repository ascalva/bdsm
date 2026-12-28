#pragma once
// -- Tests / CoverageLoop: how long a threaded case goes on until its workers have had their part -----------
// OBJECT:    CoverageLoop, the loop condition of the cases that run jobs on worker threads and must see the
//            workers take part: the jobs the case plans, and then more, checked alike, until its coverage
//            holds.
// INVARIANT: every planned run happens. After them the loop ends as soon as the coverage holds, and without
//            it only when 20 times the planned runs and kCoverageS are both spent. So a pass never waits
//            the time out, and the loop ends if its runs do (one that hangs is watchdog.hpp's to end).
// ENFORCED:  by construction (more()); each user checks its coverage after the loop, so that a loop that gave
//            up fails its case.
// SEE:       watchdog.hpp. Used by test_protocol.cpp, test_pool.cpp, test_mutants.cpp, test_cluster_plan.cpp,
//            test_ahead_job.cpp and t21/test_t21_rt.cpp.
//
// On a loaded machine the workers' part can take a while: a worker gets no core for some time, or participant
// 0 never has to wait for one.
//
// Why a time beside the count. The jobs are small: 1,200 of them last under half a second, and in half a
// second a worker on a busy CI runner may not have run at all (the tsan job of PR #33's first run, on
// test_mutants.cpp under TimedSpin at P = 3). A count alone gives up too early there, and a time alone would
// run a fast machine's case longer than it planned.

#include <chrono>

#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define BDSMTEST_COVERAGE_TSAN 1
#endif
#endif
#if defined(__SANITIZE_THREAD__) && !defined(BDSMTEST_COVERAGE_TSAN)
#define BDSMTEST_COVERAGE_TSAN 1
#endif

namespace bdsmtest {

/// The least time a loop goes on for its coverage before it gives up [s].
#if defined(BDSMTEST_COVERAGE_TSAN)
inline constexpr double kCoverageS = 10.0;
#else
inline constexpr double kCoverageS = 2.0;
#endif

/// The runs (jobs, blocks or rounds) of one loop: the planned ones, then more until its coverage holds. Its
/// clock starts as it is made, so make it right before the loop.
class CoverageLoop {
 public:
  explicit CoverageLoop(int planned) noexcept
      : planned_(planned),
        until_(Clock::now() +
               std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(kCoverageS))) {}

  /// Whether there is a run k (counted from 0): a planned one, or one more while covered() does not hold and
  /// the loop has not given up. covered() is asked after the planned runs alone.
  template <class Covered>
  [[nodiscard]] bool more(int k, Covered&& covered) const {
    if (k < planned_) return true;
    return (k < 20 * planned_ || Clock::now() < until_) && !covered();
  }

 private:
  using Clock = std::chrono::steady_clock;
  int planned_;              ///< the planned runs
  Clock::time_point until_;  ///< the loop goes on until then at least
};

}  // namespace bdsmtest
