#pragma once
// -- Plugin / PianoEditor: BDSM Piano's window, an engineer's drawing of it ---------------------------------
// OBJECT:    PianoEditor, the plug-in's window: three sheets, each with a frame, a title block and the row of
//            keys. The first one has the piano in three views with its microphones, their table and the
//            outputs they go to; the second one the strings, with their tuning and what each partial does;
//            the third one JUCE's list of all parameters.
// INVARIANT: the window keeps nothing: what it shows is the processor's and the host's, asked for thirty
//            times a second and at every change of its own, so a window that is closed and opened again, or a
//            project that is loaded under it, shows what is; it never waits for a prepare.
// ENFORCED:  test: test_plugin_window.cpp, test_plugin_strings.cpp (the second sheet).
// SEE:       mic_view.hpp (the views); mic_strip.hpp (a microphone in the table); output_table.hpp (which one
//            goes where); partial_map.hpp, pitch_chart.hpp, partial_bars.hpp and tuning_strip.hpp (the second
//            sheet); key_row.hpp (the keys); sheet.hpp (frame, title, notes); look.hpp (its two looks);
//            piano_plugin.hpp (what the processor does with all that); ADR-0007 6.
//
//   +-1-----------2-----------3-----------4-----------5-----------6-----------7-----------8-+
//   | BDSM PIANO [sheet 1][2][3] [blueprint][paper] [piano v]  soundboard [v] [x] metal out --- |
//   A what plays now, or what is missing          [more of the room]   MICROPHONES           A
//   | elevation               | section                                PAIR A  [x] linked    |
//   |                         |                                        AL  kind, place, X Y Z |
//   B                         |                                        AR  ...               B
//   | plan                    | the parts                              PAIR B  [x] linked    |
//   |                         |                                        BL, BR                |
//   C                         |                                        distance delay [v]    C
//   |                         |                                        OUTPUTS, NOTES        |
//   | keys, sustain pedal                                              title block           |
//   +-1-----------2-----------3-----------4-----------5-----------6-----------7-----------8-+
//
//   B strings and partials: a mark for each partial of each key    TUNING its controls       B
//   |                                                                                        |
//   |                                                              PARTIALS OF A4            |
//   C pitches: how far each key is from equal temperament          one key's, as bars        C
//   | keys, sustain pedal                                          notes, title block        |
//
// The second sheet's two charts stand over the keys, each mark and each line over its own.
//
// While one of the first two sheets is open, and only then, the window asks the audio thread what every
// partial holds (partial_watch.hpp). The second sheet shows each of them, the first one each key's together,
// as a glow of its strings in the plan.
//
// The list of all parameters is JUCE's own, until there is a design for the rest of the piano. It is made
// when it is first asked for.
//
// Who changes what. A strip or the picture gives a whole MicSetup, and give() passes it to the processor and
// to all the others. look(), the timer's, takes what has changed elsewhere: another setup (a project), where
// each microphone is heard, what plays, which keys are down, which look the project has.
//
// The piano in the drawing is the one that plays, not the one that the box at the top asks for: between the
// two there are the seconds in which it is built, and a piano whose files are missing is never drawn. With
// the other piano come its lines and its scale, its partials in the second sheet's chart, and the microphones
// at its own listed places.
//
// The computer's letters play the piano in the stand-alone app (key_row.hpp). They come to the component that
// has the focus, and from there up to this one, unless somebody on the way has use for them, such as a field
// that is being typed in. So the window itself takes the focus when none of its parts has it.

#include <array>
#include <cstdint>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/assemblies/piano_model.hpp"

#include "key_row.hpp"
#include "key_tables.hpp"
#include "look.hpp"
#include "mic_setup.hpp"
#include "mic_strip.hpp"
#include "mic_view.hpp"
#include "output_table.hpp"
#include "partial_bars.hpp"
#include "partial_map.hpp"
#include "pitch_chart.hpp"
#include "tuning_strip.hpp"

namespace bdsm::plugin::piano {

class GrandProcessor;

/// The window (the overview). For the message thread; the processor outlives it, as JUCE has it.
class PianoEditor final : public juce::AudioProcessorEditor, private juce::Timer {
 public:
  static constexpr int kWidth = 1300, kHeight = 860;  ///< its size [px]
  static constexpr int kLooksPerS = 30;               ///< how often it asks the processor [Hz]
  /// What it shows.
  enum class Sheet : std::uint8_t {
    arrangement,  ///< the piano and its microphones
    strings,      ///< their tuning, and what each partial does
    parameters    ///< the list of all parameters
  };
  static constexpr int kSheets = 3;  ///< how many there are

  /// All of it for this processor, with the first look done and the timer begun.
  explicit PianoEditor(GrandProcessor& piano);
  /// The timer stops; the processor keeps everything.
  ~PianoEditor() override;
  PianoEditor(const PianoEditor&) = delete;
  PianoEditor& operator=(const PianoEditor&) = delete;

  /// What the timer does: everything that may have changed elsewhere, shown.
  void look();
  /// This sheet.
  void show_sheet(Sheet sheet);

  /// The picture, for tests.
  [[nodiscard]] MicView& view() noexcept { return view_; }
  /// A strip, for tests.
  [[nodiscard]] MicStrip& strip(int mic) noexcept { return *strips_[static_cast<std::size_t>(mic)]; }
  /// The outputs' wiring, for tests.
  [[nodiscard]] OutputTable& outputs() noexcept { return outputs_; }
  /// The row of keys, for tests.
  [[nodiscard]] KeyRow& keys() noexcept { return keys_; }
  /// The map of the partials, for tests.
  [[nodiscard]] PartialMap& map() noexcept { return map_; }
  /// One key's, for tests.
  [[nodiscard]] PartialBars& bars() noexcept { return bars_; }
  /// What every partial held at the last look at the strings [J], for tests.
  [[nodiscard]] const PartialTable& energies() const noexcept { return energies_; }

  void paint(juce::Graphics& g) override;               ///< the frame and all words
  void resized() override;                              ///< the overview's picture
  bool keyPressed(const juce::KeyPress& key) override;  ///< a letter for the row of keys
  bool keyStateChanged(bool down) override;             ///< likewise
  void focusLost(FocusChangeType cause) override;       ///< letters that are down are let go

 private:
  /// JUCE's.
  void timerCallback() override { look(); }
  /// A hand has changed the microphones: everybody hears of it.
  void give(const MicSetup& setup);
  /// The host hears that the project is no longer as it was saved, once the hand has let go; else a host may
  /// close it without a question. A parameter's changes it sees by itself.
  void tell_host();
  /// All of the window's parts show this setup.
  void show(const MicSetup& setup);
  /// Microphone `mic` is the chosen one.
  void choose(int mic);
  /// The window in this look.
  void wear(Style style);
  /// The controls of the top row, and who hears them.
  void make_top();
  /// The table, and what stands under it.
  void make_table();
  /// The charts of the strings, and their tuning.
  void make_strings();
  /// look(), for the first sheet's strings.
  void light_strings();
  /// look(), for the second sheet.
  void look_at_strings();
  /// f(component, its sheet), for every part that stands on one sheet only.
  template <class F>
  void each_part(F&& f);

  GrandProcessor& processor_;         ///< whose window it is
  Look look_;                         ///< goes last: the controls use it
  juce::TooltipWindow tips_;          ///< what the controls say about themselves
  MicSetup setup_;                    ///< as it is shown
  bool untold_ = false;               ///< a hand has changed something that tell_host() has not told yet
  Sheet sheet_ = Sheet::arrangement;  ///< show_sheet()'s

  std::array<juce::TextButton, kSheets> sheets_;                   ///< in Sheet's order
  std::array<juce::TextButton, 2> styles_;                         ///< in Style's
  juce::ComboBox piano_;                                           ///< which piano
  juce::ComboBox board_;                                           ///< the soundboard
  juce::ToggleButton metal_{"metal"};                              ///< the metal in the bass, on the full one
  juce::Slider output_;                                            ///< the output's level
  juce::Label plays_;                                              ///< what plays now
  std::unique_ptr<juce::ComboBoxParameterAttachment> piano_link_;  ///< to the host's parameters
  std::unique_ptr<juce::ComboBoxParameterAttachment> board_link_;  ///< -
  std::unique_ptr<juce::ButtonParameterAttachment> metal_link_;    ///< -
  std::unique_ptr<juce::SliderParameterAttachment> output_link_;   ///< -

  MicView view_;                                                         ///< the three views
  std::array<std::unique_ptr<MicStrip>, engine::MicRig::kMics> strips_;  ///< the four strips
  std::array<juce::ToggleButton, engine::MicRig::kMics / 2> linked_;     ///< the two links
  juce::ComboBox travel_;                                                ///< how the travel times count
  juce::ToggleButton even_{"keep loudness when moving"};                 ///< MicSetting::even, of all four
  OutputTable outputs_;                                                  ///< which one goes where
  juce::TextButton room_{"more of the room"};                            ///< MicView::zoom()
  KeyRow keys_;                                                          ///< to play with the mouse
  PianoModel strung_;                                                    ///< whose partials the map has
  PartialMap map_;                                                       ///< every partial of every key
  PitchChart chart_;                                                     ///< every key's pitch
  TuningStrip tuning_;                                                   ///< the tuning's controls
  PartialBars bars_;                                                     ///< one key's partials
  PartialTable energies_{};                                              ///< energies()
  LevelScale scale_;                                                     ///< how bright they are
  LevelScale plan_scale_;                                                ///< how bright a key's strings are
  std::unique_ptr<juce::AudioProcessorEditor> list_;  ///< all parameters; made when asked for
};

}  // namespace bdsm::plugin::piano
