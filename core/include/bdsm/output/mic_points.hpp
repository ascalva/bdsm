#pragma once
// -- Output / MicPoints: what the strings of a piano do to the patterns that its microphones hear -----------
// OBJECT:    MicPoints, the part of a description of the filters (MicFilters::Spec) that says how the forces
//            of the strings' ends reach the bridges' patterns, read from the board's file: which four points
//            of the bridges each end pushes, and what each point has of every pattern; for the pulls up and
//            down and across, and, if wanted, for those along the strings.
// INVARIANT: a newton at a string's end is in every pattern what the file says: the sum over the end's four
//            points of its share there times the point's weight in the pattern. The patterns stand in the row
//            in which MicBuilder makes the tables. A pull of one kind moves no pattern of the other.
// ENFORCED:  test: test_mic_points.cpp's "a newton at a string's end" and "a file that does not fit is
//            refused".
// SEE:       mic_pulls.hpp (the two kinds, and the row); mic_filters.hpp (who takes the description);
//            mic_builder.hpp (the tables); tools/bdsmtools/mics/make.py (who makes the file).
//
// The inputs, and their order. All strings' ends up and down, then all of them across, then all along: the
// rows of the full piano's loop (loop_contract.hpp, LoopRows), whose forces the filters are fed with as they
// are. Up is up in both, for the file and the loop's table are made from the same table of the board.
//
// The points. The bridges are cut by points, and a force between two of them is shared out over the four that
// are nearest, as the live board does it (live_board.hpp). A run of points is one bridge in one direction: a
// force there moves nothing outside its run, and each pattern belongs to one run. In the file the runs up and
// down and across stand in one list and those along the strings in another. Here the second list follows the
// first:
//
//              patterns, in the row of mic_pulls.hpp
//   points     up, down, across     along
//   P          pattern.weight       0
//   A          0                    along.weight
//
// Who needs it. The filters of a full piano, whose inputs are the strings' ends. Those of the small live
// board take the forces on that board's own points, which are the P of above, and need no list of ends.
//
// Not here: how many samples the filters are cut into, how many microphones there are (whoever fills in the
// rest of the description).

#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_pulls.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

namespace bdsm::output {

/// The strings' ends and the bridges' points for the filters (the overview). A view of an arena, which has to
/// stay until the filters are made: they copy what they are told.
class MicPoints {
 public:
  /// The name of the first array that is missing from the board's file for `pulls`, or does not fit the
  /// others; null if there is none. Files of before 27 December 2026 have no string.point.
  [[nodiscard]] static const char* missing(const ModeTable& board, MicPulls pulls) noexcept;
  /// The bytes of arena that init() takes; for a file without anything missing.
  [[nodiscard]] static std::size_t required_bytes(const ModeTable& board, MicPulls pulls) noexcept;
  /// Reads the file, whose bytes are not needed afterwards. invalid_argument if something is missing,
  /// out_of_memory if the arena is too small.
  Status init(Arena& arena, const ModeTable& board, MicPulls pulls) noexcept;

  /// Fills in what the file says: inputs, points, point, point_weight, pattern and run. The rest of `to`
  /// stays as it is; its plan has to have the patterns of MicOrder::patterns().
  void describe(MicFilters::Spec& to) const noexcept;
  /// How many strings there are; 0 before init().
  [[nodiscard]] int strings() const noexcept { return strings_; }

 private:
  int strings_ = 0;            ///< strings()
  std::span<int> point_;       ///< [input][4]: the points that a string's end pushes
  std::span<double> share_;    ///< [input][4]: and how much of its force each gets
  std::span<double> pattern_;  ///< [point][pattern of the row]
  std::span<int> run_;         ///< [runs + 1]: the first point of each, and one past the end
};

}  // namespace bdsm::output
