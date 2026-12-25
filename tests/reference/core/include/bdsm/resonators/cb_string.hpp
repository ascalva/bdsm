#pragma once
// -- Resonators / CBString: a string whose bridge end moves, as fixed-end modes plus a constraint mode ------
// OBJECT:    one string polarization in the Craig-Bampton form: N fixed-interface modes (an ordinary
//            ModalBank) plus one static constraint mode, psi(x) = x / L, that the motion (u_b, v_b) of
//            its bridge end drags along; its interior ports (hammer, damper, pickup); and its bridge end
//            as the host sees it, the one-step hybrid relation Rbar = Z delta + R0 + sum_i G_i e_i;
//            optionally one dashpot (a damper's felt) eliminated inside that relation.
// INVARIANT: the string's energy H_s = 1/2 vhat^T M vhat + 1/2 qhat^T K qhat changes per step by its
//            interior ports' work plus the bridge's, minus its losses (ADR-0001 3.2: an identity of the
//            update; in double, to rounding); a prepared string is passive: every m_n > 0, the
//            Craig-Bampton mass matrix positive definite (its Schur complement S > 1e-6 M_bb, from the
//            stored values), K_bb >= 0 and finite, the residual mass and Z > 0 (prepare() returns
//            unstable otherwise); the dashpot only adds impedance (Z' >= Z) and loses T c fbar_d^2 >= 0
//            per step; a StringLayout run and the string's own path compute the same bits up to the
//            sign of a zero sum (with IEEE subnormals or under flush-to-zero: string_layout.hpp, "Zero
//            signs"); the per-sample functions never allocate, lock or call the system
//            (BDSM_NONBLOCKING).
// ENFORCED:  structural (the per-step arithmetic is one set of static functions every path calls);
//            test: test_cluster.cpp's "Craig-Bampton boundary constants are passive and match the
//            residual mass", "CBString::prepare refuses an indefinite Craig-Bampton mass matrix",
//            "Craig-Bampton coupling G matches the analytic constraint-mode series" and "an interior
//            impulse reaches the bridge no earlier than the wave travel time" (both fail on the review's
//            mutants: M_qb of one sign, psi = 0), "string on a free mass rings at the roots of tan z =
//            beta / z" (its audit within 1e-10), "CBString::required_bytes is exact, also for a
//            bridge-only string"; test_dampers.cpp's "the dashpot's elimination equals a monolithic
//            solve of the step" (within 1e-12 per step; its balance within 1e-13) and "the dashpot is
//            passive: Z' >= Z, g >= 0, and a run books its dissipation"; test_string_layout.cpp's "the
//            run kernels are bit-identical to the per-bank path on a mixed scene" and
//            test_dampers_layout.cpp's "damped strings in layout runs match the per-bank path bit for
//            bit"; test_string_ranges.cpp (a string's step in units, keep_efforts' efforts row among
//            them, against its own path); test_realtime.cpp's "T5 no allocation in bank, string and
//            cluster processing";
//            static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has
//            it (clang 20+); and at run time CI's rtsan job.
//            The added partial: test_local_touch.cpp (its header names the cases).
// SEE:       ADR-0001 3 (the reduced model, the beta port, the hybrid relation, passivity, the host's
//            solve); ADR-0002 Q3 (the dashpot); ADR-0016 (the added partial); modal_bank.hpp (the
//            fixed-interface modes); string_modes.hpp (the constants from a string's physics); cluster.hpp
//            (the host's solve, which sets delta); string_layout.hpp (many strings in one store).
//
// A Craig-Bampton component: fixed-interface modes plus one static constraint mode at a single boundary
// degree of freedom, here a string's bridge end (ADR-0001 3).
//
// Why a constraint mode. A string's end at the bridge is not fixed: the bridge moves, and the string
// drives it and is driven by it. A sum of fixed-end modes sin(n pi x / L) cannot express a moving end
// (each is zero there), so Craig-Bampton adds one more shape, the static constraint mode psi(x) = x / L:
// the string's shape when its bridge end is displaced by one unit and nothing else acts (exact for the
// stiff string with hinged ends, since it solves E I y'''' - T_s y'' = 0 with y'' = 0 at both ends;
// ADR-0001 3.1). The displacement is then
//
//   y(x, t) = sum_n q_n(t) phi_n(x) + u_b(t) psi(x),        phi_n = sin(n pi x / L),  psi = x / L
//
//   q_n, v_n   fixed-interface mode n's coordinate [m] and velocity [m/s]: the ModalBank's state
//   u_b, v_b   the bridge end's displacement [m] and velocity [m/s]: CBBoundary's state
//
// with the reduced mass and stiffness matrices (ADR-0001 3.1; string_modes.hpp fills them in)
//
//   M = [ diag(m_n)  M_qb ]     K = [ diag(k_n)  0    ]     m_n = mu L / 2,  M_bb = mu L / 3       [kg]
//       [ M_qb^T     M_bb ]         [ 0          K_bb ]     M_qb,n = mu L (-1)^(n+1) / (n pi)     [kg]
//                                                           K_bb = T_s / L                        [N/m]
//
// mu the linear density [kg/m], L the length [m], T_s the tension [N], and k_n = m_n Omega_n^2 the bank's
// mapped stiffness. The stiffness coupling is zero (the Craig-Bampton property): the modes keep their own
// frequencies, and the end couples to them through the inertia M_qb alone. An interior port i at x_i sees
// the flow f_i = sum_n w_in v_n + psi_i v_b, with w_in = phi_n(x_i) and psi_i = x_i / L.
//
// The beta port (ADR-0001 3.2). The fixed-interface modes are an ordinary ModalBank, and its last port,
// beta, carries the inertial coupling. With the trapezoidal rule and the boundary's step-mean acceleration
// (v_b+ - v_b) / T, mode n's equation is the bank's update with one more port,
//
//   m_n (v_n+ - v_n) / T + M_qb,n (v_b+ - v_b) / T + c_n vbar_n + k_n qbar_n = sum_i w_in e_i
//
// so the inertial coupling is a port, beta, with weights w_beta,n = M_qb,n [kg] and the effort
// e_beta = -(v_b+ - v_b) / T [m/s^2], minus the mean boundary acceleration (beta_effort). Its flow,
// sum_n M_qb,n v_n, is a momentum [kg m/s]. A CBString is therefore a ModalBank with ports {interior
// ports, beta}, beta last (beta_port() == interior_ports()), plus the boundary constants M_bb, K_bb and
// psi_i and the boundary state (u_b, v_b): no special mode code. The end's own equation is
//
//   M_bb (v_b+ - v_b) / T + sum_n M_qb,n (v_n+ - v_n) / T + K_bb ubar_b = sum_i psi_i e_i + Rbar
//
// with Rbar the force the host exerts on the end over the step; the string pushes on the host with
// -Rbar. Multiplying the mode equations by T vbar_n and the end's by T vbar_b and summing gives the
// string's balance exactly, H_s+ - H_s = T sum_i e_i fbar_i + T Rbar vbar_b - T sum_n c_n vbar_n^2.
//
// The string as its host sees it: the hybrid relation (ADR-0001 3.3). With delta = v_b+ - v_b the
// step's change of the end's velocity, the bank's affine map f+ = flow_free + Y0 e at the ports i and
// beta, and u_b+ = u_b + (T/2)(2 v_b + delta), the two equations solve to
//
//   Rbar  = Z delta + R0 + sum_i G_i e_i              the host's force on the end   (reaction_of)
//   f_i+  = ftilde_i + sum_j Y_ij e_j - G_i delta     the interior end flows
//
// with
//   Z         = (M_bb - Y_bb / T) / T + K_bb T / 4                                     [kg/s]
//   G_i       = Y_beta,i / T - psi_i                                                   (dimensionless)
//   R0        = (P_free - P_now) / T + K_bb (u_b + (T/2) v_b) - sum_i psi_i e_ext,i    [N]
//   ftilde_i  = flow_free_i + psi_i v_b                                                [m/s]
//
// Y = Y0 over the interior ports, Y_bb = Y0(beta, beta), Y_beta,i = Y0(beta, i), and P_free, P_now are
// beta's free and start flows (momenta). Z, G and Y are control-rate constants (prepare(); they move
// with tension); R0 and ftilde are the step's free terms (hybrid_terms, after the bank's free pass).
// M_bb - Y_bb / T is the discrete residual mass: the part of the end's mass the modes do not take up
// within one step. G_i is the share of an interior force that reaches the end within the same step:
// for the string, the truncation residual of the sine series of x / L, about 1e-3 at C4's strike point.
// A wrong sign pattern of M_qb or a wrong psi leaves Z and every energy audit unchanged (they depend on
// M_qb^2) but makes G of order one, so that a hammer's force reaches the bridge before its wave could
// (ADR-0001 3.3; the two test_cluster.cpp tests on G above).
//
// Why R0 carries -sum_i psi_i e_ext,i. A known external effort at port i is folded into the bank's free
// pass (modal_bank.hpp, "Why the free pass folds the known efforts in"), so it reaches P_free through
// Y_beta,i e_ext,i. Its full share of Rbar is G_i e_ext,i, so R0 carries the rest, -psi_i e_ext,i: the
// constraint mode's lever arm.
//
// The host's side (ADR-0001 3.4; cluster.hpp). String s hangs on host port h(s) with weight w_s, so that
// v_b,s = w_s f_h(s) at all times: delta_s = w_s Delta_h, and the host port receives the effort
// -w_s Rbar_s. The Cluster eliminates every string onto its host's rows (each row's Z_H sums w_s^2 Z_s:
// host_update.hpp), solves the rows, and hands each string its delta. The relation's off-diagonal
// terms are antisymmetric (-G in f+, +G in Rbar), so its symmetric part is diag(Y, Z): Z > 0 makes the
// one-step relation monotone and the host's solve well posed. The work across the attachment cancels
// exactly (the host gains -T w_s Rbar_s fbar_h, the string T Rbar_s vbar_b = T Rbar_s w_s fbar_h).
//
// Passivity, and what prepare() checks (ADR-0001 3.3, as corrected after its review). Z > 0 makes the
// step solvable; it does not bound the stored energy. The string is passive when H_s >= 0, that is when
// M is positive definite and K_bb >= 0; M is positive definite if and only if every m_n > 0 and its
// Schur complement
//
//   S = M_bb - sum_n M_qb,n^2 / m_n   [kg]      the mass the truncated modes leave at the end
//
// is positive. In exact arithmetic M_bb - Y_bb / T = S + sum_n (M_qb,n^2 / m_n)(1 - 1/Delta_n) >= S, since
// y0_n = T / (m_n Delta_n) with Delta_n >= 1; so S > 0 gives a residual mass >= S and Z >= S / T > 0, but
// not conversely. The warping slack can be as large as S itself (9.9e-6 kg against S = 1.03e-5 kg for a
// 220 Hz, 0.6 m string with 72 modes), and a component with S <= 0 inside it passes a Z check, then
// diverges on a light host. So prepare() requires S > kSchurTolerance M_bb (1e-6 M_bb), from the masses
// and weights the bank stores, besides every m_n > 0, M_bb > 0, K_bb >= 0 and finite, and a residual mass
// and Z > 0. For the analytic string S = (2 mu L / pi^2) sum_{n>N} 1/n^2, about 2 mu L / (pi^2 N): it
// tends to zero with N, which is why a string's end has no lumped mass; across the piano's table
// S / M_bb >= 6e-3.
//
// Storage. init(Arena&, ...) carves the bank and the interior arrays (psi, G, ftilde) from an arena, and
// the boundary constants and state (CBBoundary) and the dashpot record (CBDashpot) live in the string.
// init(StringLayout&, ...) (string_layout.hpp, which defines it) puts all of them in a StringLayout's
// contiguous store instead, where a Cluster advances many strings with one pass per phase; every
// function below works on either, reaching the records through bd_ and dash_.
//
// Why the per-step arithmetic is static functions. hybrid_terms, beta_effort, reaction_of,
// dashpot_free, dashpot_effort, dashpot_dissipation and advance take the records and rows they work on
// as arguments, so that every path runs the same expressions on the same values: StringLayout's run
// kernels call hybrid_terms, beta_effort and dashpot_free; the Cluster calls reaction_of,
// dashpot_effort, advance and dashpot_dissipation for its strings on either path; the string's own step
// calls all of them but dashpot_dissipation, which only a Cluster's audit books. So the paths compute
// the same values bit for bit, up to the sign of a zero sum (with IEEE subnormals or under
// flush-to-zero: string_layout.hpp, "Zero signs").
//
// Sleep. The bank never sleeps inside a Cluster: Cluster::prepare() locks it (ADR-0001 8). A piano sleeps
// as a whole (assemblies/piano.hpp); sleep for each Craig-Bampton string by itself (ADR-0002 3.3 to 3.9)
// is a design that is not built.
//
// The dashpot (ADR-0002 Q3, the dampers; with its gaps B8-B10, the damper's law, tier, position and
// strength, and B15, the damper as a generic loss element on any resonator port). One interior port d
// may carry a dashpot, a generic loss element e_d = -c fbar_d (fbar_d the step-mean flow at d,
// constraint mode included; c >= 0 [kg/s]) whose port weights the caller sets (root mean squares over a
// damper's felt for a piano damper: set_loss_span_port in string_modes.hpp, through configure_damper in
// dampers.hpp). It is eliminated inside the hybrid relation. With f_d the flow at d at the start of the
// step and ftilde_d its free end flow (without the dashpot), the raw relation gives f_d+ = ftilde_d +
// sum_j Y_dj e_j - G_d delta, and the dashpot e_d = -(c/2)(f_d + f_d+) solves to
//
//   e_d = -g (f_d + ftilde_d + sum_{j != d} Y_dj e_j - G_d delta),     g = (c/2) / (1 + c Y_dd / 2)
//
// Substituted into Rbar and f_i+ (i != d), the relation keeps its form over the other ports:
//
//   Z' = Z + g G_d^2,   G_i' = G_i - g G_d Y_di,   Y_ij' = Y_ij - g Y_id Y_dj,
//   R0' = R0 - g G_d (f_d + ftilde_d),   ftilde_i' = ftilde_i - g Y_id (f_d + ftilde_d),
//
// with the antisymmetric pattern (-G' in f+, +G' in Rbar) intact. Z' >= Z (g >= 0), and the dashpot
// absorbs T c fbar_d^2 >= 0 per step (dashpot_dissipation). The string stores the eliminated Z' (its
// boundary record) and G' (with G_d' = 0: e_d enters Rbar through the eliminated terms only); Y(i, j) is
// Y'. All three change with c (set_dashpot) and are skipped while c = 0. c is no stored-energy constant:
// a change does no parametric work. Port d is no solver port (Cluster::prepare refuses one there). The
// per-step terms are dashpot_free (after the free pass) and dashpot_effort (before the apply), on the
// port their caller names.
//
// A pair (ADR-0016, section 7: a long felt). A dashpot may have a second point, on port d + 1, with the same
// c: the string then loses c (f_d^2 + f_e^2), e = d + 1. One point can take from every partial what a long
// felt takes, but it also ties the partials together in a way that the felt does not; a second point that
// takes what the mean motion under the felt leaves comes much closer (string_modes.hpp, set_loss_span_pair).
// Only the sum of the two matters, so a pair may be turned: with a' = cos t a + sin t b and b' = cos t b -
// sin t a for the ports' weights, and the same for their psi, a a^T + b b^T stays what it is. prepare() turns
// it by the angle at which a force on one point does not move the other within the step, Y_de = 0
// (turn_pair). Then each point is eliminated by itself, as above, and the two sets of terms add up:
//
//   Z' = Z + g_d G_d^2 + g_e G_e^2,     Y_ij' = Y_ij - g_d Y_id Y_dj - g_e Y_ie Y_ej,     and so on.
//
// In several small steps the two do meet, through the string's motion from one step to the next
// (substep.hpp).
//
// Who runs the dashpot's terms. The string's own step (hybrid_free, apply) runs them while
// dashpot_engaged(). A Cluster's step runs them as its one view of the dashpot says (Cluster's
// StringSlot::dash_port: the port while engaged, else -1, as of the last prepare() or commit of the
// string), so that a change of c made outside the commit hook cannot split them (the free terms run
// and the effort not, or the reverse). The terms' coefficients (g, G_d, c) are the record's at every
// step; only whether they run waits for the commit (set_dashpot says what reaches a Cluster when).
//
// One step, phase by phase (ADR-0001 6), for a string stepped on its own:
//
//   phase  function                 reads                                writes
//   2      bank().free_pass(ext)    the modes, ext (interior; beta's 0)  the bank's port rows
//   2      hybrid_free()            port rows, psi, u_b, v_b, record     v_b_now, R0, ftilde (+ dashpot)
//   3      (the caller's solve)     Z, R0, G, ftilde, Y                  delta, the interior efforts e
//   4      reaction(e, delta)       Z, R0, G                             Rbar (the host gets -w Rbar)
//   4      apply<Audit>(e, delta)   e, delta, the dashpot record         the modes, then u_b and v_b
//
// A Cluster takes the same steps through the static functions: reaction_of before the modes move,
// apply_modes, and advance with the host's actual end-of-step velocity times w after the hosts' apply,
// so that the string's copy of v_b cannot drift from its host's by rounding (cluster.hpp).
//
// The added partial (ADR-0016). A push e at interior port i reaches the end in the sample in which it acts by
// G_i e: the partials, set moving, pull the end one way and the constraint mode hands it the share psi_i the
// other way, and with a finite number of partials the two do not quite cancel. On the string itself they do,
// until a wave has come along. So the bank's last mode may be the string's first left-out partial
// (set_added_mode; string_modes.hpp says where it lies and why it is not heard), and prepare() gives it, port
// by port, the weight that makes them cancel. In K steps per sample of what the end hangs on (1 for a string
// at the host's rate, a sub-stepped key's K), let a_nj be the mean speed of partial n in step j after the
// end's speed has jumped by one at the sample's start, c_n = M_qb,n / m_n the part of the jump it takes. Then
//
//   S_ij = sum_n w_i,n c_n a_nj                       what of the jump has reached port i in step j
//   w_i,N+1 = (psi_i - mean_j S_ij without it) / (c_N+1 mean_j a_N+1,j)        so that mean_j S_ij = psi_i
//
// With one step that is G_i = 0, and it is stored as a zero: a dashpot at such a port, by the elimination
// above, then leaves Z and every other G alone, whatever its c. With several the mean is zero and the steps
// are not: the port's lever is S_ij in step j instead of psi_i (levers(); substep.hpp uses them), and its
// mean is psi_i, so that a steady force hands the end the share it should. Either way the port *keeps its
// touches*: what an effort there is and does within the sample depends on the string alone, not on what the
// end does in that sample.
//
// Not every point can. Close to the end a wave does arrive within the sample, and the one added partial would
// have to stand for all that are missing: its weight would be 5 to 30, and the string would give way there
// under a finger like a softer one. So the plan tests each port: the weight is at most kMaxAddedWeight (at a
// dashpot's port, which holds nothing up, kMaxAddedLossWeight times the factor its weights carry), and the
// string gives way at most kMaxGive times as far as it should (limit_give, for who knows how far that is). A
// port that fails gets the weight 0, and with it the G and the step it has without the added partial: it is
// solved together with the end. (So does every port of a string whose end has no mass left for the added
// partial: a high string at a low rate.) On the piano, at 44.1 kHz and above, every hammer and every damper
// keeps its touches.
//
// Not here: how the host solves for delta and loads its ports (cluster.hpp; ADR-0001 3.4); the constants
// from a string's physics (string_modes.hpp: configure_cb_string, set_span_port); many strings in one
// store, stepped in one pass per phase (string_layout.hpp); a damper's c from its table and when it
// changes (dampers.hpp; the commit hook of Cluster::stage_string_update); sleep string by string (not
// built); the factor x_n / sin x_n that the builders put on M_qb,n so that a string loses to the bridge what
// it should (bridge_end_level in string_modes.hpp; ADR-0004's question 9, ADR-0005 4.2).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

// ===========================================================================================================
// The records: the boundary and the dashpot
// ===========================================================================================================

/// A Craig-Bampton string's boundary constants and state (ADR-0001 3.2-3.4). One per string:
/// in the CBString itself, or in a StringLayout's record array.
///
/// The constants are set at plan time (set_boundary, prepare(); set_dashpot moves Z) and the state
/// each step (hybrid_terms, advance); one thread at a time touches it, the string's or the Cluster's.
/// While a dashpot is engaged, Z holds the eliminated Z' and R0 the step's R0' (the dashpot's free terms
/// move it).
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

/// One point of a string's dashpot, on interior port d: its coefficients and the terms of the current step.
struct CBDashPoint {
  double g = 0.0;    ///< (c/2) / (1 + c Y_dd / 2); 0 while c = 0
  double G_d = 0.0;  ///< G of port d without the dashpot
  double f0 = 0.0;   ///< f_d at the start of this step (constraint mode included) [m/s]
  double s = 0.0;    ///< f_d + ftilde_d of this step (ftilde_d without the dashpot) [m/s]
};
/// A string's dashpot (header comment): its port and coefficient, its first point (the base), and for a pair
/// the second one, on the next port.
///
/// One per string, beside its CBBoundary (in the string, or in a StringLayout's dashpot array). A
/// Cluster's step reads it through its view of the dashpot (the DashSlot), every step.
struct CBDashpot : CBDashPoint {
  int port = -1;      ///< interior port d (-1: no dashpot)
  bool pair = false;  ///< with a second point, on port d + 1 and with the same c
  double c = 0.0;     ///< damping [kg/s], >= 0
  CBDashPoint other;  ///< the second point of a pair (else all zero)

  /// How many points it has: 1, or 2 for a pair (1 also without a port).
  [[nodiscard]] int points() const noexcept { return pair ? 2 : 1; }
  /// Point p, on port d + p; p < points().
  [[nodiscard]] CBDashPoint& at(int p) noexcept { return p == 0 ? *this : other; }
  /// Point p, read-only.
  [[nodiscard]] const CBDashPoint& at(int p) const noexcept { return p == 0 ? *this : other; }
};

// Declared so that CBString can name them: StringLayout (init's second form and layout(); string_layout.hpp
// defines that init) and Cluster (a friend: CBString's private section says why).
template <class T>
class StringLayout;
template <class T>
class Cluster;

// ===========================================================================================================
// CBString
// ===========================================================================================================

/// One string polarization as a Craig-Bampton component: the overview at the top of this file.
///
/// T is the bank's per-mode type (sample_t). Life cycle: init (from an arena or a StringLayout); the
/// modes and weights into bank() (string_modes.hpp: configure_cb_string), set_boundary and set_psi,
/// then prepare(); optionally a dashpot (set_dashpot_port, prepare(), set_dashpot); then per sample
/// bank().free_pass, hybrid_free and apply, or a Cluster's step. It owns no memory: its bank and arrays
/// are views of the arena or of the layout, which must outlive it. No synchronization: one thread at a
/// time (the plan's builder; then the audio thread, or in a Cluster's job the participant that runs the
/// string's row, unit or group; set_dashpot also from a Cluster's commit hook), but for a split string's
/// range units, which several participants run at once, each on modes or ports of its own, beside the row's
/// unit, which moves the string's boundary alone.
template <class T>
class CBString {
 public:
  // =========================================================================================================
  // Construction and plan time
  // =========================================================================================================

  /// Most interior ports: the bank's kMaxPorts less beta's.
  static constexpr int kMaxInterior = ModalBank<T>::kMaxPorts - 1;
  /// prepare() requires the mass matrix's Schur complement S > kSchurTolerance * M_bb.
  static constexpr double kSchurTolerance = 1e-6;
  /// Most steps a string with an added partial takes in one sample of what its end hangs on.
  static constexpr int kMaxSteps = 16;
  /// The added partial's weight at a point that keeps its touches: at most this (a real partial's is at most
  /// 1). Nearer to the bridge it would have to stand for all the partials that are missing there.
  static constexpr double kMaxAddedWeight = 1.5;
  /// The same limit at a dashpot's port. It is wider: the limit is there for how far the string gives way
  /// under a push, and a dashpot holds nothing up.
  static constexpr double kMaxAddedLossWeight = 3.0;
  /// The most a string may give way at a point that keeps its touches, over what it should (limit_give).
  static constexpr double kMaxGive = 1.1;

  /// An uninitialized string (initialized() false) until init.
  CBString() noexcept = default;
  /// Not copyable: a copy would be a second view of the same storage.
  CBString(const CBString&) = delete;
  CBString& operator=(const CBString&) = delete;

  /// Arena bytes init() uses (exactly). A string with no interior port still gets one
  /// slot per boundary array.
  ///
  /// The bank's (interior_ports + 1 ports) plus psi, G and ftilde. Test: "CBString::required_bytes is
  /// exact, also for a bridge-only string".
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
  ///
  /// Returns ok, invalid_argument or out_of_memory. After it the boundary constants are 0, the boundary
  /// is at rest and there is no dashpot: configure the modes and constants, then prepare(). Plan time.
  Status init(Arena& arena, int modes, int interior_ports, double fs_hz) noexcept {
    // 1. Back to the string's own zeroed records, nothing carved: every failure below leaves it so.
    reset_storage();
    // The bank validates modes and fs_hz, and is handed no ports for an interior count out
    // of range, so it refuses that as well: each invalid argument resets the bank too.
    const bool interior_ok = interior_ports >= 0 && interior_ports <= kMaxInterior;
    if (Status s = bank_.init(arena, modes, interior_ok ? interior_ports + 1 : 0, fs_hz); s != Status::ok)
      return s;
    // 2. The interior arrays psi, G and ftilde, one slot each at least, as required_bytes counts them.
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
    // 3. The records' defaults and the sizes: initialized() from here on.
    finish_init(interior_ports, fs_hz);
    return Status::ok;
  }

  /// Carve the string from a StringLayout instead: its modes become one padded segment of the
  /// layout's contiguous store, and its boundary record and interior arrays the layout's
  /// (string_layout.hpp, which defines it). Same validation and failure rules as the arena
  /// init; a layout that is not initialized() or full, or whose port width is below
  /// interior_ports + 1, refuses with out_of_memory (full) or invalid_argument.
  ///
  /// Its dashpot record moves to the layout's dashpot array too. Plan time.
  Status init(StringLayout<T>& layout, int modes, int interior_ports, double fs_hz) noexcept;

  /// init() has succeeded (and the bank has not been re-initialized since and failed).
  [[nodiscard]] bool initialized() const noexcept { return initialized_ && bank_.initialized(); }
  /// prepare() has succeeded, and nothing its constants come from has changed since: no mode or weight of the
  /// bank, no psi, M_bb or K_bb, nor the dashpot's port. (Its c may: set_dashpot keeps the constants.) Until
  /// then a step of the string runs on constants that disagree, and need not lose energy.
  /// The bank's own prepare() does not make up for this one's: its Y0 is in Z, G and the dashpot's gain.
  [[nodiscard]] bool prepared() const noexcept {
    return settled_ && settled_at_ == bank_.coefficient_edits() && bank_.prepared();
  }

  /// The fixed-interface modes: a ModalBank with interior_ports() + 1 ports, beta last. Its modes and
  /// weights (beta's M_qb,n included) are set through it; call prepare() afterwards.
  ModalBank<T>& bank() noexcept { return bank_; }
  /// The bank, read-only.
  const ModalBank<T>& bank() const noexcept { return bank_; }
  /// The number of interior ports (0 until init).
  [[nodiscard]] int interior_ports() const noexcept { return pi_; }
  /// The bank's index of the beta port: the last, equal to interior_ports().
  [[nodiscard]] int beta_port() const noexcept { return pi_; }

  /// The layout this string's storage lives in and its segment there (nullptr and -1 for a
  /// string carved from an arena).
  [[nodiscard]] StringLayout<T>* layout() noexcept { return layout_; }
  /// The layout, read-only (nullptr for a string carved from an arena).
  [[nodiscard]] const StringLayout<T>* layout() const noexcept { return layout_; }
  /// The string's segment in its layout (-1 for a string carved from an arena).
  [[nodiscard]] int layout_segment() const noexcept { return segment_; }

  /// Boundary mass M_bb [kg] and static stiffness K_bb [N/m] of the constraint mode.
  ///
  /// Not checked here: prepare() refuses M_bb <= 0 and a K_bb that is negative or not finite. Call
  /// prepare() afterwards (Z depends on both).
  void set_boundary(double m_bb_kg, double k_bb_n_per_m) noexcept {
    bd_->m_bb = m_bb_kg;
    bd_->k_bb = k_bb_n_per_m;
    settled_ = false;
    bank_.note_change();
  }
  /// Constraint-mode shape psi at interior port i (x_i / L for a string).
  ///
  /// i in [0, interior_ports()), not checked. Call prepare() afterwards (G depends on it).
  void set_psi(int i, double psi) noexcept {
    psi_[static_cast<std::size_t>(i)] = psi;
    settled_ = false;
    bank_.note_change();  // the port's flow changes with it, though no mode does
  }
  /// psi at interior port i, as set.
  [[nodiscard]] double psi(int i) const noexcept { return psi_[static_cast<std::size_t>(i)]; }

  /// The bank's last mode is the string's added partial, and the string takes `steps` steps (1 to kMaxSteps)
  /// in one sample of what its end hangs on; 0, as after init: it has no such mode. The overview, "The added
  /// partial": prepare() sets that mode's weights.
  ///
  /// invalid_argument, changing nothing, unless initialized(), for steps out of range, and for steps > 0 with
  /// a bank of one mode. Call prepare() afterwards. Plan time.
  Status set_added_mode(int steps) noexcept {
    if (!initialized() || steps < 0 || steps > kMaxSteps || (steps > 0 && bank_.modes() < 2))
      return Status::invalid_argument;
    added_steps_ = steps;
    denied_ = 0;
    settled_ = false;
    bank_.note_change();
    return Status::ok;
  }
  /// How far the string gives way at interior port i under a steady push there, its end held [m/N]: sum_n
  /// w_n^2 / k_n over the bank's modes, k_n the stiffnesses it steps with.
  [[nodiscard]] double give(int i) const noexcept {
    double g = 0.0;
    for (int n = 0; n < bank_.modes(); ++n)
      g = fmadd(bank_.weight(i, n) / bank_.stiffness(n), bank_.weight(i, n), g);
    return g;
  }
  /// The second half of the test which ports keep their touches (place_added_mode has the first): one where
  /// the string gives way more than `most` [m/N], kMaxGive times what the string itself does, does not keep
  /// them; the string is then prepared again. On a prepared string, after its weights are set; the answer
  /// stands until the next set_added_mode(). invalid_argument for a bad port, else prepare()'s status. Plan
  /// time.
  Status limit_give(int i, double most) noexcept {
    if (!prepared() || i < 0 || i >= pi_) return Status::invalid_argument;
    if (!keeps(i) || give(i) <= most) return Status::ok;
    denied_ |= 1U << static_cast<unsigned>(i);
    settled_ = false;
    return prepare();
  }
  /// The steps of set_added_mode; 0 without an added partial.
  [[nodiscard]] int added_steps() const noexcept { return added_steps_; }
  /// Whether interior port i keeps its touches: an effort there passes nothing on to the end in the sample in
  /// which it acts, and does not feel the end's motion of that sample. As of the last prepare().
  [[nodiscard]] bool keeps(int i) const noexcept { return (keeps_ >> static_cast<unsigned>(i) & 1U) != 0; }
  /// The lever of interior port i in each of the added_steps() steps that the string takes in a sample: by
  /// how much of the end's speed the point moves in step j. psi(i) in every step, but at a port that keeps
  /// its touches on a string of several steps: there the share S_j of a sudden motion of the end that has
  /// arrived by step j, whose mean over the sample is psi(i). out: at least `count` entries, count at most
  /// kMaxSteps (a string without the added partial has psi(i) in all of them). As of the last prepare(). Plan
  /// time or a commit hook, O(modes * count).
  void levers(int i, int count, double* out) const noexcept BDSM_NONBLOCKING {
    const bool shares = keeps(i) && added_steps_ > 1 && count == added_steps_;
    for (int j = 0; j < count; ++j) out[j] = shares ? 0.0 : psi(i);
    if (shares) add_shares(i, 0, bank_.modes(), out);
  }

  /// Recompute Y0 and the boundary constants. Returns Status::not_ready unless
  /// initialized(), and Status::unstable unless the Craig-Bampton matrices are passive
  /// (ADR-0001 3.3): every modal mass m_n > 0, the mass matrix positive definite, i.e. its
  /// Schur complement S = M_bb - sum_n M_qb,n^2 / m_n > kSchurTolerance * M_bb (from the
  /// values the bank stores), and K_bb >= 0 and finite, with M_bb > 0. In exact arithmetic the
  /// discrete residual mass M_bb - Y_bb / T is then at least S, and the boundary impedance Z at least
  /// S / T > 0; both are checked as well, on the computed values (> 0).
  ///
  /// It computes every constant before it checks, so a refused string still reports its schur_mass(),
  /// residual_mass() and Z() ("CBString::prepare refuses an indefinite Craig-Bampton mass matrix" reads
  /// them). Z and G include the dashpot's elimination while c > 0. Plan time (or in a Cluster's commit
  /// hook); O(N P^2) for the bank's Y0.
  Status prepare() noexcept {
    if (!initialized()) return Status::not_ready;
    settled_ = false;
    // 1. The added partial's weights at the interior ports, then the bank's Y0 (and its cached flows) from
    //    its current modes and weights. For a pair again after a turn, whose angle Y0 gives: one turn is
    //    enough, and the look after it finds nothing left. (A pair of which one point turns out not to keep
    //    its touches takes one round more: turn_pair. The last round never turns, so the bank ends prepared.)
    for (int pass = 0; pass < 4; ++pass) {
      place_added_mode();
      bank_.prepare();
      if (dash_->port < 0 || !dash_->pair || pass == 3 || !turn_pair()) break;
    }
    CBBoundary& bd = *bd_;
    const int b = beta_port();
    // 2. S from the stored masses and beta weights: the values the step will use.
    bool masses_ok = true;
    double coupled = 0.0;  // sum_n M_qb,n^2 / m_n
    for (int n = 0; n < bank_.modes(); ++n) {
      const double m = bank_.mass(n);
      const double w = bank_.weight(b, n);
      masses_ok = masses_ok && m > 0.0;
      coupled += w * w / m;
    }
    bd.schur_mass = bd.m_bb - coupled;
    // 3. The discrete residual mass, then Z and G (eliminate_dashpot).
    const double ybb = bank_.Y0(b, b);
    bd.residual_mass = bd.m_bb - ybb / bd.T;
    eliminate_dashpot();  // Z and G, with the dashpot's terms while c > 0
    // 4. The checks, each bound written !(x > b) or !(x >= b), so that a NaN fails it.
    if (!masses_ok || !(bd.m_bb > 0.0) || !(bd.schur_mass > kSchurTolerance * bd.m_bb))
      return Status::unstable;
    if (!(bd.k_bb >= 0.0) || !std::isfinite(bd.k_bb)) return Status::unstable;
    if (!(bd.residual_mass > 0.0) || !(bd.Z > 0.0)) return Status::unstable;
    settled_ = true;
    settled_at_ = bank_.coefficient_edits();
    return Status::ok;
  }

  // =========================================================================================================
  // The dashpot (the overview's "The dashpot"): configuration and queries
  // =========================================================================================================

  /// Put the dashpot on interior port d (-1: none), with c = 0. Configuration: call prepare()
  /// afterwards (a Cluster's prepare() does). A Cluster holding the string keeps its view of the
  /// dashpot until that prepare() or the string's next commit (its StringSlot::dash_port): the
  /// terms stay on the port it synced, now with the record's zero coefficients. With `pair` it has a second
  /// point on port d + 1 (the overview's "A pair"), and prepare() may turn the two ports' weights and psi.
  /// invalid_argument, changing nothing, unless initialized() and every port of it is an interior one (d -1:
  /// none).
  Status set_dashpot_port(int d, bool pair = false) noexcept {
    if (!initialized() || d < -1 || d >= pi_ || (pair && (d < 0 || d + 1 >= pi_)))
      return Status::invalid_argument;
    // A fresh record: c = g = G_d = 0 and no step terms, so the terms that still run add nothing.
    *dash_ = CBDashpot{};
    dash_->port = d;
    dash_->pair = pair;
    settled_ = false;
    bank_.note_change();
    return Status::ok;
  }

  /// Set the dashpot's coefficient c_kg_s (finite, >= 0) and recompute the eliminated Z, G and
  /// Y from the prepared constants (O(interior ports); the bank is not touched). On a string in
  /// a Cluster this is a change of its step constants: make it in the commit hook of
  /// Cluster::stage_string_update, so that the cluster reads the new Z and refreshes the host
  /// row and solver blocks at the same update (ADR-0002 3.7). Made outside the hook, it reaches
  /// the cluster in parts. At once: the string's own step, the dashpot terms' coefficients, and
  /// the effective admittances a step evaluates (contact entries evaluated on demand, and those of a
  /// hammer that comes back into the cluster's live set; an audited step's prediction error). At the next
  /// update that recomputes them, whether or not it commits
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
  ///
  /// Real-time safe (a commit hook runs inside a step, on the thread that steps the cluster). c is no
  /// stored-energy constant, so the change does no parametric work. Tests: "the dashpot is passive:
  /// Z' >= Z, g >= 0, and a run books its dissipation" (c = 0 restores Z bit for bit);
  /// test_dampers_review_r4.cpp's "Dampers review: a dashpot engaged outside the commit hook runs neither
  /// term until its commit".
  Status set_dashpot(double c_kg_s) noexcept BDSM_NONBLOCKING {
    if (dash_->port < 0 || !(c_kg_s >= 0.0) || !std::isfinite(c_kg_s)) return Status::invalid_argument;
    if (!bank_.prepared()) return Status::not_ready;
    dash_->c = c_kg_s;
    eliminate_dashpot();
    return Status::ok;
  }

  /// The dashpot's interior port d (-1: none).
  [[nodiscard]] int dashpot_port() const noexcept { return dash_->port; }
  /// How many points the dashpot has: 0 without one, 2 for a pair (on ports d and d + 1).
  [[nodiscard]] int dashpot_points() const noexcept { return dash_->port >= 0 ? dash_->points() : 0; }
  /// Whether interior port i is one of the dashpot's.
  [[nodiscard]] bool dashpot_at(int i) const noexcept {
    return dash_->port >= 0 && i >= dash_->port && i < dash_->port + dash_->points();
  }
  /// The dashpot's coefficient c [kg/s] (0: lifted) and, below, its gain g = (c/2) / (1 + c Y_dd / 2).
  [[nodiscard]] double dashpot() const noexcept { return dash_->c; }
  /// The gain g = (c/2) / (1 + c Y_dd / 2) [kg/s], in [0, c/2] (Y_dd >= 0); 0 while c = 0.
  [[nodiscard]] double dashpot_gain() const noexcept { return dash_->g; }
  /// A dashpot with c > 0: the per-step terms run (they are skipped while c = 0).
  [[nodiscard]] bool dashpot_engaged() const noexcept { return dash_->port >= 0 && dash_->c > 0.0; }
  /// The dashpot's state of the current step (its start flow f0 and s = f_d + ftilde_d).
  [[nodiscard]] const CBDashpot& dashpot_state() const noexcept { return *dash_; }

  /// Interior admittance of the hybrid relation, Y_ij' = Y0_ij - g Y0_id Y0_dj with the dashpot
  /// engaged, the bank's Y0_ij otherwise (i, j interior ports other than the dashpot's). A Cluster's
  /// admittance entries read it, except on a sub-stepped group's fast cluster, which forms them
  /// from the group's committed record instead (Cluster::string_y).
  ///
  /// [m/(N s)] between point ports. Evaluated on each call (per point two Y0 reads and a multiply-add), not
  /// stored.
  [[nodiscard]] double Y(int i, int j) const noexcept {
    double y = bank_.Y0(i, j);
    if (!(dash_->g > 0.0)) return y;
    for (int p = 0; p < dash_->points(); ++p)
      y = fmadd(-dash_->at(p).g * bank_.Y0(i, dash_->port + p), bank_.Y0(dash_->port + p, j), y);
    return y;
  }

  // =========================================================================================================
  // Per-step arithmetic, shared by every path
  // =========================================================================================================
  // Shared by the string's own step, StringLayout's run kernels and the Cluster (the overview's "Why
  // the per-step arithmetic is static functions"), so every path computes these bit for bit alike.
  // Each takes the records and rows it needs as arguments. Per sample; real-time safe; none allocates.

  /// The free hybrid terms of a step (ADR-0001 3.3), from the bank's port rows after its free
  /// pass (pi interior ports, beta at index pi): v_b_now, R0 and ftilde[0..pi).
  ///
  /// Phase 2, after the bank's free pass. R0 = K_bb (u_b + (T/2) v_b) + (P_free - P_now) / T -
  /// sum_i psi_i e_ext,i and ftilde_i = flow_free_i + psi_i v_b (the overview's terms); ext is the
  /// bank's known efforts row (beta's slot not read).
  static void hybrid_terms(CBBoundary& bd, int pi, const double* psi, const double* ext,
                           const double* flow_free, const double* flow_now,
                           double* ftilde) noexcept BDSM_NONBLOCKING {
    // The step starts from the last step's end velocity.
    bd.v_b_now = bd.v_b;
    double ext_psi = 0.0;
    for (int i = 0; i < pi; ++i) {
      ext_psi = fmadd(psi[i], ext[i], ext_psi);
      ftilde[i] = fmadd(psi[i], bd.v_b, flow_free[i]);
    }
    // K_bb (u_b + (T/2) v_b) + (P_free - P_now) / T, less the external efforts' lever arm.
    bd.R0 =
        fmadd(bd.k_bb, fmadd(0.5 * bd.T, bd.v_b, bd.u_b), (flow_free[pi] - flow_now[pi]) / bd.T) - ext_psi;
  }

  /// The beta port's effort for a boundary velocity change delta: minus the mean boundary
  /// acceleration.
  ///
  /// -delta / T [m/s^2]; delta [m/s].
  static double beta_effort(const CBBoundary& bd, double delta) noexcept BDSM_NONBLOCKING {
    return -delta / bd.T;
  }

  /// Rbar = Z delta + R0 + sum_i G_i e_i (interior efforts nullable).
  ///
  /// The host's force on the end over the step [N], for the solved interior efforts e_i [N] (nullptr:
  /// none) and delta [m/s]. G is the string's G row (G', with G_d' = 0, while a dashpot is engaged).
  static double reaction_of(const CBBoundary& bd, int pi, const double* G, const double* interior_efforts,
                            double delta) noexcept BDSM_NONBLOCKING {
    double r = fmadd(bd.Z, delta, bd.R0);
    if (interior_efforts != nullptr)
      for (int i = 0; i < pi; ++i) r = fmadd(G[i], interior_efforts[i], r);
    return r;
  }

  /// The dashpot's free terms on its port d (0 <= d < pi), after hybrid_terms (engaged
  /// dashpots only): f0 = f_d, s = f0 + ftilde_d, R0' = R0 - g G_d s and ftilde_i' = ftilde_i -
  /// g Y_di s for the ports i that are none of its points; for a pair the same on port d + 1. flow_now is the
  /// bank's row of start flows and y_d the bank's Y0 from its row d on (rows of pi + 1 entries).
  ///
  /// Writes each point's f0 and s (dashpot_effort and dashpot_dissipation read them) and moves bd.R0 and the
  /// other ports' ftilde; ftilde_d itself stays the undamped free flow.
  static void dashpot_free(CBBoundary& bd, CBDashpot& dp, int d, int pi, const double* psi, const double* y_d,
                           const double* flow_now, double* ftilde) noexcept BDSM_NONBLOCKING {
    const int points = dp.points();
    for (int p = 0; p < points; ++p, y_d += pi + 1) {
      CBDashPoint& at = dp.at(p);
      // f_d at the step's start, the constraint mode's psi_d v_b included.
      at.f0 = fmadd(psi[d + p], bd.v_b_now, flow_now[d + p]);
      at.s = at.f0 + ftilde[d + p];
      const double gs = at.g * at.s;
      bd.R0 = fmadd(-gs, at.G_d, bd.R0);
      for (int i = 0; i < pi; ++i)
        if (i < d || i >= d + points) ftilde[i] = fmadd(-gs, y_d[i], ftilde[i]);
    }
  }

  /// The effort of the dashpot on port d for the solved interior efforts e_int (of the ports that are none of
  /// its points) and the boundary velocity change delta, written into e_int at its points: e_d = -g (s +
  /// sum_j Y_dj e_j - G_d delta), j over those other ports.
  ///
  /// [N]. Phase 4, before the apply and before the reaction (which takes e_d through Z', R0' and G'
  /// alone). y_d is the bank's Y0 from its row d on, as in dashpot_free.
  static void dashpot_effort(const CBDashpot& dp, int d, int pi, const double* y_d, double* e_int,
                             double delta) noexcept BDSM_NONBLOCKING {
    const int points = dp.points();
    for (int p = 0; p < points; ++p, y_d += pi + 1) {
      const CBDashPoint& at = dp.at(p);
      double a = fmadd(-at.G_d, delta, at.s);
      for (int j = 0; j < pi; ++j)
        if (j < d || j >= d + points) a = fmadd(y_d[j], e_int[j], a);
      e_int[d + p] = -at.g * a;
    }
  }

  /// The dashpot's dissipation over the step, T c fbar_d^2 >= 0, with fbar_d from its start
  /// flow and the end flow f1 (constraint mode included); for a pair plus the same of its second point, whose
  /// end flow is f1_other.
  ///
  /// [J]; step_s is T [s], f1 [m/s] the end flow at d (CBString::flow_end(d)). The Cluster's audit
  /// books it (ClusterAudit::damper_dissipated, a part of its dissipated).
  static double dashpot_dissipation(const CBDashpot& dp, double step_s, double f1,
                                    double f1_other = 0.0) noexcept BDSM_NONBLOCKING {
    const double fbar = 0.5 * (dp.f0 + f1);
    const double first = step_s * dp.c * fbar * fbar;
    if (!dp.pair) return first;
    const double other = 0.5 * (dp.other.f0 + f1_other);
    return fmadd(step_s * dp.c * other, other, first);
  }

  /// Move the boundary to its end-of-step velocity (trapezoidal displacement).
  ///
  /// u_b+ = u_b + (T/2)(v_b + vb_end), v_b+ = vb_end [m/s]. Phase 4, after the modes moved.
  static void advance(CBBoundary& bd, double vb_end) noexcept BDSM_NONBLOCKING {
    bd.u_b = fmadd(0.5 * bd.T, bd.v_b + vb_end, bd.u_b);
    bd.v_b = vb_end;
  }

  // =========================================================================================================
  // Per sample: the string's own step (no allocation, no locks, BDSM_NONBLOCKING)
  // =========================================================================================================

  /// After bank().free_pass(ext): free hybrid terms R0 and ftilde for this step (with an
  /// engaged dashpot's terms: dashpot_free).
  ///
  /// Phase 2. A Cluster calls hybrid_free_with instead, with its own view of the dashpot.
  void hybrid_free() noexcept BDSM_NONBLOCKING {
    hybrid_free_with(dashpot_engaged() ? dash_->port : -1, dash_);
  }

  /// Apply solved interior efforts (pi_ values, nullable; an engaged dashpot's port is not read:
  /// its effort comes from dashpot_effort) and the boundary velocity change delta; advances the
  /// modes and the boundary state.
  ///
  /// Phase 4: e [N], delta [m/s]. The boundary ends at v_b + delta (a Cluster passes its host's actual
  /// velocity instead: advance_boundary). Audit fills the bank's last_audit().
  template <bool Audit = false>
  void apply(const double* interior_efforts, double delta) noexcept BDSM_NONBLOCKING {
    if (dashpot_engaged()) {
      // The dashpot's effort joins a copy of the interior efforts, at its points.
      double e[ModalBank<T>::kMaxPorts];
      for (int i = 0; i < pi_; ++i) e[i] = interior_efforts != nullptr ? interior_efforts[i] : 0.0;
      const int d = dash_->port;
      dashpot_effort(*dash_, d, pi_, bank_.Y0_row(d), e, delta);
      apply_modes<Audit>(e, delta);
    } else {
      apply_modes<Audit>(interior_efforts, delta);
    }
    advance_boundary(bd_->v_b + delta);
  }

  /// First half of apply(): drive the fixed-interface modes (beta effort -delta / T) with the
  /// interior efforts as given (a dashpot's included).
  ///
  /// The bank's apply with efforts {e_0 .. e_(pi-1), beta's -delta / T}; a nullptr is all zero.
  template <bool Audit = false>
  void apply_modes(const double* interior_efforts, double delta) noexcept BDSM_NONBLOCKING {
    double e[ModalBank<T>::kMaxPorts];
    for (int i = 0; i < pi_; ++i) e[i] = interior_efforts != nullptr ? interior_efforts[i] : 0.0;
    e[pi_] = beta_effort(*bd_, delta);
    bank_.template apply<Audit>(e);
  }

  /// apply_modes' efforts, kept in the bank's effort row without moving the modes: {e_0 .. e_(pi-1),
  /// beta's -delta / T}, a nullptr all zero (ModalBank::keep_efforts). For a split string's apply, by either
  /// range form of its bank (ModalBank's "The range form", or with five bank ports or more "The generic
  /// range form"): the unit that folds the string's reaction calls it once, then the bank's apply units
  /// (apply_modes_range and apply_ports_range, or apply_modes_generic and apply_ports_generic) move the modes
  /// as apply_modes would. Per sample, phase 4; real-time safe.
  void keep_efforts(const double* interior_efforts, double delta) noexcept BDSM_NONBLOCKING {
    double e[ModalBank<T>::kMaxPorts];
    for (int i = 0; i < pi_; ++i) e[i] = interior_efforts != nullptr ? interior_efforts[i] : 0.0;
    e[pi_] = beta_effort(*bd_, delta);
    bank_.keep_efforts(e);
  }

  /// Second half: move the boundary to its end-of-step velocity. A cluster passes the
  /// host port's actual velocity (times the attachment weight) rather than v_b + delta,
  /// so the string's copy of the boundary state cannot drift from the host by rounding.
  void advance_boundary(double vb_end) noexcept BDSM_NONBLOCKING { advance(*bd_, vb_end); }

  /// Force from the host on the boundary over the step, for the solved efforts and delta.
  ///
  /// Rbar [N] (reaction_of with the string's G row); the host port receives -w Rbar.
  [[nodiscard]] double reaction(const double* interior_efforts,
                                double delta) const noexcept BDSM_NONBLOCKING {
    return reaction_of(*bd_, pi_, G_.data(), interior_efforts, delta);
  }

  // =========================================================================================================
  // Queries and state (any time; indices not checked)
  // =========================================================================================================

  /// Z [kg/s] of the hybrid relation (Z' while a dashpot is engaged).
  [[nodiscard]] double Z() const noexcept { return bd_->Z; }
  /// R0 [N], this step's free reaction (R0' with an engaged dashpot's terms).
  [[nodiscard]] double R0() const noexcept { return bd_->R0; }
  /// G_i (G_i'; G_d' = 0 at an engaged dashpot's port), dimensionless.
  [[nodiscard]] double G(int i) const noexcept { return G_[static_cast<std::size_t>(i)]; }
  /// ftilde_i [m/s], this step's free end flow at interior port i (ftilde_i' with a dashpot's terms).
  [[nodiscard]] double ftilde(int i) const noexcept { return ftilde_[static_cast<std::size_t>(i)]; }
  /// Discrete boundary residual mass M_bb - Y_bb / T [kg] (what Z uses).
  [[nodiscard]] double residual_mass() const noexcept { return bd_->residual_mass; }
  /// Schur complement of the Craig-Bampton mass matrix, M_bb - sum_n M_qb,n^2 / m_n [kg]:
  /// the mass the truncated modes leave at the boundary. Positive iff M is positive definite.
  [[nodiscard]] double schur_mass() const noexcept { return bd_->schur_mass; }
  /// M_bb [kg], as set.
  [[nodiscard]] double boundary_mass() const noexcept { return bd_->m_bb; }
  /// K_bb [N/m], as set.
  [[nodiscard]] double boundary_stiffness() const noexcept { return bd_->k_bb; }
  /// u_b [m], the boundary's displacement.
  [[nodiscard]] double u_b() const noexcept { return bd_->u_b; }
  /// v_b [m/s], the boundary's velocity at the end of the last step.
  [[nodiscard]] double v_b() const noexcept { return bd_->v_b; }
  /// The boundary's velocity at the start of this step [m/s] (v_b_now, set by the free terms).
  [[nodiscard]] double v_b_start() const noexcept { return bd_->v_b_now; }

  /// Interior port flow including the constraint mode, start and end of the step.
  ///
  /// flow_now(i) = bank flow_now(i) + psi_i v_b_now [m/s at a point port].
  [[nodiscard]] double flow_now(int i) const noexcept {
    return fmadd(psi(i), bd_->v_b_now, bank_.flow_now(i));
  }
  /// flow_end(i) = bank flow_end(i) + psi_i v_b [m/s]: the end flow, the constraint mode included.
  [[nodiscard]] double flow_end(int i) const noexcept { return fmadd(psi(i), bd_->v_b, bank_.flow_end(i)); }

  /// H = 1/2 vhat^T M vhat + 1/2 qhat^T K qhat (ADR-0001 3.2).
  ///
  /// [J]: the bank's energy (its mapped stiffness), plus v_b times the coupling sum_n M_qb,n v_n (beta's
  /// cached end flow, so call it between steps), plus 1/2 M_bb v_b^2 and 1/2 K_bb u_b^2. O(N).
  [[nodiscard]] double energy() const noexcept BDSM_NONBLOCKING {
    const CBBoundary& bd = *bd_;
    const double coupling = bank_.flow_end(beta_port());  // sum_n M_qb,n v_n
    return fmadd(0.5 * bd.k_bb * bd.u_b, bd.u_b,
                 fmadd(0.5 * bd.m_bb * bd.v_b, bd.v_b, fmadd(bd.v_b, coupling, bank_.energy())));
  }

  /// Set the boundary displacement u_b [m] and velocity v_b [m/s]. On an attached string
  /// they must equal w times the host port's displacement and velocity (ADR-0001 3.4);
  /// Cluster::sync_boundaries() sets them that way.
  ///
  /// v_b_now too, so that flow_now matches the new state before the next free pass.
  void set_boundary_state(double displacement_m, double velocity_mps) noexcept BDSM_NONBLOCKING {
    bd_->u_b = displacement_m;
    bd_->v_b = velocity_mps;
    bd_->v_b_now = velocity_mps;
    bank_.note_change();  // every interior port's flow moves with v_b, though no mode does
  }
  /// Boundary at rest (u_b = v_b = 0). On a string attached to a moving host, follow it
  /// with Cluster::sync_boundaries().
  void reset_boundary() noexcept BDSM_NONBLOCKING { set_boundary_state(0.0, 0.0); }

 private:
  // =========================================================================================================
  // Internals
  // =========================================================================================================

  // The Cluster keeps each string's record and G row at hand for its per-sample loops.
  template <class U>
  friend class Cluster;

  /// hybrid_free with the free terms of the dashpot record dp on port d, or none for d = -1 (dp
  /// is then not read): the string's own step passes its engaged dashpot's port and its record, a
  /// Cluster the port its view of the dashpot holds and the record of its DashSlot (Cluster's
  /// StringSlot::dash_port; header comment): the string's own record, except on a sub-stepped
  /// group's fast cluster, whose dashpot terms run on the group's committed record of it
  /// (SubstepString::dash, substep.hpp).
  void hybrid_free_with(int d, CBDashpot* dp) noexcept BDSM_NONBLOCKING {
    hybrid_terms(*bd_, pi_, psi_.data(), bank_.external_effort_row().data(), bank_.flow_free_row().data(),
                 bank_.flow_now_row().data(), ftilde_.data());
    if (d >= 0)
      dashpot_free(*bd_, *dp, d, pi_, psi_.data(), bank_.Y0_row(d), bank_.flow_now_row().data(),
                   ftilde_.data());
  }

  /// Z and G of the hybrid relation from the prepared constants (prepare(), set_dashpot): the
  /// raw Z = (M_bb - Y_bb / T) / T + K_bb T / 4 and G_i = Y_beta,i / T - psi_i, then with a
  /// dashpot port the elimination of the header comment (g = 0 and G_d' = 0 while c = 0).
  ///
  /// O(interior ports). Real-time safe (set_dashpot runs it from a commit hook).
  void eliminate_dashpot() noexcept BDSM_NONBLOCKING {
    CBBoundary& bd = *bd_;
    const int b = beta_port();
    // 1. The undamped relation: Z from the residual mass and K_bb, G from beta's Y0 row and psi.
    const double z = fmadd(0.25 * bd.k_bb, bd.T, bd.residual_mass / bd.T);
    //    A port that keeps its touches has G = 0, written as that: what the weight leaves is rounding, and
    //    with a zero a dashpot there changes neither Z nor another port's G, whatever its c.
    for (int i = 0; i < pi_; ++i)
      G_[static_cast<std::size_t>(i)] = keeps(i) && added_steps_ == 1 ? 0.0 : bank_.Y0(b, i) / bd.T - psi(i);
    bd.Z = z;
    const int d = dash_->port;
    if (d < 0) return;
    // 2. A dashpot's points: keep the raw G_d in the record and zero it in the row, so that e_d enters Rbar
    //    through Z', R0' and G' alone (its own term in reaction_of, G_d' e_d, is zero).
    const int points = dash_->points();
    for (int p = 0; p < points; ++p) {
      dash_->at(p).G_d = G_[static_cast<std::size_t>(d + p)];
      G_[static_cast<std::size_t>(d + p)] = 0.0;
      dash_->at(p).g = 0.0;
    }
    // 3. Lifted (c = 0): g = 0, and Z and the other G stay the undamped ones, bit for bit.
    if (!(dash_->c > 0.0)) return;
    // 4. Engaged: g, Z' = Z + g G_d^2 and G_i' = G_i - g G_d Y_di (the overview's elimination), point by
    //    point: a pair's do not feel each other (turn_pair).
    const double hc = 0.5 * dash_->c;
    for (int p = 0; p < points; ++p) {
      CBDashPoint& at = dash_->at(p);
      at.g = hc / fmadd(hc, bank_.Y0(d + p, d + p), 1.0);
      const double gG = at.g * at.G_d;
      bd.Z = fmadd(gG, at.G_d, bd.Z);
      for (int i = 0; i < pi_; ++i)
        if (!dashpot_at(i))
          G_[static_cast<std::size_t>(i)] = fmadd(-gG, bank_.Y0(d + p, i), G_[static_cast<std::size_t>(i)]);
    }
  }

  /// Turn a pair's two points into those that do not feel each other within a step (the overview's "A pair"):
  /// the ports' weights and psi by the angle t, at most an eighth of a turn, at which Y0(d, d + 1) vanishes,
  /// tan 2t = 2 Y_de / (Y_dd - Y_ee). The bank is prepared; the caller prepares it again if this returns
  /// true, which says that something has changed. False where Y_de is already nothing but the weights'
  /// rounding.
  ///
  /// Both points keep their touches or neither does. A mixture of one that keeps them and one that does not
  /// would keep none, and turning would then change what each point's added partial is: so a pair with one
  /// that fails the test is denied both, and turned as it then is. Plan time or a commit hook; O(modes).
  bool turn_pair() noexcept {
    const int d = dash_->port, e = d + 1;
    if (keeps(d) != keeps(e)) {
      denied_ |= 3U << static_cast<unsigned>(d);
      return true;
    }
    const double a = bank_.Y0(d, d), b = bank_.Y0(e, e), x = bank_.Y0(d, e);
    // (After a turn the weights' rounding, the added partial's most of all, leaves up to 7 epsilon.)
    constexpr double kNone = 64.0 * static_cast<double>(std::numeric_limits<T>::epsilon());
    if (!(std::fabs(x) > kNone * std::sqrt(a * b))) return false;  // (a NaN is prepare()'s to refuse)
    const double t = 0.5 * std::atan2(a < b ? -2.0 * x : 2.0 * x, std::fabs(a - b));
    const double c = std::cos(t), s = std::sin(t);
    for (int n = 0; n < bank_.modes(); ++n) {
      const double wd = bank_.weight(d, n), we = bank_.weight(e, n);
      bank_.set_weight(d, n, fmadd(c, wd, s * we));
      bank_.set_weight(e, n, fmadd(c, we, -s * wd));
    }
    const double pd = psi(d), pe = psi(e);
    set_psi(d, fmadd(c, pd, s * pe));
    set_psi(e, fmadd(c, pe, -s * pd));
    return true;
  }

  // -- The added partial
  // --------------------------------------------------------------------------------------

  /// out[j] += sum over modes n in [first, last) of w_n c_n a_nj, for the string's added_steps_ steps j: the
  /// mean speed of interior port i in step j when the end is given a unit jump of speed at the sample's start
  /// (c_n = M_qb,n / m_n the jump that partial n takes, a_nj what is left of it on the mean of step j). From
  /// the coefficients as the bank stores them, so that the weights made of it cancel to rounding.
  void add_shares(int i, int first, int last, double* out) const noexcept BDSM_NONBLOCKING {
    for (int n = first; n < last; ++n) add_share(n, bank_.weight(i, n), out);
  }
  /// One mode's part of add_shares, for a weight w at the port.
  void add_share(int n, double w, double* out) const noexcept BDSM_NONBLOCKING {
    const double h = 0.5 * bd_->T;
    const double wc = w * bank_.weight(beta_port(), n) / bank_.mass(n);
    const double cq = bank_.c_q(n), delta = bank_.delta(n);
    // The bank's step from (q, v) = (0, 1), its velocity's mean over the step.
    double q = 0.0, v = 1.0;
    for (int j = 0; j < added_steps_; ++j) {
      const double next = v - cq * (q + h * v) - delta * v;
      out[j] = fmadd(wc, 0.5 * (v + next), out[j]);
      q += h * (v + next);
      v = next;
    }
  }
  /// The mean of the first added_steps_ entries of x.
  [[nodiscard]] double mean_of_steps(const double* x) const noexcept BDSM_NONBLOCKING {
    double s = 0.0;
    for (int j = 0; j < added_steps_; ++j) s += x[j];
    return s / added_steps_;
  }

  /// The added partial's weight at every interior port: the number that makes the port's share, the mean of
  /// the S_j less psi, zero (the overview has the equation). A port where that number is too large lies too
  /// close to the end, and so does one where the string then gives way too far (limit_give): it gets a weight
  /// of 0 there, and the step it would have on a string without the added partial. Nothing without one. Plan
  /// time (prepare()).
  void place_added_mode() noexcept {
    keeps_ = 0;
    if (added_steps_ == 0) return;
    const int last = bank_.modes() - 1;
    // The end's mass has to carry the added partial's share of it as well. Where the string's own partials
    // leave too little (a high string at a low rate, which keeps one or two), the added one does not touch
    // the end, and then nothing else either: the string steps as if it had none.
    double coupled = 0.0;
    for (int n = 0; n <= last; ++n)
      coupled += bank_.weight(beta_port(), n) * bank_.weight(beta_port(), n) / bank_.mass(n);
    if (!(bd_->m_bb - coupled > kSchurTolerance * bd_->m_bb) && bank_.weight(beta_port(), last) != 0.0)
      bank_.set_weight(beta_port(), last, 0.0);
    // What a dashpot's port has its weights scaled by for the trapezoidal rule (string_modes.hpp,
    // warp_compensate_port), at the added partial.
    const double x = 0.5 * bd_->T * std::sqrt(bank_.stiffness(last) / bank_.mass(last));
    const double loss_limit = kMaxAddedLossWeight * std::sqrt(fmadd(x, x, 1.0));
    for (int i = 0; i < pi_; ++i) {
      // 1. The shares of the string's own partials, and of the added one for a weight of 1.
      double own[kMaxSteps] = {}, unit[kMaxSteps] = {};
      add_shares(i, 0, last, own);
      add_share(last, 1.0, unit);
      double w = (psi(i) - mean_of_steps(own)) / mean_of_steps(unit);
      // 2. The test (written so that a NaN fails it).
      const bool ok = (denied_ >> static_cast<unsigned>(i) & 1U) == 0 &&
                      std::fabs(w) <= (dashpot_at(i) ? loss_limit : kMaxAddedWeight);
      if (!ok) w = 0.0;
      // (Not written when it is there already: a string prepared again has not been changed.)
      if (bank_.weight(i, last) != static_cast<double>(static_cast<T>(w))) bank_.set_weight(i, last, w);
      if (ok) keeps_ |= 1U << static_cast<unsigned>(i);
    }
  }

  /// Back to the string's own (zeroed) record, with nothing carved: the start of every init.
  void reset_storage() noexcept {
    initialized_ = false;
    settled_ = false;
    added_steps_ = 0;
    keeps_ = denied_ = 0;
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

  // =========================================================================================================
  // State and storage: the data members
  // =========================================================================================================

  ModalBank<T> bank_;         ///< the fixed-interface modes, interior ports then beta
  bool initialized_ = false;  ///< init succeeded (initialized() also asks the bank)
  bool settled_ = false;      ///< prepare() succeeded, and no psi, M_bb, K_bb or dashpot port changed since
  int pi_ = 0;                ///< interior ports; beta's index
  int added_steps_ = 0;       ///< set_added_mode(): the steps in a sample; 0: no added partial
  std::uint32_t keeps_ = 0;   ///< bit i: interior port i keeps its touches (prepare())
  std::uint32_t denied_ = 0;  ///< bit i: limit_give() found that it may not
  std::uint32_t settled_at_ = 0;       ///< the bank's count of coefficient changes at that prepare()
  CBBoundary own_;                     ///< the record of a string carved from an arena
  CBBoundary* bd_ = &own_;             ///< own_, or the record of a StringLayout segment
  StringLayout<T>* layout_ = nullptr;  ///< the layout of a layout string, else nullptr
  int segment_ = -1;                   ///< its segment there, else -1
  /// psi_i, G_i (G' with a dashpot) and this step's ftilde_i, one per interior port (one slot at least):
  /// the arena's, or the layout's rows for the segment.
  std::span<double> psi_, G_, ftilde_;
  CBDashpot own_dash_;  ///< the dashpot record of a string carved from an arena
  /// own_dash_, or the dashpot record of a StringLayout segment (contiguous, so that a run's
  /// dashpot terms read neighbouring records instead of every string object).
  CBDashpot* dash_ = &own_dash_;
};

}  // namespace bdsm
