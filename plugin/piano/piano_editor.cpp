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

#include "pen.hpp"
#include "piano_plugin.hpp"
#include "sheet.hpp"
#include "state.hpp"

namespace bdsm::plugin::piano {

namespace {

using Box = juce::Rectangle<int>;
using Where = juce::Justification;
using Sheet = PianoEditor::Sheet;

// Where everything stands [px].
const Box kSheetArea{6, 6, PianoEditor::kWidth - 12, PianoEditor::kHeight - 12};  // the frame
constexpr int kTopLine = 56;                                                      // under the top row
const Box kViews{32, 80, 780, 676};                                               // the three views
const Box kKeyRow{32, 760, KeyRow::kWidth, KeyRow::kHeight};                      // the keys
constexpr int kTable = 826;                  // the right part's left edge
constexpr int kTableTop = 62;                // and its upper one
constexpr int kPairHead = 20, kPairGap = 8;  // the line over a pair of strips, and the room between two pairs
constexpr int kFirstPair = kTableTop + 42;   // the first of those lines
constexpr int kPairHigh = kPairHead + 2 * MicStrip::kHeight + kPairGap;
const Box kOutputs{kTable, 426, OutputTable::kWidth, OutputTable::kHeight};  // the outputs' wiring
const Box kTitle{kTable, 702, MicStrip::kWidth, 130};                        // the title block
const Box kNotes{kTable, 596, MicStrip::kWidth, 98};                         // the notes over it
const Box kMap{32, 80, 780, 436};                                            // the second sheet: partials,
const Box kChart{32, 524, 780, 232};                                         // pitches, both over the keys,
const Box kTuning{kTable, kTableTop, TuningStrip::kWidth, TuningStrip::kHeight};  // the tuning's controls
const Box kBars{kTable, 386, PartialBars::kWidth, PartialBars::kHeight};          // and one key's partials
const Box kList{32, 84, 780, 668};                                                // all parameters
constexpr int kRow = 22;                                                          // a control's height
constexpr double kDrawnRateHz = 48000.0;  // whose partials the map draws: at 44.1 kHz it has the same [Hz]

/// What the sheets show, for the title block.
constexpr std::array<const char*, PianoEditor::kSheets> kTitles{"general arrangement, microphones",
                                                                "strings and tuning", "all parameters"};

/// The ways to count the travel times as the menu has them, in MicTravel's order: "distance delay: ...". (A
/// project keeps shorter names, kMicTravelNames, which never change.)
constexpr std::array<const char*, engine::kMicTravels> kDelays{"from the nearest mic", "as in the room",
                                                               "none"};
/// What one needs to know to use the first sheet.
constexpr std::array<const char*, 5> kHints{
    "measures in mm: X from the hammers, Y from the bass side, Z from the board",
    "double click on a number to type it",
    "the knob at the arrow\xe2\x80\x99s end turns the chosen microphone",
    "the ring around a microphone is where it is heard already",
    "a string glows while it sounds, the brighter the louder"};

/// And the second one.
constexpr std::array<const char*, 5> kStringHints{
    "a mark is one partial of a key, over that key and as high as its pitch",
    "its level is the energy that the key\xe2\x80\x99s strings have in it, as the piano computes them",
    "the bars are the last key\xe2\x80\x99s, or those of the key under the mouse in the chart",
    "a new tuning is heard after one to three seconds",
    "the tuning belongs to the project; a host saves it but does not automate it"};

/// Where the line over pair `p` of the strips begins.
constexpr int pair_top(int p) noexcept { return kFirstPair + p * kPairHigh; }

/// How high this piano's partials lie in equal temperament [Hz].
PartialTable partials_of(PianoModel model) {
  return partial_pitches(engine::GrandPiano::spec_of(model)(kDrawnRateHz));
}

}  // namespace

// ===========================================================================================================
// Made
// ===========================================================================================================

/// Everything is there from the start, but for the list. The controls have made themselves in JUCE's own look
/// by then: so at the end all of them hear of this one.
PianoEditor::PianoEditor(GrandProcessor& piano)
    : juce::AudioProcessorEditor(piano),
      processor_(piano),
      look_(piano.style()),
      tips_(this),
      view_([this](const MicSetup& s) { give(s); },
            [this](output::Vec3 place) { return processor_.allowed(place); },
            [this](int mic) { choose(mic); }),
      outputs_([this](const MicSetup& s) { give(s); }),
      keys_(piano, piano.wrapperType == juce::AudioProcessor::wrapperType_Standalone),
      strung_(piano.model()),
      map_(keys_.middles(), partials_of(strung_)),
      chart_(keys_.middles()),
      tuning_(piano) {
  setLookAndFeel(&look_);
  setOpaque(true);
  setWantsKeyboardFocus(keys_.letters());
  make_top();
  addAndMakeVisible(view_);
  make_table();
  addAndMakeVisible(keys_);
  make_strings();

  setSize(kWidth, kHeight);
  show(piano.mics());
  choose(0);
  show_sheet(Sheet::arrangement);
  look();
  view_.fit();
  wear(piano.style());
  startTimerHz(kLooksPerS);
}

/// The controls let go of the look before it goes.
PianoEditor::~PianoEditor() {
  stopTimer();
  tell_host();
  setLookAndFeel(nullptr);
}

/// Two switches of some buttons each, and four of the host's parameters. When one button of a switch is
/// clicked JUCE clicks the one that goes off too, and first.
void PianoEditor::make_top() {
  constexpr std::array<const char*, kSheets> kNames{"sheet 1   microphones", "sheet 2   strings and tuning",
                                                    "sheet 3   all parameters"};
  constexpr std::array<const char*, 2> kStyles{"blueprint", "paper"};
  const auto one_of = [this](juce::TextButton& button, const char* name, int group) {
    button.setButtonText(name);
    button.setClickingTogglesState(true);
    button.setRadioGroupId(group);
    addAndMakeVisible(button);
  };
  for (std::size_t i = 0; i < sheets_.size(); ++i) {
    one_of(sheets_[i], kNames[i], 1);
    sheets_[i].onClick = [this, i] {
      if (sheets_[i].getToggleState()) show_sheet(static_cast<Sheet>(i));
    };
  }
  for (std::size_t i = 0; i < styles_.size(); ++i) {
    one_of(styles_[i], kStyles[i], 2);
    styles_[i].setTooltip("How the drawing looks. The project keeps it");
    styles_[i].onClick = [this, i] {
      if (!styles_[i].getToggleState()) return;
      processor_.set_style(static_cast<Style>(i));
      wear(static_cast<Style>(i));
      untold_ = true;
    };
  }

  const auto choose_from = [this](const char* id, juce::ComboBox& box, auto& link) {
    juce::RangedAudioParameter* const p = processor_.host_param(id);
    if (p == nullptr) return;
    box.addItemList(p->getAllValueStrings(), 1);
    link = std::make_unique<juce::ComboBoxParameterAttachment>(*p, box);
  };
  choose_from("piano", piano_, piano_link_);
  piano_.setTooltip(
      "Which piano it is, by its length from the keys to the tail. Each has its own strings and its own "
      "soundboard, and the microphones go to the same places at the other one. A change builds the piano "
      "anew, which takes some seconds of silence");
  choose_from("soundboard", board_, board_link_);
  board_.setTooltip(
      "What the strings stand on. Simplified: a board that costs little. Live: every mode of a computed one "
      "up to 10 kHz, for seven fast cores. Full, live: all of them up to 16 kHz, for six. A change builds "
      "the piano anew, which takes some seconds of silence. On the full one the dampers' strength and the "
      "soft pedal's felt are built in as well");
  if (juce::RangedAudioParameter* const p = processor_.host_param("metal"); p != nullptr)
    metal_link_ = std::make_unique<juce::ButtonParameterAttachment>(*p, metal_);
  metal_.setTooltip(
      "The metal in the bass, on the full live soundboard only. On: every string also pulls along itself, "
      "and a string that is struck hard stretches. Off: neither, which leaves the computer more time. A "
      "change builds the piano anew, which takes some seconds of silence");
  output_.setSliderStyle(juce::Slider::LinearBar);
  output_.setTooltip("The output's level");
  if (juce::RangedAudioParameter* const p = processor_.host_param("output_gain_db"); p != nullptr)
    output_link_ = std::make_unique<juce::SliderParameterAttachment>(*p, output_);
  output_.textFromValueFunction = [](double x) { return "output: " + juce::String(x, 1) + " dB"; };
  output_.valueFromTextFunction = [](const juce::String& text) {
    return text.retainCharacters("-+0123456789.").getDoubleValue();
  };
  output_.updateText();
  plays_.setFont(letters(13.0F));
  plays_.setBorderSize({0, 2, 0, 0});
  plays_.setMinimumHorizontalScale(1.0F);
  room_.setTooltip("Twice as much of the room, or back; the wheel does it by degrees");
  room_.onClick = [this] { view_.zoom(); };
  for (juce::Component* const c :
       std::initializer_list<juce::Component*>{&piano_, &board_, &metal_, &output_, &plays_, &room_})
    addAndMakeVisible(*c);
}

/// Four strips, two links, two controls for all of the microphones, and where they go.
void PianoEditor::make_table() {
  for (int m = 0; m < engine::MicRig::kMics; ++m) {
    auto& strip = strips_[static_cast<std::size_t>(m)];
    strip = std::make_unique<MicStrip>(
        processor_, m, [this](const MicSetup& s) { give(s); }, [this, m] { choose(m); },
        [this](output::Vec3 place) { return processor_.allowed(place); });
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
  addAndMakeVisible(outputs_);
}

/// They are seen when their sheet is.
void PianoEditor::make_strings() {
  for (juce::Component* const c : std::initializer_list<juce::Component*>{&map_, &chart_, &tuning_, &bars_})
    addChildComponent(*c);
}

// ===========================================================================================================
// What it shows
// ===========================================================================================================

/// To the processor, which has the engine and its helpers told at once, and to every part of the window.
void PianoEditor::give(const MicSetup& setup) {
  show(setup);
  processor_.set_mics(setup);
  untold_ = true;
}

/// Not at every step of a hand on its way: thirty times a second would be too often for some hosts.
void PianoEditor::tell_host() {
  if (!untold_ || isMouseButtonDownAnywhere()) return;
  untold_ = false;
  processor_.updateHostDisplay(
      juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
}

/// Without a word to anybody.
void PianoEditor::show(const MicSetup& setup) {
  setup_ = setup;
  view_.show(setup);
  for (const auto& strip : strips_) strip->show(setup);
  outputs_.show(setup);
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

/// Every control asks for its colors again.
void PianoEditor::wear(Style style) {
  look_.use(style);
  for (std::size_t i = 0; i < styles_.size(); ++i)
    styles_[i].setToggleState(static_cast<Style>(i) == style, juce::dontSendNotification);
  sendLookAndFeelChange();
}

/// What a project that is loaded, a prepare, the helpers or the audio thread have changed.
void PianoEditor::look() {
  if (processor_.style() != look_.style()) wear(processor_.style());
  if (const MicSetup now = processor_.mics(); !(now == setup_)) show(now);
  if (std::optional<BoardShape> board = processor_.shape(); board) {
    for (const auto& strip : strips_) strip->show_plan(board->plan);
    // The title says how long the piano is.
    if (view_.show_board(std::move(board->outline), board->plan)) repaint();
  }
  // What the project asks for decides, and not what plays: a hand may choose before the piano is there.
  metal_.setEnabled(board_.getSelectedItemIndex() == static_cast<int>(engine::piano::Soundboard::full));
  const bool plays = processor_.has_mics();
  view_.show_playing(plays);
  for (int m = 0; m < engine::MicRig::kMics; ++m) {
    const std::optional<output::MicHeard> heard = processor_.heard(m);
    view_.show_heard(m, heard ? std::optional(heard->setting.place) : std::nullopt);
  }
  OutputTable::Outputs used{};
  for (std::size_t o = 0; o < used.size(); ++o)
    used[o] = processor_.getChannelCountOfBus(false, static_cast<int>(o)) > 0;
  outputs_.show_used(used);
  juce::String line = to_juce(processor_.what_plays());
  const juce::String advice = to_juce(processor_.advice());
  line = line.isEmpty() ? juce::String("Nothing yet: the host has not begun") : "Plays: " + line;
  if (advice.isNotEmpty()) line += ". " + advice;
  plays_.setText(line, juce::dontSendNotification);
  plays_.setTooltip(line);  // a path in it may be longer than the window has room for
  plays_.setColour(juce::Label::textColourId,
                   color_of(*this, plays && advice.isEmpty() ? Ink::soft : Ink::text));
  keys_.look();
  if (const PianoModel now = processor_.model(); std::exchange(strung_, now) != now)
    map_.string(partials_of(now));
  if (sheet_ != Sheet::parameters) processor_.look_at_partials(energies_);
  if (sheet_ == Sheet::arrangement) light_strings();
  if (sheet_ == Sheet::strings) look_at_strings();
  tell_host();
  // Letters go nowhere while the window is in front but none of its parts has the focus.
  if (keys_.letters() && isShowing()) {
    const juce::Component* const has = getCurrentlyFocusedComponent();
    const juce::ComponentPeer* const window = getPeer();
    if (window != nullptr && window->isFocused() && (has == nullptr || has->isParentOf(this)))
      grabKeyboardFocus();
  }
}

/// The strings of a key are one line in the plan, so all that they hold is taken together.
void PianoEditor::light_strings() {
  KeyLevels keys = key_energies(energies_);
  plan_scale_.follow(keys, 1.0F / kLooksPerS);
  for (float& k : keys) k = plan_scale_.brightness(k);
  view_.show_strings(keys);
}

/// The bars are those of the key under the mouse, or else of the one that was played last.
void PianoEditor::look_at_strings() {
  tuning_.look();
  const KeyCents cents = processor_.cents();
  chart_.show(cents);
  map_.tune(cents);
  scale_.follow(energies_, 1.0F / kLooksPerS);
  map_.show(energies_, scale_);
  const int key = map_.pointed().value_or(keys_.last());
  const auto k = static_cast<std::size_t>(key);
  bars_.show(key, map_.pitches()[k], energies_[k], scale_);
}

/// The top row and the keys are on every sheet, and no part of any.
template <class F>
void PianoEditor::each_part(F&& f) {
  for (juce::Component* const c :
       std::initializer_list<juce::Component*>{&view_, &travel_, &even_, &outputs_, &room_})
    f(*c, Sheet::arrangement);
  for (const auto& strip : strips_) f(*strip, Sheet::arrangement);
  for (juce::ToggleButton& link : linked_) f(link, Sheet::arrangement);
  for (juce::Component* const c : std::initializer_list<juce::Component*>{&map_, &chart_, &tuning_, &bars_})
    f(*c, Sheet::strings);
  if (list_ != nullptr) f(*list_, Sheet::parameters);
}

/// The list is another editor of JUCE's, a child of this one.
void PianoEditor::show_sheet(Sheet sheet) {
  sheet_ = sheet;
  sheets_[static_cast<std::size_t>(sheet)].setToggleState(true, juce::dontSendNotification);
  if (sheet == Sheet::parameters && list_ == nullptr) {
    list_ = std::make_unique<juce::GenericAudioProcessorEditor>(processor);
    addChildComponent(*list_);
    list_->setBounds(kList);
    list_->sendLookAndFeelChange();
  }
  each_part([sheet](juce::Component& c, Sheet of) { c.setVisible(of == sheet); });
  repaint();
}

// ===========================================================================================================
// The letters of the computer's keyboard
// ===========================================================================================================

/// Those that nobody nearer to the focus has wanted.
bool PianoEditor::keyPressed(const juce::KeyPress& key) { return keys_.letter(key); }
/// JUCE tells only that something has changed. While somebody types a number no letter plays.
bool PianoEditor::keyStateChanged(bool) {
  if (dynamic_cast<const juce::TextEditor*>(getCurrentlyFocusedComponent()) != nullptr) return false;
  return keys_.letters_changed();
}
/// The letters go somewhere else from now on, and nobody would hear of their end.
void PianoEditor::focusLost(FocusChangeType) { keys_.let_go(); }

// ===========================================================================================================
// The sheet
// ===========================================================================================================

/// What isn't a control: frame, title, words, notes.
void PianoEditor::paint(juce::Graphics& g) {
  const Pen pen(g, *this);
  g.fillAll(pen[Ink::ground]);
  const juce::Rectangle<float> frame = kSheetArea.toFloat(), inner = frame.reduced(kStrip);
  paint_frame(pen, frame);
  const float line = static_cast<float>(kTopLine);
  pen.line({inner.getX(), line}, {inner.getRight(), line}, pen[Ink::line], Pen::kMiddle);
  pen.words("BDSM PIANO", {34.0F, inner.getY(), 130.0F, line - inner.getY()}, Where::centredLeft,
            pen[Ink::text], 20.0F, Weight::bold);
  pen.words("soundboard", board_.getBounds().translated(-76, 0).withWidth(70).toFloat(), Where::centredRight,
            pen[Ink::soft], 12.0F);

  const auto sheet = static_cast<std::size_t>(sheet_);
  paint_title(pen, kTitle.toFloat(), view_.piano(), kTitles[sheet], static_cast<int>(sheet) + 1, kSheets);
  if (sheet_ == Sheet::strings) paint_notes(pen, kNotes.toFloat(), kStringHints);
  if (sheet_ != Sheet::arrangement) return;
  paint_notes(pen, kNotes.toFloat(), kHints);

  // The table's title and head.
  const auto left = static_cast<float>(kTable);
  const juce::Rectangle<float> title(left, static_cast<float>(kTableTop), MicStrip::kWidth, 20.0F);
  const float wide = Pen::width("MICROPHONES", 15.0F, Weight::bold);
  pen.words("MICROPHONES", title, Where::centredLeft, pen[Ink::text], 15.0F, Weight::bold);
  pen.words("drag one in any of the three views", title.withTrimmedLeft(wide + 9.0F), Where::centredLeft,
            pen[Ink::soft], 12.0F);
  for (const MicStrip::Column& c : MicStrip::kColumns)
    pen.words(
        c.head,
        {left + static_cast<float>(c.from), title.getBottom() + 4.0F, static_cast<float>(c.wide), 14.0F},
        c.right ? Where::centredRight : Where::centredLeft, pen[Ink::soft], 12.0F);
  const float under = title.getBottom() + 20.0F;
  pen.line({left, under}, {left + MicStrip::kWidth, under}, pen[Ink::line], Pen::kMiddle);
  for (int p = 0; p < static_cast<int>(linked_.size()); ++p)
    pen.words(p == 0 ? "PAIR A" : "PAIR B", {left, static_cast<float>(pair_top(p)), 60.0F, kPairHead},
              Where::centredLeft, pen[pair_ink(2 * p)], 13.0F, Weight::bold);
}

/// As the overview draws it. The window has one size.
void PianoEditor::resized() {
  sheets_[0].setBounds(176, 28, 140, kRow), sheets_[1].setBounds(316, 28, 164, kRow);
  sheets_[2].setBounds(480, 28, 142, kRow);
  sheets_[0].setConnectedEdges(juce::Button::ConnectedOnRight);
  sheets_[1].setConnectedEdges(juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
  sheets_[2].setConnectedEdges(juce::Button::ConnectedOnLeft);
  styles_[0].setBounds(634, 28, 74, kRow), styles_[1].setBounds(708, 28, 62, kRow);
  piano_.setBounds(782, 28, 112, kRow);
  board_.setBounds(970, 28, 104, kRow);
  metal_.setBounds(1080, 28, 62, kRow);
  output_.setBounds(1148, 28, 120, kRow);
  plays_.setBounds(32, 58, 664, 20);
  room_.setBounds(702, 59, 110, 18);

  view_.setBounds(kViews);
  keys_.setBounds(kKeyRow);
  for (int m = 0; m < engine::MicRig::kMics; ++m)
    strip(m).setBounds(kTable, pair_top(m / 2) + kPairHead + m % 2 * MicStrip::kHeight, MicStrip::kWidth,
                       MicStrip::kHeight);
  for (int p = 0; p < static_cast<int>(linked_.size()); ++p)
    linked_[static_cast<std::size_t>(p)].setBounds(kTable + 52, pair_top(p), 70, kPairHead);
  const int under = pair_top(2) + 4;
  travel_.setBounds(kTable, under, 236, kRow);
  even_.setBounds(kTable + 262, under, 180, kRow);
  outputs_.setBounds(kOutputs);
  map_.setBounds(kMap), chart_.setBounds(kChart), tuning_.setBounds(kTuning), bars_.setBounds(kBars);
  if (list_ != nullptr) list_->setBounds(kList);
}

}  // namespace bdsm::plugin::piano
