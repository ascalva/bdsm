#include "pm/resonators/mode_design.hpp"

#include <cmath>
#include <numbers>

#include "pm/fp.hpp"

namespace pm {
namespace {

constexpr double kPi = std::numbers::pi;

// From s = eps1 + eps2 and p = eps1 * eps2 (eps_i = 1 - z_i). ADR-0001 section 2.2.
Status from_eps_sums(double s, double p, double mass, double T, ModeCoeffs& out) noexcept {
  const double d4 = fmadd(-2.0, s, 4.0) + p;  // (1 + z1)(1 + z2) = 4 / Delta
  if (!(d4 > 0.0) || !(mass > 0.0) || !std::isfinite(s) || !std::isfinite(p)) return Status::invalid_argument;
  const double delta = 4.0 / d4;
  out.mass = mass;
  out.c_v = fmadd(-0.5, p, s);
  out.c_q = p / T;
  out.delta = s - p;  // 1 - z1 z2
  out.y0 = T * d4 / (4.0 * mass);
  out.stiffness = mass * p * delta / (T * T);
  out.damping = mass * (s - p) * delta / T;
  // Passivity: Omega^2 >= 0 and Sigma >= 0 (|z1 z2| <= 1).
  if (out.stiffness < 0.0 || out.damping < -1e-12 * mass / T) return Status::unstable;
  if (out.damping < 0.0) out.damping = 0.0;
  return Status::ok;
}

}  // namespace

Status design_resonant_mode(double freq_hz, double decay_per_s, double mass_kg, double fs,
                            ModeCoeffs& out) noexcept {
  if (!(fs > 0.0) || !(freq_hz > 0.0) || !(freq_hz < 0.5 * fs) || !(decay_per_s >= 0.0))
    return Status::invalid_argument;
  const double T = 1.0 / fs;
  const double theta = 2.0 * kPi * freq_hz * T;
  const double one_minus_r = -std::expm1(-decay_per_s * T);
  const double r = 1.0 - one_minus_r;
  const double sh = std::sin(0.5 * theta);
  const double four_r_sin2 = 4.0 * r * sh * sh;  // 2 r (1 - cos theta)
  const double s = fmadd(2.0, one_minus_r, four_r_sin2);
  const double p = fmadd(one_minus_r, one_minus_r, four_r_sin2);
  return from_eps_sums(s, p, mass_kg, T, out);
}

Status design_real_pole_mode(double s1, double s2, double mass_kg, double fs, ModeCoeffs& out) noexcept {
  if (!(fs > 0.0) || !(s1 <= 0.0) || !(s2 <= 0.0)) return Status::invalid_argument;
  const double T = 1.0 / fs;
  const double e1 = -std::expm1(s1 * T);
  const double e2 = -std::expm1(s2 * T);
  return from_eps_sums(e1 + e2, e1 * e2, mass_kg, T, out);
}

Status design_physical_mode(double mass_kg, double damping_kg_per_s, double stiffness_n_per_m, double fs,
                            ModeCoeffs& out) noexcept {
  if (!(mass_kg > 0.0) || !(damping_kg_per_s >= 0.0) || !(stiffness_n_per_m >= 0.0) || !(fs > 0.0))
    return Status::invalid_argument;
  const double m = mass_kg;
  const double c = damping_kg_per_s;
  const double k = stiffness_n_per_m;
  const double disc = fmadd(c, c, -(4.0 * m * k));
  if (disc < 0.0) {
    const double sigma = c / (2.0 * m);
    const double wd = std::sqrt(-disc) / (2.0 * m);
    return design_resonant_mode(wd / (2.0 * kPi), sigma, m, fs, out);
  }
  const double sq = std::sqrt(disc);
  // Real poles; the small one without cancellation.
  const double s_fast = -(c + sq) / (2.0 * m);
  const double s_slow = (c + sq) > 0.0 ? -2.0 * k / (c + sq) : 0.0;
  return design_real_pole_mode(s_slow, s_fast, m, fs, out);
}

Status design_rigid_body(double mass_kg, double fs, ModeCoeffs& out) noexcept {
  if (!(fs > 0.0)) return Status::invalid_argument;
  return from_eps_sums(0.0, 0.0, mass_kg, 1.0 / fs, out);
}

PolePair discrete_poly(const ModeCoeffs& c, double fs) noexcept {
  // [q+; v+] = A [q; v] with v+ = v - c_q (q + h v) - delta v and q+ = q + h (v + v+):
  //   A = [[1 - h c_q, h (2 - h c_q - delta)], [-c_q, 1 - h c_q - delta]],  det A = 1 - delta
  const double h = 0.5 / fs;
  const double hc = h * c.c_q;
  const double a11 = 1.0 - hc;
  const double a12 = h * (2.0 - hc - c.delta);
  const double a21 = -c.c_q;
  const double a22 = 1.0 - hc - c.delta;
  return PolePair{-(a11 + a22), fmadd(a11, a22, -(a12 * a21))};
}

}  // namespace pm
