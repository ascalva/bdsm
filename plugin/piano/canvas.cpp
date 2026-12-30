// -- Plugin / Canvas: its lines and shapes, pixel by pixel --------------------------------------------------
// OBJECT:    Canvas, Horizon (canvas.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as canvas.hpp says.
// SEE:       canvas.hpp (how a line and a shape are made).

#include "canvas.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <numbers>
#include <utility>

namespace bdsm::plugin::piano {

namespace {

constexpr float kFull = 255.0F;   ///< the full ink
constexpr float kNowhere = 1e9F;  ///< a horizon that hides nothing [px]

/// How much is left of `ink` if only `part` of 255 of it counts.
constexpr unsigned part_of(unsigned ink, unsigned part) noexcept { return (ink * part + 127U) / 255U; }
/// `was` with `part` of it covered by the ink `now` (0 to 255).
std::uint8_t over(std::uint8_t was, float now, float part) noexcept {
  const auto is = static_cast<float>(was);
  return static_cast<std::uint8_t>(is + (now - is) * part + 0.5F);
}

}  // namespace

// ===========================================================================================================
// The horizon
// ===========================================================================================================

/// Nothing stands in front yet, so every column is open from the top to the bottom.
void Horizon::begin(int columns, float scale) {
  top_.assign(static_cast<std::size_t>(std::max(0, columns)), kNowhere);
  scale_ = scale;
}

/// Where a line goes back and forth over a column, the highest of it counts.
void Horizon::raise(std::span<const Spot> line, float above) {
  const int columns = static_cast<int>(top_.size());
  for (std::size_t i = 1; i < line.size(); ++i) {
    Spot a = line[i - 1], b = line[i];
    if (a.x > b.x) std::swap(a, b);
    const float ax = a.x * scale_, bx = b.x * scale_, ay = (a.y - above) * scale_,
                by = (b.y - above) * scale_;
    const int from = std::max(0, static_cast<int>(std::ceil(ax - 0.5F)));
    const int to = std::min(columns - 1, static_cast<int>(std::floor(bx + 0.5F)));
    const float slope = bx > ax ? (by - ay) / (bx - ax) : 0.0F;
    for (int x = from; x <= to; ++x) {
      const float at = std::clamp(static_cast<float>(x) + 0.5F, ax, bx);
      float& top = top_[static_cast<std::size_t>(x)];
      top = std::min(top, ay + (at - ax) * slope);
    }
  }
}

/// The pixel through which the top runs is seen in part, so that a line which goes behind it ends smoothly.
float Horizon::seen(int x, int y) const noexcept {
  return std::clamp(top_[static_cast<std::size_t>(x)] - static_cast<float>(y), 0.0F, 1.0F);
}

// ===========================================================================================================
// The picture
// ===========================================================================================================

/// The other pictures are empty between two calls, so only the ink has to be wiped out.
void Canvas::begin(float width, float height, float scale) {
  const int w = std::max(1, static_cast<int>(std::lround(width * scale)));
  const int h = std::max(1, static_cast<int>(std::lround(height * scale)));
  scale_ = scale, shapes_ = {};
  if (w != width_ || h != height_) {
    width_ = w, height_ = h;
    const std::size_t pixels = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    ink_.assign(pixels, 0), cover_.assign(pixels, 0);
    edges_.assign((static_cast<std::size_t>(w) + 2) * static_cast<std::size_t>(h), 0.0F);
    first_.assign(static_cast<std::size_t>(h), w + 2), last_.assign(static_cast<std::size_t>(h), -1);
    touched_.clear();
  } else {
    std::fill(ink_.begin(), ink_.end(), std::uint8_t{0});
  }
}

/// The rows lie one after the other, without a gap.
std::span<const std::uint8_t> Canvas::row(int y) const noexcept {
  return {ink_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width_),
          static_cast<std::size_t>(width_)};
}

// ===========================================================================================================
// Lines
// ===========================================================================================================

/// Each piece goes along the direction in which it is longer, and looks across it only as far as it reaches.
/// Beside the piece a pixel's distance is that from a straight line, beyond its ends that from the end.
template <class Profile>
void Canvas::trace(std::span<const Spot> through, bool closed, float reach, const Horizon* front,
                   Profile&& profile) {
  const std::size_t n = through.size(), pieces = closed ? n : n - 1;
  const float w = static_cast<float>(width_), h = static_cast<float>(height_);
  const auto lay = [&](int x, int y, float part) {
    if (front != nullptr) part *= front->seen(x, y);
    const auto much = static_cast<std::uint8_t>(kFull * part + 0.5F);
    if (much == 0) return;
    const std::uint32_t at =
        static_cast<std::uint32_t>(y) * static_cast<std::uint32_t>(width_) + static_cast<std::uint32_t>(x);
    std::uint8_t& has = cover_[at];
    if (has == 0) touched_.push_back(at);
    has = std::max(has, much);
  };
  for (std::size_t i = 0; i < pieces; ++i) {
    const Spot &p = through[i], &q = through[(i + 1) % n];
    const float ax = p.x * scale_, ay = p.y * scale_, dx = q.x * scale_ - ax, dy = q.y * scale_ - ay;
    // Written so that a piece is left out as well if either of its ends is no number: std::max() then gives
    // its first argument, and no comparison with that is true.
    if (!(std::max(ax + dx, ax) > -reach && std::min(ax, ax + dx) < w + reach &&
          std::max(ay + dy, ay) > -reach && std::min(ay, ay + dy) < h + reach))
      continue;
    const float long2 = dx * dx + dy * dy, per = long2 > 0.0F ? 1.0F / std::sqrt(long2) : 0.0F;
    const auto touch = [&](int x, int y) {
      const float ex = static_cast<float>(x) + 0.5F - ax, ey = static_cast<float>(y) + 0.5F - ay;
      const float along = ex * dx + ey * dy;
      const float far = along <= 0.0F    ? std::sqrt(ex * ex + ey * ey)
                        : along >= long2 ? std::sqrt((ex - dx) * (ex - dx) + (ey - dy) * (ey - dy))
                                         : std::fabs(ex * dy - ey * dx) * per;
      if (far < reach) lay(x, y, profile(far));
    };
    const bool flat = std::fabs(dx) >= std::fabs(dy);
    // u along the piece, v across it.
    const float au = flat ? ax : ay, av = flat ? ay : ax, du = flat ? dx : dy, dv = flat ? dy : dx;
    const int us = flat ? width_ : height_, vs = flat ? height_ : width_;
    const float slope = du != 0.0F ? dv / du : 0.0F, wide = reach * std::sqrt(1.0F + slope * slope);
    const float low = std::min(au, au + du), high = std::max(au, au + du);
    const int from = static_cast<int>(std::max(0.0F, std::floor(low - reach)));
    const int to = static_cast<int>(std::min(static_cast<float>(us - 1), std::floor(high + reach)));
    for (int u = from; u <= to; ++u) {
      const float middle = av + (std::clamp(static_cast<float>(u) + 0.5F, low, high) - au) * slope;
      const int v0 = static_cast<int>(std::max(0.0F, std::floor(middle - wide)));
      const int v1 = static_cast<int>(std::min(static_cast<float>(vs - 1), std::floor(middle + wide)));
      for (int v = v0; v <= v1; ++v) flat ? touch(u, v) : touch(v, u);
    }
  }
}

/// A line that is thinner than a pixel is a fainter one of that width.
void Canvas::line(std::span<const Spot> through, Stroke how, bool closed, const Horizon* front) {
  if (through.empty()) return;
  const float half = 0.5F * how.wide * scale_, strength = std::min(1.0F, 2.0F * half);
  const float edge = std::max(0.5F, half) + 0.5F;
  trace(through, closed, edge, front,
        [edge, strength](float far) { return strength * std::min(1.0F, edge - far); });
  const float now = kFull * std::clamp(how.tone, 0.0F, 1.0F);
  for (const std::uint32_t at : touched_) {
    ink_[at] = over(ink_[at], now, static_cast<float>(cover_[at]) / kFull);
    cover_[at] = 0;
  }
  touched_.clear();
}

/// Full in the middle, and from there down to nothing without an edge.
void Canvas::glow(std::span<const Spot> through, float tone, float reach, bool closed) {
  if (through.empty()) return;
  const float far = std::max(1.0F, reach * scale_), per = 1.0F / (far * far);
  trace(through, closed, far, nullptr, [per](float d) {
    const float in = 1.0F - d * d * per;
    return in * in;
  });
  for (const std::uint32_t at : touched_) {
    const float now = static_cast<float>(ink_[at]) + tone * static_cast<float>(cover_[at]);
    ink_[at] = static_cast<std::uint8_t>(std::min(kFull, now) + 0.5F);
    cover_[at] = 0;
  }
  touched_.clear();
}

/// Of so many corners that nobody sees one.
void Canvas::circle(Spot middle, float radius, Stroke how) {
  if (!(radius > 0.0F)) return;
  const int n = std::clamp(static_cast<int>(6.0F * std::sqrt(radius * scale_)), 12, 240);
  round_.clear();
  for (int i = 0; i < n; ++i) {
    const float a = 2.0F * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(n);
    round_.push_back({middle.x + radius * std::cos(a), middle.y + radius * std::sin(a)});
  }
  line(round_, how, true);
}

/// By each pixel's distance from the middle.
void Canvas::disc(Spot middle, float radius, float tone) {
  const float x = middle.x * scale_, y = middle.y * scale_, r = radius * scale_ + 0.5F;
  if (!(r > 0.5F && x > -r && y > -r && x < static_cast<float>(width_) + r &&
        y < static_cast<float>(height_) + r))
    return;
  const float now = kFull * std::clamp(tone, 0.0F, 1.0F);
  const int y0 = std::max(0, static_cast<int>(std::floor(y - r)));
  const int y1 = std::min(height_ - 1, static_cast<int>(std::floor(y + r)));
  const int x0 = std::max(0, static_cast<int>(std::floor(x - r)));
  const int x1 = std::min(width_ - 1, static_cast<int>(std::floor(x + r)));
  for (int j = y0; j <= y1; ++j) {
    std::uint8_t* const ink = ink_.data() + static_cast<std::size_t>(j) * static_cast<std::size_t>(width_);
    const float dy = static_cast<float>(j) + 0.5F - y;
    for (int i = x0; i <= x1; ++i) {
      const float dx = static_cast<float>(i) + 0.5F - x;
      const float in = r - std::sqrt(dx * dx + dy * dy);
      if (in > 0.0F) ink[i] = over(ink[i], now, std::min(1.0F, in));
    }
  }
}

/// A shape like any other, so its edges are as smooth.
void Canvas::box(Spot corner, float wide, float high, float tone) {
  const float x0 = corner.x, y0 = corner.y, x1 = x0 + wide, y1 = y0 + high;
  const Spot corners[] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
  shape(corners);
  fill(tone);
}

// ===========================================================================================================
// Shapes
// ===========================================================================================================

/// All shapes go the same way round, so that where two of them lie over each other there is more than enough
/// and never nothing.
void Canvas::shape(std::span<const Spot> corners) {
  const std::size_t n = corners.size();
  if (n < 3) return;
  float area = 0.0F;
  for (std::size_t i = 0; i < n; ++i) {
    const Spot &a = corners[i], &b = corners[(i + 1) % n];
    area += a.x * b.y - b.x * a.y;
  }
  if (!std::isfinite(area)) return;
  const float way = area < 0.0F ? -1.0F : 1.0F;
  for (std::size_t i = 0; i < n; ++i) {
    const Spot &a = corners[i], &b = corners[(i + 1) % n];
    edge(a.x * scale_, a.y * scale_, b.x * scale_, b.y * scale_, way);
  }
}

/// In each row that it crosses: how much of the pixel in which it lies is at its right, and what is still
/// missing to a whole one in the next pixel; from there on the sum is whole. An edge that crosses several
/// pixels of a row gives each of them its part. What lies beyond the left edge of the picture fills whole
/// rows, and what lies beyond the right one nothing.
void Canvas::edge(float ax, float ay, float bx, float by, float way) {
  if (ay == by) return;
  if (ay > by) std::swap(ax, bx), std::swap(ay, by), way = -way;
  if (!(by > 0.0F && ay < static_cast<float>(height_))) return;
  const float slope = (bx - ax) / (by - ay), right = static_cast<float>(width_);
  const int y0 = static_cast<int>(std::max(0.0F, std::floor(ay)));
  const int y1 = static_cast<int>(std::min(static_cast<float>(height_), std::ceil(by)));
  float x = ax + (std::max(ay, static_cast<float>(y0)) - ay) * slope;
  for (int y = y0; y < y1; ++y) {
    const float high = std::min(static_cast<float>(y + 1), by) - std::max(static_cast<float>(y), ay);
    const float next = x + slope * high, d = way * high;
    const float here = std::clamp(x, 0.0F, right), there = std::clamp(next, 0.0F, right);
    const float l = std::min(here, there), r = std::max(here, there);
    const int first = static_cast<int>(l);
    const int last = std::max(first + 1, static_cast<int>(std::ceil(r)));
    float* const to = edges_.data() + static_cast<std::size_t>(y) * (static_cast<std::size_t>(width_) + 2);
    if (last == first + 1) {
      const float share = 0.5F * (l + r) - static_cast<float>(first);
      to[first] += d * (1.0F - share), to[first + 1] += d * share;
    } else {
      // The part of the row's height that the edge takes on its way through one whole pixel, and how much of
      // the area to its right has been given so far.
      const float per = 1.0F / (r - l);
      float given = 0.0F;
      for (int i = first; i < last; ++i) {
        const float in = std::max(l, static_cast<float>(i)), out = std::min(r, static_cast<float>(i + 1));
        const float part = (out - in) * per;  // of the edge, within this pixel
        const float full = (in - l) * per;    // of it, before
        const float area = full + part * (static_cast<float>(i + 1) - 0.5F * (in + out));
        to[i] += d * (area - given);
        given = area;
      }
      to[last] += d * (1.0F - given);
    }
    const auto line = static_cast<std::size_t>(y);
    first_[line] = std::min(first_[line], first), last_[line] = std::max(last_[line], last);
    x = next;
  }
}

/// The sums, row by row. Between two edges of a large shape nothing changes for hundreds of pixels: where a
/// whole stretch has no edge it is filled at once, or left as it is. Whatever has been in use is zero again
/// afterwards.
void Canvas::fill(float tone) {
  constexpr int kStretch = 16;
  const float now = kFull * std::clamp(tone, 0.0F, 1.0F);
  const auto full = static_cast<std::uint8_t>(now + 0.5F);
  for (int y = 0; y < height_; ++y) {
    const auto line = static_cast<std::size_t>(y);
    if (last_[line] < 0) continue;
    float* const edges = edges_.data() + line * (static_cast<std::size_t>(width_) + 2);
    std::uint8_t* const ink = ink_.data() + line * static_cast<std::size_t>(width_);
    const int from = first_[line], to = std::min(last_[line], width_ - 1);
    if (from <= to) {
      const bool none = shapes_.right <= shapes_.left;
      shapes_ = {none ? from : std::min(shapes_.left, from), none ? y : std::min(shapes_.top, y),
                 none ? to + 1 : std::max(shapes_.right, to + 1),
                 none ? y + 1 : std::max(shapes_.foot, y + 1)};
    }
    float sum = 0.0F;
    for (int x = from; x <= to;) {
      const float part = std::min(1.0F, std::fabs(sum));
      if (const bool whole = part > 0.999F; (whole || part < 0.001F) && x + kStretch <= to) {
        float any = 0.0F;
        for (int i = 0; i < kStretch; ++i) any += std::fabs(edges[x + i]);
        if (any == 0.0F) {
          if (whole) std::fill(ink + x, ink + x + kStretch, full);
          x += kStretch;
          continue;
        }
      }
      sum += edges[x], edges[x] = 0.0F;
      if (const float here = std::min(1.0F, std::fabs(sum)); here > 0.001F) ink[x] = over(ink[x], now, here);
      ++x;
    }
    std::fill(edges + std::max(from, to + 1), edges + last_[line] + 1, 0.0F);  // beyond the picture
    first_[line] = width_ + 2, last_[line] = -1;
  }
}

// ===========================================================================================================
// Pictures of the same size, one over the other
// ===========================================================================================================

/// Where `there` has no ink nothing is cut, so the box around its shapes is all that has to be looked at.
void Canvas::cut(const Canvas& there) {
  if (there.width_ != width_ || there.height_ != height_) return;
  const Box& box = there.shapes_;
  for (int y = box.top; y < box.foot; ++y) {
    const std::size_t row = static_cast<std::size_t>(y) * static_cast<std::size_t>(width_);
    std::uint8_t* const ink = ink_.data() + row;
    const std::uint8_t* const shape = there.ink_.data() + row;
    for (int x = box.left; x < box.right; ++x)
      ink[x] = static_cast<std::uint8_t>(part_of(ink[x], 255U - shape[x]));
  }
}

/// A pixel's middle lies a quarter of one of the light's pixels away from the middle of the nearest one of
/// those: it gets three parts of that and one of the next, in both directions.
void Canvas::add(const Canvas& light, const Canvas& there) {
  if (there.width_ != width_ || there.height_ != height_ || std::abs(2 * light.width_ - width_) > 1 ||
      std::abs(2 * light.height_ - height_) > 1)
    return;
  const Box& box = there.shapes_;
  two_rows_.resize(static_cast<std::size_t>(light.width_));
  const auto row_of = [&light](int j) {
    return light.ink_.data() + static_cast<std::size_t>(std::clamp(j, 0, light.height_ - 1)) *
                                   static_cast<std::size_t>(light.width_);
  };
  const int last = light.width_ - 1;
  for (int y = box.top; y < box.foot; ++y) {
    const std::uint8_t* const near = row_of(y / 2);
    const std::uint8_t* const next = row_of(y % 2 == 0 ? y / 2 - 1 : y / 2 + 1);
    for (int i = box.left / 2 > 0 ? box.left / 2 - 1 : 0; i <= std::min(last, box.right / 2 + 1); ++i)
      two_rows_[static_cast<std::size_t>(i)] = static_cast<std::uint16_t>(3 * near[i] + next[i]);
    const std::uint16_t* const both = two_rows_.data();
    const std::size_t row = static_cast<std::size_t>(y) * static_cast<std::size_t>(width_);
    std::uint8_t* const ink = ink_.data() + row;
    const std::uint8_t* const shape = there.ink_.data() + row;
    for (int x = box.left; x < box.right; ++x) {
      const int i = std::min(last, x / 2), beside = std::clamp(x % 2 == 0 ? i - 1 : i + 1, 0, last);
      const unsigned more = part_of((3U * both[i] + both[beside] + 8U) / 16U, shape[x]);
      ink[x] = static_cast<std::uint8_t>(std::min(255U, ink[x] + more));
    }
  }
}

}  // namespace bdsm::plugin::piano
