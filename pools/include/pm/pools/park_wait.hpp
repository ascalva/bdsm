#pragma once
// -- Pools / ParkWait: the job protocol's wait policy that spins, then parks --------------------------------
// OBJECT:    ParkWait, a wait policy (rt::WaitPolicy) for pools that may run more participants than
//            there are cores: each wait spins a while on its predicate, then parks the thread on the
//            job plan's progress word (std::atomic::wait) until a signal advances the word; its two
//            named escapes, park() and wake(), the only blocking calls in this header; and the
//            switch-point hooks a policy can carry (WaitHooks).
// INVARIANT: no lost wake: a waiter never sleeps through a signal made after the store it waits for;
//            ParkWait adds no ordering the protocol relies on (its words are relaxed and its fences
//            guard no data: the job code's rule R7); it is neither real-time nor serial (kRealtime
//            and kSerial false); nothing in it blocks except park() and wake().
// ENFORCED:  static: the static_asserts below; pools/header_check.cpp compiles the policy inside a
//            nonblocking function with the core's rules, so -Wfunction-effects (clang 20+) sees every
//            blocking call, and only park() and wake() are exempt; test: test_park_wait.cpp's
//            "ParkWait: a wait policy, neither serial nor real-time; its hooks in order; signal
//            advances the word" and "ParkWait: waiters parking on every round lose no wake and see
//            what the signaler wrote"; test_pool.cpp's "ParkWait in the test pool: the serial twin's
//            bits at every P (TSan: P = 2 and 4), parking in jobs" and "no lost wake: ParkWait above
//            the core count under the seeded controls, the watchdog on guard". The signaler's first
//            fence has no test that fails without it (ThreadSanitizer models no fence: PROGRESS.md,
//            P3.2's check, whose planted defect D5 removed it): review keeps it.
// SEE:       ADR-0003 5.3 (spinning and parking); 5.1, and 5.2's protocol note of 2026-12-19, its
//            questions 2(a) (one job function type, the parks as named escapes) and 2(c) (this target
//            outside core/); 5.8 and 7.2 (the audio-path rules and how they are policed);
//            rt/sync.hpp (the WaitPolicy concept, Progress, SpinWait); tests/cpp/test_pool.hpp
//            (TestHooks and HookedParkWait, which use the hooks).
//
// ParkWait: the job protocol's wait policy that spins, then parks (ADR-0003 5.3; 5.2's protocol note
// of 2026-12-19, question 2(a) and (c); the P3 plan, P3.2). It is for every participant count above
// the cores, where a pure spin can stall: the tests' pools now, and pmrender's and pmcore's pools and
// the plugin's offline bounces once they are built (the plan's step P6). It is never on the real-time
// path: kRealtime is false, so the plugin's real-time pool, which is to static-assert
// Wait::kRealtime, cannot instantiate it.
//
// This header-only target (pm::pools) lives outside core/ because 5.1 keeps atomic wait out of the
// core: a departure from 5.1's placement, which the protocol note records (question 2(c)). It is not
// built for the Cortex-M7.
//
// How it waits. wait_for spins Spins times on its predicate, then parks on the job plan's progress
// word (rt::Progress) with std::atomic<uint32_t>::wait, counted in the progress word's sleeper
// count; signal advances the progress word and notifies only when someone sleeps. In order:
//
//   a waiter (wait_for, after its Spins checks)        a signaler (signal, after the job code's store)
//   1  sleepers += 1, relaxed                           1  a seq_cst fence
//   2  seen = word, relaxed                             2  word += 1, relaxed (a read-modify-write)
//   3  a seq_cst fence                                  3  a seq_cst fence
//   4  done() re-checked; if it holds, skip 5           4  sleepers, relaxed; if not 0, wake(word)
//   5  park while word == seen
//   6  sleepers -= 1; leave if done(), else from 1 again
//
// It carries no ordering the protocol relies on. With default (seq_cst) operations, a signal that
// advances the progress word and a waiter that returns from its wait would give ThreadSanitizer a
// happens-before edge from the completing unit to the waiter, and that edge would hide a count
// stored relaxed (mutant M5) whenever the driver parked before the count arrived. So:
// - the progress word and the sleeper count use relaxed operations only;
// - the lost wakeup is ruled out by seq_cst fences, which guard no data (R7) and which TSan does
//   not model. A signaler's count was stored (release) by the job code before signal(); signal then
//   fences, advances the word, fences, and reads the sleeper count. A waiter counts itself, loads
//   the word, fences, re-checks its predicate, and only then parks, on the value it loaded. If the
//   waiter's fence comes first in the fences' total order, the signaler's read of the sleeper count
//   sees the waiter and its advance follows the value the waiter loaded, so its notify wakes it;
//   otherwise the waiter's re-check sees the count. Both of the signaler's fences are needed:
//   without the first, a waiter that read the new word could miss the count and sleep through the
//   notify;
// - the counts' release stores and acquire loads stay the protocol's only edges.
// The standard library's atomic wait may still synchronize inside, on words of its own, so the
// protocol's TSan evidence comes from SpinWait's runs; ParkWait's own show that it adds no race and
// loses no wake.
//
// (Mutant M5 is the protocol mutant that stores a completion count relaxed: scripts/mutants. "The
// waiter's fence comes first" means: before the signaler's first fence, in the single total order
// of all seq_cst fences. All seq_cst fences fall in that order, and C++20's coherence rules then give
// either case its conclusion.)
//
// The escapes (2(a)). Every job body is nonblocking (5.8, 7.2), and a policy's members are called
// from it, so the park and the notify are its two named escapes: each declared nonblocking, its
// body exempt from -Wfunction-effects by a scoped pragma (PM_POOLS_ESCAPE_BEGIN/END) and run under
// RealtimeSanitizer's ScopedDisabler (RealtimeOff). Nothing else in this header blocks.
//
// The hooks. ParkWait takes the test pool's switch-point hooks as a template parameter (WaitHooks),
// so the tests' seeded controls and watchdog run above the cores too; the default, NoWaitHooks, does
// nothing and inlines away.
//
// Not here: the switch points and the concept (rt/sync.hpp); the pools' own parking between blocks
// and begin_block's wake, which use the same fence pairing on a block word (tests/cpp/test_pool.hpp;
// rt/executor.hpp, Executor::begin_block).

#include <atomic>
#include <concepts>
#include <cstdint>
#include <type_traits>

#include "pm/config.hpp"
#include "pm/rt/sync.hpp"

// RealtimeSanitizer's interface, where the build runs it (-fsanitize=realtime): PM_POOLS_RTSAN then
// says so, and RealtimeOff below can turn it off for an escape's body.
#if defined(__has_feature)
#if __has_feature(realtime_sanitizer)
#include <sanitizer/rtsan_interface.h>
#define PM_POOLS_RTSAN 1
#endif
#endif

// An escape's body: a function declared nonblocking (PM_NONBLOCKING) whose body makes a blocking
// call, with -Wfunction-effects off between the two macros only. Each use is a named escape (2(a)),
// which review counts. Elsewhere than in Clang with -Wfunction-effects both expand to nothing.
#if defined(__clang__) && defined(__has_warning)
#if __has_warning("-Wfunction-effects")
#define PM_POOLS_ESCAPE_BEGIN \
  _Pragma("clang diagnostic push") _Pragma("clang diagnostic ignored \"-Wfunction-effects\"")
#define PM_POOLS_ESCAPE_END _Pragma("clang diagnostic pop")
#endif
#endif
#ifndef PM_POOLS_ESCAPE_BEGIN
#define PM_POOLS_ESCAPE_BEGIN
#define PM_POOLS_ESCAPE_END
#endif

namespace pm::pools {

// ===========================================================================================================
// The two escapes: park and wake
// ===========================================================================================================

/// RealtimeSanitizer off for its scope (__rtsan::ScopedDisabler), in an escape's body only; nothing
/// without -fsanitize=realtime.
struct RealtimeOff {
#if defined(PM_POOLS_RTSAN)
  __rtsan::ScopedDisabler off;  ///< the sanitizer's checks off until this object ends
#endif
};

PM_POOLS_ESCAPE_BEGIN
/// ParkWait's park, its first escape: sleeps while `word` holds `seen` (std::atomic::wait, relaxed:
/// it orders nothing).
/// It returns once the word differs from `seen` (after a notify, or at once if it already differs);
/// a spurious return is harmless, since the caller re-checks its predicate. It may block in the
/// kernel (one __ulock call on macOS, a futex on Linux: ADR-0003 5.3).
inline void park(std::atomic<std::uint32_t>& word, std::uint32_t seen) noexcept PM_NONBLOCKING {
  [[maybe_unused]] const RealtimeOff off{};
  word.wait(seen, std::memory_order_relaxed);
}
/// ParkWait's wake, its second escape: wakes every sleeper on `word`.
/// Every one, since the word is one per job plan and its sleepers wait for different things: each
/// re-checks its own predicate and parks again if it is not met. It may make a system call.
inline void wake(std::atomic<std::uint32_t>& word) noexcept PM_NONBLOCKING {
  [[maybe_unused]] const RealtimeOff off{};
  word.notify_all();
}
PM_POOLS_ESCAPE_END

// ===========================================================================================================
// Switch-point hooks
// ===========================================================================================================

/// The switch-point hooks a policy may take (the tests' seeded controls and watchdog records; P1.4's
/// interleaving later), each called from job code, so each must be nonblocking: before_claim and
/// unit_boundary as the job code calls the policy's own; wait_begin as a wait starts, wait_park just
/// before each park (a policy that never parks never calls it) and wait_end once the wait is met.
/// Constructed per participant and job from JobCall::wait_ctx.
/// (P1.4 is the plan's step that builds the deterministic interleaving executor, ADR-0003 7.4.)
template <class H>
concept WaitHooks = std::is_nothrow_constructible_v<H, void*> && requires(H& h, const rt::SwitchPoint& at) {
  { h.before_claim(at) } noexcept -> std::same_as<rt::ClaimAdvice>;
  { h.unit_boundary(at) } noexcept;
  { h.wait_begin(at) } noexcept;
  { h.wait_park(at) } noexcept;
  { h.wait_end(at) } noexcept;
};

/// The default hooks: none.
/// Each member does nothing (before_claim always advises claim), so ParkWait<> inlines them away.
struct NoWaitHooks {
  /// Nothing to construct.
  explicit NoWaitHooks(void* /*wait_ctx*/) noexcept {}
  /// Always claim.
  [[nodiscard]] rt::ClaimAdvice before_claim(const rt::SwitchPoint& /*at*/) noexcept {
    return rt::ClaimAdvice::claim;
  }
  void unit_boundary(const rt::SwitchPoint& /*at*/) noexcept {}  ///< nothing
  void wait_begin(const rt::SwitchPoint& /*at*/) noexcept {}     ///< nothing
  void wait_park(const rt::SwitchPoint& /*at*/) noexcept {}      ///< nothing
  void wait_end(const rt::SwitchPoint& /*at*/) noexcept {}       ///< nothing
};
static_assert(WaitHooks<NoWaitHooks>);

// ===========================================================================================================
// ParkWait
// ===========================================================================================================

/// The spins before a wait parks: about 20-100 us of cpu_relax on Apple silicon and x86-64, longer
/// than most waits on a unit inside a sample, so a participant parks only when it would idle.
/// (That duration is an estimate; no measurement of it is recorded. Each spin checks the predicate
/// once and makes one cpu_relax.)
inline constexpr std::uint32_t kParkSpins = 4096;

/// Spins, then parks (the file comment). Hooks: the switch-point hooks (NoWaitHooks: none); Spins:
/// the predicate checks before the first park (tests park sooner with a small one).
/// A participant constructs one per job from JobCall::wait_ctx, which only the hooks read. Called
/// only from the job code's nonblocking functions, on the participant's own thread.
template <WaitHooks Hooks = NoWaitHooks, std::uint32_t Spins = kParkSpins>
class ParkWait {
 public:
  static constexpr bool kSerial = false;    ///< any number of participants
  static constexpr bool kRealtime = false;  ///< it parks: never on the real-time pool (2(a))

  /// The hooks are built from wait_ctx (NoWaitHooks ignores it).
  explicit ParkWait(void* wait_ctx) noexcept : hooks_(wait_ctx) {}

  /// The hooks' advice (NoWaitHooks: always claim).
  [[nodiscard]] rt::ClaimAdvice before_claim(const rt::SwitchPoint& at) noexcept {
    return hooks_.before_claim(at);
  }
  /// The hooks' call at a unit's start or end.
  void unit_boundary(const rt::SwitchPoint& at) noexcept { hooks_.unit_boundary(at); }

  /// Returns once done() holds. done() reads the protocol's words (acquire where it moves data,
  /// R7); this function adds no ordering of its own beyond the fences that rule out a lost wakeup.
  template <class Done>
  void wait_for(const rt::SwitchPoint& at, Done&& done, rt::Progress& progress) noexcept {
    hooks_.wait_begin(at);
    // 1. Spin: most waits inside a sample end well within Spins checks, and spinning costs no
    //    system call.
    for (std::uint32_t i = 0; i < Spins; ++i) {
      if (done()) {
        hooks_.wait_end(at);
        return;
      }
      rt::cpu_relax();
    }
    // 2. Park, under the sleeper count, with the fence pairing of the overview; after each return
    //    from the park (a wake, or a spurious return) check again, and park again if not met.
    for (;;) {
      progress.sleepers.fetch_add(1, std::memory_order_relaxed);                 // counts itself,
      const std::uint32_t seen = progress.word.load(std::memory_order_relaxed);  // loads the word,
      std::atomic_thread_fence(std::memory_order_seq_cst);                       // fences,
      const bool met = done();                                                   // re-checks its predicate,
      if (!met) {
        hooks_.wait_park(at);
        park(progress.word, seen);  // and only then parks, on the value it loaded
      }
      progress.sleepers.fetch_sub(1, std::memory_order_relaxed);
      if (met || done()) break;
    }
    hooks_.wait_end(at);
  }

  /// After a store someone may wait on (the job code has made it: a count's release store, a release
  /// word, a capture, a claim): fence, advance the word, fence, read the sleeper count, and wake only
  /// if someone sleeps. The word is advanced by a read-modify-write, so it changes whoever else
  /// signals at once (a lost increment could leave it at the value a waiter loaded).
  /// Costs no system call when nobody sleeps: the usual case inside a block.
  void signal(rt::Progress& progress) noexcept {
    std::atomic_thread_fence(std::memory_order_seq_cst);  // the count before the advance
    progress.word.fetch_add(1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_seq_cst);  // the advance before the sleepers' read
    if (progress.sleepers.load(std::memory_order_relaxed) != 0) wake(progress.word);
  }

  /// The spin hint (rt::cpu_relax).
  void relax() noexcept { rt::cpu_relax(); }

 private:
  Hooks hooks_;  ///< the switch-point hooks, per participant and job
};

static_assert(rt::WaitPolicy<ParkWait<>>);
static_assert(!ParkWait<>::kRealtime && !ParkWait<>::kSerial);

}  // namespace pm::pools
