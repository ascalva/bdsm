#pragma once
// -- Plugin / MicPlace: a microphone's place as a drawing measures it, and how a hand changes it ------------
// OBJECT:    measured() and placed(), a place in the piano's frame as three measures from the piano, and
//            back; mm_text() and meters_of(), a measure in words, and back; within(), the space around a
//            piano in which microphones may be; settled() and moved_to(), a place that a hand gives, made one
//            that a microphone may have, with its partner moved along.
// INVARIANT: every place that a hand gives, with the mouse or as a number, goes through moved_to(), so it is
//            in whole millimeters, or if none may be there the nearest place where one may; what a person
//            types is read as the number that it says, or not at all.
// ENFORCED:  test: test_plugin_window.cpp ("... a length in words", "... a hand moves a microphone", "... a
//            microphone stays where it may be").
// SEE:       mic_rig.hpp (the frame); mic_setup.hpp (what a link means); mic_column.hpp and stage.hpp (where
//            these measures stand, and where a hand moves a microphone); mic_builder.hpp (where one may be).
//
// The frame that the sound is computed in begins at the soundboard's corner. Nobody can lay a ruler there. A
// drawing measures from what one can see:
//
//   X    along the strings, from the line in which the hammers strike, positive towards the tail
//   Y    across, from the outer side of the case at the bass
//   Z    up from the soundboard, negative under it
//
// All three in millimeters.

#include <functional>
#include <optional>

#include <juce_core/juce_core.h>

#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/output/mic_ways.hpp"

#include "mic_setup.hpp"

namespace bdsm::plugin::piano {

/// The nearest place to one at which a microphone may be.
using Allowed = std::function<output::Vec3(output::Vec3)>;

/// X, Y and Z (the overview) of a place at this piano [m].
[[nodiscard]] output::Vec3 measured(output::Vec3 place, const engine::PianoPlan& plan) noexcept;
/// The place that has them.
[[nodiscard]] output::Vec3 placed(output::Vec3 measures, const engine::PianoPlan& plan) noexcept;

/// A measure in whole millimeters: "455".
[[nodiscard]] juce::String mm_text(double meters);
/// What somebody has typed, in meters: "455", "45.5 cm" and "0,455 m" are the same. Nothing if it is no
/// length.
[[nodiscard]] std::optional<double> meters_of(const juce::String& text);

/// The nearest place to `place` in the space around this piano for which the sound can be computed
/// (mic_builder.hpp: five meters beyond the board, four over it, and down to the floor). For whoever has no
/// engine to ask; the engine also knows the strings, the lid and the case.
[[nodiscard]] output::Vec3 within(output::Vec3 place, const engine::PianoPlan& plan) noexcept;
/// `place` in whole millimeters, or if no microphone may be there the nearest place where one may.
[[nodiscard]] output::Vec3 settled(output::Vec3 place, const Allowed& allowed);
/// `from` with microphone `mic` at `place`, settled; its partner has gone the same way, if they are linked.
[[nodiscard]] MicSetup moved_to(const MicSetup& from, int mic, output::Vec3 place, const Allowed& allowed);

/// Every part of `a` rounded to one part in `steps`: 1000 for whole millimeters. Doubles that a project keeps
/// exactly.
[[nodiscard]] output::Vec3 rounded(output::Vec3 a, double steps) noexcept;

}  // namespace bdsm::plugin::piano
