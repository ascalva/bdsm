#pragma once
// -- Plugin / MicStrip: one microphone's controls, two lines of the window's table --------------------------
// OBJECT:    MicStrip, the controls for one microphone: its kind and pattern, a menu of listed places and the
//            three measures of its place; whether it is on, its loudness, its place between the loudspeakers,
//            its trim, and three switches.
// INVARIANT: what the host may automate (level, pan, trim, mute) goes through the host's parameters and
//            nothing else; the rest goes through give(), as a whole MicSetup, and what a link shares goes to
//            both microphones of the pair; what the strip shows is what show() and the parameters said last.
// ENFORCED:  test: test_plugin_window.cpp ("... a strip's switches and menus", "... a typed number", "... the
//            host's parameters").
// SEE:       mic_setup.hpp (what a project keeps, and what a link means); mic_place.hpp (the three measures);
//            mic_rig.hpp (the listed places); mic_view.hpp (the picture beside it); piano_editor.hpp (who has
//            four of these, and the table's head).
//
//   (AL)  small cardioid v  (o)  hammers v     227    455    290
//   [x] on  [=====  -3.0 dB      ]  [ pan: left ]  [ trim: 0 ms ]  M S (/)
//
//   (AL)            its letters in the pair's color; a click beside the controls chooses it in the picture
//   kind            the eight kinds that exist, and the ideal one
//   pattern         its picture; for the ideal kind one drags it, from an omni over a cardioid to a figure-8
//   place           one of the six listed ones; "by hand" for any other
//   X, Y, Z         its place [mm]; a double click, and one may type
//   on              off: it is not computed, and doesn't count among the travel times
//   level, pan, trim   three bars
//   M S (/)         mute, solo, polarity
//
// Places from the menu. A linked pair goes to the outer two of the place's three points, which is what a
// spaced pair needs. A microphone that isn't linked goes to its own side's point, and to the middle one if
// its partner is off, since then it stands by itself (ADR-0007 6). Where the places are depends on the piano.
//
// Not here: moving and turning with the mouse (mic_view.hpp); what concerns all four (piano_editor.hpp).

#include <array>
#include <functional>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "engine_processor.hpp"
#include "mic_place.hpp"
#include "mic_setup.hpp"
#include "pattern.hpp"

namespace bdsm::plugin::piano {

/// The controls of one microphone (the overview). For the message thread.
class MicStrip final : public juce::Component {
 public:
  static constexpr int kWidth = 442, kHeight = 54;  ///< what it needs [px]
  /// A column of the first line, for the table's head.
  struct Column {
    const char* head;  ///< the word over it
    int from, wide;    ///< where it is [px]
    bool right;        ///< a number, which stands at its right edge
  };
  /// All that have a head.
  static constexpr std::array<Column, 6> kColumns{{{"kind", 32, 126, false},
                                                   {"pattern", 160, 38, false},
                                                   {"place", 204, 84, false},
                                                   {"X", 292, 48, true},
                                                   {"Y", 342, 48, true},
                                                   {"Z", 392, 48, true}}};

  /// Microphone `mic` of `processor`, whose parameters must outlive the strip. `give`: a hand has changed
  /// the microphones, and this is how they are now. `chosen`: it has been clicked. `allowed`: the nearest
  /// place to one at which a microphone may be.
  MicStrip(EngineProcessor& processor, int mic, std::function<void(const MicSetup&)> give,
           std::function<void()> chosen, Allowed allowed);

  /// The microphones as they are now.
  void show(const MicSetup& setup);
  /// The piano that they hear: the listed places and the measures are this one's from now on. The usual
  /// piano's until then.
  void show_plan(const engine::PianoPlan& plan);
  /// Whether it is the one that the picture has on top.
  void show_chosen(bool chosen);

  void paint(juce::Graphics& g) override;            ///< its ground and its sign
  void resized() override;                           ///< two lines
  void lookAndFeelChanged() override;                ///< the pair's color on its controls
  void mouseDown(const juce::MouseEvent&) override;  ///< it is chosen

 private:
  /// The setup with f(stand) done to this microphone, given; with `linked` to its partner as well, if they
  /// are linked.
  template <class F>
  void change(bool linked, F&& f);
  /// To listed place number `spot`.
  void go_to(int spot);
  /// To where measure `axis`, 0 for X, is what its field says now.
  void type(int axis);
  /// A switch with a letter on it.
  void make_switch(juce::TextButton& button, const juce::String& letter, const juce::String& hint);

  const int mic_;                                ///< which one
  std::function<void(const MicSetup&)> give_;    ///< the constructor's
  std::function<void()> chosen_;                 ///< -
  Allowed allowed_;                              ///< -
  MicSetup setup_;                               ///< as show() said
  engine::PianoPlan plan_ = engine::kSteinwayB;  ///< and show_plan()
  bool is_chosen_ = false;                       ///< show_chosen()'s

  juce::ComboBox kind_, spot_;           ///< kind; place
  PatternKnob pattern_;                  ///< its picture
  std::array<juce::Label, 3> measures_;  ///< X, Y, Z
  juce::ToggleButton on_;                ///< on
  juce::Slider level_, pan_, trim_;      ///< the host's
  juce::TextButton mute_, solo_, flip_;  ///< mute is the host's
  // They write to the parameters, and listen to them; gone before the controls.
  std::unique_ptr<juce::SliderParameterAttachment> level_link_, pan_link_, trim_link_;  ///< -
  std::unique_ptr<juce::ButtonParameterAttachment> mute_link_;                          ///< -
};

}  // namespace bdsm::plugin::piano
