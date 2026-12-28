#pragma once
// -- Assemblies / Small steps: how many of them a key's strike takes ----------------------------------------
// OBJECT:    substep_count, the number K of steps per sample in which a piano's key computes its strike,
//            chosen from how far off a strike was found to be with K steps (substep_error_db);
//            tuned_substep_count, the same for strings that are tuned away from their usual pitch.
// INVARIANT: the least K whose measured error is within the tolerance, 1 to 8. At another pitch or another
//            sample rate than those measured, never fewer steps than the measured ones around it ask for.
// ENFORCED:  test: tests/cpp/test_substep.cpp (both rules over the whole tables, and their edges);
//            tests/python/test_substep.py (the tables are what today's code measures, and how far off
//            strikes are between the pitches of the second one).
// SEE:       tools/bdsmtools/analysis/substep_table.py (what is measured, and why; it writes
//            core/src/assemblies/data/substep_table_data.cpp); junctions/substep.hpp (the small steps
//            themselves); ADR-0002 6.7 (the rule) and its question 8 (the tolerance); ADR-0013 6.2 (strings
//            tuned away).
//
// A hammer touches its strings for 2 to 4 ms in the bass and for 0.4 ms at C8, 20 samples at 48 kHz. Computed
// once per sample, the force of so short a blow comes out too coarse, and the note's highest octaves too
// loud. So a key may take K steps per sample while its hammer is near. Each costs time, and every strike pays
// for it. The question is how few will do, and it is answered by measuring:
//
//   e(K) = the largest difference in level, over seven bands from 250 Hz to 16 kHz, between a strike as hard
//          as it goes that is computed with K steps and the same one with 16          [dB]
//   K    = the least one with e(K) <= e_tol, 1 dB; or 8 if there is none
//
// Bands more than 40 dB below the loudest do not count. The errors are stored, for each key of each piano,
// for K = 1 to 8 and at four sample rates, so another tolerance needs no new measurement. Between the four
// rates the number of steps per second is kept.
//
// The error does not follow the keyboard smoothly, nor the pitch of a string: so few partials fall into the
// highest bands that one of them decides the level of a band. That is why every key is measured, and why the
// second table has 61 pitches for each: its strings tuned by -1500 to +1500 cents, in steps of 50. It holds
// the K itself, for the tolerance of 1 dB. A pitch that lies between them takes the largest K of the four
// around it, two on either side. That is a guess, and mostly a good one: of 528 strikes at pitches drawn by
// lot within 300 cents of the usual one, 6 were off by more than 1 dB, and by 1.5 at most. With the two
// nearest pitches alone there were 12, up to 2.3 dB, and with the K of the usual pitch 55, up to 2.9
// (measured 2026-12-26 at 48 kHz, on the grand of 211 cm).
//
// Both tables are stale as soon as the hammers, the felts, the strings or the board change. Nothing here can
// notice it. Then the generator has to run again.

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/config.hpp"

namespace bdsm {

// -- What was measured --------------------------------------------------------------------------------------

inline constexpr int kSubstepTableKMax = 8;             ///< the most steps, and e(K) is stored for 1 to it
inline constexpr int kSubstepTableRates = 4;            ///< the sample rates that were measured
inline constexpr int kSubstepTableFirstNote = 21;       ///< the MIDI note of the first key, A0
inline constexpr int kSubstepTableNotes = 88;           ///< the keys, A0 to C8
inline constexpr double kSubstepDefaultTolDb = 1.0;     ///< e_tol [dB] (ADR-0002, question 8)
inline constexpr int kSubstepTablePitches = 61;         ///< the pitches of the second table
inline constexpr double kSubstepTableStepCents = 50.0;  ///< [cent] from one to the next; the 31st is at 0
/// The sample rates [Hz], ascending.
inline constexpr double kSubstepTableRatesHz[kSubstepTableRates] = {44100.0, 48000.0, 88200.0, 96000.0};

/// e(K) [dB]: [piano][rate][note - 21][K - 1], the pianos in PianoModel's order; NaN where it was not
/// measured. Generated.
extern const float kSubstepTableErrorDb[kPianoModels][kSubstepTableRates][kSubstepTableNotes]
                                       [kSubstepTableKMax];
/// The generator's floor [dB]: a key whose e(1) lies below it has e(1) alone in the table.
extern const double kSubstepTableFloorDb;
/// The K for kSubstepDefaultTolDb at each pitch: [piano][rate][note - 21], a digit for each, the lowest pitch
/// first. Generated.
extern const char kSubstepsByPitch[kPianoModels][kSubstepTableRates][kSubstepTableNotes]
                                  [kSubstepTablePitches + 1];

/// Which of the table's rates fs is (within a billionth of it), or -1.
[[nodiscard]] int substep_table_rate(double fs) noexcept;

/// e(K) [dB] of a piano's key at one of the table's rates, with 1 to kSubstepTableKMax steps. NaN for another
/// rate, a note that is no key, another number of steps, or where nothing was measured.
[[nodiscard]] double substep_error_db(int midi_note, double fs, int substeps,
                                      PianoModel model = PianoModel::grand_211) noexcept;

// -- What a key takes ---------------------------------------------------------------------------------------

/// The K of a piano's key at its usual pitch: the least in 1 to k_max with e(K) <= e_tol_db, or k_max if
/// there is none. k_max is brought into 1 to kSubstepTableKMax. For a note that is no key, 1.
///
/// Of a key whose e(1) alone is stored one knows that 1 is enough down to that error. For a tolerance below
/// it one does not know, and k_max is the safe answer (or run the generator with a lower floor). At another
/// sample rate the table's nearest one counts, by ratio, and the number of steps per second stays at least
/// what it is there. A key runs with small steps from K = 2 on: StringKeySpec::substeps is then K, else 0.
[[nodiscard]] int substep_count(int midi_note, double fs, double e_tol_db = kSubstepDefaultTolDb,
                                int k_max = kSubstepTableKMax,
                                PianoModel model = PianoModel::grand_211) noexcept;

/// The K for kSubstepDefaultTolDb of a piano's key whose strings are tuned `cents` above their usual pitch,
/// or below it: at 0 the same as substep_count. At a pitch of the table its own K, between two the largest of
/// the four around; beyond the table's ends the last one's; for a NaN the most there is. Notes and sample
/// rates as for substep_count.
[[nodiscard]] int tuned_substep_count(int midi_note, double fs, double cents,
                                      PianoModel model = PianoModel::grand_211) noexcept;

}  // namespace bdsm
