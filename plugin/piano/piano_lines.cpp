// -- Plugin / PianoLines: the views' axes, and the piano drawn in each of them ------------------------------
// OBJECT:    Axes, PianoLines and crossings() (piano_lines.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as piano_lines.hpp says.
// SEE:       piano_lines.hpp (the three views, and what of the case is the sound's); pen.hpp (what a line
//            means).
//
// Some 400 lines and shapes, drawn anew whenever something has changed. That takes a few milliseconds of the
// message thread, which has 33 until the next look.

#include "piano_lines.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <numbers>
#include <utility>

namespace bdsm::plugin::piano {

namespace {

using output::Vec3;
using Point = juce::Point<float>;
using Place = juce::Point<double>;

// What the views show when the piano fills them [m]: so much beyond the case's ends and its sides; and from
// under the floor up to over the open lid of either piano.
constexpr double kBeforeKeys = 0.302, kBehindTail = 0.188;
constexpr double kBesideBass = 0.225, kBesideTreble = 0.422;
constexpr float kLowZ = -0.88F, kNearZ = 1.98F;
constexpr float kToAudience = 1.55F;  // of what comes with a smaller scale, so much goes to y first
constexpr float kShareY = 0.55F;      // and then this share; z gets the rest
constexpr float kShareBass = 0.14F;   // so much of it on the bass side
constexpr float kShareKeys = 0.42F;   // of what x gains, on the keys' side

// The case (mics/case.py), and what is there for the eye alone [m].
constexpr double kRimLow = -0.12, kRimHigh = 0.20;      // the rim's lower and upper edge
constexpr double kLidCos = 0.81915, kLidSin = 0.57358;  // the open lid stands at 35 degrees
constexpr double kPlainFront = -0.54;                   // where the keys' part ends, if nobody says
constexpr double kArm = 0.284;                          // the case is low so far from the front
constexpr double kSlip = 0.035, kKeysTop = 0.055;       // the edge before the keys, and their tops
constexpr double kKeysFrom = 0.019, kKeysTo = 0.169;    // the keys' ends, from the front
constexpr double kWhite = 0.0235;                       // from one white key to the next
constexpr double kStick = 0.30;                         // the lid's stick, as a part of the board's length

/// The edge before the closed line `corners` of one place through which a line of one x goes.
bool passes(Place a, Place b, double x) noexcept { return (a.x <= x) != (b.x <= x); }

/// The unit vector that points out of a closed line that runs round the board from the bass over the tail, on
/// its side from `a` to `b`.
Place outwards(Place a, Place b) noexcept {
  const Place way = b - a;
  const double size = std::max(std::hypot(way.x, way.y), 1e-12);
  return {way.y / size, -way.x / size};
}

/// A drawing's points as places [m].
PianoLines::Corners places(std::span<const DrawnPoint> points) {
  PianoLines::Corners out;
  out.reserve(points.size());
  for (const DrawnPoint& p : points) out.emplace_back(0.001 * p.x, 0.001 * p.y);
  return out;
}
/// One of them.
Place place(DrawnPoint p) noexcept { return {0.001 * p.x, 0.001 * p.y}; }

/// Whether `p` lies inside a closed line: an odd number of its sides pass below it.
bool within(std::span<const Place> corners, Place p) {
  const std::vector<double> cross = crossings(corners, p.x);
  return std::count_if(cross.begin(), cross.end(), [p](double y) { return y < p.y; }) % 2 != 0;
}

/// A closed path through the corners, each where `on_screen` has it.
template <class F>
juce::Path closed(std::span<const Place> corners, F&& on_screen) {
  juce::Path path;
  for (std::size_t i = 0; i < corners.size(); ++i) {
    const Point at = on_screen(corners[i]);
    if (i == 0)
      path.startNewSubPath(at);
    else
      path.lineTo(at);
  }
  path.closeSubPath();
  return path;
}

/// The floor in a view: a line and the ground under it.
void paint_floor(const Pen& pen, juce::Rectangle<float> in, float y) {
  pen.line({in.getX(), y}, {in.getRight(), y}, pen[Ink::mid], Pen::kMiddle);
  for (float x = in.getX() + 4.0F; x < in.getRight(); x += 13.0F)
    pen.line({x + 5.0F, y}, {x, y + 5.0F}, pen[Ink::faint]);
}

}  // namespace

/// Every side of the line is asked once.
std::vector<double> crossings(std::span<const Place> corners, double x) {
  std::vector<double> at;
  for (std::size_t i = 0; i < corners.size(); ++i) {
    const Place a = corners[i], b = corners[(i + 1) % corners.size()];
    if (passes(a, b, x)) at.push_back(a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x));
  }
  std::sort(at.begin(), at.end());
  return at;
}

// ===========================================================================================================
// The axes
// ===========================================================================================================

/// The picture is as wide as x and y together, and as high as z and y. So y takes from both.
Axes::Axes(juce::Rectangle<float> all, float far, juce::Range<double> along,
           juce::Range<double> across) noexcept
    : all_(all) {
  const auto near_x = static_cast<float>(along.getLength() + kBeforeKeys + kBehindTail);
  const auto near_y = static_cast<float>(across.getLength() + kBesideBass + kBesideTreble);
  const float nearest = std::min(all.getWidth() / (near_x + near_y), all.getHeight() / (kNearZ + near_y));
  scale_ = std::max(nearest, 1.0F) * std::exp2(-far);
  const float wide = all.getWidth() / scale_, high = all.getHeight() / scale_;
  const float more = std::max(high - kNearZ - near_y, 0.0F);
  const float later = std::max(more - kToAudience, 0.0F);
  const float y = std::min(near_y + std::min(more, kToAudience) + kShareY * later, wide - near_x);
  const float x = wide - y, z = high - y;
  low_x_ = static_cast<float>(along.getStart() - kBeforeKeys) - kShareKeys * (x - near_x);
  low_y_ = static_cast<float>(across.getStart() - kBesideBass) - kShareBass * later, low_z_ = kLowZ;
  across_ = all.getX() + x * scale_, down_ = all.getY() + z * scale_;
}

/// The two on the left are as wide as each other, the two at the top as high.
juce::Rectangle<float> Axes::area(Side side) const noexcept {
  const juce::Rectangle<float> part =
      side == Side::section ? all_.withLeft(across_) : all_.withRight(across_);
  return side == Side::above ? part.withTop(down_) : part.withBottom(down_);
}
/// Under the section, beside the plan.
juce::Rectangle<float> Axes::free() const noexcept { return all_.withLeft(across_).withTop(down_); }

/// By the two lines between them.
std::optional<Side> Axes::side_at(Point p) const noexcept {
  for (const Side side : kSides)
    if (area(side).contains(p)) return side;
  return {};
}

/// Each coordinate grows from the edge at which its lowest value stands: x from the left, y from the left or
/// from the top, z from below.
Point Axes::to_screen(Side side, Vec3 at) const noexcept {
  const float x = all_.getX() + (static_cast<float>(at.x) - low_x_) * scale_;
  const float y = (static_cast<float>(at.y) - low_y_) * scale_;
  const float z = down_ - (static_cast<float>(at.z) - low_z_) * scale_;
  if (side == Side::section) return {across_ + y, z};
  return {x, side == Side::audience ? z : down_ + y};
}
/// The same, solved for the place.
Vec3 Axes::from_screen(Side side, Point p, Vec3 like) const noexcept {
  const auto meters = [this](float px, float low) { return static_cast<double>(low + px / scale_); };
  if (side == Side::section)
    like.y = meters(p.x - across_, low_y_);
  else
    like.x = meters(p.x - all_.getX(), low_x_);
  if (side == Side::above)
    like.y = meters(p.y - down_, low_y_);
  else
    like.z = meters(down_ - p.y, low_z_);
  return like;
}

// ===========================================================================================================
// The piano, worked out
// ===========================================================================================================

/// The board's line in one order, the rim's two sides from it, and the case's ends.
PianoLines::PianoLines(Corners outline, const engine::PianoPlan& plan)
    : plan_(plan), known_(outline.size() >= 3) {
  if (known_)
    drawing_ = drawing_of(outline);
  else
    outline = {{0.0, 0.0}, {plan.long_m, 0.0}, {plan.long_m, plan.wide_m}, {0.0, plan.wide_m}};

  // 1. From the bass over the tail to the treble: the way round for which the area counts as positive.
  double twice = 0.0;
  for (std::size_t i = 0; i < outline.size(); ++i) {
    const Place a = outline[i], b = outline[(i + 1) % outline.size()];
    twice += a.x * b.y - b.x * a.y;
  }
  if (twice < 0.0) std::reverse(outline.begin(), outline.end());

  // 2. Beginning at the front corner at the bass. From there the rim runs to the front corner at the treble;
  //    what follows is the front edge, which has no rim. It lies askew, may have a step, and in a file with a
  //    corner every few millimeters it is many sides. So it is found by its two ends: no place of the board
  //    is as near to the keys and to the bass, or to the keys and to the treble.
  std::size_t bass = 0;
  for (std::size_t i = 1; i < outline.size(); ++i)
    if (outline[i].x + outline[i].y < outline[bass].x + outline[bass].y) bass = i;
  std::rotate(outline.begin(), outline.begin() + static_cast<std::ptrdiff_t>(bass), outline.end());
  board_ = std::move(outline);
  std::size_t treble = 1;
  for (std::size_t i = 2; i < board_.size(); ++i)
    if (board_[i].y - board_[i].x > board_[treble].y - board_[treble].x) treble = i;
  const std::span<const Place> sides(board_.data(), treble + 1);
  edge_.assign(board_.begin() + static_cast<std::ptrdiff_t>(treble), board_.end());
  edge_.push_back(board_.front());

  // 3. The case's ends.
  double longest = 0.0, wide = 0.0;
  for (const Place& p : board_) longest = std::max(longest, p.x), wide = std::max(wide, p.y);
  tail_ = longest + kRim, bass_ = -kRim, treble_ = wide + kRim;
  front_ = drawing_ != nullptr ? tail_ - 0.001 * drawing_->long_mm : kPlainFront;
  arm_ = front_ + kArm;

  // 4. The rim: its inner side is the board's edge, but goes straight on to the keys; its outer side runs
  //    beside it. A corner moves along the middle between the two sides that meet there.
  inside_.assign(sides.begin(), sides.end());
  inside_.emplace_back(arm_, sides.back().y), inside_.emplace_back(arm_, sides.front().y);
  for (std::size_t i = 0, last = sides.size() - 1; i <= last; ++i) {
    const Place before = i > 0 ? outwards(sides[i - 1], sides[i]) : outwards(sides[0], sides[1]);
    const Place after = i < last ? outwards(sides[i], sides[i + 1]) : outwards(sides[last - 1], sides[last]);
    const double same = before.x * after.x + before.y * after.y;
    case_.push_back(sides[i] + (before + after) * (kRim / std::max(1.0 + same, 0.2)));
  }
  case_.emplace_back(front_, treble_), case_.emplace_back(front_, bass_);
}

/// The rim's inner side without its two corners at the keys.
std::span<const Place> PianoLines::lid() const noexcept {
  return std::span(inside_).first(inside_.size() - 2);
}

/// A little inside of its ends, where there is something to cut.
double PianoLines::cut_at(double x) const noexcept { return std::clamp(x, front_ + 0.04, tail_ - 0.10); }

/// One view.
void PianoLines::paint(const Pen& pen, const Axes& axes, Side side, double cut) const {
  if (side == Side::audience) paint_elevation(pen, axes);
  if (side == Side::above) paint_plan(pen, axes, cut);
  if (side == Side::section) paint_section(pen, axes, cut);
}

// ===========================================================================================================
// The three views
// ===========================================================================================================

/// From the back to the front: floor, legs, lid, stick, case, and what the case hides.
void PianoLines::paint_elevation(const Pen& pen, const Axes& axes) const {
  const auto at = [&](double x, double z) { return axes.to_screen(Side::audience, {x, 0.0, z}); };
  const auto shape = [&](const Corners& corners) {
    return closed(corners, [&](Place p) { return at(p.x, p.y); });
  };
  const juce::Colour edge = pen[Ink::line], thin = pen[Ink::mid];
  paint_floor(pen, axes.area(Side::audience), at(0.0, kFloor).y);

  for (const double x : {front_ + 0.20, tail_ - 0.42}) {
    pen.stroke(shape({{x, kRimLow}, {x + 0.10, kRimLow}, {x + 0.075, -0.70}, {x + 0.025, -0.70}}), thin,
               Pen::kMiddle);
    pen.graphics().drawEllipse(juce::Rectangle<float>(at(x + 0.01, -0.70), at(x + 0.09, kFloor)), Pen::kThin);
  }
  for (const double x : {front_ + 0.09, front_ + 0.15}) pen.line(at(x, kRimLow), at(x, -0.66), thin);
  pen.stroke(
      shape({{front_ + 0.06, -0.66}, {front_ + 0.18, -0.66}, {front_ + 0.18, -0.72}, {front_ + 0.06, -0.72}}),
      thin);
  pen.line(at(front_ + 0.06, -0.70), at(front_ - 0.03, -0.715), thin, Pen::kMiddle);  // the pedals

  pen.stroke(closed(lid(), [&](Place p) { return at(p.x, kRimHigh + kLidSin * p.y); }), known_ ? edge : thin,
             Pen::kMiddle);
  const double stick = kStick * (tail_ - kRim);
  if (const std::vector<double> there = crossings(board_, stick); !there.empty())
    pen.line(at(stick, kRimHigh), at(stick + 0.02, kRimHigh + 0.93 * kLidSin * there.back()), edge,
             Pen::kMiddle);

  pen.stroke(shape({{front_, kRimLow},
                    {front_, kSlip},
                    {arm_ - 0.045, kSlip},
                    {arm_, kRimHigh},
                    {tail_, kRimHigh},
                    {tail_, kRimLow}}),
             known_ ? edge : thin, known_ ? Pen::kThick : Pen::kMiddle);
  pen.stroke(shape({{front_ + kKeysFrom, kSlip},
                    {front_ + kKeysFrom, kKeysTop},
                    {arm_ - 0.05, kKeysTop},
                    {arm_ - 0.05, kSlip}}),
             thin);
  if (!known_) return;
  double first = 1e9;
  for (const Place& p : board_) first = std::min(first, p.x);
  pen.dashed(at(first, 0.0), at(tail_ - kRim, 0.0), Dashes::hidden, thin);
  if (drawing_ == nullptr) return;
  int from = 0, to = 0;
  for (const DrawnString& s : drawing_->strings)
    from = std::min(from, s.agraffe.x), to = std::max(to, s.end.x);
  pen.dashed(at(0.001 * from, 0.05), at(0.001 * to, 0.05), Dashes::hidden, thin);
}

/// The ribs lie under the board, bridges and strings over it, the lid over everything.
void PianoLines::paint_plan(const Pen& pen, const Axes& axes, double cut) const {
  const auto at = [&](double x, double y) { return axes.to_screen(Side::above, {x, y, 0.0}); };
  const auto on = [&](Place p) { return at(p.x, p.y); };
  const juce::Colour edge = pen[Ink::line], thin = pen[Ink::mid], far = pen[Ink::faint];

  if (drawing_ != nullptr) {
    for (const DrawnRib& rib : drawing_->ribs)
      pen.dashed(closed(places(rib.corner), on), Dashes::hidden, far);
    juce::Path sounding, behind;
    for (const DrawnString& s : drawing_->strings) {
      sounding.startNewSubPath(on(place(s.agraffe))), sounding.lineTo(on(place(s.bridge)));
      behind.startNewSubPath(on(place(s.bridge))), behind.lineTo(on(place(s.end)));
    }
    pen.stroke(behind, far, 0.7F);
    pen.stroke(sounding, thin, 0.7F);
    for (const std::span<const DrawnPoint> wood :
         {drawing_->treble_bridge, drawing_->bass_bridge, drawing_->bend})
      pen.stroke(closed(places(wood), on), edge, 1.0F);
  }
  pen.stroke(closed(inside_, on), thin);
  if (known_) {
    juce::Path edge_line;
    edge_line.startNewSubPath(on(edge_.front()));
    for (const Place& p : edge_) edge_line.lineTo(on(p));
    pen.stroke(edge_line, thin);
  }
  pen.stroke(closed(case_, on), known_ ? edge : thin, known_ ? Pen::kThick : Pen::kMiddle);
  if (known_)
    pen.dashed(closed(lid(), [&](Place p) { return at(p.x, kLidCos * p.y); }), Dashes::phantom, far);

  // The keys: 52 white ones, and the black ones between them.
  const double low = 0.5 * (bass_ + treble_) - 26.0 * kWhite;
  const auto key_box = [&](double from, double y0, double y1) {
    return juce::Rectangle<float>(at(front_ + from, y0), at(front_ + kKeysTo, y1));
  };
  juce::Path between;
  juce::RectangleList<float> black;
  for (int note = 21, white = 0; note <= 108; ++note) {
    const int step = note % 12;
    const double y = low + kWhite * white;
    if (step == 1 || step == 3 || step == 6 || step == 8 || step == 10) {
      black.addWithoutMerging(key_box(0.074, y - 0.0055, y + 0.0055));
      continue;
    }
    between.startNewSubPath(at(front_ + kKeysFrom, y)), between.lineTo(at(front_ + kKeysTo, y));
    ++white;
  }
  pen.stroke(between, far, 0.7F);
  pen.graphics().setColour(thin);
  pen.graphics().fillRectList(black);
  pen.graphics().drawRect(key_box(kKeysFrom, low, low + 52.0 * kWhite), Pen::kThin);
  pen.line(at(arm_, bass_), at(arm_, treble_), thin);

  if (!known_) {
    pen.words("no drawing of this board", juce::Rectangle<float>(at(0.0, bass_), at(tail_ - kRim, treble_)),
              juce::Justification::centred, pen[Ink::soft], 13.0F);
    return;
  }
  const Point top = at(plan_.strike_m, bass_), foot = at(plan_.strike_m, treble_);
  pen.dashed(top.translated(0.0F, -6.0F), foot.translated(0.0F, 16.0F), Dashes::center, thin);
  const bool roomy = axes.scale() > 90.0F;
  if (roomy)
    pen.words("hammers", {foot.x - 64.0F, foot.y + 3.0F, 60.0F, 14.0F}, juce::Justification::centredRight,
              pen[Ink::soft]);

  // Where the section is cut, and which way it looks: along the strings.
  for (const Point end :
       {at(cut, bass_).translated(0.0F, -11.0F), at(cut, treble_).translated(0.0F, 11.0F)}) {
    pen.line(end.translated(0.0F, -7.0F), end.translated(0.0F, 7.0F), edge, 2.4F);
    pen.words("A", {end.x + 5.0F, end.y - 8.0F, 14.0F, 16.0F}, juce::Justification::centredLeft, edge, 13.0F,
              Weight::bold);
  }

  // How wide and how long it is. An outline alone doesn't say how long the instrument is before the board.
  if (!roomy) return;
  const auto mm = [](double m) { return juce::String(juce::roundToInt(1000.0 * m)); };
  const Point corner = at(front_, bass_), near = at(front_, treble_);
  const float under = near.y + 50.0F;
  const float left =
      std::max(corner.x - 22.0F, axes.area(Side::above).getX() + 17.0F);  // its number in sight
  for (const Point from : {corner, near}) pen.line(from.translated(-3.0F, 0.0F), {left - 4.0F, from.y}, far);
  pen.measure({left, corner.y}, {left, near.y}, mm(treble_ - bass_), pen[Ink::soft]);
  if (drawing_ == nullptr) return;
  double end = 0.0;  // the y of the tail's farthest corner
  for (const Place& p : case_)
    if (p.x > tail_ - 1e-3) end = std::max(end, p.y);
  pen.line(near.translated(0.0F, 3.0F), {near.x, under + 4.0F}, far);
  pen.line(at(tail_, end).translated(0.0F, 3.0F), {at(tail_, 0.0).x, under + 4.0F}, far);
  // Its number stands in the middle, or so far beside it that the section's line doesn't go through it.
  const juce::String number(drawing_->long_mm);
  const Point from(near.x, under), to(at(tail_, 0.0).x, under);
  const float room = 0.5F * Pen::width(number, 12.0F, Weight::medium) + 8.0F,
              off = 0.5F * (from.x + to.x) - at(cut, 0.0).x;
  const float aside = std::abs(off) < room ? std::copysign(room, off) - off : 0.0F;
  pen.measure(from, to, number, pen[Ink::soft], aside);
}

/// What lies behind the cut first, then what is cut.
void PianoLines::paint_section(const Pen& pen, const Axes& axes, double cut) const {
  const auto at = [&](double y, double z) { return axes.to_screen(Side::section, {0.0, y, z}); };
  const auto box = [&](double y0, double z0, double y1, double z1) {
    juce::Path path;
    path.addRectangle(juce::Rectangle<float>(at(y0, z1), at(y1, z0)));
    return path;
  };
  const juce::Colour edge = pen[Ink::line], thin = pen[Ink::mid], far = pen[Ink::faint];
  const auto sawn = [&](double y0, double z0, double y1, double z1) {
    const juce::Path path = box(y0, z0, y1, z1);
    pen.hatch(path, thin);
    pen.stroke(path, edge, Pen::kMiddle + 0.3F);
  };
  paint_floor(pen, axes.area(Side::section), at(0.0, kFloor).y);

  // 1. Behind the cut: the leg at the tail, the stick, the whole lid from its edge.
  if (cut < tail_ - 0.42) {
    pen.stroke(box(0.30, -0.70, 0.40, kRimLow), far);
    pen.graphics().drawEllipse(juce::Rectangle<float>(at(0.31, -0.70), at(0.39, kFloor)), Pen::kThin);
  }
  const double stick = kStick * (tail_ - kRim);
  if (const std::vector<double> there = crossings(board_, stick); cut < stick && !there.empty())
    pen.line(at(there.back() + 0.5 * kRim, kRimHigh),
             at(0.93 * kLidCos * there.back(), kRimHigh + 0.93 * kLidSin * there.back()), edge, Pen::kMiddle);
  const std::vector<double> board = crossings(board_, cut);
  double reach = board.empty() ? 0.0 : board.back();  // of the lid, at the cut or behind it
  for (const Place& p : board_)
    if (p.x >= cut) reach = std::max(reach, p.y);
  const auto lid = [&](double y) { return at(kLidCos * y, kRimHigh + kLidSin * y); };
  pen.line(lid(0.0), lid(reach), board.empty() ? edge : thin, Pen::kMiddle);
  if (!board.empty()) pen.line(lid(board.front()), lid(board.back()), edge, 2.6F);
  // The board's own front edge, where the cut passes before it: that edge lies askew.
  double low = 1e9, high = -1e9;
  for (const Place& p : board_)
    if (p.x >= cut) low = std::min(low, p.y), high = std::max(high, p.y);
  if (known_ && low < high) pen.line(at(low, 0.0), at(high, 0.0), thin);
  // The lid's angle, a quarter of a hand from the hinge.
  constexpr float kArc = 46.0F;
  juce::Path arc;
  arc.addCentredArc(lid(0.0).x, lid(0.0).y, kArc, kArc, 0.0F, juce::degreesToRadians(55.0F),
                    juce::degreesToRadians(90.0F), true);
  pen.stroke(arc, far);
  pen.words(juce::String(35) + juce::String::fromUTF8("\xc2\xb0"),
            juce::Rectangle<float>(28.0F, 14.0F).withCentre(lid(0.0).translated(kArc + 15.0F, -13.0F)),
            juce::Justification::centred, pen[Ink::soft]);

  // 2. The case. Before the arms there are the keys, on their bed between two blocks.
  const double keys = 26.0 * kWhite, middle = 0.5 * (bass_ + treble_);
  const std::vector<double> outer = crossings(case_, cut), inner = crossings(inside_, cut);
  if (inner.empty() || outer.empty()) {
    sawn(bass_, kRimLow, middle - keys, kSlip), sawn(middle + keys, kRimLow, treble_, kSlip);
    pen.stroke(box(middle - keys, kRimLow, middle + keys, kRimLow + 0.04), edge, Pen::kMiddle);
    pen.stroke(box(middle - keys, kSlip, middle + keys, kKeysTop), thin);
  } else {
    sawn(outer.front(), kRimLow, inner.front(), kRimHigh),
        sawn(inner.back(), kRimLow, outer.back(), kRimHigh);
  }
  if (!known_) return;

  // 3. The board and what stands on it.
  for (std::size_t i = 0; i + 1 < board.size(); i += 2)
    pen.line(at(board[i], 0.0), at(board[i + 1], 0.0), edge, 2.2F);
  if (drawing_ == nullptr) return;
  const double half = 0.0005 * drawing_->board_middle_mm;
  const auto each_cut = [&](std::span<const DrawnPoint> wood, auto&& draw) {
    const std::vector<double> y = crossings(places(wood), cut);
    for (std::size_t i = 0; i + 1 < y.size(); i += 2) draw(y[i], y[i + 1]);
  };
  for (const DrawnRib& rib : drawing_->ribs)
    each_cut(rib.corner, [&](double y0, double y1) {
      pen.stroke(box(y0, -half - 0.001 * drawing_->rib_high_mm, y1, -half), thin);
    });
  const double bass_high = 0.001 * drawing_->bass_high_mm, treble_high = 0.001 * drawing_->treble_high_mm;
  each_cut(drawing_->bass_bridge, [&](double y0, double y1) { sawn(y0, half, y1, half + bass_high); });
  for (const std::span<const DrawnPoint> wood : {drawing_->treble_bridge, drawing_->bend})
    each_cut(wood, [&](double y0, double y1) { sawn(y0, half, y1, half + treble_high); });

  // 4. The strings, a dot for each key, as high as the bridge that it goes over.
  const Corners bass = places(drawing_->bass_bridge);
  pen.graphics().setColour(edge);
  for (const DrawnString& s : drawing_->strings) {
    const Place a = place(s.agraffe), b = place(s.bridge), c = place(s.end);
    if (cut < a.x || cut > c.x) continue;
    const auto [from, to] = cut < b.x ? std::pair(a, b) : std::pair(b, c);
    const double y = from.y + (to.y - from.y) * (cut - from.x) / std::max(to.x - from.x, 1e-9);
    const double z = half + (within(bass, b) ? bass_high : treble_high);
    pen.graphics().fillEllipse(juce::Rectangle<float>(2.6F, 2.6F).withCentre(at(y, z)));
  }
}

}  // namespace bdsm::plugin::piano
