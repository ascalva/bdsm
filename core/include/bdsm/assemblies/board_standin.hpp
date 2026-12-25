#pragma once
// Analytic orthotropic board stand-in for M3 (ADR-0002 step I5; gaps B16-B18, B22; 4.2, 5.1).
//
// A board description holds what the board bank, the 16 bridge segments, the high band and
// the output need: the plate modes (orthotropic_plate.hpp), each segment's vertical and
// rocking weights, the high-band resistance per segment and axis, and the radiation weights
// of two virtual mics. Every value is a placeholder until M10's FEM tables and calibration.
//
// Frame: the board frame of board_frame.hpp, stated there once: x along the strings (agraffe
// to bridge), y across them from A0 toward C8, z = x cross y the board normal, pointing away
// from the strings (down in a grand: the hammers push the strings along -z). Vertical
// velocities and the deflection w are along +z; segment k's horizontal axis is h_k = z cross s_k.
// The default mics (z > 0) sit under the board, where a baffled plate's field is the mirror of
// the field above with the opposite sign (for M3, without a lid, only the output polarity
// depends on it).
//
// Bridges (B16). Each key lands at the scale's point (x from its speaking length, y from its
// key number) mapped linearly onto the plate margin_m inside the rim: the longest string at
// x = a - margin, the shortest at x = margin, A0 at y = margin, C8 at y = b - margin. The bass
// bridge carries the keys below first_treble_note, the treble bridge the rest; each is the
// polyline through its keys' landing points, cut into segments of equal arc length, and a
// key belongs to the segment that holds its landing point.
//
// Ports (4.5): [v_0 .. v_S-1 | h_0 .. h_S-1], S segments (16 by default, 32 ports).
//   vertical  w_v(k, n) = (1/|G_k|) int_{G_k} phi_n ds                      (B17)
//   rocking   w_h(k, n) = +(s_r l_k / |G_k|) int_{G_k} h_k . grad phi_n ds  (4.2)
// G_k is the segment's polyline and l_k its bridge's lever arm (cap height + h / 2); the line
// integrals are exact. The cap sits at zeta = -l_k (the strings' side) and moves by +l_k grad w
// (board_frame::kRockingSign). ADR-0002 4.2 writes -l_k grad w because its w points toward
// the cap. standin_board.hpp turns a stand-in into the bridge's BoardDescription.
//
// High band (5.1, 5.3): R_v = 4 M / n (high_band_resistance_kg_s, the formula the bridge's
// defaults use) on every segment, n the general orthotropic modal
// density; R_h = R_v / kappa_hb with kappa_hb = s_r^2 l_k^2 k_h(f_N)^2 / 2, k_h the free
// bending wavenumber along h_k at the modal cap f_N. The element (k_c, m_c, its design) is
// the bridge's, not the board's. R is the smooth plate's; the piano's bridge takes three times
// as much, and one and a half times from C3 to B5 (kStandinHighBandScale and kStandinMiddleScale
// say why).
//
// FDN (5.7, B21): the board's modal density n [1/Hz], loss factor eta and cap f_N set the
// high-band FDN (total delay n fs, T60(f) = 2.2 / (eta f)).
//
// Radiation (B22): far-field weights of the baffled plate at each mode's own frequency. A mic
// at offset (dx, dy, z) from the plate centre, distance r, hears (after the delay r / c)
//
//   p(t) = sum_n rad_accel(m, n) a_n(t) + rad_vel(m, n) v_n(t),
//
// a_n and v_n the modal acceleration and velocity: rad_accel = Re G_n and rad_vel =
// -omega_n Im G_n with G_n = rho_0 / (2 pi r) int int phi_n e^(i k e.(x - x_c)) dA,
// k = omega_n / c, e the unit vector to the mic. The quadrature part (the dipole phase of
// modes with an even index) rides on the velocity, exact at omega_n. A mic with z < 0 hears
// the mirrored field with the opposite sign.
//
// Generation allocates nothing: board_standin_alloc sizes the description from an arena at
// plan time, and board_standin_generate fills it, also off the plan thread for a spec with no
// more modes than the capacity (BM_BoardStandinGenerate: 0.1 ms on the M2 Pro, a sixth of a
// 32-sample control tick at 48 kHz, so a control-rate morph must spread it over ticks).
// tools/bdsmtools/fem/board_standin.py is its Python reference.

#include <cstddef>
#include <span>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/orthotropic_plate.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

inline constexpr int kBoardLowestNote = 21;    ///< A0
inline constexpr int kBoardHighestNote = 108;  ///< C8
inline constexpr int kBoardKeys = kBoardHighestNote - kBoardLowestNote + 1;

/// How many times the smooth plate's resistance 4 M / n the bridge has above the board's modes, on both axes
/// of the segments of A0 to B2 and of C6 to C8; the segments between have less (kStandinMiddleScale).
/// standin_high_band_rules (standin_board.hpp) puts it in HighBandRules::resistance_scale.
///
/// With the plate's own (1) the board takes too much from the partials above 1.5 kHz, since a real bridge
/// gives way less up there than an endless smooth plate: its own stiffness and mass and the ribs hold it.
/// Held against two recorded grands (a Steinway B, University of Iowa Musical Instrument Samples; a Yamaha
/// C5, Salamander Grand Piano V3, Alexander Holm, CC BY 3.0), medians over the partials of loud notes from A0
/// to B2 that stand out of both recordings' noise: from 1.6 to 3.2 kHz ours fall by 6.4 dB/s, with the
/// plate's own by 7.2, the Steinway's by 8.5, the Yamaha's by 7.0; from 3.2 to 5 kHz by 12.2, 13.9, 13.3 and
/// 8.4 (measured 2026-12-24, one key at a time). The factor matters less there since the wound strings have
/// their bare ends, which pull less on the bridge: the falling levels of all bands together lie 2.5 dB (rms)
/// outside the range of the two recordings, with the plate's own 3.5. From C6 up too few partials last long
/// enough to tell the factors apart. It stands in for what this board leaves out, so it goes when the full
/// board comes, whose modes carry the bridge themselves (ADR-0004).
inline constexpr double kStandinHighBandScale = 3.0;

/// What the segments of C3 to B5 have of kStandinHighBandScale: half, so one and a half times the smooth
/// plate's (HighBandRules::middle_scale; the segments at the two ends of that range carry keys from both
/// sides and lie between).
///
/// Three times as much there, too, had made up for strings that lost too much by themselves. Since a string's
/// own losses are no larger than real strings allow (string_modes.hpp, 2026-12-23) the middle would ring too
/// long with it. Measured as above, from C3 to B5: 1.6 to 3.2 kHz 9.7 dB/s with three times, 10.8 with half
/// of that (the Steinway 10.5, the Yamaha 12.7); to 5 kHz 12.8 and 15.3 (15.5 and 15.3); to 9 kHz 20.1
/// and 24.4 (23.8 and 26.9).
inline constexpr double kStandinMiddleScale = 0.5;

struct BridgeLayoutSpec {
  static constexpr int kMaxSegments = ModalBank<double>::kMaxPorts / 2;  ///< two ports each

  int first_treble_note = 41;  ///< F2: the bass bridge carries A0-E2 (piano_tables.hpp, first_treble_note)
  int bass_segments = 6;
  int treble_segments = 10;
  double margin_m = 0.15;          ///< landing points this far inside the rim
  double bass_lever_m = 0.0545;    ///< bass bridge cap height 50 mm + h / 2 (placeholder)
  double treble_lever_m = 0.0295;  ///< treble 25 mm + h / 2 (placeholder)
  double rocking_scale = 1.0;      ///< s_r
  double string_dir_x = 1.0;       ///< mean string direction s (agraffe to bridge), unit
  double string_dir_y = 0.0;
  /// Speaking length [m] and string count of each key A0..C8: the bridge curve's shape and the
  /// segment string counts. default_board_standin() fills them, and first_treble_note, from the piano's
  /// table.
  double key_length_m[kBoardKeys] = {};
  int key_strings[kBoardKeys] = {};
};

/// A virtual mic at an offset from the plate centre.
struct VirtualMicSpec {
  double dx_m = 0.0;
  double dy_m = 0.0;
  double z_m = 2.5;
};

struct BoardStandinSpec {
  static constexpr int kMaxMics = 4;

  OrthotropicPlateSpec plate;
  BridgeLayoutSpec bridges;
  int mic_count = 2;
  /// Placeholder pair 2.5 m from the board on the +z side, under it in this header's frame: one
  /// under the bass side toward the tail, one under the treble side, not mirror images through
  /// the centre (those would hear every mode at the same level). A mic at (dx, dy, -z) is over
  /// the board and hears the negative of what (dx, dy, z) hears.
  VirtualMicSpec mics[kMaxMics] = {{0.35, -0.40, 2.5}, {0.05, 0.45, 2.5}, {}, {}};
  double air_density_kg_m3 = 1.204;
  double sound_speed_m_s = 343.0;
};

/// The default stand-in: the plate and bridge placeholders, with the keys of a piano (their lengths and
/// string counts from default_piano_key, the split between the bridges from first_treble_note).
BoardStandinSpec default_board_standin(PianoModel model = PianoModel::grand_211) noexcept;

/// invalid_argument unless the plate is valid, 1 <= segments per bridge, at most kMaxSegments
/// in all, both bridges hold at least two keys, the margin leaves room on the plate, the
/// lever arms and rocking scale are finite and >= 0, the string direction is a unit vector,
/// every key length is positive and finite (not all equal), every key has 1-3 strings,
/// 1 <= mic_count <= kMaxMics, every mic is off the plate's plane (z != 0), the air density
/// and sound speed are positive, and every segment holds at least one key (equal arcs leave a
/// segment empty when its bridge has too few keys for its segments, as first_treble_note 23
/// does with 2 keys on the 6 bass segments).
Status validate(const BoardStandinSpec& spec) noexcept;

struct BoardSegment {
  int bridge = 0;      ///< 0 bass, 1 treble
  int first_note = 0;  ///< MIDI notes of the keys landing on it, first..last (at least one)
  int last_note = 0;
  int strings = 0;
  double length_m = 0.0;    ///< arc length of its bridge line
  double centre_x_m = 0.0;  ///< point at half its arc length
  double centre_y_m = 0.0;
  double h_dir_x = 0.0;  ///< h = z cross s
  double h_dir_y = 0.0;
  double lever_m = 0.0;
  double kappa_hb = 0.0;  ///< rocking continuity factor at f_N
  double r_v_kg_s = 0.0;  ///< high-band resistance, vertical axis
  double r_h_kg_s = 0.0;  ///< horizontal axis
  int vertex_begin = 0;   ///< its polyline: BoardStandin::vertex_x/y[begin, begin + count)
  int vertex_count = 0;
};

struct BoardStandin {
  static constexpr int kMaxSegments = BridgeLayoutSpec::kMaxSegments;
  static constexpr int kMaxMics = BoardStandinSpec::kMaxMics;
  static constexpr int kMaxVertices = kBoardKeys + 2 * kMaxSegments;

  // Storage, sized by board_standin_alloc.
  int mode_capacity = 0;
  std::span<PlateMode> mode;    ///< [mode_capacity]
  std::span<double> weight;     ///< [2 kMaxSegments][mode_capacity], port-major
  std::span<double> rad_accel;  ///< [kMaxMics][mode_capacity]
  std::span<double> rad_vel;    ///< [kMaxMics][mode_capacity]

  // Filled by board_standin_generate.
  int modes = 0;
  int segments = 0;  ///< S; the ports are 2 S
  int mics = 0;
  PlateRigidities rigidities;
  double length_x_m = 0.0;
  double width_y_m = 0.0;
  double max_freq_hz = 0.0;           ///< f_N
  double loss_factor = 0.0;           ///< eta
  double modal_density_per_hz = 0.0;  ///< n
  double resistance_kg_s = 0.0;       ///< R = 4 M / n
  BoardSegment segment[kMaxSegments];
  int note_segment[kBoardKeys] = {};  ///< segment of key A0..C8
  double landing_x_m[kBoardKeys] = {};
  double landing_y_m[kBoardKeys] = {};
  int vertex_total = 0;
  double vertex_x_m[kMaxVertices] = {};
  double vertex_y_m[kMaxVertices] = {};
  double mic_distance_m[kMaxMics] = {};  ///< from the plate centre: the delay is r / c

  [[nodiscard]] int ports() const noexcept { return 2 * segments; }
  [[nodiscard]] static constexpr int vertical_port(int k) noexcept { return k; }
  [[nodiscard]] int horizontal_port(int k) const noexcept { return segments + k; }
  [[nodiscard]] int segment_of_note(int midi_note) const noexcept {
    return (midi_note < kBoardLowestNote || midi_note > kBoardHighestNote)
               ? -1
               : note_segment[midi_note - kBoardLowestNote];
  }
  [[nodiscard]] double weight_at(int port, int n) const noexcept {
    return weight[static_cast<std::size_t>(port) * static_cast<std::size_t>(mode_capacity) +
                  static_cast<std::size_t>(n)];
  }
  [[nodiscard]] double rad_accel_at(int mic, int n) const noexcept {
    return rad_accel[static_cast<std::size_t>(mic) * static_cast<std::size_t>(mode_capacity) +
                     static_cast<std::size_t>(n)];
  }
  [[nodiscard]] double rad_vel_at(int mic, int n) const noexcept {
    return rad_vel[static_cast<std::size_t>(mic) * static_cast<std::size_t>(mode_capacity) +
                   static_cast<std::size_t>(n)];
  }
};

/// Arena bytes board_standin_alloc takes for this spec plus extra_modes of headroom (0 for an
/// invalid spec).
std::size_t board_standin_bytes(const BoardStandinSpec& spec, int extra_modes = 0) noexcept;

/// Size out's storage for the spec's modes plus extra_modes (plan time). invalid_argument for
/// an invalid spec or negative extra_modes, out_of_memory if the arena is too small.
Status board_standin_alloc(const BoardStandinSpec& spec, Arena& arena, BoardStandin& out,
                           int extra_modes = 0) noexcept;

/// Fill out from the spec into its storage. Allocates nothing. invalid_argument for an invalid
/// spec or more modes than out.mode_capacity (out is then left partly written).
Status board_standin_generate(const BoardStandinSpec& spec, BoardStandin& out) noexcept;

/// board_standin_alloc, then board_standin_generate.
Status make_board_standin(const BoardStandinSpec& spec, Arena& arena, BoardStandin& out) noexcept;

/// Configure a board bank from a description: its modes pole-matched at fs (mode_design.hpp)
/// and its 2 S ports' weights. The bank's energy() and audits are the board's. `role`: each mode's role
/// (mode_design.hpp), or empty for a board of plain modes, which the stand-in's are; invalid_argument for
/// another count of them than d.modes, or a byte that is no role.
template <class T>
Status init_board_bank(ModalBank<T>& bank, Arena& arena, const BoardStandin& d, double fs,
                       std::span<const ModeRole> role = {}) noexcept {
  if (d.modes <= 0 || d.segments <= 0 || d.modes > d.mode_capacity) return Status::not_ready;
  if (!role.empty() && role.size() != static_cast<std::size_t>(d.modes)) return Status::invalid_argument;
  if (const Status s = bank.init(arena, d.modes, d.ports(), fs); s != Status::ok) return s;
  for (int n = 0; n < d.modes; ++n) {
    const auto i = static_cast<std::size_t>(n);
    const PlateMode& m = d.mode[i];
    ModeCoeffs c;
    if (const Status s = design_resonant_mode(m.freq_hz, m.decay_per_s, m.mass_kg, fs,
                                              role.empty() ? ModeRole::plain : role[i], c);
        s != Status::ok)
      return s;
    bank.set_mode(n, c);
  }
  for (int p = 0; p < d.ports(); ++p)
    for (int n = 0; n < d.modes; ++n) bank.set_weight(p, n, d.weight_at(p, n));
  bank.prepare();
  return Status::ok;
}

}  // namespace bdsm
