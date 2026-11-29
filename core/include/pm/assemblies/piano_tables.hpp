#pragma once
// Per-key piano defaults (M2 placeholders, replaced by calibration at M10).
//
// Anchors at A0, C2, C3, C4, C5, C6, C7, C8, interpolated per key: speaking length
// log-linearly, everything else linearly. Every string's sounding first partial
// f1 = f0 sqrt(1 + B) is tuned to equal temperament (A4 = 440 Hz): plain strings take the
// tension that does it with their geometry; wound bass strings (F#2 and down) take a
// target tension and the winding mass that does it. The partials above f1 are stretched
// by inharmonicity; tuning by another partial is an M4 option (DESIGN.md "Tuning").
// Unison detunes offset f1. Felt is given by its exponent and its force at 1 mm
// compression (ADR-0001 9.9).
//
// C8's fundamental (about 4.19 kHz) must lie below 0.45 fs, so every key builds only
// above fs = 9.31 kHz; below that the top keys' StringKey::init is invalid_argument.

#include "pm/assemblies/string_key.hpp"
#include "pm/config.hpp"

namespace pm {

/// Equal-tempered frequency of a MIDI note.
double midi_note_hz(int midi_note, double a4_hz = 440.0) noexcept;

/// Default key: strings, hammer and lumped board for midi_note (21 = A0 ... 108 = C8).
/// unison follows the real instrument (1 in the lowest octave, 2 in the low tenor, 3
/// above); M2 renders override it to 1.
StringKeySpec default_piano_key(int midi_note, double fs) noexcept;

}  // namespace pm
