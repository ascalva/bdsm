#pragma once
// -- Tests / Host fixture: what stands in for a plug-in's host ----------------------------------------------
// OBJECT:    what the tests of a plug-in's threads share, with JUCE (tests/plugin) and without
//            (test_worker_pool.cpp): AudioThread, a host's audio thread; Folder, a new empty folder for what
//            a test writes; and report_lines and field, which read the pool's reports back from it.
// INVARIANT: an AudioThread runs one piece of work at a time, in the class it was made with, and lives until
//            its object goes, or end(); a Folder leaves nothing behind.
// ENFORCED:  test: the cases that use them (a class read from outside while the thread lives, reports counted
//            line by line).
// SEE:       worker_pool.hpp (three threads meet in an instance; append_report); block_pool_fixture.hpp (the
//            class of a real-time caller, and whether the system grants it).
//
// A host calls a plug-in from a thread of its own, and the plug-in asks the system about that thread from
// another one, later. So a test needs a caller that stays: a thread made for one call would be gone when its
// class is read. The test hands AudioThread each piece of work (run, or start and wait) and keeps the other
// two parts of a host for itself: it prepares the instance and plays its message thread.

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/pools/thread_class.hpp"

#include "block_pool_fixture.hpp"

namespace bdsmtest::host {

using bdsm::pools::ThreadClass;

/// A host's audio thread: it lives as long as this object, in the class asked for, and runs what run() hands
/// it. Real time on macOS is a time constraint of `period_s`; on Linux SCHED_FIFO at priority 2 (where the
/// system grants it: the caller checks realtime_granted()).
class AudioThread {
 public:
  /// The thread starts, and takes its class before its first piece of work.
  explicit AudioThread(ThreadClass cls, double period_s = 128.0 / 48000.0)
      : thread_([this, cls, period_s] {
          if (cls == ThreadClass::realtime) become_realtime(period_s);
          std::unique_lock<std::mutex> lock(mutex_);
          for (;;) {
            changed_.wait(lock, [this] { return stop_ || work_; });
            if (!work_) return;
            const std::function<void()> work = std::move(work_);
            work_ = nullptr;
            lock.unlock();
            work();
            lock.lock();
            busy_ = false;
            changed_.notify_all();
          }
        }) {}
  /// The thread ends, after the work it has.
  ~AudioThread() {
    end();
    thread_.join();
  }
  AudioThread(const AudioThread&) = delete;
  AudioThread& operator=(const AudioThread&) = delete;

  /// Hands it `work`; wait() for the end before the next.
  void start(std::function<void()> work) {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      work_ = std::move(work);
      busy_ = true;
    }
    changed_.notify_all();
  }
  /// Returns once the work handed over is done.
  void wait() {
    std::unique_lock<std::mutex> lock(mutex_);
    changed_.wait(lock, [this] { return !busy_; });
  }
  /// Both.
  void run(std::function<void()> work) {
    start(std::move(work));
    wait();
  }
  /// The thread ends after its work, now or a moment later, but is joined only when this object goes: a host
  /// may take its time over that too. No work after it.
  void end() {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      stop_ = true;
    }
    changed_.notify_all();
  }
  /// It is real time: it was asked to be, and the system agreed.
  [[nodiscard]] bool realtime() const noexcept { return realtime_.load(); }
  /// Another period, declared by the thread itself (macOS).
  void redeclare(double period_s) {
    run([this, period_s] { become_realtime(period_s); });
  }

 private:
  /// On the thread: the real-time class.
  void become_realtime(double period_s) {
#if defined(__APPLE__)
    const bdsm::pools::CallerClass c = bdsmtest::block_pool::realtime_caller(period_s, 2);
    realtime_ = bdsm::pools::declare_own_time_constraint(bdsm::pools::clamp_time_constraint(c.constraint)) ==
                bdsm::Status::ok;
#elif defined(__linux__)
    (void)period_s;
    sched_param param{};
    param.sched_priority = 2;
    realtime_ = pthread_setschedparam(pthread_self(), SCHED_FIFO, &param) == 0;
#endif
  }

  std::mutex mutex_;                   ///< guards work_, busy_ and stop_
  std::condition_variable changed_;    ///< any of them did
  std::function<void()> work_;         ///< the next piece
  bool busy_ = false;                  ///< a piece handed over is not done yet
  bool stop_ = false;                  ///< the thread is to end
  std::atomic<bool> realtime_{false};  ///< realtime()
  std::thread thread_;                 ///< last: it uses the rest
};

/// This process's file of reports in the folder `dir` (worker_pool.hpp's append_report).
inline std::string report_path(const std::string& dir) {
  return dir + "/bdsm-pool-" + std::to_string(static_cast<long>(getpid())) + ".jsonl";
}

/// Its lines, one per report.
inline std::vector<std::string> report_lines(const std::string& dir) {
  std::vector<std::string> out;
  std::ifstream f(report_path(dir));
  for (std::string line; std::getline(f, line);) out.push_back(line);
  return out;
}

/// The first number after "key": in a line of JSON; -1 without it.
inline long field(const std::string& line, const std::string& key) {
  const std::size_t at = line.find("\"" + key + "\": ");
  return at == std::string::npos ? -1 : std::atol(line.c_str() + at + key.size() + 4);
}

/// A new empty folder, removed at the end with this process's reports in it. What else a test puts there it
/// removes itself.
class Folder {
 public:
  Folder() {
    const char* const tmp = std::getenv("TMPDIR");
    path = std::string(tmp != nullptr ? tmp : "/tmp") + "/bdsm-pool-test-XXXXXX";
    REQUIRE(mkdtemp(path.data()) != nullptr);
  }
  ~Folder() {
    std::remove(report_path(path).c_str());
    rmdir(path.c_str());
  }
  Folder(const Folder&) = delete;
  Folder& operator=(const Folder&) = delete;
  std::string path;  ///< the folder
};

}  // namespace bdsmtest::host
