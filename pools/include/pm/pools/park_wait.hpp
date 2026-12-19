#pragma once
// ParkWait: the job protocol's wait policy that spins, then parks (ADR-0003 5.3; 5.2's protocol note
// of 2026-12-19, question 2(a) and (c); the P3 plan, P3.2). It is for every participant count above
// the cores, where a pure spin can stall: pmrender, pmcore and the tests' pools now, P6's bindings
// and the plugin's offline bounce later. It is never on the real-time path: kRealtime is false, so
// the real-time pool, which static-asserts Wait::kRealtime, cannot instantiate it.
//
// This header-only target (pm::pools) lives outside core/ because 5.1 keeps atomic wait out of the
// core: a departure from 5.1's placement, which the protocol note records (question 2(c)).
//
// How it waits. wait_for spins Spins times on its predicate, then parks on the job plan's progress
// word (rt::Progress) with std::atomic<uint32_t>::wait, counted in the progress word's sleeper
// count; signal advances the progress word and notifies only when someone sleeps.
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
// The escapes (2(a)). Every job body is nonblocking (5.8, 7.2), and a policy's members are called
// from it, so the park and the notify are its two named escapes: each declared nonblocking, its
// body exempt from -Wfunction-effects by a scoped pragma (PM_POOLS_ESCAPE_BEGIN/END) and run under
// RealtimeSanitizer's ScopedDisabler (RealtimeOff). Nothing else in this header blocks.
//
// The hooks. ParkWait takes the test pool's switch-point hooks as a template parameter (WaitHooks),
// so the tests' seeded controls and watchdog run above the cores too; the default, NoWaitHooks, does
// nothing and inlines away.

#include <atomic>
#include <concepts>
#include <cstdint>
#include <type_traits>

#include "pm/config.hpp"
#include "pm/rt/sync.hpp"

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

/// RealtimeSanitizer off for its scope (__rtsan::ScopedDisabler), in an escape's body only; nothing
/// without -fsanitize=realtime.
struct RealtimeOff {
#if defined(PM_POOLS_RTSAN)
  __rtsan::ScopedDisabler off;
#endif
};

PM_POOLS_ESCAPE_BEGIN
/// ParkWait's park, its first escape: sleeps while `word` holds `seen` (std::atomic::wait, relaxed:
/// it orders nothing).
inline void park(std::atomic<std::uint32_t>& word, std::uint32_t seen) noexcept PM_NONBLOCKING {
  [[maybe_unused]] const RealtimeOff off{};
  word.wait(seen, std::memory_order_relaxed);
}
/// ParkWait's wake, its second escape: wakes every sleeper on `word`.
inline void wake(std::atomic<std::uint32_t>& word) noexcept PM_NONBLOCKING {
  [[maybe_unused]] const RealtimeOff off{};
  word.notify_all();
}
PM_POOLS_ESCAPE_END

/// The switch-point hooks a policy may take (the tests' seeded controls and watchdog records; P1.4's
/// interleaving later), each called from job code, so each must be nonblocking: before_claim and
/// unit_boundary as the job code calls the policy's own; wait_begin as a wait starts, wait_park just
/// before each park (a policy that never parks never calls it) and wait_end once the wait is met.
/// Constructed per participant and job from JobCall::wait_ctx.
template <class H>
concept WaitHooks = std::is_nothrow_constructible_v<H, void*> && requires(H& h, const rt::SwitchPoint& at) {
  { h.before_claim(at) } noexcept -> std::same_as<rt::ClaimAdvice>;
  { h.unit_boundary(at) } noexcept;
  { h.wait_begin(at) } noexcept;
  { h.wait_park(at) } noexcept;
  { h.wait_end(at) } noexcept;
};

/// The default hooks: none.
struct NoWaitHooks {
  explicit NoWaitHooks(void* /*wait_ctx*/) noexcept {}
  [[nodiscard]] rt::ClaimAdvice before_claim(const rt::SwitchPoint& /*at*/) noexcept {
    return rt::ClaimAdvice::claim;
  }
  void unit_boundary(const rt::SwitchPoint& /*at*/) noexcept {}
  void wait_begin(const rt::SwitchPoint& /*at*/) noexcept {}
  void wait_park(const rt::SwitchPoint& /*at*/) noexcept {}
  void wait_end(const rt::SwitchPoint& /*at*/) noexcept {}
};
static_assert(WaitHooks<NoWaitHooks>);

/// The spins before a wait parks: about 20-100 us of cpu_relax on Apple silicon and x86-64, longer
/// than most waits on a unit inside a sample, so a participant parks only when it would idle.
inline constexpr std::uint32_t kParkSpins = 4096;

/// Spins, then parks (the file comment). Hooks: the switch-point hooks (NoWaitHooks: none); Spins:
/// the predicate checks before the first park (tests park sooner with a small one).
template <WaitHooks Hooks = NoWaitHooks, std::uint32_t Spins = kParkSpins>
class ParkWait {
 public:
  static constexpr bool kSerial = false;
  static constexpr bool kRealtime = false;  // it parks: never on the real-time pool (2(a))

  explicit ParkWait(void* wait_ctx) noexcept : hooks_(wait_ctx) {}

  [[nodiscard]] rt::ClaimAdvice before_claim(const rt::SwitchPoint& at) noexcept {
    return hooks_.before_claim(at);
  }
  void unit_boundary(const rt::SwitchPoint& at) noexcept { hooks_.unit_boundary(at); }

  /// Returns once done() holds. done() reads the protocol's words (acquire where it moves data,
  /// R7); this function adds no ordering of its own beyond the fences that rule out a lost wakeup.
  template <class Done>
  void wait_for(const rt::SwitchPoint& at, Done&& done, rt::Progress& progress) noexcept {
    hooks_.wait_begin(at);
    for (std::uint32_t i = 0; i < Spins; ++i) {
      if (done()) {
        hooks_.wait_end(at);
        return;
      }
      rt::cpu_relax();
    }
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
  void signal(rt::Progress& progress) noexcept {
    std::atomic_thread_fence(std::memory_order_seq_cst);  // the count before the advance
    progress.word.fetch_add(1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_seq_cst);  // the advance before the sleepers' read
    if (progress.sleepers.load(std::memory_order_relaxed) != 0) wake(progress.word);
  }

  void relax() noexcept { rt::cpu_relax(); }

 private:
  Hooks hooks_;
};

static_assert(rt::WaitPolicy<ParkWait<>>);
static_assert(!ParkWait<>::kRealtime && !ParkWait<>::kSerial);

}  // namespace pm::pools
