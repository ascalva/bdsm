// -- Tests / BDSM Piano's window: the drawing of the piano, its microphones, the table and the keys ---------
// OBJECT:    what a hand does in the window and what it shows: the three views' axes, there and back; the
//            piano's case and its own drawing; a microphone taken and moved in each view, and turned by its
//            arrow, alone and with its partner; a number that is typed; the strips' menus and switches; the
//            outputs' wiring; the host's parameters under the bars; a project loaded while the window is
//            open; the two looks; what the host hears of all that; the row of keys and the way of its notes.
//            And, hidden, the window as images ("[.window-image]").
// INVARIANT: but for that one no display is needed: the mouse is a call of JUCE's callbacks, and nothing is
//            put on a screen. The microphones' sound is another file's matter (test_plugin_mics.cpp).
// ENFORCED:  test (these cases).
// SEE:       plugin/piano/mic_view.hpp, mic_strip.hpp, output_table.hpp, key_row.hpp and piano_editor.hpp
//            (what is tested, and the rules); piano_lines.hpp and piano_drawing.hpp (the piano);
//            mic_setup.hpp (what a link means); plugin/common/hand_notes.hpp (the notes' way).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/piano_params.hpp"

#include "hand_notes.hpp"
#include "key_row.hpp"
#include "look.hpp"
#include "mic_place.hpp"
#include "mic_setup.hpp"
#include "mic_strip.hpp"
#include "mic_view.hpp"
#include "output_table.hpp"
#include "piano_drawing.hpp"
#include "piano_editor.hpp"
#include "piano_lines.hpp"
#include "piano_plugin.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_test_util.hpp"
#include "plugin_window_fixture.hpp"

namespace {

using bdsm::engine::kConcertGrand;
using bdsm::engine::kSteinwayB;
using bdsm::engine::MicRig;
using bdsm::engine::MicSpot;
using bdsm::engine::PianoPlan;
using bdsm::engine::place_at;
using bdsm::output::length;
using bdsm::output::MicKind;
using bdsm::output::Vec3;
using bdsm::plugin::HandMessage;
using bdsm::plugin::HandNotes;
using bdsm::plugin::KeysDown;
using bdsm::plugin::piano::Axes;
using bdsm::plugin::piano::crossings;
using bdsm::plugin::piano::drawing_of;
using bdsm::plugin::piano::DrawnPoint;
using bdsm::plugin::piano::DrawnString;
using bdsm::plugin::piano::Ink;
using bdsm::plugin::piano::kGrand211Drawing;
using bdsm::plugin::piano::kGrand274Drawing;
using bdsm::plugin::piano::kSides;
using bdsm::plugin::piano::Look;
using bdsm::plugin::piano::meters_of;
using bdsm::plugin::piano::MicSetup;
using bdsm::plugin::piano::MicStrip;
using bdsm::plugin::piano::MicView;
using bdsm::plugin::piano::mm_text;
using bdsm::plugin::piano::OutputTable;
using bdsm::plugin::piano::PianoDrawing;
using bdsm::plugin::piano::PianoEditor;
using bdsm::plugin::piano::PianoLines;
using bdsm::plugin::piano::Side;
using bdsm::plugin::piano::Style;
using bdsm::plugin::test::child;
using bdsm::plugin::test::param;
using bdsm::plugin::test::plain;
using bdsm::plugin::test::set_plain;
using bdsm::plugin::test::grand::Desk;
using bdsm::plugin::test::grand::Grand;
using bdsm::plugin::test::grand::kBlock;
using bdsm::plugin::test::grand::kRate;
using bdsm::plugin::test::grand::make_grand;
using bdsm::plugin::test::grand::mouse;
using bdsm::plugin::test::grand::picture_of;
using bdsm::plugin::test::grand::Window;
using Point = juce::Point<float>;
using Corners = PianoLines::Corners;

/// The views as large as in the window, and what they say.
struct Picture {
  Look look;             ///< the window's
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

  Picture() {
    view.setLookAndFeel(&look);
    view.setSize(780, 676);
  }
  ~Picture() { view.setLookAndFeel(nullptr); }
  Picture(const Picture&) = delete;
  Picture& operator=(const Picture&) = delete;
  /// Where a place is in a view.
  [[nodiscard]] Point at(Side side, Vec3 place) const { return view.axes().to_screen(side, place); }
  /// Takes what is at `from`, goes to `to` in three steps, and lets go.
  void drag(Point from, Point to) {
    view.mouseDown(mouse(view, from, from));
    for (const float part : {0.3F, 0.7F, 1.0F}) view.mouseDrag(mouse(view, from + (to - from) * part, from));
    view.mouseUp(mouse(view, to, from));
  }
};

/// How far two places are apart [m].
double apart(Vec3 a, Vec3 b) { return length(a - b); }

/// The corners of a drawing in meters, each moved by f.
template <class F>
Corners moved(std::span<const DrawnPoint> points, F&& f) {
  Corners out;
  for (const DrawnPoint& p : points) out.push_back(f(juce::Point<double>(0.001 * p.x, 0.001 * p.y)));
  return out;
}
/// And as they are.
Corners meters(std::span<const DrawnPoint> points) {
  return moved(points, [](juce::Point<double> p) { return p; });
}

/// One of the two pianos, as a window knows it.
struct Known {
  const PianoDrawing& drawing;  ///< its lines
  PianoPlan plan;               ///< what the listed places know of it
  int strings = 0;              ///< how many it has
};
/// Both, the first one first.
const std::array<Known, 2>& both() {
  static const std::array<Known, 2> kBoth{
      {{kGrand211Drawing, kSteinwayB, 236}, {kGrand274Drawing, kConcertGrand, 243}}};
  return kBoth;
}

// ===========================================================================================================
// The views
// ===========================================================================================================

/// The three views of one piano, `far` octaves from the scale at which it fills them.
void check_axes(const PianoLines& piano, float far) {
  CAPTURE(far, piano.along().getLength());
  const juce::Rectangle<float> all(10.0F, 20.0F, 780.0F, 676.0F);
  const Axes axes(all, far, piano.along(), piano.across());
  const float meter = axes.scale();
  CHECK(std::abs(meter - Axes(all, 0.0F, piano.along(), piano.across()).scale() * std::exp2(-far)) < 1e-3F);
  CHECK(meter > 35.0F);
  const Vec3 place{0.37, 1.21, 0.63};
  const auto step = [&](Side side, Vec3 way) {
    return axes.to_screen(side, place + way) - axes.to_screen(side, place);
  };
  const auto is = [](Point a, float x, float y) { return a.getDistanceFrom({x, y}) < 0.01F; };
  CHECK(is(step(Side::audience, {1.0, 0.0, 0.0}), meter, 0.0F));
  CHECK(is(step(Side::audience, {0.0, 1.0, 0.0}), 0.0F, 0.0F));
  CHECK(is(step(Side::audience, {0.0, 0.0, 1.0}), 0.0F, -meter));
  CHECK(is(step(Side::above, {1.0, 0.0, 0.0}), meter, 0.0F));
  CHECK(is(step(Side::above, {0.0, 1.0, 0.0}), 0.0F, meter));
  CHECK(is(step(Side::section, {0.0, 1.0, 0.0}), meter, 0.0F));
  CHECK(is(step(Side::section, {0.0, 0.0, 1.0}), 0.0F, -meter));
  CHECK(axes.to_screen(Side::audience, place).x == axes.to_screen(Side::above, place).x);
  CHECK(axes.to_screen(Side::audience, place).y == axes.to_screen(Side::section, place).y);

  // The piano is in every view, whatever the scale.
  for (const Side side : kSides) {
    const juce::Rectangle<float> area = axes.area(side);
    CHECK(all.contains(area));
    for (const Vec3 corner : {Vec3{piano.along().getStart(), piano.across().getStart(), PianoLines::kFloor},
                              Vec3{piano.along().getEnd(), piano.across().getEnd(), 1.10}})
      CHECK(area.contains(axes.to_screen(side, corner)));
    CHECK(axes.side_at(area.getCentre()) == side);
    const Vec3 back = axes.from_screen(side, axes.to_screen(side, place), place);
    CHECK(apart(back, place) < 1e-5);
    // What the view doesn't show stays to the bit.
    CHECK((side == Side::above      ? back.z == place.z
           : side == Side::audience ? back.y == place.y
                                    : back.x == place.x));
  }
  CHECK(axes.free().getWidth() > 300.0F);
  CHECK_FALSE(axes.side_at(axes.free().getCentre()).has_value());
  CHECK_FALSE(axes.side_at({0.0F, 0.0F}).has_value());
}

// Claim: all three views have one scale, near and far, for either piano; a place has one x in the two on the
// left and one height in the two at the top; a point of a view is the place that is drawn there; and the
// quarter that no view needs belongs to none.
TEST_CASE("window: a place there and back", "[grand][window]") {
  for (const Known& one : both())
    for (const float far : {0.0F, 0.5F, 1.0F, Axes::kFarthest})
      check_axes(PianoLines(meters(one.drawing.outline), one.plan), far);
}

/// A closed line with a corner at least every `step` meters.
Corners dense(const Corners& corners, double step) {
  Corners out;
  for (std::size_t i = 0; i < corners.size(); ++i) {
    const juce::Point<double> a = corners[i], way = corners[(i + 1) % corners.size()] - a;
    const int pieces = static_cast<int>(std::ceil(std::hypot(way.x, way.y) / step));
    for (int k = 0; k < pieces; ++k) out.push_back(a + way * (static_cast<double>(k) / pieces));
  }
  return out;
}

// Claim: the case runs 75 mm outside of the board that the view was told of, on every side but the keys',
// however finely the outline is told and whatever the front edge looks like; the piano is cut only where
// there is something of it; and without an outline there is a box around the plan.
TEST_CASE("window: the piano's own case", "[grand][window]") {
  Picture p;
  CHECK(p.view.piano().drawing() == nullptr);
  CHECK(p.view.piano().across() == juce::Range<double>(-0.075, kSteinwayB.wide_m + 0.075));

  // A grand piano's form, once in each direction, and with another corner first.
  const Corners round{{0.0, 0.0}, {1.5, 0.0}, {1.5, 0.6}, {0.9, 0.8}, {0.2, 1.3}, {0.0, 1.3}};
  Corners other(round.rbegin(), round.rend());
  std::rotate(other.begin(), other.begin() + 2, other.end());
  // Askew at the front, as the boards of real pianos are, and with a step there.
  const Corners askew{{0.1, 0.0}, {1.5, 0.0}, {1.5, 0.6}, {0.9, 0.8}, {0.2, 1.3}, {0.0, 1.3}};
  Corners stepped = askew;
  stepped.emplace_back(0.03, 0.9), stepped.emplace_back(0.08, 0.9);
  for (const Corners& outline : {round, other, dense(round, 0.01), dense(other, 0.01), dense(askew, 0.01),
                                 askew, stepped, dense(stepped, 0.01)}) {
    CHECK(p.view.show_board(outline, kSteinwayB));
    CHECK_FALSE(p.view.show_board(outline, kSteinwayB));
    const PianoLines& piano = p.view.piano();
    CHECK(std::abs(piano.along().getEnd() - 1.575) < 1e-9);
    CHECK(std::abs(piano.across().getStart() + 0.075) < 1e-9);
    CHECK(std::abs(piano.across().getEnd() - 1.375) < 1e-9);
    // Cut at x = 0.55: the bass side is straight, the other one runs askew from (0.9, 0.8) to (0.2, 1.3).
    const std::vector<double> at = crossings(piano.outside(), 0.55);
    REQUIRE(at.size() == 2);
    CHECK(std::abs(at[0] + 0.075) < 1e-9);
    const double along = 0.8 + 0.5 * (0.9 - 0.55) / 0.7;
    CHECK(std::abs(at[1] - along - 0.075 * std::hypot(1.0, 0.5 / 0.7)) < 1e-9);
    // Before the board the case is as wide as it ever is, up to the keys, with one side at each hand.
    for (const double x : {-0.4, -0.1, -0.01, 0.02, 0.05}) {
      const std::vector<double> sides = crossings(piano.outside(), x);
      REQUIRE(sides.size() == 2);
      CHECK(std::abs(sides[0] + 0.075) < 1e-9);
      CHECK(std::abs(sides[1] - 1.375) < 1e-9);
    }
    // The section goes along with a microphone, but not past the piano's ends.
    CHECK(piano.cut_at(0.7) == 0.7);
    CHECK(piano.cut_at(4.0) < 1.575);
    CHECK(piano.cut_at(-3.0) > piano.along().getStart());
  }
  CHECK(p.view.show_board({}, kSteinwayB));
  CHECK(p.view.piano().across() == juce::Range<double>(-0.075, kSteinwayB.wide_m + 0.075));
}

/// What a drawing says of itself, and to which outlines it belongs.
void check_drawing(const Known& one) {
  CAPTURE(one.strings);
  const PianoDrawing& drawing = one.drawing;
  const Corners outline = meters(drawing.outline);
  CHECK(drawing_of(outline) == &drawing);
  Corners fewer;
  for (std::size_t i = 0; i < outline.size(); i += i % 5 == 3 ? 2 : 1) fewer.push_back(outline[i]);
  CHECK(fewer.size() < outline.size());
  CHECK(drawing_of(fewer) == &drawing);
  CHECK(drawing_of(moved(drawing.outline, [](juce::Point<double> p) { return p * 1.05; })) == nullptr);
  CHECK(drawing_of(moved(drawing.outline, [&one](juce::Point<double> p) {
          return juce::Point<double>(std::min(p.x, 0.8 * one.plan.long_m), p.y);
        })) == nullptr);

  const auto within = [](std::span<const DrawnPoint> wood, const DrawnPoint& p) {
    const std::vector<double> y = crossings(meters(wood), 0.001 * p.x);
    return std::count_if(y.begin(), y.end(), [&](double at) { return at < 0.001 * p.y; }) % 2 == 1;
  };
  // The highest strings of the bass bridge cross it at its very end, which rounding moves by a millimeter.
  const auto on = [&](std::span<const DrawnPoint> wood, const DrawnPoint& p) {
    return within(wood, p) || within(wood, {p.x + 2, p.y});
  };
  REQUIRE(drawing.strings.size() == 88);
  int count = 0;
  for (const DrawnString& s : drawing.strings) {
    CHECK(s.agraffe.x < s.bridge.x);
    CHECK(s.bridge.x < s.end.x);
    CHECK((on(drawing.bass_bridge, s.bridge) || on(drawing.treble_bridge, s.bridge)));
    count += s.count;
  }
  CHECK(count == one.strings);
  CHECK(drawing.strings.front().agraffe.y < drawing.strings.back().agraffe.y);

  // The view finds it, and then knows how long the whole piano is.
  Picture p;
  CHECK(p.view.show_board(outline, one.plan));
  REQUIRE(p.view.piano().drawing() == &drawing);
  CHECK(std::abs(p.view.piano().along().getLength() - 0.001 * drawing.long_mm) < 1e-9);
}

// Claim: each of the two drawings that are built in belongs to the board that it was made from, and to an
// outline of the same board with fewer corners, but to none that is five percent larger or lacks a part; and
// what it draws hangs together: 88 keys from the bass to the treble, every string from its agraffe over a
// bridge to its end.
TEST_CASE("window: the drawing of a board", "[grand][window]") {
  for (const Known& one : both()) check_drawing(one);
  CHECK(drawing_of({}) == nullptr);
}

// Claim: when another piano comes the views have it whole, as near as if they had never known the first one;
// a view that showed more of the room than it had to goes on showing as much more. Method: two microphones
// near the piano, so that it is the piano that decides how near the views can be.
TEST_CASE("window: another piano in the views", "[grand][window]") {
  const auto show = [](Picture& p, const Known& one) {
    return p.view.show_board(meters(one.drawing.outline), one.plan);
  };
  Picture p, fresh;
  MicSetup near;
  for (const int m : {2, 3}) near.stand(m).on = false;
  p.view.show(near), fresh.view.show(near);
  const auto& [first, second] = both();
  REQUIRE(show(p, first));
  p.view.fit();
  const float first_scale = p.view.axes().scale();
  CHECK(show(p, second));
  const float second_scale = p.view.axes().scale();
  CHECK((second_scale > 0.8F * first_scale && second_scale < 0.95F * first_scale));
  REQUIRE(show(fresh, second));
  fresh.view.fit();
  CHECK(fresh.view.axes().scale() == second_scale);
  p.view.zoom();
  CHECK(p.view.axes().scale() < 0.7F * second_scale);
  const float more = p.view.axes().scale() / second_scale;
  CHECK(show(p, first));
  CHECK(std::abs(p.view.axes().scale() / first_scale - more) < 1e-3F);
}

// ===========================================================================================================
// The hand
// ===========================================================================================================

/// `x` and `y` of a view, to the right and up, as a way in the piano's frame [m].
Vec3 way_in(Side side, double x, double y) {
  if (side == Side::section) return {0.0, x, y};
  return side == Side::audience ? Vec3{x, 0.0, y} : Vec3{x, -y, 0.0};
}

// Claim: a microphone that is taken goes with the hand, in whole millimeters, and so does its partner if the
// two are linked, by the same way; the coordinate that the view doesn't show stays, and so do the other two;
// and a hand that comes back has changed nothing.
TEST_CASE("window: a hand moves a microphone", "[grand][window]") {
  const MicSetup usual;
  Picture p;
  for (const Side side : kSides)
    for (const bool linked : {true, false}) {
      CAPTURE(static_cast<int>(side), linked);
      MicSetup before = usual;
      before.linked[1] = linked;
      p.view.show(before);
      p.view.choose(3);  // in the section its partner stands at the same point
      p.times = 0;
      const Point from = p.at(side, before.stand(3).at.place);
      // To the left and up. (To the right a microphone before the piano is soon at the section's edge.)
      const Vec3 way = way_in(side, -0.201, 0.102);
      p.drag(from + Point(3.0F, -2.0F),
             from + Point(3.0F, -2.0F) + Point(-0.201F, -0.102F) * p.view.axes().scale());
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

  // Beside every microphone there is nothing to take, nor in the quarter without a view.
  p.view.show(usual);
  p.times = 0, p.chosen = -1;
  p.drag({5.0F, 40.0F}, {60.0F, 60.0F});
  p.drag(p.view.axes().free().getCentre(), {60.0F, 60.0F});
  CHECK(p.times == 0);
  CHECK(p.chosen == -1);
}

// Claim: where a microphone may not be it stays at the nearest place where it may, its partner likewise, and
// the hand cannot take it out of the picture.
TEST_CASE("window: a microphone stays where it may be", "[grand][window]") {
  const MicSetup usual;
  Picture p;
  p.lowest = 0.13;
  const Point from = p.at(Side::audience, usual.stand(0).at.place);
  p.drag(from, from + Point(0.0F, 60.0F));
  for (const int m : {0, 1}) {
    CHECK(p.said.stand(m).at.place.z == 0.13);
    CHECK(p.said.stand(m).at.place.y == usual.stand(m).at.place.y);
  }
  // Far to the right, over the view's edge: it stops before it.
  p.view.show(usual);
  p.drag(from, from + Point(5000.0F, 0.0F));
  const Point there = p.at(Side::audience, p.said.stand(0).at.place);
  const float edge = p.view.axes().area(Side::audience).getRight();
  CHECK(there.x > edge - 20.0F);
  CHECK(there.x < edge);
}

// Claim: the drawing begins as large as it can be with every microphone that is on in sight; one that a menu
// or a project puts farther away makes it smaller, one that is off doesn't, and a hand never does; and one
// that is out of sight all the same can be taken at the view's edge and brought back, unless it is off: then
// there is nothing to take.
TEST_CASE("window: every microphone in sight", "[grand][window]") {
  Picture p;
  CHECK(p.view.all_in_sight());
  const float usual = p.view.axes().scale();
  p.view.mouseWheelMove(mouse(p.view, {50.0F, 50.0F}, {50.0F, 50.0F}), {0.0F, 0.2F, false, false, false});
  CHECK(p.view.axes().scale() > usual);
  CHECK_FALSE(p.view.all_in_sight());
  p.view.fit();
  CHECK(p.view.axes().scale() == usual);
  p.view.zoom();
  CHECK(std::abs(p.view.axes().scale() - 0.5F * usual) < 0.01F);
  p.view.zoom();
  CHECK(p.view.axes().scale() == usual);

  MicSetup far;
  far.linked = {false, false};
  far.stand(3).at.place = {1.0, 3.5, 1.5};
  far.stand(3).on = false;
  p.view.show(far);
  CHECK(p.view.axes().scale() == usual);
  far.stand(3).on = true;
  p.view.show(far);
  CHECK(p.view.all_in_sight());
  CHECK(p.view.axes().scale() < usual);
  CHECK(p.view.axes().scale() > 0.5F * usual);

  // Nine meters away there is no scale for it. Its sign stands at the edge, and the hand's way is its way.
  far.stand(3).at.place = {1.0, 9.0, 1.0};
  p.view.show(far);
  CHECK_FALSE(p.view.all_in_sight());
  const float now = p.view.axes().scale();
  const juce::Rectangle<float> plan = p.view.axes().area(Side::above);
  const Point sign{p.at(Side::above, far.stand(3).at.place).x, plan.getBottom() - 18.0F};
  p.times = 0;
  p.drag(sign, sign - Point(0.0F, 100.0F));
  REQUIRE(p.times == 3);
  CHECK(p.chosen == 3);
  CHECK(std::abs(p.said.stand(3).at.place.y - (9.0 - 100.0 / static_cast<double>(now))) < 0.001);
  CHECK(p.view.axes().scale() == now);

  far.stand(3).on = false;
  p.view.show(far);
  p.times = 0;
  p.drag(sign, sign - Point(0.0F, 100.0F));
  CHECK(p.times == 0);
}

// Claim: the arrow's tip goes with the hand. Far out the microphone points along the picture, close by it
// points away from the eye; its partner turns with it, by the same turn in space; nobody moves.
TEST_CASE("window: a hand turns a microphone", "[grand][window]") {
  const MicSetup usual;
  Picture p;
  p.view.choose(0);
  // From the audience: it looks down, so the arrow is as long as it can be, straight down.
  const Point at = p.at(Side::audience, usual.stand(0).at.place);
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
  const Point over = p.at(Side::above, usual.stand(0).at.place);
  const Point beside = p.view.knob(Side::above, 0);
  CHECK(beside.getDistanceFrom(over) < 25.0F);
  p.drag(beside, over + Point(0.0F, 2.0F * longest));
  CHECK(apart(p.said.stand(0).at.aim, {0.0, 1.0, 0.0}) < 1e-3);
  CHECK(apart(p.said.stand(1).at.aim, {0.0, 1.0, 0.0}) < 1e-3);

  // In the section to the treble, which is on the player's right; and half-way out, away from the player.
  p.view.show(usual);
  const Point cut = p.at(Side::section, usual.stand(0).at.place);
  p.drag(p.view.knob(Side::section, 0), cut + Point(2.0F * longest, 0.0F));
  CHECK(apart(p.said.stand(0).at.aim, {0.0, 1.0, 0.0}) < 1e-3);
  p.drag(p.view.knob(Side::section, 0), cut + Point(0.5F * (longest + 19.0F), 0.0F));
  CHECK(apart(p.said.stand(0).at.aim, {0.5 * std::numbers::sqrt3, 0.5, 0.0}) < 0.02);

  // The audience's pair looks inwards, each its own way. Turned together they keep the angle between them.
  p.view.show(usual);
  p.view.choose(2);
  const auto between = [](const MicSetup& s) {
    const Vec3 a = s.stand(2).at.aim, b = s.stand(3).at.aim;
    return dot(a, b) / (length(a) * length(b));
  };
  p.drag(p.view.knob(Side::above, 2), p.at(Side::above, usual.stand(2).at.place) + Point(80, 0));
  CHECK(apart(p.said.stand(2).at.aim, {1.0, 0.0, 0.0}) < 1e-3);
  CHECK(std::abs(between(p.said) - between(usual)) < 1e-3);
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
// The window around it
// ===========================================================================================================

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
  // The menu says what the ideal kind is set to; the pattern of a real kind is its maker's.
  CHECK(child<juce::ComboBox>(b_right, "The kind").getText() == "ideal, cardioid");
  CHECK(child<juce::Slider>(b_right, "For the ideal").isEnabled());
  CHECK(child<juce::Slider>(a_left, "For the ideal").getValue() == 0.0);
  CHECK_FALSE(child<juce::Slider>(a_left, "For the ideal").isEnabled());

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

// Claim: a click where a microphone's line crosses an output's joins the two, and parts them again; both of a
// linked pair do it, a microphone without its link alone; the processor has it at once; a project that is
// loaded under the window shows its own dots. The arrow of an output that the host takes is another one.
// Method: every crossing against what the processor has; the table as an image, before and after a host
// switches an output on, which differs at that output's line and nowhere else.
TEST_CASE("window: the outputs' crossings", "[grand][window]") {
  Window w;
  OutputTable& table = w.editor.outputs();
  const auto agrees = [&w, &table] {
    for (int m = 0; m < MicRig::kMics; ++m)
      for (int o = 0; o < bdsm::engine::kMicOutputs; ++o)
        if (table.crossing(m, o).getToggleState() != w.grand->mics().stand(m).to[static_cast<std::size_t>(o)])
          return false;
    return true;
  };
  const auto click = [&table](int mic, int out) {
    juce::Button& c = table.crossing(mic, out);
    c.setToggleState(!c.getToggleState(), juce::sendNotificationSync);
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

  const auto image = [&table] { return table.createComponentSnapshot(table.getLocalBounds(), true, 1.0F); };
  const juce::Image before = image();
  REQUIRE(w.grand->getBus(false, 2)->enable(true));
  w.editor.look();
  const juce::Image after = image();
  const int line = table.crossing(0, 2).getBounds().getCentreX(), half = table.crossing(0, 2).getWidth() / 2;
  int there = 0, elsewhere = 0;
  for (int y = 0; y < before.getHeight(); ++y)
    for (int x = 0; x < before.getWidth(); ++x)
      if (before.getPixelAt(x, y) != after.getPixelAt(x, y))
        ++(std::abs(x - line) <= half ? there : elsewhere);
  CAPTURE(there, elsewhere);
  CHECK((there > 50 && elsewhere == 0));
}

// Claim: a number that is typed over one of the three measures moves the microphone there, and its partner by
// the same way; the other two measures stay; words that are no length change nothing, and the field says the
// truth again; and where no microphone may be, it says where it is instead.
TEST_CASE("window: a typed number", "[grand][window]") {
  Window w;
  const MicSetup usual;
  MicStrip& strip = w.editor.strip(0);
  auto& x = child<juce::Label>(strip, "X: along the strings");
  auto& y = child<juce::Label>(strip, "Y: across");
  auto& z = child<juce::Label>(strip, "Z: up from the soundboard");
  const Vec3 was = usual.stand(0).at.place;
  CHECK(x.getText() == mm_text(was.x - kSteinwayB.strike_m));
  CHECK(y.getText() == mm_text(was.y + 0.075));
  CHECK(z.getText() == mm_text(was.z));

  x.setText("25 cm", juce::sendNotificationSync);
  const Vec3 is = w.grand->mics().stand(0).at.place;
  CHECK(std::abs(is.x - kSteinwayB.strike_m - 0.25) <= 0.0005 + 1e-12);
  CHECK(is.y == was.y);
  CHECK(is.z == was.z);
  CHECK(x.getText() == "250");
  const MicSetup typed = w.grand->mics();
  CHECK(apart(typed.stand(1).at.place - usual.stand(1).at.place, is - was) < 1e-12);

  for (const char* const none : {"far away", "", "1-2"}) {
    CAPTURE(none);
    x.setText(none, juce::sendNotificationSync);
    CHECK(x.getText() == "250");
    CHECK(w.grand->mics() == typed);
  }
  z.setText("350", juce::sendNotificationSync);
  CHECK(w.grand->mics().stand(0).at.place.z == 0.35);
  CHECK(w.grand->mics().stand(1).at.place.z == 0.35);
  CHECK(child<juce::Label>(w.editor.strip(1), "Z: up").getText() == "350");
}

// Claim: the level's bar is the host's parameter, both ways, and so is mute.
TEST_CASE("window: the host's parameters", "[grand][window]") {
  Window w;
  auto& bar = child<juce::Slider>(w.editor.strip(2), "Its level");
  auto& level = param(*w.grand, "mic_b1_level_db");
  CHECK(bar.getValue() == static_cast<double>(plain(level)));
  bar.setValue(-13.0, juce::sendNotificationSync);
  CHECK(plain(level) == -13.0F);
  set_plain(level, 3.0F);
  CHECK(bar.getValue() == 3.0);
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
  const Point there = w.editor.view().axes().to_screen(Side::above, other.stand(0).at.place);
  CHECK(w.editor.view().knob(Side::above, 0).getDistanceFrom(there) < 25.0F);

  w.editor.show_sheet(PianoEditor::Sheet::parameters);
  CHECK_FALSE(w.editor.view().isVisible());
  CHECK(w.editor.keys().isVisible());
  w.editor.show_sheet(PianoEditor::Sheet::arrangement);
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
  looks();
  CHECK(host.times == 0);
  child<juce::TextButton>(w.editor.strip(0), "Solo").setToggleState(true, juce::sendNotificationSync);
  looks();
  CHECK(host.times == 1);
  w.editor.outputs().crossing(2, 4).setToggleState(true, juce::sendNotificationSync);
  looks();
  CHECK(host.times == 2);
  child<juce::TextButton>(w.editor, "paper").setToggleState(true, juce::sendNotificationSync);
  looks();
  CHECK(host.times == 3);
  const auto second = make_grand(w.settings);
  REQUIRE(w.grand->load_state_json(second->state_json()));
  looks();
  CHECK((w.grand->mics() == MicSetup{} && host.times == 3));
  child<juce::ToggleButton>(w.editor.strip(3), "Off").setToggleState(false, juce::sendNotificationSync);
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

// Claim: the window has two looks, one a drawing on blue, one on paper; a switch changes all of it, and the
// project keeps it; a project that knows nothing of looks has the blueprint; and in both looks words and the
// pairs' colors stand out against the ground by 4.5 to 1 or more.
TEST_CASE("window: the two looks", "[grand][window]") {
  Window w;
  const auto ground = [&w] {
    const juce::Image image = w.editor.createComponentSnapshot(w.editor.getLocalBounds(), true, 1.0F);
    const juce::Colour at_the_edge = image.getPixelAt(2, 2);
    // In the drawing, in the table and on the sheet it is the same.
    CHECK(image.getPixelAt(w.editor.view().getX() + 7, w.editor.view().getBottom() - 7) == at_the_edge);
    return at_the_edge;
  };
  const Look blueprint(Style::blueprint), paper(Style::paper);
  const auto ink = [](const Look& look, Ink i) { return look.findColour(static_cast<int>(i)); };
  CHECK(w.grand->style() == Style::blueprint);
  CHECK(ground() == ink(blueprint, Ink::ground));
  child<juce::TextButton>(w.editor, "paper").setToggleState(true, juce::sendNotificationSync);
  CHECK(w.grand->style() == Style::paper);
  CHECK(ground() == ink(paper, Ink::ground));

  const auto second = make_grand(w.settings);
  REQUIRE(second->load_state_json(w.grand->state_json()));
  CHECK(second->style() == Style::paper);
  juce::var state = juce::JSON::parse(w.grand->state_json());
  state.getDynamicObject()->removeProperty("window");
  REQUIRE(w.grand->load_state_json(juce::JSON::toString(state)));
  w.editor.look();
  CHECK(ground() == ink(blueprint, Ink::ground));

  for (const Look* const look : {&blueprint, &paper})
    for (const Ink i : {Ink::line, Ink::text, Ink::soft, Ink::pair_a, Ink::pair_b}) {
      CAPTURE(look == &paper, static_cast<int>(i));
      double a = brightness(ink(*look, i)), b = brightness(ink(*look, Ink::ground));
      if (a < b) std::swap(a, b);
      CHECK((a + 0.05) / (b + 0.05) >= 4.5);
    }
}

// ===========================================================================================================
// The keys
// ===========================================================================================================

/// The bit of a key.
bool is_down(const KeysDown& keys, int note) {
  return (keys.now()[static_cast<std::size_t>(note / 64)] >> (note % 64) & 1U) != 0;
}

// Claim: what a hand plays in the window comes out in its order; a key that was struck while nobody played is
// left out, but its end is not; and if there were more than fit, all keys and the pedal are let go instead.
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
  hear(kOn), hear({0x95, 100, 1}), hear(kPedal);  // on any channel
  CHECK((is_down(keys, 60) && is_down(keys, 100) && !is_down(keys, 61) && keys.pedal()));
  hear(kSoftest);
  CHECK((!is_down(keys, 60) && is_down(keys, 100)));
  hear({0xB0, 123, 0});
  CHECK(keys.now() == KeysDown::Bits{});
  CHECK(keys.pedal());
  keys.clear();
  CHECK_FALSE(keys.pedal());
}

// Claim: a key that a hand strikes in the window sounds, and is shown as down from the block on that has it,
// like one that the host plays; the host's is not sent again; the pedal goes both ways; and with the window
// goes what a hand has down in it. Method: what a click does to the row's state, since a click itself needs a
// display.
TEST_CASE("window: the row of keys", "[grand][window]") {
  Window w;
  w.grand->prepareToPlay(kRate, kBlock);
  juce::AudioBuffer<float> buffer(2, kBlock);
  const auto play = [&](juce::MidiBuffer midi = {}) {
    w.grand->processBlock(buffer, midi);
    w.editor.look();
    return buffer.getMagnitude(0, kBlock);
  };
  for (int b = 0; b < 4; ++b) (void)play();
  juce::MidiKeyboardState& state = w.editor.keys().state();
  const KeysDown& keys = w.grand->keys_down();

  state.noteOn(1, 60, 0.7F);
  CHECK_FALSE(is_down(keys, 60));
  float loudest = play();
  CHECK(is_down(keys, 60));
  CHECK(state.isNoteOn(2, 60));
  for (int b = 0; b < 20; ++b) loudest = std::max(loudest, play());
  CHECK(loudest > 1e-3F);
  state.noteOff(1, 60, 0.0F);
  (void)play();
  CHECK_FALSE(is_down(keys, 60));
  CHECK_FALSE(state.isNoteOn(2, 60));

  juce::MidiBuffer host;
  host.addEvent(juce::MidiMessage::noteOn(3, 64, 0.5F), 7);
  host.addEvent(juce::MidiMessage::controllerEvent(3, 64, 127), 9);
  (void)play(host);
  CHECK(state.isNoteOn(2, 64));
  CHECK_FALSE(state.isNoteOn(1, 64));
  auto& pedal = child<juce::ToggleButton>(w.editor.keys(), "sustain pedal");
  CHECK(pedal.getToggleState());
  pedal.setToggleState(false, juce::sendNotificationSync);
  (void)play();
  CHECK_FALSE(keys.pedal());
  CHECK(is_down(keys, 64));

  // The host's key stays down when the window goes, the hand's pedal doesn't.
  pedal.setToggleState(true, juce::sendNotificationSync);
  (void)play();
  CHECK(keys.pedal());
  w.owned.reset();
  juce::MidiBuffer none;
  w.grand->processBlock(buffer, none);
  CHECK_FALSE(keys.pedal());
  CHECK(is_down(keys, 64));
  // A prepare builds the piano anew, with every key up.
  w.grand->prepareToPlay(kRate, kBlock);
  CHECK(keys.now() == KeysDown::Bits{});
}

// Claim: a click on a key strikes it, sliding goes from key to key, the last one is let go with the button,
// and a key that is held when the window goes is let go. Method: the window on a desktop of paper (Desk).
TEST_CASE("window: a mouse on the keys", "[grand][window]") {
  Window w;
  const Desk desk(w.editor);
  juce::MidiKeyboardComponent* keys = nullptr;
  for (juce::Component* const c : w.editor.keys().getChildren())
    if (auto* const it = dynamic_cast<juce::MidiKeyboardComponent*>(c)) keys = it;
  REQUIRE(keys != nullptr);
  w.grand->prepareToPlay(kRate, kBlock);
  juce::AudioBuffer<float> buffer(2, kBlock);
  const auto down = [&] {
    juce::MidiBuffer none;
    w.grand->processBlock(buffer, none);
    return w.grand->keys_down().now();
  };
  const auto only = [](int note) {
    KeysDown::Bits bits{};
    bits[static_cast<std::size_t>(note / 64)] = std::uint64_t{1} << (note % 64);
    return bits;
  };
  const auto low_on = [&](int note) {
    const juce::Rectangle<float> key = keys->getRectangleForKey(note);
    return Point(key.getCentreX(), key.getBottom() - 4.0F);
  };
  const Point c4 = low_on(60), e4 = low_on(64);
  static_cast<juce::Component*>(keys)->mouseDown(mouse(*keys, c4, c4));
  CHECK(down() == only(60));
  static_cast<juce::Component*>(keys)->mouseDrag(mouse(*keys, e4, c4));
  CHECK(down() == only(64));
  static_cast<juce::Component*>(keys)->mouseUp(mouse(*keys, e4, c4));
  CHECK(down() == KeysDown::Bits{});
  static_cast<juce::Component*>(keys)->mouseDown(mouse(*keys, c4, c4));
  CHECK(down() == only(60));
  w.owned.reset();
  CHECK(down() == KeysDown::Bits{});
}

// ===========================================================================================================
// To look at
// ===========================================================================================================

// Not a test: the window as images, "<BDSM_WINDOW_PNG>-blueprint.png" and so on, and how long its parts take
// to draw. With BDSM_PIANO_LIVE_BOARD and BDSM_PIANO_MIC_FILES in the environment it plays the live board,
// and its microphones are heard; with BDSM_PIANO_BOARD_FILES too it goes on to the full one, to the second
// piano on it, and at last to buffers that are too short. All but that is played as a render, without
// real-time threads; what the window says of short buffers a render never hears.
TEST_CASE("window: as images", "[.window-image]") {
  const char* const prefix = std::getenv("BDSM_WINDOW_PNG");
  REQUIRE(prefix != nullptr);
  Window w;
  w.grand->setNonRealtime(true);
  set_plain(param(*w.grand, "soundboard"), 1.0F);
  w.grand->prepareToPlay(kRate, kBlock);
  MicView& view = w.editor.view();
  juce::AudioBuffer<float> buffer(2, kBlock);
  // So many blocks, the messages in the first one, and after each a look, as the window's timer has them.
  const auto play = [&](std::initializer_list<juce::MidiMessage> messages, int blocks) {
    for (int b = 0; b < blocks; ++b) {
      juce::MidiBuffer midi;
      if (b == 0)
        for (const juce::MidiMessage& m : messages) midi.addEvent(m, 0);
      w.grand->processBlock(buffer, midi);
      w.editor.look();
    }
  };
  const auto down = [](int note, int velocity) {
    return juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(velocity));
  };
  const auto save = [&](const char* name) {
    juce::FileOutputStream out{juce::File(juce::String(prefix) + "-" + name + ".png")};
    REQUIRE(out.openedOk());
    out.setPosition(0), (void)out.truncate();
    REQUIRE(juce::PNGImageFormat().writeImageToStream(picture_of(w.editor, 2.0F), out));
  };
  // What a picture of a part of the window costs, with all that lies under it but nothing beside it.
  const auto time = [&](const char* what, juce::Rectangle<int> area, auto&& first) {
    constexpr int kTimes = 20;
    const double from_ms = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < kTimes; ++i) {
      first();
      (void)w.editor.createComponentSnapshot(area, true, 2.0F);
    }
    std::cout << what << ": " << (juce::Time::getMillisecondCounterHiRes() - from_ms) / kTimes << " ms\n";
  };
  const int half_a_second = static_cast<int>(0.5 * kRate / kBlock);

  // A chord, and all four microphones in sight.
  play({down(33, 90), down(45, 80), down(52, 76), down(57, 80), down(61, 88), down(64, 84)}, half_a_second);
  save("blueprint");
  time("the three views, all anew", view.getBounds(), [&] { view.fit(); });
  time("the strings' glow in the plan",
       view.axes().area(Side::above).getSmallestIntegerContainer() + view.getPosition(), [] {});

  // A hand on its way, with a microphone of the audience's pair.
  const Point from = view.axes().to_screen(Side::above, w.grand->mics().stand(2).at.place);
  view.mouseDown(mouse(view, from, from));
  view.mouseDrag(mouse(view, from + Point(60.0F, -70.0F), from));
  save("hand");
  view.mouseUp(mouse(view, from, from));

  // Near by, without the audience's pair, and with the section through the middle of the board.
  MicSetup close = w.grand->mics();
  for (const int m : {2, 3}) close.stand(m).on = false;
  close.stand(0).at.place = {0.70, 0.45, 0.25};
  w.grand->set_mics(close);
  w.editor.look();
  view.fit();
  save("near");
  w.grand->set_style(Style::paper);
  w.editor.look();
  save("paper");
  w.editor.show_sheet(PianoEditor::Sheet::parameters);
  save("parameters");

  // The strings' sheet in both looks: the chord again, and then the pedal and one more key.
  w.editor.show_sheet(PianoEditor::Sheet::strings);
  play({juce::MidiMessage::allNotesOff(1)}, half_a_second);
  play({down(33, 90), down(45, 80), down(52, 76), down(57, 80), down(61, 88), down(64, 84)}, half_a_second);
  save("strings-paper");
  w.grand->set_style(Style::blueprint);
  play({juce::MidiMessage::controllerEvent(1, 64, 127), down(69, 96)}, half_a_second);
  save("strings");
  time("the strings' sheet", w.editor.getLocalBounds(), [] {});
  time("the map of the partials", w.editor.map().getBounds(), [] {});
  time("one key's bars", w.editor.bars().getBounds(), [] {});

  // The full soundboard, which the timer's look prepares; and the second piano in both looks.
  if (std::getenv("BDSM_PIANO_BOARD_FILES") == nullptr) return;
  const auto chord_on = [&](const char* id, float value, PianoEditor::Sheet sheet) {
    play({juce::MidiMessage::controllerEvent(1, 64, 0), juce::MidiMessage::allNotesOff(1)}, 1);
    set_plain(param(*w.grand, id), value);
    w.grand->watch_threads();
    w.editor.show_sheet(sheet);
    play({down(33, 90), down(45, 80), down(52, 76), down(57, 80), down(61, 88), down(64, 84)}, half_a_second);
  };
  chord_on("soundboard", 2.0F, PianoEditor::Sheet::arrangement);
  save("full");
  w.grand->set_mics(MicSetup{});
  chord_on("piano", 1.0F, PianoEditor::Sheet::arrangement);
  view.fit();
  save("second");
  time("the second piano's three views, all anew", view.getBounds(), [&] { view.fit(); });
  w.grand->set_mics(close.at(w.grand->model()));
  w.grand->set_style(Style::paper);
  w.editor.look();
  view.fit();
  save("second-near-paper");
  chord_on("piano", 1.0F, PianoEditor::Sheet::strings);
  save("second-strings-paper");

  // What the line says of a host's short buffers. The first look forgets the long ones before them.
  w.grand->set_style(Style::blueprint);
  w.grand->setNonRealtime(false);
  w.grand->prepareToPlay(kRate, kBlock);
  w.grand->watch_threads();
  w.editor.show_sheet(PianoEditor::Sheet::arrangement);
  buffer.setSize(2, 16);
  play({down(69, 96)}, half_a_second);
  w.grand->watch_threads();
  play({}, 1);
  save("second-short-buffers");
}

}  // namespace
