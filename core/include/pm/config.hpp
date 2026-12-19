#pragma once
// Build-wide configuration: sample type, status codes, real-time annotations.

#include <cstddef>
#include <cstdint>

namespace pm {

// The audio path is double (decided 2026-12-07: "the whole path in double"). PM_FLOAT=1, from
// the CMake option PM_FLOAT, selects the non-default float configuration. Every core class is a
// template on its sample type, so a configuration only chooses the instantiation sample_t
// names; real_t below is double in both.
#if defined(PM_FLOAT) && PM_FLOAT
inline constexpr bool kDoubleBuild = false;
using sample_t = float;  ///< audio-path type in the float configuration (PM_FLOAT)
#else
inline constexpr bool kDoubleBuild = true;
using sample_t = double;  ///< audio-path type
#endif

using real_t = double;  ///< coefficient math, junction and contact solves, audits

inline constexpr std::size_t kCacheLine = 64;
inline constexpr int kControlPeriod = 32;  ///< samples per control-rate tick (Tier B)

/// Result of anything that can fail off the audio thread. The core never throws.
enum class Status : std::uint8_t {
  ok = 0,
  out_of_memory,     ///< the arena is too small
  invalid_argument,  ///< a parameter is out of its physical range
  unstable,          ///< a derived quantity violates passivity (should never happen)
  not_ready,         ///< prepare() has not run since the last configuration change
};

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

/// The memory that words written by different participants must not share: Apple silicon's
/// cache line. A claim word, a count or a participant's block is alone in its granules; kCacheLine
/// stays the arena's alignment, and the arena gives a type aligned to this granule granules of its
/// own (ADR-0003 5.2). One atomic update took 7.6-11.8 ns with another thread's word in its
/// 128-byte line and 2.0 ns on lines of its own (ADR-0003 3.7).
inline constexpr std::size_t kSharingGranule = 128;

}  // namespace pm::rt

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
