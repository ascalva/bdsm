// -- Assemblies / Piano spec (implementation): the default grand, and what no piano can be ------------------
// OBJECT:    piano_spec.hpp's functions: default_piano_spec, set_unison, set_board_keys,
//            set_highest_damped_note and invalid_field.
// INVARIANT: key i of the default is default_bridge_key's key of note 21 + i with default_piano_damper's
//            damper and substep_count's sub-steps, value for value, but for its unison: the strings' offsets
//            and stiffness are unison_row's, each string tuned to the first partial it has there;
//            invalid_field accepts it; nothing here allocates.
// ENFORCED:  test: test_piano.cpp's "the default piano is a valid spec with the tables' keys" and "the piano
//            refuses what it cannot build, naming the field and the key".
// SEE:       piano_spec.hpp (the fields and their meaning); piano_tables.hpp (the strings and hammers),
//            unison_table.hpp (how the strings of a key differ), dampers.hpp (the felts), substep_table.hpp
//            (which keys take sub-steps), board_standin.hpp (the board): the tables these defaults come from.
//
// The checks here are those that need neither the board nor the sample type, so they are not a template.
// Bounds are written !(x > lo && x <= hi), so that a NaN fails them.

#include "bdsm/assemblies/piano_spec.hpp"

#include <algorithm>
#include <cmath>

#include "bdsm/assemblies/live_blocks.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/assemblies/unison_table.hpp"
#include "bdsm/rt/job.hpp"

namespace bdsm {

// ===========================================================================================================
// The default piano, and what is changed in a piano as a whole
// ===========================================================================================================

/// Key by key from the tables, each string of a key a wire of its own; then the board, its high band and the
/// case. The fields' own defaults are the rest.
PianoSpec default_piano_spec(double fs, PianoModel model) noexcept {
  PianoSpec s;
  s.fs = fs;
  for (int i = 0; i < PianoSpec::kKeys; ++i) {
    const int note = PianoSpec::kLowestNote + i;
    StringKeySpec& key = s.keys[i].key;
    // The key a BridgeKey plays alone, so that the two can be compared: no polarization detune, the hammer's
    // tilt +0.05 (ADR-0002 4.3).
    key = default_bridge_key(note, fs, -1, model).key;
    set_unison(s.keys[i], key.unison);
    // No two wires are quite alike. The tuner brings each to its pitch whatever its steel is, so a stiffer
    // one is a little slacker: its first partial stays where the table has it, and the upper ones lie higher.
    for (int j = 0; j < StringKeySpec::kMaxUnison; ++j) {
      StringPhysics& wire = key.strings[j];
      const double f1_hz = string_mode_freq(wire, 1);
      wire.youngs_pa *= 1.0 + unison_row(note).stiffness[j];
      wire.tension_n = string_tension_for_f1(wire, f1_hz);
    }
    key.damper = default_piano_damper(note, model);
    // One contact step per sample where the table finds that accurate enough: such a key stays at the host
    // rate (0), it is not sub-stepped by 1.
    const int substeps = substep_count(note, fs);
    key.substeps = substeps >= 2 ? substeps : 0;
  }
  s.board = default_board_standin(model);  // its bridges are the same table's
  s.high_band_rules = standin_high_band_rules();
  s.case_spec.fs = fs;
  return s;
}

/// The note's row of the table, all its offsets stretched alike. Strings that the key doesn't have get 0.
void set_unison(PianoKeySpec& key, int unison, double detuning_cents) noexcept {
  const UnisonRow& row = unison_row(key.key.midi_note);
  const double scale = detuning_cents / kUnisonDetuningCents;  // 1 at the default, so the table's own digits
  key.key.unison = unison;
  for (int j = 0; j < StringKeySpec::kMaxUnison; ++j)
    key.key.detune_cents[j] = unison == 3 ? scale * row.triple_cents[j] : 0.0;
  if (unison == 2) {
    key.key.detune_cents[0] = scale * row.pair_cents;
    key.key.detune_cents[1] = -scale * row.pair_cents;
  }
}

/// A key's strings are equally long as far as the bridge is concerned, so the first one speaks for them.
void set_board_keys(PianoSpec& spec) noexcept {
  for (int i = 0; i < PianoSpec::kKeys; ++i) {
    if (!spec.keys[i].present) continue;
    spec.board.bridges.key_length_m[i] = spec.keys[i].key.strings[0].length_m;
    spec.board.bridges.key_strings[i] = spec.keys[i].key.unison;
  }
}

/// The control layer's map comes whole from its own maker, for a keyboard that is damped up to `note`; then
/// each key gets the felt of its note, or loses it.
void set_highest_damped_note(PianoSpec& spec, int note) noexcept {
  const ControlSpec map =
      piano_control_spec(PianoSpec::kLowestNote, PianoSpec::kLowestNote + PianoSpec::kKeys - 1, note);
  spec.control.num_dampers = map.num_dampers;
  for (int d = 0; d < map.num_dampers; ++d) spec.control.damper_key[d] = map.damper_key[d];
  for (int i = 0; i < PianoSpec::kKeys; ++i) {
    DamperKeySpec& damper = spec.keys[i].key.damper;
    if (!damper.has_damper) damper = default_piano_damper(PianoSpec::kLowestNote + i);
    damper.has_damper = PianoSpec::kLowestNote + i <= note;
    // The felt must end before the string does, or it is no port of the string. The table's fit the default
    // piano's strings (F6's 34 mm have 35 mm of room around the felt's place); a key may have a shorter one,
    // and the felt lies on all of them, so the shortest decides.
    const StringKeySpec& key = spec.keys[i].key;
    double shortest_m = key.strings[0].length_m;
    for (int j = 1; j < std::min(key.unison, StringKeySpec::kMaxUnison); ++j)
      shortest_m = std::fmin(shortest_m, key.strings[j].length_m);
    const double room_m = 2.0 * damper.position * shortest_m;
    if (damper.has_damper && !(damper.width_m < room_m)) damper.width_m = 0.9 * room_m;
  }
}

// ===========================================================================================================
// What no piano can be
// ===========================================================================================================

/// In five parts, of which each may count on what those before it have found right: the control layer's notes
/// are known to be keys before the dampers are looked up by them.
const char* invalid_field(const PianoSpec& spec, int* key) noexcept {
  if (key != nullptr) *key = -1;
  if (!(spec.fs > 0.0 && spec.fs <= StringKeySpec::kMaxFsHz)) return "fs";
  if (invalid_field(spec.control, spec.fs) != nullptr) return "control";
  // Every MIDI note the control layer lets through must be a key of the 88.
  if (spec.control.lowest_note < PianoSpec::kLowestNote ||
      spec.control.highest_note >= PianoSpec::kLowestNote + PianoSpec::kKeys)
    return "control";

  // 1. Which keys some damper of the control layer lifts.
  bool lifted[PianoSpec::kKeys] = {};
  for (int d = 0; d < spec.control.num_dampers; ++d) {
    const int note = spec.control.damper_key[d];
    if (note < 0) return "control";  // a damper no key lifts: a piano has none
    const int i = note - PianoSpec::kLowestNote;
    lifted[i] = true;
    if (spec.keys[i].present && !spec.keys[i].key.damper.has_damper) {
      if (key != nullptr) *key = i;
      return "dampers";
    }
  }

  // 2. The keys.
  int present = 0;
  for (int i = 0; i < PianoSpec::kKeys; ++i) {
    const PianoKeySpec& k = spec.keys[i];
    if (!k.present) continue;
    ++present;
    if (key != nullptr) *key = i;
    if (k.key.fs != spec.fs) return "fs";
    if (k.key.midi_note != PianoSpec::kLowestNote + i) return "midi_note";
    if (k.key.damper.has_damper && !lifted[i]) return "dampers";  // it would stay on the strings for ever
    for (const double h : k.hammer_gap_m)
      if (!(h >= 0.0 && h <= PianoKeySpec::kMaxHammerGapM)) return "hammer_gap_m";
    if (key != nullptr) *key = -1;
  }
  if (present == 0) return "keys";

  // 3. The instrument's own numbers.
  const auto strength_ok = [](double c) { return c >= 0.0 && c <= PianoSpec::kMaxDamperStrength; };
  if (!strength_ok(spec.damper_strength)) return "damper_strength";
  if (!strength_ok(spec.own_partials_strength)) return "own_partials_strength";
  if (!(spec.una_corda_felt_scale > 0.0 && spec.una_corda_felt_scale <= 1.0)) return "una_corda_felt_scale";
  if (spec.fdn && !spec.high_band) return "fdn";  // nothing would drive it
  if (!(spec.pedal_travel_m >= 0.0 && spec.pedal_travel_m <= 1.0)) return "pedal_travel_m";
  if (!(spec.pedal_max_speed_mps > 0.0 && spec.pedal_max_speed_mps <= CaseNoiseSpec::kMaxSpeedMps))
    return "pedal_max_speed_mps";
  const auto gain_ok = [](double g) { return g >= 0.0 && g <= StringKeySpec::kMaxOutputGain; };
  if (!gain_ok(spec.case_gain)) return "case_gain";
  if (!gain_ok(spec.mic_gain_per_pa)) return "mic_gain_per_pa";
  if (!gain_ok(spec.output_gain)) return "output_gain";

  // 4. The threads.
  if (spec.max_participants < 0 || spec.max_participants > rt::JobPlan::kMaxParticipants)
    return "max_participants";
  if (!spec.board_ranges.valid()) return "board_ranges";
  if (spec.board_participants < 0 || spec.board_participants > rt::JobPlan::kMaxParticipants)
    return "board_participants";
  if (spec.board_ahead < 0 || spec.board_ahead > LiveBlocks::kMostAhead ||
      (spec.board_ahead == 0 && spec.board_participants > 1))  // the group would have nothing to do
    return "board_ahead";

  // 5. The sleep.
  if (!(std::isfinite(spec.sleep_bound_dbfs) && spec.sleep_bound_dbfs <= 0.0)) return "sleep_bound_dbfs";
  if (!(spec.sleep_hold_s >= PianoSpec::kMinSleepHoldS && spec.sleep_hold_s <= PianoSpec::kMaxSleepHoldS))
    return "sleep_hold_s";
  return nullptr;
}

}  // namespace bdsm
