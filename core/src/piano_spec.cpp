// -- Assemblies / Piano spec (implementation): the placeholder grand, and what no piano can be --------------
// OBJECT:    piano_spec.hpp's functions: default_piano_spec, set_unison, set_board_keys,
//            set_highest_damped_note and invalid_field.
// INVARIANT: key i of the default is default_bridge_key's key of note 21 + i with default_piano_damper's
//            damper and substep_count's sub-steps, value for value, but for the order of a triple's detunes;
//            invalid_field accepts it; nothing here allocates.
// ENFORCED:  test: test_piano.cpp's "the default piano is a valid spec with the tables' keys" and "the piano
//            refuses what it cannot build, naming the field and the key".
// SEE:       piano_spec.hpp (the fields and their meaning); piano_tables.hpp (the strings and hammers),
//            dampers.hpp (the felts), substep_table.hpp (which keys take sub-steps), board_standin.hpp (the
//            board): the tables these defaults come from.
//
// The checks here are those that need neither the board nor the sample type, so they are not a template.
// Bounds are written !(x > lo && x <= hi), so that a NaN fails them.

#include "pm/assemblies/piano_spec.hpp"

#include <cmath>

#include "pm/assemblies/substep_table.hpp"

namespace pm {

PianoSpec default_piano_spec(double fs) noexcept {
  PianoSpec s;
  s.fs = fs;
  for (int i = 0; i < PianoSpec::kKeys; ++i) {
    const int note = PianoSpec::kLowestNote + i;
    StringKeySpec& key = s.keys[i].key;
    // The key a BridgeKey plays alone, so that the two can be compared: no polarization detune, the hammer's
    // tilt +0.05 (ADR-0002 4.3).
    key = default_bridge_key(note, fs).key;
    set_unison(s.keys[i], key.unison);
    key.damper = default_piano_damper(note);
    // One contact step per sample where the table finds that accurate enough: such a key stays at the host
    // rate (0), it is not sub-stepped by 1.
    const int substeps = substep_count(note, fs);
    key.substeps = substeps >= 2 ? substeps : 0;
  }
  s.board = default_board_standin();  // its key lengths are the same table's
  s.case_spec.fs = fs;
  return s;
}

void set_unison(PianoKeySpec& key, int unison) noexcept {
  key.key.unison = unison;
  // The strings' table detunes by a cent (piano_tables.cpp) and lists a triple's centre string first; here
  // strings count from the left (una corda misses string 0), so the centre one is string 1.
  key.key.detune_cents[0] = unison == 3 ? 1.0 : 0.0;
  key.key.detune_cents[1] = unison == 2 ? 1.0 : 0.0;
  key.key.detune_cents[2] = unison == 3 ? -1.0 : 0.0;
}

void set_board_keys(PianoSpec& spec) noexcept {
  for (int i = 0; i < PianoSpec::kKeys; ++i) {
    if (!spec.keys[i].present) continue;
    spec.board.bridges.key_length_m[i] = spec.keys[i].key.strings[0].length_m;
    spec.board.bridges.key_strings[i] = spec.keys[i].key.unison;
  }
}

void set_highest_damped_note(PianoSpec& spec, int note) noexcept {
  const ControlSpec map =
      piano_control_spec(PianoSpec::kLowestNote, PianoSpec::kLowestNote + PianoSpec::kKeys - 1, note);
  spec.control.num_dampers = map.num_dampers;
  for (int d = 0; d < map.num_dampers; ++d) spec.control.damper_key[d] = map.damper_key[d];
  for (int i = 0; i < PianoSpec::kKeys; ++i) {
    DamperKeySpec& damper = spec.keys[i].key.damper;
    if (!damper.has_damper) damper = default_piano_damper(PianoSpec::kLowestNote + i);
    damper.has_damper = PianoSpec::kLowestNote + i <= note;
    // The felt must end before the string does, or it is no port of the string. The table's 15 mm fit down
    // to B7's 54 mm string; C8's 52 mm leave 14.6 mm around the felt's place.
    const double room_m = 2.0 * damper.position * spec.keys[i].key.strings[0].length_m;
    if (damper.has_damper && !(damper.width_m < room_m)) damper.width_m = 0.9 * room_m;
  }
}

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
  if (!(spec.damper_strength >= 0.0 && spec.damper_strength <= PianoSpec::kMaxDamperStrength))
    return "damper_strength";
  if (!(spec.una_corda_felt_scale > 0.0 && spec.una_corda_felt_scale <= 1.0)) return "una_corda_felt_scale";
  if (spec.fdn && !spec.high_band) return "fdn";  // nothing would drive it
  if (!(spec.pedal_travel_m >= 0.0 && spec.pedal_travel_m <= 1.0)) return "pedal_travel_m";
  if (!(spec.pedal_max_speed_mps > 0.0 && spec.pedal_max_speed_mps <= CaseNoiseSpec::kMaxSpeedMps))
    return "pedal_max_speed_mps";
  const auto gain_ok = [](double g) { return g >= 0.0 && g <= StringKeySpec::kMaxOutputGain; };
  if (!gain_ok(spec.case_gain)) return "case_gain";
  if (!gain_ok(spec.mic_gain_per_pa)) return "mic_gain_per_pa";
  if (!gain_ok(spec.output_gain)) return "output_gain";
  if (!(std::isfinite(spec.sleep_bound_dbfs) && spec.sleep_bound_dbfs <= 0.0)) return "sleep_bound_dbfs";
  if (!(spec.sleep_hold_s >= PianoSpec::kMinSleepHoldS && spec.sleep_hold_s <= PianoSpec::kMaxSleepHoldS))
    return "sleep_hold_s";
  return nullptr;
}

}  // namespace pm
