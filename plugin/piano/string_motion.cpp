// -- Plugin / StringMotion: from energies to swings ---------------------------------------------------------
// OBJECT:    StringMotion (string_motion.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as string_motion.hpp says.
// SEE:       string_motion.hpp (the picture's time, and how far a string swings).

#include "string_motion.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace bdsm::plugin::piano {

namespace {

constexpr float kFast = 9.0F;     ///< turns a second that thirty pictures can't show any more,
constexpr float kFair = 6.0F;     ///< and up to which they show them in full
constexpr float kRiseS = 0.020F;  ///< a swing grows within about this time [s],
constexpr float kFallS = 0.060F;  ///< and gets smaller within this one: the engine speaks 15 times a second
constexpr float kFlash = 2.2F;    ///< so fast a stroke's light goes out [1/s]
constexpr float kLeast = 2e-4F;   ///< a smaller swing is none

}  // namespace

/// A key without a pitch doesn't play. From kFair to kFast a partial fades, so that turning the A4 doesn't
/// make one vanish at once.
void StringMotion::tune(const PartialTable& hz) {
  for (std::size_t k = 0; k < keys_.size(); ++k) {
    const float first = hz[k][0];
    const float v = first > 0.0F ? 0.34F * std::pow(first / 27.5F, 0.34F) : 0.0F;
    for (std::size_t n = 0; n < keys_[k].turns.size(); ++n) {
      const float p = static_cast<float>(n + 1), s = first > 0.0F ? hz[k][n] / (p * first) : 0.0F;
      const float turns = p * v * std::sqrt(std::max(0.0F, 1.0F + 60.0F * (s * s - 1.0F)));
      keys_[k].turns[n] = hz[k][n] > 0.0F && turns < kFast ? turns : 0.0F;
    }
  }
}

/// A partial of the energy E swings as far as sqrt(E) / p, since the higher ones need less way for the same
/// energy. All of a key's together are drawn a little larger the more it holds; those too fast for a picture
/// fade out.
void StringMotion::hear(const PartialTable& energies) {
  for (std::size_t k = 0; k < keys_.size(); ++k) {
    Key& key = keys_[k];
    float all = 0.0F, squares = 0.0F;
    for (const float e : energies[k]) all += std::max(0.0F, e);
    for (std::size_t n = 0; n < key.wanted.size(); ++n) {
      const float p = static_cast<float>(n + 1), share = std::sqrt(std::max(0.0F, energies[k][n])) / p;
      key.wanted[n] = share, squares += share * share;
    }
    key.energy = all;
    const float loud = 1.3F * std::pow(all / 0.018F, 0.4F);
    const float per = squares > 0.0F ? loud / std::sqrt(squares) : 0.0F;
    for (std::size_t n = 0; n < key.wanted.size(); ++n) {
      const float fade = std::clamp((kFast - key.turns[n]) / (kFast - kFair), 0.0F, 1.0F);
      key.wanted[n] *= key.turns[n] > 0.0F ? per * fade : 0.0F;
    }
    key.loud = loud;
  }
}

/// A hammer finds a string at rest, or one that it all but brings to rest: every partial starts from the
/// middle, upward.
void StringMotion::strike(int key, float speed_mps) {
  Key& it = keys_[at(key)];
  it.flash = 1.0F, it.speed = speed_mps;
  it.phase.fill(0.0F);
  moves_ = true;
}

/// The end of a string pulls at its bridge by its slope there, which for a wave of p half waves is p times
/// its swing, up or down by turns.
void StringMotion::step(float dt_s) {
  const float rise = 1.0F - std::exp(-dt_s / kRiseS), fall = 1.0F - std::exp(-dt_s / kFallS);
  const float out = std::exp(-dt_s * kFlash);
  moves_ = false;
  for (Key& key : keys_) {
    key.flash = key.flash > 0.01F ? key.flash * out : 0.0F;
    key.pull = 0.0F;
    bool any = key.flash > 0.0F;
    for (std::size_t n = 0; n < key.size.size(); ++n) {
      float& size = key.size[n];
      size += (key.wanted[n] - size) * (key.wanted[n] > size ? rise : fall);
      if (size < kLeast) {
        size = key.swing[n] = 0.0F;
        continue;
      }
      key.phase[n] = std::fmod(key.phase[n] + key.turns[n] * dt_s, 1.0F);
      key.swing[n] = size * std::sin(2.0F * std::numbers::pi_v<float> * key.phase[n]);
      key.pull += (n % 2 == 0 ? -1.0F : 1.0F) * static_cast<float>(n + 1) * key.swing[n];
      any = true;
    }
    moves_ = moves_ || any;
  }
}

/// The pitches stay.
void StringMotion::rest() {
  for (Key& key : keys_) {
    const Partials turns = key.turns;
    key = {};
    key.turns = turns;
  }
  moves_ = false;
}

}  // namespace bdsm::plugin::piano
