#include "pm/assemblies/piano_tables.hpp"

#include <algorithm>
#include <cmath>

#include "pm/fp.hpp"

namespace pm {
namespace {

struct Anchor {
  int note;
  double length_m;
  double core_diameter_m;
  double hammer_mass_kg;
  double felt_alpha;
  double felt_force_1mm_n;
  double hammer_width_m;  // contact width along the string (ADR-0001 9.17, ADR-0002 B7)
};

// Literature-scale placeholders for a concert grand (calibrated at M10). The hammer widths
// (ADR-0002 Q8: in M3, a per-key column with placeholder widths) span ADR-0001 9.17's 1-2 cm,
// narrowing toward the treble; from C#7 up the strike point narrows them further (below).
//
// No loss stands here: what a string loses by itself follows from what it is made of (loss_law, below).
constexpr Anchor kAnchors[] = {
    {21, 2.000, 1.55e-3, 11.0e-3, 2.2, 40.0, 20.0e-3},  // A0
    {36, 1.450, 1.35e-3, 10.0e-3, 2.3, 60.0, 18.0e-3},  // C2
    {48, 1.020, 1.15e-3, 9.0e-3, 2.45, 90.0, 16.0e-3},  // C3
    {60, 0.620, 1.05e-3, 8.0e-3, 2.6, 130.0, 14.0e-3},  // C4
    {72, 0.320, 0.95e-3, 7.0e-3, 2.8, 180.0, 12.0e-3},  // C5
    {84, 0.165, 0.90e-3, 6.0e-3, 3.0, 240.0, 11.0e-3},  // C6
    {96, 0.085, 0.84e-3, 5.2e-3, 3.2, 300.0, 10.0e-3},  // C7
    {108, 0.052, 0.79e-3, 4.5e-3, 3.5, 380.0, 9.0e-3},  // C8
};

/// Where a key's hammer strikes, as a fraction of the string.
struct Strike {
  int note;
  double position;
};

// The strike points, linear in the note between these. A hammer at a fraction x of the string gives partial n
// the weight sin(n pi x), so it cannot excite a partial with a node there. At exactly 1/8 on every key, as it
// was until 2026-12-23, partials 8, 16 and 24 of every note are missing, at the same number on every key,
// which happens on no piano. Up to C5 these are read from the partials that are missing in recorded single
// notes of a grand (a Steinway B, University of Iowa Musical Instrument Samples), key by key, to 0.05 in the
// denominator (partials 8.55, 17, 25.6 and 34 on nearly every key from B0 to E2), and at C6 less surely;
// above it they follow Conklin's published curves for grands (Five lectures on the acoustics of the piano,
// KTH, 1990, Fig. 11), which end near 1/16 at C8. (Approved by the owner, 2026-12-23.)
constexpr Strike kStrikes[] = {
    {21, 0.1155},   // A0, 1/8.7
    {26, 0.1175},   // D1
    {36, 0.1165},   // C2, 1/8.6
    {40, 0.1183},   // E2
    {45, 0.1197},   // A2
    {48, 0.1214},   // C3, 1/8.2
    {57, 0.1207},   // A3
    {60, 0.1160},   // C4, 1/8.6
    {64, 0.1100},   // E4
    {67, 0.1087},   // G4
    {72, 0.1047},   // C5, 1/9.6
    {76, 0.1015},   // E5
    {84, 0.0943},   // C6, 1/10.6
    {92, 0.0847},   // G#6
    {100, 0.0750},  // E7, 1/13.3
    {108, 0.0620},  // C8, 1/16.1
};

// The hammer's felt lies on the string up to 0.75 of the way to its near end, at most: the shorter the string
// and the nearer the strike point, the narrower the felt that fits (4.8 mm at C8).
constexpr double kFeltReach = 1.5;

// The bass break: G2 (43) is the first plain trichord; notes below it (F#2 and down) are
// wound, single up to E1 and pairs from F1.
constexpr int kBassBreak = 43;

double lerp(double a, double b, double t) { return fmadd(b - a, t, a); }

/// The strike point of a note, 21 to 108.
double strike_position(int note) noexcept {
  int k = 0;
  while (kStrikes[k + 1].note < note) ++k;
  const Strike &a = kStrikes[k], &b = kStrikes[k + 1];
  return lerp(a.position, b.position,
              static_cast<double>(note - a.note) / static_cast<double>(b.note - a.note));
}

}  // namespace

double midi_note_hz(int midi_note, double a4_hz) noexcept {
  return a4_hz * std::pow(2.0, (midi_note - 69) / 12.0);
}

StringKeySpec default_piano_key(int midi_note, double fs) noexcept {
  const int note = std::clamp(midi_note, 21, 108);
  int k = 0;
  while (k + 2 < static_cast<int>(sizeof(kAnchors) / sizeof(kAnchors[0])) && kAnchors[k + 1].note < note) ++k;
  const Anchor& a = kAnchors[k];
  const Anchor& b = kAnchors[k + 1];
  const double t = static_cast<double>(note - a.note) / static_cast<double>(b.note - a.note);

  StringKeySpec spec;
  spec.midi_note = note;
  spec.fs = fs;
  spec.unison = note < 29 ? 1 : (note < kBassBreak ? 2 : 3);

  StringPhysics sp;
  sp.length_m = std::exp(lerp(std::log(a.length_m), std::log(b.length_m), t));
  sp.core_diameter_m = lerp(a.core_diameter_m, b.core_diameter_m, t);
  // The law of ADR-0006 3.1, chosen by ear on 2026-12-23; its constants by the decays of two measured pianos.
  // Until then two fitted numbers stood here, b1 0.30 per second (A0) to 1.50 (C8) and b2 1e-9 s. They look
  // fitted to whole piano tones, whose decay holds the board's share already, and here the board takes its
  // share once more.
  sp.loss_law = true;
  // The isolated (rigid-end) string's first partial f1 = f0 sqrt(1 + B), not the flexible
  // f0, is equal-tempered. On the board, bridge coupling moves it (piano_tables.hpp).
  const double f1 = midi_note_hz(note);
  if (note < kBassBreak) {
    // Wound: copper winding sized so that f1 is in tune at a target tension falling from
    // 1800 N at A0 to 1000 N at F#2. Placeholder physics (PROGRESS.md open question 4,
    // calibrated at M10): G2, the first plain string, tunes to about 500 N with its
    // geometry, so tension and wave impedance sqrt(T mu) about halve across the break.
    const double target =
        lerp(1800.0, 1000.0, static_cast<double>(note - 21) / static_cast<double>(kBassBreak - 21));
    sp.tension_n = target;
    sp.winding_mass_kg_m = 0.0;
    const double mu_core = string_mu(sp);
    sp.winding_mass_kg_m = std::max(0.0, string_mu_for_f1(sp, f1) - mu_core);
  } else {
    sp.tension_n = string_tension_for_f1(sp, f1);
  }
  for (int i = 0; i < StringKeySpec::kMaxUnison; ++i) spec.strings[i] = sp;
  // Unisons detuned by +-1 cent around the centre string by default.
  spec.detune_cents[0] = 0.0;
  spec.detune_cents[1] = spec.unison >= 2 ? 1.0 : 0.0;
  spec.detune_cents[2] = spec.unison >= 3 ? -1.0 : 0.0;

  spec.hammer.mass_kg = lerp(a.hammer_mass_kg, b.hammer_mass_kg, t);
  spec.hammer.felt_alpha = lerp(a.felt_alpha, b.felt_alpha, t);
  spec.hammer.felt_force_1mm_n = lerp(a.felt_force_1mm_n, b.felt_force_1mm_n, t);
  spec.hammer.strike_position = strike_position(note);
  spec.hammer.width_m = std::min(lerp(a.hammer_width_m, b.hammer_width_m, t),
                                 kFeltReach * spec.hammer.strike_position * sp.length_m);
  // Board velocity [m/s] to digital full scale: A0 at velocity 127 peaks near -4 dBFS,
  // the loudest key of the M2 single-string renders. One gain for every key, so relative
  // levels stay physical.
  spec.output_gain = 4.0;
  // A small polarization offset lets the weakly coupled horizontal polarization reach the
  // board, giving the two-stage decay (ADR-0001 9.5; PROGRESS.md open question).
  spec.polarization_detune_cents = 0.3;
  return spec;
}

}  // namespace pm
