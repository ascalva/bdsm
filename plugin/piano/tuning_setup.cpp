// -- Plugin / TuningSetup: into a state and out of it, and onto the strings ---------------------------------
// OBJECT:    tuning_setup.hpp's functions.
// INVARIANT: that header's.
// ENFORCED:  test: as tuning_setup.hpp says.
// SEE:       tuning_setup.hpp (the form, and who says what); tools/bdsmtools/render/piano.py (_tune: the same
//            order of the steps for a scene).

#include "tuning_setup.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/control/scale_files.hpp"
#include "bdsm/engine/grand_piano.hpp"

#include "state.hpp"

namespace bdsm::plugin::piano {

namespace {

/// The temperaments' names in their order.
const std::array<std::string_view, kTemperaments>& temperament_names() {
  static const std::array<std::string_view, kTemperaments> kNames = [] {
    std::array<std::string_view, kTemperaments> names;
    for (std::size_t t = 0; t < names.size(); ++t) names[t] = to_string(static_cast<Temperament>(t));
    return names;
  }();
  return kNames;
}

/// A text as an object.
juce::var to_state(const TuningText& t) {
  const juce::DynamicObject::Ptr o = new juce::DynamicObject();
  o->setProperty("name", t.name);
  o->setProperty("text", t.text);
  return juce::var(o.get());
}
/// And back: one without a text is none, one without a name has `kind`'s.
void read(const juce::var& v, const char* kind, TuningText& to) {
  const juce::var text = v.getProperty("text", {}), name = v.getProperty("name", {});
  if (!text.isString() || text.toString().isEmpty()) return;
  to.text = text.toString();
  to.name = name.isString() && name.toString().isNotEmpty() ? name.toString() : juce::String(kind);
}
/// A number of the state's, kept in its range.
void read(const juce::var& v, double lowest, double highest, double& to) {
  if (is_number(v)) to = std::clamp(static_cast<double>(v), lowest, highest);
}

/// "partch.scl, line 5: ..."
std::string told(const TuningText& text, const TextFault& fault) {
  const std::string line = fault.line > 0 ? ", line " + std::to_string(fault.line) : "";
  return text.name.toStdString() + line + ": " + fault.what;
}

/// The pitches that a setup asks for, or why there are none.
std::string pitches_of(const TuningSetup& s, KeyPitches& pitches) {
  if (!s.scale.is_there() && !s.key_map.is_there()) {
    ReferenceTuning reference;
    reference.temperament = s.temperament, reference.tonic = s.tonic, reference.a4_hz = s.a4_hz;
    return key_pitches(reference, pitches) == Status::ok ? "" : "no such temperament";
  }
  const auto scale = std::make_unique<Scale>();  // 16 KB; as it is made: twelve equal steps
  if (s.scale.is_there())
    if (const TextFault f = read_scl(s.scale.text.toStdString(), *scale)) return told(s.scale, f);
  KeyMap map;
  if (s.key_map.is_there()) {
    if (const TextFault f = read_kbm(s.key_map.text.toStdString(), map)) return told(s.key_map, f);
  } else {
    map.middle = 60 + s.tonic;
    map.reference_key = 69, map.reference_hz = s.a4_hz;
  }
  if (key_pitches(*scale, map, pitches) != Status::ok) return "the scale and the map give no pitches";
  if (!s.key_map.is_there()) pitches.fixed_hz = s.a4_hz;  // the stretch leaves the A4 that one sets alone
  return {};
}

/// A few keys by their names, or how many they are.
std::string named(const std::vector<int>& notes) {
  if (notes.size() > 4) return std::to_string(notes.size()) + " keys";
  std::string names;
  for (const int note : notes) names += (names.empty() ? "" : ", ") + key_name(note);
  return names;
}

/// Why the strings refuse a tuning.
std::string why_not(const PianoTuning& tuning, const TunedPiano& tuned) {
  const StringDemand& d = tuned.demand;
  if (d.strings_stay() || tuning.keep_strings) return "no key would have a pitch that its strings can have";
  return key_name(d.farthest_key) + " would lie " + std::to_string(std::lround(std::fabs(d.farthest_cents))) +
         " cents " + (d.farthest_cents < 0.0 ? "below" : "above") +
         " the pitch that its strings are made for; they reach " +
         std::to_string(std::lround(kStringReachCents));
}

/// What a player should know of a tuning that they have got.
std::string note_on(const PianoTuning& tuning, const TunedPiano& tuned) {
  std::vector<int> none, beyond, taut;
  double most = 0.0;
  for (int k = 0; k < PianoSpec::kKeys; ++k) {
    const int note = PianoSpec::kLowestNote + k;
    if (std::isnan(tuned.hz[k])) (std::isnan(tuning.pitches.hz[note]) ? none : beyond).push_back(note);
    if (tuned.strength_share[k] <= kStrengthWarning || std::isnan(tuned.strength_share[k])) continue;
    taut.push_back(note);
    most = std::max(most, tuned.strength_share[k]);
  }
  std::string note;
  const auto add = [&note](const char* what, const std::vector<int>& notes, const std::string& more = {}) {
    if (!notes.empty()) note += (note.empty() ? "" : ". ") + std::string(what) + named(notes) + more;
  };
  add("Without a pitch, and silent: ", none);
  add("Farther than any string can be pulled or let go, and silent: ", beyond);
  add("Real strings would soon break at ", taut,
      ": up to " + std::to_string(std::lround(100.0 * most)) + " % of what the wire bears");
  return note;
}

}  // namespace

/// MIDI's note 12 is C0.
std::string key_name(int note) {
  return std::string(kTonicNames[static_cast<std::size_t>(note % 12)]) + std::to_string(note / 12 - 1);
}

/// Every value is written, those that nobody asks for too, so that a project says what it means; but a text
/// only where there is one.
juce::var to_state(const TuningSetup& s) {
  const juce::DynamicObject::Ptr o = new juce::DynamicObject();
  o->setProperty("a4_hz", s.a4_hz);
  o->setProperty("temperament", to_string(s.temperament));
  o->setProperty("tonic", to_juce(kTonicNames[static_cast<std::size_t>(s.tonic)]));
  o->setProperty("stretch", s.stretch);
  if (s.scale.is_there()) o->setProperty("scale", to_state(s.scale));
  if (s.key_map.is_there()) o->setProperty("key_map", to_state(s.key_map));
  o->setProperty("keep_strings", s.keep_strings);
  return juce::var(o.get());
}

/// From a new project's setup on, whatever can be read in its place.
TuningSetup tuning_from_state(const juce::var& state) {
  TuningSetup s;
  if (state.getDynamicObject() == nullptr) return s;
  read(state.getProperty("a4_hz", {}), ReferenceTuning::kLowestA4Hz, ReferenceTuning::kHighestA4Hz, s.a4_hz);
  bdsm::plugin::read(state.getProperty("temperament", {}), temperament_names(), s.temperament);
  bdsm::plugin::read(state.getProperty("tonic", {}), kTonicNames, s.tonic);
  read(state.getProperty("stretch", {}), 0.0, PianoTuning::kMaxStretch, s.stretch);
  read(state.getProperty("scale", {}), "a scale", s.scale);
  read(state.getProperty("key_map", {}), "a map of the keys", s.key_map);
  bdsm::plugin::read(state.getProperty("keep_strings", {}), s.keep_strings);
  return s;
}

/// The strings are tuned on a description of the piano that nobody plays.
Tuned tuned_as(const TuningSetup& setup, double fs, PianoModel model) {
  Tuned is;
  if (setup.is_the_tables()) return is;
  PianoTuning tuning;
  is.fault = pitches_of(setup, tuning.pitches);
  if (!is.fault.empty()) return is;
  tuning.stretch = setup.stretch, tuning.keep_strings = setup.keep_strings;
  const auto spec = std::make_unique<PianoSpec>(engine::GrandPiano::spec_of(model)(fs));  // 70 KB
  TunedPiano tuned;
  if (tune_piano(*spec, tuning, tuned) != Status::ok) {
    is.fault = why_not(tuning, tuned);
    return is;
  }
  for (int k = 0; k < PianoSpec::kKeys; ++k)
    is.cents[static_cast<std::size_t>(k)] =
        1200.0 * std::log2(tuned.hz[k] / midi_note_hz(PianoSpec::kLowestNote + k));
  is.note = note_on(tuning, tuned);
  is.tuning = tuning;
  return is;
}

/// A mark at the beginning that says UTF-8 is none of the text's own. A text ends at a zero, as it would in
/// the state.
std::string read_file(const juce::File& file, TuningText& to) {
  const std::string name = file.getFileName().toStdString();
  if (file.getSize() > static_cast<juce::int64>(kMaxScaleText)) return name + " is too long for a scale";
  juce::MemoryBlock bytes;
  if (!file.loadFileAsData(bytes)) return name + " cannot be read";
  const char* from = bytes.begin();
  auto size = static_cast<int>(bytes.getSize());
  if (size >= 3 && juce::CharPointer_UTF8::isByteOrderMark(from)) from += 3, size -= 3;
  std::string utf8(from, static_cast<std::size_t>(size));
  if (!juce::CharPointer_UTF8::isValidString(from, size)) {
    utf8.clear();
    for (int i = 0; i < size; ++i) {
      const auto c = static_cast<std::uint8_t>(from[i]);  // Latin-1: the character's own number
      if (c >= 0x80) utf8 += static_cast<char>(0xC0 | (c >> 6));
      utf8 += static_cast<char>(c >= 0x80 ? 0x80 | (c & 0x3F) : c);
    }
  }
  juce::String text = juce::String::fromUTF8(utf8.c_str());
  if (text.isEmpty()) return name + " is empty";
  to.name = file.getFileName(), to.text = std::move(text);
  return {};
}

}  // namespace bdsm::plugin::piano
