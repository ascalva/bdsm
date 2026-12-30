#pragma once
// -- Plugin / state: what a saved project holds, and how an old one is brought up to date -------------------
// OBJECT:    the form of a plugin's saved state, a JSON object with a schema name, and the step that every
//            loaded state goes through first: migrate_state(), which rewrites a state of an older schema
//            into the current one, one StateMigration at a time.
// INVARIANT: a state that migrate_state() accepts names the current schema, after at most as many steps as
//            there are migrations; a schema that no chain of migrations leads from is refused, and so is a
//            chain that loops, one step later: it always ends.
// ENFORCED:  test: test_plugin.cpp's "Plugin state: migrations bring an older schema to the current one"
//            (a step, a refusing step, an unknown schema, a loop), "BDSM Piano: the state is JSON schema 1
//            and restores every host parameter" and "BDSM Piano: a state it cannot read changes nothing" (the
//            callers' side: a refused state is thrown away).
// SEE:       engine_processor.hpp (EngineProcessor::state_json and load_state_json, which write and read
//            it); piano_plugin.hpp (BDSM Piano's schema); bdsm/engine/params.hpp (the IDs and their values);
//            DESIGN.md, "Plugin shell and hosts"; ADR-0002 8.3, row B27.
//
// A host keeps a plugin's state inside the project, as bytes it does not look into, and hands them back when
// the project is opened, perhaps years later and to a newer version of the plugin. So the state says what it
// is, and in words: one JSON object.
//
//   {"schema": "bdsm-piano-state/1",            what the rest means: the plugin's name for this form
//    "scene":  "builtin:grand-placeholder/1", the instrument it was saved with (one so far: not read back)
//    "params": {"output_gain_db": -6.0, ...}, the host parameters' values, in their own units, by stable ID
//    "meta":   {}}                            a preset's own notes, kept as they were loaded
//
// A plug-in may add entries of its own beside these (EngineProcessor::add_to_state): BDSM Piano has its
// microphones there (mic_setup.hpp) and its tuning (tuning_setup.hpp). An entry that is not there means what
// a new project has, so a state from before it was thought of needs no migration. The same holds for a value
// that is not of the kind that belongs there, which is what the read() functions are for. One parameter means
// something else where it is missing: a new project has the metal in the bass, and an old one is to sound as
// it did. The parameters' own table says so (ParamSpec::absent), so that needs no migration either.
//
// Why plain values and not a host's normalized ones. They can be read by a person, and by anything else that
// knows the parameter table; and they keep their meaning if a slider's range should ever have to change.
//
// Changing the form later. A new form gets a new schema name, and a migration from the last one: a function
// that rewrites the object in place. Loading then goes through the chain, so that only the newest form is
// ever read:
//
//   schema 1  --migration-->  schema 2  --migration-->  schema 3 = the current one
//
// Not here: reading and writing the parameters, and "changes nothing" for a refused state: the caller
// (load_state_json) works on a copy it has just parsed and applies it only when all of it is good. The
// engine never sees a state: the core knows no JSON.

#include <algorithm>
#include <span>
#include <string>
#include <string_view>

#include <juce_core/juce_core.h>

namespace bdsm::plugin {

/// One migration step, from one schema to the next. Static data: a plugin lists its steps in its PluginInfo.
struct StateMigration {
  std::string_view from;  ///< the schema it takes, e.g. "bdsm-piano-state/1"
  std::string_view to;    ///< the schema it makes of it (migrate_state() writes the name)
  /// Rewrites a state of schema `from` in place so that it reads as schema `to`. False refuses the state.
  bool (*apply)(juce::DynamicObject& state) = nullptr;
};

/// Brings `state` to the schema `current` through `migrations`, in as many steps as it takes, in any order
/// they are listed. True when its "schema" is `current` at the end. False for a missing schema or one that is
/// not a string, a schema no migration starts from, a migration that refuses the state, or more steps than
/// there are migrations (a loop). The state may then be partly migrated: the caller throws it away. For the
/// thread a host loads a state on, never the audio thread: it allocates.
[[nodiscard]] bool migrate_state(juce::DynamicObject& state, std::string_view current,
                                 std::span<const StateMigration> migrations);

/// A string_view in UTF-8 as a juce::String (for the tables' names and IDs). Allocates.
[[nodiscard]] juce::String to_juce(std::string_view s);

/// Whether `v` is a number that is one.
[[nodiscard]] bool is_number(const juce::var& v);
/// The switch in `v`, if there is one; else `to` stays as it is.
void read(const juce::var& v, bool& to);
/// One of a list of names, likewise, as its place in the list.
template <class Enum>
void read(const juce::var& v, std::span<const std::string_view> names, Enum& to) {
  if (!v.isString()) return;
  const std::string name = v.toString().toStdString();
  const auto it = std::find(names.begin(), names.end(), name);
  if (it != names.end()) to = static_cast<Enum>(it - names.begin());
}

}  // namespace bdsm::plugin
