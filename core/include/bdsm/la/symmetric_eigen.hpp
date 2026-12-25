#pragma once
// -- Linear algebra / symmetric eigenproblem: the principal directions of a symmetric matrix ----------------
// OBJECT:    every eigenvalue and eigenvector of a dense symmetric matrix in double: the directions in which
//            it only stretches, and by how much.
// INVARIANT: the storage is the caller's and nothing is allocated; the eigenvalues come out in ascending
//            order; the eigenvectors are orthonormal and give the matrix back to within a few n roundings of
//            its largest eigenvalue; the operations run in one fixed order, so equal inputs give equal bits
//            on one platform (fmadd, fp.hpp, and the math library's hypot may round otherwise on another).
// ENFORCED:  test: test_symmetric_eigen.cpp (matrices whose eigenvalues are known in closed form, repeated
//            and zero ones among them; random ones, rebuilt from the result, of any size from the smallest
//            doubles to the largest; what is refused).
// SEE:       assemblies/full_board.hpp (its user: the spring that stands for a board's modes above the
//            sample rate's reach); ADR-0005 5.4 (why the core has its own); dense.hpp (solving equations).
//
// A symmetric matrix A stretches space along n directions at right angles to each other: A z_k = lambda_k z_k
// with z_i . z_k = 1 for i = k and 0 otherwise. Then
//
//   A = sum_k lambda_k z_k z_k^T,
//
// so a compliance, the matrix of how far each of n places gives way when another is pushed, falls apart into
// n springs that do not know of each other. A spring with lambda_k < 0 would give energy away. Rounding makes
// such ones, and so do differences of two compliances; with the matrix in this form they can be left out.
//
// The method has two steps, both classical (Householder's and Francis's; Wilkinson and Reinsch, Handbook for
// Automatic Computation II, 1971). Before them the matrix is multiplied by a power of two that brings its
// largest entry to between 1 and 2, and after them the eigenvalues are multiplied back. Within double's range
// that rounds nothing, and no square on the way can overflow, or vanish and take its entry with it.
//
// 1. To tridiagonal form. For every column k, a mirror H_k = 1 - beta v v^T turns the column's part below the
//    diagonal into a single entry. Applied from both sides, A becomes H_k A H_k, which has the same
//    eigenvalues. After n - 2 mirrors only the diagonal d and its neighbor e are left:
//
//      A = Q T Q^T,   Q = H_0 H_1 ... H_(n-3),   T tridiagonal.
//
// 2. To diagonal form. Plane rotations chase T's off-diagonal entries away from the bottom up (implicit QL).
//    Each sweep takes a guess for one eigenvalue, the shift, from the top 2 x 2 corner, and the entry e there
//    shrinks faster than quadratically: two sweeps per eigenvalue are the rule. An entry counts as gone when
//    it is one rounding of T itself, |e| <= eps |T|, and not only of its two neighbors on the diagonal: a
//    matrix of low rank, such as a compliance to which few modes add, leaves a wide part of T with nothing in
//    it but rounding, which no sweep makes smaller.
//
// Both steps change the vectors as they go: row k of the result ends as z_k. The rows, because the rotations
// then mix two rows that lie side by side in memory.
//
// Cost: about 4 n^3 multiply-adds, most of them in the rotations. This is plan-time work; the audio thread
// never runs it.

#include <cmath>
#include <limits>

#include "bdsm/fp.hpp"

namespace bdsm::la {

/// Every eigenvalue and eigenvector of the symmetric n x n matrix a (row-major; the lower triangle and the
/// diagonal are read). On return d (n entries) holds the eigenvalues, ascending, and row k of a the unit
/// eigenvector of d[k], its sign left as it came out. e: n entries of scratch. False when an entry is not
/// finite or the iteration did not settle; a, d and e then hold nothing of use. An eigenvalue that double
/// cannot hold comes back infinite, or as 0. Plan time.
[[nodiscard]] inline bool symmetric_eigen(double* a, int n, double* d, double* e) noexcept {
  if (n <= 0) return n == 0;
  double largest = 0.0;
  for (int i = 0; i < n; ++i)
    for (int j = 0; j <= i; ++j) {
      if (!std::isfinite(a[i * n + j])) return false;
      largest = std::fmax(largest, std::fabs(a[i * n + j]));
    }
  const int exponent = largest > 0.0 ? std::ilogb(largest) : 0;
  // A column whose part below its neighbor entry is this small is clear already, beside a largest entry of 1
  // to 2: a hundredth of that one's rounding. Without such a floor beta below overflows where whole rows are
  // tiny beside the others.
  constexpr double kFloor = 0x1p-60;

  // 1. Tridiagonal form. The loops go along rows, so the upper triangle is kept equal to the lower.
  for (int i = 0; i < n; ++i)
    for (int j = 0; j <= i; ++j) a[j * n + i] = a[i * n + j] = std::scalbn(a[i * n + j], -exponent);
  for (int k = 0; k + 2 < n; ++k) {
    double* const v = a + k * n;  // row k beyond the diagonal: the column to clear, and then its mirror
    double rest = 0.0;
    for (int j = k + 2; j < n; ++j) rest = fmadd(v[j], v[j], rest);
    d[k] = v[k];
    if (rest <= kFloor * kFloor) {
      // Nothing to clear. The mirror is the identity (beta = 0), and the neighbor entry stays.
      e[k] = v[k + 1];
      v[k] = 0.0;
      continue;
    }
    // v = x - alpha (1, 0, ...), with alpha's sign against x's first entry, so that nothing cancels.
    const double size = std::sqrt(fmadd(v[k + 1], v[k + 1], rest));
    const double alpha = v[k + 1] > 0.0 ? -size : size;
    e[k] = alpha;
    v[k + 1] -= alpha;
    const double beta = 2.0 / fmadd(v[k + 1], v[k + 1], rest);
    // The remaining block B becomes H B H = B - v w^T - w v^T, with p = beta B v and
    // w = p - (beta / 2) (v . p) v. w goes into e, whose entries beyond k are free.
    double vp = 0.0;
    for (int i = k + 1; i < n; ++i) {
      double p = 0.0;
      for (int j = k + 1; j < n; ++j) p = fmadd(a[i * n + j], v[j], p);
      e[i] = beta * p;
      vp = fmadd(v[i], e[i], vp);
    }
    for (int i = k + 1; i < n; ++i) e[i] = fmadd(-0.5 * beta * vp, v[i], e[i]);
    for (int i = k + 1; i < n; ++i)
      for (int j = k + 1; j <= i; ++j) {
        const double b = fmadd(-v[i], e[j], fmadd(-e[i], v[j], a[i * n + j]));
        a[i * n + j] = a[j * n + i] = b;
      }
    v[k] = beta;  // kept for the vectors below; the diagonal entry is in d
  }
  if (n >= 2) {
    d[n - 2] = a[(n - 2) * n + n - 2];
    e[n - 2] = a[(n - 2) * n + n - 1];
  }
  d[n - 1] = a[(n - 1) * n + n - 1];
  e[n - 1] = 0.0;

  // The rows of Q^T = H_(n-3) ... H_0, from the last mirror to the first. Mirror k moves the places beyond k
  // alone, so the block of the rows and columns beyond k grows by one each time, and row k, which held the
  // mirror, becomes a row of the identity after its use.
  for (int k = n - 1; k >= 0; --k) {
    double* const v = a + k * n;
    if (k + 2 < n && v[k] != 0.0) {
      const double beta = v[k];
      for (int i = k + 1; i < n; ++i) {
        double* const row = a + i * n;
        double s = 0.0;
        for (int j = k + 1; j < n; ++j) s = fmadd(row[j], v[j], s);
        for (int j = k + 1; j < n; ++j) row[j] = fmadd(-beta * s, v[j], row[j]);
      }
    }
    for (int j = 0; j < n; ++j) v[j] = 0.0;
    v[k] = 1.0;
    for (int i = k + 1; i < n; ++i) a[i * n + k] = 0.0;
  }

  // 2. Diagonal form, one eigenvalue after the other from the top.
  double norm = 0.0;  // of T: its largest row sum, at least 1 here (0 for the zero matrix)
  for (int i = 0; i < n; ++i)
    norm = std::fmax(norm, std::fabs(d[i]) + std::fabs(e[i]) + (i > 0 ? std::fabs(e[i - 1]) : 0.0));
  const double gone = std::numeric_limits<double>::epsilon() * norm;
  constexpr int kMostSweeps = 60;  // for one eigenvalue: two or three are the rule, 17 the most seen
  for (int l = 0; l < n; ++l) {
    for (int sweep = 0;; ++sweep) {
      // The block that starts at l ends at the first off-diagonal entry that no longer counts.
      int m = l;
      while (m + 1 < n && std::fabs(e[m]) > gone) ++m;
      if (m == l) break;
      if (sweep == kMostSweeps) return false;
      // The shift: the eigenvalue of the block's top 2 x 2 corner that lies nearer to d[l]. g carries
      // d[m] less that shift into the first rotation.
      const double half = (d[l + 1] - d[l]) / (2.0 * e[l]);
      double g = d[m] - d[l] + e[l] / (half + std::copysign(std::hypot(half, 1.0), half));
      double s = 1.0, c = 1.0, p = 0.0;
      for (int i = m - 1; i >= l; --i) {
        // The rotation of the places i and i + 1 that moves the entry f outside the band back into it. r is
        // never 0: |e[i]| > 1e-16, so f = 0 would need an s below 1e-300, and after a rotation by so little
        // g is as large as e[i + 1].
        const double f = s * e[i];
        const double b = c * e[i];
        const double r = std::hypot(f, g);
        e[i + 1] = r;
        s = f / r;
        c = g / r;
        g = d[i + 1] - p;
        const double q = fmadd(d[i] - g, s, 2.0 * c * b);
        p = s * q;
        d[i + 1] = g + p;
        g = fmadd(c, q, -b);
        double* const lower = a + (i + 1) * n;
        double* const upper = a + i * n;
        for (int j = 0; j < n; ++j) {
          const double x = lower[j], y = upper[j];
          lower[j] = fmadd(s, y, c * x);
          upper[j] = fmadd(c, y, -s * x);
        }
      }
      d[l] -= p;
      e[l] = g;
      e[m] = 0.0;
    }
  }

  // 3. The eigenvalues in the matrix's own size again, in ascending order: the smallest of the rest to
  //    place k, its row with it.
  for (int k = 0; k < n; ++k) d[k] = std::scalbn(d[k], exponent);
  for (int k = 0; k + 1 < n; ++k) {
    int least = k;
    for (int i = k + 1; i < n; ++i)
      if (d[i] < d[least]) least = i;
    if (least == k) continue;
    const double t = d[k];
    d[k] = d[least];
    d[least] = t;
    for (int j = 0; j < n; ++j) {
      const double x = a[k * n + j];
      a[k * n + j] = a[least * n + j];
      a[least * n + j] = x;
    }
  }
  return true;
}

}  // namespace bdsm::la
