#pragma once
// A frozen copy of the A6 idle commit's passes over a group string's modes as 947a227 ran them
// (core/include/bdsm/junctions/cluster_substep.hpp there), the reference of test_substep_idle.cpp:
//   - fused_idle, an engaged dashpot's pass: scalar code written for the compiler's vectorizer,
//     four lanes (mode 4i + l on lane l) combined as (a0 + a1) + (a2 + a3), on contiguous columns
//     or on a StringLayout string's blocks (mode k of q, v and the weights at idle_at(addr, k));
//   - lifted, a lifted string's per-mode map (Cluster::substep_idle_commit's loop through
//     ModalBank::with_modes there), each sum one chain in mode order, its columns read through the
//     same addressing (with_modes' strided form read mode k at the column's offsets(k), the same
//     element).
// Do not edit: the kernels that replaced it (bdsm/junctions/substep_idle.hpp, P5b's follow-up) must
// give its bits.

#include <cstddef>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/mode_column.hpp"
#include "bdsm/resonators/mode_kernels.hpp"

namespace bdsm::legacy_idle {

inline constexpr int kMaxPorts = 4;
inline constexpr int kMaxSteps = 16;

struct IdleSums {
  double e2 = 0.0;
  double e2j = 0.0;
  double x = 0.0;
  double dy[kMaxPorts] = {};
  double p[kMaxSteps] = {};
};

struct LiftedSums {
  double e2 = 0.0;
  double e2j = 0.0;
  double dy[kMaxPorts] = {};
};

inline std::size_t idle_at(kernels::Contig, std::size_t k) noexcept { return k; }
inline std::size_t idle_at(const ModeOffsets& o, std::size_t k) noexcept { return o(k); }

#define BDSM_LEGACY_IDLE_MODE(k, kb, l)                                                          \
  {                                                                                              \
    const double q0 = static_cast<double>(q[kb]);                                                \
    const double vj = fmadd(-c[k], dv, static_cast<double>(v[kb])); /* the jump */               \
    double qk = fmadd(aqq[k], q0, aqv[k] * vj);                     /* A^K */                    \
    double vk = fmadd(avq[k], q0, avv[k] * vj);                                                  \
    for (int j = 0; j < kd; ++j) { /* + sum_j U_j e_j */                                         \
      qk = fmadd(uq[static_cast<std::size_t>(j) * N + (k)], ed[j], qk);                          \
      vk = fmadd(uv[static_cast<std::size_t>(j) * N + (k)], ed[j], vk);                          \
    }                                                                                            \
    const T q1 = static_cast<T>(qk);                                                             \
    const T v1 = static_cast<T>(vk);                                                             \
    q[kb] = q1;                                                                                  \
    v[kb] = v1;                                                                                  \
    const double qn = static_cast<double>(q1);                                                   \
    const double vn = static_cast<double>(v1);                                                   \
    const double m = static_cast<double>(mass[k]);                                               \
    const double kk = static_cast<double>(stiff[k]);                                             \
    ae[l] = fmadd(m * vn, vn, fmadd(kk * qn, qn, ae[l]));                                        \
    if constexpr (Audit) aej[l] = fmadd(m * vj, vj, fmadd(kk * q0, q0, aej[l]));                 \
    const double dq = qn - q0;                                                                   \
    for (int t = 0; t < P; ++t) ady[t][l] = fmadd(static_cast<double>(w[t][kb]), dq, ady[t][l]); \
    ax[l] = fmadd(fa[k], vn, fmadd(fb[k], qn, ax[l]));                                           \
    for (int j = 0; j < kd; ++j)                                                                 \
      ap[j][l] = fmadd(phq[static_cast<std::size_t>(j) * N + (k)], qn,                           \
                       fmadd(phv[static_cast<std::size_t>(j) * N + (k)], vn, ap[j][l]));         \
  }

template <class T, int P, int KD, bool Audit, class A>
void fused_idle(std::size_t N, int k_run, T* BDSM_RESTRICT q, T* BDSM_RESTRICT v, const T* BDSM_RESTRICT mass,
                const T* BDSM_RESTRICT stiff, const T* const* BDSM_RESTRICT wp, const double* BDSM_RESTRICT c,
                const double* BDSM_RESTRICT aqq, const double* BDSM_RESTRICT aqv,
                const double* BDSM_RESTRICT avq, const double* BDSM_RESTRICT avv,
                const double* BDSM_RESTRICT fa, const double* BDSM_RESTRICT fb,
                const double* BDSM_RESTRICT uq, const double* BDSM_RESTRICT uv,
                const double* BDSM_RESTRICT phq, const double* BDSM_RESTRICT phv, double dv,
                const double* BDSM_RESTRICT e, IdleSums& out, [[maybe_unused]] A addr) noexcept {
  constexpr int L = 4;
  constexpr int KM = KD > 0 ? KD : kMaxSteps;
  const int kd = KD > 0 ? KD : k_run;
  const T* BDSM_RESTRICT w[P];
  for (int t = 0; t < P; ++t) w[t] = wp[t];
  double ed[KM];
  for (int j = 0; j < kd; ++j) ed[j] = e[j];
  double ae[L] = {};
  double aej[L] = {};
  double ax[L] = {};
  double ady[P][L] = {};
  double ap[KM][L] = {};
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    const std::size_t ib = idle_at(addr, i);
    BDSM_LANES_AS_LOOP
    for (int l = 0; l < L; ++l) {
      const std::size_t k = i + static_cast<std::size_t>(l);
      const std::size_t kb = ib + static_cast<std::size_t>(l);
      BDSM_LEGACY_IDLE_MODE(k, kb, l)
    }
  }
  for (int l = 0; i < N; ++i, ++l) {
    const std::size_t kb = idle_at(addr, i);
    BDSM_LEGACY_IDLE_MODE(i, kb, l)
  }
  auto lanes = [](const double* a) noexcept { return (a[0] + a[1]) + (a[2] + a[3]); };
  out.e2 = lanes(ae);
  out.e2j = lanes(aej);
  out.x = lanes(ax);
  for (int t = 0; t < P; ++t) out.dy[t] = lanes(ady[t]);
  for (int j = 0; j < kd; ++j) out.p[j] = lanes(ap[j]);
}
#undef BDSM_LEGACY_IDLE_MODE

/// The lifted loop: `ports` interior ports (0 to kMaxPorts), every sum a chain in mode order.
template <class T, bool Audit, class A>
void lifted(std::size_t N, int ports, T* q, T* v, const T* mass, const T* stiff, const T* const* w,
            const double* c, const double* aqq, const double* aqv, const double* avq, const double* avv,
            double dv, LiftedSums& out, A addr) noexcept {
  double e = 0.0;
  [[maybe_unused]] double ej = 0.0;
  double dy[kMaxPorts] = {};
  for (std::size_t i = 0; i < N; ++i) {
    const std::size_t ib = idle_at(addr, i);
    const double qq = static_cast<double>(q[ib]);
    const double vj = fmadd(-c[i], dv, static_cast<double>(v[ib]));  // the jump
    const T q1 = static_cast<T>(fmadd(aqq[i], qq, aqv[i] * vj));     // A^K
    const T v1 = static_cast<T>(fmadd(avq[i], qq, avv[i] * vj));
    q[ib] = q1;
    v[ib] = v1;
    const double m = static_cast<double>(mass[i]);
    const double kk = static_cast<double>(stiff[i]);
    const double qn = static_cast<double>(q1);
    const double vn = static_cast<double>(v1);
    e = fmadd(m * vn, vn, fmadd(kk * qn, qn, e));
    if constexpr (Audit) ej = fmadd(m * vj, vj, fmadd(kk * qq, qq, ej));
    const double dq = qn - qq;
    for (int t = 0; t < ports; ++t) dy[t] = fmadd(static_cast<double>(w[t][ib]), dq, dy[t]);
  }
  out.e2 = e;
  out.e2j = ej;
  for (int t = 0; t < ports; ++t) out.dy[t] = dy[t];
}

}  // namespace bdsm::legacy_idle
