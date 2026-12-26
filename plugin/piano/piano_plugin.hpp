#pragma once
// -- Plugin / BDSM Piano: the plug-in target over the piano engine ------------------------------------------
// OBJECT:    GrandProcessor, the processor over the whole piano, which gives it the soundboard that a project
//            asks for; PianoEngine and PianoProcessor, the engine and the processor of this build's BDSM
//            Piano; info(), what the plug-in tells the processor about itself; and createPluginFilter(),
//            JUCE's entry point.
// INVARIANT: the state's schema, the scene's name and the environment's prefix, once released, keep their
//            meaning: projects and scripts hold them; the parameters, the state and the threads are the same
//            whichever engine plays; a project's choice of a soundboard is never changed here, and where it
//            cannot be had the log says so.
// ENFORCED:  test: tests/plugin/test_plugin.cpp (the state's schema and scene), test_plugin_pool.cpp (the
//            environment), test_plugin_grand.cpp (the whole piano in the processor, whichever is chosen
//            here, and its soundboards); review for a change.
// SEE:       engine_processor.hpp (everything else the plug-in is); bdsm/engine/grand_piano.hpp and
//            stub_piano.hpp (the two engines); plugin/identity.cmake (the names and codes hosts know it by).
//
// The switch. BDSM Piano plays the whole piano, GrandPiano. A build with BDSM_PIANO_ENGINE at stub (the
// top-level CMakeLists.txt) plays StubPiano instead, a quiet sine per key: for a machine that is too slow for
// the piano, and to look at MIDI, parameters and threads without it. The two take the same table of
// parameters, so a project saved with one opens with the other.
//
// The soundboard (ADR-0012 8). The parameter `soundboard` is the project's choice: the simplified board,
// which a new project has, or the live one, on which every mode of a computed soundboard up to 10 kHz sounds.
// That board is a table, 3 MB in a file that bdsmtools computes (tables/mode_table.hpp). The plug-in has one
// built in if CMake was told of it (BDSM_LIVE_BOARD_FILE); the environment may name another
// (BDSM_PIANO_LIVE_BOARD, a path). Where there is none, or where the engine refuses it, the simplified board
// plays, the log says why, and the project keeps its choice: on a machine that has the table it has its board
// again. A change of the board builds the piano anew, which ends the notes and, for the live one, takes some
// two seconds of silence.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/stub_piano.hpp"

#include "engine_processor.hpp"

namespace bdsm::plugin::piano {

/// The processor with the whole piano in it, on the soundboard that the project asks for (above).
class GrandProcessor final : public Processor<bdsm::engine::GrandPiano> {
 public:
  using Processor<bdsm::engine::GrandPiano>::Processor;
  /// The timer first: choose_plan() uses what goes next.
  ~GrandProcessor() override { end_watch(); }
  /// The live board's table from this file, whatever the environment and the build say (tests).
  void set_live_board_file(const juce::File& file) { board_file_ = file; }

 protected:
  /// The parameter `soundboard`, turned into a table for the engine or none. The table is read when the board
  /// is first asked for, and kept until another one is.
  std::string choose_plan() override;
  /// The simplified board, if it was the live one that the engine refused.
  std::string choose_simpler_plan() override;

 private:
  juce::File board_file_;         ///< set_live_board_file(); none: the environment's or the built-in one
  std::vector<std::byte> board_;  ///< the live board's table, for as long as the engine may read it
};

#if defined(BDSM_PIANO_GRAND)
using PianoEngine = bdsm::engine::GrandPiano;  ///< the instrument
using PianoProcessor = GrandProcessor;         ///< the plug-in's processor, with the instrument in it
#else
using PianoEngine = bdsm::engine::StubPiano;    ///< the instrument
using PianoProcessor = Processor<PianoEngine>;  ///< the plug-in's processor, with the instrument in it
#endif

inline constexpr std::string_view kStateSchema = "bdsm-piano-state/1";     ///< PluginInfo::state_schema
inline constexpr std::string_view kScene = "builtin:grand-placeholder/1";  ///< PluginInfo::scene

/// BDSM Piano's PluginInfo: state schema 1 (no migrations yet: no older state exists; each
/// later schema appends its step to the list), the built-in scene, the sidechain bus, and how long its
/// engine goes on sounding.
[[nodiscard]] const PluginInfo& info() noexcept;

}  // namespace bdsm::plugin::piano

/// JUCE's plugin entry point (the format wrappers call it): a new BDSM Piano processor.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
