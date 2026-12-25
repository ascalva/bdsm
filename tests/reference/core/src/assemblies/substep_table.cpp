// The selection rule of top-octave sub-stepping (ADR-0002 6.7) over the generated e(K) table.
#include "bdsm/assemblies/substep_table.hpp"

#include <cmath>
#include <limits>

namespace bdsm {

int substep_table_rate(double fs) noexcept {
  for (int r = 0; r < kSubstepTableRates; ++r)
    if (std::fabs(fs - kSubstepTableRatesHz[r]) <= 1e-9 * kSubstepTableRatesHz[r]) return r;
  return -1;
}

double substep_error_db(int midi_note, double fs, int substeps) noexcept {
  const int r = substep_table_rate(fs);
  const int n = midi_note - kSubstepTableFirstNote;
  if (r < 0 || n < 0 || n >= kSubstepTableNotes || substeps < 1 || substeps > kSubstepTableKMax)
    return std::numeric_limits<double>::quiet_NaN();
  return static_cast<double>(kSubstepTableErrorDb[r][n][substeps - 1]);
}

namespace {

int select(int r, int n, double e_tol_db, int k_max) noexcept {
  for (int k = 1; k <= k_max; ++k) {
    const float e = kSubstepTableErrorDb[r][n][k - 1];
    if (std::isnan(e)) return k == 1 ? 1 : k_max;  // e(1) alone stored: below the floor
    if (static_cast<double>(e) <= e_tol_db) return k;
  }
  return k_max;
}

}  // namespace

int substep_count(int midi_note, double fs, double e_tol_db, int k_max) noexcept {
  k_max = k_max < 1 ? 1 : (k_max > kSubstepTableKMax ? kSubstepTableKMax : k_max);
  const int n = midi_note - kSubstepTableFirstNote;
  if (n < 0 || n >= kSubstepTableNotes || !(fs > 0.0)) return 1;
  int r = substep_table_rate(fs);
  if (r >= 0) return select(r, n, e_tol_db, k_max);
  // The nearest table rate in ratio, keeping its sub-step rate K_r r.
  r = 0;
  for (int i = 1; i < kSubstepTableRates; ++i)
    if (std::fabs(std::log(fs / kSubstepTableRatesHz[i])) < std::fabs(std::log(fs / kSubstepTableRatesHz[r])))
      r = i;
  const int kr = select(r, n, e_tol_db, kSubstepTableKMax);
  const double k = std::ceil(kr * kSubstepTableRatesHz[r] / fs - 1e-9);
  return k < 1.0 ? 1 : (k > k_max ? k_max : static_cast<int>(k));
}

}  // namespace bdsm
