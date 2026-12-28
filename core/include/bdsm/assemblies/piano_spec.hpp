#pragma once
// -- Assemblies / Piano spec: everything the piano builder is told about the instrument ---------------------
// OBJECT:    the description of one whole piano as plain data: PianoKeySpec, a key (its strings, hammer,
//            damper, sub-steps, and how much farther each of its strings hangs from the hammer);
//            PianoSpec, the 88 keys with the board, the high band and its FDN, the case, the pedals and
//            the output gains; default_piano_spec, the placeholder concert grand; and invalid_field, what
//            the builder refuses.
// INVARIANT: a spec is values only (no pointer into anything, so a copy is another piano); what
//            invalid_field accepts, Piano::init builds, given memory; key i is MIDI note 21 + i.
// ENFORCED:  test: test_piano.cpp's "the default piano is a valid spec with the tables' keys", "the piano
//            refuses what it cannot build, naming the field and the key"; the values themselves are
//            placeholders and no test calls them right.
// SEE:       piano.hpp (the builder that reads it); piano_strings.hpp (the strings' data made from it);
//            ADR-0002 4.3, 6.7, 8.3 (B1 to B25) and its question 3 (where these choices were made);
//            tools/bdsmtools/render/piano_scene.py (the same description as a scene's JSON).
//
// What a piano is made of here. A key is what StringKeySpec already describes (string_key.hpp): one to
// three unison strings with their detunes, a hammer with its felt, a damper, and the number of sub-steps
// its hammer contact takes per sample. The piano adds three facts per key. Where on the bridge it lands
// (segment; by default where the board says the note belongs). Whether it is there at all (present: tests
// build pianos of a few keys). And how its hammer meets its strings (hammer_gap_m).
//
// Why each string has a hammer gap of its own. A hammer's face is never perfectly parallel to its three
// strings, so it reaches one some tens of microseconds before the next. The gap of string i, h_i >= 0, is how
// much farther [m] string i hangs from the hammer's face than a string of gap 0: at hammer speed v it is met
// h_i / v later, 50 us for 0.1 mm at 2 m/s. Two strings struck a time dt apart start a partial of frequency f
// out of step by 2 pi f dt, so that sin(pi f dt) of it goes into their difference, the motion that does not
// move the bridge and therefore rings on as the aftersound: at 50 us -28 dB of a partial at 262 Hz, -16 dB at
// 1 kHz and -7 dB at 3 kHz. The default is 0 everywhere: every string at once.
//
// Which strings the una corda pedal leaves out. The pedal shifts the action to the right, so a hammer misses
// its leftmost string. The unison index counts from the left, so that is string 0: a triple sounds on strings
// 1 and 2, a pair on string 1, a single string stays. The felt that then meets the strings is softer
// (una_corda_felt_scale, on the felt's force at 1 mm). A key's strings, detunes and hammer gaps are listed in
// the same order.
//
// Why the strings of a unison are uneven. Each key's two or three strings lie a little apart in pitch, some
// 1.4 cents from the lowest to the highest, and differ a little in stiffness, every key in its own way
// (unison_table.hpp). With the same offsets on every key all partials of all notes would beat together, which
// sounds like a flanger. A key by itself (StringKey, BridgeKey) keeps piano_tables.hpp's plain 0, +1 and -1.
//
// Units are SI, gains are linear factors, and levels in decibels stay outside (the scene and the host's
// parameters have them). Every number a listener would call the piano's character is a placeholder until it
// is calibrated against recordings (DESIGN.md's milestone 10).
//
// Not here: the strings' modes and weights (piano_strings.hpp); how a spec is built into an instrument
// (piano.hpp); the ranges a host may move live (engine/piano_params.hpp).

#include <cstddef>

#include "bdsm/assemblies/assembly_process.hpp"
#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/case_noise.hpp"
#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/high_band_tail.hpp"
#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/assemblies/unison_table.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/resonators/fdn_tail.hpp"

namespace bdsm {

/// The output's gain from pressure at a mic to digital full scale [1/Pa] (PianoSpec::mic_gain_per_pa's
/// default): 1 Pa is -20 dBFS. The loudest playing stays below the safety limiter, which bends samples above
/// -1 dBFS: the densest test file (t19_dense.mid: 20 notes a second and ten-note chords, all fortissimo with
/// the pedal down) peaks at 7.15 Pa at the default mics, -2.9 dBFS; one fortissimo C4 peaks at 1.59 Pa,
/// -16.0 dBFS (measured 2026-12-24).
inline constexpr double kPianoMicGainPerPa = 0.10;

/// One key of the piano (the overview). A value type; plan time.
struct PianoKeySpec {
  /// The largest hammer_gap_m [m]: more than any regulated action leaves between a hammer and its strings.
  static constexpr double kMaxHammerGapM = 5.0e-3;

  /// The key's strings (physics, unison, detunes), hammer, sub-steps and damper. Its fs must be the piano's,
  /// its midi_note the key's own. Without effect here, though each must still be valid (StringKey's checks):
  /// its lumped board, horizontal_admittance_factor, attach_to_board (true for a sub-stepped key),
  /// output_gain (the piano has one board and one output), max_participants and its hammer's v_min_mps and
  /// v_max_mps (the piano's touch curve is control.params.touch). Its pickup_position is read where
  /// PianoSpec::pickups asks for pickups.
  StringKeySpec key;
  /// How much farther [m] unison string i hangs from the hammer's face than a string of gap 0, in
  /// [0, kMaxHammerGapM]. Only differences between the strings a throw strikes matter: the throw starts from
  /// where the hammer nearly touches the nearest of them.
  double hammer_gap_m[StringKeySpec::kMaxUnison] = {};
  /// The bridge segment its strings land on; -1: the board's own for the note. On a full board only -1: there
  /// each string has a place of its own.
  int segment = -1;
  /// False leaves the key out: no strings, no hammer; its notes are ignored. For tests and quick listening.
  bool present = true;
};

/// A whole piano (the overview): what Piano::init builds. A value type of 47 KB; plan time.
struct PianoSpec {
  static constexpr int kKeys = kBoardKeys;              ///< 88: A0 (MIDI 21) to C8 (108)
  static constexpr int kLowestNote = kBoardLowestNote;  ///< key 0's MIDI note
  /// The largest damper_strength: past it a damper is no longer a felt (the host parameter stops at 4).
  static constexpr double kMaxDamperStrength = 1.0e3;
  /// The shortest sleep_hold_s [s]: what the filter before the network held at one look has died away by the
  /// next (piano_sleep.hpp, "The filter between them": 300 dB in 10 ms).
  static constexpr double kMinSleepHoldS = 0.01;
  /// The longest [s]: a minute, more than anyone waits for silence.
  static constexpr double kMaxSleepHoldS = 60.0;

  double fs = 48000.0;  ///< the sample rate [Hz], every key's too
  /// The piano whose tables the keys are from. A tuning looks up there how many small steps a key's strike
  /// takes with its strings tuned away (piano_tuning.hpp).
  PianoModel model = PianoModel::grand_211;
  PianoKeySpec keys[kKeys];  ///< key i is MIDI note kLowestNote + i
  /// A pickup port on every string (StringKeySpec::pickup_position): the string's velocity where a test
  /// asks for it. Off: a string then has its hammer's and its damper's ports only, about a quarter less work.
  bool pickups = false;

  // -- Dampers and pedals -----------------------------------------------------------------------------------
  double damper_strength = 1.0;       ///< multiplies every damper's coefficient c at rest on its strings
  double una_corda_felt_scale = 0.6;  ///< the shifted hammer's felt force at 1 mm over the normal one's
  /// MIDI to key throws, releases and pedals: the touch curve, the release ramp, which key lifts which
  /// damper, the pedals' controllers. Damper d of it is the damper of key control.damper_key[d].
  ControlSpec control = piano_control_spec();

  // -- The board and what lies above its modes --------------------------------------------------------------
  BoardStandinSpec board;         ///< the soundboard's stand-in, its bridges and the virtual mics
  bool high_band = true;          ///< the board's loading above its modes (ADR-0002 section 5)
  HighBandRules high_band_rules;  ///< how they are sized (default_piano_spec: standin_high_band_rules)
  bool fdn = true;                ///< the feedback delay network they drive (needs high_band)
  FdnTailParams fdn_params = bridge_key_fdn_defaults();  ///< its lines, spreads and seed
  HighBandCalibration fdn_calibration;  ///< its level at the mics; level_scale is the mix level

  // -- The case and the action's noises ---------------------------------------------------------------------
  bool case_noise = true;  ///< the case bank and the impacts into it
  /// The case's modes and felts. The builder sets its fs, its mics (the board's) and its
  /// output_scale_fs_per_pa (from the gains below), so those fields are not read.
  CaseNoiseSpec case_spec;
  bool key_bottoming = true;  ///< a key landing on its punching at every throw
  /// A caught hammer landing on the action's rail. Host-rate keys only: a sub-stepped key's hammer is caught
  /// with its energy discarded, until its return into the case has been derived (ADR-0002 6.8).
  bool hammer_return = true;
  bool pedal_lyre = true;  ///< a pedal landing on its stops
  /// A pedal's landing speed is its position's rate times pedal_travel_m, at most pedal_max_speed_mps (a
  /// pedal that jumps from one end to the other between two control messages has no rate of its own).
  double pedal_travel_m = 0.02;
  double pedal_max_speed_mps = 0.15;  ///< see pedal_travel_m [m/s]
  double case_gain = 1.0;             ///< the case's pressure in the mix, a linear factor

  // -- The output -------------------------------------------------------------------------------------------
  double mic_gain_per_pa = kPianoMicGainPerPa;  ///< full scale per pascal at the mics [1/Pa]
  double output_gain = 1.0;                     ///< on top of it: the player's output level, linear

  // -- The job path -----------------------------------------------------------------------------------------
  /// The most threads that may share the piano's samples (Piano::bind_executor), 0 to
  /// rt::JobPlan::kMaxParticipants. 0, the default: none; the piano steps on the thread that calls it and
  /// keeps no memory for jobs. It changes no bit of the output, only who computes it.
  int max_participants = 0;
  /// How many pieces the board's passes are cut into for them (assembly_process.hpp). 1 and 1: whole. In
  /// blocks the board goes along with the bridge, on one thread, whatever stands here.
  BoardRanges board_ranges;
  /// The strings go in blocks of 16 samples wherever this piano can (ADR-0017; piano.hpp, "In blocks"): much
  /// less work, and a sound that differs in the last digits only. It cannot on a full board that is no live
  /// one, nor below 44.1 kHz; it then goes sample by sample, as Piano::blocks_ready() tells. Off: always
  /// sample by sample, the form that the accuracy gate holds blocks against. Blocks take some 21 MB.
  bool blocks = true;
  /// With blocks: a string whose damper rests on it goes by the partials that it has together with the felt
  /// (ADR-0017, question 2; resonators/own_partials.hpp), for a third of the work and the same sound. It asks
  /// for some 33 MB more, and half a second when the piano is built. Off: its damper is computed, to compare
  /// the two.
  bool own_partials = true;
  /// The strength of the dampers that they are made for, a factor as Piano::set_damper_strength() takes it.
  /// 1 is the strength described here; whoever is going to turn the dampers before the first note says so in
  /// this number, since under any other strength the damper is computed.
  double own_partials_strength = 1.0;
  /// On a live board in blocks: how many blocks of four samples ahead of the strings the passes over its
  /// modes are made, 0 to 2. It is part of the output's last digits. On one thread 0 is the least work; a
  /// group of threads for them needs 1 or 2 (live_ahead.hpp, "How far ahead").
  int board_ahead = 0;
  /// ... and the most threads that such a group may have, the caller among them, 0 to
  /// rt::JobPlan::kMaxParticipants (Piano::bind_board_executor). 0, the default, and 1: the caller makes each
  /// pass when it is needed. It changes no bit of the output, only who computes it.
  int board_participants = 0;

  // -- Sleep ------------------------------------------------------------------------------------------------
  /// The piano goes to rest, and stops stepping, once nothing it still holds can be heard any more, however
  /// that may move (piano_sleep.hpp; piano.hpp, "Sleep"). Off: it steps for ever, to compare the two.
  bool sleep = true;
  /// What cannot be heard: a channel that stays at or below this level from now on [dB re full scale].
  double sleep_bound_dbfs = -110.0;
  /// And for how long that must have been so [s], in whole control ticks (kMinSleepHoldS to kMaxSleepHoldS).
  double sleep_hold_s = 0.05;
};

/// A piano of the engine's tables at sample rate fs: every key from default_bridge_key (strings, unison,
/// hammer and its tilt) with set_unison's detunes and each string's own stiffness (unison_row), its damper
/// from default_piano_damper, its sub-steps from that piano's selection table (substep_count: 0 where one
/// contact step per sample is accurate enough); the board stand-in with its bridges from the keys' string
/// lengths; everything else as the fields above default. Plan time.
[[nodiscard]] PianoSpec default_piano_spec(double fs, PianoModel model = PianoModel::grand_211) noexcept;

/// Give key `key` `unison` strings (1 to StringKeySpec::kMaxUnison; another count is left to invalid_field)
/// and the detunes that its note has for so many (unison_row), from left to right: 0 for one string, one
/// above and one as far below the pitch for two, three with a mean of 0. Setting the count alone would keep
/// some of the detunes of another: the one string left of three would be off the pitch.
///
/// `detuning_cents` is the player's control over how wide the unisons are: the distance of the outermost two
/// of three strings, on average over the keys. It scales the table's offsets; at 0 the strings of a key have
/// one pitch (their first partials: the stiffness stays each string's own). Call set_board_keys after it, as
/// after any change of a key's strings. Plan time.
void set_unison(PianoKeySpec& key, int unison, double detuning_cents = kUnisonDetuningCents) noexcept;

/// Give the board's bridges the keys' speaking lengths and string counts (BridgeLayoutSpec::key_length_m and
/// key_strings), which place each key's landing point: call it after changing a key's strings. A key left out
/// keeps the length it has. Plan time.
void set_board_keys(PianoSpec& spec) noexcept;

/// Give the keys up to MIDI note `note` a damper each (default_piano_damper's, narrowed where a key has a
/// string too short for its felt) and take the others' away, in the keys and in the control layer's map
/// alike. A note below the keyboard leaves no damper. Everything else of spec.control stays. Plan time.
void set_highest_damped_note(PianoSpec& spec, int note) noexcept;

/// The first field of spec that has no meaning whatever the board, as a short name ("fs", "model", "keys",
/// "midi_note", "hammer_gap_m", "damper_strength", "own_partials_strength", "una_corda_felt_scale",
/// "control", "dampers", "fdn", "pedal_travel_m", "pedal_max_speed_mps", "case_gain", "mic_gain_per_pa",
/// "output_gain", "max_participants", "board_ranges", "board_participants", "board_ahead",
/// "sleep_bound_dbfs", "sleep_hold_s"), or null; `key` (nullable) takes the key's index where the field is
/// one of a key's, else -1. "model": a number that is no PianoModel. "dampers": a key whose damper no entry
/// of control.damper_key names, or an entry naming a key present without a damper. What depends on the board
/// or the sample type (a key's strings and hammer, its segment, the high band, the case) is
/// Piano::invalid_field's to refuse, which asks this first. Plan time.
[[nodiscard]] const char* invalid_field(const PianoSpec& spec, int* key = nullptr) noexcept;

}  // namespace bdsm
