// -- Tests / BDSM Piano's window: its rows, its hands, its microphones and its keys -------------------------
// OBJECT:    what the window shows and what a hand does in it: the rows, all on the same lines; a click on
//            one, a number that is typed, and whose the keyboard is; the host's parameters; the hands on the
//            figures, on the pedal, on a note and on a microphone; what a microphone is and where it goes; a
//            project loaded while the window is open; the two looks; what the host hears of all that; the
//            stems and the keys, the mouse and the letters on them, and the way of their notes.
// INVARIANT: no display is needed: the mouse is a call of JUCE's callbacks, and nothing is put on a screen.
//            The microphones' sound is another file's matter (test_plugin_mics.cpp).
// ENFORCED:  test (these cases).
// SEE:       plugin/piano/rows.hpp, column.hpp, mic_column.hpp, stage.hpp, key_band.hpp and piano_editor.hpp
//            (what is tested, and the rules); test_plugin_figures.cpp (the figures by themselves);
//            test_plugin_strings.cpp and test_plugin_tuning.cpp (those two parts); mic_setup.hpp (what a link
//            means); plugin/common/hand_notes.hpp (the notes' way).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/piano_params.hpp"

#include "column.hpp"
#include "hand_notes.hpp"
#include "key_band.hpp"
#include "look.hpp"
#include "mic_column.hpp"
#include "mic_place.hpp"
#include "mic_setup.hpp"
#include "parts.hpp"
#include "piano_editor.hpp"
#include "piano_plugin.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_test_util.hpp"
#include "plugin_window_fixture.hpp"
#include "rows.hpp"
#include "stage.hpp"
#include "tuning_setup.hpp"

namespace {

using bdsm::engine::kSteinwayB;
using bdsm::engine::MicRig;
using bdsm::engine::MicSpot;
using bdsm::engine::place_at;
using bdsm::output::length;
using bdsm::output::MicKind;
using bdsm::output::Vec3;
using bdsm::plugin::HandMessage;
using bdsm::plugin::HandNotes;
using bdsm::plugin::KeysDown;
using bdsm::plugin::piano::Column;
using bdsm::plugin::piano::FileRow;
using bdsm::plugin::piano::FlagRow;
using bdsm::plugin::piano::HandKeys;
using bdsm::plugin::piano::Ink;
using bdsm::plugin::piano::KeyBand;
using bdsm::plugin::piano::kKeyA4;
using bdsm::plugin::piano::kKeys;
using bdsm::plugin::piano::kLowestNote;
using bdsm::plugin::piano::kPartCount;
using bdsm::plugin::piano::kRowBase;
using bdsm::plugin::piano::kRowHigh;
using bdsm::plugin::piano::kRowLine;
using bdsm::plugin::piano::kRowName;
using bdsm::plugin::piano::kWordsFoot;
using bdsm::plugin::piano::line_of;
using bdsm::plugin::piano::Look;
using bdsm::plugin::piano::MenuRow;
using bdsm::plugin::piano::meters_of;
using bdsm::plugin::piano::MicColumn;
using bdsm::plugin::piano::MicSetup;
using bdsm::plugin::piano::mm_text;
using bdsm::plugin::piano::moved_to;
using bdsm::plugin::piano::OverKeys;
using bdsm::plugin::piano::Part;
using bdsm::plugin::piano::PianoEditor;
using bdsm::plugin::piano::PianoFigure;
using bdsm::plugin::piano::PickRow;
using bdsm::plugin::piano::Scene;
using bdsm::plugin::piano::SlideRow;
using bdsm::plugin::piano::Stage;
using bdsm::plugin::piano::StringMotion;
using bdsm::plugin::piano::Style;
using bdsm::plugin::piano::TuningSetup;
using bdsm::plugin::piano::utf8;
using bdsm::plugin::piano::WordRow;
using bdsm::plugin::test::child;
using bdsm::plugin::test::param;
using bdsm::plugin::test::plain;
using bdsm::plugin::test::set_plain;
using bdsm::plugin::test::grand::kBlock;
using bdsm::plugin::test::grand::kRate;
using bdsm::plugin::test::grand::make_grand;
using bdsm::plugin::test::grand::mouse;
using bdsm::plugin::test::grand::picture_of;
using bdsm::plugin::test::grand::Window;
using Point = juce::Point<float>;

constexpr auto kByHand = juce::sendNotificationSync;  ///< as a hand moves a control

/// An index as C++'s arrays want it.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }
/// How far two places are apart [m].
double apart(Vec3 a, Vec3 b) { return length(a - b); }
/// The pointer's events for a component: down and up at one place.
void click(juce::Component& c, Point p) {
  c.mouseDown(mouse(c, p, p));
  c.mouseUp(mouse(c, p, p, 0));
}
/// `c` and all that is in it, to any depth, one after the other to `each`.
template <class F>
void all_in(juce::Component& c, F&& each) {
  each(c);
  for (juce::Component* const child : c.getChildren()) all_in(*child, each);
}
/// The n-th row of words in a column, from the top.
PickRow& words_in(Column& column, int n) {
  for (juce::Component* const c : column.getChildren())
    if (auto* const row = dynamic_cast<PickRow*>(c); row != nullptr && n-- == 0) return *row;
  FAIL("no such row of words");
  std::abort();
}

// ===========================================================================================================
// The rows
// ===========================================================================================================

/// What is on the ground in a picture of a component, two pixels to the point, as numbers from 0 to 1.
class Inked {
 public:
  /// Of this one, as it lies in the window.
  Inked(PianoEditor& window, juce::Component& c)
      : picture_(window.createComponentSnapshot(window.getLocalArea(&c, c.getLocalBounds()), true, kScale)),
        ground_(window.findColour(static_cast<int>(Ink::ground)).getBrightness()) {}
  /// The most between two places from left to right, in the line of pixels at the height y [pt].
  [[nodiscard]] float most(float from, float to, float y) const {
    float best = 0.0F;
    for (int x = pixel(from); x < pixel(to); ++x) best = std::max(best, ink(x, pixel(y)));
    return best;
  }
  /// The least there.
  [[nodiscard]] float least(float from, float to, float y) const {
    float best = 1.0F;
    for (int x = pixel(from); x < pixel(to); ++x) best = std::min(best, ink(x, pixel(y)));
    return best;
  }
  /// And all of it [pt].
  [[nodiscard]] float sum(float from, float to, float y) const {
    float all = 0.0F;
    for (int x = pixel(from); x < pixel(to); ++x) all += ink(x, pixel(y));
    return all / kScale;
  }
  /// The first and the last place from left to right with ink between two heights [pt].
  [[nodiscard]] juce::Range<float> reach(float from, float to, float top, float foot) const {
    int first = picture_.getWidth(), last = -1;
    for (int y = pixel(top); y < pixel(foot); ++y)
      for (int x = pixel(from); x < pixel(to); ++x)
        if (ink(x, y) > 0.12F) first = std::min(first, x), last = std::max(last, x);
    return {static_cast<float>(first) / kScale, static_cast<float>(last + 1) / kScale};
  }

 private:
  static constexpr float kScale = 2.0F;  ///< pixels to the point
  /// The pixel in which a place lies.
  static int pixel(float p) { return static_cast<int>(std::floor(kScale * p + 0.001F)); }
  /// How far a pixel stands out.
  [[nodiscard]] float ink(int x, int y) const {
    return picture_.getBounds().contains(x, y) ? std::abs(picture_.getPixelAt(x, y).getBrightness() - ground_)
                                               : 0.0F;
  }
  juce::Image picture_;  ///< what is seen
  float ground_;         ///< and what is nothing
};

/// Whether a component is one of the rows with a name at the left, a value at the right and a line under
/// both.
bool is_row(const juce::Component& c) {
  const auto is = [&c](auto* kind) { return dynamic_cast<decltype(kind)>(&c) != nullptr; };
  return is(static_cast<const SlideRow*>(nullptr)) || is(static_cast<const MenuRow*>(nullptr)) ||
         is(static_cast<const FlagRow*>(nullptr)) || is(static_cast<const WordRow*>(nullptr)) ||
         is(static_cast<const FileRow*>(nullptr));
}

/// The rows of a column that one sees, each against the measures of rows.hpp. How many there are.
int check_rows(PianoEditor& window, Column& column) {
  int rows = 0;
  for (juce::Component* const c : column.getChildren()) {
    if (!c->isVisible()) continue;
    CAPTURE(rows, c->getTitle().toStdString());
    CHECK((c->getX() == 0 && c->getWidth() == Column::kWidth && c->getY() % kRowHigh == 0));
    if (!is_row(*c)) continue;
    ++rows;
    CHECK(c->getHeight() == kRowHigh);
    const auto wide = static_cast<float>(c->getWidth());
    const Inked ink(window, *c);
    // The name begins at its place, and the value ends at the right edge.
    const juce::Range<float> name = ink.reach(kRowName - 4.0F, 0.6F * wide, 8.0F, kRowBase);
    CHECK((name.getStart() >= kRowName - 0.01F && name.getStart() < kRowName + 2.6F));
    const juce::Range<float> value = ink.reach(0.6F * wide, wide, 8.0F, kRowBase);
    CHECK((value.getEnd() > wide - 2.6F && value.getEnd() <= wide));
    // Both stand on one line: over it is ink, and under it only what hangs below, as of a g.
    // A switch has a circle beside its word: the last two letters of a value are enough.
    for (const auto& [from, to] : {std::pair(kRowName, 0.5F * wide), std::pair(wide - 15.0F, wide)}) {
      const float on = ink.sum(from, to, kRowBase - 0.75F), under = ink.sum(from, to, kRowBase + 0.75F);
      CAPTURE(from, on, under);
      CHECK(under <= 0.4F * on);  // a dash has neither
      if (from == kRowName) CHECK(on > 1.0F);
    }
    // The line lies under all of it, one point high.
    for (const float y : {kRowLine - 0.25F, kRowLine + 0.25F})
      CHECK(ink.least(kRowName + 0.5F, wide - 0.5F, y) > 0.03F);
    const float line = ink.sum(kRowName, wide, kRowLine - 0.25F);
    for (const float y : {kRowLine - 0.75F, kRowLine + 0.75F})
      CHECK(ink.sum(kRowName, wide, y) < 0.5F * line);
  }
  return rows;
}

// Claim: in every part of the piano and on every page every row stands on the same lines: 48 points from one
// to the next, the names begin at 28 and the values end at the right edge, all words stand on one line, and
// the line under them lies at one height; the two rows of the top line as well.
TEST_CASE("window: every row on the same lines", "[grand][window]") {
  Window w;
  w.grand->prepareToPlay(kRate, kBlock);
  w.editor.look();
  int rows = 0;
  for (int p = 0; p < kPartCount; ++p) {
    const auto part = static_cast<Part>(p);
    w.editor.open(part);
    CAPTURE(p);
    for (int page = 0; page < (part == Part::mics ? MicColumn::kPages : 1); ++page) {
      if (part == Part::mics) w.editor.mics().turn_to(static_cast<MicColumn::Page>(page));
      rows += check_rows(w.editor, w.editor.column(part));
    }
  }
  CHECK(rows == 3 + 5 + 7 + 5 + 7 + 9 + 7 + 8);

  auto& output = child<juce::Slider>(w.editor, utf8("The output\xe2\x80\x99s level"));
  auto& piano = child<juce::ComboBox>(w.editor, "Which piano it is");
  CHECK((output.getY() == piano.getY() && output.getRight() == w.editor.column(Part::board).getRight()));
  const Inked top(w.editor, output), menu(w.editor, piano);
  for (const Inked* const ink : {&top, &menu}) {
    const float on = ink->sum(0.0F, 120.0F, kRowBase - 0.75F),
                under = ink->sum(0.0F, 120.0F, kRowBase + 0.75F);
    CHECK((on > 1.0F && under < 0.4F * on));
  }
}

// Claim: a number is read as people write it, with the row's unit or none, with a comma or a point, and what
// is none changes nothing; what the row says is the number that a person would type; one that lies beyond the
// ends is the end.
TEST_CASE("window: a typed number", "[grand][window]") {
  SlideRow hz({"A", "pitch"}, "Hz", 1);
  hz.range(300.0, 600.0, 440.0);
  hz.setValue(440.0, kByHand);
  CHECK(hz.text() == "440.0");
  for (const auto& [text, is] :
       {std::pair("415", 415.0), std::pair("440,5", 440.5), std::pair(" 442.25 Hz", 442.25),
        std::pair("443hz", 443.0), std::pair("9000", 600.0)}) {
    CAPTURE(text);
    CHECK((hz.type(text) && hz.getValue() == is));
  }
  for (const char* const none : {"", "Hz", "a4", "0.44 kHz", "4 4 0", "4-4", "1.2.3", "440 cents"}) {
    CAPTURE(none);
    CHECK((!hz.type(none) && hz.getValue() == 600.0));
  }
  SlideRow part({"p", "part"}, "%", 0, 100.0);
  part.range(-1.0, 1.0, 0.0);
  CHECK((part.type("12,5 %") && std::abs(part.getValue() - 0.125) < 1e-12));
  CHECK((part.type(utf8("\xe2\x88\x92"
                        "50")) &&
         part.getValue() == -0.5 &&
         part.text() == utf8("\xe2\x88\x92"
                             "50")));
  part.setValue(-0.001, kByHand);
  CHECK(part.text() == "0");  // what rounds to nothing has no sign
  SlideRow times({{}, "strength"}, utf8("\xc3\x97"), 2);
  times.range(0.0, 4.0, 1.0);
  CHECK((times.type("2 x") && times.getValue() == 2.0 && times.text() == "2.00"));
}

// Claim: a click on a row's words leaves its value, and one on its line brings the handle there; so a double
// click on the value finds it as it was and opens the field to type another, and one on the line brings the
// usual value back.
TEST_CASE("window: a click on a row", "[grand][window]") {
  Look look(Style::black);  // where the handle can be is the look's matter
  SlideRow row({"A", "pitch"}, "Hz", 1);
  row.setLookAndFeel(&look);
  row.setSize(Column::kWidth, kRowHigh);
  row.range(300.0, 600.0, 440.0);
  row.setValue(410.0, kByHand);
  // What JUCE tells of a double click.
  const auto twice = [&row](Point p) {
    click(row, p);
    row.mouseDown(mouse(row, p, p)), row.mouseDoubleClick(mouse(row, p, p)), row.mouseUp(mouse(row, p, p, 0));
  };
  const auto field = [&row] {
    juce::TextEditor* found = nullptr;
    all_in(row, [&found](juce::Component& c) {
      if (auto* const it = dynamic_cast<juce::TextEditor*>(&c)) found = it;
    });
    return found;
  };
  const Point there = line_of(row).getPointAlongLineProportionally(0.9F);
  for (const float y : {3.0F, kRowBase, kWordsFoot - 0.5F}) {
    CAPTURE(y);
    click(row, {there.x, y});
    CHECK((row.getValue() == 410.0 && !row.held()));
  }
  twice({static_cast<float>(row.getWidth()) - 12.0F, kWordsFoot - 0.5F});
  REQUIRE(field() != nullptr);
  CHECK((row.getValue() == 410.0 && field()->getText() == "410.0"));
  for (const float y : {kWordsFoot + 0.5F, kRowLine, static_cast<float>(kRowHigh) - 1.0F}) {
    CAPTURE(y);
    row.setValue(410.0, kByHand);
    click(row, {there.x, y});
    CHECK(std::abs(row.getValue() - 570.0) < 1.5);
  }
  twice(there);
  CHECK(row.getValue() == 440.0);
  row.setLookAndFeel(nullptr);
}

// Claim: in a host nothing in the window takes the computer's keyboard, in neither look and on no page, but
// the field that a number is typed into, for as long as it is open. So no arrow key steps a menu on, and the
// host's own keys stay the host's.
TEST_CASE("window: the keyboard is not the window's", "[grand][window]") {
  Window w;
  const auto takers = [&w] {
    std::vector<juce::Component*> found;
    all_in(w.editor, [&found](juce::Component& c) {
      if (c.getWantsKeyboardFocus()) found.push_back(&c);
    });
    return found;
  };
  CHECK(takers().empty());
  child<juce::Button>(w.editor, "Black on white").onClick();
  CHECK(takers().empty());
  auto& row = child<SlideRow>(w.editor.column(Part::hammers), "How the speeds between");
  row.open_field();
  const std::vector<juce::Component*> now = takers();
  REQUIRE(now.size() == 1);
  auto* const field = dynamic_cast<juce::TextEditor*>(now.front());
  REQUIRE((field != nullptr && row.isParentOf(field)));
  field->setText("1.5", juce::dontSendNotification);
  field->onReturnKey();
  CHECK(std::abs(plain(param(*w.grand, "touch_gamma")) - 1.5F) < 1e-6F);
}

// Claim: a measure is read as people write it, and what is no length is none; and a measure in words is in
// whole millimeters.
TEST_CASE("window: a length in words", "[grand][window]") {
  const auto is = [](const char* text, double wanted) {
    const std::optional<double> got = meters_of(juce::String::fromUTF8(text));
    return got && std::abs(*got - wanted) < 1e-12;
  };
  CHECK(is("455", 0.455));
  CHECK(is(" 455 mm", 0.455));
  CHECK(is("45.5 cm", 0.455));
  CHECK(is("0,455 M", 0.455));
  CHECK(is("-20", -0.020));
  CHECK(
      is("\xe2\x88\x92"
         "20",
         -0.020));
  CHECK(is("+ 7", 0.007));
  CHECK(is("0", 0.0));
  for (const char* const none : {"", "mm", "left", "12-3", "1.2.3", "3 ft", "-", ".", "nan", "1e3", "0x10"}) {
    CAPTURE(none);
    CHECK_FALSE(meters_of(none).has_value());
  }
  CHECK(mm_text(0.4554) == "455");
  CHECK(mm_text(-0.0201) == juce::String::fromUTF8("\xe2\x88\x92"
                                                   "20"));
  CHECK(mm_text(-0.0001) == "0");
}

// ===========================================================================================================
// The host's parameters
// ===========================================================================================================

/// A row and the parameter that it holds.
struct Held {
  Part part;          ///< whose column it is in
  const char* tip;    ///< how its tip begins
  const char* id;     ///< the parameter
  const char* typed;  ///< a text that somebody may type there
  float value;        ///< and what the parameter is then
};
constexpr std::array<Held, 11> kHeld{{
    {Part::hammers, "How fast a hammer flies", "hammer_speed_min_mps", "0.75", 0.75F},
    {Part::hammers, "And at the highest one", "hammer_speed_max_mps", "4,5 m/s", 4.5F},
    {Part::hammers, "How the speeds between", "touch_gamma", "1.5", 1.5F},
    {Part::hammers, "How stiff the felt is", "una_corda_felt_scale", "0.8 x", 0.8F},
    {Part::hammers, "Keys, hammers and pedals", "case_noise_level_db", "-6 dB", -6.0F},
    {Part::dampers, "How strongly a damper", "damper_strength_scale", "2", 2.0F},
    {Part::dampers, "Where on its way", "half_pedal_bite", "40 %", 0.4F},
    {Part::dampers, "How much of the way", "half_pedal_width", "30", 0.3F},
    {Part::dampers, "How long a damper takes", "damper_ramp_min_s", "45 ms", 0.045F},
    {Part::dampers, "And when the hand lifts it", "damper_ramp_max_s", "150", 0.15F},
    {Part::board, "The simplified board", "high_band_level_db", "3", 3.0F},
}};

// Claim: a row that holds one of the host's parameters is that parameter, both ways: a hand's number is the
// host's, and the host's is what the row says; and so are the menus and the switches. A microphone's four are
// those of the one that is shown.
TEST_CASE("window: the host's parameters", "[grand][window]") {
  Window w;
  for (const Held& one : kHeld) {
    CAPTURE(one.id);
    auto& row = child<SlideRow>(w.editor.column(one.part), one.tip);
    auto& p = param(*w.grand, one.id);
    const float usual = plain(p);
    CHECK(std::abs(static_cast<float>(row.getValue()) - usual) < 1e-5F);
    CHECK(row.type(one.typed));
    CHECK(std::abs(plain(p) - one.value) < 1e-5F);
    set_plain(p, usual);
    CHECK(std::abs(static_cast<float>(row.getValue()) - usual) < 1e-5F);
  }
  auto& middle = child<juce::ComboBox>(w.editor.column(Part::dampers), "What the middle pedal holds");
  const float was = plain(param(*w.grand, "sostenuto_mode"));
  middle.setSelectedItemIndex(1 - middle.getSelectedItemIndex(), kByHand);
  CHECK(plain(param(*w.grand, "sostenuto_mode")) != was);
  auto& output = child<juce::Slider>(w.editor, utf8("The output\xe2\x80\x99s level"));
  output.setValue(-2.0, kByHand);
  CHECK(plain(param(*w.grand, "output_gain_db")) == -2.0F);

  // The words about the board go with the one that is asked for, and the simplified one alone has highs.
  auto& board = child<juce::ComboBox>(w.editor.column(Part::board), "What the strings stand on");
  auto& highs = child<SlideRow>(w.editor.column(Part::board), "The simplified board");
  auto& ribs = child<WordRow>(w.editor.column(Part::board), "The bars under it");
  CHECK((highs.isEnabled() && !ribs.isEnabled() && ribs.value() == "none"));
  board.setSelectedItemIndex(2, kByHand);
  CHECK((plain(param(*w.grand, "soundboard")) == 2.0F && !highs.isEnabled() && ribs.isEnabled()));
  CHECK(ribs.value().getIntValue() > 8);

  MicColumn& mics = w.editor.mics();
  auto& level = child<juce::Slider>(mics, "Its level");
  auto& mute = child<juce::ToggleButton>(mics, "Mute");
  words_in(mics, 0).on_pick(2);
  CHECK(mics.mic() == 2);
  auto& b_left = param(*w.grand, "mic_b1_level_db");
  auto& b_right = param(*w.grand, "mic_b2_level_db");
  const float of_right = plain(b_right);
  CHECK(level.getValue() == static_cast<double>(plain(b_left)));
  level.setValue(-13.0, kByHand);
  CHECK((plain(b_left) == -13.0F && plain(b_right) == of_right));
  set_plain(b_left, 3.0F);
  CHECK(level.getValue() == 3.0);
  mute.setToggleState(true, kByHand);
  CHECK((plain(param(*w.grand, "mic_b1_mute")) == 1.0F && plain(param(*w.grand, "mic_b2_mute")) == 0.0F));
  words_in(mics, 0).on_pick(3);
  CHECK((level.getValue() == static_cast<double>(of_right) && !mute.getToggleState()));
  CHECK(plain(b_left) == 3.0F);
}

/// A host, as far as it hears that a hand takes a parameter and lets go of it.
struct Gestures final : juce::AudioProcessorListener {
  void audioProcessorParameterChanged(juce::AudioProcessor* /*p*/, int /*index*/, float /*value*/) override {}
  void audioProcessorChanged(juce::AudioProcessor* /*p*/, const ChangeDetails& /*what*/) override {}
  void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor* /*p*/, int /*index*/) override {
    ++begun;
  }
  void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor* /*p*/, int /*index*/) override {
    ++ended;
  }
  int begun = 0;  ///< how often a hand has come
  int ended = 0;  ///< and gone
};

// Claim: of every change of a parameter that a hand begins the host hears the end, once: also if the window
// goes while the hand still has the row, as some hosts close one by a key. Else a host would play no
// automation of that parameter any more.
TEST_CASE("window: a window that goes under a hand", "[grand][window]") {
  for (const auto& [part, tip] :
       {std::pair(Part::hammers, "How the speeds between"), std::pair(Part::mics, "Its level")})
    for (const bool held : {true, false}) {
      CAPTURE(tip, held);
      Window w;
      Gestures host;
      w.grand->addListener(&host);
      auto& row = child<SlideRow>(w.editor.column(part), tip);
      const Point p = line_of(row).getPointAlongLineProportionally(0.3F);
      row.mouseDown(mouse(row, p, p));
      CHECK((row.held() && host.begun == 1 && host.ended == 0));
      if (!held) {
        row.mouseUp(mouse(row, p, p, 0));
        CHECK((!row.held() && host.ended == 1));
      }
      w.owned.reset();  // the window goes, w.editor with it
      CHECK((host.begun == 1 && host.ended == 1));
      w.grand->removeListener(&host);
    }
}

// Claim: a menu tells of a hand's pick only a message later, and a look of the window's that comes in between
// leaves each of them at what was picked; so no pick is lost. Method: every menu in the window at another one
// of its choices, without its telling anybody; and three of the microphones' that then tell.
TEST_CASE("window: a pick that a look comes after", "[grand][window]") {
  Window w;
  w.grand->prepareToPlay(kRate, kBlock);
  w.editor.look();
  int menus = 0;
  all_in(w.editor, [&](juce::Component& c) {
    auto* const menu = dynamic_cast<juce::ComboBox*>(&c);
    if (menu == nullptr) return;
    ++menus;
    CAPTURE(menu->getTitle().toStdString());
    const int was = menu->getSelectedItemIndex(), other = was == 0 ? 1 : 0;
    menu->setSelectedItemIndex(other, juce::dontSendNotification);
    w.editor.look();
    CHECK(menu->getSelectedItemIndex() == other);
    menu->setSelectedItemIndex(was, juce::dontSendNotification);
  });
  CHECK(menus == 9);

  const auto pick = [&w](const char* tip, int n) {
    auto& menu = child<juce::ComboBox>(w.editor.mics(), tip);
    menu.setSelectedItemIndex(n, juce::dontSendNotification);
    w.editor.look();
    menu.onChange();
  };
  pick("The kind", static_cast<int>(MicKind::ribbon));
  CHECK(w.grand->mics().stand(0).at.kind == MicKind::ribbon);
  pick("A listed place", static_cast<int>(MicSpot::under));
  CHECK(w.grand->mics().stand(0).at.place == place_at(MicSpot::under, -1).place);
  pick("Sound takes 2.9 ms", 2);
  CHECK(w.grand->mics().rig.travel == bdsm::engine::MicTravel::aligned);
}

// Claim: wherever the half pedal is set, the dampers of the picture rest with the pedal up and are clear with
// it down, as the engine's are; and in between their middle is where it was set.
TEST_CASE("window: the dampers' way in the picture", "[grand][window]") {
  Window w;
  for (const float bite : {0.0F, 0.1F, 0.5F, 1.0F})
    for (const float width : {0.01F, 0.3F, 1.0F}) {
      CAPTURE(bite, width);
      set_plain(param(*w.grand, "half_pedal_bite"), bite);
      set_plain(param(*w.grand, "half_pedal_width"), width);
      w.editor.look();
      const bdsm::LiftCurve& lift = w.editor.stage().scene().lift;
      CHECK((lift.valid() && lift.lift(0.0) < 1e-6 && lift.lift(1.0) > 1.0 - 1e-6));
      CHECK(std::abs(lift.width - static_cast<double>(width)) < 1e-6);
      if (bite >= 0.5F * width && bite <= 1.0F - 0.5F * width)
        CHECK(std::abs(lift.lift(static_cast<double>(bite)) - 0.5) < 1e-4);
    }
}

// ===========================================================================================================
// Hands on the figures
// ===========================================================================================================

/// The window of a piano that plays, and a hand on its figure.
struct Hand {
  Window w;                                    ///< the window
  Stage& stage = w.editor.stage();             ///< its figure
  juce::AudioBuffer<float> buffer{2, kBlock};  ///< what a host would hear

  /// This part is open, drawn once and at rest.
  explicit Hand(Part part) {
    w.grand->prepareToPlay(kRate, kBlock);
    turn_to(part);
  }
  /// That one from now on.
  void turn_to(Part part) {
    w.editor.open(part);
    settle();
  }
  /// So long that everything that glides has come to rest.
  void settle() {
    for (int i = 0; i < 90; ++i) stage.step(1.0F / 30.0F), draw();
  }
  /// A picture, so that the figure knows where everything is.
  void draw() { (void)picture_of(stage, 1.0F); }
  /// A block of the host's with this message, or with none, and the window's look at it.
  void play(std::optional<juce::MidiMessage> message = {}) {
    juce::MidiBuffer midi;
    if (message) midi.addEvent(*message, 0);
    w.grand->processBlock(buffer, midi);
    w.editor.look();
  }
  /// The keys that are down after a block, as numbers from 0.
  std::set<int> down() {
    play();
    std::set<int> keys;
    const KeysDown::Bits bits = w.grand->keys_down().now();
    for (int n = 0; n < KeysDown::kNotes; ++n)
      if ((bits[at(n / 64)] >> (n % 64) & 1U) != 0) keys.insert(n - kLowestNote);
    return keys;
  }
  void press(Point p, bool shift = false) {
    stage.mouseDown(mouse(stage, p, p, keys_with(shift)));
  }  ///< down
  void move(Point p, Point from, bool shift = false) {
    stage.mouseDrag(mouse(stage, p, from, keys_with(shift)));
  }  ///< on its way
  void let_go(Point p) { stage.mouseUp(mouse(stage, p, p)); }   ///< up
  void hover(Point p) { stage.mouseMove(mouse(stage, p, p)); }  ///< over it, without a button
  /// The button, and the shift key if it is held.
  static int keys_with(bool shift) {
    return juce::ModifierKeys::leftButtonModifier | (shift ? juce::ModifierKeys::shiftModifier : 0);
  }
  /// A place among these over which the figure has key `key`.
  template <class F>
  Point on_key(int key, F&& place_at_step, int steps) {
    for (int i = 0; i < steps; ++i) {
      const Point p = place_at_step(i);
      hover(p);
      if (stage.scene().over == key) return p;
    }
    FAIL("no place has key " << key);
    return {};
  }
};
/// The keys from a to b.
std::set<int> from_to(int a, int b) {
  std::set<int> keys;
  for (int k = a; k <= b; ++k) keys.insert(k);
  return keys;
}

// Claim: a touch on the strings plays them until the hand lets go, and a hand that runs over them all that it
// passes, however far it gets between two events; on the hammers it plays one key at a time; the dampers'
// moon is the sustain pedal, which stays where the hand leaves it; a finger on the board and a hand on the
// ring or beside the piano play nothing. When another part comes the keys are let go.
TEST_CASE("window: hands on the figures", "[grand][window]") {
  Hand hand(Part::strings);
  const auto up_the_middle = [&hand](int i) {
    return Point(0.5F * static_cast<float>(hand.stage.getWidth()),
                 static_cast<float>(hand.stage.getHeight()) - 0.5F * static_cast<float>(i));
  };
  const Point low = hand.on_key(20, up_the_middle, 1000), high = hand.on_key(26, up_the_middle, 1000);
  hand.press(low);
  CHECK(hand.down() == from_to(20, 20));
  CHECK(KeysDown::velocity_of(hand.w.grand->keys_down().struck(kLowestNote + 20)) == 79);
  CHECK((hand.stage.scene().held[20] && hand.stage.strings().flash(20) > 0.5F));
  hand.move(high, low);
  CHECK(hand.down() == from_to(20, 26));
  hand.move(low, low);
  CHECK(hand.down() == from_to(20, 26));
  hand.let_go(low);
  CHECK(hand.down().empty());

  hand.press(low);
  CHECK(hand.down() == from_to(20, 20));
  hand.turn_to(Part::hammers);
  CHECK(hand.down().empty());
  const Point middle(0.5F * static_cast<float>(hand.stage.getWidth()),
                     0.5F * static_cast<float>(hand.stage.getHeight()));
  const auto around = [middle](int i) {
    const float turn = 2.0F * juce::MathConstants<float>::pi * static_cast<float>(i) / 720.0F;
    return middle + Point(190.0F * std::sin(turn), -190.0F * std::cos(turn));
  };
  const Point one = hand.on_key(30, around, 720), other = hand.on_key(50, around, 720);
  hand.press(one);
  CHECK(hand.down() == from_to(30, 30));
  hand.move(other, one);
  CHECK(hand.down() == from_to(50, 50));
  hand.let_go(other);
  CHECK(hand.down().empty());

  hand.turn_to(Part::dampers);
  const KeysDown& keys = hand.w.grand->keys_down();
  auto& pedal = child<juce::Slider>(hand.w.editor.column(Part::dampers), "Down, every note goes on");
  hand.press({middle.x, 200.0F});
  hand.play();
  CHECK((std::abs(keys.pedal_value() - 64) <= 1 && std::abs(pedal.getValue() - 0.5) < 0.01));
  hand.move({830.0F, 200.0F}, middle);
  hand.play();
  CHECK((keys.pedal_value() == 127 && pedal.getValue() == 1.0 && hand.stage.scene().pedal == 1.0F));
  hand.let_go({830.0F, 200.0F});
  hand.play();
  CHECK(keys.pedal_value() == 127);
  hand.play(juce::MidiMessage::controllerEvent(1, 64, 30));  // somebody else moves it
  hand.play();
  CHECK((keys.pedal_value() == 30 && std::abs(pedal.getValue() - 30.0 / 127.0) < 1e-6));
  pedal.setValue(0.0, kByHand);
  hand.play();
  CHECK((keys.pedal_value() == 0 && hand.stage.scene().pedal == 0.0F));

  // Another piano, on which nobody has played: its board lies still until a finger comes.
  Hand quiet(Part::board);
  CHECK_FALSE(quiet.stage.board().moves());
  quiet.press({middle.x, middle.y - 20.0F});
  quiet.stage.step(0.03F);
  CHECK((quiet.stage.board().moves() && quiet.down().empty()));
  quiet.let_go({middle.x, middle.y - 20.0F});
  int turned = 0;
  auto before = std::exchange(quiet.stage.on_turned, [&turned] { ++turned; });
  const PianoFigure::Look was = quiet.stage.look();
  quiet.press({4.0F, 4.0F});
  quiet.move({64.0F, 4.0F}, {4.0F, 4.0F});
  quiet.let_go({64.0F, 4.0F});
  CHECK((turned == 1 && std::abs(quiet.stage.look().turn - was.turn) > 0.3F &&
         quiet.stage.look().tilt == was.tilt));
  CHECK(quiet.down().empty());
  quiet.stage.on_turned = std::move(before);
}

// Claim: the pedal that a hand has put somewhere is seen there at once, in the figure and in its row; if the
// audio thread hasn't heard of it after half a second, the window shows the pedal that there is, and the hand
// can put it there again. A window that goes while its host stands still takes its pedal with it, however
// long ago a hand has put it down.
TEST_CASE("window: a pedal that nobody has heard of", "[grand][window]") {
  Hand hand(Part::dampers);
  const KeysDown& keys = hand.w.grand->keys_down();
  auto& row = child<juce::Slider>(hand.w.editor.column(Part::dampers), "Down, every note goes on");
  const Point right(830.0F, 200.0F);
  const auto put_down = [&] { hand.press(right), hand.let_go(right), hand.w.editor.look(); };
  const auto shows = [&](float down) {
    return hand.stage.scene().pedal == down && std::abs(row.getValue() - static_cast<double>(down)) < 1e-6;
  };
  put_down();
  CHECK(shows(1.0F));
  hand.w.grand->prepareToPlay(kRate, kBlock);  // begins anew, and forgets what waited
  hand.play();
  CHECK((keys.pedal_value() == 0 && shows(1.0F)));
  for (int i = 0; i < 20; ++i) hand.w.editor.look();
  CHECK(shows(0.0F));
  put_down();
  hand.play();
  CHECK((keys.pedal_value() == 127 && shows(1.0F)));
  // The row says the pedal at every look, whatever it said before.
  row.setValue(0.3, juce::dontSendNotification);
  hand.w.editor.look();
  CHECK(shows(1.0F));

  Window still;
  still.grand->prepareToPlay(kRate, kBlock);
  child<juce::Slider>(still.editor.column(Part::dampers), "Down, every note goes on").setValue(1.0, kByHand);
  for (int i = 0; i < 40; ++i) still.editor.look();
  still.owned.reset();  // the window goes, still.editor with it
  juce::AudioBuffer<float> buffer(2, kBlock);
  juce::MidiBuffer none;
  still.grand->processBlock(buffer, none);
  CHECK(still.grand->keys_down().pedal_value() == 0);
}

// Claim: a click on a note of the circle tunes nothing, also if the hand shakes a little, and neither does a
// hand that comes back to where it was: the temperament stays. A hand that goes on takes the note with it by
// as much as it goes, wherever on the note's disc it has it, by a quarter of a tone from its usual place at
// most, and no other note; and if another part comes meanwhile the note is where it was.
TEST_CASE("window: a hand on a note of the tuning", "[grand][window]") {
  constexpr int kNoteD = 2;
  Hand hand(Part::tuning);
  TuningSetup setup;
  setup.temperament = bdsm::Temperament::werckmeister_iii;
  const auto as_it_was = [&] {
    REQUIRE(hand.w.grand->set_tuning(setup).empty());
    hand.w.editor.look(), hand.settle();
  };
  as_it_was();
  const auto lies = [&hand](int note) { return static_cast<double>(hand.stage.scene().cents[at(note)]); };
  std::array<double, 12> was{};
  for (int n = 0; n < 12; ++n) was[at(n)] = lies(n);
  REQUIRE(std::abs(was[at(kNoteD)] - 192.18) < 0.01);

  std::vector<Point> disc;  // all places at which one has the D
  for (float y = 1.0F; y < 500.0F; y += 2.0F)
    for (float x = 1.0F; x < 836.0F; x += 2.0F)
      if (hand.hover({x, y}); hand.stage.scene().note == kNoteD) disc.push_back({x, y});
  REQUIRE(disc.size() > 100);
  const Point middle(0.5F * static_cast<float>(hand.stage.getWidth()),
                     0.5F * static_cast<float>(hand.stage.getHeight()));
  const auto around = [middle](Point p) {  // from the top, clockwise: once is an octave [cent]
    return 1200.0 * std::atan2(static_cast<double>(p.x - middle.x), static_cast<double>(middle.y - p.y)) /
           juce::MathConstants<double>::twoPi;
  };
  for (const Point p : {disc.front(), disc[disc.size() / 2], disc.back()}) {
    CAPTURE(p.x, p.y);
    for (const Point by : {Point(), Point(1.5F, -1.5F)}) {
      hand.press(p), hand.move(p + by, p), hand.let_go(p + by);
      CHECK((hand.w.grand->tuning() == setup && lies(kNoteD) == was[at(kNoteD)]));
    }
    const Point to = p + Point(9.0F, 14.0F);
    const double way = around(to) - around(p);
    REQUIRE((way > 5.0 && way < 45.0));
    hand.press(p), hand.move(to, p);
    CHECK(std::abs(lies(kNoteD) - was[at(kNoteD)] - way) < 0.01);
    hand.move(p, p), hand.let_go(p);
    CHECK(hand.w.grand->tuning() == setup);

    hand.press(p), hand.move(p + (to - p) * 0.5F, p), hand.move(to, p), hand.let_go(to);
    CHECK(hand.w.grand->tuning().scale.name == "by hand");
    hand.w.editor.look();
    for (int n = 0; n < 12; ++n) {
      CAPTURE(n);
      CHECK(std::abs(lies(n) - was[at(n)] - (n == kNoteD ? way : 0.0)) < 0.01);
    }
    as_it_was();
  }
  hand.press(disc.front());
  hand.move(middle - Point(100.0F, -160.0F), disc.front());
  CHECK(std::abs(std::abs(lies(kNoteD) - 200.0) - 50.0) < 1e-3);
  hand.turn_to(Part::strings);
  CHECK((lies(kNoteD) == was[at(kNoteD)] && hand.w.grand->tuning() == setup));
}

// Claim: the four words over the figure turn the piano, within a second and by the shorter way, and the one
// that is lit is the side from which it is seen; once a hand has turned it none is; they are there where the
// piano is, and nowhere else.
TEST_CASE("window: the sides of the piano", "[grand][window]") {
  Hand hand(Part::board);
  std::vector<juce::Button*> sides;
  for (juce::Component* const c : hand.w.editor.getChildren())
    if (auto* const b = dynamic_cast<juce::Button*>(c);
        b != nullptr && b->getTitle().startsWith("seen from "))
      sides.push_back(b);
  REQUIRE(sides.size() == 4);
  const auto lit = [&sides] {
    std::set<juce::String> names;
    for (const juce::Button* const b : sides)
      if (b->getToggleState()) names.insert(b->getTitle().fromLastOccurrenceOf(" ", false, false));
    return names;
  };
  CHECK(lit() == std::set<juce::String>{"slant"});
  const std::map<juce::String, PianoFigure::Look> places{{"slant", PianoFigure::kSlant},
                                                         {"above", PianoFigure::kAbove},
                                                         {"front", PianoFigure::kFront},
                                                         {"side", PianoFigure::kSide}};
  for (juce::Button* const b : sides) {
    const juce::String name = b->getTitle().fromLastOccurrenceOf(" ", false, false);
    CAPTURE(name);
    b->onClick();
    CHECK(lit() == std::set<juce::String>{name});
    hand.settle();
    const PianoFigure::Look is = hand.stage.look(), wanted = places.at(name);
    CHECK(std::abs(is.tilt - wanted.tilt) < 0.01F);
    CHECK(std::abs(std::remainder(is.turn - wanted.turn, juce::MathConstants<float>::twoPi)) < 0.01F);
  }
  hand.press({4.0F, 4.0F});
  hand.move({64.0F, 4.0F}, {4.0F, 4.0F});
  hand.let_go({64.0F, 4.0F});
  CHECK(lit().empty());
  for (int p = 0; p < kPartCount; ++p) {
    const auto part = static_cast<Part>(p);
    hand.w.editor.open(part);
    for (const juce::Button* const b : sides)
      CHECK(b->isVisible() == (part == Part::board || part == Part::mics));
  }
}

// ===========================================================================================================
// The microphones
// ===========================================================================================================

/// The middle of the places of the figure at which a hand would take each microphone.
std::array<Point, MicRig::kMics> mic_places(Hand& hand) {
  std::array<Point, MicRig::kMics> sum{};
  std::array<int, MicRig::kMics> count{};
  for (float y = 1.0F; y < 500.0F; y += 3.0F)
    for (float x = 1.0F; x < 836.0F; x += 3.0F) {
      hand.hover({x, y});
      if (hand.stage.getMouseCursor() != juce::MouseCursor(juce::MouseCursor::PointingHandCursor)) continue;
      hand.press({x, y}), hand.let_go({x, y});
      const auto m = at(hand.w.editor.mics().mic());
      sum[m] += {x, y}, ++count[m];
    }
  for (std::size_t m = 0; m < sum.size(); ++m) {
    CAPTURE(m);
    REQUIRE(count[m] > 3);
    sum[m] /= static_cast<float>(count[m]);
  }
  return sum;
}

// Claim: a microphone that is taken in the picture goes with the hand at its height, in whole millimeters,
// and with the shift key up and down over its place; its partner goes the same way if the two are linked, and
// the others stay; a hand that comes back, by however many steps, has changed nothing; taking one shows its
// rows.
TEST_CASE("window: a hand moves a microphone", "[grand][window]") {
  Hand hand(Part::mics);
  const MicSetup usual;
  const std::array<Point, MicRig::kMics> places = mic_places(hand);
  CHECK(hand.w.grand->mics() == usual);
  for (const bool linked : {true, false})
    for (int m = 0; m < MicRig::kMics; ++m) {
      CAPTURE(linked, m);
      MicSetup before = usual;
      before.linked = {linked, linked};
      hand.w.grand->set_mics(before);
      hand.w.editor.look();
      const Point from = places[at(m)], to = from + Point(37.0F, -22.0F);
      hand.press(from);
      CHECK(hand.w.editor.mics().mic() == m);
      hand.move(from + Point(11.0F, -9.0F), from), hand.move(to, from);
      const MicSetup now = hand.w.grand->mics();
      const Vec3 was = before.stand(m).at.place, is = now.stand(m).at.place, way = is - was;
      CHECK((is.z == was.z && length(way) > 0.05 && length(way) < 1.0));
      for (const double part : {is.x, is.y})
        CHECK(std::abs(1000.0 * part - std::round(1000.0 * part)) < 1e-9);
      const Vec3 partner = before.stand(m ^ 1).at.place;
      CHECK(apart(now.stand(m ^ 1).at.place, linked ? partner + way : partner) < 1e-9);
      for (int n = 0; n < MicRig::kMics; ++n) {
        CHECK(now.stand(n).at.aim == before.stand(n).at.aim);
        if (n / 2 != m / 2) CHECK(now.stand(n) == before.stand(n));
      }
      // Back by many small steps, with the window's looks at the processor in between.
      for (int i = 60; i >= 0; --i) {
        hand.move(from + (to - from) * (static_cast<float>(i) / 60.0F), from);
        hand.w.editor.look();
      }
      CHECK(hand.w.grand->mics() == before);
      // Up, and then along at the new height.
      hand.move(from + Point(0.0F, -50.0F), from, true);
      const Vec3 up = hand.w.grand->mics().stand(m).at.place;
      CHECK((up.x == was.x && up.y == was.y && up.z > was.z + 0.05));
      hand.move(from + Point(20.0F, -50.0F), from);
      const Vec3 along = hand.w.grand->mics().stand(m).at.place;
      CHECK((along.z == up.z && std::hypot(along.x - up.x, along.y - up.y) > 0.02));
      hand.let_go(from);
    }

  // Beside the piano there is nothing to take: the hand turns it.
  hand.w.grand->set_mics(usual);
  hand.w.editor.look();
  hand.press({4.0F, 4.0F}), hand.move({50.0F, 30.0F}, {4.0F, 4.0F}), hand.let_go({50.0F, 30.0F});
  CHECK(hand.w.grand->mics() == usual);
}

// Claim: where a microphone may not be it stays at the nearest place where it may, to the last digit, and a
// partner at the same height likewise; elsewhere places are whole millimeters. Where no engine has
// microphones there is still an end: five meters beyond the board, four over it, and the floor; so a hand
// that drags one to the picture's horizon doesn't lose it.
TEST_CASE("window: a microphone stays where it may be", "[grand][window]") {
  const auto over = [](Vec3 p) {
    p.z = std::max(p.z, 0.1305);
    return p;
  };
  const MicSetup usual;
  const Vec3 was = usual.stand(0).at.place;
  const MicSetup low = moved_to(usual, 0, {was.x + 0.1002, was.y, 0.01}, over);
  for (const int m : {0, 1}) {
    CHECK(low.stand(m).at.place.z == 0.1305);
    CHECK(low.stand(m).at.place.y == usual.stand(m).at.place.y);
    CHECK(std::abs(low.stand(m).at.place.x - usual.stand(m).at.place.x - 0.1) < 1e-12);
  }
  for (const int m : {2, 3}) CHECK(low.stand(m) == usual.stand(m));

  Hand hand(Part::mics);
  const auto allowed = [&hand](Vec3 p) { return hand.w.grand->allowed(p); };
  const bdsm::engine::PianoPlan& plan = bdsm::engine::plan_of(hand.w.grand->model());
  for (const double far : {1.0e3, std::numeric_limits<double>::infinity()}) {
    CHECK(allowed({far, far, far}) == Vec3{plan.long_m + 5.0, plan.wide_m + 5.0, 4.0});
    CHECK(allowed({-far, -far, -far}) == Vec3{-5.0, -5.0, -0.9});
  }
  CHECK(allowed({0.6, 0.5, 0.3}) == Vec3{0.6, 0.5, 0.3});

  // Seen from the side, almost along the floor, and a hand that goes straight up in the picture.
  const MicSetup before = hand.w.grand->mics();
  double farthest = 0.0;
  for (const float tilt : {0.08F, 0.14F, PianoFigure::kSide.tilt}) {
    CAPTURE(tilt);
    hand.stage.look_from({PianoFigure::kSide.turn, tilt});
    hand.settle();
    std::optional<Point> from;
    for (float y = 499.0F; y > 0.0F && !from; y -= 3.0F)
      for (float x = 1.0F; x < 836.0F && !from; x += 3.0F) {
        hand.hover({x, y});
        if (hand.stage.getMouseCursor() == juce::MouseCursor(juce::MouseCursor::PointingHandCursor))
          from = {x, y};
      }
    REQUIRE(from.has_value());
    hand.press(*from);
    const int m = hand.w.editor.mics().mic();
    int outside = 0;
    for (float y = from->y; y > 1.0F; y -= 1.5F) {
      hand.move({from->x, y}, *from);
      const Vec3 is = hand.w.grand->mics().stand(m).at.place;
      if (!(is == allowed(is))) ++outside;
      farthest = std::max(farthest, apart(is, before.stand(m).at.place));
    }
    CHECK(outside == 0);
    hand.move(*from, *from), hand.let_go(*from);
    CHECK(hand.w.grand->mics() == before);
  }
  CHECK(farthest > 4.0);
  CHECK(farthest < 12.0);
}

// Claim: a kind, a pattern, a listed place, a tilt and a turn go to both microphones of a linked pair, a
// switch only to the one that is shown; the processor has all of it at once; a microphone whose partner is
// neither linked nor on goes to the middle one of a listed place's three points; how the distances count and
// how loud a far one is go to all four.
TEST_CASE("window: a microphone's rows", "[grand][window]") {
  Window w;
  MicColumn& column = w.editor.mics();
  const auto mics = [&w] { return w.grand->mics(); };
  const auto pick = [&column](int m) { words_in(column, 0).on_pick(m); };
  auto& kind = child<juce::ComboBox>(column, "The kind");
  auto& pattern = child<SlideRow>(column, "For the ideal");
  auto& spot = child<juce::ComboBox>(column, "A listed place");

  kind.setSelectedItemIndex(static_cast<int>(MicKind::ribbon), kByHand);
  CHECK((mics().stand(0).at.kind == MicKind::ribbon && mics().stand(1).at.kind == MicKind::ribbon));
  CHECK(mics().stand(2).at.kind == MicKind::small_omni);
  // A real kind's pattern is its maker's: what the row says, and no hand changes.
  CHECK((!pattern.isEnabled() && pattern.getValue() == 0.0));
  pick(3);
  CHECK(kind.getText() == "small omni");
  kind.setSelectedItemIndex(0, kByHand);
  CHECK((pattern.isEnabled() && pattern.type("cardioid")));
  for (const int m : {2, 3})
    CHECK((mics().stand(m).at.kind == MicKind::ideal && mics().stand(m).at.pressure == 0.5));
  CHECK((pattern.type("0,25") && mics().stand(2).at.pressure == 0.25 && !pattern.type("round")));

  // The outer two of three points for a pair, the middle one for a microphone by itself.
  pick(0);
  CHECK(spot.getText() == "hammers");
  spot.setSelectedItemIndex(static_cast<int>(MicSpot::under), kByHand);
  CHECK(mics().stand(0).at.place == place_at(MicSpot::under, -1).place);
  CHECK(mics().stand(1).at.place == place_at(MicSpot::under, 1).place);
  pick(1);
  child<juce::ToggleButton>(column, "Off").setToggleState(false, kByHand);
  CHECK((!mics().stand(1).on && mics().stand(0).on));
  pick(0);
  auto& linked = child<juce::ToggleButton>(column, "The two of a pair");
  CHECK((linked.getToggleState() && linked.getButtonText() == "linked with AR"));
  linked.setToggleState(false, kByHand);
  linked.onClick();
  CHECK(mics().linked == std::array{false, true});
  spot.setSelectedItemIndex(static_cast<int>(MicSpot::tail), kByHand);
  CHECK(mics().stand(0).at.place == place_at(MicSpot::tail, 0).place);
  CHECK(mics().stand(1).at.place == place_at(MicSpot::under, 1).place);

  // On another piano the same words mean other places: for a microphone that stood at a listed place of the
  // last one the menu has no name any more, and it leads to the new one's.
  constexpr bdsm::engine::PianoPlan kLonger{2.09, 1.44, 0.02, 0.94};
  column.show_plan(kLonger);
  CHECK((spot.getSelectedItemIndex() == -1 && dynamic_cast<MenuRow&>(spot).shown() == "by hand"));
  spot.setSelectedItemIndex(static_cast<int>(MicSpot::tail), kByHand);
  CHECK(mics().stand(0).at.place == place_at(MicSpot::tail, 0, kLonger).place);
  CHECK_FALSE(mics().stand(0).at.place == place_at(MicSpot::tail, 0).place);

  auto& solo = child<juce::ToggleButton>(column, "Solo");
  auto& flipped = child<juce::ToggleButton>(column, "Polarity");
  solo.setToggleState(true, kByHand), solo.onClick();
  pick(3);
  CHECK_FALSE(solo.getToggleState());
  flipped.setToggleState(true, kByHand), flipped.onClick();
  CHECK(
      (mics().stand(0).solo && !mics().stand(3).solo && mics().stand(3).flipped && !mics().stand(2).flipped));

  auto& delay = child<juce::ComboBox>(column, "Sound takes 2.9 ms");
  CHECK(delay.getText() == "from the nearest");
  delay.setSelectedItemIndex(2, kByHand);
  CHECK(mics().rig.travel == bdsm::engine::MicTravel::aligned);
  auto& even = child<juce::ToggleButton>(column, "On: as loud wherever");
  even.setToggleState(false, kByHand), even.onClick();
  for (int m = 0; m < MicRig::kMics; ++m) CHECK_FALSE(mics().stand(m).at.even);
}

// Claim: the two angles are those of the way that the microphone looks: 0 straight down, 90 along the board,
// 180 up, and around it from the tail toward the treble; a linked partner tilts and turns by as much; and the
// turn of one that looks straight down is kept until it is tilted.
TEST_CASE("window: a microphone tilts and turns", "[grand][window]") {
  Window w;
  MicColumn& column = w.editor.mics();
  auto& tilt = child<SlideRow>(column, "How far it is tilted");
  auto& turn = child<SlideRow>(column, "Which way it is tilted");
  const auto aim = [&w](int m) { return w.grand->mics().stand(m).at.aim; };
  CHECK((tilt.getValue() == 0.0 && apart(aim(0), {0.0, 0.0, -1.0}) < 1e-9));
  CHECK((turn.type("90") && apart(aim(0), {0.0, 0.0, -1.0}) < 1e-9));
  CHECK((tilt.type("90") && apart(aim(0), {0.0, 1.0, 0.0}) < 1e-3 && apart(aim(1), {0.0, 1.0, 0.0}) < 1e-3));
  CHECK(
      (turn.type("-90") && apart(aim(0), {0.0, -1.0, 0.0}) < 1e-3 && apart(aim(1), {0.0, -1.0, 0.0}) < 1e-3));
  CHECK((tilt.type("180") && apart(aim(0), {0.0, 0.0, 1.0}) < 1e-3));
  CHECK((tilt.type("45") && apart(aim(0), {0.0, -std::sqrt(0.5), -std::sqrt(0.5)}) < 1e-3));
  CHECK((std::abs(tilt.getValue() - 45.0) < 0.01 && std::abs(turn.getValue() + 90.0) < 0.01));
  for (const int m : {0, 1}) CHECK(w.grand->mics().stand(m).at.place == MicSetup{}.stand(m).at.place);
  for (const int m : {2, 3}) CHECK(w.grand->mics().stand(m) == MicSetup{}.stand(m));
}

// Claim: while a hand has one of the five rows of a place, its whole way counts from how both microphones of
// a linked pair were when it came. So whatever has stopped one of them on the way, the last place where a
// microphone may be or the end of a row, a hand that comes back finds both as they were, also if the window
// has looked at the processor in between. Method: the partner stands farther out and is tilted farther, so it
// is stopped first; each row to its one end, to its other, and back.
TEST_CASE("window: a hand on a row that comes back", "[grand][window]") {
  Window w;
  MicSetup before;
  before.stand(0).at.aim = {0.7071, 0.0, -0.7071};  // with four digits, as the rows give one
  before.stand(1).at.place = before.stand(1).at.place + Vec3{0.9, 0.7, 0.8};
  before.stand(1).at.aim = {0.0, 0.8, 0.6};
  w.grand->set_mics(before);
  w.editor.look();
  const Vec3 between = before.stand(1).at.place - before.stand(0).at.place;
  for (const char* const tip : {"X: along the strings", "Y: across", "Z: up from the soundboard",
                                "How far it is tilted", "Which way it is tilted"}) {
    CAPTURE(tip);
    auto& row = child<SlideRow>(w.editor.mics(), tip);
    const double value = row.getValue();
    // On the words: there the handle doesn't jump to the pointer, it follows from where it is, a quarter as
    // far.
    const Point from{40.0F, 6.0F};
    row.mouseDown(mouse(row, from, from));
    double nearest = 1.0e3, most = value, least = value;
    for (const float way : {0.4F, 1.0F, 0.3F, -0.5F, -1.0F, -0.2F, 0.0F}) {
      const Point to = from + Point(way * 5.0F * static_cast<float>(row.getWidth()), 0.0F);
      row.mouseDrag(mouse(row, to, from));
      w.editor.look();
      const MicSetup now = w.grand->mics();
      nearest = std::min(nearest, apart(now.stand(1).at.place, now.stand(0).at.place));
      most = std::max(most, row.getValue()), least = std::min(least, row.getValue());
    }
    row.mouseUp(mouse(row, from, from, 0));
    CHECK((std::abs(least - row.getMinimum()) < 0.01 && std::abs(most - row.getMaximum()) < 0.01));
    // The partner was stopped: the two have been nearer to each other than they are.
    const bool goes = row.getMaximum() > 1.0e3;
    CHECK((nearest < length(between) - 0.1) == goes);
    CHECK(std::abs(row.getValue() - value) < 1e-9);
    const MicSetup now = w.grand->mics();
    for (int m = 0; m < MicRig::kMics; ++m) {
      CHECK(apart(now.stand(m).at.place, before.stand(m).at.place) < 1e-9);
      CHECK(apart(now.stand(m).at.aim, before.stand(m).at.aim) < 1e-9);
    }
  }
}

// Claim: a number that is typed over one of the three measures moves the microphone there, and its partner by
// the same way, in any unit; the other two measures stay; words that are no length change nothing.
TEST_CASE("window: a microphone's measures", "[grand][window]") {
  Window w;
  const MicSetup usual;
  MicColumn& column = w.editor.mics();
  auto& x = child<SlideRow>(column, "X: along the strings");
  auto& y = child<SlideRow>(column, "Y: across");
  auto& z = child<SlideRow>(column, "Z: up from the soundboard");
  const Vec3 was = usual.stand(0).at.place;
  CHECK(x.text() == mm_text(was.x - kSteinwayB.strike_m));
  CHECK(y.text() == mm_text(was.y + 0.075));
  CHECK(z.text() == mm_text(was.z));

  CHECK(x.type("25 cm"));
  const Vec3 is = w.grand->mics().stand(0).at.place;
  CHECK(std::abs(is.x - kSteinwayB.strike_m - 0.25) <= 0.0005 + 1e-12);
  CHECK((is.y == was.y && is.z == was.z && x.text() == "250"));
  const MicSetup typed = w.grand->mics();
  CHECK(apart(typed.stand(1).at.place - usual.stand(1).at.place, is - was) < 1e-12);
  for (const char* const none : {"far away", "", "1-2", "3 ft"}) {
    CAPTURE(none);
    CHECK_FALSE(x.type(none));
    CHECK((x.text() == "250" && w.grand->mics() == typed));
  }
  CHECK(z.type("350"));
  CHECK((w.grand->mics().stand(0).at.place.z == 0.35 && w.grand->mics().stand(1).at.place.z == 0.35));
  words_in(column, 0).on_pick(1);
  CHECK(z.text() == "350");
  // The lines are fine near the piano: a hundredth of the way in the middle is a few centimeters.
  for (SlideRow* const row : {&x, &y, &z}) {
    const double here = row->valueToProportionOfLength(300.0);
    CHECK(row->proportionOfLengthToValue(here + 0.01) - 300.0 < 60.0);
    CHECK((row->getMinimum() < -800.0 && row->getMaximum() >= 4000.0));
  }

  auto& pan = child<SlideRow>(column, "Between the loudspeakers");
  auto& p = param(*w.grand, "mic_a2_pan");
  for (const auto& [text, value] :
       {std::pair("30 left", -0.3F), std::pair("r", 1.0F), std::pair("middle", 0.0F), std::pair("-50", -0.5F),
        std::pair("12,5 right", 0.125F)}) {
    CAPTURE(text);
    CHECK((pan.type(text) && std::abs(plain(p) - value) < 1e-6F));
  }
  CHECK((!pan.type("up") && !pan.type("") && std::abs(plain(p) - 0.125F) < 1e-6F));
}

/// The switch that sends the shown microphone to output `o`.
juce::ToggleButton& to_output(MicColumn& column, int o) {
  const juce::String name = "to " + bdsm::plugin::to_juce(bdsm::plugin::piano::kMicOutputNames[at(o)]);
  for (juce::Component* const c : column.getChildren())
    if (auto* const b = dynamic_cast<juce::ToggleButton*>(c);
        b != nullptr && b->getButtonText().startsWith(name))
      return *b;
  FAIL("no such output");
  std::abort();
}

// Claim: each of the five switches joins a microphone to an output and parts them again, both of a linked
// pair, a microphone without its link alone; the processor has it at once; a project that is loaded under the
// window shows its own; and an output that the host doesn't take says so.
TEST_CASE("window: where the microphones go", "[grand][window]") {
  Window w;
  MicColumn& column = w.editor.mics();
  const auto agrees = [&w, &column] {
    bool all = true;
    for (int m = 0; m < MicRig::kMics; ++m) {
      words_in(column, 0).on_pick(m);
      for (int o = 0; o < bdsm::engine::kMicOutputs; ++o)
        all = all && to_output(column, o).getToggleState() == w.grand->mics().stand(m).to[at(o)];
    }
    return all;
  };
  const auto click = [&column](int mic, int out) {
    words_in(column, 0).on_pick(mic);
    juce::ToggleButton& b = to_output(column, out);
    b.setToggleState(!b.getToggleState(), juce::dontSendNotification);
    b.onClick();
  };
  CHECK((agrees() && w.grand->mics() == MicSetup{}));
  MicSetup want;
  click(0, 3);
  want.stand(0).to[3] = want.stand(1).to[3] = true;
  CHECK((agrees() && w.grand->mics() == want));
  click(1, 0);
  want.stand(0).to[0] = want.stand(1).to[0] = false;
  CHECK((agrees() && w.grand->mics() == want));
  want.linked = {true, false};
  w.grand->set_mics(want);
  w.editor.look();
  click(3, 2);
  want.stand(3).to[2] = false;
  CHECK((agrees() && w.grand->mics() == want));

  const auto second = make_grand(w.settings);  // the usual wiring
  REQUIRE(w.grand->load_state_json(second->state_json()));
  w.editor.look();
  CHECK((agrees() && w.grand->mics() == MicSetup{}));

  CHECK((to_output(column, 0).getButtonText() == "to main" &&
         to_output(column, 2).getButtonText() == "to 5-6, off in the host"));
  REQUIRE(w.grand->getBus(false, 2)->enable(true));
  w.editor.look();
  CHECK((to_output(column, 2).getButtonText() == "to 5-6" &&
         to_output(column, 3).getButtonText() == "to 7-8, off in the host"));
}

// ===========================================================================================================
// The project
// ===========================================================================================================

// Claim: a project that is loaded while the window is open is what it shows at its next look, in the picture
// and in the rows; and the line on top says what plays.
TEST_CASE("window: a project under it", "[grand][window]") {
  Window w;
  MicSetup other;
  other.linked = {false, false};
  other.stand(0).at.place = {0.611, 0.5, 0.4};
  other.stand(3).on = false;
  const auto second = make_grand(w.settings);
  second->set_mics(other);
  set_plain(param(*second, "touch_gamma"), 1.25F);
  REQUIRE(w.grand->load_state_json(second->state_json()));
  w.editor.look();
  MicColumn& column = w.editor.mics();
  auto& spot = child<juce::ComboBox>(column, "A listed place");
  CHECK(spot.getSelectedItemIndex() == -1);
  words_in(column, 0).on_pick(1);
  CHECK(spot.getText() == "hammers");
  words_in(column, 0).on_pick(3);
  CHECK_FALSE(child<juce::ToggleButton>(column, "Off").getToggleState());
  CHECK((w.editor.stage().scene().mics == other && w.editor.stage().scene().mic == 3));
  CHECK((w.editor.stage().scene().touch.gamma == 1.25));
  CHECK(child<SlideRow>(w.editor.column(Part::hammers), "How the speeds between").text() == "1.25");

  CHECK(w.editor.says().startsWith("nothing yet"));
  w.grand->prepareToPlay(kRate, kBlock);
  w.editor.look();
  CHECK(w.editor.says() == "the simplified soundboard");
  CHECK(w.grand->mics() == other);
  for (int p = 0; p < kPartCount; ++p) {
    const auto part = static_cast<Part>(p);
    w.editor.open(part);
    CHECK(w.editor.part() == part);
    for (int q = 0; q < kPartCount; ++q) CHECK(w.editor.column(static_cast<Part>(q)).isVisible() == (p == q));
  }
}

// Claim: a project that is loaded while a hand has a microphone stays as it was saved: in the picture the
// hand has it no more, and can take it again; a row that a hand still has goes on from the loaded places, and
// the partner by as much.
TEST_CASE("window: a project under a hand", "[grand][window]") {
  Hand hand(Part::mics);
  const auto mics = [&hand] { return hand.w.grand->mics(); };
  MicSetup other;
  other.stand(0).at.place = {0.611, 0.5, 0.4};
  other.stand(1).at.place = {0.7, 0.9, 0.6};
  const auto second = make_grand(hand.w.settings);
  second->set_mics(other);
  const auto load = [&] {
    REQUIRE(hand.w.grand->load_state_json(second->state_json()));
    hand.w.editor.look();
  };

  const Point from = mic_places(hand)[0], to = from + Point(30.0F, 0.0F);
  hand.press(from), hand.move(to, from);
  CHECK_FALSE(mics() == MicSetup{});
  load();
  hand.move(to + Point(40.0F, 5.0F), from), hand.let_go(to);
  CHECK(mics() == other);
  hand.settle();
  const Point there = mic_places(hand)[0];
  hand.press(there), hand.move(there + Point(30.0F, 0.0F), there), hand.let_go(there);
  CHECK_FALSE(mics() == other);

  auto& x = child<SlideRow>(hand.w.editor.mics(), "X: along the strings");
  const Point words{40.0F, 6.0F};
  x.mouseDown(mouse(x, words, words));
  x.mouseDrag(mouse(x, words + Point(30.0F, 0.0F), words));
  CHECK_FALSE(mics() == other);
  load();
  CHECK(mics() == other);
  x.mouseDrag(mouse(x, words + Point(40.0F, 0.0F), words));
  const Vec3 way = mics().stand(0).at.place - other.stand(0).at.place;
  CHECK((std::abs(way.x) > 0.01 && way.y == 0.0 && way.z == 0.0));
  CHECK(apart(mics().stand(1).at.place, other.stand(1).at.place + way) < 1e-9);
  load();
  x.mouseUp(mouse(x, words, words, 0));
  CHECK(mics() == other);
}

/// A host, as far as it hears of changes to the project that no parameter has.
struct Hearing final : juce::AudioProcessorListener {
  void audioProcessorParameterChanged(juce::AudioProcessor* /*p*/, int /*index*/, float /*value*/) override {}
  void audioProcessorChanged(juce::AudioProcessor* /*p*/, const ChangeDetails& what) override {
    if (what.nonParameterStateChanged) ++times;
  }
  int times = 0;  ///< how often
};

// Claim: whatever a hand changes in the window that a project keeps beside the parameters, the microphones,
// their outputs or the look, the host hears of it, once for each time; a window that is closed right after
// still says so; a project that the host itself loads under the window is no news to it.
TEST_CASE("window: the host hears that the project has changed", "[grand][window]") {
  Window w;
  Hearing host;
  w.grand->addListener(&host);
  const auto looks = [&w] { w.editor.look(), w.editor.look(); };
  const auto click = [](juce::ToggleButton& b) {
    b.setToggleState(!b.getToggleState(), juce::dontSendNotification);
    b.onClick();
  };
  looks();
  CHECK(host.times == 0);
  click(child<juce::ToggleButton>(w.editor.mics(), "Solo"));
  looks();
  CHECK(host.times == 1);
  click(to_output(w.editor.mics(), 4));
  looks();
  CHECK(host.times == 2);
  child<juce::Button>(w.editor, "Black on white").onClick();
  looks();
  CHECK(host.times == 3);
  const auto second = make_grand(w.settings);
  REQUIRE(w.grand->load_state_json(second->state_json()));
  looks();
  CHECK((w.grand->mics() == MicSetup{} && host.times == 3));
  click(child<juce::ToggleButton>(w.editor.mics(), "Off"));
  w.owned.reset();  // the window goes, w.editor with it
  CHECK(host.times == 4);
  w.grand->removeListener(&host);
}

/// How bright a color is, from 0 to 1 (WCAG 2's relative luminance).
double brightness(juce::Colour c) {
  const auto linear = [](juce::uint8 x) {
    const double v = x / 255.0;
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * linear(c.getRed()) + 0.7152 * linear(c.getGreen()) + 0.0722 * linear(c.getBlue());
}

// Claim: the window has two looks, white on black and black on white, without a color in either; a switch
// changes all of it, and the project keeps it; one that knows nothing of looks, or knows the drawing on blue
// that the window had before, is black, and one on paper is white; and in both looks words stand out against
// the ground by 4.5 to 1 or more.
TEST_CASE("window: the two looks", "[grand][window]") {
  Window w;
  const auto ground = [&w] {
    const juce::Image image = picture_of(w.editor, 1.0F);
    const juce::Colour at_the_edge = image.getPixelAt(2, 2);
    // In the figure, among the controls and over the keys it is the same.
    for (const juce::Component* const c : std::initializer_list<const juce::Component*>{
             &w.editor.stage(), &w.editor.column(w.editor.part()), &w.editor.keys()})
      CHECK(image.getPixelAt(c->getX() + 2, c->getY() + 2).toString() == at_the_edge.toString());
    int colored = 0;
    for (int y = 0; y < image.getHeight(); y += 3)
      for (int x = 0; x < image.getWidth(); x += 3)
        if (const juce::Colour c = image.getPixelAt(x, y);
            c.getRed() != c.getGreen() || c.getRed() != c.getBlue())
          ++colored;
    CHECK(colored == 0);
    return at_the_edge;
  };
  const Look black(Style::black), white(Style::white);
  const auto ink = [](const Look& look, Ink i) { return look.findColour(static_cast<int>(i)); };
  CHECK((w.grand->style() == Style::black && ground() == ink(black, Ink::ground)));
  child<juce::Button>(w.editor, "Black on white").onClick();
  CHECK((w.grand->style() == Style::white && ground() == ink(white, Ink::ground)));

  const auto second = make_grand(w.settings);
  REQUIRE(second->load_state_json(w.grand->state_json()));
  CHECK(second->style() == Style::white);
  const auto with = [&second](const char* name) {
    juce::var state = juce::JSON::parse(second->state_json());
    if (name == nullptr)
      state.getDynamicObject()->removeProperty("window");
    else
      state["window"].getDynamicObject()->setProperty("look", name);
    return juce::JSON::toString(state).toStdString();
  };
  for (const auto& [name, style] :
       {std::pair("paper", Style::white), std::pair("blueprint", Style::black),
        std::pair("white", Style::white), std::pair("black", Style::black), std::pair("white", Style::white),
        std::pair("something", Style::black), std::pair("white", Style::white),
        std::pair(static_cast<const char*>(nullptr), Style::black)}) {
    REQUIRE(w.grand->load_state_json(with(name)));
    w.editor.look();
    CHECK(w.grand->style() == style);
  }
  CHECK(ground() == ink(black, Ink::ground));

  for (const Look* const look : {&black, &white})
    for (const Ink i : {Ink::line, Ink::word, Ink::soft}) {
      CAPTURE(look == &white, static_cast<int>(i));
      double a = brightness(ink(*look, i)), b = brightness(ink(*look, Ink::ground));
      if (a < b) std::swap(a, b);
      CHECK((a + 0.05) / (b + 0.05) >= 4.5);
    }
}

// ===========================================================================================================
// The keys
// ===========================================================================================================

/// The bit of a key.
bool is_down(const KeysDown& keys, int note) { return (keys.now()[at(note / 64)] >> (note % 64) & 1U) != 0; }

// Claim: what a hand plays in the window comes out in its order; a key that was struck while nobody played is
// left out, but its end is not; and if there were more than fit, all keys and the pedal are let go instead.
// What comes back says which keys are down, how far the pedal is, and with a number that is another one after
// every stroke how hard each key was struck last.
TEST_CASE("window: notes that nobody took", "[grand][window]") {
  HandNotes notes;
  std::vector<HandMessage> got;
  const auto take = [&](std::uint32_t now) {
    got.clear();
    notes.take([now] { return now; }, [&got](const HandMessage& m) { got.push_back(m); });
  };
  constexpr HandMessage kOn{0x90, 60, 80}, kOff{0x80, 60, 64}, kSoftest{0x90, 60, 0}, kPedal{0xB0, 64, 127};
  take(0);
  CHECK(got.empty());
  notes.send(kOn, 1000), notes.send(kPedal, 1001), notes.send(kOff, 1002);
  take(1010);
  CHECK(got == std::vector{kOn, kPedal, kOff});
  notes.send(kOn, 2000), notes.send(kPedal, 2000), notes.send(kOff, 2100), notes.send(kSoftest, 2100);
  take(2201);
  CHECK(got == std::vector{kPedal, kOff, kSoftest});
  // The clock starts again at zero after 49 days.
  notes.send(kOn, 0xFFFFFFF0U);
  take(5);
  CHECK(got == std::vector{kOn});
  for (std::size_t i = 0; i < HandNotes::kRoom; ++i) notes.send(kOn, 3000);
  take(3000);
  CHECK(got.size() == HandNotes::kRoom);
  for (std::size_t i = 0; i <= HandNotes::kRoom; ++i) notes.send(kOn, 4000);
  take(4000);
  CHECK(got == std::vector{HandMessage{0xB0, 123, 0}, HandMessage{0xB0, 64, 0}});
  take(4000);
  CHECK(got.empty());

  KeysDown keys;
  const auto hear = [&keys](HandMessage m) { keys.hear(m.data(), 3); };
  CHECK(keys.struck(60) == 0);
  hear(kOn), hear({0x95, 100, 1}), hear(kPedal);  // on any channel
  CHECK((is_down(keys, 60) && is_down(keys, 100) && !is_down(keys, 61) && keys.pedal()));
  CHECK((KeysDown::velocity_of(keys.struck(60)) == 80 && KeysDown::velocity_of(keys.struck(100)) == 1));
  const std::uint32_t first = keys.struck(60);
  hear(kSoftest);
  CHECK((!is_down(keys, 60) && is_down(keys, 100) && keys.struck(60) == first));
  hear(kOn);
  CHECK((keys.struck(60) != first && KeysDown::velocity_of(keys.struck(60)) == 80 && keys.struck(61) == 0));
  hear({0xB0, 64, 63});
  CHECK((!keys.pedal() && keys.pedal_value() == 63));
  hear({0xB0, 64, 100}), hear({0xB0, 123, 0});
  CHECK((keys.now() == KeysDown::Bits{} && keys.pedal() && keys.pedal_value() == 100));
  keys.clear();
  CHECK((!keys.pedal() && keys.pedal_value() == 0));
}

/// Notes that hands in the window send, written down: a key's number for a stroke, its number minus 100 for
/// its end.
struct Written {
  std::vector<int> what;  ///< all of them
  float hard = 0.0F;      ///< how hard the last stroke was
  /// For a HandKeys.
  HandKeys::Notes notes() {
    return {[this](int key, float velocity) { what.push_back(key), hard = velocity; },
            [this](int key) { what.push_back(key - 100); }};
  }
  /// What has come since the last call.
  std::vector<int> news() { return std::exchange(what, {}); }
};

/// The keys by themselves, as large as in the window.
struct Keys {
  Written to;                     ///< where their notes go
  HandKeys hands{to.notes()};     ///< the hands
  StringMotion strings;           ///< nothing sounds
  Scene scene;                    ///< nothing is down
  std::vector<float> pedal;       ///< what the space bar has done
  Look look;                      ///< the window's
  std::unique_ptr<KeyBand> band;  ///< the keys
  std::set<int> letters;          ///< the computer's keys that are down

  /// With letters or without.
  explicit Keys(bool with_letters) {
    scene.strings = &strings;
    band =
        std::make_unique<KeyBand>(hands, scene, [this](float down) { pedal.push_back(down); }, with_letters);
    band->setLookAndFeel(&look);
    band->setSize(1196, KeyBand::kHeight);
  }
  ~Keys() { band->setLookAndFeel(nullptr); }
  Keys(const Keys&) = delete;
  Keys& operator=(const Keys&) = delete;
  /// The place on a key near its front edge.
  Point front_of(int key) const {
    const bool black = juce::MidiMessage::isMidiNoteBlack(kLowestNote + key);
    return {band->middle_of(key), black ? 139.0F : 164.0F};
  }
  /// The letters that are down from now on.
  bool hold(std::set<int> codes) {
    letters = std::move(codes);
    return band->letters_changed([this](int code) { return letters.count(code) > 0; });
  }
};

// Claim: every key is found at its place, the white ones 23 points wide, the black ones between them; a click
// strikes a key, the harder the nearer to its front edge, sliding goes from key to key, and the last one is
// let go with the button, or with the row of keys itself; a key that two hands have down sounds until both
// let go.
TEST_CASE("window: a mouse on the keys", "[grand][window]") {
  Keys k(false);
  int white = 0;
  for (int key = 0; key < kKeys; ++key) {
    CAPTURE(key);
    if (!juce::MidiMessage::isMidiNoteBlack(kLowestNote + key))
      CHECK(std::abs(k.band->middle_of(key) - (11.5F + 23.0F * static_cast<float>(white++))) < 0.01F);
    else
      CHECK((k.band->middle_of(key) > k.band->middle_of(key - 1) + 5.0F &&
             k.band->middle_of(key) < k.band->middle_of(key + 1) - 5.0F));
    CHECK(k.band->key_at(k.front_of(key)) == key);
    CHECK(k.band->key_at({k.band->middle_of(key), 60.0F}) == key);  // among the stems
  }
  CHECK((white == 52 && k.band->key_at({600.0F, 2.0F}) == -1 && k.band->key_at({-1.0F, 120.0F}) == -1));

  const Point c4 = k.front_of(39), e4 = k.front_of(43);
  k.band->mouseDown(mouse(*k.band, c4, c4));
  CHECK((k.to.news() == std::vector{39} && k.to.hard > 0.95F));
  k.band->mouseDrag(mouse(*k.band, e4, c4));
  CHECK(k.to.news() == std::vector{39 - 100, 43});
  k.band->mouseDrag(mouse(*k.band, e4 + Point(0.0F, 40.0F), c4));  // a little too far down
  CHECK(k.to.news().empty());
  k.band->mouseUp(mouse(*k.band, e4, c4));
  CHECK(k.to.news() == std::vector{43 - 100});
  const Point soft(c4.x - 6.0F, 146.0F), stem(c4.x, 60.0F);
  k.band->mouseDown(mouse(*k.band, soft, soft));
  CHECK((k.to.news() == std::vector{39} && k.to.hard > 0.7F && k.to.hard < 0.85F));
  k.band->mouseUp(mouse(*k.band, soft, soft));
  (void)k.to.news();
  k.band->mouseDown(mouse(*k.band, stem, stem)), k.band->mouseUp(mouse(*k.band, stem, stem));
  CHECK(k.to.news().empty());  // the stems are only to look at

  // Two hands.
  k.band->mouseDown(mouse(*k.band, c4, c4));
  k.hands.press(39, 0.5F);
  CHECK(k.to.news() == std::vector{39, 39});
  k.hands.release(39);
  CHECK(k.to.news().empty());
  k.band.reset(new KeyBand(k.hands, k.scene, [](float) {}, false));  // the row goes, another one comes
  CHECK(k.to.news() == std::vector{39 - 100});
  k.hands.release(39);
  CHECK(k.to.news().empty());
}

// Claim: in the stand-alone app the letters play as a piano's keys lie, from the C of an octave that Z and X
// move; each lets go of the key that it has struck; the space bar is the pedal; with a command key held
// nothing plays; and when the window loses the letters everything is let go. In a host letters play nothing.
TEST_CASE("window: the letters on the keys", "[grand][window]") {
  const juce::KeyPress x('x', juce::ModifierKeys(), 'x'), z('z', juce::ModifierKeys(), 'z');
  Keys k(true);
  CHECK((k.hold({'a'}) && k.to.news() == std::vector{39}));                 // C4
  CHECK((k.hold({'a', 'w'}) && k.to.news() == std::vector{40}));            // C#4
  CHECK((k.hold({'w', ';'}) && k.to.news() == std::vector{39 - 100, 55}));  // E5
  CHECK_FALSE(k.hold({'w', ';'}));
  CHECK((k.band->letter(x) && k.to.news() == std::vector{40 - 100, 55 - 100}));
  CHECK((k.hold({}) == false && k.hold({'a'}) && k.to.news() == std::vector{51}));
  (void)k.hold({}), (void)k.to.news();
  for (int i = 0; i < 9; ++i) CHECK(k.band->letter(z));
  CHECK((k.hold({'a'}) && k.to.news() == std::vector{3}));  // C1
  for (int i = 0; i < 9; ++i) CHECK(k.band->letter(x));
  (void)k.hold({}), (void)k.to.news();
  CHECK((k.hold({'a', 'k', 'l'}) && k.to.news() == std::vector{75, 87}));  // C7, C8, and no D8
  CHECK((k.hold({juce::KeyPress::spaceKey}) && k.pedal == std::vector{1.0F}));
  k.band->let_go();
  CHECK(k.pedal == std::vector{1.0F, 0.0F});
  CHECK(k.band->letter(juce::KeyPress('a', juce::ModifierKeys(), 'a')));
  CHECK_FALSE(k.band->letter(juce::KeyPress('a', juce::ModifierKeys::commandModifier, 'a')));
  CHECK_FALSE(k.band->letter(juce::KeyPress('q', juce::ModifierKeys(), 'q')));

  Keys host(false);
  CHECK((!host.hold({'a'}) && !host.band->letter(x) && host.to.news().empty()));
}

// Claim: over each key that plays stands a stem with a disc at its end, over the key's middle and as high as
// the value says; one that has no value has none; the words are about the key under the pointer, or else
// about the one that was played last.
TEST_CASE("window: a stem over every key", "[grand][window]") {
  Keys k(false);
  OverKeys value;
  value.name = "value", value.say = [](int key) { return juce::String(key); };
  for (int key = 0; key < kKeys; ++key) value.part[at(key)] = 0.2F + 0.8F * static_cast<float>(key) / 87.0F;
  value.part[30] = std::numeric_limits<float>::quiet_NaN();
  k.band->show(value);
  const juce::Image picture = picture_of(*k.band, 2.0F);
  const auto ink = [&picture](float x, float y) {
    return picture.getPixelAt(juce::roundToInt(2.0F * x), juce::roundToInt(2.0F * y)).getBrightness();
  };
  for (int key = 0; key < kKeys; ++key) {
    CAPTURE(key);
    const float x = k.band->middle_of(key);
    float highest = 99.0F;
    for (float y = 24.0F; y < 86.0F; y += 0.5F)
      if (ink(x, y) > 0.25F) highest = std::min(highest, y);
    if (key == 30) {
      CHECK(highest == 99.0F);
      continue;
    }
    const float tip = 88.0F - 56.0F * value.part[at(key)];
    CHECK((highest < tip && highest > tip - 5.0F));
    for (float y = tip; y < 86.0F; y += 1.0F) CHECK(ink(x, y) > 0.2F);
    CHECK(ink(x + 5.75F, 60.0F) < 0.2F);  // between two of them there is nothing
  }
  CHECK(k.band->key() == kKeyA4);
  k.band->struck(12);
  CHECK(k.band->key() == 12);
  const Point over(k.band->middle_of(70), 50.0F);
  k.band->mouseMove(mouse(*k.band, over, over));
  CHECK(k.band->key() == 70);
  k.band->mouseExit(mouse(*k.band, over, over));
  CHECK(k.band->key() == 12);
}

// Claim: in every part each of the 88 keys has a value, and once the piano is played it is that part's: the
// energies, the hammers' speeds, the dampers, the board's motion.
TEST_CASE("window: each part's value over the keys", "[grand][window]") {
  Hand hand(Part::strings);
  hand.w.grand->setNonRealtime(true);  // so that a slow machine reads the energies too
  const auto stems = [&hand] {
    const juce::Image picture = picture_of(hand.w.editor.keys(), 2.0F);
    int found = 0;
    for (int key = 0; key < kKeys; ++key) {
      const int x = juce::roundToInt(2.0F * hand.w.editor.keys().middle_of(key));
      float most = 0.0F;
      for (int y = 56; y < 182; ++y) most = std::max(most, picture.getPixelAt(x, y).getBrightness());
      if (most > 0.6F) ++found;
    }
    return found;
  };
  for (int p = 0; p < kPartCount; ++p) {
    CAPTURE(p);
    hand.w.editor.open(static_cast<Part>(p));
    hand.play(juce::MidiMessage::noteOn(1, 60, 0.7F));
    for (int b = 0; b < 40; ++b) hand.play();
    CHECK(stems() == kKeys);
    CHECK(hand.w.editor.keys().key() == 39);
    hand.play(juce::MidiMessage::noteOff(1, 60));
  }
  CHECK(hand.w.editor.stage().strings().speed_mps(39) > 0.5F);
  CHECK(hand.w.editor.foot()[1].endsWith(" of 236"));
}

// Claim: a key that a hand strikes in the window sounds, and is shown as down from the block on that has it,
// like one that the host plays; the host's is not sent again; the pedal goes both ways; and with the window
// goes what a hand has down in it, but not what the host has.
TEST_CASE("window: the row of keys", "[grand][window]") {
  Hand hand(Part::board);
  KeyBand& band = hand.w.editor.keys();
  const KeysDown& keys = hand.w.grand->keys_down();
  const auto held = [&hand](int key) { return hand.stage.scene().held[at(key)]; };
  for (int b = 0; b < 4; ++b) hand.play();

  const Point c4(band.middle_of(39), 160.0F);
  band.mouseDown(mouse(band, c4, c4));
  CHECK_FALSE((is_down(keys, 60) || held(39)));
  hand.play();
  CHECK((is_down(keys, 60) && held(39)));
  float loudest = 0.0F;
  for (int b = 0; b < 20; ++b) hand.play(), loudest = std::max(loudest, hand.buffer.getMagnitude(0, kBlock));
  CHECK(loudest > 1e-3F);
  band.mouseUp(mouse(band, c4, c4));
  hand.play();
  CHECK_FALSE((is_down(keys, 60) || held(39)));
  CHECK(band.key() == 39);
  band.mouseExit(mouse(band, {-9.0F, 0.0F}, {-9.0F, 0.0F}));

  hand.play(juce::MidiMessage::noteOn(3, 64, 0.5F));
  hand.play(juce::MidiMessage::controllerEvent(3, 64, 127));
  CHECK((held(43) && band.key() == 43 && keys.pedal()));
  auto& pedal = child<juce::Slider>(hand.w.editor.column(Part::dampers), "Down, every note goes on");
  CHECK(pedal.getValue() == 1.0);
  pedal.setValue(0.0, kByHand);
  hand.play();
  CHECK((!keys.pedal() && is_down(keys, 64)));

  // The host's key stays down when the window goes; the hand's key and the hand's pedal don't.
  pedal.setValue(1.0, kByHand);
  band.mouseDown(mouse(band, c4, c4));
  hand.play();
  CHECK((keys.pedal() && is_down(keys, 60)));
  hand.w.owned.reset();
  juce::MidiBuffer none;
  hand.w.grand->processBlock(hand.buffer, none);
  CHECK((!keys.pedal() && !is_down(keys, 60) && is_down(keys, 64)));
  // A prepare builds the piano anew, with every key up.
  hand.w.grand->prepareToPlay(kRate, kBlock);
  CHECK(keys.now() == KeysDown::Bits{});
}

}  // namespace
