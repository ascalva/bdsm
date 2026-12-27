// -- Tests / MicWays: the straight ways from a microphone to the board --------------------------------------
// OBJECT:    output/mic_ways.hpp: which parts of the board each history of reflections reaches, and what they
//            cover of a grid's cells.
// INVARIANT: the regions agree with the ways of single points, which are followed here one by one from their
//            definition, for places over, beside, before and under the piano.
// ENFORCED:  ctest, from this file.
// SEE:       mic_ways.hpp (the picture and the words); ADR-0007 3.2.
//
// Two pianos: one whose board fills its rectangle, and one with a bent side (mic_walls_fixture.hpp).
//
// The other way to find them. For a point P of the board and a list of walls, w1 first after the microphone,
// the way is unfolded: with I0 the microphone and Ii the image of I(i-1) in wall wi, the way arrives at P
// along the line from Im. It is followed backwards from there: it must come from wm at a point inside its
// edges, on the side of wm that the image does not lie on, meet nothing in between, and so on to the
// microphone. That takes a thousand times as long and needs none of the polygons, cones and shadows that
// could be wrong.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/output/mic_ways.hpp"
#include "bdsm/rt/arena.hpp"

#include "mic_walls_fixture.hpp"

namespace {

using bdsm::HeapArena;
using bdsm::Status;
using bdsm::output::MicCover;
using bdsm::output::MicOutline;
using bdsm::output::MicRegion;
using bdsm::output::MicWays;
using bdsm::output::Vec3;
using mic_fixture::bent_piano;
using mic_fixture::box_piano;
using mic_fixture::MadeWalls;

constexpr double kLong = mic_fixture::kBoardLong, kWide = mic_fixture::kBoardWide;  ///< the board's [m]

/// The ways for one place, and the memory that they live in.
struct Made {
  explicit Made(const std::vector<double>& walls, const MicOutline& outline = {})
      : memory(MicWays::required_bytes()) {
    status = ways.init(memory, walls, outline);
  }
  explicit Made(const MadeWalls& w) : Made(w.corner, w.outline()) {}
  HeapArena memory;
  MicWays ways;
  Status status;
};

/// A row of cells' cover, with its memory.
struct Row {
  explicit Row(int cells) : share(static_cast<std::size_t>(cells)), x(share), y(share) {
    c.share = share.data(), c.off_x = x.data(), c.off_y = y.data();
  }
  std::vector<float> share, x, y;
  MicCover c;
};

/// The walls as the test knows them: from the list of corners and sides, and from the outline itself.
class Known {
 public:
  explicit Known(const MadeWalls& walls) : made_(walls) {
    for (std::size_t w = 0; w < made_.corner.size() / 9; ++w) {
      const double* const x = &made_.corner[9 * w];
      const Vec3 one{x[3], x[4], x[5]}, other{x[6], x[7], x[8]}, across = cross(one, other);
      const double a = length(one), b = length(other);
      plane_.push_back({{x[0], x[1], x[2]},
                        (1.0 / a) * one,
                        (1.0 / b) * other,
                        (1.0 / length(across)) * across,
                        a,
                        b,
                        !made_.cut.empty() && made_.cut[w] != 0.0});
    }
  }
  [[nodiscard]] int count() const { return static_cast<int>(plane_.size()); }
  /// The mirror image of p in wall w.
  [[nodiscard]] Vec3 image(int w, Vec3 p) const {
    const Plane& plane = at(w);
    return p - (2.0 * dot(p - plane.corner, plane.across)) * plane.across;
  }
  /// Where wall w is hit by the line from a to b, as the part of the way from a: 0 at a, 1 at b. Negative if
  /// it is not hit inside its edges.
  [[nodiscard]] double hit(int w, Vec3 a, Vec3 b) const {
    const Plane& plane = at(w);
    const double from = dot(a - plane.corner, plane.across), to = dot(b - plane.corner, plane.across);
    if (from == to) return -1.0;
    const double part = from / (from - to);
    const Vec3 p = a + part * (b - a) - plane.corner;
    const double u = dot(p, plane.one), v = dot(p, plane.other);
    const bool in = plane.cut ? made_.holds(u, v) : u >= 0.0 && u <= plane.a && v >= 0.0 && v <= plane.b;
    return in ? part : -1.0;
  }
  /// Whether anything stands between a and b but the walls numbered `one` and `other`, on which they lie.
  [[nodiscard]] bool blocked(Vec3 a, Vec3 b, int one, int other) const {
    for (int w = 0; w < count(); ++w) {
      if (w == one || w == other) continue;
      const double part = hit(w, a, b);
      if (part > 1e-9 && part < 1.0 - 1e-9) return true;
    }
    return false;
  }

 private:
  /// A wall's corner, the directions of its sides and the one across, the sides' lengths, and whether it has
  /// the outline.
  struct Plane {
    Vec3 corner, one, other, across;
    double a, b;
    bool cut;
  };
  [[nodiscard]] const Plane& at(int w) const { return plane_[static_cast<std::size_t>(w)]; }
  MadeWalls made_;
  std::vector<Plane> plane_;
};

/// One way that reaches the point: the image that it seems to come from, and how often it was reflected.
struct Way {
  Vec3 eye;
  int reflections;
};

/// All free ways from the microphone to the point p in the plane of the board with up to `most` reflections:
/// every list of walls is tried. None if the board does not reach as far as p.
std::vector<Way> free_ways(const Known& walls, Vec3 mic, Vec3 p, int most) {
  std::vector<Way> out;
  if (walls.hit(0, p + Vec3{0.0, 0.0, 1.0}, p - Vec3{0.0, 0.0, 1.0}) < 0.0) return out;
  std::vector<int> list;         // the walls, in the order in which the sound meets them
  std::vector<Vec3> image{mic};  // the microphone's images: image[i] after i mirrors
  const auto free = [&]() {
    // Backwards from p: `at` is the end of the leg, `last` the wall that it lies on.
    Vec3 at = p;
    int last = 0;
    for (std::size_t i = list.size(); i-- > 0;) {
      const double part = walls.hit(list[i], image[i + 1], at);
      if (!(part > 0.0 && part < 1.0 - 1e-12)) return false;  // it does not pass through the mirror
      const Vec3 from = image[i + 1] + part * (at - image[i + 1]);
      if (walls.blocked(from, at, list[i], last)) return false;
      at = from, last = list[i];
    }
    return !walls.blocked(mic, at, -1, last);
  };
  const auto go = [&](auto&& self) -> void {
    const bool here = list.empty() || list.back() != 0;  // the board does not send sound to itself
    if (here && free()) out.push_back({image.back(), static_cast<int>(list.size())});
    if (static_cast<int>(list.size()) == most) return;
    for (int w = 0; w < walls.count(); ++w) {
      if (!list.empty() && list.back() == w) continue;
      const Vec3 eye = walls.image(w, image.back());
      list.push_back(w);
      image.push_back(eye);
      self(self);
      list.pop_back(), image.pop_back();
    }
  };
  go(go);
  return out;
}

/// The places of the test: over the strings, under the open lid, beside, far in front, at the player's head,
/// behind the lid, and under the board.
const std::vector<Vec3> kPlaces{{0.90, 0.70, 0.30}, {1.70, 0.30, 0.25},  {1.05, 1.90, 0.55},
                                {1.30, 3.60, 0.82}, {-0.45, 0.72, 0.45}, {0.40, -1.40, 1.00},
                                {1.00, 0.70, -0.40}};

}  // namespace

// A point's ways, one by one, against the regions that hold it. A region is asked through its cover of a cell
// of a millimeter: 1 inside, 0 outside, and in between where an edge runs through; those points are left out.
// Two histories may share an image (two walls at right angles, in either order), so the ways are counted for
// each image.
TEST_CASE("a point is in a region when its way is free", "[mic_ways]") {
  constexpr int kMost = 3;        // reflections; every list of up to three of the walls is tried
  constexpr double kCell = 1e-3;  // [m]
  constexpr int kPoints = 60;
  const bool bent = GENERATE(false, true);
  CAPTURE(bent);
  const MadeWalls walls = bent ? bent_piano() : box_piano();
  const Known known(walls);
  Made m(walls);
  REQUIRE(m.status == Status::ok);
  std::mt19937 dice(11);
  const auto part = [&] { return static_cast<double>(dice()) / 4294967296.0; };
  const int cells = static_cast<int>(kWide / kCell);
  Row row(cells);
  int looked = 0, found = 0;
  for (const Vec3 place : kPlaces) {
    CAPTURE(place.x, place.y, place.z);
    m.ways.find(place, {0.0, 0.0, -1.0});
    REQUIRE(m.ways.complete());
    for (int n = 0; n < kPoints; ++n) {
      const int i = static_cast<int>(part() * kLong / kCell), j = static_cast<int>(part() * cells);
      const Vec3 p{(i + 0.5) * kCell, (j + 0.5) * kCell, 0.0};
      const std::vector<Way> ways = free_ways(known, place, p, kMost);
      // the images of both lists, each once
      std::vector<Vec3> eyes;
      const auto know = [&](Vec3 eye) {
        for (const Vec3 e : eyes)
          if (length(e - eye) < 1e-6) return;
        eyes.push_back(eye);
      };
      for (const Way& w : ways) know(w.eye);
      std::vector<float> inside;  // for each region of so few reflections that covers something here
      std::vector<Vec3> of;
      bool on_an_edge = false;
      for (const MicRegion& r : m.ways.regions()) {
        if (r.reflections > kMost) continue;
        m.ways.cover(r, i, static_cast<float>(kCell), static_cast<float>(kCell), cells, row.c);
        const float share =
            j >= row.c.first && j < row.c.last ? row.share[static_cast<std::size_t>(j)] : 0.0F;
        if (share < 1e-4F) continue;
        on_an_edge = on_an_edge || share < 1.0F - 1e-4F;
        inside.push_back(share), of.push_back(r.eye), know(r.eye);
      }
      if (on_an_edge) continue;
      ++looked;
      for (const Vec3 eye : eyes) {
        CAPTURE(p.x, p.y, eye.x, eye.y, eye.z);
        int by_points = 0, by_regions = 0;
        for (const Way& w : ways) by_points += length(w.eye - eye) < 1e-6 ? 1 : 0;
        for (const Vec3 e : of) by_regions += length(e - eye) < 1e-6 ? 1 : 0;
        CHECK(by_points == by_regions);
        found += by_points;
      }
    }
  }
  CHECK(looked > 350);  // of 420: the edges take the rest
  CHECK(found > 1000);  // some three to four ways a point
}

// The cover of all cells times a cell's size is the region's area. Here the regions are known: a microphone
// over an endless board sees all of it, once, and a small plate between them takes a shadow out. So the
// middle of what is lit is known in every cell as well.
TEST_CASE("the cells of a region add up to its area", "[mic_ways]") {
  // A plate of 20 x 10 cm half-way between: its shadow is 40 x 20 cm.
  Made m({0, 0, 0, 2.0, 0, 0, 0, 1.0, 0, 0.85, 0.42, 0.5, 0.2, 0, 0, 0, 0.1, 0});
  REQUIRE(m.status == Status::ok);
  m.ways.find({0.95, 0.47, 1.0}, {0.0, 0.0, -1.0});
  REQUIRE(m.ways.complete());
  const MicRegion& straight = m.ways.regions()[0];
  CHECK(straight.reflections == 0);
  CHECK(straight.side == 1.0F);
  for (const int nx : {48, 100}) {
    CAPTURE(nx);
    const int ny = nx / 2;
    const float dx = 2.0F / static_cast<float>(nx), dy = 1.0F / static_cast<float>(ny);
    Row row(ny);
    double area = 0.0, x = 0.0, y = 0.0;   // of what is lit: its size, and its middle
    double most_off = 0.0, largest = 0.0;  // the middle in a cell, against the true one [cells]
    // How much of the shadow, from a to b, lies in the cell from `at` to `at + 1`, and the middle of that
    // part.
    const auto dark = [](double a, double b, int at) -> std::array<double, 2> {
      const double from = std::max(a, static_cast<double>(at)), to = std::min(b, at + 1.0);
      return {std::max(to - from, 0.0), 0.5 * (from + to) - at - 0.5};
    };
    for (int i = 0; i < nx; ++i) {
      m.ways.cover(straight, i, dx, dy, ny, row.c);
      for (int j = row.c.first; j < row.c.last; ++j) {
        const auto at = static_cast<std::size_t>(j);
        const double s = static_cast<double>(row.share[at] * dx * dy);
        CHECK((row.share[at] >= 0.0F && row.share[at] <= 1.0001F));
        area += s;
        x += s * (i + 0.5 + static_cast<double>(row.x[at])) * static_cast<double>(dx);
        y += s * (j + 0.5 + static_cast<double>(row.y[at])) * static_cast<double>(dy);
        const auto [wide, x_middle] = dark(0.75 * nx / 2.0, 1.15 * nx / 2.0, i);
        const auto [high, y_middle] = dark(0.37 * ny, 0.57 * ny, j);
        const double left = 1.0 - wide * high;
        if (left < 0.1) continue;
        const double right_x = -wide * high * x_middle / left, right_y = -wide * high * y_middle / left;
        most_off = std::max({most_off, std::abs(static_cast<double>(row.x[at]) - right_x),
                             std::abs(static_cast<double>(row.y[at]) - right_y)});
        largest = std::max({largest, std::abs(right_x), std::abs(right_y)});
      }
    }
    CHECK(largest > 0.24);  // the shadow's edges run through the middles of cells
    // The four lines see an edge along y to within an eighth of a cell, and the middle moves half as far.
    CHECK(most_off < 0.063);
    // 2 m^2 less 0.08; the shadow lies round (0.95, 0.47), so the middle of the rest moves the other way. The
    // four lines of a row see an edge along y to within an eighth of a cell.
    const double lit = 1.92;
    CHECK(std::abs(area - lit) < 0.25 * 0.2 * static_cast<double>(dx) + 1e-5);
    CHECK(std::abs(x / area - (2.0 * 1.0 - 0.08 * 0.95) / lit) < 0.1 * static_cast<double>(dx));
    CHECK(std::abs(y / area - (2.0 * 0.5 - 0.08 * 0.47) / lit) < 0.1 * static_cast<double>(dx));
  }
}

// A wall with an outline shows what its hull has less the bites, and hides what its pieces cover: over the
// bent board alone, all of it is seen and nothing else; a plate of the same form half-way to a large board
// throws its form on to that, twice as long and twice as wide.
TEST_CASE("a bent wall shows and hides its own form", "[mic_ways]") {
  const MadeWalls bent = bent_piano();
  double form = 0.0;  // the outline's area [m^2]
  for (std::size_t i = 0, n = bent.line.size(); i < n; i += 2)
    form += 0.5 * (bent.line[i] * bent.line[(i + 3) % n] - bent.line[(i + 2) % n] * bent.line[i + 1]);
  const bool hides = GENERATE(false, true);
  CAPTURE(hides);
  const double wide = hides ? 6.0 : kWide, deep = hides ? 8.0 : kLong;
  std::vector<double> walls{0, 0, 0, deep, 0, 0, 0, wide, 0}, cut{1.0};
  if (hides) walls.insert(walls.end(), {1.5, 1.2, 0.5, kLong, 0, 0, 0, kWide, 0}), cut = {0.0, 1.0};
  MicOutline outline = bent.outline();
  outline.cut = cut;
  Made m(walls, outline);
  REQUIRE(m.status == Status::ok);
  m.ways.find({2.4, 1.9, 1.0}, {0.0, 0.0, -1.0});
  REQUIRE(m.ways.complete());
  const MicRegion& straight = m.ways.regions()[0];
  REQUIRE(straight.reflections == 0);
  constexpr double kCell = 0.01;  // [m]
  Row row(static_cast<int>(wide / kCell));
  double area = 0.0, worst = 0.0;
  for (int i = 0; i < static_cast<int>(deep / kCell); ++i) {
    m.ways.cover(straight, i, static_cast<float>(kCell), static_cast<float>(kCell),
                 static_cast<int>(row.share.size()), row.c);
    for (int j = 0; j < static_cast<int>(row.share.size()); ++j) {
      const bool in = j >= row.c.first && j < row.c.last;
      const double share = in ? static_cast<double>(row.share[static_cast<std::size_t>(j)]) : 0.0;
      area += share * kCell * kCell;
      // A cell whose corners all lie on the same side of the edge is lit altogether or not at all.
      int corners = 0;
      for (const double x : {i * kCell, (i + 1) * kCell})
        for (const double y : {j * kCell, (j + 1) * kCell}) {
          const double u = hides ? 0.5 * (x + 2.4) - 1.5 : x, v = hides ? 0.5 * (y + 1.9) - 1.2 : y;
          corners += bent.holds(u, v) ? 1 : 0;
        }
      if (corners == 0) worst = std::max(worst, std::abs(share - (hides ? 1.0 : 0.0)));
      if (corners == 4) worst = std::max(worst, std::abs(share - (hides ? 0.0 : 1.0)));
    }
  }
  CHECK(std::abs(area - (hides ? deep * wide - 4.0 * form : form)) < 0.002);
  CHECK(worst < 0.3);  // a corner of the outline may stick into a cell between its corners
}

// Under the shut lid, or with many walls, there may be more than there is room for. Here nothing is short,
// and the counts stay where the room was measured.
TEST_CASE("the piano's places have room to spare", "[mic_ways]") {
  Made m(GENERATE(false, true) ? bent_piano() : box_piano());
  REQUIRE(m.status == Status::ok);
  REQUIRE(m.memory.used() == MicWays::required_bytes());
  std::size_t most = 0;
  for (const Vec3 place : kPlaces) {
    m.ways.find(place, {0.0, 0.0, -1.0});
    CHECK(m.ways.complete());
    most = std::max(most, m.ways.regions().size());
    int before = 0;  // the regions come in the order of their reflections
    for (const MicRegion& r : m.ways.regions()) {
      CHECK(r.reflections >= before);
      before = r.reflections;
    }
  }
  CHECK(most > 200);
  CHECK(most < static_cast<std::size_t>(MicWays::kRegions) / 2);
}

// As many walls as there may be, all but two in a ring round the board and one as a roof, send the sound to
// and fro in more ways than there is room for. The search ends, says that it is not complete, and has what it
// had found first.
TEST_CASE("no room is said", "[mic_ways]") {
  std::vector<double> walls{0, 0, 0, 2, 0, 0, 0, 2, 0};
  constexpr int kRing = MicWays::kMostWalls - 2;
  const double wide = 3.2 * std::tan(3.141592653589793 / kRing);  // they close a ring of radius 1.6
  for (int i = 0; i < kRing; ++i) {
    const double a = 6.283185307179586 * i / kRing, tx = -std::sin(a), ty = std::cos(a);
    const double x = 1.0 + 1.6 * std::cos(a) - 0.5 * wide * tx, y = 1.0 + 1.6 * std::sin(a) - 0.5 * wide * ty;
    walls.insert(walls.end(), {x, y, -0.5, wide * tx, wide * ty, 0.0, 0.0, 0.0, 6.5});
  }
  walls.insert(walls.end(), {-2, -2, 6, 6, 0, 0, 0, 6, 0.4});  // not quite level
  Made m(walls);
  REQUIRE(m.status == Status::ok);
  m.ways.find({1.1, 0.8, 1.0}, {0.0, 0.0, -1.0});
  CHECK_FALSE(m.ways.complete());
  REQUIRE(!m.ways.regions().empty());
  CHECK(m.ways.regions()[0].reflections == 0);
  m.ways.find({1.0, 1.0, -3.0}, {0.0, 0.0, 1.0});  // the next place begins anew
  CHECK(m.ways.regions()[0].side == -1.0F);
}

// Lists of corners that make no wall, or more walls than there is room for, and an arena that is too small.
TEST_CASE("walls that are none are refused", "[mic_ways]") {
  CHECK(Made(std::vector<double>{}).status == Status::invalid_argument);
  CHECK(Made({0, 0, 0, 1, 0, 0, 0, 1}).status == Status::invalid_argument);     // eight numbers
  CHECK(Made({0, 0, 0, 1, 0, 0, 2, 0, 0}).status == Status::invalid_argument);  // no area
  constexpr double kNone = std::numeric_limits<double>::quiet_NaN();
  CHECK(Made({0, 0, 0, 1, 0, 0, 0, kNone, 0}).status == Status::invalid_argument);  // a side that is none
  CHECK(Made({kNone, 0, 0, 1, 0, 0, 0, 1, 0}).status == Status::invalid_argument);  // and a corner
  std::vector<double> many;
  for (int w = 0; w <= MicWays::kMostWalls; ++w) many.insert(many.end(), {0, 0, 0.1 * w, 1, 0, 0, 0, 1, 0});
  CHECK(Made(many).status == Status::invalid_argument);
  many.resize(9 * static_cast<std::size_t>(MicWays::kMostWalls));
  CHECK(Made(many).status == Status::ok);
  HeapArena small(MicWays::required_bytes() - 64);
  MicWays ways;
  CHECK(ways.init(small, box_piano().corner) == Status::out_of_memory);
}

// An outline whose numbers do not fit together would send the search to polygons that are none.
TEST_CASE("an outline that is none is refused", "[mic_ways]") {
  const MadeWalls good = bent_piano();
  REQUIRE(Made(good).status == Status::ok);
  const auto refused = [&](auto&& spoil) {
    MadeWalls w = good;
    spoil(w);
    return Made(w).status == Status::invalid_argument;
  };
  CHECK(refused([](MadeWalls& w) { w.cut.pop_back(); }));      // a wall without a mark
  CHECK(refused([](MadeWalls& w) { w.cut.clear(); }));         // an outline that no wall can have
  CHECK(refused([](MadeWalls& w) { w.bites = 4; }));           // no piece is left
  CHECK(refused([](MadeWalls& w) { w.bites = -1; }));          //
  CHECK(refused([](MadeWalls& w) { w.corners[1] = 2.0; }));    // a polygon with two corners
  CHECK(refused([](MadeWalls& w) { w.corners[1] = 3.5; }));    //
  CHECK(refused([](MadeWalls& w) { w.corners[0] = 1e9; }));    // or with too many
  CHECK(refused([](MadeWalls& w) { w.corners.pop_back(); }));  // corners that belong to none
  CHECK(refused([](MadeWalls& w) { w.polygon.pop_back(); }));  // a corner with one number
  CHECK(refused([](MadeWalls& w) { std::swap(w.polygon[0], w.polygon[4]); }));  // not convex
  CHECK(refused([](MadeWalls& w) { w.polygon[7] = std::numeric_limits<double>::quiet_NaN(); }));
  // A hull with as many corners as a polygon may have, and with one more.
  const auto round = [](MadeWalls& w, int corners) {
    w.corners[0] = corners;
    w.polygon.erase(w.polygon.begin(), w.polygon.begin() + 12);  // the bent piano's hull has six
    std::vector<double> ring;
    for (int i = 0; i < corners; ++i)
      for (const double turn : {0.0, -0.25})
        ring.push_back(1.0 + 0.7 * std::cos(6.283185307179586 * (static_cast<double>(i) / corners + turn)));
    w.polygon.insert(w.polygon.begin(), ring.begin(), ring.end());
  };
  CHECK_FALSE(refused([&](MadeWalls& w) { round(w, MicWays::kMostCorners); }));
  CHECK(refused([&](MadeWalls& w) { round(w, MicWays::kMostCorners + 1); }));
  // As many polygons as there is room for, and one more. The bent piano's eleven walls have 17: two walls
  // with four each, pieces and bites, and nine that are one each. So 23 pieces more on both make 63, and the
  // rest is walls without the outline.
  const auto many = [](MadeWalls& w, int walls) {
    for (int i = 0; i < 23; ++i) {
      w.corners.push_back(3.0);
      for (const double x : {0.1, 0.0, 1.9, 0.0, 0.76, 0.86}) w.polygon.push_back(x);
    }
    for (int i = 0; i < walls; ++i) {
      w.corner.insert(w.corner.end(), {5.0 + i, 0, 0, 0, 1, 0, 0, 0, 1});
      w.cut.push_back(0.0);
    }
  };
  static_assert(MicWays::kMostParts == 64);
  CHECK_FALSE(refused([&](MadeWalls& w) { many(w, 1); }));
  CHECK(refused([&](MadeWalls& w) { many(w, 2); }));
}
