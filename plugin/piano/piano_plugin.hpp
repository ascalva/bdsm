#pragma once
// -- Plugin / BDSM Piano: the plug-in target over the piano engine ------------------------------------------
// OBJECT:    GrandProcessor, the processor over the whole piano, which gives it the soundboard that a project
//            asks for and the microphones that hear it; PianoEngine and PianoProcessor, the engine and the
//            processor of this build's BDSM Piano; info(), what the plug-in tells the processor about itself;
//            and createPluginFilter(), JUCE's entry point.
// INVARIANT: the state's schema, the scene's name and the environment's prefix, once released, keep their
//            meaning: projects and scripts hold them; the parameters, the state and the threads are the same
//            whichever engine plays; a project's choice of a soundboard is never changed here, and where it
//            cannot be had the log says so.
// ENFORCED:  test: tests/plugin/test_plugin.cpp (the state's schema and scene), test_plugin_pool.cpp (the
//            environment), test_plugin_grand.cpp (the whole piano in the processor, whichever is chosen
//            here, and its soundboards), test_plugin_mics.cpp (its microphones) and test_plugin_window.cpp
//            (its window); review for a change.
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
//
// The microphones (ADR-0007). The live board has two of its own that stand still. Where the two files for the
// movable ones are at hand (mic_files.hpp), four of those hear it instead. Their levels, pans, trims and
// mutes are host parameters; where they stand and what they are is the project's (mic_setup.hpp), given by
// set_mics(), which an editor may call as often as the mouse moves: threads of the instance's own
// (mic_helpers.hpp) then make the new filters, and the sound follows. Without the files the project keeps its
// microphones, the board's own two play, and the log says what is missing.
//
//   a prepare      the helpers leave the engine; it is built, or kept; every microphone gets the filter for
//                  its place, on the preparing thread (some 0.1 s each if it is a new one), so that the first
//                  sample is right; the helpers come back
//   set_mics()     kept for the project; given to the engine at once, or if a prepare is under way then by
//                  the timer's next look
//
// The outputs. Besides the main one, which has the mix, there are four stereo outputs that a host may switch
// on (ADR-0007 6). They carry the microphones that the project sends there, before level, pan and mute
// (mic_rig.hpp), and are silent while no movable microphones play.
//
// The window (piano_editor.hpp) has two looks, and the project keeps which one it has, beside "params":
//
//   "window": {"look": "blueprint"}       or "paper"; anything else, or nothing, means the blueprint

#include <array>
#include <atomic>
#include <cstddef>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/stub_piano.hpp"

#include "engine_processor.hpp"
#include "look.hpp"
#include "mic_files.hpp"
#include "mic_helpers.hpp"
#include "mic_setup.hpp"

namespace bdsm::plugin::piano {

/// The soundboard that the microphones hear, for a window.
struct BoardShape {
  /// The corners of its outline one after the other, x and y in the piano's frame [m]; none for a board that
  /// fills its rectangle, or while no microphones play.
  std::vector<juce::Point<double>> outline;
  /// What the listed places need to know of the piano (mic_rig.hpp).
  engine::PianoPlan plan = engine::kSteinwayB;

  /// Whether nothing differs.
  friend bool operator==(const BoardShape&, const BoardShape&) = default;
};

/// The processor with the whole piano in it, on the soundboard that the project asks for (above).
class GrandProcessor final : public Processor<bdsm::engine::GrandPiano> {
 public:
  using Processor<bdsm::engine::GrandPiano>::Processor;
  /// The timer first: on_look() and choose_plan() use what goes next.
  ~GrandProcessor() override { end_watch(); }
  /// The live board's table from this file, whatever the environment and the build say (tests).
  void set_live_board_file(const juce::File& file) { board_file_ = file; }
  /// The microphones' files from this folder, whatever the environment says (tests).
  void set_mic_folder(const juce::File& folder) { mic_folder_ = folder; }

  /// The project's microphones are these from now on. Any thread but the audio thread; it doesn't wait for a
  /// prepare. They are kept where no microphones can play, too.
  void set_mics(const MicSetup& setup);
  /// The project's microphones.
  [[nodiscard]] MicSetup mics() const;
  /// Four movable microphones hear the piano now: not on the simplified board, nor without their files, nor
  /// while a prepare is under way. Any thread but the audio thread.
  [[nodiscard]] bool has_mics();
  /// Where microphone `mic` is heard now, as far as the audio thread has said; nothing before the first
  /// block with it. For the message thread.
  [[nodiscard]] std::optional<output::MicHeard> heard(int mic);
  /// The nearest place to `place` at which a microphone may be; the same place while there is nobody to ask.
  /// Any thread but the audio thread.
  [[nodiscard]] output::Vec3 allowed(output::Vec3 place);
  /// The board that the microphones hear, or a BoardShape that says nothing while there are none; nothing
  /// while a prepare is under way. Any thread but the audio thread.
  [[nodiscard]] std::optional<BoardShape> shape();
  /// What plays, and why not more: a line for a window. Any thread but the audio thread.
  [[nodiscard]] std::string what_plays() const;
  /// The window looks like this from now on: the project's to keep. Any thread.
  void set_style(Style style) noexcept { style_.store(style, std::memory_order_relaxed); }
  /// The project's.
  [[nodiscard]] Style style() const noexcept { return style_.load(std::memory_order_relaxed); }
  /// The piano's own window (piano_editor.hpp).
  juce::AudioProcessorEditor* createEditor() override;

 protected:
  /// The parameter `soundboard`, turned into a table for the engine or none, and the microphones' files for
  /// it. The table is read when the board is first asked for, and kept until another one is; and so are they,
  /// but looked for anew at every prepare that finds none. And the strength of the project's dampers, for
  /// which the piano is built: it costs less then.
  std::string choose_plan() override;
  /// The live board without microphones, if the engine refused them; the simplified board, if it refused
  /// that.
  std::string choose_simpler_plan() override;
  /// The microphones' helpers leave, and what was heard is no longer.
  void engine_goes() override { helpers_.stop(), heard_ = {}; }
  /// The project's microphones to the engine, and with time enough their filters made and the helpers back.
  void engine_comes(bool ordinary) override;
  /// Microphones that a prepare kept from the engine, and helpers that it could not start.
  void on_look() override;
  /// "microphones" and "window".
  void add_to_state(juce::DynamicObject& state) const override;
  /// The same, or the usual ones for what is missing.
  void take_from_state(const juce::DynamicObject& state) override;

 private:
  /// The live board's table read, if it isn't there: what the log should hear if it cannot be had.
  std::string read_board();
  /// The folder in which the microphones' files are looked for.
  [[nodiscard]] juce::File mic_folder() const;
  /// The project's microphones to the engine, and the helpers told. Between prepares.
  void give_mics();
  /// `line` is what plays now; returned as well.
  std::string plays(std::string line);

  juce::File board_file_;          ///< set_live_board_file(); none: the environment's or the built-in one
  juce::File mic_folder_;          ///< set_mic_folder(); none: the environment's or the user's
  std::vector<std::byte> board_;   ///< the live board's table, for as long as the engine may read it
  MicFiles mic_files_;             ///< its microphones' files, likewise
  mutable std::mutex mics_mutex_;  ///< for the three below; the audio thread never takes it
  MicSetup mics_;                  ///< the project's microphones
  bool mics_wait_ = false;         ///< the engine doesn't know of them yet
  std::string plays_;              ///< what_plays()
  std::atomic<Style> style_{Style::blueprint};                                  ///< set_style()'s
  std::array<std::optional<output::MicHeard>, engine::MicRig::kMics> heard_{};  ///< between prepares
  MicHelpers helpers_;  ///< last: they leave the engine before anything of this goes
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
/// later schema appends its step to the list), the built-in scene, the sidechain bus, the microphones' four
/// outputs, and how long its engine goes on sounding.
[[nodiscard]] const PluginInfo& info() noexcept;

}  // namespace bdsm::plugin::piano

/// JUCE's plugin entry point (the format wrappers call it): a new BDSM Piano processor.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
