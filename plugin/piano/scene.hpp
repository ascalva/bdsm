#pragma once
// -- Plugin / Scene: what the window's figures are drawn from -----------------------------------------------
// OBJECT:    Scene, all that a figure has to know of the piano at one moment; Word, one word in a figure; and
//            Figure, what the six of them have in common.
// INVARIANT: a figure reads the scene and changes nothing in it, so one picture is of one moment.
// ENFORCED:  structural (Figure::draw takes a constant scene).
// SEE:       figures.hpp, piano_figure.hpp (the figures); stage.hpp (who fills the scene, thirty times a
//            second); canvas.hpp (what they draw on).

#include <array>
#include <optional>
#include <vector>

#include <juce_graphics/juce_graphics.h>

#include "bdsm/control/curves.hpp"

#include "canvas.hpp"
#include "grand_shape.hpp"
#include "mic_setup.hpp"
#include "plate.hpp"
#include "string_motion.hpp"

namespace bdsm::plugin::piano {

/// The piano at this moment (the overview).
struct Scene {
  const GrandShape* piano = nullptr;      ///< its lines
  const StringMotion* strings = nullptr;  ///< how its strings swing
  const Plate* board = nullptr;           ///< and its soundboard
  std::array<bool, kKeys> held{};         ///< the keys that are down
  float pedal = 0.0F;                     ///< the sustain pedal: 0 up, 1 down
  // What it is made of and how it is set.
  std::array<float, kKeys> hammer_kg{};  ///< the hammers' weights [kg]
  std::array<float, kKeys> struck_at{};  ///< where they strike, as a part of the string's length
  std::array<bool, kKeys> damped{};      ///< the keys that have a damper
  TouchCurve touch;                      ///< from a velocity to a hammer's speed
  float damper_strength = 1.0F;          ///< the dampers', 1 the usual one
  float damper_fall_s = 0.055F;          ///< how long they take to fall at a middling release [s]
  LiftCurve lift;                        ///< from the pedal's place to the dampers'
  std::array<float, 12> cents{};         ///< C to B: how far above the C each lies [cent]
  float a4_hz = 440.0F;                  ///< the A above the middle C
  MicSetup mics;                         ///< the microphones
  bool mics_play = false;                ///< and whether they are heard
  int mic = 0;                           ///< the one that the window shows
  std::array<std::optional<output::Vec3>, engine::MicRig::kMics> heard{};  ///< where each is heard now
  // The hand.
  std::optional<Spot> hand;  ///< where the pointer is, if it is over the figure
  int over = -1;             ///< the key that it points at; -1: none
  int note = -1;             ///< the note of the octave, likewise
  int material = -1;         ///< the material, likewise
  float time_s = 0.0F;       ///< since the window has been open
  float step_s = 0.0F;       ///< since the last picture

  /// This key's hammer at a velocity of 0 to 1 [m/s].
  [[nodiscard]] float speed_at(float velocity) const {
    return static_cast<float>(
        touch.speed_mps(velocity14(juce::roundToInt(127.0F * juce::jlimit(0.0F, 1.0F, velocity)))));
  }
  /// How far this key's damper is off its strings: 0 on them, 1 as far as it goes, or where there is none.
  [[nodiscard]] float lifted(int key) const {
    const auto k = static_cast<std::size_t>(key);
    return held[k] || !damped[k] ? 1.0F : static_cast<float>(lift.lift(static_cast<double>(pedal)));
  }
};

/// A word in a figure: who shows the picture writes it.
struct Word {
  juce::String text;                                      ///< the word
  Spot at;                                                ///< where it stands [pt]
  float tone = 1.0F;                                      ///< its ink, as a Stroke's
  bool note = false;                                      ///< a note's name: its middle is there
  juce::Justification where = juce::Justification::left;  ///< it begins there, or lies around it
};

/// One of the window's figures.
class Figure {
 public:
  Figure() = default;
  Figure(const Figure&) = delete;
  Figure& operator=(const Figure&) = delete;
  virtual ~Figure() = default;
  /// Drawn on an empty canvas, and its words added to `words`.
  virtual void draw(Canvas& on, const Scene& scene, std::vector<Word>& words) = 0;
  /// The key whose part of the last picture lies at `p`; -1: none does.
  [[nodiscard]] virtual int key_at(Spot p) const {
    juce::ignoreUnused(p);
    return -1;
  }

 protected:
  /// A word on ground of its own: whatever has been drawn there goes.
  static void say(Canvas& on, std::vector<Word>& words, const Word& word);
};

}  // namespace bdsm::plugin::piano
