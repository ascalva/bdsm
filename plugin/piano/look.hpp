#pragma once
// -- Plugin / Look: the window's inks and letters, and JUCE's menus in them ---------------------------------
// OBJECT:    Ink, what each gray of the window is for; Style, its two looks, white on black and black on
//            white; tone_of(), any gray between the ground and the lines; mono(), serif() and italic(), its
//            letters; decimal(), write() and write_note(), how numbers, words and notes are written; and
//            Look, JUCE's look and feel with the inks in it: menus, tips, the field that one types into.
// INVARIANT: no color of the window stands anywhere but in look.cpp's one table, all of them are gray, and
//            use() changes all of them at once; no letter is smaller than 13 points.
// ENFORCED:  structural (the letters' functions give nothing smaller); test: test_plugin_window.cpp ("... the
//            two looks").
// SEE:       canvas.hpp (the figures, which know no color, only how much ink); rows.hpp (the controls, which
//            draw themselves); piano_editor.hpp (who has the look and its switch).
//
// The window has one ink on one ground. Every gray is a step from the ground to the ink:
//
//   ground                    what is empty
//   line                      what is chosen, set or sounding, and every value
//   word                      names
//   soft                      units, hints, what can be chosen
//   mid, hair, dim            what has no say; a line to slide along; a line that only divides
//
// The white look is the black one the other way round, with its steps chosen anew, since a gray that reads
// well on black does not on white. Words stand out from the ground by 4.5 to 1 or more in both.
//
// Letters. Numbers and names are in a typeface whose letters are all equally wide, so that a value that
// changes stays where it is: Menlo, which every Mac has. What stands for a quantity, as in a formula, is in
// the italics of STIX Two, a typeface for mathematics that has been on every Mac since 2020. Elsewhere JUCE's
// own typefaces serve. There is no font in the plug-in.

#include <cstdint>

#include <juce_gui_basics/juce_gui_basics.h>

namespace bdsm::plugin::piano {

/// What a gray is for (the overview), as a number that JUCE's looks and components know colors by.
enum class Ink : int {
  ground = 0x2bd5a00,  ///< what is empty
  line,                ///< what is chosen, set or sounding, and values
  word,                ///< names
  soft,                ///< units and hints
  mid,                 ///< what has no say
  hair,                ///< a line to slide along
  dim                  ///< a line that divides
};
inline constexpr int kInks = 7;  ///< how many there are

/// The two looks.
enum class Style : std::uint8_t {
  black,  ///< white lines on black
  white   ///< black ones on white
};

/// The color for `ink` where `on` stands.
[[nodiscard]] inline juce::Colour color_of(const juce::Component& on, Ink ink) {
  return on.findColour(static_cast<int>(ink));
}
/// The gray that lies `part` of the way from the ground (0) to the lines (1), where `on` stands.
[[nodiscard]] juce::Colour tone_of(const juce::Component& on, float part);

inline constexpr float kLetters = 13.0F;  ///< the size of nearly all letters, and the smallest one [points]
/// Letters of one width.
[[nodiscard]] juce::Font mono(float points = kLetters);
/// A book's letters, for titles and names of notes,
[[nodiscard]] juce::Font serif(float points);
/// and its italics, for what stands for a quantity.
[[nodiscard]] juce::Font italic(float points);

/// `text` in UTF-8, as JUCE has it.
[[nodiscard]] inline juce::String utf8(const char* text) { return juce::String::fromUTF8(text); }
/// A number with so many digits after the point, none if `digits` is 0 (JUCE's own takes that for as many as
/// there are). Its minus is a true one, and what rounds to nothing has none.
[[nodiscard]] juce::String decimal(double x, int digits);
/// `text`, cut off with three dots if it is wider than `wide` in this font [px].
[[nodiscard]] juce::String within(const juce::Font& font, const juce::String& text, float wide);
/// `text` from `x` on, or centered on it, or up to it, standing on the line at `y`.
void write(juce::Graphics& g, const juce::String& text, float x, float y, const juce::Font& font,
           juce::Colour color, juce::Justification where = juce::Justification::left);
/// A note's name in a book's letters, its middle at `x`: the letter, and close behind it its sharp or flat.
void write_note(juce::Graphics& g, const juce::String& name, float x, float y, juce::Colour color);

/// JUCE's own parts in these inks (the overview). For the message thread. It must outlive the components that
/// use it.
class Look final : public juce::LookAndFeel_V4 {
 public:
  /// In this style.
  explicit Look(Style style = Style::black) { use(style); }
  /// In that one from now on. A component has to be told: sendLookAndFeelChange().
  void use(Style style);
  /// The style that it has.
  [[nodiscard]] Style style() const noexcept { return style_; }

  /// A menu's lines.
  juce::Font getPopupMenuFont() override;
  /// Its ground, with a thin frame.
  void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override;
  /// One line: the one under the pointer is the other way round, the chosen one has a small disc.
  void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool divides, bool active,
                         bool over, bool chosen, bool has_more, const juce::String& text,
                         const juce::String& keys, const juce::Drawable* icon,
                         const juce::Colour* color) override;
  /// How much room it wants.
  void getIdealPopupMenuItemSize(const juce::String& text, bool divides, int asked_high, int& wide,
                                 int& high) override;
  /// No label within a menu's box: the row writes the choice itself (rows.hpp).
  void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override;
  /// All of the row is the slider's.
  juce::Slider::SliderLayout getSliderLayout(juce::Slider& slider) override;
  /// How large a tip is,
  juce::Rectangle<int> getTooltipBounds(const juce::String& tip, juce::Point<int> at,
                                        juce::Rectangle<int> area) override;
  /// and what it looks like.
  void drawTooltip(juce::Graphics& g, const juce::String& tip, int width, int height) override;
  /// Nothing around a field that one types into.
  void drawTextEditorOutline(juce::Graphics&, int, int, juce::TextEditor&) override {}

 private:
  /// A tip's words, in lines of a readable length.
  [[nodiscard]] juce::TextLayout tip_lines(const juce::String& tip) const;

  Style style_ = Style::black;  ///< use()'s
};

}  // namespace bdsm::plugin::piano
