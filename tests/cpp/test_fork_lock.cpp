// -- Tests / bdsmcore's ForkLock: one holder at a time, and what a fork leaves of it ------------------------
// OBJECT:    the tests in C++ of bindings/python/fork_lock.hpp, which needs no Python: the lock among
// threads,
//            and the lock and its gate while the process forks.
// INVARIANT: a child takes the lock only where it was free, and then finds everything that was written under
//            it; else it is refused at once; it never waits. A child that runs past 10 s is killed, and the
//            test fails; between fork and _exit a child uses the lock, reads two numbers, and nothing more.
// ENFORCED:  test (these); in the tsan label, RUN_SERIAL, with a TIMEOUT (tests/cpp/CMakeLists.txt), which
// ends
//            a waiter that is never woken.
// SEE:       bindings/python/fork_lock.hpp; tests/python/test_bdsmcore_bindings.py (the keys and the case
// behind
//            the same lock: "fork_during", "fork_often"); test_pool_platform.cpp (the fork guard).
//
// Why a test here beside Python's. What the gate is for shows only where fork() copies the memory while other
// threads run on, as macOS does, and only if the lock and what it guards are copied at different moments.
// fork() goes through the address space from one mapping to the next, so here the lock stands in the middle
// of a few thousand mappings, a number that its holders move in the first and another in the last. Without
// the gate nearly every child that finds the lock free then finds the numbers of two different moments (1,942
// of 2,000 with one holder on an M2 Pro); a Python key's memory lies where it lies, and showed it in 2%.
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <new>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "fork_lock.hpp"

// A sanitizer's own memory makes a fork of this process ten to a hundred times as long: fewer of them.
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define BDSMTEST_FORK_LOCK_SANITIZED 1
#endif
#endif
#if (defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)) && !defined(BDSMTEST_FORK_LOCK_SANITIZED)
#define BDSMTEST_FORK_LOCK_SANITIZED 1
#endif

using bdsmcore::ForkGate;
using bdsmcore::ForkHold;
using bdsmcore::ForkLock;

namespace {

#if defined(BDSMTEST_FORK_LOCK_SANITIZED)
constexpr int kForks = 8;     ///< per run of fork_among
constexpr int kPages = 1000;  ///< the mappings
#else
constexpr int kForks = 150;
constexpr int kPages = 4000;
#endif

/// The mappings a fork copies one after another: pages of alternating protection, which the system cannot
/// join into one.
class Mappings {
 public:
  explicit Mappings(int n) : page_(static_cast<std::size_t>(sysconf(_SC_PAGESIZE))), n_(n) {
    void* const at = mmap(nullptr, size(), PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    if (at == MAP_FAILED) return;
    pages_ = static_cast<std::byte*>(at);
    ok_ = true;
    for (int i = 1; i < n; i += 2) {
      *page(i) = std::byte{1};  // there, or there would be nothing to copy
      ok_ = ok_ && mprotect(page(i), page_, PROT_READ) == 0;
    }
  }
  ~Mappings() {
    if (pages_ != nullptr) (void)munmap(pages_, size());
  }
  Mappings(const Mappings&) = delete;
  Mappings& operator=(const Mappings&) = delete;

  [[nodiscard]] bool ok() const noexcept { return ok_; }
  /// Page i, which can be written where i is even.
  [[nodiscard]] std::byte* page(int i) const noexcept { return pages_ + static_cast<std::size_t>(i) * page_; }

 private:
  [[nodiscard]] std::size_t size() const noexcept { return static_cast<std::size_t>(n_) * page_; }

  std::size_t page_;            ///< a page's bytes
  int n_;                       ///< the pages
  std::byte* pages_ = nullptr;  ///< the first
  bool ok_ = false;             ///< every one is as asked
};

/// How the children of a run ended.
struct Children {
  std::atomic<int> whole{0};    ///< took the lock and found the two numbers equal
  std::atomic<int> refused{0};  ///< were refused it: a thread of the parent held it
  std::atomic<int> mixed{0};    ///< took it and found the numbers of two moments
  std::atomic<int> other{0};    ///< anything else: no fork, a signal, a hang, a lock not taken again
};

/// The child's exit status, -1 where a signal ended it or it was killed after 10 s.
int status_of(pid_t child) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  for (;;) {
    int status = 0;
    const pid_t got = waitpid(child, &status, WNOHANG);
    if (got == child) return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    if (got < 0 && errno != EINTR) return -1;
    if (std::chrono::steady_clock::now() > end) {
      (void)kill(child, SIGKILL);
      (void)waitpid(child, &status, 0);
      return -1;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(200));
  }
}

/// `holders` threads that take the lock, move both numbers by one and give it back, as fast as they can,
/// while `forkers` others fork `forks` times each; the children's ends.
void fork_among(int holders, int forkers, int forks, Children& ends) {
  const Mappings map(kPages);
  REQUIRE(map.ok());
  auto& low = *new (map.page(0)) std::atomic<long>{0};
  auto& lock = *new (map.page(kPages / 2)) ForkLock;
  auto& high = *new (map.page(kPages - 2)) std::atomic<long>{0};
  std::atomic<bool> stop{false};
  std::vector<std::thread> threads;
  for (int i = 0; i < holders; ++i)
    threads.emplace_back([&] {
      while (!stop.load(std::memory_order_relaxed)) {
        const ForkHold hold(lock, "test");
        low.store(low.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        high.store(high.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
      }
    });
  std::vector<std::thread> forking;
  for (int i = 0; i < forkers; ++i)
    forking.emplace_back([&] {
      for (int k = 0; k < forks; ++k) {
        const pid_t pid = fork();
        if (pid == 0) {
          if (!lock.lock()) _exit(1);
          if (low.load(std::memory_order_relaxed) != high.load(std::memory_order_relaxed)) _exit(2);
          lock.unlock();
          _exit(lock.lock() ? 0 : 3);  // it works on, for the child alone
        }
        const int code = pid > 0 ? status_of(pid) : -1;
        (code == 0   ? ends.whole
         : code == 1 ? ends.refused
         : code == 2 ? ends.mixed
                     : ends.other)
            .fetch_add(1);
      }
    });
  for (std::thread& t : forking) t.join();
  stop.store(true, std::memory_order_relaxed);
  for (std::thread& t : threads) t.join();
  CHECK(low.load() == high.load());
}

}  // namespace

// Claim: one thread holds the lock at a time, what it wrote is there for the next, and every waiter is woken.
// Method: threads add to a plain number under it, for so short a time that they mostly meet; a waiter that is
// forgotten hangs the case.
TEST_CASE("fork lock: one holder at a time, and no waiter forgotten", "[fork_lock][tsan]") {
  REQUIRE(bdsm::pools::install_fork_guard() == bdsm::Status::ok);
  REQUIRE(ForkGate::install());
  REQUIRE(ForkGate::install());  // a second call registers nothing more
  constexpr int kThreads = 4, kEach = 20000;
  ForkLock lock;
  long sum = 0;
  std::vector<std::thread> threads;
  for (int i = 0; i < kThreads; ++i)
    threads.emplace_back([&] {
      for (int k = 0; k < kEach; ++k) {
        const ForkHold hold(lock, "test");
        ++sum;
      }
    });
  for (std::thread& t : threads) t.join();
  CHECK(sum == static_cast<long>(kThreads) * kEach);
}

// Claim: whenever the process forks, the child is refused the lock, or takes it and finds what its last
// holder left, all of it. Method: fork_among with one holder, with more, and with two threads that fork at
// once; and, among enough forks, some children of each kind, so that both ends of the claim were met.
TEST_CASE("fork lock: a child finds it held, or free with everything written under it", "[fork_lock][tsan]") {
  REQUIRE(bdsm::pools::install_fork_guard() == bdsm::Status::ok);
  REQUIRE(ForkGate::install());
  Children ends;
  fork_among(1, 1, kForks, ends);
  fork_among(3, 1, kForks, ends);
  fork_among(2, 2, kForks / 2, ends);
  INFO(ends.whole << " whole, " << ends.refused << " refused, " << ends.mixed << " mixed, " << ends.other
                  << " other");
  CHECK(ends.mixed == 0);
  CHECK(ends.other == 0);
  if (kForks < 100) return;  // too few to ask for one of each
  CHECK(ends.whole > 0);
  CHECK(ends.refused > 0);
}
