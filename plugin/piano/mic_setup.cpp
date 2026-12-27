// -- Plugin / MicSetup: into a state and out of it ----------------------------------------------------------
// OBJECT:    to_state and from_state (mic_setup.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as mic_setup.hpp says.
// SEE:       mic_setup.hpp (the form); state.hpp.

#include "mic_setup.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>

#include "state.hpp"

namespace bdsm::plugin::piano {

namespace {

using engine::MicRig;
using engine::MicStand;
using output::Vec3;

/// Three numbers as JSON has them.
juce::var numbers(const Vec3& v) { return juce::Array<juce::var>{v.x, v.y, v.z}; }

/// Whether `v` is a number that is one.
bool is_number(const juce::var& v) {
  return (v.isDouble() || v.isInt() || v.isInt64()) && std::isfinite(static_cast<double>(v));
}

/// Three numbers into `to`, if that is what `v` is.
void read(const juce::var& v, Vec3& to) {
  const juce::Array<juce::var>* const a = v.getArray();
  if (a == nullptr || a->size() != 3 || !std::all_of(a->begin(), a->end(), is_number)) return;
  to = {static_cast<double>((*a)[0]), static_cast<double>((*a)[1]), static_cast<double>((*a)[2])};
}
/// A switch, likewise.
void read(const juce::var& v, bool& to) {
  if (v.isBool()) to = static_cast<bool>(v);
}
/// One of a list of names, as its place in the list.
template <class Enum>
void read(const juce::var& v, std::span<const std::string_view> names, Enum& to) {
  if (!v.isString()) return;
  const std::string name = v.toString().toStdString();
  const auto it = std::find(names.begin(), names.end(), name);
  if (it != names.end()) to = static_cast<Enum>(it - names.begin());
}

/// The outputs that are named in a list, and no others, if `v` is a list. A name that nobody knows is passed
/// over.
void read(const juce::var& v, std::array<bool, engine::kMicOutputs>& to) {
  const juce::Array<juce::var>* const names = v.getArray();
  if (names == nullptr) return;
  to.fill(false);
  for (const juce::var& name : *names) {
    std::size_t out = to.size();
    read(name, kMicOutputNames, out);
    if (out < to.size()) to[out] = true;
  }
}

/// One microphone.
juce::var to_state(const MicStand& s) {
  const juce::DynamicObject::Ptr o = new juce::DynamicObject();
  o->setProperty("place_m", numbers(s.at.place));
  o->setProperty("aim", numbers(s.at.aim));
  o->setProperty("kind", to_juce(kMicKindNames[static_cast<std::size_t>(s.at.kind)]));
  o->setProperty("pressure", s.at.pressure);
  o->setProperty("even", s.at.even);
  o->setProperty("on", s.on);
  o->setProperty("flipped", s.flipped);
  o->setProperty("solo", s.solo);
  juce::Array<juce::var> outputs;
  for (std::size_t i = 0; i < s.to.size(); ++i)
    if (s.to[i]) outputs.add(to_juce(kMicOutputNames[i]));
  o->setProperty("outputs", outputs);
  return juce::var(o.get());
}

/// What `v` says of one microphone, over what stands in `s`.
void read(const juce::var& v, MicStand& s) {
  if (v.getDynamicObject() == nullptr) return;
  read(v.getProperty("place_m", {}), s.at.place);
  Vec3 aim{0.0, 0.0, 0.0};
  read(v.getProperty("aim", {}), aim);
  if (length(aim) > 0.0) s.at.aim = aim;
  read(v.getProperty("kind", {}), kMicKindNames, s.at.kind);
  if (const juce::var p = v.getProperty("pressure", {}); is_number(p))
    s.at.pressure = std::clamp(static_cast<double>(p), 0.0, 1.0);
  read(v.getProperty("even", {}), s.at.even);
  read(v.getProperty("on", {}), s.on);
  read(v.getProperty("flipped", {}), s.flipped);
  read(v.getProperty("solo", {}), s.solo);
  read(v.getProperty("outputs", {}), s.to);
}

}  // namespace

/// Every value is written, the usual ones too, so that a project says what it means.
juce::var to_state(const MicSetup& setup) {
  const juce::DynamicObject::Ptr o = new juce::DynamicObject();
  o->setProperty("travel", to_juce(kMicTravelNames[static_cast<std::size_t>(setup.rig.travel)]));
  juce::Array<juce::var> linked;
  for (const bool pair : setup.linked) linked.add(pair);
  o->setProperty("linked", linked);
  for (std::size_t m = 0; m < kMicNames.size(); ++m)
    o->setProperty(juce::Identifier(to_juce(kMicNames[m])), to_state(setup.rig.stand[m]));
  return juce::var(o.get());
}

/// From the usual setup on, whatever can be read in its place.
MicSetup from_state(const juce::var& state) {
  MicSetup setup;
  if (state.getDynamicObject() == nullptr) return setup;
  read(state.getProperty("travel", {}), kMicTravelNames, setup.rig.travel);
  if (const juce::Array<juce::var>* const a = state.getProperty("linked", {}).getArray(); a != nullptr)
    for (std::size_t p = 0; p < setup.linked.size() && static_cast<int>(p) < a->size(); ++p)
      read((*a)[static_cast<int>(p)], setup.linked[p]);
  for (std::size_t m = 0; m < kMicNames.size(); ++m)
    read(state.getProperty(juce::Identifier(to_juce(kMicNames[m])), {}), setup.rig.stand[m]);
  return setup;
}

}  // namespace bdsm::plugin::piano
