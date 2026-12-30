// -- Plugin / MicView: how the microphones are drawn, and what a hand does ----------------------------------
// OBJECT:    MicView (mic_view.hpp): the scale, the hand, the three layers of the picture, and in the upper
//            one the microphones with their ties and measures.
// INVARIANT: that header's.
// ENFORCED:  test: as mic_view.hpp says.
// SEE:       mic_view.hpp (how an arrow is turned, and when the scale changes); piano_lines.hpp (the axes).
//
// A layer is drawn anew when something in it has changed. All lengths are meters until Axes makes pixels of
// them.

#include "mic_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>

#include "look.hpp"
#include "pattern.hpp"
#include "piano_drawing.hpp"
#include "sheet.hpp"

namespace bdsm::plugin::piano {

namespace {

using engine::MicRig;
using engine::MicStand;
using output::Vec3;
using Where = juce::Justification;

// The microphones' signs [px].
constexpr float kBody = 10.0F;                       // the microphone's radius
constexpr float kRing = 13.5F;                       // and that of the ring around it
constexpr double kPattern = 34.0;                    // its pattern, where it hears best
constexpr double kNearKnob = 19.0, kFarKnob = 54.0;  // the knob's distance, for an arrow at the eye and flat
constexpr float kKnob = 4.5F;                        // and its radius
constexpr float kReach = 15.0F;                      // how near a hand must be
constexpr double kSame = 0.004;                      // heard where it stands, if not farther off [m]
constexpr float kInside = 14.0F;                     // in sight: so far inside of a view

// A string that sounds: a line, as wide as this for the softest and the loudest one, and under it a wider and
// fainter one for the glow [px].
constexpr float kSoft = 0.8F, kLoud = 1.6F, kGlow = 4.0F;

/// a as a unit vector; down, if it has no length.
Vec3 unit(Vec3 a) noexcept {
  const double size = length(a);
  return size > 0.0 ? (1.0 / size) * a : Vec3{0.0, 0.0, -1.0};
}

/// The unit vector from a view's picture to the eye that sees it. The player sees the section, and looks
/// along the strings.
Vec3 to_eye(Side side) noexcept {
  if (side == Side::audience) return {0.0, 1.0, 0.0};
  return side == Side::above ? Vec3{0.0, 0.0, 1.0} : Vec3{-1.0, 0.0, 0.0};
}
/// A direction as a view shows it: to the right, and down the screen.
juce::Point<double> flat(Side side, Vec3 a) noexcept {
  if (side == Side::section) return {a.y, -a.z};
  return {a.x, side == Side::audience ? -a.z : a.y};
}
/// The direction that a view shows as (right, down), with so much of it towards the eye.
Vec3 upright(Side side, juce::Point<double> p, double eye) noexcept {
  if (side == Side::section) return {-eye, p.x, -p.y};
  return side == Side::audience ? Vec3{p.x, eye, -p.y} : Vec3{p.x, p.y, eye};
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

/// Squares of 100 mm behind a view, or of 500 mm where those would be too small.
void paint_squares(const Pen& pen, const Axes& axes, Side side) {
  const juce::Rectangle<float> in = axes.area(side);
  const double step = axes.scale() > 80.0F ? 0.1 : 0.5;
  const Vec3 low = axes.from_screen(side, in.getBottomLeft(), {}),
             high = axes.from_screen(side, in.getTopRight(), {});
  // The multiples of the step between two values.
  const auto each = [step](double a, double b, auto&& f) {
    if (a > b) std::swap(a, b);
    for (int i = static_cast<int>(std::ceil(a / step)); i * step <= b; ++i) f(i * step);
  };
  const juce::Colour c = pen[Ink::grid];
  const bool section = side == Side::section, above = side == Side::above;
  each(section ? low.y : low.x, section ? high.y : high.x, [&](double at) {
    const float x = axes.to_screen(side, {at, at, 0.0}).x;
    pen.line({x, in.getY()}, {x, in.getBottom()}, c);
  });
  each(above ? low.y : low.z, above ? high.y : high.z, [&](double at) {
    const float y = axes.to_screen(side, {0.0, at, at}).y;
    pen.line({in.getX(), y}, {in.getRight(), y}, c);
  });
}

}  // namespace

// ===========================================================================================================
// What it is told
// ===========================================================================================================

/// The usual microphones around a plain box, until it is told of others.
MicView::MicView(std::function<void(const MicSetup&)> changed, Allowed allowed,
                 std::function<void(int)> chosen)
    : changed_(std::move(changed)), allowed_(std::move(allowed)), chosen_(std::move(chosen)) {
  for (Layer* const layer : {&still_, &glow_, &signs_}) addAndMakeVisible(*layer);
  still_.setOpaque(true);
  still_.setBufferedToImage(true);
}
/// The mouse is the view's own.
MicView::Layer::Layer(const MicView& of, Draw draw) : view_(of), draw_(draw) {
  setInterceptsMouseClicks(false, false);
}

/// The hand's own changes come back this way too, so it is told only what is new.
void MicView::show(const MicSetup& setup) {
  if (setup == setup_) return;
  const double was = cut();
  setup_ = setup;
  if (!grip_ && !in_sight(axes_)) scale_to(std::max(far_, fitting()));
  if (cut() != was) still_.repaint();
  signs_.repaint();
}
/// Told only what is new, as above: the lines take a while to find.
bool MicView::show_board(PianoLines::Corners outline, const engine::PianoPlan& plan) {
  if (outline == outline_ && plan == piano_.plan()) return false;
  const float more = far_ - fitting();
  piano_ = PianoLines(outline, plan);
  outline_ = std::move(outline);
  scale_to(fitting() + more);
  return true;
}
/// Likewise.
void MicView::show_heard(int mic, std::optional<Vec3> place) {
  std::optional<Vec3>& last = heard_[static_cast<std::size_t>(mic)];
  if (last == place) return;
  last = place;
  signs_.repaint();
}
/// Likewise.
void MicView::show_playing(bool plays) {
  if (std::exchange(plays_, plays) != plays) signs_.repaint();
}
/// Likewise. What nobody could tell from what is there already is nothing new either: so a piano that rests
/// is never drawn again.
void MicView::show_strings(const KeyLevels& bright) {
  constexpr float kSteps = 48.0F;
  KeyLevels now{};
  std::transform(bright.begin(), bright.end(), now.begin(),
                 [](float b) { return std::round(kSteps * std::clamp(b, 0.0F, 1.0F)) / kSteps; });
  if (std::exchange(bright_, now) == now) return;
  glow_.repaint(axes_.area(Side::above).getSmallestIntegerContainer());
}
/// Likewise. The section goes through this one now, and says so.
void MicView::choose(int mic) {
  if (std::exchange(on_top_, mic) == mic) return;
  still_.repaint();
  signs_.repaint();
}

// ===========================================================================================================
// The scale
// ===========================================================================================================

/// Far enough inside that all of the sign is there.
bool MicView::in_sight(const Axes& axes) const noexcept {
  for (const MicStand& s : setup_.rig.stand)
    for (const Side side : kSides)
      if (s.on && !axes.area(side).reduced(kInside).contains(axes.to_screen(side, s.at.place))) return false;
  return true;
}
/// By trying, a sixteenth of an octave at a time. If the smallest scale isn't enough, that one.
float MicView::fitting() const noexcept {
  const juce::Rectangle<float> all = getLocalBounds().toFloat();
  for (float far = 0.0F; far < Axes::kFarthest; far += 0.0625F)
    if (in_sight(Axes(all, far, piano_.along(), piano_.across()))) return far;
  return Axes::kFarthest;
}
/// Within its limits.
void MicView::scale_to(float far) {
  far_ = std::clamp(far, 0.0F, Axes::kFarthest);
  axes_ = Axes(getLocalBounds().toFloat(), far_, piano_.along(), piano_.across());
  all_anew();
}

/// Nearer too, if there is nothing far off any more.
void MicView::fit() { scale_to(fitting()); }
/// The wheel has every scale between the two.
void MicView::zoom() {
  const float near = fitting();
  scale_to(far_ > near + 0.5F ? near : near + 1.0F);
}
/// It begins with everything in sight. The layers have the view's own places.
void MicView::resized() {
  for (Layer* const layer : {&still_, &glow_, &signs_}) layer->setBounds(getLocalBounds());
  fit();
}
/// Not under a hand that has something: the places would run away from it.
void MicView::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) {
  if (!grip_) scale_to(far_ - 0.8F * wheel.deltaY);
}

// ===========================================================================================================
// The hand
// ===========================================================================================================

/// The nearest point of the view at which a sign has room.
std::optional<MicView::Point> MicView::sign(Side side, int mic) const noexcept {
  const juce::Rectangle<float> in = axes_.area(side);
  const Point there = axes_.to_screen(side, at(mic).place);
  if (in.reduced(kBody).contains(there)) return there;
  if (!setup_.stand(mic).on) return {};
  return in.reduced(kInside + 4.0F).getConstrainedPoint(there);
}

/// Beside the microphone if the arrow points at the eye, and the farther out the flatter it lies.
juce::Point<float> MicView::knob(Side side, int mic) const noexcept {
  const juce::Point<double> way = flat(side, unit(at(mic).aim));
  const double size = std::hypot(way.x, way.y);
  const juce::Point<double> on = size > 1e-6 ? way / size : juce::Point<double>{1.0, 0.0};
  const double far = kNearKnob + (kFarKnob - kNearKnob) * std::min(size, 1.0);
  return axes_.to_screen(side, at(mic).place) + (on * far).toFloat();
}

/// First the chosen one, which lies on top: its knob, then itself; then whichever is nearest.
std::optional<MicView::Grip> MicView::grip_at(Point p) const {
  const std::optional<Side> side = axes_.side_at(p);
  if (!side) return {};
  const auto grip = [&](int mic, bool turns) {
    return Grip{mic, *side, turns, setup_,
                p - (turns ? knob(*side, mic) : axes_.to_screen(*side, at(mic).place))};
  };
  const auto to_sign = [&](int mic) {
    const std::optional<Point> there = sign(*side, mic);
    return there ? p.getDistanceFrom(*there) : 2.0F * kReach;
  };
  // An arrow that points at the eye has its knob close to the microphone: there the nearer of the two counts.
  const float to_knob = p.getDistanceFrom(knob(*side, on_top_)), to_it = to_sign(on_top_);
  if (to_knob < kReach && to_knob < to_it) return grip(on_top_, true);
  if (to_it < kReach) return grip(on_top_, false);
  int nearest = -1;
  float least = kReach;
  for (int m = 0; m < MicRig::kMics; ++m)
    if (const float far = to_sign(m); far < least) least = far, nearest = m;
  if (nearest < 0) return {};
  return grip(nearest, false);
}

/// Always from how they stood when the hand came, so that a way there and back changes nothing.
MicSetup MicView::follow(const Grip& grip, Point p) const {
  const output::MicSetting& it = grip.from.stand(grip.mic).at;
  p = axes_.area(grip.side).reduced(4.0F).getConstrainedPoint(p) - grip.off;
  if (!grip.turns) return moved_to(grip.from, grip.mic, axes_.from_screen(grip.side, p, it.place), allowed_);

  // The hand has the arrow's tip. How far out it is says how flat the arrow lies; whether it points towards
  // the eye or away from it stays as it was, and one that has lain flat goes away from it: into the piano.
  MicSetup to = grip.from;
  const juce::Point<double> hand = (p - axes_.to_screen(grip.side, it.place)).toDouble();
  const double far = std::hypot(hand.x, hand.y);
  if (far < 1e-6) return to;
  const double out = std::clamp((far - kNearKnob) / (kFarKnob - kNearKnob), 0.0, 1.0);
  const Vec3 was = unit(it.aim), eye = to_eye(grip.side);
  const double toward = std::sqrt(1.0 - out * out) * (dot(was, eye) > 1e-9 ? 1.0 : -1.0);
  const Vec3 is = unit(upright(grip.side, hand * (out / far), toward));
  to.both(grip.mic, [&](MicStand& s, int m) {
    s.at.aim = rounded(m == grip.mic ? is : unit(turned(unit(s.at.aim), was, is, eye)), 1.0e4);
  });
  return to;
}

/// Whoever is taken is chosen.
void MicView::mouseDown(const juce::MouseEvent& e) {
  grip_ = grip_at(e.position);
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
  setMouseCursor(grip_at(e.position) ? juce::MouseCursor::DraggingHandCursor
                                     : juce::MouseCursor::NormalCursor);
}

// ===========================================================================================================
// The picture
// ===========================================================================================================

/// With the inks that the window has now.
void MicView::Layer::paint(juce::Graphics& g) { (view_.*draw_)(Pen(g, *this)); }
/// The kept picture too.
void MicView::all_anew() {
  for (Layer* const layer : {&still_, &glow_, &signs_}) layer->repaint();
}

/// The views, and in the quarter that is left the parts' names and the key to the lines.
void MicView::paint_piano(const Pen& pen) const {
  juce::Graphics& g = pen.graphics();
  g.fillAll(pen[Ink::ground]);
  for (const Side side : kSides) {
    const juce::Graphics::ScopedSaveState only_here(g);
    g.reduceClipRegion(axes_.area(side).getSmallestIntegerContainer());
    paint_view(pen, side);
  }
  const juce::Rectangle<float> free = axes_.free();
  const float key = free.getBottom() - (piano_.drawing() != nullptr ? kPartsHigh + 1.0F : 0.0F) - 32.0F;
  if (piano_.drawing() != nullptr) {
    paint_parts(pen, free.getBottomRight() - Point(kPartsWide + 1.0F, kPartsHigh + 1.0F), *piano_.drawing());
    paint_part_numbers(pen, axes_, piano_, key);
  }
  paint_key(pen, {free.getRight() - kPartsWide - 1.0F, key, kPartsWide, 24.0F}, axes_);
}

/// From the treble down, since the bass strings cross over the others. When a chord is played nearly every
/// string of the piano answers a little; so that the chord stands out, the ink goes by the square of how
/// bright a string is. A piano that has no drawing has no strings to show either.
void MicView::paint_glow(const Pen& pen) const {
  if (piano_.drawing() == nullptr) return;
  const std::span<const DrawnString> strings = piano_.drawing()->strings;
  juce::Graphics& g = pen.graphics();
  g.reduceClipRegion(axes_.area(Side::above).getSmallestIntegerContainer());
  const auto on = [&](DrawnPoint p) { return axes_.to_screen(Side::above, {0.001 * p.x, 0.001 * p.y, 0.0}); };
  const juce::Colour sound = pen[Ink::sound];
  for (std::size_t k = std::min(strings.size(), bright_.size()); k-- > 0;) {
    if (bright_[k] <= 0.0F) continue;
    const Point from = on(strings[k].agraffe), to = on(strings[k].bridge);
    const float ink = bright_[k] * bright_[k];
    pen.line(from, to, sound.withMultipliedAlpha(0.3F * ink * ink), kGlow);
    pen.line(from, to, sound.withMultipliedAlpha(ink), kSoft + (kLoud - kSoft) * ink);
  }
}

/// First what belongs to the chosen microphone and crosses from view to view, then the microphones, the
/// chosen one last.
void MicView::paint_signs(const Pen& pen) const {
  juce::Graphics& g = pen.graphics();
  paint_measures(pen);
  for (const Side side : kSides) {
    const juce::Graphics::ScopedSaveState only_here(g);
    g.reduceClipRegion(axes_.area(side).getSmallestIntegerContainer());
    for (int m = 0; m < MicRig::kMics; ++m)
      if (m != on_top_) paint_mic(pen, side, m);
    paint_mic(pen, side, on_top_);
  }
}

/// Its name stands at its upper left.
void MicView::paint_view(const Pen& pen, Side side) const {
  paint_squares(pen, axes_, side);
  piano_.paint(pen, axes_, side, cut());
  juce::String name = side == Side::audience ? "ELEVATION" : "PLAN";
  juce::String words = side == Side::audience ? "from the audience" : "from above";
  if (side == Side::section) {
    name = juce::String::fromUTF8(
        "SECTION A\xe2\x80\x93"
        "A");
    words =
        "through " + juce::String(kMicSigns[static_cast<std::size_t>(on_top_)]) + ", from the player's side";
  }
  const juce::Rectangle<float> line = axes_.area(side).withHeight(20.0F).withTrimmedLeft(4.0F);
  const float wide = Pen::width(name, 15.0F, Weight::bold);
  pen.words(name, line.withWidth(wide + 4.0F), Where::centredLeft, pen[Ink::text], 15.0F, Weight::bold);
  pen.words(words, line.withTrimmedLeft(wide + 9.0F), Where::centredLeft, pen[Ink::soft], 12.0F);
  if (side != Side::above) return;
  // Where the audience sits: at the end of the name's line, since the measures have the lower edge.
  const Point tip(line.getRight() - 58.0F, line.getY() + 17.0F);
  pen.line(tip - Point(0.0F, 14.0F), tip, pen[Ink::soft]);
  pen.arrow(tip, {0.0F, 1.0F}, pen[Ink::soft]);
  pen.words("audience", line.withLeft(tip.x + 8.0F), Where::centredLeft, pen[Ink::soft], 12.0F);
}

/// X stands under the case, Y to the right of it, Z beside the microphone in the section. A measure of a
/// microphone that isn't in sight would point into nowhere, so there is none.
void MicView::paint_measures(const Pen& pen) const {
  const Vec3 place = at(on_top_).place, is = measured(place, piano_.plan());
  const juce::Colour c = pen[pair_ink(on_top_)].withMultipliedAlpha(plays_ ? 1.0F : 0.6F);
  const auto on = [&](Side side, double x, double y, double z) { return axes_.to_screen(side, {x, y, z}); };
  const auto seen = [&](Side side) {
    return axes_.area(side).reduced(kBody).contains(axes_.to_screen(side, place));
  };
  const Point front = axes_.to_screen(Side::audience, place), over = axes_.to_screen(Side::above, place);
  const Point across = axes_.to_screen(Side::section, place);
  if (seen(Side::audience) && seen(Side::section)) pen.dashed(front, across, Dashes::tie, c);
  if (seen(Side::audience) && seen(Side::above)) pen.dashed(front, over, Dashes::tie, c);
  // From one side of the sign on, a thin line to where the measure stands.
  const auto lead = [&](Point from, Point to) {
    const float far = from.getDistanceFrom(to);
    if (far > kRing + 4.0F) pen.line(from + (to - from) * (kRing / far), to, c.withMultipliedAlpha(0.6F));
  };

  if (seen(Side::above)) {
    const Point corner = on(Side::above, piano_.along().getEnd(), piano_.across().getEnd(), 0.0);
    const float under = corner.y + 30.0F, right = corner.x + 24.0F;
    const Point zero = on(Side::above, piano_.plan().strike_m, piano_.across().getStart(), 0.0);
    if (std::abs(over.x - zero.x) > 1.0F) {  // not for one that stands over the hammers
      lead(over, {over.x, under + (over.y < under ? 4.0F : -4.0F)});
      pen.line({zero.x, corner.y + 18.0F}, {zero.x, under + 4.0F}, c.withMultipliedAlpha(0.6F));
      pen.measure({zero.x, under}, {over.x, under}, mm_text(is.x), c);
    }
    lead(over, {right + (over.x < right ? 4.0F : -4.0F), over.y});
    pen.line({corner.x + 4.0F, zero.y}, {right + 4.0F, zero.y}, c.withMultipliedAlpha(0.6F));
    pen.measure({right, zero.y}, {right, over.y}, mm_text(is.y), c);
  }
  if (seen(Side::section)) {
    constexpr float kBeside = 40.0F;
    const bool left = across.x - kBeside > axes_.area(Side::section).getX() + 16.0F;
    const float x = across.x + (left ? -kBeside : kBeside), zero = on(Side::section, 0.0, 0.0, 0.0).y;
    lead(across, {x + (left ? -4.0F : 4.0F), across.y});
    pen.line({x - 5.0F, zero}, {x + 5.0F, zero}, c);
    pen.measure({x, zero}, {x, across.y}, mm_text(is.z), c);
  }
}

/// The pattern, the ring, the arrow, the sign, in this order from below to the top.
void MicView::paint_mic(const Pen& pen, Side side, int mic) const {
  const std::optional<Point> somewhere = sign(side, mic);
  if (!somewhere) return;
  juce::Graphics& g = pen.graphics();
  const MicStand& stand = setup_.stand(mic);
  const Point place = axes_.to_screen(side, stand.at.place), there = *somewhere;
  const bool chosen = mic == on_top_, seen = place == there;
  const juce::Colour ground = pen[Ink::ground];
  const float left = (plays_ ? 1.0F : 0.55F) * (stand.on ? 1.0F : 0.55F);
  const juce::Colour pair = pen[pair_ink(mic)];
  const auto faint = [&](float part) { return pair.withMultipliedAlpha(part * left); };
  const auto disc = [](Point middle, float r) {
    return juce::Rectangle<float>(2.0F * r, 2.0F * r).withCentre(middle);
  };

  if (seen) {
    const juce::Path heard =
        pattern_path(place, kPattern, pressure_of(stand.at), flat(side, unit(stand.at.aim)));
    g.setColour(faint(0.13F));
    g.fillPath(heard);
    pen.stroke(heard, faint(0.55F), 1.0F);

    // The ring is where the sound is already, with a line to where it is going.
    if (const std::optional<Vec3>& now = heard_[static_cast<std::size_t>(mic)]; now && stand.on && plays_) {
      const bool same = length(*now - stand.at.place) < kSame;
      const Point ring = same ? place : axes_.to_screen(side, *now);
      if (!same) pen.line(ring, place, faint(0.6F), 1.0F);
      g.setColour(faint(same ? 0.9F : 0.6F));
      g.drawEllipse(disc(ring, kRing), 1.3F);
    }

    // The arrow ends in its knob, which only the chosen one has.
    const Point tip = knob(side, mic), way = (tip - place) / std::max(tip.getDistanceFrom(place), 1.0F);
    const Point end = chosen ? tip - way * kKnob : tip;
    pen.line(place, end - way * 6.0F, faint(chosen ? 1.0F : 0.75F), 1.3F);
    pen.arrow(end, way, faint(chosen ? 1.0F : 0.75F));
    if (chosen) {
      g.setColour(faint(1.0F));
      g.drawEllipse(disc(tip, kKnob), 1.3F);
    }
  } else {
    // Not in sight: an arrow says where it is.
    const Point way = (place - there) / std::max(place.getDistanceFrom(there), 1.0F);
    pen.arrow(there + way * (kBody + 9.0F), way, faint(1.0F));
  }

  const juce::Rectangle<float> body = disc(there, kBody);
  g.setColour(stand.on ? pair.interpolatedWith(ground, 1.0F - left) : ground);
  g.fillEllipse(body);
  g.setColour(chosen ? pen[Ink::text] : faint(1.0F));
  g.drawEllipse(body, chosen ? 2.0F : 1.0F);
  pen.words(kMicSigns[static_cast<std::size_t>(mic)], body.expanded(2.0F, 0.0F), Where::centred,
            stand.on ? ground : faint(1.0F), 11.5F, Weight::bold);
}

}  // namespace bdsm::plugin::piano
