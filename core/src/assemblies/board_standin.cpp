// -- Assemblies / Board stand-in (implementation): the simplified soundboard, made when a piano is built ----
// OBJECT:    board_standin.hpp's functions but its template: the default board (default_board_standin), what
//            no board can be (invalid_field, validate), the memory one takes (board_standin_bytes,
//            board_standin_alloc), and the board itself (board_standin_generate): the plate's modes, the
//            bridges cut into segments, how far each mode moves each segment, and what each microphone hears.
// INVARIANT: the arithmetic is that of the Python reference, operation by operation and without fused
//            multiply-adds; the averages over a segment are exact, not sampled; the bytes asked for are the
//            bytes taken; generating allocates nothing. None of it runs on the audio thread.
// ENFORCED:  test: tests/python/test_board_standin.py's test_cpp_matches_the_python_reference (frequencies to
//            1e-14, weights to 1e-12 of the largest) and test_board_standin.cpp's cases that begin with
//            "board description" (the geometry, the weights against sums over many points, the microphones,
//            the memory, every refusal). That none of it runs on the audio thread is a convention: nothing
//            here is BDSM_NONBLOCKING.
// SEE:       board_standin.hpp (the model, its frame and its numbers); tools/bdsmtools/fem/board_standin.py
//            (the reference, which teaches the physics); orthotropic_plate.hpp (the plate's closed forms);
//            bridge_line.hpp (a bridge as a line); board_frame.hpp (the signs).
//
// Overview. The simplified board is a rectangular plate whose modes are products of sines, so everything the
// piano needs of it can be written down without solving anything. board_standin_generate does so in three
// steps:
//
//   1. describe_plate   the plate's stiffness and mass, its modes up to the limit, and the resistance that
//                       stands in for the modes above it, which are left out;
//   2. lay_bridges      the strings' landing points, the two bridges through them, each cut into segments of
//                       equal length; and for every segment its line, its keys, and how far each mode moves
//                       it (weigh_segment);
//   3. set_radiation    how loud each microphone hears each mode.
//
// Step 2 does most of the work. How far a mode moves a segment is the mean of its shape along the segment's
// line, and that line is a chain of straight pieces from landing point to landing point. Along a straight
// piece the mean of a product of sines has a closed form (orthotropic_plate.hpp, plate_piece_average), so
// nothing is sampled. WaveTable below makes it cheap enough for a control that moves the board while the
// piano plays.

#include "bdsm/assemblies/board_standin.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "bdsm/assemblies/board_frame.hpp"
#include "bdsm/assemblies/bridge_line.hpp"
#include "bdsm/assemblies/piano_tables.hpp"

namespace bdsm {
namespace {

constexpr double kPi = std::numbers::pi;  ///< pi, to double's precision

/// Finite and above zero; false for a NaN.
bool finite_positive(double x) noexcept { return std::isfinite(x) && x > 0.0; }

/// Finite and not below zero; false for a NaN.
bool finite_nonnegative(double x) noexcept { return std::isfinite(x) && x >= 0.0; }

// ===========================================================================================================
// The bridges: where the strings land, and how a bridge is cut
// ===========================================================================================================

/// Where the string of each key lands on the plate: x by its speaking length, y by its key, both stretched so
/// that the outermost strings land margin_m inside the rim. Needs what invalid_field() has checked before it
/// asks: lengths that are positive and not all the same, and a margin that leaves room.
void landing_points(const BoardStandinSpec& spec, double (&x_m)[kBoardKeys],
                    double (&y_m)[kBoardKeys]) noexcept {
  const BridgeLayoutSpec& layout = spec.bridges;
  double shortest = layout.key_length_m[0];
  double longest = layout.key_length_m[0];
  for (int key = 1; key < kBoardKeys; ++key) {
    shortest = std::fmin(shortest, layout.key_length_m[key]);
    longest = std::fmax(longest, layout.key_length_m[key]);
  }
  const double margin = layout.margin_m;
  const double x_room = spec.plate.length_x_m - 2.0 * margin;
  const double y_room = spec.plate.width_y_m - 2.0 * margin;
  for (int key = 0; key < kBoardKeys; ++key) {
    x_m[key] = margin + (layout.key_length_m[key] - shortest) / (longest - shortest) * x_room;
    y_m[key] = margin + static_cast<double>(key) / static_cast<double>(kBoardKeys - 1) * y_room;
  }
}

/// One of the two bridges, as the specification has it. Keys are counted from A0 = 0.
struct Bridge {
  int first_key = 0;     ///< its lowest key
  int end_key = 0;       ///< one past its highest
  int segments = 0;      ///< how many pieces it is cut into
  double lever_m = 0.0;  ///< l, from the middle of the plate up to its strings [m]
};

/// The bass bridge (0) or the treble bridge (1).
Bridge bridge_of(const BridgeLayoutSpec& layout, int which) noexcept {
  const int split = layout.first_treble_note - kBoardLowestNote;
  if (which == 0) return {0, split, layout.bass_segments, layout.bass_lever_m};
  return {split, kBoardKeys, layout.treble_segments, layout.treble_lever_m};
}

/// A bridge laid through its strings' landing points and cut into segments of equal length.
struct CutBridge {
  BridgeLine line;  ///< through the landing points
  /// Where along the line each segment begins, and after the last one where the line ends [m].
  double bound_m[BridgeLayoutSpec::kMaxSegments + 1] = {};
  int key_segment[kBoardKeys] = {};  ///< for each of its keys, the segment it lands on
};

/// Lays and cuts one bridge. A key belongs to the last segment that begins at or before its landing point.
void cut_bridge(const Bridge& bridge, const double (&x_m)[kBoardKeys], const double (&y_m)[kBoardKeys],
                CutBridge& out) noexcept {
  out.line = BridgeLine{};
  for (int key = bridge.first_key; key < bridge.end_key; ++key) out.line.add({x_m[key], y_m[key]});

  const double length = out.line.length_m();
  for (int s = 0; s < bridge.segments; ++s)
    out.bound_m[s] = length * static_cast<double>(s) / static_cast<double>(bridge.segments);
  out.bound_m[bridge.segments] = length;  // to the bit, not by way of the quotient

  for (int point = 0; point < out.line.points; ++point) {
    int s = 0;
    while (s + 1 < bridge.segments && out.bound_m[s + 1] <= out.line.along_m[point]) ++s;
    out.key_segment[point] = s;
  }
}

/// Whether some segment of a bridge has no key on it. Cuts of equal length do that to a bridge with few keys
/// for its segments: two keys on the bass bridge's six, say.
bool has_empty_segment(const Bridge& bridge, const CutBridge& cut) noexcept {
  int keys[BridgeLayoutSpec::kMaxSegments] = {};
  for (int point = 0; point < cut.line.points; ++point) ++keys[cut.key_segment[point]];
  for (int s = 0; s < bridge.segments; ++s)
    if (keys[s] == 0) return true;
  return false;
}

}  // namespace

// ===========================================================================================================
// The specification
// ===========================================================================================================

/// The plate and the bridges have their defaults from the header; here the piano's table adds its keys.
BoardStandinSpec default_board_standin(PianoModel model) noexcept {
  BoardStandinSpec spec;
  spec.bridges.first_treble_note = first_treble_note(model);
  for (int key = 0; key < kBoardKeys; ++key) {
    // The sample rate plays no part in a string's length or number, but a key's specification needs one.
    const StringKeySpec strings = default_piano_key(kBoardLowestNote + key, 48000.0, model);
    spec.bridges.key_length_m[key] = strings.strings[0].length_m;
    spec.bridges.key_strings[key] = strings.unison;
  }
  return spec;
}

/// One line for each field, then the one rule that needs the bridges laid: a key on every segment. Written so
/// that a NaN, for which every comparison is false, is refused as well.
const char* invalid_field(const BoardStandinSpec& spec) noexcept {
  // 1. The plate, which has rules of its own.
  if (validate(spec.plate) != Status::ok) return "plate";

  // 2. The bridges: their segments, the split between them, their place, their height.
  const BridgeLayoutSpec& layout = spec.bridges;
  if (layout.bass_segments < 1) return "bass_segments";
  if (layout.treble_segments < 1) return "treble_segments";
  // Both together. Not written as a sum, which two counts near INT_MAX would overflow past the check.
  if (layout.bass_segments > BridgeLayoutSpec::kMaxSegments - layout.treble_segments)
    return "treble_segments";
  if (layout.first_treble_note < kBoardLowestNote + 2 || layout.first_treble_note > kBoardHighestNote - 1)
    return "first_treble_note";  // two keys on each bridge at least: a line needs two points
  if (!(finite_nonnegative(layout.margin_m) && 2.0 * layout.margin_m < spec.plate.length_x_m &&
        2.0 * layout.margin_m < spec.plate.width_y_m))
    return "margin_m";
  if (!finite_nonnegative(layout.bass_lever_m)) return "bass_lever_m";
  if (!finite_nonnegative(layout.treble_lever_m)) return "treble_lever_m";
  if (!finite_nonnegative(layout.rocking_scale)) return "rocking_scale";
  const double direction2 =
      layout.string_dir_x * layout.string_dir_x + layout.string_dir_y * layout.string_dir_y;
  if (!(std::fabs(direction2 - 1.0) <= 1.0e-9)) return "string_dir";  // a unit vector, to rounding

  // 3. The strings: their lengths, not all the same, and one to three for a key.
  double shortest = std::numeric_limits<double>::infinity();
  double longest = -shortest;
  for (int key = 0; key < kBoardKeys; ++key) {
    if (!finite_positive(layout.key_length_m[key])) return "key_length_m";
    if (layout.key_strings[key] < 1 || layout.key_strings[key] > 3) return "key_strings";
    shortest = std::fmin(shortest, layout.key_length_m[key]);
    longest = std::fmax(longest, layout.key_length_m[key]);
  }
  if (!(longest > shortest)) return "key_length_m";

  // 4. The air and who listens. A microphone in the plate itself would have no side.
  if (spec.mic_count < 1 || spec.mic_count > BoardStandinSpec::kMaxMics) return "mic_count";
  for (int m = 0; m < spec.mic_count; ++m) {
    const VirtualMicSpec& mic = spec.mics[m];
    if (!(std::isfinite(mic.dx_m) && std::isfinite(mic.dy_m) && std::isfinite(mic.z_m) && mic.z_m != 0.0))
      return "mics";
  }
  if (!finite_positive(spec.air_density_kg_m3)) return "air_density_kg_m3";
  if (!finite_positive(spec.sound_speed_m_s)) return "sound_speed_m_s";

  // 5. A key on every segment.
  double x_m[kBoardKeys];
  double y_m[kBoardKeys];
  landing_points(spec, x_m, y_m);
  for (int which = 0; which < 2; ++which) {
    const Bridge bridge = bridge_of(layout, which);
    CutBridge cut;
    cut_bridge(bridge, x_m, y_m, cut);
    if (has_empty_segment(bridge, cut)) return which == 0 ? "bass_segments" : "treble_segments";
  }
  return nullptr;
}

/// invalid_field() as a Status, for callers that need no name.
Status validate(const BoardStandinSpec& spec) noexcept {
  return invalid_field(spec) == nullptr ? Status::ok : Status::invalid_argument;
}

// ===========================================================================================================
// The memory of a board
// ===========================================================================================================

namespace {

/// How many entries each table of a board has, for a number of modes. board_standin_bytes,
/// board_standin_alloc and the check before generating all ask here, so they cannot disagree. The tables have
/// rows for all the segments and microphones a board may have, so that the same memory takes any board with
/// as many modes.
struct TableSizes {
  std::size_t modes = 0;      ///< one PlateMode for each mode
  std::size_t weights = 0;    ///< two weights for each mode at every segment: up and down, and sideways
  std::size_t radiation = 0;  ///< a weight for each mode at every microphone; there are two such tables

  /// The sizes for `count` modes.
  explicit TableSizes(int count) noexcept
      : modes(static_cast<std::size_t>(count)),
        weights(static_cast<std::size_t>(2 * BoardStandin::kMaxSegments) * modes),
        radiation(static_cast<std::size_t>(BoardStandin::kMaxMics) * modes) {}
};

/// How many modes a board of this specification gets room for: the plate's own and extra_modes more. 0 where
/// there can be no such board.
int capacity_for(const BoardStandinSpec& spec, int extra_modes) noexcept {
  if (validate(spec) != Status::ok || extra_modes < 0) return 0;
  const int modes = plate_mode_count(spec.plate, spec.plate.max_freq_hz);
  if (modes < 1 || modes > kMaxPlateModes - extra_modes) return 0;
  return modes + extra_modes;
}

}  // namespace

/// Adds up what board_standin_alloc will take, table by table.
std::size_t board_standin_bytes(const BoardStandinSpec& spec, int extra_modes) noexcept {
  const int capacity = capacity_for(spec, extra_modes);
  if (capacity < 1) return 0;
  const TableSizes size(capacity);
  return Arena::bytes_for<PlateMode>(size.modes) + Arena::bytes_for<double>(size.weights) +
         2 * Arena::bytes_for<double>(size.radiation);
}

/// Takes the four tables from the arena, and gives them to `out` only when all four are there.
Status board_standin_alloc(const BoardStandinSpec& spec, Arena& arena, BoardStandin& out,
                           int extra_modes) noexcept {
  const int capacity = capacity_for(spec, extra_modes);
  if (capacity < 1) return Status::invalid_argument;
  const TableSizes size(capacity);
  const std::span<PlateMode> mode = arena.alloc<PlateMode>(size.modes);
  const std::span<double> weight = arena.alloc<double>(size.weights);
  const std::span<double> rad_accel = arena.alloc<double>(size.radiation);
  const std::span<double> rad_vel = arena.alloc<double>(size.radiation);
  if (mode.empty() || weight.empty() || rad_accel.empty() || rad_vel.empty()) return Status::out_of_memory;

  out = BoardStandin{};
  out.mode_capacity = capacity;
  out.mode = mode;
  out.weight = weight;
  out.rad_accel = rad_accel;
  out.rad_vel = rad_vel;
  return Status::ok;
}

namespace {

/// Whether a board has the memory that its mode_capacity promises.
bool has_memory(const BoardStandin& board) noexcept {
  if (board.mode_capacity < 1) return false;
  const TableSizes size(board.mode_capacity);
  return board.mode.size() >= size.modes && board.weight.size() >= size.weights &&
         board.rad_accel.size() >= size.radiation && board.rad_vel.size() >= size.radiation;
}

// ===========================================================================================================
// Step 1: the plate
// ===========================================================================================================

/// The plate's modes and its numbers. The modes above the limit are many and close together, so that they
/// answer like a plain resistance, 4 M / n for a plate of mass M with n modes per hertz (ADR-0002 5.1).
Status describe_plate(const OrthotropicPlateSpec& plate, BoardStandin& out) noexcept {
  PlateRigidities rigidities;
  if (const Status s = plate_rigidities(plate, rigidities); s != Status::ok) return s;
  const std::span<PlateMode> room = out.mode.first(static_cast<std::size_t>(out.mode_capacity));
  int modes = 0;
  if (const Status s = plate_modes(plate, plate.max_freq_hz, room, modes); s != Status::ok) return s;
  if (modes < 1) return Status::invalid_argument;

  out.modes = modes;
  out.rigidities = rigidities;
  out.length_x_m = plate.length_x_m;
  out.width_y_m = plate.width_y_m;
  out.max_freq_hz = plate.max_freq_hz;
  out.loss_factor = plate.loss_factor;
  out.modal_density_per_hz = plate_modal_density(plate);
  out.resistance_kg_s = high_band_resistance_kg_s(rigidities.mass_kg, out.modal_density_per_hz);
  return Status::ok;
}

// ===========================================================================================================
// Step 2: the segments and their weights
// ===========================================================================================================

/// A straight piece of a segment's line.
struct Piece {
  BoardPoint from;        ///< where it begins
  BoardPoint to;          ///< where it ends
  double length_m = 0.0;  ///< between the two [m]
};

/// The sines and cosines that one straight piece needs along one axis, for every number of half waves.
///
/// Why a table. Along a piece the mean of sin(kx x) sin(ky y) needs the sine and cosine of kx x + ky y and of
/// kx x - ky y, halfway along the piece and for half its length: six for every mode. But by the formulas for
/// the sine and cosine of a sum they come from those of kx x and of ky y alone, and there are far fewer kx
/// and ky than modes. So a piece takes four for every kx and ky that occurs, and products after that.
///
/// Each column is read by the number of half waves; k is its wavenumber, m the piece's middle on this axis
/// and d how far the piece goes along it.
struct WaveTable {
  static constexpr int kMostHalfWaves = 256;  ///< a mode with more goes the long way (plate_piece_average)

  double cos_middle[kMostHalfWaves + 1];  ///< cos(k m)
  double sin_middle[kMostHalfWaves + 1];  ///< sin(k m)
  double cos_half[kMostHalfWaves + 1];    ///< cos(k d / 2)
  double sin_half[kMostHalfWaves + 1];    ///< sin(k d / 2)

  /// Fills in 1 to `most` half waves on a plate of this length [m], for a piece from `from` to `to` [m]. k is
  /// worked out just as plate_modes does it, to the bit.
  void fill(int most, double plate_length, double from, double to) noexcept {
    const double middle = 0.5 * (from + to);
    const double distance = to - from;
    for (int half_waves = 1; half_waves <= most; ++half_waves) {
      const double k = static_cast<double>(half_waves) * kPi / plate_length;
      cos_middle[half_waves] = std::cos(k * middle);
      sin_middle[half_waves] = std::sin(k * middle);
      cos_half[half_waves] = std::cos(0.5 * (k * distance));
      sin_half[half_waves] = std::sin(0.5 * (k * distance));
    }
  }
};

/// sin(u) / u, from u and sin(u). Near 0 the quotient would lose digits, since sin(u) comes from a difference
/// of products and is off by some 1e-16; below 0.01 the series is right to 3e-22.
double sinc_from(double u, double sin_u) noexcept {
  if (std::fabs(u) < 1.0e-2) {
    const double u2 = u * u;
    return 1.0 - u2 / 6.0 * (1.0 - u2 / 20.0 * (1.0 - u2 / 42.0));
  }
  return sin_u / u;
}

/// The means of a mode's shape and of its slopes along a piece, from the piece's two tables. It is
/// plate_piece_average's formula: with "less" for kx x - ky y and "more" for kx x + ky y,
///
///   phi      = (cos(less) sinc(d_less) - cos(more) sinc(d_more)) / 2
///   dphi/dx  = kx (sin(more) sinc(d_more) - sin(less) sinc(d_less)) / 2
///   dphi/dy  = ky (sin(more) sinc(d_more) + sin(less) sinc(d_less)) / 2,
///
/// each angle taken at the piece's middle, and d the half of what it changes along the piece.
ShapeAverage mean_along(const PlateMode& mode, const Piece& piece, const WaveTable& along_x,
                        const WaveTable& along_y) noexcept {
  // 1. The two angles at the middle, by the formulas for a sum and a difference.
  const double cos_x = along_x.cos_middle[mode.i];
  const double sin_x = along_x.sin_middle[mode.i];
  const double cos_y = along_y.cos_middle[mode.j];
  const double sin_y = along_y.sin_middle[mode.j];
  const double cos_less = cos_x * cos_y + sin_x * sin_y;
  const double cos_more = cos_x * cos_y - sin_x * sin_y;
  const double sin_less = sin_x * cos_y - cos_x * sin_y;
  const double sin_more = sin_x * cos_y + cos_x * sin_y;

  // 2. The two halves of what they change by, and their sinc in the same way.
  const double x_change = mode.kx_rad_m * (piece.to.x_m - piece.from.x_m);
  const double y_change = mode.ky_rad_m * (piece.to.y_m - piece.from.y_m);
  const double sin_x_cos_y = along_x.sin_half[mode.i] * along_y.cos_half[mode.j];
  const double cos_x_sin_y = along_x.cos_half[mode.i] * along_y.sin_half[mode.j];
  const double sinc_less = sinc_from(0.5 * (x_change - y_change), sin_x_cos_y - cos_x_sin_y);
  const double sinc_more = sinc_from(0.5 * (x_change + y_change), sin_x_cos_y + cos_x_sin_y);

  ShapeAverage mean;
  mean.phi = 0.5 * (cos_less * sinc_less - cos_more * sinc_more);
  mean.dphi_dx = 0.5 * mode.kx_rad_m * (sin_more * sinc_more - sin_less * sinc_less);
  mean.dphi_dy = 0.5 * mode.ky_rad_m * (sin_more * sinc_more + sin_less * sinc_less);
  return mean;
}

/// Adds one straight piece to the sums of its segment: for every mode the piece's length times the mean of
/// the deflection phi along it, and times the mean of the slope h . grad phi, h the direction sideways.
void add_piece(const BoardStandin& board, const Piece& piece, const BoardSegment& segment,
               std::span<double> deflection, std::span<double> slope) noexcept {
  const std::span<const PlateMode> modes = board.mode.first(static_cast<std::size_t>(board.modes));
  int most_x = 0;
  int most_y = 0;
  for (const PlateMode& mode : modes) {
    most_x = std::max(most_x, std::min(mode.i, WaveTable::kMostHalfWaves));
    most_y = std::max(most_y, std::min(mode.j, WaveTable::kMostHalfWaves));
  }
  WaveTable along_x;
  WaveTable along_y;
  along_x.fill(most_x, board.length_x_m, piece.from.x_m, piece.to.x_m);
  along_y.fill(most_y, board.width_y_m, piece.from.y_m, piece.to.y_m);

  for (std::size_t n = 0; n < modes.size(); ++n) {
    const PlateMode& mode = modes[n];
    const bool in_tables = mode.i <= WaveTable::kMostHalfWaves && mode.j <= WaveTable::kMostHalfWaves;
    const ShapeAverage mean =
        in_tables ? mean_along(mode, piece, along_x, along_y)
                  : plate_piece_average(mode, piece.from.x_m, piece.from.y_m, piece.to.x_m, piece.to.y_m);
    deflection[n] += piece.length_m * mean.phi;
    slope[n] += piece.length_m * (segment.h_dir_x * mean.dphi_dx + segment.h_dir_y * mean.dphi_dy);
  }
}

/// How far a unit of each mode moves segment k: up and down the mean of the deflection along its line,
/// sideways the mean of the slope times the lever, since a plate that tilts swings the strings above it to
/// the side.
void weigh_segment(const BoardStandinSpec& spec, BoardStandin& out, int k) noexcept {
  const BoardSegment& segment = out.segment[k];
  const auto row = [&out](int port) {
    const auto capacity = static_cast<std::size_t>(out.mode_capacity);
    return out.weight.subspan(static_cast<std::size_t>(port) * capacity, static_cast<std::size_t>(out.modes));
  };
  const std::span<double> vertical = row(out.vertical_port(k));
  const std::span<double> sideways = row(out.horizontal_port(k));
  for (double& weight : vertical) weight = 0.0;
  for (double& weight : sideways) weight = 0.0;

  double length_m = 0.0;
  for (int corner = 0; corner + 1 < segment.vertex_count; ++corner) {
    const int v = segment.vertex_begin + corner;
    Piece piece;
    piece.from = {out.vertex_x_m[v], out.vertex_y_m[v]};
    piece.to = {out.vertex_x_m[v + 1], out.vertex_y_m[v + 1]};
    piece.length_m = std::hypot(piece.to.x_m - piece.from.x_m, piece.to.y_m - piece.from.y_m);
    add_piece(out, piece, segment, vertical, sideways);
    length_m += piece.length_m;
  }

  // The strings lie on the plate's upper side, a lever above its middle (board_frame.hpp has the sign).
  const double lever = board_frame::kRockingSign * spec.bridges.rocking_scale * segment.lever_m;
  for (double& weight : vertical) weight = weight / length_m;
  for (double& weight : sideways) weight = lever * weight / length_m;
}

/// The segment's line, corner by corner: where it begins, the landing points within it, where it ends. The
/// corners of all segments stand one after the other in the board's vertex table.
void trace_segment(const BridgeLine& line, double begin_m, double end_m, BoardStandin& out,
                   BoardSegment& segment) noexcept {
  segment.vertex_begin = out.vertex_total;
  const auto add_corner = [&out](BoardPoint corner) {
    out.vertex_x_m[out.vertex_total] = corner.x_m;
    out.vertex_y_m[out.vertex_total] = corner.y_m;
    ++out.vertex_total;
  };
  add_corner(line.at(begin_m));
  for (int point = 0; point < line.points; ++point)
    if (begin_m < line.along_m[point] && line.along_m[point] < end_m) add_corner(line.point[point]);
  add_corner(line.at(end_m));

  segment.vertex_count = out.vertex_total - segment.vertex_begin;
  segment.length_m = end_m - begin_m;
  const BoardPoint middle = line.at(0.5 * (begin_m + end_m));
  segment.centre_x_m = middle.x_m;
  segment.centre_y_m = middle.y_m;
}

/// The segment's keys, the lowest and the highest, and how many strings they have together. Every segment has
/// at least one key (invalid_field).
void count_keys(const BoardStandinSpec& spec, const Bridge& bridge, const BoardStandin& board, int k,
                BoardSegment& segment) noexcept {
  segment.first_note = -1;
  for (int key = bridge.first_key; key < bridge.end_key; ++key) {
    if (board.note_segment[key] != k) continue;
    if (segment.first_note < 0) segment.first_note = kBoardLowestNote + key;
    segment.last_note = kBoardLowestNote + key;
    segment.strings += spec.bridges.key_strings[key];
  }
}

/// Lays the two bridges and describes their segments one by one, the bass bridge's first.
void lay_bridges(const BoardStandinSpec& spec, BoardStandin& out) noexcept {
  const BridgeLayoutSpec& layout = spec.bridges;
  landing_points(spec, out.landing_x_m, out.landing_y_m);
  out.segments = layout.bass_segments + layout.treble_segments;
  out.vertex_total = 0;

  // Sideways is h = z cross s, s the direction of the strings; the bending wavenumber in that direction at
  // the modes' upper limit says how much more easily a segment moves sideways than up and down above it.
  const double h_x = -layout.string_dir_y;
  const double h_y = layout.string_dir_x;
  const double wavenumber = plate_bending_wavenumber(out.rigidities, out.max_freq_hz, std::atan2(h_y, h_x));

  int k = 0;  // the segment, counted over both bridges
  for (int which = 0; which < 2; ++which) {
    const Bridge bridge = bridge_of(layout, which);
    CutBridge cut;
    cut_bridge(bridge, out.landing_x_m, out.landing_y_m, cut);
    for (int point = 0; point < cut.line.points; ++point)
      out.note_segment[bridge.first_key + point] = k + cut.key_segment[point];

    const double rocking = layout.rocking_scale * bridge.lever_m * wavenumber;  // s_r l k_h
    const double kappa = rocking * rocking / 2.0;                               // ADR-0002 5.3
    for (int s = 0; s < bridge.segments; ++s, ++k) {
      BoardSegment& segment = out.segment[k];
      segment = BoardSegment{};
      segment.bridge = which;
      segment.h_dir_x = h_x;
      segment.h_dir_y = h_y;
      segment.lever_m = bridge.lever_m;
      segment.kappa_hb = kappa;
      segment.r_v_kg_s = out.resistance_kg_s;
      // Without rocking nothing moves it sideways: an infinite resistance.
      segment.r_h_kg_s = kappa > 0.0 ? out.resistance_kg_s / kappa : std::numeric_limits<double>::infinity();
      trace_segment(cut.line, cut.bound_m[s], cut.bound_m[s + 1], out, segment);
      count_keys(spec, bridge, out, k, segment);
      weigh_segment(spec, out, k);
    }
  }
}

// ===========================================================================================================
// Step 3: the microphones
// ===========================================================================================================

/// How loud each microphone hears each mode, from far away: rho / (2 pi r) times the integral of the shape
/// over the plate, every point with its phase towards the microphone. The phases make it a complex number G.
/// Its real part goes with the mode's acceleration, its imaginary part with the velocity, right at the mode's
/// own pitch: sound is a wave, and what lies a quarter of a period behind follows the velocity.
void set_radiation(const BoardStandinSpec& spec, BoardStandin& out) noexcept {
  out.mics = spec.mic_count;
  const auto capacity = static_cast<std::size_t>(out.mode_capacity);
  for (int m = 0; m < spec.mic_count; ++m) {
    const VirtualMicSpec& mic = spec.mics[m];
    const double distance = std::sqrt(mic.dx_m * mic.dx_m + mic.dy_m * mic.dy_m + mic.z_m * mic.z_m);
    const double x_part = mic.dx_m / distance;        // the direction to the microphone, along x
    const double y_part = mic.dy_m / distance;        // and along y
    const double side = mic.z_m >= 0.0 ? 1.0 : -1.0;  // what pushes the air on one side draws it on the other
    const double scale = spec.air_density_kg_m3 / (2.0 * kPi * distance) * side;
    out.mic_distance_m[m] = distance;

    const std::size_t row = static_cast<std::size_t>(m) * capacity;
    for (std::size_t n = 0; n < static_cast<std::size_t>(out.modes); ++n) {
      const PlateMode& mode = out.mode[n];
      const double omega = 2.0 * kPi * mode.freq_hz;
      const double wavenumber = omega / spec.sound_speed_m_s;
      // The integral is a product, one factor for each axis, both complex.
      double x_re = 0.0;
      double x_im = 0.0;
      double y_re = 0.0;
      double y_im = 0.0;
      plate_far_field_1d(mode.i, out.length_x_m, wavenumber * x_part, x_re, x_im);
      plate_far_field_1d(mode.j, out.width_y_m, wavenumber * y_part, y_re, y_im);
      const double g_re = scale * (x_re * y_re - x_im * y_im);
      const double g_im = scale * (x_re * y_im + x_im * y_re);
      out.rad_accel[row + n] = g_re;
      out.rad_vel[row + n] = -omega * g_im;
    }
  }
}

}  // namespace

// ===========================================================================================================
// The board
// ===========================================================================================================

/// The three steps of the overview.
Status board_standin_generate(const BoardStandinSpec& spec, BoardStandin& out) noexcept {
  if (validate(spec) != Status::ok) return Status::invalid_argument;
  if (!has_memory(out)) return Status::not_ready;
  if (const Status s = describe_plate(spec.plate, out); s != Status::ok) return s;
  lay_bridges(spec, out);
  set_radiation(spec, out);
  return Status::ok;
}

/// Memory first, then the board in it.
Status make_board_standin(const BoardStandinSpec& spec, Arena& arena, BoardStandin& out) noexcept {
  if (const Status s = board_standin_alloc(spec, arena, out); s != Status::ok) return s;
  return board_standin_generate(spec, out);
}

}  // namespace bdsm
