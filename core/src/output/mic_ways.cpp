// -- Output / MicWays: beams, their shadows, and the cells that they cover ----------------------------------
// OBJECT:    the search of mic_ways.hpp: cuts of polygons by planes, the cone of a beam, the walk from wall
//            to wall; and a region's share of each cell in a row.
// INVARIANT: that header's.
// ENFORCED:  that header's.
// SEE:       mic_ways.hpp (what the words mean, with a picture).
//
// In double, although the rest of the builder works in floats: a corner that a beam's edge misses by a hair
// decides whether a whole region is there, and the search takes a fiftieth of a table's time.

#include "bdsm/output/mic_ways.hpp"

#include <algorithm>

namespace bdsm::output {

namespace {

// ===========================================================================================================
// Cuts
// ===========================================================================================================

/// Walls that touch do not shade each other: what lies nearer than this to a plane counts as in it [m].
constexpr double kGap = 1e-7;
/// Twice the area of a polygon that is not worth looking at [m^2], and of a shadow.
constexpr double kSmallest = 1e-10, kSmallestShadow = 1e-9;
/// An eye that lies nearer than this to a wall's plane sees it from the side, and nothing of it [m].
constexpr double kEdgeOn = 1e-9;
/// A shadow that leaves less than this part of the lit part covers all of it.
constexpr double kAllDark = 1e-6;

/// One side of a plane: the points p with dot(p, normal) >= least.
struct Half {
  Vec3 normal;         ///< a unit vector, pointing into it
  double least = 0.0;  ///< the plane's place along it [m]
};

/// Keeps the part of `a` that lies in a half of space.
void cut(Polygon& a, const Half& half) noexcept {
  double over[Polygon::kMost];  // how far each corner lies over the plane
  bool some = false, all = true;
  for (int i = 0; i < a.corners; ++i) {
    over[i] = dot(a.corner[i], half.normal) - half.least;
    some = some || over[i] > 0.0;
    all = all && over[i] >= 0.0;
  }
  if (all) return;
  if (!some) {
    a.corners = 0;
    return;
  }
  // Along the edges: a corner on the right side stays, and an edge that crosses the plane is cut there.
  Polygon b;
  for (int i = 0; i < a.corners; ++i) {
    const int j = i + 1 < a.corners ? i + 1 : 0;
    if (over[i] >= 0.0) b.add(a.corner[i]);
    if ((over[i] > 0.0 && over[j] < 0.0) || (over[i] < 0.0 && over[j] > 0.0))
      b.add(a.corner[i] + (over[i] / (over[i] - over[j])) * (a.corner[j] - a.corner[i]));
  }
  if (b.corners < 3) b.corners = 0;
  a.corners = b.corners;
  a.cropped = a.cropped || b.cropped;
  std::copy(b.corner, b.corner + b.corners, a.corner);
}

/// Whether `a` lies outside a half of space, or on its edge.
bool outside(const Polygon& a, const Half& half) noexcept {
  for (int i = 0; i < a.corners; ++i)
    if (dot(a.corner[i], half.normal) > half.least) return false;
  return true;
}

/// Twice the area.
double twice_area(const Polygon& a) noexcept {
  Vec3 sum;
  for (int i = 2; i < a.corners; ++i)
    sum = sum + cross(a.corner[i - 1] - a.corner[0], a.corner[i] - a.corner[0]);
  return length(sum);
}

/// Throws a polygon from the eye on to a wall's plane. It has to lie between the two.
void throw_on(Polygon& a, Vec3 eye, const Wall& wall) noexcept {
  const double height = dot(wall.point - eye, wall.normal);
  for (int i = 0; i < a.corners; ++i) {
    const Vec3 way = a.corner[i] - eye;
    a.corner[i] = eye + (height / dot(way, wall.normal)) * way;
  }
}

/// All that lies behind a polygon, seen from an eye, and before it: the planes through the eye and the edges.
class Cone {
 public:
  /// All of space.
  Cone() noexcept = default;
  /// The cone from the eye through the edges of a convex polygon.
  Cone(Vec3 eye, const Polygon& a) noexcept {
    Vec3 middle;
    for (int i = 0; i < a.corners; ++i) middle = middle + (1.0 / a.corners) * a.corner[i];
    for (int i = 0; i < a.corners; ++i) {
      const Vec3 across = cross(a.corner[i] - eye, a.corner[i + 1 < a.corners ? i + 1 : 0] - eye);
      const double size = length(across);
      if (size < 1e-14) continue;  // an edge of no length
      Half& s = side_[sides_++];   // turned so that the polygon's middle lies inside
      s.normal = (dot(across, middle - eye) > 0.0 ? 1.0 / size : -1.0 / size) * across;
      s.least = dot(eye, s.normal);  // the eye lies on each of these planes
    }
  }
  /// Keeps what of `a` is inside.
  void keep(Polygon& a) const noexcept {
    for (int i = 0; i < sides_ && a.corners > 0; ++i) cut(a, side_[i]);
  }
  /// Whether `a` lies wholly beyond one of the sides. Quick; a polygon that is outside in another way is let
  /// through, and keep() then leaves nothing of it.
  [[nodiscard]] bool misses(const Polygon& a) const noexcept {
    for (int i = 0; i < sides_; ++i)
      if (outside(a, side_[i])) return true;
    return false;
  }

 private:
  Half side_[Polygon::kMost];  ///< one for each edge that has a length
  int sides_ = 0;              ///< how many
};

/// The mirror image of a point in a wall's plane.
Vec3 image_of(Vec3 p, const Wall& wall) noexcept {
  return p - (2.0 * dot(p - wall.point, wall.normal)) * wall.normal;
}

/// The unit normal of a wall, turned towards the eye.
Vec3 towards(Vec3 eye, const Wall& wall) noexcept {
  return (dot(eye - wall.point, wall.normal) > 0.0 ? 1.0 : -1.0) * wall.normal;
}

/// Where the sound goes on behind a mirror: the half of space that the eye does not lie in, for the eye is an
/// image in that mirror.
Half beyond(Vec3 eye, const Wall& mirror) noexcept {
  const Vec3 on = -1.0 * towards(eye, mirror);
  return {on, dot(mirror.point, on) + kGap};
}

// ===========================================================================================================
// Walls with an outline
// ===========================================================================================================

/// Whether an outline's numbers describe convex polygons, a hull and a piece at least, none with more than
/// kMostCorners, and mark each of `walls` walls. One without any numbers does as well: no wall has it.
bool fits(const MicOutline& o, std::size_t walls) noexcept {
  if (o.cut.empty()) return o.corners.empty() && o.corner.empty();
  if (o.cut.size() != walls || o.bites < 0 || o.corners.size() < static_cast<std::size_t>(o.bites) + 2)
    return false;
  std::size_t at = 0;  // the polygon's first number
  for (const double count : o.corners) {
    if (!(count >= 3.0 && count <= MicWays::kMostCorners) || count != std::floor(count)) return false;
    const std::size_t n = static_cast<std::size_t>(count);
    if (o.corner.size() < at + 2 * n) return false;
    const auto corner = [&](std::size_t i, std::size_t axis) { return o.corner[at + 2 * (i % n) + axis]; };
    for (std::size_t i = 0; i < n; ++i) {
      // To the left at every corner, or straight on.
      const double turn = (corner(i + 1, 0) - corner(i, 0)) * (corner(i + 2, 1) - corner(i + 1, 1)) -
                          (corner(i + 1, 1) - corner(i, 1)) * (corner(i + 2, 0) - corner(i + 1, 0));
      if (!(turn > -1e-9)) return false;  // [m^2]; so written that no number is refused too
    }
    at += 2 * n;
  }
  return at == o.corner.size();
}

/// How many polygons an outline has beside its hull: its pieces and its bites.
int parts_of(const MicOutline& o) noexcept { return static_cast<int>(o.corners.size()) - 1; }

}  // namespace

// ===========================================================================================================
// Plan time
// ===========================================================================================================

/// The same for every piano: room for the most that a search may find.
std::size_t MicWays::required_bytes() noexcept {
  return Arena::bytes_for<Wall>(kMostWalls) + Arena::bytes_for<Polygon>(kMostParts) +
         Arena::bytes_for<Met>(kMostWalls) + Arena::bytes_for<Beam>(kBeams) +
         Arena::bytes_for<Kept>(kPolygons) + Arena::bytes_for<Vec3>(kCorners) +
         Arena::bytes_for<MicRegion>(kRegions) + Arena::bytes_for<Outline>(kOutlines) +
         Arena::bytes_for<Edge>(kEdges);
}

/// Each wall is a parallelogram, a corner and the two sides that begin there, or has the outline inside it.
Status MicWays::init(Arena& arena, std::span<const double> corners, const MicOutline& outline) noexcept {
  constexpr std::size_t kNumbers = 9;  // of a wall: a corner and two sides
  const std::size_t count = corners.size() / kNumbers;
  if (count == 0 || count > kMostWalls || corners.size() % kNumbers != 0) return Status::invalid_argument;
  const auto vector = [&](std::size_t wall, std::size_t i) noexcept {
    const std::size_t at = wall * kNumbers + 3 * i;
    return Vec3{corners[at], corners[at + 1], corners[at + 2]};
  };
  for (const double x : corners)
    if (!std::isfinite(x)) return Status::invalid_argument;
  for (std::size_t w = 0; w < count; ++w)
    if (!(length(cross(vector(w, 1), vector(w, 2))) > 1e-6)) return Status::invalid_argument;
  if (!fits(outline, count)) return Status::invalid_argument;
  const auto has_outline = [&](std::size_t w) { return !outline.cut.empty() && outline.cut[w] != 0.0; };
  int parts = 0;
  for (std::size_t w = 0; w < count; ++w) parts += has_outline(w) ? parts_of(outline) : 1;
  if (parts > kMostParts) return Status::invalid_argument;

  walls_ = arena.alloc<Wall>(kMostWalls).data();
  parts_ = arena.alloc<Polygon>(kMostParts).data();
  met_ = arena.alloc<Met>(kMostWalls).data();
  beams_ = arena.alloc<Beam>(kBeams).data();
  kept_ = arena.alloc<Kept>(kPolygons).data();
  corner_ = arena.alloc<Vec3>(kCorners).data();
  regions_ = arena.alloc<MicRegion>(kRegions).data();
  outline_ = arena.alloc<Outline>(kOutlines).data();
  edge_ = arena.alloc<Edge>(kEdges).data();
  if (arena.failed()) return Status::out_of_memory;
  parts = 0;
  for (std::size_t w = 0; w < count; ++w) {
    const Vec3 at = vector(w, 0), one = vector(w, 1), other = vector(w, 2), across = cross(one, other);
    Wall& wall = walls_[w];
    wall = Wall{};
    wall.point = at;
    wall.normal = (1.0 / length(across)) * across;
    wall.first = parts;
    if (!has_outline(w)) {  // one convex polygon, which it shows and hides
      for (const Vec3 p : {at, at + one, at + one + other, at + other}) wall.shape.add(p);
      parts_[parts++] = wall.shape;
      continue;
    }
    // The outline's polygons in this wall's plane: the hull, then the bites, then the pieces. They are kept
    // in another order, the pieces first.
    const Vec3 u = (1.0 / length(one)) * one, v = (1.0 / length(other)) * other;
    wall.bites = outline.bites, wall.pieces = parts_of(outline) - wall.bites;
    std::size_t next = 0;  // the next corner of the outline
    for (int k = 0; k <= parts_of(outline); ++k) {
      Polygon polygon;
      const int n = static_cast<int>(outline.corners[static_cast<std::size_t>(k)]);
      for (int i = 0; i < n; ++i, ++next)
        polygon.add(at + outline.corner[2 * next] * u + outline.corner[2 * next + 1] * v);
      if (k == 0)
        wall.shape = polygon;
      else if (k <= wall.bites)
        parts_[parts + wall.pieces + k - 1] = polygon;
      else
        parts_[parts + k - 1 - wall.bites] = polygon;
    }
    parts += parts_of(outline);
  }
  wall_count_ = static_cast<int>(count);
  count_ = 0;
  return Status::ok;
}

// ===========================================================================================================
// The search
// ===========================================================================================================

/// Breadth first. A beam asks for every wall but the one that it has just left; each wall that it reaches is
/// a beam of the next order, and the board is a region as well.
void MicWays::find(Vec3 place, Vec3 aim) noexcept {
  beam_count_ = kept_count_ = corner_count_ = count_ = outline_count_ = edge_count_ = 0;
  complete_ = true;
  Beam& start = beams_[beam_count_++];
  start = Beam{};
  start.eye = place, start.aim = aim;
  // Order after order: the beams of one order are those that the last order's have made.
  int first = 0;
  for (int reflections = 0; reflections <= kReflections; ++reflections) {
    const bool last = reflections == kReflections;  // these beams make no others: only the board counts
    const int end = beam_count_;
    for (int b = first; b < end; ++b) {
      const Beam& beam = beams_[b];
      look(beam, last);
      for (int m = 0; m < met_count_; ++m) {
        const int to = met_[m].wall;
        if (last && to != 0) break;  // the board is the first wall of all
        const int from = kept_count_;
        if (!reach(beam, m)) continue;
        if (to == 0) keep_region(beam, reflections, from);
        const bool room = beam_count_ < kBeams;
        if (last || !room) {  // nobody asks for these polygons again
          complete_ = complete_ && last;
          forget(from);
          continue;
        }
        Beam& next = beams_[beam_count_++];
        next.eye = image_of(beam.eye, walls_[to]);
        next.aim = beam.aim - (2.0 * dot(beam.aim, walls_[to].normal)) * walls_[to].normal;
        next.wall = to;
        next.first = from, next.polygons = kept_count_ - from;
      }
    }
    first = end;
  }
}

/// What lies outside the cone through the lit part of the last mirror, or before that mirror, is no target
/// of the beam, and does not stand between it and any other.
void MicWays::look(const Beam& beam, bool for_board) noexcept {
  met_count_ = 0;
  if (for_board && beam.wall == 0) return;
  const bool mirrored = beam.wall >= 0;
  const Half on = mirrored ? beyond(beam.eye, walls_[beam.wall]) : Half{};
  const Cone cone = mirrored ? Cone(beam.eye, kept(beam.first)) : Cone();
  for (int w = 0; w < wall_count_; ++w) {
    if (w == beam.wall) continue;
    Met& met = met_[met_count_];
    met.wall = w, met.shape = walls_[w].shape;
    if (mirrored) {
      cut(met.shape, on);
      cone.keep(met.shape);
    }
    if (met.shape.corners > 0)
      ++met_count_;
    else if (for_board && w == 0)
      return;
  }
}

/// The shadows come from three sides; it gives up as soon as nothing of the wall is left.
bool MicWays::reach(const Beam& beam, int index) noexcept {
  const int to = met_[index].wall;
  const Wall& target = walls_[to];
  if (std::abs(dot(beam.eye - target.point, target.normal)) < kEdgeOn) return false;
  const Polygon& lit = met_[index].shape;
  const double whole = twice_area(lit);
  if (whole < kSmallest) return false;

  const Cone cone(beam.eye, lit);
  const int from = kept_count_;
  keep(lit);
  if (kept_count_ == from) return false;  // no room
  const auto all_dark = [&](Polygon& shadow) noexcept {
    cone.keep(shadow);
    return !darken(shadow, beam.eye, target, whole);
  };
  const auto give_up = [&]() noexcept {
    forget(from);
    return false;
  };
  // 1. What was dark on the last mirror has nothing to pass on.
  for (int i = 1; i < beam.polygons; ++i) {
    Polygon shadow = kept(beam.first + i);
    if (cone.misses(shadow)) continue;
    if (all_dark(shadow)) return give_up();
  }
  // 2. What this wall's hull has and the wall has not.
  for (const Polygon& bite : bites(target)) {
    if (cone.misses(bite)) continue;
    Polygon shadow = bite;
    if (all_dark(shadow)) return give_up();
  }
  // 3. The other walls between the last mirror and this one.
  const bool mirrored = beam.wall >= 0;
  const Half on = mirrored ? beyond(beam.eye, walls_[beam.wall]) : Half{};
  const Vec3 up = towards(beam.eye, target);  // from the target to the eye
  const Half before{up, dot(target.point, up) + kGap};
  for (int m = 0; m < met_count_; ++m) {
    if (m == index) continue;
    const Wall& wall = walls_[met_[m].wall];
    if (outside(wall.shape, before) || cone.misses(wall.shape)) continue;
    for (const Polygon& piece : pieces(wall)) {
      if (wall.pieces > 1 && (outside(piece, before) || cone.misses(piece))) continue;
      Polygon shadow = piece;
      cut(shadow, before);
      if (mirrored) cut(shadow, on);
      if (all_dark(shadow)) return give_up();
    }
  }
  return true;
}

/// All that a beam lights may be dark after all; a shadow with hardly any area is none.
bool MicWays::darken(Polygon& shadow, Vec3 eye, const Wall& target, double whole) noexcept {
  if (shadow.corners == 0) return true;
  throw_on(shadow, eye, target);
  const double area = twice_area(shadow);
  if (area > whole * (1.0 - kAllDark)) return false;
  if (area >= kSmallestShadow) keep(shadow);
  return true;
}

/// A polygon that is lost for want of room, or one of its corners, would let sound through or cut it off:
/// complete() tells.
void MicWays::keep(const Polygon& p) noexcept {
  const bool room = kept_count_ < kPolygons && corner_count_ + p.corners <= kCorners;
  complete_ = complete_ && room && !p.cropped;
  if (!room) return;
  kept_[kept_count_++] = {corner_count_, p.corners};
  std::copy(p.corner, p.corner + p.corners, corner_ + corner_count_);
  corner_count_ += p.corners;
}

/// A copy to work with.
Polygon MicWays::kept(int i) const noexcept {
  Polygon p;
  p.corners = kept_[i].corners;
  std::copy(corner_ + kept_[i].first, corner_ + kept_[i].first + p.corners, p.corner);
  return p;
}

/// The last ones kept are the first to go.
void MicWays::forget(int first) noexcept {
  if (first < kept_count_) corner_count_ = kept_[first].first;
  kept_count_ = std::min(kept_count_, first);
}

// ===========================================================================================================
// Regions, and the cells that they cover
// ===========================================================================================================

/// A region is its eye and the outlines of its polygons: the lit part first, then the shadows on it.
void MicWays::keep_region(const Beam& beam, int reflections, int first) noexcept {
  const int polygons = kept_count_ - first;
  if (count_ == kRegions || outline_count_ + polygons > kOutlines) {
    complete_ = false;
    return;
  }
  complete_ = complete_ && polygons - 1 <= kMostGaps;  // cover() might have to leave some shadows out
  MicRegion& r = regions_[count_++];
  r.eye = beam.eye, r.aim = beam.aim;
  r.side = beam.eye.z > walls_[0].point.z ? 1.0F : -1.0F;
  r.reflections = reflections;
  r.first = outline_count_, r.polygons = polygons;
  for (int i = 0; i < polygons; ++i) keep_outline(first + i);
  r.from = outline_[r.first].from, r.to = outline_[r.first].to;
}

/// Edges are kept as y over x, from their left end on, which is all that cross_lines() asks for.
void MicWays::keep_outline(int i) noexcept {
  Outline& o = outline_[outline_count_++];
  o.first = edge_count_, o.edges = 0;
  double from = 1e30, to = -1e30;
  const Vec3* const corner = corner_ + kept_[i].first;
  const int corners = kept_[i].corners;
  for (int k = 0; k < corners; ++k) {
    Vec3 a = corner[k], b = corner[k + 1 < corners ? k + 1 : 0];
    from = std::min(from, a.x), to = std::max(to, a.x);
    if (a.x > b.x) std::swap(a, b);
    const float start = static_cast<float>(a.x), end = static_cast<float>(b.x);
    if (!(start < end)) continue;  // along y: no line crosses it
    if (edge_count_ == kEdges) {
      complete_ = false;
      break;
    }
    edge_[edge_count_++] = {start, end, static_cast<float>(a.y),
                            static_cast<float>((b.y - a.y) / (b.x - a.x))};
    ++o.edges;
  }
  o.from = static_cast<float>(from), o.to = static_cast<float>(to);
}

/// Written without branches, so that the compiler works on the four lines at once.
void MicWays::cross_lines(const Outline& outline, const float (&x)[kLines], float (&lo)[kLines],
                          float (&hi)[kLines]) const noexcept {
  constexpr float kFar = 1e9F;
  for (int l = 0; l < kLines; ++l) lo[l] = kFar, hi[l] = -kFar;
  // Two edges of a convex polygon cross each line. All of them are asked, for the four lines at once.
  for (int e = outline.first; e < outline.first + outline.edges; ++e) {
    const Edge& edge = edge_[e];
    for (int l = 0; l < kLines; ++l) {
      const bool here = x[l] >= edge.from && x[l] < edge.to;
      const float y = edge.at + edge.slope * (x[l] - edge.from);
      const float low = here ? y : kFar, high = here ? y : -kFar;
      lo[l] = low < lo[l] ? low : lo[l];
      hi[l] = high > hi[l] ? high : hi[l];
    }
  }
}

namespace {

/// Adds a stretch of a line to the cells that it runs through. `off_x`: the line's place in its row, from the
/// row's middle [cells].
void add_stretch(MicCover& c, int cells, float off_x, float from, float to) noexcept {
  constexpr float kShare = 1.0F / MicWays::kLines;  // of a cell, that one line stands for
  const int first = static_cast<int>(from), last = std::min(static_cast<int>(to), cells - 1);
  const auto part = [&](int cell, float a, float b) noexcept {
    const float w = kShare * (b - a);
    c.share[cell] += w;
    c.off_x[cell] += off_x * w;
    c.off_y[cell] += (0.5F * (a + b) - static_cast<float>(cell) - 0.5F) * w;
  };
  if (first == last) {
    part(first, from, to);
    return;
  }
  part(first, from, static_cast<float>(first + 1));
  part(last, static_cast<float>(last), to);
  for (int cell = first + 1; cell < last; ++cell)
    c.share[cell] += kShare, c.off_x[cell] += kShare * off_x;  // whole cells, whose middles are their own
}

/// Where the shadows lie on one line of a row, in the order in which they begin [cells].
struct Gaps {
  static constexpr int kMost = MicWays::kMostGaps;  ///< room for so many on one line
  float from[kMost], to[kMost];                     ///< each one's stretch
  int count = 0;                                    ///< how many

  /// One more, put in its place. Dropped if there is no room.
  void add(float a, float b) noexcept {
    if (count == kMost) return;
    int i = count++;
    for (; i > 0 && from[i - 1] > a; --i) from[i] = from[i - 1], to[i] = to[i - 1];
    from[i] = a, to[i] = b;
  }
};

}  // namespace

/// Lines, shadows on them, and what is left: the overview's "Cells" in four steps.
void MicWays::cover(const MicRegion& region, int row, float dx, float dy, int cells,
                    MicCover& c) const noexcept {
  c.first = cells, c.last = 0;
  const float start = static_cast<float>(row) * dx, end = start + dx;
  if (region.to <= start || region.from >= end) return;
  // 1. The four lines, and where each enters and leaves the lit part.
  float x[kLines], off[kLines], lo[kLines], hi[kLines];
  for (int l = 0; l < kLines; ++l) {
    off[l] = (static_cast<float>(l) + 0.5F) / kLines - 0.5F;
    x[l] = (static_cast<float>(row) + 0.5F + off[l]) * dx;
  }
  cross_lines(outline_[region.first], x, lo, hi);
  const float per_meter = 1.0F / dy, most = static_cast<float>(cells);
  float low = most, high = 0.0F;
  for (int l = 0; l < kLines; ++l) {
    lo[l] = std::max(lo[l] * per_meter, 0.0F), hi[l] = std::min(hi[l] * per_meter, most);
    if (lo[l] < hi[l]) low = std::min(low, lo[l]), high = std::max(high, hi[l]);
  }
  if (!(low < high)) return;
  c.first = static_cast<int>(low), c.last = std::min(static_cast<int>(high) + 1, cells);
  for (float* const a : {c.share, c.off_x, c.off_y}) std::fill(a + c.first, a + c.last, 0.0F);

  // 2. The shadows on these lines.
  Gaps gaps[kLines];
  for (int i = 1; i < region.polygons; ++i) {
    const Outline& shadow = outline_[region.first + i];
    if (shadow.to <= start || shadow.from >= end) continue;
    float a[kLines], b[kLines];
    cross_lines(shadow, x, a, b);
    for (int l = 0; l < kLines; ++l)
      if (a[l] < b[l]) gaps[l].add(a[l] * per_meter, b[l] * per_meter);
  }

  // 3. What is left of each line, to its cells.
  for (int l = 0; l < kLines; ++l) {
    float next = lo[l];  // the line is lit from here on, until the next shadow
    for (int g = 0; g < gaps[l].count && next < hi[l]; ++g) {
      if (gaps[l].from[g] > next) add_stretch(c, cells, off[l], next, std::min(gaps[l].from[g], hi[l]));
      next = std::max(next, gaps[l].to[g]);
    }
    if (next < hi[l]) add_stretch(c, cells, off[l], next, hi[l]);
  }

  // 4. Sums of places times shares into middles.
  for (int cell = c.first; cell < c.last; ++cell) {
    const float v = 1.0F / std::max(c.share[cell], 1e-6F);
    c.off_x[cell] *= v, c.off_y[cell] *= v;
  }
}

}  // namespace bdsm::output
