#pragma once
// -- Assemblies / Piano tables: the strings and hammers of a real piano, key by key ------------------------
// OBJECT:    default_piano_key, one key of a piano: its strings in tune, and its hammer. Which pianos there
//            are is piano_model.hpp's to say.
// INVARIANT: every string is tuned by itself: its ends held still, its first partial is its key's pitch in
//            equal temperament (A4 = 440 Hz), whatever its length, wire and winding. The strings of one key
//            are alike, but for a detune of -1, 0 and +1 cent.
// ENFORCED:  test: test_string_key.cpp's "every default key's isolated first partial is equal-tempered, A4 =
//            440 Hz" and "the board flattens the rendered first partial: A0 and C4 regression bands";
//            test_piano.cpp's "the default piano is a valid spec with the tables' keys".
// SEE:       piano_tables.cpp (the tables and where their numbers come from); string_modes.hpp (the string's
//            formulas and its loss); unison_table.hpp (how the strings of a key differ in a whole piano);
//            dampers.hpp (the felts that stop them); board_standin.hpp (the bridges they land on);
//            ADR-0002 1.1 (the decisions).
//
// From a maker's table to a string
// --------------------------------
// A row of a table holds what a piano maker lists of a key: how many strings, their speaking length L, the
// diameter d of the steel wire, and in the bass the diameter w of the copper wire wound round it. Everything
// else follows. The winding weighs, per length,
//
//   mu_w = rho_c (pi^2 / 4) w (d + w)                                                  [kg/m]
//
// (one turn is pi (d + w) long, and there are 1 / w turns to a metre). With the steel's own rho pi d^2 / 4
// that is the string's mass per length mu, and the tension is the one that brings its first partial,
// f1 = f0 sqrt(1 + B), to the key's pitch: T = mu (2 L f1)^2 less the wire's own stiffness
// (string_tension_for_f1). A tuner does the same. The partials above f1 are stretched by the inharmonicity B;
// tuning by another partial is an M4 option (DESIGN.md "Tuning").
//
// A wound string is stiffer than its core alone: the copper stops some 20 mm before each end, and a bare end
// bends less easily than the heavy string beyond it. On a Steinway B that makes B up to 1.9 times what the
// formula gives for the core. Until the engine has the law of a string with bare ends, the core has the
// Young's modulus that gives the measured B. That puts the low partials where they belong. The high ones it
// puts a little too low, the 40th by up to 13 cents, and they pull too hard on the bridge: from A0 to C2 a
// middling blow is 2 to 3 dB too loud between 1 and 2 kHz for it (by the prototype of ADR-0006's law).
//
// The sounding key
// ----------------
// A key that sounds is not quite in equal temperament, since the bridge moves with its strings and shifts
// their pitch. With the M2 placeholder board, whose reactance is a spring's below sqrt(k/m) / 2 pi = 503 Hz
// and a mass's above it, the first partial goes flat in the bass and slightly sharp in the treble. At 48 kHz
// (one string, velocity 64), at the string's pickup and in the board's output: A0 is 6.5 and 7.2 cents flat,
// C4 0.1 and 0.5; no key is more than 0.2 and 1.0 cents sharp. test_string_key pins A0 and C4.
// Tuning the sounding key, or compensating for the bridge, is left to M4 and M10.
//
// Felt is given by its exponent and its force at 1 mm compression (ADR-0001 9.9). The table has the whole
// hammer's force; a key's strings lie side by side under one felt and share it, so that a contact between the
// hammer and one string has the table's force over the number of the key's strings (HammerSpec's
// felt_force_1mm_n is that of one contact).
//
// C8's fundamental (about 4.19 kHz) must lie below 0.45 fs, so every key builds only
// above fs = 9.31 kHz; below that the top keys' StringKey::init is invalid_argument.

#include "pm/assemblies/piano_model.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/config.hpp"

namespace pm {

/// Equal-tempered frequency of a MIDI note.
double midi_note_hz(int midi_note, double a4_hz = 440.0) noexcept;

/// Default key: strings, hammer and lumped board for midi_note (21 = A0 ... 108 = C8, clamped) of a piano.
/// unison follows the real instrument (1 in the lowest octave, 2 in the low tenor, 3
/// above); M2 renders override it to 1.
StringKeySpec default_piano_key(int midi_note, double fs, PianoModel model = PianoModel::grand_211) noexcept;

}  // namespace pm
