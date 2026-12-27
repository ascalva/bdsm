#pragma once
// -- Assemblies / Synthetic board: the soundboard of ADR-0002's study, kept for tests -----------------------
// OBJECT:    SyntheticBoard: the soundboard on which ADR-0002 section 4.4 worked out how strings pull on a
//            bridge, as the modes and segment weights that the two-axis bridge reads (BoardDescription).
// INVARIANT: the default is that study's board and stays it, whatever the piano's own board becomes: 182
//            modes up to 1500 Hz, 16 segments; a refused specification leaves a board as it was; a board
//            that is not ready() describes nothing.
// ENFORCED:  test: test_bridge.cpp's "the synthetic board's segment admittance is a Gram matrix, dense with
//            rocking" and test_high_band.cpp's "the board gives R = 4M/n, which predicts its mode count above
//            f_N; the default elements".
// SEE:       ADR-0002 4.4 and 5.1 (the study); synthetic_board.cpp (how it is made); board_frame.hpp (which
//            way is up, and the signs); standin_board.hpp (the board that a piano gets).
//
// Overview. Before the piano had a soundboard, ADR-0002 drew one to calculate on: a rectangle of spruce, 1.9
// m along the grain and the strings, 1.3 m across, 9 mm thick, on simple supports, its ribs smeared over it.
// The piano's board has other numbers today (board_standin.hpp) and will be a computed one. But the study's
// results, the tests that hold them and the benchmarks that go back to it need the board they were made on.
// This is it.
//
// What it consists of, with a and b the plate's length and width:
//
//   modes      phi = sin(i pi x / a) sin(j pi y / b) up to 1500 Hz, each with a quarter of the plate's mass.
//              With a loss factor of 0.02 a mode of frequency omega dies away at the rate 0.01 omega;
//   bridges    a line through the points where the strings land. The strings' lengths are the study's. Their
//              landing points spread over the plate, 15 cm inside the rim: in x by the string's length, in y
//              by the key;
//   segments   16 pieces of the bridges, 6 of the bass bridge (A0 to F#2) and 10 of the treble bridge (G2 to
//              C8), of equal length within a bridge. Each moves up and down with the plate's deflection under
//              it, and sideways as the plate tilts, since the strings lie a lever l above the plate's middle:
//              29.5 mm on the treble bridge, 54.5 mm on the bass bridge. Both are means over 9 points;
//   above f_N  = 1500 Hz the board has no modes of its own. What the bridge needs to stand in for them: the
//              plate's mass M and its modes per hertz n, whose 4 M / n = 377 kg/s is the resistance up and
//              down, and kappa, by which sideways differs: 0.417 on the treble bridge and 1.424 on the bass
//              bridge, so 904 and 265 kg/s.
//
// The levers come from technicians' tables, the plate from the literature on spruce. All of it was a
// placeholder and is one for good.

#include <cstddef>
#include <span>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

/// What the board is made from; the default is the study's. Each field says what invalid_field() accepts.
struct SyntheticBoardSpec {
  static constexpr int kMaxSegments = 16;  ///< the most segments on both bridges together

  // -- The plate --------------------------------------------------------------------------------------------
  double a_m = 1.9;              ///< its length along the grain, x [m], above 0
  double b_m = 1.3;              ///< its width across the grain, y [m], above 0
  double thickness_m = 0.009;    ///< h [m], above 0
  double density_kg_m3 = 430.0;  ///< of spruce [kg/m^3], above 0
  double e_long_pa = 11.0e9;     ///< E_L, Young's modulus along the grain [Pa], above 0
  double e_radial_pa = 0.8e9;    ///< E_R, across it [Pa], above 0
  double g_lr_pa = 0.7e9;        ///< G_LR, the shear modulus [Pa], above 0
  double nu_lr = 0.37;           ///< nu_LR, Poisson's ratio, 0 or more
  double rib_stiffness = 10.0;   ///< how many times stiffer the ribs make it across the grain, above 0
  double rib_mass = 1.3;         ///< how many times heavier they make it, above 0
  double loss_factor = 0.02;     ///< eta, in [0, 2): a mode dies away at the rate eta omega / 2
  double fmax_hz = 1500.0;       ///< f_N: the modes go up to here [Hz], above 0

  // -- The bridges ------------------------------------------------------------------------------------------
  double margin_m = 0.15;          ///< how far inside the rim the outermost strings land [m], 0 or more
  int bass_segments = 6;           ///< segments of the bass bridge, at least 1 and fewer than all
  int segments = 16;               ///< segments of both bridges, 2 to kMaxSegments
  double lever_treble_m = 0.0295;  ///< l, treble: a bridge 25 mm high, and half the plate's thickness [m]
  double lever_bass_m = 0.0545;    ///< l, bass: 50 mm, and half the thickness [m]
  double rocking_scale = 1.0;      ///< s_r, how much of the rocking there is, 0 (none) or more
  int samples_per_segment = 9;     ///< points of a segment over which its weights are means, 1 or more
};

/// The name of the first field that no board can have, or nullptr for a valid specification.
[[nodiscard]] const char* invalid_field(const SyntheticBoardSpec& spec) noexcept;

/// The board: made once by init(), from an arena that must live as long as it does, and then only read. Off
/// the audio thread.
class SyntheticBoard {
 public:
  static constexpr int kLowNote = 21;        ///< A0, the lowest key
  static constexpr int kHighNote = 108;      ///< C8, the highest
  static constexpr int kBassBreakNote = 43;  ///< G2, the lowest key on the treble bridge

  // -- Making it --------------------------------------------------------------------------------------------
  /// How many modes the plate of spec has up to fmax_hz; 0 for a specification init() refuses.
  static int mode_count(const SyntheticBoardSpec& spec) noexcept;
  /// Bytes of an arena that init() needs; 0 for a specification it refuses.
  static std::size_t required_bytes(const SyntheticBoardSpec& spec) noexcept;
  /// Makes the board. invalid_argument where invalid_field() names a field or the plate has no mode up to
  /// fmax_hz, with nothing touched; out_of_memory for an arena that is too small, and then the board is not
  /// ready().
  Status init(Arena& arena, const SyntheticBoardSpec& spec) noexcept;

  // -- What a bridge reads ----------------------------------------------------------------------------------
  /// Whether init() has made it.
  [[nodiscard]] bool ready() const noexcept { return modes_ > 0; }
  /// The board as a TwoAxisBridge takes it: views of this board's arrays, good as long as it is.
  [[nodiscard]] BoardDescription description() const noexcept;
  /// The segment on which a MIDI note's string lands, or -1 for a note there is no key for.
  [[nodiscard]] int segment_of_note(int note) const noexcept;

  // -- For tests: how it is laid out ------------------------------------------------------------------------
  /// Where a note's string lands [m]; false, and nothing written, for a note there is no key for.
  bool landing(int note, double& x_m, double& y_m) const noexcept;
  /// The specification it was made from.
  [[nodiscard]] const SyntheticBoardSpec& spec() const noexcept { return spec_; }
  /// M = rho h a b, the plate's mass with its ribs [kg].
  [[nodiscard]] double mass_kg() const noexcept { return mass_kg_; }
  /// n, the plate's modes per hertz far up [1/Hz] (ADR-0002 5.1).
  [[nodiscard]] double modal_density_per_hz() const noexcept { return modal_density_per_hz_; }
  /// Mode n's half waves along x.
  [[nodiscard]] int mode_i(int n) const noexcept { return half_waves_x_[static_cast<std::size_t>(n)]; }
  /// Mode n's half waves along y.
  [[nodiscard]] int mode_j(int n) const noexcept { return half_waves_y_[static_cast<std::size_t>(n)]; }
  /// The x of sample point q of segment k [m], 0 <= q < samples_per_segment.
  [[nodiscard]] double sample_x(int k, int q) const noexcept {
    return sample_x_m_[static_cast<std::size_t>(k * spec_.samples_per_segment + q)];
  }
  /// The y of sample point q of segment k [m].
  [[nodiscard]] double sample_y(int k, int q) const noexcept {
    return sample_y_m_[static_cast<std::size_t>(k * spec_.samples_per_segment + q)];
  }

 private:
  // -- The steps of init() (synthetic_board.cpp) ------------------------------------------------------------
  /// Takes the arrays below from the arena; false where it is too small.
  bool take_memory(Arena& arena, std::size_t modes) noexcept;
  /// Turns each mode's frequency into its damped pitch, and fills in its decay, mass and volume.
  void describe_modes() noexcept;
  /// Lays the two bridges and cuts them into segments; ky2 is the squared wavenumber across them at fmax_hz.
  void cut_bridges(double ky2) noexcept;
  /// Fills segment k's rows of weights.
  void weigh_segment(int k, double lever_m) noexcept;

  // -- The plate --------------------------------------------------------------------------------------------
  SyntheticBoardSpec spec_;            ///< what it was made from
  double mass_kg_ = 0.0;               ///< M [kg]
  double modal_density_per_hz_ = 0.0;  ///< n [1/Hz]

  // -- Its modes, in order of frequency; [modes] ------------------------------------------------------------
  int modes_ = 0;                    ///< how many; 0 while the board is not ready()
  std::span<int> half_waves_x_;      ///< i
  std::span<int> half_waves_y_;      ///< j
  std::span<double> freq_hz_;        ///< the damped pitch [Hz]
  std::span<double> decay_per_s_;    ///< sigma [1/s]
  std::span<double> modal_mass_kg_;  ///< a quarter of the plate's mass [kg]
  std::span<double> volume_m2_;      ///< int phi dA, the air a unit of the mode moves [m^2]

  // -- Its segments, the bass bridge's first ----------------------------------------------------------------
  std::span<double> w_vertical_;    ///< [segments][modes], how far a unit of a mode moves it up and down
  std::span<double> w_horizontal_;  ///< [segments][modes], how far sideways
  std::span<double> kappa_;         ///< [segments], sideways against up and down above fmax_hz
  std::span<double> sample_x_m_;    ///< [segments][samples_per_segment], its sample points' x [m]
  std::span<double> sample_y_m_;    ///< [segments][samples_per_segment], their y [m]
  /// The lowest note on each segment, and one past the highest note there is after the last.
  int first_note_[SyntheticBoardSpec::kMaxSegments + 1] = {};
  int note_segment_[kHighNote - kLowNote + 1] = {};  ///< the segment of each key, for the description
};

}  // namespace bdsm
