#pragma once
// -- Tests / Spruce fixture: the board and the strings as they were until 2026-12-23 ------------------------
// OBJECT:    the data of the default piano before ADR-0012's question 6 was answered: the board stand-in with
//            a plate of plain spruce (227 modes up to 1.5 kHz, where today's stiffer one has 81), the smooth
//            plate's own resistance above them (today's piano has three times that), and strings with the own
//            loss they had then, b1 0.30 per second at A0 to 1.50 at C8.
// INVARIANT: every other value is the default's, so a case on this data differs from one on the default
//            piano in the plate's three moduli, the resistance's factor and the strings' own loss, and in
//            nothing else (the hammers strike where they do today).
// ENFORCED:  structural: each function starts from the default and sets those numbers; test:
//            test_board_standin.cpp's "the spruce fixture is the board that ADR-0002's tables were made on".
// SEE:       ADR-0012, question 6 and Appendix D (why the data changed); orthotropic_plate.hpp and
//            piano_tables.cpp (today's values); ADR-0002 4 and 5 (the numbers computed with the old ones).
//
// Some cases show a mechanism at the keys where it happens to occur: a board mode within a hertz of a
// string's fundamental, or two motions of one string so alike that either may be the slower. Which keys
// those are hangs on the data, and so does every number that ADR-0002 computed. Such a case carries its data
// along, and holds when the instrument's placeholders are replaced by better ones. What is asked of the
// instrument itself is asked on the defaults.

#include <algorithm>

#include "pm/assemblies/board_standin.hpp"
#include "pm/assemblies/bridge_key.hpp"
#include "pm/assemblies/string_key.hpp"

namespace pmtest {

/// The plate of plain spruce: 11, 0.8 and 0.7 GPa along the grain, across it and in shear.
[[nodiscard]] inline pm::OrthotropicPlateSpec spruce_plate() noexcept {
  pm::OrthotropicPlateSpec p;
  p.youngs_x_pa = 11.0e9;
  p.youngs_y_pa = 0.8e9;
  p.shear_xy_pa = 0.7e9;
  return p;
}

/// The board stand-in on that plate: 227 modes up to 1.5 kHz, 378.9 kg/s for those above.
[[nodiscard]] inline pm::BoardStandinSpec spruce_standin() noexcept {
  pm::BoardStandinSpec s = pm::default_board_standin();
  s.plate = spruce_plate();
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
inline void old_string_loss(pm::StringKeySpec& key) noexcept {
  for (pm::StringPhysics& s : key.strings) {
    s.loss_law = false;
    s.b1 = old_b1(key.midi_note);
    s.b2 = 1.0e-9;
  }
}

/// default_bridge_key with those strings and the plain rule for the resistance above the board's modes. The
/// board is the caller's: spruce_standin's description.
[[nodiscard]] inline pm::BridgeKeySpec spruce_bridge_key(int midi_note, double fs) noexcept {
  pm::BridgeKeySpec s = pm::default_bridge_key(midi_note, fs);
  s.high_band_rules.resistance_scale = 1.0;
  old_string_loss(s.key);
  return s;
}

}  // namespace pmtest
