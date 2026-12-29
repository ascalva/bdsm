// -- Resonators / StringAlong: a string along itself, its numbers and the engine's string from them ---------
// OBJECT:    the numbers of string_along.hpp: from a string's wire to its stiffness, mass and losses along
//            itself, from these to its partials, and from both to a CBString.
// INVARIANT: that of string_along.hpp. What is not valid is refused before a number is written.
// ENFORCED:  test: test_string_along.cpp.
// SEE:       string_along.hpp (read it first); string_modes.cpp (the same string across).

#include "bdsm/resonators/string_along.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "bdsm/resonators/mode_design.hpp"

namespace bdsm {

/// Declared in the header: c / (2 L).
double StringAlong::first_hz() const noexcept { return std::sqrt(hold_n / mass_kg_m) / (2.0 * length_m); }

/// Declared in the header.
bool StringAlong::valid() const noexcept {
  const auto positive = [](double x) noexcept { return x > 0.0 && std::isfinite(x); };
  return positive(hold_n) && positive(mass_kg_m) && positive(length_m) && loss >= 0.0 && loss < 1.0;
}

/// Declared in the header. The winding counts for the mass and not for the stiffness. The loss is each
/// string's own, however many there are.
StringAlong string_along(const StringPhysics& s, int strings) noexcept {
  const double steel_m2 = std::numbers::pi / 4.0 * s.core_diameter_m * s.core_diameter_m;
  const double hold = s.youngs_pa * steel_m2;
  const double many = strings;
  return {.hold_n = many * hold,
          .mass_kg_m = many * string_mu(s),
          .length_m = s.length_m,
          .loss = kAlongSteel + (s.winding_mass_kg_m > 0.0 ? kAlongWinding : 0.0) +
                  2.0 * kAlongEnds * hold / s.length_m};
}

/// Declared in the header.
int along_partials(const StringAlong& s, double top_hz) noexcept {
  if (!s.valid() || !(top_hz > 0.0)) return 0;
  int n = 0;
  while (n < kMostAlong && (n + 1) * s.first_hz() < top_hz) ++n;
  return n;
}

/// Declared in the header.
Status configure_string_along(CBString<double>& str, const StringAlong& s, double top_hz) noexcept {
  ModalBank<double>& bank = str.bank();
  if (!s.valid() || !str.initialized() || str.interior_ports() != 0 ||
      bank.modes() != along_modes(s, top_hz) || !(top_hz > 0.0) || !(top_hz <= 0.45 * bank.fs()))
    return Status::invalid_argument;
  const int partials = along_partials(s, top_hz);
  const double mass = s.mass_kg_m * s.length_m;
  for (int i = 0; i < bank.modes(); ++i) {
    // 1. A partial of the string, or the one that hangs on nothing: any pitch and loss will do for it.
    const int k = i + 1;
    const bool there = i < partials;
    const double freq = there ? k * s.first_hz() : 0.1 * bank.fs();
    ModeCoeffs c;
    if (const Status st =
            design_resonant_mode(freq, std::numbers::pi * freq * s.loss, 0.5 * mass, bank.fs(), c);
        st != Status::ok)
      return st;
    bank.set_mode(i, c);
    // 2. How its end shakes it. The shapes are positive next to the far end, so at the bridge every second
    //    one goes the other way. Like all couplings at a bridge they stand at their level for its step.
    const double sign = k % 2 == 1 ? 1.0 : -1.0;
    const double coupling = there ? sign * mass / (k * std::numbers::pi) : 0.0;
    bank.set_weight(str.beta_port(), i, coupling * bridge_end_level(freq, bank.fs()));
  }
  // 3. The end itself.
  str.set_boundary(mass / 3.0, s.spring_n_m());
  return str.prepare();
}

}  // namespace bdsm
