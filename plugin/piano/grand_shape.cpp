// -- Plugin / GrandShape: its lines, from the piano's numbers -----------------------------------------------
// OBJECT:    shape_of(), lies_within() (grand_shape.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as grand_shape.hpp says.
// SEE:       grand_shape.hpp (the picture of them).

#include "grand_shape.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "piano_drawing.hpp"

namespace bdsm::plugin::piano {

namespace {

constexpr int kAlong = 50, kAcross = 54;  ///< how many lines lie on a board, each way
constexpr float kRim = static_cast<float>(kRimM);

/// Millimeters in meters.
Place meters(const DrawnPoint& p) noexcept {
  return {0.001F * static_cast<float>(p.x), 0.001F * static_cast<float>(p.y)};
}
/// How far apart.
float apart(Place a, Place b) noexcept { return std::hypot(a.x - b.x, a.y - b.y); }

/// `count` lines straight over the board at even distances: along x, or across. In a corner they get so short
/// that one would take them for specks: those are left out.
std::vector<GrandShape::Ripple> ripples(const GrandShape& piano, bool along, int count) {
  std::vector<GrandShape::Ripple> lines;
  const float all = along ? piano.broad : piano.tail;
  const auto at = [along](Place p) { return along ? p.y : p.x; };
  const auto on = [along](Place p) { return along ? p.x : p.y; };
  for (int i = 0; i < count; ++i) {
    const float w = (static_cast<float>(i) + 0.5F) / static_cast<float>(count) * all;
    float from = 1e9F, to = -1e9F;
    for (std::size_t a = 0, b = piano.edge.size() - 1; a < piano.edge.size(); b = a++) {
      const Place p = piano.edge[a], q = piano.edge[b];
      if ((at(p) > w) == (at(q) > w)) continue;
      const float x = on(p) + (on(q) - on(p)) * (w - at(p)) / (at(q) - at(p));
      from = std::min(from, x), to = std::max(to, x);
    }
    if (to - from > 0.15F) lines.push_back({w, from, to});
  }
  return lines;
}

/// The board's edge behind its front, from the bass corner round the tail to the treble's. The front itself
/// is a slanting line from the bass corner to the treble one; what lies near it is not the case's.
std::vector<Place> behind_the_front(const GrandShape& piano) {
  float corner = 1e9F;  // the front's x at the bass side
  for (const Place& p : piano.edge)
    if (p.y < 0.02F) corner = std::min(corner, p.x);
  std::vector<Place> round{{corner, 0.0F}};
  const auto add = [&round](Place p) {
    if (apart(p, round.back()) > 1e-4F) round.push_back(p);
  };
  for (const Place& p : piano.edge)
    if (p.x - corner * (1.0F - p.y / piano.broad) > 0.045F) add(p);
  add({0.0F, piano.broad});
  return round;
}

/// From the drawing's numbers.
GrandShape made(PianoModel model) {
  const PianoDrawing& drawing = drawing_of(model);
  GrandShape it;
  it.model = model;
  it.long_m = 0.001F * static_cast<float>(drawing.long_mm);
  for (const DrawnPoint& p : drawing.outline) {
    it.edge.push_back(meters(p));
    it.tail = std::max(it.tail, it.edge.back().x), it.broad = std::max(it.broad, it.edge.back().y);
  }
  it.front = it.tail + kRim - it.long_m;
  it.middle = {0.5F * (it.front + it.tail), 0.5F * it.broad};
  for (std::size_t k = 0; k < it.strings.size(); ++k) {
    const DrawnString& s = drawing.strings[k];
    const Place agraffe = meters(s.agraffe), bridge = meters(s.bridge);
    it.strings[k] = {agraffe, bridge, apart(agraffe, bridge), s.count};
    it.longest = std::max(it.longest, it.strings[k].long_m), it.all_strings += s.count;
  }

  // The case: a rim's thickness outside of the edge, at a right angle to it.
  const std::vector<Place> round = behind_the_front(it);
  it.rim.push_back({it.front, -kRim});
  for (std::size_t i = 0; i < round.size(); ++i) {
    const Place a = round[i == 0 ? 0 : i - 1], b = round[std::min(i + 1, round.size() - 1)];
    const float dx = b.x - a.x, dy = b.y - a.y, n = std::hypot(dx, dy);
    it.rim.push_back({round[i].x + kRim * dy / n, round[i].y - kRim * dx / n});
  }
  it.rim.push_back({it.front, it.broad + kRim});
  it.lid.push_back({0.0F, 0.0F});
  it.lid.insert(it.lid.end(), round.begin(), round.end());
  it.along = ripples(it, true, kAlong), it.across = ripples(it, false, kAcross);
  return it;
}

}  // namespace

/// By how often a line from `p` toward +x crosses the edge.
bool lies_within(const std::vector<Place>& corners, Place p) noexcept {
  bool in = false;
  for (std::size_t i = 0, j = corners.size() - 1; i < corners.size(); j = i++) {
    const Place a = corners[i], b = corners[j];
    if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) in = !in;
  }
  return in;
}

/// Each is made when it is first asked for.
const GrandShape& shape_of(PianoModel model) {
  static const GrandShape kFirst = made(PianoModel::grand_211), kSecond = made(PianoModel::grand_274);
  return model == PianoModel::grand_274 ? kSecond : kFirst;
}

}  // namespace bdsm::plugin::piano
