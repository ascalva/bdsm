#pragma once
// -- Plugin / BDSM Piano: the plug-in target over the piano engine ------------------------------------------
// OBJECT:    GrandProcessor, the processor over the whole piano, which gives it the piano and the soundboard
//            that a project asks for, the microphones that hear it and the tuning of its strings; PianoEngine
//            and PianoProcessor, the engine and the processor of this build's BDSM Piano; info(), what the
//            plug-in tells the processor about itself; and createPluginFilter(), JUCE's entry point.
// INVARIANT: the state's schema, the scene's name and the environment's prefix, once released, keep their
//            meaning: projects and scripts hold them; the parameters, the state and the threads are the same
//            whichever engine plays; a project's choice of a piano and of a soundboard is never changed here,
//            and where it cannot be had the log says so; the strings, the tables and the microphones' files
//            are always one piano's.
// ENFORCED:  test: tests/plugin/test_plugin.cpp (the state's schema and scene), test_plugin_pool.cpp (the
//            environment), test_plugin_grand.cpp (the whole piano in the processor, whichever is chosen
//            here, and the smaller of its soundboards), test_plugin_boards.cpp (the full one, and what plays
//            where it cannot), test_plugin_second.cpp (the second piano), test_plugin_mics.cpp (the
//            microphones), test_plugin_tuning.cpp (the tuning) and test_plugin_window.cpp (the window);
//            review for a change.
// SEE:       engine_processor.hpp (everything else the plug-in is); bdsm/engine/grand_piano.hpp and
//            stub_piano.hpp (the two engines); plugin/identity.cmake (the names and codes hosts know it by).
//
// The switch. BDSM Piano plays the whole piano, GrandPiano. A build with BDSM_PIANO_ENGINE at stub (the
// top-level CMakeLists.txt) plays StubPiano instead, a quiet sine per key: for a machine that is too slow for
// the piano, and to look at MIDI, parameters and threads without it. The two take the same table of
// parameters, so a project saved with one opens with the other.
//
// The piano. The parameter `piano` is the project's choice between two: the grand of 211 cm, which a new
// project has and every one from before there was a choice, and the concert grand of 274 cm. Each has its own
// strings, and for the computed soundboards below its own tables and its microphones' files. Those of the
// smaller one may be built in; the concert grand's are looked for in the same folders as the other files, and
// known by their content (board_files.hpp, mic_files.hpp).
//
// The soundboard (ADR-0012 8, ADR-0021). The parameter `soundboard` is the project's choice: the simplified
// board, which a new project has; the live one, on which every mode of a computed soundboard up to 10 kHz
// sounds; or the full one, with all of that board's modes up to 16 kHz. The last two are tables that
// bdsmtools computes (board_files.hpp). The plug-in has the smaller piano's live board built in if CMake was
// told of it (BDSM_LIVE_BOARD_FILE); the environment may name another (BDSM_PIANO_LIVE_BOARD, a path). The
// concert grand's, and the full ones of both, it looks for in a folder.
//
// What plays. A computer may lack a table, and a sample rate may be too high for playing live. Then a smaller
// board plays:
//
//   the project's choice    live, up to 48 kHz    live, above it    a render
//   simplified              simplified            simplified        simplified
//   live                    live                  simplified        live
//   full, live              full                  simplified        full if there is a table for the rate,
//                                                                   else live
//
// The metal in the bass (ADR-0009). The full board comes with it or without, and the parameter `metal` is the
// project's choice: whether its strings also pull along themselves and stretch when they are struck hard. A
// new project has it. One that was saved before there was the choice has not, and sounds as it did. It is in
// one of the full board's tables and not in the other, and the microphones' files need patterns for it. Where
// one of these is missing the full board plays without the metal. A bounce plays what is played, with it or
// without. On the two other boards nothing asks for the parameter, and the window's switch is grey.
//
// Where a table is missing or the engine refuses it, the live board plays for the full one, and the
// simplified one for the live one. The full board also needs the microphones' files, since nothing else hears
// it. The concert grand cannot be had on a computed board without its own live one, from which it has its
// pitch: then the smaller grand plays on, on the board that was asked for. (On the simplified board, the same
// plate for both, either piano plays.) The window always says what plays and why, and the log says it once.
// The project keeps its choices: on a machine that has the tables it has its piano and its board again. A
// change of either builds the piano anew, which ends the notes and, for a computed board, takes one to three
// seconds of silence.
//
// Nothing here goes by how busy the machine is, and no board is taken away because it might be late. What
// could be better the window says beside what plays (advice()), and the choice is the player's (ADR-0012 8):
// that the board needs more threads than it has, that the host's buffers are short for it, and on the full
// board, where these two are built in, that the dampers or the soft pedal's felt have been changed since.
//
// The microphones (ADR-0007). The live board has two of its own that stand still. Where the two files for the
// movable ones are at hand (mic_files.hpp), four of those hear it instead, as they do the full one. Their
// levels, pans, trims and mutes are host parameters; where they stand and what they are is the project's
// (mic_setup.hpp), given by set_mics(), which an editor may call as often as the mouse moves: threads of the
// instance's own (mic_helpers.hpp) then make the new filters, and the sound follows. Without the files the
// project keeps its microphones, the live board's own two play, and the log says what is missing. When the
// other piano plays, they stand at its own listed places (MicSetup::at()), and are the project's again when
// it goes.
//
//   a prepare      the helpers leave the engine; it is built, or kept; every microphone gets the filter for
//                  its place, on the preparing thread (some 0.1 s each if it is a new one), so that the first
//                  sample is right; the helpers come back
//   set_mics()     kept for the project; given to the engine at once, or if a prepare is under way then by
//                  the timer's next look
//
// The tuning (ADR-0013). It is the project's too (tuning_setup.hpp), and no host parameter: nothing lies
// between two scales. A piano is built in its tuning, so there are two ways to another one:
//
//   a prepare      builds the piano in the project's tuning. So does a project that is loaded while the
//                  instance plays: at once, like its soundboard, so that a render has it from its first block
//   set_tuning()   what a hand does in the window: the piano plays on, a thread of the instance's own
//                  (tuning_maker.hpp) makes another one beside it, and the two change places, a second
//                  later on the simplified board and two or three on the others. What rings fades out in
//                  30 ms
//
// What the strings cannot have, set_tuning() refuses in words, and nothing changes. A project that asks for
// such a thing (a text that is no scale) keeps it, the piano plays in the tuning of its tables, and the log
// and the window say why. The same if the engine should refuse to build the piano in it: a tuning is never
// the reason for silence.
//
// Awake. A piano that nobody plays falls asleep and costs nothing, but on the computed boards it wakes too
// slowly for the first note after it (piano.hpp, "To linger"). So it goes on being stepped at rest for as
// long as the host's transport runs, where that note may come at any moment, and otherwise for kLingerS after
// it has fallen silent or the transport has stopped. When the transport starts and the piano sleeps, it wakes
// at the end of that block. On the full board it also sleeps after a prepare, for kThreadsS, until its
// threads have come: awake it would keep the audio thread, alone by then, longer than any block lasts. Then
// it wakes, transport or not, for the first chord is soon to come. (The small live one is awake from the
// start.) What is left is a click after a rest longer than kLingerS without a transport: at the next chord,
// or in the block after the wake, where the workers begin on slow cores (on the live board it came 4 to 8 ms
// late in each of 25 trials at 256 samples, at 128 in three, by less than one). A render needs none of this.
//
// The outputs. Besides the main one, which has the mix, there are four stereo outputs that a host may switch
// on (ADR-0007 6). They carry the microphones that the project sends there, before level, pan and mute
// (mic_rig.hpp), and are silent while no movable microphones play.
//
// The window (piano_editor.hpp) has two looks, and the project keeps which one it has, beside "params":
//
//   "window": {"look": "black"}       or "white"; anything else, or nothing, means the black one
//
// Projects from before the end of 2026 may have "blueprint" or "paper" there, after the two looks that the
// window had then: the first one opens in the black look and the second one in the white one.

#include <array>
#include <atomic>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/engine/stub_piano.hpp"

#include "board_files.hpp"
#include "engine_processor.hpp"
#include "key_tables.hpp"
#include "look.hpp"
#include "mic_files.hpp"
#include "mic_helpers.hpp"
#include "mic_setup.hpp"
#include "partial_watch.hpp"
#include "tuning_maker.hpp"
#include "tuning_setup.hpp"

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
  static constexpr double kLingerS = 120.0;  ///< so long the piano stays awake in silence [s]
  /// So long after a prepare its threads have come [s], and what keeps the piano awake may begin.
  static constexpr double kThreadsS = 0.1;
  /// Up to this sample rate the computed boards keep up with a live host [Hz].
  static constexpr double kLiveRateHz = 48000.0;
  /// In buffers from this length on they do so with something in hand [samples]: the live board.
  static constexpr int kShortestLive = 256;
  /// The full board, whose threads do most of their work while the host is away.
  static constexpr int kShortestFull = 32;

  using Processor<bdsm::engine::GrandPiano>::Processor;
  /// The timer first: on_look() and choose_plan() use what goes next.
  ~GrandProcessor() override { end_watch(); }
  /// The smaller piano's live board from this file, whatever the environment and the build say (tests).
  void set_live_board_file(const juce::File& file) { board_file_ = file; }
  /// All other tables from this folder, whatever the environment says (tests).
  void set_board_folder(const juce::File& folder) { board_folder_ = folder; }
  /// The microphones' files from this folder, likewise (tests).
  void set_mic_folder(const juce::File& folder) { mic_folder_ = folder; }

  /// The piano that plays, or is about to be built: the project's, or the smaller one where that cannot be
  /// had. Any thread.
  [[nodiscard]] PianoModel model() const noexcept { return model_.load(std::memory_order_relaxed); }

  /// The project's microphones are these from now on. Any thread but the audio thread; it doesn't wait for a
  /// prepare. They are kept where no microphones can play, too.
  void set_mics(const MicSetup& setup);
  /// The project's microphones, as they stand at the piano that plays.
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
  /// The board that the microphones hear, or one without corners while there are none; nothing while a
  /// prepare is under way. Any thread but the audio thread.
  [[nodiscard]] std::optional<BoardShape> shape();

  /// The project's tuning is this from now on, and the piano's as soon as there is one with it (the
  /// overview): the text is empty. Else it says why the strings cannot have it, and nothing has changed. Any
  /// thread but the audio thread; it doesn't wait for the piano, nor for a prepare.
  [[nodiscard]] std::string set_tuning(const TuningSetup& setup);
  /// The project's tuning.
  [[nodiscard]] TuningSetup tuning() const;
  /// How far each key lies in it from equal temperament with its A4 at 440 Hz, A0 first [cent]; NaN: the key
  /// doesn't play. Any thread but the audio thread.
  [[nodiscard]] std::array<double, PianoSpec::kKeys> cents() const;
  /// What there is to say of the tuning now: that the strings are being tuned, that they cannot have it, or
  /// what follows from it; mostly nothing. A line for a window. Any thread but the audio thread.
  [[nodiscard]] std::string tuning_says() const;

  /// What every partial of every key holds now [J], as far as the audio thread has said, and the order to go
  /// on saying it (partial_watch.hpp): nothing but zeros while nobody plays. For one thread, the message
  /// thread; while it isn't called the audio thread does nothing for it.
  void look_at_partials(PartialTable& to) noexcept { partials_.look(to); }

  /// What plays, and why not more: a line for a window. Any thread but the audio thread.
  [[nodiscard]] std::string what_plays() const;
  /// What could be better about it, by the timer's last look (the overview): mostly nothing, else a sentence
  /// without its period, to go behind that line. Any thread but the audio thread.
  [[nodiscard]] std::string advice() const;
  /// The window looks like this from now on: the project's to keep. Any thread.
  void set_style(Style style) noexcept { style_.store(style, std::memory_order_relaxed); }
  /// The project's.
  [[nodiscard]] Style style() const noexcept { return style_.load(std::memory_order_relaxed); }
  /// The piano's own window (piano_editor.hpp).
  juce::AudioProcessorEditor* createEditor() override;

 protected:
  /// The strength of the project's dampers and the softness of its una corda felt: on the full board they are
  /// built in, and on the others the first one costs less if it is. Then choose_piano(), whose strings the
  /// project's tuning is for, and choose_board().
  std::string choose_plan() override;
  /// The piano in the tuning of its tables, if the engine refused another one; the full board without the
  /// metal in the bass; the live board for the full one; the live one without movable microphones; the
  /// simplified board.
  std::string choose_simpler_plan() override;
  /// The microphones' helpers leave, and what was heard and seen is no longer. A piano that is kept sleeps
  /// from its reset on: nobody asks it to stay awake any more.
  void engine_goes() override {
    helpers_.stop(), heard_ = {}, partials_.clear();
    concrete_engine().linger_for(0.0);
  }
  /// The project's microphones to the engine, and with time enough their filters made and the helpers back.
  void engine_comes(bool ordinary) override;
  /// Microphones that a prepare kept from the engine, and helpers that it could not start; a tuning that the
  /// piano hasn't got from a prepare on a real-time thread; and advice().
  void on_look() override;
  /// How long the piano is to stay awake, by what this block has said of the transport and by the time since
  /// the last prepare, and how long the block was. Then some keys' partials, if a window looks at them and
  /// the block has time left.
  void on_block_end(int samples) noexcept override;
  /// A project has been loaded, and the piano is in another tuning than its.
  bool wants_prepare() override;
  /// "microphones", "tuning" and "window".
  void add_to_state(juce::DynamicObject& state) const override;
  /// The same, or the usual ones for what is missing.
  void take_from_state(const juce::DynamicObject& state) override;

 private:
  /// The soundboard that the project asks for, or the simplified one where this host is too fast for any
  /// other (the overview's table).
  [[nodiscard]] bdsm::engine::piano::Soundboard wanted_board();
  /// The parameter `piano`, turned into the engine's piano and, for a computed board of the concert grand,
  /// its live board's table; or the smaller piano, and no_piano_ says why. The other piano's files go.
  void choose_piano();
  /// The parameters `soundboard` and `metal`, turned into tables for the engine or none, and the microphones'
  /// files for them (the overview, "What plays"). They are read when they are first asked for and kept until
  /// the simplified board or the other piano plays, the full board's until another one, another sample rate
  /// or another choice of the metal does; what is missing is looked for anew at every prepare. What the log
  /// should hear of it.
  std::string choose_board();
  /// Its part for the microphones' files: a pair, and with `metal` one that knows of it if there is one. Why
  /// there is none; empty: there is.
  std::string choose_mics(bool metal);
  /// Its part for the full board's table, for microphones that are there: with the metal in the bass if that
  /// is wanted and can be had (`no_metal`: why not), else without. Why there is none; empty: there is.
  std::string choose_full(bool metal, std::string& no_metal);
  /// This table of the full board, or none, is the piano's from now on.
  void take_full(BoardBytes with);
  /// The engine is told of the simplified board, and nothing of a computed one is kept.
  void use_no_files();
  /// The project's tuning to the engine that is about to be prepared, as far as its strings can have it. What
  /// the log should hear if they cannot, once.
  std::string choose_tuning();
  /// The engine has refused the piano in the project's tuning: the tables' one instead, and what the log
  /// should hear. If it has refused that one too, the project's is back, and there is nothing to say.
  std::string put_tuning_by();
  /// The live board's table read: what the log should hear if it cannot be had.
  std::string read_board();
  /// The folder `name` of the plug-in's own files (board_files.hpp): `test`, if a test has named one; else
  /// the one in the environment's variable `variable` ("_BOARD_FILES"); else the bundle's or the user's.
  [[nodiscard]] juce::File folder_of(const char* name, const char* variable, const juce::File& test) const;
  /// The project's microphones to the engine, and the helpers told. Between prepares.
  void give_mics();
  /// `line` is what plays now, with the piano's name before it, unless it is the smaller one and nobody has
  /// asked for the other; returned as well.
  std::string plays(std::string line);
  /// `line` for the log, or nothing if that is what it has heard last.
  std::string news(std::string line);
  /// advice(), worked out from how things are now. Between prepares.
  [[nodiscard]] std::string think();

  juce::File board_file_;    ///< set_live_board_file(); none: the environment's or the built-in one
  juce::File board_folder_;  ///< set_board_folder(); none: as board_files.hpp says
  juce::File mic_folder_;    ///< set_mic_folder(), likewise
  std::atomic<PianoModel> model_{PianoModel::grand_211};  ///< model()
  std::string no_piano_;                                  ///< why it is not the project's; empty: it is
  BoardBytes board_;               ///< the computed board's tables, for as long as anybody may read them
  MicFiles mic_files_;             ///< its microphones' files, while the engine may
  std::string told_board_;         ///< the last line about them that the log has heard; empty: none
  float dampers_ = 1.0F;           ///< the dampers' strength that the last choose_plan() found
  float felt_ = 0.6F;              ///< and the una corda felt
  double played_s_ = 0.0;          ///< the audio thread's: since the last prepare, up to 2 kThreadsS [s]
  std::atomic<int> longest_{0};    ///< the longest block since the timer's last look [samples]
  int buffer_ = 0;                 ///< the longest of the last span with blocks: the host's buffer
  mutable std::mutex mics_mutex_;  ///< for the four below; the audio thread never takes it
  MicSetup mics_;                  ///< the project's microphones, at the piano that a hand saw them at
  bool mics_wait_ = false;         ///< the engine doesn't know of them yet
  std::string plays_;              ///< what_plays()
  std::string advice_;             ///< advice()
  std::atomic<Style> style_{Style::black};                                      ///< set_style()'s
  std::array<std::optional<output::MicHeard>, engine::MicRig::kMics> heard_{};  ///< between prepares
  PartialWatch partials_;  ///< between the audio thread and a window

  mutable std::mutex tuning_mutex_;  ///< for the next five; the audio thread never takes it
  TuningSetup tuning_;               ///< the project's tuning
  Tuned tuned_;                      ///< what it comes to
  std::optional<Tuned> put_by_;      ///< and what it came to before put_tuning_by()
  bool loaded_ = false;              ///< it came with a project, and no prepare has looked at it since
  std::string told_;                 ///< the last fault of it that the log has heard of
  /// The sample rate at which a tuning is looked at: the last prepare's, or a usual one before the first
  /// [Hz].
  std::atomic<double> look_at_hz_{48000.0};

  // Last: these threads leave the engine before anything of this goes.
  MicHelpers helpers_;  ///< the microphones'
  /// The tuning's. It goes to the engine under the timer's lock, as a prepare does.
  TuningMaker maker_{[this](const TuningMaker::Act& act) {
                       return between_prepares([&] { act(concrete_engine(), board_); });
                     },
                     [this](const TuningMaker::Act& act) {
                       return between_blocks([&] { act(concrete_engine(), board_); });
                     }};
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
