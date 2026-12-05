// pm/engine parameter tables: valid_table, sanitize and the pinned PM Piano table (spec map B26).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <random>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "pm/config.hpp"
#include "pm/engine/params.hpp"
#include "pm/engine/piano_params.hpp"

namespace {

using pm::engine::ParamKind;
using pm::engine::ParamSpec;
namespace pp = pm::engine::piano::param;

}  // namespace
TEST_CASE("valid_table catches tables that would break host automation", "[engine][B26]") {
  using pm::engine::valid_table;
  static constexpr std::array<std::string_view, 2> two{"A", "B"};
  constexpr ParamSpec ok{.id = "level_db", .name = "Level", .min = -10.0F, .max = 10.0F};
  STATIC_REQUIRE(valid_table(std::array{ok}));
  const auto with = [](ParamSpec p) { return valid_table(std::array{p}); };
  STATIC_REQUIRE_FALSE(valid_table(std::array{ok, ok}));  // duplicate ID
  CHECK_FALSE(with({.id = "Level_db", .name = "Level"}));
  CHECK_FALSE(with({.id = "2nd", .name = "Second"}));
  CHECK_FALSE(with({.id = "level_", .name = "Level"}));
  CHECK_FALSE(with({.id = "level-db", .name = "Level"}));
  CHECK_FALSE(with({.id = "", .name = "Level"}));
  CHECK_FALSE(with({.id = "level", .name = ""}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .min = 1.0F, .max = 1.0F, .def = 1.0F}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .min = 0.0F, .max = 1.0F, .def = 2.0F}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .max = std::numeric_limits<float>::infinity()}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .max = std::numeric_limits<float>::quiet_NaN()}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .step = -0.1F}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .skew_centre = 1.0F}));  // not inside (0, 1)
  CHECK(with({.id = "level", .name = "Level", .skew_centre = 0.2F}));
  CHECK_FALSE(with({.id = "level", .name = "Level", .version = -1}));
  CHECK_FALSE(with({.id = "on", .name = "On", .kind = ParamKind::toggle, .max = 2.0F}));
  CHECK_FALSE(with({.id = "on", .name = "On", .kind = ParamKind::toggle, .def = 0.5F}));
  CHECK_FALSE(with({.id = "on", .name = "On", .kind = ParamKind::toggle, .step = 1.0F}));
  CHECK(with({.id = "on", .name = "On", .kind = ParamKind::toggle, .def = 1.0F}));
  CHECK(with({.id = "mode", .name = "Mode", .kind = ParamKind::choice, .choices = two}));
  CHECK_FALSE(with({.id = "mode", .name = "Mode", .kind = ParamKind::choice, .max = 2.0F, .choices = two}));
  CHECK_FALSE(with({.id = "mode", .name = "Mode", .kind = ParamKind::choice}));
  // At most kMaxHostParams exposed, kMaxParams in all.
  static std::array<std::array<char, 8>, pm::engine::kMaxParams + 1> ids{};
  std::vector<ParamSpec> many;
  for (std::size_t i = 0; i < ids.size(); ++i) {
    ids[i] = {'p', static_cast<char>('a' + i / 26 % 26), static_cast<char>('a' + i % 26), '\0'};
    many.push_back({.id = std::string_view(ids[i].data(), 3), .name = "P"});
  }
  const auto exposed_first = [&](std::size_t n, std::size_t exposed) {
    std::vector<ParamSpec> t(many.begin(), many.begin() + static_cast<std::ptrdiff_t>(n));
    for (std::size_t i = exposed; i < n; ++i) t[i].version = 0;
    return valid_table(t);
  };
  CHECK(exposed_first(pm::engine::kMaxHostParams, pm::engine::kMaxHostParams));
  CHECK_FALSE(exposed_first(pm::engine::kMaxHostParams + 1, pm::engine::kMaxHostParams + 1));
  CHECK(exposed_first(pm::engine::kMaxParams, pm::engine::kMaxHostParams));
  CHECK_FALSE(exposed_first(pm::engine::kMaxParams + 1, pm::engine::kMaxHostParams));
}

TEST_CASE("B26 the PM Piano parameter table is pinned", "[engine][B26]") {
  // Host automation and saved projects refer to these IDs and store normalized values, which
  // kind, range, skew and step define. Renaming, reordering or re-ranging an exposed entry
  // breaks users' projects: change this list only by appending (params.hpp).
  struct Pin {
    int index;
    std::string_view id;
    int version;
    ParamKind kind;
    float min, max, def, step, skew_centre;
  };
  using K = ParamKind;
  const std::array<Pin, 14> exposed{{
      {pp::output_gain_db, "output_gain_db", 1, K::continuous, -60.0F, 12.0F, 0.0F, 0.1F, 0.0F},
      {pp::touch_gamma, "touch_gamma", 1, K::continuous, 0.25F, 4.0F, 1.0F, 0.0F, 1.0F},
      {pp::hammer_speed_min_mps, "hammer_speed_min_mps", 1, K::continuous, 0.1F, 3.0F, 0.5F, 0.0F, 0.0F},
      {pp::hammer_speed_max_mps, "hammer_speed_max_mps", 1, K::continuous, 1.0F, 12.0F, 6.0F, 0.0F, 0.0F},
      {pp::damper_strength_scale, "damper_strength_scale", 1, K::continuous, 0.0F, 4.0F, 1.0F, 0.0F, 1.0F},
      {pp::damper_ramp_min_s, "damper_ramp_min_s", 1, K::continuous, 0.005F, 0.5F, 0.030F, 0.0F, 0.05F},
      {pp::damper_ramp_max_s, "damper_ramp_max_s", 1, K::continuous, 0.01F, 1.0F, 0.100F, 0.0F, 0.1F},
      {pp::half_pedal_bite, "half_pedal_bite", 1, K::continuous, 0.0F, 1.0F, 0.5F, 0.0F, 0.0F},
      {pp::half_pedal_width, "half_pedal_width", 1, K::continuous, 0.01F, 1.0F, 0.25F, 0.0F, 0.0F},
      {pp::una_corda_felt_scale, "una_corda_felt_scale", 1, K::continuous, 0.1F, 1.0F, 0.6F, 0.0F, 0.0F},
      {pp::sostenuto_mode, "sostenuto_mode", 1, K::choice, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F},
      {pp::case_noise_level_db, "case_noise_level_db", 1, K::continuous, -60.0F, 12.0F, 0.0F, 0.1F, 0.0F},
      {pp::high_band_level_db, "high_band_level_db", 1, K::continuous, -60.0F, 12.0F, 0.0F, 0.1F, 0.0F},
      {pp::sidechain_monitor, "sidechain_monitor", 1, K::toggle, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F},
  }};
  // Reserved for M4: only the IDs and their places are fixed so far; M4 sets the ranges and
  // exposes them with version 2.
  const std::array<Pin, 6> reserved{{
      {pp::string_tension_scale, "string_tension_scale", 0, K::continuous, 0, 0, 0, 0, 0},
      {pp::string_stiffness_scale, "string_stiffness_scale", 0, K::continuous, 0, 0, 0, 0, 0},
      {pp::unison_detune_scale, "unison_detune_scale", 0, K::continuous, 0, 0, 0, 0, 0},
      {pp::strike_offset, "strike_offset", 0, K::continuous, 0, 0, 0, 0, 0},
      {pp::board_material, "board_material", 0, K::continuous, 0, 0, 0, 0, 0},
      {pp::segment_resistance_kg_s, "segment_resistance_kg_s", 0, K::continuous, 0, 0, 0, 0, 0},
  }};
  const auto& table = pm::engine::piano::kParams;
  REQUIRE(table.size() == exposed.size() + reserved.size());
  REQUIRE(static_cast<std::size_t>(pp::count) == table.size());
  for (std::size_t i = 0; i < exposed.size(); ++i) {
    const Pin& want = exposed[i];
    const ParamSpec& p = table[i];
    INFO(want.id);
    CHECK(want.index == static_cast<int>(i));
    CHECK(p.id == want.id);
    CHECK(p.version == want.version);
    CHECK(p.kind == want.kind);
    CHECK(p.min == want.min);
    CHECK(p.max == want.max);
    CHECK(p.def == want.def);
    CHECK(p.step == want.step);
    CHECK(p.skew_centre == want.skew_centre);
    CHECK(pm::engine::exposed(p));
    CHECK(pm::engine::sanitize(p, p.def) == p.def);
    CHECK(pm::engine::sanitize(p, p.min) == p.min);
    CHECK(pm::engine::sanitize(p, p.max) == p.max);
  }
  for (std::size_t i = 0; i < reserved.size(); ++i) {
    const Pin& want = reserved[i];
    const ParamSpec& p = table[exposed.size() + i];
    INFO(want.id);
    CHECK(want.index == static_cast<int>(exposed.size() + i));
    CHECK(p.id == want.id);
    CHECK(p.version == 0);
    CHECK_FALSE(pm::engine::exposed(p));
    CHECK(pm::engine::sanitize(p, p.def) == p.def);
  }
  CHECK(pm::engine::piano::kTableVersion == 1);
  REQUIRE(table[pp::sostenuto_mode].choices.size() == 2);
  CHECK(table[pp::sostenuto_mode].choices[0] == "Mechanical");
  CHECK(table[pp::sostenuto_mode].choices[1] == "Keys down only");
  STATIC_REQUIRE(pm::engine::valid_table(pm::engine::piano::kParams));
}

TEST_CASE("sanitize clamps, rounds toggles and choices, takes NaN to the default and does not snap",
          "[engine][B26]") {
  using pm::engine::sanitize;
  const auto& table = pm::engine::piano::kParams;
  constexpr float inf = std::numeric_limits<float>::infinity();
  constexpr float nan = std::numeric_limits<float>::quiet_NaN();
  const ParamSpec& gain = table[pp::output_gain_db];
  CHECK(sanitize(gain, -6.04F) == -6.04F);  // continuous values are not snapped to the step
  CHECK(sanitize(gain, 100.0F) == 12.0F);
  CHECK(sanitize(gain, -1.0e9F) == -60.0F);
  CHECK(sanitize(gain, inf) == 12.0F);
  CHECK(sanitize(gain, -inf) == -60.0F);
  CHECK(sanitize(gain, nan) == 0.0F);
  const ParamSpec& monitor = table[pp::sidechain_monitor];
  CHECK(sanitize(monitor, 0.7F) == 1.0F);
  CHECK(sanitize(monitor, 0.5F) == 1.0F);
  CHECK(sanitize(monitor, 0.2F) == 0.0F);
  CHECK(sanitize(monitor, -3.0F) == 0.0F);
  const ParamSpec& sostenuto = table[pp::sostenuto_mode];
  CHECK(sanitize(sostenuto, 0.6F) == 1.0F);
  CHECK(sanitize(sostenuto, 0.4F) == 0.0F);
  CHECK(sanitize(sostenuto, 9.0F) == 1.0F);
  CHECK(sanitize(sostenuto, nan) == 0.0F);
  const ParamSpec& resistance = table[pp::segment_resistance_kg_s];  // reserved entries alike
  CHECK(sanitize(resistance, 500.0F) == 500.0F);
  CHECK(sanitize(resistance, -1.0F) == 0.0F);
}
