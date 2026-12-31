// -- Plugin / Pen: its lines and marks ----------------------------------------------------------------------
// OBJECT:    Pen (pen.hpp).
// INVARIANT: that header's.
// ENFORCED:  review: as pen.hpp says.
// SEE:       pen.hpp (what each line means).

#include "pen.hpp"

#include <algorithm>
#include <array>
#include <numbers>
#include <span>

namespace bdsm::plugin::piano {

/// With square ends, as a pen has them.
void Pen::line(Point a, Point b, juce::Colour c, float thick) const {
  g_.setColour(c);
  g_.drawLine(juce::Line<float>(a, b), thick);
}
/// With corners as they are, not cut off.
void Pen::stroke(const juce::Path& path, juce::Colour c, float thick) const {
  g_.setColour(c);
  g_.strokePath(path, juce::PathStrokeType(thick, juce::PathStrokeType::mitered));
}

/// The lengths of a dash and a gap, in turns [px].
void Pen::dashed(const juce::Path& path, Dashes kind, juce::Colour c, float thick) const {
  static constexpr std::array<float, 2> kHidden{5.0F, 3.0F}, kTie{1.5F, 2.5F};
  static constexpr std::array<float, 4> kCenter{13.0F, 3.0F, 2.5F, 3.0F};
  static constexpr std::array<float, 6> kPhantom{13.0F, 3.0F, 2.5F, 3.0F, 2.5F, 3.0F};
  std::span<const float> lengths = kHidden;
  if (kind == Dashes::center) lengths = kCenter;
  if (kind == Dashes::phantom) lengths = kPhantom;
  if (kind == Dashes::tie) lengths = kTie;
  juce::Path pieces;
  juce::PathStrokeType(thick).createDashedStroke(pieces, path, lengths.data(),
                                                 static_cast<int>(lengths.size()));
  g_.setColour(c);
  g_.fillPath(pieces);
}
/// As a path of one line.
void Pen::dashed(Point a, Point b, Dashes kind, juce::Colour c, float thick) const {
  juce::Path path;
  path.startNewSubPath(a);
  path.lineTo(b);
  dashed(path, kind, c, thick);
}

/// From below on the left to above on the right, 4.5 px apart, and only where `inside` is.
void Pen::hatch(const juce::Path& inside, juce::Colour c) const {
  const Area all = inside.getBounds();
  const juce::Graphics::ScopedSaveState only_here(g_);
  g_.reduceClipRegion(inside);
  g_.setColour(c);
  const float high = all.getHeight();
  for (float x = all.getX() - high; x < all.getRight(); x += 4.5F)
    g_.drawLine(x, all.getBottom(), x + high, all.getY(), kThin);
}

/// Slim: 8 px long, 3 px wide.
void Pen::arrow(Point tip, Point way, juce::Colour c) const {
  const Point end = tip - way * 8.0F, aside(-1.5F * way.y, 1.5F * way.x);
  juce::Path head;
  head.addTriangle(tip, end + aside, end - aside);
  g_.setColour(c);
  g_.fillPath(head);
}

/// Never broken, never made narrower: whoever writes has seen to the room.
void Pen::words(const juce::String& text, Area in, juce::Justification where, juce::Colour c, float points,
                Weight weight) const {
  g_.setColour(c);
  g_.setFont(letters(points, weight));
  g_.drawText(text, in, where, false);
}
/// By JUCE's own count.
float Pen::width(const juce::String& text, float points, Weight weight) {
  return juce::GlyphArrangement::getStringWidth(letters(points, weight), text);
}

/// Where there is no room between the points the number goes past the second one, the thing that is measured.
void Pen::measure(Point from, Point to, const juce::String& number, juce::Colour c, float aside) const {
  const float far = from.getDistanceFrom(to);
  if (far < 0.5F) return;
  const bool stands = std::abs(to.y - from.y) > std::abs(to.x - from.x);
  const Point way = (to - from) / far;
  const float wide = width(number, 12.0F, Weight::medium) + 4.0F;
  const bool tight = far < 22.0F;
  const Point out = way * (tight ? 14.0F : 0.0F);
  line(from - out, to + out, c);
  arrow(from, tight ? way : -way, c), arrow(to, tight ? -way : way, c);

  Point middle = (from + to) * 0.5F + way * aside;
  if (far < wide + 20.0F) middle = to + way * (0.5F * wide + (tight ? 18.0F : 6.0F));
  const Area patch = Area(wide, 13.0F).withCentre(middle.translated(0.0F, -8.0F));
  const juce::Graphics::ScopedSaveState as_it_was(g_);
  // Turned to the left about its middle, "over the line" becomes "to the left of it".
  if (stands)
    g_.addTransform(juce::AffineTransform::rotation(-0.5F * std::numbers::pi_v<float>, middle.x, middle.y));
  g_.setColour((*this)[Ink::ground].withAlpha(0.75F));
  g_.fillRect(patch);
  words(number, patch, juce::Justification::centred, c, 12.0F, Weight::medium);
}

}  // namespace bdsm::plugin::piano
