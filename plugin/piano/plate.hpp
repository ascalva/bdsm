#pragma once
// -- Plugin / Plate: the soundboard's motion, as the window shows it ----------------------------------------
// OBJECT:    Plate, a thin sheet of wood with the outline of a piano's soundboard, held at its edge, on a
//            grid of points; the strings pull at it where they end, a finger pushes it, and it swings and
//            comes to rest.
// INVARIANT: this is a picture. What is heard is the board that the engine has, with its thousands of modes,
//            its ribs and its bridges; nothing here is ever heard. The plate stays bounded: each step is
//            short enough for the fastest swing that the grid knows.
// ENFORCED:  test: test_plugin_figures.cpp ("the board's picture").
// SEE:       string_motion.hpp (what pulls); grand_shape.hpp (the outline); piano_figure.hpp (who draws it).
//
// The engine doesn't say how its board moves: that would be thousands of numbers thirty times a second. So
// the window has a small board of its own, which is set in motion by the same strings at the same places. It
// follows the equation of a thin plate that is stiffer along its grain than across,
//
//   m w'' = p - 2 m c w' - D1 w_uuuu - 2 H w_uuvv - D2 w_vvvv
//
//   w        how far a point of it has moved, at the time t
//   m        its weight for each square meter: 9 mm of spruce, the ribs and the bridges
//   D1, D2   its stiffness along the grain (u) and along the ribs, which run across the grain (v)
//   H        what twisting it takes
//   p        the strings' pull
//   c        how fast it comes to rest
//
// on a grid with 24 mm between two points, where a fourth derivative is a sum over the points around. Time
// runs 420 times slower than in a real board, so its lowest swing, 60 a second, takes seven seconds, and one
// can follow a wave from a bridge to the rim. Rough numbers of a real board serve for all of them.
//
// How high. A soft tone moves a real soundboard by a thousandth of what a loud one does. In the picture both
// have to be seen, so the height is drawn on a scale that follows it: ten times the motion is three and a
// half times the height. And however loud it gets, nothing rises above kHighest: near it the height grows
// less and less.

#include <array>
#include <vector>

#include "grand_shape.hpp"
#include "string_motion.hpp"

namespace bdsm::plugin::piano {

/// The board of the picture (the overview). The message thread.
class Plate {
 public:
  /// A place on the grid: the first one of the four points around it, and how much of each it has.
  struct Corner {
    int point = 0;                 ///< the one with the least x and y
    std::array<float, 4> share{};  ///< its, the next one's along x, along y, and the fourth one's
  };

  /// This piano's, at rest.
  explicit Plate(const GrandShape& piano);

  /// Where that is on the grid.
  [[nodiscard]] Corner corner_of(Place p) const noexcept;
  static constexpr float kHighest = 0.19F;  ///< nothing in the picture rises higher, or lies deeper [m]
  /// How far the board has moved there, as it is to be drawn [m].
  [[nodiscard]] float height(const Corner& at) const noexcept;
  /// The same below key k's strings, where they end.
  [[nodiscard]] float height_at_key(int k) const noexcept {
    return height(feet_[static_cast<std::size_t>(k)]);
  }
  /// Whether anything can be seen to move.
  [[nodiscard]] bool moves() const noexcept { return moves_; }

  /// A finger pushes it there, by about so much of the picture [m].
  void touch(Place p, float how);
  /// So much later [s], with these strings.
  void step(const StringMotion& strings, float dt_s);
  /// It lies still.
  void rest();

 private:
  /// A point's neighbor, and what the plate's stiffness makes of it.
  struct Neighbor {
    int step = 0;       ///< from the point to it
    float much = 0.0F;  ///< [1/s^2]
  };
  /// A point that a key's strings pull at.
  struct Foot {
    int point = 0;       ///< which
    float share = 0.0F;  ///< how much of the pull it gets
  };
  /// The stencil (the overview's right side) and what goes with it, from the plate's numbers.
  void make();

  float x0_ = 0.0F, y0_ = 0.0F;                  ///< where the grid's first point is [m]
  int nx_ = 0;                                   ///< points in a row along x
  int ny_ = 0;                                   ///< and how many rows
  std::vector<int> points_;                      ///< those on the board: the others never move
  std::vector<Neighbor> around_;                 ///< a point's neighbors, itself included
  std::vector<float> now_, last_, next_;         ///< the board now, a step ago and a step from now
  std::vector<float> pull_;                      ///< the strings', on each point
  std::array<Corner, kKeys> feet_{};             ///< where the keys' strings end
  std::array<std::vector<Foot>, kKeys> bridge_;  ///< and what they pull at through their bridge
  float fastest_ = 1.0F;                         ///< the fastest swing that the grid knows [rad/s]
  float light_ = 1.0F;                           ///< how easily the board moves
  float rms_ = 0.0F;                             ///< how much it has moved lately, on average
  float scale_ = 1.0F;                           ///< from now_ to the picture [m]
  bool moves_ = false;                           ///< moves()
};

}  // namespace bdsm::plugin::piano
