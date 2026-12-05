#pragma once
// Plugin state (spec map B27): JSON written and read in the plugin layer, schema-versioned,
// with migrations. One object:
//
//   {"schema": "pm-piano-state/1",            the plugin's current schema (PluginInfo)
//    "scene":  "builtin:grand-placeholder/1", the built-in scene (M3 has one; M4 loads scenes)
//    "params": {"output_gain_db": -6.0, ...}, plain values of the host parameters, by stable ID
//    "meta":   {}}                            preset metadata, kept as it was loaded
//
// A state with an older schema goes through the plugin's migrations, one step per schema,
// before anything reads it; a schema no migration chain reaches is rejected.

#include <span>
#include <string_view>

#include <juce_core/juce_core.h>

namespace pm::plugin {

/// One migration step: rewrites a state object of schema `from` in place so that it reads as
/// schema `to` (migrate_state() then sets "schema" to `to`). Returning false rejects the state.
struct StateMigration {
  std::string_view from;
  std::string_view to;
  bool (*apply)(juce::DynamicObject& state) = nullptr;
};

/// Brings `state` to schema `current` through `migrations`, in as many steps as needed. True
/// when its "schema" is `current` at the end. False for a missing or non-string schema, a
/// schema no migration starts from, a migration that rejects the state, or a chain longer
/// than `migrations` (a cycle); the state may then be partly migrated, so callers discard it.
[[nodiscard]] bool migrate_state(juce::DynamicObject& state, std::string_view current,
                                 std::span<const StateMigration> migrations);

/// A UTF-8 string_view as a juce::String.
[[nodiscard]] juce::String to_juce(std::string_view s);

}  // namespace pm::plugin
