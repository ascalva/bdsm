// -- Resonators / Orthotropic plate (implementation): the stand-in plate's closed forms ---------------------
// OBJECT:    the arithmetic of orthotropic_plate.hpp: the spec's validation, the rigidities, the modes'
//            enumeration and sort, the directional stiffness, the modal density's quadrature, the
//            bending wavenumber, the line averages and the far-field factor.
// INVARIANT: the enumeration finds every mode at or below the cap, once, and none above; each closed form
//            is the header's; the results agree with the Python reference to rounding where the
//            arithmetic is the same (rigidities, modes) and within 1e-12 where the method differs (the
//            density's quadrature, the wavenumber's fourth root); nothing allocates.
// ENFORCED:  test: orthotropic_plate.hpp's (test_board_standin.cpp's five plate tests;
//            tests/python/test_board_standin.py's test_cpp_matches_the_python_reference; test_realtime.cpp's
//            "T5 no allocation in board_standin_generate (a control-rate regeneration)").
// SEE:       orthotropic_plate.hpp (the plate, the formulas, the units and each function's contract);
//            tools/bdsmtools/fem/board_standin.py (the Python reference).
//
// The plate, its symbols and units are orthotropic_plate.hpp's overview. Each definition below says how
// it computes, and why where the form matters.

#include "bdsm/resonators/orthotropic_plate.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

// Plan-time and control-rate code, not the audio path (a regeneration of the board allocates nothing).
// The arithmetic mirrors tools/bdsmtools/fem/board_standin.py operation by operation, with no fused
// multiply-adds, so the rigidities and the modes agree with it to rounding (within 1e-15 and 1e-14:
// tests/python/test_board_standin.py's test_cpp_matches_the_python_reference). Two functions take
// another method: plate_modal_density a periodic trapezoid rule where the reference takes adaptive
// quadrature, and plate_bending_wavenumber two square roots where it takes a 0.25 power; there the two
// agree within 1e-12 (the density) and 1e-13 (kappa_hb, which the wavenumber sets).

namespace bdsm {
namespace {

constexpr double kPi = std::numbers::pi;  // pi in double

/// Finite and positive: the test validate and plate_rigidities apply to each quantity that must be > 0.
bool finite_positive(double v) noexcept { return std::isfinite(v) && v > 0.0; }

/// sin(u) / u, with the series 1 - u^2 / 6 for |u| < 1e-4: the quotient's 0 / 0 at u = 0 is avoided,
/// and the series' truncation, u^4 / 120 < 1e-18, is below rounding there. The Python reference
/// switches at the same 1e-4.
double sinc(double u) noexcept {
  if (std::fabs(u) < 1.0e-4) return 1.0 - u * u / 6.0;
  return std::sin(u) / u;
}

/// The mode's frequency [Hz], sqrt(omega^2) / (2 pi), crown included.
double mode_freq(const PlateRigidities& r, double kx, double ky) noexcept {
  return std::sqrt(plate_mode_omega2(r, kx, ky)) / (2.0 * kPi);
}

}  // namespace

// -- Validation and rigidities ------------------------------------------------------------------------------

/// The header's refusals, in order: every quantity that must be positive (dimensions, density, the
/// three moduli, both rib factors, the crown modulus, the cap), then nu_xy, R_c and eta >= 0, then
/// nu_xy nu_yx < 1, so that d = 1 - nu_xy nu_yx > 0. Each bound is written so that a NaN fails it.
Status validate(const OrthotropicPlateSpec& p) noexcept {
  const double positive[] = {p.length_x_m,      p.width_y_m,        p.thickness_m, p.density_kg_m3,
                             p.youngs_x_pa,     p.youngs_y_pa,      p.shear_xy_pa, p.rib_stiffness_factor,
                             p.rib_mass_factor, p.crown_modulus_pa, p.max_freq_hz};
  for (const double v : positive)
    if (!finite_positive(v)) return Status::invalid_argument;
  if (!std::isfinite(p.poisson_xy) || !(p.poisson_xy >= 0.0)) return Status::invalid_argument;
  if (!std::isfinite(p.crown_radius_m) || !(p.crown_radius_m >= 0.0)) return Status::invalid_argument;
  if (!std::isfinite(p.loss_factor) || !(p.loss_factor >= 0.0)) return Status::invalid_argument;
  const double nu_yx = p.poisson_xy * p.youngs_y_pa / p.youngs_x_pa;
  if (!(p.poisson_xy * nu_yx < 1.0)) return Status::invalid_argument;
  return Status::ok;
}

/// The overview's rigidities from a valid spec: I = h^3 / 12, d = 1 - nu_xy nu_yx, D_x = E_x I / d,
/// D_y = rib E_y I / d, H = nu_xy E_y I / d + 2 G_xy I (the ribs stiffen D_y only, so H takes the bare
/// E_y I / d), rho h = rho h rib_mass, M = rho h a b, and omega_c^2 = E_c h / (rho h R_c^2), 0 for a flat
/// plate. Written into out only once every value has passed: a derived value that overflows refuses.
Status plate_rigidities(const OrthotropicPlateSpec& p, PlateRigidities& out) noexcept {
  if (const Status s = validate(p); s != Status::ok) return s;
  const double i3 = p.thickness_m * p.thickness_m * p.thickness_m / 12.0;
  const double nu_yx = p.poisson_xy * p.youngs_y_pa / p.youngs_x_pa;
  const double d = 1.0 - p.poisson_xy * nu_yx;
  PlateRigidities r;
  r.dx_n_m = p.youngs_x_pa * i3 / d;
  const double dy_bare = p.youngs_y_pa * i3 / d;
  r.dy_n_m = p.rib_stiffness_factor * dy_bare;
  r.hc_n_m = p.poisson_xy * dy_bare + 2.0 * p.shear_xy_pa * i3;
  r.rho_h_kg_m2 = p.density_kg_m3 * p.thickness_m * p.rib_mass_factor;
  r.mass_kg = r.rho_h_kg_m2 * p.length_x_m * p.width_y_m;
  r.crown_omega2 = 0.0;
  if (p.crown_radius_m > 0.0)
    r.crown_omega2 =
        p.crown_modulus_pa * p.thickness_m / (r.rho_h_kg_m2 * p.crown_radius_m * p.crown_radius_m);
  if (!finite_positive(r.dx_n_m) || !finite_positive(r.dy_n_m) || !finite_positive(r.rho_h_kg_m2) ||
      !finite_positive(r.mass_kg) || !std::isfinite(r.hc_n_m) || !std::isfinite(r.crown_omega2))
    return Status::invalid_argument;
  out = r;
  return Status::ok;
}

// -- Modes --------------------------------------------------------------------------------------------------

/// (D_x kx^4 + 2 H kx^2 ky^2 + D_y ky^4) / (rho h) + omega_c^2 [1/s^2], left to right as the Python
/// reference's mode_omega2.
double plate_mode_omega2(const PlateRigidities& r, double kx, double ky) noexcept {
  const double kx2 = kx * kx;
  const double ky2 = ky * ky;
  const double num = r.dx_n_m * kx2 * kx2 + 2.0 * r.hc_n_m * kx2 * ky2 + r.dy_n_m * ky2 * ky2;
  return num / r.rho_h_kg_m2 + r.crown_omega2;
}

namespace {

// Enumerates the modes at or below fmax in (i, j) order; writes those that fit into out.
// Returns the count, or -1 past kMaxPlateModes.
//
/// Why the two breaks find every mode: omega^2 rises with kx at fixed ky and with ky at fixed kx (D_x,
/// D_y and H > 0), so in row i the modes at or below fmax are j = 1 .. the first j above it, and once
/// a row's first mode (j = 1) is above fmax every later row's is too. Each row counts at least its j = 1
/// mode, so the count reaches kMaxPlateModes before i can run away. Every mode is counted, those beyond
/// out's size are not written (plate_mode_count passes an empty span).
int enumerate_modes(const OrthotropicPlateSpec& p, const PlateRigidities& r, double fmax,
                    std::span<PlateMode> out) noexcept {
  const double a = p.length_x_m;
  const double b = p.width_y_m;
  const double m4 = r.mass_kg / 4.0;
  int count = 0;
  for (int i = 1;; ++i) {
    const double kx = static_cast<double>(i) * kPi / a;
    if (mode_freq(r, kx, kPi / b) > fmax) break;
    for (int j = 1;; ++j) {
      const double ky = static_cast<double>(j) * kPi / b;
      const double f = mode_freq(r, kx, ky);
      if (f > fmax) break;
      if (count >= kMaxPlateModes) return -1;
      if (std::cmp_less(count, out.size())) {
        PlateMode& m = out[static_cast<std::size_t>(count)];
        m.i = i;
        m.j = j;
        m.kx_rad_m = kx;
        m.ky_rad_m = ky;
        m.freq_hz = f;
        // sigma = eta omega / 2, from the frequency as the reference computes it.
        const double w = 2.0 * kPi * f;
        m.decay_per_s = 0.5 * p.loss_factor * w;
        m.mass_kg = m4;
      }
      ++count;
    }
  }
  return count;
}

}  // namespace

/// The count alone: the enumeration into an empty span. -1 for a spec plate_rigidities refuses, a cap
/// that is not finite and positive, or more than kMaxPlateModes.
int plate_mode_count(const OrthotropicPlateSpec& p, double max_freq_hz) noexcept {
  PlateRigidities r;
  if (plate_rigidities(p, r) != Status::ok || !finite_positive(max_freq_hz)) return -1;
  return enumerate_modes(p, r, max_freq_hz, {});
}

/// The enumeration into out, then a sort of out[0, count) by (frequency, i, j). count is set before the
/// size check, so a short span reports what it needed.
Status plate_modes(const OrthotropicPlateSpec& p, double max_freq_hz, std::span<PlateMode> out,
                   int& count) noexcept {
  count = 0;
  PlateRigidities r;
  if (const Status s = plate_rigidities(p, r); s != Status::ok) return s;
  if (!finite_positive(max_freq_hz)) return Status::invalid_argument;
  const int n = enumerate_modes(p, r, max_freq_hz, out);
  if (n < 0) return Status::invalid_argument;
  count = n;
  if (std::cmp_greater(n, out.size())) return Status::invalid_argument;
  // std::sort is in place (no allocation); (frequency, i, j) is a total order on distinct modes.
  std::sort(out.begin(), out.begin() + n, [](const PlateMode& x, const PlateMode& y) {
    if (x.freq_hz != y.freq_hz) return x.freq_hz < y.freq_hz;
    if (x.i != y.i) return x.i < y.i;
    return x.j < y.j;
  });
  return Status::ok;
}

// -- Directional stiffness, modal density, bending wavenumber -----------------------------------------------

/// D(theta) = D_x c^4 + 2 H c^2 s^2 + D_y s^4 [N m], c = cos theta, s = sin theta.
double plate_stiffness_at(const PlateRigidities& r, double theta) noexcept {
  const double c = std::cos(theta);
  const double s = std::sin(theta);
  const double c2 = c * c;
  const double s2 = s * s;
  return r.dx_n_m * c2 * c2 + 2.0 * r.hc_n_m * c2 * s2 + r.dy_n_m * s2 * s2;
}

/// n = (a b / pi) sqrt(rho h) int_0^(pi/2) D(theta)^-1/2 dtheta [1/Hz], the integral by the periodic
/// trapezoid rule on kN = 256 points over a period (the comment below says why that is exact to
/// rounding). 0 for a spec plate_rigidities refuses.
double plate_modal_density(const OrthotropicPlateSpec& p) noexcept {
  PlateRigidities r;
  if (plate_rigidities(p, r) != Status::ok) return 0.0;
  // D(theta)^-1/2 is smooth and pi-periodic, symmetric about pi/2: int_0^(pi/2) is half the
  // integral over a period, which the trapezoid rule converges on geometrically. 64 points
  // reach rounding (4e-16) on the stand-in, the bare plate, ribs x100 and E_y / E_x = 1/50.
  // The rule takes kN = 256 points, four times that: the points theta_k = pi k / kN over [0, pi), each
  // of weight pi / kN, and the half of that sum for [0, pi/2].
  constexpr int kN = 256;
  double sum = 0.0;
  for (int k = 0; k < kN; ++k) sum += 1.0 / std::sqrt(plate_stiffness_at(r, kPi * k / kN));
  const double integral = 0.5 * kPi / kN * sum;
  return p.length_x_m * p.width_y_m / kPi * std::sqrt(r.rho_h_kg_m2) * integral;
}

/// k = (omega^2 rho h / D(theta))^(1/4) [rad/m], omega = 2 pi freq_hz, as two square roots.
double plate_bending_wavenumber(const PlateRigidities& r, double freq_hz, double theta) noexcept {
  const double w = 2.0 * kPi * freq_hz;
  return std::sqrt(std::sqrt(w * w * r.rho_h_kg_m2 / plate_stiffness_at(r, theta)));
}

// -- Line averages and the far field ------------------------------------------------------------------------

/// The mean over the piece of phi = sin(kx x) sin(ky y) and its slopes, in closed form (the comment
/// below derives it); a piece of zero length gives the point values (sinc(0) = 1).
ShapeAverage plate_piece_average(const PlateMode& m, double x0, double y0, double x1, double y1) noexcept {
  // sin(kx x) sin(ky y) = (cos(kx x - ky y) - cos(kx x + ky y)) / 2 along x0 + t dx, y0 + t dy:
  // each cosine averages to its midpoint value times sinc of half its phase change.
  // (Over t in [0, 1] a phase c + (t - 1/2) D averages cos to cos(c) sinc(D / 2), and sin to
  // sin(c) sinc(D / 2); the slopes kx cos(kx x) sin(ky y) and ky sin(kx x) cos(ky y) split the same way
  // into the sines of the two phases.)
  const double kx = m.kx_rad_m;
  const double ky = m.ky_rad_m;
  const double dx = x1 - x0;
  const double dy = y1 - y0;
  const double xm = 0.5 * (x0 + x1);
  const double ym = 0.5 * (y0 + y1);
  const double cm = kx * xm - ky * ym;
  const double cp = kx * xm + ky * ym;
  const double sm = sinc(0.5 * (kx * dx - ky * dy));
  const double sp = sinc(0.5 * (kx * dx + ky * dy));
  ShapeAverage a;
  a.phi = 0.5 * (std::cos(cm) * sm - std::cos(cp) * sp);
  a.dphi_dx = 0.5 * kx * (std::sin(cp) * sp - std::sin(cm) * sm);
  a.dphi_dy = 0.5 * ky * (std::sin(cp) * sp + std::sin(cm) * sm);
  return a;
}

/// int_0^L sin(m pi x / L) e^(i gamma (x - L/2)) dx as (re, im), in closed form (the comment below);
/// odd m gives a real factor, even m an imaginary one, each with the sign of i^m's real or imaginary
/// part. m >= 1.
void plate_far_field_1d(int m, double length_m, double gamma, double& re, double& im) noexcept {
  // sin(k x) = (e^(ikx) - e^(-ikx)) / 2i, k L / 2 = m pi / 2: the integral is
  // (L / 2i)[i^m sinc(u+) - i^-m sinc(u-)], u+- = gamma L / 2 +- m pi / 2.
  const double half = 0.5 * m * kPi;
  const double up = sinc(0.5 * gamma * length_m + half);
  const double um = sinc(0.5 * gamma * length_m - half);
  if (m % 2 == 1) {
    // Odd m: i^m = i (-1)^((m-1)/2) and i^-m its conjugate, so the bracket is i (-1)^((m-1)/2) (up + um).
    const double sign = ((m - 1) / 2) % 2 == 0 ? 1.0 : -1.0;
    re = 0.5 * length_m * sign * (up + um);
    im = 0.0;
  } else {
    // Even m: i^m = i^-m = (-1)^(m/2), so the bracket is (-1)^(m/2) (up - um), over 2i.
    const double sign = (m / 2) % 2 == 0 ? 1.0 : -1.0;
    re = 0.0;
    im = -0.5 * length_m * sign * (up - um);
  }
}

}  // namespace bdsm
