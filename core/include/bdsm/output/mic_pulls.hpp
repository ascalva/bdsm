#pragma once
// -- Output / MicPulls: which pulls of the strings the microphones hear, and in which order -----------------
// OBJECT:    MicPulls, the choice between the pulls that every live board knows (up and down, and across) and
//            those along the strings as well; and MicOrder, which says how the patterns of both kinds stand
//            in one row for the microphones' filters.
// INVARIANT: the first patterns of that row are what each layer of the filters takes, of either kind. Each
//            pattern that some layer takes stands in it once. Without the pulls along the strings the row is
//            that of the board's file, whatever else the file holds.
// ENFORCED:  test: test_mic_points.cpp's "every layer takes the first patterns of both kinds"; and
//            test_mic_builder.cpp's "the pulls along the strings", which makes tables by it.
// SEE:       mic_plan.hpp (the layers, and why a later one takes fewer patterns); mic_builder.hpp and
//            mic_tables.hpp (who make tables in this order); mic_points.hpp (who tells the filters how the
//            strings push these patterns); tools/bdsmtools/mics/make.py (the file).
//
// A string pulls its bridge up and down and across, and one that is struck hard also along itself, because it
// gets longer and shorter (ADR-0009). The small live board leaves that third pull out. The full one has it,
// and then the microphones have to hear it. The board's file holds both: patterns of the bridges for the
// first two directions, and others for the third, with whatever belongs to them in arrays of their own.
//
// One row for two kinds. The filters know nothing of directions. They take a row of patterns, and each of
// their four layers takes the first so many. Now either kind has its own numbers of patterns for the layers.
// So the row is built from the back: first what the last layer takes, of both kinds, then what the third one
// takes beyond that, and so on. For the Steinway B, in groups of eight patterns:
//
//   layer       up, down and across   along    together
//   3 (last)     6                     2         8
//   2           14                     4        18
//   1           16                     6        22
//   0           18                     6        24
//
//   the row:    0..5 | 0..1 | 6..13 | 2..3 | 14..15 | 4..5 | 16..17
//               -- layer 3 --
//               ----------- layer 2 -----------
//               ------------------- layer 1 -------------------
//               ------------------------- layer 0 -------------------------
//
// (The numbers in the row count each kind by itself; the pulls along are the second of each pair.)
//
// Not here: the numbers of either kind (mic_band.hpp, mic_low.hpp).

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "bdsm/output/mic_plan.hpp"
#include "bdsm/tables/mode_table.hpp"

namespace bdsm::output {

/// Which pulls of the strings on their bridges the microphones hear.
enum class MicPulls : std::uint8_t {
  two,    ///< up and down, and across: what every live board works with
  three,  ///< and along the strings, which only the full board has
};

/// How many patterns of either kind each layer of the filters takes, and the row in which the filters have
/// them (the overview). A small value; copies are cheap.
class MicOrder {
 public:
  /// A number for each layer.
  using Layers = std::array<int, MicPlan::kLayers>;
  /// Eight patterns that stand side by side.
  struct Group {
    bool along = false;  ///< of the pulls along the strings, not of the others
    int number = 0;      ///< which group of that kind
  };

  /// One kind of patterns, in the order of the file.
  MicOrder() noexcept = default;
  /// What the board's file says; for a file of which missing() finds nothing amiss. If it says nothing, all
  /// is zero, and MicPlan refuses that.
  MicOrder(const ModeTable& board, MicPulls pulls) noexcept
      : others_(numbers(board, "layer.patterns")),
        along_(pulls == MicPulls::three ? numbers(board, "along.layers") : Layers{}) {}

  /// The name of the array that is missing from the board's file or cannot be these numbers; null if there is
  /// none. A row of two kinds goes by whole groups of eight.
  [[nodiscard]] static const char* missing(const ModeTable& board, MicPulls pulls) noexcept {
    const bool both = pulls == MicPulls::three;
    if (!possible(board.find("layer.patterns"), both)) return "layer.patterns";
    if (both && !possible(board.find("along.layers"), both)) return "along.layers";
    return nullptr;
  }

  /// Whether there are patterns for the pulls along the strings.
  [[nodiscard]] bool both() const noexcept { return along_[0] > 0; }
  /// How many patterns each layer takes, of both kinds together: for MicPlan::Spec.
  [[nodiscard]] Layers patterns() const noexcept {
    Layers sum = others_;
    for (std::size_t j = 0; j < sum.size(); ++j) sum[j] += along_[j];
    return sum;
  }
  /// How many of the pulls along the strings each layer takes.
  [[nodiscard]] const Layers& along() const noexcept { return along_; }

  /// Group `g` of the row. Of a group behind all layers it says nothing sensible.
  [[nodiscard]] Group operator[](int g) const noexcept {
    if (!both()) return {false, g};
    int others = 0, along = 0;  // what the later layers take, in groups: it stands first
    for (std::size_t j = others_.size(); j-- > 0;) {
      const int here = others_[j] / kMicLanes, its = along_[j] / kMicLanes;
      if (g < here + along) return {false, g - along};
      if (g < here + its) return {true, g - here};
      others = here, along = its;
    }
    return {true, g - others};
  }

 private:
  /// An array of four numbers as whole ones; zeros if it is not there.
  static Layers numbers(const ModeTable& board, const char* name) noexcept {
    Layers out{};
    const TableArray a = board.find(name);
    if (a.is(out.size(), 1))
      for (std::size_t j = 0; j < out.size(); ++j) out[j] = static_cast<int>(a.number(j));
    return out;
  }
  /// Whether the array has a whole number for each layer, 1 or more and never more than the one before it,
  /// and, if they are to be `whole` groups, multiples of eight.
  static bool possible(const TableArray& a, bool whole) noexcept {
    if (!a.is(MicPlan::kLayers, 1)) return false;
    double most = 4096.0;
    for (std::size_t j = 0; j < MicPlan::kLayers; ++j) {
      const double n = a.number(j);
      if (!(n >= 1.0 && n <= most) || n != std::floor(n)) return false;
      if (whole && std::fmod(n, kMicLanes) != 0.0) return false;
      most = n;
    }
    return true;
  }

  Layers others_{};  ///< [layer]: patterns of the pulls up and down and across
  Layers along_{};   ///< [layer]: and of those along the strings; zeros without them
};

}  // namespace bdsm::output
