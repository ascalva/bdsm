#pragma once
// -- Tests / Spruce fixture: the board and the strings as they were until 2026-12-23 ------------------------
// OBJECT:    the data of the default piano before it became a real grand's. The strings and hammers of the
//            first placeholder table (234 strings, C3 1.02 m long, the bass bridge up to F#2). The board
//            stand-in of ADR-0002's time: a plate of plain spruce (227 modes up to 1.5 kHz, where today's
//            stiffer one has 81), landed on by those strings, with the smooth plate's own resistance above
//            its modes (today's piano has three times that) and the strings' own loss of that time, b1 0.30
//            per second at A0 to 1.50 at C8.
// INVARIANT: old_piano_key is default_piano_key as it stood on 2026-12-23, before the Steinway B's strings
//            came in (at 7e4c12d), number for number.
// ENFORCED:  test: test_board_standin.cpp's "the spruce fixture is the board that ADR-0002's tables were made
//            on"; the cases with numbers measured on the old keys.
// SEE:       ADR-0002 1.1 (why the data changed) and 4 and 5 (the numbers computed with the old ones);
//            ADR-0012, question 6 and Appendix D (the plate); piano_tables.cpp and orthotropic_plate.hpp
//            (today's values).
//
// Some cases show a mechanism at the keys where it happens to occur: a board mode within a hertz of a
// string's fundamental, or two motions of one string so alike that either may be the slower. Which keys
// those are hangs on the data, and so does every number that ADR-0002 computed. Such a case carries its data
// along, and holds when the instrument's placeholders are replaced by better ones. What is asked of the
// instrument itself is asked on the defaults.

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/string_modes.hpp"

namespace bdsmtest {

/// a at t = 0, b at t = 1.
inline double old_lerp(double a, double b, double t) noexcept { return bdsm::fmadd(b - a, t, a); }

/// default_piano_key as it was: its strings (three alike, in tune by themselves, with ADR-0006's loss and its
/// first constants) and its hammer, everything else today's. Lengths run in an even ratio between the Cs and
/// A0, wires and hammers evenly; F#2 and below are wound, for a tension from 1800 N at A0 to 1000 N at F#2.
[[nodiscard]] inline bdsm::StringKeySpec old_piano_key(int midi_note, double fs) noexcept {
  constexpr struct {
    int note;
    double length_m, core_diameter_m, hammer_mass_kg, felt_alpha, felt_force_1mm_n, hammer_width_m;
  } kKeys[] = {
      {21, 2.000, 1.55e-3, 11.0e-3, 2.2, 40.0, 20.0e-3}, {36, 1.450, 1.35e-3, 10.0e-3, 2.3, 60.0, 18.0e-3},
      {48, 1.020, 1.15e-3, 9.0e-3, 2.45, 90.0, 16.0e-3}, {60, 0.620, 1.05e-3, 8.0e-3, 2.6, 130.0, 14.0e-3},
      {72, 0.320, 0.95e-3, 7.0e-3, 2.8, 180.0, 12.0e-3}, {84, 0.165, 0.90e-3, 6.0e-3, 3.0, 240.0, 11.0e-3},
      {96, 0.085, 0.84e-3, 5.2e-3, 3.2, 300.0, 10.0e-3}, {108, 0.052, 0.79e-3, 4.5e-3, 3.5, 380.0, 9.0e-3},
  };
  constexpr struct {
    int note;
    double position;
  } kStrikes[] = {{21, 0.1155}, {26, 0.1175}, {36, 0.1165},  {40, 0.1183}, {45, 0.1197}, {48, 0.1214},
                  {57, 0.1207}, {60, 0.1160}, {64, 0.1100},  {67, 0.1087}, {72, 0.1047}, {76, 0.1015},
                  {84, 0.0943}, {92, 0.0847}, {100, 0.0750}, {108, 0.0620}};
  constexpr int kFirstPlain = 43;  // G2
  const int note = std::clamp(midi_note, 21, 108);
  // The pair of tabled keys around the note, and how far between them it lies.
  const auto between = [note](const auto& table, int n) {
    int k = 0;
    while (k + 2 < n && table[k + 1].note < note) ++k;
    return std::pair<int, double>(k, static_cast<double>(note - table[k].note) /
                                         static_cast<double>(table[k + 1].note - table[k].note));
  };
  const auto [k, t] = between(kKeys, static_cast<int>(std::size(kKeys)));
  const auto [j, u] = between(kStrikes, static_cast<int>(std::size(kStrikes)));
  const auto &a = kKeys[k], &b = kKeys[k + 1];

  bdsm::StringKeySpec spec = bdsm::default_piano_key(note, fs);
  spec.unison = note < 29 ? 1 : (note < kFirstPlain ? 2 : 3);
  spec.detune_cents[0] = 0.0;
  spec.detune_cents[1] = spec.unison >= 2 ? 1.0 : 0.0;
  spec.detune_cents[2] = spec.unison >= 3 ? -1.0 : 0.0;

  bdsm::StringPhysics s;
  s.length_m = std::exp(old_lerp(std::log(a.length_m), std::log(b.length_m), t));
  s.core_diameter_m = old_lerp(a.core_diameter_m, b.core_diameter_m, t);
  s.loss_law = true;
  s.loss_q = 2.0e4;  // ADR-0006's first constants
  s.loss_bending = 3.0e-4;
  s.loss_winding = 5.0e-5;
  s.loss_ends_m_n = 1.0e-8;
  const double f1 = bdsm::midi_note_hz(note);
  if (note < kFirstPlain) {
    s.tension_n =
        old_lerp(1800.0, 1000.0, static_cast<double>(note - 21) / static_cast<double>(kFirstPlain - 21));
    s.winding_mass_kg_m = std::max(0.0, bdsm::string_mu_for_f1(s, f1) - bdsm::string_mu(s));
  } else {
    s.tension_n = bdsm::string_tension_for_f1(s, f1);
  }
  for (bdsm::StringPhysics& x : spec.strings) x = s;

  spec.hammer.mass_kg = old_lerp(a.hammer_mass_kg, b.hammer_mass_kg, t);
  spec.hammer.felt_alpha = old_lerp(a.felt_alpha, b.felt_alpha, t);
  spec.hammer.felt_force_1mm_n = old_lerp(a.felt_force_1mm_n, b.felt_force_1mm_n, t);  // on every string
  spec.hammer.felt_lambda_s_m = 0.1;
  spec.hammer.strike_position = old_lerp(kStrikes[j].position, kStrikes[j + 1].position, u);
  spec.hammer.width_m = std::min(old_lerp(a.hammer_width_m, b.hammer_width_m, t),
                                 1.5 * spec.hammer.strike_position * s.length_m);
  return spec;
}

/// The plate of plain spruce: 11, 0.8 and 0.7 GPa along the grain, across it and in shear.
[[nodiscard]] inline bdsm::OrthotropicPlateSpec spruce_plate() noexcept {
  bdsm::OrthotropicPlateSpec p;
  p.youngs_x_pa = 11.0e9;
  p.youngs_y_pa = 0.8e9;
  p.shear_xy_pa = 0.7e9;
  return p;
}

/// The bridges where the old keys' strings end, the bass bridge up to F#2.
inline void old_bridges(bdsm::BridgeLayoutSpec& bridges) noexcept {
  bridges.first_treble_note = 43;
  for (int k = 0; k < bdsm::kBoardKeys; ++k) {
    const bdsm::StringKeySpec key = old_piano_key(bdsm::kBoardLowestNote + k, 48000.0);
    bridges.key_length_m[k] = key.strings[0].length_m;
    bridges.key_strings[k] = key.unison;
  }
}

/// The board stand-in on that plate: 227 modes up to 1.5 kHz, 378.9 kg/s for those above.
[[nodiscard]] inline bdsm::BoardStandinSpec spruce_standin() noexcept {
  bdsm::BoardStandinSpec s = bdsm::default_board_standin();
  s.plate = spruce_plate();
  old_bridges(s.bridges);
  return s;
}

/// b1 [1/s] of the strings of a key at that time, linear in the note between eight keys.
[[nodiscard]] inline double old_b1(int midi_note) noexcept {
  constexpr struct {
    int note;
    double b1;
  } kKeys[] = {{21, 0.30}, {36, 0.35}, {48, 0.40}, {60, 0.50},
               {72, 0.70}, {84, 0.90}, {96, 1.20}, {108, 1.50}};
  int k = 0;
  while (k < 6 && kKeys[k + 1].note < midi_note) ++k;
  const double t = static_cast<double>(std::clamp(midi_note, 21, 108) - kKeys[k].note) /
                   static_cast<double>(kKeys[k + 1].note - kKeys[k].note);
  return kKeys[k].b1 + t * (kKeys[k + 1].b1 - kKeys[k].b1);
}

/// A key's strings with the loss they had with it: sigma_n = b1 + b2 omega_n^2, b2 1e-9 s.
inline void old_string_loss(bdsm::StringKeySpec& key) noexcept {
  for (bdsm::StringPhysics& s : key.strings) {
    s.loss_law = false;
    s.b1 = old_b1(key.midi_note);
    s.b2 = 1.0e-9;
  }
}

/// default_bridge_key with the old keys: their strings, with the loss they had, their hammers, and today's
/// board rules. The board is the caller's.
[[nodiscard]] inline bdsm::BridgeKeySpec old_bridge_key(int midi_note, double fs) noexcept {
  bdsm::BridgeKeySpec s = bdsm::default_bridge_key(midi_note, fs);
  const bdsm::StringKeySpec today = s.key;
  s.key = old_piano_key(midi_note, fs);
  s.key.polarization_detune_cents = today.polarization_detune_cents;
  s.key.hammer.horizontal_fraction = today.hammer.horizontal_fraction;
  return s;
}

/// The same with the loss of that time and the plain rule for the resistance above the board's modes. The
/// board is the caller's: spruce_standin's description.
[[nodiscard]] inline bdsm::BridgeKeySpec spruce_bridge_key(int midi_note, double fs) noexcept {
  bdsm::BridgeKeySpec s = old_bridge_key(midi_note, fs);
  s.high_band_rules = {};
  old_string_loss(s.key);
  return s;
}

}  // namespace bdsmtest
