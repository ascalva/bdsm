// -- Plugin / Signs: their lines ----------------------------------------------------------------------------
// OBJECT:    draw_sign(), glow_sign() (signs.hpp), and the table of all signs.
// INVARIANT: that header's.
// ENFORCED:  test: as signs.hpp says.
// SEE:       signs.hpp (what they mean).

#include "signs.hpp"

#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace bdsm::plugin::piano {

namespace {

constexpr float kSquare = 24.0F;  ///< a sign's own size
constexpr double kTurn = 2.0 * std::numbers::pi;

/// One sign, ready to draw.
struct Drawn {
  juce::Path path;                       ///< its lines
  std::vector<std::vector<Spot>> parts;  ///< the same as corners, for a canvas
};

/// The words for a circle in a path's own language.
juce::String ring(double x, double y, double r) {
  const juce::String half = "a" + juce::String(r) + " " + juce::String(r) + " 0 1 0 ";
  return "M" + juce::String(x - r) + " " + juce::String(y) + half + juce::String(2.0 * r) + " 0" + half +
         juce::String(-2.0 * r) + " 0Z";
}
/// The words for the curve f(0) to f(1).
template <class F>
juce::String curve(int pieces, F&& f) {
  juce::String words;
  for (int i = 0; i <= pieces; ++i) {
    const juce::Point<double> p = f(static_cast<double>(i) / pieces);
    words << (i == 0 ? "M" : "L") << juce::String(p.x, 3) << " " << juce::String(p.y, 3);
  }
  return words;
}

/// What each sign is, in the language of SVG's paths.
juce::String words_for(Sign sign) {
  const auto swing = [](double way) {
    return curve(48, [way](double t) {
      return juce::Point<double>(12.0 + way * 5.6 * std::sin(1.5 * kTurn * t), 3.0 + 18.0 * t);
    });
  };
  switch (sign) {
    case Sign::strings:
      return "M12 1.5V22.5" + swing(1.0) + swing(-1.0);
    case Sign::hammers:
      return "M3 3H21" + ring(12, 8.6, 5.2) + "M12 13.8V22.5M9 18.5H15";
    case Sign::dampers:
      return "M12 1.5V6M5.5 6H18.5L12 17ZM2.5 17.6H21.5M6.5 21.5H17.5";
    case Sign::board:
      return "M5 21.5V8.5C5 4 7.5 2.2 9.8 2.6C13.6 3.3 11.6 9.8 15 11.8C17.6 13.2 19 14.4 19 17V21.5ZM5 18H19"
             "M7.5 14.6C9.5 13 11.5 16 15.5 14.4M7.3 10.8C8.6 9.6 9.6 11.4 11 10.4";
    case Sign::mics:
      return curve(60,
                   [](double t) {
                     const double a = kTurn * t, r = 5.6 * (1.0 + std::cos(a));
                     return juce::Point<double>(12.0 + r * std::sin(a), 14.7 - r * std::cos(a));
                   }) +
             "Z" + ring(12, 14.7, 0.9) + "M12 18V22.5";
    case Sign::tuning:
      return ring(12, 12, 10) + "M12 2L20.66 17L7 20.66Z";
    case Sign::spruce:
      return "M12 2L19.5 18.5H4.5ZM12 18.5V22.5M9.3 8H14.7M7 13.2H17";
    case Sign::maple:
      return "M12 1.8C18 7 18 14 12 19C6 14 6 7 12 1.8ZM12 7.5V22.5";
    case Sign::carbon:
      return "M12 2L20.7 7V17L12 22L3.3 17V7ZM12 5.4L17.7 8.7M17.7 15.3L12 18.6M6.3 15.3V8.7";
    case Sign::glass:
      return "M5 2.5H19L5 21.5H19ZM9.6 17.3H14.4";
    case Sign::aluminum:
      return ring(12, 5.5, 3.3) + "M12 8.8L19 21.5H5Z";
    case Sign::titanium:
      return "M12 1.8L20 12L12 22.2L4 12ZM4 12H20";
    case Sign::steel:
      return ring(9.8, 14.2, 6.6) + "M14.5 9.5L21.2 2.8M15.4 2.8H21.2V8.6";
    case Sign::copper:
      return ring(12, 8, 5.8) + "M12 13.8V22.5M7.8 18.2H16.2";
    case Sign::bronze:
      return ring(12, 7.4, 5.2) + "M12 12.6V22.8M7.8 16.2H16.2M9.3 19.6H14.7";
    case Sign::silver:
      return "M15.5 2.4A10 10 0 1 0 15.5 21.6A11.4 11.4 0 0 1 15.5 2.4Z";
    case Sign::gold:
      return ring(12, 12, 9.4) + ring(12, 12, 1);
    case Sign::lead:
      return "M8.5 1.8V16.5M4.8 6H12.6M8.5 11.2C10.5 7.6 16.6 8.6 16.4 13C16.2 16.6 12.4 17.4 13.6 20.6"
             "C14.4 22.4 17 21.8 17.6 20";
  }
  return {};
}

/// All of them, made when the first one is asked for, on the message thread.
const Drawn& drawn(Sign sign) {
  static const std::vector<Drawn> kAll = [] {
    std::vector<Drawn> all(static_cast<std::size_t>(kSigns));
    for (int i = 0; i < kSigns; ++i) {
      Drawn& it = all[static_cast<std::size_t>(i)];
      it.path = juce::Drawable::parseSVGPath(words_for(static_cast<Sign>(i)));
      // As fine as a sign of twice its own size needs it.
      for (juce::PathFlatteningIterator piece(it.path, {}, 0.03F); piece.next();) {
        if (it.parts.empty() || it.parts.back().back().x != piece.x1 || it.parts.back().back().y != piece.y1)
          it.parts.push_back({{piece.x1, piece.y1}});
        it.parts.back().push_back({piece.x2, piece.y2});
      }
    }
    return all;
  }();
  return kAll[static_cast<std::size_t>(sign)];
}

/// f(a part's corners where the sign stands), for all of its parts.
template <class F>
void each_part(Sign sign, Spot middle, float size, F&& f) {
  const float by = size / kSquare;
  std::vector<Spot> there;
  for (const std::vector<Spot>& part : drawn(sign).parts) {
    there.clear();
    for (const Spot& p : part)
      there.push_back({middle.x + by * (p.x - 0.5F * kSquare), middle.y + by * (p.y - 0.5F * kSquare)});
    f(there);
  }
}

}  // namespace

/// JUCE scales the line with the drawing, so its width is divided by the scale before.
void draw_sign(juce::Graphics& g, Sign sign, juce::Point<float> middle, float size, juce::Colour color,
               float wide) {
  const float by = size / kSquare;
  g.setColour(color);
  g.strokePath(
      drawn(sign).path,
      juce::PathStrokeType(wide / by, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
      juce::AffineTransform::translation(-0.5F * kSquare, -0.5F * kSquare).scaled(by).translated(middle));
}
/// Part by part, since a sign may be drawn in several strokes.
void draw_sign(Canvas& on, Sign sign, Spot middle, float size, Stroke how) {
  each_part(sign, middle, size, [&](const std::vector<Spot>& part) { on.line(part, how); });
}
/// Every place of every line is asked whether it is within the circle.
void draw_sign(Canvas& on, Sign sign, Spot middle, float size, Stroke how, Spot circle, float radius) {
  const auto inside = [&](Spot p) { return std::hypot(p.x - circle.x, p.y - circle.y) < radius; };
  each_part(sign, middle, size, [&](const std::vector<Spot>& part) { on.line_where(part, how, inside); });
}
/// The same parts, as light instead of lines.
void glow_sign(Canvas& on, Sign sign, Spot middle, float size, float tone, float reach) {
  each_part(sign, middle, size, [&](const std::vector<Spot>& part) { on.glow(part, tone, reach); });
}

}  // namespace bdsm::plugin::piano
