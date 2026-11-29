#pragma once
// ModalBank: a resonator made of independent damped modes with weighted ports.
// ADR-0001 sections 1, 2 and 8.
//
// Per step:  free_pass(ext)  -> flow_now(p), flow_free(p)
//            apply(e)         -> state advances, flow_end(p)
// with f+ = flow_free + Y0 e exactly. State is physical (q, v) per mode, advanced in
// the decay-separated delta form of mode_design.hpp.
//
// Memory is struct-of-arrays from an Arena; the per-sample functions never allocate.

#include <cmath>
#include <cstddef>
#include <span>

#include "pm/config.hpp"
#include "pm/resonators/mode_design.hpp"
#include "pm/rt/arena.hpp"
#include "pm/simd/simd.hpp"

namespace pm {

/// Per-step energy bookkeeping of one bank (filled by apply<true>).
struct BankStepAudit {
  double dissipated = 0.0;  ///< T * sum damping * vbar^2 over modes
  double port_work = 0.0;   ///< T * sum_p e_p * fbar_p, all efforts (external + solved)
  double ext_work = 0.0;    ///< the external-effort part of port_work
  double gross_work = 0.0;  ///< T * sum_p |e_p| * max|f_p|: the scale rounding acts on
  double discarded = 0.0;   ///< energy zeroed by going to sleep this step
};

template <class T>
class ModalBank {
 public:
  static constexpr int kMaxPorts = 16;

  ModalBank() noexcept = default;
  ModalBank(const ModalBank&) = delete;
  ModalBank& operator=(const ModalBank&) = delete;

  static std::size_t required_bytes(int modes, int ports) noexcept {
    const auto n = static_cast<std::size_t>(modes);
    const auto p = static_cast<std::size_t>(ports);
    return 9 * Arena::bytes_for<T>(n) + p * Arena::bytes_for<T>(n) + Arena::bytes_for<double>(p * p) +
           5 * Arena::bytes_for<double>(p);
  }

  Status init(Arena& arena, int modes, int ports, double fs) noexcept {
    if (modes < 1 || ports < 1 || ports > kMaxPorts || !(fs > 0.0)) return Status::invalid_argument;
    n_ = modes;
    p_ = ports;
    fs_ = fs;
    T_ = 1.0 / fs;
    half_T_ = static_cast<T>(0.5 * T_);
    const auto n = static_cast<std::size_t>(modes);
    const auto p = static_cast<std::size_t>(ports);
    q_ = arena.alloc<T>(n);
    v_ = arena.alloc<T>(n);
    dv_ = arena.alloc<T>(n);
    dk_ = arena.alloc<T>(n);
    cq_ = arena.alloc<T>(n);
    y0_ = arena.alloc<T>(n);
    mass_ = arena.alloc<T>(n);
    stiff_ = arena.alloc<T>(n);
    diss_ = arena.alloc<T>(n);
    for (std::size_t i = 0; i < p; ++i) w_[i] = arena.alloc<T>(n);
    Y0_ = arena.alloc<double>(p * p);
    flow_now_ = arena.alloc<double>(p);
    flow_free_ = arena.alloc<double>(p);
    flow_end_ = arena.alloc<double>(p);
    ext_ = arena.alloc<double>(p);
    eff_ = arena.alloc<double>(p);
    if (arena.failed()) return Status::out_of_memory;
    for (std::size_t i = 0; i < n; ++i) mass_[i] = T(1);
    prepared_ = false;
    return Status::ok;
  }

  // ---------------------------------------------------------------- configuration

  /// Set mode n's coefficients (from mode_design). Call prepare() afterwards.
  void set_mode(int n, const ModeCoeffs& c) noexcept {
    const auto i = static_cast<std::size_t>(n);
    dk_[i] = static_cast<T>(c.delta);
    cq_[i] = static_cast<T>(c.c_q);
    y0_[i] = static_cast<T>(c.y0);
    mass_[i] = static_cast<T>(c.mass);
    stiff_[i] = static_cast<T>(c.stiffness);
    diss_[i] = static_cast<T>(c.damping * T_);
    prepared_ = false;
  }

  /// Mode shape of mode n at port p (dimensionless for points; kg for Craig-Bampton beta ports).
  void set_weight(int port, int n, double w) noexcept {
    w_[static_cast<std::size_t>(port)][static_cast<std::size_t>(n)] = static_cast<T>(w);
    prepared_ = false;
  }

  /// Recompute Y0 and the cached start-of-step flows after configuration changes.
  void prepare() noexcept {
    const auto P = static_cast<std::size_t>(p_);
    const auto N = static_cast<std::size_t>(n_);
    for (std::size_t a = 0; a < P; ++a) {
      for (std::size_t b = a; b < P; ++b) {
        double s = 0.0;
        for (std::size_t i = 0; i < N; ++i)
          s += static_cast<double>(w_[a][i]) * static_cast<double>(w_[b][i]) * static_cast<double>(y0_[i]);
        Y0_[a * P + b] = s;
        Y0_[b * P + a] = s;
      }
    }
    recompute_flows();
    prepared_ = true;
  }

  /// Sleep when the bank's energy stays below energy_j for hold_s and no port effort
  /// exceeds wake_effort. energy_j <= 0 disables sleeping (the default).
  void set_sleep(double energy_j, double wake_effort, double hold_s = 0.05) noexcept {
    sleep_energy_ = energy_j;
    wake_effort_ = wake_effort;
    hold_ticks_ = static_cast<int>(std::ceil(hold_s * fs_ / kControlPeriod));
    quiet_ticks_ = 0;
  }

  // ---------------------------------------------------------------- per sample

  /// Phase 2: free response. ext (nullable, one per port) are known efforts for this
  /// step (injections, test impulses); they are folded into flow_free.
  void free_pass(const double* ext) noexcept PM_NONBLOCKING {
    const auto P = static_cast<std::size_t>(p_);
    const auto N = static_cast<std::size_t>(n_);
    for (std::size_t a = 0; a < P; ++a) {
      flow_now_[a] = flow_end_[a];
      ext_[a] = ext != nullptr ? ext[a] : 0.0;
    }
    if (asleep_) {
      bool wake = false;
      for (std::size_t a = 0; a < P; ++a) wake = wake || std::fabs(ext_[a]) > wake_effort_;
      if (!wake) {
        for (std::size_t a = 0; a < P; ++a) flow_free_[a] = 0.0;
        return;
      }
      asleep_ = false;  // state, dv and flows are zero: proceed normally
      quiet_ticks_ = 0;
    }
    bool has_ext = false;
    for (std::size_t a = 0; a < P; ++a) has_ext = has_ext || ext_[a] != 0.0;
    switch (p_) {
      case 1:
        has_ext ? free_loop<1, true>() : free_loop<1, false>();
        break;
      case 2:
        has_ext ? free_loop<2, true>() : free_loop<2, false>();
        break;
      case 3:
        has_ext ? free_loop<3, true>() : free_loop<3, false>();
        break;
      case 4:
        has_ext ? free_loop<4, true>() : free_loop<4, false>();
        break;
      default:
        free_generic(has_ext);
        break;
    }
    (void)N;
    for (std::size_t a = 0; a < P; ++a) max_effort_ = std::fmax(max_effort_, std::fabs(ext_[a]));
  }

  /// Phase 4: apply the solved efforts (nullable, one per port) and advance the state.
  template <bool Audit = false>
  void apply(const double* e) noexcept PM_NONBLOCKING {
    const auto P = static_cast<std::size_t>(p_);
    const auto N = static_cast<std::size_t>(n_);
    for (std::size_t a = 0; a < P; ++a) eff_[a] = e != nullptr ? e[a] : 0.0;
    if (asleep_) {
      bool wake = false;
      for (std::size_t a = 0; a < P; ++a) wake = wake || std::fabs(eff_[a]) > wake_effort_;
      if (!wake) {
        if constexpr (Audit) audit_ = BankStepAudit{};
        return;
      }
      asleep_ = false;
      quiet_ticks_ = 0;
    }
    bool has_e = false;
    for (std::size_t a = 0; a < P; ++a) has_e = has_e || eff_[a] != 0.0;
    double diss = 0.0;
    switch (p_) {
      case 1:
        diss = has_e ? apply_loop<1, true, Audit>() : apply_loop<1, false, Audit>();
        break;
      case 2:
        diss = has_e ? apply_loop<2, true, Audit>() : apply_loop<2, false, Audit>();
        break;
      case 3:
        diss = has_e ? apply_loop<3, true, Audit>() : apply_loop<3, false, Audit>();
        break;
      case 4:
        diss = has_e ? apply_loop<4, true, Audit>() : apply_loop<4, false, Audit>();
        break;
      default:
        diss = apply_generic<Audit>(has_e);
        break;
    }
    (void)N;
    for (std::size_t a = 0; a < P; ++a) max_effort_ = std::fmax(max_effort_, std::fabs(eff_[a]));
    if constexpr (Audit) {
      BankStepAudit au;
      au.dissipated = diss;
      for (std::size_t a = 0; a < P; ++a) {
        const double fbar = 0.5 * (flow_now_[a] + flow_end_[a]);
        au.port_work += T_ * (ext_[a] + eff_[a]) * fbar;
        au.ext_work += T_ * ext_[a] * fbar;
        const double fmax =
            std::fmax(std::fabs(flow_now_[a]), std::fmax(std::fabs(flow_free_[a]), std::fabs(flow_end_[a])));
        au.gross_work += T_ * (std::fabs(ext_[a]) + std::fabs(eff_[a])) * fmax;
      }
      audit_ = au;
    }
  }

  /// Control-rate housekeeping (every kControlPeriod samples): sleep decisions.
  /// Returns the energy discarded if the bank went to sleep.
  double control_tick() noexcept PM_NONBLOCKING {
    if (asleep_ || !(sleep_energy_ > 0.0)) {
      max_effort_ = 0.0;
      return 0.0;
    }
    const double e = energy();
    if (e < sleep_energy_ && max_effort_ <= wake_effort_) {
      if (++quiet_ticks_ >= hold_ticks_) {
        go_to_sleep();
        max_effort_ = 0.0;
        audit_.discarded = e;
        return e;
      }
    } else {
      quiet_ticks_ = 0;
    }
    max_effort_ = 0.0;
    return 0.0;
  }

  // ---------------------------------------------------------------- queries

  [[nodiscard]] int modes() const noexcept { return n_; }
  [[nodiscard]] int ports() const noexcept { return p_; }
  [[nodiscard]] double fs() const noexcept { return fs_; }
  [[nodiscard]] double step() const noexcept { return T_; }
  [[nodiscard]] bool prepared() const noexcept { return prepared_; }
  [[nodiscard]] bool asleep() const noexcept { return asleep_; }

  [[nodiscard]] double flow_now(int p) const noexcept { return flow_now_[static_cast<std::size_t>(p)]; }
  [[nodiscard]] double flow_free(int p) const noexcept { return flow_free_[static_cast<std::size_t>(p)]; }
  [[nodiscard]] double flow_end(int p) const noexcept { return flow_end_[static_cast<std::size_t>(p)]; }
  [[nodiscard]] double external_effort(int p) const noexcept { return ext_[static_cast<std::size_t>(p)]; }
  [[nodiscard]] double Y0(int p, int q) const noexcept {
    return Y0_[static_cast<std::size_t>(p) * static_cast<std::size_t>(p_) + static_cast<std::size_t>(q)];
  }
  [[nodiscard]] double weight(int p, int n) const noexcept {
    return static_cast<double>(w_[static_cast<std::size_t>(p)][static_cast<std::size_t>(n)]);
  }
  [[nodiscard]] double y0(int n) const noexcept {
    return static_cast<double>(y0_[static_cast<std::size_t>(n)]);
  }
  [[nodiscard]] double mass(int n) const noexcept {
    return static_cast<double>(mass_[static_cast<std::size_t>(n)]);
  }
  [[nodiscard]] const BankStepAudit& last_audit() const noexcept { return audit_; }

  /// Stored energy sum m/2 (v^2 + Omega^2 q^2), accumulated in double.
  [[nodiscard]] double energy() const noexcept {
    double e = 0.0;
    for (std::size_t i = 0; i < static_cast<std::size_t>(n_); ++i) {
      const auto vi = static_cast<double>(v_[i]);
      const auto qi = static_cast<double>(q_[i]);
      e += static_cast<double>(mass_[i]) * vi * vi + static_cast<double>(stiff_[i]) * qi * qi;
    }
    return 0.5 * e;
  }

  [[nodiscard]] double position(int n) const noexcept {
    return static_cast<double>(q_[static_cast<std::size_t>(n)]);
  }
  [[nodiscard]] double velocity(int n) const noexcept {
    return static_cast<double>(v_[static_cast<std::size_t>(n)]);
  }

  /// Set one mode's state (tests and initial conditions; not for the audio thread).
  void set_state(int n, double q, double v) noexcept {
    q_[static_cast<std::size_t>(n)] = static_cast<T>(q);
    v_[static_cast<std::size_t>(n)] = static_cast<T>(v);
    asleep_ = false;
    recompute_flows();
  }

  /// Zero every mode (and the cached flows).
  void clear() noexcept {
    for (std::size_t i = 0; i < static_cast<std::size_t>(n_); ++i) q_[i] = v_[i] = dv_[i] = T(0);
    recompute_flows();
  }

 private:
  // ---- fused kernels: one pass over the modes for up to four ports ----
  //
  // Each loop works in chunks of simd::kLanes modes with independent per-lane partial
  // sums, so compilers vectorize it without -ffast-math and the summation order (and
  // hence every render) is fixed.

  /// Accumulator lanes per port: eight for one or two ports, four above (register pressure).
  template <int P>
  static constexpr int lanes_for() noexcept {
    return P <= 2 ? 8 : 4;
  }

  template <int L>
  static double reduce_lanes(const T (&acc)[L]) noexcept {
    if constexpr (L == 8) {
      return static_cast<double>(((acc[0] + acc[1]) + (acc[2] + acc[3])) +
                                 ((acc[4] + acc[5]) + (acc[6] + acc[7])));
    } else {
      return static_cast<double>((acc[0] + acc[1]) + (acc[2] + acc[3]));
    }
  }

  // The kernels are static with restrict-qualified parameters: compilers honor restrict
  // reliably only on function parameters, and without it the stores to dv, q and v
  // block vectorization ("unsafe dependent memory operations").

  template <int P, bool HasE>
  static void free_kernel(std::size_t N, T* PM_RESTRICT dv, const T* PM_RESTRICT q, const T* PM_RESTRICT v,
                          const T* PM_RESTRICT dk, const T* PM_RESTRICT cq, const T* PM_RESTRICT y0,
                          const T* const* PM_RESTRICT wp, const T* PM_RESTRICT ep, T h,
                          double* PM_RESTRICT out) noexcept PM_NONBLOCKING {
    constexpr int L = lanes_for<P>();
    const T* PM_RESTRICT w[P];
    T e[P];
    for (int a = 0; a < P; ++a) {
      w[a] = wp[a];
      e[a] = ep[a];
    }
    T acc[P][L] = {};
    std::size_t i = 0;
    for (; i + L <= N; i += L) {
      for (int l = 0; l < L; ++l) {
        const std::size_t k = i + static_cast<std::size_t>(l);
        T d = -(cq[k] * (q[k] + h * v[k]) + dk[k] * v[k]);
        if constexpr (HasE) {
          T u = T(0);
          for (int a = 0; a < P; ++a) u += w[a][k] * e[a];
          d += y0[k] * u;
        }
        dv[k] = d;
        for (int a = 0; a < P; ++a) acc[a][l] += w[a][k] * d;
      }
    }
    for (int l = 0; i < N; ++i, ++l) {
      T d = -(cq[i] * (q[i] + h * v[i]) + dk[i] * v[i]);
      if constexpr (HasE) {
        T u = T(0);
        for (int a = 0; a < P; ++a) u += w[a][i] * e[a];
        d += y0[i] * u;
      }
      dv[i] = d;
      for (int a = 0; a < P; ++a) acc[a][l] += w[a][i] * d;
    }
    for (int a = 0; a < P; ++a) out[a] = reduce_lanes<L>(acc[a]);
  }

  template <int P, bool HasE, bool Audit>
  static double apply_kernel(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v, const T* PM_RESTRICT dv,
                             const T* PM_RESTRICT y0, const T* PM_RESTRICT dsp,
                             const T* const* PM_RESTRICT wp, const T* PM_RESTRICT ep, T h,
                             double* PM_RESTRICT out) noexcept PM_NONBLOCKING {
    constexpr int L = lanes_for<P>();
    const T* PM_RESTRICT w[P];
    T e[P];
    for (int a = 0; a < P; ++a) {
      w[a] = wp[a];
      e[a] = ep[a];
    }
    T acc[P][L] = {};
    double diss = 0.0;
    std::size_t i = 0;
    for (; i + L <= N; i += L) {
      for (int l = 0; l < L; ++l) {
        const std::size_t k = i + static_cast<std::size_t>(l);
        T d = dv[k];
        if constexpr (HasE) {
          T u = T(0);
          for (int a = 0; a < P; ++a) u += w[a][k] * e[a];
          d += y0[k] * u;
        }
        const T v0 = v[k];
        const T v1 = v0 + d;
        q[k] += h * (v0 + v1);
        v[k] = v1;
        for (int a = 0; a < P; ++a) acc[a][l] += w[a][k] * v1;
        if constexpr (Audit) {
          const double vb = 0.5 * (static_cast<double>(v0) + static_cast<double>(v1));
          diss += static_cast<double>(dsp[k]) * vb * vb;
        }
      }
    }
    for (int l = 0; i < N; ++i, ++l) {
      T d = dv[i];
      if constexpr (HasE) {
        T u = T(0);
        for (int a = 0; a < P; ++a) u += w[a][i] * e[a];
        d += y0[i] * u;
      }
      const T v0 = v[i];
      const T v1 = v0 + d;
      q[i] += h * (v0 + v1);
      v[i] = v1;
      for (int a = 0; a < P; ++a) acc[a][l] += w[a][i] * v1;
      if constexpr (Audit) {
        const double vb = 0.5 * (static_cast<double>(v0) + static_cast<double>(v1));
        diss += static_cast<double>(dsp[i]) * vb * vb;
      }
    }
    for (int a = 0; a < P; ++a) out[a] = reduce_lanes<L>(acc[a]);
    return diss;
  }

  template <int P, bool HasE>
  void free_loop() noexcept PM_NONBLOCKING {
    const T* wp[P];
    T e[P];
    double out[P];
    for (int a = 0; a < P; ++a) {
      wp[a] = w_[static_cast<std::size_t>(a)].data();
      e[a] = static_cast<T>(ext_[static_cast<std::size_t>(a)]);
    }
    free_kernel<P, HasE>(static_cast<std::size_t>(n_), dv_.data(), q_.data(), v_.data(), dk_.data(),
                         cq_.data(), y0_.data(), wp, e, half_T_, out);
    for (int a = 0; a < P; ++a)
      flow_free_[static_cast<std::size_t>(a)] = flow_now_[static_cast<std::size_t>(a)] + out[a];
  }

  template <int P, bool HasE, bool Audit>
  double apply_loop() noexcept PM_NONBLOCKING {
    const T* wp[P];
    T e[P];
    double out[P];
    for (int a = 0; a < P; ++a) {
      wp[a] = w_[static_cast<std::size_t>(a)].data();
      e[a] = static_cast<T>(eff_[static_cast<std::size_t>(a)]);
    }
    const double diss =
        apply_kernel<P, HasE, Audit>(static_cast<std::size_t>(n_), q_.data(), v_.data(), dv_.data(),
                                     y0_.data(), diss_.data(), wp, e, half_T_, out);
    for (int a = 0; a < P; ++a) flow_end_[static_cast<std::size_t>(a)] = out[a];
    return diss;
  }

  // ---- generic path (more than four ports, e.g. a 16-segment board) ----
  // Vectorized passes: one for the free increment, one per block of four effort ports,
  // one for the state update, one per block of four flow ports.

  static void increment_kernel(std::size_t N, T* PM_RESTRICT dv, const T* PM_RESTRICT q,
                               const T* PM_RESTRICT v, const T* PM_RESTRICT dk, const T* PM_RESTRICT cq,
                               T h) noexcept PM_NONBLOCKING {
    for (std::size_t i = 0; i < N; ++i) dv[i] = -(cq[i] * (q[i] + h * v[i]) + dk[i] * v[i]);
  }

  template <int B>
  static void effort_block_kernel(std::size_t N, T* PM_RESTRICT dv, const T* PM_RESTRICT y0,
                                  const T* const* PM_RESTRICT wp,
                                  const T* PM_RESTRICT ep) noexcept PM_NONBLOCKING {
    const T* PM_RESTRICT w[B];
    T e[B];
    for (int b = 0; b < B; ++b) {
      w[b] = wp[b];
      e[b] = ep[b];
    }
    for (std::size_t i = 0; i < N; ++i) {
      T u = T(0);
      for (int b = 0; b < B; ++b) u += w[b][i] * e[b];
      dv[i] += y0[i] * u;
    }
  }

  template <bool Audit>
  static double update_kernel(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v, const T* PM_RESTRICT dv,
                              const T* PM_RESTRICT dsp, T h) noexcept PM_NONBLOCKING {
    double diss = 0.0;
    for (std::size_t i = 0; i < N; ++i) {
      const T v0 = v[i];
      const T v1 = v0 + dv[i];
      q[i] += h * (v0 + v1);
      v[i] = v1;
      if constexpr (Audit) {
        const double vb = 0.5 * (static_cast<double>(v0) + static_cast<double>(v1));
        diss += static_cast<double>(dsp[i]) * vb * vb;
      }
    }
    return diss;
  }

  template <int B>
  static void dot_block_kernel(std::size_t N, const T* const* PM_RESTRICT wp, const T* PM_RESTRICT x,
                               double* PM_RESTRICT out) noexcept PM_NONBLOCKING {
    constexpr int L = 4;
    const T* PM_RESTRICT w[B];
    for (int b = 0; b < B; ++b) w[b] = wp[b];
    T acc[B][L] = {};
    std::size_t i = 0;
    for (; i + L <= N; i += L)
      for (int l = 0; l < L; ++l)
        for (int b = 0; b < B; ++b)
          acc[b][l] += w[b][i + static_cast<std::size_t>(l)] * x[i + static_cast<std::size_t>(l)];
    for (int l = 0; i < N; ++i, ++l)
      for (int b = 0; b < B; ++b) acc[b][l] += w[b][i] * x[i];
    for (int b = 0; b < B; ++b) out[b] = reduce_lanes<L>(acc[b]);
  }

  void add_efforts_blocked(const double* e) noexcept PM_NONBLOCKING {
    const auto N = static_cast<std::size_t>(n_);
    const T* wp[4];
    T eb[4];
    int count = 0;
    auto flush = [&]() noexcept PM_NONBLOCKING {
      switch (count) {
        case 1:
          effort_block_kernel<1>(N, dv_.data(), y0_.data(), wp, eb);
          break;
        case 2:
          effort_block_kernel<2>(N, dv_.data(), y0_.data(), wp, eb);
          break;
        case 3:
          effort_block_kernel<3>(N, dv_.data(), y0_.data(), wp, eb);
          break;
        case 4:
          effort_block_kernel<4>(N, dv_.data(), y0_.data(), wp, eb);
          break;
        default:
          break;
      }
      count = 0;
    };
    for (int a = 0; a < p_; ++a) {
      if (e[a] == 0.0) continue;
      wp[count] = w_[static_cast<std::size_t>(a)].data();
      eb[count] = static_cast<T>(e[a]);
      if (++count == 4) flush();
    }
    flush();
  }

  void multi_dot(const T* PM_RESTRICT x, double* out) const noexcept PM_NONBLOCKING {
    const auto N = static_cast<std::size_t>(n_);
    const T* wp[4];
    int a0 = 0;
    for (; a0 + 4 <= p_; a0 += 4) {
      for (int b = 0; b < 4; ++b) wp[b] = w_[static_cast<std::size_t>(a0 + b)].data();
      dot_block_kernel<4>(N, wp, x, out + a0);
    }
    const int rem = p_ - a0;
    for (int b = 0; b < rem; ++b) wp[b] = w_[static_cast<std::size_t>(a0 + b)].data();
    switch (rem) {
      case 1:
        dot_block_kernel<1>(N, wp, x, out + a0);
        break;
      case 2:
        dot_block_kernel<2>(N, wp, x, out + a0);
        break;
      case 3:
        dot_block_kernel<3>(N, wp, x, out + a0);
        break;
      default:
        break;
    }
  }

  void free_generic(bool has_ext) noexcept PM_NONBLOCKING {
    increment_kernel(static_cast<std::size_t>(n_), dv_.data(), q_.data(), v_.data(), dk_.data(), cq_.data(),
                     half_T_);
    if (has_ext) add_efforts_blocked(ext_.data());
    multi_dot(dv_.data(), flow_free_.data());
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) flow_free_[a] += flow_now_[a];
  }

  template <bool Audit>
  double apply_generic(bool has_e) noexcept PM_NONBLOCKING {
    if (has_e) add_efforts_blocked(eff_.data());
    const double diss = update_kernel<Audit>(static_cast<std::size_t>(n_), q_.data(), v_.data(), dv_.data(),
                                             diss_.data(), half_T_);
    multi_dot(v_.data(), flow_end_.data());
    return diss;
  }

  void add_efforts(const double* e) noexcept PM_NONBLOCKING {
    const auto N = static_cast<std::size_t>(n_);
    T* PM_RESTRICT dv = dv_.data();
    const T* PM_RESTRICT y0 = y0_.data();
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) {
      if (e[a] == 0.0) continue;
      const T ea = static_cast<T>(e[a]);
      const T* PM_RESTRICT w = w_[a].data();
      for (std::size_t i = 0; i < N; ++i) dv[i] += y0[i] * (w[i] * ea);
    }
  }

  void recompute_flows() noexcept {
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) {
      const double f = static_cast<double>(simd::dot(w_[a].data(), v_.data(), static_cast<std::size_t>(n_)));
      flow_end_[a] = f;
      flow_now_[a] = f;
    }
  }

  void go_to_sleep() noexcept {
    clear();
    asleep_ = true;
    quiet_ticks_ = 0;
  }

  int n_ = 0;
  int p_ = 0;
  double fs_ = 48000.0;
  double T_ = 1.0 / 48000.0;
  T half_T_ = T(0.5 / 48000.0);
  std::span<T> q_, v_, dv_, dk_, cq_, y0_, mass_, stiff_, diss_;
  std::span<T> w_[kMaxPorts];
  std::span<double> Y0_, flow_now_, flow_free_, flow_end_, ext_, eff_;
  BankStepAudit audit_;
  bool prepared_ = false;
  // sleep and wake
  bool asleep_ = false;
  double sleep_energy_ = 0.0;
  double wake_effort_ = 0.0;
  double max_effort_ = 0.0;
  int hold_ticks_ = 1;
  int quiet_ticks_ = 0;
};

}  // namespace pm
