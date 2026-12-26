#pragma once
// -- Engine / MicRig: where the microphones stand, and what a project keeps of them -------------------------
// OBJECT:    MicStand, one microphone as a player has set it up: its place, aim, kind and pattern, and its
//            switches; MicRig, all of them, with the one choice that concerns them together, how their travel
//            times count; and usual_rig(), what a new project has.
// INVARIANT: plain values, compared field by field; every number is in the piano's frame and in SI units; the
//            usual rig stays what it is, since a project that says nothing of its microphones means it.
// ENFORCED:  test: test_grand_microphones.cpp ("the usual rig").
// SEE:       ADR-0007 6 (what each microphone has, and which part of it is the host's and which the
//            project's); mic_placer.hpp (MicSetting: a place, and what stands there); mic_desk.hpp (levels
//            and pans, which are the host's); grand_microphones.hpp (who takes a rig).
//
// Two kinds of settings. Level, pan, trim and mute are parameters of the plug-in: a host shows, records and
// automates them, and they stand in the parameters' table (piano_params.hpp). What stands here is the rest.
// It belongs to the project, because a host could not say it well: a place is three numbers that only mean
// something together, and each of them asks for a new filter.
//
// The piano's frame, in meters. The corner of the soundboard at the keyboard's bass end is zero.
//
//   x   along the strings, away from the keyboard          the board ends at 2.10
//   y   from the bass side to the treble side,             ... at 1.45; the lid opens there, and the
//       where the audience sits                                audience hears the piano from there
//   z   up from the board                                  strings at 0.08, the rim's top at 0.20, the floor
//                                                          at -0.78
//
// The usual rig is ADR-0007's: a spaced pair of small omnis over the hammers, looking down, and another pair
// two meters away in the audience, looking at the middle of the board. All four are made as loud as the usual
// microphone one meter away; how much each pair has in the mix is its level, a parameter.

#include <array>
#include <cstdint>

#include "bdsm/output/mic_placer.hpp"

namespace bdsm::engine {

/// How the travel times of the microphones count, a choice for all of them (ADR-0007 6).
enum class MicTravel : std::uint8_t {
  nearest_first,  ///< the nearest one that is on is heard at once, the others later by their true difference
  real,           ///< each as late as it is far
  aligned         ///< all together
};
inline constexpr int kMicTravels = 3;  ///< how many choices there are

/// One microphone, set up.
struct MicStand {
  output::MicSetting at;  ///< its place and aim, what stands there, and whether it is made as loud as usual
  bool on = true;         ///< off, it costs nothing and is not heard
  bool flipped = false;   ///< its polarity turned round
  bool solo = false;      ///< while any microphone has this on, only those are heard

  /// Whether nothing differs.
  friend constexpr bool operator==(const MicStand&, const MicStand&) noexcept = default;
};

/// All microphones, set up: two pairs, 0 and 1, then 2 and 3.
struct MicRig {
  static constexpr int kMics = 4;               ///< microphones that M3 has
  std::array<MicStand, kMics> stand{};          ///< each of them
  MicTravel travel = MicTravel::nearest_first;  ///< how their travel times count

  /// Whether nothing differs.
  friend constexpr bool operator==(const MicRig&, const MicRig&) noexcept = default;
};

/// What a new project has (the overview): places in meters, as ADR-0007's listening examples had them.
[[nodiscard]] constexpr MicRig usual_rig() noexcept {
  constexpr output::Vec3 kDown{0.0, 0.0, -1.0};
  constexpr output::Vec3 kMiddle{1.05, 0.725, 0.0};  // of the board
  const auto stand = [](output::Vec3 place, output::Vec3 aim) {
    MicStand s;
    s.at.place = place, s.at.aim = aim, s.at.kind = output::MicKind::small_omni;
    return s;
  };
  const auto to_the_middle = [](output::Vec3 from) {
    return output::Vec3{kMiddle.x - from.x, kMiddle.y - from.y, kMiddle.z - from.z};
  };
  constexpr output::Vec3 kFarLeft{0.70, 3.45, 0.80}, kFarRight{1.10, 3.45, 0.80};
  MicRig rig;
  rig.stand[0] = stand({0.45, 0.65, 0.28}, kDown);  // over the hammers, 20 cm over the strings, 30 cm apart
  rig.stand[1] = stand({0.45, 0.95, 0.28}, kDown);
  rig.stand[2] = stand(kFarLeft, to_the_middle(kFarLeft));  // 2 m from the rim, 1.6 m over the floor
  rig.stand[3] = stand(kFarRight, to_the_middle(kFarRight));
  return rig;
}

}  // namespace bdsm::engine
