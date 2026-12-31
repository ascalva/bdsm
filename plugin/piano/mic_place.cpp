// -- Plugin / MicPlace: measures, words, and the way of a hand ----------------------------------------------
// OBJECT:    mic_place.hpp's functions.
// INVARIANT: that header's.
// ENFORCED:  test: as mic_place.hpp says.
// SEE:       mic_place.hpp (what the three measures are).

#include "mic_place.hpp"

#include <algorithm>
#include <cmath>

#include "bdsm/output/mic_builder.hpp"

#include "grand_shape.hpp"

namespace bdsm::plugin::piano {

using output::Vec3;

/// The case's side is the rim's thickness outside of the board's.
Vec3 measured(Vec3 place, const engine::PianoPlan& plan) noexcept {
  return {place.x - plan.strike_m, place.y + kRimM, place.z};
}
/// The same, the other way.
Vec3 placed(Vec3 measures, const engine::PianoPlan& plan) noexcept {
  return {measures.x + plan.strike_m, measures.y - kRimM, measures.z};
}

/// With a minus sign, not a hyphen.
juce::String mm_text(double meters) {
  const int mm = juce::roundToInt(1000.0 * meters);
  return (mm < 0 ? juce::String::fromUTF8("\xe2\x88\x92") : juce::String()) + juce::String(std::abs(mm));
}

/// A sign, digits with at most one point or comma among them, and a unit or none. Anything else is no length:
/// "12-3" could mean two things.
std::optional<double> meters_of(const juce::String& text) {
  juce::String t = text.trim().toLowerCase().replaceCharacter(0x2212, '-').replaceCharacter(',', '.');
  double unit = 0.001;
  if (t.endsWith("mm"))
    t = t.dropLastCharacters(2);
  else if (t.endsWith("cm"))
    t = t.dropLastCharacters(2), unit = 0.01;
  else if (t.endsWith("m"))
    t = t.dropLastCharacters(1), unit = 1.0;
  t = t.trim();
  const bool minus = t.startsWithChar('-');
  if (minus || t.startsWithChar('+')) t = t.substring(1).trimStart();
  if (t.length() > 12 || !t.containsOnly("0123456789.") || !t.containsAnyOf("0123456789")) return {};
  if (t.indexOfChar('.') != t.lastIndexOfChar('.')) return {};
  return (minus ? -unit : unit) * t.getDoubleValue();
}

/// By std::round.
Vec3 rounded(Vec3 a, double steps) noexcept {
  const auto one = [steps](double x) { return std::round(x * steps) / steps; };
  return {one(a.x), one(a.y), one(a.z)};
}

namespace {

constexpr double kMillimeters = 1.0e3, kMicrometers = 1.0e6;  ///< how fine a place is: steps in a meter

/// The nearest allowed place has any number of digits: a micrometer is enough of them.
Vec3 settled_by(Vec3 place, double steps, const Allowed& allowed) {
  const Vec3 wish = rounded(place, steps), there = allowed(wish);
  return there == wish ? wish : rounded(there, kMicrometers);
}

}  // namespace

/// The floor is a number in the air's file, 78 cm under the board, and no microphone comes nearer to it than
/// 8 cm. Without that file it is this, a little lower.
Vec3 within(Vec3 place, const engine::PianoPlan& plan) noexcept {
  constexpr double kFar = output::MicBuilder::kFar, kHigh = output::MicBuilder::kHigh, kLow = -0.9;
  return {std::clamp(place.x, -kFar, plan.long_m + kFar), std::clamp(place.y, -kFar, plan.wide_m + kFar),
          std::clamp(place.z, kLow, kHigh)};
}

/// What a hand sets is a whole number of millimeters.
Vec3 settled(Vec3 place, const Allowed& allowed) { return settled_by(place, kMillimeters, allowed); }

/// The partner goes the way that the first one has gone in the end, not the one that the hand had in mind. If
/// that one lies at the edge of where it may be, and so between two millimeters, the partner may too: both
/// then lie on the same height over the board.
MicSetup moved_to(const MicSetup& from, int mic, Vec3 place, const Allowed& allowed) {
  MicSetup to = from;
  const Vec3 is = settled(place, allowed), way = is - from.stand(mic).at.place;
  const double steps = is == rounded(is, kMillimeters) ? kMillimeters : kMicrometers;
  to.both(mic, [&](engine::MicStand& s, int m) {
    s.at.place = m == mic ? is : settled_by(s.at.place + way, steps, allowed);
  });
  return to;
}

}  // namespace bdsm::plugin::piano
