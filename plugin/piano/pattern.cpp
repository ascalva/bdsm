// -- Plugin / Pattern: numbers and names --------------------------------------------------------------------
// OBJECT:    pattern.hpp's functions.
// INVARIANT: that header's.
// ENFORCED:  test: as pattern.hpp says.
// SEE:       pattern.hpp (p + (1 - p) cos t).

#include "pattern.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace bdsm::plugin::piano {

/// What such a microphone does at 1 kHz.
double pressure_of(const output::MicSetting& s) noexcept {
  switch (s.kind) {
    case output::MicKind::ideal:
      return s.pressure;
    case output::MicKind::small_omni:
    case output::MicKind::large_omni:
      return 1.0;
    case output::MicKind::wide_cardioid:
      return 0.7;
    case output::MicKind::small_cardioid:
    case output::MicKind::large_cardioid:
      return 0.5;
    case output::MicKind::moving_coil:
      return 0.53;
    case output::MicKind::large_figure_8:
    case output::MicKind::ribbon:
      return 0.0;
  }
  return 1.0;
}

/// Six mixtures have names.
juce::String pattern_name(double pressure) {
  struct Named {
    double pressure;
    const char* name;
  };
  constexpr std::array<Named, 6> kNamed{{{1.0, "omni"},
                                         {0.7, "wide cardioid"},
                                         {0.5, "cardioid"},
                                         {0.37, "supercardioid"},
                                         {0.25, "hypercardioid"},
                                         {0.0, "figure-8"}}};
  return std::min_element(kNamed.begin(), kNamed.end(),
                          [pressure](const Named& a, const Named& b) {
                            return std::abs(a.pressure - pressure) < std::abs(b.pressure - pressure);
                          })
      ->name;
}

}  // namespace bdsm::plugin::piano
