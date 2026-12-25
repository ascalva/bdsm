// -- Resonators / block tables: the numbers of a string's block, with 32 digits, rounded once ---------------
// OBJECT:    make_block_tables: from a bank's coefficients the columns that block_kernels.hpp reads, and the
//            string's answers to the bridge's moves inside a block.
// INVARIANT: every number is worked out in la::Dd and rounded to double once, at the end; places beyond the
// last
//            partial stay zero.
// ENFORCED:  test: test_block_strings.cpp ("a block is the string's own step taken B times", "the tables are
// the
//            exact numbers rounded once"); structural (put() is the only way into the table).
// SEE:       block_tables.hpp (the formulas and their derivation); block_kernels.hpp (the columns, and why
// slow
//            partials hold others); ADR-0017 A.1, A.3; la/dd.hpp.
//
// Per partial, in this order: the bank's small step as a 2 x 2 map, to the power K the sample's map A, what a
// move of the end leaves in the state (b), what the state pushes (g); from these the recursion's two numbers,
// the map over the block and its companions; and last the partial's part of the answers, by letting b run
// through the block once.

#include "bdsm/resonators/block_tables.hpp"

#include <array>
#include <cstddef>
#include <span>

#include "bdsm/la/dd.hpp"

namespace bdsm {

namespace {

using la::Dd;
using la::Dd2x2;

/// One small step of a partial with nothing acting on it, from the bank's own numbers (ADR-0001 2.1):
/// v+ = v - c_q (q + h v) - delta v and q+ = q + h (v + v+). h is half a small step.
Dd2x2 small_step(double c_q, double delta, double h) noexcept {
  Dd2x2 a;
  a.vq = -Dd(c_q);
  a.vv = Dd(1.0) - Dd(c_q) * Dd(h) - Dd(delta);
  a.qq = Dd(1.0) + Dd(h) * a.vq;
  a.qv = Dd(h) * (Dd(1.0) + a.vv);
  return a;
}

/// 1 + p - t of a map with trace t and determinant p: for a slow partial close to the square of its angle per
/// sample, and here exact to 32 digits although it is a small difference.
Dd by_difference(const Dd2x2& a) noexcept { return Dd(1.0) + (a.qq * a.vv - a.qv * a.vq) - (a.qq + a.vv); }

/// The sample's map A of partial i.
Dd2x2 sample_map(const BlockSource& s, std::size_t i) noexcept {
  return la::power(small_step(s.c_q[i], s.delta[i], s.half), s.steps);
}

}  // namespace

template <int B>
int make_block_tables(const BlockSource& s, std::span<double> table, std::span<double, B> answers) noexcept {
  const std::size_t partials = s.mass.size();
  // 1. Which chunks go by differences: all up to the last one that holds a slow partial.
  std::size_t slow = 0;
  for (std::size_t i = 0; i < partials; ++i)
    if (by_difference(sample_map(s, i)).hi < kSlowAngle * kSlowAngle) slow = i / kBlockLanes + 1;

  std::array<Dd, static_cast<std::size_t>(B)> sums{};
  const Dd w = s.weight;
  const Dd T = s.sample;
  for (std::size_t i = 0; i < partials; ++i) {
    const auto put = [&table, i](int column, Dd x) noexcept {
      table[i / kBlockLanes * static_cast<std::size_t>(kBlockChunk) +
            static_cast<std::size_t>(column) * kBlockLanes + i % kBlockLanes] = x.hi;
    };
    const bool by_differences = i / kBlockLanes < slow;
    const Dd one = 1.0;

    // 2. The sample: its map, what a move of the row leaves in the state, what the state pushes.
    const Dd2x2 A = sample_map(s, i);
    const Dd M = s.end[i];
    Dd bq, bv;
    if (s.steps == 1) {
      bv = -(w * M * Dd(s.y0[i]) / T);  // as the engine's string has it, through the bank's y0
      bq = bv * Dd(s.half);
    } else {
      const Dd half_share = Dd(0.5) * w * M / Dd(s.mass[i]);
      bq = -(half_share * A.qv);
      bv = -(half_share * (one + A.vv));
    }
    const Dd gq = w * M / T * A.vq;
    const Dd gv = w * M / T * (A.vv - one);

    // 3. The recursion's two numbers.
    const Dd t = A.qq + A.vv;
    const Dd p = A.qq * A.vv - A.qv * A.vq;
    put(kTrace, by_differences ? -by_difference(A) : t);
    put(kDet, by_differences ? p : -p);

    // 4. The map over the block, each entry as two doubles.
    const Dd2x2 AB = la::power(A, B);
    put(kMapQQ, AB.qq), put(kRestQQ, AB.qq.lo);
    put(kMapQV, AB.qv), put(kRestQV, AB.qv.lo);
    put(kMapVQ, AB.vq), put(kRestVQ, AB.vq.lo);
    put(kMapVV, AB.vv), put(kRestVV, AB.vv.lo);

    // 5. What the tail's two running numbers leave: b s(B-1) + c s(B-2), with c = (A - t) b. By differences
    // the
    //    second is s(B-1) - s(B-2) instead, so that c joins b and enters once more with a minus.
    const Dd cq = (A.qq - t) * bq + A.qv * bv;
    const Dd cv = A.vq * bq + (A.vv - t) * bv;
    put(kLastQ, by_differences ? bq + cq : bq), put(kBeforeQ, by_differences ? -cq : cq);
    put(kLastV, by_differences ? bv + cv : bv), put(kBeforeV, by_differences ? -cv : cv);

    // 6. The head's start: the push now, and the next one, or by how much that differs.
    const Dd less = by_differences ? one : Dd(0.0);
    put(kPushQ, gq), put(kNextQ, gq * (A.qq - less) + gv * A.vq);
    put(kPushV, gv), put(kNextV, gq * A.qv + gv * (A.vv - less));

    // 7. The answers: b runs through the block, and pushes in each sample after the first.
    Dd xq = bq;
    Dd xv = bv;
    for (std::size_t r = 1; r < static_cast<std::size_t>(B); ++r) {
      sums[r] += gq * xq + gv * xv;
      const Dd q1 = A.qq * xq + A.qv * xv;
      xv = A.vq * xq + A.vv * xv;
      xq = q1;
    }
  }
  for (std::size_t r = 0; r < static_cast<std::size_t>(B); ++r) answers[r] = sums[r].hi;
  return static_cast<int>(slow);
}

template int make_block_tables<8>(const BlockSource&, std::span<double>, std::span<double, 8>) noexcept;
template int make_block_tables<16>(const BlockSource&, std::span<double>, std::span<double, 16>) noexcept;

}  // namespace bdsm
