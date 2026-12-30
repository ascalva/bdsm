// -- Plugin / Look: its colors, and how a control is drawn --------------------------------------------------
// OBJECT:    Look, letters() (look.hpp), and the table of all colors.
// INVARIANT: that header's.
// ENFORCED:  test: as look.hpp says.
// SEE:       look.hpp (what each ink is for).

#include "look.hpp"

#include <algorithm>
#include <cstddef>

#include <juce_audio_utils/juce_audio_utils.h>

namespace bdsm::plugin::piano {

namespace {

/// The inks of one style, in Ink's order (0xffRRGGBB).
using Inks = std::array<juce::uint32, kInks>;
/// Light lines on blue.
constexpr Inks kBlueprint{0xff0f2b46, 0xffdbe9f6, 0xff8db0cf, 0xff3a6189, 0xff153453,
                          0xffeef5fb, 0xffa9c4dc, 0xffff9a8a, 0xff4fd8c8, 0xffffe27a};
/// Dark ink on paper.
constexpr Inks kPaper{0xfff7f3e9, 0xff1c2733, 0xff66727d, 0xffb9b3a2, 0xffece7d9,
                      0xff141c25, 0xff525e69, 0xff1d5fae, 0xff567200, 0xffb02a1a};

constexpr float kControl = 12.0F;  ///< the letters on a control [points]
constexpr float kThin = 1.0F;      ///< a frame's line [px]

}  // namespace

/// A Mac knows the three weights by name, JUCE's sans only plain and bold.
juce::Font letters(float points, Weight weight) {
  points = std::max(points, kSmallest);
#if JUCE_MAC
  constexpr std::array<const char*, 3> kNames{"Regular", "Medium", "Demi Bold"};
  return juce::Font(juce::FontOptions()
                        .withName("Avenir Next Condensed")
                        .withStyle(kNames[static_cast<std::size_t>(weight)])
                        .withPointHeight(points));
#else
  return juce::Font(
      juce::FontOptions().withStyle(weight == Weight::regular ? "Regular" : "Bold").withPointHeight(points));
#endif
}

/// The inks under their own numbers, and what JUCE's controls make of them under JUCE's.
void Look::use(Style style) {
  style_ = style;
  const Inks& inks = style == Style::blueprint ? kBlueprint : kPaper;
  for (int i = 0; i < kInks; ++i)
    setColour(static_cast<int>(Ink::ground) + i, juce::Colour(inks[static_cast<std::size_t>(i)]));
  const auto c = [this](Ink ink) { return findColour(static_cast<int>(ink)); };
  const juce::Colour none(0x00000000), field = c(Ink::faint).withAlpha(0.45F);
  // JUCE's order: the window, a control, a menu, a frame, words, what is filled, words on what is lit, what
  // is lit, a menu's words.
  setColourScheme({c(Ink::ground), c(Ink::ground), c(Ink::ground), c(Ink::faint), c(Ink::text), field,
                   c(Ink::ground), c(Ink::line), c(Ink::text)});
  const auto put = [this](std::initializer_list<int> which, juce::Colour color) {
    for (const int id : which) setColour(id, color);
  };
  put({juce::ComboBox::backgroundColourId, juce::TextButton::buttonColourId,
       juce::Slider::textBoxOutlineColourId, juce::Slider::textBoxBackgroundColourId,
       juce::Label::outlineWhenEditingColourId},
      none);
  put({juce::ComboBox::outlineColourId, juce::ToggleButton::tickDisabledColourId}, c(Ink::faint));
  put({juce::ComboBox::arrowColourId, juce::ScrollBar::thumbColourId}, c(Ink::mid));
  put({juce::Slider::trackColourId}, field);
  put({juce::Slider::thumbColourId, juce::ToggleButton::tickColourId, juce::TextButton::buttonOnColourId,
       juce::TooltipWindow::outlineColourId},
      c(Ink::line));
  put({juce::TextButton::textColourOnId, juce::TooltipWindow::backgroundColourId,
       juce::Label::backgroundWhenEditingColourId, juce::TextEditor::backgroundColourId},
      c(Ink::ground));
  put({juce::TextButton::textColourOffId, juce::ToggleButton::textColourId, juce::TooltipWindow::textColourId,
       juce::Label::textColourId, juce::Label::textWhenEditingColourId, juce::TextEditor::textColourId,
       juce::CaretComponent::caretColourId, juce::Slider::textBoxTextColourId},
      c(Ink::text));
  put({juce::TextEditor::highlightColourId}, c(Ink::faint));
  put({juce::TextEditor::highlightedTextColourId}, c(Ink::text));
  // The row of keys draws itself (key_row.hpp), but its base fills the ground.
  put({juce::MidiKeyboardComponent::whiteNoteColourId, juce::MidiKeyboardComponent::shadowColourId},
      c(Ink::ground));
}

// ===========================================================================================================
// Letters
// ===========================================================================================================

/// All alike, whatever the button's height.
juce::Font Look::getTextButtonFont(juce::TextButton&, int) { return letters(kControl, Weight::medium); }
/// Likewise.
juce::Font Look::getComboBoxFont(juce::ComboBox&) { return letters(kControl, Weight::medium); }
/// A little larger: there is room.
juce::Font Look::getPopupMenuFont() { return letters(kControl + 1.0F, Weight::regular); }
/// JUCE's size stands for the whole height of a line, which is a third more than that of the letters.
juce::Font Look::getLabelFont(juce::Label& label) {
  const juce::Font has = label.getFont();
  if (has.getTypefaceName() == letters(kControl).getTypefaceName()) return has;
  return letters(has.getHeightInPoints(), has.isBold() ? Weight::bold : Weight::regular);
}
/// JUCE's label with our letters in it.
juce::Label* Look::createSliderTextBox(juce::Slider& slider) {
  juce::Label* const box = juce::LookAndFeel_V4::createSliderTextBox(slider);
  box->setFont(letters(kControl, Weight::medium));
  return box;
}

/// Broken where a tip gets wider than a hand's breadth.
juce::TextLayout Look::tip_lines(const juce::String& tip) const {
  juce::AttributedString words;
  words.setJustification(juce::Justification::centredLeft);
  words.append(tip, letters(kControl), findColour(juce::TooltipWindow::textColourId));
  juce::TextLayout lines;
  lines.createLayoutWithBalancedLineLengths(words, 340.0F);
  return lines;
}

// ===========================================================================================================
// Controls
// ===========================================================================================================

/// A frame. What is on is full of its color; what the pointer is over is a little fuller than the rest.
void Look::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& ground,
                                bool over, bool down) {
  const juce::Rectangle<float> all = button.getLocalBounds().toFloat().reduced(0.5F);
  g.setColour(ground);
  g.fillRect(all);
  if ((over || down) && !button.getToggleState()) {
    g.setColour(findColour(static_cast<int>(Ink::faint)).withAlpha(down ? 0.8F : 0.4F));
    g.fillRect(all);
  }
  g.setColour(button.getToggleState() ? ground : findColour(static_cast<int>(Ink::mid)));
  g.drawRect(all, kThin);
}

/// As on a form: a box, and a cross in it. All of it is pale where there is nothing to choose.
void Look::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool over, bool) {
  constexpr float kBox = 11.0F;
  const float ink = button.isEnabled() ? 1.0F : 0.5F;
  const float middle = 0.5F * static_cast<float>(button.getHeight());
  const juce::Rectangle<float> box(1.0F, middle - 0.5F * kBox, kBox, kBox);
  const Ink edge = over && button.isEnabled() ? Ink::line : Ink::mid;
  g.setColour(findColour(static_cast<int>(edge)).withMultipliedAlpha(ink));
  g.drawRect(box, kThin);
  if (button.getToggleState()) {
    g.setColour(button.findColour(juce::ToggleButton::tickColourId).withMultipliedAlpha(ink));
    const juce::Rectangle<float> in = box.reduced(2.5F);
    g.drawLine(juce::Line<float>(in.getTopLeft(), in.getBottomRight()), 1.6F);
    g.drawLine(juce::Line<float>(in.getTopRight(), in.getBottomLeft()), 1.6F);
  }
  g.setColour(button.findColour(juce::ToggleButton::textColourId).withMultipliedAlpha(ink));
  g.setFont(letters(kControl));
  g.drawText(button.getButtonText(), button.getLocalBounds().withTrimmedLeft(17),
             juce::Justification::centredLeft, false);
}

/// Nothing around the choice but a line to write on.
void Look::drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int,
                        juce::ComboBox& box) {
  const float right = static_cast<float>(width), low = static_cast<float>(height);
  g.fillAll(box.findColour(juce::ComboBox::backgroundColourId));
  g.setColour(box.findColour(juce::ComboBox::outlineColourId));
  g.drawLine(0.0F, low - 1.5F, right, low - 1.5F, kThin);
  juce::Path arrow;
  arrow.addTriangle({right - 11.0F, 0.5F * low - 2.0F}, {right - 3.0F, 0.5F * low - 2.0F},
                    {right - 7.0F, 0.5F * low + 3.0F});
  g.setColour(
      box.findColour(juce::ComboBox::arrowColourId).withMultipliedAlpha(box.isEnabled() ? 1.0F : 0.4F));
  g.fillPath(arrow);
}
/// From the left edge to the arrow.
void Look::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
  label.setBounds(0, 0, box.getWidth() - 12, box.getHeight() - 1);
  label.setBorderSize({0, 2, 0, 0});
  label.setMinimumHorizontalScale(0.85F);
  label.setFont(getComboBoxFont(box));
}

/// The words in the middle are a label of the slider's own.
void Look::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float at, float lowest,
                            float highest, juce::Slider::SliderStyle kind, juce::Slider& slider) {
  if (kind != juce::Slider::LinearBar) {
    juce::LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, at, lowest, highest, kind, slider);
    return;
  }
  const auto all = juce::Rectangle<int>(x, y, width, height).toFloat().reduced(0.5F);
  g.setColour(slider.findColour(juce::Slider::trackColourId));
  g.fillRect(all.withRight(std::clamp(at, all.getX(), all.getRight())));
  g.setColour(findColour(static_cast<int>(slider.isMouseOverOrDragging(true) ? Ink::mid : Ink::faint)));
  g.drawRect(all, kThin);
}

/// Beside the pointer, toward the middle of the window.
juce::Rectangle<int> Look::getTooltipBounds(const juce::String& tip, juce::Point<int> at,
                                            juce::Rectangle<int> within) {
  const juce::TextLayout lines = tip_lines(tip);
  const int w = juce::roundToInt(lines.getWidth()) + 18, h = juce::roundToInt(lines.getHeight()) + 12;
  const int x = at.x > within.getCentreX() ? at.x - w - 12 : at.x + 18;
  const int y = at.y > within.getCentreY() ? at.y - h - 6 : at.y + 14;
  return juce::Rectangle<int>(x, y, w, h).constrainedWithin(within);
}
/// A frame with words.
void Look::drawTooltip(juce::Graphics& g, const juce::String& tip, int width, int height) {
  const juce::Rectangle<int> all(width, height);
  g.fillAll(findColour(juce::TooltipWindow::backgroundColourId));
  g.setColour(findColour(juce::TooltipWindow::outlineColourId));
  g.drawRect(all, 1);
  tip_lines(tip).draw(g, all.reduced(9, 6).toFloat());
}

}  // namespace bdsm::plugin::piano
