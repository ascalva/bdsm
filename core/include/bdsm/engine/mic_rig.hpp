#pragma once
// -- Engine / MicRig: where the microphones stand, and what a project keeps of them -------------------------
// OBJECT:    MicStand, one microphone as a player has set it up: its place, aim, kind and pattern, its
//            switches, and the outputs it goes to; MicRig, all of them, with the one choice that concerns
//            them together, how their travel times count; usual_rig(), what a new project has; the listed
//            spots, places to choose from, which are worked out for the piano that plays from four of its
//            measures (PianoPlan); and moved(), the same microphones on another piano.
// INVARIANT: plain values, compared field by field; every number is in the piano's frame and in SI units; the
//            usual rig stays what it is, since a project that says nothing of its microphones means it; a
//            listed place and its aim are whole centimeters.
// ENFORCED:  test: test_grand_microphones.cpp ("the usual rig", "the listed places of four pianos", "moved to
//            another piano").
// SEE:       ADR-0007 6 (what each microphone has, and which part of it is the host's and which the
//            project's); mic_placer.hpp (MicSetting: a place, and what stands there); mic_desk.hpp (levels
//            and pans, which are the host's); grand_microphones.hpp (who takes a rig).
//
// Two kinds of settings. Level, pan, trim and mute are parameters of the plug-in: a host shows, records and
// automates them, and they stand in the parameters' table (piano_params.hpp). What stands here is the rest.
// It belongs to the project, because a host could not say it well: a place is three numbers that only mean
// something together, and each of them asks for a new filter.
//
// Where its sound goes. The plug-in has five stereo outputs (ADR-0007 6). The first is the mix, in which a
// microphone has its level, pan, mute and solo. The other four are for a host that mixes by itself: each has
// the microphones that go there as they are before the mix, with their polarity, trim and travel time and
// nothing else, the left one of a pair on its left side and the right one on its right side; two on one side
// are added. Every microphone may go to every output. One that goes to none is as good as switched off.
//
// The piano's frame, in meters. Zero is the corner at the keyboard's bass end of the rectangle around the
// soundboard. The numbers are those of the piano's board, scaled to a Steinway B (ADR-0010 7).
//
//   x   along the strings, away from the keyboard          the board ends at 1.50
//   y   from the bass side to the treble side,             ... at 1.32; the lid opens there, and the
//       where the audience sits                                audience hears the piano from there
//   z   up from the board                                  strings at 0.08, the rim's top at 0.20, the floor
//                                                          at -0.78
//
// Another piano, other places. Half-way to the tail is not the same point on a concert grand as on a small
// one, and the first piano's plate even begins 45 cm before its hammers, while on a real board they strike at
// its front edge. So a listed place is a rule, and what it needs of a piano is its plan: how long and how
// wide the rectangle around the board is, where the hammers strike, and where the open side runs. The two
// grands that a player can choose from (PianoModel) have theirs below, by plan_of().
//
//        y ^                              audience: 2 m from the rim
//     wide |____
//          |    \                         open side: 25 cm outside the rim, half-way along the board
//     side |.....\______.....o
//          |            \__
//          | o             \              hammers: over the line where they strike
//          |        o       |             tail: half-way from there to the tail, over the bass strings
//        --+-+--------------+-----> x     under: below the middle; player: 90 cm before the hammers
//          strike           long
//
// The usual rig is ADR-0007's, on the piano's own board: a spaced pair of small omnis over the hammers,
// looking down, and another pair two meters away in the audience, looking at the middle of the board. All
// four are made as loud as the usual microphone one meter away; how much each pair has in the mix is its
// level, a parameter. All of them go to the mix, and each pair to an output of its own as well.
//
// When a player takes the other piano, the microphones come along (moved()): one at a listed place goes to
// the same place there, so the pair over the hammers is over the hammers again, and the audience's stays two
// meters from the rim. One that a hand has put elsewhere means a point in the room, and stays there.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/output/mic_placer.hpp"

namespace bdsm::engine {

/// How the travel times of the microphones count, a choice for all of them (ADR-0007 6).
enum class MicTravel : std::uint8_t {
  nearest_first,  ///< the nearest one that is on is heard at once, the others later by their true difference
  real,           ///< each as late as it is far
  aligned         ///< all together
};
inline constexpr int kMicTravels = 3;  ///< how many choices there are

/// The stereo outputs that a microphone may go to: the mix, 0, and four of the microphones' own (the
/// overview).
inline constexpr int kMicOutputs = 5;

/// One microphone, set up.
struct MicStand {
  output::MicSetting at;  ///< its place and aim, what stands there, and whether it is made as loud as usual
  bool on = true;         ///< off, it costs nothing and is not heard
  bool flipped = false;   ///< its polarity turned round
  bool solo = false;      ///< while any microphone in the mix has this on, only those are heard in it
  /// The outputs that it goes to.
  std::array<bool, kMicOutputs> to{true, false, false, false, false};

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

// ===========================================================================================================
// Places to choose from
// ===========================================================================================================

/// What the listed places need to know of a piano, in its frame [m] (the overview).
struct PianoPlan {
  double long_m = 0.0;    ///< the rectangle around the soundboard: along the strings
  double wide_m = 0.0;    ///< and across them
  double strike_m = 0.0;  ///< the x at which the hammers strike
  double side_m = 0.0;    ///< the y of the board's open side, half-way along it

  /// Whether nothing differs.
  friend constexpr bool operator==(const PianoPlan&, const PianoPlan&) noexcept = default;
};
/// The piano's own board, scaled to a Steinway B.
inline constexpr PianoPlan kSteinwayB{1.497, 1.323, 0.02, 0.871};
/// The concert grand's: its board is 60 cm longer and 12 cm wider.
inline constexpr PianoPlan kConcertGrand{2.094, 1.439, 0.02, 0.944};
/// The plan of a piano that a player can choose.
[[nodiscard]] constexpr const PianoPlan& plan_of(PianoModel model) noexcept {
  return model == PianoModel::grand_274 ? kConcertGrand : kSteinwayB;
}
/// The first piano's plate, which fills its rectangle: a test case now.
inline constexpr PianoPlan kPlate{2.10, 1.45, 0.45, 1.45};

/// The spots of ADR-0007 6, each with a left, a middle and a right place: the outer ones for a spaced pair,
/// the middle one for a microphone by itself.
enum class MicSpot : std::uint8_t {
  hammers,    ///< 20 cm over the strings, where the hammers strike, looking down
  tail,       ///< the same half-way to the tail, over the bass strings
  open_side,  ///< 25 cm outside the rim, 20 cm over its top, looking at the middle of the board
  audience,   ///< 2 m from the rim, 1.6 m over the floor, looking there too
  player,     ///< at the player's head, the outer ones at the ears, looking at the strings
  under       ///< 40 cm under the board, looking up
};
inline constexpr int kMicSpots = 6;  ///< how many there are

/// Where a microphone stands, and which way it looks.
struct MicPlace {
  output::Vec3 place;  ///< [m]
  output::Vec3 aim;    ///< of any length
};

namespace mic_rig_detail {
/// x in whole centimeters: the nearest double to a short decimal number, which a project can hold exactly.
/// So two files of one board, whose outlines differ by a hair, have the same listed places.
constexpr double in_cm(double x) noexcept {
  return static_cast<double>(static_cast<long long>(x * 100.0 + (x < 0.0 ? -0.5 : 0.5))) / 100.0;
}
/// All three.
constexpr output::Vec3 in_cm(output::Vec3 a) noexcept { return {in_cm(a.x), in_cm(a.y), in_cm(a.z)}; }
}  // namespace mic_rig_detail

/// Where a microphone stands at a spot of the piano with this plan, and which way it looks. `side`: -1 the
/// left place, 0 the middle one, 1 the right one. Left and right are the bass and the treble side over and
/// under the board and for the player, and the audience's own beside it. The distances are those of
/// ADR-0007's listening examples.
[[nodiscard]] constexpr MicPlace place_at(MicSpot spot, int side,
                                          const PianoPlan& plan = kSteinwayB) noexcept {
  using mic_rig_detail::in_cm;
  using output::Vec3;
  constexpr Vec3 kDown{0.0, 0.0, -1.0}, kUp{0.0, 0.0, 1.0}, kToTheStrings{1.0, 0.0, -0.30};
  const double s = side < 0 ? -1.0 : side > 0 ? 1.0 : 0.0;
  const Vec3 middle{0.5 * plan.long_m, 0.5 * plan.wide_m, 0.0};  // of the board
  const double bass = plan.wide_m / 3.0;  // so far from the bass side the long strings run
  const auto to_the_middle = [&](Vec3 place) { return MicPlace{in_cm(place), in_cm(middle - in_cm(place))}; };
  switch (spot) {
    case MicSpot::hammers:
      return {in_cm({plan.strike_m, 0.55 * plan.wide_m + 0.15 * s, 0.28}), kDown};
    case MicSpot::tail:
      return {in_cm({0.5 * (plan.strike_m + plan.long_m), bass + 0.20 * s, 0.28}), kDown};
    case MicSpot::open_side:
      return to_the_middle({middle.x + 0.20 * s, plan.side_m + 0.25, 0.40});
    case MicSpot::audience:
      return to_the_middle({middle.x - 0.15 + 0.20 * s, plan.wide_m + 2.0, 0.80});
    case MicSpot::player:
      return {in_cm({plan.strike_m - 0.90, middle.y + 0.09 * s, 0.45}), kToTheStrings};
    case MicSpot::under:
      break;
  }
  return {in_cm({middle.x, bass + 0.15 * s, -0.40}), kUp};
}

/// One of the listed places by its name.
struct MicListed {
  MicSpot spot = MicSpot::hammers;  ///< which spot
  int side = 0;                     ///< and which of its three: -1, 0 or 1, as place_at() takes them
};
/// Which of this piano's listed places `place` is; none of them: nothing.
[[nodiscard]] constexpr std::optional<MicListed> listed_at(output::Vec3 place,
                                                           const PianoPlan& plan) noexcept {
  for (int spot = 0; spot < kMicSpots; ++spot)
    for (const int side : {-1, 0, 1}) {
      const MicListed one{static_cast<MicSpot>(spot), side};
      if (place_at(one.spot, one.side, plan).place == place) return one;
    }
  return {};
}

/// What a new project has (the overview), on the piano with this plan: the Steinway B's, if nobody says.
[[nodiscard]] constexpr MicRig usual_rig(const PianoPlan& plan = kSteinwayB) noexcept {
  MicRig rig;
  const auto stand = [&](std::size_t m, MicSpot spot, int side) {
    const MicPlace there = place_at(spot, side, plan);
    rig.stand[m].at.place = there.place, rig.stand[m].at.aim = there.aim;
    rig.stand[m].at.kind = output::MicKind::small_omni;
  };
  stand(0, MicSpot::hammers, -1), stand(1, MicSpot::hammers, 1);
  stand(2, MicSpot::audience, -1), stand(3, MicSpot::audience, 1);
  for (std::size_t m = 0; m < rig.stand.size(); ++m) rig.stand[m].to[1 + m / 2] = true;
  return rig;
}

/// The microphones of a piano with the plan `from` on one with the plan `to` (the overview). One at a listed
/// place goes to that place there, and if it looks the way that the list has it, it does so there too; if a
/// hand has turned it, it keeps its aim. All others stay. So the way there and back changes nothing, unless a
/// hand has put one to the centimeter where only the other piano has a listed place.
[[nodiscard]] constexpr MicRig moved(MicRig rig, const PianoPlan& from, const PianoPlan& to) noexcept {
  for (MicStand& s : rig.stand) {
    const std::optional<MicListed> at = listed_at(s.at.place, from);
    if (!at) continue;
    const MicPlace here = place_at(at->spot, at->side, from), there = place_at(at->spot, at->side, to);
    s.at.place = there.place;
    if (s.at.aim == here.aim) s.at.aim = there.aim;
  }
  return rig;
}

}  // namespace bdsm::engine
