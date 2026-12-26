#pragma once
// -- Resonators / Orthotropic plate: the analytic soundboard stand-in's modes, in closed form ---------------
// OBJECT:    a simply supported rectangular orthotropic plate, a soundboard with its ribs smeared in: its
//            rigidities, its modes up to a cap (frequency, decay, modal mass, wavenumbers), sorted, and
//            the closed forms a board description is built from: a mode's shape and slopes averaged
//            along a straight piece (a bridge segment), its far-field factor along one axis, the
//            bending stiffness and wavenumber along a direction, and the asymptotic modal density.
// INVARIANT: every mode is phi_ij = sin(i pi x / a) sin(j pi y / b) with omega_ij^2 = (D_x kx^4 +
//            2 H kx^2 ky^2 + D_y ky^4) / (rho h) + omega_c^2, modal mass M / 4 and sigma = eta omega / 2
//            (closed forms, to rounding); plate_modes returns exactly the modes at or below the cap,
//            each once, sorted by (frequency, i, j); the line averages and the far-field factor are
//            exact closed forms; a spec validate() refuses gives no rigidities, no modes and no density;
//            nothing allocates.
// ENFORCED:  test: test_board_standin.cpp's "plate modes: closed form, order, cap and crown" (none
//            missing below the cap, none twice, sorted; 81 modes up to 1.5 kHz, the lowest at 42.7 Hz
//            with the crown and 24.0 Hz without), "plate spec validation", "modal density: general
//            orthotropic integral, isotropic limit, the count above f_N" (within 1e-12 of an independent
//            quadrature), "line averages of the mode shape and its slopes are exact" (within 1e-12 of a
//            quadrature) and "far-field factor against quadrature" (within 1e-13);
//            tests/python/test_board_standin.py's test_cpp_matches_the_python_reference (the rigidities
//            within 1e-15 of the Python reference, the frequencies 1e-14, the density 1e-12);
//            test_realtime.cpp's "T5 no allocation in board_standin_generate (a control-rate
//            regeneration)".
// SEE:       ADR-0002 B18 (the stand-in), 5.1 (the density's use: the high band's R = 4M/n);
//            board_standin.hpp (the board description built on it); tools/bdsmtools/fem/board_standin.py
//            (the Python reference); ADR-0004 (the full modal board that follows).
//
// A simply supported orthotropic plate in closed form: modes, line averages of the mode shapes and their
// slopes, and far-field radiation factors. The analytic board stand-in of the piano milestone, M3
// (ADR-0002 B18, the gap of its plan the stand-in fills), is built on it; the FEM tables of the
// materials milestone, M10, replace it. Its modes are Kirchhoff (thin-plate) modes: ADR-0004 approved
// Mindlin (thick-plate) modes for the stand-in's full set (its Q2), which this file does not compute.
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
// The symbols:
//
//   a, b             the plate's length along the grain (x, along the strings) and its width [m]
//   h, I             its thickness [m], and I = h^3 / 12, the bending inertia per unit width [m^3]
//   E_x, E_y, G_xy   Young's moduli along and across the grain, and the in-plane shear modulus [Pa]
//   nu_xy, nu_yx     Poisson's ratios; nu_yx = nu_xy E_y / E_x by symmetry, and d > 0 needs
//                    nu_xy^2 E_y / E_x < 1
//   rib, rib_mass    the smeared ribs' factors on D_y and on rho h (dimensionless)
//   D_x, D_y, H      the bending stiffnesses along and across the grain, and the twisting-and-coupling
//                    rigidity [N m]
//   rho h, M         the smeared mass per area [kg/m^2] and the plate's mass [kg]
//   E_c, R_c         the crown's membrane modulus [Pa] and its radius [m] (0: flat)
//   eta              the loss factor; omega = 2 pi f [rad/s]
//
// Why closed forms. With simple supports on all four edges a rectangular orthotropic plate's modes are
// exactly sin x sin (Navier's solution), so every mode, its shape along any line, and its far field
// have closed forms: no mesh and no eigensolver, and each is cheap enough to recompute at control rate
// (a regeneration of the board allocates nothing). The ribs are smeared, since a closed form needs a
// uniform plate; the crown term lifts the lowest modes, the first of which a flat plate of this size and
// stiffness puts below A0 (24.0 Hz against 42.7 Hz with the default 20 m crown, A0 being 27.5 Hz).
//
// The derived quantities (ADR-0002 5.1). The asymptotic modal density, the modes per Hz far above the
// first, is n = (a b / pi) sqrt(rho h) int_0^(pi/2) D(theta)^-1/2 dtheta [1/Hz], with D(theta) =
// D_x cos^4 + 2 H cos^2 sin^2 + D_y sin^4 the bending stiffness along direction theta (for an isotropic
// plate, n = (a b / 2) sqrt(rho h / D)); n f_N predicts the mode count between f_N and 2 f_N within 5%.
// The free bending wavenumber along theta at omega is k = (omega^2 rho h / D(theta))^(1/4), without the
// crown term. Both serve the board's high band, the modes above the cap: each bridge segment's
// vertical axis takes a point resistance R = 4 M / n, its horizontal one R / kappa_hb, with kappa_hb
// from k at f_N (board_standin.hpp).
//
// tools/bdsmtools/fem/board_standin.py is the Python reference of everything here.
//
// Not here: the board description (bridge geometry, the segments' and the mics' weights, the elements'
// resistance: board_standin.hpp); the board bank and its mode design (bridge.hpp, standin_board.hpp);
// the full modal board (ADR-0004).

#include <span>

#include "bdsm/config.hpp"

namespace bdsm {

// ===========================================================================================================
// The spec and what it derives
// ===========================================================================================================

/// The stand-in plate's parameters. A value type; plan time (a board spec holds one:
/// BoardStandinSpec::plate). The defaults are the stand-in's, every one a placeholder until the
/// calibration (the Python reference says so); validate says which specs are physical. L and R in
/// E_L, E_R, G_LR and nu_LR are wood's longitudinal and radial directions: along the grain and across
/// it, x and y here.
///
/// The three moduli are seven times those of spruce (11, 0.8 and 0.7 GPa), at the wood's own weight. A
/// grand's board fills about two thirds of this rectangle, and its ribs stiffen it more than the factor
/// below, so a plate of plain spruce has too many modes and gives way too easily at the bridge. The one
/// factor makes up for both: it brings the mean impedance at the bridge (about 1000 kg/s from 100 Hz to
/// 1 kHz) and the modes per hertz near those measured on uprights (ADR-0012, question 6, 2026-12-23).
struct OrthotropicPlateSpec {
  double length_x_m = 2.1;             ///< along the grain (and the strings)
  double width_y_m = 1.45;             ///< across the grain
  double thickness_m = 0.009;          ///< h
  double density_kg_m3 = 430.0;        ///< rho
  double youngs_x_pa = 77.0e9;         ///< E_L, along the grain: 7 x spruce's 11 GPa
  double youngs_y_pa = 5.6e9;          ///< E_R, across: 7 x 0.8 GPa
  double shear_xy_pa = 4.9e9;          ///< G_LR: 7 x 0.7 GPa (literature scale)
  double poisson_xy = 0.37;            ///< nu_LR (literature scale)
  double rib_stiffness_factor = 10.0;  ///< D_y multiplier of the smeared ribs
  double rib_mass_factor = 1.3;        ///< rho h multiplier of the smeared ribs
  double crown_radius_m = 20.0;        ///< R_c; 0 is flat
  double crown_modulus_pa = 11.0e9;    ///< E_c of the crown's membrane term
  double loss_factor = 0.02;           ///< eta
  double max_freq_hz = 1500.0;         ///< modal cap f_N
};

/// Derived constants of a plate spec.
///
/// plate_rigidities fills one from a valid spec (the overview's formulas); the mode functions read it.
struct PlateRigidities {
  double dx_n_m = 0.0;        ///< D_x [N m]
  double dy_n_m = 0.0;        ///< D_y [N m]
  double hc_n_m = 0.0;        ///< H [N m]
  double rho_h_kg_m2 = 0.0;   ///< smeared rho h
  double mass_kg = 0.0;       ///< M = rho h a b
  double crown_omega2 = 0.0;  ///< omega_c^2 [1/s^2]
};

/// One mode of the plate, phi = sin(kx x) sin(ky y). plate_modes writes them, in (frequency, i, j)
/// order.
struct PlateMode {
  int i = 0;                 ///< half-waves along x
  int j = 0;                 ///< half-waves along y
  double kx_rad_m = 0.0;     ///< i pi / a
  double ky_rad_m = 0.0;     ///< j pi / b
  double freq_hz = 0.0;      ///< f = omega / (2 pi) [Hz], crown included
  double decay_per_s = 0.0;  ///< sigma = eta omega / 2
  double mass_kg = 0.0;      ///< modal mass M / 4
};

/// Line averages along a straight piece of the mode shape and its slopes.
///
/// plate_piece_average's result: the mean over the piece of phi and of its two slopes.
struct ShapeAverage {
  double phi = 0.0;      ///< mean of phi (dimensionless)
  double dphi_dx = 0.0;  ///< [1/m]
  double dphi_dy = 0.0;  ///< [1/m]
};

/// Upper bound on the number of modes a spec may produce (guards runaway specs).
///
/// 2^20: a cap far above any board's (the stand-in has 81 below 1.5 kHz), so that a spec with a huge
/// cap or a tiny stiffness fails instead of counting for ever.
inline constexpr int kMaxPlateModes = 1048576;

// ===========================================================================================================
// Validation and rigidities (orthotropic_plate.cpp)
// ===========================================================================================================

/// The name of the first field that no plate can have, or nullptr for a valid specification. Every field must
/// be finite; the dimensions, moduli, density, rib factors, crown modulus and cap above 0; Poisson's ratio,
/// the crown's radius and the loss not below 0; and nu_xy^2 E_y / E_x < 1 ("poisson_xy"). Test: "plate spec
/// validation", with every field.
[[nodiscard]] const char* invalid_field(const OrthotropicPlateSpec& spec) noexcept;

/// invalid_argument where invalid_field() names a field, ok otherwise.
Status validate(const OrthotropicPlateSpec& p) noexcept;

/// Rigidities of a valid spec (invalid_argument otherwise, out unchanged).
///
/// Also invalid_argument, out unchanged, when a derived value overflows: D_x, D_y, rho h and M must be
/// finite and positive, H and omega_c^2 finite.
Status plate_rigidities(const OrthotropicPlateSpec& p, PlateRigidities& out) noexcept;

// ===========================================================================================================
// Modes
// ===========================================================================================================

/// omega^2 of the mode with wavenumbers (kx, ky), crown included.
///
/// [1/s^2], kx and ky in rad/m: (D_x kx^4 + 2 H kx^2 ky^2 + D_y ky^4) / (rho h) + omega_c^2.
double plate_mode_omega2(const PlateRigidities& r, double kx_rad_m, double ky_rad_m) noexcept;

/// Number of modes at or below max_freq_hz; -1 for an invalid spec or more than kMaxPlateModes.
///
/// Also -1 for a max_freq_hz that is not finite and positive. Sizes plate_modes' span.
int plate_mode_count(const OrthotropicPlateSpec& p, double max_freq_hz) noexcept;

/// The modes at or below max_freq_hz, sorted by (frequency, i, j), into out[0, count).
/// invalid_argument for an invalid spec or when out holds fewer than the count (count is
/// still set). Allocates nothing.
///
/// count is 0 on the other refusals: an invalid spec, a max_freq_hz that is not finite and positive,
/// more than kMaxPlateModes. Ties in frequency (an isotropic square plate's (i, j) and (j, i)) break by
/// i, then j, so the order is fully determined: no two modes share both.
Status plate_modes(const OrthotropicPlateSpec& p, double max_freq_hz, std::span<PlateMode> out,
                   int& count) noexcept;

// ===========================================================================================================
// Directional stiffness, modal density, bending wavenumber
// ===========================================================================================================

/// Bending stiffness along direction theta (from x): D_x c^4 + 2 H c^2 s^2 + D_y s^4.
///
/// [N m]; c = cos theta, s = sin theta.
double plate_stiffness_at(const PlateRigidities& r, double theta_rad) noexcept;

/// Asymptotic modal density n = (a b / pi) sqrt(rho h) int_0^(pi/2) D(theta)^-1/2 d theta
/// [1/Hz] (ADR-0002 5.1), by the periodic trapezoid rule; 0 for an invalid spec.
double plate_modal_density(const OrthotropicPlateSpec& p) noexcept;

/// Free bending wavenumber [rad/m] along theta at freq_hz, without the crown term.
///
/// k = (omega^2 rho h / D(theta))^(1/4), omega = 2 pi freq_hz.
double plate_bending_wavenumber(const PlateRigidities& r, double freq_hz, double theta_rad) noexcept;

// ===========================================================================================================
// Line averages and the far field
// ===========================================================================================================

/// Mode shape and slopes averaged along the straight piece (x0, y0) -> (x1, y1), exact.
///
/// Positions in m on the plate; a piece of zero length gives the point values. The closed form is in
/// orthotropic_plate.cpp.
ShapeAverage plate_piece_average(const PlateMode& m, double x0, double y0, double x1, double y1) noexcept;

/// int_0^L sin(m pi x / L) e^(i gamma (x - L/2)) dx as (re, im): real for odd m, imaginary
/// for even m. The far-field factor of a mode is the product of the x and y factors.
///
/// m >= 1 the mode's index along the axis, length_m L [m], gamma_rad_m the wavenumber's component along
/// it [rad/m] (k times the direction cosine); re and im in m. Measured from the axis' centre, so that the
/// factor is real or imaginary.
void plate_far_field_1d(int m, double length_m, double gamma_rad_m, double& re, double& im) noexcept;

}  // namespace bdsm
