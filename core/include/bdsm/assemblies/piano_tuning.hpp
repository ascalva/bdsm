#pragma once
// -- Assemblies / Piano tuning: every string of a piano brought to its pitch --------------------------------
// OBJECT:    tune_piano, which gives each string of a PianoSpec the tension that a tuning asks of it;
//            PianoTuning, what it is asked for; TunedPiano, what came of it, key by key; piano_stretch, by
//            how much the octaves of this piano's strings want to be wider than 2:1.
// INVARIANT: the strings of a key lie around the key's pitch: the mean of their first partials is on it, each
//            string held still at both ends, and each one's own offset is kept. Only tensions change, how
//            many small steps a strike takes at the new pitch, and which keys are left out. What stood there
//            in the spec plays no part, so tuning twice is tuning once. What is refused leaves the piano as
//            it was. Nothing allocates.
// ENFORCED:  test: test_piano_tuning.cpp (each of these, over temperaments, scales and strings that are not
//            the default's); tests/python/test_piano_tuning.py (a note played on a tuned piano has the
//            pitch).
// SEE:       control/tuning.hpp (where the pitches and the curve come from); ADR-0013, sections 3 (the
//            steps) and 7 (how far a string goes); piano_spec.hpp (the piano that is tuned);
//            string_modes.hpp (from a pitch to a tension).
//
// A tuner goes from key to key and turns pins until each string has its pitch. So does this function, on the
// description of a piano, before the engine builds it. For each key:
//
//   F        the pitch that the scale gives it (KeyPitches), or none: then the key is left out
//   F'       = F 2^((amount (S(F) - S(F_0)) + o) / 1200), with the stretch S and the player's offset o
//   F' 2^((d_j - d) / 1200)    string j's first partial, with d_j its offset in the unison and d their mean
//   T_j      the tension that brings the string there (string_tension_for_f1)
//   K        the small steps that a strike takes with the strings at F' (tuned_substep_count): a hammer
//            meets a string at another pitch in another way
//
// The offsets d_j stay where they are, in the key's detune_cents, and the piano's build puts them on. Here
// only their mean is taken out. So a unison can be opened, or lose a string, and the note stays where it is.
//
// The stretch is that of the strings as they are strung. How sharp a string's partials are depends on its
// tension too, so each string is asked at the pitch that it was made for, equal temperament at 440 Hz. A
// scale does not change the curve, and neither does the tension that a string happened to have. Of a unison
// whose wires differ a little the mean counts. A partial above 16 kHz does not: nobody tunes by it.
//
// How far a string can go. Up to 300 cents from the pitches they were made for the strings stay
// (StringDemand). A scale that lies further away, with 19 steps to the octave for instance, asks for a piano
// that is strung for it, which this function does not do yet: it refuses, and says which key is the farthest.
// `keep_strings` overrules that. Then every string goes where it is told, even past what its wire would bear
// in a real piano, but for two ends. Below, there is no pitch that its stiffness alone lies above. Above,
// there is none at which the engine could not build it: a wound string that is pulled up by some three
// octaves has no mass left at its end (string_end_share_left). Such a key is left out, like one that has no
// pitch. TunedPiano says both. (A key left out has no strings at all in the engine. In a real piano they
// would hang there muted and hold the bridge a little.)
//
// All of this is plan-time work: 0.7 ms for a piano with its stretch, 0.2 ms without (one core of an M2 Pro,
// 26 December 2026), two or three milliseconds more where strings are pulled far. Not here: the pull of the
// bridge, by which a key sounds up to 3.5 cents beside the pitch its strings have by themselves
// (bridge_pull.hpp takes it out, on a computed board); another tuning while the piano plays
// (engine/grand_piano.hpp, which puts another piano in the place of the one that rings) or under notes that
// go on (ADR-0013 6).

#include <limits>

#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/tuning.hpp"

namespace bdsm {

/// How a whole piano is to be tuned. A plain value of 2 KB. The default is a tuner's usual one, but for the
/// pitches, which key_pitches has to fill in.
struct PianoTuning {
  static constexpr double kMaxStretch = 2.0;      ///< twice the strings' own curve: the end of the knob
  static constexpr double kMaxKeyCents = 1200.0;  ///< the farthest offset of a key, to either side; chosen

  KeyPitches pitches;    ///< each key's pitch, from any source (key_pitches)
  double stretch = 1.0;  ///< how much of the strings' curve is put on: 0 none, 1 all of it, to kMaxStretch
  StretchRule rule;      ///< which partials are to meet in the octaves
  double key_cents[PianoSpec::kKeys] = {};  ///< the player's own offset of each key [cent], A0 first
  bool keep_strings = false;                ///< keep the strings, however far the pitches lie from theirs
};

/// The first field that is out of its range ("pitches", "stretch", "rule", "key_cents"), or null.
[[nodiscard]] const char* invalid_field(const PianoTuning& tuning) noexcept;
/// The two are one tuning, number by number and bit by bit: then they make the same piano. (Two that differ
/// may make the same one too, as with a stretch rule that nothing asks for.)
[[nodiscard]] bool same_tuning(const PianoTuning& a, const PianoTuning& b) noexcept;

/// What a tuning made of a piano, for whoever shows it.
struct TunedPiano {
  static constexpr int kKeys = PianoSpec::kKeys;  ///< A0 to C8

  StretchCurve curve;  ///< the strings' own curve; all 0 when no stretch was asked for
  /// Each key's pitch now, the stretch and its offset on it [Hz]; NaN: the key is left out.
  double hz[kKeys];
  /// The share of its wire's strength that the tautest of a key's strings bears; NaN for a key left out. From
  /// kStrengthWarning on it is worth a word.
  double strength_share[kKeys];
  /// How far the strings go from the pitches that they were made for: of each key the one that goes farthest,
  /// with the offset of the key and its own.
  StringDemand demand;

  /// No key is tuned yet.
  TunedPiano() noexcept {
    for (double& value : hz) value = std::numeric_limits<double>::quiet_NaN();
    for (double& value : strength_share) value = std::numeric_limits<double>::quiet_NaN();
  }
};

/// By how much this piano's strings want their octaves stretched (the overview; solve_stretch has the rule).
/// The tensions in `spec` are not read. A string that cannot have the pitch it was made for says nothing.
/// invalid_argument for a key with a unison that cannot be, and when no octave has a pair of partials that
/// could meet; `curve` is then as it was. Plan time.
[[nodiscard]] Status piano_stretch(const PianoSpec& spec, const StretchRule& rule,
                                   StretchCurve& curve) noexcept;

/// Whether the engine can build all strings of this key, each with its own offset in the unison, at sample
/// rate fs [Hz]: each is taut, has a first partial for which the rate leaves room, and some mass left at its
/// end (the overview's two ends of how far a string can go). Plan time, a tenth of a millisecond for a wound
/// string.
[[nodiscard]] bool key_can_sound(const StringKeySpec& key, double fs) noexcept;

/// Tune every string of a piano: its keys' strings get their tensions and the keys their `substeps`, and a
/// key that has no pitch, or one that its strings cannot have, is left out (`present` false). A key that was
/// left out stays so: start from the piano's own spec, not from one that another scale has gone over.
/// `spec.fs`, its model and the keys' strings, unisons and detunes must be valid already. Plan time.
///
/// invalid_argument for a tuning with an invalid_field; for pitches farther from the strings than these
/// reach, unless keep_strings is set; for strings that give no curve though a stretch is asked for; and when
/// no key would be left. The piano is then as it was, and of `tuned` only the demand means something, where
/// the tuning itself was valid.
[[nodiscard]] Status tune_piano(PianoSpec& spec, const PianoTuning& tuning, TunedPiano& tuned) noexcept;

}  // namespace bdsm
