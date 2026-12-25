#pragma once
// -- Tests / What every passing T21 run shows ---------------------------------------------------------------
// OBJECT:    check_run(), Catch2's checks of one lockstep run's report (driver.hpp's RunReport), which every
//            test of T21 that expects a run to pass makes; precision_name(), a report's precision; and
//            kSanitized, whether the build runs under a memory or thread sanitizer (the sizes shrink there).
// INVARIANT: a run passes only if no sample's records differ and no final state's hash does, over every
//            sample it was given, with every scheduled event taken or refused and at least one job run.
// ENFORCED:  test: test_t21_reference.cpp (injected changes make a run fail), the mutants of scripts/mutants.
// SEE:       driver.hpp (run_lockstep, RunReport); test_t21.cpp, test_t21_random.cpp (the users).
#include <cstdio>
#include <type_traits>

#include <catch2/catch_test_macros.hpp>

#include "t21/driver.hpp"

namespace bdsm::t21 {

/// The build's sanitizer: the cut lengths under any.
inline constexpr bool kSanitized =
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
    true;
#else
    false;
#endif
#else
    false;
#endif

/// "float" or "double": a report's precision.
template <class T>
[[nodiscard]] constexpr const char* precision_name() noexcept {
  return std::is_same_v<T, float> ? "float" : "double";
}

/// Prints the run's report, one line after `tag` (the test log is the record), and checks what every passing
/// run must show.
inline void check_run(const char* tag, const RunReport& r) {
  std::printf("[%s] %s\n", tag, r.summary().c_str());
  INFO(r.summary());
  CHECK(r.ok);
  CHECK(r.samples.samples == r.samples_run);
  CHECK(r.samples.differing_words == 0);
  CHECK(r.final_differences == 0);
  CHECK(r.final_quantities > 0);
  CHECK(r.longest_job <= kMaxJob);
  CHECK(r.taken.total() + r.refused.total() == r.scheduled.total());
  CHECK(r.jobs > 0);
}

}  // namespace bdsm::t21
