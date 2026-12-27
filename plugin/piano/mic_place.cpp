// -- Plugin / MicPlace: measures, words, and the way of a hand ----------------------------------------------
// OBJECT:    mic_place.hpp's functions.
// INVARIANT: that header's.
// ENFORCED:  test: as mic_place.hpp says.
// SEE:       mic_place.hpp (what the three measures are).

#include "mic_place.hpp"

#include <cmath>

#include "piano_lines.hpp"

namespace bdsm::plugin::piano {

using output::Vec3;

/// The case's side is the rim's thickness outside of the board's.
Vec3 measured(Vec3 place, const engine::PianoPlan& plan) noexcept {
  return {place.x - plan.strike_m, place.y + PianoLines::kRim, place.z};
}
/// The same, the other way.
Vec3 placed(Vec3 measures, const engine::PianoPlan& plan) noexcept {
  return {measures.x + plan.strike_m, measures.y - PianoLines::kRim, measures.z};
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

/// The nearest allowed place has any number of digits: a micrometer is enough of them.
Vec3 settled(Vec3 place, const Allowed& allowed) {
  const Vec3 wish = rounded(place, 1000.0), there = allowed(wish);
  return there == wish ? wish : rounded(there, 1.0e6);
}

/// The partner goes the way that the first one has gone in the end, not the one that the hand had in mind.
MicSetup moved_to(const MicSetup& from, int mic, Vec3 place, const Allowed& allowed) {
  MicSetup to = from;
  const Vec3 is = settled(place, allowed), way = is - from.stand(mic).at.place;
  to.both(mic, [&](engine::MicStand& s, int m) {
    s.at.place = m == mic ? is : settled(s.at.place + way, allowed);
  });
  return to;
}

}  // namespace bdsm::plugin::piano
