#include "pm/resonators/string_modes.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "pm/fp.hpp"

namespace pm {
namespace {
constexpr double kPi = std::numbers::pi;
}

double string_mu(const StringPhysics& s) noexcept {
  const double r = 0.5 * s.core_diameter_m;
  return fmadd(s.density_kg_m3 * kPi * r, r, s.winding_mass_kg_m);
}

double string_f0(const StringPhysics& s) noexcept {
  return std::sqrt(s.tension_n / string_mu(s)) / (2.0 * s.length_m);
}

double string_inharmonicity(const StringPhysics& s) noexcept {
  const double d = s.core_diameter_m;
  return kPi * kPi * kPi * s.youngs_pa * d * d * d * d / (64.0 * s.tension_n * s.length_m * s.length_m);
}

double string_bending_term_n(const StringPhysics& s) noexcept {
  const double d = s.core_diameter_m;
  return kPi * kPi * kPi * s.youngs_pa * d * d * d * d / (64.0 * s.length_m * s.length_m);
}

double string_mode_freq(const StringPhysics& s, int n) noexcept {
  const double B = string_inharmonicity(s);
  const double nn = static_cast<double>(n);
  return nn * string_f0(s) * std::sqrt(fmadd(B * nn, nn, 1.0));
}

double string_mode_decay(const StringPhysics& s, int n) noexcept {
  const double w = 2.0 * kPi * string_mode_freq(s, n);
  return fmadd(s.b2 * w, w, s.b1);
}

int string_mode_count(const StringPhysics& s, double fs) noexcept {
  if (!(fs > 0.0) || !std::isfinite(fs)) return 0;
  // A NaN max_freq_hz or mode frequency fails the comparison, so it keeps no mode.
  const double limit = std::min(s.max_freq_hz, 0.45 * fs);
  int n = 0;
  while (n < s.max_modes && string_mode_freq(s, n + 1) < limit) ++n;
  return n;
}

double string_tension_for_f0(const StringPhysics& s, double f0_hz) noexcept {
  const double c = 2.0 * s.length_m * f0_hz;
  return string_mu(s) * c * c;
}

double string_tension_for_f1(const StringPhysics& s, double f1_hz) noexcept {
  return string_tension_for_f0(s, f1_hz) - string_bending_term_n(s);
}

double string_mu_for_f1(const StringPhysics& s, double f1_hz) noexcept {
  const double c = 2.0 * s.length_m * f1_hz;
  return (s.tension_n + string_bending_term_n(s)) / (c * c);
}

StringPhysics string_detuned(const StringPhysics& s, double cents) noexcept {
  StringPhysics out = s;
  if (cents == 0.0) return out;  // exact identity: no (T + K) - K rounding
  const double k = string_bending_term_n(s);
  out.tension_n = fmadd(s.tension_n + k, std::exp2(cents / 600.0), -k);
  return out;
}

bool string_physics_valid(const StringPhysics& s) noexcept {
  const auto finite_at_least = [](double x, double lo) { return std::isfinite(x) && x >= lo; };
  const auto finite_positive = [](double x) { return std::isfinite(x) && x > 0.0; };
  return finite_positive(s.length_m) && finite_at_least(s.core_diameter_m, 0.0) &&
         finite_at_least(s.density_kg_m3, 0.0) && finite_at_least(s.youngs_pa, 0.0) &&
         finite_positive(s.tension_n) && finite_at_least(s.winding_mass_kg_m, 0.0) &&
         finite_at_least(s.b1, 0.0) && finite_at_least(s.b2, 0.0) && s.max_freq_hz > 0.0 &&
         s.max_modes >= 1 && finite_positive(string_mu(s));
}

}  // namespace pm
