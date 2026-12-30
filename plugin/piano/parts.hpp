#pragma once
// -- Plugin / Parts: the six parts of the piano that the window shows one at a time -------------------------
// OBJECT:    Part, and kParts: what each is called, its number, its sign and one sentence about it.
// INVARIANT: one entry for each part, in the order in which they stand in the window.
// ENFORCED:  static: the array's size.
// SEE:       piano_editor.hpp (the row of them); stage.hpp (their figures); column.hpp (their controls).

#include <array>
#include <cstdint>

#include "signs.hpp"

namespace bdsm::plugin::piano {

/// A part of the piano.
enum class Part : std::uint8_t { strings, hammers, dampers, board, mics, tuning };
inline constexpr int kPartCount = 6;  ///< how many there are

/// What the window says of a part.
struct PartWords {
  const char* name;      ///< what it is called
  const char* number;    ///< its number, in Roman numerals
  Sign sign;             ///< its sign
  const char* sentence;  ///< what one sees, and what a hand can do
};
/// All of them.
inline constexpr std::array<PartWords, kPartCount> kParts{{
    {"strings", "XVI", Sign::strings, "every string at its true length. touch one, or run across them all"},
    {"hammers", "XIX", Sign::hammers,
     "each key\xe2\x80\x99s push on its string, in milliseconds; the eye is what the felt keeps for itself"},
    {"dampers", "XVIII", Sign::dampers,
     "how long each key rings once you let go. drag across the moon: that is the pedal"},
    {"soundboard", "XXI", Sign::board,
     "touch it and it ripples. the ring\xe2\x80\x99s other materials are still to come"},
    {"microphones", "XX", Sign::mics, "drag a microphone; shift lifts it. drag the dark to turn"},
    {"tuning", "XVII", Sign::tuning,
     "an octave as a circle, the fifths as its lines: a pure one is still, the others beat. drag a note"},
}};
/// This part's.
[[nodiscard]] constexpr const PartWords& words_of(Part part) noexcept {
  return kParts[static_cast<std::size_t>(part)];
}

}  // namespace bdsm::plugin::piano
