#pragma once
// -- Assemblies / LoopSources: a piano's strings and hammers, as the closed loop takes them -----------------
// OBJECT:    what lies between a piano's description (piano_spec.hpp) with its table of strings
//            (piano_strings.hpp) and the strings that play on the full soundboard (loop_strings.hpp): for
//            each key of the piano its prepared strings, the strength of its damper and its hammer.
// INVARIANT: they are the engine's: each string is built by configure_piano_string from its row of the
//            table, at the rate of its key's small steps, and each hammer has the engine's law, mass,
//            gaps and direction. So a piano on the full board and one that goes sample by sample differ
//            in nothing but how they are solved. The keys come from the bass on, without those that the
//            piano does not have.
// ENFORCED:  test: test_full_piano.cpp ("the engine's piano ..."), where both play the same music on the
//            same board; "it falls asleep ..." for silent_energy().
// SEE:       piano.hpp, build_string(), build_hammer() and add_contacts() (the same steps for the
//            engine's clusters); piano_sleep.hpp (the proof behind silent_energy()); loop_key.hpp (what
//            the fields of a hammer mean); full_piano.hpp (who uses this).
//
// The hammer in the loop's words. The engine sees a felt between a hammer and a string by its
// compression: how far the hammer's face has gone into where the string would be. It starts at -(catch
// distance) - (gap) for a hammer that rests: below 0 the felt is open, and strings that stand a little
// higher than the others are met later by their gap. If the string moves by x in the direction in which
// the hammer flies, the compression shrinks by x. That direction has a part up and a part across
// (board_frame.hpp, hammer_push), and with their signs turned these are the shares that a string's two
// directions have in the closing of the felt.
//
// When such a piano is silent. piano_sleep.hpp shows that a board whose modes and strings hold the energy
// E cannot make more pressure at a microphone than a sqrt(E), and how a comes from the numbers by which
// the microphone hears the modes. It holds for a board in blocks as it is, and its spring is heard like
// one more mode under each row; only that these modes share what they hold, as far as the rows' springs
// hang together, and that takes the solution of a set of equations. A piano that is put to rest is at
// most this quiet from then on; what it would have sounded like is, too; so the two are never more than 2
// a sqrt(E) apart. silent_energy() turns that round: how much may the piano hold, if nobody is to hear
// that it stops? On the Steinway B's computed board a is 5.5e3 Pa/sqrt(J), and -110 dB below full scale
// allows 8e-18 J. After a loud chord over the whole keyboard the piano is there some 12 s after the last
// key was let go (its undamped top strings take the longest), and every factor of ten less takes it
// another 1.2 s.
//
// The strings along themselves. If the piano is to have them (`along`), its strings hold the bridge in their
// own direction, too, as they do in every grand, loud or soft (resonators/string_along.hpp). Up to B2 each
// string does so by itself, for there each may be played so hard that it is lengthened by its own swing,
// and pulls along itself (ADR-0009). Above, the strings of a key are one, on the row of the middle one: the
// Steinway B has 114 of them so instead of 236. Their partials along go to kAlongTopHz: so far the points
// on the bridges tell the strings' ends apart in this direction.
//
// Their stretch. If the piano is to have it as well (`metal`), each string up to kMetalToNote is given the
// numbers of its own stretch: how hard its steel resists it, E A - T0, its tension and its length. In the
// bass it makes the metal of the tone. At the top it makes a hard blow begin too sharp: C7 by 12 cents after
// 15 ms and by 9 after 30, at 6 m/s. Whether a string is so loud that it matters is found while the piano
// plays (loud_key.hpp).
//
// Plan time only. A piano's strings take some 10 MB here, which nobody needs once LoopStrings is built.
//
// Not here: the case that a hammer falls back on (case_ahead.hpp); how fast it is thrown (the control
// layer).

#include <array>
#include <cstddef>
#include <span>

#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/loop_key.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/string_along.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/loop_table.hpp"

namespace bdsm {

/// The strings and hammers of a piano for LoopStrings (the overview). It owns no memory: the arena must
/// stay as long as somebody reads keys(). Plan time, one thread.
class LoopSources {
 public:
  static constexpr int kKeys = PianoSpec::kKeys;  ///< 88
  /// The highest key each of whose strings is a string along itself, B2. Above it a key's strings are one.
  static constexpr int kEachToNote = 47;
  static constexpr double kAlongTopHz = 9000.0;  ///< the strings' partials along lie below [Hz]
  static constexpr int kMetalToNote = 108;       ///< the highest key whose strings can be stretched: all

  /// Nothing until init().
  LoopSources() noexcept = default;
  /// Not copyable: a copy would be a second view of the same storage.
  LoopSources(const LoopSources&) = delete;
  LoopSources& operator=(const LoopSources&) = delete;

  /// Whether a board is one for this piano: made for its sample rate, and with as many strings on every
  /// key as the piano has there.
  [[nodiscard]] static bool fits(const PianoSpec& piano, const LoopTable& board) noexcept;
  /// The energy [J] at which this piano on that board may be put to rest (FullPianoPlan::silent_j):
  /// however it would have moved, its microphones hear a difference of `piano`'s sleep_bound_dbfs at the
  /// most, at its mic_gain_per_pa. `louder`: by what factor somebody hears more than those, because a
  /// microphone stands closer or a fader is up. 0, so never, for a board without microphones and for a
  /// factor that is none.
  [[nodiscard]] static double silent_energy(const PianoSpec& piano, const LoopTable& board,
                                            double louder = 1.0) noexcept;

  /// Arena bytes that init() takes (exactly) for a piano that it does not refuse.
  [[nodiscard]] static std::size_t required_bytes(const PianoSpec& piano, const PianoStringTable& table,
                                                  bool along = false) noexcept;
  /// Builds every string of `piano` from `table`, with `along` the strings along themselves from their
  /// physics, and with `metal` the numbers of their stretch (the overview). invalid_argument for a piano
  /// that invalid_field() names something in, for one without keys, for a string whose row is none, and for
  /// `metal` without `along`; what configure_piano_string or configure_string_along says of a string that
  /// cannot be built; out_of_memory. After each there are no keys.
  Status init(Arena& arena, const PianoSpec& piano, const PianoStringTable& table, bool along = false,
              bool metal = false) noexcept;

  /// The keys that the piano has, from the bass on; none before init().
  [[nodiscard]] std::span<const LoopKeySource> keys() const noexcept { return keys_; }
  /// Which key of the keyboard keys()[i] is, 0 (A0) to 87.
  [[nodiscard]] int key(int i) const noexcept { return key_[static_cast<std::size_t>(i)]; }

 private:
  /// A string's directions: up and down, and across.
  static constexpr int kAxes = PianoStringTable::kPolarizations;

  /// Key k's hammer.
  static LoopHammerSource hammer_of(const PianoSpec& piano, int k) noexcept;
  /// How many strings key k has along themselves: all of its own, or one for all of them.
  static int alongs(const StringKeySpec& key, int k) noexcept;
  /// The n-th of them, and on which string's row it is.
  static StringAlong along_of(const StringKeySpec& key, int k, int n, int& row) noexcept;

  std::span<const LoopKeySource> keys_;  ///< keys()
  std::array<int, kKeys> key_{};         ///< key()
};

}  // namespace bdsm
