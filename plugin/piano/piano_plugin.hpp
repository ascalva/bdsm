#pragma once
// -- Plugin / BDSM Piano: the plug-in target over the piano engine ------------------------------------------
// OBJECT:    PianoEngine, the engine BDSM Piano plays; PianoProcessor, the processor over it; info(), what
// the
//            plug-in tells the processor about itself; and createPluginFilter(), JUCE's entry point.
// INVARIANT: the state's schema, the scene's name and the environment's prefix, once released, keep their
//            meaning: projects and scripts hold them.
// ENFORCED:  test: tests/plugin/test_plugin.cpp (the state's schema and scene), test_plugin_pool.cpp (the
//            environment); review for a change.
// SEE:       engine_processor.hpp (everything else the plug-in is); bdsm/engine/stub_piano.hpp;
//            plugin/identity.cmake (the names and codes hosts know it by).
//
// Until the plug-in takes the piano (bdsm/assemblies/piano.hpp; ADR-0002's step A9) the engine is StubPiano,
// a quiet sine per key that checks the routing and gives the threads 88 keys to share; swapping it is a
// change of PianoEngine alone.

#include <string_view>

#include "bdsm/engine/stub_piano.hpp"

#include "engine_processor.hpp"

namespace bdsm::plugin::piano {

using PianoEngine = bdsm::engine::StubPiano;    ///< the instrument
using PianoProcessor = Processor<PianoEngine>;  ///< the plug-in's processor, with the engine in it

inline constexpr std::string_view kStateSchema = "bdsm-piano-state/1";     ///< PluginInfo::state_schema
inline constexpr std::string_view kScene = "builtin:grand-placeholder/1";  ///< PluginInfo::scene

/// BDSM Piano's PluginInfo: state schema 1 (no migrations yet: no older state exists; each
/// later schema appends its step to the list), the built-in scene, the sidechain bus.
[[nodiscard]] const PluginInfo& info() noexcept;

}  // namespace bdsm::plugin::piano

/// JUCE's plugin entry point (the format wrappers call it): a new BDSM Piano processor.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
