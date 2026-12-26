// -- Plugin / MicView: how it is drawn, and what a hand does ------------------------------------------------
// OBJECT:    MicView (mic_view.hpp): the two views' axes, the piano, the microphones, and the mouse.
// INVARIANT: that header's.
// ENFORCED:  test: as mic_view.hpp says.
// SEE:       mic_view.hpp (the two views, and how an arrow is turned).
//
// Everything is drawn anew whenever something has changed: some 200 lines and shapes, which is nothing beside
// what one new table costs. All lengths are meters until to_screen() makes pixels of them.

#include "mic_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <utility>

namespace bdsm::plugin::piano {

namespace {

using engine::MicRig;
using engine::MicStand;
using output::Vec3;
using Side = MicView::Side;

// The piano of the files (mics/case.py), in its own frame [m].
constexpr double kLong = 2.10, kWide = 1.45;            // the board that fills its rectangle
constexpr double kRimLow = -0.12, kRimHigh = 0.20;      // the rim's lower and upper edge
constexpr double kFloor = -0.78;                        // the floor
constexpr double kLidCos = 0.81915, kLidSin = 0.57358;  // the open lid stands at 35 degrees
constexpr double kKeysLong = 0.36, kKeysWide = 1.222;   // the keyboard, before the case

// What a view shows when it is near [m].
constexpr float kShownX = 4.8F;                         // of x, in both
constexpr float kShownZ = 2.70F, kShownY = 4.60F;       // of z in the upper view, of y in the lower one
constexpr float kGap = 8.0F;                            // between the two [px]
constexpr float kMiddleX = 0.9F;                        // the x in the middle, whatever the scale
constexpr float kFixedY = 0.2F, kFixedFromTop = 0.70F;  // this y stays where it is: so far from the top
constexpr float kFloorFromBottom = 9.0F;                // and so does the floor [px]

// The microphones' signs [px].
constexpr float kBody = 10.0F;                       // the microphone's radius
constexpr float kRing = 13.5F;                       // and that of the ring around it
constexpr double kPattern = 34.0;                    // its pattern, where it hears best
constexpr double kNearKnob = 19.0, kFarKnob = 54.0;  // the knob's distance, for an arrow at the eye and flat
constexpr float kKnob = 5.0F;                        // and its radius
constexpr float kReach = 15.0F;                      // how near a hand must be
constexpr double kSame = 0.004;                      // heard where it stands, if not farther off [m]

/// a as a unit vector; down, if it has no length.
Vec3 unit(Vec3 a) noexcept {
  const double size = length(a);
  return size > 0.0 ? (1.0 / size) * a : Vec3{0.0, 0.0, -1.0};
}
/// What of a direction goes towards the eye of a view.
double towards(Side side, Vec3 a) noexcept { return side == Side::audience ? a.y : a.z; }
/// A direction as a view shows it: to the right, and down the screen.
juce::Point<double> flat(Side side, Vec3 a) noexcept { return {a.x, side == Side::audience ? -a.z : a.y}; }
/// The direction that a view shows as (right, down), with so much of it towards the eye.
Vec3 upright(Side side, juce::Point<double> p, double eye) noexcept {
  return side == Side::audience ? Vec3{p.x, eye, -p.y} : Vec3{p.x, p.y, eye};
}
/// A number of steps to one, rounded: 1000 for whole millimeters. A double that a project keeps exactly.
double rounded(double x, double steps) noexcept { return std::round(x * steps) / steps; }
/// All three.
Vec3 rounded(Vec3 a, double steps) noexcept {
  return {rounded(a.x, steps), rounded(a.y, steps), rounded(a.z, steps)};
}

/// v after the turn that takes the unit vector `a` to `b` by the shortest way. If they are opposite, which
/// leaves many such ways, it is half a turn about `about`.
Vec3 turned(Vec3 v, Vec3 a, Vec3 b, Vec3 about) noexcept {
  const double c = dot(a, b);
  if (c < -0.9999) {
    const Vec3 axis = unit(about - dot(about, a) * a);
    return 2.0 * dot(axis, v) * axis - v;
  }
  const Vec3 k = cross(a, b);  // as long as the turn's sine
  return c * v + cross(k, v) + (dot(k, v) / (1.0 + c)) * k;
}

/// `c` with so much of it left, 0 to 1.
juce::Colour faint(juce::uint32 c, float left) { return juce::Colour(c).withMultipliedAlpha(left); }

/// The letters in the signs.
constexpr std::array<const char*, MicRig::kMics> kSigns{"AL", "AR", "BL", "BR"};

}  // namespace

// ===========================================================================================================
// What it is told
// ===========================================================================================================

/// The usual microphones, until it is told of others.
MicView::MicView(std::function<void(const MicSetup&)> changed,
                 std::function<output::Vec3(output::Vec3)> allowed, std::function<void(int)> chosen)
    : changed_(std::move(changed)), allowed_(std::move(allowed)), chosen_(std::move(chosen)) {
  setOpaque(true);
  show_outline({});
}

/// The hand's own changes come back this way too, so it is told only what is new.
void MicView::show(const MicSetup& setup) {
  if (setup == setup_) return;
  setup_ = setup;
  repaint();
}
/// The rectangle's corners in the place of none, so that whoever draws has an outline in every case.
void MicView::show_outline(std::vector<juce::Point<double>> corners) {
  if (corners.size() < 3) corners = {{0.0, 0.0}, {kLong, 0.0}, {kLong, kWide}, {0.0, kWide}};
  if (corners == outline_) return;
  outline_ = std::move(corners);
  repaint();
}
/// Told only what is new, as above.
void MicView::show_heard(int mic, std::optional<Vec3> place) {
  std::optional<Vec3>& last = heard_[static_cast<std::size_t>(mic)];
  if (last == place) return;
  last = place;
  repaint();
}
/// Likewise.
void MicView::show_playing(bool plays) {
  if (std::exchange(plays_, plays) != plays) repaint();
}
/// Likewise.
void MicView::choose(int mic) {
  if (std::exchange(on_top_, mic) != mic) repaint();
}
/// The wheel has every scale between the two.
void MicView::zoom() {
  far_ = far_ > 0.5F ? 0.0F : 1.0F;
  repaint();
}

// ===========================================================================================================
// The axes
// ===========================================================================================================

/// As large as both views' height and width allow.
float MicView::near_scale() const noexcept {
  const float wide = static_cast<float>(getWidth()) / kShownX;
  const float high = (static_cast<float>(getHeight()) - kGap) / (kShownZ + kShownY);
  return std::max(1.0F, std::min(wide, high));
}
/// Half of it at the far end.
float MicView::scale() const noexcept { return near_scale() * std::exp2(-far_); }

/// One above the other, over the whole width.
juce::Rectangle<float> MicView::area(Side side) const noexcept {
  const juce::Rectangle<float> all = getLocalBounds().toFloat();
  const float upper = kShownZ * near_scale();
  return side == Side::audience ? all.withHeight(upper) : all.withTrimmedTop(upper + kGap);
}

/// Each view keeps one of its places fixed under every scale: the floor, and the front of the strings.
juce::Point<float> MicView::to_screen(Side side, Vec3 at) const noexcept {
  const juce::Rectangle<float> in = area(side);
  const float s = scale();
  const float x = in.getCentreX() + (static_cast<float>(at.x) - kMiddleX) * s;
  if (side == Side::audience)
    return {x, in.getBottom() - kFloorFromBottom - static_cast<float>(at.z - kFloor) * s};
  return {x, in.getY() + kFixedFromTop * near_scale() + (static_cast<float>(at.y) - kFixedY) * s};
}

/// The same, solved for the place.
Vec3 MicView::from_screen(Side side, juce::Point<float> p, Vec3 like) const noexcept {
  const juce::Rectangle<float> in = area(side);
  const float s = scale();
  like.x = static_cast<double>(kMiddleX + (p.x - in.getCentreX()) / s);
  if (side == Side::audience)
    like.z = kFloor + static_cast<double>((in.getBottom() - kFloorFromBottom - p.y) / s);
  else
    like.y = static_cast<double>(kFixedY + (p.y - in.getY() - kFixedFromTop * near_scale()) / s);
  return like;
}

/// Beside the microphone if the arrow points at the eye, and the farther out the flatter it lies.
juce::Point<float> MicView::knob(Side side, int mic) const noexcept {
  const output::MicSetting& s = setup_.stand(mic).at;
  const juce::Point<double> way = flat(side, unit(s.aim));
  const double size = std::hypot(way.x, way.y);
  const juce::Point<double> on = size > 1e-6 ? way / size : juce::Point<double>{1.0, 0.0};
  const double far = kNearKnob + (kFarKnob - kNearKnob) * std::min(size, 1.0);
  return to_screen(side, s.place) + (on * far).toFloat();
}

/// By their names: what a maker's cardioid does at 1 kHz.
double MicView::pressure_of(const output::MicSetting& s) noexcept {
  switch (s.kind) {
    case output::MicKind::ideal:
      return s.pressure;
    case output::MicKind::small_omni:
    case output::MicKind::large_omni:
      return 1.0;
    case output::MicKind::wide_cardioid:
      return 0.7;
    case output::MicKind::small_cardioid:
    case output::MicKind::large_cardioid:
      return 0.5;
    case output::MicKind::moving_coil:
      return 0.53;
    case output::MicKind::large_figure_8:
    case output::MicKind::ribbon:
      return 0.0;
  }
  return 1.0;
}

// ===========================================================================================================
// The hand
// ===========================================================================================================

/// First the chosen one, which lies on top: its knob, then itself; then whichever is nearest.
std::optional<MicView::Grip> MicView::at(juce::Point<float> p) const {
  const Side side = p.y < area(Side::above).getY() ? Side::audience : Side::above;
  const auto grip = [&](int mic, bool turns, juce::Point<float> there) {
    return Grip{mic, side, turns, setup_, p - there};
  };
  const auto place = [&](int mic) { return to_screen(side, setup_.stand(mic).at.place); };
  // An arrow that points at the eye has its knob close to the microphone: there the nearer of the two counts.
  const float to_knob = p.getDistanceFrom(knob(side, on_top_)), to_it = p.getDistanceFrom(place(on_top_));
  if (to_knob < kReach && to_knob < to_it) return grip(on_top_, true, knob(side, on_top_));
  if (to_it < kReach) return grip(on_top_, false, place(on_top_));
  int nearest = -1;
  float least = kReach;
  for (int m = 0; m < MicRig::kMics; ++m)
    if (const float far = p.getDistanceFrom(place(m)); far < least) least = far, nearest = m;
  if (nearest < 0) return {};
  return grip(nearest, false, place(nearest));
}

/// The nearest allowed place has any number of digits: a micrometer is enough of them.
Vec3 MicView::settle(Vec3 place) const {
  const Vec3 wish = rounded(place, 1000.0), there = allowed_(wish);
  return there == wish ? wish : rounded(there, 1.0e6);
}

/// Always from how they stood when the hand came, so that a way there and back changes nothing.
MicSetup MicView::follow(const Grip& grip, juce::Point<float> p) const {
  MicSetup to = grip.from;
  const output::MicSetting& it = grip.from.stand(grip.mic).at;
  p = area(grip.side).reduced(4.0F).getConstrainedPoint(p) - grip.off;

  if (!grip.turns) {
    const Vec3 way = settle(from_screen(grip.side, p, it.place)) - it.place;
    to.both(grip.mic, [&](MicStand& s, int m) {
      s.at.place = m == grip.mic ? it.place + way : s.at.place + way;
      s.at.place = settle(s.at.place);
    });
    return to;
  }

  // The hand has the arrow's tip. How far out it is says how flat the arrow lies; whether it points towards
  // the eye or away from it stays as it was, and one that has lain flat goes away from it: into the piano.
  const juce::Point<double> hand = (p - to_screen(grip.side, it.place)).toDouble();
  const double far = std::hypot(hand.x, hand.y);
  if (far < 1e-6) return to;
  const double out = std::clamp((far - kNearKnob) / (kFarKnob - kNearKnob), 0.0, 1.0);
  const Vec3 was = unit(it.aim);
  const double eye = std::sqrt(1.0 - out * out) * (towards(grip.side, was) > 1e-9 ? 1.0 : -1.0);
  const Vec3 is = unit(upright(grip.side, hand * (out / far), eye));
  const Vec3 across = grip.side == Side::audience ? Vec3{0.0, 1.0, 0.0} : Vec3{0.0, 0.0, 1.0};
  to.both(grip.mic, [&](MicStand& s, int m) {
    s.at.aim = rounded(m == grip.mic ? is : unit(turned(unit(s.at.aim), was, is, across)), 1.0e4);
  });
  return to;
}

/// Whoever is taken is chosen.
void MicView::mouseDown(const juce::MouseEvent& e) {
  grip_ = at(e.position);
  if (!grip_) return;
  choose(grip_->mic);
  chosen_(grip_->mic);
}
/// What comes of it is told at every step: the sound follows the hand.
void MicView::mouseDrag(const juce::MouseEvent& e) {
  if (!grip_) return;
  const MicSetup to = follow(*grip_, e.position);
  if (to == setup_) return;
  show(to);
  changed_(to);
}
/// It stays where it is.
void MicView::mouseUp(const juce::MouseEvent&) { grip_.reset(); }
/// By the pointer's shape.
void MicView::mouseMove(const juce::MouseEvent& e) {
  setMouseCursor(at(e.position) ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}
/// Not under a hand that has something: the places would run away from it.
void MicView::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) {
  if (grip_) return;
  far_ = std::clamp(far_ - 0.8F * wheel.deltaY, 0.0F, 1.0F);
  repaint();
}

// ===========================================================================================================
// The picture
// ===========================================================================================================

/// The piano first, then the microphones, the chosen one last.
void MicView::paint(juce::Graphics& g) {
  g.fillAll(juce::Colour(color::kGround));
  for (const Side side : {Side::audience, Side::above}) {
    const juce::Graphics::ScopedSaveState only_here(g);
    const juce::Rectangle<float> in = area(side);
    juce::Path frame;
    frame.addRoundedRectangle(in, 5.0F);
    g.reduceClipRegion(frame);
    g.setColour(juce::Colour(color::kPanel));
    g.fillRect(in);
    paint_piano(g, side);
    for (int m = 0; m < MicRig::kMics; ++m)
      if (m != on_top_) paint_mic(g, side, m);
    paint_mic(g, side, on_top_);
    g.setColour(juce::Colour(color::kSoft));
    g.setFont(juce::FontOptions(12.0F));
    g.drawText(side == Side::audience ? "From the audience" : "From above", in.reduced(10.0F, 6.0F),
               juce::Justification::topLeft);
  }
  paint_words(g);
}

/// A closed line through all of them. Path::isEmpty() cannot say which corner is the first: JUCE calls a
/// path empty until it has a line.
juce::Path MicView::drawn(Side side, const std::function<Vec3(juce::Point<double>)>& place) const {
  juce::Path line;
  bool first = true;
  for (const juce::Point<double>& corner : outline_) {
    const juce::Point<float> at = to_screen(side, place(corner));
    if (std::exchange(first, false))
      line.startNewSubPath(at);
    else
      line.lineTo(at);
  }
  line.closeSubPath();
  return line;
}

/// The board's outline and the lid's, and boxes between two places, in the colors of the window. What the
/// sound was computed for has firm edges.
void MicView::paint_piano(juce::Graphics& g, Side side) const {
  const bool front = side == Side::audience;
  double length = 0.0, wide = 0.0;  // the rectangle around the board
  for (const juce::Point<double>& p : outline_) length = std::max(length, p.x), wide = std::max(wide, p.y);
  // The rectangle from (x0, u0) to (x1, u1), where u is the view's other axis: z in one, y in the other.
  const auto box = [&](double x0, double u0, double x1, double u1) {
    return juce::Rectangle<float>(to_screen(side, front ? Vec3{x0, 0.0, u0} : Vec3{x0, u0, 0.0}),
                                  to_screen(side, front ? Vec3{x1, 0.0, u1} : Vec3{x1, u1, 0.0}));
  };
  const auto fill = [&](const juce::Rectangle<float>& r, juce::Colour inside, juce::Colour edge, float line) {
    g.setColour(inside);
    g.fillRect(r);
    g.setColour(edge);
    g.drawRect(r, line);
  };
  const juce::Colour edge(color::kPiano), soft(color::kLine), clear(0x00000000);
  const juce::Colour lacquer(0xff303339), ivory = juce::Colour(color::kText).withAlpha(0.75F);
  const juce::Colour lid = edge.withAlpha(0.16F);
  const auto fill_path = [&](const juce::Path& path, juce::Colour inside, juce::Colour line, float thick) {
    g.setColour(inside);
    g.fillPath(path);
    g.setColour(line);
    g.strokePath(path, juce::PathStrokeType(thick));
  };
  const auto opened = [](juce::Point<double> p) {  // the lid's corner over a corner of the board
    return Vec3{p.x, kLidCos * p.y, kRimHigh + kLidSin * p.y};
  };
  g.setFont(juce::FontOptions(11.0F));

  if (front) {
    const juce::Rectangle<float> in = area(side);
    const float floor = to_screen(side, {0.0, 0.0, kFloor}).y;
    g.setColour(juce::Colour(color::kGround));
    g.fillRect(in.withTop(floor));
    g.setColour(soft);
    g.drawHorizontalLine(juce::roundToInt(floor), in.getX(), in.getRight());
    for (const double x : {0.10, length - 0.24})  // legs
      fill(box(x, kRimLow, x + 0.10, kFloor), lacquer, soft, 1.0F);
    const juce::Path raised = drawn(side, opened);
    fill_path(raised, lid, edge.withAlpha(0.7F), 1.0F);
    // The stick that holds the lid, a third of the way to the tail: up to the lid's free edge, or behind it.
    g.setColour(edge.withAlpha(0.5F));
    const juce::Point<float> foot = to_screen(side, {0.30 * length, 0.0, kRimHigh});
    const juce::Point<float> above = to_screen(side, {0.35 * length, 0.0, kRimHigh + wide});
    g.drawLine(raised.getClippedLine(juce::Line<float>(foot.translated(0.0F, -1.0F), above), false), 1.5F);
    fill(box(-kKeysLong, 0.02, 0.0, kRimLow), lacquer, soft, 1.0F);
    fill(box(0.0, kRimHigh, length, kRimLow), lacquer, edge, 1.5F);
    return;
  }

  const double keys = 0.5 * (wide - kKeysWide);  // the first key's edge
  const juce::Path rim = drawn(side, [](juce::Point<double> p) { return Vec3{p.x, p.y, 0.0}; });
  fill_path(rim, lacquer, clear, 1.0F);
  {
    // Strings: long ones in the bass, at the top, shorter and shorter to the treble, and none over the rim.
    const juce::Graphics::ScopedSaveState only_inside(g);
    g.reduceClipRegion(rim);
    g.setColour(soft);
    for (int i = 0; i < 26; ++i) {
      const double part = (i + 0.5) / 26.0, y = wide * (0.06 + 0.88 * part);
      const double end = length * (0.105 + 0.81 * std::pow(1.0 - part, 1.35));
      g.drawLine(juce::Line<float>(to_screen(side, {0.05 * length, y, 0.0}), to_screen(side, {end, y, 0.0})),
                 0.8F);
    }
  }
  fill_path(drawn(side, opened), lid, edge.withAlpha(0.45F), 1.0F);
  fill_path(rim, clear, edge, 1.5F);
  fill(box(-kKeysLong, 0.0, 0.0, wide), lacquer, soft, 1.0F);
  fill(box(-0.21, keys, -0.06, keys + kKeysWide), ivory, clear, 0.0F);
  g.setColour(juce::Colour(color::kGround).withAlpha(0.6F));
  for (int octave = 1; octave < 8; ++octave) {
    const double y = keys + kKeysWide * octave / 7.43;  // 52 white keys, seven to an octave
    g.drawLine(juce::Line<float>(to_screen(side, {-0.21, y, 0.0}), to_screen(side, {-0.06, y, 0.0})), 0.8F);
  }
  g.setColour(soft);
  g.drawRoundedRectangle(box(-0.98, 0.42, -0.62, 1.03), 4.0F, 1.0F);  // the bench

  // One meter, and where the people are.
  const juce::Rectangle<float> in = area(side);
  const float s = scale();
  const juce::Point<float> to(in.getRight() - 12.0F, in.getBottom() - 12.0F);
  g.setColour(juce::Colour(color::kSoft));
  g.drawLine(to.x - s, to.y, to.x, to.y, 1.5F);
  for (const float x : {to.x - s, to.x}) g.drawLine(x, to.y - 4.0F, x, to.y + 4.0F, 1.5F);
  g.drawText("1 m", juce::Rectangle<float>(to.x - s, to.y - 18.0F, s, 14.0F), juce::Justification::centred);
  g.drawText("audience", in.withTrimmedBottom(6.0F), juce::Justification::centredBottom);
  g.drawText("player", juce::Rectangle<float>(60.0F, 14.0F).withCentre(to_screen(side, {-0.80, 1.14, 0.0})),
             juce::Justification::centred);
}

/// The pattern, the ring, the arrow, the sign, in this order from below to the top.
void MicView::paint_mic(juce::Graphics& g, Side side, int mic) const {
  const MicStand& stand = setup_.stand(mic);
  const juce::uint32 pair = color::kPair[static_cast<std::size_t>(mic / 2)];
  const juce::Point<float> at = to_screen(side, stand.at.place);
  const Vec3 aim = unit(stand.at.aim);
  const float left = (plays_ ? 1.0F : 0.5F) * (stand.on ? 1.0F : 0.55F);
  const bool chosen = mic == on_top_;

  // What a microphone hears of a direction is p + (1 - p) times the cosine of its angle to the aim. In the
  // view lies the cut through that body.
  const double p = pressure_of(stand.at);
  juce::Path heard;
  constexpr int kCorners = 72;
  for (int i = 0; i < kCorners; ++i) {
    const double angle = 2.0 * std::numbers::pi * i / kCorners;
    const juce::Point<double> way(std::cos(angle), std::sin(angle));
    const double much = std::abs(p + (1.0 - p) * dot(upright(side, way, 0.0), aim));
    const juce::Point<float> there = at + (way * (kPattern * much)).toFloat();
    if (i == 0)
      heard.startNewSubPath(there);
    else
      heard.lineTo(there);
  }
  heard.closeSubPath();
  g.setColour(faint(pair, 0.13F * left));
  g.fillPath(heard);
  g.setColour(faint(pair, 0.40F * left));
  g.strokePath(heard, juce::PathStrokeType(1.0F));

  // The ring is where the sound is already, with a line to where it is going.
  if (const std::optional<Vec3>& now = heard_[static_cast<std::size_t>(mic)]; now && stand.on && plays_) {
    const bool there = length(*now - stand.at.place) < kSame;
    const juce::Point<float> ring = there ? at : to_screen(side, *now);
    g.setColour(faint(pair, there ? 0.9F : 0.6F));
    if (!there) g.drawLine(juce::Line<float>(ring, at), 1.0F);
    g.drawEllipse(juce::Rectangle<float>(2.0F * kRing, 2.0F * kRing).withCentre(ring), 1.5F);
  }

  const juce::Point<float> tip = knob(side, mic);
  g.setColour(faint(pair, chosen ? left : 0.6F * left));
  g.drawLine(juce::Line<float>(at, tip), chosen ? 2.0F : 1.5F);
  if (chosen) {
    const auto dot = juce::Rectangle<float>(2.0F * kKnob, 2.0F * kKnob).withCentre(tip);
    g.setColour(juce::Colour(color::kPanel));
    g.fillEllipse(dot);
    g.setColour(faint(pair, left));
    g.drawEllipse(dot, 2.0F);
  }

  const auto body = juce::Rectangle<float>(2.0F * kBody, 2.0F * kBody).withCentre(at);
  g.setColour(stand.on ? juce::Colour(pair).interpolatedWith(juce::Colour(color::kPanel), 1.0F - left)
                       : juce::Colour(color::kPanel));
  g.fillEllipse(body);
  g.setColour(chosen ? juce::Colour(color::kText) : faint(pair, left));
  g.drawEllipse(body, chosen ? 2.0F : 1.0F);
  g.setColour(stand.on ? juce::Colour(color::kGround) : faint(pair, left));
  g.setFont(juce::FontOptions(11.0F, juce::Font::bold));
  g.drawText(kSigns[static_cast<std::size_t>(mic)], body, juce::Justification::centred, false);
}

/// In the lower view's upper right corner, where no microphone needs to stand.
void MicView::paint_words(juce::Graphics& g) const {
  const Vec3 at = setup_.stand(on_top_).at.place;
  const auto meters = [](double x) { return juce::String(x, 2) + " m"; };
  juce::String words(kMicTitles[static_cast<std::size_t>(on_top_)]);
  words << ": " << meters(at.x) << " along the strings, " << meters(at.y) << " across, "
        << meters(std::abs(at.z)) << (at.z < 0.0 ? " under" : " over") << " the board";
  g.setColour(juce::Colour(color::kText));
  g.setFont(juce::FontOptions(12.0F));
  g.drawText(words, area(Side::above).reduced(10.0F, 6.0F).withTrimmedLeft(90.0F),
             juce::Justification::topRight);
}

}  // namespace bdsm::plugin::piano
