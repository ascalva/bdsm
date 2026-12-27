// -- Assemblies / Synthetic board (implementation): the soundboard of ADR-0002's study ----------------------
// OBJECT:    synthetic_board.hpp's functions: what no board can be (invalid_field), the plate's modes and
//            their count, its two bridges cut into segments, and how far each mode moves each segment.
// INVARIANT: the numbers are those of ADR-0002's study and follow nothing that the piano has changed since:
//            the lengths of its strings stand in a table here; a refused specification leaves the board as
//            it was; the arena gives everything at once, and required_bytes() is what init() takes, with one
//            cache line to spare. All of this runs while a piano is built, never on the audio thread.
// ENFORCED:  test: test_bridge.cpp's "the synthetic board's segment admittance is a Gram matrix, dense with
//            rocking" (182 modes, the segments, the weights) and test_high_band.cpp's "the board gives
//            R = 4M/n, which predicts its mode count above f_N; the default elements" (its mass, its modal
//            density, kappa). That none of it runs on the audio thread is a convention: nothing here is
//            BDSM_NONBLOCKING.
// SEE:       synthetic_board.hpp (what this board is for, and its numbers); bridge_line.hpp (a bridge as a
//            line); board_frame.hpp (the signs); board_standin.cpp (the board that a piano gets).
//
// Overview. The board is a rectangle of wood, stiffer along the grain than across it, that rests on its four
// edges. The modes of such a plate are products of sines,
//
//   phi(x, y) = sin(kx x) sin(ky y),   kx = i pi / a,  ky = j pi / b,   i, j = 1, 2, ...
//   rho h omega^2 = D_x kx^4 + 2 H kx^2 ky^2 + D_y ky^4,
//
// a and b its length and width [m], rho h its weight per area [kg/m^2], D_x and D_y its stiffness against
// bending along and across the grain and H against twisting [N m]. So nothing has to be solved. init() goes
// through it in this order:
//
//   1. take_memory      a column for each number a mode has, a row for each segment;
//   2. plate_of         the plate's stiffnesses and weight, from the wood's constants;
//   3. sort_modes       its modes up to fmax_hz, in order of frequency;
//   4. describe_modes   for each mode its damped pitch, its decay, its mass and the air it moves;
//   5. cut_bridges      the two bridges through the strings' landing points, cut into segments;
//   6. weigh_segment    how far each mode moves each segment, up and down and sideways.

#include "bdsm/assemblies/synthetic_board.hpp"

#include <cmath>
#include <cstddef>
#include <numbers>

#include "bdsm/assemblies/board_frame.hpp"
#include "bdsm/assemblies/bridge_line.hpp"
#include "bdsm/fp.hpp"

namespace bdsm {

namespace {

constexpr double kPi = std::numbers::pi;  ///< pi, to double's precision

/// Finite and above zero; false for a NaN.
bool finite_positive(double x) noexcept { return std::isfinite(x) && x > 0.0; }

/// Finite and not below zero; false for a NaN.
bool finite_nonnegative(double x) noexcept { return std::isfinite(x) && x >= 0.0; }

// ===========================================================================================================
// The plate and its waves
// ===========================================================================================================

/// The plate as a bending wave meets it (the letters are the overview's).
struct Plate {
  double dx_n_m = 0.0;       ///< D_x [N m]
  double dy_n_m = 0.0;       ///< D_y [N m], the ribs smeared into it
  double h_n_m = 0.0;        ///< H [N m]
  double rho_h_kg_m2 = 0.0;  ///< rho h [kg/m^2], the ribs smeared into it
};

/// The plate of a specification: D = E h^3 / 12 each way, H = nu_RL D_x + 2 G h^3 / 12. The study left out
/// the factor 1 / (1 - nu_LR nu_RL) of a plate that is wide in both directions, 1.01 for spruce.
Plate plate_of(const SyntheticBoardSpec& spec) noexcept {
  const double inertia_m3 = spec.thickness_m * spec.thickness_m * spec.thickness_m / 12.0;
  const double nu_rl = spec.nu_lr * spec.e_radial_pa / spec.e_long_pa;
  Plate plate;
  plate.dx_n_m = spec.e_long_pa * inertia_m3;
  plate.dy_n_m = spec.e_radial_pa * inertia_m3 * spec.rib_stiffness;
  plate.h_n_m = nu_rl * plate.dx_n_m + 2.0 * spec.g_lr_pa * inertia_m3;
  plate.rho_h_kg_m2 = spec.density_kg_m3 * spec.thickness_m * spec.rib_mass;
  return plate;
}

/// The frequency omega [rad/s] of the mode with the wavenumbers kx and ky [rad/m], losses aside.
double omega_of(const Plate& plate, double kx, double ky) noexcept {
  const double kx2 = kx * kx;
  const double ky2 = ky * ky;
  const double stiffness =
      plate.dx_n_m * kx2 * kx2 + 2.0 * plate.h_n_m * kx2 * ky2 + plate.dy_n_m * ky2 * ky2;
  return std::sqrt(stiffness / plate.rho_h_kg_m2);
}

/// The plate's modes per hertz, n = (a b / pi) sqrt(rho h) int_0^(pi/2) D(theta)^(-1/2) dtheta [1/Hz], with
/// D(theta) = D_x cos^4 + 2 H cos^2 sin^2 + D_y sin^4 the stiffness in the direction theta (ADR-0002 5.1).
/// The integral is Simpson's sum over 2048 intervals; what it adds up is smooth and never near zero.
double modal_density(const SyntheticBoardSpec& spec, const Plate& plate) noexcept {
  constexpr int kIntervals = 2048;
  const double step = 0.5 * kPi / kIntervals;
  double sum = 0.0;
  for (int i = 0; i <= kIntervals; ++i) {
    const double theta = i * step;
    const double cos2 = std::cos(theta) * std::cos(theta);
    const double sin2 = std::sin(theta) * std::sin(theta);
    const double stiffness =
        plate.dx_n_m * cos2 * cos2 + 2.0 * plate.h_n_m * cos2 * sin2 + plate.dy_n_m * sin2 * sin2;
    const double value = 1.0 / std::sqrt(stiffness);
    const bool at_an_end = i == 0 || i == kIntervals;
    sum += value * (at_an_end ? 1.0 : (i % 2 == 1 ? 4.0 : 2.0));  // Simpson's 1 4 2 4 ... 2 4 1
  }
  return spec.a_m * spec.b_m / kPi * std::sqrt(plate.rho_h_kg_m2) * (sum * step / 3.0);
}

/// Calls f(i, j, omega) for every mode up to fmax_hz: i by i, and for each i with j rising until the
/// frequency passes the limit. The frequency rises with both, so no mode is missed.
template <class F>
void for_each_mode(const SyntheticBoardSpec& spec, const Plate& plate, F&& f) noexcept {
  const double omega_max = 2.0 * kPi * spec.fmax_hz;
  int i_max = 1;
  while (omega_of(plate, i_max * kPi / spec.a_m, 0.0) <= omega_max) ++i_max;
  for (int i = 1; i <= i_max; ++i)
    for (int j = 1;; ++j) {
      const double omega = omega_of(plate, i * kPi / spec.a_m, j * kPi / spec.b_m);
      if (omega > omega_max) break;
      f(i, j, omega);
    }
}

/// Writes every mode's frequency [rad/s] and half waves into the three columns, in order of frequency; two of
/// one frequency by i, then by j. An insertion sort: each mode is put in its place among those before it.
void sort_modes(const SyntheticBoardSpec& spec, const Plate& plate, std::span<double> omega,
                std::span<int> half_waves_x, std::span<int> half_waves_y) noexcept {
  std::size_t count = 0;
  for_each_mode(spec, plate, [&](int i, int j, double mode_omega) noexcept {
    std::size_t place = count;
    ++count;
    while (place > 0) {
      const std::size_t before = place - 1;
      const bool same_pitch = omega[before] == mode_omega;
      const bool later =
          same_pitch && (half_waves_x[before] > i || (half_waves_x[before] == i && half_waves_y[before] > j));
      if (!(omega[before] > mode_omega || later)) break;
      omega[place] = omega[before];
      half_waves_x[place] = half_waves_x[before];
      half_waves_y[place] = half_waves_y[before];
      place = before;
    }
    omega[place] = mode_omega;
    half_waves_x[place] = i;
    half_waves_y[place] = j;
  });
}

// ===========================================================================================================
// Where the strings land
// ===========================================================================================================

/// The speaking length of a note's strings [m] in the study's drawing: eight keys, and between two of them an
/// even ratio from key to key. The piano's own strings are others since 2026-12-23 (piano_tables.cpp).
double draft_length_m(int note) noexcept {
  constexpr struct {
    int note;
    double length_m;
  } kKeys[] = {{21, 2.000}, {36, 1.450}, {48, 1.020}, {60, 0.620},
               {72, 0.320}, {84, 0.165}, {96, 0.085}, {108, 0.052}};
  int k = 0;  // the note lies between keys k and k + 1 of the table
  while (k < 6 && kKeys[k + 1].note < note) ++k;
  const auto& low = kKeys[k];
  const auto& high = kKeys[k + 1];
  const double part = static_cast<double>(note - low.note) / static_cast<double>(high.note - low.note);
  const double log_low = std::log(low.length_m);
  const double log_high = std::log(high.length_m);
  return std::exp(fmadd(log_high - log_low, part, log_low));
}

/// Where a note's string lands along x in the study's drawing [m]: its length from the agraffe, which stands
/// 5 cm in.
double drawn_x_m(int note) noexcept { return draft_length_m(note) + 0.05; }

/// Where a note's string lands on the plate. The study's drawing is stretched to fit: the longest and the
/// shortest string land margin_m inside the rim in x, the lowest and the highest key in y.
BoardPoint landing_point(const SyntheticBoardSpec& spec, int note) noexcept {
  constexpr int kLow = SyntheticBoard::kLowNote;
  constexpr int kHigh = SyntheticBoard::kHighNote;
  double nearest = drawn_x_m(kLow);
  double farthest = nearest;
  for (int n = kLow + 1; n <= kHigh; ++n) {
    const double x = drawn_x_m(n);
    nearest = std::fmin(nearest, x);
    farthest = std::fmax(farthest, x);
  }
  const double margin = spec.margin_m;
  const double x_part = (drawn_x_m(note) - nearest) / (farthest - nearest);
  const double y_part = static_cast<double>(note - kLow) / static_cast<double>(kHigh - kLow);
  return {margin + x_part * (spec.a_m - 2.0 * margin), margin + y_part * (spec.b_m - 2.0 * margin)};
}

}  // namespace

// ===========================================================================================================
// The specification, and what it needs
// ===========================================================================================================

/// One line for each field. Written so that a NaN, for which every comparison is false, is refused as well.
const char* invalid_field(const SyntheticBoardSpec& spec) noexcept {
  // 1. The plate: its size, its wood, its ribs, its losses, and how far up its modes go.
  if (!finite_positive(spec.a_m)) return "a_m";
  if (!finite_positive(spec.b_m)) return "b_m";
  if (!finite_positive(spec.thickness_m)) return "thickness_m";
  if (!finite_positive(spec.density_kg_m3)) return "density_kg_m3";
  if (!finite_positive(spec.e_long_pa)) return "e_long_pa";
  if (!finite_positive(spec.e_radial_pa)) return "e_radial_pa";
  if (!finite_positive(spec.g_lr_pa)) return "g_lr_pa";
  if (!finite_nonnegative(spec.nu_lr)) return "nu_lr";
  if (!finite_positive(spec.rib_stiffness)) return "rib_stiffness";
  if (!finite_positive(spec.rib_mass)) return "rib_mass";
  if (!(spec.loss_factor >= 0.0 && spec.loss_factor < 2.0)) return "loss_factor";  // at 2 no mode swings
  if (!finite_positive(spec.fmax_hz)) return "fmax_hz";

  // 2. The bridges: room for them inside the rim, their segments, their height, their rocking.
  if (!(spec.margin_m >= 0.0 && 2.0 * spec.margin_m < spec.a_m && 2.0 * spec.margin_m < spec.b_m))
    return "margin_m";
  if (spec.segments > SyntheticBoardSpec::kMaxSegments) return "segments";
  if (spec.bass_segments < 1 || spec.bass_segments >= spec.segments) return "bass_segments";
  if (spec.samples_per_segment < 1) return "samples_per_segment";
  if (!std::isfinite(spec.lever_treble_m)) return "lever_treble_m";
  if (!std::isfinite(spec.lever_bass_m)) return "lever_bass_m";
  if (!finite_nonnegative(spec.rocking_scale)) return "rocking_scale";
  return nullptr;
}

/// Counts them by going through them all.
int SyntheticBoard::mode_count(const SyntheticBoardSpec& spec) noexcept {
  if (invalid_field(spec) != nullptr) return 0;
  int count = 0;
  for_each_mode(spec, plate_of(spec), [&count](int, int, double) noexcept { ++count; });
  return count;
}

/// The same columns that take_memory() takes, and one cache line to spare.
std::size_t SyntheticBoard::required_bytes(const SyntheticBoardSpec& spec) noexcept {
  const auto modes = static_cast<std::size_t>(mode_count(spec));
  if (modes == 0) return 0;
  const auto segments = static_cast<std::size_t>(spec.segments);
  const std::size_t samples = segments * static_cast<std::size_t>(spec.samples_per_segment);
  return 4 * Arena::bytes_for<double>(modes) +             // pitch, decay, mass, volume
         2 * Arena::bytes_for<double>(modes * segments) +  // the weights up and down, and sideways
         2 * Arena::bytes_for<int>(modes) +                // the half waves along x and y
         Arena::bytes_for<double>(segments) +              // kappa
         2 * Arena::bytes_for<double>(samples) +           // the sample points' x and y
         Arena::kAlign;
}

// ===========================================================================================================
// Making the board
// ===========================================================================================================

/// The steps of the overview, one after the other.
Status SyntheticBoard::init(Arena& arena, const SyntheticBoardSpec& spec) noexcept {
  const int modes = mode_count(spec);
  if (modes == 0) return Status::invalid_argument;
  modes_ = 0;  // not ready() until everything is in place
  spec_ = spec;
  if (!take_memory(arena, static_cast<std::size_t>(modes))) return Status::out_of_memory;

  const Plate plate = plate_of(spec);
  mass_kg_ = plate.rho_h_kg_m2 * spec.a_m * spec.b_m;
  modal_density_per_hz_ = modal_density(spec, plate);
  sort_modes(spec, plate, freq_hz_, half_waves_x_, half_waves_y_);  // in rad/s, until the next step
  describe_modes();

  // The wavenumber ky of a bending wave of frequency fmax_hz that runs across the segments:
  // ky^4 = rho h omega^2 / D_y.
  const double omega_max = 2.0 * kPi * spec.fmax_hz;
  const double ky2 = std::sqrt(plate.rho_h_kg_m2 * omega_max * omega_max / plate.dy_n_m);
  cut_bridges(ky2);

  modes_ = modes;
  for (int note = kLowNote; note <= kHighNote; ++note) note_segment_[note - kLowNote] = segment_of_note(note);
  return Status::ok;
}

/// One allocation for each line of required_bytes().
bool SyntheticBoard::take_memory(Arena& arena, std::size_t modes) noexcept {
  const auto segments = static_cast<std::size_t>(spec_.segments);
  const std::size_t samples = segments * static_cast<std::size_t>(spec_.samples_per_segment);
  freq_hz_ = arena.alloc<double>(modes);
  decay_per_s_ = arena.alloc<double>(modes);
  modal_mass_kg_ = arena.alloc<double>(modes);
  volume_m2_ = arena.alloc<double>(modes);
  w_vertical_ = arena.alloc<double>(modes * segments);
  w_horizontal_ = arena.alloc<double>(modes * segments);
  kappa_ = arena.alloc<double>(segments);
  half_waves_x_ = arena.alloc<int>(modes);
  half_waves_y_ = arena.alloc<int>(modes);
  sample_x_m_ = arena.alloc<double>(samples);
  sample_y_m_ = arena.alloc<double>(samples);
  return !arena.failed();
}

/// For every mode, from its frequency omega and its half waves i and j:
///
///   decay   sigma = eta omega / 2, what a loss factor eta takes from a wave of this frequency;
///   pitch   sqrt(omega^2 - sigma^2) / (2 pi): the damped one, at which the mode is heard;
///   mass    a quarter of the plate's: the mean square of sin sin over the plate;
///   volume  int phi dA = (a b / (pi^2 i j)) (1 - (-1)^i) (1 - (-1)^j), the air it moves: with an even number
///           of half waves the crests push out as much as the troughs draw in, and it moves none.
void SyntheticBoard::describe_modes() noexcept {
  for (std::size_t n = 0; n < freq_hz_.size(); ++n) {
    const double omega = freq_hz_[n];  // where sort_modes left it
    const double sigma = 0.5 * spec_.loss_factor * omega;
    const double odd_i = half_waves_x_[n] % 2 == 1 ? 2.0 : 0.0;
    const double odd_j = half_waves_y_[n] % 2 == 1 ? 2.0 : 0.0;
    freq_hz_[n] = std::sqrt(omega * omega - sigma * sigma) / (2.0 * kPi);
    decay_per_s_[n] = sigma;
    modal_mass_kg_[n] = 0.25 * mass_kg_;
    volume_m2_[n] = spec_.a_m * spec_.b_m / (kPi * kPi * half_waves_x_[n] * half_waves_y_[n]) * odd_i * odd_j;
  }
}

/// Lays the bass bridge, then the treble bridge, through the landing points of their keys and cuts each into
/// segments of equal length. ky2 [rad^2/m^2] goes into each segment's kappa = (s_r l ky)^2 / 2: how many
/// times more easily it moves sideways than up and down, above the board's modes.
void SyntheticBoard::cut_bridges(double ky2) noexcept {
  const struct {
    int first_note;  // its lowest key
    int end_note;    // one past its highest
    int segments;
    double lever_m;  // s_r l: from the middle of the plate up to the strings, times the rocking
  } bridges[] = {
      {kLowNote, kBassBreakNote, spec_.bass_segments, spec_.lever_bass_m * spec_.rocking_scale},
      {kBassBreakNote, kHighNote + 1, spec_.segments - spec_.bass_segments,
       spec_.lever_treble_m * spec_.rocking_scale},
  };
  int k = 0;  // the segment, counted over both bridges
  for (const auto& bridge : bridges) {
    BridgeLine line;
    for (int note = bridge.first_note; note < bridge.end_note; ++note) line.add(landing_point(spec_, note));

    for (int part = 0; part < bridge.segments; ++part, ++k) {
      const double begin_m = static_cast<double>(part) / bridge.segments * line.length_m();
      const double end_m = static_cast<double>(part + 1) / bridge.segments * line.length_m();
      kappa_[static_cast<std::size_t>(k)] = 0.5 * bridge.lever_m * bridge.lever_m * ky2;

      // Its keys are those that land on it: from the first one at or after its beginning.
      int first = 0;
      while (first < line.points && line.along_m[first] < begin_m) ++first;
      first_note_[k] = first < line.points ? bridge.first_note + first : -1;

      // Its sample points: the middles of samples_per_segment equal pieces.
      const int samples = spec_.samples_per_segment;
      for (int q = 0; q < samples; ++q) {
        const BoardPoint point = line.at(begin_m + (q + 0.5) / samples * (end_m - begin_m));
        sample_x_m_[static_cast<std::size_t>(k * samples + q)] = point.x_m;
        sample_y_m_[static_cast<std::size_t>(k * samples + q)] = point.y_m;
      }
      weigh_segment(k, bridge.lever_m);
    }
  }
  first_note_[k] = kHighNote + 1;  // where a segment after the last would begin
}

/// How far a unit of each mode moves segment k: the means over its sample points of
///
///   up and down  phi, the plate's own motion there;
///   sideways     s_r l dphi/dy: the plate tilts, and the strings, a lever l above its middle, swing to the
///                side (board_frame.hpp has the sign).
void SyntheticBoard::weigh_segment(int k, double lever_m) noexcept {
  const int samples = spec_.samples_per_segment;
  const std::size_t row = static_cast<std::size_t>(k) * freq_hz_.size();
  for (std::size_t n = 0; n < freq_hz_.size(); ++n) {
    const double kx = half_waves_x_[n] * kPi / spec_.a_m;
    const double ky = half_waves_y_[n] * kPi / spec_.b_m;
    double deflection = 0.0;
    double slope = 0.0;
    for (int q = 0; q < samples; ++q) {
      const double x = sample_x(k, q);
      const double y = sample_y(k, q);
      deflection += std::sin(kx * x) * std::sin(ky * y);
      slope += ky * std::sin(kx * x) * std::cos(ky * y);
    }
    w_vertical_[row + n] = deflection / samples;
    w_horizontal_[row + n] = slope * (board_frame::kRockingSign * lever_m / samples);
  }
}

// ===========================================================================================================
// Asking the board
// ===========================================================================================================

/// The study's map from keys to the plate (landing_point), for the keys there are.
bool SyntheticBoard::landing(int note, double& x_m, double& y_m) const noexcept {
  if (note < kLowNote || note > kHighNote || modes_ == 0) return false;
  const BoardPoint point = landing_point(spec_, note);
  x_m = point.x_m;
  y_m = point.y_m;
  return true;
}

/// Looks for the segment between whose first key and the next one's the note lies.
int SyntheticBoard::segment_of_note(int note) const noexcept {
  if (modes_ == 0 || note < kLowNote || note > kHighNote) return -1;
  for (int k = 0; k < spec_.segments; ++k)
    if (note >= first_note_[k] && note < first_note_[k + 1]) return k;
  return -1;
}

/// Views of the columns, and the numbers that size the bridge's elements above the modes. A board that is not
/// ready has none of either.
BoardDescription SyntheticBoard::description() const noexcept {
  BoardDescription d;
  d.modes = modes_;
  d.segments = modes_ > 0 ? spec_.segments : 0;
  d.freq_hz = freq_hz_;
  d.decay_per_s = decay_per_s_;
  d.mass_kg = modal_mass_kg_;
  d.w_vertical = w_vertical_;
  d.w_horizontal = w_horizontal_;
  d.volume_m2 = volume_m2_;
  if (modes_ > 0) {
    d.plate_mass_kg = mass_kg_;
    d.modal_density_per_hz = modal_density_per_hz_;
    d.band_edge_hz = spec_.fmax_hz;
    d.kappa_hb = kappa_;
    d.loss_factor = spec_.loss_factor;
    d.note_segment = std::span<const int>(note_segment_, static_cast<std::size_t>(kHighNote - kLowNote + 1));
  }
  return d;
}

}  // namespace bdsm
