#pragma once
// -- Plugin / Pen: the few kinds of lines, marks and words that an engineer's drawing has -------------------
// OBJECT:    Pen, JUCE's Graphics with the inks of a component's look in hand: lines of three weights, dashed
//            ones of four kinds, hatching, words, arrows, and a measure between two points.
// INVARIANT: a line means one thing wherever it is drawn (below); a measure can be read however short it is.
// ENFORCED:  review: the window as an image (test_plugin_window.cpp, "[.window-image]").
// SEE:       look.hpp (inks and letters); piano_lines.hpp, sheet.hpp and mic_view.hpp (who draws with it).
//
// What a line says:
//
//   thick                an edge that one sees, or that is cut
//   middle, thin         an edge farther back; a string; a measure
//   - - - - -   hidden   an edge that something covers: the ribs under the board
//   -- - -- -   center   a middle or a path: the line in which the hammers strike
//   -- - - --   phantom  a part that is really elsewhere: the open lid over the plan
//   . . . . .   tie      the same point in two views
//
// A measure is a thin line between two arrows with a number, over the line if it lies level, to the left of
// it and turned if it stands. If the two points are close together the arrows come from outside and the
// number stands beyond the second one.

#include <cstdint>

#include <juce_gui_basics/juce_gui_basics.h>

#include "look.hpp"

namespace bdsm::plugin::piano {

/// The kinds of dashed lines (the overview).
enum class Dashes : std::uint8_t {
  hidden,   ///< an edge that something covers
  center,   ///< a middle or a path
  phantom,  ///< a part that is really elsewhere
  tie       ///< the same point in two views
};

/// What a drawing is drawn with (the overview), for as long as one paint() takes. All places are in pixels.
class Pen {
 public:
  using Point = juce::Point<float>;       ///< a place [px]
  using Area = juce::Rectangle<float>;    ///< a rectangle [px]
  static constexpr float kThick = 1.9F;   ///< an edge [px]
  static constexpr float kMiddle = 1.2F;  ///< one farther back [px]
  static constexpr float kThin = 0.8F;    ///< a measure [px]

  /// Draws into `graphics` with the inks of `on`. Both must outlive it.
  Pen(juce::Graphics& graphics, const juce::Component& on) noexcept : g_(graphics), on_(on) {}

  /// The color for an ink.
  [[nodiscard]] juce::Colour operator[](Ink ink) const { return color_of(on_, ink); }
  /// JUCE's own, for what a pen has no word for.
  [[nodiscard]] juce::Graphics& graphics() const noexcept { return g_; }

  /// A straight line.
  void line(Point a, Point b, juce::Colour c, float thick = kThin) const;
  /// A line along `path`.
  void stroke(const juce::Path& path, juce::Colour c, float thick = kThin) const;
  /// The same, dashed.
  void dashed(const juce::Path& path, Dashes kind, juce::Colour c, float thick = kThin) const;
  /// And straight.
  void dashed(Point a, Point b, Dashes kind, juce::Colour c, float thick = kThin) const;
  /// Thin lines askew over all of `inside`: it is cut there.
  void hatch(const juce::Path& inside, juce::Colour c) const;
  /// The head of an arrow that points along `way`, which has the length one.
  void arrow(Point tip, Point way, juce::Colour c) const;
  /// Words in one line, `points` high.
  void words(const juce::String& text, Area in, juce::Justification where, juce::Colour c,
             float points = kSmallest, Weight weight = Weight::regular) const;
  /// How wide such words are [px].
  [[nodiscard]] static float width(const juce::String& text, float points = kSmallest,
                                   Weight weight = Weight::regular);
  /// A measure from one point to another on one level or one above the other, with `number` (the overview):
  /// over its middle, or so many pixels `aside`, toward the second point.
  void measure(Point from, Point to, const juce::String& number, juce::Colour c, float aside = 0.0F) const;

 private:
  juce::Graphics& g_;          ///< where it draws
  const juce::Component& on_;  ///< whose inks
};

}  // namespace bdsm::plugin::piano
