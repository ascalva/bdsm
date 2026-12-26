// -- Assemblies / Sub-step table (implementation): how many steps a hammer's contact takes in a sample ------
// OBJECT:    substep_table.hpp's functions: which of the table's sample rates a rate is
//            (substep_table_rate), the error that was measured for a key (substep_error_db), and the number
//            of steps that keeps the error within a tolerance (substep_count).
// INVARIANT: substep_count returns 1 to k_max whatever it is asked, 1 for a note without a row; at the
//            table's own rates it is the generator's select(); a tolerance that no measured entry answers
//            takes the most steps, never fewer than are known to do. The table is only read.
// ENFORCED:  test: test_substep.cpp's "Sub-stepping: the selection rule over the measured table" (every key,
//            rate and four tolerances; rates and notes outside the table) and tests/python/test_substep.py's
//            test_select_matches_bdsmcore_at_every_key_and_rate.
// SEE:       substep_table.hpp (what the table holds, and why); data/substep_table_data.cpp (the numbers);
//            tools/bdsmtools/analysis/substep_table.py (how they are measured); ADR-0002 6.7.
//
// Overview. A felt hammer leaves a top string after less than half a millisecond. Computed once in a sample,
// a blow that short comes out too coarse, so such a key takes K steps in a sample. How wrong each key of each
// piano is with 1 to 8 steps was measured once, at four sample rates, and stands in a table. The choice is
// then simple: the fewest steps whose error is small enough. Only two cases need more thought, and each has a
// comment below: a key that was not measured to the end, and a sample rate that the table does not have.

#include "bdsm/assemblies/substep_table.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace bdsm {
namespace {

/// How far a sample rate may be from one of the table's and still count as that one, as a part of it: much
/// more than rounding makes, much less than two rates in use differ by.
constexpr double kSameRate = 1e-9;

/// The errors of one piano's keys, 88 rows of 8 for each sample rate.
using PianoErrors = float[kSubstepTableRates][kSubstepTableNotes][kSubstepTableKMax];

/// Those of `model`.
const PianoErrors& errors_of(PianoModel model) noexcept {
  return kSubstepTableErrorDb[static_cast<std::size_t>(model)];
}

/// The table's row for a MIDI note, or -1 for a note without one.
int row_of(int midi_note) noexcept {
  if (midi_note < kSubstepTableFirstNote || midi_note >= kSubstepTableFirstNote + kSubstepTableNotes)
    return -1;
  return midi_note - kSubstepTableFirstNote;
}

/// The fewest steps, 1 to `most`, whose error is within the tolerance [dB]; `most` where none is.
///
/// A key that is accurate with one step (its error lies below the tool's floor) was not measured with more,
/// and has no number there. It takes 1. Only a tolerance finer than that one number finds it wanting, and
/// then it takes `most`: nobody knows how many would do.
int fewest_steps(const PianoErrors& errors, int rate, int row, double tolerance_db, int most) noexcept {
  for (int steps = 1; steps <= most; ++steps) {
    const float error_db = errors[rate][row][steps - 1];
    if (std::isnan(error_db)) return steps == 1 ? 1 : most;
    if (static_cast<double>(error_db) <= tolerance_db) return steps;
  }
  return most;
}

/// The table's rate that is nearest to fs by their ratio, so that half of a rate is as far as twice of it.
int nearest_rate(double fs) noexcept {
  const auto distance = [fs](int rate) { return std::fabs(std::log(fs / kSubstepTableRatesHz[rate])); };
  int nearest = 0;
  for (int rate = 1; rate < kSubstepTableRates; ++rate)
    if (distance(rate) < distance(nearest)) nearest = rate;
  return nearest;
}

}  // namespace

/// Compares with each of the four.
int substep_table_rate(double fs) noexcept {
  for (int rate = 0; rate < kSubstepTableRates; ++rate)
    if (std::fabs(fs - kSubstepTableRatesHz[rate]) <= kSameRate * kSubstepTableRatesHz[rate]) return rate;
  return -1;
}

/// The table's entry as it stands, or a NaN for one it does not have.
double substep_error_db(int midi_note, double fs, int substeps, PianoModel model) noexcept {
  const int rate = substep_table_rate(fs);
  const int row = row_of(midi_note);
  const bool stored = rate >= 0 && row >= 0 && substeps >= 1 && substeps <= kSubstepTableKMax;
  return stored ? static_cast<double>(errors_of(model)[rate][row][substeps - 1])
                : std::numeric_limits<double>::quiet_NaN();
}

/// Looks the key up at the table's own rates, and works from the nearest one at any other.
int substep_count(int midi_note, double fs, double e_tol_db, int k_max, PianoModel model) noexcept {
  const int most = std::clamp(k_max, 1, kSubstepTableKMax);
  const int row = row_of(midi_note);
  if (row < 0 || !(fs > 0.0)) return 1;
  const PianoErrors& errors = errors_of(model);
  if (const int rate = substep_table_rate(fs); rate >= 0)
    return fewest_steps(errors, rate, row, e_tol_db, most);

  // A rate that the table does not have. What the contact feels is how many steps it gets in a second, so the
  // key gets as many as at the nearest rate, or a few more: steps in a sample are whole. The 1e-9 keeps
  // rounding from adding one where the quotient is a whole number.
  const int nearest = nearest_rate(fs);
  const int steps_there = fewest_steps(errors, nearest, row, e_tol_db, kSubstepTableKMax);
  const double steps_here = std::ceil(steps_there * kSubstepTableRatesHz[nearest] / fs - 1e-9);
  return static_cast<int>(std::clamp(steps_here, 1.0, static_cast<double>(most)));
}

}  // namespace bdsm
