#pragma once
// -- Linear algebra / dense: small linear systems, solved in place ------------------------------------------
// OBJECT:    two ways to solve A x = b for a small dense matrix in double: Cholesky for a symmetric positive
//            definite A, LU with partial pivoting for any other; each as a factorization and a solve.
// INVARIANT: the storage is the caller's and nothing is allocated; the operations run in one fixed order,
//            so equal inputs give equal bits wherever fmadd rounds alike (fp.hpp) and subnormal numbers are
//            flushed or kept alike; a factorization returns true only if every pivot passed its test
//            (Cholesky: above 1e-13 of A's largest diagonal entry; LU: neither 0 nor NaN), and false at the
//            first that fails.
// ENFORCED:  test: test_dense.cpp (systems whose factors and solutions are known to the last bit; random ones
//            against the bound that rounding obeys; what each factorization refuses), and through its users:
//            test_bridge.cpp's "the host block factor matches LU, with the rows of Z = 0 last in bank-port
//            order" and the contact solver's tests (test_contact.cpp); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests where the compiler has it.
// SEE:       junctions/cluster.hpp (the systems it solves, and when); assemblies/case_noise.hpp and
//            core/src/resonators/fdn_tail.cpp (its other users); fp.hpp (fmadd: one fused or unfused
//            multiply-add per build); ADR-0001 5 (the contacts' equations).
//
// Parts that touch share a force and a velocity, so their equations are solved together. That leaves small
// dense systems:
//
//   the junctions' matrix               symmetric, positive definite   Cholesky: factored when the plan or a
//                                                                      coupling changes
//   the bridge's, its strings on it     symmetric, positive definite   Cholesky: factored with the plan; a
//                                                                      damper's change updates the result
//                                                                      instead, as a rule (host_update.hpp)
//   several contacts' Newton step,      not symmetric                  LU: factored and solved at each
//   I + diag(Phi') (T/2) B                                             Newton step, inside a sample
//   the same contacts when that fails   symmetric, positive definite   Cholesky: inside the sample too
//   (Cluster::freeze_setup)
//
// (Phi' is the slope of each contact's force law [N/m], T the sample period [s], B the contacts' change of
// velocity per unit force [m/(N s)]. One contact alone is a scalar equation: contact.hpp.)
//
// 1. Cholesky. A symmetric positive definite A is L L^T with L lower triangular. Column by column,
//
//      L_jj = sqrt(A_jj - sum_{k<j} L_jk^2)          L_ij = (A_ij - sum_{k<j} L_ik L_jk) / L_jj,  i > j
//
//    then L y = b from the top down and L^T x = y from the bottom up. About n^3 / 6 multiply-adds for the
//    factor and n^2 for a solve. The number under the root is the pivot: what is left of A_jj once the
//    unknowns before j are eliminated. If it is not positive, A was not positive definite: for a set of
//    rigid joints, a joint that the others already imply.
//
// 2. LU. Any nonsingular A is P^T L U: Gaussian elimination, L the multipliers, U what is left, P the row
//    exchanges. Partial pivoting takes the entry of the column that is largest in size as the pivot, which
//    keeps every multiplier within [-1, 1] and the rounding errors small. About n^3 / 3 multiply-adds, and
//    n^2 a solve.
//
// Storage. Matrices are row-major with rows of length n: A_ij is a[i * n + j]. The factors overwrite the
// matrix and the solution overwrites the right-hand side.
//
// Why not a library. The core has no dependencies, may not allocate on the audio thread, and must give the
// same bits on every machine of a platform, whatever its processor's exact model. A tuned library, which
// picks its kernels by that model, promises none of the three.
//
// Why the loops accumulate in one variable, in index order. The sum's order is part of the result: another
// order, or a loop split over SIMD lanes, rounds differently, and every output downstream would change in
// its last bits.

#include <cmath>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"

namespace bdsm::la {

// ===========================================================================================================
// Symmetric positive definite: Cholesky
// ===========================================================================================================

/// Factor the symmetric n x n matrix a in place as L L^T: a's lower triangle becomes L, the rest 0. Reads
/// the lower triangle and the diagonal only. False, with a partly overwritten, when a pivot is at or below
/// 1e-13 of A's largest diagonal entry (or NaN): A is then not positive definite to working precision, for
/// example a redundant set of rigid joints. Real-time safe.
inline bool cholesky_factor(double* a, int n) noexcept BDSM_NONBLOCKING {
  double max_diag = 0.0;
  for (int i = 0; i < n; ++i) max_diag = std::fmax(max_diag, std::fabs(a[i * n + i]));
  const double tol = 1e-13 * (max_diag > 0.0 ? max_diag : 1.0);  // relative: A's unit does not matter
  for (int j = 0; j < n; ++j) {
    // The pivot: what is left of A_jj after the columns before it.
    double d = a[j * n + j];
    for (int k = 0; k < j; ++k) d = fmadd(-a[j * n + k], a[j * n + k], d);
    if (!(d > tol)) return false;  // written so that a NaN fails too
    const double ljj = std::sqrt(d);
    a[j * n + j] = ljj;
    // The rest of column j of L, below the diagonal.
    for (int i = j + 1; i < n; ++i) {
      double s = a[i * n + j];
      for (int k = 0; k < j; ++k) s = fmadd(-a[i * n + k], a[j * n + k], s);
      a[i * n + j] = s / ljj;
    }
    for (int i = 0; i < j; ++i) a[i * n + j] = 0.0;  // keep the upper triangle clean
  }
  return true;
}

/// Solve L L^T x = b in place (b becomes x), with the L that cholesky_factor left. Real-time safe.
inline void cholesky_solve(const double* l, int n, double* b) noexcept BDSM_NONBLOCKING {
  // L y = b, from the first unknown down.
  for (int i = 0; i < n; ++i) {
    double s = b[i];
    for (int k = 0; k < i; ++k) s = fmadd(-l[i * n + k], b[k], s);
    b[i] = s / l[i * n + i];
  }
  // L^T x = y, from the last unknown up: row i of L^T is column i of L.
  for (int i = n - 1; i >= 0; --i) {
    double s = b[i];
    for (int k = i + 1; k < n; ++k) s = fmadd(-l[k * n + i], b[k], s);
    b[i] = s / l[i * n + i];
  }
}

// ===========================================================================================================
// Any other matrix: LU with partial pivoting
// ===========================================================================================================

/// Factor the n x n matrix a in place: U on and above the diagonal, L's multipliers below it (its ones are
/// not stored). piv[k] is the row exchanged with row k at step k. False, with a partly overwritten, when a
/// column is left without a pivot: nothing but zeros (A is singular, to rounding), or a NaN, which wherever
/// it stands in A reaches a diagonal by the last step. A singular or nearly singular A can still pass, with
/// a tiny pivot, and so can an infinite entry: a caller checks that its solution is finite. Real-time safe:
/// the joint contact solve runs it inside a sample.
inline bool lu_factor(double* a, int n, int* piv) noexcept BDSM_NONBLOCKING {
  for (int k = 0; k < n; ++k) {
    // The pivot: the largest entry of column k from row k down; the first of equals.
    int p = k;
    double best = std::fabs(a[k * n + k]);
    for (int i = k + 1; i < n; ++i) {
      const double v = std::fabs(a[i * n + k]);
      if (v > best) {
        best = v;
        p = i;
      }
    }
    piv[k] = p;
    if (!(best > 0.0)) return false;
    // Exchange the whole rows, the multipliers already in them too: lu_solve then only follows piv.
    if (p != k)
      for (int j = 0; j < n; ++j) {
        const double t = a[k * n + j];
        a[k * n + j] = a[p * n + j];
        a[p * n + j] = t;
      }
    // Take row k out of every row below it.
    const double inv = 1.0 / a[k * n + k];
    for (int i = k + 1; i < n; ++i) {
      const double f = a[i * n + k] * inv;
      a[i * n + k] = f;
      for (int j = k + 1; j < n; ++j) a[i * n + j] = fmadd(-f, a[k * n + j], a[i * n + j]);
    }
  }
  return true;
}

/// Solve A x = b in place (b becomes x), with the factors and exchanges that lu_factor left. Real-time safe.
inline void lu_solve(const double* lu, const int* piv, int n, double* b) noexcept BDSM_NONBLOCKING {
  // The row exchanges, in the order they were made.
  for (int k = 0; k < n; ++k) {
    if (piv[k] != k) {
      const double t = b[k];
      b[k] = b[piv[k]];
      b[piv[k]] = t;
    }
  }
  // L y = P b, from the first unknown down: L's diagonal is 1.
  for (int i = 0; i < n; ++i) {
    double s = b[i];
    for (int k = 0; k < i; ++k) s = fmadd(-lu[i * n + k], b[k], s);
    b[i] = s;
  }
  // U x = y, from the last unknown up.
  for (int i = n - 1; i >= 0; --i) {
    double s = b[i];
    for (int k = i + 1; k < n; ++k) s = fmadd(-lu[i * n + k], b[k], s);
    b[i] = s / lu[i * n + i];
  }
}

}  // namespace bdsm::la
