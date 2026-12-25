#include "bdsm/assemblies/dampers.hpp"

#include <algorithm>
#include <cmath>

#include "bdsm/resonators/mode_design.hpp"

namespace bdsm {

DamperKeySpec default_piano_damper(int midi_note, PianoModel model) noexcept {
  const int note = std::clamp(midi_note, 21, 108);
  DamperKeySpec d;
  d.has_damper = note < 90;  // F#6 (90) to C8 (108) have none (B14)
  const double t = static_cast<double>(std::min(note, 89) - 21) / 68.0;
  d.position = fmadd(0.02, t, 0.12);
  const int plain = first_treble_note(model);  // the lowest key with plain strings
  d.width_m =
      note < plain
          ? 0.060
          : fmadd(-0.014, static_cast<double>(std::min(note, 89) - plain) / static_cast<double>(89 - plain),
                  0.048);
  if (note > 89) d.width_m *= std::exp2(static_cast<double>(89 - note) / 12.0);
  d.t60_s = 0.5 * std::pow(0.2, t);
  return d;
}

double damper_c_for_t60(const StringPhysics& s, double position, double width_m, double t60_s) noexcept {
  if (!(t60_s > 0.0) || !std::isfinite(t60_s) || !(width_m >= 0.0) || !std::isfinite(width_m)) return 0.0;
  const double h = 0.5 * width_m / s.length_m;
  if (!string_span_wound(s, position, h)) return 0.0;
  const StringPartial first = string_partial(s, 1);
  const double w1 = span_rms_weight(first.wave, first.phase, position, h);
  const double extra = decay_from_t60(t60_s) - first.decay_per_s;
  if (!(extra > 0.0) || !(w1 != 0.0)) return 0.0;
  return extra * 2.0 * first.mass_kg / (w1 * w1);
}

}  // namespace bdsm
