#pragma once
// -- Tests / microphone walls: two pianos made of flat walls ------------------------------------------------
// OBJECT:    the walls round a soundboard as the air's file of the microphones has them, for a board that
//            fills its rectangle (box_piano) and for one with a slanted front and a bent side (bent_piano).
// INVARIANT: the numbers come in the orders that tools/bdsmtools/mics/case.py writes; `line` is the outline
//            that the convex polygons describe, so a test can ask holds() without them.
// ENFORCED:  test: test_mic_ways.cpp follows the ways of points between both pianos' walls from `line` alone,
//            and finds what the polygons give.
// SEE:       mic_ways.hpp (what hull, bites and pieces are for); mic_files_fixture.hpp, whose files these
//            walls go into.
//
// The bent piano, seen from above, the keyboard on the left and the bass side below. Eight corners; two of
// them, B and C, lie inside the hull, so between them and the rest of it are two bites.
//
//    A-.                       A (0.36, 1.44)
//    |  \  .                   B (0.76, 0.86)
//    |   \     .               C (1.60, 0.75)
//     |   B-_      .
//     |      `--C_    .
//     |           `-_    .
//      |             `----.
//      |                  |
//      '-----------------/

#include <algorithm>
#include <cstddef>
#include <vector>

#include "bdsm/output/mic_ways.hpp"

namespace mic_fixture {

inline constexpr double kBoardLong = 2.10, kBoardWide = 1.45;  ///< the sides of the board's rectangle [m]

/// A piano's walls, and the outline that its board and its lid have, if they do not fill their rectangle.
struct MadeWalls {
  std::vector<double> corner;   ///< nine numbers for each wall [m]: a corner and two sides
  std::vector<double> cut;      ///< for each wall 1 if it has the outline, 0 if not; empty: none has
  std::vector<double> polygon;  ///< x and y of each corner of the convex polygons [m]: hull, bites, pieces
  std::vector<double> corners;  ///< of each polygon, how many
  int bites = 0;                ///< how many of them are bites
  std::vector<double> line;     ///< the outline itself, x and y of each corner, counterclockwise [m]

  /// The outline as the search wants it. It looks into this object.
  [[nodiscard]] bdsm::output::MicOutline outline() const { return {polygon, corners, bites, cut}; }
  /// Whether the board has the point (x, y): a line from there towards larger x crosses an odd number of the
  /// outline's sides.
  [[nodiscard]] bool holds(double x, double y) const {
    if (line.empty()) return x >= 0.0 && x <= kBoardLong && y >= 0.0 && y <= kBoardWide;
    bool in = false;
    const std::size_t n = line.size() / 2;
    for (std::size_t i = 0; i < n; ++i) {
      const std::size_t j = (i + 1) % n;
      const double x0 = line[2 * i], y0 = line[2 * i + 1], x1 = line[2 * j], y1 = line[2 * j + 1];
      if ((y0 > y) != (y1 > y) && x < x0 + (x1 - x0) * (y - y0) / (y1 - y0)) in = !in;
    }
    return in;
  }
  /// The point of the board that is nearest to p: straight below or above it, or on the outline.
  [[nodiscard]] bdsm::output::Vec3 nearest(bdsm::output::Vec3 p) const {
    using bdsm::output::Vec3;
    if (holds(p.x, p.y)) return {p.x, p.y, 0.0};
    const std::vector<double> box{0.0, 0.0, kBoardLong, 0.0, kBoardLong, kBoardWide, 0.0, kBoardWide};
    const std::vector<double>& its = line.empty() ? box : line;
    Vec3 best{1e9, 0.0, 0.0};
    for (std::size_t i = 0, n = its.size(); i < n; i += 2) {
      const Vec3 from{its[i], its[i + 1], 0.0}, edge = Vec3{its[(i + 2) % n], its[(i + 3) % n], 0.0} - from;
      const Vec3 at = from + std::clamp(dot(p - from, edge) / dot(edge, edge), 0.0, 1.0) * edge;
      if (length(p - at) < length(p - best)) best = at;
    }
    return best;
  }
};

/// A piano whose board fills its rectangle, with its lid on the long stick: the board, the four sides of the
/// rim, the floor and the lid.
inline MadeWalls box_piano() {
  MadeWalls w;
  w.corner = {
      0,          0,          0,          kBoardLong, 0,
      0,          0,          kBoardWide, 0,  // the board
      0,          0,          -0.12,      kBoardLong, 0,
      0,          0,          0,          0.32,  // the rim, bass side
      0,          kBoardWide, -0.12,      kBoardLong, 0,
      0,          0,          0,          0.32,  // treble side
      0,          0,          -0.12,      0,          kBoardWide,
      0,          0,          0,          0.32,  // front
      kBoardLong, 0,          -0.12,      0,          kBoardWide,
      0,          0,          0,          0.32,  // tail
      -60,        -60,        -0.78,      120,        0,
      0,          0,          120,        0,  // the floor
      0,          0,          0.2,        kBoardLong, 0,
      0,          0,          1.1878,     0.8317};  // the lid, hinged on the bass side, 35 degrees open
  return w;
}

/// The bent piano of the picture: the board, a wall of the rim on each side of the outline, the floor and the
/// lid. Its polygons are what tools/bdsmtools/mics/outline.py makes of `line`.
inline MadeWalls bent_piano() {
  MadeWalls w;
  w.line = {0.02, 1.45, 0.10, 0.0, 1.90, 0.0, 2.10, 0.15, 2.06, 0.52, 1.60, 0.75, 0.76, 0.86, 0.36, 1.44};
  w.polygon = {0.02, 1.45, 0.10, 0.0,  1.90, 0.0,  2.10, 0.15, 2.06, 0.52, 0.36, 1.44,   // the hull
               0.36, 1.44, 0.76, 0.86, 1.60, 0.75,                                       // two bites
               0.36, 1.44, 1.60, 0.75, 2.06, 0.52,                                       //
               0.36, 1.44, 0.02, 1.45, 0.10, 0.0,  0.76, 0.86,                           // two pieces
               0.10, 0.0,  1.90, 0.0,  2.10, 0.15, 2.06, 0.52, 1.60, 0.75, 0.76, 0.86};  //
  w.corners = {6, 3, 3, 4, 6};
  w.bites = 2;
  const std::vector<double> box = box_piano().corner;
  const auto from_box = [&](std::size_t wall, double cut) {
    for (std::size_t i = 9 * wall; i < 9 * wall + 9; ++i) w.corner.push_back(box[i]);
    w.cut.push_back(cut);
  };
  from_box(0, 1.0);
  for (std::size_t i = 0; i < w.line.size(); i += 2) {
    const std::size_t j = (i + 2) % w.line.size();
    const double x = w.line[i], y = w.line[i + 1];
    for (const double v : {x, y, -0.12, w.line[j] - x, w.line[j + 1] - y, 0.0, 0.0, 0.0, 0.32})
      w.corner.push_back(v);
    w.cut.push_back(0.0);
  }
  from_box(5, 0.0), from_box(6, 1.0);
  return w;
}

}  // namespace mic_fixture
