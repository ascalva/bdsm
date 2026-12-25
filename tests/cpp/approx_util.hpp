#pragma once
// -- Tests / approx_util: Catch2 tolerances that mean what they say -----------------------------------------
// OBJECT:    within(x, m), a Catch2 Approx matcher with exactly one tolerance, the absolute margin m.
// INVARIANT: within(x, m) accepts a value a only when |a - x| <= m, to the rounding of x + m (Approx tests
//            x + m >= a and a + m >= x in double); it adds no relative tolerance. (For a relative tolerance
//            alone, Catch::Approx(x).epsilon(e) is already exact: its margin defaults to 0.)
// ENFORCED:  by construction (it sets Approx's epsilon to zero); the tests that use it.
// SEE:       Catch2's catch_approx.cpp, Approx::equalityComparisonImpl.
//
// Why it exists. Catch2's Approx passes a value when it is within the margin OR within
// epsilon * (scale + |x|), and its epsilon defaults to 100 times float's epsilon, about 1.19e-5.
// Setting a margin does not turn that relative tolerance off. So a check written as
//
//   CHECK(a == Catch::Approx(x).margin(1e-13));
//
// in double really accepts about 1.2e-5 relative, eight orders of magnitude more than it reads. On
// 2026-12-19, 17 checks in test_modal_bank, test_cluster and test_string_key had that form (among
// them the port contract's f+ = flow_free + Y0 e), and 2 more set no tolerance at all. Each now names
// its tolerance, with a comment saying where its value comes from, or is exact where the value is a
// copy of the same expression.

#include <catch2/catch_approx.hpp>

namespace bdsmtest {

/// Matches a value within the absolute margin `margin` of `expected`, and nothing more:
/// |a - expected| <= margin. Use it where the error's scale is known in the quantity's own units.
inline Catch::Approx within(double expected, double margin) {
  return Catch::Approx(expected).margin(margin).epsilon(0.0);
}

}  // namespace bdsmtest
