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

  [[nodiscard]] double potential(double d) const noexcept {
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
      df = k * (0.5 * a * ma2 * m + a * (a - 1.0) * (a - 2.0) * (ma2 / m) * h * h / 12.0 +
                a * (a - 1.0) * ma2 * h / 6.0);
      return;
    }
    const double w0 = d0 > 0.0 ? std::pow(d0, a + 1.0) / (a + 1.0) : 0.0;
    const double w1 = d1 > 0.0 ? std::pow(d1, a + 1.0) / (a + 1.0) : 0.0;
    const double dw1 = d1 > 0.0 ? std::pow(d1, a) : 0.0;
    f = k * (w1 - w0) / h2;
    df = (k * dw1 - f) / h2;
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
};

/// Force below which a contact force counts as zero in relative tolerances [N].
inline constexpr double kContactTinyForce = 1e-15;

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
/// Convergence needs a finite step below rel_tol and a residual that agrees with it. If the
/// tolerance is not met in max_iter iterations, the bracket end on the passive side is
/// returned: F >= Phi while compressing and F <= Phi while releasing, so a single contact
/// never creates energy.
inline ContactSolve solve_contact(const ContactLaw& law, double d0, double ddf, double half_T_b, double T,
                                  double f_warm, int max_iter = 6,
                                  double rel_tol = 1e-9) noexcept PM_NONBLOCKING {
  ContactSolve out;
  const double c = d0 + ddf;              // end compression with F = 0
  if (d0 <= 0.0 && c <= 0.0) return out;  // open and cannot close: R(0) = 0 exactly
  double phi_hi = 0.0;
  double dphi = 0.0;
  law.force(d0, c, T, phi_hi, dphi);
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
      if (d0 > 0.0) law.force(d0, 0.0, T, p0, dp0);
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
  out.converged = false;
  for (int it = 0; it < max_iter; ++it) {
    const double x = c - half_T_b * f;
    const ContactLaw::Eval ev = law.eval(d0, x, T);
    const double r = f - ev.phi;  // increasing in f
    if (r > 0.0)
      hi = f;
    else
      lo = f;
    out.iterations = it + 1;
    if (r == 0.0) {
      out.converged = true;
      break;
    }
    if (ev.phi == 0.0) {
      // Clamped, r = f > 0: the root is below f. When the damping factor clamps (F_el > 0),
      // Phi is zero for x <= x_c = d0 - T k / c, i.e. for F >= f_c, and rises from the
      // boundary with slope F_el (c/k) / T: shrink the bracket to f_c and take the Newton
      // step from there. Otherwise bisect.
      double f_next = 0.5 * (lo + hi);
      if (ev.fe > 0.0 && law.c > 0.0) {
        const double lam = law.c / law.k;
        const double f_c = (ddf + T / lam) / half_T_b;  // x(f_c) = x_c
        if (f_c > lo && f_c < hi) hi = f_c;
        const double kd = half_T_b * ev.fe * lam / T;
        const double f_step = hi * kd / (1.0 + kd);  // R(f_c) = f_c, R'(f_c-) = 1 + kd
        if (f_step > lo && f_step < hi) f_next = f_step;
      }
      f = f_next;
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
    // Convergence is judged on the Newton step itself, before the bracket guard: at
    // convergence the step can land within an ulp of the bracket end that was just moved
    // to f, and a strict bracket test would then bisect away from the root. The residual
    // must agree with the step (|r| = (1 + kappa) |step| near the root in both variables):
    // a log-x step can be tiny far from the root, where x -> 0+, or overflow to -inf.
    const double step_scale = std::fmax(std::fabs(f_new), kContactTinyForce);
    if (std::isfinite(f_new) && std::fabs(f_new - f) <= rel_tol * step_scale &&
        std::fabs(r) <= 2.0 * (1.0 + kappa) * rel_tol * std::fmax(f, kContactTinyForce)) {
      f = std::fmin(std::fmax(f_new, lo), hi);
      out.converged = true;
      break;
    }
    if (!(f_new >= lo && f_new <= hi)) f_new = 0.5 * (lo + hi);
    f = f_new;
  }
  if (!out.converged) {
    // Passive choice, judged at the force actually returned (x decreases with F):
    // compressing at hi -> hi (F >= Phi >= F_el); releasing at lo -> lo (F <= Phi <= F_el);
    // otherwise the bracket contains the force that leaves the compression unchanged,
    // which does no work at all.
    if (c - half_T_b * hi > d0)
      f = hi;
    else if (c - half_T_b * lo < d0)
      f = lo;
    else
      f = ddf / half_T_b;
  }
  out.force = f;
  return out;
}

}  // namespace pm
