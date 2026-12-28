#pragma once
// -- Assemblies / Bridge pull: how far beside its strings' pitch a key sounds, and a piano tuned for it -----
// OBJECT:    bridge_pull, by how many cents the soundboard pulls each key of a piano away from the pitch that
//            its strings have by themselves; tune_on_board, which sets the strings so far to the other side
//            that the key sounds where it should; pitch_weight, how much a partial counts for a key's pitch.
// INVARIANT: only tensions change, and all strings of a key by the same number of cents, so that a unison
//            stays the one it was. A bridge that does not move changes nothing. What is refused leaves the
//            piano as it was.
// ENFORCED:  test: test_bridge_pull.cpp (one mode under a key against the formula worked out by hand; the
//            pull of the strings as they are left is what was taken out; what is refused).
// SEE:       ADR-0013 2.2 (the formula), 2.3 (what counts as a key's pitch) and 4.3 (why the bare board says
//            enough); piano_tuning.hpp (which gives the strings their pitches before); live_board.hpp and
//            full_board.hpp (the boards); mode_design.hpp (a mode's answer as it is stepped).
//
// One end of a string stands on the bridge, and the bridge gives way a little. Where the board answers like a
// spring, the bridge moves with the string's push, the string is in effect longer, and the key sounds flat.
// Where it answers like a mass, the bridge moves against the push, and the key sounds sharp. Which of the two
// happens depends on whether the board has its next strong mode above the string's pitch or below, so the
// pulls follow no pattern from key to key.
//
// tune_piano sets every string as if its ends were held. A tuner does not work so: they turn the pin until
// what they hear is right. This file does that last step, for a piano that stands on a computed board.
//
//   partial n of a key with N strings that swing together lies beside its place by
//
//     pull_n = -(1200 / ln 2) N k_n  Im Y(w_n) / w_n    [cent]
//
//   k_n       how hard the string pushes the bridge, for the size of its swing: (T + K n^2) / L for a plain
//             string with the tension T, the bending term K and the length L. For any string it is
//             (M_n w_n)^2 / (2 m_n), from its partial's mass m_n and its hold on the bridge M_n
//             (StringPartial)
//   Y         the board's mobility up and down at the key's strings, with no string on it: velocity per
//             force. Im Y / w is how far it gives way in step with a push of 1 N, [m/N]; negative where the
//             board answers like a mass
//   N         every string feels the bridge move under all of them
//
// The partials of a key are thus pulled by different amounts, and no tension puts all of them right. The
// key's pull is their mean, each partial weighted by what it says to the ear about the pitch (pitch_weight).
//
// The pull is that of the strings as they are left, not as they were found: a few cents further on the board
// answers a little otherwise. So tune_on_board looks again at the strings that it has moved, kRounds times.
//
// A string that a scale has already taken to the end of its reach may not follow: one with hardly any tension
// left goes no lower, and one that is pulled up by three octaves goes no higher (piano_tuning.hpp). Its key
// then stays as its strings are tuned, a few cents beside, rather than not to sound at all.
//
// The formula is a first order, for a bridge that moves little beside the string. Where the partial of a key
// lies on a strong mode of the board, the two share their motion and there is no single frequency; the
// formula is then off by some cents, in partial 1 of a few bass keys mostly, which hardly count for the
// pitch. The unison is taken as it swings at first, all strings together; when that has gone into the board
// the rest sounds at the strings' own pitch (ADR-0013 2.3).
//
// How well it does, heard: every key of the default piano struck alone on the board of the Steinway B, at
// 440 Hz, and its partials measured over the first second (27 December 2026). Tuned by its strings a key lies
// 0.44 cent beside its pitch in the median and at most 3.5, in the highest octave, where all are flat; on
// this board 0.16 and at most 0.9.
//
// Plan time: about a tenth of a second for 88 keys on the live board of the Steinway B, all of it sums over
// the board's 2,000 modes: one for each of up to ten partials of a key, 1 + kRounds times.
//
// Not here: the simplified board, whose piano stays tuned by its strings; other keys' strings, which stand on
// the same bridge and are damped (ADR-0013 4.3: a table with them on it comes out no better).

#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"

namespace bdsm {

/// What a board does to the pitches of a piano's keys.
struct BridgePull {
  static constexpr int kKeys = PianoSpec::kKeys;  ///< A0 to C8
  /// The partials that can count for a key's pitch: the first ones, below a frequency [Hz] (ADR-0013 2.3).
  static constexpr int kPartials = 10;
  static constexpr double kHighestHz = 6000.0;  ///< ... the first partial counts wherever it lies
  /// How often tune_on_board looks at the strings again after it has moved them.
  static constexpr int kRounds = 3;
  /// No key is moved farther than this [cent]. No soundboard pulls so far; a file with other numbers might.
  static constexpr double kMostCents = 50.0;

  /// How far beside its strings' own pitch each key sounds [cent], A0 first: below 0 it is flat. 0 for a key
  /// that is left out, and from tune_on_board for one that it had to leave as it was.
  double cents[kKeys] = {};
};

/// How much partial n at freq_hz [Hz] counts for the pitch of a key, beside other partials (ADR-0013 2.3):
/// most near 600 Hz, less for a high n, and not at all where a hammer at one eighth of the string cannot
/// drive it.
[[nodiscard]] double pitch_weight(int n, double freq_hz) noexcept;

/// By how much the board pulls each key of this piano, with its strings at the tensions that they have.
/// not_ready for a board that is not; invalid_argument for one at another sample rate, for a key with more
/// strings than it has places there, and for strings that have no pitch; out_of_memory. `pull` is then as it
/// was. Works in the live board's own room (LiveBoard::speeds_of_end): one thread at a time.
[[nodiscard]] Status bridge_pull(const PianoSpec& spec, const LiveBoard& board, BridgePull& pull) noexcept;
/// The same on a full board.
[[nodiscard]] Status bridge_pull(const PianoSpec& spec, const FullBoard& board, BridgePull& pull) noexcept;

/// Set the strings of every key so that the key sounds on this board at the pitch that its strings have now
/// by themselves; `pull` says what was taken out. Once, after tune_piano or on a piano as it was described:
/// a second time would take it out again. A key whose strings cannot follow stays as it was, with a pull of
/// 0. Refuses what bridge_pull does.
[[nodiscard]] Status tune_on_board(PianoSpec& spec, const LiveBoard& board, BridgePull& pull) noexcept;
/// The same on a full board.
[[nodiscard]] Status tune_on_board(PianoSpec& spec, const FullBoard& board, BridgePull& pull) noexcept;

}  // namespace bdsm
