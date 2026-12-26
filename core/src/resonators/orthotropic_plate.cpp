// -- Resonators / Orthotropic plate (implementation): the stand-in plate's closed forms ---------------------
// OBJECT:    the arithmetic of orthotropic_plate.hpp: what no plate can be (invalid_field, validate), the
//            rigidities, the modes counted, written and sorted, the stiffness and the wavelength along a
//            direction, the modal density, the means along a line and the far-field factor.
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
// Overview. A rectangular plate that rests on its four edges is one of the few whose modes can be written
// down: along each side a mode is a sine with a whole number of half waves. So this file computes a
// soundboard without a mesh, in five steps, from top to bottom:
//
//   1. invalid_field       names the first number that no plate can have;
//   2. plate_rigidities    makes the wood, the ribs and the crown into six numbers: three stiffnesses
//                          against bending, the weight of a square metre, the whole mass, and what the
//                          crown adds;
//   3. plate_modes         goes through the modes in rows, i half waves along the grain and j = 1, 2, ...
//                          across it, stops where they rise above the wanted frequency, and sorts them;
//   4. plate_stiffness_at  says how stiff the plate is along a direction, and from that
//                          plate_modal_density how many modes a hertz holds, and
//                          plate_bending_wavenumber how short a wave is;
//   5. plate_piece_average gives a mode's mean along a straight piece, as a bridge touches it, and
//                          plate_far_field_1d how it sounds from far away.
//
// The arithmetic follows tools/bdsmtools/fem/board_standin.py operation by operation, with no fused
// multiply-adds, so that the rigidities and the modes agree with it to rounding (within 1e-15 and 1e-14).
// Two functions take another way: plate_modal_density a trapezoid rule where the reference has adaptive
// quadrature, and plate_bending_wavenumber two square roots where it has a power of 0.25; there the two agree
// within 1e-12 and 1e-13.
//
// When it runs: while an instrument is built, and at control rate when its board is made anew; nothing here
// allocates, and nothing runs for every sample.

#include "bdsm/resonators/orthotropic_plate.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace bdsm {
namespace {

// ===========================================================================================================
// Constants and small helpers
// ===========================================================================================================

constexpr double kPi = std::numbers::pi;  ///< pi, to double's precision

/// Below this angle [rad] sinc takes the series. What the series leaves out, u^4 / 120, is under 1e-18 there,
/// far below a double's last digit. The Python reference changes over at the same place.
constexpr double kSeriesBelow = 1.0e-4;

/// Finite and above zero; false for a NaN.
bool finite_positive(double x) noexcept { return std::isfinite(x) && x > 0.0; }

/// Finite and not below zero; false for a NaN.
bool finite_not_negative(double x) noexcept { return std::isfinite(x) && x >= 0.0; }

/// sin(u) / u, the mean of a cosine over a stretch of 2 u around its peak: 1 at u = 0, where the quotient
/// itself would be 0 / 0.
double sinc(double u) noexcept {
  if (std::fabs(u) < kSeriesBelow) return 1.0 - u * u / 6.0;
  return std::sin(u) / u;
}

/// Poisson's ratio the other way round, for a pull across the grain: nu_yx = nu_xy E_y / E_x.
double poisson_yx(const OrthotropicPlateSpec& spec) noexcept {
  return spec.poisson_xy * spec.youngs_y_pa / spec.youngs_x_pa;
}

/// The wavenumber of so many half waves on a side of this length: pi times their number over the length
/// [rad/m].
double wavenumber(int half_waves, double length_m) noexcept {
  return static_cast<double>(half_waves) * kPi / length_m;
}

/// The frequency [Hz] of the mode with these wavenumbers, the crown included.
double mode_freq(const PlateRigidities& r, double kx, double ky) noexcept {
  return std::sqrt(plate_mode_omega2(r, kx, ky)) / (2.0 * kPi);
}

/// Whether six numbers came out that a plate can have. Each field of a specification may be finite and their
/// products still overflow.
bool possible(const PlateRigidities& r) noexcept {
  if (!finite_positive(r.dx_n_m)) return false;
  if (!finite_positive(r.dy_n_m)) return false;
  if (!std::isfinite(r.hc_n_m)) return false;
  if (!finite_positive(r.rho_h_kg_m2)) return false;
  if (!finite_positive(r.mass_kg)) return false;
  return std::isfinite(r.crown_omega2);
}

}  // namespace

// ===========================================================================================================
// The specification, and the rigidities it gives
// ===========================================================================================================

/// One line for each field, in the order of the specification, each written so that a NaN fails it.
const char* invalid_field(const OrthotropicPlateSpec& spec) noexcept {
  // 1. The plate: its size, and the wood's weight and stiffness.
  if (!finite_positive(spec.length_x_m)) return "length_x_m";
  if (!finite_positive(spec.width_y_m)) return "width_y_m";
  if (!finite_positive(spec.thickness_m)) return "thickness_m";
  if (!finite_positive(spec.density_kg_m3)) return "density_kg_m3";
  if (!finite_positive(spec.youngs_x_pa)) return "youngs_x_pa";
  if (!finite_positive(spec.youngs_y_pa)) return "youngs_y_pa";
  if (!finite_positive(spec.shear_xy_pa)) return "shear_xy_pa";
  if (!finite_not_negative(spec.poisson_xy)) return "poisson_xy";
  // Every stiffness is divided by 1 - nu_xy nu_yx. No material makes that 0 or less: it would give energy
  // back when it is bent.
  if (!(spec.poisson_xy * poisson_yx(spec) < 1.0)) return "poisson_xy";

  // 2. The ribs, and the crown (a radius of 0 is a flat plate).
  if (!finite_positive(spec.rib_stiffness_factor)) return "rib_stiffness_factor";
  if (!finite_positive(spec.rib_mass_factor)) return "rib_mass_factor";
  if (!finite_not_negative(spec.crown_radius_m)) return "crown_radius_m";
  if (!finite_positive(spec.crown_modulus_pa)) return "crown_modulus_pa";

  // 3. The loss, and how far up the modes are wanted.
  if (!finite_not_negative(spec.loss_factor)) return "loss_factor";
  if (!finite_positive(spec.max_freq_hz)) return "max_freq_hz";
  return nullptr;
}

/// invalid_field() as a Status, for callers that need no name.
Status validate(const OrthotropicPlateSpec& p) noexcept {
  return invalid_field(p) == nullptr ? Status::ok : Status::invalid_argument;
}

/// The header's formulas, with I = h^3 / 12 and d = 1 - nu_xy nu_yx:
///
///   D_x = E_x I / d,   D_y = rib E_y I / d,   H = nu_xy E_y I / d + 2 G_xy I,
///   rho h = density h rib_mass,   M = rho h a b,   omega_c^2 = E_c h / (rho h R_c^2).
///
/// The ribs stiffen the plate only across the grain, so D_y has their factor and H has not. `out` is written
/// once all six numbers are possible.
Status plate_rigidities(const OrthotropicPlateSpec& p, PlateRigidities& out) noexcept {
  if (const Status s = validate(p); s != Status::ok) return s;
  const double bending_inertia = p.thickness_m * p.thickness_m * p.thickness_m / 12.0;  // I [m^3]
  const double d = 1.0 - p.poisson_xy * poisson_yx(p);
  const double dy_without_ribs = p.youngs_y_pa * bending_inertia / d;

  PlateRigidities r;
  r.dx_n_m = p.youngs_x_pa * bending_inertia / d;
  r.dy_n_m = p.rib_stiffness_factor * dy_without_ribs;
  r.hc_n_m = p.poisson_xy * dy_without_ribs + 2.0 * p.shear_xy_pa * bending_inertia;
  r.rho_h_kg_m2 = p.density_kg_m3 * p.thickness_m * p.rib_mass_factor;
  r.mass_kg = r.rho_h_kg_m2 * p.length_x_m * p.width_y_m;
  if (p.crown_radius_m > 0.0)
    r.crown_omega2 =
        p.crown_modulus_pa * p.thickness_m / (r.rho_h_kg_m2 * p.crown_radius_m * p.crown_radius_m);
  if (!possible(r)) return Status::invalid_argument;
  out = r;
  return Status::ok;
}

// ===========================================================================================================
// Modes
// ===========================================================================================================

/// (D_x kx^4 + 2 H kx^2 ky^2 + D_y ky^4) / (rho h) + omega_c^2 [1/s^2], from left to right as the Python
/// reference's mode_omega2.
double plate_mode_omega2(const PlateRigidities& r, double kx, double ky) noexcept {
  const double kx2 = kx * kx;
  const double ky2 = ky * ky;
  const double bending = r.dx_n_m * kx2 * kx2 + 2.0 * r.hc_n_m * kx2 * ky2 + r.dy_n_m * ky2 * ky2;
  return bending / r.rho_h_kg_m2 + r.crown_omega2;
}

namespace {

/// The mode of i and j half waves, whose wavenumbers and frequency are known already. A quarter of the
/// plate's mass moves with it, the mean square of sin x sin, and it dies away at sigma = eta omega / 2.
PlateMode make_mode(const OrthotropicPlateSpec& p, const PlateRigidities& r, int i, int j, double kx,
                    double ky, double freq_hz) noexcept {
  const double omega = 2.0 * kPi * freq_hz;
  PlateMode mode;
  mode.i = i;
  mode.j = j;
  mode.kx_rad_m = kx;
  mode.ky_rad_m = ky;
  mode.freq_hz = freq_hz;
  mode.decay_per_s = 0.5 * p.loss_factor * omega;
  mode.mass_kg = r.mass_kg / 4.0;
  return mode;
}

/// Goes through the modes at or below max_freq_hz, row by row, and writes those that `out` has room for.
/// Returns how many there are, whether written or not, or -1 for more than kMaxPlateModes.
///
/// Why no mode is missed. A mode's frequency rises with i and with j, since all three stiffnesses are above
/// 0. So a row ends at its first mode above the limit, and the rows end at the first one whose first mode is
/// above it. Every row that is begun has at least that one mode, so the count passes kMaxPlateModes before i
/// can run away.
int enumerate_modes(const OrthotropicPlateSpec& p, const PlateRigidities& r, double max_freq_hz,
                    std::span<PlateMode> out) noexcept {
  int count = 0;
  for (int i = 1;; ++i) {
    const double kx = wavenumber(i, p.length_x_m);
    if (mode_freq(r, kx, wavenumber(1, p.width_y_m)) > max_freq_hz) break;
    for (int j = 1;; ++j) {
      const double ky = wavenumber(j, p.width_y_m);
      const double freq_hz = mode_freq(r, kx, ky);
      if (freq_hz > max_freq_hz) break;
      if (count >= kMaxPlateModes) return -1;
      if (std::cmp_less(count, out.size()))
        out[static_cast<std::size_t>(count)] = make_mode(p, r, i, j, kx, ky, freq_hz);
      ++count;
    }
  }
  return count;
}

}  // namespace

/// Counts them and writes none: the enumeration without room.
int plate_mode_count(const OrthotropicPlateSpec& p, double max_freq_hz) noexcept {
  PlateRigidities r;
  if (plate_rigidities(p, r) != Status::ok) return -1;
  if (!finite_positive(max_freq_hz)) return -1;
  return enumerate_modes(p, r, max_freq_hz, {});
}

/// Enumerates them into `out`, then sorts them there. The count is set before the room is checked, so that a
/// caller with too little learns how much it needs.
Status plate_modes(const OrthotropicPlateSpec& p, double max_freq_hz, std::span<PlateMode> out,
                   int& count) noexcept {
  count = 0;
  PlateRigidities r;
  if (const Status s = plate_rigidities(p, r); s != Status::ok) return s;
  if (!finite_positive(max_freq_hz)) return Status::invalid_argument;
  const int found = enumerate_modes(p, r, max_freq_hz, out);
  if (found < 0) return Status::invalid_argument;
  count = found;
  if (std::cmp_greater(found, out.size())) return Status::invalid_argument;

  // By frequency; two of the same frequency by i, then j. No two modes share both, so there is only one
  // order. std::sort works in place and allocates nothing.
  std::sort(out.begin(), out.begin() + found, [](const PlateMode& x, const PlateMode& y) {
    if (x.freq_hz != y.freq_hz) return x.freq_hz < y.freq_hz;
    if (x.i != y.i) return x.i < y.i;
    return x.j < y.j;
  });
  return Status::ok;
}

// ===========================================================================================================
// Directional stiffness, modal density, bending wavenumber
// ===========================================================================================================

/// D(theta) = D_x c^4 + 2 H c^2 s^2 + D_y s^4 [N m], c = cos theta and s = sin theta: D_x along the grain,
/// D_y across it.
double plate_stiffness_at(const PlateRigidities& r, double theta) noexcept {
  const double c = std::cos(theta);
  const double s = std::sin(theta);
  const double c2 = c * c;
  const double s2 = s * s;
  return r.dx_n_m * c2 * c2 + 2.0 * r.hc_n_m * c2 * s2 + r.dy_n_m * s2 * s2;
}

/// n = (a b / pi) sqrt(rho h) int_0^(pi/2) D(theta)^(-1/2) d theta [1/Hz], a sum over kDirections directions.
///
/// Why a plain sum is enough. The integrand is smooth, repeats itself after pi and is the same on both sides
/// of pi/2. So the integral is half of that over a whole period, and over a whole period the mean of evenly
/// spaced values closes in on it faster than any power of their number. With 64 values nothing is left but
/// rounding: for the stand-in, for the plate without its ribs, for ribs of a hundredfold and for a wood fifty
/// times stiffer along the grain.
double plate_modal_density(const OrthotropicPlateSpec& p) noexcept {
  constexpr int kDirections = 256;  // four times those 64
  PlateRigidities r;
  if (plate_rigidities(p, r) != Status::ok) return 0.0;
  double sum = 0.0;
  for (int k = 0; k < kDirections; ++k) sum += 1.0 / std::sqrt(plate_stiffness_at(r, kPi * k / kDirections));
  const double integral = 0.5 * kPi / kDirections * sum;
  return p.length_x_m * p.width_y_m / kPi * std::sqrt(r.rho_h_kg_m2) * integral;
}

/// k = (omega^2 rho h / D(theta))^(1/4) [rad/m], omega = 2 pi freq_hz; the fourth root as two square roots.
double plate_bending_wavenumber(const PlateRigidities& r, double freq_hz, double theta) noexcept {
  const double omega = 2.0 * kPi * freq_hz;
  return std::sqrt(std::sqrt(omega * omega * r.rho_h_kg_m2 / plate_stiffness_at(r, theta)));
}

// ===========================================================================================================
// Line averages and the far field
// ===========================================================================================================

/// The means of phi = sin(kx x) sin(ky y) and of its two slopes along the piece, in closed form.
///
/// A product of sines is half the difference of two cosines, whose angles are "less" = kx x - ky y and "more"
/// = kx x + ky y. Along a straight piece both angles grow evenly, and a cosine or a sine whose angle grows
/// evenly has a simple mean: its value in the middle, times the sinc of half of what the angle grows by. So
///
///   phi      = (cos(less) sinc(d_less) - cos(more) sinc(d_more)) / 2
///   dphi/dx  = kx (sin(more) sinc(d_more) - sin(less) sinc(d_less)) / 2
///   dphi/dy  = ky (sin(more) sinc(d_more) + sin(less) sinc(d_less)) / 2,
///
/// each angle taken in the middle, d the half of what it grows by. A piece without length has d = 0, and
/// gives the values at its point.
ShapeAverage plate_piece_average(const PlateMode& m, double x0, double y0, double x1, double y1) noexcept {
  const double kx = m.kx_rad_m;
  const double ky = m.ky_rad_m;
  const double x_change = kx * (x1 - x0);
  const double y_change = ky * (y1 - y0);
  const double x_middle = kx * (0.5 * (x0 + x1));
  const double y_middle = ky * (0.5 * (y0 + y1));
  const double less = x_middle - y_middle;
  const double more = x_middle + y_middle;
  const double sinc_less = sinc(0.5 * (x_change - y_change));
  const double sinc_more = sinc(0.5 * (x_change + y_change));

  ShapeAverage mean;
  mean.phi = 0.5 * (std::cos(less) * sinc_less - std::cos(more) * sinc_more);
  mean.dphi_dx = 0.5 * kx * (std::sin(more) * sinc_more - std::sin(less) * sinc_less);
  mean.dphi_dy = 0.5 * ky * (std::sin(more) * sinc_more + std::sin(less) * sinc_less);
  return mean;
}

/// The integral of sin(m pi x / L) e^(i gamma (x - L/2)) over the side. With the sine written as two complex
/// waves it is
///
///   (L / 2i) [i^m sinc(u+) - i^(-m) sinc(u-)],   u+ and u- = gamma L / 2 plus and minus m pi / 2,
///
/// and the powers of i sort the modes into two kinds. An odd m is the same on both sides of the middle, and
/// its factor is real; an even m has opposite signs there, and its factor is imaginary.
void plate_far_field_1d(int m, double length_m, double gamma, double& re, double& im) noexcept {
  const double quarter_waves = 0.5 * m * kPi;  // m pi / 2
  const double sinc_plus = sinc(0.5 * gamma * length_m + quarter_waves);
  const double sinc_minus = sinc(0.5 * gamma * length_m - quarter_waves);
  if (m % 2 == 1) {
    // i^m = i (-1)^((m-1)/2), and i^(-m) is its negative: the bracket is i (-1)^((m-1)/2) (sinc+ + sinc-).
    const double sign = ((m - 1) / 2) % 2 == 0 ? 1.0 : -1.0;
    re = 0.5 * length_m * sign * (sinc_plus + sinc_minus);
    im = 0.0;
  } else {
    // i^m = i^(-m) = (-1)^(m/2): the bracket is (-1)^(m/2) (sinc+ - sinc-), still to be divided by i.
    const double sign = (m / 2) % 2 == 0 ? 1.0 : -1.0;
    re = 0.0;
    im = -0.5 * length_m * sign * (sinc_plus - sinc_minus);
  }
}

}  // namespace bdsm
