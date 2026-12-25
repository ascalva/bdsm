#pragma once
// -- Junctions / Host updates: a host block kept current when its strings' impedances change ----------------
// OBJECT:    the kernels with which a Cluster keeps one host block's M Y_H current at control rate when
//            the impedances Z_H its strings load it with change (a damper engaging or lifting, the
//            lift at note-on, later tension), the cost model that picks the path per block (k
//            Sherman-Morrison updates, one Woodbury update, or a refactor), and the report of an update.
// INVARIANT: each incremental path equals, in exact arithmetic, the block's factor with the new Z_H (in
//            double, within 1e-13 of a rebuild after 1000 random updates); M Y_H stays symmetric to the
//            bit through every path; an update whose denominator (or pivot) falls below the caller's
//            floor returns false and leaves the block as it was; the path host_update_method picks is a
//            pure function of the block's size n and its changed rows k, never of timing; every
//            kernel here is allocation-free and BDSM_NONBLOCKING, its scratch the caller's (the cost
//            model is constexpr arithmetic).
// ENFORCED:  test: test_host_updates.cpp's "host updates agree with a full rebuild after long random
//            sequences" (1000 updates within 1e-13; 10^4 toggles within 3e-14 on random strings and
//            1e-13 on one row; symmetric to the bit), "Woodbury and the refactor agree with the rank-one
//            path" (k = 1 to 32 rows at n = 32, within 1e-13, symmetric), "a host block refactors after
//            64 updates and below the smallest denominator"; test_host_updates_review.cpp's "Host
//            updates review: Woodbury refactors below the smallest pivot" and "Host updates review:
//            extreme toggles near the denominator threshold"; test_realtime.cpp's "T5 no allocation in
//            the host update service" (every path); static: the static_asserts at the end of this file
//            (the path at the engine's block sizes), BDSM_NONBLOCKING by -Werror=function-effects in the
//            tests wherever the compiler has it (clang 20+); and at run time CI's rtsan job.
// SEE:       ADR-0002 3.7 (the service, built as ADR-0002's step A2, and its first measurements);
//            ADR-0001 3.4 (the strings eliminated onto their host's rows: M, Y_H, Z_H); cluster.hpp
//            (the update service that runs these on one block at a time: set_string_impedance,
//            stage_string_update, apply_host_updates, update_host_blocks; the refresh rules; the
//            report); bench/bench_host_updates.cpp (the timings the cost model fits).
//
// Why a host block needs updates. The strings on a host (a host bank's ports where strings attach: the
// board's bridge segments, ADR-0001 3.4) are eliminated from the per-sample solve analytically: string
// s on host row h(s), attached with weight w_s, loads its row with its boundary impedance Z_s
// (cb_string.hpp), and the block's rows solve
//
//   (I + Y_H Z_H) Delta = (the step's free terms),        Z_H = diag_h(sum_{s on h} w_s^2 Z_s)
//
//   Y_H     the host bank's Y0 over the block's n rows [m/(N s)], symmetric positive semidefinite
//   Z_H     each row's summed string impedances [kg/s]; 0 on an unloaded row (no string)
//   Delta   each row's end-minus-start flow over the step [m/s]
//
// with M = (I + Y_H Z_H)^-1 (ADR-0001 3.4). Z_s moves at control rate: a damper's dashpot changes it
// (cb_string.hpp, set_dashpot), and so do the note-on lift and, later, tension. A refactor of the block
// costs O(n^3), about 40 us at n = 32; a change of k rows costs O(n^2 k) by rank-one updates, about
// 0.14 us per row at n = 32.
//
// A host block (cluster.hpp, build_hosts) keeps M Y_H, n x n and symmetric to the bit, row-major
// with leading dimension ld; M itself is never stored: M = I - (M Y_H) Z_H. A change dZ of the
// impedance Z_H of row a is Sherman-Morrison on I + Y_H Z_H:
//   (M Y_H)' = M Y_H - c u u^T,  u = (M Y_H)_{:a},  c = dZ / den,  den = 1 + dZ (M Y_H)_aa,
// and with Z_H' = Z_H + dZ e_a e_a^T, M' = I - (M Y_H)' Z_H' equals 3.7's M - c u M_{a:}. On a
// loaded row 0 <= (M Y_H)_aa <= 1/Z_a, so den >= 1 for an increase and den >= Z_a'/Z_a > 0 for a
// decrease to Z_a' > 0.
//
// So only a large decrease gives a small denominator: den = 1e-3 needs Z_a' <= Z_a / 1000. Below the
// caller's floor (the Cluster's kHostMinDenominator, 1e-3) an update refuses, changing nothing, and the
// Cluster refactors the block instead; it also refactors a block that would pass 64 updates (its
// kHostRefreshUpdates), so that the updates' rounding cannot accumulate without bound.
//
// Changes on k rows of one block at one tick take one of three paths:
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
// Why the choice never depends on timing. host_update_method picks from n and k alone; the Cluster then
// takes a refactor instead when the block's update count would pass 64 or a denominator falls below its
// floor, and builds every block when a row changes class (loaded or not) or a host bank's table changed
// (update_host_blocks). Each of these depends on the events alone, never on how long anything took, so
// the same events take the same path, and give the same bits, whatever audio block size the engine
// runs at ("host updates land on ticks of the absolute sample counter, whatever the block size").
//
// Why rank-one is the choice everywhere today. With the cost model's fits (host_update_costs), k
// Sherman-Morrison passes cost k (0.12 n^2 + 17) ns; Woodbury's last pass does those same n^2 k
// multiply-adds and adds 0.22 (n k^2 + k^3) + 60 ns, which never pays back (it exceeds 17 k for every
// 1 <= k <= n), and the refactor's 1.25 n^3 + 1000 exceeds them for every k <= n. So
// host_update_method returns rank_one for every 1 <= k <= n; Woodbury is reached only when forced
// (Cluster::set_host_update_method, a testing aid), and the refactor when forced or by the rules above
// (the update budget, a small denominator, a row that changes class, a changed host table). The other
// paths stay selectable, for the tests and for a machine whose timings would fit otherwise.
//
// Real time: every kernel here is allocation-free and BDSM_NONBLOCKING, its scratch from the caller (the
// Cluster's arena); the cost model (host_update_costs, host_update_method) is constexpr arithmetic,
// which allocates nothing either.
//
// Not here: the service itself (staging, commits and the commit hook, each row's Z_H from its member
// list in string order, the refresh rules, the solver blocks' refresh after an update: cluster.hpp,
// apply_host_updates); the block factor (factor_host); the parametric work a commit books (the
// Cluster's commit_staged).

#include <cmath>
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"

namespace bdsm {

// ===========================================================================================================
// What an update did: the path and the report
// ===========================================================================================================

/// The path a host update took (or is forced to take, Cluster::set_host_update_method).
enum class HostUpdateMethod : std::uint8_t {
  automatic,  ///< (forcing only) the cost model's choice
  rank_one,   ///< k Sherman-Morrison updates in row order (host_rank_one_update)
  woodbury,   ///< one rank-k Woodbury update (host_woodbury_update)
  rebuild,    ///< the block's factor from scratch (the Cluster's factor_host)
};

/// What the last host update (Cluster::apply_host_updates or a tick) did.
///
/// A value the Cluster fills during an update and keeps for Cluster::last_host_update(); counts are
/// over every block of the update.
struct HostUpdateReport {
  std::int64_t sample = -1;  ///< sample_time() of the step it preceded (-1: never)
  int strings = 0;           ///< staged strings committed
  int rows = 0;              ///< host rows whose Z_H changed
  int rank_one_rows = 0;     ///< rows updated by Sherman-Morrison
  int woodbury_rows = 0;     ///< rows updated by Woodbury steps
  int rebuilt_blocks = 0;    ///< host blocks refactored from scratch
  /// Every block was built (build_hosts): a row changed class (loaded / Z = 0), or a host bank's table
  /// changed (the bank was not prepared).
  bool topology_rebuild = false;
  /// The junctions were refactored (and the contacts' W and K rebuilt): a junction has a port on a
  /// changed block or on a committed string, or every block was built.
  bool junctions_refactored = false;
  int contact_rows = 0;  ///< contact Schur rows refreshed: the affected contacts that are active
  /// Contacts whose Schur diagonal the update changed: every affected one. (One that is outside the
  /// cluster's live set has it computed when its key comes back: cluster_live.hpp.)
  int contact_diagonals = 0;
  /// Smallest Sherman-Morrison denominator (or Woodbury pivot) the update computed, capped at 1 (its
  /// start: 1 if none was smaller), a refused one included, whose block was then refactored ("a host
  /// block refactors after 64 updates and below the smallest denominator" reads it below
  /// kHostMinDenominator).
  double min_denominator = 1.0;
  /// Stored energy the commit changed, sum over committed strings of H_s after - H_s before
  /// (audited applies only; 0 otherwise). A change of Z_s alone, as a damper or a lift makes,
  /// does no parametric work: this is exactly 0 for it (ADR-0002 3.6).
  double parametric_work = 0.0;
};

// ===========================================================================================================
// The kernels: one block, row-major with leading dimension ld (allocation-free, BDSM_NONBLOCKING)
// ===========================================================================================================

/// The block's symmetric rank-k downdate a[i][j] += sum_t neg_t v_t[i] v_t[j] (t = 0 .. k-1 in
/// order; v row-major k x n, neg_t = -sign(c_t) for the term -c_t w_t w_t^T, v_t = sqrt|c_t| w_t).
/// Each entry is one chain of multiply-adds in t order on the products v_t[i] v_t[j], which
/// commute, so entry (i, j) and entry (j, i) are computed alike: the block stays symmetric to the
/// bit. Row by row, the k terms in registers, the j loop over contiguous memory.
///
/// The bit-symmetry needs neg_t = +-1 exactly (so f = neg_t v_t[i] is exact) and a symmetric block
/// on entry. Cost n^2 k multiply-adds, one pass over the block.
inline void host_block_downdate(double* BDSM_RESTRICT a, int ld, int n, const double* BDSM_RESTRICT v,
                                const double* BDSM_RESTRICT neg, int k) noexcept BDSM_NONBLOCKING {
  for (int i = 0; i < n; ++i) {
    double* BDSM_RESTRICT row = a + static_cast<std::size_t>(i) * static_cast<std::size_t>(ld);
    for (int t = 0; t < k; ++t) {
      const double* BDSM_RESTRICT vt = v + static_cast<std::size_t>(t) * static_cast<std::size_t>(n);
      // Entry (i, j) takes fmadd(+-v_t[i], v_t[j], a_ij) and entry (j, i) fmadd(+-v_t[j], v_t[i], a_ji):
      // the same exact product, rounded alike, fused or not.
      const double f = neg[t] * vt[i];
      for (int j = 0; j < n; ++j) row[j] = fmadd(f, vt[j], row[j]);
    }
  }
}

/// One Sherman-Morrison update of row r (0 <= r < n) of a block by dz. Scratch: u (n). False,
/// changing nothing, if the denominator 1 + dz (M Y_H)_rr is below min_den (or not a number);
/// den returns it either way.
///
/// dz [kg/s] is the row's change of Z_H; the block a holds M Y_H [m/(N s)]. Writes (M Y_H)' =
/// M Y_H - c u u^T, c = dz / den, as host_block_downdate's one term v = sqrt|c| u with neg = -sign(c).
/// Cost: one pass over the block (n^2 multiply-adds).
inline bool host_rank_one_update(double* BDSM_RESTRICT a, int ld, int n, int r, double dz, double min_den,
                                 double* BDSM_RESTRICT u, double& den) noexcept BDSM_NONBLOCKING {
  // 1. u = column r of M Y_H, copied from row r (the block is symmetric to the bit), and the
  //    denominator; refuse, before anything is written, below min_den or for a NaN.
  const double* row = a + static_cast<std::size_t>(r) * static_cast<std::size_t>(ld);
  for (int i = 0; i < n; ++i) u[i] = row[i];  // row r = column r (symmetric)
  den = fmadd(dz, u[r], 1.0);
  if (!(den >= min_den)) return false;
  // 2. The term -c u u^T as +-(sqrt|c| u)(sqrt|c| u)^T, so that the downdate's products commute.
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
///
/// The block a is written only by the last step, after every pivot has passed, so a refusal leaves
/// it as it was (the scratch is overwritten either way). Cost: n^2 k multiply-adds for the downdate,
/// plus O(n k^2 + k^3) for the factor and the columns. Test: "Woodbury and the refactor agree with the
/// rank-one path".
inline bool host_woodbury_update(double* BDSM_RESTRICT a, int ld, int n, const int* rows, const double* dz,
                                 int k, double min_den, double* BDSM_RESTRICT U, double* BDSM_RESTRICT V,
                                 double* BDSM_RESTRICT G, double* BDSM_RESTRICT L, double* BDSM_RESTRICT h,
                                 double* BDSM_RESTRICT c, double* BDSM_RESTRICT neg,
                                 double& min_pivot) noexcept BDSM_NONBLOCKING {
  const auto N = static_cast<std::size_t>(n);
  const auto K = static_cast<std::size_t>(k);
  min_pivot = 1.0;
  // 1. U: the k rows (= columns) of the block; G = U_KK, symmetric.
  for (std::size_t t = 0; t < K; ++t) {
    const double* row = a + static_cast<std::size_t>(rows[t]) * static_cast<std::size_t>(ld);
    for (std::size_t i = 0; i < N; ++i) U[t * N + i] = row[i];
  }
  for (std::size_t s = 0; s < K; ++s)
    for (std::size_t t = 0; t < K; ++t) G[s * K + t] = U[t * N + static_cast<std::size_t>(rows[s])];
  // 2. The factor in row order: l_t = e_t - sum_{s<t} c_s (G l_s)_t l_s (row t of L, entries <= t),
  //    h_t = G l_t, pivot den_t = 1 + dz_t (G l_t)_t, c_t = dz_t / den_t.
  //    U l_t is the block's column rows[t] after the first t updates (the sequential column), so h_t
  //    holds that column's entries on the k rows, and in exact arithmetic den_t is the t-th rank-one
  //    denominator (in double, to rounding).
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
    // Refuse as the rank-one path does (a NaN too), before the block is touched.
    if (!(den >= min_den)) return false;
    c[t] = dz[t] / den;
  }
  // 3. v_t = sqrt|c_t| U l_t, the sequential column t, and its sign.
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
  // 4. One fused pass applies all k terms, symmetric to the bit (host_block_downdate).
  host_block_downdate(a, ld, n, V, neg, k);
  return true;
}

// ===========================================================================================================
// The cost model: which path for k rows of an n-row block
// ===========================================================================================================

/// Estimated cost [ns] of each path for k changed rows of an n-row block: fits to the M2 Pro's
/// Release timings (bench_host_updates.cpp, BM_HostKernelRank1, BM_HostKernelRankK,
/// BM_HostKernelWoodbury and BM_HostUpdateRows; docs/PROGRESS.md, step A2):
///   rank_one  k (0.12 n^2 + 17)                     46 / 137 ns per update at n = 16 / 32
///   woodbury  0.12 n^2 k + 0.22 (n k^2 + k^3) + 60  0.35 / 0.77 / 1.80 us at n = 32, k = 2 / 4 / 8
///   rebuild   1.25 n^3 + 1000                       38.1 us at n = 32
/// Woodbury's final pass does the n^2 k multiply-adds that k Sherman-Morrison passes do, and
/// those passes are vectorized on a block that stays in L1, so the O(n k^2 + k^3) it adds is
/// never paid back; the refactor's n^3 is above n^2 k for every k <= n. Measured crossover:
/// none up to k = n = 32 (k rank-one updates at H = 32: 0.29 / 0.57 / 1.14 / 5.76 us for
/// k = 2 / 4 / 8 / 32; at k = 32 Woodbury 18.5 us and the refactor 39.5 us). The refresh rules
/// (64 updates, small denominators) still refactor.
///
/// The machine is the reference one, an Apple M2 Pro; "step A2" is the host update service's entry in
/// docs/PROGRESS.md (ADR-0002's step A2). The third column and the crossover's figures are measured,
/// the minimum of 3 runs of 3 repetitions (PROGRESS.md, step A2, and the commit that fitted the model),
/// not the fits' values: the fits stay within about 12% of the column (the rank-one fit gives 48 and
/// 140 ns, Woodbury's 0.34 / 0.68 / 1.61 us, the refactor's 42.0 us), close enough to rank the paths,
/// which differ by far more.
struct HostUpdateCosts {
  double rank_one_ns = 0.0;  ///< k Sherman-Morrison updates [ns]
  double woodbury_ns = 0.0;  ///< one Woodbury update of k rows [ns]
  double rebuild_ns = 0.0;   ///< the block's refactor [ns]
};
/// host_update_costs' fits for k changed rows of an n-row block (the table above). constexpr, so that
/// the choice can be pinned at compile time (the static_asserts below).
[[nodiscard]] constexpr HostUpdateCosts host_update_costs(int n, int k) noexcept {
  const double nn = n;
  const double kk = k;
  return {kk * (0.12 * nn * nn + 17.0), 0.12 * nn * nn * kk + 0.22 * (nn * kk * kk + kk * kk * kk) + 60.0,
          1.25 * nn * nn * nn + 1000.0};
}

/// The path for k changed rows of an n-row block (1 <= k <= n): the cheapest by
/// host_update_costs. A pure function of n and k, so the same events take the same path.
///
/// Ties go to rank_one, then to Woodbury. With today's fits it returns rank_one for every
/// 1 <= k <= n (the overview's "Why rank-one is the choice everywhere today"); the Cluster adds the
/// refresh rules on top (update_host_blocks).
[[nodiscard]] constexpr HostUpdateMethod host_update_method(int n, int k) noexcept {
  const HostUpdateCosts c = host_update_costs(n, k);
  if (c.rank_one_ns <= c.woodbury_ns && c.rank_one_ns <= c.rebuild_ns) return HostUpdateMethod::rank_one;
  return c.woodbury_ns <= c.rebuild_ns ? HostUpdateMethod::woodbury : HostUpdateMethod::rebuild;
}
// The choice at the engine's block sizes: one row of a 16-row block; 8 rows of the two-axis system's
// 32; every row of a 35-row block (ADR-0002 4.5: 32 or 35 rows). A change of the fits that moves any of
// them fails the build here.
static_assert(host_update_method(16, 1) == HostUpdateMethod::rank_one);
static_assert(host_update_method(32, 8) == HostUpdateMethod::rank_one);
static_assert(host_update_method(35, 35) == HostUpdateMethod::rank_one);

}  // namespace bdsm
