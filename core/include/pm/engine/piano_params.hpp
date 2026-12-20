#pragma once
// PM Piano parameter table, version 1 (spec map B26).
//
// The exposed entries are what M3 can apply without M4's Tier-B machinery. The reserved
// entries hold their IDs for M4, which exposes them with version 2 and fixes their ranges
// first: until then their ranges are placeholders and nothing sets them.
//
// The stub engine (stub_piano.hpp) applies output_gain_db and sidechain_monitor and stores the
// rest. Ranges and defaults follow the spec map's proposals (B3, B4, B11-B13, B22); the
// defaults equal the control layer's (m3/control: TouchCurve, ReleaseRamp, LiftCurve).
//
// Never rename, reorder or remove an entry (params.hpp); tests/cpp/test_engine.cpp pins them.

#include <array>
#include <string_view>

#include "pm/engine/params.hpp"

namespace pm::engine::piano {

/// Indices into kParams.
namespace param {
enum : int {
  output_gain_db,
  touch_gamma,
  hammer_speed_min_mps,
  hammer_speed_max_mps,
  damper_strength_scale,
  damper_ramp_min_s,
  damper_ramp_max_s,
  half_pedal_bite,
  half_pedal_width,
  una_corda_felt_scale,
  sostenuto_mode,
  case_noise_level_db,
  high_band_level_db,
  sidechain_monitor,
  // reserved for M4 (version 0)
  string_tension_scale,
  string_stiffness_scale,
  unison_detune_scale,
  strike_offset,
  board_material,
  segment_resistance_kg_s,
  count
};
}  // namespace param

/// The plugin version that exposed the version-1 entries (the host-parameter version hint).
inline constexpr int kTableVersion = 1;

/// Sostenuto (B13): "mechanical" catches every damper lifted by at least half at the CC66
/// rising edge; "keys down only" follows DESIGN.md literally.
inline constexpr std::array<std::string_view, 2> kSostenutoModes{"Mechanical", "Keys down only"};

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
  // Reserved: not exposed, placeholder ranges (M4 sets them).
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
}};
// clang-format on

static_assert(valid_table(kParams), "every ID unique and snake_case, every default in range");

}  // namespace pm::engine::piano
