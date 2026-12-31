#pragma once
// -- Engine / ParamSpec: an instrument's parameters as a table ----------------------------------------------
// OBJECT:    ParamSpec, one parameter an engine accepts by name: its stable ID, what a person reads, its
//            range, default and slider. A table is an array of them, one per instrument (piano_params.hpp),
//            the same for the engine, the plugin and the renders.
// INVARIANT: a table that valid_table() passes gives every parameter one meaning: IDs unique and in
//            snake_case, ranges finite and ordered with the default inside, at most 128 exposed to a host.
//            sanitize() returns a value in the entry's range for any float, NaN included.
// ENFORCED:  static: valid_table(), in a static_assert beside each table; test: test_engine.cpp's
//            "valid_table catches tables that would break host automation", "sanitize clamps, rounds
//            toggles and choices, takes NaN to the default and does not snap" and "B26 the BDSM Piano
//            parameter table is pinned" (the stability rules below, for that table).
// SEE:       piano_params.hpp (BDSM Piano's table); engine.hpp (Engine::set_param, when a value takes
//            effect); plugin/common/engine_processor.cpp (a table's entries as a host's parameters);
//            DESIGN.md, "Host automation"; ADR-0002 8.3, row B26 (the first list).
//
// A plugin's parameters live in three places at once. A host (the program that loads the plugin, such as
// Ableton Live) draws a slider for each and records its moves as automation; a saved project or preset holds
// a value for each; and the engine turns the value into physics. One table describes them for all three, as
// data, and the plugin adds none of its own.
//
// What a host stores is not the value but a normalized number n in [0, 1], the slider's place. The entry
// says what n means:
//
//   v = min + (max - min) n                    without a skew
//   v = min + (max - min) n^(1/s)              with one, s chosen so that n = 1/2 gives skew_centre
//
// (the plugin layer does this, with the NormalisableRange of its framework, JUCE). So an automation lane
// drawn today sounds the same next year only if the entry's range, step and skew are still what they are
// today. Hence the rules:
//
//   - an ID is never renamed, reused or removed once a build that exposes it is released;
//   - entries are never reordered; new ones are appended;
//   - an exposed entry keeps its kind, range, step and skew;
//   - `version` is the version of the plugin that first exposed the entry. JUCE takes it as the parameter's
//     version hint, and an Audio Unit's host needs the higher hint on what came later. 0 marks a reserved
//     ID: the engine takes it, but no host parameter exists yet; exposed later, it gets the next version.
//
// An entry that comes later is missing from every project that was saved before. Mostly such a project then
// gets the default, as a new one does. But where the default brings a sound that there was not, the old
// project has to go on without it: so an entry may name another value for that case (`absent`).
//
// Why float here, in an engine that computes in double. The values are the hosts' own, and JUCE's parameters
// are float; an instrument widens a value where it uses it.
//
// Not here: smoothing and timing (the engine applies a change at its sample; each instrument smooths what it
// must); the tables themselves; the modulation matrix of DESIGN.md.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>

#include "bdsm/config.hpp"

namespace bdsm::engine {

// ===========================================================================================================
// One entry
// ===========================================================================================================

/// Entries one table may hold, exposed and reserved: the size of an Engine's array of values.
inline constexpr int kMaxParams = 256;
/// Exposed entries one table may hold (DESIGN.md, "Host automation": at most 128 host parameters).
inline constexpr int kMaxHostParams = 128;

/// What kind of number a parameter is.
enum class ParamKind : std::uint8_t {
  continuous,  ///< any float in [min, max]
  toggle,      ///< 0 (off) or 1 (on)
  choice,      ///< an index into `choices`: 0, 1, 2, ...
};

/// One parameter. A plain, constant value: the tables are constexpr arrays, and their strings are literals
/// that live as long as the program.
struct ParamSpec {
  std::string_view id;    ///< stable string ID: lowercase snake_case, with a unit suffix if it has one
  std::string_view name;  ///< display name
  // unit and choices have default member initializers so that tables may omit them in
  // designated initializers (clang's -Wmissing-designated-field-initializers); id and name
  // have none, so every entry must give them.
  // NOLINTNEXTLINE(readability-redundant-member-init): makes the field optional (above)
  std::string_view unit = {};              ///< display unit ("dB", "m/s", "s"), or empty
  ParamKind kind = ParamKind::continuous;  ///< what kind of number it is
  float min = 0.0F;                        ///< its smallest value, in `unit` (0 for a toggle or a choice)
  float max = 1.0F;                        ///< its largest (1 for a toggle, the last index for a choice)
  float def = 0.0F;                        ///< its value until something sets it, in [min, max]
  float step = 0.0F;         ///< continuous: the host slider's interval (0: none); the engine takes any value
  float skew_centre = 0.0F;  ///< continuous: the value at the middle of a host slider (0: not skewed)
  int version = 1;           ///< the plugin version that first exposed it; 0: reserved, not exposed
  // NOLINTNEXTLINE(readability-redundant-member-init): makes the field optional (above)
  std::span<const std::string_view> choices = {};  ///< choice: labels, value = index
  /// It decides what the instrument is built from (the soundboard), so a change of it needs a new prepare():
  /// a front end saves it with the project like any other, doesn't offer it for automation, and prepares the
  /// instrument again when it has changed. Engine::set_param alone changes nothing that is heard.
  bool plan_time = false;
  /// Its value in a project that says nothing of it, since it was saved before there was this entry; none:
  /// `def`, as in a new project (when_absent()).
  std::optional<float> absent = std::nullopt;
};

// ===========================================================================================================
// Reading a table
// ===========================================================================================================

/// Whether an entry is a host parameter (and not only a reserved ID).
[[nodiscard]] constexpr bool exposed(const ParamSpec& p) noexcept { return p.version > 0; }

/// Its value in a project that says nothing of it (`absent`).
[[nodiscard]] constexpr float when_absent(const ParamSpec& p) noexcept { return p.absent.value_or(p.def); }

/// The value p takes for any float v: clamped to [min, max]; a toggle then 0 or 1, from 0.5 up 1; a choice
/// rounded to the nearest index, halves up. NaN gives the default. A continuous value is not snapped to
/// `step`: that is the grid of a host's slider, and a render may use the values between.
/// Real-time safe; Engine::set_param calls it on the audio thread, and the plugin on every value it loads.
[[nodiscard]] inline float sanitize(const ParamSpec& p, float v) noexcept BDSM_NONBLOCKING {
  if (std::isnan(v)) return p.def;
  if (v < p.min) v = p.min;
  if (v > p.max) v = p.max;
  switch (p.kind) {
    case ParamKind::continuous:
      return v;
    case ParamKind::toggle:
      return v >= 0.5F ? 1.0F : 0.0F;
    case ParamKind::choice:
      return std::floor(v + 0.5F);
  }
  return v;
}

/// The index of the entry with this ID, or -1. A linear search: a front end looks an ID up once and then
/// uses the index.
[[nodiscard]] constexpr int find_param(std::span<const ParamSpec> table, std::string_view id) noexcept {
  for (std::size_t i = 0; i < table.size(); ++i) {
    if (table[i].id == id) return static_cast<int>(i);
  }
  return -1;
}

// ===========================================================================================================
// Checking a table, at compile time
// ===========================================================================================================

namespace detail {
/// Whether x is finite: no NaN, no infinity (std::isfinite is not constexpr in C++20).
[[nodiscard]] constexpr bool finite(float x) noexcept {
  return x >= -std::numeric_limits<float>::max() && x <= std::numeric_limits<float>::max();
}
/// Whether an ID is lowercase snake_case: letters, digits and underscores, a letter first and no underscore
/// last. So it can also name an enumerator (piano_params.hpp) and a key in the plugin's saved state.
[[nodiscard]] constexpr bool snake_case(std::string_view id) noexcept {
  if (id.empty() || id.front() < 'a' || id.front() > 'z' || id.back() == '_') return false;
  for (const char c : id) {
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
  }
  return true;
}
}  // namespace detail

/// Whether a table is sound: it fits (kMaxParams entries, kMaxHostParams exposed); every ID is unique and
/// lowercase snake_case starting with a letter, every name is set and no version is below 0; every range is
/// finite and ordered and holds its default, and so the value for old projects; steps and skew centres are
/// usable (a centre strictly inside the range), and only a continuous entry has them; toggles and choices
/// have their fixed ranges, whole numbers for these two values and a label for every choice. Each built-in
/// table is checked by a static_assert, so a bad one does not compile.
[[nodiscard]] constexpr bool valid_table(std::span<const ParamSpec> table) noexcept {
  if (table.size() > static_cast<std::size_t>(kMaxParams)) return false;
  int exposed_count = 0;
  for (std::size_t i = 0; i < table.size(); ++i) {
    const ParamSpec& p = table[i];
    if (!detail::snake_case(p.id) || p.name.empty() || p.version < 0) return false;
    if (exposed(p)) ++exposed_count;
    if (!detail::finite(p.min) || !detail::finite(p.max) || !detail::finite(p.def)) return false;
    if (!(p.min < p.max) || p.def < p.min || p.def > p.max) return false;
    const float old = when_absent(p);
    if (!detail::finite(old) || old < p.min || old > p.max) return false;
    if (!detail::finite(p.step) || p.step < 0.0F || !detail::finite(p.skew_centre)) return false;
    // A skew maps the slider's middle to the centre: at an end of the range no exponent does that.
    if (p.skew_centre != 0.0F && !(p.skew_centre > p.min && p.skew_centre < p.max)) return false;
    if (p.kind != ParamKind::continuous && (p.step != 0.0F || p.skew_centre != 0.0F)) return false;
    // A toggle's or a choice's default must be one of its values: a whole number. So must the old projects'.
    for (const float x : {p.def, old})
      if (p.kind != ParamKind::continuous && x != static_cast<float>(static_cast<int>(x))) return false;
    if (p.kind == ParamKind::toggle && (p.min != 0.0F || p.max != 1.0F)) return false;
    if (p.kind == ParamKind::choice &&
        (p.min != 0.0F || p.choices.empty() || p.max != static_cast<float>(p.choices.size() - 1))) {
      return false;
    }
    for (std::size_t j = 0; j < i; ++j) {
      if (table[j].id == p.id) return false;
    }
  }
  return exposed_count <= kMaxHostParams;
}

}  // namespace bdsm::engine
