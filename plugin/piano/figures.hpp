#pragma once
// -- Plugin / Figures: the strings, the hammers, the dampers and the tuning ---------------------------------
// OBJECT:    StringFigure, HammerFigure, DamperFigure and TuningFigure: four of the window's six figures.
// INVARIANT: every line of a figure is a quantity of the piano as it is set now; key_at() names the key whose
//            line lies under a place of the last picture.
// ENFORCED:  test: test_plugin_figures.cpp ("figures: ...").
// SEE:       piano_figure.hpp (the other two: the piano with its soundboard, and with its microphones);
//            scene.hpp (what they are drawn from); stage.hpp (what a hand does on them).
//
// Strings. Each key's strings are one line of their true length, the lowest at the bottom, all centered, so
// that together they stand like a tower. A string that sounds rises in the shape in which it swings: the sum
// of its partials' waves, sin(p pi x), as far up as they reach at that place, and moving within that. A disc
// marks where its hammer strikes, and lights up when it does.
//
// Hammers. A hammer's push on its string is a short bump. The keys' bumps are the rays of a circle, the
// lowest key at the top, from there on the odd ones down one side and the even ones down the other, until the
// highest meets at the bottom. A ray is as long as the felt touches the string, in thousandths of a second,
// and as broad as the push is strong. The time goes roughly as
//
//   t = 4.2 ms e^(-k/48) (v / 2 m/s)^-0.2           k the key from 0 to 87, v the hammer's speed
//
// longer for the heavy, soft hammers of the bass, and shorter the harder one plays; the push is the hammer's
// weight times its speed over that time. In the middle lies what happens in the felt: pressed in, it pushes
// back harder than when it lets go, and the area between the two ways is the energy that it keeps. So the
// loop is an eye, which opens the wider the harder the last stroke was.
//
// Dampers. The keys are lines across a circle, the lowest at the bottom. The bright part of each is how long
// it rings when its key is let go, from a quarter of a second on by a scale of factors: all the way across
// means as long as if it had no damper. So the pedal, which lifts the dampers, fills the circle from the
// left, and the top is always full, since the highest keys have none.
//
// Tuning. The octave is the circle, C at the top, the cents clockwise, and each of the twelve notes lies
// where the tuning puts it. A fifth is a line between two of them. Two strings a pure fifth apart sound as
// one, and the line is straight; others beat, and theirs swings as often as they do. Fainter lines join the
// major thirds, brighter the purer they are. What sounds lights up its notes, and a chord fills its corners.

#include <array>
#include <vector>

#include "scene.hpp"

namespace bdsm::plugin::piano {

/// The strings (the overview).
class StringFigure final : public Figure {
 public:
  /// The tower of strings, each in its own motion.
  void draw(Canvas& on, const Scene& scene, std::vector<Word>& words) override;
  /// The key whose string lies at `p`, a little beyond its ends as well.
  [[nodiscard]] int key_at(Spot p) const override;
  /// How far up `p` is, in keys from the lowest one: a hand that goes from one place to another has passed
  /// all whole numbers between the two.
  [[nodiscard]] float key_height(Spot p) const { return 87.0F - (p.y - top_) / step_; }
  /// Whether `p` lies on key k's string from left to right.
  [[nodiscard]] bool on_string(int k, Spot p) const;

 private:
  const GrandShape* piano_ = nullptr;  ///< the last picture's
  float middle_ = 0.0F;                ///< where the strings' middles are [pt]
  float top_ = 0.0F;                   ///< the highest string's height [pt]
  float step_ = 1.0F;                  ///< from one to the next [pt]
  float scale_ = 1.0F;                 ///< points to the meter
  std::vector<Spot> line_;             ///< a string's
  Horizon front_;                      ///< the strings in front
};

/// The hammers (the overview).
class HammerFigure final : public Figure {
 public:
  /// The rays, and the eye in their middle.
  void draw(Canvas& on, const Scene& scene, std::vector<Word>& words) override;
  /// The key whose ray points there.
  [[nodiscard]] int key_at(Spot p) const override;

 private:
  /// The eye in the middle, for the last key that was struck.
  void draw_eye(Canvas& on, const Scene& scene);

  Spot middle_;                         ///< the circle's [pt]
  float inner_ = 0.0F;                  ///< where the rays begin [pt]
  int last_ = 39;                       ///< the key that was struck last
  std::array<float, kKeys> flashed_{};  ///< every key's light in the last picture
  float since_s_ = 9.0F;                ///< and how long ago that was
  std::vector<Spot> line_;              ///< a ray's edge
};

/// The dampers (the overview).
class DamperFigure final : public Figure {
 public:
  /// The lines across the circle, and the pedal's part of them.
  void draw(Canvas& on, const Scene& scene, std::vector<Word>& words) override;
  /// The key whose line lies at that height within the circle.
  [[nodiscard]] int key_at(Spot p) const override;
  /// How far down the pedal is if a hand has it at `p`: its left end is up, its right end down.
  [[nodiscard]] float pedal_at(Spot p) const;

 private:
  Spot middle_;             ///< the circle's [pt]
  float radius_ = 1.0F;     ///< and its size [pt]
  std::vector<Spot> line_;  ///< a key's
  Horizon front_;           ///< the lines in front
};

/// The tuning (the overview).
class TuningFigure final : public Figure {
 public:
  /// The circle, its twelve notes and the lines between them.
  void draw(Canvas& on, const Scene& scene, std::vector<Word>& words) override;
  /// The note, 0 for C, that lies at `p`; -1: none does.
  [[nodiscard]] int note_at(Spot p) const;
  /// How far above the C the place on the circle is that `p` points at [cent], 0 to 1200.
  [[nodiscard]] float cents_at(Spot p) const;

 private:
  Spot middle_;                    ///< the circle's [pt]
  std::array<Spot, 12> notes_{};   ///< where the notes are [pt]
  std::array<float, 12> phase_{};  ///< where each fifth, from this note up, is in its beat [rad]
  std::vector<Spot> line_;         ///< a fifth's
};

}  // namespace bdsm::plugin::piano
