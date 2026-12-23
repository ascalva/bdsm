#pragma once
// Per-key piano defaults (M2 placeholders, replaced by calibration at M10).
//
// Every key has a row of its own in piano_tables.cpp: how many strings, their speaking length and wire, a
// wound string's tension, where the hammer strikes (from 1/8.7 of the string at A0 to 1/16 at C8), the
// hammer's mass and its felt. Every string is tuned as an isolated string (rigid, hinged ends): its first
// partial f1 = f0 sqrt(1 + B) is equal-tempered (A4 = 440 Hz). Plain strings take the tension that does it
// with their geometry; wound bass strings (F#2 and down) their row's tension and the winding mass that does
// it. The partials above f1 are stretched by inharmonicity; tuning by another partial is an M4 option
// (DESIGN.md "Tuning"). Unison detunes offset f1.
//
// The rendered key is not equal-tempered: bridge coupling moves its pitch, and with the
// M2 placeholder board the bass is up to about 7 cents flat. The board's reactance is a
// spring's below sqrt(k/m) / 2 pi = 503 Hz and a mass's above it, so it flattens the
// first partial in the bass and sharpens it slightly in the treble. At 48 kHz (unison 1,
// velocity 64), at the string pickup and in the board output: A0, the flattest key, is
// 6.6 and 7.4 cents flat; C4 is 0.15 and 0.5 cents flat; no key is more than 0.2 and
// 1.0 cents sharp. test_string_key pins A0 and C4. Tuning the sounding key, or
// compensating for the bridge, is left to M4 and M10.
//
// Felt is given by its exponent and its force at 1 mm compression (ADR-0001 9.9).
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
