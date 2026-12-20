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
// Storage: init(Arena&, ...) carves the bank and the interior arrays from an arena, and the
// boundary constants and state (CBBoundary) and the dashpot record (CBDashpot) live in the
// string. init(StringLayout&, ...)
// (string_layout.hpp) puts all of them in a StringLayout's contiguous store instead, where a
// Cluster advances many strings with one pass per phase; every function below works on
// either. The per-step arithmetic (hybrid_terms, reaction_of, beta_effort, advance) is one set
// of static functions that StringLayout's run kernels call as well, so both paths compute the
// same values bit for bit (under flush-to-zero up to the sign of zero: string_layout.hpp).
//
// The bank never sleeps inside a Cluster (ADR-0001 section 8: sleep for Craig-Bampton
// components is M3 work); Cluster::prepare() locks it.
//
// Dashpot (ADR-0002 Q3, B8-B10, B15). One interior port d may carry a dashpot, a generic loss
// element e_d = -c fbar_d (fbar_d the step-mean flow at d, constraint mode included; c >= 0)
// whose port weights the caller sets (averaged over a damper felt's span for a piano damper:
// set_span_weights in string_modes.hpp). It is eliminated inside the hybrid relation. With
// f_d the flow at d at the start of the step and ftilde_d its free end flow (without the
// dashpot), the raw relation gives f_d+ = ftilde_d + sum_j Y_dj e_j - G_d delta, and the
// dashpot e_d = -(c/2) (f_d + f_d+) solves to
//   e_d = -g (f_d + ftilde_d + sum_{j != d} Y_dj e_j - G_d delta),  g = (c/2) / (1 + c Y_dd / 2).
// Substituted into Rbar and f_i+ (i != d), the relation keeps its form over the other ports:
//   Z' = Z + g G_d^2,   G_i' = G_i - g G_d Y_di,   Y_ij' = Y_ij - g Y_id Y_dj,
//   R0' = R0 - g G_d (f_d + ftilde_d),   ftilde_i' = ftilde_i - g Y_id (f_d + ftilde_d),
// with the antisymmetric pattern (-G' in f+, +G' in Rbar) intact. Z' >= Z (g >= 0), and the
// dashpot absorbs T c fbar_d^2 >= 0 per step. The string stores the eliminated Z' (its boundary
// record) and G' (with G_d' = 0: e_d enters Rbar through the eliminated terms only); Y(i, j) is
// Y'. All three change with c (set_dashpot) and are skipped while c = 0. c is no stored-energy
// constant: a change does no parametric work. Port d is no solver port (Cluster::prepare
// refuses one there); the per-step terms are dashpot_free (after the free pass) and
// dashpot_effort (before the apply), on the port their caller names. The string's own step
// (hybrid_free, apply) runs them while dashpot_engaged(); a Cluster's step runs them as its one
// view of the dashpot says (Cluster's StringSlot::dash_port: the port while engaged, else -1, as
// of the last prepare() or commit of the string), so that a change of c made outside the commit
// hook cannot split them (the free terms run and the effort not, or the reverse).

#include <cmath>
#include <cstddef>
#include <span>

#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

/// A Craig-Bampton string's boundary constants and state (ADR-0001 3.2-3.4). One per string:
/// in the CBString itself, or in a StringLayout's record array.
struct CBBoundary {
  double T = 1.0 / 48000.0;    ///< step [s]
  double m_bb = 0.0;           ///< constraint-mode mass M_bb [kg]
  double k_bb = 0.0;           ///< static boundary stiffness K_bb [N/m]
  double schur_mass = 0.0;     ///< M_bb - sum_n M_qb,n^2 / m_n [kg]
  double residual_mass = 0.0;  ///< M_bb - Y_bb / T [kg]
  double Z = 0.0;              ///< boundary impedance of the hybrid relation [kg/s]
  double R0 = 0.0;             ///< free reaction of this step [N]
  double u_b = 0.0;            ///< boundary displacement [m]
  double v_b = 0.0;            ///< boundary velocity, end of the last step [m/s]
  double v_b_now = 0.0;        ///< boundary velocity at the start of this step [m/s]
};

/// A string's dashpot (header comment): its port, coefficient and the terms of the current step.
struct CBDashpot {
  int port = -1;     ///< interior port d (-1: no dashpot)
  double c = 0.0;    ///< damping [kg/s], >= 0
  double g = 0.0;    ///< (c/2) / (1 + c Y_dd / 2); 0 while c = 0
  double G_d = 0.0;  ///< G of port d without the dashpot
  double f0 = 0.0;   ///< f_d at the start of this step (constraint mode included) [m/s]
  double s = 0.0;    ///< f_d + ftilde_d of this step (ftilde_d without the dashpot) [m/s]
};

template <class T>
class StringLayout;
template <class T>
class Cluster;

template <class T>
class CBString {
 public:
  static constexpr int kMaxInterior = ModalBank<T>::kMaxPorts - 1;
  /// prepare() requires the mass matrix's Schur complement S > kSchurTolerance * M_bb.
  static constexpr double kSchurTolerance = 1e-6;

  CBString() noexcept = default;
  CBString(const CBString&) = delete;
  CBString& operator=(const CBString&) = delete;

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
    reset_storage();
    // The bank validates modes and fs_hz, and is handed no ports for an interior count out
    // of range, so it refuses that as well: each invalid argument resets the bank too.
    const bool interior_ok = interior_ports >= 0 && interior_ports <= kMaxInterior;
    if (Status s = bank_.init(arena, modes, interior_ok ? interior_ports + 1 : 0, fs_hz); s != Status::ok)
      return s;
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
    finish_init(interior_ports, fs_hz);
    return Status::ok;
  }

  /// Carve the string from a StringLayout instead: its modes become one padded segment of the
  /// layout's contiguous store, and its boundary record and interior arrays the layout's
  /// (string_layout.hpp, which defines it). Same validation and failure rules as the arena
  /// init; a layout that is not initialized() or full, or whose port width is below
  /// interior_ports + 1, refuses with out_of_memory (full) or invalid_argument.
  Status init(StringLayout<T>& layout, int modes, int interior_ports, double fs_hz) noexcept;

  /// init() has succeeded (and the bank has not been re-initialized since and failed).
  [[nodiscard]] bool initialized() const noexcept { return initialized_ && bank_.initialized(); }

  ModalBank<T>& bank() noexcept { return bank_; }
  const ModalBank<T>& bank() const noexcept { return bank_; }
  [[nodiscard]] int interior_ports() const noexcept { return pi_; }
  [[nodiscard]] int beta_port() const noexcept { return pi_; }

  /// The layout this string's storage lives in and its segment there (nullptr and -1 for a
  /// string carved from an arena).
  [[nodiscard]] StringLayout<T>* layout() noexcept { return layout_; }
  [[nodiscard]] const StringLayout<T>* layout() const noexcept { return layout_; }
  [[nodiscard]] int layout_segment() const noexcept { return segment_; }

  /// Boundary mass M_bb [kg] and static stiffness K_bb [N/m] of the constraint mode.
  void set_boundary(double m_bb_kg, double k_bb_n_per_m) noexcept {
    bd_->m_bb = m_bb_kg;
    bd_->k_bb = k_bb_n_per_m;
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
    CBBoundary& bd = *bd_;
    const int b = beta_port();
    bool masses_ok = true;
    double coupled = 0.0;  // sum_n M_qb,n^2 / m_n
    for (int n = 0; n < bank_.modes(); ++n) {
      const double m = bank_.mass(n);
      const double w = bank_.weight(b, n);
      masses_ok = masses_ok && m > 0.0;
      coupled += w * w / m;
    }
    bd.schur_mass = bd.m_bb - coupled;
    const double ybb = bank_.Y0(b, b);
    bd.residual_mass = bd.m_bb - ybb / bd.T;
    eliminate_dashpot();  // Z and G, with the dashpot's terms while c > 0
    if (!masses_ok || !(bd.m_bb > 0.0) || !(bd.schur_mass > kSchurTolerance * bd.m_bb))
      return Status::unstable;
    if (!(bd.k_bb >= 0.0) || !std::isfinite(bd.k_bb)) return Status::unstable;
    if (!(bd.residual_mass > 0.0) || !(bd.Z > 0.0)) return Status::unstable;
    return Status::ok;
  }

  // ---------------------------------------------------------------- dashpot (header comment)

  /// Put the dashpot on interior port d (-1: none), with c = 0. Configuration: call prepare()
  /// afterwards (a Cluster's prepare() does). A Cluster holding the string keeps its view of the
  /// dashpot until that prepare() or the string's next commit (its StringSlot::dash_port): the
  /// terms stay on the port it synced, now with the record's zero coefficients. invalid_argument,
  /// changing nothing, unless initialized() and -1 <= d < interior_ports().
  Status set_dashpot_port(int d) noexcept {
    if (!initialized() || d < -1 || d >= pi_) return Status::invalid_argument;
    *dash_ = CBDashpot{};
    dash_->port = d;
    return Status::ok;
  }

  /// Set the dashpot's coefficient c_kg_s (finite, >= 0) and recompute the eliminated Z, G and
  /// Y from the prepared constants (O(interior ports); the bank is not touched). On a string in
  /// a Cluster this is a change of its step constants: make it in the commit hook of
  /// Cluster::stage_string_update, so that the cluster reads the new Z and refreshes the host
  /// row and solver blocks at the same update (ADR-0002 3.7). Made outside the hook, it reaches
  /// the cluster in parts. At once: the string's own step, the dashpot terms' coefficients, and
  /// the effective admittances a step evaluates (contact entries evaluated on demand, an audited
  /// step's prediction error). At the next update that recomputes them, whether or not it commits
  /// the string: its host row (at a commit of any string on that row, refresh_hosts(), a rebuild
  /// of every block), and its entries in the junction factor and the contact matrices (at
  /// refresh_hosts(), and at any update that refactors the junctions, which a junction on a
  /// committed string's port or on a changed block causes anywhere in the cluster, or refreshes a
  /// contact's entries). Only at the string's next commit or prepare(): whether the terms run (an
  /// engagement or a lift; Cluster's StringSlot::dash_port). Until then the parts can disagree.
  /// A sub-stepped string (Cluster::add_substep_string) is the exception: its group's fast cluster
  /// reads its dashpot only from the group's committed record (SubstepString::dash: the terms'
  /// coefficients, the Y' of its admittance entries, the G' of its reaction), which takes c at the
  /// string's own commit or prepare() (the host cluster's: the fast cluster's own refuse), so a
  /// change made outside the hook reaches nothing of the step before then, whatever else commits.
  /// invalid_argument, changing nothing, without a dashpot port or for a bad c; not_ready unless the
  /// bank is prepared.
  Status set_dashpot(double c_kg_s) noexcept PM_NONBLOCKING {
    if (dash_->port < 0 || !(c_kg_s >= 0.0) || !std::isfinite(c_kg_s)) return Status::invalid_argument;
    if (!bank_.prepared()) return Status::not_ready;
    dash_->c = c_kg_s;
    eliminate_dashpot();
    return Status::ok;
  }

  [[nodiscard]] int dashpot_port() const noexcept { return dash_->port; }
  /// The dashpot's coefficient c [kg/s] and its gain g = (c/2) / (1 + c Y_dd / 2).
  [[nodiscard]] double dashpot() const noexcept { return dash_->c; }
  [[nodiscard]] double dashpot_gain() const noexcept { return dash_->g; }
  /// A dashpot with c > 0: the per-step terms run (they are skipped while c = 0).
  [[nodiscard]] bool dashpot_engaged() const noexcept { return dash_->port >= 0 && dash_->c > 0.0; }
  /// The dashpot's state of the current step (its start flow f0 and s = f_d + ftilde_d).
  [[nodiscard]] const CBDashpot& dashpot_state() const noexcept { return *dash_; }

  /// Interior admittance of the hybrid relation, Y_ij' = Y0_ij - g Y0_id Y0_dj with the dashpot
  /// engaged, the bank's Y0_ij otherwise (i, j interior ports other than the dashpot's). A Cluster's
  /// admittance entries read it, except on a sub-stepped group's fast cluster, which forms them
  /// from the group's committed record instead (Cluster::string_y).
  [[nodiscard]] double Y(int i, int j) const noexcept {
    const double y = bank_.Y0(i, j);
    if (!(dash_->g > 0.0)) return y;
    return fmadd(-dash_->g * bank_.Y0(i, dash_->port), bank_.Y0(dash_->port, j), y);
  }

  // ---------------------------------------------------------------- per-step arithmetic
  // Shared with StringLayout's run kernels, so both paths compute these bit for bit alike.

  /// The free hybrid terms of a step (ADR-0001 3.3), from the bank's port rows after its free
  /// pass (pi interior ports, beta at index pi): v_b_now, R0 and ftilde[0..pi).
  static void hybrid_terms(CBBoundary& bd, int pi, const double* psi, const double* ext,
                           const double* flow_free, const double* flow_now,
                           double* ftilde) noexcept PM_NONBLOCKING {
    bd.v_b_now = bd.v_b;
    double ext_psi = 0.0;
    for (int i = 0; i < pi; ++i) {
      ext_psi = fmadd(psi[i], ext[i], ext_psi);
      ftilde[i] = fmadd(psi[i], bd.v_b, flow_free[i]);
    }
    bd.R0 =
        fmadd(bd.k_bb, fmadd(0.5 * bd.T, bd.v_b, bd.u_b), (flow_free[pi] - flow_now[pi]) / bd.T) - ext_psi;
  }

  /// The beta port's effort for a boundary velocity change delta: minus the mean boundary
  /// acceleration.
  static double beta_effort(const CBBoundary& bd, double delta) noexcept PM_NONBLOCKING {
    return -delta / bd.T;
  }

  /// Rbar = Z delta + R0 + sum_i G_i e_i (interior efforts nullable).
  static double reaction_of(const CBBoundary& bd, int pi, const double* G, const double* interior_efforts,
                            double delta) noexcept PM_NONBLOCKING {
    double r = fmadd(bd.Z, delta, bd.R0);
    if (interior_efforts != nullptr)
      for (int i = 0; i < pi; ++i) r = fmadd(G[i], interior_efforts[i], r);
    return r;
  }

  /// The dashpot's free terms on its port d (0 <= d < pi), after hybrid_terms (engaged
  /// dashpots only): f0 = f_d, s = f0 + ftilde_d, R0' = R0 - g G_d s and ftilde_i' = ftilde_i -
  /// g Y_di s for i != d. flow_now_d is the bank's start flow at d and y_d the bank's Y0 row d.
  static void dashpot_free(CBBoundary& bd, CBDashpot& dp, int d, int pi, const double* psi, const double* y_d,
                           double flow_now_d, double* ftilde) noexcept PM_NONBLOCKING {
    dp.f0 = fmadd(psi[d], bd.v_b_now, flow_now_d);
    dp.s = dp.f0 + ftilde[d];
    const double gs = dp.g * dp.s;
    bd.R0 = fmadd(-gs, dp.G_d, bd.R0);
    for (int i = 0; i < pi; ++i)
      if (i != d) ftilde[i] = fmadd(-gs, y_d[i], ftilde[i]);
  }

  /// The effort of the dashpot on port d for the solved interior efforts e_int (the other
  /// ports'; e_int[d] is not read) and the boundary velocity change delta: e_d = -g (s +
  /// sum_{j != d} Y_dj e_j - G_d delta).
  static double dashpot_effort(const CBDashpot& dp, int d, int pi, const double* y_d, const double* e_int,
                               double delta) noexcept PM_NONBLOCKING {
    double a = fmadd(-dp.G_d, delta, dp.s);
    if (e_int != nullptr)
      for (int j = 0; j < pi; ++j)
        if (j != d) a = fmadd(y_d[j], e_int[j], a);
    return -dp.g * a;
  }

  /// The dashpot's dissipation over the step, T c fbar_d^2 >= 0, with fbar_d from its start
  /// flow and the end flow f1 (constraint mode included).
  static double dashpot_dissipation(const CBDashpot& dp, double step_s, double f1) noexcept PM_NONBLOCKING {
    const double fbar = 0.5 * (dp.f0 + f1);
    return step_s * dp.c * fbar * fbar;
  }

  /// Move the boundary to its end-of-step velocity (trapezoidal displacement).
  static void advance(CBBoundary& bd, double vb_end) noexcept PM_NONBLOCKING {
    bd.u_b = fmadd(0.5 * bd.T, bd.v_b + vb_end, bd.u_b);
    bd.v_b = vb_end;
  }

  // ---------------------------------------------------------------- per sample

  /// After bank().free_pass(ext): free hybrid terms R0 and ftilde for this step (with an
  /// engaged dashpot's terms: dashpot_free).
  void hybrid_free() noexcept PM_NONBLOCKING {
    hybrid_free_with(dashpot_engaged() ? dash_->port : -1, dash_);
  }

  /// Apply solved interior efforts (pi_ values, nullable; an engaged dashpot's port is not read:
  /// its effort comes from dashpot_effort) and the boundary velocity change delta; advances the
  /// modes and the boundary state.
  template <bool Audit = false>
  void apply(const double* interior_efforts, double delta) noexcept PM_NONBLOCKING {
    if (dashpot_engaged()) {
      double e[ModalBank<T>::kMaxPorts];
      for (int i = 0; i < pi_; ++i) e[i] = interior_efforts != nullptr ? interior_efforts[i] : 0.0;
      const int d = dash_->port;
      e[d] = dashpot_effort(*dash_, d, pi_, bank_.Y0_row(d), e, delta);
      apply_modes<Audit>(e, delta);
    } else {
      apply_modes<Audit>(interior_efforts, delta);
    }
    advance_boundary(bd_->v_b + delta);
  }

  /// First half of apply(): drive the fixed-interface modes (beta effort -delta / T) with the
  /// interior efforts as given (a dashpot's included).
  template <bool Audit = false>
  void apply_modes(const double* interior_efforts, double delta) noexcept PM_NONBLOCKING {
    double e[ModalBank<T>::kMaxPorts];
    for (int i = 0; i < pi_; ++i) e[i] = interior_efforts != nullptr ? interior_efforts[i] : 0.0;
    e[pi_] = beta_effort(*bd_, delta);
    bank_.template apply<Audit>(e);
  }

  /// Second half: move the boundary to its end-of-step velocity. A cluster passes the
  /// host port's actual velocity (times the attachment weight) rather than v_b + delta,
  /// so the string's copy of the boundary state cannot drift from the host by rounding.
  void advance_boundary(double vb_end) noexcept PM_NONBLOCKING { advance(*bd_, vb_end); }

  /// Force from the host on the boundary over the step, for the solved efforts and delta.
  [[nodiscard]] double reaction(const double* interior_efforts, double delta) const noexcept PM_NONBLOCKING {
    return reaction_of(*bd_, pi_, G_.data(), interior_efforts, delta);
  }

  // ---------------------------------------------------------------- queries

  [[nodiscard]] double Z() const noexcept { return bd_->Z; }
  [[nodiscard]] double R0() const noexcept { return bd_->R0; }
  [[nodiscard]] double G(int i) const noexcept { return G_[static_cast<std::size_t>(i)]; }
  [[nodiscard]] double ftilde(int i) const noexcept { return ftilde_[static_cast<std::size_t>(i)]; }
  /// Discrete boundary residual mass M_bb - Y_bb / T [kg] (what Z uses).
  [[nodiscard]] double residual_mass() const noexcept { return bd_->residual_mass; }
  /// Schur complement of the Craig-Bampton mass matrix, M_bb - sum_n M_qb,n^2 / m_n [kg]:
  /// the mass the truncated modes leave at the boundary. Positive iff M is positive definite.
  [[nodiscard]] double schur_mass() const noexcept { return bd_->schur_mass; }
  [[nodiscard]] double boundary_mass() const noexcept { return bd_->m_bb; }
  [[nodiscard]] double boundary_stiffness() const noexcept { return bd_->k_bb; }
  [[nodiscard]] double u_b() const noexcept { return bd_->u_b; }
  [[nodiscard]] double v_b() const noexcept { return bd_->v_b; }
  [[nodiscard]] double v_b_start() const noexcept { return bd_->v_b_now; }

  /// Interior port flow including the constraint mode, start and end of the step.
  [[nodiscard]] double flow_now(int i) const noexcept {
    return fmadd(psi(i), bd_->v_b_now, bank_.flow_now(i));
  }
  [[nodiscard]] double flow_end(int i) const noexcept { return fmadd(psi(i), bd_->v_b, bank_.flow_end(i)); }

  /// H = 1/2 vhat^T M vhat + 1/2 qhat^T K qhat (ADR-0001 3.2).
  [[nodiscard]] double energy() const noexcept PM_NONBLOCKING {
    const CBBoundary& bd = *bd_;
    const double coupling = bank_.flow_end(beta_port());  // sum_n M_qb,n v_n
    return fmadd(0.5 * bd.k_bb * bd.u_b, bd.u_b,
                 fmadd(0.5 * bd.m_bb * bd.v_b, bd.v_b, fmadd(bd.v_b, coupling, bank_.energy())));
  }

  /// Set the boundary displacement u_b [m] and velocity v_b [m/s]. On an attached string
  /// they must equal w times the host port's displacement and velocity (ADR-0001 3.4);
  /// Cluster::sync_boundaries() sets them that way.
  void set_boundary_state(double displacement_m, double velocity_mps) noexcept PM_NONBLOCKING {
    bd_->u_b = displacement_m;
    bd_->v_b = velocity_mps;
    bd_->v_b_now = velocity_mps;
  }
  /// Boundary at rest (u_b = v_b = 0). On a string attached to a moving host, follow it
  /// with Cluster::sync_boundaries().
  void reset_boundary() noexcept PM_NONBLOCKING { set_boundary_state(0.0, 0.0); }

 private:
  // The Cluster keeps each string's record and G row at hand for its per-sample loops.
  template <class U>
  friend class Cluster;

  /// hybrid_free with the free terms of the dashpot record dp on port d, or none for d = -1 (dp
  /// is then not read): the string's own step passes its engaged dashpot's port and its record, a
  /// Cluster the port its view of the dashpot holds and the record of its DashSlot (Cluster's
  /// StringSlot::dash_port; header comment): the string's own record, except on a sub-stepped
  /// group's fast cluster, whose dashpot terms run on the group's committed record of it
  /// (SubstepString::dash, substep.hpp).
  void hybrid_free_with(int d, CBDashpot* dp) noexcept PM_NONBLOCKING {
    hybrid_terms(*bd_, pi_, psi_.data(), bank_.external_effort_row().data(), bank_.flow_free_row().data(),
                 bank_.flow_now_row().data(), ftilde_.data());
    if (d >= 0)
      dashpot_free(*bd_, *dp, d, pi_, psi_.data(), bank_.Y0_row(d), bank_.flow_now(d), ftilde_.data());
  }

  /// Z and G of the hybrid relation from the prepared constants (prepare(), set_dashpot): the
  /// raw Z = (M_bb - Y_bb / T) / T + K_bb T / 4 and G_i = Y_beta,i / T - psi_i, then with a
  /// dashpot port the elimination of the header comment (g = 0 and G_d' = 0 while c = 0).
  void eliminate_dashpot() noexcept PM_NONBLOCKING {
    CBBoundary& bd = *bd_;
    const int b = beta_port();
    const double z = fmadd(0.25 * bd.k_bb, bd.T, bd.residual_mass / bd.T);
    for (int i = 0; i < pi_; ++i) G_[static_cast<std::size_t>(i)] = bank_.Y0(b, i) / bd.T - psi(i);
    bd.Z = z;
    const int d = dash_->port;
    if (d < 0) return;
    const auto du = static_cast<std::size_t>(d);
    dash_->G_d = G_[du];
    G_[du] = 0.0;
    if (!(dash_->c > 0.0)) {
      dash_->g = 0.0;
      return;
    }
    const double hc = 0.5 * dash_->c;
    dash_->g = hc / fmadd(hc, bank_.Y0(d, d), 1.0);
    const double gG = dash_->g * dash_->G_d;
    bd.Z = fmadd(gG, dash_->G_d, z);
    for (int i = 0; i < pi_; ++i)
      if (i != d)
        G_[static_cast<std::size_t>(i)] = fmadd(-gG, bank_.Y0(d, i), G_[static_cast<std::size_t>(i)]);
  }

  /// Back to the string's own (zeroed) record, with nothing carved: the start of every init.
  void reset_storage() noexcept {
    initialized_ = false;
    own_dash_ = CBDashpot{};
    dash_ = &own_dash_;
    pi_ = 0;
    psi_ = {};
    G_ = {};
    ftilde_ = {};
    own_ = CBBoundary{};
    bd_ = &own_;
    layout_ = nullptr;
    segment_ = -1;
  }

  /// The last step of both inits, once the bank and the interior arrays are in place: the
  /// boundary constants zeroed, the step set and the boundary at rest; no dashpot.
  void finish_init(int interior_ports, double fs_hz) noexcept {
    *bd_ = CBBoundary{};
    bd_->T = 1.0 / fs_hz;
    *dash_ = CBDashpot{};
    pi_ = interior_ports;  // initialized from here on
    initialized_ = true;
  }

  ModalBank<T> bank_;
  bool initialized_ = false;
  int pi_ = 0;
  CBBoundary own_;
  CBBoundary* bd_ = &own_;  ///< own_, or the record of a StringLayout segment
  StringLayout<T>* layout_ = nullptr;
  int segment_ = -1;
  std::span<double> psi_, G_, ftilde_;
  CBDashpot own_dash_;
  /// own_dash_, or the dashpot record of a StringLayout segment (contiguous, so that a run's
  /// dashpot terms read neighbouring records instead of every string object).
  CBDashpot* dash_ = &own_dash_;
};

}  // namespace pm
