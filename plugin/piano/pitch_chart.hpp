#pragma once
// -- Plugin / PitchChart: how far each key lies from equal temperament --------------------------------------
// OBJECT:    PitchChart, a chart that stands over the row of keys: for every key a line as long as its pitch
//            lies higher or lower than in equal temperament with its A4 at 440 Hz, and one key in numbers,
//            the one under the mouse.
// INVARIANT: every line stands over its own key; the scale is the smallest that all lines fit into, so none
//            is cut off; a key that doesn't play has a cross instead of a line; the chart keeps nothing but
//            what show() said last.
// ENFORCED:  test: test_plugin_strings.cpp ("strings: the chart of the pitches").
// SEE:       tuning_setup.hpp (Tuned::cents); key_tables.hpp (the tables); key_row.hpp (where the keys
//            stand); piano_editor.hpp (the sheet that it is on).
//
//    PITCHES   from equal temperament                              A4   440.0 Hz   +0.0 cent
//    +20 --------------------------------------------------------------------T----
//                                                                     T T T T| | |
//      0 ----+-+-+-+-+-+-T-T-T-T-T-T-T-T-T-T-T-T-T-T-T-T-T-T-T-T-T-T-+-+-+-+-+-+-+
//            | | | | T T
//    -20 ----T------------------------------------------------------------------
//            A0                                                                  C8
//
// What one sees in it. A stretch, which makes the octaves a little wide because the strings are stiff, bends
// the row down at the left and up at the right. A temperament is a pattern that comes again every twelve
// keys. And a scale with more or fewer notes than twelve runs off in a slope, since the key that lies an
// octave higher on the keyboard does not play the octave.

#include <juce_gui_basics/juce_gui_basics.h>

#include "key_tables.hpp"

namespace bdsm::plugin::piano {

/// The chart (the overview). For the message thread.
class PitchChart final : public juce::Component {
 public:
  /// Over keys that stand here.
  explicit PitchChart(const KeyMiddles& middles);

  /// How far each key lies from equal temperament now.
  void show(const KeyCents& cents);
  /// What the lines at its edges stand for [cent].
  [[nodiscard]] double scale_cents() const noexcept { return scale_; }
  /// Where the line of this key (0 for A0) ends.
  [[nodiscard]] juce::Point<float> tip(int key) const;
  /// The key whose middle lies nearest to this place.
  [[nodiscard]] int key_at(float x) const;
  /// A key in numbers.
  [[nodiscard]] juce::String in_numbers(int key) const;

  void paint(juce::Graphics& g) override;            ///< the overview's picture
  void lookAndFeelChanged() override { repaint(); }  ///< new inks
  void mouseMove(const juce::MouseEvent& e) override { point_at(key_at(e.position.x)); }  ///< another key
  void mouseExit(const juce::MouseEvent&) override { point_at(kKeyA4); }                  ///< back to A4

 private:
  /// This key is the one in numbers.
  void point_at(int key);
  /// The level that stands for so many cents [px].
  [[nodiscard]] float level(double cents) const;

  const KeyMiddles middles_;  ///< the constructor's
  KeyCents cents_{};          ///< show()'s
  double scale_;              ///< what fits them
  int pointed_ = kKeyA4;      ///< the key in numbers
};

}  // namespace bdsm::plugin::piano
