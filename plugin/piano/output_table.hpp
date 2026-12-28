#pragma once
// -- Plugin / OutputTable: which microphone goes to which output --------------------------------------------
// OBJECT:    OutputTable, a small wiring diagram in the window: a line for each microphone, a line for each
//            of the plug-in's five stereo outputs, and a dot wherever the two are joined.
// INVARIANT: it keeps nothing: it shows what show() and show_used() said last; a click on a crossing joins or
//            parts the two lines there, for both microphones of a linked pair, and says so by give(), as a
//            whole MicSetup.
// ENFORCED:  test: test_plugin_window.cpp ("... the outputs' crossings").
// SEE:       mic_rig.hpp (MicStand::to: what is kept, and what an output carries); mic_setup.hpp (what a link
//            means); piano_editor.hpp (where it stands); ADR-0007 6 and its note of 27 December 2026.
//
//   OUTPUTS         main    3-4    5-6    7-8    9-10
//                    |       |      |      |      |
//   (AL) ------------o-------o------+------+------+--      a dot joins two lines that cross;
//   (AR) ------------o-------o------+------+------+--      without one they only pass each other
//   (BL) ------------o-------+------o------+------+--
//   (BR) ------------o-------+------o------+------+--
//                    v       v      v      v      v
//
// That is how a circuit diagram says it. The first line is the mix, with levels and pans. The other four are
// outputs of the microphones' own, for a host that wants to mix them itself: the left microphone of a pair is
// on such an output's left side, the right one on its right side. A host takes only the outputs that somebody
// has asked it for; the arrow of one that it takes is full.

#include <array>
#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "look.hpp"
#include "mic_setup.hpp"

namespace bdsm::plugin::piano {

/// The wiring diagram (the overview). For the message thread.
class OutputTable final : public juce::Component {
 public:
  static constexpr int kWidth = 442, kHeight = 148;       ///< what it needs [px]
  using Outputs = std::array<bool, engine::kMicOutputs>;  ///< a yes or no for each output

  /// `give`: a hand has changed the wiring, and this is how the microphones are now.
  explicit OutputTable(std::function<void(const MicSetup&)> give);

  /// The microphones as they are now.
  void show(const MicSetup& setup);
  /// Which outputs the host takes.
  void show_used(const Outputs& used);
  /// Where microphone `mic`'s line crosses output `out`'s, to click on (tests).
  [[nodiscard]] juce::Button& crossing(int mic, int out) noexcept {
    return crossings_[static_cast<std::size_t>(mic)][static_cast<std::size_t>(out)];
  }

  void paint(juce::Graphics& g) override;            ///< the words and the lines
  void resized() override;                           ///< a button over every crossing
  void lookAndFeelChanged() override { repaint(); }  ///< new inks

 private:
  /// The place where two lines cross: a button that draws the dot, and a ring under the mouse.
  class Crossing final : public juce::Button {
   public:
    /// It keeps its state itself, and draws in the ink of the pair that `mic` belongs to.
    Crossing() : juce::Button({}) { setClickingTogglesState(true); }
    Ink ink = Ink::line;  ///< the pair's

   private:
    void paintButton(juce::Graphics& g, bool over, bool down) override;  ///< JUCE's
  };

  /// Microphone `mic` goes to output `out` from now on, or no longer; its partner too, if they are linked.
  void join(int mic, int out, bool on);

  std::function<void(const MicSetup&)> give_;  ///< the constructor's
  MicSetup setup_;                             ///< as show() said
  Outputs used_{true};                         ///< and show_used()
  std::array<std::array<Crossing, engine::kMicOutputs>, engine::MicRig::kMics> crossings_;  ///< by microphone
};

}  // namespace bdsm::plugin::piano
