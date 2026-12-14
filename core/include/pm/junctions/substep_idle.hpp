#pragma once
// The A6 group's idle commit, its passes over a group string's modes (Cluster::substep_idle_commit,
// cluster_substep.hpp; ADR-0002 6.6, the collapsed map): per mode the jump v - c (vhat - vhat_prev),
// the map x_K = A^K x_jumped (+ sum_j U_j e_j with an engaged dashpot) in double, rounded to T once
// and stored, and from the stored state the sums the step needs.
//
//   fused_idle   an engaged dashpot's pass: 2E of the mapped state (the predicate's), 2E of the
//                jumped state (audited steps), each interior port's displacement change, and the
//                next step's idle sums (fa . v + fb . q and p_j = Phi_j . x). Every sum on four
//                lanes (mode 4i + l on lane l), the lanes added pairwise at the end,
//                (a0 + a1) + (a2 + a3): this pass's own order (Level 1 against explicit sub-steps,
//                ADR-0002 6.6).
//   lifted_idle  a lifted or undamped string's: 2E of the mapped state, 2E of the jumped state
//                (audited steps) and each interior port's displacement change, each one sum in mode
//                order (the per-mode path's arithmetic, Level 0 against it).
//
// Both read q, v and the weights from the bank's block columns, their base pointers addressed by
// `addr`: kernels::Contig on an arena bank, the columns' ModeOffsets on a StringLayout string's
// (blocks of four or eight modes, ADR-0003 6.3, so the four modes of a chunk from a multiple of four
// are consecutive in each column); mass, stiff and the group's tables are contiguous. Addressing
// changes which elements a pass reads, never an operation or its order: a pass on blocked columns
// gives the bits of the same pass on contiguous ones (tests/cpp/test_substep_idle.cpp).
//
// fused_idle is written with the SIMD layer (pm/simd/simd.hpp, ADR-0003 6.2): a chunk's four lanes
// are two vectors of two doubles (simd::vec<double, 2>: NEON and x86 f64x2, the scalar reference
// elsewhere), its partial sums held in registers across the chunk loop (KD > 0). It replaced (P5b's
// follow-up, docs/PROGRESS.md) scalar code written for the compiler's vectorizer, which compiled to
// a two-iteration lane loop with every partial sum stored and reloaded each chunk, and on blocked
// columns (its first form there) to a longer chunk loop with spilled pointers and a scalar tail: the
// A6 group's idle step on layout strings ran x1.14 of P5a's. Each lane makes the operations that
// code made, in its order (a NaN's sign and payload aside, simd.hpp's "Bits"): the jump, the map and
// each sum's multiply-adds as written in the scalar tail below, T's rounding by simd::narrow (float)
// and the lanes combined by simd::reduce_tree, (a0 + a1) + (a2 + a3). The tail (N % 4 modes)
// continues the lanes in scalar code from the chunk's block.
//
// lifted_idle's sums are serial chains (mode order), which no vector can take without reordering
// them: it runs the map on the layer as fused_idle does (the jump, A^K, T's rounding, and the
// products the sums take, per chunk of four modes as two vectors) and the chains lane by lane from
// the chunk's vectors, in mode order. The loop it replaced (with_modes, inlined into
// substep_idle_commit) left the map to the vectorizer, which LLVM 23 vectorized one way on
// contiguous columns and another on blocks, read a layout string's columns mode by mode through
// their addressing, and accumulated the port sums in memory in both addressings.
//
// tests/cpp/test_substep_idle.cpp checks both passes against a frozen copy of the code they
// replaced and against their reference-type instantiation (Ref), bit for bit, on contiguous and
// blocked columns, and A6 groups of StringLayout strings against arena strings in the cluster;
// simd_guard.cpp counts both passes' vector instructions.

#include <cstddef>
#include <type_traits>

#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/resonators/mode_column.hpp"
#include "pm/resonators/mode_kernels.hpp"
#include "pm/simd/simd.hpp"

namespace pm::substep_detail {

/// Interior ports and sub-steps a group string takes at most: SubstepString's kMaxPorts and
/// kMaxSteps (substep.hpp; cluster_substep.hpp checks that they agree). Kept here so that this
/// header needs only the kernels' headers (simd_guard.cpp includes it).
inline constexpr int kIdleMaxPorts = 4;
inline constexpr int kIdleMaxSteps = 16;

/// What one pass over an engaged group string's modes on the idle path returns (fused_idle).
struct IdleSums {
  double e2 = 0.0;                ///< sum_n m v^2 + k q^2 of the mapped state (twice its energy)
  double e2j = 0.0;               ///< ... of the jumped state (audited steps)
  double x = 0.0;                 ///< sum_n fa_n v_n + fb_n q_n of the mapped state: the next idle relation's
  double dy[kIdleMaxPorts] = {};  ///< per interior port: sum_n w_n (q_K - q)
  double p[kIdleMaxSteps] = {};   ///< per j < K: Phi_j . x_K, the next step's p_j
};

/// What one pass over a lifted group string's modes on the idle path returns (lifted_idle).
struct LiftedSums {
  double e2 = 0.0;                ///< sum_n m v^2 + k q^2 of the mapped state, in mode order
  double e2j = 0.0;               ///< ... of the jumped state (audited steps)
  double dy[kIdleMaxPorts] = {};  ///< per interior port: sum_n w_n (q_K - q)
};

/// One group string's state and tables for its idle pass (spans of its SubstepString and its fast
/// bank; uq, uv, phq and phv hold K rows of n, fused_idle's alone). q, v and w are the bank's block
/// columns (its base pointers, addressed by the pass's addressing: a StringLayout string's are in
/// blocks), mass and stiff contiguous.
template <class T>
struct IdleRow {
  std::size_t n = 0;
  T* q = nullptr;
  T* v = nullptr;
  const T* mass = nullptr;
  const T* stiff = nullptr;
  const T* w[kIdleMaxPorts] = {};
  const double *c = nullptr, *aqq = nullptr, *aqv = nullptr, *avq = nullptr, *avv = nullptr;
  const double *fa = nullptr, *fb = nullptr, *uq = nullptr, *uv = nullptr, *phq = nullptr, *phv = nullptr;
};

/// Modes per chunk of the idle passes: fused_idle's lanes (two vectors of two doubles).
inline constexpr int kIdleLanes = 4;

// Mode k's offset in a bank's block columns (q, v and the weights): k in an arena bank's, the
// columns' offsets in a StringLayout string's (in blocks of four or eight modes, so the four modes
// of a chunk from a multiple of four are consecutive).
PM_ALWAYS_INLINE std::size_t idle_at(kernels::Contig, std::size_t k) noexcept PM_NONBLOCKING { return k; }
PM_ALWAYS_INLINE std::size_t idle_at(const ModeOffsets& o, std::size_t k) noexcept PM_NONBLOCKING {
  return o(k);
}

/// A chunk's four values of a T column from p, as two vectors of doubles (D): two loads in double,
/// one float vector widened in float (exact).
template <class D, class F, class T>
PM_ALWAYS_INLINE void idle_load(const T* PM_RESTRICT p, D (&x)[2]) noexcept PM_NONBLOCKING {
  if constexpr (std::is_same_v<T, double>) {
    x[0] = D::load(p);
    x[1] = D::load(p + 2);
  } else {
    const F f = F::load(p);
    x[0] = simd::widen_lo(f);
    x[1] = simd::widen_hi(f);
  }
}

/// Stores a chunk's four values (two vectors of doubles) to a T column at p, rounded to T (a
/// float's rounding: simd::narrow), and gives the values stored, in double, in y.
template <class D, class F, class T>
PM_ALWAYS_INLINE void idle_store(T* PM_RESTRICT p, const D (&x)[2], D (&y)[2]) noexcept PM_NONBLOCKING {
  if constexpr (std::is_same_v<T, double>) {
    simd::store(p, x[0]);
    simd::store(p + 2, x[1]);
    y[0] = x[0];
    y[1] = x[1];
  } else {
    const F f = simd::narrow(x[0], x[1]);
    simd::store(p, f);
    y[0] = simd::widen_lo(f);
    y[1] = simd::widen_hi(f);
  }
}

/// fused_idle's tail: modes 0, ..., n - 1 from base pointers moved to the tail's first mode (the
/// block columns to its chunk's offset, the rest to the mode), mode l on lane l, each lane's
/// operations of the chunk loop in its order (the efforts' rows N apart). Both addressings run
/// this one loop, so the compiler builds it alike.
template <class T, int P, int KM, bool Audit>
PM_ALWAYS_INLINE void idle_tail(std::size_t n, std::size_t N, int kd, T* PM_RESTRICT q, T* PM_RESTRICT v,
                                const T* PM_RESTRICT mass, const T* PM_RESTRICT stiff,
                                const T* const* PM_RESTRICT wp, const double* PM_RESTRICT c,
                                const double* PM_RESTRICT aqq, const double* PM_RESTRICT aqv,
                                const double* PM_RESTRICT avq, const double* PM_RESTRICT avv,
                                const double* PM_RESTRICT fa, const double* PM_RESTRICT fb,
                                const double* PM_RESTRICT uq, const double* PM_RESTRICT uv,
                                const double* PM_RESTRICT phq, const double* PM_RESTRICT phv, double dv,
                                const double (&ed)[KM], double (&le)[kIdleLanes], double (&lej)[kIdleLanes],
                                double (&lx)[kIdleLanes], double (&ldy)[P][kIdleLanes],
                                double (&lp)[KM][kIdleLanes]) noexcept PM_NONBLOCKING {
  const T* PM_RESTRICT w[P];
  for (int t = 0; t < P; ++t) w[t] = wp[t];
  for (std::size_t l = 0; l < n; ++l) {
    const double q0 = static_cast<double>(q[l]);
    const double vj = fmadd(-c[l], dv, static_cast<double>(v[l]));  // the jump
    double qk = fmadd(aqq[l], q0, aqv[l] * vj);                     // A^K
    double vk = fmadd(avq[l], q0, avv[l] * vj);
    for (int j = 0; j < kd; ++j) {  // + sum_j U_j e_j
      qk = fmadd(uq[static_cast<std::size_t>(j) * N + l], ed[j], qk);
      vk = fmadd(uv[static_cast<std::size_t>(j) * N + l], ed[j], vk);
    }
    const T q1 = static_cast<T>(qk);
    const T v1 = static_cast<T>(vk);
    q[l] = q1;
    v[l] = v1;
    const double qn = static_cast<double>(q1);
    const double vn = static_cast<double>(v1);
    const double m = static_cast<double>(mass[l]);
    const double kk = static_cast<double>(stiff[l]);
    le[l] = fmadd(m * vn, vn, fmadd(kk * qn, qn, le[l]));
    if constexpr (Audit) lej[l] = fmadd(m * vj, vj, fmadd(kk * q0, q0, lej[l]));
    const double dq = qn - q0;
    for (int t = 0; t < P; ++t) ldy[t][l] = fmadd(static_cast<double>(w[t][l]), dq, ldy[t][l]);
    lx[l] = fmadd(fa[l], vn, fmadd(fb[l], qn, lx[l]));
    for (int j = 0; j < kd; ++j)
      lp[j][l] = fmadd(phq[static_cast<std::size_t>(j) * N + l], qn,
                       fmadd(phv[static_cast<std::size_t>(j) * N + l], vn, lp[j][l]));
  }
}

// A loop over fused_idle's K efforts, j = 0, ..., K - 1: unrolled where K is known at compile time
// (KD > 0), so that the efforts' vectors and partial sums stay in registers whatever the compiler's
// heuristics (GCC 16 had kept three or four as a loop), at run time otherwise (KD 0).
#define PM_IDLE_EFFORTS(j, ...)    \
  if constexpr (KD > 0) {          \
    PM_SIMD_UNROLL                 \
    for (int j = 0; j < KD; ++j) { \
      __VA_ARGS__                  \
    }                              \
  } else {                         \
    for (int j = 0; j < kd; ++j) { \
      __VA_ARGS__                  \
    }                              \
  }

/// One pass over an engaged group string's modes on the idle path (the header comment): P interior
/// ports and KD = K dashpot efforts (KD 0: K = k_run given at run time, at most kMaxSteps). Every
/// array is a restrict-qualified parameter (the stores into q and v must not alias the tables).
/// addr: the addressing of q, v and w (idle_at). Ref: the scalar reference types for the chunk's
/// vectors (simd::ref, the tests' twin); the build's native ones otherwise.
template <class T, int P, int KD, bool Audit, class A, bool Ref = false>
PM_ALWAYS_INLINE void fused_idle(std::size_t N, int k_run, T* PM_RESTRICT q, T* PM_RESTRICT v,
                                 const T* PM_RESTRICT mass, const T* PM_RESTRICT stiff,
                                 const T* const* PM_RESTRICT wp, const double* PM_RESTRICT c,
                                 const double* PM_RESTRICT aqq, const double* PM_RESTRICT aqv,
                                 const double* PM_RESTRICT avq, const double* PM_RESTRICT avv,
                                 const double* PM_RESTRICT fa, const double* PM_RESTRICT fb,
                                 const double* PM_RESTRICT uq, const double* PM_RESTRICT uv,
                                 const double* PM_RESTRICT phq, const double* PM_RESTRICT phv, double dv,
                                 const double* PM_RESTRICT e, IdleSums& out,
                                 [[maybe_unused]] A addr) noexcept PM_NONBLOCKING {
  static_assert(P >= 1 && P <= kIdleMaxPorts, "an engaged string's interior ports");
  using D = std::conditional_t<Ref, simd::ref<double, 2>, simd::vec<double, 2>>;
  using F = std::conditional_t<Ref, simd::ref<float, 4>, simd::vec<float, 4>>;
  constexpr int L = kIdleLanes;
  constexpr int J = L / D::width;  // vectors per chunk
  static_assert(J == 2, "a chunk's four lanes are two vectors of two doubles");
  constexpr int KM = KD > 0 ? KD : kIdleMaxSteps;
  const int kd = KD > 0 ? KD : k_run;
  const T* PM_RESTRICT w[P];
  PM_SIMD_UNROLL
  for (int t = 0; t < P; ++t) w[t] = wp[t];
  double ed[KM];
  PM_IDLE_EFFORTS(j, ed[j] = e[j];)
  const D dvb = D::broadcast(dv);
  D eb[KM];
  PM_IDLE_EFFORTS(j, eb[j] = D::broadcast(ed[j]);)
  D ae[J], aej[J], ax[J], ady[P][J], ap[KM][J];
  PM_SIMD_UNROLL
  for (int h = 0; h < J; ++h) {
    ae[h] = aej[h] = ax[h] = D::zero();
    PM_SIMD_UNROLL
    for (int t = 0; t < P; ++t) ady[t][h] = D::zero();
    PM_SIMD_UNROLL
    for (int j = 0; j < KM; ++j) ap[j][h] = D::zero();
  }
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    const std::size_t ib = idle_at(addr, i);
    D q0[J], v0[J], vj[J], qk[J], vk[J], qn[J], vn[J], m[J], kk[J], wt[P][J];
    idle_load<D, F>(q + ib, q0);
    idle_load<D, F>(v + ib, v0);
    PM_SIMD_UNROLL
    for (int h = 0; h < J; ++h) {
      const std::size_t k = i + static_cast<std::size_t>(h * D::width);
      vj[h] = simd::fmadd(simd::neg(D::load(c + k)), dvb, v0[h]);                        // the jump
      qk[h] = simd::fmadd(D::load(aqq + k), q0[h], simd::mul(D::load(aqv + k), vj[h]));  // A^K
      vk[h] = simd::fmadd(D::load(avq + k), q0[h], simd::mul(D::load(avv + k), vj[h]));
      PM_IDLE_EFFORTS(j, /* + sum_j U_j e_j */
                      const std::size_t r = static_cast<std::size_t>(j) * N + k;
                      qk[h] = simd::fmadd(D::load(uq + r), eb[j], qk[h]);
                      vk[h] = simd::fmadd(D::load(uv + r), eb[j], vk[h]);)
    }
    idle_store<D, F>(q + ib, qk, qn);
    idle_store<D, F>(v + ib, vk, vn);
    idle_load<D, F>(mass + i, m);
    idle_load<D, F>(stiff + i, kk);
    PM_SIMD_UNROLL
    for (int t = 0; t < P; ++t) idle_load<D, F>(w[t] + ib, wt[t]);
    PM_SIMD_UNROLL
    for (int h = 0; h < J; ++h) {
      const std::size_t k = i + static_cast<std::size_t>(h * D::width);
      ae[h] = simd::fmadd(simd::mul(m[h], vn[h]), vn[h], simd::fmadd(simd::mul(kk[h], qn[h]), qn[h], ae[h]));
      if constexpr (Audit)
        aej[h] =
            simd::fmadd(simd::mul(m[h], vj[h]), vj[h], simd::fmadd(simd::mul(kk[h], q0[h]), q0[h], aej[h]));
      const D dq = simd::sub(qn[h], q0[h]);
      PM_SIMD_UNROLL
      for (int t = 0; t < P; ++t) ady[t][h] = simd::fmadd(wt[t][h], dq, ady[t][h]);
      ax[h] = simd::fmadd(D::load(fa + k), vn[h], simd::fmadd(D::load(fb + k), qn[h], ax[h]));
      PM_IDLE_EFFORTS(
          j, const std::size_t r = static_cast<std::size_t>(j) * N + k;
          ap[j][h] = simd::fmadd(D::load(phq + r), qn[h], simd::fmadd(D::load(phv + r), vn[h], ap[j][h]));)
    }
  }
  if (i < N) {
    // The tail: modes i, ..., N - 1 on lanes 0, 1, ..., in one chunk of the block columns (from
    // the chunk's offset), each lane's operations as in the chunk loop.
    double le[L], lej[L], lx[L], ldy[P][L], lp[KM][L];
    PM_SIMD_UNROLL
    for (int h = 0; h < J; ++h) {
      simd::store(le + h * D::width, ae[h]);
      simd::store(lej + h * D::width, aej[h]);
      simd::store(lx + h * D::width, ax[h]);
      PM_SIMD_UNROLL
      for (int t = 0; t < P; ++t) simd::store(ldy[t] + h * D::width, ady[t][h]);
      PM_IDLE_EFFORTS(j, simd::store(lp[j] + h * D::width, ap[j][h]);)
    }
    const std::size_t ib = idle_at(addr, i);
    const T* wt[P];
    for (int t = 0; t < P; ++t) wt[t] = w[t] + ib;
    idle_tail<T, P, KM, Audit>(N - i, N, kd, q + ib, v + ib, mass + i, stiff + i, wt, c + i, aqq + i, aqv + i,
                               avq + i, avv + i, fa + i, fb + i, uq + i, uv + i, phq + i, phv + i, dv, ed, le,
                               lej, lx, ldy, lp);
    out.e2 = simd::detail::tree<double, L>(le);
    out.e2j = simd::detail::tree<double, L>(lej);
    out.x = simd::detail::tree<double, L>(lx);
    for (int t = 0; t < P; ++t) out.dy[t] = simd::detail::tree<double, L>(ldy[t]);
    PM_IDLE_EFFORTS(j, out.p[j] = simd::detail::tree<double, L>(lp[j]);)
    return;
  }
  out.e2 = simd::reduce_tree(ae);
  out.e2j = simd::reduce_tree(aej);
  out.x = simd::reduce_tree(ax);
  PM_SIMD_UNROLL
  for (int t = 0; t < P; ++t) out.dy[t] = simd::reduce_tree(ady[t]);
  PM_IDLE_EFFORTS(j, out.p[j] = simd::reduce_tree(ap[j]);)
}
#undef PM_IDLE_EFFORTS

// fused_idle on a group string's row (the call keeps the parameters restrict-qualified).
template <class T, int P, int KD, bool Audit, class A>
void fused_idle_row(const IdleRow<T>& r, int K, double dv, const double* e, IdleSums& out,
                    A addr) noexcept PM_NONBLOCKING {
  fused_idle<T, P, KD, Audit>(r.n, K, r.q, r.v, r.mass, r.stiff, r.w, r.c, r.aqq, r.aqv, r.avq, r.avv, r.fa,
                              r.fb, r.uq, r.uv, r.phq, r.phv, dv, e, out, addr);
}
// fused_idle for P interior ports and K sub-steps: K = 1-4 (the selection's damped keys: K = 2)
// with the efforts' loops unrolled, larger K at run time.
template <class T, int P, bool Audit, class A>
void fused_idle_k(int K, const IdleRow<T>& r, double dv, const double* e, IdleSums& out,
                  A addr) noexcept PM_NONBLOCKING {
  switch (K) {
    case 1:
      fused_idle_row<T, P, 1, Audit>(r, K, dv, e, out, addr);
      break;
    case 2:
      fused_idle_row<T, P, 2, Audit>(r, K, dv, e, out, addr);
      break;
    case 3:
      fused_idle_row<T, P, 3, Audit>(r, K, dv, e, out, addr);
      break;
    case 4:
      fused_idle_row<T, P, 4, Audit>(r, K, dv, e, out, addr);
      break;
    default:
      fused_idle_row<T, P, 0, Audit>(r, K, dv, e, out, addr);
      break;
  }
}

template <class T, bool Audit, class A = kernels::Contig>
void fused_idle_pk(int P, int K, const IdleRow<T>& r, double dv, const double* e, IdleSums& out,
                   A addr = A{}) noexcept PM_NONBLOCKING {
  switch (P) {
    case 1:
      fused_idle_k<T, 1, Audit>(K, r, dv, e, out, addr);
      break;
    case 2:
      fused_idle_k<T, 2, Audit>(K, r, dv, e, out, addr);
      break;
    case 3:
      fused_idle_k<T, 3, Audit>(K, r, dv, e, out, addr);
      break;
    default:
      fused_idle_k<T, 4, Audit>(K, r, dv, e, out, addr);
      break;
  }
}

// The per-mode work of lifted_idle's tail, mode k at kb in the bank's block columns (q, v and w; k
// elsewhere): the per-mode path's arithmetic, each sum one chain in mode order, as the chunk loop's
// lanes make it.
#define PM_SUBSTEP_LIFTED_MODE(k, kb)                                                    \
  {                                                                                      \
    const double q0 = static_cast<double>(q[kb]);                                        \
    const double vj = fmadd(-c[k], dv, static_cast<double>(v[kb])); /* the jump */       \
    const T q1 = static_cast<T>(fmadd(aqq[k], q0, aqv[k] * vj));    /* A^K */            \
    const T v1 = static_cast<T>(fmadd(avq[k], q0, avv[k] * vj));                         \
    q[kb] = q1;                                                                          \
    v[kb] = v1;                                                                          \
    const double m = static_cast<double>(mass[k]);                                       \
    const double kk = static_cast<double>(stiff[k]);                                     \
    const double qn = static_cast<double>(q1);                                           \
    const double vn = static_cast<double>(v1);                                           \
    e2 = fmadd(m * vn, vn, fmadd(kk * qn, qn, e2));                                      \
    if constexpr (Audit) e2j = fmadd(m * vj, vj, fmadd(kk * q0, q0, e2j));               \
    const double dq = qn - q0;                                                           \
    PM_SIMD_UNROLL                                                                       \
    for (int t = 0; t < P; ++t) dy[t] = fmadd(static_cast<double>(w[t][kb]), dq, dy[t]); \
  }

/// One pass over a lifted (or undamped) group string's modes on the idle path (the header comment):
/// P interior ports (0 to kIdleMaxPorts). The map runs on the SIMD layer as fused_idle's does (a
/// chunk's four modes as two vectors of two doubles, T's rounding through simd::narrow), with the
/// products its sums take (m v, k q, and m v_j, k q_0 audited) and each mode's displacement change;
/// the sums are chains in mode order, taken lane by lane from the chunk's vectors (scalar: their
/// order is the per-mode path's). The tail runs the per-mode code on base pointers moved to its
/// chunk. addr: the addressing of q, v and w (idle_at); Ref: the scalar reference types for the
/// chunk's vectors (the tests' twin).
template <class T, int P, bool Audit, class A, bool Ref = false>
PM_ALWAYS_INLINE void lifted_idle(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v,
                                  const T* PM_RESTRICT mass, const T* PM_RESTRICT stiff,
                                  const T* const* PM_RESTRICT wp, const double* PM_RESTRICT c,
                                  const double* PM_RESTRICT aqq, const double* PM_RESTRICT aqv,
                                  const double* PM_RESTRICT avq, const double* PM_RESTRICT avv, double dv,
                                  LiftedSums& out, [[maybe_unused]] A addr) noexcept PM_NONBLOCKING {
  static_assert(P >= 0 && P <= kIdleMaxPorts, "a group string's interior ports");
  using D = std::conditional_t<Ref, simd::ref<double, 2>, simd::vec<double, 2>>;
  using F = std::conditional_t<Ref, simd::ref<float, 4>, simd::vec<float, 4>>;
  constexpr int PW = P > 0 ? P : 1;
  constexpr int L = kIdleLanes;
  constexpr int J = L / D::width;  // vectors per chunk
  static_assert(J == 2, "a chunk's four lanes are two vectors of two doubles");
  const T* PM_RESTRICT w[PW] = {};
  PM_SIMD_UNROLL
  for (int t = 0; t < P; ++t) w[t] = wp[t];
  double e2 = 0.0;
  [[maybe_unused]] double e2j = 0.0;
  double dy[PW] = {};
  const D dvb = D::broadcast(dv);
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    const std::size_t ib = idle_at(addr, i);
    D q0[J], v0[J], vj[J], qk[J], vk[J], qn[J], vn[J], m[J], kk[J];
    idle_load<D, F>(q + ib, q0);
    idle_load<D, F>(v + ib, v0);
    PM_SIMD_UNROLL
    for (int h = 0; h < J; ++h) {
      const std::size_t k = i + static_cast<std::size_t>(h * D::width);
      vj[h] = simd::fmadd(simd::neg(D::load(c + k)), dvb, v0[h]);                        // the jump
      qk[h] = simd::fmadd(D::load(aqq + k), q0[h], simd::mul(D::load(aqv + k), vj[h]));  // A^K
      vk[h] = simd::fmadd(D::load(avq + k), q0[h], simd::mul(D::load(avv + k), vj[h]));
    }
    idle_store<D, F>(q + ib, qk, qn);
    idle_store<D, F>(v + ib, vk, vn);
    idle_load<D, F>(mass + i, m);
    idle_load<D, F>(stiff + i, kk);
    // The chains' terms, mode i + l on lane l: m vn, kk qn, vn, qn and qn - q0 (and audited m vj,
    // kk q0, vj and q0).
    double tv[L], tq[L], xv[L], xq[L], dq[L];
    [[maybe_unused]] double tvj[L], tqj[L], xvj[L], xq0[L];
    PM_SIMD_UNROLL
    for (int h = 0; h < J; ++h) {
      const int o = h * D::width;
      simd::store(tv + o, simd::mul(m[h], vn[h]));
      simd::store(tq + o, simd::mul(kk[h], qn[h]));
      simd::store(xv + o, vn[h]);
      simd::store(xq + o, qn[h]);
      simd::store(dq + o, simd::sub(qn[h], q0[h]));
      if constexpr (Audit) {
        simd::store(tvj + o, simd::mul(m[h], vj[h]));
        simd::store(tqj + o, simd::mul(kk[h], q0[h]));
        simd::store(xvj + o, vj[h]);
        simd::store(xq0 + o, q0[h]);
      }
    }
    PM_SIMD_UNROLL
    for (int l = 0; l < L; ++l) {
      e2 = fmadd(tv[l], xv[l], fmadd(tq[l], xq[l], e2));
      if constexpr (Audit) e2j = fmadd(tvj[l], xvj[l], fmadd(tqj[l], xq0[l], e2j));
      const std::size_t kb = ib + static_cast<std::size_t>(l);
      PM_SIMD_UNROLL
      for (int t = 0; t < P; ++t) dy[t] = fmadd(static_cast<double>(w[t][kb]), dq[l], dy[t]);
    }
  }
  if (i < N) {  // the tail, from base pointers moved to its first mode (fused_idle's tail says why)
    const std::size_t ib = idle_at(addr, i);
    q += ib;
    v += ib;
    PM_SIMD_UNROLL
    for (int t = 0; t < P; ++t) w[t] += ib;
    mass += i;
    stiff += i;
    c += i;
    aqq += i;
    aqv += i;
    avq += i;
    avv += i;
    for (std::size_t l = 0; l < N - i; ++l) PM_SUBSTEP_LIFTED_MODE(l, l)
  }
  out.e2 = e2;
  out.e2j = e2j;
  for (int t = 0; t < P; ++t) out.dy[t] = dy[t];
}
#undef PM_SUBSTEP_LIFTED_MODE

// lifted_idle on a group string's row.
template <class T, int P, bool Audit, class A>
void lifted_idle_row(const IdleRow<T>& r, double dv, LiftedSums& out, A addr) noexcept PM_NONBLOCKING {
  lifted_idle<T, P, Audit>(r.n, r.q, r.v, r.mass, r.stiff, r.w, r.c, r.aqq, r.aqv, r.avq, r.avv, dv, out,
                           addr);
}

template <class T, bool Audit, class A = kernels::Contig>
void lifted_idle_p(int P, const IdleRow<T>& r, double dv, LiftedSums& out,
                   A addr = A{}) noexcept PM_NONBLOCKING {
  switch (P) {
    case 0:
      lifted_idle_row<T, 0, Audit>(r, dv, out, addr);
      break;
    case 1:
      lifted_idle_row<T, 1, Audit>(r, dv, out, addr);
      break;
    case 2:
      lifted_idle_row<T, 2, Audit>(r, dv, out, addr);
      break;
    case 3:
      lifted_idle_row<T, 3, Audit>(r, dv, out, addr);
      break;
    default:
      lifted_idle_row<T, 4, Audit>(r, dv, out, addr);
      break;
  }
}

}  // namespace pm::substep_detail
