// -- Plugin / PianoDrawing: the search for a board's drawing ------------------------------------------------
// OBJECT:    drawing_of() (piano_drawing.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as piano_drawing.hpp says.
// SEE:       piano_drawing.hpp (when a drawing belongs to a board).

#include "piano_drawing.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace bdsm::plugin::piano {

namespace {

using Corners = std::span<const juce::Point<double>>;  ///< a closed line [m]

/// All of them. The next piano's goes behind these.
constexpr std::array kDrawings{&kGrand211Drawing, &kGrand274Drawing};
/// How far the two outlines may run from each other [m].
constexpr double kWithin = 0.020;

/// How far `p` is from the closed line through `corners` [m].
double off(juce::Point<double> p, Corners corners) {
  double least = 1e9;
  for (std::size_t i = 0; i < corners.size(); ++i) {
    const juce::Line<double> side(corners[i], corners[(i + 1) % corners.size()]);
    juce::Point<double> nearest;
    least = std::min(least, side.getDistanceFromPoint(p, nearest));
  }
  return least;
}

/// Whether every corner of `a` lies on the line through `b`, near enough.
bool along(Corners a, Corners b) {
  return std::all_of(a.begin(), a.end(), [b](juce::Point<double> p) { return off(p, b) <= kWithin; });
}

}  // namespace

/// Both ways: a small board's corners could all lie on the line of a larger one.
const PianoDrawing* drawing_of(Corners outline) {
  if (outline.size() < 3) return nullptr;
  for (const PianoDrawing* const one : kDrawings) {
    std::vector<juce::Point<double>> its;
    its.reserve(one->outline.size());
    for (const DrawnPoint& p : one->outline) its.emplace_back(0.001 * p.x, 0.001 * p.y);
    if (along(outline, its) && along(its, outline)) return one;
  }
  return nullptr;
}

}  // namespace bdsm::plugin::piano
