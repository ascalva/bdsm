#pragma once
// -- Pools / escape: the marks of a named escape, a nonblocking function allowed one blocking call ----------
// OBJECT:    the two marks every named escape in pools/ carries: BDSM_POOLS_ESCAPE_BEGIN/END, a scoped
//            pragma that exempts the function definitions between them from -Wfunction-effects, and
//            RealtimeOff, which turns RealtimeSanitizer off for an escape's body; and BDSM_POOLS_RTSAN,
//            defined where the build runs RealtimeSanitizer.
// INVARIANT: an escape is a function declared nonblocking (BDSM_NONBLOCKING) whose body makes one
//            blocking call, under RealtimeOff; the macros' only other use is around calls that do not
//            block but carry no annotation, without RealtimeOff, so that RealtimeSanitizer polices them;
//            -Wfunction-effects stays on everywhere outside the two macros; RealtimeOff disables the
//            sanitizer for its own scope only, and is an empty object in a build without
//            -fsanitize=realtime; the macros expand to nothing where the compiler has no
//            -Wfunction-effects.
// ENFORCED:  static: pools/header_check.cpp compiles an escape (RealtimeOff in a nonblocking body
//            between the macros) and the escapes of park_wait.hpp, with the core's rules, so
//            -Wfunction-effects (clang 20+) rejects a blocking call anywhere else; test: CI's rtsan
//            job runs the test pool's "[rtsan]" cases, whose begin_block wake is an escape, and
//            rtsan_pool_canary, which passes only when a worker's allocation inside a job (no escape)
//            is reported; review: every escape is named and counted (ADR-0003 5.2's protocol notes), and
//            the real-time path has one, begin_block's wake; the calls without an annotation are the
//            macOS workgroups' (pools/workgroups; 5.2's P6 note, item (e), and 5.6's retain), and a
//            thread's reads of its own name (caller_class.hpp) and of the clock (plugin/common).
// SEE:       ADR-0003 5.2's protocol note of 2026-12-19, question 2(a) (a park and a wake as named
//            escapes), and its P6 note of 2026-12-20, item (j) (the offline pool's run() wake); 5.8
//            and 7.2 (the one wake on the real-time path, and how it is policed); park_wait.hpp (park
//            and wake); tests/cpp/test_pool.hpp (the test pool's begin_block wake).
//
// The audio path is nonblocking: every job body and every function the audio thread calls in a block
// is declared BDSM_NONBLOCKING ([[clang::nonblocking]], bdsm/config.hpp), which promises no allocation,
// lock, system call or other blocking call. Two tools hold the promise: clang's -Wfunction-effects at
// compile time (clang 20 and later), and RealtimeSanitizer at run time (the rtsan preset), which
// reports a blocking call made anywhere inside a nonblocking function's call.
//
// The pools need a few blocking calls on those paths all the same, each one decided and named: the
// wake of parked workers in begin_block, the one escape on the real-time path (ADR-0003 5.8, Q3);
// and, in the pools that are not real time, ParkWait's park and wake inside jobs and the offline
// pool's wake in run() (5.2's protocol notes). Such a call sits in a function of its own, a named
// escape, still declared nonblocking (so its callers stay nonblocking), with both tools told about
// it:
//
//   BDSM_POOLS_ESCAPE_BEGIN
//   /// What it does, and why it may block.
//   inline void wake(std::atomic<std::uint32_t>& word) noexcept BDSM_NONBLOCKING {
//     [[maybe_unused]] const RealtimeOff off{};  // RealtimeSanitizer off for this body
//     word.notify_all();                          // the one blocking call
//   }
//   BDSM_POOLS_ESCAPE_END
//
// - BDSM_POOLS_ESCAPE_BEGIN/END push the compiler's diagnostic state, ignore -Wfunction-effects, and
//   pop it: the static half. They enclose whole function definitions, so a reader sees at once which
//   functions are exempt, and nothing else is.
// - RealtimeOff holds RealtimeSanitizer's ScopedDisabler (__rtsan::ScopedDisabler, from
//   sanitizer/rtsan_interface.h) for the body's scope: the dynamic half. Without it the sanitizer
//   would report the escape's own system call (the futex or __ulock call behind the wake).
// Review counts the escapes: a new one is a decision, recorded in ADR-0003 (5.2's notes).
//
// The marks' second use. Some of the system's calls do not block, or are documented as real-time safe, but
// carry no annotation that says so, and -Wfunction-effects refuses them in a nonblocking function like any
// other. On macOS those are the workers' workgroup calls, which the ADR allows them (a join, a leave, a
// start, a finish), and the retain the audio thread takes on a host's workgroup; on every system, a thread's
// reads of its own registers and memory (pthread_self and the like, mach_absolute_time). They stand between
// the two macros as well, but without RealtimeOff: RealtimeSanitizer stays on in them, and reports the free
// or the lock that should not be there.
//
// Not here: the escapes themselves (park_wait.hpp: park and wake; the pools: begin_block's wake); the
// workgroups' calls (pools/workgroups: work_interval.hpp, workgroup_ring.hpp); what nonblocking means and
// where the rule comes from (bdsm/config.hpp; ADR-0003 5.8 and 7.2).

#include "bdsm/config.hpp"

// RealtimeSanitizer's interface, where the build runs it (-fsanitize=realtime): BDSM_POOLS_RTSAN then
// says so, and RealtimeOff below can turn it off for an escape's body.
#if defined(__has_feature)
#if __has_feature(realtime_sanitizer)
#include <sanitizer/rtsan_interface.h>
#define BDSM_POOLS_RTSAN 1
#endif
#endif

// An escape's body: a function declared nonblocking (BDSM_NONBLOCKING) whose body makes a blocking
// call, with -Wfunction-effects off between the two macros only. Each use is a named escape (2(a)),
// which review counts. Elsewhere than in Clang with -Wfunction-effects both expand to nothing.
#if defined(__clang__) && defined(__has_warning)
#if __has_warning("-Wfunction-effects")
#define BDSM_POOLS_ESCAPE_BEGIN \
  _Pragma("clang diagnostic push") _Pragma("clang diagnostic ignored \"-Wfunction-effects\"")
#define BDSM_POOLS_ESCAPE_END _Pragma("clang diagnostic pop")
#endif
#endif
#ifndef BDSM_POOLS_ESCAPE_BEGIN
#define BDSM_POOLS_ESCAPE_BEGIN
#define BDSM_POOLS_ESCAPE_END
#endif

namespace bdsm::pools {

// ===========================================================================================================
// RealtimeOff: the sanitizer off for an escape's body
// ===========================================================================================================

/// RealtimeSanitizer off for its scope (__rtsan::ScopedDisabler), in an escape's body only; nothing
/// without -fsanitize=realtime.
struct RealtimeOff {
#if defined(BDSM_POOLS_RTSAN)
  __rtsan::ScopedDisabler off;  ///< the sanitizer's checks off until this object ends
#endif
};

}  // namespace bdsm::pools
