// -- Assemblies / board blocks: the tables, made with 32 digits ---------------------------------------------
// OBJECT:    what BoardBlocks prepares at plan time: for each mode the numbers of its two recursions and its
//            map over a block, and for the rows what a push does 0 to B - 1 samples later.
// INVARIANT: every number is worked out from the mode's coefficients, which are taken as exact, in la::Dd
//            (sums of two doubles, about 32 digits), and rounded once at the end. (The map over a block
//            keeps both doubles.)
// ENFORCED:  test_board_blocks.cpp ("... nearer to the exact step than the bank").
// SEE:       board_blocks.hpp (the model and the names); la/dd.hpp (the arithmetic); block_tables.cpp (the
//            same for a string); ADR-0017 A.1 and A.3.
//
// Why 32 digits. A table's error is the same in every block. An error of 1e-16 in the map over a block would
// add up, block after block, to a mode that swings a little too fast or dies a little too soon, where the
// rounding of a step goes this way and that. So the tables have to be better than the arithmetic that uses
// them.

#include "bdsm/assemblies/board_blocks.hpp"

#include "bdsm/la/dd.hpp"

namespace bdsm::board_blocks_detail {

namespace {

using la::Dd;
using la::Dd2x2;

/// A mode's step x+ = A x + b u, dv = g x + y0 u, in 32 digits, from its coefficients taken as exact
/// (board_blocks.hpp's model).
struct Step {
  Dd2x2 A;
  Dd gq, gv;  ///< by how much the speed changes per place and per speed
  Dd bq, bv;  ///< what a unit of force does to the state
  Dd t, p;    ///< trace and determinant of A
  Dd s;       ///< 1 + p - t = T c_q

  /// The step of the mode with these coefficients, over T_s seconds.
  Step(const ModeCoeffs& m, double T_s) noexcept {
    const Dd h = 0.5 * T_s, one = 1.0;  // half of a double is a double
    gq = -Dd(m.c_q);
    gv = h * gq - Dd(m.delta);
    A.qq = one + h * gq;
    A.qv = Dd(T_s) + h * gv;
    A.vq = gq;
    A.vv = one + gv;
    bq = h * Dd(m.y0);
    bv = m.y0;
    p = one - Dd(m.delta);
    s = Dd(T_s) * Dd(m.c_q);
    t = one + p - s;
  }
};

}  // namespace

/// One mode's column of numbers: the recursion of its speed from sample to sample, the map over a block with
/// what its rounding leaves over, the end of its tail and the start of its head. `slow`: the forms by
/// differences, for modes that turn little in a sample. Each number is worked out in 32 digits and rounded
/// once.
void make_mode(const ModeCoeffs& c, double T_s, int block, bool slow, double* out) noexcept {
  const Step m(c, T_s);
  const auto put = [out](int column, Dd x) noexcept { out[column * kPart] = x.hi; };
  // 1. The recursion: x(k+1) = c1 x(k) + c2 x(k-1), or by differences d(k+1) = c1 x(k) + c2 d(k).
  put(kC1, slow ? -m.s : m.t);
  put(kC2, slow ? m.p : -m.p);
  // 2. A^block, and what its rounding leaves over.
  const Dd2x2 map = la::power(m.A, block);
  put(kAqq, map.qq), put(kAqv, map.qv), put(kAvq, map.vq), put(kAvv, map.vv);
  put(kLqq, map.qq.lo), put(kLqv, map.qv.lo), put(kLvq, map.vq.lo), put(kLvv, map.vv.lo);
  // 3. The tail's end: b s(B-1) + (A - t) b s(B-2). By differences s(B-2) = s(B-1) - d(B-1).
  const Dd rq = (m.A.qq - m.t) * m.bq + m.A.qv * m.bv, rv = m.A.vq * m.bq + (m.A.vv - m.t) * m.bv;
  put(kB1q, slow ? m.bq + rq : m.bq), put(kB1v, slow ? m.bv + rv : m.bv);
  put(kB2q, slow ? -rq : rq), put(kB2v, slow ? -rv : rv);
  // 4. The head's start: z(0) = g x, z(1) = g A x, or their difference.
  put(kG0q, m.gq), put(kG0v, m.gv);
  const Dd hq = m.gq * m.A.qq + m.gv * m.A.vq, hv = m.gq * m.A.qv + m.gv * m.A.vv;
  put(kG1q, slow ? hq - m.gq : hq), put(kG1v, slow ? hv - m.gv : hv);
}

/// What a push on row j now makes of the speeds of the rows, and of the microphones, r samples later, for all
/// r of a block: the sum over all modes, in 32 digits. `scratch` has two numbers for each mode.
void make_lags(std::span<const ModeCoeffs> modes, double T_s, const double* phi, int rows, int heard,
               int block, double* scratch, double* lag) noexcept {
  const auto n = static_cast<int>(modes.size());
  for (int r = 0; r < block; ++r) {
    // 1. o(0) = y0, o(r) = g A^(r-1) b: from b on, one step after another.
    for (int k = 0; k < n; ++k) {
      const Step m(modes[static_cast<std::size_t>(k)], T_s);
      Dd q = m.bq, v = m.bv, x = m.bv;
      for (int l = 1; l <= r; ++l) {
        x = m.gq * q + m.gv * v;
        const Dd q1 = m.A.qq * q + m.A.qv * v;
        v = m.A.vq * q + m.A.vv * v;
        q = q1;
      }
      scratch[2 * k] = x.hi, scratch[2 * k + 1] = x.lo;  // what a unit push does to mode k's speed
    }
    // 2. The rows' answers: the sum over the modes. The rows among themselves make a symmetric table, whose
    //    lower half is copied.
    double* const table = lag + static_cast<std::ptrdiff_t>(r) * rows * heard;
    for (int j = 0; j < rows; ++j)
      for (int i = 0; i < heard; ++i) {
        if (i < j) {
          table[j * heard + i] = table[i * heard + j];
          continue;
        }
        Dd s;
        for (int k = 0; k < n; ++k) {
          const double* w = phi + static_cast<std::ptrdiff_t>(k / kPart) * heard * kPart + k % kPart;
          const double wi = w[i * kPart], wj = w[j * kPart];
          if (wi != 0.0 && wj != 0.0) s += la::two_product(wi, wj) * Dd(scratch[2 * k], scratch[2 * k + 1]);
        }
        table[j * heard + i] = s.hi;
      }
  }
}

}  // namespace bdsm::board_blocks_detail
