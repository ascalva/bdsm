#include "piano_plugin.hpp"

namespace pm::plugin::piano {

const PluginInfo& info() noexcept {
  static constexpr PluginInfo kInfo{.state_schema = kStateSchema, .scene = kScene, .sidechain = true};
  return kInfo;
}

}  // namespace pm::plugin::piano

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
  return new pm::plugin::piano::PianoProcessor(pm::plugin::piano::info());
}
