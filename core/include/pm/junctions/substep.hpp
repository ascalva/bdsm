#pragma once
// Sub-stepped components (ADR-0002 section 6; ADR-0001 section 1, "Sub-stepped components").
//
// A key whose hammer contact is under-resolved at the host rate advances its hammer, the
// fixed-interface modes of its strings and its contacts in K equal sub-steps tau = T / K per
// host step, while each string's boundary (u_b, v_b) stays at the host rate on its host row.
//
// The fast side is a Cluster of its own at K fs (the group's "fast cluster"): the hammer bank,
// the strings as unattached Craig-Bampton strings whose boundary flow is held at the current
// host step's mean flow vhat (CBBoundary::v_b; Cluster's unattached strings keep their v_b, so
// the interior port flows are sum_n w_in v_n + psi_i vhat and the beta port carries no effort),
// and the contacts, solved by ADR-0001 5.4 at step tau with the key's own Schur complement
// (the fast cluster's: hammer and string driving-point admittances only). At each host node
// the modes take the impulse v_n <- v_n - c_n (vhat - vhat_prev), c_n = M_qb,n / m_n.
//
// The slow side is a host-rate CBBoundary per string (SubstepString::slow) on the host
// cluster's row, through a sub-stepped string slot (Cluster::add_substep_string). With
// S = M_bb - sum_n m_n c_n^2 and the beta flow X = sum_n M_qb,n v_n, the boundary obeys
//   Rbar = S delta / T + K_bb (u_b + T/2 v_b + T/4 delta) + (X_end - X_jumped) / T - sum_i psi_i <e_i>
// which is ADR-0002 6.2's slow equation with -<F_B> - sum_i kappa_i <e_i> written through the
// modes' momentum balance. With the contact forces frozen it is affine in vhat = v_b + delta/2:
// the host sees Rbar = Z^(K) delta + R0^(K) with
//   Z^(K) = S / T + K_bb T / 4 + x_r / (2 T),   x_r = sum_n m_n c_n^2 (1 - [A_n^K]_vv) = -T Gamma,
//   R0^(K) = K_bb (u_b + T/2 v_b) + X / T - E + (x_r / T)(v_b - vhat_run)
// for a run held at vhat_run with beta-flow change X and E = sum_i psi_i <e_i> (ADR-0002 6.4).
//
// The tables below (per mode: A_n^K, the idle functional, the K-step response to a unit jump;
// per interior port: the displacement response after each sub-step, the end-rate response and
// the bound W_i = sqrt(sum_n w_in^2 / m_n) of the "can close within the step" predicate; the
// audit's dissipation weights) are control-rate constants, computed in double by the host
// cluster's prepare() from the fast strings' stored coefficients. The host cluster runs the
// step (cluster_substep.hpp): the idle path, the passes, the superposition and the audit.
//
// A physical damper (ADR-0002 Q3, a dashpot on an interior port d of a fast string: cb_string.hpp)
// is an interior effort of the component, e_d = -c fbar_d with fbar_d = psi_d vhat + sum_n w_dn
// vbar_n in each sub-step, which the slow equation's -sum_i psi_i <e_i> already holds. The fast
// side steps it as any cluster steps a string's dashpot: e_d = -g (s + sum_{j != d} Y_dj e_j),
// g = (c/2) / (1 + c Y_dd / 2) at tau, with s = 2 psi_d vhat + a . x, a_n = w_dn (A_vq, 1 + A_vv)
// and the one-sub-step map A_n (mode_step_map). The fast cluster runs it on the group's committed
// record of the dashpot (SubstepString::dash), which takes the string's c only at its commits (the
// host cluster's stage_string_update or update_string_impedances) and the host's prepare(), as the
// tables below do; the fast cluster's admittance entries (its contact matrices) and the fast
// string's G' (its reaction) come from that record too, so a c set outside the commit hook reaches
// nothing of the step before the string's own commit, another string's commit included. The fast
// cluster's own prepare() and update service refuse (Cluster::add_substep_group): run there, they
// would point the string's step back at its own record. With beta_n = w_dn y0_n (h, 1) the K
// sub-steps of an idle step are
//   x_K = A^K x_jumped + sum_j U_j e_j,   U_j = A^(K-1-j) beta,
//   e_j = -g (2 psi_d vhat + p_j + sum_{i<j} ell_(j-1-i) e_i),   p_j = Phi_j . x_jumped,
// Phi_j = (A^T)^j a, ell_m = a . A^m beta: the collapsed map plus a rank-K correction through the
// K efforts. The hybrid relation keeps its form with x_r the coupled K-step unit response's,
//   x_r = sum_n m_n c_n^2 (1 - [A_n^K]_vv) + sum_j (kappa_j - tau psi_d) e_r,j,
// kappa_j = (0, m c) . U_j and e_r the unit response's efforts (the jump and 2 psi_d held in each
// s), so Z^(K) >= S / T + K_bb T / 4 still (the energy argument holds for any passive interior
// element). Phi, U, ell and kappa do not depend on c (prepare()); e_r, x_r, Z^(K) and the
// predicate's dashpot term are recomputed at each commit (O(K^2)); the active path's tables (the
// response per mode, Y, R and the audit's weights, O(N K)) at the first run after it. Without an
// engaged dashpot (no port, or c = 0) every table is the per-mode one above, bit for bit.
//
// Between host steps (cluster_substep.hpp has the how):
//   - A fast string's modes are held relative to its held flow vhat (its own boundary record's
//     v_b): v_n + c_n vhat is the modes' velocity. A state set on its bank directly (set_state,
//     clear()) is that state at the next step, without sync_boundaries(): the group re-reads the
//     state the predicate's energy and the idle path's cached sums come from whenever the bank's
//     edit count moved since the group last looked (ModalBank::edits_: changes through its
//     setters; its step functions and the group's own maps change no count).
//   - sync_boundaries() puts each slow record on its host and moves the held flow by the record's
//     change of v_b, carrying the modes with the boundary as a host-rate string's are; a call with
//     nothing changed changes nothing. Only the group's holder (holder_) moves them: another
//     cluster's call leaves the group alone.
//   - A known effort (external_string_effort on the host or the fast cluster, external_bank_effort
//     on the fast cluster's rigid bodies) acts in every sub-step of the next host step: the group
//     runs its fast side then (the idle map takes no effort), its psi_i e_i enter the slow
//     equation's sum and its work the audit (the runs' plus the superposition's e dv Y_i(K)).
//   - A commit whose hook changes more than c (a retune: the modes, weights, psi, M_bb, K_bb) is
//     found against what the string's tables were built from (the bank's coefficient count, psi and
//     the slow record's constants), and its tables are rebuilt as prepare() builds them.
//   - From the host's prepare() until the host's init(), the group and its fast cluster are the
//     host's: their configuration calls refuse (Cluster::add_substep_group).
//   - The string list is the one the cluster that prepares the group built: a cluster adds the group
//     once (add_substep_group, which empties the list) and attaches each fast string once
//     (add_substep_string); its prepare() refuses a list that is not exactly its strings, each entry
//     made by its own attach (SubstepString::by): another cluster rebuilt it while the group was
//     free (in any order, its own string numbering included), or the group's init() did.
//   - A string's held state is the string's, not its place in the list: its held flow, the
//     predictor's previous flow and its host-rate record (vhat, vhat_prev, vrun and the slow
//     record's u_b, v_b; the rest of an entry is prepare()'s). The group keeps it per fast string
//     (SubstepString::key) from its init() on: an attach of a string an earlier list of the group had
//     takes that list's entry for it, held state and all, in any order and whichever cluster attaches
//     it; a string the group has not had since its init() starts at rest. The prepare() that takes
//     the group puts the records on the host and carries the held flows with them (sync_boundaries),
//     so a host built again with nothing physical changed (its init(), the same parts and strings
//     attached in any order, prepare()) steps on as if it had not been, as a host-rate string does,
//     whose record lives in the string. A string's own state changed meanwhile (set on its bank,
//     or its init() again: at rest) is that state relative to its held flow, as one set while the
//     group is held. The group's init() starts every string at rest. Of its kMaxStrings entries a
//     string new to the group takes one no string has had, else one whose string the fast cluster
//     no longer holds (that held state forgotten); if every entry the list does not use is a string's
//     the fast cluster holds, the attach is refused (the list would need those strings too, more than
//     kMaxStrings entries: it can never be prepared), so that no held state of a string the fast
//     cluster holds is lost. A list holds a string once: an attach of a string it holds under another
//     index (a fast cluster that holds the string twice, or numbered its strings anew) is refused, so
//     each string has one entry.
//
// SubstepGroup only holds data: the caller (a key assembly) builds the fast cluster, carves the
// group from an arena with init(), registers it with Cluster::add_substep_group and attaches its
// strings with Cluster::add_substep_string, before the host cluster's prepare().

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/junctions/contact.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

template <class T>
class Cluster;

/// The homogeneous update of one mode over one step of its bank, in (q, v) order (the
/// delta form of mode_design.hpp with h = T/2: v+ = -c_q q + (1 - h c_q - delta) v,
/// q+ = q + h (v + v+)).
struct ModeMap {
  double qq = 1.0;
  double qv = 0.0;
  double vq = 0.0;
  double vv = 1.0;
};

[[nodiscard]] inline ModeMap mode_step_map(double c_q, double delta, double h) noexcept {
  const double vv = 1.0 - h * c_q - delta;
  return ModeMap{1.0 - h * c_q, h * (1.0 + vv), -c_q, vv};
}
/// a b (apply b first).
[[nodiscard]] inline ModeMap compose(const ModeMap& a, const ModeMap& b) noexcept {
  return ModeMap{fmadd(a.qq, b.qq, a.qv * b.vq), fmadd(a.qq, b.qv, a.qv * b.vv),
                 fmadd(a.vq, b.qq, a.vv * b.vq), fmadd(a.vq, b.qv, a.vv * b.vv)};
}
/// a^k by k products (k >= 0), in double: ADR-0002 6.6 stores A_n^K computed in double.
[[nodiscard]] inline ModeMap mode_map_power(const ModeMap& a, int k) noexcept {
  ModeMap r;
  for (int i = 0; i < k; ++i) r = compose(a, r);
  return r;
}

/// One string of a sub-stepped group: its fast string, its host slot, the slow record, the
/// tables and the step state (see the header comment).
template <class T>
struct SubstepString {
  static constexpr int kMaxPorts = 4;   ///< interior ports a group string may have
  static constexpr int kMaxSteps = 16;  ///< K at most (the selection's reference)

  int fast = -1;   ///< its string index in the fast cluster
  int outer = -1;  ///< its string index in the host cluster
  int modes = 0;
  int ports = 0;           ///< interior ports
  int dport = -1;          ///< the fast string's dashpot port at prepare() (-1: none)
  bool engaged = false;    ///< the dashpot runs: the fast cluster's view at the last commit or prepare()
  bool stale = false;      ///< the active path's tables (rq, rv, rho, qd, Y, R) wait for the next run
  bool cached = false;     ///< xnext and pj hold the next idle relation's sums (an engaged idle commit's)
  CBBoundary slow;         ///< host-rate boundary: T, M_bb, K_bb, S, Z^(K), R0^(K), u_b, v_b
  double mc2 = 0.0;        ///< sum_n m_n c_n^2 = M_bb - S [kg]
  double xr = 0.0;         ///< x_r = sum_n m_n c_n^2 (1 - [A_n^K]_vv) [kg]; engaged, the coupled one
  double qd = 0.0;         ///< audit: sum_n sum_j tau d_n rbar_n,j^2 (the unit response's dissipation)
  double vhat = 0.0;       ///< held flow of the committed step
  double vhat_prev = 0.0;  ///< ... of the step before (the predictor's extrapolation)
  double vrun = 0.0;       ///< held flow of the current run
  double vjudged = 0.0;    ///< the flow the run was last judged at (the latest host solve's vhat)
  double e_rel = 0.0;      ///< modal energy sum_n (m v^2 + k q^2) / 2 at the last node (predicate)
  double flowb0 = 0.0;     ///< beta flow just after the run's jump
  double eacc = 0.0;   ///< the run's sum over sub-steps of sum_i psi_i e_i (an engaged idle step: psi_d's)
  double drun = 0.0;   ///< audit: the run's modal dissipation
  double cross = 0.0;  ///< audit: sum_n sum_j rho_n,j vbar_n,j of the run
  double W[kMaxPorts] = {};                 ///< sqrt(sum_n w_in^2 / m_n) per interior port
  double R[kMaxPorts] = {};                 ///< end-of-step port flow per unit jump
  double Y[kMaxPorts][kMaxSteps + 1] = {};  ///< port displacement after j sub-steps per unit jump
  // Per mode (spans into the group's arena):
  std::span<double> c, aqq, aqv, avq, avv;  ///< c_n and A_n^K
  std::span<double> fa, fb;                 ///< idle beta-flow change: sum_n fa_n v_n + fb_n q_n
  std::span<double> rq, rv;                 ///< K-step response to a unit jump (starts at (0, -c_n))
  std::span<double> rho;                    ///< audit: tau d_n rbar_n,j, K rows of N
  std::span<double> vscr;                   ///< audit: velocities before a sub-step
  std::span<T> q0, v0;                      ///< the start-of-step snapshot

  // A dashpot on the fast string (header comment; its flags with the indices above, which every
  // pass reads). Without one (dport -1) none of this is read.
  /// The committed record: the string's port, c, g and G_d at its last commit or prepare(), and the
  /// fast side's step terms (f0, s). The fast cluster's dashpot terms run on it (its DashSlot).
  CBDashpot dash;
  double psid = 0.0;           ///< psi_d
  double ydd = 0.0;            ///< Y0(d, d) of the fast bank (at tau)
  double xr0 = 0.0;            ///< x_r without the dashpot (the per-mode formula)
  double dterm = 0.0;          ///< the predicate's sqrt(T c / 2) |psi_d| (0 unless engaged)
  double xnext = 0.0;          ///< sum_n fa_n v_n + fb_n q_n at the last node (cached)
  double ddrun = 0.0;          ///< audit: the run's dashpot dissipation
  double dcross = 0.0;         ///< audit: tau c sum_j fbar_run,j rbd_j
  double ell[kMaxSteps] = {};  ///< a . A^m beta
  double pij[kMaxSteps] = {};  ///< Phi_j . (0, -c): p_j's change per unit jump
  double ku[kMaxSteps] = {};   ///< kappa_j = (0, m c) . U_j: the beta-flow change per unit e_j
  double er[kMaxSteps] = {};   ///< the unit response's efforts (the committed c's)
  double rbd[kMaxSteps] = {};  ///< the unit response's mean flow at d per sub-step
  double pj[kMaxSteps] = {};   ///< p_j = Phi_j . x at the last node (cached)
  std::span<double> phq, phv;  ///< Phi_j per mode, K rows of N (a string with a dashpot port)
  std::span<double> uq, uv;    ///< U_j per mode, K rows of N
  /// The record's G' row (CBString's elimination with its port and g; G_d' = 0 at its port): the
  /// fast string's reaction reads it (the fast cluster's StringSlot::G). G0 is the row without the
  /// dashpot, Y_beta,i / tau - psi_i (prepare()). Last, after the fields every step reads.
  double G[kMaxPorts] = {};
  double G0[kMaxPorts] = {};
  // What the group last saw of its fast string (cluster_substep.hpp), after the fields above: the
  // bank's edit count at prepare() or the group's last look (a state set on the bank since then is
  // taken at the next step's start: Cluster::substep_look), and what the tables were built from,
  // the bank's coefficient count and psi (M_bb and K_bb: the slow record's), which each commit
  // compares with the string's (a retune rebuilds them: Cluster::substep_retune).
  std::uint32_t edits = 0;
  std::uint32_t coeffs = 0;
  double psi[kMaxPorts] = {};
  /// The known efforts on its interior ports for the current host step (Cluster's
  /// external_string_effort, on the host or the fast cluster), which every sub-step takes; read
  /// only while the group's SubstepGroup::ext_ is set.
  double ext[kMaxPorts] = {};
  // Whose entry it is (configuration only, after every field a step reads): the cluster whose
  // add_substep_string made it, which alone prepares a list holding it (Cluster::substep_check),
  // and its fast string, whose held state it carries to the string's next attach (header comment).
  const Cluster<T>* by = nullptr;
  const CBString<T>* key = nullptr;
};

/// One contact of a group's fast cluster: its run (force per sub-step, node compressions),
/// the previous run's forces (warm starts) and the start-of-step snapshot.
struct SubstepContact {
  static constexpr int kMaxSteps = SubstepString<double>::kMaxSteps;
  static constexpr int kMaxTerms = 4;
  double F[kMaxSteps] = {};
  double d[kMaxSteps + 1] = {};  ///< node compressions of the run's actual motion (the audit's)
  /// Each sub-step's start and its end as the fast solve predicted it, in double: the motion
  /// the joint tolerance is judged at (ADR-0001 5.4), free of a float bank's rounding.
  double xs[kMaxSteps] = {};
  double xe[kMaxSteps] = {};
  // Telemetry of the committed step (ADR-0002 6.8): the step-mean force and the sub-steps in
  // contact (a nonzero force).
  double mean_force = 0.0;
  int on_substeps = 0;
  // Snapshot of the fast cluster's contact slot.
  double d0 = 0.0;
  double F_prev = 0.0;
  double F_prev2 = 0.0;
  // String terms of its row: group string, interior port, coefficient.
  int n_str = 0;
  int str[kMaxTerms] = {};
  int port[kMaxTerms] = {};
  double coeff[kMaxTerms] = {};
  // The "can close within the step" bound (Cluster::substep_can_close) per string term: |coeff| W_i
  // and |coeff| W_i sqrt(sum m c^2) of its string and port, and coeff psi_i (control-rate constants);
  // and the step's part of the bound that does not depend on the held flow (substep_begin).
  double w_abs[kMaxTerms] = {};
  double w_jump[kMaxTerms] = {};
  double c_psi[kMaxTerms] = {};
  double rate0 = 0.0;
};

/// Tests' access to a group's string entries (defined by tests only: the configuration fuzz gives a
/// twin built fresh the held state of the group it copies).
struct SubstepTestAccess;

template <class T>
class SubstepGroup {
 public:
  static constexpr int kMaxSubsteps = SubstepString<T>::kMaxSteps;
  static constexpr int kMaxStrings = 6;   ///< unison 3, two polarizations
  static constexpr int kMaxContacts = 3;  ///< one per unison string
  static constexpr int kMaxBanks = 2;     ///< rigid bodies on the fast side (a hammer)
  /// P_max (ADR-0002 6.5, 6.10): runs of the fast side per host step at most, and host solves of a
  /// step with runs (Cluster::substep_passes).
  static constexpr int kMaxPasses = 4;

  SubstepGroup() noexcept = default;
  SubstepGroup(const SubstepGroup&) = delete;
  SubstepGroup& operator=(const SubstepGroup&) = delete;

  /// Arena bytes init() needs for `total_modes` modes over the group's strings at K sub-steps, of
  /// which `dashpot_modes` are on strings with a dashpot port (their idle path's tables: 4 K
  /// doubles per mode more); 0 for counts init() refuses.
  static std::size_t required_bytes(int total_modes, int substeps, int dashpot_modes = 0) noexcept {
    if (total_modes < 0 || substeps < 1 || substeps > kMaxSubsteps || dashpot_modes < 0 ||
        dashpot_modes > total_modes)
      return 0;
    const auto n = static_cast<std::size_t>(total_modes);
    const auto k = static_cast<std::size_t>(substeps);
    const auto d = static_cast<std::size_t>(dashpot_modes);
    return Arena::bytes_for<double>(n * (10 + k) + 4 * k * d) + 2 * Arena::bytes_for<T>(n) +
           2 * Arena::kAlign;
  }

  /// Carve the tables for `total_modes` modes (the sum of the fast strings' modes) at
  /// `substeps` = K sub-steps per host step, on the fast cluster `fast` (running at K fs, its
  /// strings unattached, its contacts added); `dashpot_modes` of them on strings with a dashpot
  /// port (a damper: configure_damper). The host cluster's prepare() checks the rest.
  /// invalid_argument for a null fast cluster, K outside [1, kMaxSubsteps] or dashpot_modes
  /// outside [0, total_modes]; out_of_memory. A group a host cluster holds (from the host's
  /// prepare() until the host's init(): Cluster::add_substep_group) refuses, invalid_argument,
  /// changing nothing: the host keeps stepping it. Any other call empties the group's string list
  /// and forgets every string's held state (the strings attached next start at rest: the header
  /// comment), and a failure leaves it not initialized (no fast cluster): a cluster that added it
  /// refuses it then (add_substep_string -1, prepare() invalid_argument). A cluster that had
  /// attached strings of it refuses it after any init() of the group (prepare() invalid_argument:
  /// its strings are no longer the group's list) until its own init() and its strings attached
  /// again (Cluster::add_substep_group).
  Status init(Arena& arena, Cluster<T>* fast, int substeps, int total_modes, int dashpot_modes = 0) noexcept {
    if (holder_ != nullptr) return Status::invalid_argument;
    fast_ = nullptr;
    K_ = 1;
    total_modes_ = n_str_ = n_con_ = 0;
    block_ = {};
    tblock_ = {};
    for (SubstepString<T>& s : str_) s = SubstepString<T>{};
    for (SubstepContact& c : con_) c = SubstepContact{};
    runs_ = max_runs_ = 0;
    active_ = snap_ = accepted_ = failed_ = fallback_ = false;
    explicit_ = contacts_stale_ = ext_ = false;
    engaged_ = 0;
    idle_steps_ = active_steps_ = total_runs_ = failures_ = commits_ = 0;
    if (fast == nullptr || substeps < 1 || substeps > kMaxSubsteps || total_modes < 1 || dashpot_modes < 0 ||
        dashpot_modes > total_modes)
      return Status::invalid_argument;
    const auto n = static_cast<std::size_t>(total_modes);
    const auto k = static_cast<std::size_t>(substeps);
    const auto d = static_cast<std::size_t>(dashpot_modes);
    block_ = arena.alloc<double>(n * (10 + k) + 4 * k * d);
    tblock_ = arena.alloc<T>(2 * n);
    if (arena.failed()) {
      block_ = {};
      tblock_ = {};
      return Status::out_of_memory;
    }
    fast_ = fast;
    K_ = substeps;
    total_modes_ = total_modes;
    return Status::ok;
  }

  [[nodiscard]] bool initialized() const noexcept { return fast_ != nullptr; }
  [[nodiscard]] int substeps() const noexcept { return K_; }
  [[nodiscard]] Cluster<T>* fast() noexcept { return fast_; }
  [[nodiscard]] const Cluster<T>* fast() const noexcept { return fast_; }
  [[nodiscard]] int strings() const noexcept { return n_str_; }
  /// The host cluster that holds the group (from its prepare() until its init():
  /// Cluster::add_substep_group), or nullptr.
  [[nodiscard]] const Cluster<T>* holder() const noexcept { return holder_; }
  [[nodiscard]] const SubstepString<T>& string(int s) const noexcept { return str_[s]; }
  /// The host-rate impedance Z^(K) of group string s [kg/s] (ADR-0002 6.4).
  [[nodiscard]] double impedance(int s) const noexcept { return str_[s].slow.Z; }
  /// Gamma = -x_r / T of group string s [kg/s]: the mean base force per unit change of vhat.
  [[nodiscard]] double gamma(int s) const noexcept { return -str_[s].xr / str_[s].slow.T; }
  /// The last step: fast-side runs (0: the idle path), whether its runs met the joint
  /// tolerance at the committed motion, and whether it counted as a Newton failure.
  [[nodiscard]] int last_runs() const noexcept { return runs_; }
  [[nodiscard]] bool last_active() const noexcept { return active_; }
  [[nodiscard]] bool last_failed() const noexcept { return failed_ || fallback_; }
  /// Totals since init: host steps on the idle path, host steps with runs, runs, and the
  /// steps that counted as Newton failures.
  [[nodiscard]] std::uint64_t idle_steps() const noexcept { return idle_steps_; }
  [[nodiscard]] std::uint64_t active_steps() const noexcept { return active_steps_; }
  [[nodiscard]] std::uint64_t runs() const noexcept { return total_runs_; }
  [[nodiscard]] std::uint64_t failures() const noexcept { return failures_; }
  /// The most runs one host step took.
  [[nodiscard]] int max_runs() const noexcept { return max_runs_; }
  /// Contact c of the fast cluster over the last host step (ADR-0002 6.8's telemetry): its
  /// step-mean force [N] and the sub-steps it was in contact (nonzero force), so a contact's
  /// duration is known to a sub-step.
  [[nodiscard]] double mean_force(int c) const noexcept { return con_[c].mean_force; }
  [[nodiscard]] int contact_substeps(int c) const noexcept { return con_[c].on_substeps; }
  /// Contact c's last run (telemetry and tests): its force per sub-step, its node compressions and
  /// the motion its fast solve predicted, which the acceptance judges superposed onto
  /// string(s).vjudged.
  [[nodiscard]] const SubstepContact& run_contact(int c) const noexcept { return con_[c]; }
  /// Whether group string s's dashpot runs: the fast cluster's view of it, as of the string's last
  /// commit (Cluster::stage_string_update) or prepare() (header comment).
  [[nodiscard]] bool dashpot_engaged(int s) const noexcept { return str_[s].engaged; }
  /// Commits of the group's strings since init: each took its string's dashpot into the step.
  [[nodiscard]] std::uint64_t commits() const noexcept { return commits_; }

  /// Testing aid, the explicit fast-rate reference: with true the group runs its fast side at
  /// every host step, as for a live contact, and commits a last run from the solved flow itself
  /// instead of superposing the K-step response onto it: K explicit sub-steps of the fast cluster
  /// (the dashpot's included) at the committed flow, for every step. Default false.
  void set_explicit_reference(bool on) noexcept { explicit_ = on; }
  [[nodiscard]] bool explicit_reference() const noexcept { return explicit_; }

 private:
  friend class Cluster<T>;
  friend struct SubstepTestAccess;

  Cluster<T>* fast_ = nullptr;
  int K_ = 1;
  int total_modes_ = 0;
  int n_str_ = 0;
  int n_con_ = 0;
  SubstepString<T> str_[kMaxStrings];
  SubstepContact con_[kMaxContacts];
  std::span<double> block_;
  std::span<T> tblock_;
  // Fast banks' snapshot (rigid bodies: one mode each).
  double bank_q0_[kMaxBanks] = {};
  double bank_v0_[kMaxBanks] = {};
  // Fast cluster's counters and clock at the start of the step.
  std::uint64_t fast_failures0_ = 0;
  std::int64_t fast_time0_ = 0;
  int fast_tick0_ = 0;
  // Step state.
  int runs_ = 0;
  bool active_ = false;    // runs this step (live or closable contact)
  bool snap_ = false;      // the snapshot is taken
  bool accepted_ = false;  // the last run met the tolerance at the latest host solve
  bool failed_ = false;    // still missing after P_max runs
  bool fallback_ = false;  // the last run's inner solve missed or fell back
  bool explicit_ = false;  // set_explicit_reference
  bool ext_ = false;       // known efforts this step (SubstepString::ext, bank_ext_): the fast side runs
  int engaged_ = 0;        // strings whose dashpot runs (SubstepString::engaged): the predicate's term
  // A commit of the current host update changed a committed record's Y' at the hammer port: the
  // fast cluster's contact matrices are rebuilt once, after the update's commits
  // (Cluster::commit_staged).
  bool contacts_stale_ = false;
  // Warm starts for a rerun: the previous run's force per contact and sub-step.
  double warm_[kMaxSubsteps][kMaxContacts] = {};
  // Audit of the last run: the fast banks' dissipation, the fast cluster's gross work and the
  // known efforts' work (ext_).
  double bank_diss_ = 0.0;
  double gross_ = 0.0;
  double extw_ = 0.0;
  // The known efforts on the fast cluster's rigid bodies for the current host step (ext_).
  double bank_ext_[kMaxBanks][ModalBank<T>::kMaxPorts] = {};
  std::uint64_t idle_steps_ = 0;
  std::uint64_t active_steps_ = 0;
  std::uint64_t total_runs_ = 0;
  std::uint64_t failures_ = 0;
  std::uint64_t commits_ = 0;
  int max_runs_ = 0;
  // The host cluster that holds the group, from its prepare() until its init(): init() refuses
  // meanwhile, and so do another cluster's add_substep_group and add_substep_string; only the
  // holder's sync_boundaries() moves the group's records and held flows. The groups a
  // cluster holds form a list through next_held_, in the groups' own memory, so that its init()
  // finds them without reading the arena of its previous init (Cluster::release_groups).
  const Cluster<T>* holder_ = nullptr;
  SubstepGroup* next_held_ = nullptr;
};

}  // namespace pm
