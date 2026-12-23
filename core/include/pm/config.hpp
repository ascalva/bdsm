#pragma once
// -- Core / config: the sample type, the status codes, the real-time and inlining marks ---------------------
// OBJECT:    what every core file includes first: the audio path's sample type, the control period,
//            the cache line and the sharing granule, the Status that every call that can fail
//            returns, and the macros that mark nonblocking functions, non-aliasing pointers, and
//            functions kept inline or out of line.
// INVARIANT: sample_t is double unless the build defines PM_FLOAT=1 (then float), and kDoubleBuild
//            says which; real_t is double in both; to_string names every Status; PM_NONBLOCKING is
//            [[clang::nonblocking]] wherever the compiler has the attribute, and nothing elsewhere.
// ENFORCED:  test: test_rt.cpp's "version and sample type are reported" (sample_t and kDoubleBuild in
//            each configuration; CI's float job builds PM_FLOAT) and "the arena keeps its 64-byte
//            alignment and gives a granule-aligned type granules of its own" (kCacheLine 64,
//            kSharingGranule 128); static: to_string's switch has no default, so -Wswitch (in -Wall,
//            an error under PM_WERROR as CI builds) names a Status it misses; PM_NONBLOCKING is
//            checked by -Werror=function-effects in the tests wherever the compiler has it (clang 20+)
//            and at run time by CI's rtsan job (RealtimeSanitizer).
// SEE:       DESIGN.md "Conventions", "Parameter tiers" and "Rules"; ADR-0003 2.1 (the audio path in
//            double), 3.7 and 5.2 (the sharing granule), 5.8 and 7.2 (what nonblocking means here);
//            CMakeLists.txt (the PM_FLOAT and PM_EMBEDDED options); cmake/PmCompilerOptions.cmake
//            (pm_warnings, pm_core_rules).
//
// The few facts the whole build agrees on live in this one header, so that no file defines its own.
//
// The sample type. The audio path runs in double: decided on 2026-12-07, "the whole path in double"
// (ADR-0003 2.1). The CMake option PM_FLOAT defines PM_FLOAT=1 and selects the float configuration,
// a non-default option kept compiling and passing the tests (CI's float job). The core's audio-path
// classes are templates on their sample type (ModalBank<T>, Cluster<T>, StringKey<T>, ...), so a
// configuration only chooses which instantiation sample_t names (the Python bindings' StringKey,
// for one); what is double by design (the coefficient design, the junction and contact solves, the
// audits, the facade's StubPiano and the safety limiter's curve) stays double in both.
//
// The control period. Control-rate work (DESIGN.md's Tier B: tension, stiffness, positions, damper
// engagement) runs once every kControlPeriod = 32 samples: a ModalBank's control_tick, the engine
// facade's on_control_tick, and the jobs of the parallel engine, none of which crosses a tick
// (job.hpp, its rule R10).
//
// Status. The core uses no exceptions (it builds with -fno-exceptions and -fno-rtti: pm_core_rules),
// so every call that can fail returns a Status: at plan time, and on the audio thread too
// (Executor::run and JobPlan::run return one).
//
// The cache line and the sharing granule. kCacheLine, 64 bytes, is the arena's alignment
// (arena.hpp). kSharingGranule, 128 bytes, Apple silicon's cache line, is the memory that atomic
// words written by different threads must not share: one atomic update took 7.6-11.8 ns with
// another thread's word in its 128-byte line, and 2.0 ns on lines of its own (ADR-0003 3.7).
//
// The marks. PM_NONBLOCKING is clang's [[clang::nonblocking]]: on a function it promises no
// allocation, lock, system call or other blocking call. -Wfunction-effects checks the promise at
// compile time (pm_warnings enables it where the compiler has it, and the tests make it an error),
// and RealtimeSanitizer (the rtsan preset) at run time. PM_RESTRICT promises that a pointer is the
// only way a function reaches what it points to. PM_ALWAYS_INLINE and PM_NOINLINE fix where a
// function's machine code lives.
//
// Not here: the floating-point rules (fp.hpp: a multiply-add is fused only where the source writes
// fmadd); the arena (rt/arena.hpp); the job protocol's words and wait policies (rt/sync.hpp).

#include <cstddef>
#include <cstdint>

namespace pm {

// ===========================================================================================================
// The sample type
// ===========================================================================================================

// The audio path is double (decided 2026-12-07: "the whole path in double"). PM_FLOAT=1, from
// the CMake option PM_FLOAT, selects the non-default float configuration (the overview above).
#if defined(PM_FLOAT) && PM_FLOAT
/// False in the float configuration (PM_FLOAT): version.cpp's sample_type_name() reports it.
inline constexpr bool kDoubleBuild = false;
using sample_t = float;  ///< audio-path type in the float configuration (PM_FLOAT)
#else
/// True in the default configuration: the audio path is double.
inline constexpr bool kDoubleBuild = true;
using sample_t = double;  ///< audio-path type
#endif

/// The type of the coefficient math, the junction and contact solves and the audits: double in every
/// configuration. (The code writes double for these directly; nothing names real_t yet.)
using real_t = double;  ///< coefficient math, junction and contact solves, audits

// ===========================================================================================================
// Sizes and rates
// ===========================================================================================================

/// The cache line the arena aligns every allocation to, in bytes (Arena::kAlign); the protocol's
/// words use the larger sharing granule (rt::kSharingGranule, below).
inline constexpr std::size_t kCacheLine = 64;
/// Samples per control-rate tick (DESIGN.md's Tier B): a ModalBank's control_tick runs after every
/// kControlPeriod-th step, the facade's on_control_tick before every sample whose index is a
/// multiple of it, and a job (rt/job.hpp) never crosses one (R10).
inline constexpr int kControlPeriod = 32;  ///< samples per control-rate tick (Tier B)

// ===========================================================================================================
// Status: the result of every call that can fail
// ===========================================================================================================

/// Result of anything that can fail: at plan time, and on the audio thread too (Executor::run,
/// JobPlan::run). The core never throws. Each function says which values it returns and whether a
/// refusal changes anything.
enum class Status : std::uint8_t {
  ok = 0,  ///< done
  /// The arena is too small for what is carved from it (a HeapArena whose block could not be
  /// allocated has no room at all); a capacity fixed at init is full (more host rows than
  /// Cluster::Capacity::host_ports at prepare() or a host rebuild; a cluster's string or contact
  /// table full when an assembly builds its key); or a size too large to count (SpscQueue::init).
  out_of_memory,
  /// An argument outside its range: physical (a negative mass) or structural (a bad index, a null
  /// function, a participant count out of range, a job that would cross a control tick).
  invalid_argument,
  /// The derived system would not be passive, so it is refused: for example an admittance that is
  /// not positive semidefinite (Cluster::prepare), a mode design with a negative stiffness or
  /// damping (ModeCoeffs), a Craig-Bampton boundary with a non-positive Schur mass or impedance.
  unstable,
  /// Not in a state to do this now: not initialized, or not prepared since the last configuration
  /// change; an executor's block not open, or already open; a call from inside a job (job.hpp,
  /// R12); the job generations spent (rt/sync.hpp, kMaxGeneration).
  not_ready,
};

/// The enumerator's name, for messages (the Python bindings put it in the exceptions they raise);
/// "unknown" for a value outside the enumeration.
constexpr const char* to_string(Status s) noexcept {
  switch (s) {
    case Status::ok:
      return "ok";
    case Status::out_of_memory:
      return "out_of_memory";
    case Status::invalid_argument:
      return "invalid_argument";
    case Status::unstable:
      return "unstable";
    case Status::not_ready:
      return "not_ready";
  }
  return "unknown";
}

}  // namespace pm

namespace pm::rt {

// ===========================================================================================================
// The sharing granule (the job protocol's words)
// ===========================================================================================================

/// The memory that words written by different participants must not share: Apple silicon's
/// cache line. A claim word, a count or a participant's block is alone in its granules; kCacheLine
/// stays the arena's alignment, and the arena gives a type aligned to this granule granules of its
/// own (ADR-0003 5.2). One atomic update took 7.6-11.8 ns with another thread's word in its
/// 128-byte line and 2.0 ns on lines of its own (ADR-0003 3.7).
inline constexpr std::size_t kSharingGranule = 128;

}  // namespace pm::rt

// ===========================================================================================================
// Marks: nonblocking, restrict, inline or not
// ===========================================================================================================

// [[clang::nonblocking]] marks audio-path functions for clang's function-effect
// analysis (-Wfunction-effects, which pm_warnings enables where the compiler has it) and
// RealtimeSanitizer (the rtsan preset). It is a no-op on compilers without it.
#if defined(__clang__) && defined(__has_cpp_attribute)
#if __has_cpp_attribute(clang::nonblocking)
#define PM_NONBLOCKING [[clang::nonblocking]]
#endif
#endif
#ifndef PM_NONBLOCKING
#define PM_NONBLOCKING
#endif

// PM_RESTRICT on a pointer parameter: nothing else the function reaches aliases what it points to,
// so the compiler may keep values in registers and vectorize (the host update's and the kernels'
// loops). MSVC spells it __restrict, the others __restrict__.
#if defined(_MSC_VER)
#define PM_RESTRICT __restrict
#else
#define PM_RESTRICT __restrict__
#endif

// Inline a small kernel into every caller, or keep one out of line so that every caller runs
// the same machine code.
#if defined(_MSC_VER) && !defined(__clang__)
#define PM_ALWAYS_INLINE __forceinline
#define PM_NOINLINE __declspec(noinline)
#else
#define PM_ALWAYS_INLINE [[gnu::always_inline]] inline
#define PM_NOINLINE [[gnu::noinline]]
#endif
// a trial of ci.yml, never merged
