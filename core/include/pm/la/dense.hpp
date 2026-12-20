#pragma once
// Small dense linear algebra in double for cluster solves (row-major, leading dimension n).
// No allocation: callers pass storage.

#include <cmath>

#include "pm/config.hpp"
#include "pm/fp.hpp"

namespace pm::la {

/// In-place Cholesky A = L L^T (lower triangle overwritten with L). False if A is not
/// positive definite to working precision (a redundant constraint set).
inline bool cholesky_factor(double* a, int n) noexcept PM_NONBLOCKING {
  double max_diag = 0.0;
  for (int i = 0; i < n; ++i) max_diag = std::fmax(max_diag, std::fabs(a[i * n + i]));
  const double tol = 1e-13 * (max_diag > 0.0 ? max_diag : 1.0);
  for (int j = 0; j < n; ++j) {
    double d = a[j * n + j];
    for (int k = 0; k < j; ++k) d = fmadd(-a[j * n + k], a[j * n + k], d);
    if (!(d > tol)) return false;
    const double ljj = std::sqrt(d);
    a[j * n + j] = ljj;
    for (int i = j + 1; i < n; ++i) {
      double s = a[i * n + j];
      for (int k = 0; k < j; ++k) s = fmadd(-a[i * n + k], a[j * n + k], s);
      a[i * n + j] = s / ljj;
    }
    for (int i = 0; i < j; ++i) a[i * n + j] = 0.0;  // keep the upper triangle clean
  }
  return true;
}

/// Solve L L^T x = b in place (b becomes x).
inline void cholesky_solve(const double* l, int n, double* b) noexcept PM_NONBLOCKING {
  for (int i = 0; i < n; ++i) {
    double s = b[i];
    for (int k = 0; k < i; ++k) s = fmadd(-l[i * n + k], b[k], s);
    b[i] = s / l[i * n + i];
  }
  for (int i = n - 1; i >= 0; --i) {
    double s = b[i];
    for (int k = i + 1; k < n; ++k) s = fmadd(-l[k * n + i], b[k], s);
    b[i] = s / l[i * n + i];
  }
}

/// In-place LU with partial pivoting. False if singular to working precision. Runs on the
/// audio path (the joint contact solve).
inline bool lu_factor(double* a, int n, int* piv) noexcept PM_NONBLOCKING {
  for (int k = 0; k < n; ++k) {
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
    if (p != k)
      for (int j = 0; j < n; ++j) {
        const double t = a[k * n + j];
        a[k * n + j] = a[p * n + j];
        a[p * n + j] = t;
      }
    const double inv = 1.0 / a[k * n + k];
    for (int i = k + 1; i < n; ++i) {
      const double f = a[i * n + k] * inv;
      a[i * n + k] = f;
      for (int j = k + 1; j < n; ++j) a[i * n + j] = fmadd(-f, a[k * n + j], a[i * n + j]);
    }
  }
  return true;
}

/// Solve with the factors from lu_factor, in place.
inline void lu_solve(const double* lu, const int* piv, int n, double* b) noexcept PM_NONBLOCKING {
  for (int k = 0; k < n; ++k) {
    if (piv[k] != k) {
      const double t = b[k];
      b[k] = b[piv[k]];
      b[piv[k]] = t;
    }
  }
  for (int i = 0; i < n; ++i) {
    double s = b[i];
    for (int k = 0; k < i; ++k) s = fmadd(-lu[i * n + k], b[k], s);
    b[i] = s;
  }
  for (int i = n - 1; i >= 0; --i) {
    double s = b[i];
    for (int k = i + 1; k < n; ++k) s = fmadd(-lu[i * n + k], b[k], s);
    b[i] = s / lu[i * n + i];
  }
}

}  // namespace pm::la
