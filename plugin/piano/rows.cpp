// -- Plugin / Rows: how the controls are drawn --------------------------------------------------------------
// OBJECT:    the rows of rows.hpp.
// INVARIANT: that header's.
// ENFORCED:  test: as rows.hpp says.
// SEE:       rows.hpp (the lines on which all of it lies).

#include "rows.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace bdsm::plugin::piano {

namespace {

constexpr float kHandle = 3.0F, kHandleHigh = 13.0F;  ///< a handle's width and height [px]
constexpr float kTick = 7.0F;                         ///< the usual value's tick [px]
constexpr float kGap = 6.0F;                          ///< between a value and its unit [px]
constexpr float kChevron = 8.0F;                      ///< the width of a menu's small arrow [px]

/// A row's whole width [px].
float wide(const juce::Component& c) { return static_cast<float>(c.getWidth()); }
/// The ink of something that has a say, or the ink of what has none.
juce::Colour ink_if(const juce::Component& on, Ink ink) {
  return color_of(on, on.isEnabled() ? ink : Ink::mid);
}
/// A sign that opens a menu, up to `right`.
void draw_chevron(juce::Graphics& g, const juce::Component& on, float right) {
  juce::Path p;
  p.startNewSubPath(right - kChevron, kRowBase - 6.5F);
  p.lineTo(right - 0.5F * kChevron, kRowBase - 2.5F);
  p.lineTo(right, kRowBase - 6.5F);
  g.setColour(ink_if(on, Ink::soft));
  g.strokePath(p, juce::PathStrokeType(1.0F));
}

}  // namespace

/// Half a handle shorter at both ends than what is drawn, so that the handle stays on the line.
juce::Line<float> line_of(const juce::Component& slider) {
  return {kRowName + 0.5F * kHandle, kRowLine, wide(slider) - 0.5F * kHandle, kRowLine};
}

// ===========================================================================================================
// What all rows have
// ===========================================================================================================

/// The sign slanted, as a formula would write it.
void RowName::draw(juce::Graphics& g, const juce::Component& on) const {
  if (sign.isNotEmpty()) write(g, sign, 0.0F, kRowBase, italic(18.0F), ink_if(on, Ink::word));
  write(g, name, kRowName, kRowBase, mono(), ink_if(on, Ink::word));
}

/// From the right to the left: the unit ends at the edge, so the values of all rows end one below the other
/// as far as their units are equally wide.
float RowName::draw_value(juce::Graphics& g, const juce::Component& on, const juce::String& value,
                          const juce::String& unit, float right) {
  const juce::Font font = mono();
  const float units = unit.isEmpty() ? 0.0F : juce::GlyphArrangement::getStringWidth(font, unit) + kGap;
  if (unit.isNotEmpty())
    write(g, unit, right, kRowBase, font, ink_if(on, Ink::soft), juce::Justification::right);
  write(g, value, right - units, kRowBase, font, ink_if(on, Ink::line), juce::Justification::right);
  return units + juce::GlyphArrangement::getStringWidth(font, value);
}

/// At the height of the sliders' lines, but fainter: there is nothing to take hold of.
void RowName::draw_foot(juce::Graphics& g, const juce::Component& on) {
  g.setColour(color_of(on, Ink::dim));
  g.fillRect(kRowName, kRowLine - 0.5F, wide(on) - kRowName, 1.0F);
}

// ===========================================================================================================
// A number
// ===========================================================================================================

/// A drag begins where the handle is: see mouseDown(). The wheel belongs to whoever scrolls past.
SlideRow::SlideRow(RowName name, juce::String unit, int digits, double times)
    : juce::Slider(juce::Slider::LinearHorizontal, juce::Slider::NoTextBox),
      name_(std::move(name)),
      unit_(std::move(unit)),
      digits_(digits),
      times_(times) {
  setTitle(name_.name);
  setScrollWheelEnabled(false);
}

/// Without steps: how a value is rounded is the business of whoever takes it.
void SlideRow::range(double least, double most, double usual) {
  setRange(least, most, 0.0);
  setDoubleClickReturnValue(true, usual);
}

/// say()'s words, or the number with the constructor's digits.
juce::String SlideRow::text() const {
  return words_ ? words_(getValue()) : decimal(times_ * getValue(), digits_);
}

/// The line in three layers: all of it faint, the tick at the usual value, and bright the way from there to
/// the handle. While a field is open it stands where the value would.
void SlideRow::paint(juce::Graphics& g) {
  name_.draw(g, *this);
  if (field_ == nullptr) RowName::draw_value(g, *this, text(), unit_, wide(*this));
  const juce::Line<float> line = line_of(*this);
  const auto x_of = [&](double value) {
    const auto part = static_cast<float>(valueToProportionOfLength(getRange().clipValue(value)));
    return line.getStartX() + part * (line.getEndX() - line.getStartX());
  };
  const float usual = x_of(getDoubleClickReturnValue()), now = x_of(getValue());
  g.setColour(color_of(*this, isEnabled() ? Ink::hair : Ink::dim));
  g.fillRect(kRowName, kRowLine - 0.5F, wide(*this) - kRowName, 1.0F);
  g.setColour(color_of(*this, isEnabled() ? Ink::mid : Ink::hair));
  g.fillRect(usual - 0.5F, kRowLine - 0.5F * kTick, 1.0F, kTick);
  g.setColour(ink_if(*this, Ink::line));
  g.fillRect(std::min(usual, now), kRowLine - 0.5F, std::abs(now - usual), 1.0F);
  g.fillRect(now - 0.5F * kHandle, kRowLine - 0.5F * kHandleHigh, kHandle, kHandleHigh);
}

/// On the line the handle jumps to the pointer; on the words above it stays, and follows a quarter as far.
void SlideRow::mouseDown(const juce::MouseEvent& e) {
  setSliderSnapsToMousePosition(e.position.y >= kWordsFoot);
  setMouseDragSensitivity(juce::roundToInt(4.0F * line_of(*this).getLength()));  // where it doesn't
  juce::Slider::mouseDown(e);
}

/// On the value: where it is written, and a little around it.
void SlideRow::mouseDoubleClick(const juce::MouseEvent& e) {
  const float words = juce::GlyphArrangement::getStringWidth(mono(), text() + " " + unit_) + 10.0F;
  if (isEnabled() && e.position.y < kWordsFoot && e.position.x > wide(*this) - words)
    open_field();
  else
    juce::Slider::mouseDoubleClick(e);
}

/// Over the value, on the same line. Return or a click elsewhere takes the number, escape leaves things as
/// they were.
void SlideRow::open_field() {
  field_ = std::make_unique<juce::TextEditor>();
  juce::TextEditor& f = *field_;
  f.setFont(mono());
  f.setJustification(juce::Justification::centredRight);
  f.setBorder({});
  f.setIndents(0, 0);
  f.setTitle(name_.name);
  f.setText(text().replaceCharacter(0x2212, '-'), juce::dontSendNotification);
  addAndMakeVisible(f);
  f.setBounds(getWidth() - 130, juce::roundToInt(kRowBase) - 15, 130, 20);
  f.selectAll();
  // The field goes only when its own callback is over.
  const auto close = [this](bool take) {
    if (field_ == nullptr) return;
    const juce::String typed = field_->getText();
    juce::MessageManager::callAsync([old = std::shared_ptr<juce::TextEditor>(field_.release())] {});
    if (take) type(typed);
    repaint();
  };
  f.onReturnKey = [close] { close(true); };
  f.onFocusLost = [close] { close(true); };
  f.onEscapeKey = [close] { close(false); };
  f.grabKeyboardFocus();
  repaint();
}

/// Half of Europe writes 440,5.
std::optional<double> SlideRow::number_in(const juce::String& text) const {
  const juce::String t = text.trim().replaceCharacter(0x2212, '-').replaceCharacter(',', '.');
  const juce::String number = t.initialSectionContainingOnly("+-0123456789.");
  const juce::String unit = t.substring(number.length()).trim();
  const juce::String digits =
      number.startsWithChar('-') || number.startsWithChar('+') ? number.substring(1) : number;
  if (!digits.containsAnyOf("0123456789") || !digits.containsOnly("0123456789.") ||
      digits.indexOfChar('.') != digits.lastIndexOfChar('.'))
    return std::nullopt;
  // A keyboard has no multiplication sign, so an x will do.
  const bool times = unit_ == utf8("\xc3\x97") && unit.equalsIgnoreCase("x");
  if (unit.isNotEmpty() && !unit.equalsIgnoreCase(unit_) && !times) return std::nullopt;
  return number.getDoubleValue() / times_;
}
/// The host hears of it as of a drag, from its beginning to its end.
bool SlideRow::type(const juce::String& text) {
  const std::optional<double> value = reader_ ? reader_(text) : number_in(text);
  if (!value) return false;
  const ScopedDragNotification drag(*this);
  setValue(*value, juce::sendNotificationSync);
  return true;
}

// ===========================================================================================================
// One of several, on or off, words
// ===========================================================================================================

/// The name is also the title, for whoever has the window read out.
MenuRow::MenuRow(RowName name) : name_(std::move(name)) {
  setTitle(name_.name);
  setWantsKeyboardFocus(false);
}

/// getText() has only what is chosen.
juce::String MenuRow::shown() const {
  return getSelectedId() != 0 ? getText() : getTextWhenNothingSelected();
}

/// The choice stands where values stand, without a name from the left, and the arrow behind it. A long one is
/// cut off.
void MenuRow::paint(juce::Graphics& g) {
  const float right = wide(*this);
  const juce::Font font = mono();
  const juce::String text = shown();
  const juce::Colour ink = ink_if(*this, Ink::line);
  if (name_.name.isEmpty()) {
    write(g, within(font, text, right - kChevron - 8.0F), 0.0F, kRowBase, font, ink);
    draw_chevron(g, *this,
                 std::min(right, juce::GlyphArrangement::getStringWidth(font, text) + 8.0F + kChevron));
    return;
  }
  name_.draw(g, *this);
  RowName::draw_foot(g, *this);
  const float room = right - kRowName - juce::GlyphArrangement::getStringWidth(font, name_.name) - 16.0F;
  write(g, within(font, text, room - kChevron - 8.0F), right - kChevron - 8.0F, kRowBase, font, ink,
        juce::Justification::right);
  draw_chevron(g, *this, right);
}

/// JUCE wants a text for a button; none of it is drawn.
FlagRow::FlagRow(RowName name) : name_(std::move(name)) {
  setTitle(name_.name);
  setButtonText(name_.name);
  setWantsKeyboardFocus(false);
}

/// Some are told their name at every look of the window, so only another one counts.
void FlagRow::rename(const juce::String& name) {
  if (name == name_.name) return;
  name_.name = name;
  setTitle(name), setButtonText(name);
}

/// "on" or "off" in words, and before them a circle, full or empty.
void FlagRow::paintButton(juce::Graphics& g, bool over, bool) {
  name_.draw(g, *this);
  RowName::draw_foot(g, *this);
  const bool on = getToggleState();
  const float words = RowName::draw_value(g, *this, on ? "on" : "off", {}, wide(*this));
  const juce::Rectangle<float> circle(wide(*this) - words - 23.0F, kRowBase - 11.0F, 13.0F, 13.0F);
  if (on) {
    g.setColour(ink_if(*this, Ink::line));
    g.fillEllipse(circle);
  } else {
    g.setColour(ink_if(*this, over ? Ink::line : Ink::soft));
    g.drawEllipse(circle.reduced(0.5F), 1.0F);
  }
}

/// Painted only if it is something else: some are told thirty times a second.
void WordRow::say(const juce::String& value, const juce::String& unit) {
  if (value == value_ && unit == unit_) return;
  value_ = value, unit_ = unit;
  repaint();
}
/// As a slider's row, without anything to slide.
void WordRow::paint(juce::Graphics& g) {
  name_.draw(g, *this);
  RowName::draw_foot(g, *this);
  RowName::draw_value(g, *this, value_, unit_, wide(*this));
}

/// Likewise painted only if it is something else.
void TextRow::say(const juce::String& text) {
  if (text == text_) return;
  text_ = text;
  repaint();
}
/// The first line stands where a row's name does.
void TextRow::paint(juce::Graphics& g) {
  if (text_.isEmpty()) return;
  const juce::Font font = mono();
  juce::AttributedString lines;
  lines.setJustification(juce::Justification::topLeft);
  lines.setLineSpacing(3.0F);
  lines.append(text_, font, color_of(*this, Ink::word));
  lines.draw(
      g, getLocalBounds().toFloat().withTrimmedLeft(kRowName).withTrimmedTop(kRowBase - font.getAscent()));
}

// ===========================================================================================================
// A file
// ===========================================================================================================

namespace {

/// A small cross.
class Cross final : public juce::Button {
 public:
  /// Its owner knows what it is for.
  Cross() : juce::Button({}) { setWantsKeyboardFocus(false); }
  /// Two short lines, at the height of small letters.
  void paintButton(juce::Graphics& g, bool over, bool) override {
    const juce::Point<float> m(wide(*this) - 4.5F, kRowBase - 4.5F);
    g.setColour(color_of(*this, over ? Ink::line : Ink::soft));
    g.drawLine({m.translated(-4, -4), m.translated(4, 4)}, 1.0F);
    g.drawLine({m.translated(-4, 4), m.translated(4, -4)}, 1.0F);
  }
};

}  // namespace

/// The cross isn't there as long as there is no file to give up.
FileRow::FileRow(RowName name, juce::String none)
    : juce::Button(name.name), name_(std::move(name)), none_(std::move(none)), remove_(new Cross) {
  setTitle(name_.name);
  setWantsKeyboardFocus(false);
  addChildComponent(*remove_);
}
/// The cross comes and goes with it.
void FileRow::show(const juce::String& file) {
  file_ = file;
  remove_->setVisible(file.isNotEmpty());
  repaint();
}
/// The file's name where values stand, before the cross; the words for none are fainter.
void FileRow::paintButton(juce::Graphics& g, bool, bool) {
  name_.draw(g, *this);
  RowName::draw_foot(g, *this);
  const bool has = file_.isNotEmpty();
  const float right = wide(*this) - (has ? 17.0F : 0.0F);
  const juce::Font font = mono();
  const float room = right - kRowName - juce::GlyphArrangement::getStringWidth(font, name_.name) - 16.0F;
  write(g, within(font, has ? file_ : none_, room), right, kRowBase, font,
        ink_if(*this, has ? Ink::line : Ink::soft), juce::Justification::right);
}
/// The cross at the right edge. A click anywhere else is one on the row.
void FileRow::resized() { remove_->setBounds(getWidth() - 17, 0, 17, kRowHigh); }

// ===========================================================================================================
// One of a few words
// ===========================================================================================================

/// One of a PickRow's.
class PickRow::Word final : public juce::Button {
 public:
  /// This one.
  explicit Word(const Item& item) : juce::Button(item.word), item_(item) {
    setTooltip(item.tip);
    setClickingTogglesState(false);
    setWantsKeyboardFocus(false);
  }
  /// Whether its mark is full, and whether it is the chosen one.
  bool full = false, chosen = false;
  /// How wide it is, mark and word [px].
  [[nodiscard]] float width_px() const {
    return (item_.mark == Mark::none ? 0.0F : 19.0F) +
           juce::GlyphArrangement::getStringWidth(mono(), item_.word);
  }
  /// The mark, the word, and a line under the chosen one.
  void paintButton(juce::Graphics& g, bool over, bool) override {
    const juce::Colour ink = color_of(*this, chosen || over ? Ink::line : Ink::soft);
    float x = 0.0F;
    if (item_.mark != Mark::none) {
      const juce::Rectangle<float> box(0.0F, kRowBase - 10.0F, 11.0F, 11.0F);
      g.setColour(ink);
      if (item_.mark == Mark::disc)
        full ? g.fillEllipse(box) : g.drawEllipse(box.reduced(0.5F), 1.0F);
      else
        full ? g.fillRect(box) : g.drawRect(box, 1.0F);
      x = 19.0F;
    }
    write(g, item_.word, x, kRowBase, mono(), ink);
    if (!chosen) return;
    g.setColour(color_of(*this, Ink::line));
    g.fillRect(0.0F, kRowLine - 0.5F, width_px(), 1.0F);
  }

 private:
  Item item_;  ///< the constructor's
};

/// A click chooses here first and is told then, so that whoever hears of it finds the row as it is to be.
PickRow::PickRow(const std::vector<Item>& items) {
  for (std::size_t i = 0; i < items.size(); ++i) {
    words_.push_back(std::make_unique<Word>(items[i]));
    Word& word = *words_.back();
    word.chosen = i == 0;
    word.onClick = [this, n = static_cast<int>(i)] {
      choose(n);
      if (on_pick) on_pick(n);
    };
    addAndMakeVisible(word);
  }
}
/// Here, where a word is known.
PickRow::~PickRow() = default;
/// Nobody is told: this is for whoever knows it already.
void PickRow::choose(int i) {
  chosen_ = i;
  for (std::size_t n = 0; n < words_.size(); ++n) words_[n]->chosen = static_cast<int>(n) == i;
  repaint();
}
/// Only that one word is painted anew, and only if its mark has changed.
void PickRow::fill(int i, bool full) {
  Word& word = *words_[static_cast<std::size_t>(i)];
  if (word.full == full) return;
  word.full = full;
  word.repaint();
}
/// The first one begins where names do, and all stand at even distances.
void PickRow::resized() {
  const int from = juce::roundToInt(kRowName), room = getWidth() - from, n = static_cast<int>(words_.size());
  for (int i = 0; i < n; ++i)
    words_[static_cast<std::size_t>(i)]->setBounds(from + room * i / n, 0, room / n, getHeight());
}

}  // namespace bdsm::plugin::piano
