#pragma once
// -- Plugin / TuningSetup: what a project keeps of its tuning -----------------------------------------------
// OBJECT:    TuningSetup, how a project's piano is tuned: the pitch of its A4, a temperament and the key that
//            it is on, how much of the strings' own stretch it has, and a scale or a map of the keys of the
//            player's own (TuningText); its form in the saved state, there and back (to_state,
//            tuning_from_state); what it means for the piano's strings, or why they cannot have it (Tuned,
//            tuned_as); and a file read into it (read_file).
// INVARIANT: a new project's setup is the piano as it always was, with the tensions of its tables; a setup
//            that is saved and loaded is the same; a state without a tuning, or with a part that cannot be
//            read, gives a new project's for that part; a text of the player's is kept as it was read, also
//            where it is no scale, and its path is kept nowhere; the names in the state keep their meaning
//            once released.
// ENFORCED:  test: test_plugin_tuning.cpp ("... in a project", "... what a setup means").
// SEE:       assemblies/piano_tuning.hpp (how the strings are tuned); control/tuning.hpp (pitches and
//            temperaments); control/scale_files.hpp (Scala's two kinds of file); tuning_maker.hpp (how a
//            piano that plays gets another one); state.hpp (the state around it); ADR-0013.
//
// In the state, beside "params", in the words of a scene's own "tuning" (tools/bdsmtools/render):
//
//   "tuning": {
//     "a4_hz": 440.0,                        380 to 480
//     "temperament": "equal",                or another name of control/tuning.hpp
//     "tonic": "C",                          or another of kTonicNames
//     "stretch": 0.0,                        0 none, 1 what the strings ask for, up to 2
//     "scale": {"name": "partch.scl",        a text in Scala's form, if there is one
//               "text": "! partch.scl ..."},
//     "key_map": {"name": ..., "text": ...}, the same for a map of the keys
//     "keep_strings": false}                 pull them however far a scale lies from them
//
// Who says what. Without a scale the temperament gives the twelve notes, and A4 their height. A scale takes
// the temperament's place: its first note lies on the tonic, middle C or the first such key above it, and A4
// has the pitch that is set for it. A map of the keys says all of that by itself: which key plays which note
// of the scale, and which one has which frequency. What is not asked then stays in the project, for the day
// the scale goes.
//
// A new project has no stretch, and a scene's "tuning" of {} has all of it. The plug-in's piano has been
// heard without, so it begins as it was.

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include <juce_core/juce_core.h>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_tuning.hpp"
#include "bdsm/control/tuning.hpp"

namespace bdsm::plugin::piano {

/// The keys that a temperament or a scale may be on, in ReferenceTuning::tonic's order.
inline constexpr std::array<std::string_view, 12> kTonicNames{"C",  "C#", "D",  "Eb", "E",  "F",
                                                              "F#", "G",  "G#", "A",  "Bb", "B"};
/// A key's name with its octave, middle C being C4: "A4" for note 69.
[[nodiscard]] std::string key_name(int note);

/// A text that came out of a file of the player's.
struct TuningText {
  juce::String name;  ///< the file's name, without the folders that it lay in
  juce::String text;  ///< all of it; empty: there is none

  /// There is one.
  [[nodiscard]] bool is_there() const { return text.isNotEmpty(); }
  /// Whether nothing differs.
  friend bool operator==(const TuningText&, const TuningText&) = default;
};

/// The tuning of a project (the overview).
struct TuningSetup {
  double a4_hz = 440.0;                          ///< A4's pitch, as ReferenceTuning allows it [Hz]
  Temperament temperament = Temperament::equal;  ///< the twelve notes, where no scale gives them
  int tonic = 0;                                 ///< the key they begin on: 0 for C, to 11 for B
  double stretch = 0.0;                          ///< how much of the strings' curve: PianoTuning::stretch
  TuningText scale;                              ///< a .scl file's
  TuningText key_map;                            ///< a .kbm file's
  bool keep_strings = false;                     ///< PianoTuning::keep_strings

  /// The strings have it by themselves: equal temperament at 440 Hz without a stretch.
  [[nodiscard]] bool is_the_tables() const {
    return a4_hz == 440.0 && temperament == Temperament::equal && stretch == 0.0 && !scale.is_there() &&
           !key_map.is_there();
  }
  /// Whether nothing differs.
  friend bool operator==(const TuningSetup&, const TuningSetup&) = default;
};

/// `setup` as an object for a state's "tuning".
[[nodiscard]] juce::var to_state(const TuningSetup& setup);
/// The setup in such an object: what is missing or cannot be read is as in a new project, and a number
/// beyond its range the nearest one in it. Never fails.
[[nodiscard]] TuningSetup tuning_from_state(const juce::var& state);

/// What a setup comes to on the plug-in's piano.
struct Tuned {
  /// For the engine; none: the strings have the tensions of their tables.
  std::optional<PianoTuning> tuning;
  /// How far each key lies from equal temperament with its A4 at 440 Hz, A0 first [cent]; NaN: it doesn't
  /// play.
  std::array<double, PianoSpec::kKeys> cents{};
  std::string fault;  ///< why the strings cannot have the tuning, and so keep their tables'; empty: they can
  std::string note;   ///< what else the player should know of it; mostly empty
};
/// The same for this piano, whose strings say how they are stretched and how far they can be pulled, at this
/// sample rate [Hz], which decides only whether the highest keys of an unusual scale can sound. About a
/// millisecond; it allocates.
[[nodiscard]] Tuned tuned_as(const TuningSetup& setup, double fs, PianoModel model = PianoModel::grand_211);

/// The text of `file` into `to`, whether it is a scale or not; else why it cannot be had, and `to` is as it
/// was. A file in another encoding than UTF-8 is read as Latin-1, in which old ones are written.
[[nodiscard]] std::string read_file(const juce::File& file, TuningText& to);

}  // namespace bdsm::plugin::piano
