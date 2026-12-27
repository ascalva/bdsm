#pragma once
// -- Plugin / MicView: the piano and its microphones, in three views ----------------------------------------
// OBJECT:    MicView, the drawing of the piano that is heard with its four microphones in it, which a hand
//            moves and turns with the mouse.
// INVARIANT: a microphone is drawn where it is set and nowhere else, and a ring where it is heard; one that a
//            view has no room for stands at its edge with an arrow to where it is, unless it is off, and then
//            it isn't there at all; a hand gives places in
//            whole millimeters, or the nearest one that is allowed, and never changes the coordinate that its
//            view doesn't show; the scale never changes while a hand has something.
// ENFORCED:  test: test_plugin_window.cpp ("... a place there and back", "... the piano's own case", "... a
//            hand moves a microphone", "... a hand turns a microphone", "... every microphone in sight").
// SEE:       piano_lines.hpp (the three views and the piano in them); mic_place.hpp (measures, and what a
//            hand may do); pattern.hpp (the shapes around the microphones); piano_editor.hpp (the window
//            around it); ADR-0007 6.
//
// The elevation at the top left is what the audience sees, the plan below it what one sees from above, and
// the section to the right what the player sees where the piano is cut. A microphone appears in all three.
// Taken in one of them it moves by the two coordinates which that view shows. The section is always cut
// through the microphone that was taken last, the chosen one, and goes along with it.
//
//        .-.
//       ( o )--->     o    the microphone, in its pair's color, with its letters
//        '-'          ( )  how much it hears of each direction in the view's plane;  ---> the way it points
//         O           O    a ring: where it is heard already, a tenth of a second behind a quick hand
//
// The chosen one has dotted ties from view to view and three measures, X, Y and Z, and its arrow has a knob.
//
// Turning. The arrow is a stick of one length in space, seen from the side: it looks shorter the more it
// points towards the eye or away from it. The hand has its tip, and the stick follows. So a microphone can be
// pointed anywhere from any view, but for the change from "towards the eye" to "away from it", which goes
// over the longest arrow.
//
//   length on the screen    s = 0: straight at the eye or away, the knob beside the microphone
//                           s = 1: in the view's plane; a hand that is farther out only turns it
//
// If its pair is linked the other one goes along: by the same way, and with the same turn in space.
//
// The scale. The drawing begins with the largest scale at which every microphone that is on can be seen in
// all three views. The wheel, or zoom(), shows more of the room or less. When something else than a hand puts
// a microphone where the views end, a menu, a typed number or a project, the scale goes down until it is
// seen.
//
// The quarter that no view needs has the list of the piano's parts and the key to the lines.
//
// Not here: who makes the sound follow (GrandProcessor::set_mics); kinds, levels and menus (mic_strip.hpp).

#include <array>
#include <functional>
#include <optional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/output/mic_ways.hpp"

#include "mic_place.hpp"
#include "mic_setup.hpp"
#include "pen.hpp"
#include "piano_lines.hpp"

namespace bdsm::plugin::piano {

/// The piano and its microphones (the overview). For the message thread.
class MicView final : public juce::Component {
 public:
  /// `changed`: a hand has moved or turned something, and this is how all of them stand now. `allowed`: the
  /// nearest place to one at which a microphone may be. `chosen`: a hand has taken this microphone.
  MicView(std::function<void(const MicSetup&)> changed, Allowed allowed, std::function<void(int)> chosen);

  /// The microphones as they stand now.
  void show(const MicSetup& setup);
  /// The board that is heard: the corners of its outline one after the other, x and y in the piano's frame
  /// [m], none if nobody knows them; and what the listed places know of it. True if that is another one.
  bool show_board(PianoLines::Corners outline, const engine::PianoPlan& plan);
  /// Where microphone `mic` is heard now; nothing: nowhere yet.
  void show_heard(int mic, std::optional<output::Vec3> place);
  /// Whether these microphones are what is heard at all; else they are drawn faintly.
  void show_playing(bool plays);
  /// This one is drawn on top, with its measures and the knob of its arrow, and the section goes through it.
  void choose(int mic);
  /// The largest scale at which every microphone that is on can be seen.
  void fit();
  /// Twice as much of the room as fit() has, or back to that.
  void zoom();

  /// Where the views are, and what each of them shows.
  [[nodiscard]] const Axes& axes() const noexcept { return axes_; }
  /// The piano in them.
  [[nodiscard]] const PianoLines& piano() const noexcept { return piano_; }
  /// Where the knob of microphone `mic`'s arrow is.
  [[nodiscard]] juce::Point<float> knob(Side side, int mic) const noexcept;
  /// Whether every microphone that is on can be seen in all three views.
  [[nodiscard]] bool all_in_sight() const noexcept { return in_sight(axes_); }

  void paint(juce::Graphics& g) override;              ///< all of it
  void resized() override;                             ///< the views, with the scale of fit()
  void mouseDown(const juce::MouseEvent& e) override;  ///< takes what is there
  void mouseDrag(const juce::MouseEvent& e) override;  ///< and moves or turns it
  void mouseUp(const juce::MouseEvent& e) override;    ///< and lets go
  void mouseMove(const juce::MouseEvent& e) override;  ///< shows whether there is something to take
  /// Nearer or farther.
  void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

 private:
  using Point = juce::Point<float>;  ///< a place on the screen [px]
  /// What a hand has taken.
  struct Grip {
    int mic = 0;              ///< whose
    Side side = Side::above;  ///< in which view
    bool turns = false;       ///< it has the knob, not the microphone
    MicSetup from;            ///< how all of them stood when it was taken
    Point off;                ///< from the point that it has to the pointer
  };

  /// Microphone `mic`'s setting.
  [[nodiscard]] const output::MicSetting& at(int mic) const noexcept { return setup_.stand(mic).at; }
  /// Whether these axes have every microphone that is on well inside each view.
  [[nodiscard]] bool in_sight(const Axes& axes) const noexcept;
  /// fit()'s scale, in octaves from the largest one.
  [[nodiscard]] float fitting() const noexcept;
  /// The scale that is so many octaves from the largest one.
  void scale_to(float far);
  /// Where a microphone's sign stands: at its place, or if that isn't in sight at the view's edge; nowhere if
  /// it is off besides.
  [[nodiscard]] std::optional<Point> sign(Side side, int mic) const noexcept;
  /// What a hand would take at a point; nothing, if there is nothing near.
  [[nodiscard]] std::optional<Grip> grip_at(Point p) const;
  /// How the microphones stand when the hand is at a point.
  [[nodiscard]] MicSetup follow(const Grip& grip, Point p) const;

  /// One view: its squares, the piano, its name.
  void paint_view(const Pen& pen, Side side, double cut) const;
  /// The chosen one's ties and measures.
  void paint_measures(const Pen& pen) const;
  /// One microphone in one view.
  void paint_mic(const Pen& pen, Side side, int mic) const;

  std::function<void(const MicSetup&)> changed_;                            ///< the constructor's
  Allowed allowed_;                                                         ///< -
  std::function<void(int)> chosen_;                                         ///< -
  PianoLines::Corners outline_;                                             ///< show_board()'s
  PianoLines piano_;                                                        ///< the piano around it
  MicSetup setup_;                                                          ///< as they stand
  std::array<std::optional<output::Vec3>, engine::MicRig::kMics> heard_{};  ///< where they are heard
  std::optional<Grip> grip_;                                                ///< what a hand has now
  int on_top_ = 0;                                                          ///< choose()'s
  bool plays_ = false;                                                      ///< show_playing()'s
  float far_ = 0.0F;                                                        ///< the scale: scale_to()'s
  Axes axes_{{}, 0.0F};                                                     ///< the views at this scale
};

}  // namespace bdsm::plugin::piano
