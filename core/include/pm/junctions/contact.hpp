#pragma once
// Hunt-Crossley contact in discrete-gradient form with a safeguarded scalar Newton.
// ADR-0001 sections 5.3 and 5.4.
//
//   V(d)        = k [d]+^(a+1) / (a+1)
//   F_el(d, d+) = (V(d+) - V(d)) / (d+ - d)                     (energy-conserving)
//   Phi(d, d+)  = max(0, F_el * (1 + (c/k) (d+ - d) / T))        (damping, no adhesion)
//
// Work into the contact over a step: Phi * (d+ - d) = V(d+) - V(d) + D, with D >= 0.

#include <cmath>

#include "pm/config.hpp"
#include "pm/fp.hpp"

namespace pm {

struct ContactLaw {
  double k = 0.0;      ///< stiffness [N / m^alpha]
  double alpha = 2.5;  ///< exponent (felt 2.2-3.5; Hertz 1.5)
  double c = 0.0;      ///< Hunt-Crossley damping [N s / m^(alpha+1)]: F = k d^a + c d^a d'

  /// Finite k > 0, finite alpha >= 1 and finite c >= 0. Cluster::add_contact and
  /// Cluster::set_contact_law refuse anything else.
  [[nodiscard]] bool valid() const noexcept PM_NONBLOCKING {
    return std::isfinite(k) && k > 0.0 && std::isfinite(alpha) && alpha >= 1.0 && std::isfinite(c) &&
           c >= 0.0;
  }

  /// Law from the force at a reference compression: k = force_ref / d_ref^alpha, c = lambda k.
  /// An input out of range (force_ref or d_ref not finite and positive, the exponent not
  /// finite and >= 1, lambda not finite and >= 0), or a k or c that overflows, gives a law
  /// whose valid() is false.
  static ContactLaw from_reference(double force_ref_n, double d_ref_m, double exponent,
                                   double lambda_s_per_m) noexcept {
    ContactLaw law;
    law.alpha = exponent;
    const bool ok = std::isfinite(force_ref_n) && force_ref_n > 0.0 && std::isfinite(d_ref_m) &&
                    d_ref_m > 0.0 && std::isfinite(exponent) && exponent >= 1.0 &&
                    std::isfinite(lambda_s_per_m) && lambda_s_per_m >= 0.0;
    if (!ok) return law;  // k = 0: not valid
    law.k = force_ref_n / std::pow(d_ref_m, exponent);
    law.c = lambda_s_per_m * law.k;
    return law;
  }

  [[nodiscard]] double potential(double d) const noexcept PM_NONBLOCKING {
    return d > 0.0 ? k * std::pow(d, alpha + 1.0) / (alpha + 1.0) : 0.0;
  }

  /// Discrete-gradient elastic force and its derivative with respect to d1.
  void elastic(double d0, double d1, double& f, double& df) const noexcept PM_NONBLOCKING {
    if (d0 <= 0.0 && d1 <= 0.0) {
      f = 0.0;
      df = 0.0;
      return;
    }
    const double a = alpha;
    const double h2 = d1 - d0;
    if (d0 > 0.0 && d1 > 0.0 && std::fabs(h2) < 1e-4 * 0.5 * (d0 + d1)) {
      // Midpoint series: truncation O((h/m)^4).
      const double m = 0.5 * (d0 + d1);
      const double h = 0.5 * h2;
      const double ma2 = std::pow(m, a - 2.0);  // m^(a-2)
      const double ma = ma2 * m * m;
      f = k * (ma + a * (a - 1.0) * ma2 * h * h / 6.0);
      df = k * (fmadd(0.5 * a * ma2, m, a * (a - 1.0) * (a - 2.0) * (ma2 / m) * h * h / 12.0) +
                a * (a - 1.0) * ma2 * h / 6.0);
      return;
    }
    const double w0 = d0 > 0.0 ? std::pow(d0, a + 1.0) / (a + 1.0) : 0.0;
    const double w1 = d1 > 0.0 ? std::pow(d1, a + 1.0) / (a + 1.0) : 0.0;
    const double dw1 = d1 > 0.0 ? std::pow(d1, a) : 0.0;
    f = k * (w1 - w0) / h2;
    df = fmadd(k, dw1, -f) / h2;
  }

  /// Phi(d0, d1) with its slope dPhi/dd1 = dphi_el + F_el (c/k) / T, where dphi_el is
  /// dF_el/dd1 times the damping factor (the elastic part of the slope), and F_el itself,
  /// which stays available where Phi is clamped to zero.
  struct Eval {
    double phi = 0.0;
    double dphi = 0.0;
    double dphi_el = 0.0;
    double fe = 0.0;
  };
  [[nodiscard]] Eval eval(double d0, double d1, double T) const noexcept PM_NONBLOCKING {
    Eval e;
    double dfe = 0.0;
    elastic(d0, d1, e.fe, dfe);
    const double lam = c / k;
    const double factor = 1.0 + lam * (d1 - d0) / T;
    if (factor <= 0.0 || e.fe <= 0.0) return e;  // clamped: no adhesion
    e.phi = e.fe * factor;
    e.dphi_el = dfe * factor;
    e.dphi = e.dphi_el + e.fe * lam / T;
    return e;
  }

  /// Phi(d0, d1) and dPhi/dd1.
  void force(double d0, double d1, double T, double& f, double& df) const noexcept PM_NONBLOCKING {
    const Eval e = eval(d0, d1, T);
    f = e.phi;
    df = e.dphi;
  }

  /// Dissipation over a step that moved the compression from d0 to d1 under this law.
  [[nodiscard]] double step_dissipation(double d0, double d1, double T) const noexcept PM_NONBLOCKING {
    double fe = 0.0;
    double dfe = 0.0;
    elastic(d0, d1, fe, dfe);
    double f = 0.0;
    double df = 0.0;
    force(d0, d1, T, f, df);
    return (f - fe) * (d1 - d0);
  }
};

struct ContactSolve {
  double force = 0.0;
  int iterations = 0;
  bool converged = true;
  /// Law evaluations this call made: one per iteration, plus solve_contact's setup (the
  /// bracket's upper end and the root-side test at x = 0).
  int evaluations = 0;
};

/// Where a solve_contact that missed its tolerance stopped, for solve_contact_resume: the
/// bracket [lo, hi] around the root, the iterate the next iteration would evaluate (in the
/// bracket), the iterations done, and the loop's flags (log x allowed; next awaits its
/// confirming evaluation).
struct ContactResume {
  double lo = 0.0;
  double hi = 0.0;
  double next = 0.0;
  int iterations = 0;
  bool log_ok = false;
  bool confirm = false;
};

/// Force below which a contact force counts as zero in relative tolerances [N].
inline constexpr double kContactTinyForce = 1e-15;
/// DBL_EPSILON, for the rounding terms of the contact tolerances.
inline constexpr double kContactEps = 2.220446049250313e-16;

/// The scalar Newton's convergence test on one step from f (evaluated, residual r = R(f),
/// slope factor 1 + kappa = R'(f)) to f_new: the step is finite and below rel_tol of the
/// force, and the residual agrees with it, |r| <= 2 (1 + kappa) rel_tol f (near the root
/// |r| = (1 + kappa) |f_new - f| in both step variables). Without the residual test a tiny
/// log-x step far from the root counted as converged; without the finiteness test a step
/// that overflowed to -inf did (inf <= rel_tol inf). Once (1 + kappa) rel_tol > 1 the
/// residual test allows |r| > f and says nothing: solve_contact then confirms with one
/// more evaluation (solve_contact_confirmed).
[[nodiscard]] inline bool solve_contact_step_converged(double f, double f_new, double r, double kappa,
                                                       double rel_tol) noexcept PM_NONBLOCKING {
  const double step_scale = std::fmax(std::fabs(f_new), kContactTinyForce);
  return std::isfinite(f_new) && std::fabs(f_new - f) <= rel_tol * step_scale &&
         std::fabs(r) <= 2.0 * (1.0 + kappa) * rel_tol * std::fmax(f, kContactTinyForce);
}

/// The confirming evaluation's test, for a step that met solve_contact_step_converged where
/// (1 + kappa) rel_tol > 1: the residual at the new force is within rel_tol of the force,
/// plus the rounding of its end compression x times Phi' (dphi, x_scale = |d0| + |ddf| +
/// half_T_b f, as in the cluster's joint residual). Since R' >= 1, |f - F*| <= |r|.
[[nodiscard]] inline bool solve_contact_confirmed(double f, double r, double dphi, double x_scale,
                                                  double rel_tol) noexcept PM_NONBLOCKING {
  return std::fabs(r) <= fmadd(rel_tol, std::fmax(f, kContactTinyForce), 8.0 * kContactEps * dphi * x_scale);
}

namespace detail {

/// solve_contact's iterations: from f with the bracket [lo, hi], at most max_iter of them
/// after the `first` already done, then the passive choice if they did not converge (and
/// where they stopped, into *resume when given). log_ok allows log-x steps (c > 0 and a root
/// with x* > 0); confirm says f came from a step that met the step test with kappa >
/// 1 / rel_tol and awaits its confirming evaluation.
inline ContactSolve contact_iterate(const ContactLaw& law, double d0, double ddf, double half_T_b, double T,
                                    double lo, double hi, double f, bool log_ok, bool confirm, int first,
                                    int max_iter, double rel_tol,
                                    ContactResume* resume) noexcept PM_NONBLOCKING {
  const double c = d0 + ddf;  // end compression with F = 0
  ContactSolve out;
  out.iterations = first;
  out.converged = false;
  for (int it = 0; it < max_iter; ++it) {
    const double x = fmadd(-half_T_b, f, c);
    const ContactLaw::Eval ev = law.eval(d0, x, T);
    const double r = f - ev.phi;  // increasing in f
    if (r > 0.0)
      hi = f;
    else
      lo = f;
    out.iterations = first + it + 1;
    if (r == 0.0) {
      out.converged = true;
      break;
    }
    if (ev.phi == 0.0) {
      confirm = false;  // a clamped confirmation point has r = f: not converged
      // Clamped, r = f > 0: the root is below f. When the damping factor clamps (F_el > 0),
      // Phi is zero for x <= x_c = d0 - T k / c, i.e. for F >= f_c, and rises from the
      // boundary with slope F_el (c/k) / T: shrink the bracket to f_c and take the Newton
      // step from there. Otherwise bisect the bracket as shrunk (the midpoint of the old one
      // could lie past f_c, back in the clamped region, which then widened the bracket again).
      double f_step = -1.0;  // none
      if (ev.fe > 0.0 && law.c > 0.0) {
        const double lam = law.c / law.k;
        const double f_c = (ddf + T / lam) / half_T_b;  // x(f_c) = x_c
        if (f_c > lo && f_c < hi) hi = f_c;
        const double kd = half_T_b * ev.fe * lam / T;
        f_step = hi * kd / (1.0 + kd);  // R(f_c) = f_c, R'(f_c-) = 1 + kd
      }
      f = (f_step > lo && f_step < hi) ? f_step : 0.5 * (lo + hi);
      continue;
    }
    double f_new = f;
    const double kappa = half_T_b * ev.dphi;
    if (log_ok && kappa > 1.0 && x > 0.0 && f > 0.0 && ev.dphi_el >= ev.dphi - ev.dphi_el &&
        x * ev.dphi >= ev.phi) {
      // log-x Newton on L(x) = log Phi(x) - log((c - x) / half_T_b).
      const double L = std::log(ev.phi / f);
      const double dLdlogx = x * (ev.dphi / ev.phi + 1.0 / (c - x));
      const double x_new = x * std::exp(-L / dLdlogx);
      f_new = (c - x_new) / half_T_b;
    } else {
      f_new = f - r / (1.0 + kappa);
    }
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
    }
    // Convergence is judged on the Newton step itself, before the bracket guard: at
    // convergence the step can land within an ulp of the bracket end that was just moved
    // to f, and a strict bracket test would then bisect away from the root.
    if (solve_contact_step_converged(f, f_new, r, kappa, rel_tol)) {
      const double f_kept = std::fmin(std::fmax(f_new, lo), hi);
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
    if (!(f_new >= lo && f_new <= hi)) f_new = 0.5 * (lo + hi);
    f = f_new;
  }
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

/// Solve F = Phi(d0, d0 + ddf - half_T_b F) for the step force F >= 0.
///   d0        compression at the start of the step
///   ddf       compression increment if F = 0 (the free prediction)
///   half_T_b  (T/2) * b, with b the contact's effective admittance (Schur complement)
///   f_warm    warm start (previous step's force)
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
/// returned: F >= Phi while compressing and F <= Phi while releasing, so a single contact
/// never creates energy. Every result lies in [0, Phi(x(0))]. Such a result also writes where
/// the iterations stopped into *resume, when given, and solve_contact_resume continues them.
inline ContactSolve solve_contact(const ContactLaw& law, double d0, double ddf, double half_T_b, double T,
                                  double f_warm, int max_iter = 6, double rel_tol = 1e-9,
                                  ContactResume* resume = nullptr) noexcept PM_NONBLOCKING {
  ContactSolve out;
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
  double lo = 0.0;
  double hi = phi_hi;
  // Root side of x = 0. For d0 <= 0, Phi(d0, 0) = 0, so R(f0) = f0 > 0 with no evaluation.
  bool log_ok = c > 0.0;  // c <= 0 (with d0 > 0): every iterate ends at x <= 0
  double r_hi = 0.0;      // R(hi) when known (> 0), else 0
  if (c > 0.0) {
    const double f0 = c / half_T_b;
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
  double f = lo;
  if (f_warm > lo && f_warm < hi) {
    f = f_warm;
  } else if (lo == 0.0 && r_hi > 0.0) {
    f = hi * phi_hi / (phi_hi + r_hi);  // secant between (0, -phi_hi) and (hi, r_hi)
    if (!(f > lo && f < hi)) f = 0.5 * (lo + hi);
  } else if (f_warm >= hi) {
    f = hi;
  }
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
inline ContactSolve solve_contact_resume(const ContactLaw& law, double d0, double ddf, double half_T_b,
                                         double T, const ContactResume& from, int max_iter,
                                         double rel_tol = 1e-9,
                                         ContactResume* resume = nullptr) noexcept PM_NONBLOCKING {
  return detail::contact_iterate(law, d0, ddf, half_T_b, T, from.lo, from.hi, from.next, from.log_ok,
                                 from.confirm, from.iterations, max_iter, rel_tol, resume);
}

}  // namespace pm
