#pragma once
// Case bank for M3 (ADR-0002 step I7; gaps B20, B22, B23; DESIGN.md "Case and action noise").
//
// One placeholder modal resonator for the case (keybed, action rail and pedal lyre in one
// modal set) that the action impactors (case_noise.hpp) strike, with radiation weights for
// the board stand-in's virtual mics. It is not coupled to the board: the rim coupling waits
// for M10 (ADR-0002 question 7), so the bank has no rim ports. Every value is a placeholder
// until M10 adds a case table (spec map B20).
//
// Modes (deterministic: splitmix64 from `seed`, a fixed draw order per mode, below):
//   frequency  f_n = f_lo (f_hi / f_lo)^u_n, u_n = (n + 1/2 + freq_jitter xi_n) / N with
//              xi_n in [-1/2, 1/2): log-spaced, each moved inside its own log step, so the
//              modes stay in [f_lo, f_hi] and in order;
//   loss       eta_n = loss_low + (loss_high - loss_low) log(f_n / f_lo) / log(f_hi / f_lo),
//              decay sigma_n = pi eta_n f_n (T60 = 2.2 / (eta_n f_n));
//   mass       modal_mass_kg for every mode (shapes of unit mean square);
//   order      j_n = max(1, round(max_order sqrt(f_n / f_hi))): the spatial order along the
//              keyboard grows like a beam's, sqrt(f);
//   shapes     along the keyboard, y in [0, 1] from A0's key centre to C8's,
//                phi_n(y) = a_n sqrt(2) cos(pi j_n y + theta_n)
//              with a participation a_n in [participation_min, 1) and a phase theta_n in
//              [0, 2 pi) drawn per mode for the keybed and for the action rail; the lyre port
//              takes a_n sqrt(2) cos(theta_n) from its own pair.
// Ports: [keybed_0 .. keybed_K-1 | rail_0 .. rail_R-1 | lyre], keybed port i at y = i / (K - 1)
// and rail port i at y = i / (R - 1) (one rail port sits at y = 1/2). A key's impact point
// interpolates linearly between the two ports around its y (spec map B20).
//
// Radiation (B22): each mode radiates as a compact baffled source of volume acceleration
// S_n a_n from the case's acoustic centre c (an offset from the plate centre in the board
// stand-in's frame, board_standin.hpp). A mic at distance r_m = |mic_m - c| hears, after the
// delay r_m / c_air,
//
//   p_m(t) = sum_n rad_accel(m, n) a_n(t),   rad_accel(m, n) = rho_0 S_n D_mn / (2 pi r_m),
//
// a_n the modal acceleration, S_n = s_n b_n radiating_area_m2 with a sign s_n and a factor
// b_n in [participation_min, 1), and a directivity D_mn in [1/2, 1) per mic. A compact source
// has no quadrature part, so there is no velocity term (the board's rad_vel is zero here).
// The default mics are the board stand-in's default pair, so A5 can mix both into one bus.
//
// Draw order per mode n (each a uniform in [0, 1) from splitmix64 seeded with seed + n times
// the golden-ratio increment): xi, keybed a, keybed theta, rail a, rail theta, lyre a, lyre
// theta, radiation b, radiation sign, then D for each of kMaxMics mics (all of them, so the
// draws do not depend on mic_count).
//
// Generation allocates nothing: case_bank_alloc sizes the description from an arena at plan
// time and case_bank_generate fills it.

#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

struct CaseBankSpec {
  static constexpr int kMaxModes = 256;
  static constexpr int kMaxKeybedPorts = 8;
  static constexpr int kMaxRailPorts = 8;
  static constexpr int kMaxMics = BoardStandinSpec::kMaxMics;

  int modes = 64;
  double min_freq_hz = 80.0;
  double max_freq_hz = 4000.0;
  double freq_jitter = 0.5;  ///< move of each mode in log steps, in [0, 1)
  double loss_low = 0.02;    ///< eta at min_freq_hz
  double loss_high = 0.05;   ///< eta at max_freq_hz
  double modal_mass_kg = 60.0;
  /// 4-8 points along the keybed (B20). Each port costs about 2 multiply-adds per mode and sample
  /// (the bank's flows), so the default stays near the bottom of that range.
  int keybed_ports = 6;
  int rail_ports = 3;  ///< points along the action's rail (backcheck and rest rail)
  int max_order = 6;   ///< spatial order j along the keyboard at max_freq_hz
  double participation_min = 0.2;
  double radiating_area_m2 = 0.05;  ///< S scale: a case's net volume velocity is a small share of its area
  /// The case's acoustic centre from the plate centre, in the board stand-in's frame (x along
  /// the strings, z the board normal away from the lid): under the keyboard, in front of the
  /// plate and a little below it.
  double centre_dx_m = -1.45;
  double centre_dy_m = 0.0;
  double centre_z_m = 0.15;
  int mic_count = 2;
  /// The board stand-in's default pair (BoardStandinSpec{}.mics); copy_board_mics() copies
  /// another board's.
  VirtualMicSpec mics[kMaxMics] = {{0.35, -0.40, 2.5}, {0.05, 0.45, 2.5}, {}, {}};
  double air_density_kg_m3 = 1.204;
  double sound_speed_m_s = 343.0;
  std::uint64_t seed = 0x6361736562616E6Bull;  ///< "casebank"
};

/// Use the board stand-in's mics, air density and sound speed, so the case radiates into the
/// same virtual mics as the board.
void copy_board_mics(const BoardStandinSpec& board, CaseBankSpec& spec) noexcept;

/// invalid_argument unless 1 <= modes <= kMaxModes; 0 < min_freq_hz < max_freq_hz, finite;
/// 0 <= freq_jitter < 1; 0 < loss_low, loss_high < 1 (finite); modal_mass_kg > 0 and finite;
/// 2 <= keybed_ports <= kMaxKeybedPorts; 1 <= rail_ports <= kMaxRailPorts; 1 <= max_order <=
/// 64; 0 < participation_min <= 1; radiating_area_m2 >= 0 and finite; a finite centre; 1 <=
/// mic_count <= kMaxMics with every mic finite and away from the centre (distance >= 1 cm);
/// air density and sound speed positive and finite.
Status validate(const CaseBankSpec& spec) noexcept;

struct CaseMode {
  double freq_hz = 0.0;
  double decay_per_s = 0.0;
  double loss_factor = 0.0;
  double mass_kg = 0.0;
  int order = 0;  ///< j_n
};

struct CaseDescription {
  static constexpr int kMaxContactPorts = CaseBankSpec::kMaxKeybedPorts + CaseBankSpec::kMaxRailPorts + 1;
  static constexpr int kMaxMics = CaseBankSpec::kMaxMics;

  // Storage, sized by case_bank_alloc.
  int mode_capacity = 0;
  std::span<CaseMode> mode;     ///< [mode_capacity]
  std::span<double> weight;     ///< [kMaxContactPorts][mode_capacity], port-major
  std::span<double> rad_accel;  ///< [kMaxMics][mode_capacity]

  // Filled by case_bank_generate.
  int modes = 0;
  int keybed_ports = 0;
  int rail_ports = 0;
  int mics = 0;
  double port_y[kMaxContactPorts] = {};  ///< keyboard coordinate of each keybed and rail port
  double mic_distance_m[kMaxMics] = {};  ///< from the case's acoustic centre: the delay is r / c

  [[nodiscard]] int contact_ports() const noexcept { return keybed_ports + rail_ports + 1; }
  [[nodiscard]] static constexpr int keybed_port(int i) noexcept { return i; }
  [[nodiscard]] int rail_port(int i) const noexcept { return keybed_ports + i; }
  [[nodiscard]] int lyre_port() const noexcept { return keybed_ports + rail_ports; }
  [[nodiscard]] double weight_at(int port, int n) const noexcept {
    return weight[static_cast<std::size_t>(port) * static_cast<std::size_t>(mode_capacity) +
                  static_cast<std::size_t>(n)];
  }
  [[nodiscard]] double rad_accel_at(int mic, int n) const noexcept {
    return rad_accel[static_cast<std::size_t>(mic) * static_cast<std::size_t>(mode_capacity) +
                     static_cast<std::size_t>(n)];
  }
};

/// Arena bytes case_bank_alloc takes for this spec (0 for an invalid spec).
std::size_t case_bank_bytes(const CaseBankSpec& spec) noexcept;

/// Size out's storage for the spec's modes (plan time). invalid_argument for an invalid spec,
/// out_of_memory if the arena is too small.
Status case_bank_alloc(const CaseBankSpec& spec, Arena& arena, CaseDescription& out) noexcept;

/// Fill out from the spec into its storage. Allocates nothing. invalid_argument for an invalid
/// spec or more modes than out.mode_capacity (out is then left unchanged).
Status case_bank_generate(const CaseBankSpec& spec, CaseDescription& out) noexcept;

/// case_bank_alloc, then case_bank_generate.
Status make_case_bank(const CaseBankSpec& spec, Arena& arena, CaseDescription& out) noexcept;

/// Ports of the bank init_case_bank builds: the description's contact ports, then one mic port
/// per mic whose weights are rad_accel(m, .), so that mic m's pressure over a step is
/// (flow_end - flow_now) / T on its port (the step-mean modal acceleration). No effort ever
/// acts on a mic port.
[[nodiscard]] inline int case_bank_ports(const CaseDescription& d) noexcept {
  return d.contact_ports() + d.mics;
}
[[nodiscard]] inline int case_mic_port(const CaseDescription& d, int mic) noexcept {
  return d.contact_ports() + mic;
}

/// Configure a case bank from a description: its modes pole-matched at fs (mode_design.hpp),
/// the contact ports' weights and the mic ports'. not_ready for an empty description;
/// invalid_argument when a mode does not fit below fs / 2; out_of_memory from the arena.
template <class T>
Status init_case_bank(ModalBank<T>& bank, Arena& arena, const CaseDescription& d, double fs) noexcept {
  if (d.modes <= 0 || d.modes > d.mode_capacity || d.mics <= 0) return Status::not_ready;
  if (const Status s = bank.init(arena, d.modes, case_bank_ports(d), fs); s != Status::ok) return s;
  for (int n = 0; n < d.modes; ++n) {
    const CaseMode& m = d.mode[static_cast<std::size_t>(n)];
    ModeCoeffs c;
    if (const Status s = design_resonant_mode(m.freq_hz, m.decay_per_s, m.mass_kg, fs, c); s != Status::ok)
      return s;
    bank.set_mode(n, c);
  }
  for (int p = 0; p < d.contact_ports(); ++p)
    for (int n = 0; n < d.modes; ++n) bank.set_weight(p, n, d.weight_at(p, n));
  for (int m = 0; m < d.mics; ++m)
    for (int n = 0; n < d.modes; ++n) bank.set_weight(case_mic_port(d, m), n, d.rad_accel_at(m, n));
  bank.prepare();
  return Status::ok;
}

/// The sleep energy that keeps the bank's mic outputs, times output_scale (full-scale units per
/// pascal), at or below bound_dbfs from then on while no effort acts (B23). In free decay each
/// mode's energy E_n = m_n (v_n^2 + Omega_n^2 q_n^2) / 2 does not grow, and a trapezoidal step's
/// mean acceleration is -Omega_n^2 qbar - 2 Sigma_n vbar (mode_design.hpp's mapped Omega and
/// Sigma), so |a_n| <= (Omega_n + 2 Sigma_n) sqrt(2 E_n / m_n) at every later step. With
/// g_mn = |rad_accel(m, n)| (Omega_n + 2 Sigma_n) sqrt(2 / m_n), Cauchy-Schwarz gives
/// |p_m| <= G_m sqrt(E), G_m = ||g_m.||_2, so E <= (10^(bound/20) / (output_scale max_m G_m))^2
/// bounds every mic. 0 (sleep stays off) for an empty description, a scale that is not finite
/// and positive, a bound that is not finite, a mode that does not fit below fs / 2, or mics
/// that hear nothing.
double case_sleep_energy(const CaseDescription& d, double fs, double output_scale,
                         double bound_dbfs) noexcept;

}  // namespace bdsm
