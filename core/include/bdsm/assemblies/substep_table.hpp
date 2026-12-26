#pragma once
// -- Assemblies / Sub-step table: how many steps the hammer's contact takes in a sample, key by key ---------
// OBJECT:    the measured errors e(K) of each piano's 88 keys at four sample rates with K = 1 to 8 steps in a
//            sample (kSubstepTableErrorDb), and the rule that chooses K from them (substep_count).
// INVARIANT: an entry that nobody measured is a NaN, never a number; the rule gives 1 to k_max, and never
//            fewer steps than the measured errors ask for.
// ENFORCED:  test: test_substep.cpp's "Sub-stepping: the selection rule over the measured table";
//            tests/python/test_substep.py's test_the_table_is_current (C7 to C8 measured again) and
//            test_select_matches_bdsmcore_at_every_key_and_rate.
// SEE:       tools/bdsmtools/analysis/substep_table.py (the measurement, and why there is a table);
//            substep_table.cpp (the rule); substep.hpp (what a sub-stepped key does); piano_spec.cpp (which
//            asks for every key); ADR-0002 6.7 and its question 8 (the tolerance of 1 dB).
//
// Overview. A hammer's felt stays on a string for about 2 ms in the middle of the keyboard and for less than
// half a millisecond at the top, some 20 samples. Computed once in each sample, so short a blow comes out too
// coarse, and some octaves of its sound are off by several decibels. Such a key takes K steps in a sample:
// its hammer, its strings and their contact advance K times, everything else once. That costs time, so a key
// should take no more steps than it needs.
//
// How many it needs was measured. e(K) is the worst difference, over the octaves from 250 Hz to 16 kHz that
// lie within 40 dB of the loudest, between the key's loudest strike with K steps and the same strike with 16.
// The rule takes the smallest K whose e(K) is within the tolerance:
//
//   K = min { K <= k_max : e(K) <= e_tol }.
//
// The tolerance is an argument, so another one needs no new measurement. The table does: it holds for the
// strings, hammers, felts and the board it was measured with, so every piano has its own, and the tool has to
// run again when they change.

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/config.hpp"

namespace bdsm {

inline constexpr int kSubstepTableKMax = 8;          ///< the most steps the table has errors for
inline constexpr int kSubstepTableRates = 4;         ///< its sample rates
inline constexpr int kSubstepTableFirstNote = 21;    ///< its first row, A0
inline constexpr int kSubstepTableNotes = 88;        ///< its rows, A0 to C8
inline constexpr double kSubstepDefaultTolDb = 1.0;  ///< e_tol unless one asks for another [dB] (question 8)
/// The sample rates it was measured at [Hz], in its order.
inline constexpr double kSubstepTableRatesHz[kSubstepTableRates] = {44100.0, 48000.0, 88200.0, 96000.0};

/// e(K) [dB], [piano][rate][note - 21][K - 1], the pianos in PianoModel's order; a NaN where nobody measured.
/// Generated (data/substep_table_data.cpp).
extern const float kSubstepTableErrorDb[kPianoModels][kSubstepTableRates][kSubstepTableNotes]
                                       [kSubstepTableKMax];
/// The tool's floor [dB]: a key whose e(1) is within it was not measured with more steps.
extern const double kSubstepTableFloorDb;

/// Which of the table's sample rates fs is, or -1 for another one.
[[nodiscard]] int substep_table_rate(double fs) noexcept;

/// e(K) of a piano's key [dB], for K = `substeps` at the sample rate fs. A NaN for a rate or a note that the
/// table does not have, for K outside 1 to kSubstepTableKMax, and where nobody measured.
[[nodiscard]] double substep_error_db(int midi_note, double fs, int substeps,
                                      PianoModel model = PianoModel::grand_211) noexcept;

/// How many steps a piano's key takes: the smallest K from 1 to k_max whose error is within e_tol_db, or
/// k_max where none is. k_max counts as 1 below 1 and as kSubstepTableKMax above it. 1 for a note without a
/// row.
///
/// A key within the tool's floor has e(1) alone and takes 1. For a tolerance finer than that number it takes
/// k_max, since the table cannot say how many would do; measure again with a lower floor for such tolerances.
///
/// At a sample rate that the table does not have, a key keeps the steps in a second of the nearest rate r (by
/// their ratio): K = ceil(K_r r / fs), at most k_max.
///
/// A key runs sub-stepped from K = 2 on; for K = 1 its specification says 0 (StringKeySpec::substeps).
[[nodiscard]] int substep_count(int midi_note, double fs, double e_tol_db = kSubstepDefaultTolDb,
                                int k_max = kSubstepTableKMax,
                                PianoModel model = PianoModel::grand_211) noexcept;

}  // namespace bdsm
