// -- Assemblies / Piano tuning (implementation): every string of a piano brought to its pitch ---------------
// OBJECT:    piano_tuning.hpp's functions: the strings' partials gathered for the stretch, and each key's
//            pitch turned into the tensions of its strings.
// INVARIANT: all tensions are found before the first is written, so a refusal has changed nothing; no string
//            is asked for its partials at the tension that it came with.
// ENFORCED:  test: test_piano_tuning.cpp (piano_tuning.hpp says what for).
// SEE:       piano_tuning.hpp (the steps from a pitch to a tension).

#include "bdsm/assemblies/piano_tuning.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/resonators/string_modes.hpp"

namespace bdsm {
namespace {

constexpr int kKeys = PianoSpec::kKeys;

/// The highest partial that a tuner may listen to [Hz]: chosen, about where hearing ends.
constexpr double kHighestHeardHz = 16000.0;

/// The ratio of two frequencies that lie so many cents apart.
double ratio_of(double cents) noexcept { return std::pow(2.0, cents / 1200.0); }

/// Whether the key has as many strings as a key can have. (Below 1 or above 3 the arrays would be overrun.)
bool counts_right(const StringKeySpec& key) noexcept {
  return key.unison >= 1 && key.unison <= StringKeySpec::kMaxUnison;
}

/// A string at the pitch that it was made for: the key's in equal temperament with A4 at 440 Hz.
StringPhysics as_strung(const StringPhysics& string, int note) noexcept {
  StringPhysics strung = string;
  strung.tension_n = string_tension_for_f1(string, midi_note_hz(note));
  return strung;
}

/// How many of a string's first partials can be heard, up to PartialTable::kPartials: 0 for one that cannot
/// have its pitch, whose partials are NaN.
int heard_partials(const StringPhysics& string) noexcept {
  int n = 0;
  while (n < PartialTable::kPartials && string_mode_freq(string, n + 1) < kHighestHeardHz) ++n;
  return n;
}

/// The mean of a key's offsets in its unison [cent].
double mean_detune(const StringKeySpec& key) noexcept {
  double sum = 0.0;
  for (int j = 0; j < key.unison; ++j) sum += key.detune_cents[j];
  return sum / key.unison;
}

/// How far the string lies beside its key's pitch that has to go farthest [cent], when that pitch itself lies
/// `away` from the strings'. In a unison that is spread wide this is the outermost one.
double farthest_offset(const StringKeySpec& key, double away) noexcept {
  const double mean = mean_detune(key);
  double farthest = key.detune_cents[0] - mean;
  for (int j = 1; j < key.unison; ++j) {
    const double offset = key.detune_cents[j] - mean;
    if (std::fabs(away + offset) > std::fabs(away + farthest)) farthest = offset;
  }
  return farthest;
}

/// The share of its end's mass that a string has to keep beside its partials (string_end_share_left): a
/// hundred times what CBString asks for. For the engine builds each string twice, and the second direction in
/// which it swings lies some tenths of a cent beside the first.
constexpr double kLeastEndShare = 1e-4;

/// Whether the engine can build a string with this tension: one that is taut, with a first partial that the
/// sample rate leaves room for, and with some mass left at its end. The last is asked of a string that may
/// have gone `far` from its pitch, since nearer there is always enough, and to ask takes a wound string a
/// tenth of a millisecond.
bool can_sound(const StringPhysics& string, double fs, bool far) noexcept {
  return std::isfinite(string.tension_n) && string.tension_n > 0.0 && string_mode_count(string, fs) > 0 &&
         (!far || string_end_share_left(string, fs) > kLeastEndShare);
}

/// What a key's strings need.
struct KeyTensions {
  /// Each string's tension, those not in use too, without its own offset: the build puts that on.
  double tension_n[StringKeySpec::kMaxUnison] = {};
  double strength_share = 0.0;  ///< of the tautest in use
  bool sounds = false;          ///< false: one of them cannot have the pitch
};

/// Bring the strings of a key to hz, each beside it by its own offset; `far` as for can_sound.
KeyTensions key_tensions(const StringKeySpec& key, double hz, double fs, bool far) noexcept {
  KeyTensions found;
  // The build puts each string's offset on (string_detuned). With their mean taken out of the pitch before,
  // the strings then lie around it.
  const double f1_hz = hz * ratio_of(-mean_detune(key));
  found.sounds = true;
  for (int j = 0; j < StringKeySpec::kMaxUnison; ++j) {
    StringPhysics string = key.strings[j];
    string.tension_n = string_tension_for_f1(string, f1_hz);
    found.tension_n[j] = string.tension_n;
    if (j >= key.unison) continue;  // tuned too, for a unison that is widened later, but it decides nothing
    const StringPhysics built = string_detuned(string, key.detune_cents[j]);
    found.sounds = found.sounds && can_sound(built, fs, far);
    found.strength_share = std::fmax(found.strength_share, string_strength_share(built));
  }
  return found;
}

}  // namespace

/// Nobody knows here how far they have gone, so the mass at the end is asked for each time.
bool key_can_sound(const StringKeySpec& key, double fs) noexcept {
  for (int j = 0; j < key.unison; ++j)
    if (!can_sound(string_detuned(key.strings[j], key.detune_cents[j]), fs, true)) return false;
  return true;
}

/// Each bound is written so that a NaN fails it, but for the pitches, where a NaN is a key without one.
const char* invalid_field(const PianoTuning& tuning) noexcept {
  for (const double hz : tuning.pitches.hz)
    if (!(std::isnan(hz) || (std::isfinite(hz) && hz > 0.0))) return "pitches";
  if (!(std::isfinite(tuning.pitches.fixed_hz) && tuning.pitches.fixed_hz > 0.0)) return "pitches";
  if (!(tuning.stretch >= 0.0 && tuning.stretch <= PianoTuning::kMaxStretch)) return "stretch";
  for (const std::uint8_t pair : tuning.rule.pair)
    if (pair > StretchRule::kLargestPair) return "rule";
  for (const double cents : tuning.key_cents)
    if (!(std::fabs(cents) <= PianoTuning::kMaxKeyCents)) return "key_cents";
  return nullptr;
}

/// By bytes, so that a key without a pitch, a NaN, is like another one.
bool same_tuning(const PianoTuning& a, const PianoTuning& b) noexcept {
  const auto same = [](const auto& x, const auto& y) { return std::memcmp(&x, &y, sizeof x) == 0; };
  return same(a.pitches.hz, b.pitches.hz) && same(a.pitches.fixed_hz, b.pitches.fixed_hz) &&
         same(a.stretch, b.stretch) && same(a.rule.pair, b.rule.pair) && same(a.key_cents, b.key_cents) &&
         a.keep_strings == b.keep_strings;
}

/// Gathers the table of partials and hands it to solve_stretch.
Status piano_stretch(const PianoSpec& spec, const StretchRule& rule, StretchCurve& curve) noexcept {
  PartialTable partials;
  for (int i = 0; i < kKeys; ++i) {
    const StringKeySpec& key = spec.keys[i].key;
    if (!counts_right(key)) return Status::invalid_argument;
    int heard = PartialTable::kPartials;  // those that every string of the key has
    for (int j = 0; j < key.unison; ++j) {
      const StringPhysics string = as_strung(key.strings[j], PianoSpec::kLowestNote + i);
      heard = std::min(heard, heard_partials(string));
      for (int n = 1; n <= heard; ++n)
        partials.cents[i][n - 1] += string_partial_cents(string, n) / key.unison;
    }
    partials.partials[i] = heard;
  }
  return solve_stretch(partials, rule, curve);
}

/// Pitches and tensions first, then the piano.
Status tune_piano(PianoSpec& spec, const PianoTuning& tuning, TunedPiano& tuned) noexcept {
  tuned = TunedPiano{};
  if (invalid_field(tuning) != nullptr) return Status::invalid_argument;
  for (const PianoKeySpec& key : spec.keys)
    if (!counts_right(key.key)) return Status::invalid_argument;

  // 1. How far it is, by the scale and the offsets of each key and each string. The stretch does not count:
  // the strings themselves ask for it.
  KeyPitches asked = tuning.pitches;
  for (int i = 0; i < kKeys; ++i) {
    const int note = PianoSpec::kLowestNote + i;
    asked.hz[note] *= ratio_of(tuning.key_cents[i]);
    const double away = 1200.0 * std::log2(asked.hz[note] / midi_note_hz(note));
    asked.hz[note] *= ratio_of(farthest_offset(spec.keys[i].key, away));
  }
  tuned.demand = string_demand(asked);
  if (!tuned.demand.strings_stay() && !tuning.keep_strings) return Status::invalid_argument;

  // 2. The curve. Without a stretch it is not needed, and strings that have none are welcome.
  if (tuning.stretch > 0.0)
    if (const Status status = piano_stretch(spec, tuning.rule, tuned.curve); status != Status::ok)
      return status;

  // 3. Each key's pitch, and the tensions that give it.
  double hz[kKeys] = {};
  KeyTensions found[kKeys];
  const bool far = !tuned.demand.strings_stay();  // and one keeps them all the same
  bool any = false;
  for (int i = 0; i < kKeys; ++i) {
    hz[i] = stretched_hz(tuning.pitches, PianoSpec::kLowestNote + i, tuned.curve, tuning.stretch) *
            ratio_of(tuning.key_cents[i]);
    if (std::isnan(hz[i])) continue;  // no pitch
    found[i] = key_tensions(spec.keys[i].key, hz[i], spec.fs, far);
    any = any || (found[i].sounds && spec.keys[i].present);
  }
  if (!any) return Status::invalid_argument;

  // 4. The pins are turned. The strings of a key that is left out stay as they are.
  for (int i = 0; i < kKeys; ++i) {
    if (!found[i].sounds) {
      spec.keys[i].present = false;
      continue;
    }
    StringKeySpec& key = spec.keys[i].key;
    for (int j = 0; j < StringKeySpec::kMaxUnison; ++j) key.strings[j].tension_n = found[i].tension_n[j];
    const int note = PianoSpec::kLowestNote + i;
    const double away = 1200.0 * std::log2(hz[i] / midi_note_hz(note));  // from the strings' usual pitch
    const int steps = tuned_substep_count(note, spec.fs, away, spec.model);
    key.substeps = steps >= 2 ? steps : 0;  // 0 is the host rate, which one step a sample would be too
    tuned.hz[i] = hz[i];
    tuned.strength_share[i] = found[i].strength_share;
  }
  return Status::ok;
}

}  // namespace bdsm
