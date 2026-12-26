// -- Assemblies / Case bank (implementation): a case drawn from a seed, and when it is too quiet to hear ----
// OBJECT:    case_bank.hpp's functions but its template: what no case can be (invalid_field, validate), the
//            memory a case takes (case_bank_bytes, case_bank_alloc), the modes drawn into that memory
//            (case_bank_generate), and the energy below which no microphone hears them (case_sleep_energy).
// INVARIANT: a case depends on its specification alone, not on what the memory held before, and a mode's
//            random numbers not on how many microphones listen; the bytes asked for are the bytes taken; a
//            specification that invalid_field names builds nothing and changes nothing. All of this runs
//            while a piano is built, never on the audio thread.
// ENFORCED:  structural (case_bank_generate writes every entry of the tables; draw_mode draws for every
//            microphone there can be; bytes and memory come from the one TableSizes); test:
//            test_case_noise.cpp, "Case bank: the placeholder modes, ports and radiation weights" (each value
//            against its formula), "Case bank: deterministic generation, validation and sizing" (one seed
//            twice, every field refused by name, an arena too small), and "Case bank: the sleep energy bounds
//            every mic at -110 dBFS in free decay (B23)". That none of it runs on the audio thread is a
//            convention: nothing here is BDSM_NONBLOCKING.
// SEE:       case_bank.hpp (the model: what a mode, a port and a weight are here); case_noise.hpp (the
//            impacts that strike the case); board_standin.hpp (the microphones it shares with the board).
//
// Overview. case_bank.hpp says what the case is: some 64 modes, drawn by lot until somebody has measured a
// real one. Here they are drawn, while the piano is built:
//
//   1. invalid_field       names the first field of the specification that no case can have;
//   2. case_bank_alloc     takes the memory for the modes and their weights from an arena;
//   3. case_bank_generate  goes from mode to mode. For each one it draws the random numbers (draw_mode), sets
//                          pitch, loss, mass and order (place_mode), then how strongly the mode answers where
//                          the action strikes the case (set_contact_weights), and how loud each microphone
//                          hears it (set_radiation).
//
// case_sleep_energy answers beforehand a question that comes up while the piano plays: once nothing strikes
// the case any more, how little energy must be left in it so that no microphone can hear it? Below that the
// piano stops computing the case.

#include "bdsm/assemblies/case_bank.hpp"

#include <cmath>
#include <cstdint>
#include <numbers>

#include "bdsm/fp.hpp"

namespace bdsm {
namespace {

// ===========================================================================================================
// Constants and small helpers
// ===========================================================================================================

constexpr double kPi = std::numbers::pi;        ///< pi, to double's precision
constexpr double kSqrt2 = std::numbers::sqrt2;  ///< the peak of a cosine whose mean square is 1

// Two limits on what a specification may say. Both are chosen, to catch a slip; neither is a measurement.
constexpr int kMostHalfWaves = 64;     ///< the largest max_order: some ten times the default
constexpr double kNearestMicM = 0.01;  ///< the least distance from the case's centre to a microphone [m]

/// Finite and above zero; false for a NaN.
bool finite_positive(double x) noexcept { return std::isfinite(x) && x > 0.0; }

/// SplitMix64, a small random generator: a counter that goes on by a fixed odd number, its bits then mixed.
/// The same seed gives the same numbers on every machine, which is all that is asked of it here.
struct SplitMix64 {
  /// What the counter goes on by: 2^64 divided by the golden ratio. The seeds of neighbouring modes lie this
  /// far apart too (draw_mode).
  static constexpr std::uint64_t kStep = 0x9E3779B97F4A7C15ULL;

  std::uint64_t counter = 0;  ///< the seed, before the first number is drawn

  /// The next 64 random bits. The shifts and factors are the generator's published ones.
  std::uint64_t next() noexcept {
    counter += kStep;
    std::uint64_t bits = counter;
    bits = (bits ^ (bits >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    bits = (bits ^ (bits >> 27U)) * 0x94D049BB133111EBULL;
    return bits ^ (bits >> 31U);
  }
  /// A number in [0, 1), from the 53 highest bits: as many as a double holds.
  double uniform() noexcept { return static_cast<double>(next() >> 11U) * 0x1.0p-53; }
};

/// How far a microphone stands from the case's acoustic centre [m]. Both are given from the middle of the
/// soundboard, so the difference is all that counts.
double distance_to_mic(const CaseBankSpec& spec, const VirtualMicSpec& mic) noexcept {
  const double dx = mic.dx_m - spec.centre_dx_m;
  const double dy = mic.dy_m - spec.centre_dy_m;
  const double dz = mic.z_m - spec.centre_z_m;
  return std::sqrt(fmadd(dx, dx, fmadd(dy, dy, dz * dz)));
}

/// Where port i of `count` lies along the keyboard, from 0 at A0 to 1 at C8: evenly spread from end to end,
/// or in the middle if there is only one.
double place_along_keyboard(int i, int count) noexcept {
  return count > 1 ? static_cast<double>(i) / static_cast<double>(count - 1) : 0.5;
}

/// The entry of row `row` and mode `n` in one of the description's tables, whose rows are as long as the
/// memory has room for modes, not as long as the case has modes.
double& entry(std::span<double> table, const CaseDescription& description, int row, int n) noexcept {
  const auto row_length = static_cast<std::size_t>(description.mode_capacity);
  return table[static_cast<std::size_t>(row) * row_length + static_cast<std::size_t>(n)];
}

}  // namespace

// ===========================================================================================================
// The specification: the board's microphones in it, and what no case can be
// ===========================================================================================================

/// The case then sounds into the very microphones that hear the board (case_bank.hpp).
void copy_board_mics(const BoardStandinSpec& board, CaseBankSpec& spec) noexcept {
  spec.mic_count = board.mic_count;
  for (int m = 0; m < CaseBankSpec::kMaxMics; ++m) spec.mics[m] = board.mics[m];
  spec.air_density_kg_m3 = board.air_density_kg_m3;
  spec.sound_speed_m_s = board.sound_speed_m_s;
}

/// One line for each field, in the order of the specification. Most are written !(x > low && x < high), so
/// that a NaN, for which every comparison is false, is refused as well.
const char* invalid_field(const CaseBankSpec& spec) noexcept {
  // 1. The modes: how many, their pitches, their losses, their mass.
  if (spec.modes < 1 || spec.modes > CaseBankSpec::kMaxModes) return "modes";
  if (!finite_positive(spec.min_freq_hz)) return "min_freq_hz";
  if (!(std::isfinite(spec.max_freq_hz) && spec.max_freq_hz > spec.min_freq_hz)) return "max_freq_hz";
  if (!(spec.freq_jitter >= 0.0 && spec.freq_jitter < 1.0)) return "freq_jitter";
  if (!(spec.loss_low > 0.0 && spec.loss_low < 1.0)) return "loss_low";
  if (!(spec.loss_high > 0.0 && spec.loss_high < 1.0)) return "loss_high";
  if (!finite_positive(spec.modal_mass_kg)) return "modal_mass_kg";

  // 2. Where the action strikes the case, and the shapes along the keyboard.
  if (spec.keybed_ports < 2 || spec.keybed_ports > CaseBankSpec::kMaxKeybedPorts) return "keybed_ports";
  if (spec.rail_ports < 1 || spec.rail_ports > CaseBankSpec::kMaxRailPorts) return "rail_ports";
  if (spec.max_order < 1 || spec.max_order > kMostHalfWaves) return "max_order";
  if (!(spec.participation_min > 0.0 && spec.participation_min <= 1.0)) return "participation_min";

  // 3. The sound: how much air the case moves and from where, the air itself, and who listens.
  if (!(std::isfinite(spec.radiating_area_m2) && spec.radiating_area_m2 >= 0.0)) return "radiating_area_m2";
  if (!std::isfinite(spec.centre_dx_m)) return "centre_dx_m";
  if (!std::isfinite(spec.centre_dy_m)) return "centre_dy_m";
  if (!std::isfinite(spec.centre_z_m)) return "centre_z_m";
  if (!finite_positive(spec.air_density_kg_m3)) return "air_density_kg_m3";
  if (!finite_positive(spec.sound_speed_m_s)) return "sound_speed_m_s";
  if (spec.mic_count < 1 || spec.mic_count > CaseBankSpec::kMaxMics) return "mic_count";
  for (int m = 0; m < spec.mic_count; ++m) {
    const VirtualMicSpec& mic = spec.mics[m];
    if (!(std::isfinite(mic.dx_m) && std::isfinite(mic.dy_m) && std::isfinite(mic.z_m))) return "mics";
    // The pressure goes with 1 / distance, so a microphone cannot stand in the source itself.
    if (!(distance_to_mic(spec, mic) >= kNearestMicM)) return "mics";
  }
  return nullptr;
}

/// invalid_field() as a Status, for callers that need no name.
Status validate(const CaseBankSpec& spec) noexcept {
  return invalid_field(spec) == nullptr ? Status::ok : Status::invalid_argument;
}

// ===========================================================================================================
// The memory of a description
// ===========================================================================================================

namespace {

/// How many entries each table of a description has. case_bank_bytes and case_bank_alloc both take the
/// numbers from here, so what is asked for is what is taken.
struct TableSizes {
  std::size_t modes = 0;      ///< one CaseMode for each mode
  std::size_t weights = 0;    ///< a weight for each mode at every contact port there can be
  std::size_t radiation = 0;  ///< a weight for each mode at every microphone there can be
};

/// The sizes for the specification's number of modes. The tables have rows for all the ports and microphones
/// a case may have, not for those it has, so that the same memory takes any case with as many modes.
TableSizes table_sizes(const CaseBankSpec& spec) noexcept {
  const auto modes = static_cast<std::size_t>(spec.modes);
  return {.modes = modes,
          .weights = static_cast<std::size_t>(CaseDescription::kMaxContactPorts) * modes,
          .radiation = static_cast<std::size_t>(CaseDescription::kMaxMics) * modes};
}

}  // namespace

/// Adds up what case_bank_alloc will take, table by table.
std::size_t case_bank_bytes(const CaseBankSpec& spec) noexcept {
  if (validate(spec) != Status::ok) return 0;
  const TableSizes size = table_sizes(spec);
  return Arena::bytes_for<CaseMode>(size.modes) + Arena::bytes_for<double>(size.weights) +
         Arena::bytes_for<double>(size.radiation);
}

/// Takes the three tables from the arena, and gives them to `out` only when all three are there.
Status case_bank_alloc(const CaseBankSpec& spec, Arena& arena, CaseDescription& out) noexcept {
  if (validate(spec) != Status::ok) return Status::invalid_argument;
  const TableSizes size = table_sizes(spec);
  const std::span<CaseMode> mode = arena.alloc<CaseMode>(size.modes);
  const std::span<double> weight = arena.alloc<double>(size.weights);
  const std::span<double> rad_accel = arena.alloc<double>(size.radiation);
  if (mode.empty() || weight.empty() || rad_accel.empty()) return Status::out_of_memory;

  out = CaseDescription{};
  out.mode_capacity = spec.modes;
  out.mode = mode;
  out.weight = weight;
  out.rad_accel = rad_accel;
  return Status::ok;
}

// ===========================================================================================================
// The modes, drawn one by one
// ===========================================================================================================

namespace {

/// The random numbers of one mode. The names in parentheses are those of case_bank.hpp's formulas.
struct ModeDraws {
  double place = 0.0;           ///< (xi) where in its own step of log f the mode lies, in [-1/2, 1/2)
  double keybed_part = 0.0;     ///< (a) how much the keybed takes part in the mode, in [participation_min, 1)
  double keybed_phase = 0.0;    ///< (theta) where the keybed's wave begins, at A0 [rad]
  double rail_part = 0.0;       ///< (a) the same for the action's rail
  double rail_phase = 0.0;      ///< (theta) of the rail [rad]
  double lyre_part = 0.0;       ///< (a) the same for the pedal lyre
  double lyre_phase = 0.0;      ///< (theta) of the lyre [rad]
  double radiating_part = 0.0;  ///< (b) the share of the radiating area that moves air, as the parts above
  double sign = 1.0;            ///< (s) +1 or -1: whether the air is pushed out or drawn in first
  double directivity[CaseBankSpec::kMaxMics] = {};  ///< (D) how much of it goes towards each microphone
};

/// Draws the numbers of mode n. Their order is part of what a seed means: draw them in another order, and
/// every seed is another case. A mode draws for all the microphones there can be, so that adding one changes
/// nothing in the modes that follow.
ModeDraws draw_mode(const CaseBankSpec& spec, int n) noexcept {
  SplitMix64 random{spec.seed + static_cast<std::uint64_t>(n) * SplitMix64::kStep};
  const auto part = [&] {
    return spec.participation_min + (1.0 - spec.participation_min) * random.uniform();
  };
  const auto phase = [&] { return 2.0 * kPi * random.uniform(); };

  ModeDraws draw;
  draw.place = random.uniform() - 0.5;
  draw.keybed_part = part();
  draw.keybed_phase = phase();
  draw.rail_part = part();
  draw.rail_phase = phase();
  draw.lyre_part = part();
  draw.lyre_phase = phase();
  draw.radiating_part = part();
  draw.sign = random.uniform() < 0.5 ? -1.0 : 1.0;
  for (double& directivity : draw.directivity) directivity = 0.5 + 0.5 * random.uniform();
  return draw;
}

/// Mode n's pitch, loss, mass and order. `place` is its draw of the same name.
CaseMode place_mode(const CaseBankSpec& spec, int n, double place) noexcept {
  CaseMode mode;
  // The modes share the range in even steps of log f. Each lies near the middle of its own step and never
  // leaves it, so they stay in order.
  const double log_range = std::log(spec.max_freq_hz / spec.min_freq_hz);
  const double steps = static_cast<double>(n) + 0.5 + spec.freq_jitter * place;
  mode.freq_hz = spec.min_freq_hz * std::exp(steps / static_cast<double>(spec.modes) * log_range);

  // The loss factor eta goes evenly with log f, from loss_low to loss_high. A mode of frequency f then dies
  // away as exp(-pi eta f t).
  const double height = std::log(mode.freq_hz / spec.min_freq_hz) / log_range;  // 0 at the bottom, 1 on top
  mode.loss_factor = fmadd(spec.loss_high - spec.loss_low, height, spec.loss_low);
  mode.decay_per_s = kPi * mode.loss_factor * mode.freq_hz;
  mode.mass_kg = spec.modal_mass_kg;

  // A beam's pitch grows with the square of its half waves, so their number grows with the root of the pitch.
  const double half_waves =
      std::round(static_cast<double>(spec.max_order) * std::sqrt(mode.freq_hz / spec.max_freq_hz));
  mode.order = half_waves < 1.0 ? 1 : static_cast<int>(half_waves);
  return mode;
}

/// How strongly mode n answers at each point where the action strikes the case: its shape there, part sqrt(2)
/// cos(pi order y + phase), y the point's place along the keyboard.
void set_contact_weights(CaseDescription& out, int n, const ModeDraws& draw) noexcept {
  const double wave = kPi * static_cast<double>(out.mode[static_cast<std::size_t>(n)].order);
  const auto set_shape = [&](int port, double part, double phase) {
    entry(out.weight, out, port, n) = part * kSqrt2 * std::cos(fmadd(wave, out.port_y[port], phase));
  };
  for (int i = 0; i < out.keybed_ports; ++i)
    set_shape(out.keybed_port(i), draw.keybed_part, draw.keybed_phase);
  for (int i = 0; i < out.rail_ports; ++i) set_shape(out.rail_port(i), draw.rail_part, draw.rail_phase);
  // The lyre hangs below the case at one point. It has no place along the keyboard: its y is 0, and only its
  // phase says how strongly it answers.
  set_shape(out.lyre_port(), draw.lyre_part, draw.lyre_phase);
}

/// How loud each microphone hears mode n: the pressure for a unit of the mode's acceleration. A small source
/// of area S that sounds into half of space gives rho S D / (2 pi r) at the distance r.
void set_radiation(const CaseBankSpec& spec, CaseDescription& out, int n, const ModeDraws& draw) noexcept {
  const double area_m2 = draw.sign * draw.radiating_part * spec.radiating_area_m2;
  for (int m = 0; m < spec.mic_count; ++m)
    entry(out.rad_accel, out, m, n) =
        spec.air_density_kg_m3 * area_m2 * draw.directivity[m] / (2.0 * kPi * out.mic_distance_m[m]);
}

/// What does not depend on the mode: how many modes, ports and microphones there are, and where. Every weight
/// becomes 0, so that the rows no port and no microphone uses read the same whatever stood there.
void set_layout(const CaseBankSpec& spec, CaseDescription& out) noexcept {
  out.modes = spec.modes;
  out.keybed_ports = spec.keybed_ports;
  out.rail_ports = spec.rail_ports;
  out.mics = spec.mic_count;

  for (double& y : out.port_y) y = 0.0;
  for (int i = 0; i < out.keybed_ports; ++i)
    out.port_y[out.keybed_port(i)] = place_along_keyboard(i, out.keybed_ports);
  for (int i = 0; i < out.rail_ports; ++i)
    out.port_y[out.rail_port(i)] = place_along_keyboard(i, out.rail_ports);
  for (int m = 0; m < CaseDescription::kMaxMics; ++m)
    out.mic_distance_m[m] = m < out.mics ? distance_to_mic(spec, spec.mics[m]) : 0.0;

  for (double& weight : out.weight) weight = 0.0;
  for (double& weight : out.rad_accel) weight = 0.0;
}

}  // namespace

/// The third step of the overview: the layout first, then mode after mode.
Status case_bank_generate(const CaseBankSpec& spec, CaseDescription& out) noexcept {
  if (validate(spec) != Status::ok || spec.modes > out.mode_capacity) return Status::invalid_argument;
  set_layout(spec, out);
  for (int n = 0; n < spec.modes; ++n) {
    const ModeDraws draw = draw_mode(spec, n);
    out.mode[static_cast<std::size_t>(n)] = place_mode(spec, n, draw.place);
    set_contact_weights(out, n, draw);
    set_radiation(spec, out, n, draw);
  }
  return Status::ok;
}

/// Steps 2 and 3 of the overview in one call.
Status make_case_bank(const CaseBankSpec& spec, Arena& arena, CaseDescription& out) noexcept {
  if (const Status s = case_bank_alloc(spec, arena, out); s != Status::ok) return s;
  return case_bank_generate(spec, out);
}

// ===========================================================================================================
// The energy at which the case may sleep
// ===========================================================================================================

/// How it is found. While nothing strikes the case, the energy E_n of a mode only falls. From an energy E_n
/// the mode can never accelerate by more than A_n sqrt(E_n), A_n = (omega + 2 sigma) sqrt(2 / mass): all of
/// the energy in the spring, pulling, and all of it in the motion, damped. (Both at once is more than there
/// can be, so A_n is on the safe side.) Microphone m hears the sum over the modes of g_mn sqrt(E_n) at most,
/// with g_mn = |rad_accel(m, n)| A_n; and by the Cauchy-Schwarz inequality that is at most G_m sqrt(E), E the
/// energy of all modes together and G_m the root of the sum of the g_mn^2. So no microphone hears more than
/// the bound as long as E <= (bound / G)^2, G that of the microphone that hears best.
double case_sleep_energy(const CaseDescription& description, double fs, double output_scale,
                         double bound_dbfs) noexcept {
  if (description.modes <= 0 || description.modes > description.mode_capacity) return 0.0;
  if (description.mics <= 0) return 0.0;
  if (!(output_scale > 0.0) || !std::isfinite(output_scale) || !std::isfinite(bound_dbfs)) return 0.0;

  // 1. For each microphone the sum of the g_mn^2: how loud one joule can be there, squared [Pa^2 / J].
  double loudness2[CaseDescription::kMaxMics] = {};
  for (int n = 0; n < description.modes; ++n) {
    // omega and sigma are those of the mode as the bank steps it at this rate, not of the mode as drawn.
    const CaseMode& mode = description.mode[static_cast<std::size_t>(n)];
    ModeCoeffs coeffs;
    if (design_resonant_mode(mode.freq_hz, mode.decay_per_s, mode.mass_kg, fs, coeffs) != Status::ok)
      return 0.0;
    const double omega = std::sqrt(coeffs.stiffness / coeffs.mass);                  // [rad/s]
    const double sigma = 0.5 * coeffs.damping / coeffs.mass;                         // [1/s]
    const double most_accel = (omega + 2.0 * sigma) * std::sqrt(2.0 / coeffs.mass);  // A_n, at one joule
    for (int m = 0; m < description.mics; ++m) {
      const double most_pressure = std::fabs(description.rad_accel_at(m, n)) * most_accel;  // g_mn
      loudness2[m] = fmadd(most_pressure, most_pressure, loudness2[m]);
    }
  }

  // 2. The microphone that hears best decides.
  double loudest = 0.0;
  for (int m = 0; m < description.mics; ++m) loudest = std::fmax(loudest, std::sqrt(loudness2[m]));
  if (!(loudest > 0.0)) return 0.0;  // nothing is heard anywhere, so there is no bound to keep

  // 3. The energy whose loudest possible sound is the bound, given in decibels below full scale.
  const double root_energy = std::pow(10.0, bound_dbfs / 20.0) / (output_scale * loudest);
  return root_energy * root_energy;
}

}  // namespace bdsm
