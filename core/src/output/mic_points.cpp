// -- Output / MicPoints: reading the points and the strings' ends from the board's file ---------------------
// OBJECT:    the functions of mic_points.hpp: the arrays of either kind of pulls, whether they fit each
//            other, and how the two kinds are put together.
// INVARIANT: that header's.
// ENFORCED:  that header's.
// SEE:       mic_points.hpp (the model); tools/bdsmtools/mics/make.py (what each array holds).

#include "bdsm/output/mic_points.hpp"

#include <algorithm>
#include <cmath>

namespace bdsm::output {

namespace {

/// The largest number that the arrays may hold: a share or a weight is about 1.
constexpr double kMost = 1e6;

/// The four arrays of one kind of pulls.
struct Kind {
  const char *first_name, *weight_name, *point_name, *share_name;  ///< what they are called
  TableArray first;                                                ///< (runs + 1): the points by runs
  TableArray weight;                                               ///< [points][patterns]
  TableArray point, share;                                         ///< [ends][4]

  /// Those for the pulls along the strings, or the others.
  Kind(const ModeTable& board, bool along) noexcept
      : first_name(along ? "along.first" : "run.first"),
        weight_name(along ? "along.weight" : "pattern.weight"),
        point_name(along ? "along.point" : "string.point"),
        share_name(along ? "along.point_weight" : "string.point_weight"),
        first(board.find(first_name)),
        weight(board.find(weight_name)),
        point(board.find(point_name)),
        share(board.find(share_name)) {}

  /// How many points there are.
  [[nodiscard]] std::size_t points() const noexcept { return weight.rows; }
  /// How many runs of points.
  [[nodiscard]] std::size_t runs() const noexcept { return first.rows - 1; }

  /// The first array that is missing or does not fit the others, for so many patterns; null if there is none.
  [[nodiscard]] const char* missing(int patterns) const noexcept {
    if (weight.cols < static_cast<std::size_t>(patterns) || !weight.is(weight.rows, weight.cols) ||
        weight.rows == 0 || weight.rows > 4096 || !weight.within(kMost))
      return weight_name;
    if (!first.is(first.rows, 1) || first.rows < 2 || first.number(0) != 0.0 ||
        first.number(runs()) != static_cast<double>(points()))
      return first_name;
    for (std::size_t r = 0; r < runs(); ++r)  // rising from 0 to the points, they are all in range
      if (!(first.number(r + 1) > first.number(r)) || first.number(r) != std::floor(first.number(r)))
        return first_name;
    if (!point.is(point.rows, 4) || point.rows == 0 || point.rows > 1 << 16) return point_name;
    for (std::size_t i = 0; i < point.size(); ++i) {
      const double p = point.number(i / 4, i % 4);
      if (!(p >= 0.0 && p < static_cast<double>(points())) || p != std::floor(p)) return point_name;
    }
    if (!share.is(point.rows, 4) || !share.within(kMost)) return share_name;
    return nullptr;
  }
};

/// How many there are of everything, in files of which nothing is missing.
struct Counts {
  std::size_t inputs, points, runs, patterns;

  /// Of the kinds that `pulls` asks for.
  Counts(const Kind& others, const Kind& along, const MicOrder& order) noexcept
      : inputs(others.point.rows + (order.both() ? along.point.rows : 0)),
        points(others.points() + (order.both() ? along.points() : 0)),
        runs(others.runs() + (order.both() ? along.runs() : 0)),
        patterns(static_cast<std::size_t>(order.patterns()[0])) {}
};

}  // namespace

/// How many patterns there are first, because the weights have to have as many; then each kind by itself;
/// then whether both speak of the same strings.
const char* MicPoints::missing(const ModeTable& board, MicPulls pulls) noexcept {
  if (const char* const name = MicOrder::missing(board, pulls)) return name;
  const MicOrder order(board, pulls);
  const Kind others(board, false), along(board, true);
  if (const char* const name = others.missing(order.patterns()[0] - order.along()[0])) return name;
  if (others.point.rows % 2 != 0) return others.point_name;
  if (pulls == MicPulls::two) return nullptr;
  if (const char* const name = along.missing(order.along()[0])) return name;
  return 2 * along.point.rows == others.point.rows ? nullptr : along.point_name;
}

/// The four arrays of init().
std::size_t MicPoints::required_bytes(const ModeTable& board, MicPulls pulls) noexcept {
  const Counts n(Kind(board, false), Kind(board, true), MicOrder(board, pulls));
  return Arena::bytes_for<int>(4 * n.inputs) + Arena::bytes_for<double>(4 * n.inputs) +
         Arena::bytes_for<double>(n.points * n.patterns) + Arena::bytes_for<int>(n.runs + 1);
}

/// The kinds one after the other: the ends as they come, the points and the runs of the second one counted on
/// from the first one's. A group of patterns in the row takes its weights from its own kind, and is 0 at the
/// other one's points.
Status MicPoints::init(Arena& arena, const ModeTable& board, MicPulls pulls) noexcept {
  strings_ = 0;
  if (missing(board, pulls) != nullptr) return Status::invalid_argument;
  const MicOrder order(board, pulls);
  const Kind kinds[2] = {{board, false}, {board, true}};
  const Counts n(kinds[0], kinds[1], order);
  point_ = arena.alloc<int>(4 * n.inputs), share_ = arena.alloc<double>(4 * n.inputs);
  pattern_ = arena.alloc<double>(n.points * n.patterns), run_ = arena.alloc<int>(n.runs + 1);
  if (arena.failed()) return Status::out_of_memory;

  std::size_t input = 0, point = 0, run = 0;  // of the kinds before
  for (const Kind& kind : kinds) {
    const bool along = &kind != kinds;
    if (along && !order.both()) break;
    for (std::size_t i = 0; i < kind.point.size(); ++i) {
      point_[4 * input + i] = static_cast<int>(point) + static_cast<int>(kind.point.number(i / 4, i % 4));
      share_[4 * input + i] = kind.share.number(i / 4, i % 4);
    }
    for (std::size_t r = 0; r <= kind.runs(); ++r)
      run_[run + r] = static_cast<int>(point) + static_cast<int>(kind.first.number(r));
    for (std::size_t q = 0; q < n.patterns; ++q) {
      const MicOrder::Group its = order[static_cast<int>(q / 8)];
      if (its.along != along) continue;
      const std::size_t column = 8 * static_cast<std::size_t>(its.number) + q % 8;
      for (std::size_t p = 0; p < kind.points(); ++p)
        pattern_[(point + p) * n.patterns + q] = kind.weight.number(p, column);
    }
    input += kind.point.rows, point += kind.points(), run += kind.runs();
  }
  strings_ = static_cast<int>(kinds[0].point.rows / 2);
  return Status::ok;
}

/// The spans stay this object's: they are good for as long as its arena.
void MicPoints::describe(MicFilters::Spec& to) const noexcept {
  to.inputs = static_cast<int>(point_.size() / 4), to.points = run_.empty() ? 0 : run_.back();
  to.point = point_, to.point_weight = share_;
  to.pattern = pattern_, to.run = run_;
}

}  // namespace bdsm::output
