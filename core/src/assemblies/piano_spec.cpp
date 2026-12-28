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
// Overview. A specification is a piano on paper: 88 keys, their dampers, the board, the case, the output. The
// functions here write the default one from the engine's tables (default_piano_spec), change it in ways that
// have to touch several fields at once (set_unison, set_board_keys, set_highest_damped_note), and say what no
// piano can be (invalid_field). Those checks need neither the board nor the sample type, so they are no
// template; Piano::invalid_field goes on from there.

#include "bdsm/assemblies/piano_spec.hpp"

#include <algorithm>
#include <cmath>

#include "bdsm/assemblies/live_blocks.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/assemblies/unison_table.hpp"
#include "bdsm/rt/job.hpp"

namespace bdsm {

// ===========================================================================================================
// The default piano
// ===========================================================================================================

/// Key by key: the key of the tables, its strings made a little unlike each other, its damper, its sub-steps.
PianoSpec default_piano_spec(double fs, PianoModel model) noexcept {
  PianoSpec spec;
  spec.fs = fs;
  spec.model = model;
  for (int i = 0; i < PianoSpec::kKeys; ++i) {
    const int note = PianoSpec::kLowestNote + i;
    StringKeySpec& key = spec.keys[i].key;
    // The key a BridgeKey plays alone, so that the two can be compared: no polarization detune, the hammer's
    // tilt +0.05 (ADR-0002 4.3).
    key = default_bridge_key(note, fs, -1, model).key;
    set_unison(spec.keys[i], key.unison);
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
    const int substeps = substep_count(note, fs, kSubstepDefaultTolDb, kSubstepTableKMax, model);
    key.substeps = substeps >= 2 ? substeps : 0;
  }
  spec.board = default_board_standin(model);  // its bridges are the same table's
  spec.high_band_rules = standin_high_band_rules();
  spec.case_spec.fs = fs;
  return spec;
}

// ===========================================================================================================
// Changes that touch several fields at once
// ===========================================================================================================

/// The offsets come from the unison table's row for the note, one column for three strings and one for two.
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

/// Copies what the bridges need from every key that is there.
void set_board_keys(PianoSpec& spec) noexcept {
  for (int i = 0; i < PianoSpec::kKeys; ++i) {
    if (!spec.keys[i].present) continue;
    spec.board.bridges.key_length_m[i] = spec.keys[i].key.strings[0].length_m;
    spec.board.bridges.key_strings[i] = spec.keys[i].key.unison;
  }
}

namespace {

/// Makes a damper's felt end before the shortest string of its key does, or it would be no port of the
/// string. The tables' felts fit the default piano's strings (F6's 34 mm have 35 mm of room around the felt's
/// place); a key may have a shorter one, and the felt lies on all of them.
void fit_felt(DamperKeySpec& damper, const StringKeySpec& key) noexcept {
  double shortest_m = key.strings[0].length_m;
  for (int j = 1; j < std::min(key.unison, StringKeySpec::kMaxUnison); ++j)
    shortest_m = std::fmin(shortest_m, key.strings[j].length_m);
  // From the string's end to as far beyond the felt's middle.
  const double room_m = 2.0 * damper.position * shortest_m;
  if (!(damper.width_m < room_m)) damper.width_m = 0.9 * room_m;
}

}  // namespace

/// First the control layer's map, which says which key lifts which damper, then the keys' own dampers.
void set_highest_damped_note(PianoSpec& spec, int note) noexcept {
  const ControlSpec map =
      piano_control_spec(PianoSpec::kLowestNote, PianoSpec::kLowestNote + PianoSpec::kKeys - 1, note);
  spec.control.num_dampers = map.num_dampers;
  for (int d = 0; d < map.num_dampers; ++d) spec.control.damper_key[d] = map.damper_key[d];

  for (int i = 0; i < PianoSpec::kKeys; ++i) {
    DamperKeySpec& damper = spec.keys[i].key.damper;
    if (!damper.has_damper) damper = default_piano_damper(PianoSpec::kLowestNote + i, spec.model);
    damper.has_damper = PianoSpec::kLowestNote + i <= note;
    if (damper.has_damper) fit_felt(damper, spec.keys[i].key);
  }
}

// ===========================================================================================================
// What no piano can be
// ===========================================================================================================
// Each function below checks one part and returns the name of the first field that is wrong, or nullptr.
// `key` takes the index of the key where the field is one of a key's. Bounds are written !(x > lo && x <=
// hi), so that a NaN fails them.

namespace {

/// The control layer, and the dampers that it lifts. `lifted` takes for every key whether some damper of the
/// control layer is that key's.
const char* invalid_control(const PianoSpec& spec, bool (&lifted)[PianoSpec::kKeys], int& key) noexcept {
  const ControlSpec& control = spec.control;
  if (invalid_field(control, spec.fs) != nullptr) return "control";
  // Every MIDI note the control layer lets through must be a key of the 88.
  if (control.lowest_note < PianoSpec::kLowestNote ||
      control.highest_note >= PianoSpec::kLowestNote + PianoSpec::kKeys)
    return "control";
  for (int d = 0; d < control.num_dampers; ++d) {
    const int note = control.damper_key[d];
    if (note < 0) return "control";  // a damper no key lifts: a piano has none
    const int i = note - PianoSpec::kLowestNote;
    lifted[i] = true;
    if (spec.keys[i].present && !spec.keys[i].key.damper.has_damper) {
      key = i;
      return "dampers";
    }
  }
  return nullptr;
}

/// One key that is present.
const char* invalid_key(const PianoSpec& spec, int i, bool lifted) noexcept {
  const PianoKeySpec& key = spec.keys[i];
  if (key.key.fs != spec.fs) return "fs";
  if (key.key.midi_note != PianoSpec::kLowestNote + i) return "midi_note";
  if (key.key.damper.has_damper && !lifted) return "dampers";  // it would stay on the strings for ever
  for (const double gap_m : key.hammer_gap_m)
    if (!(gap_m >= 0.0 && gap_m <= PianoKeySpec::kMaxHammerGapM)) return "hammer_gap_m";
  return nullptr;
}

/// The instrument's own numbers: dampers and pedals, the network, the levels.
const char* invalid_instrument(const PianoSpec& spec) noexcept {
  const auto strength_ok = [](double c) { return c >= 0.0 && c <= PianoSpec::kMaxDamperStrength; };
  if (!strength_ok(spec.damper_strength)) return "damper_strength";
  if (!strength_ok(spec.own_partials_strength)) return "own_partials_strength";
  if (!(spec.una_corda_felt_scale > 0.0 && spec.una_corda_felt_scale <= 1.0)) return "una_corda_felt_scale";
  if (spec.fdn && !spec.high_band) return "fdn";  // nothing would drive it
  if (!(spec.pedal_travel_m >= 0.0 && spec.pedal_travel_m <= 1.0)) return "pedal_travel_m";
  if (!(spec.pedal_max_speed_mps > 0.0 && spec.pedal_max_speed_mps <= CaseNoiseSpec::kMaxSpeedMps))
    return "pedal_max_speed_mps";
  const auto gain_ok = [](double gain) { return gain >= 0.0 && gain <= StringKeySpec::kMaxOutputGain; };
  if (!gain_ok(spec.case_gain)) return "case_gain";
  if (!gain_ok(spec.mic_gain_per_pa)) return "mic_gain_per_pa";
  if (!gain_ok(spec.output_gain)) return "output_gain";
  return nullptr;
}

/// How it is computed: the threads that share it, and when it may rest.
const char* invalid_running(const PianoSpec& spec) noexcept {
  if (spec.max_participants < 0 || spec.max_participants > rt::JobPlan::kMaxParticipants)
    return "max_participants";
  if (!spec.board_ranges.valid()) return "board_ranges";
  if (spec.board_participants < 0 || spec.board_participants > rt::JobPlan::kMaxParticipants)
    return "board_participants";
  if (spec.board_ahead < 0 || spec.board_ahead > LiveBlocks::kMostAhead) return "board_ahead";
  // Threads of the board's own compute it blocks ahead. With no block ahead they would have nothing to do.
  if (spec.board_ahead == 0 && spec.board_participants > 1) return "board_ahead";
  if (!(std::isfinite(spec.sleep_bound_dbfs) && spec.sleep_bound_dbfs <= 0.0)) return "sleep_bound_dbfs";
  if (!(spec.sleep_hold_s >= PianoSpec::kMinSleepHoldS && spec.sleep_hold_s <= PianoSpec::kMaxSleepHoldS))
    return "sleep_hold_s";
  return nullptr;
}

/// All of it, in the order of the overview's parts: the first field that is wrong.
const char* first_invalid(const PianoSpec& spec, int& key) noexcept {
  if (!(spec.fs > 0.0 && spec.fs <= StringKeySpec::kMaxFsHz)) return "fs";
  if (static_cast<int>(spec.model) >= kPianoModels) return "model";  // no piano: there is no table for it
  bool lifted[PianoSpec::kKeys] = {};
  if (const char* field = invalid_control(spec, lifted, key)) return field;
  bool any_key = false;
  for (int i = 0; i < PianoSpec::kKeys; ++i) {
    if (!spec.keys[i].present) continue;
    any_key = true;
    if (const char* field = invalid_key(spec, i, lifted[i])) {
      key = i;
      return field;
    }
  }
  if (!any_key) return "keys";
  if (const char* field = invalid_instrument(spec)) return field;
  return invalid_running(spec);
}

}  // namespace

/// Asks part by part, and hands on the key's index only if the caller wants it.
const char* invalid_field(const PianoSpec& spec, int* key) noexcept {
  int wrong_key = -1;
  const char* field = first_invalid(spec, wrong_key);
  if (key != nullptr) *key = wrong_key;
  return field;
}

}  // namespace bdsm
