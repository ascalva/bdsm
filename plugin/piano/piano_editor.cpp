// -- Plugin / PianoEditor: its parts, made and laid out -----------------------------------------------------
// OBJECT:    PianoEditor (piano_editor.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as piano_editor.hpp says.
// SEE:       piano_editor.hpp (the window, and who changes what).

#include "piano_editor.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>

#include "piano_plugin.hpp"
#include "state.hpp"

namespace bdsm::plugin::piano {

namespace {

constexpr int kEdge = 10;      // around everything [px]
constexpr int kHeader = 62;    // the top's height
constexpr int kLinks = 24;     // the row of the two links
constexpr int kRow = 24;       // a control's height at the foot
constexpr int kFooter = 60;    // the two rows for all four microphones
constexpr int kPicture = 466;  // the picture's width

/// The ways to count the travel times as the menu has them, in MicTravel's order: "distance delay: ...". (A
/// project keeps shorter names, kMicTravelNames, which never change.)
constexpr std::array<const char*, engine::kMicTravels> kDelays{"from the nearest mic", "as in the room",
                                                               "none"};

/// A color as JUCE wants it.
juce::Colour of(juce::uint32 c) { return juce::Colour(c); }

}  // namespace

/// JUCE's dark controls in the window's colors.
PianoEditor::Look::Look() {
  const juce::uint32 field = 0xff303339, hot = 0xff5d6673;
  setColourScheme({of(color::kGround), of(field), of(color::kPanel), of(color::kLine), of(color::kText),
                   of(hot), of(color::kGround), of(hot), of(color::kText)});
  setColour(juce::Slider::trackColourId, of(hot));
  setColour(juce::Slider::thumbColourId, of(color::kText));
  setColour(juce::Slider::textBoxOutlineColourId, of(0x00000000));
  setColour(juce::TextButton::buttonOnColourId, of(hot));
  setColour(juce::TextButton::textColourOnId, of(color::kText));
}

/// Everything is there from the start, but for the list.
PianoEditor::PianoEditor(GrandProcessor& processor)
    : juce::AudioProcessorEditor(processor),
      processor_(processor),
      tips_(this),
      view_([this](const MicSetup& s) { give(s); },
            [this](output::Vec3 place) { return processor_.allowed(place); },
            [this](int mic) { choose(mic); }) {
  setLookAndFeel(&look_);
  setOpaque(true);

  for (juce::TextButton* const b : {&microphones_, &all_}) {
    b->setClickingTogglesState(true);
    b->setRadioGroupId(1);
    addAndMakeVisible(*b);
  }
  microphones_.setToggleState(true, juce::dontSendNotification);
  microphones_.setConnectedEdges(juce::Button::ConnectedOnRight);
  all_.setConnectedEdges(juce::Button::ConnectedOnLeft);
  microphones_.onClick = [this] { show_microphones(true); };
  all_.onClick = [this] { show_microphones(false); };

  if (juce::RangedAudioParameter* const p = processor.host_param("soundboard"); p != nullptr) {
    board_.addItemList(p->getAllValueStrings(), 1);
    board_link_ = std::make_unique<juce::ComboBoxParameterAttachment>(*p, board_);
  }
  board_.setTooltip("The soundboard. A change builds the piano anew: a moment of silence");
  addAndMakeVisible(board_);
  output_.setSliderStyle(juce::Slider::LinearBar);
  output_.setTooltip("The output's level");
  if (juce::RangedAudioParameter* const p = processor.host_param("output_gain_db"); p != nullptr)
    output_link_ = std::make_unique<juce::SliderParameterAttachment>(*p, output_);
  output_.textFromValueFunction = [](double x) { return "output: " + juce::String(x, 1) + " dB"; };
  output_.valueFromTextFunction = [](const juce::String& text) {
    return text.retainCharacters("-+0123456789.").getDoubleValue();
  };
  output_.updateText();
  addAndMakeVisible(output_);
  plays_.setFont(juce::FontOptions(13.0F));
  plays_.setColour(juce::Label::textColourId, of(color::kSoft));
  plays_.setMinimumHorizontalScale(1.0F);
  addAndMakeVisible(plays_);

  addAndMakeVisible(view_);
  for (int m = 0; m < engine::MicRig::kMics; ++m) {
    auto& strip = strips_[static_cast<std::size_t>(m)];
    strip = std::make_unique<MicStrip>(
        processor, m, [this](const MicSetup& s) { give(s); }, [this, m] { choose(m); });
    addAndMakeVisible(*strip);
  }
  for (std::size_t p = 0; p < linked_.size(); ++p) {
    linked_[p].setButtonText("linked");
    linked_[p].setTooltip("The two move, turn and change their kind together");
    linked_[p].onClick = [this, p] {
      MicSetup to = setup_;
      to.linked[p] = linked_[p].getToggleState();
      give(to);
    };
    addAndMakeVisible(linked_[p]);
  }
  for (std::size_t t = 0; t < kDelays.size(); ++t)
    travel_.addItem("distance delay: " + juce::String(kDelays[t]), static_cast<int>(t) + 1);
  travel_.setTooltip(
      "Sound takes 2.9 ms for every meter. Count it from the nearest microphone, which is then heard at "
      "once; or in full, as in the room; or not at all");
  travel_.onChange = [this] {
    MicSetup to = setup_;
    to.rig.travel = static_cast<engine::MicTravel>(travel_.getSelectedItemIndex());
    give(to);
  };
  addAndMakeVisible(travel_);
  even_.setTooltip(
      "On: as loud wherever a microphone stands as from a meter away, so that only the tone changes. Off: "
      "loud near the piano and soft far away, as in the room");
  even_.onClick = [this] {
    MicSetup to = setup_;
    for (engine::MicStand& s : to.rig.stand) s.at.even = even_.getToggleState();
    give(to);
  };
  addAndMakeVisible(even_);
  room_.setTooltip("Twice as much of the room, or back; the wheel does it by degrees");
  room_.onClick = [this] { view_.zoom(); };
  addAndMakeVisible(room_);

  setSize(kWidth, kHeight);
  show(processor.mics());
  choose(0);
  look();
  startTimerHz(kLooksPerS);
}

/// The controls let go of the colors before these go.
PianoEditor::~PianoEditor() {
  stopTimer();
  setLookAndFeel(nullptr);
}

/// To the processor, which has the engine and its helpers told at once, and to every part of the window.
void PianoEditor::give(const MicSetup& setup) {
  show(setup);
  processor_.set_mics(setup);
}

/// Without a word to anybody.
void PianoEditor::show(const MicSetup& setup) {
  setup_ = setup;
  view_.show(setup);
  for (const auto& strip : strips_) strip->show(setup);
  constexpr auto kQuiet = juce::dontSendNotification;
  for (std::size_t p = 0; p < linked_.size(); ++p) linked_[p].setToggleState(setup.linked[p], kQuiet);
  travel_.setSelectedItemIndex(static_cast<int>(setup.rig.travel), kQuiet);
  const auto& stands = setup.rig.stand;
  even_.setToggleState(std::all_of(stands.begin(), stands.end(), [](const auto& s) { return s.at.even; }),
                       kQuiet);
}

/// In the picture and among the strips.
void PianoEditor::choose(int mic) {
  view_.choose(mic);
  for (int m = 0; m < engine::MicRig::kMics; ++m) strip(m).show_chosen(m == mic);
}

/// What a project that is loaded, a prepare or the helpers have changed.
void PianoEditor::look() {
  if (const MicSetup now = processor_.mics(); !(now == setup_)) show(now);
  if (std::optional<BoardShape> board = processor_.shape(); board) {
    for (const auto& strip : strips_) strip->show_plan(board->plan);
    view_.show_outline(std::move(board->outline));  // each keeps to itself whether that is news
  }
  const bool plays = processor_.has_mics();
  view_.show_playing(plays);
  for (int m = 0; m < engine::MicRig::kMics; ++m) {
    const std::optional<output::MicHeard> heard = processor_.heard(m);
    view_.show_heard(m, heard ? std::optional(heard->setting.place) : std::nullopt);
  }
  const juce::String line = to_juce(processor_.what_plays());
  plays_.setText(line.isEmpty() ? juce::String("Nothing yet: the host has not begun") : "Plays: " + line,
                 juce::dontSendNotification);
  plays_.setColour(juce::Label::textColourId, of(plays ? color::kSoft : color::kPair[0]));
}

/// The list is another editor of JUCE's, a child of this one.
void PianoEditor::show_microphones(bool microphones) {
  (microphones ? microphones_ : all_).setToggleState(true, juce::dontSendNotification);
  if (!microphones && list_ == nullptr) {
    list_ = std::make_unique<juce::GenericAudioProcessorEditor>(processor);
    addChildComponent(*list_);
    resized();
  }
  if (list_ != nullptr) list_->setVisible(!microphones);
  view_.setVisible(microphones);
  for (const auto& strip : strips_) strip->setVisible(microphones);
  for (juce::Component& c : linked_) c.setVisible(microphones);
  for (juce::Component* const c :
       {static_cast<juce::Component*>(&travel_), static_cast<juce::Component*>(&even_),
        static_cast<juce::Component*>(&room_)})
    c->setVisible(microphones);
  repaint();
}

/// The title, and the pairs' names over their strips.
void PianoEditor::paint(juce::Graphics& g) {
  g.fillAll(of(color::kGround));
  g.setColour(of(color::kText));
  g.setFont(juce::FontOptions(19.0F, juce::Font::bold));
  g.drawText("BDSM Piano", kEdge + 2, kEdge - 2, 160, 26, juce::Justification::centredLeft);
  g.setColour(of(color::kSoft));
  g.setFont(juce::FontOptions(13.0F));
  g.drawText("soundboard", board_.getBounds().translated(-86, 0).withWidth(80),
             juce::Justification::centredRight);
  if (!view_.isVisible()) return;
  g.setFont(juce::FontOptions(13.0F, juce::Font::bold));
  for (std::size_t p = 0; p < linked_.size(); ++p) {
    g.setColour(of(color::kPair[p]));
    g.drawText(p == 0 ? "Pair A" : "Pair B", linked_[p].getBounds().translated(-60, 0),
               juce::Justification::centredLeft);
  }
}

/// As the overview draws it.
void PianoEditor::resized() {
  juce::Rectangle<int> left = getLocalBounds().reduced(kEdge);
  juce::Rectangle<int> top = left.removeFromTop(kHeader - kEdge);
  juce::Rectangle<int> controls = top.removeFromTop(24);
  controls.removeFromLeft(170);
  microphones_.setBounds(controls.removeFromLeft(110));
  all_.setBounds(controls.removeFromLeft(110));
  output_.setBounds(controls.removeFromRight(150));
  controls.removeFromRight(kEdge);
  board_.setBounds(controls.removeFromRight(110));
  plays_.setBounds(top.withTrimmedTop(3));
  if (list_ != nullptr) list_->setBounds(left);

  view_.setBounds(left.removeFromLeft(kPicture));
  left.removeFromLeft(kEdge);
  juce::Rectangle<int> links = left.removeFromTop(kLinks);
  juce::Rectangle<int> footer = left.removeFromBottom(kFooter).withTrimmedTop(6);
  const int half = left.getWidth() / 2;
  for (std::size_t p = 0; p < linked_.size(); ++p)
    linked_[p].setBounds(links.withX(left.getX() + static_cast<int>(p) * half + 62).withWidth(90));
  const int wide = (left.getWidth() - 3 * 4) / 4;
  for (const auto& strip : strips_) {
    strip->setBounds(left.removeFromLeft(wide));
    left.removeFromLeft(4);
  }
  juce::Rectangle<int> row = footer.removeFromTop(kRow);
  room_.setBounds(row.removeFromRight(130));
  row.removeFromRight(kEdge);
  travel_.setBounds(row);
  even_.setBounds(footer.removeFromBottom(kRow));
}

}  // namespace bdsm::plugin::piano
