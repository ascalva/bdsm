#pragma once
// -- Plugin / BDSM Piano: the plug-in target over the piano engine ------------------------------------------
// OBJECT:    PianoEngine, the engine BDSM Piano plays; PianoProcessor, the processor over it; info(), what
// the
//            plug-in tells the processor about itself; and createPluginFilter(), JUCE's entry point.
// INVARIANT: the state's schema, the scene's name and the environment's prefix, once released, keep their
//            meaning: projects and scripts hold them; the parameters, the state and the threads are the same
//            whichever engine plays.
// ENFORCED:  test: tests/plugin/test_plugin.cpp (the state's schema and scene), test_plugin_pool.cpp (the
//            environment), test_plugin_grand.cpp (the whole piano in the processor, whichever is chosen
//            here); review for a change.
// SEE:       engine_processor.hpp (everything else the plug-in is); bdsm/engine/grand_piano.hpp and
//            stub_piano.hpp (the two engines); plugin/identity.cmake (the names and codes hosts know it by).
//
// The switch. BDSM Piano is made to play the whole piano, GrandPiano. That is not fast enough yet: a sample
// of it takes 51 us on one thread of an M2 Pro, and there are 21 us for it at 48 kHz (ADR-0017 makes it fit).
// Until it is, a build plays StubPiano, a quiet sine per key, which checks the routing and gives the threads
// 88 keys to share. BDSM_PIANO_ENGINE in the top-level CMakeLists.txt chooses, stub or grand, and its default
// is the one line that will change.
//
// The two take the same table of parameters, so a project saved with one opens with the other.

#include <string_view>

#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/stub_piano.hpp"

#include "engine_processor.hpp"

namespace bdsm::plugin::piano {

#if defined(BDSM_PIANO_GRAND)
using PianoEngine = bdsm::engine::GrandPiano;  ///< the instrument
#else
using PianoEngine = bdsm::engine::StubPiano;  ///< the instrument
#endif
using PianoProcessor = Processor<PianoEngine>;  ///< the plug-in's processor, with the engine in it

inline constexpr std::string_view kStateSchema = "bdsm-piano-state/1";     ///< PluginInfo::state_schema
inline constexpr std::string_view kScene = "builtin:grand-placeholder/1";  ///< PluginInfo::scene

/// BDSM Piano's PluginInfo: state schema 1 (no migrations yet: no older state exists; each
/// later schema appends its step to the list), the built-in scene, the sidechain bus, and how long its
/// engine goes on sounding.
[[nodiscard]] const PluginInfo& info() noexcept;

}  // namespace bdsm::plugin::piano

/// JUCE's plugin entry point (the format wrappers call it): a new BDSM Piano processor.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
