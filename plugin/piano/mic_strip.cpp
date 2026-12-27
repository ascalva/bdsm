// -- Plugin / MicStrip: its controls, made, laid out and heard ----------------------------------------------
// OBJECT:    MicStrip (mic_strip.hpp).
// INVARIANT: that header's. A control is set by show() without a notification, so only a hand gives anything.
// ENFORCED:  test: as mic_strip.hpp says.
// SEE:       mic_strip.hpp (what each control does).

#include "mic_strip.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>

#include "bdsm/engine/mic_rig.hpp"

#include "look.hpp"
#include "pen.hpp"
#include "state.hpp"

namespace bdsm::plugin::piano {

namespace {

using engine::MicSpot;
using engine::MicStand;
using output::MicKind;

/// The listed places as the menu has them, in MicSpot's order.
constexpr std::array<const char*, engine::kMicSpots> kSpotNames{"hammers",  "tail",   "open side",
                                                                "audience", "player", "under"};
/// What each measure is, for its tip.
constexpr std::array<const char*, 3> kMeasures{
    "X: along the strings, from the line in which the hammers strike",
    "Y: across, from the outside of the case at the bass", "Z: up from the soundboard"};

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

/// Whatever comes of it, the field then says where the microphone is.
void MicStrip::type(int axis) {
  output::Vec3 is = measured(setup_.stand(mic_).at.place, plan_);
  if (const std::optional<double> wish = meters_of(measures_[static_cast<std::size_t>(axis)].getText());
      wish) {
    (axis == 0 ? is.x : axis == 1 ? is.y : is.z) = *wish;
    if (const MicSetup to = moved_to(setup_, mic_, placed(is, plan_), allowed_); !(to == setup_)) give_(to);
  }
  show(setup_);
}

/// All of its controls, and who hears them.
MicStrip::MicStrip(EngineProcessor& processor, int mic, std::function<void(const MicSetup&)> give,
                   std::function<void()> chosen, Allowed allowed)
    : mic_(mic), give_(std::move(give)), chosen_(std::move(chosen)), allowed_(std::move(allowed)) {
  for (std::size_t k = 0; k < kMicKindNames.size(); ++k)
    kind_.addItem(to_juce(kMicKindNames[k]), static_cast<int>(k) + 1);
  kind_.setTooltip("The kind of microphone");
  kind_.onChange = [this] {
    change(true, [this](MicStand& s) { s.at.kind = static_cast<MicKind>(kind_.getSelectedItemIndex()); });
  };
  pattern_.setTooltip(
      "For the ideal kind: drag up for an omni, which hears the pressure alone, down over a cardioid to a "
      "figure-8, which hears the motion alone");
  pattern_.onValueChange = [this] {
    change(true, [this](MicStand& s) { s.at.pressure = pattern_.getValue(); });
  };
  for (std::size_t i = 0; i < kSpotNames.size(); ++i) spot_.addItem(kSpotNames[i], static_cast<int>(i) + 1);
  spot_.setTextWhenNothingSelected("by hand");
  spot_.setTooltip("A listed place; or take the microphone in the picture with the mouse");
  spot_.onChange = [this] {
    if (spot_.getSelectedItemIndex() >= 0) go_to(spot_.getSelectedItemIndex());
  };
  for (std::size_t i = 0; i < measures_.size(); ++i) {
    juce::Label& field = measures_[i];
    field.setFont(letters(13.0F, Weight::medium));
    field.setJustificationType(juce::Justification::centredRight);
    field.setBorderSize({0, 0, 0, 0});
    field.setMinimumHorizontalScale(1.0F);
    field.setEditable(false, true);
    field.setTooltip(juce::String(kMeasures[i]) + ", in millimeters. A double click, and you can type");
    field.onTextChange = [this, i] { type(static_cast<int>(i)); };
    addAndMakeVisible(field);
  }
  on_.setButtonText("on");
  on_.setTooltip("Off: the microphone is not there at all, and the others may be heard sooner for it");
  on_.onClick = [this] { change(false, [this](MicStand& s) { s.on = on_.getToggleState(); }); };

  for (juce::Slider* const bar : {&level_, &pan_, &trim_}) bar->setSliderStyle(juce::Slider::LinearBar);
  level_.setTooltip("Its level in the mix");
  pan_.setTooltip("Between the loudspeakers: -1 left, 1 right");
  trim_.setTooltip("Heard so much later, or earlier");
  for (juce::Component* const c :
       std::initializer_list<juce::Component*>{&kind_, &pattern_, &spot_, &on_, &level_, &pan_, &trim_})
    addAndMakeVisible(*c);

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
  level_.valueFromTextFunction = number_of;
  pan_.textFromValueFunction = pan_text, pan_.valueFromTextFunction = pan_of;
  trim_.textFromValueFunction = [](double x) { return "trim: " + juce::String(x, 2) + " ms"; };
  trim_.valueFromTextFunction = number_of;
  for (juce::Slider* const s : {&level_, &pan_, &trim_}) s->updateText();
  if (juce::RangedAudioParameter* const p = processor.host_param(id + "mute"); p != nullptr)
    mute_link_ = std::make_unique<juce::ButtonParameterAttachment>(*p, mute_);
  show(setup_);
}

/// It stays down when it is on.
void MicStrip::make_switch(juce::TextButton& button, const juce::String& letter, const juce::String& hint) {
  button.setButtonText(letter);
  button.setTooltip(hint);
  button.setClickingTogglesState(true);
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
  const bool ideal = s.at.kind == MicKind::ideal;
  on_.setToggleState(s.on, kQuiet);
  // The slider has two decimal places, the project may have more: only a hand rounds them.
  pattern_.setValue(pressure_of(s.at), kQuiet);
  pattern_.setEnabled(ideal);
  kind_.changeItemText(
      static_cast<int>(MicKind::ideal) + 1,
      to_juce(kMicKindNames[0]) + (ideal ? ", " + pattern_name(s.at.pressure) : juce::String()));
  kind_.setSelectedItemIndex(static_cast<int>(s.at.kind), kQuiet);
  if (const int spot = spot_of(s.at, plan_); spot >= 0)
    spot_.setSelectedItemIndex(spot, kQuiet);
  else
    spot_.setSelectedId(0, kQuiet);
  const output::Vec3 is = measured(s.at.place, plan_);
  for (const auto& [field, meters] :
       {std::pair(&measures_[0], is.x), {&measures_[1], is.y}, {&measures_[2], is.z}})
    field->setText(mm_text(meters), kQuiet);
  solo_.setToggleState(s.solo, kQuiet);
  flip_.setToggleState(s.flipped, kQuiet);
}

/// A microphone that stood at a listed place of one piano may stand at none of the next.
void MicStrip::show_plan(const engine::PianoPlan& plan) {
  if (plan == plan_) return;
  plan_ = plan;
  show(setup_);
}

/// By its ground.
void MicStrip::show_chosen(bool chosen) {
  if (std::exchange(is_chosen_, chosen) != chosen) repaint();
}

/// What is filled or lit has the pair's color. A slider makes its words anew in a new look, and asks for its
/// colors then.
void MicStrip::lookAndFeelChanged() {
  const juce::Colour pair = color_of(*this, pair_ink(mic_));
  level_.setColour(juce::Slider::trackColourId, pair.withAlpha(0.45F));
  for (juce::Slider* const bar : {&pan_, &trim_})
    bar->setColour(juce::Slider::trackColourId, pair.withAlpha(0.22F));
  for (juce::TextButton* const b : {&mute_, &solo_, &flip_})
    b->setColour(juce::TextButton::buttonOnColourId, pair);
  on_.setColour(juce::ToggleButton::tickColourId, pair);
  for (juce::Label& field : measures_) field.setColour(juce::Label::textColourId, color_of(*this, Ink::text));
  pattern_.use(pair_ink(mic_));
}

/// The chosen one lies on a tint of the pair's color. A line closes every strip.
void MicStrip::paint(juce::Graphics& g) {
  const Pen pen(g, *this);
  const juce::Colour pair = pen[pair_ink(mic_)];
  const juce::Rectangle<float> all = getLocalBounds().toFloat();
  if (is_chosen_) {
    g.setColour(pair.withAlpha(0.15F));
    g.fillRect(all);
  }
  pen.line(all.getBottomLeft().translated(0.0F, -0.5F), all.getBottomRight().translated(0.0F, -0.5F),
           pen[Ink::faint]);
  const auto sign = juce::Rectangle<float>(21.0F, 21.0F).withCentre({15.0F, 15.0F});
  const bool on = setup_.stand(mic_).on;
  g.setColour(pair);
  if (on) g.fillEllipse(sign);
  g.drawEllipse(sign, 1.0F);
  pen.words(kMicSigns[static_cast<std::size_t>(mic_)], sign.expanded(2.0F, 0.0F),
            juce::Justification::centred, on ? pen[Ink::ground] : pair, 12.0F, Weight::bold);
}

/// The columns of the first line are the table's.
void MicStrip::resized() {
  constexpr int kFirst = 4, kSecond = 30, kRow = 21, kSpace = 5;
  const auto in = [](const Column& c) { return juce::Rectangle<int>(c.from, kFirst, c.wide, kRow); };
  kind_.setBounds(in(kColumns[0]));
  pattern_.setBounds(in(kColumns[1]).withSizeKeepingCentre(24, 24));
  spot_.setBounds(in(kColumns[2]));
  for (std::size_t i = 0; i < measures_.size(); ++i) measures_[i].setBounds(in(kColumns[3 + i]));

  juce::Rectangle<int> row(4, kSecond, kWidth - 6, kRow - 1);
  on_.setBounds(row.removeFromLeft(36));
  for (juce::TextButton* const b : {&flip_, &solo_, &mute_}) {
    b->setBounds(row.removeFromRight(24));
    row.removeFromRight(kSpace - 2);
  }
  row.removeFromRight(3);
  trim_.setBounds(row.removeFromRight(88)), row.removeFromRight(kSpace);
  pan_.setBounds(row.removeFromRight(88)), row.removeFromRight(kSpace);
  level_.setBounds(row);
}

}  // namespace bdsm::plugin::piano
