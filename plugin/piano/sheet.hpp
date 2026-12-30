#pragma once
// -- Plugin / Sheet: what stands around the views of an engineer's drawing ----------------------------------
// OBJECT:    the frame with its zones, the title block, the parts list with the numbers that lead to the
//            parts in the plan, the key to the lines, and notes.
// INVARIANT: every number in the parts list and in the title is the loaded piano's own; for a piano without a
//            drawing there is no list and no length; no maker's name anywhere.
// ENFORCED:  review: the window as an image (test_plugin_window.cpp, "[.window-image]").
// SEE:       piano_drawing.hpp (the numbers); piano_lines.hpp (the plan); piano_editor.hpp (where it all
//            stands); pen.hpp (what a line means).
//
// The strip around the sheet has numbers along its long sides and letters along its short ones, so that one
// can say "at C 2" and be understood. The title block stands at the lower right, where a folded drawing shows
// it. It says what is drawn, in which unit, and in which way the views are arranged: the small sign, a cone
// from its side and then from its thin end, is that of first-angle projection.

#include <span>

#include <juce_gui_basics/juce_gui_basics.h>

#include "pen.hpp"
#include "piano_drawing.hpp"
#include "piano_lines.hpp"

namespace bdsm::plugin::piano {

inline constexpr float kStrip = 16.0F;  ///< the width of the strip with the zones [px]

/// The frame inside of `all`: a thin line, the strip with the zones, a thick line.
void paint_frame(const Pen& pen, juce::Rectangle<float> all);

/// The title block: the piano, `what` the sheet shows, and that it is number `sheet` of `sheets`.
void paint_title(const Pen& pen, juce::Rectangle<float> in, const PianoLines& piano, const juce::String& what,
                 int sheet, int sheets);

inline constexpr float kPartsWide = 330.0F, kPartsHigh = 108.0F;  ///< the parts list's size [px]
/// The parts of a piano, with their materials and sizes, kPartsWide by kPartsHigh.
void paint_parts(const Pen& pen, juce::Point<float> corner, const PianoDrawing& piano);
/// The same parts' numbers beside the plan, in circles, each with a line to its part, and all of them above
/// `floor`.
void paint_part_numbers(const Pen& pen, const Axes& axes, const PianoLines& piano, float floor);

/// What the lines mean, and half a meter to the scale, in one row.
void paint_key(const Pen& pen, juce::Rectangle<float> in, const Axes& axes);

/// Notes, numbered, one below the other.
void paint_notes(const Pen& pen, juce::Rectangle<float> in, std::span<const char* const> notes);

}  // namespace bdsm::plugin::piano
