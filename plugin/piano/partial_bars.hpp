#pragma once
// -- Plugin / PartialBars: the partials of one key, as bars -------------------------------------------------
// OBJECT:    PartialBars, a chart of one key's partials side by side: how loud each is, and one of them in
//            numbers, the one under the mouse.
// INVARIANT: there is a bar for every partial that the key has, the first at the left, and none for others; a
//            bar's height goes by LevelScale, so 0 dB is the same partial's as in the map; the chart keeps
//            nothing but what show() said last.
// ENFORCED:  test: test_plugin_strings.cpp ("strings: the bars of one key").
// SEE:       key_tables.hpp (how loud what is); partial_map.hpp (all keys at once); piano_editor.hpp (which
//            key it is).
//
//    PARTIALS OF A2      no. 3   330.4 Hz   +0.6 cent over 3 x 110.0   -12 dB
//      0 dB -------------------------------------------------------------------
//               |
//    -20 dB ----|-|-|---------------------------------------------------------
//               | | | |   |
//    -40 dB ----|-|-|-|-|-|-|-|-|---------------------------------------------
//               | | | | | | | | | | | | |
//    -60 dB ------------------------------------------------------------------
//               1                 10                  20                  30
//
// The numbers. A flexible string's partials would lie at whole multiples of the first. A piano's strings are
// stiff, so they lie higher, and the higher the more so: the chart says how many cents the partial lies over
// that multiple.

#include <array>

#include <juce_gui_basics/juce_gui_basics.h>

#include "key_tables.hpp"

namespace bdsm::plugin::piano {

/// The bars (the overview). For the message thread.
class PartialBars final : public juce::Component {
 public:
  static constexpr int kWidth = 442, kHeight = 206;  ///< what it needs [px]
  /// A number for each partial of one key, as a table has them.
  using Row = PartialTable::value_type;

  /// Key `key`'s partials lie so high [Hz] and hold these energies [J] now; `scale` says how loud that is.
  void show(int key, const Row& pitches, const Row& energies, const LevelScale& scale);
  /// Whose they are.
  [[nodiscard]] int key() const noexcept { return key_; }
  /// How many there are.
  [[nodiscard]] int partials() const;
  /// Partial n's bar (from 0): no height if one hears nothing of it.
  [[nodiscard]] juce::Rectangle<float> bar(int n) const;
  /// Partial n in numbers.
  [[nodiscard]] juce::String in_numbers(int n) const;

  void paint(juce::Graphics& g) override;                            ///< the overview's picture
  void mouseMove(const juce::MouseEvent& e) override;                ///< another partial
  void mouseExit(const juce::MouseEvent&) override { point_at(0); }  ///< back to the first

 private:
  /// This partial is the one in numbers.
  void point_at(int n);
  /// How far apart the bars stand [px].
  [[nodiscard]] float step() const;
  /// How high a level stands [px].
  [[nodiscard]] float level(float db) const;

  int key_ = kKeyA4;  ///< show()'s
  Row pitches_{};     ///< -
  Row energies_{};    ///< -
  LevelScale scale_;  ///< -
  int pointed_ = 0;   ///< the partial in numbers
};

}  // namespace bdsm::plugin::piano
