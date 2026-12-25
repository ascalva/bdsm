#pragma once
// The threaded tests' watchdog (the P3 plan, P3.2: a watchdog that prints each participant's last
// wait instead of hanging): a thread that, when the test has not ticked for its timeout, prints
// "BDSM watchdog: no progress", then the test's dump, and exits with status 3. A hang so ends in a
// report rather than in ctest's TIMEOUT or a CI job's limit. The default timeout is
// BDSM_P3_WATCHDOG_S, else 300 s under ThreadSanitizer and 60 s elsewhere. The test pool's checks
// (test_pool.hpp), test_protocol.cpp and test_mutants.cpp share it; it needs nothing from pools/.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <thread>
#include <utility>

#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define BDSMTEST_WATCHDOG_TSAN 1
#endif
#endif
#if defined(__SANITIZE_THREAD__) && !defined(BDSMTEST_WATCHDOG_TSAN)
#define BDSMTEST_WATCHDOG_TSAN 1
#endif

namespace bdsmtest {

/// Prints `dump` and exits (status 3) when the test has not ticked for `timeout_s`, instead of
/// letting a hang run into ctest's TIMEOUT: "BDSM watchdog: no progress" names the hang.
class Watchdog {
 public:
  explicit Watchdog(std::string what, std::function<void(std::FILE*)> dump,
                    double timeout_s = default_timeout())
      : what_(std::move(what)), dump_(std::move(dump)), timeout_(timeout_s), thread_([this] { loop(); }) {}
  ~Watchdog() {
    done_.store(true, std::memory_order_release);
    thread_.join();
  }
  Watchdog(const Watchdog&) = delete;
  Watchdog& operator=(const Watchdog&) = delete;

  /// The test's progress (after each job or step).
  void tick() noexcept { beats_.fetch_add(1, std::memory_order_relaxed); }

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
  void loop() {
    using Clock = std::chrono::steady_clock;
    std::uint64_t seen = beats_.load(std::memory_order_relaxed);
    Clock::time_point since = Clock::now();
    while (!done_.load(std::memory_order_acquire)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      const std::uint64_t now = beats_.load(std::memory_order_relaxed);
      if (now != seen) {
        seen = now;
        since = Clock::now();
      } else if (std::chrono::duration<double>(Clock::now() - since).count() > timeout_) {
        std::fprintf(stderr, "BDSM watchdog: no progress for %.0f s in %s, after %llu steps: a hang\n",
                     timeout_, what_.c_str(), static_cast<unsigned long long>(now));
        dump_(stderr);
        std::fflush(nullptr);  // every stream: the test's own report so far (stdout is buffered in a file)
        std::_Exit(3);
      }
    }
  }

  std::string what_;
  std::function<void(std::FILE*)> dump_;
  double timeout_;
  std::atomic<std::uint64_t> beats_{0};
  std::atomic<bool> done_{false};
  std::thread thread_;
};

}  // namespace bdsmtest
