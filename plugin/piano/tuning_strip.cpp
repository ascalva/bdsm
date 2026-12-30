// -- Plugin / TuningStrip: its controls, made, laid out and heard -------------------------------------------
// OBJECT:    TuningStrip (tuning_strip.hpp).
// INVARIANT: that header's. A control is set by show() without a notification, so only a hand gives anything.
// ENFORCED:  test: as tuning_strip.hpp says.
// SEE:       tuning_strip.hpp (what each control does).

#include "tuning_strip.hpp"

#include <cstddef>
#include <initializer_list>
#include <utility>

#include "bdsm/control/tuning.hpp"

#include "look.hpp"
#include "pen.hpp"
#include "piano_plugin.hpp"
#include "state.hpp"

namespace bdsm::plugin::piano {

namespace {

using Where = juce::Justification;
constexpr auto kQuiet = juce::dontSendNotification;

/// The temperaments as a player calls them, in Temperament's order.
constexpr std::array<const char*, kTemperaments> kTemperamentWords{"equal",
                                                                   "Pythagorean",
                                                                   "quarter-comma meantone",
                                                                   "Werckmeister III",
                                                                   "Kirnberger II",
                                                                   "Kirnberger III",
                                                                   "Vallotti",
                                                                   "Young II"};

/// A pitch of A4 that many have tuned to.
struct UsualPitch {
  int hz;            ///< [Hz]
  const char* what;  ///< whose
};
/// The menu beside the first bar.
constexpr std::array<UsualPitch, 8> kUsual{{{392, "French baroque"},
                                            {415, "baroque"},
                                            {430, "classical"},
                                            {435, "France from 1859 on"},
                                            {440, "today's standard"},
                                            {442, "many orchestras"},
                                            {443, "Germany and Austria"},
                                            {466, "baroque organs"}}};

// Where everything stands [px].
constexpr int kLeft = 4, kControls = 88, kSecond = 252, kRight = TuningStrip::kWidth - 4;
constexpr int kRow = 22, kStep = 27;                   // a control's height, and from one row to the next
constexpr int kTopLine = 22;                           // under the title
constexpr int kFirst = kTopLine + 9;                   // the first row
constexpr int kFileLine = kFirst + 3 * kStep + 3;      // over the files
constexpr int kFileHead = kFileLine + 6;               // what they are for
constexpr int kFirstFile = kFileHead + 22;             // the first one's row
constexpr int kFootLine = kFirstFile + 3 * kStep + 3;  // over the line that says something
constexpr int kFoot = kFootLine + 6;                   // and that one

/// What stands before the unit, as a number. A comma is a point: half of Europe writes 440,5.
double number_of(const juce::String& text) {
  return text.replaceCharacter(',', '.').retainCharacters("0123456789.").getDoubleValue();
}

/// A control that has no say stands back.
void allow(juce::Component& control, bool has_a_say) {
  control.setEnabled(has_a_say);
  control.setAlpha(has_a_say ? 1.0F : 0.4F);
}

}  // namespace

// ===========================================================================================================
// What a hand does
// ===========================================================================================================

/// The setup that show() had last is the one that the project has.
template <class F>
void TuningStrip::change(F&& f) {
  TuningSetup to = setup_;
  f(to);
  if (to == setup_)
    show(setup_);  // a menu may have been moved to where nothing is
  else
    give(to);
}

/// The host hears that the project is another one now: no parameter of its own has told it.
void TuningStrip::give(const TuningSetup& setup) {
  why_not_ = processor_.set_tuning(setup);
  if (why_not_.empty()) {
    refused_.reset();
    show(setup);
    processor_.updateHostDisplay(
        juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
  } else {
    refused_ = setup;
    TuningSetup pulled = setup;
    pulled.keep_strings = true;
    if (!setup.keep_strings && tuned_as(pulled, 48000.0, processor_.model()).fault.empty())
      why_not_ += ". With the switch above they are pulled there all the same";
    show(setup_);
  }
  look();
}

/// A text that is no scale is refused like a tuning that the strings cannot have.
void TuningStrip::open(Kind kind, const juce::File& file) {
  TuningSetup to = setup_;
  if (why_not_ = read_file(file, kind == Kind::scale ? to.scale : to.key_map); why_not_.empty())
    give(to);
  else
    refused_.reset(), look();
}

/// It lives as long as it is open: another one, or the strip's end, closes it.
void TuningStrip::choose(Kind kind) {
  const bool scale = kind == Kind::scale;
  chooser_ = std::make_unique<juce::FileChooser>(scale ? "A scale (.scl)" : "A map of the keys (.kbm)",
                                                 juce::File(), scale ? "*.scl" : "*.kbm");
  chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                        [this, kind](const juce::FileChooser& chosen) {
                          if (const juce::File file = chosen.getResult(); file != juce::File())
                            open(kind, file);
                        });
}

// ===========================================================================================================
// Made
// ===========================================================================================================

/// Everything at once, as the project has it.
TuningStrip::TuningStrip(GrandProcessor& processor) : processor_(processor) {
  make_reference();
  make_files();
  setSize(kWidth, kHeight);
  show(processor.tuning());
  look();
}

/// The pitch of A4, the temperament, the stretch.
void TuningStrip::make_reference() {
  for (juce::Slider* const bar : {&a4_, &stretch_}) {
    bar->setSliderStyle(juce::Slider::LinearBar);
    bar->setChangeNotificationOnlyOnRelease(true);  // one piano for one change
    bar->setScrollWheelEnabled(false);              // it would ask for one at every step
    addAndMakeVisible(*bar);
  }
  a4_.setRange(ReferenceTuning::kLowestA4Hz, ReferenceTuning::kHighestA4Hz, 0.1);
  a4_.textFromValueFunction = [](double hz) { return juce::String(hz, 1) + " Hz"; };
  a4_.valueFromTextFunction = number_of;
  a4_.setTooltip("The pitch of the A above middle C. Drag it, or a double click, and you can type");
  a4_.onValueChange = [this] { change([this](TuningSetup& s) { s.a4_hz = a4_.getValue(); }); };
  stretch_.setRange(0.0, PianoTuning::kMaxStretch, 0.01);
  stretch_.textFromValueFunction = [](double part) {
    return part == 0.0 ? juce::String("none") : juce::String(juce::roundToInt(100.0 * part)) + " %";
  };
  stretch_.valueFromTextFunction = [](const juce::String& text) { return 0.01 * number_of(text); };
  stretch_.setTooltip(
      "A string's partials lie a little higher than whole multiples. So a tuner widens the octaves until "
      "they agree, in the bass and in the treble most. 100 %: as far as these strings ask for it");
  stretch_.onValueChange = [this] { change([this](TuningSetup& s) { s.stretch = stretch_.getValue(); }); };
  for (juce::Slider* const bar : {&a4_, &stretch_}) bar->updateText();

  for (std::size_t i = 0; i < kUsual.size(); ++i)
    usual_.addItem(juce::String(kUsual[i].hz) + "  " + kUsual[i].what, static_cast<int>(i) + 1);
  usual_.setTextWhenNothingSelected("by hand");
  usual_.setTooltip("Pitches that many have tuned to");
  usual_.onChange = [this] {
    if (const int i = usual_.getSelectedItemIndex(); i >= 0)
      change([i](TuningSetup& s) { s.a4_hz = kUsual[static_cast<std::size_t>(i)].hz; });
  };
  for (std::size_t t = 0; t < kTemperamentWords.size(); ++t)
    temperament_.addItem(kTemperamentWords[t], static_cast<int>(t) + 1);
  temperament_.setTooltip("How the octave is divided into its twelve notes");
  temperament_.onChange = [this] {
    change([this](TuningSetup& s) {
      s.temperament = static_cast<Temperament>(temperament_.getSelectedItemIndex());
    });
  };
  for (std::size_t t = 0; t < kTonicNames.size(); ++t)
    tonic_.addItem("on " + to_juce(kTonicNames[t]), static_cast<int>(t) + 1);
  tonic_.setTooltip("The key that the temperament is purest in, or on which your scale begins");
  tonic_.onChange = [this] { change([this](TuningSetup& s) { s.tonic = tonic_.getSelectedItemIndex(); }); };
  for (juce::ComboBox* const menu : {&usual_, &temperament_, &tonic_}) addAndMakeVisible(*menu);
}

/// Two rows alike, and the switch.
void TuningStrip::make_files() {
  for (const Kind kind : {Kind::scale, Kind::key_map}) {
    const bool scale = kind == Kind::scale;
    FileRow& r = row(kind);
    r.name.setFont(letters(12.0F, Weight::medium));
    r.name.setBorderSize({0, 2, 0, 0});
    r.name.setMinimumHorizontalScale(0.7F);
    r.open.setButtonText(scale ? "open .scl" : "open .kbm");
    r.open.setTooltip(scale ? "Your own scale instead of a temperament. The project keeps its text, so the "
                              "file may go afterwards"
                            : "Which key plays which note of the scale, and which one has which frequency. "
                              "The project keeps the text");
    r.open.onClick = [this, kind] { choose(kind); };
    r.remove.setButtonText("remove");
    r.remove.setTooltip(scale ? "The temperament again" : "Key by key again, with A4 as set above");
    r.remove.onClick = [this, kind] {
      change([kind](TuningSetup& s) {
        // Not (a ? b : c) = {}: GCC, up to 16.2 at least, makes the empty text only when it takes b.
        TuningText& it = kind == Kind::scale ? s.scale : s.key_map;
        it = {};
      });
    };
    for (juce::Component* const c : std::initializer_list<juce::Component*>{&r.name, &r.open, &r.remove})
      addAndMakeVisible(*c);
  }
  keep_.setButtonText("pull the strings as far as it takes");
  keep_.setTooltip(
      "The strings reach 300 cents to either side of the pitch that they are made for. Farther away a real "
      "piano would have other strings; these are only pulled, or let go, and sound like it");
  keep_.onClick = [this] {
    const bool on = keep_.getToggleState();
    TuningSetup to = on && refused_ ? *refused_ : setup_;
    to.keep_strings = on;
    give(to);
  };
  addAndMakeVisible(keep_);
}

// ===========================================================================================================
// What it shows
// ===========================================================================================================

/// Another setup than the one that is shown makes an old refusal pointless.
void TuningStrip::look() {
  if (const TuningSetup now = processor_.tuning(); !(now == setup_)) {
    refused_.reset(), why_not_.clear();
    show(now);
  }
  const std::string line = why_not_.empty() ? processor_.tuning_says() : why_not_;
  if (std::exchange(says_, line) != line) repaint(0, kFootLine, kWidth, kHeight - kFootLine);
}

/// Who has a say is in tuning_setup.hpp's overview.
void TuningStrip::show(const TuningSetup& setup) {
  setup_ = setup;
  const bool scale = setup.scale.is_there(), map = setup.key_map.is_there();
  a4_.setValue(setup.a4_hz, kQuiet);
  stretch_.setValue(setup.stretch, kQuiet);
  int usual = 0;  // JUCE's number for none
  for (std::size_t i = 0; i < kUsual.size(); ++i)
    if (setup.a4_hz == kUsual[i].hz) usual = static_cast<int>(i) + 1;
  usual_.setSelectedId(usual, kQuiet);
  temperament_.setSelectedItemIndex(static_cast<int>(setup.temperament), kQuiet);
  tonic_.setSelectedItemIndex(setup.tonic, kQuiet);
  keep_.setToggleState(setup.keep_strings, kQuiet);
  allow(temperament_, !scale && !map);
  for (juce::Component* const c : std::initializer_list<juce::Component*>{&a4_, &usual_, &tonic_})
    allow(*c, !map);
  for (const Kind kind : {Kind::scale, Kind::key_map}) {
    const TuningText& text = kind == Kind::scale ? setup.scale : setup.key_map;
    row(kind).name.setText(text.is_there() ? text.name : juce::String("none"), kQuiet);
    allow(row(kind).name, text.is_there());
    allow(row(kind).remove, text.is_there());
  }
}

/// The words that are no control.
void TuningStrip::paint(juce::Graphics& g) {
  const Pen pen(g, *this);
  const auto wide = static_cast<float>(kWidth);
  const auto words = [&](const juce::String& text, int x, int y, Ink ink = Ink::soft) {
    pen.words(text, juce::Rectangle<int>(x, y, kWidth - x, kRow).toFloat(), Where::centredLeft, pen[ink],
              12.0F);
  };
  const juce::Rectangle<float> title(0.0F, 0.0F, wide, 20.0F);
  pen.words("TUNING", title, Where::centredLeft, pen[Ink::text], 15.0F, Weight::bold);
  pen.words("the pitch of every key", title.withTrimmedLeft(Pen::width("TUNING", 15.0F, Weight::bold) + 9.0F),
            Where::centredLeft, pen[Ink::soft], 12.0F);
  for (const auto& [y, thick] :
       {std::pair(kTopLine, Pen::kMiddle), {kFileLine, Pen::kThin}, {kFootLine, Pen::kThin}})
    pen.line({0.0F, static_cast<float>(y)}, {wide, static_cast<float>(y)},
             pen[thick == Pen::kThin ? Ink::faint : Ink::line], thick);
  words("A4", kLeft, kFirst), words("temperament", kLeft, kFirst + kStep);
  words("stretch", kLeft, kFirst + 2 * kStep);
  words("of what the strings ask for", kSecond, kFirst + 2 * kStep);
  words("a scale of your own, from a file as the Scala program has them", kLeft, kFileHead - 2);
  words("scale", kLeft, kFirstFile), words("key map", kLeft, kFirstFile + kStep);

  juce::AttributedString line;
  line.setJustification(Where::topLeft);
  line.append(to_juce(says_ + (says_.empty() ? "" : ".")), letters(12.0F), pen[Ink::text]);
  line.draw(g, juce::Rectangle<int>(kLeft, kFoot, kRight - kLeft, kHeight - kFoot).toFloat());
}

/// As the overview draws it.
void TuningStrip::resized() {
  const auto at = [](int x, int to, int y) { return juce::Rectangle<int>(x, y, to - x, kRow); };
  a4_.setBounds(at(kControls, kSecond - 10, kFirst));
  usual_.setBounds(at(kSecond, kRight, kFirst));
  temperament_.setBounds(at(kControls, kSecond - 10, kFirst + kStep));
  tonic_.setBounds(at(kSecond, kSecond + 64, kFirst + kStep));
  stretch_.setBounds(at(kControls, kSecond - 10, kFirst + 2 * kStep));
  for (const Kind kind : {Kind::scale, Kind::key_map}) {
    const int y = kFirstFile + static_cast<int>(kind) * kStep;
    row(kind).remove.setBounds(at(kRight - 62, kRight, y));
    row(kind).open.setBounds(at(kRight - 62 - 5 - 72, kRight - 62 - 5, y));
    row(kind).name.setBounds(at(kControls, kRight - 62 - 5 - 72 - 8, y));
  }
  keep_.setBounds(at(kControls, kRight, kFirstFile + 2 * kStep));
}

}  // namespace bdsm::plugin::piano
