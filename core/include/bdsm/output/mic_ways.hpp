#pragma once
// -- Output / MicWays: every straight way from a microphone to the soundboard, as areas ---------------------
// OBJECT:    MicWays, for one place of a microphone among flat walls: all regions of the board that sound
//            reaches along one history of reflections, each a polygon with the shadows that other walls throw
//            on it; and how much of each cell of a grid on the board such a region covers.
// INVARIANT: a point of the board lies in a region if and only if the straight line from the region's image
//            of the microphone to it passes every mirror of its history inside that mirror's edges, and meets
//            no wall on the way. The regions are found in the order of their number of reflections, so if the
//            room for them runs out, the farthest are missing, and complete() says so. After init() nothing
//            allocates.
// ENFORCED:  test: test_mic_ways.cpp's "a point is in a region when its way is free", which follows the ways
//            of random points one by one, for a box and for a board with a bent side; "the cells of a region
//            add up to its area" and "no room is said".
// SEE:       ADR-0007 3.2 (why straight ways are enough above 2 kHz) and 13.3; mic_band.hpp (who turns the
//            regions into sound).
//
// The picture. Above some 2 kHz sound runs straight and is reflected at the lid, the rim, the floor and the
// board itself as light is in mirrors. We ask the question backwards: from the microphone, which parts of the
// board does it see, and through which mirrors? By reciprocity the sound from there to the microphone takes
// the same way, as long and as strong.
//
// A mirror's image. What one sees in a mirror seems to lie behind it: a way with one reflection, folded
// straight, is a straight line from the mirror image of the microphone, its `eye`. A second mirror makes an
// image of that image. So after m reflections the way is a straight line from the eye of order m, which has
// to pass through the last mirror inside its edges.
//
// Beams. The search goes outwards from the microphone, wall by wall:
//
//   beam       sound with one history, as it leaves its last mirror: its eye, and the part of that mirror
//              that it lights, a convex polygon, less the shadows on it
//   to a wall  the wall's own polygon, cut to the cone from the eye through the edges of the lit part, and
//              to what lies beyond the last mirror
//   shadows    every other wall, cut to the same cone and to what lies between the two, thrown from the eye
//              on to the target. The shadows on the last mirror are thrown on too: what was dark there has
//              nothing to pass on.
//
//        eye *                 The cone from the eye through the lit part of the mirror meets the board in
//           / \                one polygon. A wall in between takes a bite out of it.
//      ____/___\____ mirror
//         /  __ \              the wall
//        /  /  \ \             and its shadow
//   ____/__/____\_\___ board
//
// If a shadow covers all of the lit part, the beam ends there. All polygons are convex, and every cut is one
// by a plane, so a cut polygon is convex again. Wherever a beam meets the board, its lit part is a region.
//
// Most walls lie outside a beam's cone. They neither reflect it nor stand in its way, whatever it goes to, so
// they are sorted out once for each beam: look().
//
// Walls that are not convex. A grand's soundboard has a bent side, which curves inwards for a stretch, and
// its lid has the same outline. Such a wall is given by convex polygons, in two ways for two questions
// (tools/bdsmtools/mics/outline.py makes them, and has a picture):
//
//   what does it show?   its convex hull, less the bites: what the hull has and the wall has not. A bite is a
//                        shadow that is there from the beginning, in the wall's own plane.
//   what does it hide?   its pieces, convex polygons that cover it together. Each throws its own shadow.
//
// How many there are, with up to six reflections. A piano of seven walls, whose board fills its rectangle,
// has 170 regions at a typical place and at most 830. The rim of a board with an outline takes a wall for
// each of its corners, and every wall more is a mirror more: 16 walls for the Steinway B's size give 300 to
// 350 regions, and 20 for the concert grand's 400 to 500. The most are found under the lid on its short
// stick: 2,622 and 3,026. The search takes 0.5, 2.5 and 4 ms.
//
// Regions to cells. The sound field is wanted on a grid of cells, one or two centimeters wide. A row of cells
// is looked at along four lines. Each line crosses a convex polygon in one stretch, and the shadows take
// their stretches out of it. What is left covers each cell by some part between 0 and 1. Where an edge cuts a
// cell in two, the middle of what is left lies elsewhere than the cell's own, and that is given as well: at
// 10 kHz a centimeter is a third of a wave.
//
// Not here: sound that bends round edges (below 2 kHz it is solved for: mic_low.hpp); times and strengths of
// the arrivals (mic_band.hpp); which places a microphone may take (mic_builder.hpp).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm::output {

// ===========================================================================================================
// Points and polygons
// ===========================================================================================================

/// A point or a direction in the piano's frame [m]: x along the strings from the front edge of the board, y
/// from its bass side, z up from the board.
struct Vec3 {
  double x = 0.0, y = 0.0, z = 0.0;  ///< the three coordinates
  /// Whether all three are the same.
  friend constexpr bool operator==(const Vec3&, const Vec3&) noexcept = default;
};
/// a + b.
inline constexpr Vec3 operator+(Vec3 a, Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
/// a - b.
inline constexpr Vec3 operator-(Vec3 a, Vec3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
/// s a.
inline constexpr Vec3 operator*(double s, Vec3 a) noexcept { return {s * a.x, s * a.y, s * a.z}; }
/// The scalar product.
inline constexpr double dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
/// The vector product.
inline constexpr Vec3 cross(Vec3 a, Vec3 b) noexcept {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
/// The length of a.
inline double length(Vec3 a) noexcept { return std::sqrt(dot(a, a)); }

/// A convex polygon in space, its corners in order.
struct Polygon {
  /// Room for a wall's corners and one more for each cut that takes a corner off. The outline of a concert
  /// grand has a hull of 11; after its cuts no polygon had more than 17 at 1,800 places.
  static constexpr int kMost = 24;
  int corners = 0;       ///< how many; fewer than three: nothing
  bool cropped = false;  ///< a corner was lost for want of room, here or in the polygon that it was cut from
  Vec3 corner[kMost];    ///< the first `corners` count

  /// One more corner; if there is no room it is lost, and `cropped` says so.
  void add(Vec3 p) noexcept {
    if (corners < kMost)
      corner[corners++] = p;
    else
      cropped = true;
  }
};

/// A flat wall that reflects all sound, on both sides.
struct Wall {
  Polygon shape;   ///< its corners; those of its convex hull, if it is not convex
  Vec3 point;      ///< a point of its plane
  Vec3 normal;     ///< the unit vector across it
  int first = 0;   ///< its first piece among MicWays' parts; the bites follow the pieces
  int pieces = 1;  ///< how many convex polygons cover it
  int bites = 0;   ///< and how many are missing from its hull
};

/// The outline that some of the walls have instead of a parallelogram's, as convex polygons (the overview).
/// Lengths in meters along the wall's two sides, from its corner on.
struct MicOutline {
  std::span<const double> corner;   ///< x and y of each corner, polygon by polygon: hull, bites, pieces
  std::span<const double> corners;  ///< of each polygon, how many
  int bites = 0;                    ///< how many of the polygons are bites
  std::span<const double> cut;      ///< for each wall 1 if it has the outline, 0 if not; empty: none has
};

// ===========================================================================================================
// The regions of one place
// ===========================================================================================================

/// One region: what arrives at a part of the board along one history of reflections.
struct MicRegion {
  Vec3 eye;             ///< the microphone's image from which the sound seems to come [m]
  Vec3 aim;             ///< the microphone's direction, reflected along with it; a unit vector
  float side = 1.0F;    ///< +1: it arrives at the board's upper face, -1: at the lower one
  int reflections = 0;  ///< how many
  int first = 0;        ///< its first polygon among MicWays' edges: the lit part, then the shadows
  int polygons = 0;     ///< how many: one, and a shadow each
  float from = 0.0F;    ///< the lit part's extent along x [m]
  float to = 0.0F;      ///< its end
};

/// How much of each cell in a row a region covers, for a grid of `cells` cells to a row. The arrays have room
/// for `cells` floats and hold something from `first` to `last` - 1.
struct MicCover {
  float* share = nullptr;  ///< how much of the cell, 0 to 1
  float* off_x = nullptr;  ///< the middle of what is covered, from the cell's own, along x [cells]
  float* off_y = nullptr;  ///< and along y
  int first = 0;           ///< the first cell that is covered
  int last = 0;            ///< the cell after the last one; not more than `first` if there is none
};

/// The straight ways from one place to the board (the overview). init() once, find() for each new place; the
/// rest is const, and any number of threads may read it between two calls of find().
class MicWays {
 public:
  static constexpr int kLines = 4;        ///< lines along which a row of cells is looked at
  static constexpr int kReflections = 6;  ///< at most so many: what comes after more is 40 dB down
  static constexpr int kMostWalls = 24;   ///< walls that there may be
  static constexpr int kMostParts = 64;   ///< convex polygons that make them up, pieces and bites
  /// Corners of each of an outline's polygons: what two of them share has no more than both together.
  static constexpr int kMostCorners = Polygon::kMost / 2;
  static constexpr int kMostGaps = 96;  ///< shadows on one region

  // Room for one place, a third more than the most that was needed, or better: 11,627 beams, 53,551 polygons
  // with 219,330 corners, 3,026 regions, and 60 shadows on one of them. That was with the concert grand's lid
  // on its short stick. The search for the most took three pianos, three states of the lid and thousands of
  // places that a microphone may take, and went from the worst of them step by step to worse ones (26
  // December 2026).
  static constexpr int kBeams = 16384;            ///< beams, all orders together
  static constexpr int kPolygons = 5 * kBeams;    ///< their lit parts and the shadows on these
  static constexpr int kCorners = 5 * kPolygons;  ///< the corners of all these
  static constexpr int kRegions = 4096;           ///< regions

  /// The bytes of arena that init() takes.
  [[nodiscard]] static std::size_t required_bytes() noexcept;
  /// Keeps the walls: `corners` has nine numbers for each, a corner and its two sides as vectors [m]; those
  /// that `outline` marks have its form instead of the whole parallelogram's. Wall 0 is the board, with the
  /// sides along x and y. invalid_argument without walls, for more than there is room for, for one without
  /// area, or for an outline whose numbers do not fit together; out_of_memory for an arena too small.
  Status init(Arena& arena, std::span<const double> corners, const MicOutline& outline = {}) noexcept;

  /// Finds all regions for a microphone at `place` that points along `aim`, a unit vector.
  void find(Vec3 place, Vec3 aim) noexcept;
  /// Whether there was room for all of them.
  [[nodiscard]] bool complete() const noexcept { return complete_; }
  /// The regions, by their number of reflections.
  [[nodiscard]] std::span<const MicRegion> regions() const noexcept {
    return {regions_, static_cast<std::size_t>(count_)};
  }
  /// The walls.
  [[nodiscard]] std::span<const Wall> walls() const noexcept {
    return {walls_, static_cast<std::size_t>(wall_count_)};
  }
  /// The convex polygons that cover a wall together: what it hides.
  [[nodiscard]] std::span<const Polygon> pieces(const Wall& wall) const noexcept {
    return {parts_ + wall.first, static_cast<std::size_t>(wall.pieces)};
  }
  /// Those that its convex hull has and the wall has not.
  [[nodiscard]] std::span<const Polygon> bites(const Wall& wall) const noexcept {
    return {parts_ + wall.first + wall.pieces, static_cast<std::size_t>(wall.bites)};
  }

  /// What a region covers of row `row` of a grid whose cells are dx by dy [m], `cells` to a row along y, and
  /// row i from i dx to (i + 1) dx. Leaves c.first >= c.last if it is nothing.
  void cover(const MicRegion& region, int row, float dx, float dy, int cells, MicCover& c) const noexcept;

 private:
  /// Sound with one history of reflections as it leaves its last mirror (the overview).
  struct Beam {
    Vec3 eye;          ///< the microphone's image
    Vec3 aim;          ///< and its direction
    int wall = -1;     ///< the last mirror; -1: none, it comes from the microphone itself
    int first = 0;     ///< in kept_: the part of the last mirror that it lights, then the shadows on that
    int polygons = 0;  ///< how many these are; none without a mirror
  };
  /// Where the corners of a polygon lie.
  struct Kept {
    int first, corners;  ///< in corner_
  };
  /// One edge of a polygon on the board, not along y: y = at + slope (x - from) for x in [from, to).
  struct Edge {
    float from, to, at, slope;  ///< [m]; the slope has no unit
  };
  /// A polygon's edges and its extent along x.
  struct Outline {
    float from, to;    ///< [m]
    int first, edges;  ///< in edge_
  };

  /// A wall that a beam meets, and the part of it inside the beam's cone, whatever stands before it.
  struct Met {
    int wall;       ///< which
    Polygon shape;  ///< of its hull
  };

  /// Finds the walls that a beam meets, in the order of the list of walls: met_. With `for_board` none at all
  /// if the board is not among them.
  void look(const Beam& beam, bool for_board) noexcept;
  /// How a beam lights one of the walls that it meets, the one at `index` of met_: keeps the lit part and
  /// the shadows on it. False if nothing of it is lit; then nothing is kept.
  bool reach(const Beam& beam, int index) noexcept;
  /// Throws a shadow, cut to what darkens the lit part, on to the target and keeps it. `whole`: twice the lit
  /// part's area. False if nothing of that is left.
  bool darken(Polygon& shadow, Vec3 eye, const Wall& target, double whole) noexcept;
  /// Keeps a polygon behind the others, if there is room.
  void keep(const Polygon& p) noexcept;
  /// Polygon `i` of those that are kept.
  [[nodiscard]] Polygon kept(int i) const noexcept;
  /// Forgets the polygons from `first` on.
  void forget(int first) noexcept;
  /// Keeps a region: its lit part is polygon `first`, and all behind it are the shadows.
  void keep_region(const Beam& beam, int reflections, int first) noexcept;
  /// Keeps the outline of polygon `i` for cover().
  void keep_outline(int i) noexcept;
  /// Where the four lines of a row cross an outline: from lo[l] to hi[l] along y [m], nothing if lo >= hi.
  void cross_lines(const Outline& outline, const float (&x)[kLines], float (&lo)[kLines],
                   float (&hi)[kLines]) const noexcept;

  static constexpr int kOutlines = 4 * kRegions;  ///< room for three shadows on a region, on average
  static constexpr int kEdges = 6 * kOutlines;    ///< and for six edges each

  // The piano's, from init() on:
  Wall* walls_ = nullptr;     ///< [wall_count_]
  int wall_count_ = 0;        ///< how many
  Polygon* parts_ = nullptr;  ///< [kMostParts]: each wall's pieces, then its bites

  // The search's:
  Met* met_ = nullptr;      ///< [kMostWalls]: the walls that the beam now looked at meets
  int met_count_ = 0;       ///< how many
  Beam* beams_ = nullptr;   ///< [kBeams]: order after order
  int beam_count_ = 0;      ///< how many there are now
  Kept* kept_ = nullptr;    ///< [kPolygons]: one beam's lit part and shadows together
  int kept_count_ = 0;      ///< how many there are now
  Vec3* corner_ = nullptr;  ///< [kCorners]: theirs, in the same order
  int corner_count_ = 0;    ///< how many

  // What it has found:
  MicRegion* regions_ = nullptr;  ///< [kRegions]
  int count_ = 0;                 ///< how many
  Outline* outline_ = nullptr;    ///< [kOutlines]: each region's lit part and shadows
  int outline_count_ = 0;         ///< how many
  Edge* edge_ = nullptr;          ///< [kEdges]: the outlines' edges
  int edge_count_ = 0;            ///< how many
  bool complete_ = true;          ///< nothing has been left out for want of room
};

}  // namespace bdsm::output
