#include "pm/resonators/orthotropic_plate.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

// Plan-time and control-rate code, not the audio path. The arithmetic mirrors
// tools/pmtools/fem/board_standin.py operation by operation (no fused multiply-adds), so the
// two agree to rounding; tests/python/test_board_standin.py checks it.

namespace pm {
namespace {

constexpr double kPi = std::numbers::pi;

bool finite_positive(double v) noexcept { return std::isfinite(v) && v > 0.0; }

double sinc(double u) noexcept {
  if (std::fabs(u) < 1.0e-4) return 1.0 - u * u / 6.0;
  return std::sin(u) / u;
}

double mode_freq(const PlateRigidities& r, double kx, double ky) noexcept {
  return std::sqrt(plate_mode_omega2(r, kx, ky)) / (2.0 * kPi);
}

}  // namespace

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

double plate_mode_omega2(const PlateRigidities& r, double kx, double ky) noexcept {
  const double kx2 = kx * kx;
  const double ky2 = ky * ky;
  const double num = r.dx_n_m * kx2 * kx2 + 2.0 * r.hc_n_m * kx2 * ky2 + r.dy_n_m * ky2 * ky2;
  return num / r.rho_h_kg_m2 + r.crown_omega2;
}

namespace {

// Enumerates the modes at or below fmax in (i, j) order; writes those that fit into out.
// Returns the count, or -1 past kMaxPlateModes.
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

int plate_mode_count(const OrthotropicPlateSpec& p, double max_freq_hz) noexcept {
  PlateRigidities r;
  if (plate_rigidities(p, r) != Status::ok || !finite_positive(max_freq_hz)) return -1;
  return enumerate_modes(p, r, max_freq_hz, {});
}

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
  std::sort(out.begin(), out.begin() + n, [](const PlateMode& x, const PlateMode& y) {
    if (x.freq_hz != y.freq_hz) return x.freq_hz < y.freq_hz;
    if (x.i != y.i) return x.i < y.i;
    return x.j < y.j;
  });
  return Status::ok;
}

double plate_stiffness_at(const PlateRigidities& r, double theta) noexcept {
  const double c = std::cos(theta);
  const double s = std::sin(theta);
  const double c2 = c * c;
  const double s2 = s * s;
  return r.dx_n_m * c2 * c2 + 2.0 * r.hc_n_m * c2 * s2 + r.dy_n_m * s2 * s2;
}

double plate_modal_density(const OrthotropicPlateSpec& p) noexcept {
  PlateRigidities r;
  if (plate_rigidities(p, r) != Status::ok) return 0.0;
  // D(theta)^-1/2 is smooth and pi-periodic, symmetric about pi/2: int_0^(pi/2) is half the
  // integral over a period, which the trapezoid rule converges on geometrically. 64 points
  // reach rounding (4e-16) on the stand-in, the bare plate, ribs x100 and E_y / E_x = 1/50.
  constexpr int kN = 256;
  double sum = 0.0;
  for (int k = 0; k < kN; ++k) sum += 1.0 / std::sqrt(plate_stiffness_at(r, kPi * k / kN));
  const double integral = 0.5 * kPi / kN * sum;
  return p.length_x_m * p.width_y_m / kPi * std::sqrt(r.rho_h_kg_m2) * integral;
}

double plate_bending_wavenumber(const PlateRigidities& r, double freq_hz, double theta) noexcept {
  const double w = 2.0 * kPi * freq_hz;
  return std::sqrt(std::sqrt(w * w * r.rho_h_kg_m2 / plate_stiffness_at(r, theta)));
}

ShapeAverage plate_piece_average(const PlateMode& m, double x0, double y0, double x1, double y1) noexcept {
  // sin(kx x) sin(ky y) = (cos(kx x - ky y) - cos(kx x + ky y)) / 2 along x0 + t dx, y0 + t dy:
  // each cosine averages to its midpoint value times sinc of half its phase change.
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

void plate_far_field_1d(int m, double length_m, double gamma, double& re, double& im) noexcept {
  // sin(k x) = (e^(ikx) - e^(-ikx)) / 2i, k L / 2 = m pi / 2: the integral is
  // (L / 2i)[i^m sinc(u+) - i^-m sinc(u-)], u+- = gamma L / 2 +- m pi / 2.
  const double half = 0.5 * m * kPi;
  const double up = sinc(0.5 * gamma * length_m + half);
  const double um = sinc(0.5 * gamma * length_m - half);
  if (m % 2 == 1) {
    const double sign = ((m - 1) / 2) % 2 == 0 ? 1.0 : -1.0;
    re = 0.5 * length_m * sign * (up + um);
    im = 0.0;
  } else {
    const double sign = (m / 2) % 2 == 0 ? 1.0 : -1.0;
    re = 0.0;
    im = -0.5 * length_m * sign * (up - um);
  }
}

}  // namespace pm
