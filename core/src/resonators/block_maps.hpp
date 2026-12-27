#pragma once
// -- Resonators / block maps: one step of a partial with 32 digits, for the makers of block tables ----------
// OBJECT:    the map of a partial's small step from the bank's own coefficients; the small number by which a
//            slow partial's recursion goes, and which chunks go so; a whole sample of a free string's partial
//            as its row sees it; and the columns of a partial in the table that block_kernels.hpp runs,
//            whatever kind of partial it is.
// INVARIANT: all are the exact numbers of the stored doubles, to 32 digits, and a table's rounded once.
// ENFORCED:  test: test_block_strings.cpp ("the tables are the exact numbers rounded once"), and
//            test_block_dampers.cpp and test_pair_damper.cpp, whose reference steps the partials without
//            these maps.
// SEE:       block_tables.cpp, block_touch.cpp, own_partials.cpp and junctions/pair_damper.cpp, which alone
//            include it; la/dd.hpp; ADR-0001 2.1 (the step); ADR-0017 A.1 (a block's columns).

#include <array>
#include <cstddef>
#include <span>

#include "bdsm/la/dd.hpp"
#include "bdsm/resonators/block_kernels.hpp"
#include "bdsm/resonators/block_partials.hpp"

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

namespace bdsm {

/// The small step of partial i of a string.
[[nodiscard]] inline la::Dd2x2 small_step(const BlockSource& s, std::size_t i) noexcept {
  return la::small_step(s.c_q[i], s.delta[i], s.half);
}

/// How many chunks of a string of `partials` partials go by differences, if partial i goes by the map
/// map_of(i): all up to the last one with a partial that this map turns by less than kSlowAngle.
template <class MapOf>
[[nodiscard]] int slow_chunks(std::size_t partials, MapOf&& map_of) noexcept {
  std::size_t slow = 0;
  for (std::size_t i = 0; i < partials; ++i)
    if (la::by_difference(map_of(i)).hi < kSlowAngle * kSlowAngle) slow = i / kBlockLanes + 1;
  return static_cast<int>(slow);
}

/// A sample of a free string's partial, as the string's row sees it (block_tables.hpp): x+ = map x + (bq, bv)
/// d, with d the change of the row's speed in the sample, and a push of (gq, gv) x on the row.
struct SampleStep {
  la::Dd2x2 map;  ///< A, the small step taken K times
  la::Dd bq;      ///< what a move of one leaves in the place [s]
  la::Dd bv;      ///< and in the speed
  la::Dd gq;      ///< what a place of one pushes [N/m]
  la::Dd gv;      ///< and a speed of one [kg/s]
};
/// The sample of partial i of a string.
[[nodiscard]] inline SampleStep sample_step(const BlockSource& s, std::size_t i) noexcept {
  using la::Dd;
  const Dd one = 1.0;
  const Dd w = s.weight;
  const Dd T = s.sample;
  const Dd M = s.end[i];
  SampleStep x;
  x.map = la::power(small_step(s, i), s.steps);
  if (s.steps == 1) {
    x.bv = -(w * M * Dd(s.y0[i]) / T);  // as the engine's string has it, through the bank's y0
    x.bq = x.bv * Dd(s.half);
  } else {
    const Dd half_share = Dd(0.5) * w * M / Dd(s.mass[i]);
    x.bq = -(half_share * x.map.qv);
    x.bv = -(half_share * (one + x.map.vv));
  }
  x.gq = w * M / T * x.map.vq;
  x.gv = w * M / T * (x.map.vv - one);
  return x;
}

/// Writes the coefficients of the partial in place i of a block table (all but its state), and adds its part
/// of the string's answers to the row's moves, h(r) for r = 1 .. B - 1, to answers[r]. In a sample its state
/// goes x+ = A x + (bq, bv) d, d the row's move, and it pushes (gq, gv) x on the row.
template <std::size_t B>
void put_partial(std::span<double> table, std::size_t i, bool by_differences, const la::Dd2x2& A, la::Dd bq,
                 la::Dd bv, la::Dd gq, la::Dd gv, std::array<la::Dd, B>& answers) noexcept {
  using la::Dd;
  const Dd one = 1.0;
  const auto put = [&table, i](int column, Dd x) noexcept {
    table[i / kBlockLanes * static_cast<std::size_t>(kBlockChunk) +
          static_cast<std::size_t>(column) * kBlockLanes + i % kBlockLanes] = x.hi;
  };

  // 1. The recursion's two numbers.
  const Dd t = A.qq + A.vv;
  const Dd p = A.qq * A.vv - A.qv * A.vq;
  put(kTrace, by_differences ? -la::by_difference(A) : t);
  put(kDet, by_differences ? p : -p);

  // 2. The map over the block, each entry as two doubles.
  const la::Dd2x2 AB = la::power(A, static_cast<int>(B));
  put(kMapQQ, AB.qq), put(kRestQQ, AB.qq.lo);
  put(kMapQV, AB.qv), put(kRestQV, AB.qv.lo);
  put(kMapVQ, AB.vq), put(kRestVQ, AB.vq.lo);
  put(kMapVV, AB.vv), put(kRestVV, AB.vv.lo);

  // 3. What the tail's two running numbers leave: b s(B-1) + c s(B-2), with c = (A - t) b. By differences the
  //    second is s(B-1) - s(B-2) instead, so c joins b and enters once more with a minus.
  const Dd cq = (A.qq - t) * bq + A.qv * bv;
  const Dd cv = A.vq * bq + (A.vv - t) * bv;
  put(kLastQ, by_differences ? bq + cq : bq), put(kBeforeQ, by_differences ? -cq : cq);
  put(kLastV, by_differences ? bv + cv : bv), put(kBeforeV, by_differences ? -cv : cv);

  // 4. The head's start: the push now, and the next one, or by how much that differs.
  const Dd less = by_differences ? one : Dd(0.0);
  put(kPushQ, gq), put(kNextQ, gq * (A.qq - less) + gv * A.vq);
  put(kPushV, gv), put(kNextV, gq * A.qv + gv * (A.vv - less));

  // 5. The answers: b runs through the block, and pushes in each sample after the first.
  Dd xq = bq;
  Dd xv = bv;
  for (std::size_t r = 1; r < B; ++r) {
    answers[r] += gq * xq + gv * xv;
    const Dd q1 = A.qq * xq + A.qv * xv;
    xv = A.vq * xq + A.vv * xv;
    xq = q1;
  }
}

}  // namespace bdsm
