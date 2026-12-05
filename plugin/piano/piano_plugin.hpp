#pragma once
// PM Piano: the plugin target over the piano engine. Until the piano assembly lands (M3 A5)
// the engine is StubPiano, a quiet sine per key that checks the routing
// (pm/engine/stub_piano.hpp); swapping it is a change of PianoEngine alone.

#include <string_view>

#include "pm/engine/stub_piano.hpp"

#include "engine_processor.hpp"

namespace pm::plugin::piano {

using PianoEngine = pm::engine::StubPiano;
using PianoProcessor = Processor<PianoEngine>;

inline constexpr std::string_view kStateSchema = "pm-piano-state/1";
inline constexpr std::string_view kScene = "builtin:grand-placeholder/1";

/// PM Piano's PluginInfo: state schema 1 (no migrations yet: no older state exists; each
/// later schema appends its step to the list), the built-in scene, the sidechain bus.
[[nodiscard]] const PluginInfo& info() noexcept;

}  // namespace pm::plugin::piano

/// JUCE's plugin entry point (the format wrappers call it): a new PM Piano processor.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
