// -- Plugin / Look: its grays, its letters, and how a menu is drawn -----------------------------------------
// OBJECT:    Look, and the functions beside it (look.hpp), and the table of all grays.
// INVARIANT: that header's.
// ENFORCED:  test: as look.hpp says.
// SEE:       look.hpp (what each ink is for).

#include "look.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>

#include "rows.hpp"

namespace bdsm::plugin::piano {

namespace {

/// The inks of one style, in Ink's order (0xffRRGGBB).
using Inks = std::array<juce::uint32, kInks>;
/// White on black.
constexpr Inks kBlack{0xff070707, 0xfff4f4f4, 0xffd2d2d2, 0xff949494, 0xff6c6c6c, 0xff3d3d3d, 0xff262626};
/// Black on white.
constexpr Inks kWhite{0xfff5f5f5, 0xff0b0b0b, 0xff2c2c2c, 0xff5e5e5e, 0xff8a8a8a, 0xffbdbdbd, 0xffdcdcdc};

constexpr int kItemHigh = 26;       ///< a menu's line [px]
constexpr int kItemText = 26;       ///< where its words begin [px]
constexpr float kTipWide = 340.0F;  ///< the longest line of a tip [px]

/// A typeface that every Mac has, and what stands for it elsewhere.
juce::Font letters(const char* name, const char* style, const juce::String& otherwise, float points) {
  juce::FontOptions options;
#if JUCE_MAC
  juce::ignoreUnused(otherwise);
  options = options.withName(name);
#else
  juce::ignoreUnused(name);
  options = options.withName(otherwise);
#endif
  return juce::Font(options.withStyle(style).withPointHeight(std::max(points, kLetters)));
}

}  // namespace

// ===========================================================================================================
// Inks and letters
// ===========================================================================================================

/// In a straight line: the figures' tones are made for it.
juce::Colour tone_of(const juce::Component& on, float part) {
  return color_of(on, Ink::ground).interpolatedWith(color_of(on, Ink::line), part);
}

/// Menlo is on every Mac; elsewhere it is whatever JUCE takes for letters of one width.
juce::Font mono(float points) {
  return letters("Menlo", "Regular", juce::Font::getDefaultMonospacedFontName(), points);
}
/// STIX Two Text comes with macOS. It is made for papers with formulas in them.
juce::Font serif(float points) {
  return letters("STIX Two Text", "Regular", juce::Font::getDefaultSerifFontName(), points);
}
/// Its slanted cut, in which formulas write their quantities.
juce::Font italic(float points) {
  return letters("STIX Two Text", "Italic", juce::Font::getDefaultSerifFontName(), points);
}

/// JUCE takes 0 digits to mean as many as there are. The minus is the long one that numbers have, and what
/// reads as zero has none.
juce::String decimal(double x, int digits) {
  const double much = std::abs(x);
  const juce::String t =
      digits > 0 ? juce::String(much, digits) : juce::String(static_cast<juce::int64>(std::llround(much)));
  return x < 0.0 && t.containsAnyOf("123456789") ? utf8("\xe2\x88\x92") + t : t;
}

/// By as many letters as fit beside the dots.
juce::String within(const juce::Font& font, const juce::String& text, float wide) {
  const auto takes = [&font](const juce::String& t) {
    return juce::GlyphArrangement::getStringWidth(font, t);
  };
  if (takes(text) <= wide) return text;
  const juce::String dots = utf8("\xe2\x80\xa6");
  juce::String part = text;
  while (part.isNotEmpty() && takes(part + dots) > wide) part = part.dropLastCharacters(1);
  return part.trimEnd() + dots;
}

/// JUCE's own, with everything in one line.
void write(juce::Graphics& g, const juce::String& text, float x, float y, const juce::Font& font,
           juce::Colour color, juce::Justification where) {
  juce::GlyphArrangement glyphs;
  glyphs.addLineOfText(font, text, x, y);
  if (!where.testFlags(juce::Justification::left)) {
    const float wide = juce::GlyphArrangement::getStringWidth(font, text);
    const float back = where.testFlags(juce::Justification::right) ? wide : 0.5F * wide;
    glyphs.moveRangeOfGlyphs(0, -1, -back, 0.0F);
  }
  g.setColour(color);
  glyphs.draw(g);
}

/// By the ink of the two: few typefaces have a flat, and the one that JUCE finds for it leaves a gap before
/// it.
void write_note(juce::Graphics& g, const juce::String& name, float x, float y, juce::Colour color) {
  const auto ink_of = [](const juce::String& text) {
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(serif(18.0F), text, 0.0F, 0.0F);
    juce::Path ink;
    glyphs.createPath(ink);
    return ink;
  };
  juce::Path note = ink_of(name.substring(0, 1));
  if (name.length() > 1) {
    const juce::Path sign = ink_of(name.substring(1));
    note.addPath(sign, juce::AffineTransform::translation(
                           note.getBounds().getRight() + 1.2F - sign.getBounds().getX(), 0.0F));
  }
  g.setColour(color);
  g.fillPath(note, juce::AffineTransform::translation(x - note.getBounds().getCentreX(), y));
}

/// The inks under their own numbers, and what JUCE's parts make of them under JUCE's.
void Look::use(Style style) {
  style_ = style;
  const Inks& inks = style == Style::black ? kBlack : kWhite;
  for (int i = 0; i < kInks; ++i)
    setColour(static_cast<int>(Ink::ground) + i, juce::Colour(inks[static_cast<std::size_t>(i)]));
  const auto c = [this](Ink ink) { return findColour(static_cast<int>(ink)); };
  // JUCE's order: the window, a control, a menu, a frame, words, what is filled, words on what is lit, what
  // is lit, a menu's words.
  setColourScheme({c(Ink::ground), c(Ink::ground), c(Ink::ground), c(Ink::hair), c(Ink::word), c(Ink::hair),
                   c(Ink::ground), c(Ink::line), c(Ink::line)});
  const auto put = [this](std::initializer_list<int> which, juce::Colour color) {
    for (const int id : which) setColour(id, color);
  };
  put({juce::PopupMenu::backgroundColourId, juce::TextEditor::backgroundColourId,
       juce::TooltipWindow::backgroundColourId},
      c(Ink::ground));
  put({juce::TextEditor::textColourId, juce::CaretComponent::caretColourId}, c(Ink::line));
  put({juce::TextEditor::highlightColourId, juce::TooltipWindow::outlineColourId}, c(Ink::hair));
  put({juce::TextEditor::highlightedTextColourId}, c(Ink::line));
  put({juce::TooltipWindow::textColourId}, c(Ink::word));
}

// ===========================================================================================================
// Menus
// ===========================================================================================================

/// Menus speak as the rows do.
juce::Font Look::getPopupMenuFont() { return mono(); }

/// The window's own ground, with a fine line around it, since a menu lies over other things.
void Look::drawPopupMenuBackground(juce::Graphics& g, int width, int height) {
  g.fillAll(findColour(static_cast<int>(Ink::ground)));
  g.setColour(findColour(static_cast<int>(Ink::hair)));
  g.drawRect(0, 0, width, height, 1);
}

/// The window's menus have no shortcuts, no pictures, and no menus within them.
void Look::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool divides, bool active,
                             bool over, bool chosen, bool, const juce::String& text, const juce::String&,
                             const juce::Drawable*, const juce::Colour*) {
  const auto c = [this](Ink ink) { return findColour(static_cast<int>(ink)); };
  if (divides) {
    g.setColour(c(Ink::dim));
    g.fillRect(area.withSizeKeepingCentre(area.getWidth() - 20, 1));
    return;
  }
  const bool lit = over && active;
  if (lit) {
    g.setColour(c(Ink::line));
    g.fillRect(area.reduced(1, 0));
  }
  const juce::Colour ink = c(lit ? Ink::ground : !active ? Ink::mid : chosen ? Ink::line : Ink::word);
  const auto y = static_cast<float>(area.getCentreY());
  if (chosen) {
    g.setColour(ink);
    g.fillEllipse(
        juce::Rectangle<float>(5.0F, 5.0F).withCentre({static_cast<float>(area.getX()) + 14.0F, y}));
  }
  write(g, text, static_cast<float>(area.getX() + kItemText), y + 4.5F, mono(), ink);
}

/// As wide as its words, with room for the mark before them.
void Look::getIdealPopupMenuItemSize(const juce::String& text, bool divides, int, int& wide, int& high) {
  high = divides ? 9 : kItemHigh;
  wide = kItemText + juce::roundToInt(juce::GlyphArrangement::getStringWidth(mono(), text)) + 18;
}

/// JUCE's label would stand on a line of its own.
void Look::positionComboBoxText(juce::ComboBox&, juce::Label& label) { label.setBounds({}); }

/// The part along which a hand slides: under it lies the line of the row (rows.hpp).
juce::Slider::SliderLayout Look::getSliderLayout(juce::Slider& slider) {
  juce::Slider::SliderLayout layout;
  const int from = juce::roundToInt(line_of(slider).getStartX()),
            to = juce::roundToInt(line_of(slider).getEndX());
  layout.sliderBounds = {from, 0, to - from, slider.getHeight()};
  return layout;
}

// ===========================================================================================================
// Tips
// ===========================================================================================================

/// Broken where a tip gets wider than a hand's breadth.
juce::TextLayout Look::tip_lines(const juce::String& tip) const {
  juce::AttributedString words;
  words.setJustification(juce::Justification::centredLeft);
  words.setLineSpacing(3.0F);
  words.append(tip, mono(), findColour(juce::TooltipWindow::textColourId));
  juce::TextLayout lines;
  lines.createLayoutWithBalancedLineLengths(words, kTipWide);
  return lines;
}

/// Beside the pointer, toward the middle of the window.
juce::Rectangle<int> Look::getTooltipBounds(const juce::String& tip, juce::Point<int> at,
                                            juce::Rectangle<int> area) {
  const juce::TextLayout lines = tip_lines(tip);
  const int w = juce::roundToInt(lines.getWidth()) + 24, h = juce::roundToInt(lines.getHeight()) + 18;
  const int x = at.x > area.getCentreX() ? at.x - w - 12 : at.x + 18;
  const int y = at.y > area.getCentreY() ? at.y - h - 8 : at.y + 18;
  return juce::Rectangle<int>(x, y, w, h).constrainedWithin(area);
}
/// The same lines that getTooltipBounds() has measured.
void Look::drawTooltip(juce::Graphics& g, const juce::String& tip, int width, int height) {
  const juce::Rectangle<int> all(width, height);
  g.fillAll(findColour(juce::TooltipWindow::backgroundColourId));
  g.setColour(findColour(juce::TooltipWindow::outlineColourId));
  g.drawRect(all, 1);
  tip_lines(tip).draw(g, all.reduced(12, 9).toFloat());
}

}  // namespace bdsm::plugin::piano
