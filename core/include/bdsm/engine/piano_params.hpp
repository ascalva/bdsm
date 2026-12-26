#pragma once
// -- Engine / BDSM Piano's parameters: the table, version 1 -------------------------------------------------
// OBJECT:    kParams, every parameter of the BDSM Piano plugin: 14 that a host sees and 6 IDs kept for later;
//            param, their places in it by name; the choices of the one parameter that is a menu.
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
//   soundboard                   what the strings stand on: the simplified board, or the live one
//                                (ADR-0012), whose every mode up to 10 kHz is the computed board's. A choice
//                                of what is built (ParamSpec::plan_time): the front end hands the live
//                                board's table to GrandPiano::use_live_board() and prepares again
//
// The reserved entries, version 0, hold IDs for parameters that change the strings and the board while they
// sound: tension, stiffness, the unisons' detuning, where the hammer strikes, the board's wood and the
// bridge segments' resistance. That needs the control-rate updates of the plan's Control milestone (M4 in
// DESIGN.md), which will set their ranges and expose them with version 2. Until then the ranges are
// placeholders and nothing uses the values.
//
// Two instruments take this table. The piano (grand_piano.hpp) applies every exposed entry; on the live board
// high_band_level_db has nothing to move, because that board has modes where the simplified one has the
// network. The stub (stub_piano.hpp: a sine per key, for tests and to look at a host without the piano)
// applies output_gain_db and sidechain_monitor and stores the rest.

#include <array>
#include <string_view>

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
  soundboard,               ///< an index into kSoundboards: what the piano is built on
  count                     ///< how many there are
};
}  // namespace param

/// The plugin version that exposed the version-1 entries: their version hint (ParamSpec::version).
inline constexpr int kTableVersion = 1;
/// The labels of soundboard (ADR-0012 8). A new project has the first.
inline constexpr std::array<std::string_view, 2> kSoundboards{"Simplified", "Live"};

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
   .min = 0.0F, .max = 1.0F, .def = 0.0F, .version = 2, .choices = kSoundboards, .plan_time = true},
}};
// clang-format on

static_assert(valid_table(kParams), "every ID unique and snake_case, every default in range");

}  // namespace bdsm::engine::piano
