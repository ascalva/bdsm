// -- Plugin / BDSM Piano: what it says of itself, and where JUCE begins -------------------------------------
// OBJECT:    piano_plugin.hpp's two functions.
// INVARIANT: piano_plugin.hpp's.
// ENFORCED:  test: as piano_plugin.hpp says.
// SEE:       engine_processor.hpp (PluginInfo; Processor); thread_settings.hpp (the environment's variables).

#include "piano_plugin.hpp"

namespace bdsm::plugin::piano {

const PluginInfo& info() noexcept {
  static constexpr PluginInfo kInfo{
      .state_schema = kStateSchema, .scene = kScene, .sidechain = true, .environment = "BDSM_PIANO"};
  return kInfo;
}

}  // namespace bdsm::plugin::piano

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
  return new bdsm::plugin::piano::PianoProcessor(bdsm::plugin::piano::info());
}
