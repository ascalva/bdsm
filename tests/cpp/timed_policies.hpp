#pragma once
// -- Tests / The real-time pool's timed spin on the test pool -----------------------------------------------
// OBJECT:    TimedWith<Hooks>, pools/timed_spin.hpp's TimedSpin as a wait policy for TestPool
//            (test_pool.hpp), and its two forms: PoolTimedSpin, TimedSpin alone, and HookedTimedSpin, with
//            the test pool's hooks at the switch points; timed_waits(), the process's count of the waits
//            they timed.
// INVARIANT: a job runs under TimedWith as under the real-time pool's own TimedSpin: the same waits, the
//            same counter reads, the same records, participant 0's waits alone timed; nothing here orders
//            the job's data (the record is a member written by its owner, the count relaxed), so a
//            ThreadSanitizer run under PoolTimedSpin counts as SpinWait's does.
// ENFORCED:  static: both are rt::WaitPolicy and TimedSpin's kRealtime is theirs; test: test_mutants.cpp
//            (every protocol mutant that SpinWait's runs catch is caught under these too), T21's Leg A
//            (t21/candidates.hpp's Policy::timed_spin and Policy::elastic_timed) and its real-time cases.
// SEE:       pools/include/bdsm/pools/timed_spin.hpp (TimedSpin, WaitClock); test_pool.hpp (TestPool,
//            TestHooks, HookedSpinWait); block_pool.hpp (the real-time pool, which owns its records).
//
// Why a policy of its own. A pool hands each participant's job a pointer, the wait context. The real-time
// pool's points at that participant's WaitClock, which TimedSpin writes and the pool reads after the block;
// the test pool's points at its own per-participant state, which its hooks read. So here the record is a
// member of the policy object, one per participant and job, and the wait context goes to the hooks.

#include <atomic>
#include <cstdint>

#include "bdsm/pools/park_wait.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/rt/sync.hpp"

#include "test_pool.hpp"

namespace bdsmtest::pool {

/// The waits TimedWith's records have timed in this process, of every participant 0 and job so far. Relaxed:
/// a count, added to as each job's policy ends, which orders nothing.
inline std::atomic<std::uint64_t> timed_waits{0};

/// TimedSpin as the real-time pool's jobs run it, for TestPool, whose wait_ctx points at its own
/// per-participant state and not at a WaitClock: the record is a member, one per participant and job,
/// timed as the real-time pool times participant 0's (TimedSpin itself times that participant alone), with
/// Hooks at the switch points as HookedSpin has them (NoWaitHooks: none). Its waits, counter reads and
/// records are TimedSpin's own. Never copied: the timed spin points into it.
template <bdsm::pools::WaitHooks Hooks>
class TimedWith {
 public:
  static constexpr bool kSerial = false;   ///< any number of participants
  static constexpr bool kRealtime = true;  ///< TimedSpin's: it never blocks
  /// The hooks from wait_ctx, the timed spin on the member record.
  explicit TimedWith(void* wait_ctx) noexcept : hooks_(wait_ctx), spin_(armed(clock_)) {}
  /// The job's timed waits, added to the process's count.
  ~TimedWith() {
    timed_waits.fetch_add(clock_.waits.load(std::memory_order_relaxed), std::memory_order_relaxed);
  }
  TimedWith(const TimedWith&) = delete;
  TimedWith& operator=(const TimedWith&) = delete;
  /// The hooks' advice.
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) noexcept {
    return hooks_.before_claim(at);
  }
  /// The hooks, then the timed spin's unit count.
  void unit_boundary(const bdsm::rt::SwitchPoint& at) noexcept {
    hooks_.unit_boundary(at);
    spin_.unit_boundary(at);
  }
  /// The timed spin's wait, between the hooks' marks.
  template <class Done>
  void wait_for(const bdsm::rt::SwitchPoint& at, Done&& done, bdsm::rt::Progress& progress) noexcept {
    hooks_.wait_begin(at);
    spin_.wait_for(at, done, progress);
    hooks_.wait_end(at);
  }
  /// The timed spin's (nothing).
  void signal(bdsm::rt::Progress& progress) noexcept { spin_.signal(progress); }
  /// The timed spin's (a cpu_relax).
  void relax() noexcept { spin_.relax(); }

 private:
  /// `clock` with participant 0's waits timed, for TimedSpin's constructor.
  static void* armed(bdsm::pools::WaitClock& clock) noexcept {
    clock.timed = true;
    return &clock;
  }
  Hooks hooks_;                   ///< the switch points' hooks (NoWaitHooks, or the test pool's)
  bdsm::pools::WaitClock clock_;  ///< this participant's record in this job
  bdsm::pools::TimedSpin spin_;   ///< the real-time pool's policy, on clock_
};

/// TimedSpin alone: SpinWait's counterpart.
using PoolTimedSpin = TimedWith<bdsm::pools::NoWaitHooks>;
/// TimedSpin with the test pool's hooks: HookedSpinWait's counterpart.
using HookedTimedSpin = TimedWith<TestHooks>;
static_assert(bdsm::rt::WaitPolicy<PoolTimedSpin> && bdsm::rt::WaitPolicy<HookedTimedSpin>);
static_assert(PoolTimedSpin::kRealtime == bdsm::pools::TimedSpin::kRealtime);

}  // namespace bdsmtest::pool
