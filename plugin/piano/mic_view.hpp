#pragma once
// -- Plugin / MicView: the piano and its microphones, from the audience and from above ----------------------
// OBJECT:    MicView, a picture of the piano in two views with its four microphones in it, which a hand moves
//            and turns with the mouse.
// INVARIANT: both views have one scale, and what is drawn of the case, the lid and the floor is what the
//            microphones' sound was computed for, once it is told the board's outline; a microphone is drawn
//            where it is set and nowhere else, and a ring where it is heard; a hand gives places in whole
//            millimeters, or the nearest one that is allowed, and never changes the coordinate that its view
//            doesn't show.
// ENFORCED:  test: test_plugin_window.cpp ("... a place there and back", "... the case has the board's
//            outline", "... a hand moves a microphone", "... a hand turns a microphone").
// SEE:       mic_rig.hpp (the piano's frame, and what stands in it); mic_setup.hpp (pairs that are linked);
//            piano_editor.hpp (the window around it); ADR-0007 6.
//
// Two views, one above the other, with x to the right in both. That is how a concert audience has the piano:
// the keyboard on the left, the tail on the right, the lid open towards them.
//
//   from the audience     x to the right, z up       the floor, the case, the lid behind it
//   from above            x to the right, y down     the audience is below the piano
//
// The case goes around the board without a gap, because that is the piano whose sound the files have
// (tools/bdsmtools/mics/case.py). A board that is computed from a piano's plan has an outline, long at the
// bass and curved in at the treble; the first one was a plate that fills its rectangle, 2.10 m by 1.45 m, and
// that is drawn until show_outline() tells of another. The lid is the same shape once more, turned up around
// the straight side:
//
//   a corner (x, y) of the outline       the open lid has it at  y cos 35, z = 0.20 + y sin 35 degrees
//
// The keys, the legs, the strings and the player's bench are there for the eye alone.
//
// A microphone appears in both views. Taken in the upper one it moves along the piano and up or down, in the
// lower one along the piano and nearer or farther. Around it stands how much it hears of each direction that
// lies in the view (its pattern).
//
//        .-.
//       ( o )---*     o    the microphone, in its pair's color, with its letter and its side
//        '-'          ( )  its pattern;  ---*  the way it points, with a knob to turn it by
//         O           O    a ring: where it is heard already, a tenth of a second behind a quick hand
//
// Turning. The arrow is a stick of one length in space, seen from the side: it looks shorter the more it
// points towards the eye or away from it. The hand has its tip, and the stick follows. So a microphone can be
// pointed anywhere from either view, but for the change from "towards the eye" to "away from it", which goes
// over the longest arrow.
//
//   length on the screen    s = 0: straight at the eye or away, the knob beside the microphone
//                           s = 1: in the view's plane; a hand that is farther out only turns it
//
// If its pair is linked the other one goes along: by the same way, and with the same turn in space. The
// wheel, or zoom(), shows more of the room.
//
// Not here: who makes the sound follow (GrandProcessor::set_mics); kinds, levels and menus (mic_strip.hpp).

#include <array>
#include <functional>
#include <optional>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/output/mic_ways.hpp"

#include "mic_setup.hpp"

namespace bdsm::plugin::piano {

// ===========================================================================================================
// Colors and names, for all of the window
// ===========================================================================================================

/// The window's colors (0xAARRGGBB).
namespace color {
inline constexpr juce::uint32 kGround = 0xff1b1d21;  ///< the window
inline constexpr juce::uint32 kPanel = 0xff25282d;   ///< a part of it
inline constexpr juce::uint32 kLine = 0xff4a4f57;    ///< what separates, what is far
inline constexpr juce::uint32 kPiano = 0xff8b9099;   ///< the piano's edges
inline constexpr juce::uint32 kText = 0xffe2e0da;    ///< words
inline constexpr juce::uint32 kSoft = 0xff9a9ea6;    ///< words that matter less
/// The two pairs.
inline constexpr std::array<juce::uint32, engine::MicRig::kMics / 2> kPair{0xffe8a33d, 0xff62aeea};
}  // namespace color

/// The microphones as the window names them, in a rig's order.
inline constexpr std::array<const char*, engine::MicRig::kMics> kMicTitles{"A left", "A right", "B left",
                                                                           "B right"};

// ===========================================================================================================
// The picture
// ===========================================================================================================

/// The piano and its microphones (the overview). For the message thread.
class MicView final : public juce::Component {
 public:
  /// The views.
  enum class Side {
    audience,  ///< the upper one, as the audience sees the piano
    above      ///< the lower one, from above
  };

  /// `changed`: a hand has moved or turned something, and this is how all of them stand now. `allowed`: the
  /// nearest place to one at which a microphone may be. `chosen`: a hand has taken this microphone.
  MicView(std::function<void(const MicSetup&)> changed, std::function<output::Vec3(output::Vec3)> allowed,
          std::function<void(int)> chosen);

  /// The microphones as they stand now.
  void show(const MicSetup& setup);
  /// The board that is heard: the corners of its outline one after the other, x and y in the piano's frame
  /// [m]. Fewer than three of them: a board that fills its rectangle (the overview).
  void show_outline(std::vector<juce::Point<double>> corners);
  /// Where microphone `mic` is heard now; nothing: nowhere yet.
  void show_heard(int mic, std::optional<output::Vec3> place);
  /// Whether these microphones are what is heard at all; else they are drawn faintly.
  void show_playing(bool plays);
  /// This one is drawn on top, with the knob of its arrow, and its place in words.
  void choose(int mic);
  /// From near to far, which shows twice as much of the room, or back.
  void zoom();

  /// Where a place in the piano's frame [m] is drawn in a view.
  [[nodiscard]] juce::Point<float> to_screen(Side side, output::Vec3 at) const noexcept;
  /// And back: the place at `p`, with the coordinate that the view doesn't show from `like`.
  [[nodiscard]] output::Vec3 from_screen(Side side, juce::Point<float> p, output::Vec3 like) const noexcept;
  /// Where the knob of microphone `mic`'s arrow is.
  [[nodiscard]] juce::Point<float> knob(Side side, int mic) const noexcept;
  /// How much of the pressure alone a microphone hears, about: 1 an omni, 0.5 a cardioid, 0 a figure-8. For
  /// the picture of its pattern; the real ones change with the frequency.
  [[nodiscard]] static double pressure_of(const output::MicSetting& s) noexcept;

  void paint(juce::Graphics& g) override;              ///< all of it
  void mouseDown(const juce::MouseEvent& e) override;  ///< takes what is there
  void mouseDrag(const juce::MouseEvent& e) override;  ///< and moves or turns it
  void mouseUp(const juce::MouseEvent& e) override;    ///< and lets go
  void mouseMove(const juce::MouseEvent& e) override;  ///< shows whether there is something to take
  /// Nearer or farther.
  void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

 private:
  /// What a hand has taken.
  struct Grip {
    int mic = 0;              ///< whose
    Side side = Side::above;  ///< in which view
    bool turns = false;       ///< it has the knob, not the microphone
    MicSetup from;            ///< how all of them stood when it was taken
    juce::Point<float> off;   ///< from the point that it has to the pointer
  };

  /// A view's part of the component.
  [[nodiscard]] juce::Rectangle<float> area(Side side) const noexcept;
  /// Pixels to a meter when it is near.
  [[nodiscard]] float near_scale() const noexcept;
  /// And now.
  [[nodiscard]] float scale() const noexcept;
  /// What a hand would take at a point; nothing, if there is nothing near.
  [[nodiscard]] std::optional<Grip> at(juce::Point<float> p) const;
  /// How the microphones stand when the hand is at a point.
  [[nodiscard]] MicSetup follow(const Grip& grip, juce::Point<float> p) const;
  /// `place` in whole millimeters, or the nearest one that is allowed.
  [[nodiscard]] output::Vec3 settle(output::Vec3 place) const;

  /// The outline in a view, with every corner where `place` puts it: the board as it is, or the lid.
  [[nodiscard]] juce::Path drawn(Side side,
                                 const std::function<output::Vec3(juce::Point<double>)>& place) const;
  /// The piano, its room and the words, in one view.
  void paint_piano(juce::Graphics& g, Side side) const;
  /// One microphone in one view.
  void paint_mic(juce::Graphics& g, Side side, int mic) const;
  /// The chosen one's place in words.
  void paint_words(juce::Graphics& g) const;

  std::function<void(const MicSetup&)> changed_;                            ///< the constructor's
  std::function<output::Vec3(output::Vec3)> allowed_;                       ///< -
  std::function<void(int)> chosen_;                                         ///< -
  std::vector<juce::Point<double>> outline_;                                ///< the board's corners
  MicSetup setup_;                                                          ///< as they stand
  std::array<std::optional<output::Vec3>, engine::MicRig::kMics> heard_{};  ///< where they are heard
  std::optional<Grip> grip_;                                                ///< what a hand has now
  int on_top_ = 0;                                                          ///< choose()'s
  bool plays_ = false;                                                      ///< show_playing()'s
  float far_ = 0.0F;  ///< from 0, near, to 1, twice as much of the room
};

}  // namespace bdsm::plugin::piano
