#pragma once
// Control-rate host-block updates (ADR-0002 3.7, step A2): the kernels the Cluster's update
// service (cluster.hpp: set_string_impedance, stage_string_update, apply_host_updates) runs on
// one host block, and the cost model that picks one of them.
//
// A host block (cluster.hpp, build_hosts) keeps M Y_H, n x n and symmetric to the bit, row-major
// with leading dimension ld; M itself is never stored: M = I - (M Y_H) Z_H. A change dZ of the
// impedance Z_H of row a is Sherman-Morrison on I + Y_H Z_H:
//   (M Y_H)' = M Y_H - c u u^T,  u = (M Y_H)_{:a},  c = dZ / den,  den = 1 + dZ (M Y_H)_aa,
// and with Z_H' = Z_H + dZ e_a e_a^T, M' = I - (M Y_H)' Z_H' equals 3.7's M - c u M_{a:}. On a
// loaded row 0 <= (M Y_H)_aa <= 1/Z_a, so den >= 1 for an increase and den >= Z_a'/Z_a > 0 for a
// decrease to Z_a' > 0.
//
// Changes on k rows of one block at one tick take one of three paths. The choice depends only on
// n, k and the block's update count (host_update_method), never on timing, so it is the same for
// the same events whatever the host's block size:
//   rank_one  k Sherman-Morrison updates in increasing row order, one pass over the block each;
//   woodbury  one rank-k update (M Y_H)' = M Y_H - U (D^-1 + U_KK)^-1 U^T, U = (M Y_H)_{:K},
//             D = diag(dZ_K), through the LDL^T factor of the capacitance matrix taken in the
//             same row order: its pivots are the k sequential denominators (the same small-pivot
//             test applies), its factor gives the k sequential columns v_t = U l_t, and one fused
//             pass applies all k terms;
//   rebuild   the block factor from scratch (cluster.hpp, factor_host).
// Both incremental paths end in host_block_downdate, whose entries are chains of multiply-adds
// on commuting products, so the block stays symmetric to the bit.
//
// Real time: every function here is allocation-free and PM_NONBLOCKING; scratch comes from the
// caller (the Cluster's arena).

#include <cmath>
#include <cstdint>

#include "pm/config.hpp"
#include "pm/fp.hpp"

namespace pm {

/// The path a host update took (or is forced to take, Cluster::set_host_update_method).
enum class HostUpdateMethod : std::uint8_t {
  automatic,  ///< (forcing only) the cost model's choice
  rank_one,
  woodbury,
  rebuild,
};

/// What the last host update (Cluster::apply_host_updates or a tick) did.
struct HostUpdateReport {
  std::int64_t sample = -1;           ///< sample_time() of the step it preceded (-1: never)
  int strings = 0;                    ///< staged strings committed
  int rows = 0;                       ///< host rows whose Z_H changed
  int rank_one_rows = 0;              ///< rows updated by Sherman-Morrison
  int woodbury_rows = 0;              ///< rows updated by Woodbury steps
  int rebuilt_blocks = 0;             ///< host blocks refactored from scratch
  bool topology_rebuild = false;      ///< a row changed class (loaded / Z = 0): build_hosts
  bool junctions_refactored = false;  ///< a junction touched a changed block or a committed string
  int contact_rows = 0;               ///< contact Schur rows refreshed (the active ones)
  int contact_diagonals = 0;          ///< contact Schur diagonals refreshed
  /// Smallest Sherman-Morrison denominator (or Woodbury pivot) taken (1 if none).
  double min_denominator = 1.0;
  /// Stored energy the commit changed, sum over committed strings of H_s after - H_s before
  /// (audited applies only; 0 otherwise). A change of Z_s alone, as a damper or a lift makes,
  /// does no parametric work: this is exactly 0 for it (ADR-0002 3.6).
  double parametric_work = 0.0;
};

/// The block's symmetric rank-k downdate a[i][j] += sum_t neg_t v_t[i] v_t[j] (t = 0 .. k-1 in
/// order; v row-major k x n, neg_t = -sign(c_t) for the term -c_t w_t w_t^T, v_t = sqrt|c_t| w_t).
/// Each entry is one chain of multiply-adds in t order on the products v_t[i] v_t[j], which
/// commute, so entry (i, j) and entry (j, i) are computed alike: the block stays symmetric to the
/// bit. Row by row, the k terms in registers, the j loop over contiguous memory.
inline void host_block_downdate(double* PM_RESTRICT a, int ld, int n, const double* PM_RESTRICT v,
                                const double* PM_RESTRICT neg, int k) noexcept PM_NONBLOCKING {
  for (int i = 0; i < n; ++i) {
    double* PM_RESTRICT row = a + static_cast<std::size_t>(i) * static_cast<std::size_t>(ld);
    for (int t = 0; t < k; ++t) {
      const double* PM_RESTRICT vt = v + static_cast<std::size_t>(t) * static_cast<std::size_t>(n);
      const double f = neg[t] * vt[i];
      for (int j = 0; j < n; ++j) row[j] = fmadd(f, vt[j], row[j]);
    }
  }
}

/// One Sherman-Morrison update of row r (0 <= r < n) of a block by dz. Scratch: u (n). False,
/// changing nothing, if the denominator 1 + dz (M Y_H)_rr is below min_den (or not a number);
/// den returns it either way.
inline bool host_rank_one_update(double* PM_RESTRICT a, int ld, int n, int r, double dz, double min_den,
                                 double* PM_RESTRICT u, double& den) noexcept PM_NONBLOCKING {
  const double* row = a + static_cast<std::size_t>(r) * static_cast<std::size_t>(ld);
  for (int i = 0; i < n; ++i) u[i] = row[i];  // row r = column r (symmetric)
  den = fmadd(dz, u[r], 1.0);
  if (!(den >= min_den)) return false;
  const double c = dz / den;
  const double s = std::sqrt(std::fabs(c));
  const double neg = c > 0.0 ? -1.0 : 1.0;
  for (int i = 0; i < n; ++i) u[i] *= s;
  host_block_downdate(a, ld, n, u, &neg, 1);
  return true;
}

/// One rank-k update of rows rows[0] < ... < rows[k-1] by dz[0..k-1] (all nonzero). Scratch:
/// U and V (k x n each), G, L and h (k x k each), c and neg (k each). Equal in exact arithmetic
/// to k host_rank_one_update calls in row order. False, changing nothing, if a pivot of the
/// capacitance factor (a sequential denominator) is below min_den; min_pivot returns the
/// smallest pivot reached.
inline bool host_woodbury_update(double* PM_RESTRICT a, int ld, int n, const int* rows, const double* dz,
                                 int k, double min_den, double* PM_RESTRICT U, double* PM_RESTRICT V,
                                 double* PM_RESTRICT G, double* PM_RESTRICT L, double* PM_RESTRICT h,
                                 double* PM_RESTRICT c, double* PM_RESTRICT neg,
                                 double& min_pivot) noexcept PM_NONBLOCKING {
  const auto N = static_cast<std::size_t>(n);
  const auto K = static_cast<std::size_t>(k);
  min_pivot = 1.0;
  // U: the k rows (= columns) of the block; G = U_KK, symmetric.
  for (std::size_t t = 0; t < K; ++t) {
    const double* row = a + static_cast<std::size_t>(rows[t]) * static_cast<std::size_t>(ld);
    for (std::size_t i = 0; i < N; ++i) U[t * N + i] = row[i];
  }
  for (std::size_t s = 0; s < K; ++s)
    for (std::size_t t = 0; t < K; ++t) G[s * K + t] = U[t * N + static_cast<std::size_t>(rows[s])];
  // The factor in row order: l_t = e_t - sum_{s<t} c_s (G l_s)_t l_s (row t of L, entries <= t),
  // h_t = G l_t, pivot den_t = 1 + dz_t (G l_t)_t, c_t = dz_t / den_t.
  for (std::size_t t = 0; t < K; ++t) {
    double* lt = L + t * K;
    for (std::size_t q = 0; q < K; ++q) lt[q] = q == t ? 1.0 : 0.0;
    for (std::size_t s = 0; s < t; ++s) {
      const double f = -c[s] * h[s * K + t];
      const double* ls = L + s * K;
      for (std::size_t q = 0; q <= s; ++q) lt[q] = fmadd(f, ls[q], lt[q]);
    }
    double* ht = h + t * K;
    for (std::size_t r = 0; r < K; ++r) {
      double acc = 0.0;
      for (std::size_t q = 0; q <= t; ++q) acc = fmadd(G[r * K + q], lt[q], acc);
      ht[r] = acc;
    }
    const double den = fmadd(dz[t], ht[t], 1.0);
    min_pivot = std::fmin(min_pivot, den);
    if (!(den >= min_den)) return false;
    c[t] = dz[t] / den;
  }
  // v_t = sqrt|c_t| U l_t, the sequential column t, and its sign.
  for (std::size_t t = 0; t < K; ++t) {
    const double* lt = L + t * K;
    double* vt = V + t * N;
    for (std::size_t i = 0; i < N; ++i) vt[i] = 0.0;
    for (std::size_t q = 0; q <= t; ++q) {
      const double f = lt[q];
      const double* uq = U + q * N;
      for (std::size_t i = 0; i < N; ++i) vt[i] = fmadd(f, uq[i], vt[i]);
    }
    const double s = std::sqrt(std::fabs(c[t]));
    for (std::size_t i = 0; i < N; ++i) vt[i] *= s;
    neg[t] = c[t] > 0.0 ? -1.0 : 1.0;
  }
  host_block_downdate(a, ld, n, V, neg, k);
  return true;
}

/// Estimated cost [ns] of each path for k changed rows of an n-row block: fits to the M2 Pro's
/// Release timings (bench_host_updates.cpp, BM_HostKernelRank1, BM_HostKernelRankK,
/// BM_HostKernelWoodbury and BM_HostUpdateRows; docs/PROGRESS.md, step A2):
///   rank_one  k (0.12 n^2 + 17)                     48 / 144 ns per update at n = 16 / 32
///   woodbury  0.12 n^2 k + 0.22 (n k^2 + k^3) + 60  0.37 / 0.81 / 1.9 us at n = 32, k = 2 / 4 / 8
///   rebuild   1.25 n^3 + 1000                       40 us at n = 32
/// Woodbury's final pass does the n^2 k multiply-adds that k Sherman-Morrison passes do, and
/// those passes are vectorized on a block that stays in L1, so the O(n k^2 + k^3) it adds is
/// never paid back; the refactor's n^3 is above n^2 k for every k <= n. Measured crossover:
/// none up to k = n = 32 (k rank-one updates at H = 32: 0.30 / 0.60 / 1.2 / 6.0 us for
/// k = 2 / 4 / 8 / 32). The refresh rules (64 updates, small denominators) still refactor.
struct HostUpdateCosts {
  double rank_one_ns = 0.0;
  double woodbury_ns = 0.0;
  double rebuild_ns = 0.0;
};
[[nodiscard]] constexpr HostUpdateCosts host_update_costs(int n, int k) noexcept {
  const double nn = n;
  const double kk = k;
  return {kk * (0.12 * nn * nn + 17.0), 0.12 * nn * nn * kk + 0.22 * (nn * kk * kk + kk * kk * kk) + 60.0,
          1.25 * nn * nn * nn + 1000.0};
}

/// The path for k changed rows of an n-row block (1 <= k <= n): the cheapest by
/// host_update_costs. A pure function of n and k, so the same events take the same path.
[[nodiscard]] constexpr HostUpdateMethod host_update_method(int n, int k) noexcept {
  const HostUpdateCosts c = host_update_costs(n, k);
  if (c.rank_one_ns <= c.woodbury_ns && c.rank_one_ns <= c.rebuild_ns) return HostUpdateMethod::rank_one;
  return c.woodbury_ns <= c.rebuild_ns ? HostUpdateMethod::woodbury : HostUpdateMethod::rebuild;
}
static_assert(host_update_method(16, 1) == HostUpdateMethod::rank_one);
static_assert(host_update_method(32, 8) == HostUpdateMethod::rank_one);
static_assert(host_update_method(35, 35) == HostUpdateMethod::rank_one);

}  // namespace pm
