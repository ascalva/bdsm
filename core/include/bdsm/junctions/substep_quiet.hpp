#pragma once
// -- Junctions / Sub-stepping's quiet pass: a string's two planes through their K sub-steps at once ---------
// OBJECT:    the kernel of a quiet key's commit (Cluster::quiet_commit, cluster_quiet.hpp): the idle host
//            step of one group string, or of two that share their tables, in one pass over the modes, which
//            reads the tables from one block stored in the order it takes them, and forms only the sums that
//            the next host step needs.
// INVARIANT: a mode's new state, and every sum a pass forms, are the bits the idle passes give
//            (substep_idle.hpp: fused_idle with K efforts, lifted_idle without), in double: the same
//            operations in the same order, whether a string runs alone or beside its twin, on contiguous
//            columns or on a StringLayout's blocks; a pass writes q and v of its N modes and nothing else; it
//            never allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_quiet_keys.cpp's "quiet pass: the idle passes' bits, one string or two" (every K,
//            N = 1 to 25, both addressings, random, signed-zero, subnormal and non-finite values, IEEE and
//            flush-to-zero, the scalar reference types, and the energy in the idle passes' order); the
//            simd_guard test (simd_guard.cpp): the pass's vector instructions per chunk; static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it (clang
//            20+).
// SEE:       ADR-0002 6.6 (the idle path); ADR-0003 2.1 (Level 0: bit for bit), 4.4 (the serial path made
//            smaller exactly), 6.2 (the SIMD layer); substep.hpp (the model and the tables);
//            substep_idle.hpp (the passes this one repeats, whose overview has the map, the lanes and the
//            chains); cluster_quiet.hpp (which keys are quiet, the tables' blocks, the caller).
//
// Why another pass. On an idle host step the K sub-steps of a string are one linear map of its modes, and
// substep_idle.hpp computes it once for every string. In a piano at rest that map was most of the work: a
// third to a half of the 88 keys are sub-stepped at 48 kHz, as the piano's data have it (31 to 48 keys in
// December 2026, 186 to 288 strings of 14 to 27 modes on average), and their tables, 21 doubles a mode where
// the damper runs, are read from the second-level cache at every sample. Three things make it smaller without
// touching a bit:
//
//   twins     The two polarizations of a string have the same modes, so the same tables, bit for bit; only
//             their states and their efforts differ. One pass steps both and reads the tables once.
//   blocks    The tables lie as the pass reads them: four modes of the first column, four of the second, and
//             so on (QuietColumn), so that a pass is one stream of memory instead of up to twenty. Three
//             columns are not stored, but formed from others as the tables formed them, bit for bit (in the
//             rounding mode of the tables, the only one a key is quiet in): the idle functional
//             fa = m c (A_vv - 1) and fb = m c A_vq from the one column m c, and the q part of the last
//             effort's column, h times its v part.
//   two sums  Neither the state's energy nor the ports' flows are formed. What reads them does without (the
//             key is quiet: cluster_quiet.hpp) or forms them when it asks (ModalBank::flow_end).
//
// Per mode (the names of substep_idle.hpp; dv the change of the held flow):
//
//   vj = fmadd(-c, dv, v)                                        the node jump
//   qk = fmadd(aqq, q, aqv vj),   vk = fmadd(avq, q, avv vj)     A^K
//   qk = fmadd(uq_j, e_j, qk),    vk = fmadd(uv_j, e_j, vk)      the K dashpot efforts, j = 0, ..., K - 1
//   dy  = fmadd(w, qk - q, dy)                                   the contact port's displacement change
//   x   = fmadd(fa, vk, fmadd(fb, qk, x))                        the next idle relation's beta-flow change
//   p_j = fmadd(phq_j, qk, fmadd(phv_j, vk, p_j))                the next step's projections
//
// The sums follow the pass they repeat: on four lanes, mode 4i + l on lane l, joined (a0 + a1) + (a2 + a3),
// with a running dashpot (fused_idle); as one chain in mode order without (lifted_idle, and for x the sum
// that Cluster::substep_idle_relation formed in a pass of its own).
//
// Double alone. A float bank rounds the state once more, and its sums read the rounded state back; the piano
// computes in double (decided 2026-12-07), so a group of float strings keeps the idle passes.
//
// Not here: the blocks' making and which strings are twins (cluster_quiet.hpp); audited steps, which need the
// energies (substep_idle.hpp).

#include <cstddef>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/substep_idle.hpp"
#include "bdsm/resonators/mode_column.hpp"
#include "bdsm/resonators/mode_kernels.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm::substep_detail {

// ===========================================================================================================
// The tables' block
// ===========================================================================================================

/// K at most of a quiet pass: its efforts' loops are unrolled, one copy of the pass per K. The selection rule
/// gives the piano's sub-stepped keys 2 to 6 sub-steps at 48 kHz, those with a damper 2 (substep_table.hpp).
/// For a string with a dashpot K stands for the number of its efforts in this file, which for a pair of
/// points is twice the sub-steps: at most 3 of them.
inline constexpr int kQuietMaxSteps = 6;

/// The columns of a block, kIdleLanes modes of each before the next column: c_n, A_n^K's four entries, m_n
/// c_n and the contact port's weight. With a dashpot port the columns of quiet_phq() and the three after it
/// follow.
enum QuietColumn : int {
  kQuietC,
  kQuietAqq,
  kQuietAqv,
  kQuietAvq,
  kQuietAvv,
  kQuietMc,
  kQuietW,
  kQuietFixed  ///< how many every block has
};
/// Phi_j's q part ...
[[nodiscard]] constexpr int quiet_phq(int j) noexcept { return kQuietFixed + 2 * j; }
/// ... and its v part, j < K.
[[nodiscard]] constexpr int quiet_phv(int j) noexcept { return kQuietFixed + 2 * j + 1; }
/// U_j's v part, j < K ...
[[nodiscard]] constexpr int quiet_uv(int K, int j) noexcept { return kQuietFixed + 2 * K + j; }
/// ... and its q part, j < K - 1: the last one is h times its v part, bit for bit (Cluster's
/// substep_dash_constants forms it so), and is not stored.
[[nodiscard]] constexpr int quiet_uq(int K, int j) noexcept { return kQuietFixed + 3 * K + j; }
/// Columns of a block for K sub-steps, with or without a dashpot port.
[[nodiscard]] constexpr int quiet_columns(int K, bool dash) noexcept {
  return kQuietFixed + (dash ? 4 * K - 1 : 0);
}
/// Doubles from one block of a string to its next.
[[nodiscard]] constexpr std::size_t quiet_stride(int K, bool dash) noexcept {
  return static_cast<std::size_t>(kIdleLanes * quiet_columns(K, dash));
}
/// Doubles of the blocks of a string of n modes: whole blocks, the last one's unused modes zero.
[[nodiscard]] constexpr std::size_t quiet_doubles(std::size_t n, int K, bool dash) noexcept {
  return (n + kIdleLanes - 1) / kIdleLanes * quiet_stride(K, dash);
}

/// What a pass takes: the blocks, and per string (one, or two twins) its state's columns, the change dv of
/// its held flow [m/s] and its K dashpot efforts [N].
struct QuietRow {
  std::size_t n = 0;                 ///< N, the modes of each string
  std::size_t stride = 0;            ///< quiet_stride of the blocks
  const double* blocks = nullptr;    ///< the tables
  double h = 0.0;                    ///< half a sub-step, as the fast banks hold it [s]
  double* q[2] = {};                 ///< the modes' q [m] (a bank's block column; written)
  double* v[2] = {};                 ///< the modes' v [m/s] (likewise)
  double dv[2] = {};                 ///< vhat_new - vhat_old
  double e[2][kQuietMaxSteps] = {};  ///< the efforts e_j, j < K (none on a string without a dashpot)
};
/// What a pass forms, per string.
struct QuietSums {
  double x = 0.0;                 ///< sum_n fa_n v_n + fb_n q_n of the new state (SubstepString::xnext)
  double dy = 0.0;                ///< sum_n w_n (q_new - q) at the contact port, the modes' share [m]
  double p[kQuietMaxSteps] = {};  ///< Phi_j . x_K, j < K (SubstepString::pj)
};

// ===========================================================================================================
// quiet_idle: the pass
// ===========================================================================================================

/// a x added to the first lane of a sum, the other lane left as it is: one mode alone (quiet_idle's
/// `single`).
template <class D>
BDSM_ALWAYS_INLINE void add_on_first(D& sum, double a, double x) noexcept BDSM_NONBLOCKING {
  double lane[D::width];
  simd::store(lane, sum);
  lane[0] = fmadd(a, x, lane[0]);
  sum = D::load(lane);
}
/// The same with a x, then b y.
template <class D>
BDSM_ALWAYS_INLINE void add_on_first(D& sum, double a, double x, double b,
                                     double y) noexcept BDSM_NONBLOCKING {
  double lane[D::width];
  simd::store(lane, sum);
  lane[0] = fmadd(b, y, fmadd(a, x, lane[0]));
  sum = D::load(lane);
}

/// The idle host step of S strings (1, or 2 twins) with KD dashpot efforts each (0: no dashpot runs) from one
/// set of blocks: the overview's lines, mode by mode. addr: the addressing of q and v (idle_at). Ref: the
/// scalar reference types for the vectors (the tests' twin). Every array is a restrict-qualified parameter,
/// as the stores into the states must not alias the blocks. Its two passes, `pair` and `single`, are inlined
/// at every K (flatten): one that a compiler finds too large and leaves out of line has its sums in memory,
/// chunk after chunk (clang on x86-64 did so to `pair` with two strings and six efforts, and to `single` from
/// two efforts on: test simd_guard). Per sample, for a quiet key; O(S N K).
template <int KD, int S, class A, bool Ref = false>
[[gnu::flatten]] BDSM_ALWAYS_INLINE void quiet_idle(
    std::size_t N, std::size_t stride, const double* BDSM_RESTRICT b, double h, double* BDSM_RESTRICT qa,
    double* BDSM_RESTRICT va, double* BDSM_RESTRICT qb, double* BDSM_RESTRICT vb,
    const double* BDSM_RESTRICT dv, const double (*BDSM_RESTRICT e)[kQuietMaxSteps],
    QuietSums* BDSM_RESTRICT out, [[maybe_unused]] A addr) noexcept BDSM_NONBLOCKING {
  static_assert(KD >= 0 && KD <= kQuietMaxSteps && (S == 1 || S == 2), "a quiet pass's efforts and strings");
  using D = std::conditional_t<Ref, simd::ref<double, 2>, simd::vec<double, 2>>;
  constexpr int L = kIdleLanes;
  constexpr int J = L / D::width;  // vectors per chunk
  static_assert(J == 2, "a chunk's four lanes are two vectors of two doubles");
  constexpr int KM = KD > 0 ? KD : 1;
  // 1. The jumps and the efforts broadcast; every sum from +0: on lanes with efforts (ax, ad, ap), as chains
  //    without (cx, cd).
  D dvb[S], eb[S][KM], ax[S][J], ad[S][J], ap[S][KM][J];
  double cx[S], cd[S];
  const D hb = D::broadcast(h);
  const D one = D::broadcast(1.0);
  BDSM_SIMD_UNROLL
  for (int s = 0; s < S; ++s) {
    dvb[s] = D::broadcast(dv[s]);
    cx[s] = cd[s] = 0.0;
    BDSM_SIMD_UNROLL
    for (int j = 0; j < KM; ++j) eb[s][j] = D::broadcast(KD > 0 ? e[s][j] : 0.0);
    BDSM_SIMD_UNROLL
    for (int g = 0; g < J; ++g) {
      ax[s][g] = ad[s][g] = D::zero();
      BDSM_SIMD_UNROLL
      for (int j = 0; j < KM; ++j) ap[s][j][g] = D::zero();
    }
  }
  // 2. Two modes of a chunk, lanes 2 g and 2 g + 1 of block t, their states at the chunk's place ib; the sums
  //    into the vectors g.
  const auto pair = [&](const double* BDSM_RESTRICT t, std::size_t ib, auto lane) noexcept BDSM_NONBLOCKING {
    constexpr int g = decltype(lane)::value;
    constexpr auto o = static_cast<std::size_t>(g * D::width);
    // 2a. The tables of these two modes, once for both strings.
    const auto col = [t](int k) noexcept BDSM_NONBLOCKING {
      return D::load(t + static_cast<std::size_t>(k * L) + o);
    };
    const D c = simd::neg(col(kQuietC));
    const D aqq = col(kQuietAqq);
    const D aqv = col(kQuietAqv);
    const D avq = col(kQuietAvq);
    const D avv = col(kQuietAvv);
    const D mc = col(kQuietMc);
    const D w = col(kQuietW);
    const D fa = simd::mul(mc, simd::sub(avv, one));
    const D fb = simd::mul(mc, avq);
    [[maybe_unused]] D uq[KM], uv[KM], pq[KM], pv[KM];
    if constexpr (KD > 0) {
      BDSM_SIMD_UNROLL
      for (int j = 0; j < KD; ++j) {
        uv[j] = col(quiet_uv(KD, j));
        uq[j] = j + 1 < KD ? col(quiet_uq(KD, j)) : simd::mul(uv[j], hb);
        pq[j] = col(quiet_phq(j));
        pv[j] = col(quiet_phv(j));
      }
    }
    // 2b. Each string: the jump, the map, its efforts, the new state stored, and its sums.
    BDSM_SIMD_UNROLL
    for (int s = 0; s < S; ++s) {
      double* const q = (s == 0 ? qa : qb) + ib + o;
      double* const v = (s == 0 ? va : vb) + ib + o;
      const D q0 = D::load(q);
      const D vj = simd::fmadd(c, dvb[s], D::load(v));
      D qk = simd::fmadd(aqq, q0, simd::mul(aqv, vj));
      D vk = simd::fmadd(avq, q0, simd::mul(avv, vj));
      BDSM_SIMD_UNROLL
      for (int j = 0; j < KD; ++j) {
        qk = simd::fmadd(uq[j], eb[s][j], qk);
        vk = simd::fmadd(uv[j], eb[s][j], vk);
      }
      simd::store(q, qk);
      simd::store(v, vk);
      const D dq = simd::sub(qk, q0);
      if constexpr (KD > 0) {
        ad[s][g] = simd::fmadd(w, dq, ad[s][g]);
        ax[s][g] = simd::fmadd(fa, vk, simd::fmadd(fb, qk, ax[s][g]));
        BDSM_SIMD_UNROLL
        for (int j = 0; j < KD; ++j)
          ap[s][j][g] = simd::fmadd(pq[j], qk, simd::fmadd(pv[j], vk, ap[s][j][g]));
      } else {
        // Without efforts the sums are chains in mode order: one mode after the other.
        double tfa[D::width], tfb[D::width], tw[D::width], tq[D::width], tv[D::width], td[D::width];
        simd::store(tfa, fa);
        simd::store(tfb, fb);
        simd::store(tw, w);
        simd::store(tq, qk);
        simd::store(tv, vk);
        simd::store(td, dq);
        BDSM_SIMD_UNROLL
        for (int l = 0; l < D::width; ++l) {
          cx[s] = fmadd(tfa[l], tv[l], fmadd(tfb[l], tq[l], cx[s]));
          cd[s] = fmadd(tw[l], td[l], cd[s]);
        }
      }
    }
  };
  // 3. One mode alone, on the first lane of the vectors g, the lines of 2 in scalars: the last of an odd N.
  const auto single = [&](const double* BDSM_RESTRICT t, std::size_t ib,
                          auto lane) noexcept BDSM_NONBLOCKING {
    constexpr int g = decltype(lane)::value;
    constexpr auto o = static_cast<std::size_t>(g * D::width);
    const auto col = [t](int k) noexcept BDSM_NONBLOCKING { return t[static_cast<std::size_t>(k * L) + o]; };
    const double fa = col(kQuietMc) * (col(kQuietAvv) - 1.0);
    const double fb = col(kQuietMc) * col(kQuietAvq);
    BDSM_SIMD_UNROLL
    for (int s = 0; s < S; ++s) {
      double& q = (s == 0 ? qa : qb)[ib + o];
      double& v = (s == 0 ? va : vb)[ib + o];
      const double q0 = q;
      const double vj = fmadd(-col(kQuietC), dv[s], v);
      double qk = fmadd(col(kQuietAqq), q0, col(kQuietAqv) * vj);
      double vk = fmadd(col(kQuietAvq), q0, col(kQuietAvv) * vj);
      BDSM_SIMD_UNROLL
      for (int j = 0; j < KD; ++j) {
        const double uv = col(quiet_uv(KD, j));
        qk = fmadd(j + 1 < KD ? col(quiet_uq(KD, j)) : uv * h, e[s][j], qk);
        vk = fmadd(uv, e[s][j], vk);
      }
      q = qk;
      v = vk;
      if constexpr (KD > 0) {
        add_on_first(ad[s][g], col(kQuietW), qk - q0);
        add_on_first(ax[s][g], fb, qk, fa, vk);
        BDSM_SIMD_UNROLL
        for (int j = 0; j < KD; ++j) add_on_first(ap[s][j][g], col(quiet_phv(j)), vk, col(quiet_phq(j)), qk);
      } else {
        cx[s] = fmadd(fa, vk, fmadd(fb, qk, cx[s]));
        cd[s] = fmadd(col(kQuietW), qk - q0, cd[s]);
      }
    }
  };
  // 4. The chunks of four modes, one block each; then the N % 4 modes left, mode i + l on lane l as in a
  //    chunk.
  using First = std::integral_constant<int, 0>;
  using Second = std::integral_constant<int, 1>;
  std::size_t i = 0;
  for (; i + L <= N; i += L, b += stride) {
    const std::size_t ib = idle_at(addr, i);
    pair(b, ib, First{});
    pair(b, ib, Second{});
  }
  if (const std::size_t rest = N - i; rest > 0) {
    const std::size_t ib = idle_at(addr, i);
    if (rest == 1) {
      single(b, ib, First{});
    } else {
      pair(b, ib, First{});
      if (rest == 3) single(b, ib, Second{});
    }
  }
  // 5. The lanes joined, (a0 + a1) + (a2 + a3); the chains are whole.
  BDSM_SIMD_UNROLL
  for (int s = 0; s < S; ++s) {
    if constexpr (KD > 0) {
      out[s].x = simd::reduce_tree(ax[s]);
      out[s].dy = simd::reduce_tree(ad[s]);
      BDSM_SIMD_UNROLL
      for (int j = 0; j < KD; ++j) out[s].p[j] = simd::reduce_tree(ap[s][j]);
    } else {
      out[s].x = cx[s];
      out[s].dy = cd[s];
    }
  }
}

// -- Dispatch: quiet_idle by K and the number of strings ----------------------------------------------------

/// quiet_idle on row r, out of line: one copy per KD, S and addressing.
template <int KD, int S, class A>
BDSM_NOINLINE void quiet_idle_row(const QuietRow& r, QuietSums* out, A addr) noexcept BDSM_NONBLOCKING {
  // One string has no second: null, not the first one's arrays again, which would alias restrict pointers.
  double* const qb = S == 2 ? r.q[1] : nullptr;
  double* const vb = S == 2 ? r.v[1] : nullptr;
  quiet_idle<KD, S, A>(r.n, r.stride, r.blocks, r.h, r.q[0], r.v[0], qb, vb, r.dv, r.e, out, addr);
}

/// quiet_idle on row r's `strings` strings (1 or 2) with K efforts each (0: no dashpot runs; at most
/// kQuietMaxSteps), the sums into out[0, strings). addr: kernels::Contig on an arena bank's columns, the
/// columns' ModeOffsets on a StringLayout string's. Per sample, for a quiet key.
template <class A = kernels::Contig>
BDSM_ALWAYS_INLINE void quiet_idle_k(int strings, int K, const QuietRow& r, QuietSums* out,
                                     A addr = A{}) noexcept BDSM_NONBLOCKING {
  const auto run = [&](auto kd) noexcept BDSM_NONBLOCKING {
    if (strings == 2)
      quiet_idle_row<decltype(kd)::value, 2, A>(r, out, addr);
    else
      quiet_idle_row<decltype(kd)::value, 1, A>(r, out, addr);
  };
  static_assert(kQuietMaxSteps == 6, "one case per K");
  switch (K) {
    case 0:
      run(std::integral_constant<int, 0>{});
      break;
    case 1:
      run(std::integral_constant<int, 1>{});
      break;
    case 2:
      run(std::integral_constant<int, 2>{});
      break;
    case 3:
      run(std::integral_constant<int, 3>{});
      break;
    case 4:
      run(std::integral_constant<int, 4>{});
      break;
    case 5:
      run(std::integral_constant<int, 5>{});
      break;
    default:
      run(std::integral_constant<int, 6>{});
      break;
  }
}

// ===========================================================================================================
// The energy a quiet pass does not form
// ===========================================================================================================

/// The stored state's sum_n m v^2 + k q^2 (twice its energy), in the order the idle pass that would have made
/// this state adds it: on four lanes after a running dashpot (`lanes`), as one chain in mode order without.
/// What the predicate reads when a key stops being quiet (Cluster::quiet_settle), and the tests. O(N).
template <class A = kernels::Contig>
[[nodiscard]] inline double quiet_energy2(bool lanes, std::size_t N, const double* q, const double* v,
                                          const double* mass, const double* stiff,
                                          [[maybe_unused]] A addr = A{}) noexcept BDSM_NONBLOCKING {
  double chain = 0.0;
  double lane[kIdleLanes] = {};
  for (std::size_t i = 0; i < N; ++i) {
    const std::size_t k = idle_at(addr, i);
    double& sum = lanes ? lane[i % kIdleLanes] : chain;
    sum = fmadd(mass[i] * v[k], v[k], fmadd(stiff[i] * q[k], q[k], sum));
  }
  return lanes ? simd::detail::tree<double, kIdleLanes>(lane) : chain;
}

}  // namespace bdsm::substep_detail
