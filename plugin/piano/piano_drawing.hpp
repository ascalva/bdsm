#pragma once
// -- Plugin / PianoDrawing: what there is to draw of a piano ------------------------------------------------
// OBJECT:    PianoDrawing, one piano as a drawing shows it: its board's edge, its ribs, its bridges and a
//            line for each key's strings, as points in whole millimeters, and a few measures of its parts;
//            the drawings that are built in; and drawing_of(), which finds the one of the board that is
//            heard.
// INVARIANT: every point and every measure is the piano's own, from the file of numbers that its sound is
//            computed from; a board that has no drawing gets none, never another piano's.
// ENFORCED:  test: test_plugin_window.cpp ("... the drawing of a board") and tests/python/
//            test_piano_drawing.py (the points against the file of numbers).
// SEE:       tools/bdsmtools/body/drawing.py (who writes a drawing, and the one thing that it adds to the
//            numbers); piano_lines.hpp (who draws it); mic_rig.hpp (the frame).
//
// Why a drawing is built in. The two files that make a computed board sound hold matrices: how the board
// moves, and what of it a microphone hears. Neither says where a bridge runs or how a string lies. So the
// lines come from the file of numbers in which the piano is designed, by a program that writes them down as
// C++, some 600 points for each piano.
//
// Which drawing belongs to a board. The microphones' file does have the board's outline, with as few corners
// as describe it closely. A drawing belongs to it if each of the two lines runs along the other, 20 mm apart
// at most. That is more than the corners that were left out make, and far less than the difference between a
// grand of 2.11 m and one of 2.74 m.
//
// Not here: the lines' place on the screen (piano_lines.hpp).

#include <span>
#include <string_view>

#include <juce_graphics/juce_graphics.h>

namespace bdsm::plugin::piano {

/// A place on the board, in whole millimeters of the microphones' frame: x along the strings, y from the bass
/// side.
struct DrawnPoint {
  int x = 0;  ///< along the strings [mm]
  int y = 0;  ///< across them [mm]
};

/// A rib from above.
struct DrawnRib {
  DrawnPoint corner[4];  ///< of the part that has its full height, one after the other
};

/// The strings of a key from above: they lie so close together that they are one line.
struct DrawnString {
  DrawnPoint agraffe;  ///< where it begins to sound
  DrawnPoint bridge;   ///< where it ends to, on its bridge
  DrawnPoint end;      ///< and the end of the piece behind the bridge, which doesn't sound
  int count = 0;       ///< how many strings the key has
};

/// One piano, drawn (the overview). Constant data, which the program never changes.
struct PianoDrawing {
  std::string_view name;                      ///< its file of numbers, without .json
  int long_mm = 0;                            ///< the whole instrument, from the keys to the tail
  std::span<const DrawnPoint> outline;        ///< the board's edge, closed
  std::span<const DrawnPoint> treble_bridge;  ///< the long bridge from above, closed
  std::span<const DrawnPoint> bass_bridge;    ///< the short one, closed
  std::span<const DrawnPoint> bend;           ///< the piece that joins them, closed
  std::span<const DrawnRib> ribs;             ///< the ribs, under the board
  std::span<const DrawnString> strings;       ///< the keys, the lowest one first
  double board_middle_mm = 0.0;               ///< the board's thickness in its middle
  double board_edge_mm = 0.0;                 ///< and at its edge
  double rib_high_mm = 0.0;                   ///< a rib's height
  double bridge_wide_mm = 0.0;                ///< a bridge's width
  double treble_high_mm = 0.0;                ///< the long bridge's height
  double bass_high_mm = 0.0;                  ///< and the short one's
  double longest_mm = 0.0;                    ///< the longest string that sounds
  double pull_kn = 0.0;                       ///< all strings together pull with this force [kN]
};

/// The grand of 2.11 m (drawing_grand_211.cpp).
extern const PianoDrawing kGrand211Drawing;
/// And the concert grand of 2.74 m (drawing_grand_274.cpp).
extern const PianoDrawing kGrand274Drawing;

/// The drawing of the board with this outline, whose corners stand one after the other [m]; null if none of
/// those that are built in belongs to it. The message thread.
[[nodiscard]] const PianoDrawing* drawing_of(std::span<const juce::Point<double>> outline);

}  // namespace bdsm::plugin::piano
