#pragma once
// -- Plugin / Look: the window's colors, letters and controls -----------------------------------------------
// OBJECT:    Ink, what each color of the window is for; Style, the two looks that it has, a blueprint and ink
//            on paper; letters(), its one typeface; and Look, JUCE's look and feel in either style, with
//            controls as plain as a drawing's.
// INVARIANT: no color of the window stands anywhere but in look.cpp's one table, and use() changes all of
//            them at once; no letter is smaller than 11 points.
// ENFORCED:  structural (letters() gives nothing smaller); test: test_plugin_window.cpp ("... the two
//            looks"); review for the rest.
// SEE:       pen.hpp (who draws lines and words with them); piano_editor.hpp (who has the look and its
//            switch).
//
// The window looks like an engineer's drawing, because its piano is one. There are two of these looks, light
// lines on blue and dark ink on paper, and they differ in their colors alone:
//
//   ground   the sheet                      text, soft       words, and those that matter less
//   line     edges, and what is switched on  pair_a, pair_b   the microphones' two pairs, with everything
//   mid      strings, measures, frames                        that belongs to them
//   faint    what is hidden or far away      sound            a partial that sounds, the more the louder
//   grid     the squares behind it all
//
// A part of the window asks its own look for an ink, by JUCE's color numbers, so it needs to know neither the
// style nor the editor. The pairs' colors are far enough apart for the common and the rare kinds of color
// blindness, and stand 4.5 to 1 or better against the ground; every microphone has its letters besides.
//
// Letters. Every Mac has a narrow typeface that suits a drawing, Avenir Next Condensed. Elsewhere JUCE's own
// sans serves. There is no font in the plug-in.

#include <array>
#include <cstdint>

#include <juce_gui_basics/juce_gui_basics.h>

namespace bdsm::plugin::piano {

/// What a color is for (the overview), as a number that JUCE's looks and components know colors by.
enum class Ink : int {
  ground = 0x2bd5a00,  ///< the sheet
  line,                ///< edges, and what is switched on
  mid,                 ///< strings, measures, frames
  faint,               ///< what is hidden or far away, and how far a bar is drawn out
  grid,                ///< the squares
  text,                ///< words and numbers
  soft,                ///< words that matter less
  pair_a,              ///< the first pair of microphones
  pair_b,              ///< and the second one
  sound                ///< what sounds, a partial or a string: faint for a soft one
};
inline constexpr int kInks = 10;  ///< how many there are

/// The two looks.
enum class Style : std::uint8_t {
  blueprint,  ///< light lines on blue
  paper       ///< dark ink on paper
};

/// The color for `ink` where `on` stands.
[[nodiscard]] inline juce::Colour color_of(const juce::Component& on, Ink ink) {
  return on.findColour(static_cast<int>(ink));
}
/// The ink of the pair that microphone `mic` belongs to.
[[nodiscard]] constexpr Ink pair_ink(int mic) noexcept { return mic / 2 == 0 ? Ink::pair_a : Ink::pair_b; }

/// How heavy letters are.
enum class Weight : std::uint8_t {
  regular,  ///< words
  medium,   ///< what one reads off: numbers, choices
  bold      ///< titles, signs
};
inline constexpr float kSmallest = 11.0F;  ///< the smallest letters [points]
/// The window's typeface, `points` high but never less than kSmallest.
[[nodiscard]] juce::Font letters(float points, Weight weight = Weight::regular);

/// JUCE's controls as a drawing has them: thin frames, no shadows, no round corners. For the message thread.
/// It must outlive the components that use it.
class Look final : public juce::LookAndFeel_V4 {
 public:
  /// In this style.
  explicit Look(Style style = Style::blueprint) { use(style); }
  /// In that one from now on. A component has to be told: sendLookAndFeelChange().
  void use(Style style);
  /// The style that it has.
  [[nodiscard]] Style style() const noexcept { return style_; }

  /// A button's words.
  juce::Font getTextButtonFont(juce::TextButton& button, int height) override;
  /// A menu's choice, closed
  juce::Font getComboBoxFont(juce::ComboBox& box) override;
  /// and its lines, open.
  juce::Font getPopupMenuFont() override;
  /// Every label, those of JUCE's own list of parameters too, in the window's typeface and its own size.
  juce::Font getLabelFont(juce::Label& label) override;
  /// The words in a bar.
  juce::Label* createSliderTextBox(juce::Slider& slider) override;
  /// A frame, full if it is on.
  void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& ground, bool over,
                            bool down) override;
  /// A box to tick and its words.
  void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool over, bool down) override;
  /// A line under the choice, and a small arrow.
  void drawComboBox(juce::Graphics& g, int width, int height, bool down, int x, int y, int w, int h,
                    juce::ComboBox& box) override;
  /// The choice's place on it.
  void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override;
  /// A bar as a frame that is filled so far; other sliders as JUCE has them.
  void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float at, float lowest,
                        float highest, juce::Slider::SliderStyle kind, juce::Slider& slider) override;
  /// How large a tip is,
  juce::Rectangle<int> getTooltipBounds(const juce::String& tip, juce::Point<int> at,
                                        juce::Rectangle<int> within) override;
  /// and what it looks like.
  void drawTooltip(juce::Graphics& g, const juce::String& tip, int width, int height) override;

 private:
  /// A tip's words, in lines of a readable length.
  [[nodiscard]] juce::TextLayout tip_lines(const juce::String& tip) const;

  Style style_ = Style::blueprint;  ///< use()'s
};

}  // namespace bdsm::plugin::piano
