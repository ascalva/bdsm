#pragma once
// -- Plugin / PianoEditor: BDSM Piano's window --------------------------------------------------------------
// OBJECT:    PianoEditor, the plug-in's window: the soundboard and the output's level at the top, with a line
//            that says what plays; below it either the microphones, as a picture and four strips, or JUCE's
//            list of all parameters.
// INVARIANT: the window keeps nothing: what it shows is the processor's and the host's, asked for thirty
//            times a second and at every change of its own, so a window that is closed and opened again, or a
//            project that is loaded under it, shows what is; it never waits for a prepare.
// ENFORCED:  test: test_plugin_window.cpp.
// SEE:       mic_view.hpp (the picture); mic_strip.hpp (a strip); piano_plugin.hpp (what the processor does
//            with the microphones); ADR-0007 6.
//
//   +--------------------------------------------------------------------------------+
//   | BDSM Piano    [Microphones] [All parameters]       soundboard [v]   output --- |
//   | what plays now, or what is missing                                             |
//   +-----------------------------+--------------------------------------------------+
//   | from the audience           | pair A  [linked]        | pair B  [linked]       |
//   |                             | A left  | A right       | B left  | B right      |
//   +-----------------------------+   ...   |   ...         |   ...   |   ...        |
//   | from above                  |                                                  |
//   |                             | distance delay: ... [v]       [more of the room] |
//   |                             | [keep loudness when moving]                      |
//   +-----------------------------+--------------------------------------------------+
//
// The list of all parameters is JUCE's own, until there is a design for the rest of the piano. It is made
// when it is first asked for.
//
// Who changes what. A strip or the picture gives a whole MicSetup, and give() passes it to the processor and
// to all the others. look(), the timer's, takes what has changed elsewhere: another setup (a project), where
// each microphone is heard, what plays.

#include <array>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "mic_setup.hpp"
#include "mic_strip.hpp"
#include "mic_view.hpp"

namespace bdsm::plugin::piano {

class GrandProcessor;

/// The window (the overview). For the message thread; the processor outlives it, as JUCE has it.
class PianoEditor final : public juce::AudioProcessorEditor, private juce::Timer {
 public:
  static constexpr int kWidth = 980, kHeight = 776;  ///< its size [px]
  static constexpr int kLooksPerS = 30;              ///< how often it asks the processor [Hz]

  /// All of it for this processor, with the first look done and the timer begun.
  explicit PianoEditor(GrandProcessor& processor);
  /// The timer stops; the processor keeps everything.
  ~PianoEditor() override;
  PianoEditor(const PianoEditor&) = delete;
  PianoEditor& operator=(const PianoEditor&) = delete;

  /// What the timer does: everything that may have changed elsewhere, shown.
  void look();
  /// The microphones (true), or the list of all parameters.
  void show_microphones(bool microphones);

  /// The picture, for tests.
  [[nodiscard]] MicView& view() noexcept { return view_; }
  /// A strip, for tests.
  [[nodiscard]] MicStrip& strip(int mic) noexcept { return *strips_[static_cast<std::size_t>(mic)]; }

  void paint(juce::Graphics& g) override;  ///< the ground and the title
  void resized() override;                 ///< the overview's picture

 private:
  /// The colors of JUCE's own controls.
  struct Look final : juce::LookAndFeel_V4 {
    /// They are the window's (mic_view.hpp).
    Look();
  };

  /// JUCE's.
  void timerCallback() override { look(); }
  /// A hand has changed the microphones: everybody hears of it.
  void give(const MicSetup& setup);
  /// All of the window's parts show this setup.
  void show(const MicSetup& setup);
  /// Microphone `mic` is the chosen one.
  void choose(int mic);

  GrandProcessor& processor_;  ///< whose window it is
  Look look_;                  ///< goes last: the controls use it
  juce::TooltipWindow tips_;   ///< what the controls say about themselves
  MicSetup setup_;             ///< as it is shown

  juce::TextButton microphones_{"Microphones"}, all_{"All parameters"};  ///< which half below
  juce::ComboBox board_;                                                 ///< the soundboard
  juce::Slider output_;                                                  ///< the output's level
  juce::Label plays_;                                                    ///< what plays now
  std::unique_ptr<juce::ComboBoxParameterAttachment> board_link_;        ///< to the host's parameters
  std::unique_ptr<juce::SliderParameterAttachment> output_link_;         ///< -

  MicView view_;                                                         ///< the picture
  std::array<std::unique_ptr<MicStrip>, engine::MicRig::kMics> strips_;  ///< the four strips
  std::array<juce::ToggleButton, engine::MicRig::kMics / 2> linked_;     ///< the two links
  juce::ComboBox travel_;                                                ///< how the travel times count
  juce::ToggleButton even_{"keep loudness when moving"};                 ///< MicSetting::even, of all four
  juce::TextButton room_{"More of the room"};                            ///< MicView::zoom()
  std::unique_ptr<juce::AudioProcessorEditor> list_;  ///< all parameters; made when asked for
};

}  // namespace bdsm::plugin::piano
