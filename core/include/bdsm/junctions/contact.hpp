#pragma once
// -- Junctions / Contact: the felt's Hunt-Crossley law and the safeguarded solve of one contact -------------
// OBJECT:    a one-sided contact between two parts (a hammer's felt on its strings; in the case noise,
//            an impactor's felt on the case): its law (ContactLaw), the force as a function of the
//            compression and its rate, in a discrete-gradient form whose work over a step is the stored
//            potential's change plus a loss D >= 0; and the safeguarded scalar Newton that finds one
//            contact's force for a step once everything linear around it is eliminated (solve_contact).
// INVARIANT: the elastic force is a discrete gradient, F_el (d+ - d) = V(d+) - V(d) (an identity of the
//            formula; in double, to rounding); the law's loss over a step, D = (Phi - F_el)(d+ - d),
//            is >= 0, clamped or not, and Phi >= 0 (no adhesion); solve_contact's force lies in
//            [0, Phi(x(0))], and one that missed the tolerance is the passive end of its bracket or the
//            no-work force inside it, so a single contact creates no energy when its solve misses, and
//            none beyond the tolerance when it converges; nothing here allocates, locks or calls the
//            system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_contact.cpp's "discrete-gradient force conserves the potential exactly" (to
//            1e-10 relative), "damping dissipates and never creates energy, clamped or not",
//            "solve_contact converges and returns a passive force when capped", "hammer bouncing off a
//            rigid wall: restitution and energy", and the cases named below at each safeguard;
//            property: its "solve_contact on random problems over the fuzz law ranges matches
//            bisection" (120 000 problems in four families: no false convergence, no capped force that
//            does negative work) and test_fuzz.cpp's "T4 stability fuzz, double with per-step balance
//            and contact passivity"; static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests
//            wherever the compiler has it (clang 20+); and at run time CI's rtsan job.
// SEE:       ADR-0001 5.3 (the law), 5.4 (the solve, and the amendment each safeguard came with);
//            cluster.hpp (who builds the scalar problem: Cluster::contact_update, its retries, and the
//            joint solve of several contacts); case_noise.hpp (the case's impacts take the same solve);
//            block_key.hpp (a struck key in blocks, which reads the law through SmallStepLaw).
//
// A piano hammer's felt is a spring that stiffens as it is squeezed, and it loses energy as it works:
// it pushes harder while it is being compressed than while it recovers, so a strike traces a loop in
// the force-compression plane (hysteresis) whose area is the energy lost, and the hammer leaves slower
// than it came. The Hunt-Crossley law models both. With d the compression [m] (d > 0 in contact, d <= 0
// a gap) and d' its rate [m/s]:
//
//   F = k d^alpha + c d^alpha d' = k d^alpha (1 + lambda d')     for d > 0, else 0
//
//   k        stiffness [N/m^alpha]
//   alpha    exponent: 2.2-3.5 for piano felt (DESIGN.md "Hammer"), 1.5 for a Hertz contact; >= 1
//   c        damping [N s/m^(alpha+1)]; lambda = c / k [s/m] is the loss per unit compression rate
//
// The elastic part stores the potential V(d) = k [d]+^(alpha+1) / (alpha+1) [J], [d]+ = max(d, 0). The
// damping part is the elastic force times lambda d', so it vanishes with the force at first touch
// (d = 0): the force starts from zero instead of jumping to c d' as a linear dashpot's would, and it is
// larger on the way in (d' > 0) than on the way out (d' < 0). ContactLaw::from_reference sets a law
// from one measured point, k = F_ref / d_ref^alpha, and c = lambda k.
//
// The discrete law (ADR-0001 5.3). A step moves the compression from d (its start; d0 in the code) to
// d+ (its end; d1) in T = 1/fs. The step's force is
//
//   F_el(d, d+) = (V(d+) - V(d)) / (d+ - d)                        the elastic force (elastic)
//   Phi(d, d+)  = max(0, F_el(d, d+) (1 + lambda (d+ - d) / T))      the step's force (eval, force)
//
// F_el is the secant slope of V: the mean of k [s]+^alpha over the compressions s between d and d+, a
// discrete gradient, so that its work over the step is exactly the potential's change. The damping
// factor uses the step's mean rate (d+ - d) / T. As T -> 0, F_el -> k d^alpha and the factor -> 1 +
// lambda d', so Phi tends to the continuous law. The max(0, ...) clamp forbids adhesion: on a fast
// release the factor turns negative, and the continuous law would pull the parts together (a clamp
// ADR-0001 5.3 adds to DESIGN.md's law).
//
// Why the law cannot create energy (the passivity argument). Over the step the contact absorbs the work
// Phi (d+ - d). Split it:
//
//   Phi (d+ - d) = F_el (d+ - d) + (Phi - F_el)(d+ - d) = (V(d+) - V(d)) + D
//
// The first term is exactly the potential's change, for any T: the spring stores what it takes and
// gives back what it stored. The second is the loss D (step_dissipation), and it is never negative:
// - unclamped, D = lambda F_el (d+ - d)^2 / T >= 0, since F_el >= 0 (V never decreases);
// - clamped (Phi = 0), the factor is <= 0, which needs d+ < d, so D = -F_el (d+ - d) >= 0.
// A contact therefore stores V and dissipates D >= 0 at every step: it is passive, and passive parts
// joined by passive laws cannot go unstable (ADR-0001 1). That holds at the law's root; the solve below
// keeps a single contact passive when it misses the root, too.
//
// One step's problem (ADR-0001 5.4). Everything around the contact is linear (banks, strings,
// junctions), so the Cluster eliminates it: the compression's end-of-step rate is affine in the contact
// force, and the trapezoidal compression update gives the end compression
//
//   x(F) = d0 + ddf - half_T_b F
//
//   d0         the compression at the start of the step [m]
//   ddf        its increment with F = 0, the free prediction [m]; c = d0 + ddf in the solver's code
//   half_T_b   (T/2) b [m/N], with b >= 0 the contact's effective admittance (a Schur complement of
//              the linear system, in m/(N s)): how fast the contact's own force opens it
//   T          the step [s], for the damping factor
//
// The force solves F = Phi(d0, x(F)): the root of R(F) = F - Phi(d0, x(F)). Phi rises with x (the
// secant slope of the convex V rises with its end point, and the damping factor keeps it rising), and x
// falls as F rises, so R is strictly increasing, with slope R' = 1 + kappa >= 1, kappa = half_T_b Phi'.
// It has one root, in the bracket [0, Phi(x(0))], where R(0) <= 0 <= R(Phi(x(0))).
//
// The solve (solve_contact; its iterations in detail::contact_iterate), in the code's order:
//
//   1. Trivial steps. Open and unable to close (d0 <= 0 and c <= 0): R(0) = 0 exactly, so F = 0 with no
//      evaluation. Phi(c) = 0 (the free motion separates): F = 0. half_T_b <= 0 (the force cannot move
//      the compression): F = Phi(c).
//   2. Root side of x = 0. f0 = c / half_T_b ends the step at x = 0. If f0 is inside the bracket, one
//      evaluation at x = 0 exactly (none for d0 <= 0, where Phi(d0, 0) = 0; not at x(f0), which rounds)
//      gives the sign of R(f0): f0 becomes the lower end (x* < 0: the contact opens within the step) or
//      the upper end, whose residual is then known.
//   3. Start. The warm start (the caller's guess: a Cluster's first solve of a step passes its last two
//      forces extrapolated, 0 at an onset) if it lies inside the bracket; else, with f0 the upper end,
//      the secant point between (0, -Phi(c)) and (f0, R(f0)); else the bracket end on the warm start's
//      side.
//   4. Iterate, at most max_iter times (6 by default): evaluate Phi at x(f), shrink the bracket by the
//      sign of R(f), and take a Newton step in log x or in F; a step that leaves the bracket or is not
//      finite becomes a bisection. From the clamped region (Phi = 0) the step starts at the clamp's
//      boundary.
//   5. Converge on the step test (solve_contact_step_converged), with one confirming evaluation where
//      (1 + kappa) rel_tol > 1 (solve_contact_confirmed). The result is the iterate one Newton step
//      past the last evaluation, kept in the bracket: the polish every converged force gets.
//   6. Missed: return the passive end of the bracket, or the no-work force inside it (below), and write
//      where the iterations stopped into *resume, from which solve_contact_resume continues them.
//
// Why two step variables (ADR-0001 5.4). A stiff power law (kappa > 1) converges only linearly in F
// once the free prediction overshoots, by a factor of about 1 - 1/alpha per step; in log x the power law
// is nearly linear, so Newton on L(x) = log Phi(x) - log F(x), with F(x) = (c - x) / half_T_b the force
// that ends the step at x, converges where F-space Newton crawls (the T4 stability fuzz found about
// 50 000 non-convergences in 98 double scenes before; none after). Log x is taken only where it
// linearizes: kappa > 1 (stiff); the elastic part of Phi' at least its damping part (log x straightens
// the power law, not the damping factor: with felt of lambda 1 s/m the damping part dominates, and the
// energy-balance test T3 failed 15 of 63 treble runs before this condition); a log-log slope
// x Phi' / Phi >= 1 (power-law-like); x > 0, and a root with x* > 0 (log_ok). From d0 > 0 the secant
// Phi(d0, x) flattens toward V(d0) / d0 as x -> 0+ (log-log slope -> 0): there log x crawls toward
// x = 0+ and an F step converges ("solve_contact: a release past x = 0 from d0 > 0 is solved, not
// stalled (conf11)").
//
// Why the clamped region steps from its boundary. Where the damping factor clamps (F_el > 0 and
// lambda > 0), Phi = 0 for every x <= x_c = d0 - T / lambda, that is for every F >= f_c = (ddf + T /
// lambda) / half_T_b, and a Newton step from there would jump to F = 0. The bracket shrinks to f_c
// instead, where R(f_c) = f_c, and the step is Newton from f_c with the boundary's one-sided slope
// 1 + kd, kd = half_T_b F_el lambda / T (F_el from this evaluation): f = f_c kd / (1 + kd). From an
// open end (F_el = 0: d0 and x both <= 0), or where that step leaves the bracket, the bracket is
// bisected as shrunk: bisecting it before the shrink took a midpoint past f_c, back in the clamped
// region, whose evaluation moved the upper end above f_c again (ADR-0001 5.4, amended after its third
// review).
//
// Why the step test also checks the residual and finiteness (solve_contact_step_converged). Newton has
// converged when its step is below rel_tol of the force, but a small step alone proves nothing: a tiny
// log x step far from the root, crawling toward x = 0+, passed it (the review found forces up to 99.9%
// below the root flagged converged), and a log x step that overflowed to F = -inf passed inf <= rel_tol
// inf ("solve_contact: an overflowing log-x step bisects instead of converging (conf13)"). So the step
// must be finite, and the residual must agree with it: near the root |R| = (1 + kappa) |step| in both
// step variables, and the test allows twice that.
//
// Why some steps need a confirming evaluation (solve_contact_confirmed). Once (1 + kappa) rel_tol > 1
// the residual test allows |R| > F and decides nothing: a barely touching contact (d0 = 6e-12 m) whose
// root releases 0.7 um past x = 0 met it from x = 0, where kappa = 2e14, and stopped 6e-5 below the
// root. There a step is accepted only once one more evaluation, at the new force, shows |R| <= rel_tol F
// plus the rounding of x times Phi' (8 eps Phi' x_scale, x_scale = |d0| + |ddf| + half_T_b F). Since
// R' >= 1, |F - F*| <= |R| then bounds the error itself ("solve_contact: an F step with kappa > 1 /
// rel_tol converges only when confirmed (numerics D3)").
//
// Why a missed solve returns the passive end of its bracket, not its last iterate. The last iterate can
// create energy (the fuzz found a scene that blew up, so ADR-0001 5.4 departs from DESIGN.md's "keep
// the last iterate"). The bracket's ends hold the root between them, and one of them is passive, judged
// at the force returned (x falls as F rises):
// - still compressing at hi (x(hi) > d0): F = hi >= Phi >= F_el, so F (d+ - d) >= V(d+) - V(d);
// - releasing at lo (x(lo) < d0): F = lo <= Phi <= F_el, and since d+ < d the same inequality holds;
// - otherwise the bracket holds the force that leaves the compression unchanged, ddf / half_T_b, which
//   does no work at all. It is clamped into the bracket: when |ddf| is below half an ulp of d0, c rounds
//   to d0, and that force could be negative (adhesive) or above Phi(c); seen only below 1e-150 m, where
//   the clamp changes the work by less than 1e-280 J ("solve_contact: the no-work fallback stays in
//   [0, Phi(c)] when c rounds to d0 (numerics D5)").
// So every result lies in [0, Phi(x(0))], and a single contact creates no energy when its solve misses,
// nor beyond the tolerance when it converges. The Cluster counts a step whose contact solve still fails
// after its retries (Cluster::newton_failures, once per step); the energy-balance tests (T3) require
// none.
//
// Why a resume point. A missed solve's cheapest retry continues it: solve_contact_resume, from its
// bracket and next iterate, runs the iterations a longer solve would have run, so max_iter and then n
// more are the same iterations as max_iter + n at once ("solve_contact_resume continues a missed solve
// exactly"). The Cluster retries a lone contact so: 12 more, then a fresh solve from the passive end
// (Cluster::contact_update_retried; ADR-0001 5.4).
//
// The same law with more digits (SmallStepLaw). eval() divides the difference of two potentials by the way
// between them. At the top of a blow the felt hardly moves for some steps: the potentials then agree in up to
// four digits, which the difference loses, and the force is right to 1e-12 only. With m the middle of the two
// compressions and e = (d+ - d) / (2 m), the mean of k s^alpha between them is a series without differences,
//
//   F_el = k m^alpha (1 + sum_{j >= 1} C_j e^(2 j)),     C_j = binomial(alpha + 1, 2 j + 1) / (alpha + 1)
//
// whose first terms are the midpoint series of elastic(). Six of them leave less than 1e-17 as long as the
// two compressions are within 10% of their middle, which they are but for the first and last few steps of a
// blow. That takes one power instead of three. For those few steps the quotient stays, whose difference
// loses a digit there and no more; its potentials are written k d^alpha d / (alpha + 1), because alpha + 1
// itself is rounded for some felts, and as an exponent such a rounding counts by the logarithm of d (some ten
// times). None of this is in eval(), because the engine's step is held to its bits; a struck key in blocks
// (block_key.hpp) uses it.
//
// Not here: the joint solve of several contacts on shared ports, judged on their joint residual, and its
// fallbacks (cluster.hpp: Cluster::joint_residual; ADR-0001 5.4); the retries of a lone contact's
// missed solve (Cluster::contact_update_retried); the warm start's extrapolation from the last two
// forces (Cluster::solve_contacts); the contact's audit (the Cluster books the law's D and the applied
// force's F (d+ - d) - (V(d+) - V(d)) from its own eval at the actual motion: ClusterAudit); the
// hammer-to-string geometry and the felt's table (ADR-0001 5.2; string_key.hpp).

#include <array>
#include <cmath>
#include <cstddef>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"

namespace bdsm {

// ===========================================================================================================
// The law: ContactLaw
// ===========================================================================================================

/// One contact's law: Hunt-Crossley felt, F = k d^alpha (1 + lambda d') for d > 0 with lambda = c / k,
/// in the discrete-gradient form of the overview. A value type of three numbers, held by value where it
/// is used (a Cluster's contact slot: Cluster::add_contact, Cluster::set_contact_law); it owns no
/// memory. Every evaluation is const, costs a few pow calls, and is real-time safe; a law that is not
/// valid() must not be evaluated (lambda = c / k needs k > 0).
struct ContactLaw {
  double k = 0.0;      ///< stiffness [N / m^alpha]; > 0 in a valid law (the default 0 is invalid)
  double alpha = 2.5;  ///< exponent (felt 2.2-3.5; Hertz 1.5); >= 1
  double c = 0.0;      ///< Hunt-Crossley damping [N s / m^(alpha+1)]: F = k d^a + c d^a d'; >= 0

  // -- Validity and construction ----------------------------------------------------------------------------

  /// Finite k > 0, finite alpha >= 1 and finite c >= 0. Cluster::add_contact and
  /// Cluster::set_contact_law refuse anything else. Test: "contact law validation: from_reference and
  /// valid() refuse bad or non-finite input".
  [[nodiscard]] bool valid() const noexcept BDSM_NONBLOCKING {
    return std::isfinite(k) && k > 0.0 && std::isfinite(alpha) && alpha >= 1.0 && std::isfinite(c) &&
           c >= 0.0;
  }

  /// Law from the force at a reference compression: k = force_ref / d_ref^alpha, c = lambda k.
  /// An input out of range (force_ref or d_ref not finite and positive, the exponent not
  /// finite and >= 1, lambda not finite and >= 0), or a k or c that overflows, gives a law
  /// whose valid() is false.
  ///
  /// force_ref_n [N] at d_ref_m [m]; exponent alpha; lambda_s_per_m = c / k [s/m]. Plan time. A refused
  /// input leaves k = 0 (and so valid() false) with alpha set as given; d_ref = 0 once gave k = c = inf,
  /// which valid() now refuses (the test above).
  static ContactLaw from_reference(double force_ref_n, double d_ref_m, double exponent,
                                   double lambda_s_per_m) noexcept {
    ContactLaw law;
    law.alpha = exponent;
    const bool ok = std::isfinite(force_ref_n) && force_ref_n > 0.0 && std::isfinite(d_ref_m) &&
                    d_ref_m > 0.0 && std::isfinite(exponent) && exponent >= 1.0 &&
                    std::isfinite(lambda_s_per_m) && lambda_s_per_m >= 0.0;
    if (!ok) return law;  // k = 0: not valid
    // A k or c that overflows is inf (a pow that underflows to 0: a tiny d_ref with a large exponent;
    // a huge force), and valid() refuses it.
    law.k = force_ref_n / std::pow(d_ref_m, exponent);
    law.c = lambda_s_per_m * law.k;
    return law;
  }

  // -- Evaluation: the potential, the elastic force, the step's force ---------------------------------------

  /// The stored potential V(d) = k [d]+^(alpha+1) / (alpha+1) [J] at compression d [m] (0 for a gap,
  /// d <= 0). elastic() is its discrete gradient; the stored energies add it (Cluster::energy, the case
  /// noise's energy).
  [[nodiscard]] double potential(double d) const noexcept BDSM_NONBLOCKING {
    return d > 0.0 ? k * std::pow(d, alpha + 1.0) / (alpha + 1.0) : 0.0;
  }

  /// Discrete-gradient elastic force and its derivative with respect to d1.
  ///
  /// f = F_el(d0, d1) = (V(d1) - V(d0)) / (d1 - d0) [N], the mean of k [s]+^alpha over the compressions
  /// s between d0 and d1, and df = dF_el/dd1 [N/m], which the Newton uses. f >= 0 and df >= 0 (the
  /// secant slope of the convex V rises with its end point). Three forms, each where it is accurate
  /// (ADR-0001 5.3, "Numerics of F_el"): both open, the series for nearly equal compressions, the
  /// quotient otherwise. Real-time safe; at most three pow calls.
  void elastic(double d0, double d1, double& f, double& df) const noexcept BDSM_NONBLOCKING {
    // 1. Both compressions open (<= 0): no potential at either end, so no force and no slope.
    if (d0 <= 0.0 && d1 <= 0.0) {
      f = 0.0;
      df = 0.0;
      return;
    }
    const double a = alpha;
    const double h2 = d1 - d0;
    // 2. Both closed and nearly equal, |d1 - d0| < 1e-4 of their mean (d0 == d1 included): the
    //    quotient would divide a tiny difference of nearly equal potentials.
    if (d0 > 0.0 && d1 > 0.0 && std::fabs(h2) < 1e-4 * 0.5 * (d0 + d1)) {
      // Midpoint series: truncation O((h/m)^4), below 1e-16 since h/m < 5e-5. With m the mean and h
      // half the difference, F_el = k (m^a + a (a - 1) m^(a-2) h^2 / 6), the Taylor expansion of the
      // quotient about m.
      const double m = 0.5 * (d0 + d1);
      const double h = 0.5 * h2;
      const double ma2 = std::pow(m, a - 2.0);  // m^(a-2)
      const double ma = ma2 * m * m;
      f = k * (ma + a * (a - 1.0) * ma2 * h * h / 6.0);
      // Its derivative: a change of d1 moves m and h by half of it each, so df = k ((a/2) m^(a-1) +
      // a (a-1)(a-2) m^(a-3) h^2 / 12 + a (a-1) m^(a-2) h / 6); ma2 / m is m^(a-3).
      df = k * (fmadd(0.5 * a * ma2, m, a * (a - 1.0) * (a - 2.0) * (ma2 / m) * h * h / 12.0) +
                a * (a - 1.0) * ma2 * h / 6.0);
      return;
    }
    // 3. The quotient. The compressions straddle 0 (one potential is 0: nothing cancels) or differ by at
    //    least 1e-4 of their mean (at most 4 digits lost, 1e-12 relative). w0, w1 are V / k at each
    //    end and dw1 = V'(d1) / k; the secant's slope with respect to its end point is
    //    (V'(d1) - F_el) / (d1 - d0).
    const double w0 = d0 > 0.0 ? std::pow(d0, a + 1.0) / (a + 1.0) : 0.0;
    const double w1 = d1 > 0.0 ? std::pow(d1, a + 1.0) / (a + 1.0) : 0.0;
    const double dw1 = d1 > 0.0 ? std::pow(d1, a) : 0.0;
    f = k * (w1 - w0) / h2;
    df = fmadd(k, dw1, -f) / h2;
  }

  /// Phi(d0, d1) with its slope dPhi/dd1 = dphi_el + F_el (c/k) / T, where dphi_el is
  /// dF_el/dd1 times the damping factor (the elastic part of the slope), and F_el itself,
  /// which stays available where Phi is clamped to zero.
  ///
  /// One evaluation of the law: the solver's unit of cost (ContactSolve::evaluations). Where Phi is
  /// clamped, phi, dphi and dphi_el are 0 and fe still holds F_el (the clamped region's step uses it).
  struct Eval {
    double phi = 0.0;      ///< Phi(d0, d1), the step's force [N]; 0 where clamped
    double dphi = 0.0;     ///< dPhi/dd1 = dphi_el + F_el lambda / T [N/m]; 0 where clamped
    double dphi_el = 0.0;  ///< its elastic part, dF_el/dd1 times the damping factor [N/m]
    double fe = 0.0;       ///< F_el(d0, d1) [N], set also where Phi is clamped
  };

  /// Evaluate the law for a step of T [s] that moves the compression from d0 to d1 [m] (Eval).
  /// Clamped, it returns phi = dphi = dphi_el = 0 with fe set: where the damping factor
  /// 1 + lambda (d1 - d0) / T is <= 0 (a release fast enough to pull: no adhesion), or where F_el <= 0
  /// (open at both ends). Real-time safe.
  [[nodiscard]] Eval eval(double d0, double d1, double T) const noexcept BDSM_NONBLOCKING {
    Eval e;
    double dfe = 0.0;
    elastic(d0, d1, e.fe, dfe);
    // The damping factor at the step's mean compression rate (d1 - d0) / T; lam = lambda.
    const double lam = c / k;
    const double factor = 1.0 + lam * (d1 - d0) / T;
    if (factor <= 0.0 || e.fe <= 0.0) return e;  // clamped: no adhesion
    e.phi = e.fe * factor;
    // d/dd1 of F_el times the factor: the elastic part (dF_el/dd1 times the factor) plus F_el times
    // the factor's own slope, lambda / T (the damping part).
    e.dphi_el = dfe * factor;
    e.dphi = e.dphi_el + e.fe * lam / T;
    return e;
  }

  /// Phi(d0, d1) and dPhi/dd1.
  ///
  /// eval's phi and dphi [N, N/m], for callers that need only those (solve_contact's setup).
  void force(double d0, double d1, double T, double& f, double& df) const noexcept BDSM_NONBLOCKING {
    const Eval e = eval(d0, d1, T);
    f = e.phi;
    df = e.dphi;
  }

  // -- The audit: the law's loss over a step ----------------------------------------------------------------

  /// Dissipation over a step that moved the compression from d0 to d1 under this law.
  ///
  /// D = (Phi - F_el)(d1 - d0) [J], >= 0 clamped or not (the overview's passivity argument): the work
  /// the law absorbs beyond the potential's change. The case noise books it per impact
  /// (case_noise.hpp); the Cluster forms the same product from its own eval at the actual motion
  /// (ClusterAudit). Test: "damping dissipates and never creates energy, clamped or not".
  [[nodiscard]] double step_dissipation(double d0, double d1, double T) const noexcept BDSM_NONBLOCKING {
    double fe = 0.0;
    double dfe = 0.0;
    elastic(d0, d1, fe, dfe);
    double f = 0.0;
    double df = 0.0;
    force(d0, d1, T, f, df);
    return (f - fe) * (d1 - d0);
  }
};

// ===========================================================================================================
// The law for small steps of one length: SmallStepLaw
// ===========================================================================================================

/// A ContactLaw prepared for steps of tau seconds, and evaluated from the way that the felt goes in the step
/// rather than from its end: the overview's "The same law with more digits". A value of its own; it holds
/// some twenty numbers. at() is real-time safe, and so is making one from a valid law.
class SmallStepLaw {
 public:
  /// A step's force and how fast it grows with the compression at the step's end.
  struct Push {
    double force = 0.0;    ///< Phi(d, d + way) [N]
    double slope = 0.0;    ///< dPhi / d way [N/m]
    double elastic = 0.0;  ///< F_el(d, d + way) [N], also where the felt comes apart too fast to push: what
                           ///< the rounding of the force goes by
  };

  /// No law: at() must not be called.
  SmallStepLaw() noexcept = default;
  /// `law`, which is valid(), for steps of tau seconds.
  SmallStepLaw(const ContactLaw& law, double tau) noexcept BDSM_NONBLOCKING : law_(law),
                                                                              power_(law.alpha + 1.0),
                                                                              drag_(law.c / law.k / tau) {
    // C_j from C_(j-1), the binomial coefficients' own recursion; C_0 is 1. The one after the last that is
    // kept says how far the sum may be used.
    double c = 1.0;
    for (std::size_t j = 0; j <= kTerms; ++j) {
      const double i = 2.0 * static_cast<double>(j);
      c *= (power_ - (i + 1.0)) * (power_ - (i + 2.0)) / ((i + 2.0) * (i + 3.0));
      if (j == kTerms) break;
      sum_[j] = c;
      slope_[j] = (i + 2.0) * c;
    }
    // Any felt of a piano keeps kNear, and so does any exponent up to 13.
    constexpr double kOrder = 2.0 * static_cast<double>(kTerms + 1);
    if (std::fabs(c) * std::pow(kNear, kOrder) > kLeft) near_ = std::pow(kLeft / std::fabs(c), 1.0 / kOrder);
  }

  /// The law itself.
  [[nodiscard]] const ContactLaw& law() const noexcept BDSM_NONBLOCKING { return law_; }

  /// The force of a step that takes the compression from d [m] to d + way. The same number as eval()'s phi
  /// but for rounding. For the exponents of felts that is 1.5e-15 at most and 2e-16 in the mean, of the
  /// elastic force or of the force itself, whichever is larger; eval()'s is up to 1e-12, and 1e-14 in the
  /// mean. One pow call, or two at the beginning and the end of a contact.
  /// Test: test_block_key.cpp's "the felt's law in small steps is the law, to its last digits".
  [[nodiscard]] BDSM_ALWAYS_INLINE Push at(double d, double way) const noexcept BDSM_NONBLOCKING {
    const double end = d + way;
    if (d <= kOpen && end <= kOpen) return {};  // open all the time
    double fe = 0.0;                            // F_el, and its slope with the end
    double dfe = 0.0;
    const double middle = fmadd(0.5, way, d);
    if (d > 0.0 && std::fabs(way) < 2.0 * near_ * middle) [[likely]] {
      // The series: sum is what it adds to 1, slope its derivative with e, which moves with the end by
      // (1 - e) / (2 m), while m moves by 1/2.
      const double by = 0.5 / middle, e = by * way;
      const double sum = e * e * polynomial(sum_, e * e);
      const double slope = e * polynomial(slope_, e * e);
      const double edge = law_.k * std::pow(middle, law_.alpha);  // k m^alpha
      fe = fmadd(edge, sum, edge);
      dfe = by * edge * fmadd(1.0 - e, slope, fmadd(law_.alpha, sum, law_.alpha));
    } else {
      // Far apart, or one of them open: the quotient, which loses no more than a digit here.
      const double before = d > 0.0 ? std::pow(d, law_.alpha) * d / power_ : 0.0;
      const double edge = end > 0.0 ? std::pow(end, law_.alpha) : 0.0;
      const double after = end > 0.0 ? edge * end / power_ : 0.0;
      fe = law_.k * (after - before) / way;
      dfe = fmadd(law_.k, edge, -fe) / way;
    }
    const double factor = fmadd(drag_, way, 1.0);           // 1 + lambda way / tau
    if (factor <= 0.0 || fe <= 0.0) return {0.0, 0.0, fe};  // coming apart too fast: no pull
    return {fe * factor, fmadd(dfe, factor, fe * drag_), fe};
  }

 private:
  static constexpr std::size_t kTerms = 6;  ///< C_1 .. C_6
  static constexpr double kNear = 0.1;      ///< |e| up to which the series is used
  static constexpr double kLeft = 1e-17;    ///< what it may leave out
  static constexpr double kOpen = 1e-200;  ///< [m] a felt less compressed than this counts as open: it pushes
                                           ///< with nothing then, and no quotient below is one of zeros

  /// a_0 + a_1 x + .. + a_5 x^5, by pairs, so that a processor can do them side by side.
  [[nodiscard]] static double polynomial(const std::array<double, kTerms>& a,
                                         double x) noexcept BDSM_NONBLOCKING {
    const double x2 = x * x;
    return fmadd(fmadd(fmadd(a[5], x, a[4]), x2, fmadd(a[3], x, a[2])), x2, fmadd(a[1], x, a[0]));
  }

  ContactLaw law_;                      ///< k, alpha, c
  double power_ = 1.0;                  ///< alpha + 1
  double drag_ = 0.0;                   ///< lambda / tau [1/m]
  double near_ = kNear;                 ///< kNear, or less for an exponent that needs it
  std::array<double, kTerms> sum_{};    ///< C_j, j = 1 .. 6
  std::array<double, kTerms> slope_{};  ///< 2 j C_j
};

// ===========================================================================================================
// The scalar solve: its result, its resume point, its tolerances
// ===========================================================================================================

/// What one scalar solve (solve_contact, solve_contact_resume) returned. A value; the caller copies
/// what it keeps (the Cluster: the force, and the counts into its telemetry).
struct ContactSolve {
  double force = 0.0;  ///< the step force F [N], in [0, Phi(x(0))]; 0 for an open or separating step
  /// Newton iterations (law evaluations at iterates), both parts for solve_contact_resume; 0 for an
  /// open or separating step, 1 for a step settled at once (F = Phi(c), or a root exactly at x = 0).
  int iterations = 0;
  /// The tolerance was met (true for the trivial steps too); false: the force is the bracket's
  /// passive end, or the no-work force inside it (overview, "Why a missed solve returns the passive
  /// end of its bracket").
  bool converged = true;
  /// Law evaluations this call made: one per iteration, plus solve_contact's setup (the
  /// bracket's upper end and the root-side test at x = 0).
  int evaluations = 0;
};

/// Where a solve_contact that missed its tolerance stopped, for solve_contact_resume: the
/// bracket [lo, hi] around the root, the iterate the next iteration would evaluate (in the
/// bracket), the iterations done, and the loop's flags (log x allowed; next awaits its
/// confirming evaluation).
///
/// Written by a missed solve into the caller's record (nullable *resume); a value the caller holds
/// for the next call on the same problem (the same law, d0, ddf, half_T_b and T).
struct ContactResume {
  double lo = 0.0;       ///< the bracket's lower end [N]: R(lo) <= 0
  double hi = 0.0;       ///< the bracket's upper end [N]: R(hi) >= 0
  double next = 0.0;     ///< the iterate the next iteration evaluates [N], in [lo, hi]
  int iterations = 0;    ///< iterations done so far
  bool log_ok = false;   ///< log-x steps allowed (c > 0, and the root has x* > 0)
  bool confirm = false;  ///< next came from a step that met the step test and awaits confirmation
};

/// Force below which a contact force counts as zero in relative tolerances [N].
///
/// The floor of a relative tolerance's scale, max(|F|, kContactTinyForce), so that a test at F = 0
/// still has a scale; the Cluster's joint residual and the case noise use the same floor.
inline constexpr double kContactTinyForce = 1e-15;
/// DBL_EPSILON, for the rounding terms of the contact tolerances.
///
/// 2^-52. The rounding term 8 eps Phi' x_scale is Phi' times a few roundings (eps x_scale each) of the
/// end compression x: the floor below which a residual is noise (solve_contact_confirmed; the Cluster's
/// joint residual).
inline constexpr double kContactEps = 2.220446049250313e-16;

// -- Convergence tests (overview, "Why the step test also checks the residual") -----------------------------

/// The scalar Newton's convergence test on one step from f (evaluated, residual r = R(f),
/// slope factor 1 + kappa = R'(f)) to f_new: the step is finite and below rel_tol of the
/// force, and the residual agrees with it, |r| <= 2 (1 + kappa) rel_tol f (near the root
/// |r| = (1 + kappa) |f_new - f| in both step variables). Without the residual test a tiny
/// log-x step far from the root counted as converged; without the finiteness test a step
/// that overflowed to -inf did (inf <= rel_tol inf). Once (1 + kappa) rel_tol > 1 the
/// residual test allows |r| > f and says nothing: solve_contact then confirms with one
/// more evaluation (solve_contact_confirmed).
///
/// Forces in N; both scales are floored at kContactTinyForce. A function of its own, so that the two
/// false convergences it rejects are tested directly ("solve_contact: the step-convergence predicate
/// and its confirmation (conf11, conf13)"): the slope gate and the root-side test keep every
/// solve_contact input away from them.
[[nodiscard]] inline bool solve_contact_step_converged(double f, double f_new, double r, double kappa,
                                                       double rel_tol) noexcept BDSM_NONBLOCKING {
  const double step_scale = std::fmax(std::fabs(f_new), kContactTinyForce);
  return std::isfinite(f_new) && std::fabs(f_new - f) <= rel_tol * step_scale &&
         std::fabs(r) <= 2.0 * (1.0 + kappa) * rel_tol * std::fmax(f, kContactTinyForce);
}

/// The confirming evaluation's test, for a step that met solve_contact_step_converged where
/// (1 + kappa) rel_tol > 1: the residual at the new force is within rel_tol of the force,
/// plus the rounding of its end compression x times Phi' (dphi, x_scale = |d0| + |ddf| +
/// half_T_b f, as in the cluster's joint residual). Since R' >= 1, |f - F*| <= |r|.
///
/// So a confirmed force is within rel_tol F plus that rounding of the root F*. Forces in N, dphi in
/// N/m, x_scale in m. Same test: "solve_contact: the step-convergence predicate and its confirmation
/// (conf11, conf13)".
[[nodiscard]] inline bool solve_contact_confirmed(double f, double r, double dphi, double x_scale,
                                                  double rel_tol) noexcept BDSM_NONBLOCKING {
  return std::fabs(r) <= fmadd(rel_tol, std::fmax(f, kContactTinyForce), 8.0 * kContactEps * dphi * x_scale);
}

// ===========================================================================================================
// The iterations, shared by solve_contact and solve_contact_resume
// ===========================================================================================================

namespace detail {

/// solve_contact's iterations: from f with the bracket [lo, hi], at most max_iter of them
/// after the `first` already done, then the passive choice if they did not converge (and
/// where they stopped, into *resume when given). log_ok allows log-x steps (c > 0 and a root
/// with x* > 0); confirm says f came from a step that met the step test with kappa >
/// 1 / rel_tol and awaits its confirming evaluation.
///
/// The overview's steps 4 to 6, in the numbered comments below. The problem (law, d0, ddf, half_T_b,
/// T) is solve_contact's; ContactSolve::iterations counts from `first`, evaluations only this call's.
/// Real-time safe; at most max_iter law evaluations.
inline ContactSolve contact_iterate(const ContactLaw& law, double d0, double ddf, double half_T_b, double T,
                                    double lo, double hi, double f, bool log_ok, bool confirm, int first,
                                    int max_iter, double rel_tol,
                                    ContactResume* resume) noexcept BDSM_NONBLOCKING {
  const double c = d0 + ddf;  // end compression with F = 0
  ContactSolve out;
  out.iterations = first;
  out.converged = false;
  for (int it = 0; it < max_iter; ++it) {
    // 1. Evaluate the law at this iterate's end compression x(f), and shrink the bracket by the sign of
    //    R(f): R increases with f, so a positive residual puts the root below f.
    const double x = fmadd(-half_T_b, f, c);
    const ContactLaw::Eval ev = law.eval(d0, x, T);
    const double r = f - ev.phi;  // increasing in f
    if (r > 0.0)
      hi = f;
    else
      lo = f;
    out.iterations = first + it + 1;
    // 2. An exact root.
    if (r == 0.0) {
      out.converged = true;
      break;
    }
    // 3. The clamped region (overview, "Why the clamped region steps from its boundary").
    if (ev.phi == 0.0) {
      confirm = false;  // a clamped confirmation point has r = f: not converged
      // Clamped, r = f > 0: the root is below f. When the damping factor clamps (F_el > 0),
      // Phi is zero for x <= x_c = d0 - T k / law.c, i.e. for F >= f_c, and rises from the
      // boundary with slope F_el (c/k) / T: shrink the bracket to f_c and take the Newton
      // step from there. Otherwise bisect the bracket as shrunk (the midpoint of the old one
      // could lie past f_c, back in the clamped region, which then widened the bracket again).
      double f_step = -1.0;  // none
      if (ev.fe > 0.0 && law.c > 0.0) {
        const double lam = law.c / law.k;
        const double f_c = (ddf + T / lam) / half_T_b;  // x(f_c) = x_c
        if (f_c > lo && f_c < hi) hi = f_c;
        // kd: the boundary's kappa, half_T_b times the one-sided slope F_el lambda / T, with F_el from
        // this evaluation.
        const double kd = half_T_b * ev.fe * lam / T;
        f_step = hi * kd / (1.0 + kd);  // R(f_c) = f_c, R'(f_c-) = 1 + kd
      }
      f = (f_step > lo && f_step < hi) ? f_step : 0.5 * (lo + hi);
      continue;
    }
    // 4. The Newton step, in log x where that straightens the problem, else in F (overview, "Why two
    //    step variables"). The gate: log x allowed, stiff (kappa > 1), x > 0 and f > 0, the elastic
    //    part of Phi' at least its damping part (dphi - dphi_el), and a log-log slope x Phi' / Phi >= 1.
    double f_new = f;
    const double kappa = half_T_b * ev.dphi;
    if (log_ok && kappa > 1.0 && x > 0.0 && f > 0.0 && ev.dphi_el >= ev.dphi - ev.dphi_el &&
        x * ev.dphi >= ev.phi) {
      // log-x Newton on L(x) = log Phi(x) - log((c - x) / half_T_b).
      // (c - x) / half_T_b is f, so L = log(Phi / f), and dL/dlog x = x (Phi' / Phi + 1 / (c - x)).
      const double L = std::log(ev.phi / f);
      const double dLdlogx = x * (ev.dphi / ev.phi + 1.0 / (c - x));
      const double x_new = x * std::exp(-L / dLdlogx);
      f_new = (c - x_new) / half_T_b;
    } else {
      // Newton in F: R'(f) = 1 + kappa.
      f_new = f - r / (1.0 + kappa);
    }
    // 5. A pending confirmation (overview, "Why some steps need a confirming evaluation").
    if (confirm) {
      // This evaluation confirms the last step or refutes it. Confirmed: one more Newton
      // step from here (the polish every converged result gets), kept in the bracket.
      confirm = false;
      if (solve_contact_confirmed(f, r, ev.dphi, fmadd(half_T_b, f, std::fabs(d0) + std::fabs(ddf)),
                                  rel_tol)) {
        if (std::isfinite(f_new)) f = std::fmin(std::fmax(f_new, lo), hi);
        out.converged = true;
        break;
      }
      // Refuted: carry on from this evaluation as from any other.
    }
    // 6. The step test.
    // Convergence is judged on the Newton step itself, before the bracket guard: at
    // convergence the step can land within an ulp of the bracket end that was just moved
    // to f, and a strict bracket test would then bisect away from the root.
    if (solve_contact_step_converged(f, f_new, r, kappa, rel_tol)) {
      const double f_kept = std::fmin(std::fmax(f_new, lo), hi);
      // The residual test decides (1 + kappa) rel_tol <= 1: converged, with the polishing step.
      if ((1.0 + kappa) * rel_tol <= 1.0) {
        f = f_kept;
        out.converged = true;
        break;
      }
      if (f_kept != f) {  // kappa > 1 / rel_tol: evaluate at f_kept before accepting it
        f = f_kept;
        confirm = true;
        continue;
      }
      if (solve_contact_confirmed(f, r, ev.dphi, fmadd(half_T_b, f, std::fabs(d0) + std::fabs(ddf)),
                                  rel_tol)) {
        out.converged = true;  // the step does not move f: this evaluation is the confirmation
        break;
      }
      f_new = 0.5 * (lo + hi);  // no progress below an ulp of f: bisect
    }
    // 7. The safeguard: a step outside the bracket, or not finite, becomes a bisection (written as
    //    !(lo <= f_new <= hi), so that a NaN bisects).
    if (!(f_new >= lo && f_new <= hi)) f_new = 0.5 * (lo + hi);
    f = f_new;
  }
  // 8. Missed (overview, "Why a missed solve returns the passive end of its bracket"): where the
  //    iterations stopped goes into *resume first, then the force becomes the passive end, or the
  //    no-work force inside the bracket.
  if (!out.converged) {
    if (resume != nullptr) *resume = ContactResume{lo, hi, f, out.iterations, log_ok, confirm};
    // Passive choice, judged at the force actually returned (x decreases with F):
    // compressing at hi -> hi (F >= Phi >= F_el); releasing at lo -> lo (F <= Phi <= F_el);
    // otherwise the bracket contains the force that leaves the compression unchanged,
    // which does no work at all. That force is clamped into the bracket: when |ddf| is
    // below half an ulp of d0, c rounds to d0 and the tests above pass with lo = 0 for
    // either sign of ddf, so ddf / half_T_b could be negative (adhesive) or above Phi(c).
    // That happens only where the compressions underflow (below about 1e-150 m), so the
    // clamp changes the work by less than 1e-280 J and keeps 0 <= F <= Phi(c) always.
    if (fmadd(-half_T_b, hi, c) > d0)
      f = hi;
    else if (fmadd(-half_T_b, lo, c) < d0)
      f = lo;
    else
      f = std::fmin(std::fmax(ddf / half_T_b, lo), hi);
  }
  out.force = f;
  out.evaluations = out.iterations - first;
  return out;
}

}  // namespace detail

// ===========================================================================================================
// The entry points: solve_contact and solve_contact_resume
// ===========================================================================================================

/// Solve F = Phi(d0, d0 + ddf - half_T_b F) for the step force F >= 0.
///   d0        compression at the start of the step
///   ddf       compression increment if F = 0 (the free prediction)
///   half_T_b  (T/2) * b, with b the contact's effective admittance (Schur complement)
///   f_warm    warm start [N] (the Cluster: the last two forces extrapolated; below)
///
/// R(F) = F - Phi(x(F)) with x(F) = d0 + ddf - half_T_b F (end compression) is strictly
/// increasing, with its root in [0, Phi(x(0))].
///
/// Root side. The force f0 = (d0 + ddf) / half_T_b ends the step at x = 0. One law
/// evaluation at x = 0 exactly (not at x(f0), which rounds) tells on which side of x = 0
/// the root lies, and f0 becomes a bracket end. When it is the upper end its residual is
/// known, and a warm start outside the bracket starts at the secant point instead.
///
/// Step variable. Each iteration takes a Newton step in the variable that keeps the
/// problem nearly linear:
///   - log x, when all of these hold: stiff (kappa = half_T_b Phi' > 1); elastic (the
///     elastic part of Phi' at least the damping part: log x linearizes the power law,
///     not the damping factor); power-law-like (log-log slope x Phi' / Phi >= 1); x > 0
///     and a root with x* > 0. Newton on log Phi(x) - log F(x) in log x then converges
///     where F-space Newton would crawl, by a factor of about 1 - 1/alpha per step, after
///     the free prediction overshoots. log x cannot reach a root with x* <= 0, and with
///     d0 > 0 the secant Phi(d0, x) flattens as x -> 0+ (log-log slope -> 0), where log x
///     would stall and an F step converges;
///   - F otherwise.
/// A step that leaves the bracket or is not finite becomes a bisection. From the clamped
/// region (Phi = 0, where Newton would jump to F = 0) the bracket shrinks to the clamp
/// boundary and the step uses the boundary's one-sided slope.
///
/// Convergence needs a finite step below rel_tol and a residual that agrees with it
/// (solve_contact_step_converged). Where kappa > 1 / rel_tol that agreement allows a residual
/// above the force itself (an F step from x = 0 with Phi falling hyperbolically past it met
/// the step test 6e-5 from the root), so the step is confirmed by one more evaluation at the
/// new force (solve_contact_confirmed), whose residual then bounds the error. If the
/// tolerance is not met in max_iter iterations, the bracket end on the passive side is
/// returned (F >= Phi while compressing, F <= Phi while releasing), or, where the bracket holds
/// the force that leaves the compression unchanged, that force, which does no work: a missed
/// solve never creates energy. Every result lies in [0, Phi(x(0))]. Such a result also writes
/// where the iterations stopped into *resume, when given, and solve_contact_resume continues them.
///
/// Units: d0, ddf in m; half_T_b in m/N; T [s] the step, for the damping factor; f_warm in N (a
/// Cluster's first solve of a step passes the last two forces' extrapolation, 0 at an onset, or on a
/// sub-stepped rerun the previous run's force; its retries and sweeps pass the force they hold).
/// max_iter (6) and rel_tol (1e-9, DESIGN.md's) are the Cluster's kScalarIterations and kContactRelTol.
/// Per sample, on the thread that steps the cluster or the participant that runs a sub-stepped group's unit
/// in a job; real-time safe; at most max_iter + 2 law evaluations, which ContactSolve::evaluations counts and
/// the Cluster adds into its per-sample bound (test: "the contact solve's law evaluations per sample stay
/// within their bound").
inline ContactSolve solve_contact(const ContactLaw& law, double d0, double ddf, double half_T_b, double T,
                                  double f_warm, int max_iter = 6, double rel_tol = 1e-9,
                                  ContactResume* resume = nullptr) noexcept BDSM_NONBLOCKING {
  ContactSolve out;
  // 1. The trivial steps (overview, step 1).
  const double c = d0 + ddf;              // end compression with F = 0
  if (d0 <= 0.0 && c <= 0.0) return out;  // open and cannot close: R(0) = 0 exactly
  double phi_hi = 0.0;
  double dphi = 0.0;
  law.force(d0, c, T, phi_hi, dphi);
  out.evaluations = 1;
  if (!(phi_hi > 0.0)) return out;  // the free motion produces no force (separating)
  if (!(half_T_b > 0.0)) {          // the contact cannot move the system: F = Phi(c)
    out.force = phi_hi;
    out.iterations = 1;
    return out;
  }
  // 2. The bracket [0, Phi(c)]: R(0) = -Phi(c) < 0, and R(Phi(c)) >= 0 since x(Phi(c)) <= c.
  double lo = 0.0;
  double hi = phi_hi;
  // 3. Root side of x = 0. For d0 <= 0, Phi(d0, 0) = 0, so R(f0) = f0 > 0 with no evaluation.
  bool log_ok = c > 0.0;  // c <= 0 (with d0 > 0): every iterate ends at x <= 0
  double r_hi = 0.0;      // R(hi) when known (> 0), else 0
  if (c > 0.0) {
    const double f0 = c / half_T_b;
    // Only an f0 inside the bracket needs the test: f0 >= hi means every force in it ends at x >= 0.
    if (f0 < hi) {
      double p0 = 0.0;
      double dp0 = 0.0;
      if (d0 > 0.0) {
        law.force(d0, 0.0, T, p0, dp0);
        ++out.evaluations;
      }
      const double r0 = f0 - p0;
      if (r0 < 0.0) {
        lo = f0;  // the contact releases fully within the step: x* < 0
        log_ok = false;
      } else if (r0 == 0.0) {
        out.force = f0;
        out.iterations = 1;
        return out;
      } else {
        hi = f0;
        r_hi = r0;
      }
    }
  }
  // 4. The start: the warm start inside the bracket; else the secant point when f0 is the upper end
  //    (its residual known); else the bracket end on the warm start's side.
  double f = lo;
  if (f_warm > lo && f_warm < hi) {
    f = f_warm;
  } else if (lo == 0.0 && r_hi > 0.0) {
    f = hi * phi_hi / (phi_hi + r_hi);  // secant between (0, -phi_hi) and (hi, r_hi)
    if (!(f > lo && f < hi)) f = 0.5 * (lo + hi);
  } else if (f_warm >= hi) {
    f = hi;
  }
  // 5. The iterations; their evaluations and the setup's add up.
  const int setup = out.evaluations;
  out = detail::contact_iterate(law, d0, ddf, half_T_b, T, lo, hi, f, log_ok, false, 0, max_iter, rel_tol,
                                resume);
  out.evaluations += setup;
  return out;
}

/// Continue a solve_contact that missed its tolerance on the same problem from where it
/// stopped (`from`, which it wrote), for at most max_iter more iterations: the same
/// iterations as a solve_contact given max_iter more. iterations counts both parts, evaluations
/// this call's; a result that misses again writes where it stopped into *resume, when given.
///
/// The problem (law, d0, ddf, half_T_b, T) must be the one `from` came from: the Cluster passes the
/// same contact's with the other forces unchanged (Cluster::contact_resume). Per sample; real-time
/// safe. Test: "solve_contact_resume continues a missed solve exactly".
inline ContactSolve solve_contact_resume(const ContactLaw& law, double d0, double ddf, double half_T_b,
                                         double T, const ContactResume& from, int max_iter,
                                         double rel_tol = 1e-9,
                                         ContactResume* resume = nullptr) noexcept BDSM_NONBLOCKING {
  return detail::contact_iterate(law, d0, ddf, half_T_b, T, from.lo, from.hi, from.next, from.log_ok,
                                 from.confirm, from.iterations, max_iter, rel_tol, resume);
}

}  // namespace bdsm
