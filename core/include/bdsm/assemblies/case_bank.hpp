#pragma once
// -- Assemblies / Case bank: the piano's case as a bank of modes, drawn by lot from a seed ------------------
// OBJECT:    the case of the piano (the keybed under the keys, the action's rail, the lyre that holds the
//            pedals) as one set of damped modes: what a case is made from (CaseBankSpec), what comes out
//            (CaseDescription: each mode's pitch, loss and mass, how strongly it answers where the action
//            strikes, how loud each microphone hears it), and the ModalBank that plays it (init_case_bank).
// INVARIANT: one specification gives one case; its modes lie in order between min_freq_hz and max_freq_hz; a
//            contact weight is at most sqrt(2) in size; generating a case allocates nothing beyond the arena
//            that case_bank_alloc is given. The case is not coupled to the soundboard.
// ENFORCED:  test: test_case_noise.cpp's cases that begin with "Case bank:": the modes, ports and weights
//            against the formulas below; one seed twice, the refusals, the sizes; the ModalBank against its
//            description; the sleep energy against the loudest sound a case with that energy can make.
// SEE:       case_bank.cpp (how the modes are drawn, and why the sleep energy is safe); case_noise.hpp (the
//            impacts that strike this bank); board_standin.hpp (the frame of the microphones);
//            modal_bank.hpp (the bank itself); ADR-0002, its gaps B20 (the case and the action's noise),
//            B22 (the microphones) and B23 (when a bank may sleep).
//
// Overview. A key that reaches its bed, a hammer that falls back onto its rail, a pedal that meets its stop:
// each of them knocks on the case, and one hears it under the notes. BDSM computes the knock instead of
// playing a sample of one: case_noise.hpp lets a small mass land on felt, and the case that it strikes
// answers with the modes described here.
//
// Nobody has measured this case. Until it has a table of its own (milestone M10), its modes are drawn by lot
// within ranges that ADR-0002 sets: 64 modes from 80 Hz to 4 kHz with loss factors of 0.02 to 0.05. The
// numbers are placeholders, the physics is not: a table of real modes will take their place and nothing else
// will change. The coupling to the soundboard through the rim waits for the same milestone (ADR-0002,
// question 7).
//
// The modes. Mode n of N (n = 0, 1, ...) has draws of its own from the seed: xi, a, theta, b, s and D.
//
//   pitch   f = f_lo (f_hi / f_lo)^u,  u = (n + 1/2 + freq_jitter xi) / N,  xi in [-1/2, 1/2). The modes
//           share the range in even steps of log f, and each stays inside its own step.
//   loss    the loss factor eta goes evenly with log f, from loss_low at f_lo to loss_high at f_hi. The mode
//           dies away at the rate sigma = pi eta f [1/s], by 60 dB in 2.2 / (eta f) seconds.
//   mass    modal_mass_kg, the same for all.
//   order   j = max(1, round(max_order sqrt(f / f_hi))), the half waves of its shape along the keyboard. A
//           beam's pitch grows with the square of its half waves, so their number with the root of f.
//   shape   phi(y) = a sqrt(2) cos(pi j y + theta), y from 0 at A0's key to 1 at C8's. The wave alone has a
//           mean square of 1; a in [participation_min, 1) says how much this part of the case takes part in
//           the mode, theta in [0, 2 pi) where the wave begins. Keybed, rail and lyre have a and theta each.
//
// The ports, the points where the action strikes. The weight of a mode at a port is its shape there:
//
//   ports                    where                                  who strikes
//   keybed_0 .. keybed_K-1   y = i / (K - 1)                        the keys, on the punchings
//   rail_0 .. rail_R-1       y = i / (R - 1), or 1/2 if R is 1      the hammers, on their way back
//   lyre                     one point, a sqrt(2) cos(theta)        the pedals, on their stops
//
// A key lies between two ports and strikes both, each by its distance (case_noise.hpp).
//
// The sound. Each mode moves air like a small source: what counts far away is only how fast the moved volume
// accelerates. Microphone m, at the distance r_m from the case's centre, hears after the time r_m / c the
// pressure
//
//   p_m = sum_n rad_accel(m, n) (acceleration of mode n),   rad_accel(m, n) = rho s b S D_m / (2 pi r_m)
//
// with rho the density of air, S the radiating area, s = +1 or -1 whether the mode pushes the air out or
// draws it in first, b in [participation_min, 1) its share of the area, and D_m in [1/2, 1) how much of the
// sound goes towards this microphone. A small source has no part that goes with the velocity, as the
// soundboard has (its rad_vel). The default microphones are the soundboard's default pair, so that both can
// sound into one output.

#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

// ===========================================================================================================
// What a case is made from
// ===========================================================================================================

/// What a case is made from. The defaults are placeholders: the number of modes, their range and their losses
/// are ADR-0002's (gap B20), the others are chosen. Each field says what invalid_field() accepts.
struct CaseBankSpec {
  static constexpr int kMaxModes = 256;                        ///< the most modes
  static constexpr int kMaxKeybedPorts = 8;                    ///< the most points along the keybed
  static constexpr int kMaxRailPorts = 8;                      ///< the most points along the action's rail
  static constexpr int kMaxMics = BoardStandinSpec::kMaxMics;  ///< as many microphones as the board has

  // -- The modes --------------------------------------------------------------------------------------------
  int modes = 64;               ///< how many, 1 to kMaxModes
  double min_freq_hz = 80.0;    ///< the low end of their range [Hz], above 0
  double max_freq_hz = 4000.0;  ///< its high end [Hz], above min_freq_hz
  double freq_jitter = 0.5;     ///< how far a mode may stray in its step of log f, in [0, 1): 0 not at all
  double loss_low = 0.02;       ///< the loss factor eta at min_freq_hz, in (0, 1)
  double loss_high = 0.05;      ///< the loss factor at max_freq_hz, in (0, 1)
  double modal_mass_kg = 60.0;  ///< every mode's mass [kg], above 0

  // -- Where the action strikes -----------------------------------------------------------------------------
  /// Points along the keybed, 2 to kMaxKeybedPorts. ADR-0002 asks for four to eight. Each costs about two
  /// multiply-adds per mode and sample (the bank's flows), so the default stays near the lower end.
  int keybed_ports = 6;
  int rail_ports = 3;              ///< points along the rail (backchecks, rest rail), 1 to kMaxRailPorts
  int max_order = 6;               ///< half waves along the keyboard at max_freq_hz, 1 to 64
  double participation_min = 0.2;  ///< the least a part of the case takes part in a mode, in (0, 1]

  // -- The sound --------------------------------------------------------------------------------------------
  /// The area S that moves air [m^2], 0 or more. Small beside the case itself: most of what one part of it
  /// pushes out, another draws in.
  double radiating_area_m2 = 0.05;
  /// The middle of the sound, seen from the middle of the soundboard [m]: under the keyboard, in front of the
  /// plate and a little below it. The frame is board_standin.hpp's: x along the strings, z away from the lid.
  double centre_dx_m = -1.45;
  double centre_dy_m = 0.0;  ///< the same across the strings [m]
  double centre_z_m = 0.15;  ///< the same below the plate [m]
  int mic_count = 2;         ///< microphones in use, 1 to kMaxMics
  /// Where they stand, in the same frame [m], at least 1 cm from the centre. The board's default pair;
  /// copy_board_mics() takes another board's.
  VirtualMicSpec mics[kMaxMics] = {{0.35, -0.40, 2.5}, {0.05, 0.45, 2.5}, {}, {}};
  double air_density_kg_m3 = 1.204;  ///< of air at 20 C [kg/m^3], above 0
  double sound_speed_m_s = 343.0;    ///< in the same air [m/s], above 0

  std::uint64_t seed = 0x6361736562616E6Bull;  ///< which case is drawn: "casebank" in ASCII
};

/// Gives the case the board's microphones, air density and speed of sound, so that both sound into the same
/// microphones through the same air.
void copy_board_mics(const BoardStandinSpec& board, CaseBankSpec& spec) noexcept;

/// The name of the first field that no case can have, or nullptr for a valid specification. What each field
/// may be stands with it in CaseBankSpec; a value that is not finite is refused everywhere.
[[nodiscard]] const char* invalid_field(const CaseBankSpec& spec) noexcept;

/// invalid_argument where invalid_field() names a field, ok otherwise.
Status validate(const CaseBankSpec& spec) noexcept;

// ===========================================================================================================
// What comes out
// ===========================================================================================================

/// One mode of the case.
struct CaseMode {
  double freq_hz = 0.0;      ///< its pitch f [Hz]
  double decay_per_s = 0.0;  ///< its decay rate sigma = pi eta f [1/s]
  double loss_factor = 0.0;  ///< eta
  double mass_kg = 0.0;      ///< its mass [kg]
  int order = 0;             ///< j, the half waves of its shape along the keyboard
};

/// A case: its modes, and what they do at each port and microphone. case_bank_alloc gives it memory from an
/// arena, which must live as long as it does; case_bank_generate fills it. After that it is only read.
struct CaseDescription {
  /// The most points the action can strike: the keybed's, the rail's and the lyre.
  static constexpr int kMaxContactPorts = CaseBankSpec::kMaxKeybedPorts + CaseBankSpec::kMaxRailPorts + 1;
  static constexpr int kMaxMics = CaseBankSpec::kMaxMics;  ///< the most microphones

  // -- The tables, in the arena's memory (case_bank_alloc) --------------------------------------------------
  int mode_capacity = 0;        ///< the modes there is room for: the length of a row below
  std::span<CaseMode> mode;     ///< [mode_capacity], in order of pitch
  std::span<double> weight;     ///< [kMaxContactPorts][mode_capacity], a row for each port: weight_at()
  std::span<double> rad_accel;  ///< [kMaxMics][mode_capacity], a row for each microphone: rad_accel_at()

  // -- What is in them (case_bank_generate) -----------------------------------------------------------------
  int modes = 0;                         ///< modes in use, at most mode_capacity
  int keybed_ports = 0;                  ///< points along the keybed
  int rail_ports = 0;                    ///< points along the rail
  int mics = 0;                          ///< microphones in use
  double port_y[kMaxContactPorts] = {};  ///< each port's place along the keyboard, 0 to 1; 0 for the lyre
  double mic_distance_m[kMaxMics] = {};  ///< from the case's centre [m]: the sound arrives r / c later

  /// How many ports the action can strike; they come first in the bank.
  [[nodiscard]] int contact_ports() const noexcept { return keybed_ports + rail_ports + 1; }
  /// The port of the keybed's point i, 0 at the bass end.
  [[nodiscard]] static constexpr int keybed_port(int i) noexcept { return i; }
  /// The port of the rail's point i, 0 at the bass end.
  [[nodiscard]] int rail_port(int i) const noexcept { return keybed_ports + i; }
  /// The port of the pedal lyre.
  [[nodiscard]] int lyre_port() const noexcept { return keybed_ports + rail_ports; }

  /// How strongly mode n answers at a contact port: its shape there.
  [[nodiscard]] double weight_at(int port, int n) const noexcept {
    return weight[static_cast<std::size_t>(port) * static_cast<std::size_t>(mode_capacity) +
                  static_cast<std::size_t>(n)];
  }
  /// The pressure at a microphone for a unit of mode n's acceleration [Pa s^2/m].
  [[nodiscard]] double rad_accel_at(int mic, int n) const noexcept {
    return rad_accel[static_cast<std::size_t>(mic) * static_cast<std::size_t>(mode_capacity) +
                     static_cast<std::size_t>(n)];
  }
};

// ===========================================================================================================
// Making one, while the piano is built
// ===========================================================================================================

/// The bytes that case_bank_alloc takes from an arena for this specification; 0 for an invalid one.
std::size_t case_bank_bytes(const CaseBankSpec& spec) noexcept;

/// Gives `out` memory for the specification's modes. invalid_argument for an invalid specification,
/// out_of_memory where the arena is too small; `out` is then as it was.
Status case_bank_alloc(const CaseBankSpec& spec, Arena& arena, CaseDescription& out) noexcept;

/// Draws the case into the memory that `out` has. Allocates nothing. invalid_argument for an invalid
/// specification, or for more modes than there is room for; `out` is then as it was.
Status case_bank_generate(const CaseBankSpec& spec, CaseDescription& out) noexcept;

/// case_bank_alloc, then case_bank_generate.
Status make_case_bank(const CaseBankSpec& spec, Arena& arena, CaseDescription& out) noexcept;

// ===========================================================================================================
// The bank that plays it
// ===========================================================================================================

/// How many ports init_case_bank gives the bank: the contact ports, then one for each microphone. No force
/// ever acts on a microphone's port. Its weights are rad_accel, so its flow is the sum of rad_accel times the
/// modes' velocities, and what the microphone hears over a step of length T is (flow_end - flow_now) / T.
[[nodiscard]] inline int case_bank_ports(const CaseDescription& description) noexcept {
  return description.contact_ports() + description.mics;
}
/// The bank's port of a microphone.
[[nodiscard]] inline int case_mic_port(const CaseDescription& description, int mic) noexcept {
  return description.contact_ports() + mic;
}

/// Makes the bank that plays a case at the sample rate fs [Hz]: each mode with exactly its pitch and decay
/// (design_resonant_mode), the weights of the contact ports and those of the microphones. not_ready for a
/// description that is still empty, invalid_argument where a mode does not fit below fs / 2, out_of_memory
/// where the arena is too small for the bank.
template <class T>
Status init_case_bank(ModalBank<T>& bank, Arena& arena, const CaseDescription& description,
                      double fs) noexcept {
  const int modes = description.modes;
  if (modes <= 0 || modes > description.mode_capacity || description.mics <= 0) return Status::not_ready;
  if (const Status s = bank.init(arena, modes, case_bank_ports(description), fs); s != Status::ok) return s;

  for (int n = 0; n < modes; ++n) {
    const CaseMode& mode = description.mode[static_cast<std::size_t>(n)];
    ModeCoeffs coeffs;
    const Status s = design_resonant_mode(mode.freq_hz, mode.decay_per_s, mode.mass_kg, fs, coeffs);
    if (s != Status::ok) return s;
    bank.set_mode(n, coeffs);
  }
  for (int port = 0; port < description.contact_ports(); ++port)
    for (int n = 0; n < modes; ++n) bank.set_weight(port, n, description.weight_at(port, n));
  for (int mic = 0; mic < description.mics; ++mic)
    for (int n = 0; n < modes; ++n)
      bank.set_weight(case_mic_port(description, mic), n, description.rad_accel_at(mic, n));
  bank.prepare();
  return Status::ok;
}

/// The energy [J] at which the case may sleep: with no more than this in all its modes together, and nothing
/// striking it, no microphone hears more than bound_dbfs (decibels below full scale) from then on, whatever
/// the energy does. output_scale is how much of full scale one pascal is. case_bank.cpp derives it. 0, so
/// that the case never sleeps, for an empty description, a scale that is not finite and positive, a bound
/// that is not finite, a mode that does not fit below fs / 2, or microphones that hear nothing.
double case_sleep_energy(const CaseDescription& description, double fs, double output_scale,
                         double bound_dbfs) noexcept;

}  // namespace bdsm
