#pragma once
// -- Plugin / Stage: the figure in the window's middle, and the hands on it ---------------------------------
// OBJECT:    Stage, the component that shows one of the six figures, lets the strings and the board move, and
//            turns what a hand does there into notes, a pedal, a microphone's place or a tuned note.
// INVARIANT: it plays and sets nothing by itself: all of that goes out through Hands; a key that a hand has
//            pressed here is let go when the hand lets go, when another figure comes, and when the component
//            goes; a click that moves nothing changes nothing; while nothing sounds, moves or is touched no
//            picture is drawn.
// ENFORCED:  test: test_plugin_window.cpp ("... hands on the figures", "... a hand moves a microphone", "...
//            a hand on a note of the tuning").
// SEE:       figures.hpp, piano_figure.hpp (the figures); piano_editor.hpp (who fills the scene and answers
//            the hands); parts.hpp (the parts).
//
//   strings       a touch plays the string for as long as the hand is down; a hand that runs over them plays
//                 every one that it passes, and all sound until it lets go
//   hammers       a touch plays a key, one at a time
//   dampers       from left to right is the way of the sustain pedal, and it stays where the hand leaves it
//   soundboard    a finger on the board makes a wave in the picture, not in the sound; the ring turns; beside
//                 both the hand turns the piano
//   microphones   one can be taken and moved at its height, with the shift key up and down; beside them the
//                 hand turns the piano
//   tuning        a note can be taken and moved along the circle, by as much as the hand goes; the piano is
//                 tuned when the hand lets go
//
// Drawing. A picture has some thousand lines. They are drawn into a Canvas, which knows only how much ink
// lies on each pixel, and then every number from 0 to 255 gets its gray. The words come on top, by JUCE.

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "figures.hpp"
#include "parts.hpp"
#include "piano_figure.hpp"
#include "scene.hpp"

namespace bdsm::plugin::piano {

/// The figure and the hands on it (the overview).
class Stage final : public juce::Component {
 public:
  /// Where a hand's doing goes. All are called on the message thread; none may be empty.
  struct Hands {
    std::function<void(int key, float velocity)> press;  ///< a key goes down, 0 to 1 hard
    std::function<void(int key)> release;                ///< and up again
    std::function<void(float down)> pedal;               ///< the sustain pedal is so far down, 0 to 1
    std::function<void(int mic)> choose_mic;             ///< this microphone is the one that is shown
    /// and is to stand there, as if it had gone at once from where it stood in `from`
    std::function<void(const MicSetup& from, int mic, output::Vec3 place)> move_mic;
    std::function<void()> let_go;                     ///< the hand has left the microphone
    std::function<void(int note, float cents)> tune;  ///< this note is to lie so far above the C
  };

  /// This piano's, with nothing sounding.
  Stage(PianoModel model, Hands hands);
  /// What a hand still has down goes up.
  ~Stage() override { drop(); }

  /// What the figures are drawn from: whoever owns the stage keeps it up to date, and calls wake() when he
  /// has changed something. The piano, its strings, its board and the hand are the stage's own.
  [[nodiscard]] Scene& scene() noexcept { return scene_; }
  /// Something is new: a few more pictures are drawn, even if nothing sounds.
  void wake() noexcept { awake_s_ = 0.8F; }
  /// This piano from now on. Its strings lie still.
  void use(PianoModel model);
  /// Its strings, which the owner tells what they hold and when they are struck.
  [[nodiscard]] StringMotion& strings() noexcept { return strings_; }
  /// Its board, to look at.
  [[nodiscard]] const Plate& board() const noexcept { return *board_; }

  /// This part's figure from now on.
  void show(Part part);
  /// The one that it shows.
  [[nodiscard]] Part part() const noexcept { return part_; }
  /// The piano is seen from there.
  void look_from(PianoFigure::Look look);
  /// Where from it is seen, or will be when it has turned.
  [[nodiscard]] PianoFigure::Look look() const noexcept { return piano_.look(); }
  /// A hand has turned the piano.
  std::function<void()> on_turned;
  /// Other microphones have come, and not from a hand here: one that a hand has it has no more.
  void lose_mic();

  /// So much later [s]: things move on, and a new picture is asked for if there is something new in it.
  void step(float dt_s);
  /// How long the last picture took to draw, words and all [ms].
  [[nodiscard]] double picture_ms() const noexcept { return picture_ms_; }

  void paint(juce::Graphics& g) override;  ///< the figure and its words
  void resized() override { wake(); }      ///< a picture of the new size
  /// At once in the other look, not a picture later.
  void lookAndFeelChanged() override { fresh_ = true, wake(); }
  void mouseMove(const juce::MouseEvent& e) override;  ///< points at something
  void mouseExit(const juce::MouseEvent& e) override;  ///< points at nothing any more
  void mouseDown(const juce::MouseEvent& e) override;  ///< takes hold of it
  void mouseDrag(const juce::MouseEvent& e) override;  ///< moves it, or plays on
  void mouseUp(const juce::MouseEvent& e) override;    ///< lets go

 private:
  /// What a hand has taken hold of.
  enum class Grip : std::uint8_t { none, string, hammer, pedal, board, ring, view, mic, note };

  /// The figure of the part.
  [[nodiscard]] Figure& figure() noexcept;
  /// The figure's picture anew.
  void draw(float scale);
  /// What lies under the pointer.
  void point_at(Spot p);
  /// A key goes down, if it isn't yet.
  void press(int key, float velocity);
  /// All keys that are down here go up.
  void drop();
  void drag_ring(Spot p);             ///< the hand has gone on around the ring
  void drag_mic(Spot p, bool lifts);  ///< or with a microphone
  /// The hand has taken the microphone here, or goes another way with it from here on.
  void hold_mic(Spot p, bool lifts);

  Hands hands_;                   ///< the owner's
  StringMotion strings_;          ///< strings()
  std::unique_ptr<Plate> board_;  ///< board()
  Scene scene_;                   ///< scene()
  Part part_ = Part::board;       ///< part()
  StringFigure tower_;            ///< the strings
  HammerFigure sun_;              ///< the hammers
  DamperFigure moon_;             ///< the dampers
  TuningFigure star_;             ///< the tuning
  PianoFigure piano_;             ///< the piano, with its ring or its microphones

  Grip grip_ = Grip::none;      ///< what the hand has
  std::vector<int> down_;       ///< the keys that it holds down
  Spot from_;                   ///< where it was last
  Spot taken_;                  ///< where it took hold
  PianoFigure::Look look_was_;  ///< how the piano stood then
  float ring_angle_ = 0.0F;     ///< where on the ring the hand is [rad]
  float ring_way_ = 0.0F;       ///< and how far it has turned it [signs]
  MicSetup mics_were_;          ///< the microphones when the hand took one of them
  output::Vec3 mic_was_;        ///< where that one stood then, or when the hand changed its way
  Spot mic_hand_;               ///< and where the hand was then
  bool lifts_ = false;          ///< it moves it up and down
  float note_was_ = 0.0F;       ///< where a note lay when the hand took it [cent],
  float note_hand_ = 0.0F;      ///< where on the circle the hand was then [cent],
  float note_way_ = 0.0F;       ///< and where the note lies now [cent]
  bool note_moves_ = false;     ///< the hand has gone far enough since to mean it

  Canvas canvas_;            ///< the figure in one ink
  std::vector<Word> words_;  ///< and its words
  juce::Image picture_;      ///< the figure in the window's grays
  bool fresh_ = true;        ///< the picture is no longer the scene's
  float awake_s_ = 0.8F;     ///< so long pictures are drawn even if nothing sounds [s]
  double picture_ms_ = 0.0;  ///< picture_ms()
};

}  // namespace bdsm::plugin::piano
