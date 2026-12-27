// -- Plugin / state: the chain of migrations ----------------------------------------------------------------
// OBJECT:    state.hpp's functions: to_juce(), migrate_state(), and the readers of a value.
// INVARIANT: state.hpp's: a state accepted names the current schema, and the loop ends.
// ENFORCED:  test: test_plugin.cpp's "Plugin state: migrations bring an older schema to the current one".
// SEE:       state.hpp (the form of a state, and why it has a schema).

#include "state.hpp"

#include <cmath>
#include <cstddef>

namespace bdsm::plugin {

juce::String to_juce(std::string_view s) {
  return juce::String::fromUTF8(s.data(), static_cast<int>(s.size()));
}

/// JSON has no other kinds of number.
bool is_number(const juce::var& v) {
  return (v.isDouble() || v.isInt() || v.isInt64()) && std::isfinite(static_cast<double>(v));
}

/// true and false alone: a 1 is no switch.
void read(const juce::var& v, bool& to) {
  if (v.isBool()) to = static_cast<bool>(v);
}

bool migrate_state(juce::DynamicObject& state, std::string_view current,
                   std::span<const StateMigration> migrations) {
  const juce::Identifier schema_key{"schema"};
  // Each pass looks at the schema first, then takes one step. A chain without a loop uses each migration at
  // most once, so after migrations.size() steps one more look is enough.
  for (std::size_t step = 0; step <= migrations.size(); ++step) {
    const juce::var& schema = state.getProperty(schema_key);
    if (!schema.isString()) return false;
    const juce::String name = schema.toString();
    if (name == to_juce(current)) return true;
    const StateMigration* next = nullptr;
    for (const StateMigration& m : migrations) {
      if (name == to_juce(m.from)) {
        next = &m;
        break;
      }
    }
    // No way on: an unknown schema (a newer plugin's, say), or a step that refuses this state.
    if (next == nullptr || next->apply == nullptr || !next->apply(state)) return false;
    state.setProperty(schema_key, to_juce(next->to));
  }
  return false;  // more steps than migrations: the chain loops
}

}  // namespace bdsm::plugin
