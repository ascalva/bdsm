#pragma once
// Parameter tables: the engine-side description of every parameter an engine accepts by ID.
//
// A table is data: each entry has a stable string ID (the key for host automation, plugin state
// and renders), a display name and unit, a range and a default. The plugin layer turns the
// exposed entries into host parameters (JUCE ParameterID{id, version}) and never adds its own.
//
// Stability rules (spec map B26):
//   - an ID is never renamed, reused or removed once a build that exposes it is released;
//   - entries are never reordered; new ones are appended;
//   - an exposed entry keeps its kind, range, step and skew: host automation and saved
//     projects store normalized values, which these define;
//   - `version` is the host-parameter version hint: the plugin version that first exposed the
//     entry. 0 marks a reserved ID: the engine accepts it, but no host parameter exists yet.
//     A reserved entry exposed later gets the next version (AU hosts need the higher hint).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>

#include "pm/config.hpp"

namespace pm::engine {

/// Entries one table may hold, exposed and reserved.
inline constexpr int kMaxParams = 256;
/// Exposed entries one table may hold (DESIGN.md, "Host automation": at most 128 host parameters).
inline constexpr int kMaxHostParams = 128;

enum class ParamKind : std::uint8_t {
  continuous,  ///< a float in [min, max]
  toggle,      ///< 0 or 1
  choice,      ///< an index into `choices`
};

struct ParamSpec {
  std::string_view id;    ///< stable string ID: lowercase snake_case, with a unit suffix if it has one
  std::string_view name;  ///< display name
  // unit and choices have default member initializers so that tables may omit them in
  // designated initializers (clang's -Wmissing-designated-field-initializers); id and name
  // have none, so every entry must give them.
  // NOLINTNEXTLINE(readability-redundant-member-init): makes the field optional (above)
  std::string_view unit = {};  ///< display unit ("dB", "m/s", "s"), or empty
  ParamKind kind = ParamKind::continuous;
  float min = 0.0F;
  float max = 1.0F;
  float def = 0.0F;
  float step = 0.0F;         ///< continuous: the host slider's interval (0: none); the engine takes any value
  float skew_centre = 0.0F;  ///< continuous: > 0 puts this value at the middle of a host slider
  int version = 1;           ///< host-parameter version hint; 0 = reserved (not exposed)
  // NOLINTNEXTLINE(readability-redundant-member-init): makes the field optional (above)
  std::span<const std::string_view> choices = {};  ///< choice: labels, value = index
};

[[nodiscard]] constexpr bool exposed(const ParamSpec& p) noexcept { return p.version > 0; }

/// The value p takes for v: clamped to [min, max], toggles to 0 or 1 at 0.5, choices rounded to
/// an index. NaN gives the default. Continuous values are not snapped to `step`.
[[nodiscard]] inline float sanitize(const ParamSpec& p, float v) noexcept PM_NONBLOCKING {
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

/// Index of the entry with this ID, or -1.
[[nodiscard]] constexpr int find_param(std::span<const ParamSpec> table, std::string_view id) noexcept {
  for (std::size_t i = 0; i < table.size(); ++i) {
    if (table[i].id == id) return static_cast<int>(i);
  }
  return -1;
}

namespace detail {
[[nodiscard]] constexpr bool finite(float x) noexcept {
  return x >= -std::numeric_limits<float>::max() && x <= std::numeric_limits<float>::max();
}
[[nodiscard]] constexpr bool snake_case(std::string_view id) noexcept {
  if (id.empty() || id.front() < 'a' || id.front() > 'z' || id.back() == '_') return false;
  for (const char c : id) {
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
  }
  return true;
}
}  // namespace detail

/// True if the table fits (kMaxParams entries, kMaxHostParams exposed), every ID is unique and
/// lowercase snake_case starting with a letter, every name is set, every range is finite and
/// ordered and holds its default, steps and skew centres are usable (a centre strictly inside
/// the range), and toggles and choices have their fixed ranges, whole defaults and labels for
/// every choice.
/// Checked at compile time for each built-in table.
[[nodiscard]] constexpr bool valid_table(std::span<const ParamSpec> table) noexcept {
  if (table.size() > static_cast<std::size_t>(kMaxParams)) return false;
  int exposed_count = 0;
  for (std::size_t i = 0; i < table.size(); ++i) {
    const ParamSpec& p = table[i];
    if (!detail::snake_case(p.id) || p.name.empty() || p.version < 0) return false;
    if (exposed(p)) ++exposed_count;
    if (!detail::finite(p.min) || !detail::finite(p.max) || !detail::finite(p.def)) return false;
    if (!(p.min < p.max) || p.def < p.min || p.def > p.max) return false;
    if (!detail::finite(p.step) || p.step < 0.0F || !detail::finite(p.skew_centre)) return false;
    if (p.skew_centre != 0.0F && !(p.skew_centre > p.min && p.skew_centre < p.max)) return false;
    if (p.kind != ParamKind::continuous && (p.step != 0.0F || p.skew_centre != 0.0F)) return false;
    if (p.kind != ParamKind::continuous && p.def != static_cast<float>(static_cast<int>(p.def))) return false;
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

}  // namespace pm::engine
