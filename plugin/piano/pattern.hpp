#pragma once
// -- Plugin / Pattern: how much a microphone hears of each direction, as a number and in words --------------
// OBJECT:    pressure_of(), a microphone's kind as one number; and pattern_name(), that number in words.
// INVARIANT: both are for the eye: the sound's own patterns change with the frequency (mic_builder.hpp), and
//            nothing here is ever heard but the number that a hand gives an ideal microphone.
// ENFORCED:  test: test_plugin_window.cpp ("... a microphone's rows").
// SEE:       mic_builder.hpp (the kinds, and what the sound does); mic_column.hpp (the row for the pattern);
//            piano_figure.hpp (the patterns around the microphones).
//
// A microphone's membrane feels the sound's pressure, or the motion of the air, or a mixture. Pressure comes
// from everywhere alike; motion counts as far as it goes along the axis. So with a share p of pressure the
// signal from a direction at the angle t to the axis is
//
//   p + (1 - p) cos t          p = 1    omni            as much from everywhere
//                              p = 0.5  cardioid        nothing from behind
//                              p = 0    figure-8        nothing from the sides, and upside down from behind
//
// A real microphone departs from that, the more so the shorter the waves are beside it. Its number is that of
// the pattern that it has at about 1 kHz.

#include <juce_core/juce_core.h>

#include "bdsm/output/mic_placer.hpp"

namespace bdsm::plugin::piano {

/// The share of pressure in what a microphone hears (the overview), as its maker's name has it.
[[nodiscard]] double pressure_of(const output::MicSetting& s) noexcept;
/// The nearest pattern that has a name: "cardioid".
[[nodiscard]] juce::String pattern_name(double pressure);

}  // namespace bdsm::plugin::piano
