#pragma once
// -- Resonators / block maps: one step of a partial with 32 digits, for the makers of block tables ----------
// OBJECT:    the map of a partial's small step from the bank's own coefficients, and the small number by
// which
//            a slow partial's recursion goes.
// INVARIANT: both are the exact numbers of the stored doubles, to 32 digits.
// ENFORCED:  test: test_block_strings.cpp ("the tables are the exact numbers rounded once") and
//            test_block_dampers.cpp, whose reference steps the partials without these maps.
// SEE:       block_tables.cpp and block_touch.cpp, which alone include it; la/dd.hpp; ADR-0001 2.1 (the
// step).

#include "bdsm/la/dd.hpp"

namespace bdsm::la {

/// One small step of a partial with nothing acting on it, from the bank's own numbers (ADR-0001 2.1):
/// v+ = v - c_q (q + h v) - delta v and q+ = q + h (v + v+). h is half a small step.
[[nodiscard]] inline Dd2x2 small_step(double c_q, double delta, double h) noexcept {
  Dd2x2 a;
  a.vq = -Dd(c_q);
  a.vv = Dd(1.0) - Dd(c_q) * Dd(h) - Dd(delta);
  a.qq = Dd(1.0) + Dd(h) * a.vq;
  a.qv = Dd(h) * (Dd(1.0) + a.vv);
  return a;
}

/// 1 + p - t of a map with trace t and determinant p: for a slow partial close to the square of its angle per
/// step, and here exact to 32 digits although it is a small difference.
[[nodiscard]] inline Dd by_difference(const Dd2x2& a) noexcept {
  return Dd(1.0) + (a.qq * a.vv - a.qv * a.vq) - (a.qq + a.vv);
}

}  // namespace bdsm::la
