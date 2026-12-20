#include "state.hpp"

#include <cstddef>

namespace pm::plugin {

juce::String to_juce(std::string_view s) {
  return juce::String::fromUTF8(s.data(), static_cast<int>(s.size()));
}

bool migrate_state(juce::DynamicObject& state, std::string_view current,
                   std::span<const StateMigration> migrations) {
  const juce::Identifier schema_key{"schema"};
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
    if (next == nullptr || next->apply == nullptr || !next->apply(state)) return false;
    state.setProperty(schema_key, to_juce(next->to));
  }
  return false;  // more steps than migrations: the chain loops
}

}  // namespace pm::plugin
