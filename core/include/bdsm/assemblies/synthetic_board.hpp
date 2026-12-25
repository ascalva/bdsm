#pragma once
// The ADR draft's board for the two-axis bridge: the geometry of ADR-0002 4.4's eigen-analysis
// (artifacts/m3-design/adr0002-final/a1, on bridge-hb/standin.py), kept for the tests that need
// that geometry. The board stand-in (standin_board.hpp) is BridgeKey's default board. In the board
// frame of board_frame.hpp:
//
// - a simply supported orthotropic plate a x b = 1.9 x 1.3 m, grain and strings along x,
//   E_L 11 GPa, E_R 0.8 GPa, G_LR 0.7 GPa, nu_LR 0.37, rho 430 kg/m^3, h 9 mm, ribs smeared
//   into D_y (x10) and rho h (x1.3), loss factor 0.02 (sigma_n = eta omega_n / 2); modes
//   phi_ij = sin(i pi x / a) sin(j pi y / b) up to 1500 Hz (182 modes), modal mass M/4;
// - landing points of the draft's scale (synthetic_board.cpp has its strings' lengths; the piano's
//   own are others since 2026-12-23) mapped 0.15 m inside the rim: x linear in the string length,
//   y linear in the note;
// - 16 equal-arc segments, 6 on the bass bridge (A0..F#2) and 10 on the treble bridge
//   (G2..C8), each sampled at 9 points along its arc: w_v = the mean of phi (the deflection
//   along +z, away from the strings), w_h = +l_k s_r times the mean of d phi / d y (strings
//   along x, so h_k = z x s_k = y; the cap at zeta = -l_k moves by +l_k grad w). Before the
//   frame was fixed this board measured w toward the cap (w_h = -l_k s_r ...) and the hammer
//   pushed along +w: the same physics, every vertical sign flipped;
// - lever arms l_k = bridge height + h/2: 29.5 mm treble, 54.5 mm bass, s_r = 1 (secondary
//   technician sources: placeholders, ADR-0002 4.2);
// - volume weights int phi dA = (a b / (pi^2 i j)) (1 - (-1)^i) (1 - (-1)^j);
// - the high band's inputs (ADR-0002 5.1, 5.3; adr0002-final/a1): M = rho h a b, the general
//   orthotropic modal density n (R_v = 4M/n = 377 kg/s), f_N = fmax_hz, and per segment
//   kappa_hb = s_r^2 l_k^2 k_y(f_N)^2 / 2 with k_y^4 = rho h omega_N^2 / D_y (0.417 treble,
//   1.424 bass: R_h = 904 and 265 kg/s).
//
// Every number here is a placeholder; the stand-in (I5) recalibrated them, M10 replaces both.

#include <cstddef>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

struct SyntheticBoardSpec {
  static constexpr int kMaxSegments = 16;

  double a_m = 1.9;  ///< plate length along the grain (x) [m]
  double b_m = 1.3;  ///< plate width (y) [m]
  double thickness_m = 0.009;
  double density_kg_m3 = 430.0;
  double e_long_pa = 11.0e9;
  double e_radial_pa = 0.8e9;
  double g_lr_pa = 0.7e9;
  double nu_lr = 0.37;
  double rib_stiffness = 10.0;  ///< ribs smeared into D_y (factor)
  double rib_mass = 1.3;        ///< ... and into rho h (factor)
  double loss_factor = 0.02;    ///< eta: sigma_n = eta omega_n / 2
  double fmax_hz = 1500.0;      ///< modes up to here
  double margin_m = 0.15;       ///< landing points at least this far inside the rim
  int bass_segments = 6;        ///< on the bass bridge (A0..F#2); the rest on the treble bridge
  int segments = 16;
  double lever_treble_m = 0.0295;  ///< l_k: bridge height 25 mm + h/2
  double lever_bass_m = 0.0545;    ///< 50 mm + h/2
  double rocking_scale = 1.0;      ///< s_r (0: no rocking, the horizontal rows have no weight)
  int samples_per_segment = 9;     ///< points along each segment's arc for the line averages
};

/// The placeholder board, its storage carved from an arena. Off the audio thread.
class SyntheticBoard {
 public:
  static constexpr int kLowNote = 21;        ///< A0
  static constexpr int kHighNote = 108;      ///< C8
  static constexpr int kBassBreakNote = 43;  ///< G2: the first note on the treble bridge

  /// Modes spec gives (those up to fmax_hz), or 0 for a spec init() refuses.
  static int mode_count(const SyntheticBoardSpec& spec) noexcept;
  /// Arena bytes init() needs, or 0 for a spec it refuses.
  static std::size_t required_bytes(const SyntheticBoardSpec& spec) noexcept;
  /// Build the board. invalid_argument (touching nothing) for a spec out of range: plate
  /// constants positive and finite, 1 <= bass_segments < segments <= kMaxSegments,
  /// samples_per_segment >= 1, a margin under half the plate, levers and the rocking scale
  /// finite (>= 0 for the scale). out_of_memory for a small arena.
  Status init(Arena& arena, const SyntheticBoardSpec& spec) noexcept;

  [[nodiscard]] bool ready() const noexcept { return modes_ > 0; }
  /// The description (views into this board's storage).
  [[nodiscard]] BoardDescription description() const noexcept;
  /// The segment that carries MIDI note `note` (21..108), or -1.
  [[nodiscard]] int segment_of_note(int note) const noexcept;
  /// Landing point of a note [m] (placeholder geometry); false outside 21..108.
  bool landing(int note, double& x_m, double& y_m) const noexcept;
  [[nodiscard]] const SyntheticBoardSpec& spec() const noexcept { return spec_; }
  /// Total plate mass rho h a b [kg].
  [[nodiscard]] double mass_kg() const noexcept { return mass_kg_; }
  /// The general orthotropic modal density n [1/Hz] (ADR-0002 5.1): R_v = 4 M / n.
  [[nodiscard]] double modal_density_per_hz() const noexcept { return density_; }
  /// Mode n's half-wave counts (i along x, j along y): phi_n = sin(i pi x / a) sin(j pi y / b).
  [[nodiscard]] int mode_i(int n) const noexcept { return mi_[static_cast<std::size_t>(n)]; }
  [[nodiscard]] int mode_j(int n) const noexcept { return mj_[static_cast<std::size_t>(n)]; }
  /// Sample point q (0 <= q < samples_per_segment) of segment k's arc, where the line averages
  /// are taken [m].
  [[nodiscard]] double sample_x(int k, int q) const noexcept {
    return sx_[static_cast<std::size_t>(k * spec_.samples_per_segment + q)];
  }
  [[nodiscard]] double sample_y(int k, int q) const noexcept {
    return sy_[static_cast<std::size_t>(k * spec_.samples_per_segment + q)];
  }

 private:
  SyntheticBoardSpec spec_;
  int modes_ = 0;
  std::span<double> freq_, decay_, mass_, wv_, wh_, vol_, kappa_, sx_, sy_;
  std::span<int> mi_, mj_;
  double density_ = 0.0;
  int first_note_[SyntheticBoardSpec::kMaxSegments + 1] = {};  // segment k carries [first_k, first_k+1)
  int note_segment_[kHighNote - kLowNote + 1] = {};            // the description's key map
  double mass_kg_ = 0.0;
};

}  // namespace bdsm
