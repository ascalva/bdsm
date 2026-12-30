#pragma once
// -- Plugin / PartialMap: every partial of every key, and how much it sounds --------------------------------
// OBJECT:    PartialMap, a chart that stands over the row of keys: a mark for every partial of every key, as
//            high as its pitch, which lights up as the partial sounds.
// INVARIANT: every mark stands over its own key, at the height of its pitch; it is as bright as LevelScale
//            says, and the brighter one of two that overlap lies on top; the chart keeps nothing but what
//            string(), tune() and show() said last.
// ENFORCED:  test: test_plugin_strings.cpp ("strings: the map of the partials").
// SEE:       key_tables.hpp (the tables, and how bright what is); partial_bars.hpp (one key's partials in
//            detail); key_row.hpp (where the keys stand); piano_editor.hpp (the sheet that it is on).
//
//    STRINGS AND PARTIALS   a mark for each partial, brighter the louder            0 dB is 3.1 mJ
//    20 kHz -----------------------------------------------------------------------------------
//                      : : : : : : : : : : : : : : : : : : : : : : : : : : : : : : . . . .
//     2 kHz -----------:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-:-.-.-.--------
//            : : : : : : : : : : : : : : : : : : : : : : : : : : : . . . .
//    200 Hz -:-:-:-:-:-:-:-:-:-:-:-:-:-:-.-.-.-.---------------------------------------------- 200 Hz
//            . . . . . . . . .
//     20 Hz -----------------------------------------------------------------------------------
//            A0                                                                              C8
//
// What one sees in it. The lowest marks climb with the keys, by a twelfth of an octave each. Over them stand
// the partials: the second an octave higher, the third a fifth over that, and closer and closer from there
// on, since the scale is one of octaves. A key that is struck lights its column up from below, the soft ones
// two or three marks and the loud ones all of it; then the high marks go out first. With the sustain pedal
// down the other keys' strings answer, each where one of its partials meets one of the struck key's: whole
// rows light up at one height.
//
// Two layers. What stands still, the scale and all the marks as they are at rest, is drawn once and kept as
// a picture. The marks that light up are drawn over it thirty times a second.

#include <functional>
#include <optional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "key_tables.hpp"

namespace bdsm::plugin::piano {

/// The map (the overview). For the message thread.
class PartialMap final : public juce::Component {
 public:
  static constexpr double kLowestHz = 20.0;      ///< the lower edge line [Hz]
  static constexpr double kHighestHz = 20000.0;  ///< the upper one [Hz]

  /// Over keys that stand here, of a piano whose partials lie so high in equal temperament.
  PartialMap(const KeyMiddles& middles, const PartialTable& equal);

  /// Another piano's strings: its partials lie so high in equal temperament.
  void string(const PartialTable& equal);
  /// The keys are tuned like this now.
  void tune(const KeyCents& cents);
  /// The partials hold these energies now [J], and `scale` says how bright that is.
  void show(const PartialTable& energies, const LevelScale& scale);
  /// How high the partials lie now [Hz].
  [[nodiscard]] const PartialTable& pitches() const noexcept { return pitches_; }

  /// Where the mark of partial n (from 0) of this key stands; empty if the key has no such partial.
  [[nodiscard]] juce::Rectangle<float> mark(int key, int n) const;
  /// How high this pitch stands [px].
  [[nodiscard]] float level(double hz) const;
  /// The key under the mouse, if the mouse is here.
  [[nodiscard]] std::optional<int> pointed() const noexcept { return pointed_; }

  void resized() override;                                                ///< both layers are as large
  void mouseMove(const juce::MouseEvent& e) override;                     ///< another key
  void mouseExit(const juce::MouseEvent&) override { pointed_.reset(); }  ///< none

 private:
  /// What stands still. JUCE keeps it as a picture.
  class AtRest final : public juce::Component {
   public:
    /// The one of this map.
    explicit AtRest(const PartialMap& of);
    void paint(juce::Graphics& g) override;            ///< words, the scale, every mark
    void lookAndFeelChanged() override { repaint(); }  ///< new inks

   private:
    const PartialMap& map_;  ///< whose it is
  };
  /// The marks that are lit, over it.
  class Lit final : public juce::Component {
   public:
    /// Those of this map.
    explicit Lit(const PartialMap& of);
    void paint(juce::Graphics& g) override;  ///< the darkest first

   private:
    const PartialMap& map_;  ///< whose they are
  };

  const KeyMiddles middles_;    ///< the constructor's
  PartialTable equal_;          ///< likewise, or string()'s
  PartialTable pitches_;        ///< tune()'s
  KeyCents cents_{};            ///< likewise
  PartialTable energies_{};     ///< show()'s
  LevelScale scale_;            ///< likewise
  std::optional<int> pointed_;  ///< the key under the mouse
  AtRest at_rest_{*this};       ///< below
  Lit lit_{*this};              ///< above
};

}  // namespace bdsm::plugin::piano
