#pragma once
// -- Engine / BDSM Piano's parameters: the table, version 1 -------------------------------------------------
// OBJECT:    kParams, every parameter of the BDSM Piano plugin: those that a host sees and 6 IDs kept for
//            later; param, their places in it by name; the choices of the parameters that are menus.
// INVARIANT: the exposed entries never change (params.hpp's rules: a host's automation and a saved project
//            depend on every number here); the enum's order is the table's; the defaults are the control
//            layer's own (TouchCurve, ReleaseRamp, LiftCurve, SostenutoMode).
// ENFORCED:  static: the static_assert at the end (valid_table); test: test_engine.cpp's "B26 the BDSM Piano
//            parameter table is pinned" (the exposed entries' IDs, places, ranges, defaults, steps and
//            skews; of the reserved ones the IDs and places), test_plugin.cpp's "BDSM Piano: the host
//            parameters are the table's exposed entries, by stable ID", and test_piano_scene.py's
//            test_piano_defaults_are_the_control_layers_and_the_host_parameters, which reads the numbers
//            from the text of this file and of the control layer's.
// SEE:       params.hpp (what an entry's fields mean, and why an exposed one is fixed); curves.hpp and
//            control_spec.hpp (the touch, the damper's fall, the half-pedal and the sostenuto they set);
//            ADR-0002 8.3, row B26 (this list), and rows B3, B4, B11-B13 (the defaults).
//
// What a player may turn on the piano, in the units of the model: speeds in m/s, times in s, levels in dB,
// and factors (x) on something the instrument's own tables give per key.
//
//   entry                        what it sets
//   output_gain_db               the output's level, before the safety limiter
//   touch_gamma                  the touch curve's exponent: above 1 softer in the middle (TouchCurve::gamma)
//   hammer_speed_min_mps, _max_  the hammer's speed at velocity 0 and at 127 (TouchCurve)
//   damper_strength_scale        a factor on every damper's full strength
//   damper_ramp_max_s, _min_s    a damper's fall time at release velocity 0 and at 127 (ReleaseRamp's slow_s
//                                and fast_s: the longest time belongs to the slowest release)
//   half_pedal_bite, _width      where in the sustain pedal's travel the dampers rise (LiftCurve); a bite
//                                nearer to an end of the travel than half the width counts as that far away,
//                                so the dampers rest with the pedal up and are clear of the strings with it
//                                down
//   una_corda_felt_scale         the felt's stiffness where a shifted hammer strikes, over its usual one
//   sostenuto_mode               which dampers the sostenuto pedal catches (SostenutoMode)
//   case_noise_level_db          the level of the case's knocks: keys, hammers and pedals landing
//   high_band_level_db           the level of the simplified board's high band (a feedback delay network
//                                there, in place of modes)
//   sidechain_monitor            routes the sidechain input to the output, to hear that it arrives
//   soundboard                   what the strings stand on (Soundboard): the simplified board; the live one
//                                (ADR-0012), whose every mode up to 10 kHz is a computed board's; or, for
//                                playing live too, the full one with all of that board's modes up to 16 kHz
//                                (ADR-0021). A choice of what is built (ParamSpec::plan_time): the front end
//                                hands the boards' tables to GrandPiano (use_live_board(),
//                                use_full_board()) and prepares again
//   mic_<which>_level_db, _pan,  what a mixing desk has for each of the four movable microphones, the pairs a
//     _trim_ms, _mute            and b with a left and a right one (ADR-0007 6): its level, its place between
//                                the loudspeakers (-1 left, 1 right), how much later it is heard than its
//                                distance says, and whether it is heard at all. Where it stands and what it
//                                is belongs to the project, not to the host (mic_rig.hpp)
//   piano                        which piano it is (PianoModel): the grand of 211 cm, or the concert grand of
//                                274 cm. A choice of what is built, as the soundboard is: the front end
//                                tells GrandPiano (use_piano()), with the files of that piano's board
//   metal                        whether the strings on the full soundboard also pull along themselves, and
//                                stretch when they are struck hard (ADR-0009): the metal in the bass. It is
//                                in that board's table or not, so this is a choice of what is built, too;
//                                on the two other boards it changes nothing. A new project has it, one from
//                                before there was the choice has not (ParamSpec::absent)
//
// The reserved entries, version 0, hold IDs for parameters that change the strings and the board while they
// sound: tension, stiffness, the unisons' detuning, where the hammer strikes, the board's wood and the
// bridge segments' resistance. That needs the control-rate updates of the plan's Control milestone (M4 in
// DESIGN.md), which will set their ranges and expose them with version 2. Until then the ranges are
// placeholders and nothing uses the values.
//
// Two instruments take this table. The piano (grand_piano.hpp) applies every exposed entry; the three that
// say what is built, soundboard, piano and metal, by way of the front end. On the two computed boards
// high_band_level_db has nothing to move, because those have modes where the simplified one has the network.
// On the full one damper_strength_scale and una_corda_felt_scale are heard once the piano is built again. The
// microphones' entries have only something to move where there are movable microphones. The stub
// (stub_piano.hpp: a sine per key, for tests and to look at a host without the piano) applies output_gain_db
// and sidechain_monitor and stores the rest.

#include <array>
#include <cstdint>
#include <string_view>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/engine/params.hpp"

namespace bdsm::engine::piano {

// ===========================================================================================================
// The entries' places
// ===========================================================================================================

/// Indices into kParams, in the table's order (the overview says what each sets).
namespace param {
enum : int {
  output_gain_db,           ///< the output's level [dB]
  touch_gamma,              ///< the touch curve's exponent
  hammer_speed_min_mps,     ///< the hammer's speed at velocity 0 [m/s]
  hammer_speed_max_mps,     ///< the hammer's speed at velocity 127 [m/s]
  damper_strength_scale,    ///< a factor on the dampers' strength
  damper_ramp_min_s,        ///< a damper's fall time at release velocity 127 [s]
  damper_ramp_max_s,        ///< a damper's fall time at release velocity 0 [s]
  half_pedal_bite,          ///< the pedal position of half lift, in [0, 1]
  half_pedal_width,         ///< the span of positions over which the dampers rise
  una_corda_felt_scale,     ///< a factor on the felt's stiffness under the una corda pedal
  sostenuto_mode,           ///< an index into kSostenutoModes
  case_noise_level_db,      ///< the level of the case's knocks [dB]
  high_band_level_db,       ///< the level of the board's high band [dB]
  sidechain_monitor,        ///< whether the sidechain input is heard
  string_tension_scale,     ///< reserved: a factor on the strings' tension
  string_stiffness_scale,   ///< reserved: a factor on the strings' stiffness
  unison_detune_scale,      ///< reserved: a factor on the detuning within a key's strings
  strike_offset,            ///< reserved: how far the hammer's place on the string is moved
  board_material,           ///< reserved: the board's wood
  segment_resistance_kg_s,  ///< reserved: the resistance at each bridge segment [kg/s]
  soundboard,               ///< a Soundboard: what the piano is built on
  mic_a1_level_db,          ///< the first microphone's level [dB]; three more, then the same for the others
  mic_a1_pan,               ///< its place between the loudspeakers, -1 to 1
  mic_a1_trim_ms,           ///< how much later it is heard [ms]
  mic_a1_mute,              ///< whether it is not heard
  mic_a2_level_db,          ///< the second one's: the pair a's right microphone
  mic_a2_pan,               ///< -
  mic_a2_trim_ms,           ///< -
  mic_a2_mute,              ///< -
  mic_b1_level_db,          ///< the third one's: the pair b's left microphone
  mic_b1_pan,               ///< -
  mic_b1_trim_ms,           ///< -
  mic_b1_mute,              ///< -
  mic_b2_level_db,          ///< the fourth one's
  mic_b2_pan,               ///< -
  mic_b2_trim_ms,           ///< -
  mic_b2_mute,              ///< -
  piano,                    ///< a PianoModel: which piano it is
  metal,                    ///< whether the full board's strings have the metal in the bass
  count                     ///< how many there are
};
/// The entries that each microphone has, in this order from mic_a1_level_db on, microphone after microphone.
enum : int {
  mic_level_db,                                    ///< its level
  mic_pan,                                         ///< its pan
  mic_trim_ms,                                     ///< its trim
  mic_mute,                                        ///< its mute
  mic_entries,                                     ///< how many it has
  kMics = 4,                                       ///< microphones with entries
  mic_end = mic_a1_level_db + kMics * mic_entries  ///< the place behind the last one's last entry
};
static_assert(mic_end == mic_b2_mute + 1);
}  // namespace param

/// The plugin version that exposed the version-1 entries: their version hint (ParamSpec::version).
inline constexpr int kTableVersion = 1;
/// What the piano can stand on, by the values of `soundboard`, which projects have saved: a new one comes
/// behind the last.
enum class Soundboard : std::uint8_t {
  simplified,  ///< modes by a rule, and a network above them: what a new project has
  live,        ///< every mode of a computed board up to 10 kHz (ADR-0012)
  full         ///< and up to 16 kHz, in blocks of 32 samples (ADR-0021)
};
/// Their labels (ADR-0012 8, with its note of 28 December 2026).
inline constexpr std::array<std::string_view, 3> kSoundboards{"Simplified", "Live", "Full, live"};

/// The pianos' labels, by PianoModel's values, which projects have saved: by their length, from the keys to
/// the tail.
inline constexpr std::array<std::string_view, kPianoModels> kPianos{"Grand, 211 cm", "Grand, 274 cm"};

/// The labels of sostenuto_mode, by control_spec.hpp's SostenutoMode: "Mechanical" catches every damper that
/// is at least half lifted when the pedal goes down, whoever lifted it; "Keys down only" catches the dampers
/// of the keys that are down and no others.
inline constexpr std::array<std::string_view, 2> kSostenutoModes{"Mechanical", "Keys down only"};

// ===========================================================================================================
// The table
// ===========================================================================================================

/// BDSM Piano's parameters, in the enum's order. Two lines an entry, so that they read as a table.
// clang-format off
inline constexpr std::array<ParamSpec, param::count> kParams{{
  {.id = "output_gain_db", .name = "Output Gain", .unit = "dB",
   .min = -60.0F, .max = 12.0F, .def = 0.0F, .step = 0.1F},
  {.id = "touch_gamma", .name = "Touch Curve", .unit = "",
   .min = 0.25F, .max = 4.0F, .def = 1.0F, .skew_centre = 1.0F},
  {.id = "hammer_speed_min_mps", .name = "Hammer Speed Min", .unit = "m/s",
   .min = 0.1F, .max = 3.0F, .def = 0.5F},
  {.id = "hammer_speed_max_mps", .name = "Hammer Speed Max", .unit = "m/s",
   .min = 1.0F, .max = 12.0F, .def = 6.0F},
  {.id = "damper_strength_scale", .name = "Damper Strength", .unit = "x",
   .min = 0.0F, .max = 4.0F, .def = 1.0F, .skew_centre = 1.0F},
  {.id = "damper_ramp_min_s", .name = "Damper Ramp Min", .unit = "s",
   .min = 0.005F, .max = 0.5F, .def = 0.030F, .skew_centre = 0.05F},
  {.id = "damper_ramp_max_s", .name = "Damper Ramp Max", .unit = "s",
   .min = 0.01F, .max = 1.0F, .def = 0.100F, .skew_centre = 0.1F},
  {.id = "half_pedal_bite", .name = "Half-Pedal Bite", .unit = "",
   .min = 0.0F, .max = 1.0F, .def = 0.5F},
  {.id = "half_pedal_width", .name = "Half-Pedal Width", .unit = "",
   .min = 0.01F, .max = 1.0F, .def = 0.25F},
  {.id = "una_corda_felt_scale", .name = "Una Corda Felt", .unit = "x",
   .min = 0.1F, .max = 1.0F, .def = 0.6F},
  {.id = "sostenuto_mode", .name = "Sostenuto Mode", .unit = "", .kind = ParamKind::choice,
   .min = 0.0F, .max = 1.0F, .def = 0.0F, .choices = kSostenutoModes},
  {.id = "case_noise_level_db", .name = "Case Noise Level", .unit = "dB",
   .min = -60.0F, .max = 12.0F, .def = 0.0F, .step = 0.1F},
  {.id = "high_band_level_db", .name = "High Band Level", .unit = "dB",
   .min = -60.0F, .max = 12.0F, .def = 0.0F, .step = 0.1F},
  {.id = "sidechain_monitor", .name = "Sidechain Monitor", .unit = "", .kind = ParamKind::toggle,
   .min = 0.0F, .max = 1.0F, .def = 0.0F},
  // Reserved: not exposed, with placeholder ranges until the Control milestone (M4) sets them.
  {.id = "string_tension_scale", .name = "String Tension", .unit = "x",
   .min = 0.5F, .max = 1.5F, .def = 1.0F, .version = 0},
  {.id = "string_stiffness_scale", .name = "String Stiffness", .unit = "x",
   .min = 0.0F, .max = 4.0F, .def = 1.0F, .version = 0},
  {.id = "unison_detune_scale", .name = "Unison Detune", .unit = "x",
   .min = 0.0F, .max = 4.0F, .def = 1.0F, .version = 0},
  {.id = "strike_offset", .name = "Strike Offset", .unit = "",
   .min = -0.05F, .max = 0.05F, .def = 0.0F, .version = 0},
  {.id = "board_material", .name = "Board Material", .unit = "",
   .min = 0.0F, .max = 1.0F, .def = 0.0F, .version = 0},
  {.id = "segment_resistance_kg_s", .name = "Segment Resistance", .unit = "kg/s",
   .min = 0.0F, .max = 2000.0F, .def = 400.0F, .version = 0},
  // Version 2: what came after the first exposed table.
  {.id = "soundboard", .name = "Soundboard", .unit = "", .kind = ParamKind::choice,
   .min = 0.0F, .max = 2.0F, .def = 0.0F, .version = 2, .choices = kSoundboards, .plan_time = true},
  // Version 3: the movable microphones (ADR-0007). The pair b stands farther away and 4 dB lower.
  {.id = "mic_a1_level_db", .name = "Mic A Left Level", .unit = "dB",
   .min = -60.0F, .max = 24.0F, .def = 0.0F, .step = 0.1F, .version = 3},
  {.id = "mic_a1_pan", .name = "Mic A Left Pan", .unit = "",
   .min = -1.0F, .max = 1.0F, .def = -1.0F, .version = 3},
  {.id = "mic_a1_trim_ms", .name = "Mic A Left Trim", .unit = "ms",
   .min = -10.0F, .max = 10.0F, .def = 0.0F, .step = 0.01F, .version = 3},
  {.id = "mic_a1_mute", .name = "Mic A Left Mute", .unit = "", .kind = ParamKind::toggle,
   .min = 0.0F, .max = 1.0F, .def = 0.0F, .version = 3},
  {.id = "mic_a2_level_db", .name = "Mic A Right Level", .unit = "dB",
   .min = -60.0F, .max = 24.0F, .def = 0.0F, .step = 0.1F, .version = 3},
  {.id = "mic_a2_pan", .name = "Mic A Right Pan", .unit = "",
   .min = -1.0F, .max = 1.0F, .def = 1.0F, .version = 3},
  {.id = "mic_a2_trim_ms", .name = "Mic A Right Trim", .unit = "ms",
   .min = -10.0F, .max = 10.0F, .def = 0.0F, .step = 0.01F, .version = 3},
  {.id = "mic_a2_mute", .name = "Mic A Right Mute", .unit = "", .kind = ParamKind::toggle,
   .min = 0.0F, .max = 1.0F, .def = 0.0F, .version = 3},
  {.id = "mic_b1_level_db", .name = "Mic B Left Level", .unit = "dB",
   .min = -60.0F, .max = 24.0F, .def = -4.0F, .step = 0.1F, .version = 3},
  {.id = "mic_b1_pan", .name = "Mic B Left Pan", .unit = "",
   .min = -1.0F, .max = 1.0F, .def = -1.0F, .version = 3},
  {.id = "mic_b1_trim_ms", .name = "Mic B Left Trim", .unit = "ms",
   .min = -10.0F, .max = 10.0F, .def = 0.0F, .step = 0.01F, .version = 3},
  {.id = "mic_b1_mute", .name = "Mic B Left Mute", .unit = "", .kind = ParamKind::toggle,
   .min = 0.0F, .max = 1.0F, .def = 0.0F, .version = 3},
  {.id = "mic_b2_level_db", .name = "Mic B Right Level", .unit = "dB",
   .min = -60.0F, .max = 24.0F, .def = -4.0F, .step = 0.1F, .version = 3},
  {.id = "mic_b2_pan", .name = "Mic B Right Pan", .unit = "",
   .min = -1.0F, .max = 1.0F, .def = 1.0F, .version = 3},
  {.id = "mic_b2_trim_ms", .name = "Mic B Right Trim", .unit = "ms",
   .min = -10.0F, .max = 10.0F, .def = 0.0F, .step = 0.01F, .version = 3},
  {.id = "mic_b2_mute", .name = "Mic B Right Mute", .unit = "", .kind = ParamKind::toggle,
   .min = 0.0F, .max = 1.0F, .def = 0.0F, .version = 3},
  // Version 4: the second piano.
  {.id = "piano", .name = "Piano", .unit = "", .kind = ParamKind::choice,
   .min = 0.0F, .max = 1.0F, .def = 0.0F, .version = 4, .choices = kPianos, .plan_time = true},
  // Version 5: the metal in the bass. A project from before it goes on without.
  {.id = "metal", .name = "Metal in the Bass", .unit = "", .kind = ParamKind::toggle,
   .min = 0.0F, .max = 1.0F, .def = 1.0F, .version = 5, .plan_time = true, .absent = 0.0F},
}};
// clang-format on

static_assert(valid_table(kParams), "every ID unique and snake_case, every default in range");

}  // namespace bdsm::engine::piano
