// -- Plugin / BDSM Piano: what it says of itself, and where JUCE begins -------------------------------------
// OBJECT:    piano_plugin.hpp's two functions.
// INVARIANT: piano_plugin.hpp's.
// ENFORCED:  test: as piano_plugin.hpp says.
// SEE:       engine_processor.hpp (PluginInfo; Processor); thread_settings.hpp (the environment's variables).

#include "piano_plugin.hpp"

#include <limits>
#include <type_traits>

namespace bdsm::plugin::piano {

/// One for all instances. Its tail depends on which engine it was built with.
const PluginInfo& info() noexcept {
  // A piano rings on for as long as the pedal lets it, a minute and more in the bass, and then falls asleep
  // and costs nothing: no host needs to cut it off. A sine of the stub's is over 50 ms after its release.
  constexpr double kTailS =
      std::is_same_v<PianoEngine, bdsm::engine::GrandPiano> ? std::numeric_limits<double>::infinity() : 0.0;
  static constexpr PluginInfo kInfo{.state_schema = kStateSchema,
                                    .scene = kScene,
                                    .sidechain = true,
                                    .tail_s = kTailS,
                                    .environment = "BDSM_PIANO"};
  return kInfo;
}

}  // namespace bdsm::plugin::piano

/// Where every plug-in format and the stand-alone app begin: JUCE's one entry, which hands over the instance.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
  return new bdsm::plugin::piano::PianoProcessor(bdsm::plugin::piano::info());
}
