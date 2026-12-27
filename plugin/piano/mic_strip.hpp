#pragma once
// -- Plugin / MicStrip: one microphone's controls in the window ---------------------------------------------
// OBJECT:    MicStrip, a column of controls for one microphone: whether it is on, its kind and pattern, a
//            menu of listed places, its loudness, its place between the loudspeakers, its trim, and three
//            switches.
// INVARIANT: what the host may automate (level, pan, trim, mute) goes through the host's parameters and
//            nothing else; the rest goes through give(), as a whole MicSetup, and what a link shares goes to
//            both microphones of the pair; what the strip shows is what show() and the parameters said last.
// ENFORCED:  test: test_plugin_window.cpp ("... a strip's switches and menus", "... the host's parameters").
// SEE:       mic_setup.hpp (what a project keeps, and what a link means); mic_rig.hpp (the listed places);
//            mic_view.hpp (the picture beside it); piano_editor.hpp (who has four of these).
//
//   A left        its name in the pair's color; a click chooses it in the picture
//   [on]          off: it is not computed, and doesn't count among the travel times
//   kind          the eight kinds that exist, and the ideal one
//   pattern       for the ideal kind: from an omni over a cardioid to a figure-8
//   place         one of the six listed ones; "by hand" for any other
//   level         a fader [dB]
//   pan, trim     two bars
//   M S (/)       mute, solo, polarity
//
// Places from the menu. A linked pair goes to the outer two of the place's three points, which is what a
// spaced pair needs. A microphone that isn't linked goes to its own side's point, and to the middle one if
// its partner is off, since then it stands by itself (ADR-0007 6). Where the places are depends on the piano.
//
// Not here: moving and turning (mic_view.hpp); what concerns all four (piano_editor.hpp).

#include <functional>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "engine_processor.hpp"
#include "mic_setup.hpp"

namespace bdsm::plugin::piano {

/// The controls of one microphone (the overview). For the message thread.
class MicStrip final : public juce::Component {
 public:
  static constexpr int kWidth = 116;  ///< what it needs [px]

  /// Microphone `mic` of `processor`, whose parameters must outlive the strip. `give`: a hand has changed
  /// the microphones, and this is how they are now. `chosen`: it has been clicked.
  MicStrip(EngineProcessor& processor, int mic, std::function<void(const MicSetup&)> give,
           std::function<void()> chosen);

  /// The microphones as they are now.
  void show(const MicSetup& setup);
  /// The piano that they hear: the listed places are this one's from now on. The usual piano's until then.
  void show_plan(const engine::PianoPlan& plan);
  /// Whether it is the one that the picture has on top.
  void show_chosen(bool chosen);

  void paint(juce::Graphics& g) override;            ///< its ground and its color
  void resized() override;                           ///< one below the other
  void mouseDown(const juce::MouseEvent&) override;  ///< it is chosen

 private:
  /// The setup with f(stand) done to this microphone, given; with `linked` to its partner as well, if they
  /// are linked.
  template <class F>
  void change(bool linked, F&& f);
  /// To listed place number `spot`.
  void go_to(int spot);
  /// A switch with a letter on it.
  void make_switch(juce::TextButton& button, const juce::String& letter, const juce::String& hint);

  const int mic_;                                ///< which one
  std::function<void(const MicSetup&)> give_;    ///< the constructor's
  std::function<void()> chosen_;                 ///< -
  MicSetup setup_;                               ///< as show() said
  engine::PianoPlan plan_ = engine::kSteinwayB;  ///< and show_plan()
  bool is_chosen_ = false;                       ///< show_chosen()'s

  juce::ToggleButton on_;                ///< on
  juce::ComboBox kind_, spot_;           ///< kind; place
  juce::Slider pattern_;                 ///< for the ideal kind
  juce::Slider level_, pan_, trim_;      ///< the host's
  juce::TextButton mute_, solo_, flip_;  ///< mute is the host's
  // They write to the parameters, and listen to them; gone before the controls.
  std::unique_ptr<juce::SliderParameterAttachment> level_link_, pan_link_, trim_link_;  ///< -
  std::unique_ptr<juce::ButtonParameterAttachment> mute_link_;                          ///< -
};

}  // namespace bdsm::plugin::piano
