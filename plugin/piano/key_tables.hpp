#pragma once
// -- Plugin / Key tables: numbers for every key, and for every partial of every key -------------------------
// OBJECT:    the tables that the sheet of the strings passes around, A0 first: where the keys stand, how far
//            each is from equal temperament, and a number for every partial of every key; partial_pitches(),
//            how high a piano's partials lie; key_energies(), what each key's strings hold in all; and
//            LevelScale, which turns energies into brightness.
// INVARIANT: a partial that a string doesn't have is 0 in every table; the loudest partial of a picture never
//            stands above 0 dB; between two pictures the scale falls by no more than kFallDb a second.
// ENFORCED:  test: test_plugin_strings.cpp ("... where the partials lie", "... the scale of the levels").
// SEE:       partial_map.hpp, partial_bars.hpp, pitch_chart.hpp, mic_view.hpp (who draws them);
//            string_modes.hpp (where a string's partials lie, and why they are not in the ratio of whole
//            numbers).
//
// How bright. The energy of a partial, or of a key's strings, may be a billionth of another one's, so what
// one sees goes by decibels:
//
//   level = 10 log10(E / E0),   E0 the energy of the loudest one now
//
//   0 dB is as bright as it gets, and at -60 dB there is nothing to see. When a chord is let go, the loudest
//   of what is left is a soft one. If it became bright at once, the eye would miss that anything has ended.
//   So E0 rises at once and falls slowly. And it never falls below kLeastJ, a string's energy that nobody
//   could hear: a piano that has died away grows dark.

#include <array>

#include "bdsm/assemblies/piano_spec.hpp"

namespace bdsm::plugin::piano {

inline constexpr int kKeys = PianoSpec::kKeys;  ///< A0 to C8
inline constexpr int kPartials = 96;            ///< as many as a string has at most (max_modes)
inline constexpr int kKeyA4 = 48;               ///< the one that a tuning fork gives

/// Where the middle of each key lies from the left edge [px].
using KeyMiddles = std::array<float, kKeys>;
/// How far each key is from equal temperament with its A4 at 440 Hz [cent]; NaN: it doesn't play.
using KeyCents = std::array<double, kKeys>;
/// A number for each key: what its strings hold in all [J], or how bright that is.
using KeyLevels = std::array<float, kKeys>;
/// A number for each partial of each key, the lowest partial first.
using PartialTable = std::array<std::array<float, kPartials>, kKeys>;

/// How high the partials of this piano's keys lie, in the tuning that it has [Hz]: of each key's first
/// string, as if the soundboard held still.
[[nodiscard]] PartialTable partial_pitches(const PianoSpec& piano);
/// The table of a piano in equal temperament, with every key so many cents from it. (A string that is pulled
/// harder bends more easily for its pull, which moves its high partials by a few cents besides: less than a
/// picture can show.)
[[nodiscard]] PartialTable retuned(const PartialTable& equal, const KeyCents& cents);

/// What each key's strings hold in all [J], from what each partial of them does.
[[nodiscard]] KeyLevels key_energies(const PartialTable& energies);

/// What is how bright (the overview).
class LevelScale {
 public:
  static constexpr float kDepthDb = 60.0F;  ///< from the brightest down to nothing [dB]
  static constexpr float kFallDb = 12.0F;   ///< by so much E0 falls in a second at most [dB]
  static constexpr float kLeastJ = 1e-9F;   ///< the least E0 [J]

  /// The next picture, `after_s` seconds after the last one, is of these energies [J].
  void follow(const PartialTable& energies, float after_s);
  /// Likewise, for one with a number for each key.
  void follow(const KeyLevels& energies, float after_s);
  /// What 0 dB stands for now [J].
  [[nodiscard]] float zero_db_j() const noexcept { return zero_; }
  /// The level of this energy [dB], at most 0; far below -kDepthDb for none.
  [[nodiscard]] float db(float energy_j) const;
  /// Its share of the way from nothing to see (0) to the brightest (1).
  [[nodiscard]] float brightness(float energy_j) const;

 private:
  /// The next picture's loudest one has this [J].
  void rise_or_fall(float loudest, float after_s);

  float zero_ = kLeastJ;  ///< E0 [J]
};

}  // namespace bdsm::plugin::piano
