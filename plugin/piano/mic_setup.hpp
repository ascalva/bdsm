#pragma once
// -- Plugin / MicSetup: what a project keeps of its microphones ---------------------------------------------
// OBJECT:    MicSetup, the four microphones as a project has them: where they stand and what they are
//            (engine::MicRig), at which piano that is, and which pairs move together; the same at another
//            piano (at()); and its form in the saved state, there and back (to_state, from_state).
// INVARIANT: a setup that is saved and loaded is the same: numbers of up to 15 decimal places, as a window
//            gives them and the usual setup has them, bit for bit (JUCE writes no more places); a state
//            without microphones, or with a part that cannot be read, gives the usual ones for that part, and
//            never a number that is none; the names in the state keep their meaning once released.
// ENFORCED:  test: test_plugin_mics.cpp ("... in a project"), test_plugin_second.cpp (at the other piano).
// SEE:       mic_rig.hpp (the rig, why it is no matter of the host's, and how it moves to another piano);
//            state.hpp (the state around it); ADR-0007 6 (what each microphone has).
//
// In the state, beside "params":
//
//   "microphones": {
//     "piano": "211 cm",                    at which piano they stand so: or "274 cm"
//     "travel": "nearest first",            or "real", "aligned"
//     "linked": [true, true],               whether a hand has both of a pair at once: a, b
//     "a1": {"place_m": [0.02, 0.58, 0.28], in the piano's frame (mic_rig.hpp)
//            "aim": [0.0, 0.0, -1.0],       the way it points, of any length but zero
//            "kind": "small omni",          or another of kMicKindNames
//            "pressure": 1.0,               for the kind "ideal": 1 an omni, 0.5 a cardioid, 0 a figure-8
//            "even": true,                  made as loud as a microphone one meter away
//            "on": true, "flipped": false, "solo": false,
//            "outputs": ["main", "3-4"]},   where it goes, by kMicOutputNames; none: []
//     "a2": ..., "b1": ..., "b2": ...}
//
// Level, pan, trim and mute are parameters, and stand in "params" with the others. A project from before
// there were outputs says nothing of them, and has the usual ones: everything in the mix, and each pair on an
// output of its own. One from before there was a second piano means the grand of 211 cm.
//
// Two pianos. A place over the hammers is another one on a longer board. So a setup says at which piano it
// stands, and whoever shows it or plays with it asks for it at() the piano that plays. The project keeps its
// own as a hand has left it: a player who tries the other piano and comes back finds everything as it was,
// and a project whose piano cannot be had on this machine loses nothing.

#include <array>
#include <cstddef>
#include <string_view>

#include <juce_core/juce_core.h>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/output/mic_builder.hpp"

namespace bdsm::plugin::piano {

/// The kinds of microphones as people call them, in MicKind's order.
inline constexpr std::array<std::string_view, output::kMicKinds> kMicKindNames{
    "ideal",          "small omni",     "wide cardioid", "small cardioid", "large omni",
    "large cardioid", "large figure-8", "ribbon",        "moving coil"};
/// The ways to count the travel times, in MicTravel's order.
inline constexpr std::array<std::string_view, engine::kMicTravels> kMicTravelNames{"nearest first", "real",
                                                                                   "aligned"};
/// The microphones, as the state and the parameters' IDs call them.
inline constexpr std::array<std::string_view, engine::MicRig::kMics> kMicNames{"a1", "a2", "b1", "b2"};
/// And as the window does, on the microphones themselves: the pair's letter, then left or right.
inline constexpr std::array<const char*, engine::MicRig::kMics> kMicSigns{"AL", "AR", "BL", "BR"};
/// The pianos as the state calls them, in PianoModel's order: by their length.
inline constexpr std::array<std::string_view, kPianoModels> kPianoNames{"211 cm", "274 cm"};
/// The outputs that a microphone may go to, in MicStand::to's order: the mix, then the channels of the others
/// as a host counts them.
inline constexpr std::array<std::string_view, engine::kMicOutputs> kMicOutputNames{"main", "3-4", "5-6",
                                                                                   "7-8", "9-10"};

/// The microphones of a project.
struct MicSetup {
  engine::MicRig rig = engine::usual_rig();  ///< where they stand, and what they are
  PianoModel piano = PianoModel::grand_211;  ///< at this piano
  /// The pairs whose two microphones move, turn and change their kind together (ADR-0007 6).
  std::array<bool, engine::MicRig::kMics / 2> linked{true, true};

  /// The same microphones at that piano: those at listed places are at its own (engine::moved).
  [[nodiscard]] constexpr MicSetup at(PianoModel other) const noexcept {
    MicSetup there = *this;
    if (other != piano) there.rig = engine::moved(rig, engine::plan_of(piano), engine::plan_of(other));
    there.piano = other;
    return there;
  }
  /// Microphone `mic` is linked with its partner, mic ^ 1.
  [[nodiscard]] constexpr bool is_linked(int mic) const noexcept {
    return linked[static_cast<std::size_t>(mic / 2)];
  }
  /// Microphone `mic`.
  [[nodiscard]] constexpr engine::MicStand& stand(int mic) noexcept {
    return rig.stand[static_cast<std::size_t>(mic)];
  }
  /// The same, to read.
  [[nodiscard]] constexpr const engine::MicStand& stand(int mic) const noexcept {
    return rig.stand[static_cast<std::size_t>(mic)];
  }
  /// f(stand, m) for microphone `mic`, and for its partner if they are linked.
  template <class F>
  constexpr void both(int mic, F&& f) {
    f(stand(mic), mic);
    if (is_linked(mic)) f(stand(mic ^ 1), mic ^ 1);
  }

  /// Whether nothing differs.
  friend constexpr bool operator==(const MicSetup&, const MicSetup&) noexcept = default;
};

/// `setup` as an object for a state's "microphones".
[[nodiscard]] juce::var to_state(const MicSetup& setup);
/// The setup in such an object: what is missing or cannot be read is as usual. Never fails.
[[nodiscard]] MicSetup from_state(const juce::var& state);

}  // namespace bdsm::plugin::piano
