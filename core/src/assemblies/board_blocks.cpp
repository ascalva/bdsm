// -- Assemblies / board blocks: the tables, made with 32 digits ---------------------------------------------
// OBJECT:    what BoardBlocks prepares at plan time: for each mode the numbers of its two recursions and its
// map
//            over a block, and for the rows what a push does 0 to B - 1 samples later.
// INVARIANT: every number is worked out from the mode's coefficients, which are taken as exact, in sums of
// two
//            doubles (about 32 digits), and rounded once at the end. (The map over a block keeps both
//            doubles.)
// ENFORCED:  test_board_blocks.cpp ("... against the same step with 32 digits": the blocks come nearer to the
//            exact step than the bank's own arithmetic).
// SEE:       board_blocks.hpp (the model and the names); ADR-0017 A.1 and A.3.
//
// Why 32 digits. A table's error is the same in every block. An error of 1e-16 in the map over a block would
// add up, block after block, to a mode that swings a little too fast or dies a little too soon, where the
// rounding of a step goes this way and that. So the tables have to be better than the arithmetic that uses
// them.

#include "bdsm/assemblies/board_blocks.hpp"

#include <cmath>

namespace bdsm::board_blocks_detail {

namespace {

/// A number as the sum of two doubles, the second below half a unit of the first's last place.
struct Two {
  double hi = 0.0, lo = 0.0;
};
/// a + b exactly, with |a| >= |b| or a = 0.
Two quick(double a, double b) noexcept {
  const double s = a + b;
  return {s, b - (s - a)};
}
/// a + b exactly.
Two sum(double a, double b) noexcept {
  const double s = a + b, bb = s - a;
  return {s, (a - (s - bb)) + (b - bb)};
}
Two operator+(Two a, Two b) noexcept {
  Two s = sum(a.hi, b.hi);
  const Two t = sum(a.lo, b.lo);
  s = quick(s.hi, s.lo + t.hi);
  return quick(s.hi, s.lo + t.lo);
}
Two operator-(Two a) noexcept { return {-a.hi, -a.lo}; }
Two operator-(Two a, Two b) noexcept { return a + (-b); }
/// a * b exactly. std::fma has one rounding on every machine, by a library function where it is no
/// instruction.
Two product(double a, double b) noexcept {
  const double p = a * b;
  return {p, std::fma(a, b, -p)};
}
Two operator*(Two a, Two b) noexcept {
  const Two p = product(a.hi, b.hi);
  return quick(p.hi, p.lo + (a.hi * b.lo + a.lo * b.hi));
}
Two two(double a) noexcept { return {a, 0.0}; }

/// A mode's step x+ = A x + b u, dv = g x + y0 u, in 32 digits, from its coefficients taken as exact
/// (board_blocks.hpp's model).
struct Step {
  Two a, b, c, d;  ///< A = (a b; c d)
  Two gq, gv;      ///< by how much the speed changes per place and per speed
  Two bq, bv;      ///< what a unit of force does to the state
  Two t, p;        ///< trace and determinant of A
  Two s;           ///< 1 + p - t = T c_q

  Step(const ModeCoeffs& m, double T_s) noexcept {
    const Two h = two(0.5 * T_s), one = two(1.0);  // half of a double is a double
    gq = two(-m.c_q);
    gv = h * gq - two(m.delta);
    a = one + h * gq;
    b = two(T_s) + h * gv;
    c = gq;
    d = one + gv;
    bq = h * two(m.y0);
    bv = two(m.y0);
    p = one - two(m.delta);
    s = two(T_s) * two(m.c_q);
    t = one + p - s;
  }
};

}  // namespace

void make_mode(const ModeCoeffs& c, double T_s, int block, bool slow, double* out) noexcept {
  const Step m(c, T_s);
  const auto put = [out](int column, Two x) noexcept { out[column * kPart] = x.hi; };
  // 1. The recursion: x(k+1) = c1 x(k) + c2 x(k-1), or by differences d(k+1) = c1 x(k) + c2 d(k).
  put(kC1, slow ? -m.s : m.t);
  put(kC2, slow ? m.p : -m.p);
  // 2. A^block, by one factor after another: the rounding of 32 digits is far below what is kept.
  Two a = m.a, b = m.b, cc = m.c, d = m.d;
  for (int k = 1; k < block; ++k) {
    const Two a1 = a * m.a + b * m.c, b1 = a * m.b + b * m.d;
    const Two c1 = cc * m.a + d * m.c, d1 = cc * m.b + d * m.d;
    a = a1, b = b1, cc = c1, d = d1;
  }
  put(kAqq, a), put(kAqv, b), put(kAvq, cc), put(kAvv, d);
  put(kLqq, two(a.lo)), put(kLqv, two(b.lo)), put(kLvq, two(cc.lo)), put(kLvv, two(d.lo));
  // 3. The tail's end: b s(B-1) + (A - t) b s(B-2). By differences s(B-2) = s(B-1) - d(B-1).
  const Two rq = (m.a - m.t) * m.bq + m.b * m.bv, rv = m.c * m.bq + (m.d - m.t) * m.bv;
  put(kB1q, slow ? m.bq + rq : m.bq), put(kB1v, slow ? m.bv + rv : m.bv);
  put(kB2q, slow ? -rq : rq), put(kB2v, slow ? -rv : rv);
  // 4. The head's start: z(0) = g x, z(1) = g A x, or their difference.
  put(kG0q, m.gq), put(kG0v, m.gv);
  const Two hq = m.gq * m.a + m.gv * m.c, hv = m.gq * m.b + m.gv * m.d;
  put(kG1q, slow ? hq - m.gq : hq), put(kG1v, slow ? hv - m.gv : hv);
}

void make_lags(std::span<const ModeCoeffs> modes, double T_s, const double* phi, int rows, int heard,
               int block, double* scratch, double* lag) noexcept {
  const auto n = static_cast<int>(modes.size());
  for (int r = 0; r < block; ++r) {
    // 1. o(0) = y0, o(r) = g A^(r-1) b: from b on, one step after another.
    for (int k = 0; k < n; ++k) {
      const Step m(modes[static_cast<std::size_t>(k)], T_s);
      Two q = m.bq, v = m.bv, x = m.bv;
      for (int l = 1; l <= r; ++l) {
        x = m.gq * q + m.gv * v;
        const Two q1 = m.a * q + m.b * v, v1 = m.c * q + m.d * v;
        q = q1, v = v1;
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
        Two s;
        for (int k = 0; k < n; ++k) {
          const double* w = phi + static_cast<std::ptrdiff_t>(k / kPart) * heard * kPart + k % kPart;
          const double wi = w[i * kPart], wj = w[j * kPart];
          if (wi != 0.0 && wj != 0.0) s = s + product(wi, wj) * Two{scratch[2 * k], scratch[2 * k + 1]};
        }
        table[j * heard + i] = s.hi;
      }
  }
}

}  // namespace bdsm::board_blocks_detail
