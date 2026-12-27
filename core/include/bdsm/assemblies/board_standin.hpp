#pragma once
// -- Assemblies / Board stand-in: the simplified soundboard, a plate with modes in closed form --------------
// OBJECT:    the soundboard that a piano gets while no computed one is asked for: what it is made from
//            (BoardStandinSpec: a plate, two bridges, some microphones), what comes out (BoardStandin: the
//            plate's modes, 16 segments of the bridges, how far each mode moves each segment, how loud each
//            microphone hears it), and the ModalBank that plays it (init_board_bank).
// INVARIANT: every segment has at least one key; the weights are exact means along a segment's line; the
//            microphones hear nothing that the modes do not send them; a board made anew in the same memory
//            allocates nothing.
// ENFORCED:  test: test_board_standin.cpp's cases that begin with "board description" and
//            tests/python/test_board_standin.py (against the Python reference, and the microphones against
//            the Rayleigh integral); test_realtime.cpp's "T5 no allocation in board_standin_generate (a
//            control-rate regeneration)".
// SEE:       board_standin.cpp (how it is made); tools/bdsmtools/fem/board_standin.py (the same board in
//            Python, written to teach it); orthotropic_plate.hpp (the plate); board_frame.hpp (which way is
//            up, and every sign); standin_board.hpp (this board as the bridge reads it); full_board.hpp (the
//            computed board that takes its place); ADR-0002 4.2, 5.1 and 5.3.
//
// Overview. A piano is heard through its soundboard. The simplest one of about the right size, weight and
// stiffness is a rectangular plate, stiffer along the grain than across it, that rests on its four edges: its
// modes are products of sines, so nothing has to be solved. Every number of it is a placeholder; the measures
// that a real board would give come with the computed ones.
//
// The frame (board_frame.hpp): x along the strings from the agraffe to the bridge, y across them from A0
// towards C8, z away from the strings, which is down in a grand. What moves up and down counts along +z.
//
// The bridges. Each key's string lands at one point: in x by its speaking length, in y by its key, stretched
// so that the outermost strings land margin_m inside the rim. The bass bridge runs through the landing points
// of the keys below first_treble_note, the treble bridge through the others, straight from point to point.
// Each is cut into segments of equal length, and a key belongs to the segment that it lands on.
//
// The ports. A segment moves in two ways, so S segments have 2 S ports: v_0 .. v_S-1, then h_0 .. h_S-1. How
// far a unit of mode n moves segment k, with G_k its line and phi_n the mode's shape:
//
//   up and down   w_v(k, n) = the mean of phi_n along G_k
//   sideways      w_h(k, n) = s_r l_k times the mean of h_k . grad phi_n along G_k
//
// Sideways comes from the plate's tilt. The strings lie a lever l_k above the middle of the plate (the
// bridge's height and half the plate's thickness), so where the plate tilts they swing along h_k, across
// their own direction. s_r scales it, and 0 switches it off.
//
// Above the modes. The plate has modes up to max_freq_hz and then none, while a real board goes on. What is
// missing answers a string like a resistance, R_v = 4 M / n up and down (M the plate's mass, n its modes per
// hertz) and R_v / kappa sideways, kappa = (s_r l_k k_h)^2 / 2 with k_h the wavenumber of a bending wave
// along h_k at max_freq_hz. The bridge makes its elements from these (bridge.hpp), three times as strong as
// the smooth plate's: kStandinHighBandScale says why. The network that stands for the board's many high modes
// is sized by n and the loss factor as well (high_band_tail.hpp).
//
// The microphones. Each stands at an offset (dx, dy, z) from the middle of the plate and hears it from far
// away, as if it sat in an endless wall. After the time r / c, r its distance, the pressure is
//
//   p(t) = sum_n rad_accel(m, n) a_n(t) + rad_vel(m, n) v_n(t),
//
// a_n and v_n the acceleration and the velocity of mode n. The two weights are the two parts of one complex
// number, G_n = rho / (2 pi r) times the integral of phi_n e^(i k e . (x - x_c)) over the plate, k = omega_n
// / c, e the direction to the microphone: rad_accel = Re G_n, rad_vel = -omega_n Im G_n, exact at the mode's
// own pitch. A microphone above the plate (z < 0) hears the same with the opposite sign: what pushes the air
// on one side draws it on the other. The default pair stands below; without a lid nobody can tell.

#include <cstddef>
#include <span>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/orthotropic_plate.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

inline constexpr int kBoardLowestNote = 21;                                  ///< A0, the lowest key
inline constexpr int kBoardHighestNote = 108;                                ///< C8, the highest
inline constexpr int kBoardKeys = kBoardHighestNote - kBoardLowestNote + 1;  ///< all 88

// ===========================================================================================================
// How strongly the bridge holds the strings above the board's modes
// ===========================================================================================================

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

// ===========================================================================================================
// What a board is made from
// ===========================================================================================================

/// The two bridges: where the strings land, and how the bridges are cut. Each field says what invalid_field()
/// accepts.
struct BridgeLayoutSpec {
  static constexpr int kMaxSegments = ModalBank<double>::kMaxPorts / 2;  ///< a segment has two ports

  /// The lowest MIDI note on the treble bridge, 23 to 107, so that either bridge has two keys. 41 is F2: the
  /// bass bridge then has A0 to E2 (piano_model.hpp, first_treble_note).
  int first_treble_note = 41;
  int bass_segments = 6;     ///< pieces of the bass bridge, 1 or more, a key on each
  int treble_segments = 10;  ///< pieces of the treble bridge, the same; at most kMaxSegments with the bass
  double margin_m = 0.15;    ///< how far inside the rim the outermost strings land [m], 0 or more
  double bass_lever_m = 0.0545;    ///< l, bass: a bridge 50 mm high and half the plate [m], 0 or more
  double treble_lever_m = 0.0295;  ///< l, treble: 25 mm and half the plate [m], 0 or more
  double rocking_scale = 1.0;      ///< s_r, how much of the rocking there is, 0 (none) or more
  double string_dir_x = 1.0;       ///< the direction of the strings, agraffe to bridge: a unit vector's x
  double string_dir_y = 0.0;       ///< and its y
  /// The speaking length of each key's strings, A0 to C8 [m], above 0 and not all the same. It gives the
  /// bridges their curve. default_board_standin() takes it from the piano's table.
  double key_length_m[kBoardKeys] = {};
  int key_strings[kBoardKeys] = {};  ///< how many strings each key has, 1 to 3, from the same table
};

/// A microphone, by its offset from the middle of the plate [m].
struct VirtualMicSpec {
  double dx_m = 0.0;  ///< along the strings
  double dy_m = 0.0;  ///< across them, towards the treble
  double z_m = 2.5;   ///< below the plate (above it: negative), never 0
};

/// What a board is made from. The defaults are placeholders: the plate's are explained in
/// orthotropic_plate.hpp, the bridges' levers come from technicians' tables.
struct BoardStandinSpec {
  static constexpr int kMaxMics = 4;  ///< the most microphones

  OrthotropicPlateSpec plate;  ///< the plate, with rules of its own (validate(OrthotropicPlateSpec))
  BridgeLayoutSpec bridges;    ///< the two bridges
  int mic_count = 2;           ///< microphones in use, 1 to kMaxMics
  /// Where they stand. The default pair is 2.5 m from the board on the +z side, one under the bass towards
  /// the tail, one under the treble. They do not mirror each other through the middle: two that did would
  /// hear every mode equally loud.
  VirtualMicSpec mics[kMaxMics] = {{0.35, -0.40, 2.5}, {0.05, 0.45, 2.5}, {}, {}};
  double air_density_kg_m3 = 1.204;  ///< of air at 20 C [kg/m^3], above 0
  double sound_speed_m_s = 343.0;    ///< in the same air [m/s], above 0
};

/// The default board: the plate and the bridges as above, with the keys of a piano, their lengths and numbers
/// of strings from default_piano_key and the split between the bridges from first_treble_note.
BoardStandinSpec default_board_standin(PianoModel model = PianoModel::grand_211) noexcept;

/// The name of the first field that no board can have, or nullptr for a valid specification: "plate" for any
/// of the plate's, "string_dir" for a direction that is no unit vector. What each field may be stands with it
/// above. bass_segments or treble_segments is also named where a segment would have no key: cut into equal
/// lengths, a bridge with few keys for its segments has empty ones (first_treble_note 23 leaves two keys for
/// the bass bridge's six).
[[nodiscard]] const char* invalid_field(const BoardStandinSpec& spec) noexcept;

/// invalid_argument where invalid_field() names a field, ok otherwise.
Status validate(const BoardStandinSpec& spec) noexcept;

// ===========================================================================================================
// What comes out
// ===========================================================================================================

/// One segment of a bridge.
struct BoardSegment {
  // -- Its bridge and its keys ------------------------------------------------------------------------------
  int bridge = 0;      ///< 0 the bass bridge, 1 the treble bridge
  int first_note = 0;  ///< the lowest MIDI note that lands on it
  int last_note = 0;   ///< the highest
  int strings = 0;     ///< how many strings those keys have together

  // -- Its line on the plate --------------------------------------------------------------------------------
  double length_m = 0.0;    ///< along the bridge [m]
  double centre_x_m = 0.0;  ///< the point halfway along it, x [m]
  double centre_y_m = 0.0;  ///< the same, y [m]
  int vertex_begin = 0;     ///< its corners are BoardStandin::vertex_x_m and vertex_y_m from here on
  int vertex_count = 0;     ///< how many corners

  // -- How it moves -----------------------------------------------------------------------------------------
  double h_dir_x = 0.0;   ///< h = z cross s, the direction it swings sideways in: a unit vector's x
  double h_dir_y = 0.0;   ///< and its y
  double lever_m = 0.0;   ///< l, from the middle of the plate up to the strings [m]
  double kappa_hb = 0.0;  ///< how many times more easily it moves sideways, above max_freq_hz
  double r_v_kg_s = 0.0;  ///< the resistance there, up and down [kg/s]
  double r_h_kg_s = 0.0;  ///< sideways [kg/s]; infinite without rocking
};

/// A board: its modes, its segments, and what they do to each other and to the microphones.
/// board_standin_alloc gives it memory from an arena, which must live as long as it does;
/// board_standin_generate fills it, as often as one likes.
struct BoardStandin {
  static constexpr int kMaxSegments = BridgeLayoutSpec::kMaxSegments;  ///< the most segments
  static constexpr int kMaxMics = BoardStandinSpec::kMaxMics;          ///< the most microphones
  static constexpr int kMaxVertices = kBoardKeys + 2 * kMaxSegments;   ///< every key, and two ends for each

  // -- The tables, in the arena's memory (board_standin_alloc) ----------------------------------------------
  int mode_capacity = 0;        ///< the modes there is room for: the length of a row below
  std::span<PlateMode> mode;    ///< [mode_capacity], in order of pitch
  std::span<double> weight;     ///< [2 kMaxSegments][mode_capacity], a row for each port: weight_at()
  std::span<double> rad_accel;  ///< [kMaxMics][mode_capacity], a row for each microphone: rad_accel_at()
  std::span<double> rad_vel;    ///< [kMaxMics][mode_capacity], the same: rad_vel_at()

  // -- The plate (board_standin_generate, from here on) -----------------------------------------------------
  int modes = 0;                      ///< modes in use, at most mode_capacity
  PlateRigidities rigidities;         ///< its stiffnesses and its mass
  double length_x_m = 0.0;            ///< along the strings [m]
  double width_y_m = 0.0;             ///< across them [m]
  double max_freq_hz = 0.0;           ///< f_N, how far up its modes go [Hz]
  double loss_factor = 0.0;           ///< eta
  double modal_density_per_hz = 0.0;  ///< n, its modes per hertz far up [1/Hz]
  double resistance_kg_s = 0.0;       ///< R_v = 4 M / n [kg/s]

  // -- The bridges ------------------------------------------------------------------------------------------
  int segments = 0;                      ///< S, of both bridges, the bass bridge's first
  BoardSegment segment[kMaxSegments];    ///< [segments]
  int note_segment[kBoardKeys] = {};     ///< the segment of each key, A0 to C8
  double landing_x_m[kBoardKeys] = {};   ///< where each key's string lands, x [m]
  double landing_y_m[kBoardKeys] = {};   ///< y [m]
  int vertex_total = 0;                  ///< corners of all segments' lines together
  double vertex_x_m[kMaxVertices] = {};  ///< [vertex_total], segment after segment, x [m]
  double vertex_y_m[kMaxVertices] = {};  ///< y [m]

  // -- The microphones --------------------------------------------------------------------------------------
  int mics = 0;  ///< microphones in use
  /// r, from the middle of the plate [m]: the sound arrives r / c later.
  double mic_distance_m[kMaxMics] = {};

  /// How many ports the bank has: two for each segment.
  [[nodiscard]] int ports() const noexcept { return 2 * segments; }
  /// The port of segment k's motion up and down.
  [[nodiscard]] static constexpr int vertical_port(int k) noexcept { return k; }
  /// The port of its motion sideways.
  [[nodiscard]] int horizontal_port(int k) const noexcept { return segments + k; }
  /// The segment on which a MIDI note's string lands, or -1 for a note there is no key for.
  [[nodiscard]] int segment_of_note(int midi_note) const noexcept {
    if (midi_note < kBoardLowestNote || midi_note > kBoardHighestNote) return -1;
    return note_segment[midi_note - kBoardLowestNote];
  }

  /// How far a unit of mode n moves a port.
  [[nodiscard]] double weight_at(int port, int n) const noexcept {
    return weight[static_cast<std::size_t>(port) * static_cast<std::size_t>(mode_capacity) +
                  static_cast<std::size_t>(n)];
  }
  /// The pressure at a microphone for a unit of mode n's acceleration [Pa s^2/m].
  [[nodiscard]] double rad_accel_at(int mic, int n) const noexcept {
    return rad_accel[static_cast<std::size_t>(mic) * static_cast<std::size_t>(mode_capacity) +
                     static_cast<std::size_t>(n)];
  }
  /// The pressure at a microphone for a unit of mode n's velocity [Pa s/m].
  [[nodiscard]] double rad_vel_at(int mic, int n) const noexcept {
    return rad_vel[static_cast<std::size_t>(mic) * static_cast<std::size_t>(mode_capacity) +
                   static_cast<std::size_t>(n)];
  }
};

// ===========================================================================================================
// Making one, while the piano is built
// ===========================================================================================================

/// The bytes that board_standin_alloc takes from an arena for this specification, with room for extra_modes
/// more than the plate has; 0 for an invalid one.
std::size_t board_standin_bytes(const BoardStandinSpec& spec, int extra_modes = 0) noexcept;

/// Gives `out` memory for the plate's modes and extra_modes more, so that another board with a few modes more
/// can be made in it later. invalid_argument for an invalid specification or a negative extra_modes,
/// out_of_memory where the arena is too small; `out` is then as it was.
Status board_standin_alloc(const BoardStandinSpec& spec, Arena& arena, BoardStandin& out,
                           int extra_modes = 0) noexcept;

/// Makes the board in the memory that `out` has. Allocates nothing, so a control may make the board anew
/// while the piano plays; it takes some 0.1 ms on the M2 Pro (BM_BoardStandinGenerate), a sixth of what a
/// control tick of 32 samples lasts at 48 kHz, so not all of it in one tick. invalid_argument for an invalid
/// specification or for more modes than there is room for, and `out` may then be half written; not_ready
/// without memory.
Status board_standin_generate(const BoardStandinSpec& spec, BoardStandin& out) noexcept;

/// board_standin_alloc, then board_standin_generate.
Status make_board_standin(const BoardStandinSpec& spec, Arena& arena, BoardStandin& out) noexcept;

// ===========================================================================================================
// The bank that plays it
// ===========================================================================================================

/// Makes the bank that plays a board at the sample rate fs [Hz]: each mode with exactly its pitch and decay
/// (design_resonant_mode), and the weights of the 2 S ports. The bank's energy() and its audits are then the
/// board's. `role` says at which frequency each mode's level is exact (mode_design.hpp); empty for plain
/// modes, which the stand-in's are. not_ready for a board that is still empty; invalid_argument for another
/// number of roles than modes, a byte that is no role, or a mode that does not fit below fs / 2;
/// out_of_memory where the arena is too small for the bank.
template <class T>
Status init_board_bank(ModalBank<T>& bank, Arena& arena, const BoardStandin& board, double fs,
                       std::span<const ModeRole> role = {}) noexcept {
  if (board.modes <= 0 || board.segments <= 0 || board.modes > board.mode_capacity) return Status::not_ready;
  if (!role.empty() && role.size() != static_cast<std::size_t>(board.modes)) return Status::invalid_argument;
  if (const Status s = bank.init(arena, board.modes, board.ports(), fs); s != Status::ok) return s;

  for (int n = 0; n < board.modes; ++n) {
    const auto i = static_cast<std::size_t>(n);
    const PlateMode& mode = board.mode[i];
    const ModeRole mode_role = role.empty() ? ModeRole::plain : role[i];
    ModeCoeffs coeffs;
    const Status s =
        design_resonant_mode(mode.freq_hz, mode.decay_per_s, mode.mass_kg, fs, mode_role, coeffs);
    if (s != Status::ok) return s;
    bank.set_mode(n, coeffs);
  }
  for (int port = 0; port < board.ports(); ++port)
    for (int n = 0; n < board.modes; ++n) bank.set_weight(port, n, board.weight_at(port, n));
  bank.prepare();
  return Status::ok;
}

}  // namespace bdsm
