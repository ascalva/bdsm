// -- Plugin / Key tables: a piano's partials, and the scale of their levels ---------------------------------
// OBJECT:    partial_pitches(), retuned(), LevelScale (key_tables.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as key_tables.hpp says.
// SEE:       key_tables.hpp (how bright what is).

#include "key_tables.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>

#include "bdsm/resonators/string_modes.hpp"

namespace bdsm::plugin::piano {

/// Only the partials that the string has at the piano's rate.
PartialTable partial_pitches(const PianoSpec& piano) {
  PartialTable hz{};
  for (std::size_t k = 0; k < hz.size(); ++k) {
    if (!piano.keys[k].present) continue;
    const StringPhysics& string = piano.keys[k].key.strings[0];
    const int partials = std::min(string_mode_count(string, piano.fs), kPartials);
    for (int n = 0; n < partials; ++n)
      hz[k][static_cast<std::size_t>(n)] = static_cast<float>(string_mode_freq(string, n + 1));
  }
  return hz;
}

/// A cent is the same step everywhere, so all partials of a key go by one factor. A key that doesn't play has
/// none.
PartialTable retuned(const PartialTable& equal, const KeyCents& cents) {
  PartialTable hz{};
  for (std::size_t k = 0; k < hz.size(); ++k) {
    if (!std::isfinite(cents[k])) continue;
    const auto by = static_cast<float>(std::exp2(cents[k] / 1200.0));
    std::transform(equal[k].begin(), equal[k].end(), hz[k].begin(), [by](float f) { return f * by; });
  }
  return hz;
}

/// Their sums.
KeyLevels key_energies(const PartialTable& energies) {
  KeyLevels all{};
  std::transform(energies.begin(), energies.end(), all.begin(),
                 [](const auto& key) { return std::accumulate(key.begin(), key.end(), 0.0F); });
  return all;
}

/// By the loudest partial of all.
void LevelScale::follow(const PartialTable& energies, float after_s) {
  float loudest = 0.0F;
  for (const auto& key : energies) loudest = std::max(loudest, *std::max_element(key.begin(), key.end()));
  rise_or_fall(loudest, after_s);
}
/// By the loudest key.
void LevelScale::follow(const KeyLevels& energies, float after_s) {
  rise_or_fall(*std::max_element(energies.begin(), energies.end()), after_s);
}
/// Up at once, down slowly, never below the least.
void LevelScale::rise_or_fall(float loudest, float after_s) {
  const float fallen = zero_ * std::pow(10.0F, -0.1F * kFallDb * after_s);
  zero_ = std::max({loudest, fallen, kLeastJ});
}
/// The least number stands for "none", since a logarithm knows no zero.
float LevelScale::db(float energy_j) const { return 10.0F * std::log10(std::max(energy_j / zero_, 1e-30F)); }
/// Even in decibels, as the ear has it.
float LevelScale::brightness(float energy_j) const {
  return std::clamp(1.0F + db(energy_j) / kDepthDb, 0.0F, 1.0F);
}

}  // namespace bdsm::plugin::piano
