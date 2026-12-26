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
//            of random points one by one, "the cells of a region add up to its area" and "no room is said".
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
// How many there are. Under the open lid of a grand, with six walls and up to six reflections, some 300
// regions, at the places that were looked at up to 840, from 2,500 beams with 5,700 shadows.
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
  /// Room for a wall's four corners and one more for each cut that takes a corner off. At 610 places in and
  /// around the piano none had more than eight.
  static constexpr int kMost = 12;
  int corners = 0;     ///< how many; fewer than three: nothing
  Vec3 corner[kMost];  ///< the first `corners` count

  /// One more corner; dropped if there is no room.
  void add(Vec3 p) noexcept {
    if (corners < kMost) corner[corners++] = p;
  }
};

/// A flat wall with four corners that reflects all sound, on both sides.
struct Wall {
  Polygon shape;  ///< its corners
  Vec3 point;     ///< a point of its plane
  Vec3 normal;    ///< the unit vector across it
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
  static constexpr int kMostWalls = 16;   ///< walls that there may be

  // Room for one place. The most that 610 places in and around the piano needed: 2,507 beams, 836 regions,
  // 5,658 shadows (25 December 2026, all four states of the lid).
  static constexpr int kBeams = 4096;     ///< beams, all orders together
  static constexpr int kRegions = 1536;   ///< regions
  static constexpr int kShadows = 12288;  ///< shadows on the walls

  /// The bytes of arena that init() takes.
  [[nodiscard]] static std::size_t required_bytes() noexcept;
  /// Keeps the walls: `corners` has nine numbers for each, a corner and its two sides as vectors [m]. Wall 0
  /// is the board, with the sides along x and y. invalid_argument without walls, for more than kMostWalls or
  /// for one without area; out_of_memory for an arena too small.
  Status init(Arena& arena, std::span<const double> corners) noexcept;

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

  /// What a region covers of row `row` of a grid whose cells are dx by dy [m], `cells` to a row along y, and
  /// row i from i dx to (i + 1) dx. Leaves c.first >= c.last if it is nothing.
  void cover(const MicRegion& region, int row, float dx, float dy, int cells, MicCover& c) const noexcept;

 private:
  /// Sound with one history of reflections as it leaves its last mirror (the overview).
  struct Beam {
    Vec3 eye;                    ///< the microphone's image
    Vec3 aim;                    ///< and its direction
    Polygon lit;                 ///< the part of the last mirror that it reaches
    int wall = -1;               ///< the last mirror; -1: none, it comes from the microphone itself
    int first = 0, shadows = 0;  ///< the shadows on the lit part, in shadow_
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

  /// Where a beam meets wall `to`: the lit part, and its shadows behind the ones that shadow_ holds already.
  /// False if nothing of it is lit. shadow_count_ is then as before.
  bool reach(const Beam& beam, int to, Polygon& lit) noexcept;
  /// Cuts a wall or a shadow to what darkens `lit`, throws it on to the target and keeps it. False if nothing
  /// of the lit part is left.
  bool darken(Polygon& shadow, Vec3 eye, const Wall& target, double whole) noexcept;
  /// Keeps a region with the lit part and the shadows from `first` on.
  void keep_region(const Beam& beam, int reflections, const Polygon& lit, int first) noexcept;
  /// Keeps a polygon's outline.
  void keep_outline(const Polygon& p) noexcept;
  /// Where the four lines of a row cross an outline: from lo[l] to hi[l] along y [m], nothing if lo >= hi.
  void cross_lines(const Outline& outline, const float (&x)[kLines], float (&lo)[kLines],
                   float (&hi)[kLines]) const noexcept;

  static constexpr int kOutlines = 4 * kRegions;  ///< room for three shadows on a region, on average
  static constexpr int kEdges = 6 * kOutlines;    ///< and for six edges each

  // The piano's, from init() on:
  Wall* walls_ = nullptr;  ///< [wall_count_]
  int wall_count_ = 0;     ///< how many

  // The search's:
  Beam* beams_ = nullptr;      ///< [kBeams]: order after order
  int beam_count_ = 0;         ///< how many there are now
  Polygon* shadow_ = nullptr;  ///< [kShadows]: the beams' shadows, one beam's together
  int shadow_count_ = 0;       ///< how many there are now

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
