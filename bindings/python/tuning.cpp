// -- Bindings / Tuning: scales, temperaments, key pitches and the stretch, for the tools --------------------
// OBJECT:    the functions of bdsm/control/tuning.hpp, bdsm/control/scale_files.hpp and
//            bdsm/assemblies/piano_tuning.hpp in the module bdsmcore, with arrays of numpy where the core has
//            arrays, None where it has a mark for "none", and names where it has enumerators.
// INVARIANT: only translation; what the core refuses becomes a ValueError that names the line of a text or
//            the field of a value.
// ENFORCED:  test: test_tuning.py, test_piano_tuning.py.
// SEE:       the three headers (what everything means); bdsmcore.cpp (the module).

#include "bdsm/control/tuning.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include "bdsm/assemblies/piano_tuning.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/scale_files.hpp"

namespace py = pybind11;

namespace {

using Array = py::array_t<double, py::array::c_style | py::array::forcecast>;

/// A core array as a numpy array of its own.
template <class T, std::size_t N>
py::array_t<T> to_numpy(const T (&values)[N]) {
  return py::array_t<T>(static_cast<py::ssize_t>(N), values);
}

/// What the readers say of a text, as an exception.
void refuse(const char* kind, const bdsm::TextFault& fault) {
  throw std::invalid_argument(std::string(kind) + ", line " + std::to_string(fault.line) + ": " + fault.what);
}

/// A field that is out of its range, as an exception.
void refuse(const char* kind, const char* field) {
  throw std::invalid_argument(std::string(kind) + "." + field + " is out of range");
}

/// The temperament of a name (to_string's).
bdsm::Temperament temperament_of(const std::string& name) {
  for (int t = 0; t < bdsm::kTemperaments; ++t)
    if (name == bdsm::to_string(static_cast<bdsm::Temperament>(t))) return static_cast<bdsm::Temperament>(t);
  throw std::invalid_argument("no temperament is called \"" + name + "\"");
}

/// A scale from its steps in cents.
bdsm::Scale scale_of(const std::vector<double>& cents) {
  bdsm::Scale scale;
  if (cents.empty() || cents.size() > bdsm::Scale::kMaxSteps) refuse("Scale", "steps");
  scale.steps = static_cast<int>(cents.size());
  std::copy(cents.begin(), cents.end(), std::begin(scale.cents));
  if (const char* field = bdsm::invalid_field(scale)) refuse("Scale", field);
  return scale;
}

/// A map's pattern as a list, None for a key that plays nothing.
std::vector<std::optional<int>> pattern_of(const bdsm::KeyMap& map) {
  std::vector<std::optional<int>> pattern;
  for (int i = 0; i < map.size; ++i)
    pattern.push_back(map.entry[i] == bdsm::KeyMap::kSilent ? std::nullopt
                                                            : std::optional<int>(map.entry[i]));
  return pattern;
}

/// ... and back; its length is the map's size.
void set_pattern(bdsm::KeyMap& map, const std::vector<std::optional<int>>& pattern) {
  if (pattern.size() > bdsm::KeyMap::kMaxSize) refuse("KeyMap", "size");
  map.size = static_cast<int>(pattern.size());
  for (std::size_t i = 0; i < pattern.size(); ++i) map.entry[i] = pattern[i].value_or(bdsm::KeyMap::kSilent);
}

/// Which partials are to meet: a pair for each octave, or None for all as they are heard.
bdsm::StretchRule rule_of(const std::optional<std::vector<int>>& pairs) {
  using bdsm::StretchRule;
  if (pairs && pairs->size() != StretchRule::kOctaves)
    throw std::invalid_argument("need a pair of partials for each of the 76 octaves");
  StretchRule rule;
  for (int i = 0; pairs && i < StretchRule::kOctaves; ++i) {
    const int pair = (*pairs)[static_cast<std::size_t>(i)];
    if (pair < 0 || pair > StretchRule::kLargestPair) throw std::invalid_argument("a pair must be 0 to 4");
    rule.pair[i] = static_cast<std::uint8_t>(pair);
  }
  return rule;
}

/// How far a tuning lies from the strings, as Python sees it.
py::dict demand_dict(const bdsm::StringDemand& demand) {
  py::dict d;
  d["farthest_key"] = demand.farthest_key;
  d["farthest_cents"] = demand.farthest_cents;
  d["strings_stay"] = demand.strings_stay();
  py::list beyond;
  for (int key = 0; key < bdsm::KeyPitches::kKeys; ++key)
    if (demand.beyond.test(key)) beyond.append(key);
  d["beyond"] = beyond;
  return d;
}

/// tune_piano, with what came of it as a dict.
py::dict tune(bdsm::PianoSpec& spec, const bdsm::KeyPitches& pitches, double stretch,
              const std::optional<std::vector<int>>& pairs,
              const std::optional<std::vector<double>>& key_cents, bool keep_strings) {
  bdsm::PianoTuning tuning;
  tuning.pitches = pitches;
  tuning.stretch = stretch;
  tuning.rule = rule_of(pairs);
  tuning.keep_strings = keep_strings;
  if (key_cents) {
    if (key_cents->size() != bdsm::PianoSpec::kKeys)
      throw std::invalid_argument("need an offset for each of the 88 keys");
    std::copy(key_cents->begin(), key_cents->end(), std::begin(tuning.key_cents));
  }
  if (const char* field = bdsm::invalid_field(tuning)) refuse("PianoTuning", field);
  bdsm::TunedPiano tuned;
  if (bdsm::tune_piano(spec, tuning, tuned) != bdsm::Status::ok) {
    // The commonest reason, and the one that a flag overrules.
    if (const bdsm::StringDemand& demand = tuned.demand; !demand.strings_stay() && !keep_strings)
      throw std::invalid_argument("key " + std::to_string(demand.farthest_key) + " would lie " +
                                  std::to_string(std::lround(std::fabs(demand.farthest_cents))) +
                                  (demand.farthest_cents < 0.0 ? " cents below" : " cents above") +
                                  " the pitch that its strings are made for, and they reach " +
                                  std::to_string(std::lround(bdsm::kStringReachCents)) +
                                  " (keep_strings pulls them there all the same)");
    throw std::invalid_argument(
        "these strings cannot be tuned: no key would have a pitch, or no octave a stretch");
  }
  py::dict d;
  d["hz"] = to_numpy(tuned.hz);
  d["strength_share"] = to_numpy(tuned.strength_share);
  d["stretch"] = tuned.curve;
  d["demand"] = demand_dict(tuned.demand);
  return d;
}

/// The stretch of a piano from its strings' partials.
bdsm::StretchCurve stretch_of(const Array& cents, const std::vector<int>& partials,
                              const std::optional<std::vector<int>>& pairs) {
  using bdsm::PartialTable;
  if (cents.ndim() != 2 || cents.shape(0) != PartialTable::kKeys ||
      cents.shape(1) != PartialTable::kPartials || partials.size() != PartialTable::kKeys)
    throw std::invalid_argument("need the cents of 10 partials of 88 strings, and how many each string has");
  PartialTable strings;
  for (int i = 0; i < PartialTable::kKeys; ++i) {
    for (int n = 0; n < PartialTable::kPartials; ++n) strings.cents[i][n] = cents.at(i, n);
    strings.partials[i] = partials[static_cast<std::size_t>(i)];
  }
  const bdsm::StretchRule rule = rule_of(pairs);
  bdsm::StretchCurve curve;
  if (bdsm::solve_stretch(strings, rule, curve) != bdsm::Status::ok)
    throw std::invalid_argument("these partials say nothing about how far to stretch");
  return curve;
}

}  // namespace

/// Adds the tunings to the module.
void bind_tuning(py::module_& m) {
  // -- Scala's texts ----------------------------------------------------------------------------------------
  py::class_<bdsm::KeyMap>(
      m, "KeyMap",
      "Which degree of a scale each key plays (Scala's .kbm). As made: every key the next\n"
      "degree, the first note on middle C")
      .def(py::init<>())
      .def_readwrite("first", &bdsm::KeyMap::first)
      .def_readwrite("last", &bdsm::KeyMap::last)
      .def_readwrite("middle", &bdsm::KeyMap::middle)
      .def_readwrite("reference_key", &bdsm::KeyMap::reference_key)
      .def_readwrite("reference_hz", &bdsm::KeyMap::reference_hz)
      .def_readwrite("octave_degrees", &bdsm::KeyMap::octave_degrees)
      .def_property("pattern", &pattern_of, &set_pattern);
  m.def(
      "read_scl",
      [](const py::bytes& text) {
        bdsm::Scale scale;
        if (const bdsm::TextFault fault = bdsm::read_scl(std::string_view(text), scale))
          refuse("scale", fault);
        return py::array_t<double>(scale.steps, scale.cents);
      },
      py::arg("text"),
      "The steps of a scale in cents, the last its period, from the bytes of a .scl file.\n"
      "ValueError with the line and the reason for a text that is damaged");
  m.def(
      "read_kbm",
      [](const py::bytes& text) {
        bdsm::KeyMap map;
        if (const bdsm::TextFault fault = bdsm::read_kbm(std::string_view(text), map)) refuse("map", fault);
        return map;
      },
      py::arg("text"), "The KeyMap in the bytes of a .kbm file. ValueError as from read_scl");

  // -- Temperaments and pitches -----------------------------------------------------------------------------
  m.def(
      "temperament_names",
      [] {
        std::vector<std::string> names;
        for (int t = 0; t < bdsm::kTemperaments; ++t)
          names.emplace_back(bdsm::to_string(static_cast<bdsm::Temperament>(t)));
        return names;
      },
      "The temperaments that need no file");
  m.def(
      "temperament_cents",
      [](const std::string& name) {
        double cents[12];
        bdsm::temperament_cents(temperament_of(name), cents);
        return to_numpy(cents);
      },
      py::arg("name"), "The twelve notes of a temperament on C, in cents above C");
  py::class_<bdsm::KeyPitches>(m, "KeyPitches", "What a tuning means for MIDI's 128 keys, before any stretch")
      .def(py::init<>())
      .def_property(
          "hz", [](const bdsm::KeyPitches& p) { return to_numpy(p.hz); },
          [](bdsm::KeyPitches& p, const std::vector<double>& hz) {
            if (hz.size() != bdsm::KeyPitches::kKeys) throw std::invalid_argument("need 128 pitches");
            for (const double f : hz)
              if (!(std::isnan(f) || (std::isfinite(f) && f > 0.0))) refuse("KeyPitches", "hz");
            std::copy(hz.begin(), hz.end(), std::begin(p.hz));
          },
          "Each key's pitch [Hz]; NaN: the key has none")
      .def_readwrite("fixed_hz", &bdsm::KeyPitches::fixed_hz, "The pitch that a stretch leaves alone [Hz]");
  m.def(
      "temperament_pitches",
      [](const std::string& name, int tonic, double a4_hz) {
        const bdsm::ReferenceTuning tuning{temperament_of(name), tonic, a4_hz};
        if (const char* field = bdsm::invalid_field(tuning)) refuse("ReferenceTuning", field);
        bdsm::KeyPitches pitches;
        (void)bdsm::key_pitches(tuning, pitches);  // it was looked at
        return pitches;
      },
      py::arg("name") = "equal", py::arg("tonic") = 0, py::arg("a4_hz") = 440.0,
      "The pitches of a temperament on a tonic (0 for C ... 11 for B) with A4 on a reference");
  m.def(
      "scale_pitches",
      [](const std::vector<double>& cents, const bdsm::KeyMap& map) {
        const bdsm::Scale scale = scale_of(cents);
        if (const char* field = bdsm::invalid_field(map)) refuse("KeyMap", field);
        bdsm::KeyPitches pitches;
        (void)bdsm::key_pitches(scale, map, pitches);  // both were looked at
        return pitches;
      },
      py::arg("cents"), py::arg("key_map") = bdsm::KeyMap{},
      "The pitches of a scale (its steps in cents, the last its period) on a keyboard");

  // -- The stretch ------------------------------------------------------------------------------------------
  py::class_<bdsm::StretchCurve>(m, "StretchCurve", "By how many cents a piano is tuned above its scale")
      .def(py::init<>())
      .def_property_readonly(
          "cents", [](const bdsm::StretchCurve& c) { return to_numpy(c.cents); },
          "At the pitches of A0 to C8 in equal temperament, A4 at 440 Hz")
      .def("at", &bdsm::StretchCurve::at, py::arg("hz"), "At any pitch above 0 [Hz]");
  m.def(
      "solve_stretch", &stretch_of, py::arg("cents"), py::arg("partials"), py::arg("pairs") = py::none(),
      "The curve that makes the partials of octaves meet: cents (88, 10) says how sharp partial n of each\n"
      "string is ([:, n - 1]), partials (88,) how many of them it has; pairs (76,) is 0 for the pairs that\n"
      "are heard or 1 to 4 for 2:1, 4:2, 6:3 or 8:4 alone, for the octave on each key");
  m.def(
      "stretched_hz",
      [](const bdsm::KeyPitches& pitches, const bdsm::StretchCurve& curve, double amount) {
        double hz[bdsm::KeyPitches::kKeys];
        for (int key = 0; key < bdsm::KeyPitches::kKeys; ++key)
          hz[key] = bdsm::stretched_hz(pitches, key, curve, amount);
        return to_numpy(hz);
      },
      py::arg("pitches"), py::arg("curve"), py::arg("amount") = 1.0,
      "The 128 pitches with the stretch on them [Hz]; amount 0 is none, 1 the curve as it is");
  m.def(
      "string_demand",
      [](const bdsm::KeyPitches& pitches) { return demand_dict(bdsm::string_demand(pitches)); },
      py::arg("pitches"),
      "How far these pitches lie from those that the piano's strings were made for, whether the strings can\n"
      "stay, and which keys lie beyond the strings there are");

  // -- A whole piano ----------------------------------------------------------------------------------------
  m.attr("STRENGTH_WARNING") = bdsm::kStrengthWarning;
  m.def(
      "tune_piano", &tune, py::arg("spec"), py::arg("pitches"), py::kw_only(), py::arg("stretch") = 1.0,
      py::arg("pairs") = py::none(), py::arg("key_cents") = py::none(), py::arg("keep_strings") = false,
      "Bring every string of a PianoSpec to its pitch, in place: the pitches with `stretch` times the curve\n"
      "of its own strings on them and key_cents (88,) on top. A key that has no pitch is left out. Returns "
      "a\n"
      "dict: hz (88,), NaN for a key left out; strength_share (88,), the share of its wire's strength that "
      "a\n"
      "string bears; stretch, the StretchCurve; demand, string_demand's. ValueError for a tuning that these\n"
      "strings do not reach, unless keep_strings is set; the spec is then as it was");
}
