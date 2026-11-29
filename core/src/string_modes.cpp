#include "pm/resonators/string_modes.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace pm {
namespace {
constexpr double kPi = std::numbers::pi;
}

double string_mu(const StringPhysics& s) noexcept {
  const double r = 0.5 * s.core_diameter_m;
  return s.density_kg_m3 * kPi * r * r + s.winding_mass_kg_m;
}

double string_f0(const StringPhysics& s) noexcept {
  return std::sqrt(s.tension_n / string_mu(s)) / (2.0 * s.length_m);
}

double string_inharmonicity(const StringPhysics& s) noexcept {
  const double d = s.core_diameter_m;
  return kPi * kPi * kPi * s.youngs_pa * d * d * d * d / (64.0 * s.tension_n * s.length_m * s.length_m);
}

double string_mode_freq(const StringPhysics& s, int n) noexcept {
  const double B = string_inharmonicity(s);
  const double nn = static_cast<double>(n);
  return nn * string_f0(s) * std::sqrt(1.0 + B * nn * nn);
}

double string_mode_decay(const StringPhysics& s, int n) noexcept {
  const double w = 2.0 * kPi * string_mode_freq(s, n);
  return s.b1 + s.b2 * w * w;
}

int string_mode_count(const StringPhysics& s, double fs) noexcept {
  const double limit = std::min(s.max_freq_hz, 0.45 * fs);
  int n = 0;
  while (n < s.max_modes && string_mode_freq(s, n + 1) < limit) ++n;
  return std::max(n, 1);
}

double string_tension_for_f0(const StringPhysics& s, double f0_hz) noexcept {
  const double c = 2.0 * s.length_m * f0_hz;
  return string_mu(s) * c * c;
}

}  // namespace pm
