#pragma once
// -- Junctions / Sub-stepping's idle passes: a group string's K sub-steps in one pass over its modes --------
// OBJECT:    the kernels of a sub-stepped group's idle commit (Cluster::substep_idle_commit,
//            cluster_substep.hpp): on a host step with no contact live or able to close, one pass
//            over a group string's modes jumps each mode, maps it by A_n^K (with an engaged dashpot,
//            plus its K efforts' terms), stores the new state rounded once to T, and forms from the
//            stored state the sums the step needs. fused_idle is an engaged dashpot's pass,
//            lifted_idle a lifted or undamped string's.
// INVARIANT: addressing changes which elements a pass reads, never an operation or its order: on a
//            StringLayout string's blocks a pass gives the bits it gives on contiguous columns; each
//            pass gives the bits of the scalar code it replaced (frozen in
//            tests/cpp/legacy_substep_idle.hpp) and of its own instantiation on the SIMD layer's scalar
//            reference types (a NaN's sign and payload aside, simd.hpp's "Bits"); a pass writes q and
//            v of its N modes and no other element of the blocks; the passes never allocate, lock or
//            call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_substep_idle.cpp's "Idle passes: blocked columns give the contiguous bits,
//            and the frozen copy's" (every port count, N = 0 to 25, K = 1 to 4 and 6, audited or not,
//            random, signed-zero, subnormal and non-finite values, IEEE and flush-to-zero, double and
//            float; against the frozen copy and the Ref instantiation), "Idle passes: zero
//            states map to the zeros IEEE gives" and "Idle passes: A6 groups of StringLayout segments
//            step as arena strings, bit for bit"; test_substep_dampers.cpp's "Damped sub-stepping:
//            layout strings take the idle path bit for bit as arena strings"; the simd_guard test
//            (simd_guard.cpp): each pass's vector instructions per chunk at least its minimum on both
//            addressings, and fused_idle's blocked form the same as its contiguous twin; static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it
//            (clang 20+).
// SEE:       ADR-0002 6.6 (the idle path, the collapsed coupled map); ADR-0003 2.1 (Level 0: bit for
//            bit; Level 1: the same equations rounded differently), 6.2 (the SIMD layer), 6.3 (the
//            block layout); substep.hpp (the model and the tables); cluster_substep.hpp
//            (substep_idle_commit, the caller); simd.hpp (the layer); mode_column.hpp (ModeOffsets).
//
// What a pass computes. On an idle host step the K sub-steps of a group string are a closed-form
// map of its modes (substep.hpp, "One host step, in brief"; ADR-0002 6.6). With dv = vhat_new -
// vhat_old, the change of the held flow at this host node, each mode n takes, in double and in the
// code's names (the tables per mode: c = c_n, aqq ... avv = A_n^K, uq_j and uv_j = U_j):
//
//   vj = fmadd(-c, dv, v)                                        the node jump, v - c_n dv (q0 = q)
//   qk = fmadd(aqq, q0, aqv vj),  vk = fmadd(avq, q0, avv vj)    A_n^K
//   qk = fmadd(uq_j, e_j, qk),    vk = fmadd(uv_j, e_j, vk)      j = 0, ..., K - 1 (fused_idle)
//   q = T(qk),  v = T(vk)                                        rounded once to T, and stored
//
// and, with qn and vn the stored values read back in double, adds to its sums
//
//   e2   = fmadd(m vn, vn, fmadd(k qn, qn, e2))       twice the mapped state's energy
//   e2j  = fmadd(m vj, vj, fmadd(k q0, q0, e2j))      twice the jumped state's (audited steps)
//   dy_t = fmadd(w_t, qn - q0, dy_t)                  interior port t's displacement change
//   x    = fmadd(fa, vn, fmadd(fb, qn, x))            next step's idle beta-flow change (fused_idle)
//   p_j  = fmadd(phq_j, qn, fmadd(phv_j, vn, p_j))    next step's projections Phi_j . x (fused_idle)
//
// (m the modal mass [kg], k the mapped stiffness [N/m], w_t the weight at port t). The caller turns
// them into the step: the energy the predicate reads next (e2 / 2), the modes' dissipation
// (e2j - e2) / 2, each port's displacement change (dy plus the constraint mode's psi T vhat), and
// for fused_idle the sums its next idle relation reads instead of a pass of its own. The efforts e_j
// (fused_idle's) come from the caller, which forms them from the cached projections first.
//
// Summation order. lifted_idle keeps each sum one chain in mode order: the per-mode path's
// arithmetic (the sub-stepping's first form, step A6, before the dampers came), so a lifted or
// undamped string's idle step is bit for bit what that path computed (Level 0 against it, ADR-0003
// 2.1). fused_idle keeps every sum on four lanes, mode 4i + l on lane l, and adds the lanes pairwise
// at the end, (a0 + a1) + (a2 + a3) (simd::reduce_tree): this pass's own order, the same equations
// as K explicit sub-steps rounded differently (Level 1 against them: test_substep_dampers.cpp's
// "Damped sub-stepping: the collapsed coupled map agrees with explicit sub-steps", to 1e-11 of the
// peaks).
//
// The lanes (fused_idle). A chunk is four consecutive modes (kIdleLanes), held as two vectors of two
// doubles (simd::vec<double, 2>: NEON's and x86's f64x2, the scalar reference elsewhere). Each lane
// makes the scalar code's operations in its order (a NaN's sign and payload aside, simd.hpp's "Bits"):
// the jump, the map and each sum's multiply-adds as idle_tail writes them, T's rounding by
// simd::narrow (float), and the lanes combined by simd::reduce_tree. Where K is known at compile time
// (KD = K, 1 to 4, the efforts' loops unrolled) the partial sums stay in registers across the chunk
// loop; for a larger K the efforts' loops run to K over kIdleMaxSteps partial-sum slots. The tail
// (N % 4 modes) continues the lanes in scalar code, mode i + l on lane l as in a chunk, from base
// pointers moved to the tail's chunk: one loop for both addressings, so the compiler builds it alike.
//
// The chains (lifted_idle). Its sums are serial chains in mode order, which no vector can take
// without reordering them. So it runs on the layer what has no order, a chunk at a time (the jump,
// the map, T's rounding, and the products its sums take: m vn, k qn, and m vj, k q0 audited), and
// takes the chains lane by lane from the chunk's vectors, in mode order.
//
// Addressing. q, v and the weights are a bank's block columns: contiguous on an arena bank
// (kernels::Contig, mode k at k), in blocks of four or eight modes on a StringLayout string's (its
// ModeOffsets, mode k at offsets(k): ADR-0003 6.3). A block starts at a multiple of four modes, so a
// chunk's four modes are consecutive in every column, and one offset per chunk (idle_at) reads them.
// mass, stiff and the group's tables are contiguous. Addressing changes which elements a pass reads,
// never an operation or its order.
//
// Why explicit kernels on the SIMD layer (ADR-0003 6.2; docs/PROGRESS.md, "P5b's follow-up"). The
// block layout (step P5b) left a sub-stepped key's idle host step on layout strings 1.14 times as
// long as before it with the dampers resting (1.04 lifted). The passes were scalar code in
// cluster_substep.hpp, written for the compiler's vectorizer: fused_idle's four-lane loop compiled to
// a two-iteration loop at two lanes whose partial sums were stored and reloaded every chunk, and on
// blocks to a longer chunk loop with spilled pointers and a scalar tail; the lifted loop (through
// ModalBank::with_modes, inlined into the commit) read a layout string's columns mode by mode through
// their addressing and accumulated the port sums in memory, in both addressings. Written on the
// layer, a kernel's vectors cannot be turned scalar by the compiler's heuristics, and the simd_guard
// test counts them in the build's own object code. lifted_idle's map went on the layer too, after
// its first form here left it to the vectorizer, which LLVM 23 vectorized one way on contiguous
// columns and another on blocks in one float form (simd_guard found it). Afterwards the idle step on
// layout strings took 0.77 to 0.84 of its time before the block layout (double; docs/PROGRESS.md).
//
// Why this header keeps its own limits (kIdleMaxPorts, kIdleMaxSteps). simd_guard.cpp includes it
// alone, to count the passes' instructions; through substep.hpp it would include modal_bank.hpp and
// its kernel digest hook, which changed simd_guard's record in a Level-0 run. cluster_substep.hpp
// checks that the limits equal SubstepString's (a static_assert).
//
// Life cycle: per host step, on the audio thread or, in a job, on the participant that runs the group's
// commit, from Cluster::substep_idle_commit, once per group string on an idle step: fused_idle_pk or
// lifted_idle_p dispatches on the interior ports P (and on K), then the pass runs. No allocation, no locks.
//
// Not here: the tables (substep.hpp; cluster_substep.hpp's substep_tables and
// substep_dash_constants); the dashpot's efforts e_j and its dissipation, the rigid bodies' and the
// contacts' idle step, and the audit's booking (cluster_substep.hpp, substep_idle_commit).

#include <cstddef>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/mode_column.hpp"
#include "bdsm/resonators/mode_kernels.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm::substep_detail {

// ===========================================================================================================
// Limits, results and inputs
// ===========================================================================================================

/// Interior ports and sub-steps a group string takes at most: SubstepString's kMaxPorts and
/// kMaxSteps (substep.hpp; cluster_substep.hpp checks that they agree). Kept here so that this
/// header needs only the kernels' headers (simd_guard.cpp includes it: the overview says why).
inline constexpr int kIdleMaxPorts = 4;
/// The dashpot's efforts at most (see kIdleMaxPorts): K <= 16 of them, or a pair's twice as many. Where this
/// file says K of them, it is their number.
inline constexpr int kIdleMaxSteps = 32;

/// What one pass over an engaged group string's modes on the idle path returns (fused_idle), in
/// double. Each sum is formed on four lanes and combined (a0 + a1) + (a2 + a3).
struct IdleSums {
  double e2 = 0.0;   ///< sum_n m v^2 + k q^2 of the mapped state (twice its energy) [J]
  double e2j = 0.0;  ///< ... of the jumped state (audited steps; 0 otherwise) [J]
  /// sum_n fa_n v_n + fb_n q_n of the mapped state: the next idle relation's beta-flow change before
  /// its efforts' terms [kg m/s] (SubstepString::xnext).
  double x = 0.0;
  double dy[kIdleMaxPorts] = {};  ///< per interior port: sum_n w_n (q_K - q), the modes' share [m]
  double p[kIdleMaxSteps] = {};   ///< per j < K: Phi_j . x_K, the next step's p_j [m/s]
};

/// What one pass over a lifted group string's modes on the idle path returns (lifted_idle), in
/// double. Each sum is one chain in mode order.
struct LiftedSums {
  double e2 = 0.0;                ///< sum_n m v^2 + k q^2 of the mapped state, in mode order [J]
  double e2j = 0.0;               ///< ... of the jumped state (audited steps; 0 otherwise) [J]
  double dy[kIdleMaxPorts] = {};  ///< per interior port: sum_n w_n (q_K - q), the modes' share [m]
};

/// One group string's state and tables for its idle pass (spans of its SubstepString and its fast
/// bank; uq, uv, phq and phv hold K rows of n, fused_idle's alone). q, v and w are the bank's block
/// columns (its base pointers, addressed by the pass's addressing: a StringLayout string's are in
/// blocks), mass and stiff contiguous. A view: Cluster::substep_idle_commit fills it for one call,
/// and the pass writes only through q and v.
template <class T>
struct IdleRow {
  std::size_t n = 0;               ///< N, the string's modes
  T* q = nullptr;                  ///< the modes' q [m] (block column; written)
  T* v = nullptr;                  ///< the modes' v [m/s] (block column; written)
  const T* mass = nullptr;         ///< modal masses m [kg] (contiguous)
  const T* stiff = nullptr;        ///< mapped stiffnesses k = m Omega^2 [N/m] (contiguous)
  const T* w[kIdleMaxPorts] = {};  ///< the interior ports' weight columns (block columns)
  /// c_n and A_n^K's entries (SubstepString's tables, contiguous, in double).
  const double *c = nullptr, *aqq = nullptr, *aqv = nullptr, *avq = nullptr, *avv = nullptr;
  /// fused_idle's: the idle functional (fa, fb), U_j (uq, uv) and Phi_j (phq, phv), K rows of n.
  const double *fa = nullptr, *fb = nullptr, *uq = nullptr, *uv = nullptr, *phq = nullptr, *phv = nullptr;
};

/// Modes per chunk of the idle passes: fused_idle's lanes (two vectors of two doubles).
inline constexpr int kIdleLanes = 4;

// ===========================================================================================================
// Helpers: addressing, a chunk's loads and stores
// ===========================================================================================================

/// Mode k's offset in a bank's block columns (q, v and the weights): k in an arena bank's, the
/// columns' offsets in a StringLayout string's (in blocks of four or eight modes, so the four modes
/// of a chunk from a multiple of four are consecutive). Found once per chunk.
BDSM_ALWAYS_INLINE std::size_t idle_at(kernels::Contig, std::size_t k) noexcept BDSM_NONBLOCKING { return k; }
/// The same on a StringLayout string's blocks: o(k), every block column's offset of mode k.
BDSM_ALWAYS_INLINE std::size_t idle_at(const ModeOffsets& o, std::size_t k) noexcept BDSM_NONBLOCKING {
  return o(k);
}

/// A chunk's four values of a T column from p, as two vectors of doubles (D): two loads in double,
/// one float vector widened in float (exact). F is the float vector type of four lanes.
template <class D, class F, class T>
BDSM_ALWAYS_INLINE void idle_load(const T* BDSM_RESTRICT p, D (&x)[2]) noexcept BDSM_NONBLOCKING {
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
/// float's rounding: simd::narrow, as static_cast<float> rounds), and gives the values stored, in
/// double, in y: the sums read the state as stored, as the scalar code read it back.
template <class D, class F, class T>
BDSM_ALWAYS_INLINE void idle_store(T* BDSM_RESTRICT p, const D (&x)[2], D (&y)[2]) noexcept BDSM_NONBLOCKING {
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

// ===========================================================================================================
// fused_idle: an engaged dashpot's pass
// ===========================================================================================================

/// fused_idle's tail: modes 0, ..., n - 1 from base pointers moved to the tail's first mode (the
/// block columns to its chunk's offset, the rest to the mode), mode l on lane l, each lane's
/// operations of the chunk loop in its order (the efforts' rows N apart). Both addressings run
/// this one loop, so the compiler builds it alike. le, lej, lx, ldy and lp hold the chunk loop's
/// lane sums on entry and, on return, each lane's sum with the tail's mode on that lane added, if
/// any (the caller combines the lanes). kd is K; KM the efforts' slots.
template <class T, int P, int KM, bool Audit>
BDSM_ALWAYS_INLINE void idle_tail(
    std::size_t n, std::size_t N, int kd, T* BDSM_RESTRICT q, T* BDSM_RESTRICT v, const T* BDSM_RESTRICT mass,
    const T* BDSM_RESTRICT stiff, const T* const* BDSM_RESTRICT wp, const double* BDSM_RESTRICT c,
    const double* BDSM_RESTRICT aqq, const double* BDSM_RESTRICT aqv, const double* BDSM_RESTRICT avq,
    const double* BDSM_RESTRICT avv, const double* BDSM_RESTRICT fa, const double* BDSM_RESTRICT fb,
    const double* BDSM_RESTRICT uq, const double* BDSM_RESTRICT uv, const double* BDSM_RESTRICT phq,
    const double* BDSM_RESTRICT phv, double dv, const double (&ed)[KM], double (&le)[kIdleLanes],
    double (&lej)[kIdleLanes], double (&lx)[kIdleLanes], double (&ldy)[P][kIdleLanes],
    double (&lp)[KM][kIdleLanes]) noexcept BDSM_NONBLOCKING {
  // The weight columns into restrict-qualified locals: the stores into q and v alias none of them.
  const T* BDSM_RESTRICT w[P];
  for (int t = 0; t < P; ++t) w[t] = wp[t];
  for (std::size_t l = 0; l < n; ++l) {
    // 1. The jump and the map, in double: the overview's per-mode lines, in their order.
    const double q0 = static_cast<double>(q[l]);
    const double vj = fmadd(-c[l], dv, static_cast<double>(v[l]));  // the jump
    double qk = fmadd(aqq[l], q0, aqv[l] * vj);                     // A^K
    double vk = fmadd(avq[l], q0, avv[l] * vj);
    for (int j = 0; j < kd; ++j) {  // + sum_j U_j e_j
      qk = fmadd(uq[static_cast<std::size_t>(j) * N + l], ed[j], qk);
      vk = fmadd(uv[static_cast<std::size_t>(j) * N + l], ed[j], vk);
    }
    // 2. Rounded once to T and stored; the sums read the stored values back.
    const T q1 = static_cast<T>(qk);
    const T v1 = static_cast<T>(vk);
    q[l] = q1;
    v[l] = v1;
    const double qn = static_cast<double>(q1);
    const double vn = static_cast<double>(v1);
    const double m = static_cast<double>(mass[l]);
    const double kk = static_cast<double>(stiff[l]);
    // 3. Lane l's sums, each multiply-add as the chunk loop makes it on that lane.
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
// heuristics (GCC 16 had kept three or four as a loop), at run time otherwise (KD 0). The body is
// the macro's second argument; fused_idle alone uses it (#undef after it).
#define BDSM_IDLE_EFFORTS(j, ...)  \
  if constexpr (KD > 0) {          \
    BDSM_SIMD_UNROLL               \
    for (int j = 0; j < KD; ++j) { \
      __VA_ARGS__                  \
    }                              \
  } else {                         \
    for (int j = 0; j < kd; ++j) { \
      __VA_ARGS__                  \
    }                              \
  }

/// One pass over an engaged group string's modes on the idle path (the overview's lines, mode by
/// mode): P interior ports (1 to kIdleMaxPorts) and KD = K dashpot efforts e (KD 0: K = k_run given
/// at run time, at most kIdleMaxSteps). N modes; dv = vhat_new - vhat_old [m/s]; the sums into out.
/// Every array is a restrict-qualified parameter (the stores into q and v must not alias the
/// tables). addr: the addressing of q, v and w (idle_at). Ref: the scalar reference types for the
/// chunk's vectors (simd::ref, the tests' twin); the build's native ones otherwise. Per sample on an
/// idle host step; O(N (P + K)), no allocation.
template <class T, int P, int KD, bool Audit, class A, bool Ref = false>
BDSM_ALWAYS_INLINE void fused_idle(std::size_t N, int k_run, T* BDSM_RESTRICT q, T* BDSM_RESTRICT v,
                                   const T* BDSM_RESTRICT mass, const T* BDSM_RESTRICT stiff,
                                   const T* const* BDSM_RESTRICT wp, const double* BDSM_RESTRICT c,
                                   const double* BDSM_RESTRICT aqq, const double* BDSM_RESTRICT aqv,
                                   const double* BDSM_RESTRICT avq, const double* BDSM_RESTRICT avv,
                                   const double* BDSM_RESTRICT fa, const double* BDSM_RESTRICT fb,
                                   const double* BDSM_RESTRICT uq, const double* BDSM_RESTRICT uv,
                                   const double* BDSM_RESTRICT phq, const double* BDSM_RESTRICT phv,
                                   double dv, const double* BDSM_RESTRICT e, IdleSums& out,
                                   [[maybe_unused]] A addr) noexcept BDSM_NONBLOCKING {
  static_assert(P >= 1 && P <= kIdleMaxPorts, "an engaged string's interior ports");
  // D: two double lanes; F: four float lanes (a chunk of a float column); J vectors per chunk.
  using D = std::conditional_t<Ref, simd::ref<double, 2>, simd::vec<double, 2>>;
  using F = std::conditional_t<Ref, simd::ref<float, 4>, simd::vec<float, 4>>;
  constexpr int L = kIdleLanes;
  constexpr int J = L / D::width;  // vectors per chunk
  static_assert(J == 2, "a chunk's four lanes are two vectors of two doubles");
  // KM: the efforts' slots (K itself where known, else the most K); kd: K.
  constexpr int KM = KD > 0 ? KD : kIdleMaxSteps;
  const int kd = KD > 0 ? KD : k_run;
  // 1. The weight columns into restrict-qualified locals, the efforts into a local array and
  //    broadcast to vectors, and every lane's partial sum from +0.
  const T* BDSM_RESTRICT w[P];
  BDSM_SIMD_UNROLL
  for (int t = 0; t < P; ++t) w[t] = wp[t];
  double ed[KM];
  BDSM_IDLE_EFFORTS(j, ed[j] = e[j];)
  const D dvb = D::broadcast(dv);
  D eb[KM];
  BDSM_IDLE_EFFORTS(j, eb[j] = D::broadcast(ed[j]);)
  D ae[J], aej[J], ax[J], ady[P][J], ap[KM][J];
  BDSM_SIMD_UNROLL
  for (int h = 0; h < J; ++h) {
    ae[h] = aej[h] = ax[h] = D::zero();
    BDSM_SIMD_UNROLL
    for (int t = 0; t < P; ++t) ady[t][h] = D::zero();
    BDSM_SIMD_UNROLL
    for (int j = 0; j < KM; ++j) ap[j][h] = D::zero();
  }
  // 2. The chunk loop: modes i, ..., i + 3, mode i + l on lane l (vector h holds lanes 2h, 2h + 1).
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    // The chunk's offset in the block columns, once; the tables are contiguous (index k).
    const std::size_t ib = idle_at(addr, i);
    D q0[J], v0[J], vj[J], qk[J], vk[J], qn[J], vn[J], m[J], kk[J], wt[P][J];
    idle_load<D, F>(q + ib, q0);
    idle_load<D, F>(v + ib, v0);
    // 2a. The jump and the map with the efforts' terms, per vector, operand for operand as the
    //     scalar code (idle_tail): -c negated as an operand (exact), each A^K row one fmadd on one
    //     product, each effort one fmadd; so every lane rounds as that code did (the frozen copy's bits).
    BDSM_SIMD_UNROLL
    for (int h = 0; h < J; ++h) {
      const std::size_t k = i + static_cast<std::size_t>(h * D::width);
      vj[h] = simd::fmadd(simd::neg(D::load(c + k)), dvb, v0[h]);                        // the jump
      qk[h] = simd::fmadd(D::load(aqq + k), q0[h], simd::mul(D::load(aqv + k), vj[h]));  // A^K
      vk[h] = simd::fmadd(D::load(avq + k), q0[h], simd::mul(D::load(avv + k), vj[h]));
      BDSM_IDLE_EFFORTS(j, /* + sum_j U_j e_j */
                        const std::size_t r = static_cast<std::size_t>(j) * N + k;
                        qk[h] = simd::fmadd(D::load(uq + r), eb[j], qk[h]);
                        vk[h] = simd::fmadd(D::load(uv + r), eb[j], vk[h]);)
    }
    // 2b. Stored rounded to T; qn and vn are the stored values, in double.
    idle_store<D, F>(q + ib, qk, qn);
    idle_store<D, F>(v + ib, vk, vn);
    idle_load<D, F>(mass + i, m);
    idle_load<D, F>(stiff + i, kk);
    BDSM_SIMD_UNROLL
    for (int t = 0; t < P; ++t) idle_load<D, F>(w[t] + ib, wt[t]);
    // 2c. The sums, each lane's multiply-adds in the scalar code's order.
    BDSM_SIMD_UNROLL
    for (int h = 0; h < J; ++h) {
      const std::size_t k = i + static_cast<std::size_t>(h * D::width);
      ae[h] = simd::fmadd(simd::mul(m[h], vn[h]), vn[h], simd::fmadd(simd::mul(kk[h], qn[h]), qn[h], ae[h]));
      if constexpr (Audit)
        aej[h] =
            simd::fmadd(simd::mul(m[h], vj[h]), vj[h], simd::fmadd(simd::mul(kk[h], q0[h]), q0[h], aej[h]));
      const D dq = simd::sub(qn[h], q0[h]);
      BDSM_SIMD_UNROLL
      for (int t = 0; t < P; ++t) ady[t][h] = simd::fmadd(wt[t][h], dq, ady[t][h]);
      ax[h] = simd::fmadd(D::load(fa + k), vn[h], simd::fmadd(D::load(fb + k), qn[h], ax[h]));
      BDSM_IDLE_EFFORTS(
          j, const std::size_t r = static_cast<std::size_t>(j) * N + k;
          ap[j][h] = simd::fmadd(D::load(phq + r), qn[h], simd::fmadd(D::load(phv + r), vn[h], ap[j][h]));)
    }
  }
  // 3. A tail (N % 4 modes): the lanes' sums to arrays, idle_tail continues them, and the lanes are
  //    combined by the same tree as simd::reduce_tree, (a0 + a1) + (a2 + a3).
  if (i < N) {
    // The tail: modes i, ..., N - 1 on lanes 0, 1, ..., in one chunk of the block columns (from
    // the chunk's offset), each lane's operations as in the chunk loop.
    double le[L], lej[L], lx[L], ldy[P][L], lp[KM][L];
    BDSM_SIMD_UNROLL
    for (int h = 0; h < J; ++h) {
      simd::store(le + h * D::width, ae[h]);
      simd::store(lej + h * D::width, aej[h]);
      simd::store(lx + h * D::width, ax[h]);
      BDSM_SIMD_UNROLL
      for (int t = 0; t < P; ++t) simd::store(ldy[t] + h * D::width, ady[t][h]);
      BDSM_IDLE_EFFORTS(j, simd::store(lp[j] + h * D::width, ap[j][h]);)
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
    BDSM_IDLE_EFFORTS(j, out.p[j] = simd::detail::tree<double, L>(lp[j]);)
    return;
  }
  // 4. No tail: the lanes combined straight from the vectors.
  out.e2 = simd::reduce_tree(ae);
  out.e2j = simd::reduce_tree(aej);
  out.x = simd::reduce_tree(ax);
  BDSM_SIMD_UNROLL
  for (int t = 0; t < P; ++t) out.dy[t] = simd::reduce_tree(ady[t]);
  BDSM_IDLE_EFFORTS(j, out.p[j] = simd::reduce_tree(ap[j]);)
}
#undef BDSM_IDLE_EFFORTS

// -- Dispatch: fused_idle on a group string's row, by P and K -----------------------------------------------

/// fused_idle on a group string's row (the call keeps the parameters restrict-qualified).
template <class T, int P, int KD, bool Audit, class A>
void fused_idle_row(const IdleRow<T>& r, int K, double dv, const double* e, IdleSums& out,
                    A addr) noexcept BDSM_NONBLOCKING {
  fused_idle<T, P, KD, Audit>(r.n, K, r.q, r.v, r.mass, r.stiff, r.w, r.c, r.aqq, r.aqv, r.avq, r.avv, r.fa,
                              r.fb, r.uq, r.uv, r.phq, r.phv, dv, e, out, addr);
}
/// fused_idle for P interior ports and K sub-steps: K = 1-4 (the selection's damped keys: K = 2)
/// with the efforts' loops unrolled, larger K at run time.
template <class T, int P, bool Audit, class A>
void fused_idle_k(int K, const IdleRow<T>& r, double dv, const double* e, IdleSums& out,
                  A addr) noexcept BDSM_NONBLOCKING {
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

/// fused_idle on group string row r, dispatched on its interior ports P (1 to 4: an engaged string
/// has its dashpot's interior port, and substep_check refuses more than four; the default case is
/// P = 4) and on K; e holds the K dashpot efforts, the sums go to out. addr: kernels::Contig on an
/// arena bank, the columns' ModeOffsets on a StringLayout string's. Called by
/// Cluster::substep_idle_commit; per sample, no allocation.
template <class T, bool Audit, class A = kernels::Contig>
void fused_idle_pk(int P, int K, const IdleRow<T>& r, double dv, const double* e, IdleSums& out,
                   A addr = A{}) noexcept BDSM_NONBLOCKING {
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

// ===========================================================================================================
// lifted_idle: a lifted or undamped string's pass
// ===========================================================================================================

// The per-mode work of lifted_idle's tail, mode k at kb in the bank's block columns (q, v and w; k
// elsewhere): the per-mode path's arithmetic, each sum one chain in mode order, as the chunk loop's
// lanes make it. It names the enclosing function's e2, e2j, dy, w and column pointers, and expands
// in lifted_idle's tail alone (#undef after it).
#define BDSM_SUBSTEP_LIFTED_MODE(k, kb)                                                  \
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
    BDSM_SIMD_UNROLL                                                                     \
    for (int t = 0; t < P; ++t) dy[t] = fmadd(static_cast<double>(w[t][kb]), dq, dy[t]); \
  }

/// One pass over a lifted (or undamped) group string's modes on the idle path (the overview's
/// lines, without the efforts and the next step's sums): P interior ports (0 to kIdleMaxPorts), N
/// modes, dv = vhat_new - vhat_old [m/s], the sums into out. The map runs on the SIMD layer as
/// fused_idle's does (a chunk's four modes as two vectors of two doubles, T's rounding through
/// simd::narrow), with the products its sums take (m v, k q, and m v_j, k q_0 audited) and each
/// mode's displacement change; the sums are chains in mode order, taken lane by lane from the
/// chunk's vectors (scalar: their order is the per-mode path's). The tail runs the per-mode code on
/// base pointers moved to its chunk. addr: the addressing of q, v and w (idle_at); Ref: the scalar
/// reference types for the chunk's vectors (the tests' twin). Per sample on an idle host step;
/// O(N P), no allocation.
template <class T, int P, bool Audit, class A, bool Ref = false>
BDSM_ALWAYS_INLINE void lifted_idle(std::size_t N, T* BDSM_RESTRICT q, T* BDSM_RESTRICT v,
                                    const T* BDSM_RESTRICT mass, const T* BDSM_RESTRICT stiff,
                                    const T* const* BDSM_RESTRICT wp, const double* BDSM_RESTRICT c,
                                    const double* BDSM_RESTRICT aqq, const double* BDSM_RESTRICT aqv,
                                    const double* BDSM_RESTRICT avq, const double* BDSM_RESTRICT avv,
                                    double dv, LiftedSums& out,
                                    [[maybe_unused]] A addr) noexcept BDSM_NONBLOCKING {
  static_assert(P >= 0 && P <= kIdleMaxPorts, "a group string's interior ports");
  using D = std::conditional_t<Ref, simd::ref<double, 2>, simd::vec<double, 2>>;
  using F = std::conditional_t<Ref, simd::ref<float, 4>, simd::vec<float, 4>>;
  // PW: the port arrays' size, at least one (P may be 0).
  constexpr int PW = P > 0 ? P : 1;
  constexpr int L = kIdleLanes;
  constexpr int J = L / D::width;  // vectors per chunk
  static_assert(J == 2, "a chunk's four lanes are two vectors of two doubles");
  // 1. The weight columns into restrict-qualified locals, and the chains from +0.
  const T* BDSM_RESTRICT w[PW] = {};
  BDSM_SIMD_UNROLL
  for (int t = 0; t < P; ++t) w[t] = wp[t];
  double e2 = 0.0;
  [[maybe_unused]] double e2j = 0.0;
  double dy[PW] = {};
  const D dvb = D::broadcast(dv);
  // 2. The chunk loop: the map on the layer, then the chains lane by lane, in mode order.
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    const std::size_t ib = idle_at(addr, i);
    D q0[J], v0[J], vj[J], qk[J], vk[J], qn[J], vn[J], m[J], kk[J];
    idle_load<D, F>(q + ib, q0);
    idle_load<D, F>(v + ib, v0);
    // The jump and the map per vector, operand for operand as the per-mode code
    // (BDSM_SUBSTEP_LIFTED_MODE); then stored rounded to T, qn and vn the stored values in double.
    BDSM_SIMD_UNROLL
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
    // kk q0, vj and q0). Each product is rounded once, as the per-mode code's m * vn is.
    double tv[L], tq[L], xv[L], xq[L], dq[L];
    [[maybe_unused]] double tvj[L], tqj[L], xvj[L], xq0[L];
    BDSM_SIMD_UNROLL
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
    // The chains, lane by lane in mode order: the per-mode code's e2 = fmadd(m vn, vn, fmadd(kk qn,
    // qn, e2)) and its port sums, on the same values.
    BDSM_SIMD_UNROLL
    for (int l = 0; l < L; ++l) {
      e2 = fmadd(tv[l], xv[l], fmadd(tq[l], xq[l], e2));
      if constexpr (Audit) e2j = fmadd(tvj[l], xvj[l], fmadd(tqj[l], xq0[l], e2j));
      const std::size_t kb = ib + static_cast<std::size_t>(l);
      BDSM_SIMD_UNROLL
      for (int t = 0; t < P; ++t) dy[t] = fmadd(static_cast<double>(w[t][kb]), dq[l], dy[t]);
    }
  }
  // 3. The tail: the per-mode code (BDSM_SUBSTEP_LIFTED_MODE) from base pointers moved to its first
  //    mode, the block columns to the chunk's offset, the contiguous ones to the mode: one loop for
  //    both addressings (as fused_idle's tail).
  if (i < N) {
    const std::size_t ib = idle_at(addr, i);
    q += ib;
    v += ib;
    BDSM_SIMD_UNROLL
    for (int t = 0; t < P; ++t) w[t] += ib;
    mass += i;
    stiff += i;
    c += i;
    aqq += i;
    aqv += i;
    avq += i;
    avv += i;
    for (std::size_t l = 0; l < N - i; ++l) BDSM_SUBSTEP_LIFTED_MODE(l, l)
  }
  out.e2 = e2;
  out.e2j = e2j;
  for (int t = 0; t < P; ++t) out.dy[t] = dy[t];
}
#undef BDSM_SUBSTEP_LIFTED_MODE

// -- Dispatch: lifted_idle on a group string's row, by P ----------------------------------------------------

/// lifted_idle on a group string's row.
template <class T, int P, bool Audit, class A>
void lifted_idle_row(const IdleRow<T>& r, double dv, LiftedSums& out, A addr) noexcept BDSM_NONBLOCKING {
  lifted_idle<T, P, Audit>(r.n, r.q, r.v, r.mass, r.stiff, r.w, r.c, r.aqq, r.aqv, r.avq, r.avv, dv, out,
                           addr);
}

/// lifted_idle on group string row r, dispatched on its interior ports P (0 to 4; the default case
/// is P = 4: substep_check refuses more); the sums go to out. addr: kernels::Contig on an arena
/// bank, the columns' ModeOffsets on a StringLayout string's. Called by Cluster::substep_idle_commit;
/// per sample, no allocation.
template <class T, bool Audit, class A = kernels::Contig>
void lifted_idle_p(int P, const IdleRow<T>& r, double dv, LiftedSums& out,
                   A addr = A{}) noexcept BDSM_NONBLOCKING {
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

}  // namespace bdsm::substep_detail
