#pragma once
// -- Plugin / PartialStems: the partials of one key, side by side -------------------------------------------
// OBJECT:    PartialStems, a picture of one key's partials: a stem for each, as high as it is loud, and one
//            of them in numbers, the one under the pointer.
// INVARIANT: there is a stem for every partial that the key has, the first at the left, and none for others;
//            a stem's height goes by LevelScale; the picture keeps nothing but what show() said last.
// ENFORCED:  test: test_plugin_strings.cpp ("strings: the stems of one key").
// SEE:       key_tables.hpp (how loud what is); column.hpp (where it stands); piano_editor.hpp (which key it
//            is); rows.hpp (the lines on which its words stand).
//
//        partials of A2                 -12 dB      which key, and how loud the one in numbers is
//        3  330.4 Hz  +0.6 over 3 x 110.0           that one: its number, its pitch, and how far it is off
//    0   ----------------------------------
//        |  o
//        |  |  o
//  -20   -------------o--------------------
//        |  |  |  |   |  o   o
//  -40   ----------------------------------
//        |  |  |  |   |  |   |  o  o
//  -60   ----------------------------------
//        1                          10    20
//
// The numbers. A flexible string's partials would lie at whole multiples of the first. A piano's strings are
// stiff, so they lie higher, and the higher the more so: the second line says how many cents the partial lies
// over that multiple.

#include <juce_gui_basics/juce_gui_basics.h>

#include "key_tables.hpp"

namespace bdsm::plugin::piano {

/// The stems (the overview). For the message thread.
class PartialStems final : public juce::Component, public juce::SettableTooltipClient {
 public:
  /// A number for each partial of one key, as a table has them.
  using Row = PartialTable::value_type;

  /// Key `key`'s partials lie so high [Hz] and hold these energies [J] now; `scale` says how loud that is.
  void show(int key, const Row& pitches, const Row& energies, const LevelScale& scale);
  /// Whose they are.
  [[nodiscard]] int key() const noexcept { return key_; }
  /// How many there are.
  [[nodiscard]] int partials() const;
  /// Partial n's stem (from 0), from its foot up: no length if one hears nothing of it.
  [[nodiscard]] juce::Line<float> stem(int n) const;
  /// Partial n's place and pitch in words.
  [[nodiscard]] juce::String in_numbers(int n) const;
  /// And how loud it is; nothing if one doesn't hear it.
  [[nodiscard]] juce::String level_of(int n) const;

  void paint(juce::Graphics& g) override;                            ///< the words, the scale, the stems
  void mouseMove(const juce::MouseEvent& e) override;                ///< the nearest one in numbers
  void mouseExit(const juce::MouseEvent&) override { point_at(0); }  ///< back to the first

 private:
  /// This partial is the one in numbers.
  void point_at(int n);
  /// How far apart the stems stand [px].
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
