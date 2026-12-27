// -- Tests / BDSM Piano's window: the picture of the microphones and the controls around it ----------------
// OBJECT:    what a hand does in the window and what it shows: the picture's axes, there and back; a
//            microphone taken and moved in each view, and turned by its arrow, alone and with its partner;
//            the strips' menus and switches; the host's parameters under the faders; a project loaded while
//            the window is open. And, hidden, the window as an image ("[.window-image]").
// INVARIANT: no display is needed: the mouse is a call of JUCE's callbacks, and nothing is put on a screen.
//            The microphones' sound is another file's matter (test_plugin_mics.cpp).
// ENFORCED:  test (these cases).
// SEE:       plugin/piano/mic_view.hpp, mic_strip.hpp and piano_editor.hpp (what is tested, and the rules);
//            plugin/piano/mic_setup.hpp (what a link means).

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <numbers>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/piano_params.hpp"

#include "mic_setup.hpp"
#include "mic_strip.hpp"
#include "mic_view.hpp"
#include "piano_editor.hpp"
#include "piano_plugin.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_test_util.hpp"

namespace {

using bdsm::engine::MicRig;
using bdsm::engine::MicSpot;
using bdsm::engine::place_at;
using bdsm::output::length;
using bdsm::output::MicKind;
using bdsm::output::Vec3;
using bdsm::plugin::piano::MicSetup;
using bdsm::plugin::piano::MicStrip;
using bdsm::plugin::piano::MicView;
using bdsm::plugin::piano::PianoEditor;
using bdsm::plugin::test::param;
using bdsm::plugin::test::plain;
using bdsm::plugin::test::set_plain;
using bdsm::plugin::test::SettingsFile;
using bdsm::plugin::test::grand::Grand;
using bdsm::plugin::test::grand::kBlock;
using bdsm::plugin::test::grand::kRate;
using bdsm::plugin::test::grand::make_grand;
using Point = juce::Point<float>;
using Side = MicView::Side;

constexpr std::array<Side, 2> kSides{Side::audience, Side::above};

/// The pointer at `p` over `c`, with the left button, which went down at `down`.
juce::MouseEvent mouse(juce::Component& c, Point p, Point down) {
  const juce::Time now = juce::Time::getCurrentTime();
  return {juce::Desktop::getInstance().getMainMouseSource(),
          p,
          juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
          0.0F,
          0.0F,
          0.0F,
          0.0F,
          0.0F,
          &c,
          &c,
          now,
          down,
          now,
          1,
          p != down};
}

/// A picture as large as in the window, and what it says.
struct Picture {
  MicSetup said;         ///< the last setup that a hand has made
  int times = 0;         ///< how often there was one
  int chosen = -1;       ///< the last microphone that was taken
  double lowest = -9.0;  ///< no microphone may be lower than this over the board [m]
  MicView view{[this](const MicSetup& s) { said = s, ++times; },
               [this](Vec3 p) {
                 p.z = std::max(p.z, lowest);
                 return p;
               },
               [this](int mic) { chosen = mic; }};

  Picture() { view.setSize(466, 700); }
  /// Takes what is at `from`, goes to `to` in three steps, and lets go.
  void drag(Point from, Point to) {
    view.mouseDown(mouse(view, from, from));
    for (const float part : {0.3F, 0.7F, 1.0F}) view.mouseDrag(mouse(view, from + (to - from) * part, from));
    view.mouseUp(mouse(view, to, from));
  }
};

/// How far two places are apart [m].
double apart(Vec3 a, Vec3 b) { return length(a - b); }

/// The one child of `parent` of type T whose tooltip begins like this, or whose text is this.
template <class T>
T& child(juce::Component& parent, const juce::String& begins) {
  T* found = nullptr;
  for (juce::Component* const c : parent.getChildren()) {
    auto* const it = dynamic_cast<T*>(c);
    if (it == nullptr) continue;
    juce::String text = it->getTooltip();
    if (auto* const button = dynamic_cast<juce::Button*>(c)) text << "|" << button->getButtonText();
    if (!text.startsWith(begins) && !text.endsWith("|" + begins)) continue;
    REQUIRE(found == nullptr);
    found = it;
  }
  REQUIRE(found != nullptr);
  return *found;
}

// ===========================================================================================================
// The picture
// ===========================================================================================================

// Claim: both views have one scale, near and far, and the same x above each other; and a point of the picture
// is the place that is drawn there.
TEST_CASE("window: a place there and back", "[grand][window]") {
  Picture p;
  for (const bool far : {false, true}) {
    if (far) p.view.zoom();
    CAPTURE(far);
    const Point middle = p.view.to_screen(Side::above, {1.0, 1.0, 1.0});
    const float meter = p.view.to_screen(Side::above, {2.0, 1.0, 1.0}).x - middle.x;
    CHECK(meter > (far ? 40.0F : 80.0F));
    CHECK(std::abs(p.view.to_screen(Side::above, {1.0, 2.0, 1.0}).y - middle.y - meter) < 0.01F);
    const Point front = p.view.to_screen(Side::audience, {1.0, 1.0, 1.0});
    CHECK(front.x == middle.x);
    CHECK(std::abs(front.y - p.view.to_screen(Side::audience, {1.0, 1.0, 2.0}).y - meter) < 0.01F);
    for (const Side side : kSides) {
      const Vec3 place{0.37, 1.21, 0.63};
      const Vec3 back = p.view.from_screen(side, p.view.to_screen(side, place), place);
      CHECK(apart(back, place) < 1e-5);
      // What the view doesn't show stays to the bit.
      CHECK((side == Side::above ? back.z == place.z : back.y == place.y));
    }
  }
}

// Claim: the case is drawn around the board that the view was told of, and until then around a rectangle; and
// a view that is told of no outline goes back to that. Method: the picture's colors where a grand piano is
// curved in, near the audience and the tail, and in the middle of its board.
TEST_CASE("window: the case has the board's outline", "[grand][window]") {
  Picture p;
  const auto color_at = [&p](double x, double y) {
    const juce::Image image = p.view.createComponentSnapshot(p.view.getLocalBounds(), true, 1.0F);
    const Point at = p.view.to_screen(Side::above, {x, y, 0.0});
    return image.getPixelAt(juce::roundToInt(at.x), juce::roundToInt(at.y));
  };
  const juce::Colour ground(bdsm::plugin::piano::color::kPanel);
  CHECK(color_at(1.95, 1.35) != ground);
  p.view.show_outline({{0.0, 0.0}, {1.5, 0.0}, {1.5, 0.6}, {0.9, 0.8}, {0.2, 1.3}, {0.0, 1.3}});
  CHECK(color_at(1.95, 1.35) == ground);  // past the tail
  CHECK(color_at(1.2, 1.1) == ground);    // past the bend, where the rectangle would still be
  CHECK(color_at(0.1, 1.25) != ground);
  CHECK(color_at(1.4, 0.3) != ground);
  p.view.show_outline({});
  CHECK(color_at(1.95, 1.35) != ground);
}

// Claim: a microphone that is taken goes with the hand, in whole millimeters, and so does its partner if the
// two are linked, by the same way; the coordinate that the view doesn't show stays, and so do the other two;
// and a hand that comes back has changed nothing.
TEST_CASE("window: a hand moves a microphone", "[grand][window]") {
  const MicSetup usual;
  Picture p;
  for (const Side side : kSides)
    for (const bool linked : {true, false}) {
      CAPTURE(side == Side::above, linked);
      MicSetup before = usual;
      before.linked[1] = linked;
      p.view.show(before);
      p.times = 0;
      const Point from = p.view.to_screen(side, before.stand(3).at.place);
      const float meter = p.view.to_screen(side, {1.0, 0.0, 0.0}).x - p.view.to_screen(side, {}).x;
      const Vec3 way = side == Side::above ? Vec3{0.501, -0.302, 0.0} : Vec3{0.501, 0.0, 0.302};
      p.drag(from + Point(3.0F, -2.0F), from + Point(3.0F, -2.0F) + Point(0.501F, -0.302F) * meter);
      REQUIRE(p.times == 3);
      CHECK(p.chosen == 3);
      CHECK(apart(p.said.stand(3).at.place, before.stand(3).at.place + way) < 1e-12);
      const Vec3 partner = before.stand(2).at.place;
      CHECK(apart(p.said.stand(2).at.place, linked ? partner + way : partner) < 1e-12);
      for (const int m : {0, 1}) CHECK(p.said.stand(m) == before.stand(m));
      for (const int m : {2, 3}) CHECK(p.said.stand(m).at.aim == before.stand(m).at.aim);

      // There and back in one go.
      p.view.show(before);
      p.view.mouseDown(mouse(p.view, from, from));
      p.view.mouseDrag(mouse(p.view, from + Point(40.0F, 25.0F), from));
      CHECK_FALSE(p.said == before);
      p.view.mouseDrag(mouse(p.view, from, from));
      p.view.mouseUp(mouse(p.view, from, from));
      CHECK(p.said == before);
    }

  // Beside every microphone there is nothing to take.
  p.view.show(usual);
  p.times = 0, p.chosen = -1;
  p.drag({5.0F, 5.0F}, {60.0F, 60.0F});
  CHECK(p.times == 0);
  CHECK(p.chosen == -1);
}

// Claim: where a microphone may not be it stays at the nearest place where it may, its partner likewise, and
// the hand cannot take it out of the picture.
TEST_CASE("window: a microphone stays where it may be", "[grand][window]") {
  const MicSetup usual;
  Picture p;
  p.lowest = 0.13;
  const Point from = p.view.to_screen(Side::audience, usual.stand(0).at.place);
  p.drag(from, from + Point(0.0F, 60.0F));
  for (const int m : {0, 1}) {
    CHECK(p.said.stand(m).at.place.z == 0.13);
    CHECK(p.said.stand(m).at.place.y == usual.stand(m).at.place.y);
  }
  // Far to the right, over the picture's edge: it stops before it.
  p.view.show(usual);
  p.drag(from, from + Point(5000.0F, 0.0F));
  const Point there = p.view.to_screen(Side::audience, p.said.stand(0).at.place);
  CHECK(there.x > 440.0F);
  CHECK(there.x < 466.0F);
}

// Claim: the arrow's tip goes with the hand. Far out the microphone points along the picture, close by it
// points away from the eye; its partner turns with it, by the same turn in space; nobody moves.
TEST_CASE("window: a hand turns a microphone", "[grand][window]") {
  const MicSetup usual;
  Picture p;
  p.view.choose(0);
  // From the audience: it looks down, so the arrow is as long as it can be, straight down.
  const Point at = p.view.to_screen(Side::audience, usual.stand(0).at.place);
  const Point down = p.view.knob(Side::audience, 0);
  CHECK(std::abs(down.x - at.x) < 0.01F);
  const float longest = down.y - at.y;
  CHECK(longest > 40.0F);
  // To the right, and twice as far out as the arrow is long.
  p.drag(down, at + Point(2.0F * longest, 0.0F));
  for (const int m : {0, 1}) {
    CHECK(apart(p.said.stand(m).at.aim, {1.0, 0.0, 0.0}) < 1e-3);
    CHECK(p.said.stand(m).at.place == usual.stand(m).at.place);
  }
  for (const int m : {2, 3}) CHECK(p.said.stand(m) == usual.stand(m));
  // Half-way between the shortest and the longest arrow, still to the right: 60 degrees away from the eye,
  // which is at the audience. The knob is then where the hand has let go of it.
  const Point close = at + Point(0.5F * (longest + 19.0F), 0.0F);
  p.drag(p.view.knob(Side::audience, 0), close);
  CHECK(apart(p.said.stand(0).at.aim, {0.5, -0.5 * std::numbers::sqrt3, 0.0}) < 0.02);
  CHECK(p.view.knob(Side::audience, 0).getDistanceFrom(close) < 0.5F);

  // From above a microphone that looks down has its knob beside it, and can be turned to the audience.
  p.view.show(usual);
  const Point over = p.view.to_screen(Side::above, usual.stand(0).at.place);
  const Point beside = p.view.knob(Side::above, 0);
  CHECK(beside.getDistanceFrom(over) < 25.0F);
  p.drag(beside, over + Point(0.0F, 2.0F * longest));
  CHECK(apart(p.said.stand(0).at.aim, {0.0, 1.0, 0.0}) < 1e-3);
  CHECK(apart(p.said.stand(1).at.aim, {0.0, 1.0, 0.0}) < 1e-3);

  // The audience's pair looks inwards, each its own way. Turned together they keep the angle between them.
  p.view.show(usual);
  p.view.choose(2);
  const auto between = [](const MicSetup& s) {
    const Vec3 a = s.stand(2).at.aim, b = s.stand(3).at.aim;
    return dot(a, b) / (length(a) * length(b));
  };
  p.drag(p.view.knob(Side::above, 2), p.view.to_screen(Side::above, usual.stand(2).at.place) + Point(80, 0));
  CHECK(apart(p.said.stand(2).at.aim, {1.0, 0.0, 0.0}) < 1e-3);
  CHECK(std::abs(between(p.said) - between(usual)) < 1e-3);
}

// ===========================================================================================================
// The window around it
// ===========================================================================================================

/// The window of an instance that nobody has prepared.
struct Window {
  SettingsFile settings;                                                     ///< none
  std::unique_ptr<Grand> grand = make_grand(settings);                       ///< the instance
  std::unique_ptr<juce::AudioProcessorEditor> owned{grand->createEditor()};  ///< its window
  PianoEditor& editor = dynamic_cast<PianoEditor&>(*owned);                  ///< the same
};

// Claim: a kind, a pattern and a place from the menu go to both microphones of a linked pair, a switch only
// to its own; and the processor has all of it at once.
TEST_CASE("window: a strip's switches and menus", "[grand][window]") {
  Window w;
  MicStrip& a_left = w.editor.strip(0);
  MicStrip& b_right = w.editor.strip(3);
  const auto mics = [&w] { return w.grand->mics(); };

  child<juce::ComboBox>(a_left, "The kind")
      .setSelectedItemIndex(static_cast<int>(MicKind::ribbon), juce::sendNotificationSync);
  CHECK(mics().stand(0).at.kind == MicKind::ribbon);
  CHECK(mics().stand(1).at.kind == MicKind::ribbon);
  CHECK(mics().stand(2).at.kind == MicKind::small_omni);
  child<juce::ComboBox>(b_right, "The kind").setSelectedItemIndex(0, juce::sendNotificationSync);
  child<juce::Slider>(b_right, "For the ideal").setValue(0.5, juce::sendNotificationSync);
  for (const int m : {2, 3}) {
    CHECK(mics().stand(m).at.kind == MicKind::ideal);
    CHECK(mics().stand(m).at.pressure == 0.5);
  }

  // The outer two of three points for a pair, the middle one for a microphone by itself.
  auto& spot = child<juce::ComboBox>(a_left, "A listed place");
  CHECK(spot.getText() == "hammers");
  spot.setSelectedItemIndex(static_cast<int>(MicSpot::under), juce::sendNotificationSync);
  CHECK(mics().stand(0).at.place == place_at(MicSpot::under, -1).place);
  CHECK(mics().stand(1).at.place == place_at(MicSpot::under, 1).place);
  child<juce::ToggleButton>(w.editor.strip(1), "Off").setToggleState(false, juce::sendNotificationSync);
  CHECK_FALSE(mics().stand(1).on);
  CHECK(mics().stand(0).on);
  juce::ToggleButton* links[2] = {};
  int found = 0;
  for (juce::Component* const c : w.editor.getChildren())
    if (auto* const b = dynamic_cast<juce::ToggleButton*>(c); b != nullptr && b->getButtonText() == "linked")
      links[found++] = b;
  REQUIRE(found == 2);
  links[0]->setToggleState(false, juce::sendNotificationSync);
  CHECK(mics().linked == std::array{false, true});
  spot.setSelectedItemIndex(static_cast<int>(MicSpot::tail), juce::sendNotificationSync);
  CHECK(mics().stand(0).at.place == place_at(MicSpot::tail, 0).place);
  CHECK(mics().stand(1).at.place == place_at(MicSpot::under, 1).place);

  // On another piano the same words mean other places: for a microphone that stood at a listed place of the
  // last one the menu has no name any more, and it leads to the new one's.
  constexpr bdsm::engine::PianoPlan kLonger{2.09, 1.44, 0.02, 0.94};
  a_left.show_plan(kLonger);
  CHECK(spot.getSelectedItemIndex() == -1);
  spot.setSelectedItemIndex(static_cast<int>(MicSpot::tail), juce::sendNotificationSync);
  CHECK(mics().stand(0).at.place == place_at(MicSpot::tail, 0, kLonger).place);
  CHECK_FALSE(mics().stand(0).at.place == place_at(MicSpot::tail, 0).place);

  child<juce::TextButton>(a_left, "Solo").setToggleState(true, juce::sendNotificationSync);
  child<juce::TextButton>(b_right, "Polarity").setToggleState(true, juce::sendNotificationSync);
  CHECK(mics().stand(0).solo);
  CHECK(mics().stand(3).flipped);
  CHECK_FALSE(mics().stand(2).flipped);

  auto& delay = child<juce::ComboBox>(w.editor, "Sound takes 2.9 ms");
  CHECK(delay.getText() == "distance delay: from the nearest mic");
  delay.setSelectedItemIndex(2, juce::sendNotificationSync);
  CHECK(mics().rig.travel == bdsm::engine::MicTravel::aligned);
  child<juce::ToggleButton>(w.editor, "keep loudness when moving")
      .setToggleState(false, juce::sendNotificationSync);
  for (int m = 0; m < MicRig::kMics; ++m) CHECK_FALSE(mics().stand(m).at.even);
}

// Claim: the fader is the host's parameter, both ways, and so is mute.
TEST_CASE("window: the host's parameters", "[grand][window]") {
  Window w;
  juce::Slider* fader = nullptr;
  for (juce::Component* const c : w.editor.strip(2).getChildren())
    if (auto* const s = dynamic_cast<juce::Slider*>(c);
        s != nullptr && s->getSliderStyle() == juce::Slider::LinearVertical)
      fader = s;
  REQUIRE(fader != nullptr);
  auto& level = param(*w.grand, "mic_b1_level_db");
  CHECK(fader->getValue() == static_cast<double>(plain(level)));
  fader->setValue(-13.0, juce::sendNotificationSync);
  CHECK(plain(level) == -13.0F);
  set_plain(level, 3.0F);
  CHECK(fader->getValue() == 3.0);
  child<juce::TextButton>(w.editor.strip(2), "Mute").setToggleState(true, juce::sendNotificationSync);
  CHECK(plain(param(*w.grand, "mic_b1_mute")) == 1.0F);
  CHECK(plain(param(*w.grand, "mic_b2_mute")) == 0.0F);
}

// Claim: a project that is loaded while the window is open is what it shows at its next look; the list of all
// parameters can be opened and left; and the line on top says what plays.
TEST_CASE("window: a project under it", "[grand][window]") {
  Window w;
  MicSetup other;
  other.linked = {false, false};
  other.stand(0).at.place = {0.611, 0.5, 0.4};
  other.stand(3).on = false;
  const auto second = make_grand(w.settings);
  second->set_mics(other);
  REQUIRE(w.grand->load_state_json(second->state_json()));
  w.editor.look();
  CHECK(child<juce::ComboBox>(w.editor.strip(0), "A listed place").getSelectedItemIndex() == -1);
  CHECK(child<juce::ComboBox>(w.editor.strip(1), "A listed place").getText() == "hammers");
  CHECK_FALSE(child<juce::ToggleButton>(w.editor.strip(3), "Off").getToggleState());
  CHECK(w.editor.view()
            .knob(Side::above, 0)
            .getDistanceFrom(w.editor.view().to_screen(Side::above, other.stand(0).at.place)) < 25.0F);

  w.editor.show_microphones(false);
  CHECK_FALSE(w.editor.view().isVisible());
  w.editor.show_microphones(true);
  CHECK(w.editor.view().isVisible());

  const auto line = [&w] {
    for (juce::Component* const c : w.editor.getChildren())
      if (auto* const l = dynamic_cast<juce::Label*>(c)) return l->getText();
    return juce::String();
  };
  CHECK(line().startsWith("Nothing yet"));
  w.grand->prepareToPlay(kRate, kBlock);
  w.editor.look();
  CHECK(line() == "Plays: the simplified soundboard");
  CHECK(w.grand->mics() == other);
}

// Not a test: the window as an image, in the file BDSM_WINDOW_PNG. With BDSM_PIANO_LIVE_BOARD and
// BDSM_PIANO_MIC_FILES in the environment it plays the live board, and its microphones are heard.
TEST_CASE("window: as an image", "[.window-image]") {
  const char* const file = std::getenv("BDSM_WINDOW_PNG");
  REQUIRE(file != nullptr);
  Window w;
  set_plain(param(*w.grand, "soundboard"), 1.0F);
  w.grand->prepareToPlay(kRate, kBlock);
  juce::AudioBuffer<float> buffer(2, kBlock);
  for (int b = 0; b < 40; ++b) {
    juce::MidiBuffer midi = bdsm::plugin::test::grand::midi_of(b);
    w.grand->processBlock(buffer, midi);
  }
  w.editor.look();
  const char* const what = std::getenv("BDSM_WINDOW_SHOWS");  // "list", or a hand that is on its way
  if (what != nullptr && juce::String(what) == "list") w.editor.show_microphones(false);
  if (what != nullptr && juce::String(what) == "hand") {
    MicView& view = w.editor.view();
    const Point from = view.to_screen(Side::above, w.grand->mics().stand(2).at.place);
    view.mouseDown(mouse(view, from, from));
    view.mouseDrag(mouse(view, from + Point(60.0F, -70.0F), from));
  }
  const juce::Image image = w.editor.createComponentSnapshot(w.editor.getLocalBounds(), true, 2.0F);
  juce::FileOutputStream out{juce::File(file)};
  REQUIRE(out.openedOk());
  out.setPosition(0), (void)out.truncate();
  REQUIRE(juce::PNGImageFormat().writeImageToStream(image, out));
}

}  // namespace
