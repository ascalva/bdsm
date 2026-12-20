#pragma once
// Simply supported orthotropic plate in closed form: modes, line averages of the mode shapes
// and their slopes, and far-field radiation factors. The analytic board stand-in of M3
// (ADR-0002 B18) is built on it; M10's FEM tables replace it.
//
// Plate a x b, grain along x. Ribs across the grain are smeared into D_y and rho h. With
// I = h^3 / 12 and d = 1 - nu_xy nu_yx (nu_yx = nu_xy E_y / E_x):
//
//   D_x = E_x I / d,   D_y = rib E_y I / d,   H = nu_xy E_y I / d + 2 G_xy I,
//   rho h = rho h_plate x rib_mass,   M = rho h a b.
//
// Modes phi_ij = sin(k_x x) sin(k_y y), k_x = i pi / a, k_y = j pi / b, modal mass M / 4:
//
//   omega_ij^2 = (D_x k_x^4 + 2 H k_x^2 k_y^2 + D_y k_y^4) / (rho h) + omega_c^2 .
//
// omega_c^2 = E_c h / (rho h R_c^2) is the membrane stiffness of a shallow spherical crown of
// radius R_c: exact for an isotropic cap (whose modes stay sin x sin), an estimate here. Loss
// sigma = eta omega / 2. The modes up to a cap are sorted by (frequency, i, j).
//
// tools/pmtools/fem/board_standin.py is the Python reference of everything here.

#include <span>

#include "pm/config.hpp"

namespace pm {

struct OrthotropicPlateSpec {
  double length_x_m = 2.1;             ///< along the grain (and the strings)
  double width_y_m = 1.45;             ///< across the grain
  double thickness_m = 0.009;          ///< h
  double density_kg_m3 = 430.0;        ///< rho
  double youngs_x_pa = 11.0e9;         ///< E_L, along the grain
  double youngs_y_pa = 0.8e9;          ///< E_R, across
  double shear_xy_pa = 0.7e9;          ///< G_LR (literature scale)
  double poisson_xy = 0.37;            ///< nu_LR (literature scale)
  double rib_stiffness_factor = 10.0;  ///< D_y multiplier of the smeared ribs
  double rib_mass_factor = 1.3;        ///< rho h multiplier of the smeared ribs
  double crown_radius_m = 20.0;        ///< R_c; 0 is flat
  double crown_modulus_pa = 11.0e9;    ///< E_c of the crown's membrane term
  double loss_factor = 0.02;           ///< eta
  double max_freq_hz = 1500.0;         ///< modal cap f_N
};

/// Derived constants of a plate spec.
struct PlateRigidities {
  double dx_n_m = 0.0;        ///< D_x [N m]
  double dy_n_m = 0.0;        ///< D_y [N m]
  double hc_n_m = 0.0;        ///< H [N m]
  double rho_h_kg_m2 = 0.0;   ///< smeared rho h
  double mass_kg = 0.0;       ///< M = rho h a b
  double crown_omega2 = 0.0;  ///< omega_c^2 [1/s^2]
};

struct PlateMode {
  int i = 0;              ///< half-waves along x
  int j = 0;              ///< half-waves along y
  double kx_rad_m = 0.0;  ///< i pi / a
  double ky_rad_m = 0.0;  ///< j pi / b
  double freq_hz = 0.0;
  double decay_per_s = 0.0;  ///< sigma = eta omega / 2
  double mass_kg = 0.0;      ///< modal mass M / 4
};

/// Line averages along a straight piece of the mode shape and its slopes.
struct ShapeAverage {
  double phi = 0.0;
  double dphi_dx = 0.0;  ///< [1/m]
  double dphi_dy = 0.0;
};

/// Upper bound on the number of modes a spec may produce (guards runaway specs).
inline constexpr int kMaxPlateModes = 1048576;

/// invalid_argument unless every field is finite, the dimensions, moduli, density, rib factors,
/// crown modulus and cap are positive, the crown radius and loss are >= 0 and nu_xy^2 E_y / E_x < 1.
Status validate(const OrthotropicPlateSpec& p) noexcept;

/// Rigidities of a valid spec (invalid_argument otherwise, out unchanged).
Status plate_rigidities(const OrthotropicPlateSpec& p, PlateRigidities& out) noexcept;

/// omega^2 of the mode with wavenumbers (kx, ky), crown included.
double plate_mode_omega2(const PlateRigidities& r, double kx_rad_m, double ky_rad_m) noexcept;

/// Number of modes at or below max_freq_hz; -1 for an invalid spec or more than kMaxPlateModes.
int plate_mode_count(const OrthotropicPlateSpec& p, double max_freq_hz) noexcept;

/// The modes at or below max_freq_hz, sorted by (frequency, i, j), into out[0, count).
/// invalid_argument for an invalid spec or when out holds fewer than the count (count is
/// still set). Allocates nothing.
Status plate_modes(const OrthotropicPlateSpec& p, double max_freq_hz, std::span<PlateMode> out,
                   int& count) noexcept;

/// Bending stiffness along direction theta (from x): D_x c^4 + 2 H c^2 s^2 + D_y s^4.
double plate_stiffness_at(const PlateRigidities& r, double theta_rad) noexcept;

/// Asymptotic modal density n = (a b / pi) sqrt(rho h) int_0^(pi/2) D(theta)^-1/2 d theta
/// [1/Hz] (ADR-0002 5.1), by the periodic trapezoid rule; 0 for an invalid spec.
double plate_modal_density(const OrthotropicPlateSpec& p) noexcept;

/// Free bending wavenumber [rad/m] along theta at freq_hz, without the crown term.
double plate_bending_wavenumber(const PlateRigidities& r, double freq_hz, double theta_rad) noexcept;

/// Mode shape and slopes averaged along the straight piece (x0, y0) -> (x1, y1), exact.
ShapeAverage plate_piece_average(const PlateMode& m, double x0, double y0, double x1, double y1) noexcept;

/// int_0^L sin(m pi x / L) e^(i gamma (x - L/2)) dx as (re, im): real for odd m, imaginary
/// for even m. The far-field factor of a mode is the product of the x and y factors.
void plate_far_field_1d(int m, double length_m, double gamma_rad_m, double& re, double& im) noexcept;

}  // namespace pm
