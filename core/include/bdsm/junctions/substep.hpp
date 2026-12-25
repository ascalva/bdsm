#pragma once
// -- Junctions / SubstepGroup: a key whose contact runs K sub-steps per host step, its strings' slow side ---
// OBJECT:    the data of one sub-stepped component (ADR-0002 section 6, built as step A6): a key whose
//            felt contact is too short for the host rate runs its hammer, its strings' fixed-interface
//            modes and its contacts in K equal sub-steps tau = T/K per host step T, in a Cluster of its
//            own at K fs (the fast cluster), while each string's boundary stays at the host rate on
//            its host's row (the slow record). SubstepGroup is the key; SubstepString one of its
//            strings (its slow record, its control-rate tables, its step state); SubstepContact one
//            of its contacts; ModeMap one mode's homogeneous update, which the tables are built from.
// INVARIANT: the host sees each group string through the hybrid relation Rbar = Z^(K) delta + R0^(K),
//            Z^(K) >= S/T + K_bb T/4 > 0, and the reaction it solves with is the string's slow
//            equation at the committed motion (an identity of the scheme; in double, to 1e-12 of the
//            largest reaction); at K = 1 the key is ADR-0001's host-rate step (to 1e-12 relative);
//            between host steps a fast string's modes are held relative to its held flow vhat, so
//            that v_n + c_n vhat is their velocity; a string's held state is the string's, not its
//            place in the list; without an engaged dashpot every table is the per-mode one, bit for
//            bit.
// ENFORCED:  structural (a group's state is private: only its host Cluster, a friend, writes it;
//            clients read it through const accessors); a run-time refusal (unstable) of a slow
//            record with S <= 1e-6 M_bb (prepare(), a retune) or a Z^(K) not positive and finite
//            (prepare(), every commit: Cluster::substep_prepare, Cluster::commit_staged), the bound
//            itself being the overview's argument, not a test; test: test_substep.cpp's
//            "Sub-stepping: Z^(1) is ADR-0001's string impedance", "Sub-stepping: K = 1 renders
//            ADR-0001's step" and "Sub-stepping: the slow equation holds at the committed motion";
//            test_substep_dampers.cpp's "Damped sub-stepping: K = 1 is the host-rate damped key" and
//            "Damped sub-stepping: the slow equation holds at the committed motion";
//            test_substep_contract.cpp's "Sub-stepping contract: a host built again while its key
//            rings steps on as before" and "Sub-stepping contract: a string new to the group starts
//            at rest in a released entry"; property: test_substep_fuzz.cpp's "Sub-stepping
//            configuration fuzz: shared groups, refusals and fresh twins" (the list and held-state
//            rules over random call sequences).
// SEE:       ADR-0002 6.1-6.11 (the scheme, its energy, the hybrid relation, the passes, the idle
//            path, the selection); ADR-0001 1 ("Sub-stepped components"), 3 (Craig-Bampton strings),
//            5.4 (the contact solve); cluster_substep.hpp (the step that runs a group);
//            substep_idle.hpp (the idle passes over the modes); substep_table.hpp (which keys, and
//            their K); cb_string.hpp (CBBoundary, CBDashpot); cluster.hpp (add_substep_group,
//            add_substep_string).
//
// Why sub-step (ADR-0002 6.1). A felt hammer touches its strings for about a millisecond: struck ff
// at 48 kHz, 52 samples at C6 and 23 at C8. Solved at the host rate, a high key's contact force is
// under-resolved and the strike's spectrum aliases: one string of C7 at 48 kHz is 8.2 dB high at
// 8-12 kHz against the same strike at 96 kHz, and over the keyboard 18 keys, F#6 to C8, are off by
// more than 2 dB in some octave band against a render at 4 fs. The whole piano at 96 kHz would cost
// 2.2 times as much on every string, always. So a key whose contact needs it runs the parts the
// contact touches (its hammer, its strings' modes, its contacts and its damper) at K fs, and
// everything else (the board, the other keys, each string's boundary) stays at the host rate
// fs = 1/T.
//
// Which keys, and K (ADR-0002 6.7; substep_table.hpp). Per key and host rate a measured table holds
// e(K), K = 1 to 8: the worst octave band level difference between an ff strike at K and the same
// strike at K = 16 at that host rate, which isolates the contact's error from the board's. A key
// takes the least K with e(K) <= e_tol (1 dB), fixed per plan. The generated table follows the
// piano's data. In December 2026 it held 31 to 48 keys at 48 kHz, from the middle of the keyboard up, most of
// them at K = 2 (their worst band 1 to 3 dB off at the host rate) and those of the top octave at K = 3 to 6,
// and 8 to 10 keys at 96 kHz. K = 16 is the table's reference, so a group takes K up to kMaxSteps = 16. K = 1
// is legal too: ADR-0001's step in other variables, which the tests compare against.
//
// The split (ADR-0002 6.2). The fast side is the group's fast cluster, an ordinary Cluster at K fs:
// the hammer (a rigid body: one mode with no stiffness and no damping), the strings as unattached
// Craig-Bampton strings (cb_string.hpp: fixed-interface modes (q_n, v_n) and a boundary port beta),
// and the felt contacts, which ADR-0001 5.4's solver runs unchanged at step tau with the key's own
// admittances (hammer and string driving points only). The slow side is one boundary record per
// string (SubstepString::slow), on the host cluster's row through a sub-stepped string slot
// (Cluster::add_substep_string): the string's boundary displacement and velocity (u_b, v_b) move
// with the bridge at the host rate, v_b = w f_h at every host node (ADR-0001 3.4). No state is
// added, so no parasitic interface mode can appear.
//
// The held flow and the node jump. Inside a host step the fast side sees one boundary velocity, the
// host step's mean, held over all K sub-steps (no unit delay):
//
//   vhat = v_b + delta / 2,        delta = v_b+ - v_b, the boundary's velocity change over the step
//
// It is the fast string's own boundary record's v_b (CBBoundary::v_b), so the fast cluster steps the
// string as any unattached string, which keeps its v_b: an interior port's flow is f_i =
// sum_n w_in v_n + psi_i vhat, and the beta port carries no effort. At each host node vhat changes
// to the new step's, and the modes take the impulse
//
//   v_n <- v_n - c_n (vhat_new - vhat_old),        c_n = M_qb,n / m_n
//
// which keeps v_n + c_n vhat continuous: the velocity that carries the mode's kinetic energy,
// m_n (v_n + c_n vhat)^2 / 2. So the jump moves no energy. Between host steps the modes stay held
// relative to the last step's vhat (SubstepString::vhat).
//
//   m_n       mode n's modal mass [kg]
//   M_qb,n    mode n's inertial coupling to the boundary [kg]: the beta port's weight; c_n is
//             dimensionless
//   w_in      mode n's shape at interior port i (a hammer, a damper or a pickup point)
//   psi_i     the constraint mode's shape at port i (x_i / L for a string)
//   M_bb      the constraint mode's mass [kg]; K_bb its static stiffness [N/m] (tension / length)
//
// The slow equation (ADR-0002 6.2). With S = M_bb - sum_n m_n c_n^2 > 0, the boundary mass the
// modes leave [kg], and X = sum_n M_qb,n v_n, the beta port's flow (a momentum [kg m/s]), the
// boundary obeys over the host step
//
//   Rbar = S delta / T + K_bb (u_b + T/2 v_b + T/4 delta) + (X_end - X_jumped) / T - sum_i psi_i <e_i>
//
// with Rbar the host's force on the string's end [N] (the host takes -w Rbar), X_jumped the beta
// flow just after the node jump, X_end after the K sub-steps, and <e_i> the host-step mean of
// interior port i's sub-step efforts [N] (contact forces, a dashpot's, known efforts). It is
// ADR-0002 6.2's slow equation, whose -<F_B> - sum_i kappa_i <e_i> (the modes' base force, and the
// constraint mode's lever arms kappa_i = psi_i - sum_n c_n w_in) is written here through the modes'
// momentum balance: c_n times each mode's update, summed over the modes and the K sub-steps, gives
// X_end - X_jumped = T (-<F_B> + sum_i sum_n c_n w_in <e_i>). So the code needs the beta flow before
// and after, not F_B.
//
// The hybrid relation (ADR-0002 6.4). With the contact forces frozen the K sub-steps are linear in
// vhat, so the slow equation is affine in delta, and the host eliminates the string as it does any
// Craig-Bampton string (ADR-0001 3.4):
//
//   Rbar   = Z^(K) delta + R0^(K)
//   Z^(K)  = S / T + K_bb T / 4 + x_r / (2 T)                                       [kg/s]
//   R0^(K) = K_bb (u_b + T/2 v_b) + X / T - E + (x_r / T) (v_b - vhat_run)          [N]
//   x_r    = sum_n m_n c_n^2 (1 - [A_n^K]_vv) = -T Gamma                            [kg]
//
// for a run of the K sub-steps held at vhat_run whose beta-flow change X_end - X_jumped was X, with
// E = sum_i psi_i <e_i>. A_n is mode n's homogeneous 2 x 2 update over one sub-step (ModeMap, from
// mode_step_map), and x_r is the change of X_end - X_jumped per unit change of vhat: the jump lowers
// X_jumped by sum m c^2 per unit, and the sub-steps carry [A_n^K]_vv of each mode's share to the end
// (Gamma, -x_r / T, is ADR-0002's mean base force per unit change of vhat). |[A_n^K]_vv| <= 1 (from
// (0, v) the mapped energy cannot grow), so x_r >= 0 and Z^(K) >= S/T + K_bb T/4 > 0. At K = 1, Z^(1)
// is ADR-0001 3.3's Z_s, and the step is ADR-0001's.
//
// One host step, in brief (cluster_substep.hpp has it in full). While no contact of the key is live
// or can close within the step, the K sub-steps are, mode by mode, A_n^K applied to the jumped state:
// the idle path, about 7 multiply-adds per mode and host step for the map, the jump and the relation
// (ADR-0002 6.6's op count; a host-rate string with hammer and beta ports takes about 11). Otherwise
// the fast cluster runs its K sub-steps at a predicted vhat (a run), the host is solved with the
// run's contact forces frozen in R0^(K), and the run's state is superposed onto the solved vhat; a
// run whose contact laws miss their tolerance at the superposed motion runs again from the solved
// flow, up to P_max = kMaxPasses runs. But a key whose contacts and damper all keep their touches (the
// piano's: "A lever per sub-step" below) runs once: its forces are the same at every vhat.
//
// Energy at host nodes (ADR-0002 6.2, 6.3). Per string the component stores
//
//   H_s = sum_n (m_n (v_n + c_n vhat)^2 + k_n q_n^2) / 2 + S v_b^2 / 2 + K_bb u_b^2 / 2
//
// (k_n = m_n Omega_n^2, the mapped stiffness, as ModalBank's energy has it), and the key adds its
// hammer's kinetic energy and its felts' potentials V(d). Over a host step H_s+ - H_s = W_c - D +
// T Rbar vbar_b + T (vbar_b - vhat) (<F_B> + sum_i kappa_i <e_i>), with W_c the contact work and D
// the dissipation: exact if and only if vhat = vbar_b, the boundary's step-mean flow. So a step is
// always committed at the boundary's step-mean flow as the host moved it (cluster_substep.hpp,
// substep_commit): a run held at any other flow is superposed onto it, never committed as it ran.
// Then T Rbar vbar_b cancels the host's -T w Rbar fbar_h: the attachment is lossless.
//
// The tables, per string, are control-rate constants: the host's prepare() computes them in double
// from the fast string's stored coefficients, and a commit that changed those constants rebuilds them
// as prepare() builds them. Per mode: c_n, A_n^K, the idle relation's functional (fa, fb: X =
// sum_n fa_n v_n + fb_n q_n over K free sub-steps), and the K-step response to a unit change of vhat
// (rq, rv); per interior port: the response's displacement after each sub-step (Y) and its end flow
// (R), and the predicate's bound W_i = sqrt(sum_n w_in^2 / m_n); per string: sum m c^2, x_r and the
// slow record's constants; and the audit's weights (rho, qd). A key that may be quiet has the idle path's
// tables a second time, in blocks laid out as its short pass reads them, and once for two strings that have
// the same (substep_quiet.hpp, cluster_quiet.hpp).
//
// Why A_n^K is formed in double from the sub-step's own map (ADR-0002 6.6). Stored in float32, A^K
// moves a mode's decay rate by up to 0.04% on C7's partials and 0.28% on a 100 Hz mode with a 30 s
// T60. And the shortcut of the mode designed at T, A_tau^K = D A_T D^-1, differs with damping in its
// diagonal by up to 2.7e-4 (C7's 15 kHz partial, K = 4): its Z^(K) would not match the run's
// sub-steps. With A^K rounded to float32, "Sub-stepping: K = 1 renders ADR-0001's step" and
// "Sub-stepping: the slow equation holds at the committed motion" fail (3.7e-7 of the peak, 2.2e-7 N).
//
// A damper (ADR-0002 6.4, 6.6, 6.8). A damped key's damper is a dashpot on interior port d of each
// fast string (cb_string.hpp): e_d = -c fbar_d, with c >= 0 [kg/s] and fbar_d = psi_d vhat +
// sum_n w_dn vbar_n in each sub-step. It is an interior effort of the component, which the slow
// equation's -sum_i psi_i <e_i> already holds; but it couples the modes, so A_n^K alone no longer
// advances them. The fast cluster steps it as any cluster steps a string's dashpot,
// e_d = -g (s + sum_{j != d} Y_dj e_j) with g = (c/2) / (1 + c Y_dd / 2) at tau; on an idle step no
// other effort acts, e_d = -g s, and
//
//   s = f_d + ftilde_d = 2 psi_d vhat + a . x,        a_n = w_dn ([A_n]_vq, 1 + [A_n]_vv)
//
// (f_d its start flow, ftilde_d its free end flow; x the modes' state, a . x = sum_n of the 2-vector
// products). With beta_n = w_dn y0_n (tau/2, 1), the state change one unit of e_d makes in a sub-step
// (y0_n the mode's velocity change per unit force [m/(N s)]), the K sub-steps of an idle host step
// from the jumped state x are the collapsed coupled map, j = 0, ..., K - 1:
//
//   x_K = A^K x + sum_j U_j e_j,                                    U_j    = A^(K-1-j) beta
//   e_j = -g (2 psi_d vhat + p_j + sum_{i<j} ell_(j-1-i) e_i),      p_j    = Phi_j . x
//                                                                   Phi_j  = (A^T)^j a
//                                                                   ell_m  = a . A^m beta
//
// the per-mode map plus a rank-K correction through the K efforts: O(N K) per host step instead of
// an N x N map. The hybrid relation keeps its form, with x_r the coupled K-step unit response's
//
//   x_r = sum_n m_n c_n^2 (1 - [A_n^K]_vv) + sum_j (kappa_j - tau psi_d) e_r,j,    kappa_j = (0, m c) . U_j
//
// where e_r,j are the efforts of the unit response (a unit change of vhat: the jump's -c_n and the
// 2 psi_d in each s), and kappa_j is the beta flow a unit e_j leaves at the step's end (not ADR-0002
// 6.2's lever arm kappa_i). Z^(K) >= S/T + K_bb T/4 still: the energy argument holds for any passive
// interior element. Phi, U, ell and kappa do not depend on c: prepare() forms them (and a retuning
// commit, from the new constants). A commit of a new c recomputes e_r, x_r, Z^(K) and the predicate's
// dashpot term in O(K^2); the active path's tables (the coupled response per mode, Y, R and the
// audit's weights, O(N K)) wait for the first run after it. Without an engaged dashpot (no port, or
// c = 0) every table is the per-mode one, bit for bit.
//
// A lever per sub-step (ADR-0016). In all of the above psi_i, the share of the end's motion that interior
// port i takes, is one number. On a string with an added partial (cb_string.hpp) a hammer's or a damper's
// port has one for each sub-step, psi_ij = S_ij (CBString::levers), whose mean over the K sub-steps is psi_i:
// in sub-step j the port moves with psi_ij vhat, the run steps the fast strings with it, and what the efforts
// hand to the end is the mean of psi_ij e_ij (read psi_dj for psi_d in the damper's lines). The jump that a
// change of vhat gives the modes moves the port by -S_ij per unit of it, the lever by +psi_ij, and the two
// cancel in every sub-step. So the contacts and the damper do not feel how the host's solve moves the end in
// the sample they are computed in: a run's forces stand after the first solve (one run, where ports with one
// lever took up to four), e_r is zero, and an engaged damper leaves Z^(K) the undamped one, bit for bit
// (dash_kept). A port that does not keep its touches, and a string without the partial, have psi_ij = psi_i
// and everything above as it is. What a kept port still hands to the end within the sample is how its force
// changes from sub-step to sub-step, at most 2% of an ff strike's: the host's solve, which comes after, takes
// it exactly.
//
// A pair (cb_string.hpp: a felt that the string feels at two points). Its Q = 2 points are two such dashpots
// with one c. The string's prepare() has turned them so that a force on one does not move the other within a
// sub-step, but from one sub-step to the next the string carries what one did to the other. So the K efforts
// become K Q, numbered sub-step by sub-step and in each point by point, m = j Q + p, and in the lines above
// Phi, U, p, kappa and e_r have a row or an entry for each; only the sum over the earlier efforts tells the
// points apart, with one sequence for every two of them, the same both ways:
//
//   e_m = -g_p (2 psi_pj vhat + p_m + sum_{i<j} sum_q ell^(pq)_(j-1-i) e_(i Q + q)),   ell^(pq)_m = a_p . A^m
//   beta_q
//
// Everything else is a sum over the efforts, whichever point they are at.
//
// Why a committed record of the dashpot. The fast cluster runs the dashpot's terms, its admittance
// entries (its contact matrices) and the fast string's reaction (its G' row) from the group's
// committed record (SubstepString::dash), never from the string's own. The record takes the
// string's c only at the string's commits (the host cluster's stage_string_update or
// update_string_impedances) and at the host's prepare(), as the tables do, so a c set outside the
// commit hook reaches nothing of the step before the string's own commit, another string's commit
// included, and the tables and the step never disagree. The fast cluster's own prepare() and update
// service refuse while the host holds it (Cluster::add_substep_group): run there, they would point
// the string's step back at its own record.
//
// Between host steps (cluster_substep.hpp has the how; the functions named hold the rules). A state set
// directly on a fast string's bank is that state, relative to the held flow, at the next step, with no
// sync_boundaries() (substep_look); sync_boundaries() puts each slow record on its host and carries the
// held flow with it (substep_carry), only in the cluster that holds the group; a known effort acts in
// every sub-step of the next host step, in which the group runs its fast side (the idle map takes
// none); a commit that retunes a string rebuilds its tables as prepare() builds them
// (substep_retuned); and while the host holds the group, from its prepare() until its init() (or a
// prepare() that fails because the fast cluster's own refuses), the group and its fast cluster refuse
// configuration calls (Cluster::add_substep_group).
//
// The string list and the held state. A string's held state (vhat, vhat_prev, vrun and the slow
// record's u_b and v_b) is the string's, not its place in the list: an attach takes the entry the group
// has had for the string since the group's init(), and a string new to the group starts at rest. The
// list is the one the cluster that prepares the group built, each entry made by its own attach. The
// rules and their refusals: Cluster::add_substep_group, Cluster::add_substep_string and
// Cluster::substep_entry.
//
// Life cycle. A key assembly (StringKey, BridgeKey, KeyChord) builds the fast cluster at K fs (its
// hammer, its strings unattached, its contacts), carves the group from an arena with init(),
// registers it with the host's Cluster::add_substep_group and attaches each fast string with
// Cluster::add_substep_string, before the host cluster's prepare(), which checks the group, prepares
// the fast cluster and builds the tables (cluster_substep.hpp: substep_check, substep_prepare). Then
// per host step the host's step() drives the group (substep_begin, the passes, substep_commit); at a
// control tick its host update service commits a string's damper or retune into the tables. The
// group holds data only. Memory: the tables are spans of three blocks init() carves (block_, in double;
// tblock_, the snapshot, in T; qblock_, the quiet path's); the group object, its fast cluster and their parts
// are the caller's
// and must outlive the host's use of them. Threads: one at a time, the host's, or in a job of the host the
// participant that runs the group's unit (cluster_job.hpp).
//
// Not here: the per-step algorithm, the "can close within the step" predicate, the passes, the
// superposition and the energy audit (cluster_substep.hpp); the idle passes over the modes
// (substep_idle.hpp); the short path of a key that nothing touches (cluster_quiet.hpp, substep_quiet.hpp);
// the selection rule and its measured table (substep_table.hpp); the contact law and its solve (contact.hpp;
// cluster.hpp); the Craig-Bampton string and its dashpot's elimination (cb_string.hpp); how a key builds its
// group (string_key.hpp, bridge_key.hpp, key_chord.hpp).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/contact.hpp"
#include "bdsm/junctions/substep_quiet.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

// The host cluster, which runs a group (a friend of SubstepGroup) and stamps the entries it makes.
template <class T>
class Cluster;

// ===========================================================================================================
// One mode's map: ModeMap (the tables are built from it, in double)
// ===========================================================================================================

/// The homogeneous update of one mode over one step of its bank (no effort), as a 2 x 2 matrix on
/// the state (q [m], v [m/s]): q+ = qq q + qv v, v+ = vq q + vv v. From the delta form the bank
/// runs (modal_bank.hpp, mode_design.hpp; h = T/2):
///
///   v+ = v - c_q (q + h v) - delta v = -c_q q + (1 - h c_q - delta) v
///   q+ = q + h (v + v+)              = (1 - h c_q) q + h (1 + vv) v
///
/// The default is the identity (a mode over zero steps). Plain data, in double.
struct ModeMap {
  double qq = 1.0;  ///< q+ per q (dimensionless)
  double qv = 0.0;  ///< q+ per v [s]
  double vq = 0.0;  ///< v+ per q [1/s]
  double vv = 1.0;  ///< v+ per v (dimensionless)
};

/// Mode n's map over one step of its bank, from its coefficients as the bank stores them
/// (ModalBank::c_q(n), delta(n): read back as set, rounded to T) and the bank's half step h (its
/// half_T_, rounded to T) [s]. In double, so that the map is the stored coefficients' exactly but for
/// double's rounding. Plan time and control rate (the tables); O(1).
[[nodiscard]] inline ModeMap mode_step_map(double c_q, double delta, double h) noexcept {
  const double vv = 1.0 - h * c_q - delta;
  return ModeMap{1.0 - h * c_q, h * (1.0 + vv), -c_q, vv};
}
/// The product a b: the map that applies b, then a (apply b first). Each entry one multiply-add on
/// one product, in double.
[[nodiscard]] inline ModeMap compose(const ModeMap& a, const ModeMap& b) noexcept {
  return ModeMap{fmadd(a.qq, b.qq, a.qv * b.vq), fmadd(a.qq, b.qv, a.qv * b.vv),
                 fmadd(a.vq, b.qq, a.vv * b.vq), fmadd(a.vq, b.qv, a.vv * b.vv)};
}
/// a^k, k >= 0 (the identity for k = 0), by k products r = a r in double: ADR-0002 6.6 stores A_n^K
/// computed in double from the sub-step's map (the overview says why). K <= kMaxSteps, so at most 16
/// products per mode, at plan time or a commit.
[[nodiscard]] inline ModeMap mode_map_power(const ModeMap& a, int k) noexcept {
  ModeMap r;
  for (int i = 0; i < k; ++i) r = compose(a, r);
  return r;
}

// ===========================================================================================================
// One string of a group: SubstepString
// ===========================================================================================================

/// One string of a sub-stepped group: which fast string it is and where it hangs on the host, its
/// slow record (the boundary at the host rate), its control-rate tables and its step state (the
/// overview has the model). The group owns it (SubstepGroup::str_; its per-mode tables are spans of
/// the group's arena blocks); the host Cluster, the group's friend, writes it: the attach sets its
/// identity (by, key, fast, outer), prepare() and a retuning commit its tables, each host step its
/// step state. Clients read it through SubstepGroup::string(). Units: a flow [m/s] at a point port,
/// an effort [N], a beta flow [kg m/s].
template <class T>
struct SubstepString {
  // -- Limits and identity ----------------------------------------------------------------------------------
  static constexpr int kMaxPorts = 4;  ///< interior ports a group string may have (substep_check)
  /// K at most: the selection table's reference runs K = 16 (substep_table.hpp), so a group takes it.
  static constexpr int kMaxSteps = 16;
  static constexpr int kMaxPoints = 2;                        ///< a dashpot's points at most (CBDashpot)
  static constexpr int kMaxEfforts = kMaxPoints * kMaxSteps;  ///< its efforts in a host step at most, K Q

  int fast = -1;   ///< its string index in the fast cluster
  int outer = -1;  ///< its string index in the host cluster
  int modes = 0;   ///< N, its fast bank's modes (set by prepare())
  int ports = 0;   ///< P, its interior ports; its bank's beta port is P (set by prepare())
  int dport = -1;  ///< the fast string's dashpot port as of prepare() (-1: none)
  int points = 1;  ///< Q, the dashpot's points as of prepare(): 2 for a pair, on dport and the next port
  /// The dashpot runs: the fast cluster's view of it (its StringSlot::dash_port), as of the string's
  /// last commit or prepare() (port set and the committed c > 0).
  bool engaged = false;
  /// The active path's tables (rq, rv, rho, qd, Y, R) wait for the next run: a commit made them stale
  /// (substep_dash_commit), and the first run after it rebuilds them (substep_response).
  bool stale = false;
  /// xnext and pj hold the next idle relation's sums, formed by an engaged idle commit's pass or by a quiet
  /// one's; a run, a commit or a state set directly clears it.
  bool cached = false;
  /// The last idle commit was a running dashpot's: its sums were formed on lanes, not as chains (the order
  /// e_rel is summed in: Cluster::quiet_settle).
  bool lanes = false;

  // -- The quiet path (cluster_quiet.hpp) -------------------------------------------------------------------
  // What a quiet host step reads and writes of the string stands together, from here to pj: its key is one of
  // some forty, each visited once a step from the second-level cache.
  int cport = 0;  ///< the interior port its contacts are on (0 if it has none)
  int twin = -1;  ///< the group string whose tables are its own, bit for bit (its other plane), or -1
  /// Its tables in blocks (QuietHead, then substep_quiet.hpp's), or its twin's; nullptr: it has none, and its
  /// group is never quiet.
  const double* quiet = nullptr;
  /// While the group is quiet, where a quiet step finds the string (Cluster::quiet_arm): its fast bank's q
  /// and v (a block column's base), its own record, and psi at cport.
  T* fast_q = nullptr;
  T* fast_v = nullptr;
  CBBoundary* fast_bd = nullptr;
  double cpsi = 0.0;
  double fast_h = 0.0;  ///< half a sub-step, as the fast bank holds it [s]
  /// What the group last saw of its fast string's bank (cluster_substep.hpp), its counts of edits
  /// (ModalBank::edits_) at prepare() or the group's last look, and of the coefficients the tables were made
  /// from (ModalBank::coeffs_): a state set on the bank since then is taken at the next step's start
  /// (Cluster::substep_look), a retune at the string's next commit (Cluster::substep_retune).
  std::uint32_t edits = 0;
  std::uint32_t coeffs = 0;
  /// The last host step's R0^(K) while slow.R0 is already the coming one's (SubstepGroup::ahead_) [N].
  double r0_was = 0.0;

  // -- The slow record and the step state -------------------------------------------------------------------
  /// The slow record: the boundary at the host rate, on the host's row (the host cluster's
  /// StringSlot points at it). T is the host's step; m_bb and k_bb the fast string's M_bb and K_bb;
  /// schur_mass S; residual_mass set to S as well (nothing reads it on a slow record); Z = Z^(K);
  /// R0 = R0^(K) of the current host step (after a quiet commit already the coming step's: r0_was); u_b, v_b,
  /// v_b_now the boundary's state.
  CBBoundary slow;
  /// The held flow of the committed step [m/s]: the flow the modes are held relative to between host
  /// steps (v_n + c_n vhat is their velocity).
  double vhat = 0.0;
  double vhat_prev = 0.0;  ///< the held flow of the step before [m/s]: the extrapolation 2 vhat - vhat_prev
  /// x_r [kg]: the change of the K sub-steps' beta-flow change per unit change of vhat (the hybrid
  /// relation's term): the per-mode formula, or with an engaged dashpot the coupled one.
  double xr = 0.0;
  double psid = 0.0;  ///< psi_d, the constraint mode's shape at the dashpot port
  /// Each effort's lever: psi_dj, the dashpot port's in sub-step j (psij's row), a pair's point by point. The
  /// largest |psi_dj| of each point, and what the predicate takes: the largest root of the points' sum of
  /// squares.
  double psidj[kMaxEfforts] = {};
  double psidp[kMaxPoints] = {};
  double psidm = 0.0;
  /// The dashpot's port keeps its touches (CBString::keeps): a change of the held flow moves it in no
  /// sub-step, so its unit response er and rbd are zero, and Z^(K) is the undamped string's.
  bool dash_kept = false;
  /// The committed dashpot (the overview's "A damper"; none without a dashpot port, dport -1): the string's
  /// port, c, g and G_d at its last commit or prepare(), and the fast step's terms (f0, s) of the current
  /// sub-step. The fast cluster's dashpot terms, admittance entries and the string's reaction run on it (its
  /// DashSlot), never on the string's own record.
  CBDashpot dash;
  /// The run's sum over its sub-steps of sum_i psi_i e_i, solved and known efforts [N] (eacc / K is
  /// E); after an engaged idle commit, psi_d times the sum of its K dashpot efforts (telemetry).
  double eacc = 0.0;
  /// fa . v + fb . q of the state the last idle commit stored [kg m/s] (valid while cached).
  double xnext = 0.0;
  double pj[kMaxEfforts] = {};  ///< p_m = Phi_m . x at the last node [m/s], per effort (valid while cached)

  double mc2 = 0.0;  ///< sum_n m_n c_n^2 = M_bb - S [kg]
  /// Audit: the unit response's dissipation, sum_n sum_j tau d_n rbar_n,j^2 (d_n the mode's damping
  /// 2 Sigma_n m_n [kg/s], rbar_n,j its mean velocity in sub-step j per unit change of vhat), plus an
  /// engaged dashpot's tau c sum_j rbd_j^2 [kg]: dv^2 qd is the superposition's own dissipation [J].
  double qd = 0.0;
  double vrun = 0.0;     ///< the held flow of the current run [m/s] (its jump was vrun - vhat)
  double vjudged = 0.0;  ///< the flow the current run was last judged at: the latest host solve's vhat
  /// The modal energy at the last node in the held frame, sum_n (m_n v_n^2 + k_n q_n^2) / 2 [J] (v,
  /// not v + c vhat): the predicate's E. Not kept while the group is quiet (Cluster::quiet_settle).
  double e_rel = 0.0;
  double flowb0 = 0.0;  ///< the beta flow X just after the run's jump: X_jumped [kg m/s]
  double drun = 0.0;    ///< audit: the run's modal dissipation, its bank's over the K sub-steps [J]
  double cross = 0.0;   ///< audit: sum_n sum_j rho_n,j vbar_n,j over the run [kg m/s]: 2 dv cross [J]
  /// The predicate's bound per interior port, W_i = sqrt(sum_n w_in^2 / m_n) [1/sqrt(kg)]:
  /// |sum_n w_in v_n| <= W_i sqrt(sum_n m_n v_n^2) (Cauchy-Schwarz).
  double W[kMaxPorts] = {};
  /// R_i: interior port i's end-of-step flow per unit change of vhat, sum_n w_in rv_n + psi_i
  /// (dimensionless): a superposition's change of a contact's end rate.
  double R[kMaxPorts] = {};
  /// Y_i(j): interior port i's displacement after j sub-steps per unit change of vhat, the modes'
  /// sum_n w_in rq_n(j) plus the constraint mode's psi_i tau j [s]; Y_i(0) = 0. A superposition's
  /// compression offsets, and the known efforts' extra work e dv Y_i(K).
  double Y[kMaxPorts][kMaxSteps + 1] = {};
  // Per mode (spans into the group's arena):
  /// c_n = M_qb,n / m_n (dimensionless), and A_n^K's entries qq, qv, vq, vv (ModeMap's units).
  std::span<double> c, aqq, aqv, avq, avv;
  /// The idle relation's functional: X = sum_n fa_n v_n + fb_n q_n is the beta-flow change of K free
  /// sub-steps with no jump; fa_n = m_n c_n ([A_n^K]_vv - 1) [kg], fb_n = m_n c_n [A_n^K]_vq [kg/s].
  std::span<double> fa, fb;
  /// The K-step response to a unit change of vhat: the state after the jump, (0, -c_n), and K
  /// sub-steps (with an engaged dashpot, the unit response's efforts too): rq [s], rv (dimensionless).
  /// The superposition adds dv (rq_n, rv_n) to mode n.
  std::span<double> rq, rv;
  /// Audit: rho_n,j = tau d_n rbar_n,j [kg], K rows of N (row j from j N): the cross term's weights.
  std::span<double> rho;
  std::span<double> vscr;  ///< audit scratch: the velocities before a run's sub-step, in double
  std::span<T> q0, v0;     ///< the fast bank's state at the step's start, in T: a rerun restores it

  // -- The dashpot ------------------------------------------------------------------------------------------
  // A dashpot on the fast string (the overview's "A damper"; its flags, the committed record and psi_d with
  // the fields above, which every pass reads). Without one (dport -1) none of this is read.
  double ydd = 0.0;    ///< Y0(d, d) of the fast bank, at tau [m/(N s)]
  double ydd2 = 0.0;   ///< the same at a pair's second point
  double xr0 = 0.0;    ///< x_r without the dashpot: the per-mode formula [kg]
  double dterm = 0.0;  ///< the predicate's sqrt(T c / 2) |psi_d| [sqrt(kg)] (0 unless engaged)
  /// The quiet key's certificate: how much sqrt(2 E) may grow per host step and unit of the held flow's size
  /// through the dashpot [sqrt(kg)] (Cluster::quiet_certify); a dterm above it asks for a new one.
  double drag = 0.0;
  double ddrun = 0.0;   ///< audit: the run's dashpot dissipation, tau c sum_j fbar_run,j^2 [J]
  double dcross = 0.0;  ///< audit: tau c sum_j fbar_run,j rbd_j [kg m/s]: 2 dv dcross [J]
  /// ell_m = a . A^m beta, m < K [m/(N s)]. For a pair three such rows of kMaxSteps entries, one for every
  /// two points p and q: row p + q.
  double ell[(2 * kMaxPoints - 1) * kMaxSteps] = {};
  // Per effort m = j Q + p, sub-step j and point p (the overview's "A pair"; with one point m = j):
  /// Phi_m . (0, -c): p_m's change per unit change of vhat, through the jump (dimensionless).
  double pij[kMaxEfforts] = {};
  /// kappa_m = (0, m c) . U_m [s]: the beta flow one unit of e_m leaves at the step's end (not
  /// ADR-0002 6.2's lever arm kappa_i).
  double ku[kMaxEfforts] = {};
  double er[kMaxEfforts] = {};  ///< e_r,m: the unit response's efforts, at the committed c [kg/s]
  /// The unit response's mean flow at the point in the sub-step, s_m (1 - g Y_dd) / 2 (dimensionless).
  double rbd[kMaxEfforts] = {};
  std::span<double> phq, phv;  ///< Phi_m per mode, its q and v parts: K Q rows of N (row m from m N)
  std::span<double> uq, uv;    ///< U_m per mode, its q and v parts: K Q rows of N
  /// The committed record's G' row, the fast string's reaction's (the fast cluster's StringSlot::G
  /// points here): G0_i - g G_d Y0(d, i) while engaged, G0_i otherwise, and 0 at d (CBString's
  /// elimination with the record's port and g). G0 is the row without the dashpot,
  /// G0_i = Y0(beta, i) / tau - psi_i (prepare()). Placed after the fields every step reads.
  double G[kMaxPorts] = {};
  double G0[kMaxPorts] = {};  ///< the G row without the dashpot (above)

  // -- What the group last saw, and whose entry it is -------------------------------------------------------
  // What the tables were built from beside the bank's coefficients (coeffs, above): psi (M_bb and K_bb: the
  // slow record's), which each commit compares with the string's (a retune rebuilds them:
  // Cluster::substep_retune).
  double psi[kMaxPorts] = {};  ///< the psi row of the tables (0 past the ports)
  /// Each interior port's lever per sub-step (CBString::levers, ADR-0016): by how much of the held flow the
  /// port moves in sub-step j. psi in all of them, but at a port that keeps its touches in the string; there
  /// psi is their mean. Set with the tables.
  double psij[kMaxPorts][kMaxSteps] = {};
  double psi_off[kMaxPorts] = {};  ///< max_j |psi_j - psi| per port
  bool shifts = false;             ///< a lever differs from its psi: a run sets them sub-step by sub-step
  /// The known efforts on its interior ports for the current host step [N] (Cluster's
  /// external_string_effort, on the host or the fast cluster), which every sub-step of every run
  /// takes; read only while the group's SubstepGroup::ext_ is set.
  double ext[kMaxPorts] = {};
  // Whose entry it is (configuration only, after every field a step reads): the cluster whose
  // add_substep_string made it, which alone prepares a list holding it (Cluster::substep_check), and
  // its fast string, whose held state it carries to the string's next attach (the overview's list).
  const Cluster<T>* by = nullptr;    ///< the cluster whose attach made this entry
  const CBString<T>* key = nullptr;  ///< the fast string whose held state this entry holds

  /// How many efforts its dashpot has in a host step of K sub-steps: K Q.
  [[nodiscard]] int efforts(int K) const noexcept { return K * points; }
  /// Y0 of the fast bank at the dashpot's point p.
  [[nodiscard]] double ydd_at(int p) const noexcept { return p == 0 ? ydd : ydd2; }
  /// The efforts of `dash` over the K sub-steps of a host step in which nothing else acts, into e (the
  /// overview's "A damper" and "A pair"): e_m = -g_p s_m in the order m = j Q + p, where s_m is drive(m),
  /// what the held flow and the state put there, plus what the efforts of the earlier sub-steps have left.
  /// `low` holds the sequences ell in rows of `row` entries. each(m, p, s_m) is called after each effort.
  /// O((K Q)^2).
  template <class Drive, class Each>
  BDSM_ALWAYS_INLINE static void dash_efforts(const CBDashpot& dash, int K, const double* low, int row,
                                              double* e, Drive&& drive,
                                              Each&& each) noexcept BDSM_NONBLOCKING {
    const int Q = dash.points();
    for (int j = 0, m = 0; j < K; ++j)
      for (int p = 0; p < Q; ++p, ++m) {
        double s = drive(m);
        for (int i = 0; i < j; ++i)
          for (int q = 0; q < Q; ++q) s = fmadd(low[(p + q) * row + j - 1 - i], e[i * Q + q], s);
        e[m] = -dash.at(p).g * s;
        each(m, p, s);
      }
  }
};

// ===========================================================================================================
// One contact of a group: SubstepContact
// ===========================================================================================================

/// One contact of a group's fast cluster, as the group sees it: the string terms of its row and the
/// predicate's constants (prepare()), its last run (the force in each sub-step, the node
/// compressions, the motion its solve predicted), the snapshot of the fast cluster's contact slot at
/// the step's start, and the committed step's telemetry. The group owns it (SubstepGroup::con_);
/// the fast cluster's ContactSlot holds the contact's law and its committed state (d, the force
/// history, ContactState).
struct SubstepContact {
  static constexpr int kMaxSteps = SubstepString<double>::kMaxSteps;  ///< K at most
  static constexpr int kMaxTerms = 4;  ///< string terms a row may have (a key's: two, the polarizations)
  double F[kMaxSteps] = {};            ///< the run's force in each sub-step [N] (the fast cluster's F)
  /// The compression at each node of the run's actual motion, d[0] at the step's start [m]: the
  /// committed compression (d[K] plus the superposition's offset) and the audit's laws read it.
  double d[kMaxSteps + 1] = {};
  // Each sub-step's start and its end as the fast solve predicted it, in double: the motion
  // the joint tolerance is judged at (ADR-0001 5.4), free of a float bank's rounding.
  double xs[kMaxSteps] = {};  ///< each sub-step's start compression d [m]
  /// Each sub-step's end compression as its solve predicted it, d + dd_free - (tau / 2) b F [m] (b
  /// the contact's Schur complement, dd_free its free increment: ContactState's terms).
  double xe[kMaxSteps] = {};
  // Telemetry of the committed step (ADR-0002 6.8): the step-mean force and the sub-steps in
  // contact (a nonzero force), so a contact's duration is known to a sub-step.
  double mean_force = 0.0;  ///< the committed step's mean force [N] (0 on the idle path)
  int on_substeps = 0;      ///< its sub-steps with a nonzero force
  // Snapshot of the fast cluster's contact slot at the step's start, which a rerun restores.
  double d0 = 0.0;       ///< the compression [m]
  double F_prev = 0.0;   ///< the last step's force [N] (the warm start's extrapolation)
  double F_prev2 = 0.0;  ///< the force before it [N]
  // String terms of its row: group string, interior port, coefficient (prepare(); the row's bank
  // terms, the hammer's, are read from the fast cluster's own row).
  int n_str = 0;                 ///< string terms, 0 to kMaxTerms
  int str[kMaxTerms] = {};       ///< each term's group string (SubstepGroup::str_ index)
  int port[kMaxTerms] = {};      ///< each term's interior port of that string
  double coeff[kMaxTerms] = {};  ///< each term's coefficient in the compression rate
  // The "can close within the step" bound (Cluster::substep_can_close) per string term: |coeff| W_i
  // and |coeff| W_i sqrt(sum m c^2) of its string and port, and coeff psi_i (control-rate constants);
  // and the step's part of the bound that does not depend on the held flow (substep_begin).
  double w_abs[kMaxTerms] = {};   ///< |coeff| W_i [1/sqrt(kg)]: times sqrt(2 E) a rate [m/s]
  double w_jump[kMaxTerms] = {};  ///< |coeff| W_i sqrt(sum m c^2) (dimensionless): times the jump
  double c_psi[kMaxTerms] = {};   ///< coeff psi_i (dimensionless): times vhat, the constraint mode's rate
  double c_off[kMaxTerms] =
      {};  ///< |coeff| max_j |psi_ij - psi_i|: times |vhat|, what a sub-step's lever adds
  /// The step's flow-independent part of the rate bound [m/s]: the rigid bodies' terms plus
  /// sum_t w_abs_t sqrt(2 E) (Cluster::substep_bound_base). Not formed while the group is quiet.
  double rate0 = 0.0;
};

/// The sums over the modes that a quiet string's K dashpot efforts take, ahead of its tables' blocks
/// (SubstepString::quiet): SubstepString's pij, ku and ell, the first K of each, close together. All zero
/// without a dashpot port. Here, where each begins in the head, and the head's length.
struct QuietHead {
  static constexpr int kSteps = substep_detail::kQuietMaxSteps;  ///< efforts at most of a quiet string
  static constexpr int kPij = 0;                                 ///< Phi_m . (0, -c), per effort m
  static constexpr int kKu = kSteps;                             ///< kappa_m, per effort m
  static constexpr int kEll = 2 * kSteps;  ///< ell_m, m < K - 1; a pair's three rows of K - 1
  /// Doubles from the head to the blocks: whole cache lines, so that the blocks start on one (as each head
  /// does: Cluster::quiet_tables).
  static constexpr std::size_t kDoubles = 24;
};
static_assert(static_cast<std::size_t>(3 * QuietHead::kSteps) <= QuietHead::kDoubles &&
                  QuietHead::kDoubles * sizeof(double) % Arena::kAlign == 0,
              "the blocks follow the head on a cache line");

/// What one group's commit gives its host's step (Cluster::substep_commit_group), for the host to add in
/// group order (Cluster::substep_book): the audit's terms (audited steps; else zeros), and whether the
/// group failed. cluster_substep.hpp's "How a group books its energy" derives the audit terms.
struct SubstepBooks {
  double dissipated = 0.0;          ///< its dissipation [J]: modes, dashpots, and a run's bodies and contacts
  double damper = 0.0;              ///< its dashpots' part of it [J]
  double ext_work = 0.0;            ///< `ext`: its known efforts' work [J]
  double contact_dissipated = 0.0;  ///< `ran`: its contact laws' dissipation [J]
  double contact_actual = 0.0;      ///< `ran`: its contacts' actual work [J]
  double contact_min = 0.0;         ///< `contacts`: the least of that work over its contacts' sub-steps [J]
  double gross = 0.0;               ///< `ran`: its run's gross work [J]
  bool ran = false;                 ///< it ran its fast side this step (an active commit)
  bool ext = false;                 ///< it ran with known efforts
  bool contacts = false;            ///< contact_min stands for contacts of the step
  bool failed = false;              ///< it missed or fell back: one Newton failure of the host's step
};

/// Tests' access to a group's string entries (defined by tests only: the configuration fuzz gives a
/// twin built fresh the held state of the group it copies).
struct SubstepTestAccess;

// ===========================================================================================================
// SubstepGroup
// ===========================================================================================================

/// One sub-stepped component (a key): its fast cluster and K, its strings (SubstepString) and
/// contacts (SubstepContact), the arena blocks of their tables, the current host step's state, and
/// telemetry. The overview at the top of this file has the model; cluster_substep.hpp runs it.
///
/// T is the type of the fast banks' columns (sample_t: double, or float in the BDSM_FLOAT build); every
/// table and sum here is double. Life cycle: init() on a fast cluster at K fs; then the host's
/// Cluster::add_substep_group and add_substep_string; the host's prepare() checks the group and
/// builds the tables; the host's step() runs it each host step. The group owns no memory: its tables
/// are views of the arena of init(), which must outlive it, and it must outlive its host's use of
/// it. It has no synchronization: one thread at a time, the host's (the thread that builds the plan,
/// then the one that steps the host, or in a job the participant that runs the group's unit, the
/// protocol's counts ordering one after another: cluster_job.hpp).
template <class T>
class SubstepGroup {
 public:
  // =========================================================================================================
  // Limits
  // =========================================================================================================

  /// K at most: SubstepString's kMaxSteps, 16 (the selection table's reference).
  static constexpr int kMaxSubsteps = SubstepString<T>::kMaxSteps;
  static constexpr int kMaxStrings = 6;   ///< unison 3, two polarizations
  static constexpr int kMaxContacts = 3;  ///< one per unison string
  static constexpr int kMaxBanks = 2;     ///< rigid bodies on the fast side (a hammer)
  /// P_max (ADR-0002 6.5, 6.10): runs of the fast side per host step at most, and host solves of a
  /// step with runs (Cluster::substep_passes), plus at most one more per group first found closable
  /// at the P_max-th solve or a later one (ADR-0002 6.10 as amended).
  static constexpr int kMaxPasses = 4;

  // =========================================================================================================
  // Construction and plan time
  // =========================================================================================================

  /// An uninitialized group (initialized() false: no fast cluster) until init().
  SubstepGroup() noexcept = default;
  /// Not copyable: a copy would be a second view of the same arena blocks, and the host's list of
  /// held groups links this object (next_held_).
  SubstepGroup(const SubstepGroup&) = delete;
  SubstepGroup& operator=(const SubstepGroup&) = delete;

  /// Arena bytes enough for init() with `total_modes` modes over the group's strings at K =
  /// `substeps` sub-steps, of which `dashpot_modes` are on strings with a dashpot port (their idle
  /// path's tables: 4 K doubles per mode more), a pair's counted twice, once for each point. An upper bound,
  /// not exact: it counts the snapshot's
  /// block (2 total_modes values of T) as two allocations, and adds two alignments of slack. 0 for
  /// substeps outside [1, kMaxSubsteps], a negative total_modes, or dashpot_modes outside [0,
  /// 2 total_modes]; total_modes = 0, which init() refuses too, gives 2 Arena::kAlign. Plan time.
  static std::size_t required_bytes(int total_modes, int substeps, int dashpot_modes = 0) noexcept {
    if (total_modes < 0 || substeps < 1 || substeps > kMaxSubsteps || dashpot_modes < 0 ||
        dashpot_modes > SubstepString<T>::kMaxPoints * total_modes)
      return 0;
    const auto n = static_cast<std::size_t>(total_modes);
    const auto k = static_cast<std::size_t>(substeps);
    const auto d = static_cast<std::size_t>(dashpot_modes);
    // Per mode 10 + K doubles (c, A^K's four, fa, fb, rq, rv, vscr; rho's K), 4 K more on a dashpot
    // string (Phi_j and U_j); the snapshot's q0 and v0 in T; the quiet path's blocks.
    return Arena::bytes_for<double>(n * (10 + k) + 4 * k * d) + 2 * Arena::bytes_for<T>(n) +
           Arena::bytes_for<double>(quiet_capacity(n, substeps, d)) + 2 * Arena::kAlign;
  }

  /// Carve the tables for `total_modes` modes (the sum of the fast strings' modes) at
  /// `substeps` = K sub-steps per host step, on the fast cluster `fast` (running at K fs, its
  /// strings unattached, its contacts added); `dashpot_modes` of them on strings with a dashpot
  /// port (a damper: configure_damper), a pair's counted twice. The host cluster's prepare() checks the rest.
  ///
  /// Refusals: invalid_argument for a null fast cluster, K outside [1, kMaxSubsteps], total_modes
  /// below 1 or dashpot_modes outside [0, 2 total_modes]; out_of_memory for an arena too small. A group
  /// a host cluster holds (holder()) refuses, invalid_argument, changing nothing: the host keeps stepping
  /// it. Any other call empties the group's string list and forgets every string's held state (the
  /// strings attached next start at rest: the overview's list), and a failure leaves the group not
  /// initialized (no fast cluster): a cluster that added it refuses it then (add_substep_string -1,
  /// prepare() invalid_argument). A cluster that had attached strings of it refuses it after any
  /// init() of the group (prepare() invalid_argument: its strings are no longer the group's list)
  /// until its own init() and its strings attached again (Cluster::add_substep_group). Plan time.
  Status init(Arena& arena, Cluster<T>* fast, int substeps, int total_modes, int dashpot_modes = 0) noexcept {
    // 1. A held group is the host's: refuse before anything changes.
    if (holder_ != nullptr) return Status::invalid_argument;
    // 2. Forget everything (the list, every entry's held state, the step state and the counts), so
    //    that every failure below leaves the group uninitialized.
    fast_ = nullptr;
    K_ = 1;
    total_modes_ = n_str_ = n_con_ = 0;
    block_ = {};
    tblock_ = {};
    qblock_ = {};
    quiet_ = quiet_able_ = quiet_wake_ = behind_ = ahead_ = false;
    for (SubstepString<T>& s : str_) s = SubstepString<T>{};
    for (SubstepContact& c : con_) c = SubstepContact{};
    runs_ = max_runs_ = 0;
    active_ = snap_ = accepted_ = failed_ = fallback_ = false;
    explicit_ = contacts_stale_ = ext_ = keeps_ = false;
    engaged_ = 0;
    idle_steps_ = active_steps_ = total_runs_ = failures_ = commits_ = 0;
    // 3. Refuse bad arguments before the arena is touched.
    if (fast == nullptr || substeps < 1 || substeps > kMaxSubsteps || total_modes < 1 || dashpot_modes < 0 ||
        dashpot_modes > SubstepString<T>::kMaxPoints * total_modes)
      return Status::invalid_argument;
    // 4. The three blocks, as required_bytes counts them; an arena too small fails an allocation
    //    (failed() stays set): forget the partial carving.
    const auto n = static_cast<std::size_t>(total_modes);
    const auto k = static_cast<std::size_t>(substeps);
    const auto d = static_cast<std::size_t>(dashpot_modes);
    block_ = arena.alloc<double>(n * (10 + k) + 4 * k * d);
    tblock_ = arena.alloc<T>(2 * n);
    qblock_ = arena.alloc<double>(quiet_capacity(n, substeps, d));
    if (arena.failed()) {
      block_ = {};
      tblock_ = {};
      qblock_ = {};
      return Status::out_of_memory;
    }
    // 5. The fast cluster and the sizes: initialized() from here on.
    fast_ = fast;
    K_ = substeps;
    total_modes_ = total_modes;
    return Status::ok;
  }

  // =========================================================================================================
  // Queries: the configuration and the strings' relations (any time; indices not checked)
  // =========================================================================================================

  /// init() has succeeded: the group has its fast cluster (a failed init() leaves none).
  [[nodiscard]] bool initialized() const noexcept { return fast_ != nullptr; }
  /// K, the sub-steps per host step (1 until an init() succeeds).
  [[nodiscard]] int substeps() const noexcept { return K_; }
  /// The fast cluster (nullptr while not initialized).
  [[nodiscard]] Cluster<T>* fast() noexcept { return fast_; }
  /// The fast cluster, read-only.
  [[nodiscard]] const Cluster<T>* fast() const noexcept { return fast_; }
  /// The strings in the list: attached since the last add_substep_group or init().
  [[nodiscard]] int strings() const noexcept { return n_str_; }
  /// The host cluster that holds the group (from its prepare() until its init(), or a prepare() that
  /// fails because the fast cluster's own refuses: Cluster::add_substep_group), or nullptr.
  [[nodiscard]] const Cluster<T>* holder() const noexcept { return holder_; }
  /// Group string s (0 <= s < strings()): its slow record, tables and step state, read-only. After a quiet
  /// commit slow.R0 is the coming step's already (relation() has the last one's) and e_rel an earlier step's.
  [[nodiscard]] const SubstepString<T>& string(int s) const noexcept { return str_[s]; }
  /// The host-rate impedance Z^(K) of group string s [kg/s] (ADR-0002 6.4).
  [[nodiscard]] double impedance(int s) const noexcept { return str_[s].slow.Z; }
  /// Gamma = -x_r / T of group string s [kg/s]: the mean base force per unit change of vhat
  /// (ADR-0002 6.4; T the host's step).
  [[nodiscard]] double gamma(int s) const noexcept { return -str_[s].xr / str_[s].slow.T; }
  /// R0^(K) of group string s at the last host step [N]: its row's free reaction with the contact forces
  /// zero. (Its slow record may hold the coming step's already: SubstepGroup::ahead_.)
  [[nodiscard]] double relation(int s) const noexcept { return ahead_ ? str_[s].r0_was : str_[s].slow.R0; }

  // =========================================================================================================
  // Telemetry: the last host step and the totals since init()
  // =========================================================================================================

  /// Whether the group's contacts do within a host step what they do whatever the bridge does in it, since
  /// they and the dampers all sit at ports that keep their touches (ADR-0016): the group then runs once in a
  /// step, and nothing of it is asked again after the host's solve. Not with the explicit reference. As of
  /// the host's prepare() or the last retune.
  [[nodiscard]] bool one_pass() const noexcept { return keeps_ && !explicit_; }
  /// The last step's fast-side runs (0: the idle path; the explicit reference's extra run not counted).
  [[nodiscard]] int last_runs() const noexcept { return runs_; }
  /// The last step ran the fast side (a live or closable contact, a known effort, or the explicit
  /// reference); false: the idle path.
  [[nodiscard]] bool last_active() const noexcept { return active_; }
  /// The last step counted as a Newton failure: its last run missed 5.4's joint tolerance at the last
  /// host solve, or its inner contact solve missed or fell back (ADR-0002 6.5 item 6).
  [[nodiscard]] bool last_failed() const noexcept { return failed_ || fallback_; }
  /// Totals since init: host steps on the idle path, host steps with runs, runs (the explicit
  /// reference's included), and the steps that counted as Newton failures.
  [[nodiscard]] std::uint64_t idle_steps() const noexcept { return idle_steps_; }
  /// Host steps with runs since init (see idle_steps).
  [[nodiscard]] std::uint64_t active_steps() const noexcept { return active_steps_; }
  /// Runs since init (see idle_steps).
  [[nodiscard]] std::uint64_t runs() const noexcept { return total_runs_; }
  /// Steps that counted as Newton failures since init (see idle_steps).
  [[nodiscard]] std::uint64_t failures() const noexcept { return failures_; }
  /// The most runs one host step took.
  [[nodiscard]] int max_runs() const noexcept { return max_runs_; }
  /// Contact c of the fast cluster over the last host step (ADR-0002 6.8's telemetry): its
  /// step-mean force [N] and the sub-steps it was in contact (nonzero force), so a contact's
  /// duration is known to a sub-step.
  [[nodiscard]] double mean_force(int c) const noexcept { return con_[c].mean_force; }
  /// Contact c's sub-steps with a nonzero force in the last host step (see mean_force).
  [[nodiscard]] int contact_substeps(int c) const noexcept { return con_[c].on_substeps; }
  /// Contact c's last run (telemetry and tests): its force per sub-step, its node compressions and
  /// the motion its fast solve predicted, which the acceptance judges superposed onto
  /// string(s).vjudged. (The predicate's part rate0 is of the last step that asked it: none while quiet.)
  [[nodiscard]] const SubstepContact& run_contact(int c) const noexcept { return con_[c]; }
  /// Whether group string s's dashpot runs: the fast cluster's view of it, as of the string's last
  /// commit (Cluster::stage_string_update) or prepare() (the overview's committed record).
  [[nodiscard]] bool dashpot_engaged(int s) const noexcept { return str_[s].engaged; }
  /// Commits of the group's strings since init: each took its string's dashpot into the step.
  [[nodiscard]] std::uint64_t commits() const noexcept { return commits_; }

  // -- Testing aid: the explicit fast-rate reference --------------------------------------------------------

  /// Testing aid, the explicit fast-rate reference: with true the group runs its fast side at
  /// every host step, as for a live contact, and commits a last run from the solved flow itself
  /// instead of superposing the K-step response onto it: K explicit sub-steps of the fast cluster
  /// (the dashpot's included) at the committed flow, for every step. Default false.
  void set_explicit_reference(bool on) noexcept { explicit_ = on; }
  /// Whether the explicit reference is on (set_explicit_reference).
  [[nodiscard]] bool explicit_reference() const noexcept { return explicit_; }

  /// Whether the group is quiet: a certificate says that none of its contacts can close, and its host steps
  /// take the short path (cluster_quiet.hpp). Telemetry.
  [[nodiscard]] bool quiet() const noexcept { return quiet_; }

 private:
  static constexpr std::size_t kQuietLine = Arena::kAlign / sizeof(double);  ///< doubles of a cache line
  /// Doubles of the quiet path's blocks for n modes in all, d of them on strings with a dashpot port, at K
  /// sub-steps: a head per string and its modes rounded up to whole blocks, and to whole cache lines. None in
  /// float, and none past the quiet pass's K: such a group is never quiet.
  static constexpr std::size_t quiet_capacity(std::size_t n, int K, std::size_t d) noexcept {
    if (!std::is_same_v<T, double> || K > substep_detail::kQuietMaxSteps || n == 0) return 0;
    constexpr std::size_t S = kMaxStrings;
    constexpr std::size_t round = (static_cast<std::size_t>(substep_detail::kIdleLanes) - 1) * S;
    const auto fixed = static_cast<std::size_t>(substep_detail::quiet_columns(K, false));
    // (4 K columns per point, of which the last point does not store one.)
    const auto dash = static_cast<std::size_t>(substep_detail::quiet_columns(K, true)) - fixed + 1;
    return S * (QuietHead::kDoubles + kQuietLine) + fixed * (n + round) + (d > 0 ? dash * (d + round) : 0);
  }

  // =========================================================================================================
  // State: the data members (the host Cluster reads and writes them: cluster_substep.hpp)
  // =========================================================================================================

  friend class Cluster<T>;
  friend struct SubstepTestAccess;

  // -- Configuration and storage ----------------------------------------------------------------------------
  Cluster<T>* fast_ = nullptr;  ///< the fast cluster (nullptr: not initialized)
  int K_ = 1;                   ///< K, the sub-steps per host step
  int total_modes_ = 0;         ///< the modes init() carved the tables for
  int n_str_ = 0;               ///< strings in the list (str_[0, n_str_))
  int n_con_ = 0;               ///< contacts: the fast cluster's, as of prepare()

  // -- The quiet path (cluster_quiet.hpp) -------------------------------------------------------------------
  bool quiet_ = false;       ///< the group is quiet: its certificate holds
  bool quiet_able_ = false;  ///< every string has its blocks, so that it may be (prepare(), a retune)
  std::uint64_t quiet_rounding_ = 0;  ///< the rounding mode they were made in (rt::kFpRounding)
  /// Something ended the certificate or could have: a contact above its floor, a retune, a damper pressed
  /// harder than it allowed for. The next host step looks.
  bool quiet_wake_ = false;
  /// Quiet commits have run since the last quiet_settle: the strings' e_rel, their banks' stored flows and
  /// the contacts' rates are of an earlier step.
  bool behind_ = false;
  /// The last commit was a quiet one, which formed the coming host step's relations as well (the strings'
  /// slow.R0), and nothing they come from has changed since: no damper's commit, no boundary moved. The
  /// coming step's begin then has nothing to do.
  bool ahead_ = false;
  /// The certificate: it holds while the host's live_motion_ stays at or below motion_end_ [m/s], until step
  /// step_end_ (its live_steps_), and while each contact's compression is at or below its floor [m]; past
  /// motion_renew_ it is worth renewing, and none is tried before step retry_.
  double motion_end_ = 0.0;
  double motion_renew_ = 0.0;
  std::uint64_t step_end_ = 0;
  std::uint64_t retry_ = 0;
  double floor_[kMaxContacts] = {};
  std::uint32_t bank_edits_[kMaxBanks] = {};  ///< each rigid body's edit count at the last look
  T* body_q_[kMaxBanks] = {};                 ///< each rigid body's q, while quiet (Cluster::quiet_arm)
  const T* body_v_[kMaxBanks] = {};           ///< and its v
  /// The contacts' rows as a quiet commit takes them (Cluster::quiet_tables): their terms in the row's order,
  /// each one's coefficient and whose displacement it is, group string `from` or rigid body -1 - from.
  struct QuietTerm {
    double coeff = 0.0;
    int from = 0;
  };
  static constexpr int kQuietTerms = SubstepContact::kMaxTerms + kMaxBanks;  ///< at most in a quiet row
  QuietTerm quiet_terms_[kMaxContacts][kQuietTerms];
  int quiet_n_terms_[kMaxContacts] = {};
  std::span<double> qblock_;  ///< the strings' heads and blocks (Cluster::quiet_tables)

  // -- The strings, the contacts and their tables -----------------------------------------------------------
  /// The entries: [0, n_str_) the list; past it, kept entries (the held state of strings the group
  /// had) and unused ones (Cluster::substep_entry).
  SubstepString<T> str_[kMaxStrings];
  SubstepContact con_[kMaxContacts];  ///< the fast cluster's contacts, by index
  /// The tables' doubles: per string 10 + K per mode, and 4 K more per mode on a string with a
  /// dashpot port, carved by prepare() in string order (Cluster::substep_prepare).
  std::span<double> block_;
  std::span<T> tblock_;  ///< the start-of-step snapshot: q0 and v0, N each per string, in T
  // Fast banks' snapshot (rigid bodies: one mode each).
  double bank_q0_[kMaxBanks] = {};  ///< each rigid body's q at the step's start [m]
  double bank_v0_[kMaxBanks] = {};  ///< and its v [m/s]
  // Fast cluster's counters and clock at the start of the step, which a rerun restores.
  std::uint64_t fast_failures0_ = 0;  ///< its Newton failures
  std::int64_t fast_time0_ = 0;       ///< its sample time
  int fast_tick0_ = 0;                ///< its control-tick phase

  // -- Step state -------------------------------------------------------------------------------------------
  int runs_ = 0;           ///< runs this step
  bool active_ = false;    ///< runs this step (live or closable contact, known efforts, the reference)
  bool snap_ = false;      ///< the snapshot is taken (a later run restores it)
  bool accepted_ = false;  ///< the last run met the tolerance at the latest host solve
  bool failed_ = false;    ///< still missing after its last run (P_max runs, or the last solve)
  bool fallback_ = false;  ///< the last run's inner solve missed or fell back
  bool explicit_ = false;  ///< set_explicit_reference
  /// Every contact of the group and every damper of its strings sit at ports that keep their touches
  /// (ADR-0016; CBString::keeps): one_pass(). Cluster::substep_bounds writes it, at prepare() and a retune.
  bool keeps_ = false;
  bool ext_ = false;  ///< known efforts this step (SubstepString::ext, bank_ext_): the fast side runs
  int engaged_ = 0;   ///< strings whose dashpot runs (SubstepString::engaged): the predicate's term
  /// A commit of the current host update changed a committed record's Y' at the hammer port: the
  /// fast cluster's contact matrices are rebuilt once, after the update's commits
  /// (Cluster::commit_staged).
  bool contacts_stale_ = false;
  /// Warm starts for a rerun: the previous run's force per sub-step and contact [N].
  double warm_[kMaxSubsteps][kMaxContacts] = {};
  // Audit of the last run: the fast banks' dissipation, the fast cluster's gross work and the
  // known efforts' work (ext_).
  double bank_diss_ = 0.0;  ///< the rigid bodies' dissipation over the run [J] (0: no damping)
  double gross_ = 0.0;      ///< the fast cluster's gross work over the run [J] (ClusterAudit::gross_work)
  double extw_ = 0.0;       ///< the known efforts' work at the run's motion [J]
  /// The known efforts on the fast cluster's rigid bodies for the current host step [N] (ext_).
  double bank_ext_[kMaxBanks][ModalBank<T>::kMaxPorts] = {};

  // -- Totals since init() ----------------------------------------------------------------------------------
  std::uint64_t idle_steps_ = 0;    ///< host steps on the idle path
  std::uint64_t active_steps_ = 0;  ///< host steps with runs
  std::uint64_t total_runs_ = 0;    ///< runs
  std::uint64_t failures_ = 0;      ///< steps that counted as Newton failures
  std::uint64_t commits_ = 0;       ///< commits of the group's strings
  int max_runs_ = 0;                ///< the most runs of one host step

  // -- The holder -------------------------------------------------------------------------------------------
  // The host cluster that holds the group (holder()): init() refuses meanwhile, and so do another
  // cluster's add_substep_group and add_substep_string; only the holder's sync_boundaries() moves the
  // group's records and held flows. The groups a cluster holds form a list through next_held_, in the
  // groups' own memory, so that its init() finds them without reading the arena of its previous init
  // (Cluster::release_groups).
  const Cluster<T>* holder_ = nullptr;  ///< the holder, or nullptr
  SubstepGroup* next_held_ = nullptr;   ///< the next group its holder holds
};

}  // namespace bdsm
