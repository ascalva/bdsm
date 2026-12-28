#pragma once
// -- Plugin / TuningStrip: the tuning's controls, a column of the window ------------------------------------
// OBJECT:    TuningStrip, the controls for a project's tuning: the pitch of its A4, a temperament and the key
//            that it is on, the stretch, a scale and a map of the keys from files of the player's own, and a
//            line that says what comes of it.
// INVARIANT: it keeps nothing: what it shows is the processor's setup, asked for at every look(), and a hand
//            gives the processor a whole TuningSetup; what the strings cannot have changes nothing, the
//            controls go back to what is, and the line says why; a control that has no say, since a scale or
//            a map has taken its place, cannot be moved.
// ENFORCED:  test: test_plugin_tuning.cpp ("... the strip").
// SEE:       tuning_setup.hpp (what a project keeps, and who says what); piano_plugin.hpp (set_tuning, and
//            how long it takes); mic_strip.hpp (the other strips of the window); piano_editor.hpp (who has
//            this one).
//
//   TUNING  the pitch of every key
//   -----------------------------------------------------------
//   A4           [===== 440.0 Hz     ]  440  today's standard v
//   temperament  Werckmeister III    v  on C v
//   stretch      [===== 100 %        ]  of what the strings ask for
//   -----------------------------------------------------------
//   a scale of your own, from a file of the Scala program's
//   scale        partch_43.scl          [open .scl]   [remove]
//   key map      none                   [open .kbm]   [remove]
//                [x] pull the strings as far as it takes
//   -----------------------------------------------------------
//   The strings are being tuned. What rings goes on until they are
//
// One piano for one change. A bar that is dragged would ask for another piano at every pixel, and each takes
// half a second or two to make. So the bars speak when they are let go, and the mouse's wheel does not move
// them. An arrow key moves the one that has the keyboard by a step, and each press is a change of its own.
//
// A scale that the strings refuse. An octave of nineteen steps lies far from the pitches that the strings
// were made for, and they refuse it at first. The strip then remembers it: the switch "pull the strings as
// far as it takes" asks for it once more, and nobody has to look for the file again.

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include <juce_gui_basics/juce_gui_basics.h>

#include "tuning_setup.hpp"

namespace bdsm::plugin::piano {

class GrandProcessor;

/// The controls of the tuning (the overview). For the message thread.
class TuningStrip final : public juce::Component {
 public:
  static constexpr int kWidth = 442, kHeight = 316;  ///< what it needs [px]
  /// The two kinds of file.
  enum class Kind : std::uint8_t {
    scale,   ///< .scl
    key_map  ///< .kbm
  };

  /// For the tuning of this processor, which outlives it.
  explicit TuningStrip(GrandProcessor& processor);

  /// Shows what has changed elsewhere: another setup (a project), or what there is to say. For the window's
  /// timer.
  void look();
  /// The player has chosen this file: it becomes the scale or the map, if the strings can have it.
  void open(Kind kind, const juce::File& file);
  /// What its line says now.
  [[nodiscard]] const std::string& says() const noexcept { return says_; }

  void paint(juce::Graphics& g) override;  ///< the words and the lines between them
  void resized() override;                 ///< the overview's picture

 private:
  /// What there is for either kind of file.
  struct FileRow {
    juce::Label name;               ///< the file's name, or "none"
    juce::TextButton open, remove;  ///< and its two buttons
  };

  /// The setup with f(setup) done to it, to the processor.
  template <class F>
  void change(F&& f);
  /// This one, whole.
  void give(const TuningSetup& setup);
  /// The controls follow, without a word to anybody.
  void show(const TuningSetup& setup);
  /// The system's window to choose a file in.
  void choose(Kind kind);
  /// The bars and the menus.
  void make_reference();
  /// The files, and the switch that goes with them.
  void make_files();
  /// The row of a kind.
  [[nodiscard]] FileRow& row(Kind kind) noexcept { return files_[static_cast<std::size_t>(kind)]; }

  GrandProcessor& processor_;           ///< whose tuning it is
  TuningSetup setup_;                   ///< as it is shown
  std::optional<TuningSetup> refused_;  ///< what the strings could not have last, until anything changes
  std::string why_not_;                 ///< and why
  std::string says_;                    ///< the line
  juce::Slider a4_, stretch_;           ///< two bars
  juce::ComboBox usual_, temperament_, tonic_;  ///< usual pitches of A4; and two menus
  std::array<FileRow, 2> files_;                ///< in Kind's order
  juce::ToggleButton keep_;                     ///< TuningSetup::keep_strings
  std::unique_ptr<juce::FileChooser> chooser_;  ///< while it is open
};

}  // namespace bdsm::plugin::piano
