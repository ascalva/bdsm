#pragma once
// -- Plugin / Pattern: how much a microphone hears of each direction, as a number, in words and as a picture
// OBJECT:    pressure_of(), a microphone's kind as one number; pattern_name(), that number in words;
//            pattern_path(), its polar pattern in a plane; and PatternKnob, a small picture of the pattern,
//            by which a hand sets that of the ideal kind.
// INVARIANT: these are pictures: the sound's own patterns change with the frequency (mic_builder.hpp), and
//            nothing here is ever heard but the number that a hand gives an ideal microphone.
// ENFORCED:  test: test_plugin_window.cpp ("... a strip's switches and menus"); review for the pictures.
// SEE:       mic_builder.hpp (the kinds, and what the sound does); mic_view.hpp (the patterns around the
//            microphones); mic_strip.hpp (who has the knob).
//
// A microphone's membrane feels the sound's pressure, or the motion of the air, or a mixture. Pressure comes
// from everywhere alike; motion counts as far as it goes along the axis. So with a share p of pressure the
// signal from a direction at the angle t to the axis is
//
//   p + (1 - p) cos t          p = 1    omni            as much from everywhere
//                              p = 0.5  cardioid        nothing from behind
//                              p = 0    figure-8        nothing from the sides, and upside down from behind
//
// A real microphone departs from that, the more so the shorter the waves are beside it. Its picture is the
// pattern that it has at about 1 kHz.

#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/output/mic_placer.hpp"

#include "look.hpp"

namespace bdsm::plugin::piano {

/// The share of pressure in what a microphone hears (the overview), as its maker's name has it.
[[nodiscard]] double pressure_of(const output::MicSetting& s) noexcept;
/// The nearest pattern that has a name: "cardioid".
[[nodiscard]] juce::String pattern_name(double pressure);
/// The pattern around `center`, closed: `reach` pixels where it hears everything. `aim`: how the axis lies in
/// the plane of the picture, to the right and down; shorter than one if it leans out of it.
[[nodiscard]] juce::Path pattern_path(juce::Point<float> center, double reach, double pressure,
                                      juce::Point<double> aim);

/// The pattern of a microphone that looks up, 0 to 1 of pressure. Dragged up and down it changes, if it may.
class PatternKnob final : public juce::Slider {
 public:
  /// An omni.
  PatternKnob();
  /// In this ink.
  void use(Ink ink);
  /// The picture.
  void paint(juce::Graphics& g) override;

 private:
  Ink ink_ = Ink::line;  ///< use()'s
};

}  // namespace bdsm::plugin::piano
