#pragma once
// -- Assemblies / Bridge line: a bridge seen from above, by the points where its strings land ---------------
// OBJECT:    BridgeLine: the landing points of a bridge's keys on the board, from the bass side to the
//            treble, joined by straight pieces, each with its way along the line.
// INVARIANT: along_m begins at 0 and never falls; at(s) lies on the straight piece whose two ends have s
//            between them, so what is cut by the way along the line has equal lengths however the bridge
//            bends. Nothing here allocates; a line lives while a piano is built.
// ENFORCED:  structural (add() is the only writer of along_m); test: test_board_standin.cpp's "board
//            description: geometry, segments and keys (B16)" (segments of equal length, their middles on the
//            line) and test_bridge.cpp's cases on the synthetic board, whose bridges are cut with it too.
// SEE:       board_standin.cpp and synthetic_board.cpp (who cut their bridges into segments with it).
//
// Overview. A bridge is a curved strip of wood glued to the soundboard, and every string presses on it at one
// point. The simplified boards know a bridge by these points alone, one for each key, and take it as straight
// between two neighbours. They cut it into segments of equal length, and the way along the line says where a
// cut falls: usually between two landing points, which is what at() is for.

#include <cmath>

namespace bdsm {

/// A point of the soundboard seen from above, in the board's frame (board_frame.hpp).
struct BoardPoint {
  double x_m = 0.0;  ///< along the strings [m]
  double y_m = 0.0;  ///< across them, towards the treble [m]
};

/// One bridge as a line through its keys' landing points. Fill it with add(), then ask.
struct BridgeLine {
  static constexpr int kMaxPoints = 88;  ///< one for each key of a piano

  int points = 0;                   ///< landing points so far; a line has at least two
  BoardPoint point[kMaxPoints];     ///< [points], from the bass side to the treble
  double along_m[kMaxPoints] = {};  ///< [points], the way along the line from the first point to each [m]

  /// The next landing point, further to the treble than those before it.
  void add(BoardPoint next) noexcept {
    if (points > 0) {
      const BoardPoint& last = point[points - 1];
      along_m[points] = along_m[points - 1] + std::hypot(next.x_m - last.x_m, next.y_m - last.y_m);
    }
    point[points] = next;
    ++points;
  }

  /// The way from the first point to the last [m].
  [[nodiscard]] double length_m() const noexcept { return along_m[points - 1]; }

  /// The point that lies s metres along the line, 0 <= s <= length_m().
  [[nodiscard]] BoardPoint at(double s) const noexcept {
    int k = 0;  // the straight piece from point k to k + 1 holds s; the last piece also holds the line's end
    while (k + 2 < points && along_m[k + 1] <= s) ++k;
    const BoardPoint& from = point[k];
    const BoardPoint& to = point[k + 1];
    const double part = (s - along_m[k]) / (along_m[k + 1] - along_m[k]);
    return {from.x_m + part * (to.x_m - from.x_m), from.y_m + part * (to.y_m - from.y_m)};
  }
};

}  // namespace bdsm
