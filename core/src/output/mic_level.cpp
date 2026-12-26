// -- Output / microphone levels: the sum over a table -------------------------------------------------------
// OBJECT:    the functions of mic_level.hpp.
// INVARIANT: that header's. The sum has one order, whatever the compiler makes of it, so the level is the
//            same to the last bit wherever the table is.
// ENFORCED:  that header's.
// SEE:       mic_level.hpp (the formula).

#include "bdsm/output/mic_level.hpp"

#include <cmath>
#include <cstddef>

namespace bdsm::output {

namespace {

constexpr double kDeaf = 35.0;   ///< below this nobody hears much [Hz]
constexpr double kSoft = 500.0;  ///< above this the strings' forces fall [Hz]

/// w(f) of the overview.
double weight_of(double hz) noexcept {
  const double x = hz / kDeaf, y = hz / kSoft;
  const double heard = x * x / (1.0 + x * x), fall = 1.0 + y * y;
  return heard * heard / (fall * std::sqrt(fall));
}

/// The sum of the squares of n groups of numbers, 2 kMicLanes each. Eight sums side by side, which a vector
/// can hold.
double squares(const double* x, int groups) noexcept {
  double lane[kMicLanes] = {};
  for (int i = 0; i < 2 * groups; ++i, x += kMicLanes)
    for (int l = 0; l < kMicLanes; ++l) lane[l] += x[l] * x[l];
  double sum = 0.0;
  for (const double s : lane) sum += s;
  return sum;
}

}  // namespace

/// Layer after layer, part after part, bin after bin; the bins of a layer lie a fixed distance apart, which
/// is also the step of the integral.
double loudness_of(const MicPlan& plan, std::span<const double> table) noexcept {
  const double rate = plan.spec().sample_rate;
  double all = 0.0;
  for (int j = 0; j < MicPlan::kLayers; ++j) {
    const MicLayer& layer = plan.layer(j);
    const double apart = rate / layer.size;  // from one bin to the next [Hz]
    for (int p = 0; p < layer.parts; ++p)
      for (int k = 0; k < layer.bins[static_cast<std::size_t>(p)]; ++k)
        all += apart * weight_of(k * apart) * squares(&table[plan.at(j, p, k, 0)], layer.groups);
  }
  return std::sqrt(all);
}

/// One number after the other.
void scale(std::span<double> table, double gain) noexcept {
  for (double& x : table) x *= gain;
}

}  // namespace bdsm::output
