#pragma once
// -- Plugin / Signs: the window's small drawings, one for each part and each material -----------------------
// OBJECT:    Sign, what there is a sign for; kMaterials, the twelve that a soundboard could be made of;
//            draw_sign(), one of them on the window or in a figure; and glow_sign(), one seen as through
//            smoked glass.
// INVARIANT: every sign is made of lines alone and lies in a square of 24 by 24, so all of them have one
//            weight at one size.
// ENFORCED:  test: test_plugin_figures.cpp ("signs: ...").
// SEE:       canvas.hpp (the figures' picture); piano_figure.hpp (the ring that the materials stand on).
//
// Five metals have had a sign for some two thousand years: gold, silver, copper, iron and lead, each by the
// planet it was given to. Iron's stands here for steel. The others are drawn in the same hand from what the
// thing is: a tree and a leaf for the two woods, six carbon atoms in their ring, an hourglass for glass. The
// six parts of the window have theirs from what they do: a string that swings, a hammer under its string, a
// damper on top of one, a grand from above, a cardioid, and the circle of an octave with a chord in it.

#include <array>
#include <cstdint>

#include <juce_graphics/juce_graphics.h>

#include "canvas.hpp"

namespace bdsm::plugin::piano {

/// What there is a sign for: the window's six parts, and then the materials in the order of their ring.
enum class Sign : std::uint8_t {
  strings,   ///< a string, swinging
  hammers,   ///< a hammer under a string
  dampers,   ///< a damper on one
  board,     ///< a grand from above
  mics,      ///< a cardioid
  tuning,    ///< an octave and a chord
  spruce,    ///< what a soundboard is made of
  maple,     ///< what a bridge is
  carbon,    ///< fibers in resin
  glass,     ///< -
  aluminum,  ///< -
  titanium,  ///< -
  steel,     ///< iron's sign
  copper,    ///< its own old one
  bronze,    ///< copper's, with a second line for the tin
  silver,    ///< its own old one
  gold,      ///< likewise
  lead       ///< likewise
};
inline constexpr int kSigns = 18;      ///< how many there are
inline constexpr int kMaterials = 12;  ///< and how many of them are materials
inline constexpr int kSpruce = 0;      ///< the one that both pianos have
/// What the materials are called, in the ring's order.
inline constexpr std::array<const char*, kMaterials> kMaterialNames{
    "spruce", "maple",  "carbon", "glass",  "aluminum", "titanium",
    "steel",  "copper", "bronze", "silver", "gold",     "lead"};
/// Material `i`'s sign.
[[nodiscard]] constexpr Sign sign_of(int i) noexcept {
  return static_cast<Sign>(static_cast<int>(Sign::spruce) + i);
}

/// The sign as large as `size` around `middle`, with lines of this width [px].
void draw_sign(juce::Graphics& g, Sign sign, juce::Point<float> middle, float size, juce::Colour color,
               float wide = 1.25F);
/// The same in a figure.
void draw_sign(Canvas& on, Sign sign, Spot middle, float size, Stroke how);
/// Only what of it lies within this circle.
void draw_sign(Canvas& on, Sign sign, Spot middle, float size, Stroke how, Spot circle, float radius);
/// The same as soft light, each line `reach` to either side.
void glow_sign(Canvas& on, Sign sign, Spot middle, float size, float tone, float reach);

}  // namespace bdsm::plugin::piano
