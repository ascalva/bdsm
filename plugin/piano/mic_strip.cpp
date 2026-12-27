// -- Plugin / MicStrip: its controls, made, laid out and heard ----------------------------------------------
// OBJECT:    MicStrip (mic_strip.hpp).
// INVARIANT: that header's. A control is set by show() without a notification, so only a hand gives anything.
// ENFORCED:  test: as mic_strip.hpp says.
// SEE:       mic_strip.hpp (what each control does).

#include "mic_strip.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>

#include "bdsm/engine/mic_rig.hpp"

#include "mic_view.hpp"
#include "state.hpp"

namespace bdsm::plugin::piano {

namespace {

using engine::MicSpot;
using engine::MicStand;
using output::MicKind;

/// The listed places as the menu has them, in MicSpot's order.
constexpr std::array<const char*, engine::kMicSpots> kSpotNames{"hammers",  "tail",   "open side",
                                                                "audience", "player", "under"};

/// The words for a mixture of pressure and motion: the nearest one that has a name.
juce::String pattern_name(double pressure) {
  struct Named {
    double pressure;
    const char* name;
  };
  constexpr std::array<Named, 6> kNamed{{{1.0, "omni"},
                                         {0.7, "wide cardioid"},
                                         {0.5, "cardioid"},
                                         {0.37, "supercardioid"},
                                         {0.25, "hypercardioid"},
                                         {0.0, "figure-8"}}};
  const Named* nearest = kNamed.data();
  for (const Named& n : kNamed)
    if (std::abs(n.pressure - pressure) < std::abs(nearest->pressure - pressure)) nearest = &n;
  return nearest->name;
}

/// A pan in words: "pan: left", "pan: 30 R".
juce::String pan_text(double pan) {
  const int part = juce::roundToInt(100.0 * std::abs(pan));
  if (part == 0) return "pan: middle";
  const bool left = pan < 0.0;
  if (part == 100) return left ? "pan: left" : "pan: right";
  return "pan: " + juce::String(part) + (left ? " L" : " R");
}
/// And back, from those words or from a number from -1 to 1.
double pan_of(const juce::String& text) {
  const juce::String t = text.fromLastOccurrenceOf(":", false, false).trim().toLowerCase();
  if (t.startsWith("m") || t.startsWith("c")) return 0.0;  // middle, center
  const bool left = t.endsWith("l") || t.startsWith("l"), right = t.endsWith("r") || t.startsWith("r");
  if (!left && !right) return t.getDoubleValue();
  const juce::String digits = t.retainCharacters("0123456789.");
  const double part = digits.isEmpty() ? 1.0 : 0.01 * digits.getDoubleValue();
  return left ? -part : part;
}
/// What stands behind the colon, as a number.
double number_of(const juce::String& text) {
  return text.fromLastOccurrenceOf(":", false, false).retainCharacters("-+0123456789.").getDoubleValue();
}

/// The levels that are marked beside the fader [dB].
constexpr std::array<int, 7> kMarks{24, 12, 0, -12, -24, -36, -48};

/// The spot of this piano at which a microphone stands and looks as the list has it, or -1.
int spot_of(const output::MicSetting& s, const engine::PianoPlan& plan) {
  for (int spot = 0; spot < engine::kMicSpots; ++spot)
    for (const int side : {-1, 0, 1}) {
      const engine::MicPlace there = engine::place_at(static_cast<MicSpot>(spot), side, plan);
      if (there.place == s.place && there.aim == s.aim) return spot;
    }
  return -1;
}

}  // namespace

// ===========================================================================================================
// What a hand does
// ===========================================================================================================

/// The setup that show() had last is the one that everybody has.
template <class F>
void MicStrip::change(bool linked, F&& f) {
  MicSetup to = setup_;
  if (linked)
    to.both(mic_, [&f](MicStand& s, int) { f(s); });
  else
    f(to.stand(mic_));
  if (!(to == setup_)) give_(to);
}

/// The overview's rule.
void MicStrip::go_to(int spot) {
  MicSetup to = setup_;
  const bool alone = !to.is_linked(mic_) && !to.stand(mic_ ^ 1).on;
  to.both(mic_, [&](MicStand& s, int m) {
    const int side = alone ? 0 : m % 2 == 0 ? -1 : 1;
    const engine::MicPlace there = engine::place_at(static_cast<MicSpot>(spot), side, plan_);
    s.at.place = there.place, s.at.aim = there.aim;
  });
  if (!(to == setup_)) give_(to);
}

/// All of its controls, and who hears them.
MicStrip::MicStrip(EngineProcessor& processor, int mic, std::function<void(const MicSetup&)> give,
                   std::function<void()> chosen)
    : mic_(mic), give_(std::move(give)), chosen_(std::move(chosen)) {
  on_.setButtonText("on");
  on_.setTooltip("Off: the microphone is not there at all, and the others may be heard sooner for it");
  on_.onClick = [this] { change(false, [this](MicStand& s) { s.on = on_.getToggleState(); }); };
  addAndMakeVisible(on_);

  for (std::size_t k = 0; k < kMicKindNames.size(); ++k)
    kind_.addItem(to_juce(kMicKindNames[k]), static_cast<int>(k) + 1);
  kind_.setTooltip("The kind of microphone");
  kind_.onChange = [this] {
    change(true, [this](MicStand& s) { s.at.kind = static_cast<MicKind>(kind_.getSelectedItemIndex()); });
  };
  addAndMakeVisible(kind_);

  pattern_.setSliderStyle(juce::Slider::LinearBar);
  pattern_.setRange(0.0, 1.0, 0.01);
  pattern_.setTooltip("For the ideal kind: how much it hears of the pressure, and how much of the motion");
  pattern_.textFromValueFunction = [](double x) { return pattern_name(x); };
  pattern_.onValueChange = [this] {
    change(true, [this](MicStand& s) { s.at.pressure = pattern_.getValue(); });
  };
  addAndMakeVisible(pattern_);

  for (std::size_t i = 0; i < kSpotNames.size(); ++i) spot_.addItem(kSpotNames[i], static_cast<int>(i) + 1);
  spot_.setTextWhenNothingSelected("by hand");
  spot_.setTooltip("A listed place; or take the microphone in the picture with the mouse");
  spot_.onChange = [this] {
    if (spot_.getSelectedItemIndex() >= 0) go_to(spot_.getSelectedItemIndex());
  };
  addAndMakeVisible(spot_);

  level_.setSliderStyle(juce::Slider::LinearVertical);
  level_.setTextBoxStyle(juce::Slider::TextBoxBelow, false, kWidth - 30, 18);
  for (juce::Slider* const bar : {&pan_, &trim_}) bar->setSliderStyle(juce::Slider::LinearBar);
  pan_.setTooltip("Between the loudspeakers: -1 left, 1 right");
  trim_.setTooltip("Heard so much later, or earlier");
  for (juce::Slider* const s : {&level_, &pan_, &trim_}) addAndMakeVisible(*s);

  make_switch(mute_, "M", "Mute");
  make_switch(solo_, "S", "Solo: only the microphones with a solo are heard");
  make_switch(flip_, juce::String::fromUTF8("\xc3\x98"), "Polarity: its signal upside down");
  solo_.onClick = [this] { change(false, [this](MicStand& s) { s.solo = solo_.getToggleState(); }); };
  flip_.onClick = [this] { change(false, [this](MicStand& s) { s.flipped = flip_.getToggleState(); }); };

  // The host's parameters are called mic_a1_level_db and so on (piano_params.hpp).
  const std::string id = "mic_" + std::string(kMicNames[static_cast<std::size_t>(mic)]) + "_";
  const auto attach = [&](const char* what, juce::Slider& to) {
    juce::RangedAudioParameter* const p = processor.host_param(id + what);
    return p != nullptr ? std::make_unique<juce::SliderParameterAttachment>(*p, to) : nullptr;
  };
  level_link_ = attach("level_db", level_), pan_link_ = attach("pan", pan_);
  trim_link_ = attach("trim_ms", trim_);
  // An attachment brings the parameter's own texts. Here there is no room for a name beside a bar, so it
  // stands in it.
  level_.textFromValueFunction = [](double x) { return juce::String(x, 1) + " dB"; };
  pan_.textFromValueFunction = pan_text, pan_.valueFromTextFunction = pan_of;
  trim_.textFromValueFunction = [](double x) { return "trim: " + juce::String(x, 2) + " ms"; };
  trim_.valueFromTextFunction = number_of;
  for (juce::Slider* const s : {&level_, &pan_, &trim_}) s->updateText();
  if (juce::RangedAudioParameter* const p = processor.host_param(id + "mute"); p != nullptr)
    mute_link_ = std::make_unique<juce::ButtonParameterAttachment>(*p, mute_);
  show(setup_);
}

/// Lit in the pair's color when it is on.
void MicStrip::make_switch(juce::TextButton& button, const juce::String& letter, const juce::String& hint) {
  button.setButtonText(letter);
  button.setTooltip(hint);
  button.setClickingTogglesState(true);
  button.setColour(juce::TextButton::buttonOnColourId,
                   juce::Colour(color::kPair[static_cast<std::size_t>(mic_ / 2)]));
  button.setColour(juce::TextButton::textColourOnId, juce::Colour(color::kGround));
  addAndMakeVisible(button);
}

/// A click beside the controls.
void MicStrip::mouseDown(const juce::MouseEvent&) { chosen_(); }

// ===========================================================================================================
// What it shows
// ===========================================================================================================

/// The controls follow, without saying so to anybody.
void MicStrip::show(const MicSetup& setup) {
  setup_ = setup;
  constexpr auto kQuiet = juce::dontSendNotification;
  const MicStand& s = setup.stand(mic_);
  on_.setToggleState(s.on, kQuiet);
  kind_.setSelectedItemIndex(static_cast<int>(s.at.kind), kQuiet);
  // The slider has two decimal places, the project may have more: only a hand rounds them.
  pattern_.setValue(s.at.kind == MicKind::ideal ? s.at.pressure : MicView::pressure_of(s.at), kQuiet);
  pattern_.setEnabled(s.at.kind == MicKind::ideal);
  if (const int spot = spot_of(s.at, plan_); spot >= 0)
    spot_.setSelectedItemIndex(spot, kQuiet);
  else
    spot_.setSelectedId(0, kQuiet);
  solo_.setToggleState(s.solo, kQuiet);
  flip_.setToggleState(s.flipped, kQuiet);
}

/// A microphone that stood at a listed place of one piano may stand at none of the next.
void MicStrip::show_plan(const engine::PianoPlan& plan) {
  if (plan == plan_) return;
  plan_ = plan;
  show(setup_);
}

/// With a line around it.
void MicStrip::show_chosen(bool chosen) {
  if (std::exchange(is_chosen_, chosen) != chosen) repaint();
}

/// The name stands in the pair's color. The marks are where the fader's thumb stands at those levels.
void MicStrip::paint(juce::Graphics& g) {
  const juce::Colour pair(color::kPair[static_cast<std::size_t>(mic_ / 2)]);
  const auto all = getLocalBounds().toFloat().reduced(0.5F);
  g.setColour(juce::Colour(color::kPanel));
  g.fillRoundedRectangle(all, 5.0F);
  if (is_chosen_) {
    g.setColour(pair.withAlpha(0.8F));
    g.drawRoundedRectangle(all, 5.0F, 1.0F);
  }
  g.setColour(pair);
  g.setFont(juce::FontOptions(14.0F, juce::Font::bold));
  g.drawText(kMicTitles[static_cast<std::size_t>(mic_)], getLocalBounds().reduced(10, 8),
             juce::Justification::topLeft);
  g.setFont(juce::FontOptions(10.0F));
  const int middle = level_.getBounds().getCentreX();
  for (const int db : kMarks) {
    const int y = level_.getY() + juce::roundToInt(level_.getPositionOfValue(db));
    g.setColour(juce::Colour(db == 0 ? color::kPiano : color::kLine));
    g.drawHorizontalLine(y, static_cast<float>(middle) - 14.0F, static_cast<float>(middle) - 7.0F);
    g.setColour(juce::Colour(color::kSoft));
    g.drawText(juce::String(db), middle - 48, y - 7, 30, 14, juce::Justification::centredRight);
  }
}

/// From the top down; the fader has what is left.
void MicStrip::resized() {
  constexpr int kRow = 22, kSpace = 5;
  juce::Rectangle<int> left = getLocalBounds().reduced(8, 6);
  on_.setBounds(left.removeFromTop(kRow).removeFromRight(46));
  const auto row = [&](juce::Component& c) {
    left.removeFromTop(kSpace);
    c.setBounds(left.removeFromTop(kRow));
  };
  row(kind_), row(pattern_), row(spot_);
  juce::Rectangle<int> switches = left.removeFromBottom(kRow + 2);
  const int wide = (switches.getWidth() - 2 * kSpace) / 3;
  for (juce::TextButton* const b : {&mute_, &solo_, &flip_}) {
    b->setBounds(switches.removeFromLeft(wide));
    switches.removeFromLeft(kSpace);
  }
  for (juce::Slider* const bar : {&trim_, &pan_}) {
    left.removeFromBottom(kSpace);
    bar->setBounds(left.removeFromBottom(kRow));
  }
  left.removeFromTop(2 * kSpace), left.removeFromBottom(kSpace);
  level_.setBounds(left);
}

}  // namespace bdsm::plugin::piano
