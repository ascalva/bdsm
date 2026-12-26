// -- Plugin / BDSM Piano: what it says of itself, and where JUCE begins -------------------------------------
// OBJECT:    piano_plugin.hpp's functions: what the plug-in is, and which soundboard its piano stands on.
// INVARIANT: piano_plugin.hpp's; the engine is never left with a table that is no longer there.
// ENFORCED:  test: as piano_plugin.hpp says.
// SEE:       engine_processor.hpp (PluginInfo; Processor); thread_settings.hpp (the environment's variables).

#include "piano_plugin.hpp"

#include <limits>
#include <type_traits>
#include <utility>

#if defined(BDSM_PIANO_HAS_LIVE_BOARD)
#include "bdsm_piano_data.h"
#endif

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

/// The table that a test names goes before the environment's, and that one before the one built in.
std::string GrandProcessor::choose_plan() {
  bdsm::engine::GrandPiano& piano = concrete_engine();
  if (value_of("soundboard") < 0.5F) {
    piano.use_live_board({});
    board_ = {};
    return {};
  }
  if (!board_.empty()) return {};  // it has it
  juce::File file = board_file_;
  if (const std::string path = environment("_LIVE_BOARD"); file == juce::File() && !path.empty()) {
    if (!juce::File::isAbsolutePath(to_juce(path)))
      return "BDSM_PIANO_LIVE_BOARD is no absolute path: the simplified soundboard plays";
    file = juce::File(to_juce(path));
  }
  if (file != juce::File()) {
    juce::MemoryBlock bytes;
    if (!file.loadFileAsData(bytes) || bytes.isEmpty())
      return "the live soundboard's table cannot be read, the simplified one plays: " +
             file.getFullPathName().toStdString();
    const auto* const from = static_cast<const std::byte*>(bytes.getData());
    board_.assign(from, from + bytes.getSize());
  } else {
#if defined(BDSM_PIANO_HAS_LIVE_BOARD)
    const auto* const from = reinterpret_cast<const std::byte*>(bdsm_piano_data::live_board_bdsmt);
    board_.assign(from, from + bdsm_piano_data::live_board_bdsmtSize);
#else
    return "no live soundboard is built in, and BDSM_PIANO_LIVE_BOARD names none: the simplified one plays";
#endif
  }
  piano.use_live_board(board_);
  return "the live soundboard";
}

/// The table goes, so that the next prepare reads it again: its file may have been mended.
std::string GrandProcessor::choose_simpler_plan() {
  if (board_.empty()) return {};
  concrete_engine().use_live_board({});
  board_ = {};
  return "the live soundboard's table is refused, the simplified one plays";
}

}  // namespace bdsm::plugin::piano

/// Where every plug-in format and the stand-alone app begin: JUCE's one entry, which hands over the instance.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
  return new bdsm::plugin::piano::PianoProcessor(bdsm::plugin::piano::info());
}
