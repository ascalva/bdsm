// -- Assemblies / Small steps (implementation): how many of them a key's strike takes -----------------------
// OBJECT:    substep_table.hpp's functions: a look into the generated tables, and from a table's sample rate
//            to the one that is asked for.
// INVARIANT: both ways to a K end in the same step, at_rate, so they treat a sample rate alike.
// ENFORCED:  test: test_substep.cpp, tests/python/test_substep.py (substep_table.hpp says what for).
// SEE:       substep_table.hpp (the rule); data/substep_table_data.cpp (the numbers).

#include "bdsm/assemblies/substep_table.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace bdsm {

/// Compared one by one: four are quickly gone through.
int substep_table_rate(double fs) noexcept {
  for (int r = 0; r < kSubstepTableRates; ++r)
    if (std::fabs(fs - kSubstepTableRatesHz[r]) <= 1e-9 * kSubstepTableRatesHz[r]) return r;
  return -1;
}

/// The table's own number, wherever there is one.
double substep_error_db(int midi_note, double fs, int substeps) noexcept {
  const int r = substep_table_rate(fs);
  const int n = midi_note - kSubstepTableFirstNote;
  if (r < 0 || n < 0 || n >= kSubstepTableNotes || substeps < 1 || substeps > kSubstepTableKMax)
    return std::numeric_limits<double>::quiet_NaN();
  return static_cast<double>(kSubstepTableErrorDb[r][n][substeps - 1]);
}

namespace {

/// The rate of the table that lies nearest to fs, by ratio.
int nearest_rate(double fs) noexcept {
  int nearest = 0;
  const auto distance = [fs](int r) { return std::fabs(std::log(fs / kSubstepTableRatesHz[r])); };
  for (int r = 1; r < kSubstepTableRates; ++r)
    if (distance(r) < distance(nearest)) nearest = r;
  return nearest;
}

/// k steps per sample at the table's rate r, as many per second at fs, rounded up, and at most k_max. The
/// millionth keeps a rate that misses the table's by a rounding from asking for one step more.
int at_rate(int k, int r, double fs, int k_max) noexcept {
  const double steps = std::ceil(k * kSubstepTableRatesHz[r] / fs - 1e-6);
  return static_cast<int>(std::clamp(steps, 1.0, static_cast<double>(k_max)));
}

/// The least K whose error is within the tolerance, at the table's rate r for its key n.
int least_steps(int r, int n, double e_tol_db) noexcept {
  for (int k = 1; k <= kSubstepTableKMax; ++k) {
    const float e = kSubstepTableErrorDb[r][n][k - 1];
    // Not measured. Nothing at all: the host rate. Only e(1): it lies below the generator's floor and yet
    // above this tolerance, and what would do is not known.
    if (std::isnan(e)) return k == 1 ? 1 : kSubstepTableKMax;
    if (static_cast<double>(e) <= e_tol_db) return k;
  }
  return kSubstepTableKMax;
}

/// Whether the note has a key in the tables.
bool has_key(int midi_note) noexcept {
  return midi_note >= kSubstepTableFirstNote && midi_note < kSubstepTableFirstNote + kSubstepTableNotes;
}

}  // namespace

/// From the stored errors.
int substep_count(int midi_note, double fs, double e_tol_db, int k_max) noexcept {
  if (!has_key(midi_note) || !(fs > 0.0)) return 1;
  const int r = nearest_rate(fs);
  return at_rate(least_steps(r, midi_note - kSubstepTableFirstNote, e_tol_db), r, fs,
                 std::clamp(k_max, 1, kSubstepTableKMax));
}

/// From the stored digits.
int tuned_substep_count(int midi_note, double fs, double cents) noexcept {
  if (!has_key(midi_note) || !(fs > 0.0)) return 1;
  if (std::isnan(cents)) return kSubstepTableKMax;
  constexpr int kLast = kSubstepTablePitches - 1;
  constexpr int kUsual = kLast / 2;  // the usual pitch, in the middle
  // Where the pitch lies among the table's, 0 to kLast, and the pitches next to it. One that misses a pitch
  // of the table by a rounding is that one: it was measured, and its neighbours have no say.
  const double at = std::clamp(kUsual + cents / kSubstepTableStepCents, 0.0, static_cast<double>(kLast));
  int from = static_cast<int>(std::floor(at + 1e-6));
  int to = static_cast<int>(std::ceil(at - 1e-6));
  if (from != to) {
    from = std::max(from - 1, 0);
    to = std::min(to + 1, kLast);
  }
  const char* digits = kSubstepsByPitch[nearest_rate(fs)][midi_note - kSubstepTableFirstNote];
  return at_rate(*std::max_element(digits + from, digits + to + 1) - '0', nearest_rate(fs), fs,
                 kSubstepTableKMax);
}

}  // namespace bdsm
