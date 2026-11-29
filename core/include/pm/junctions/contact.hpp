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

  [[nodiscard]] bool valid() const noexcept { return k > 0.0 && alpha >= 1.0 && c >= 0.0; }

  /// Law from the force at a reference compression: k = force_ref / d_ref^alpha, c = lambda k.
  static ContactLaw from_reference(double force_ref_n, double d_ref_m, double alpha,
                                   double lambda_s_per_m) noexcept {
    ContactLaw law;
    law.alpha = alpha;
    law.k = force_ref_n / std::pow(d_ref_m, alpha);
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

  /// Phi(d0, d1) and dPhi/dd1.
  void force(double d0, double d1, double T, double& f, double& df) const noexcept PM_NONBLOCKING {
    double fe = 0.0;
    double dfe = 0.0;
    elastic(d0, d1, fe, dfe);
    const double lam = c / k;
    const double factor = 1.0 + lam * (d1 - d0) / T;
    if (factor <= 0.0 || fe <= 0.0) {
      f = 0.0;
      df = 0.0;
      return;
    }
    f = fe * factor;
    df = dfe * factor + fe * lam / T;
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

/// Solve F = Phi(d0, d0 + ddf - half_T_b F) for the step force F >= 0.
///   d0        compression at the start of the step
///   ddf       compression increment if F = 0 (the free prediction)
///   half_T_b  (T/2) * b, with b the contact's effective admittance (Schur complement)
///   f_warm    warm start (previous step's force)
///
/// R(F) = F - Phi(x(F)) with x(F) = d0 + ddf - half_T_b F (end compression) is strictly
/// increasing, with its root in [0, Phi(x(0))]. Each iteration takes a Newton step in the
/// variable that keeps the problem nearly linear:
///   - soft (kappa = half_T_b Phi' <= 1): Newton on R in F;
///   - stiff (kappa > 1, x > 0): Newton on log Phi(x) - log F(x) in log x, which turns the
///     power law into a near-linear function (F-space Newton converges only linearly,
///     by a factor of about 1 - 1/alpha per step, when the free prediction overshoots).
/// Steps leaving the bracket become bisections. If the tolerance is not met in max_iter
/// iterations, the bracket end on the passive side is returned: F >= Phi while
/// compressing and F <= Phi while releasing, so the contact never creates energy.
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
  double f = f_warm > lo && f_warm < hi ? f_warm : (f_warm >= hi ? hi : lo);
  constexpr double kTinyForce = 1e-15;
  out.converged = false;
  for (int it = 0; it < max_iter; ++it) {
    const double x = c - half_T_b * f;
    double phi = 0.0;
    double dp = 0.0;
    law.force(d0, x, T, phi, dp);
    const double r = f - phi;  // increasing in f
    if (r > 0.0)
      hi = f;
    else
      lo = f;
    out.iterations = it + 1;
    if (r == 0.0) {
      out.converged = true;
      break;
    }
    double f_new = f;
    const double kappa = half_T_b * dp;
    if (kappa > 1.0 && x > 0.0 && phi > 0.0 && f > 0.0) {
      // log-x Newton on L(x) = log Phi(x) - log((c - x) / half_T_b).
      const double L = std::log(phi / f);
      const double dLdlogx = x * (dp / phi + 1.0 / (c - x));
      const double x_new = x * std::exp(-L / dLdlogx);
      f_new = (c - x_new) / half_T_b;
    } else {
      f_new = f - r / (1.0 + kappa);
    }
    // Convergence is judged on the Newton step itself, before the bracket guard: at
    // convergence the step can land within an ulp of the bracket end that was just
    // moved to f, and a strict bracket test would then bisect away from the root.
    if (std::fabs(f_new - f) <= rel_tol * std::fmax(std::fabs(f_new), kTinyForce)) {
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
