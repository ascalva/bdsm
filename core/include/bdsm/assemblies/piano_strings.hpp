#pragma once
// -- Assemblies / Piano strings: every string of the piano as rows of a table, and a string built from one --
// OBJECT:    PianoString, one string polarization as data: its modes' frequencies, decay rates and masses,
//            what each mode does at the hammer, the damper, a pickup and the bridge, and its two boundary
//            constants; PianoStringTable, the rows of a whole piano, with the arena storage behind them;
//            make_piano_strings, which fills a table from a PianoSpec by the stiff-string formulas; and
//            configure_piano_string, which writes a row into a CBString.
// INVARIANT: the table is the only way string physics reaches the piano's strings: configure_piano_string
//            reads a row and the string's own rate, nothing else; from make_piano_strings' rows it leaves the
//            string configure_cb_string, set_span_port and configure_damper would have left, bit for bit; a
//            row holds physical data (hertz, kilograms), nothing of a sample rate.
// ENFORCED:  test: test_piano.cpp's "a string built from its table row is the formulas' string, bit for bit"
//            (every string of the default piano, damped and sub-stepped ones included) and "a string row that
//            is not a string is refused"; structural: configure_piano_string's arguments.
// SEE:       string_modes.hpp (the formulas, and what each constant means); cb_string.hpp (the component a
//            row describes); dampers.hpp (the damper's coefficient and its compensation); piano.hpp (the
//            builder, which reads the table).
//
// A string reaches the piano as numbers, not as formulas. Today those numbers come from the stiff string with
// hinged ends (string_modes.hpp): f_n = n f0 sqrt(1 + B n^2) and sines on the plain strings, a rod whose
// winding stops short of its pins on the wound ones, decays by what the wire and the air take.
// Better strings will come from elsewhere: a loss law fitted to recordings, mode shapes from a finite-element
// run. They change the table, not the builder. So the table holds what a Craig-Bampton string needs to be
// stepped (ADR-0001 3), and the formulas are one way to fill it.
//
// One row, for one polarization of one string (n counts the partials, from 1; row index n - 1):
//
//   freq_hz[n]       f_n [Hz], rising with n: the partial with the bridge end held still
//   decay_per_s[n]   sigma_n [1/s]: the partial's amplitude falls as exp(-sigma_n t)
//   mass_kg[n]       m_n [kg]: the modal mass its shape is normalized to (mu L / 2 for a sine of height 1
//                    from pin to pin)
//   hammer[n]        the shape where the hammer strikes, averaged over the felt's width
//   damper[n]        the shape under the damper's felt, averaged over it: the first of the two points at
//   which
//                    the string feels the felt (string_modes.hpp: set_loss_span_pair)
//   damper_rest[n]   ... and what that average leaves of its root mean square: the second point, which holds
//                    the string where it only turns under the felt
//   pickup[n]        the shape at a pickup point, for tests that listen to the string
//   boundary_kg[n]   M_qb,n [kg]: how the mode moves the bridge end by its own inertia
//
//   boundary_mass_kg        M_bb [kg]      the string's inertia as its bridge end moves (mu L / 3 of a
//                                          string that is alike from pin to pin)
//   boundary_stiffness_n_m  K_bb [N/m]     what holds the bridge end back (tension / L)
//   hammer_psi, damper_psi, pickup_psi     the share of the bridge end's motion each point takes (x / L)
//   damper_rest_psi                        ... at the felt's second point (its half length / (L sqrt 3))
//   damper_full_kg_s        c [kg/s]       the damper's coefficient with its felt at rest on the string
//
// Why the row holds no sample rate. The same string must sound the same at 44.1 and at 96 kHz, and at a fast
// rate for a sub-stepped key. So what depends on the step is made when the string is built: the modes are
// designed at the string's own rate (mode_design.hpp), the partials at or above 0.45 of the piano's sample
// rate are left out (piano_string_modes), and the weights at the damper and at the bridge are scaled for the
// trapezoidal rule (warp_compensate_port; bridge_end_level, by the piano's rate).
//
// Order of use, all at plan time: PianoStringTable::required_bytes and init for a spec; make_piano_strings
// (or a tool) fills it; Piano::init reads it. The piano keeps nothing of it: the table can go once the piano
// is built.
//
// A felt at one point. With DamperKeySpec::two_points false the damper has one point: damper[n] is then the
// root mean square itself (set_loss_span_port), and damper_rest is zero and not used.
//
// Not here: how a retune at control rate will recompute a string's rows (milestone 4); what the numbers
// should be for a real piano (the calibration of milestone 10).

#include <cmath>
#include <cstddef>
#include <span>

#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

// ===========================================================================================================
// The data
// ===========================================================================================================

/// One polarization of one string as data (the overview has each field's meaning and unit). Its spans view a
/// table's storage, all of the same length: the partials it holds. Plan time.
struct PianoString {
  double boundary_mass_kg = 0.0;        ///< M_bb [kg]
  double boundary_stiffness_n_m = 0.0;  ///< K_bb [N/m]
  double hammer_psi = 0.0;              ///< the constraint mode's shape at the hammer, in (0, 1)
  double damper_psi = 0.0;              ///< ... at the damper's felt
  double damper_rest_psi = 0.0;         ///< ... at its second point
  double pickup_psi = 0.0;              ///< ... at the pickup
  double damper_full_kg_s = 0.0;        ///< the damper's c at rest on the string [kg/s]; 0 without a damper
  double hammer_give_m_n = 0.0;         ///< how far the string gives way at the hammer per newton [m/N]
  std::span<double> freq_hz;            ///< f_n [Hz], strictly rising
  std::span<double> decay_per_s;        ///< sigma_n [1/s], >= 0
  std::span<double> mass_kg;            ///< m_n [kg], > 0
  std::span<double> boundary_kg;        ///< M_qb,n [kg], signed
  std::span<double> hammer;             ///< shapes at the hammer
  std::span<double> damper;             ///< shapes at the damper's felt (zeros without a damper)
  std::span<double> damper_rest;        ///< shapes at its second point (zeros without one)
  std::span<double> pickup;             ///< shapes at the pickup

  /// The partials the row holds.
  [[nodiscard]] int modes() const noexcept { return static_cast<int>(freq_hz.size()); }
};

/// The first thing that keeps `row` from being a string ("modes", "freq_hz", "decay_per_s", "mass_kg",
/// "boundary_kg", "hammer", "damper", "damper_rest", "pickup", "boundary_mass_kg", "boundary_stiffness_n_m",
/// "psi", "damper_full_kg_s", "hammer_give_m_n"), or null: no partial or spans of different lengths; a value
/// that is not finite or out of the range its field gives. Whether the numbers make a passive string (its
/// mass matrix positive definite) is CBString::prepare()'s check, when it is built. Plan time.
[[nodiscard]] const char* invalid_field(const PianoString& row) noexcept;

/// How many of the row's partials a piano at sample rate fs_hz keeps: those below 0.45 fs_hz, counted from
/// the first (they rise), but for the row's last, which is there for a string that keeps all the others: a
/// string's bank takes the first partial it leaves out as its added one (string_modes.hpp). 0 for a rate that
/// is not finite and positive. Plan time.
[[nodiscard]] int piano_string_modes(const PianoString& row, double fs_hz) noexcept;
/// The modes of that string's bank: the partials it keeps and the added one; 0 where it keeps none.
[[nodiscard]] inline int piano_bank_modes(const PianoString& row, double fs_hz) noexcept {
  const int n = piano_string_modes(row, fs_hz);
  return n > 0 ? n + 1 : 0;
}

/// The rows of a whole piano, one per key, unison string and polarization (0 vertical, 1 horizontal). It owns
/// no memory: its rows view the arena init() carved them from, which must outlive the table's use. Plan time,
/// one thread at a time.
class PianoStringTable {
 public:
  static constexpr int kKeys = PianoSpec::kKeys;                ///< 88
  static constexpr int kMaxUnison = StringKeySpec::kMaxUnison;  ///< 3
  static constexpr int kPolarizations = 2;                      ///< vertical, then horizontal
  /// The highest sample rate [Hz] a row has every partial for: it holds none at or above 0.45 of it, whatever
  /// the string's own max_freq_hz and max_modes allow. Without a bound a string that sets itself none (1e5
  /// partials) took gigabytes for partials no piano keeps.
  static constexpr double kMaxFsHz = 384000.0;

  /// Arena bytes init() uses for `spec`: exact. 0 for a spec none of whose strings has a partial.
  static std::size_t required_bytes(const PianoSpec& spec) noexcept;

  /// Room for every string of the keys present in `spec`, each row as long as the formulas give it partials
  /// (below the string's max_freq_hz and 0.45 kMaxFsHz, at most its max_modes) and one more, the first that
  /// is left out at every rate (piano_string_modes), all zero. The rows of the other strings are empty.
  /// out_of_memory for an arena too small, and invalid_argument for a spec without a partial, leave the table
  /// empty.
  Status init(Arena& arena, const PianoSpec& spec) noexcept;

  /// The row of key `key` (0 .. 87), unison string `unison` (0 .. 2), polarization `polarization` (0, 1):
  /// indices not checked. Empty for a string the piano does not have.
  [[nodiscard]] PianoString& at(int key, int unison, int polarization) noexcept {
    return row_[key][unison][polarization];
  }
  /// The same row, read-only.
  [[nodiscard]] const PianoString& at(int key, int unison, int polarization) const noexcept {
    return row_[key][unison][polarization];
  }

 private:
  PianoString row_[kKeys][kMaxUnison][kPolarizations];  ///< the rows (at())
};

// ===========================================================================================================
// Filling the table by the formulas
// ===========================================================================================================

/// Fill `row` (its spans of the string's length) with the stiff string of unison string `unison` of `key`,
/// polarization `polarization` (StringKey::polarized's physics: detuned by its tension), by
/// string_modes.hpp: the partials, their decays, masses and pulls on the bridge (string_partial), their
/// shapes averaged over the hammer's felt and at the damper's two points (or its one), a point pickup, M_bb
/// (string_end_mass_kg), K_bb = T / L; and the damper's c from its table's T60 (damper_c_for_t60) times
/// `damper_strength`. Plan time.
void make_piano_string(const StringKeySpec& key, int unison, int polarization, double damper_strength,
                       PianoString& row) noexcept;

/// PianoStringTable::init for `spec`, then every row by make_piano_string. invalid_argument for a string
/// whose row invalid_field refuses (physics out of range); else as init(). Plan time.
Status make_piano_strings(const PianoSpec& spec, Arena& arena, PianoStringTable& table) noexcept;

// ===========================================================================================================
// Building a string from its row
// ===========================================================================================================

/// The interior ports a piano string is built with: the hammer's is always port 0, the others follow in this
/// order where the string has them.
struct PianoStringPorts {
  int pickup = -1;  ///< the pickup's port, or -1
  int damper = -1;  ///< the damper's port, or -1; its second point's is the next one
  int points = 0;   ///< the damper's ports: 2, 1 (DamperKeySpec::two_points false), or 0 without one
  int count = 1;    ///< all of them, the hammer's included

  /// The ports of a string with or without a pickup and with `points` for its damper (0: it has none): hammer
  /// 0, then the pickup, then the damper's (StringKey's order, so that a piano string with a pickup steps
  /// with a StringKey string's port rows).
  [[nodiscard]] static constexpr PianoStringPorts of(bool pickup, int points) noexcept {
    PianoStringPorts p;
    if (pickup) p.pickup = p.count++;
    if (points > 0) p.damper = p.count;
    p.points = points;
    p.count += points;
    return p;
  }
};

/// Make `str` (initialized: one mode more than piano_string_modes keeps of the row at bridge_fs, its interior
/// ports ports.count, its rate the rate it will be stepped at, a whole multiple of bridge_fs) the string of
/// `row`: every mode pole-matched at the string's rate (design_resonant_mode), the last one the added partial
/// (string_added_pole, CBString::set_added_mode), the port weights, those at the bridge at their level for
/// the rate bridge_fs [Hz] of the bridge (bridge_end_level), the boundary constants, and with a damper port
/// the dashpot at rest on the string, its weights scaled for the trapezoidal rule where `compensate_warping`
/// asks (warp_compensate_port says why). Then prepare(). Returns the first refusal: invalid_argument for a
/// string or a row that does not fit or a mode that cannot be designed, unstable where the row's masses are
/// no string's. A refusal leaves the string partly written: build it again. Plan time.
template <class T>
Status configure_piano_string(CBString<T>& str, const PianoString& row, const PianoStringPorts& ports,
                              double bridge_fs, bool compensate_warping) noexcept {
  ModalBank<T>& bank = str.bank();
  const int kept = piano_string_modes(row, bridge_fs);
  if (!str.initialized() || str.interior_ports() != ports.count || kept < 1 || bank.modes() != kept + 1)
    return Status::invalid_argument;
  // 1. The modes and what each does at every port. Partial k + 1 is mode k.
  const int beta = str.beta_port();
  for (int k = 0; k < bank.modes(); ++k) {
    const auto n = static_cast<std::size_t>(k);
    ModeCoeffs c;
    const StringPole p = k < kept ? StringPole{row.freq_hz[n], row.decay_per_s[n]}
                                  : string_added_pole(row.freq_hz[n], row.decay_per_s[n], bridge_fs);
    if (const Status st = design_resonant_mode(p.freq_hz, p.decay_per_s, row.mass_kg[n], bank.fs(), c);
        st != Status::ok)
      return st;
    bank.set_mode(k, c);
    bank.set_weight(0, k, row.hammer[n]);
    if (ports.pickup >= 0) bank.set_weight(ports.pickup, k, row.pickup[n]);
    if (ports.damper >= 0) bank.set_weight(ports.damper, k, row.damper[n]);
    if (ports.points > 1) bank.set_weight(ports.damper + 1, k, row.damper_rest[n]);
    bank.set_weight(beta, k, row.boundary_kg[n] * bridge_end_level(p.freq_hz, bridge_fs));
  }
  // 2. The bridge end.
  str.set_boundary(row.boundary_mass_kg, row.boundary_stiffness_n_m);
  str.set_psi(0, row.hammer_psi);
  if (ports.pickup >= 0) str.set_psi(ports.pickup, row.pickup_psi);
  // 3. The damper: its port made the dashpot's before prepare(), its weights scaled from the modes as
  //    designed at this string's step; its coefficient after prepare(), which the elimination needs.
  if (ports.damper >= 0) {
    str.set_psi(ports.damper, row.damper_psi);
    if (ports.points > 1) str.set_psi(ports.damper + 1, row.damper_rest_psi);
    if (const Status st = str.set_dashpot_port(ports.damper, ports.points > 1); st != Status::ok) return st;
    for (int p = 0; compensate_warping && p < ports.points; ++p) warp_compensate_port(bank, ports.damper + p);
  }
  if (const Status st = str.set_added_mode(static_cast<int>(std::lround(bank.fs() / bridge_fs)));
      st != Status::ok)
    return st;
  if (const Status st = str.prepare(); st != Status::ok) return st;
  if (const Status st = str.limit_give(0, CBString<T>::kMaxGive * row.hammer_give_m_n); st != Status::ok)
    return st;
  return ports.damper >= 0 ? str.set_dashpot(row.damper_full_kg_s) : Status::ok;
}

}  // namespace bdsm
