#pragma once
// -- Assemblies / Unison table: how unlike the strings of one key are ---------------------------------------
// OBJECT:    UnisonRow and unison_row: for each of the 88 keys, how far its two or three strings lie from the
//            key's pitch, and how much stiffer or softer each one's steel is than the key's.
// INVARIANT: the strings of a unison lie around the key's pitch (their offsets add up to 0, to the 0.01 cent
//            they are rounded to), so a unison may be opened or closed without moving the note; no two keys
//            have the same row.
// ENFORCED:  test: test_piano.cpp's "the strings of a unison are all a little different" (the sums, the
//            ranges, the rows), tests/python/test_piano_physics.py's
//            "test_the_partials_of_a_loud_chord_do_not_beat_together" (what the table is for);
//            the numbers themselves are placeholders and no test calls them right.
// SEE:       piano_spec.hpp (default_piano_spec and set_unison, which use it); piano_tables.hpp (what the
//            strings of a key have in common); ADR-0013 3 (tuning: offsets on top of a key's pitch).
//
// Why not one number for all. Three strings tuned a cent sharp, right, and a cent flat beat, and that is the
// warmth of a unison. But if every key has the same three numbers, all notes beat to one clock. Strings eps
// apart in relative frequency (a cent is 5.8e-4) add up, for a partial of frequency f at a time t, to
//
//   (1 + 2 cos(2 pi f eps t)) / 3,
//
// which depends on f t alone. So at any moment the same places of the spectrum are quiet for every partial of
// every note that began together, at f t = 1 / (3 eps) = 577 Hz s, at 1154, at 2308 and so on: a notch at
// 3 kHz after 0.2 s, at 1.2 kHz after half a second. A chord then sounds as if played through a flanger,
// which is built in just this way. Every render had it until 2026-12-23: 3 to 5 dB rms on a loud chord.
//
// On a real piano no two unisons are alike. A tuner leaves the strings of a key a cent or two apart, each
// key in its own way, and the wires differ a little in thickness and stiffness, so that their upper partials
// do not beat at the multiples of the lowest one's rate. Each partial still beats by itself, but no two
// together. The offsets here were drawn once at random and kept, because a listener chose them against the
// regular ones, by ear.
//
// How they were drawn. An offset is a normal draw, a key's drawn again until its strings lie between 0.35
// and 1.7 times as far apart as on average; the mean of the key is taken out; and one factor over all keys
// made the outermost two of three strings lie 1.5 cents apart on average.
//
// Then the middle was drawn closer: F2 to B3 by 1.1/1.5 and C4 to B4 by 1.4/1.5, since two recorded grands
// have closer unisons there than the draw (2026-12-23; a Steinway B, University of Iowa Musical Instrument
// Samples, and a Yamaha C5, Salamander Grand Piano V3, Alexander Holm, CC BY 3.0). As the draw had them, the
// partials of our notes beat over a band of 1.7 to 1.9 cents rms from F2 to B3 and 1.4 from C4 to B4; those
// of the plain strings on the two grands over 0.8 to 1.2. As the table stands the strings of a key lie 1.39
// cents apart on average, from 0.41 to 2.57. A player who wants cleaner or wider unisons changes one factor
// over all keys (set_unison's detuning_cents). From C5 up both grands have wider ones than this table, 5.5
// cents rms from F#7 on. They wait for the full board: on the simplified one a key's strings would then no
// longer push the bridge together, and the first partials from F#6 to F7 would stay 8 to 10 dB too loud after
// half a second.
//
// The stiffness is a normal draw of 1.5% rms, the largest 4.4%. No measurement of the strings of one unison
// was found, so this is an estimate from the tolerance of music wire: 0.01 mm more of diameter makes a plain
// string 1.7 to 2.5% stiffer at the same pitch and length, and wires of one coil differ less (ADR-0006,
// section 6). What stands here is rounded to 0.01 cent and 0.1%. A key that has one or two strings by default
// has numbers for three all the same, for a piano that is told to have them.
//
// Which of the two does what. The offsets part all partials alike, the steel mostly the high ones: a string
// 1% stiffer lies about B n^2 / 200 higher in partial n, 0.6 cent at C4's 16th. With +1, 0 and -1 cent and
// one steel on every key the partials of a loud chord swing together by 5.5 dB rms. Uneven offsets alone make
// that 1.6, uneven steel alone 1.4, both 0.6, which is what partials that beat each by itself, by 4 to 5 dB,
// have in common by chance (features.partial_swing, 0.7 to 8 kHz). So a player who closes the unisons to
// 0 cents still has the wires' part in the high partials, as a tuner has.
//
// Units: cents of the first partial; the stiffness as a share. Not here: the strings' common data; the
// horizontal polarization's offset (StringKeySpec::polarization_detune_cents); how an offset becomes a
// tension (string_detuned, string_modes.hpp).

namespace bdsm {

/// How far apart the outermost two of a key's three strings lie in the table, on average over the keys
/// [cent].
inline constexpr double kUnisonDetuningCents = 1.39;

/// One key's strings, counted from the left.
struct UnisonRow {
  double pair_cents;       ///< with two strings: the left one lies this far from the key's pitch, the right
                           ///< one as far on the other side
  double triple_cents[3];  ///< with three strings: each one's distance from the key's pitch, 0 in the mean
  double stiffness[3];     ///< each string's Young's modulus over the key's, less 1
};

/// The row of a MIDI note, 21 (A0) to 108 (C8); a note beyond takes the last one's.
[[nodiscard]] const UnisonRow& unison_row(int midi_note) noexcept;

}  // namespace bdsm
