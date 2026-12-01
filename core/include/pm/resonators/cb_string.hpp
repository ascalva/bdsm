#pragma once
// Craig-Bampton component: fixed-interface modes plus one static constraint mode at a
// single boundary degree of freedom (a string's bridge end). ADR-0001 section 3.
//
// The fixed-interface modes are an ordinary ModalBank. Its last port, beta, carries the
// inertial coupling: weights M_qb,n [kg], effort -(v_b+ - v_b)/T. The component seen
// from its host is the hybrid relation
//
//   Rbar  = Z delta + R0 + sum_i G_i e_i        (force from host on the boundary)
//   f_i+  = ftilde_i + sum_j Y_ij e_j - G_i delta
//
// with delta = v_b+ - v_b.
//
// The bank never sleeps inside a Cluster (ADR-0001 section 8: sleep for Craig-Bampton
// components is M3 work); Cluster::prepare() locks it.

#include <cmath>
#include <cstddef>
#include <span>

#include "pm/config.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

template <class T>
class CBString {
 public:
  static constexpr int kMaxInterior = ModalBank<T>::kMaxPorts - 1;
  /// prepare() requires the mass matrix's Schur complement S > kSchurTolerance * M_bb.
  static constexpr double kSchurTolerance = 1e-6;

  /// Arena bytes init() uses (exactly). A string with no interior port still gets one
  /// slot per boundary array.
  static std::size_t required_bytes(int modes, int interior_ports) noexcept {
    const auto pi = static_cast<std::size_t>(interior_ports > 0 ? interior_ports : 1);
    return ModalBank<T>::required_bytes(modes, interior_ports + 1) + 3 * Arena::bytes_for<double>(pi);
  }

  /// Carve the string from the arena: its bank (interior_ports + 1 ports, the last one
  /// beta) and the boundary arrays. The string is initialized() only once init has
  /// returned ok. Every failure leaves the string and its bank uninitialized (no interior
  /// ports, no bank ports), also after an earlier successful init, so Cluster::add_string
  /// refuses it and prepare() returns not_ready. An invalid argument (interior_ports
  /// outside [0, kMaxInterior], modes < 1, the sample rate fs_hz not finite and positive)
  /// touches no arena memory.
  Status init(Arena& arena, int modes, int interior_ports, double fs_hz) noexcept {
    initialized_ = false;
    pi_ = 0;
    psi_ = {};
    G_ = {};
    ftilde_ = {};
    // The bank validates modes and fs_hz, and is handed no ports for an interior count out
    // of range, so it refuses that as well: each invalid argument resets the bank too.
    const bool interior_ok = interior_ports >= 0 && interior_ports <= kMaxInterior;
    if (Status s = bank_.init(arena, modes, interior_ok ? interior_ports + 1 : 0, fs_hz); s != Status::ok)
      return s;
    T_ = 1.0 / fs_hz;
    m_bb_ = k_bb_ = schur_mass_ = residual_mass_ = Z_ = R0_ = 0.0;
    reset_boundary();
    const auto pi = static_cast<std::size_t>(interior_ports > 0 ? interior_ports : 1);
    psi_ = arena.alloc<double>(pi);
    G_ = arena.alloc<double>(pi);
    ftilde_ = arena.alloc<double>(pi);
    if (arena.failed()) {
      // The bank fitted but the boundary arrays did not. Forget the bank as well: an init
      // with no ports leaves it uninitialized without touching the arena.
      (void)bank_.init(arena, 0, 0, fs_hz);
      psi_ = {};
      G_ = {};
      ftilde_ = {};
      return Status::out_of_memory;
    }
    pi_ = interior_ports;  // initialized from here on
    initialized_ = true;
    return Status::ok;
  }

  /// init() has succeeded (and the bank has not been re-initialized since and failed).
  [[nodiscard]] bool initialized() const noexcept { return initialized_ && bank_.initialized(); }

  ModalBank<T>& bank() noexcept { return bank_; }
  const ModalBank<T>& bank() const noexcept { return bank_; }
  [[nodiscard]] int interior_ports() const noexcept { return pi_; }
  [[nodiscard]] int beta_port() const noexcept { return pi_; }

  /// Boundary mass M_bb [kg] and static stiffness K_bb [N/m] of the constraint mode.
  void set_boundary(double m_bb_kg, double k_bb_n_per_m) noexcept {
    m_bb_ = m_bb_kg;
    k_bb_ = k_bb_n_per_m;
  }
  /// Constraint-mode shape psi at interior port i (x_i / L for a string).
  void set_psi(int i, double psi) noexcept { psi_[static_cast<std::size_t>(i)] = psi; }
  [[nodiscard]] double psi(int i) const noexcept { return psi_[static_cast<std::size_t>(i)]; }

  /// Recompute Y0 and the boundary constants. Returns Status::not_ready unless
  /// initialized(), and Status::unstable unless the Craig-Bampton matrices are passive
  /// (ADR-0001 3.3): every modal mass m_n > 0, the mass matrix positive definite, i.e. its
  /// Schur complement S = M_bb - sum_n M_qb,n^2 / m_n > kSchurTolerance * M_bb (from the
  /// values the bank stores), and K_bb >= 0. The discrete residual mass M_bb - Y_bb / T
  /// and the boundary impedance Z then exceed S / T > 0; they are checked as well.
  Status prepare() noexcept {
    if (!initialized()) return Status::not_ready;
    bank_.prepare();
    const int b = beta_port();
    bool masses_ok = true;
    double coupled = 0.0;  // sum_n M_qb,n^2 / m_n
    for (int n = 0; n < bank_.modes(); ++n) {
      const double m = bank_.mass(n);
      const double w = bank_.weight(b, n);
      masses_ok = masses_ok && m > 0.0;
      coupled += w * w / m;
    }
    schur_mass_ = m_bb_ - coupled;
    const double ybb = bank_.Y0(b, b);
    residual_mass_ = m_bb_ - ybb / T_;
    Z_ = residual_mass_ / T_ + 0.25 * k_bb_ * T_;
    for (int i = 0; i < pi_; ++i) G_[static_cast<std::size_t>(i)] = bank_.Y0(b, i) / T_ - psi(i);
    if (!masses_ok || !(m_bb_ > 0.0) || !(schur_mass_ > kSchurTolerance * m_bb_)) return Status::unstable;
    if (!(k_bb_ >= 0.0) || !std::isfinite(k_bb_)) return Status::unstable;
    if (!(residual_mass_ > 0.0) || !(Z_ > 0.0)) return Status::unstable;
    return Status::ok;
  }

  // ---------------------------------------------------------------- per sample

  /// After bank().free_pass(ext): free hybrid terms R0 and ftilde for this step.
  void hybrid_free() noexcept PM_NONBLOCKING {
    v_b_now_ = v_b_;
    const int b = beta_port();
    double ext_psi = 0.0;
    for (int i = 0; i < pi_; ++i) {
      ext_psi += psi(i) * bank_.external_effort(i);
      ftilde_[static_cast<std::size_t>(i)] = bank_.flow_free(i) + psi(i) * v_b_;
    }
    R0_ = (bank_.flow_free(b) - bank_.flow_now(b)) / T_ + k_bb_ * (u_b_ + 0.5 * T_ * v_b_) - ext_psi;
  }

  /// Apply solved interior efforts (pi_ values, nullable) and the boundary velocity change
  /// delta; advances the modes and the boundary state.
  template <bool Audit = false>
  void apply(const double* interior_efforts, double delta) noexcept PM_NONBLOCKING {
    apply_modes<Audit>(interior_efforts, delta);
    advance_boundary(v_b_ + delta);
  }

  /// First half of apply(): drive the fixed-interface modes (beta effort -delta / T).
  template <bool Audit = false>
  void apply_modes(const double* interior_efforts, double delta) noexcept PM_NONBLOCKING {
    double e[ModalBank<T>::kMaxPorts];
    for (int i = 0; i < pi_; ++i) e[i] = interior_efforts != nullptr ? interior_efforts[i] : 0.0;
    e[pi_] = -delta / T_;
    bank_.template apply<Audit>(e);
  }

  /// Second half: move the boundary to its end-of-step velocity. A cluster passes the
  /// host port's actual velocity (times the attachment weight) rather than v_b + delta,
  /// so the string's copy of the boundary state cannot drift from the host by rounding.
  void advance_boundary(double vb_end) noexcept PM_NONBLOCKING {
    u_b_ += 0.5 * T_ * (v_b_ + vb_end);
    v_b_ = vb_end;
  }

  /// Force from the host on the boundary over the step, for the solved efforts and delta.
  [[nodiscard]] double reaction(const double* interior_efforts, double delta) const noexcept PM_NONBLOCKING {
    double r = Z_ * delta + R0_;
    if (interior_efforts != nullptr)
      for (int i = 0; i < pi_; ++i) r += G_[static_cast<std::size_t>(i)] * interior_efforts[i];
    return r;
  }

  // ---------------------------------------------------------------- queries

  [[nodiscard]] double Z() const noexcept { return Z_; }
  [[nodiscard]] double R0() const noexcept { return R0_; }
  [[nodiscard]] double G(int i) const noexcept { return G_[static_cast<std::size_t>(i)]; }
  [[nodiscard]] double ftilde(int i) const noexcept { return ftilde_[static_cast<std::size_t>(i)]; }
  /// Discrete boundary residual mass M_bb - Y_bb / T [kg] (what Z uses).
  [[nodiscard]] double residual_mass() const noexcept { return residual_mass_; }
  /// Schur complement of the Craig-Bampton mass matrix, M_bb - sum_n M_qb,n^2 / m_n [kg]:
  /// the mass the truncated modes leave at the boundary. Positive iff M is positive definite.
  [[nodiscard]] double schur_mass() const noexcept { return schur_mass_; }
  [[nodiscard]] double boundary_mass() const noexcept { return m_bb_; }
  [[nodiscard]] double boundary_stiffness() const noexcept { return k_bb_; }
  [[nodiscard]] double u_b() const noexcept { return u_b_; }
  [[nodiscard]] double v_b() const noexcept { return v_b_; }
  [[nodiscard]] double v_b_start() const noexcept { return v_b_now_; }

  /// Interior port flow including the constraint mode, start and end of the step.
  [[nodiscard]] double flow_now(int i) const noexcept { return bank_.flow_now(i) + psi(i) * v_b_now_; }
  [[nodiscard]] double flow_end(int i) const noexcept { return bank_.flow_end(i) + psi(i) * v_b_; }

  /// H = 1/2 vhat^T M vhat + 1/2 qhat^T K qhat (ADR-0001 3.2).
  [[nodiscard]] double energy() const noexcept PM_NONBLOCKING {
    const double coupling = bank_.flow_end(beta_port());  // sum_n M_qb,n v_n
    return bank_.energy() + v_b_ * coupling + 0.5 * m_bb_ * v_b_ * v_b_ + 0.5 * k_bb_ * u_b_ * u_b_;
  }

  /// Set the boundary displacement u_b [m] and velocity v_b [m/s]. On an attached string
  /// they must equal w times the host port's displacement and velocity (ADR-0001 3.4);
  /// Cluster::sync_boundaries() sets them that way.
  void set_boundary_state(double displacement_m, double velocity_mps) noexcept PM_NONBLOCKING {
    u_b_ = displacement_m;
    v_b_ = velocity_mps;
    v_b_now_ = velocity_mps;
  }
  /// Boundary at rest (u_b = v_b = 0). On a string attached to a moving host, follow it
  /// with Cluster::sync_boundaries().
  void reset_boundary() noexcept PM_NONBLOCKING { set_boundary_state(0.0, 0.0); }

 private:
  ModalBank<T> bank_;
  bool initialized_ = false;
  int pi_ = 0;
  double T_ = 1.0 / 48000.0;
  double m_bb_ = 0.0;
  double k_bb_ = 0.0;
  double schur_mass_ = 0.0;
  double residual_mass_ = 0.0;
  double Z_ = 0.0;
  double R0_ = 0.0;
  double u_b_ = 0.0;
  double v_b_ = 0.0;
  double v_b_now_ = 0.0;
  std::span<double> psi_, G_, ftilde_;
};

}  // namespace pm
