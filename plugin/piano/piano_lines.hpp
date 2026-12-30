#pragma once
// -- Plugin / PianoLines: a piano as an engineer draws it, in three views to one scale ----------------------
// OBJECT:    Side, the three views; Axes, where each of them is on the screen and what it shows of the
//            piano's frame; and PianoLines, the piano's own lines in them: case, lid, board, and where there
//            is a drawing also bridges, ribs and strings.
// INVARIANT: the views have one scale, and a place has the same x in the two on the left and the same z in
//            the two at the top; what is drawn of the board, the rim's inner side, the lid and the floor
//            stands where the microphones' sound was computed for; of the board's inside nothing is drawn
//            that its numbers don't have.
// ENFORCED:  test: test_plugin_window.cpp ("... a place there and back", "... the piano's own case").
// SEE:       piano_drawing.hpp (the numbers of a piano's inside); mic_rig.hpp (the frame);
//            tools/bdsmtools/mics/case.py (the case of the sound); mic_view.hpp (who shows this, with the
//            microphones in it).
//
// Three views, as a drawing in first-angle projection has them. The view from above stands under the one from
// the front, and what one sees from the left, where the player sits, stands to the right of it:
//
//        x ->            y ->
//      +---------------+--------------+     elevation   from the audience, the lid open towards it
//    z | elevation     | section A-A  |     plan        from above, the audience below
//    ^ |               |              |     section     cut across where a microphone stands, from the
//      +---------------+--------------+                 player's side
//    y | plan          | free         |
//    v |               |              |     All lengths are meters until Axes makes pixels of them.
//      +---------------+--------------+
//
// So a microphone is on one upright line in the two views on the left, and on one level line in the two at
// the top. How much room each view gets depends on the piano and on the scale. Near, the piano fills it, with
// the same margins in meters around a small one and a large one, so a concert grand is drawn to a smaller
// scale. Farther away most of what is gained goes to y, on the audience's side, since that is where
// microphones stand that are not at the piano; then all sides gain.
//
// The case. The sound of the files belongs to a board with walls right around it, 0.12 m under it to 0.20 m
// over it, a lid of the board's own form, hinged at the top of the bass wall and 35 degrees open, and a floor
// (case.py). The walls have no thickness there. A drawing needs some, so the rim gets 75 mm outside of them,
// and the case goes on to the keys. That part, the legs and the pedals are for the eye alone.
//
//   a corner (x, y) of the board      the open lid has it at y cos 35, z = 0.20 + y sin 35 degrees
//
// The section is cut through the case where x is what somebody asks for. Walls, bridges and strings that lie
// there are drawn where they are cut, with y from their outlines.
//
// A board without a drawing gets the case around its outline; one without an outline, a plain box.

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include <juce_graphics/juce_graphics.h>

#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/output/mic_ways.hpp"

#include "pen.hpp"
#include "piano_drawing.hpp"

namespace bdsm::plugin::piano {

/// The views (the overview).
enum class Side : std::uint8_t {
  audience,  ///< the elevation, as the audience sees the piano: x to the right, z up
  above,     ///< the plan, from above: x to the right, y down
  section    ///< cut across, as the player looks: y to the right, z up
};
/// All of them.
inline constexpr std::array<Side, 3> kSides{Side::audience, Side::above, Side::section};

/// Where the views are, and what they show (the overview). A value; it changes with the scale.
class Axes {
 public:
  static constexpr float kFarthest = 2.0F;  ///< the smallest scale, in octaves below the nearest one

  /// In `all`, `far` octaves from the scale at which a piano fills the views whose case has these ends and
  /// these sides [m] (PianoLines::along() and across()).
  Axes(juce::Rectangle<float> all, float far, juce::Range<double> along, juce::Range<double> across) noexcept;

  /// Pixels to a meter.
  [[nodiscard]] float scale() const noexcept { return scale_; }
  /// A view's part of the picture.
  [[nodiscard]] juce::Rectangle<float> area(Side side) const noexcept;
  /// The quarter that no view needs.
  [[nodiscard]] juce::Rectangle<float> free() const noexcept;
  /// The view at a point; none in the free quarter, or outside.
  [[nodiscard]] std::optional<Side> side_at(juce::Point<float> p) const noexcept;
  /// Where a place in the piano's frame [m] is in a view.
  [[nodiscard]] juce::Point<float> to_screen(Side side, output::Vec3 at) const noexcept;
  /// And back: the place at `p`, with the coordinate that the view doesn't show from `like`.
  [[nodiscard]] output::Vec3 from_screen(Side side, juce::Point<float> p, output::Vec3 like) const noexcept;

 private:
  juce::Rectangle<float> all_;                        ///< the picture
  float scale_ = 1.0F;                                ///< pixels to a meter
  float low_x_ = 0.0F, low_y_ = 0.0F, low_z_ = 0.0F;  ///< the lowest x, y and z that are shown [m]
  float across_ = 0.0F;                               ///< where the views on the left end [px]
  float down_ = 0.0F;                                 ///< and those at the top [px]
};

/// One piano's lines (the overview). Made when a board is loaded; painting changes nothing. For the message
/// thread.
class PianoLines {
 public:
  using Corners = std::vector<juce::Point<double>>;  ///< a closed line, x and y in the piano's frame [m]
  static constexpr double kRim = 0.075;              ///< the rim's thickness, for the eye [m]
  static constexpr double kFloor = -0.78;            ///< the floor's z [m]

  /// The usual piano's plain box, until there is a board.
  PianoLines() : PianoLines({}, engine::kSteinwayB) {}
  /// The piano around a board with this outline and plan. An outline of fewer than three corners: a plain
  /// box around the plan.
  PianoLines(Corners outline, const engine::PianoPlan& plan);

  /// Its drawing, if there is one.
  [[nodiscard]] const PianoDrawing* drawing() const noexcept { return drawing_; }
  /// What the listed places know of it.
  [[nodiscard]] const engine::PianoPlan& plan() const noexcept { return plan_; }
  /// The case from above, closed.
  [[nodiscard]] const Corners& outside() const noexcept { return case_; }
  /// Where it is cut for a microphone at x: there, but never beside the piano.
  [[nodiscard]] double cut_at(double x) const noexcept;
  /// Its lowest and its highest x [m].
  [[nodiscard]] juce::Range<double> along() const noexcept { return {front_, tail_}; }
  /// And y [m].
  [[nodiscard]] juce::Range<double> across() const noexcept { return {bass_, treble_}; }

  /// The piano in one view, with the section at `cut`, and its own measures.
  void paint(const Pen& pen, const Axes& axes, Side side, double cut) const;

 private:
  /// From the audience.
  void paint_elevation(const Pen& pen, const Axes& axes) const;
  /// From above, with the marks of the section.
  void paint_plan(const Pen& pen, const Axes& axes, double cut) const;
  /// Cut across.
  void paint_section(const Pen& pen, const Axes& axes, double cut) const;
  /// The lid's edge when it is shut: the board's line round the tail. In front, where its flap has the
  /// hinges, it goes straight from one side to the other, whatever steps the board's edge has under it.
  [[nodiscard]] std::span<const juce::Point<double>> lid() const noexcept;

  engine::PianoPlan plan_;                 ///< the constructor's
  const PianoDrawing* drawing_ = nullptr;  ///< the board's
  bool known_ = false;                     ///< the outline is the board's own
  Corners board_;                          ///< the board, from its front corner at the bass round the tail
  Corners edge_;                           ///< its front edge, from the treble to the bass; open
  Corners inside_;                         ///< the rim's inner side, open towards the keys
  Corners case_;                           ///< its outer side, with the keys' part
  double front_ = 0.0, tail_ = 0.0;        ///< the case's ends [m]
  double bass_ = 0.0, treble_ = 0.0;       ///< and its sides [m]
  double arm_ = 0.0;                       ///< where the case comes down to the keys [m]
};

/// Where the closed line `corners` crosses the line of one x, by growing y: entered and left in turns.
[[nodiscard]] std::vector<double> crossings(std::span<const juce::Point<double>> corners, double x);

}  // namespace bdsm::plugin::piano
