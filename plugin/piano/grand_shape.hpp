#pragma once
// -- Plugin / GrandShape: a piano as the figures show it ----------------------------------------------------
// OBJECT:    GrandShape, the lines of one of the two pianos: the board's edge, the case, the lid, a line for
//            each key's strings, and the parallel lines on which the board's motion is seen.
// INVARIANT: every measure of the board and the strings is the piano's own, from the file of numbers that its
//            sound is computed from (piano_drawing.hpp); only the case around them is drawn from the length
//            of the whole and a rim's thickness.
// ENFORCED:  test: test_plugin_figures.cpp ("the pianos' shapes").
// SEE:       piano_drawing.hpp (the numbers); piano_figure.hpp and figures.hpp (who shows it); plate.hpp (the
//            board that moves); mic_rig.hpp (the frame).
//
// The frame is the engine's (mic_rig.hpp), in meters: x from the hammers toward the tail, y from the bass
// side toward the treble side, z up from the soundboard.
//
//    y
//    ^      _________________________
//    |     |keys|                     \_
//    |     |    |    the board          \      the case: the board's edge, a rim's thickness farther out,
//    |     |    |       ______________  |      and closed in front of the keys, where the length of the
//    |     |    |     _/              \_/      whole piano has it
//    |     |____|____/
//    +--------------------------------------> x

#include <array>
#include <vector>

#include "bdsm/assemblies/piano_model.hpp"

#include "key_tables.hpp"

namespace bdsm::plugin::piano {

/// A place on the soundboard, in the engine's frame [m].
struct Place {
  float x = 0.0F;  ///< toward the tail
  float y = 0.0F;  ///< toward the treble
};
/// Whether `p` lies within the closed line through `corners`.
[[nodiscard]] bool lies_within(const std::vector<Place>& corners, Place p) noexcept;

/// The rim's thickness [m], beyond which the measures of a microphone's place begin too (mic_place.hpp).
inline constexpr double kRimM = 0.075;

/// One piano (the overview). Made once and never changed.
struct GrandShape {
  /// A key's strings: so close together that they are one line.
  struct Strings {
    Place agraffe;        ///< where they begin to sound
    Place bridge;         ///< where they end
    float long_m = 0.0F;  ///< from the one to the other
    int count = 0;        ///< how many the key has
  };
  /// A line straight across the board, on which its motion is seen.
  struct Ripple {
    float at = 0.0F;    ///< where it lies: its y if it goes along, else its x
    float from = 0.0F;  ///< it begins at this x (or y)
    float to = 0.0F;    ///< and ends there
  };

  PianoModel model = PianoModel::grand_211;  ///< which one
  float long_m = 0.0F;                       ///< the whole piano, from the keys to the tail
  float tail = 0.0F;                         ///< the board's largest x
  float broad = 0.0F;                        ///< and its largest y
  float front = 0.0F;                        ///< the case's x before the keys
  Place middle;                              ///< of the whole
  std::vector<Place> edge;                   ///< the board's
  std::vector<Place> rim;                    ///< the case's, from the bass side's front round the tail
  std::vector<Place> lid;                    ///< the lid's, which turns about y = 0
  std::vector<Ripple> along;                 ///< lines from the hammers toward the tail
  std::vector<Ripple> across;                ///< and from the bass to the treble
  std::array<Strings, kKeys> strings;        ///< the keys', A0 first
  float longest = 0.0F;                      ///< the longest string [m]
  int all_strings = 0;                       ///< how many strings there are
};
/// That piano's.
[[nodiscard]] const GrandShape& shape_of(PianoModel model);

}  // namespace bdsm::plugin::piano
