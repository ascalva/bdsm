#pragma once
// -- Plugin / PianoEditor: BDSM Piano's window --------------------------------------------------------------
// OBJECT:    PianoEditor, the plug-in's window: the six parts of the piano, of which one is open, with its
//            figure, its controls and one value of it over the keys.
// INVARIANT: the window keeps nothing: what it shows is the processor's and the host's, asked for thirty
//            times a second and at every change of its own, so a window that is closed and opened again, or a
//            project that is loaded under it, shows what is; it never waits for a prepare; what a hand has
//            down here, keys and pedal, goes up at the latest with the window; in a host nothing in it takes
//            the computer's keyboard but a field that somebody types a number into.
// ENFORCED:  test: test_plugin_window.cpp, test_plugin_strings.cpp, test_plugin_tuning.cpp ("... the
//            column").
// SEE:       parts.hpp (the six parts); stage.hpp (the figure and the hands on it); column.hpp,
//            mic_column.hpp, tuning_column.hpp (the controls); key_band.hpp (the keys); look.hpp (its inks
//            and letters); piano_plugin.hpp (what the processor does with all that); ADR-0007 6.
//
//   BDSM piano   piano v   what plays now                     output  -------[]----
//   strings   hammers   dampers   soundboard   microphones   tuning             (|)      the look's switch
//   ------------------------------__________----------------------------------------
//   XXI  a sentence about it        slant above front side
//                                                         controls, all on the same lines
//                the part's figure                        ---------[]--------------
//                                                         -[]----------------------
//   one value of every key                                                 A4  so much
//   o   o  |   o                                                 a stem over each key
//   | | |  | | |  the keys  | | |
//   H so much in the strings      so many of them sounding             the equation
//
// The equation is all there is to the engine. x is everything that moves: where each string, hammer, damper
// and mode of the board is and how fast it goes; H(x) is the energy in it; J passes energy on between the
// parts and neither makes nor loses any; R is what is lost; and G u is what comes in from outside, by the
// hands.
//
// Who changes what. A row or the figure gives a whole MicSetup, and give() passes it to the processor and to
// all the others. The host's parameters are the rows' own business (column.hpp). look(), the timer's, takes
// what has changed elsewhere: another setup or tuning (a project), what the host's parameters say, where each
// microphone is heard, what plays, which keys are down and how hard they were struck, what every partial
// holds, which look the project has. Of all that it makes the scene, from which the figures are drawn.
//
// The piano in the figures is the one that plays, not the one that the menu at the top asks for: between the
// two there are the seconds in which it is built, and a piano whose files are missing is never drawn.
//
// Hands. Four things in the window play keys: the figure of the strings, that of the hammers, the row of
// keys, and in the stand-alone app the computer's letters. They all go through one HandKeys, so that a key
// which two of them have down sounds until both have let go. Three move the sustain pedal: the dampers'
// figure, its row and the space bar. The pedal stays where the hand has left it, until somebody else moves
// it. What a hand does shows at once; but if the audio thread hasn't heard of it after half a second, because
// it was told of another place right after or has begun anew, the window shows the pedal that there is.
//
// Letters come to the component that has the focus, and from there up to this one, unless somebody on the way
// has use for them, such as a field that is being typed in. In the stand-alone app the window itself takes
// the focus when no such field has it. In a host it never does: there the letters, the arrows and the space
// bar are the host's.

#include <array>
#include <cstdint>
#include <memory>
#include <optional>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/assemblies/piano_model.hpp"

#include "column.hpp"
#include "key_band.hpp"
#include "key_tables.hpp"
#include "look.hpp"
#include "mic_column.hpp"
#include "mic_setup.hpp"
#include "parts.hpp"
#include "rows.hpp"
#include "stage.hpp"
#include "tuning_column.hpp"

namespace bdsm::plugin::piano {

class GrandProcessor;

/// The window (the overview). For the message thread; the processor outlives it, as JUCE has it.
class PianoEditor final : public juce::AudioProcessorEditor, private juce::Timer {
 public:
  static constexpr int kWidth = 1300, kHeight = 860;  ///< its size [px]
  static constexpr int kLooksPerS = 30;               ///< how often it asks the processor [Hz]

  /// All of it for this processor, with the first look done and the timer begun.
  explicit PianoEditor(GrandProcessor& piano);
  /// The timer stops, and the hands let go; the processor keeps everything.
  ~PianoEditor() override;
  PianoEditor(const PianoEditor&) = delete;
  PianoEditor& operator=(const PianoEditor&) = delete;

  /// What the timer does: everything that may have changed elsewhere, shown.
  void look();
  /// This part is open from now on.
  void open(Part part);
  /// The one that is.
  [[nodiscard]] Part part() const noexcept { return stage_.part(); }
  /// The figure.
  [[nodiscard]] Stage& stage() noexcept { return stage_; }
  /// The controls of a part.
  [[nodiscard]] Column& column(Part part) noexcept;
  /// The strings', with one key's partials.
  [[nodiscard]] StringColumn& strings() noexcept { return strings_; }
  /// The microphones'.
  [[nodiscard]] MicColumn& mics() noexcept { return mics_; }
  /// The tuning's.
  [[nodiscard]] TuningColumn& tuning() noexcept { return tuning_; }
  /// The keys.
  [[nodiscard]] KeyBand& keys() noexcept { return band_; }
  /// What the line at the top says.
  [[nodiscard]] juce::String says() const;
  /// The line at the foot: what the strings hold in all, and how many of them sound.
  [[nodiscard]] const std::array<juce::String, 2>& foot() const noexcept { return foot_; }
  /// What every partial held at the last look [J].
  [[nodiscard]] const PartialTable& energies() const noexcept { return energies_; }

  void paint(juce::Graphics& g) override;               ///< the title, the part's sentence, the foot
  void mouseDown(const juce::MouseEvent& e) override;   ///< anywhere in it: a field's typing is over
  bool keyPressed(const juce::KeyPress& key) override;  ///< a letter for the keys
  bool keyStateChanged(bool down) override;             ///< likewise
  void focusLost(FocusChangeType cause) override;       ///< letters that are down are let go

 private:
  class Line;  ///< the words at the top

  /// JUCE's.
  void timerCallback() override { look(); }
  [[nodiscard]] Stage::Hands figure_hands();   ///< where the hands on the figure go
  [[nodiscard]] MicColumn::Hands mic_hands();  ///< and those on the microphones' rows
  void make_top();                             ///< the top line: what plays, which piano, how loud
  void make_parts();                           ///< the parts' names
  /// The switch for the look, and the four sides from which the piano can be seen.
  void make_views();

  /// A hand has changed the microphones: everybody hears of it.
  void give(const MicSetup& setup);
  /// The host hears that the project is no longer as it was saved, once the hand has let go, or `at_once`;
  /// else a host may close it without a question. A parameter's changes it sees by itself.
  void tell_host(bool at_once = false);
  /// All of the window's parts show these microphones.
  void show(const MicSetup& setup);
  /// Microphone `mic` is the one that is shown.
  void choose(int mic);
  /// The window in this look.
  void wear(Style style);
  /// The piano is that one from now on.
  void use(PianoModel model);
  /// A hand has the sustain pedal so far down, 0 to 1.
  void press_pedal(float down);
  /// The pedal is a hand's here: the audio thread has it from there, or may still hear of it.
  [[nodiscard]] bool has_pedal() const noexcept {
    return pedal_ && (pedal_came_ || pedal_waits_ < kPatience);
  }

  /// What look() takes: what plays, and the board it asks for;
  void look_at_words();
  /// the microphones;
  void look_at_mics();
  /// the host's parameters that a figure needs;
  void look_at_settings();
  /// where the keys' pitches lie;
  void look_at_tuning();
  /// the keys that are down, the strokes and the pedal;
  void look_at_hands();
  /// and what the strings hold, `after_s` later.
  void look_at_strings(float after_s);
  /// The open part's value of every key, for the stems.
  [[nodiscard]] OverKeys over_keys();
  /// Letters go nowhere while the window is in front but none of its parts has the focus: then it takes it.
  void take_focus();
  /// A host parameter's value.
  [[nodiscard]] float value_of(const char* id) const;

  GrandProcessor& processor_;  ///< whose window it is
  Look look_;                  ///< before everything that is drawn with it
  juce::TooltipWindow tips_;   ///< what a control is for
  HandKeys hands_;             ///< before everything that plays on it
  Stage stage_;                ///< stage()
  KeyBand band_;               ///< keys()

  StringColumn strings_;  ///< the six columns
  HammerColumn hammers_;  ///< -
  DamperColumn dampers_;  ///< -
  BoardColumn board_;     ///< -
  MicColumn mics_;        ///< -
  TuningColumn tuning_;   ///< -

  std::unique_ptr<Line> plays_;                                  ///< what plays now
  HostMenu piano_;                                               ///< which piano
  HostSlide output_;                                             ///< how loud
  std::array<std::unique_ptr<juce::Button>, kPartCount> parts_;  ///< the parts' names
  std::unique_ptr<juce::Button> style_;                          ///< the look's switch
  std::array<std::unique_ptr<juce::Button>, 4> views_;           ///< where the piano is seen from

  MicSetup setup_;                             ///< the microphones as they are shown
  std::optional<PianoModel> strung_;           ///< the piano as it is; nothing before the first look
  PartialTable equal_{};                       ///< its partials in equal temperament [Hz],
  PartialTable pitches_{};                     ///< and in the tuning that it has
  KeyCents cents_{};                           ///< that tuning
  bool new_tuning_ = true;                     ///< cents_ is to be taken anew, whether it differs or not
  std::array<float, 8> settings_{};            ///< what look_at_settings() has found last
  std::array<std::uint32_t, kKeys> struck_{};  ///< KeysDown::struck() of each key, as it was last
  PartialTable energies_{};                    ///< energies()
  LevelScale key_scale_;                       ///< what is how high over the keys,
  LevelScale partial_scale_;                   ///< and among one key's partials
  std::array<juce::String, 2> foot_;           ///< foot()
  static constexpr int kPatience = 15;         ///< so many looks without an answer: nobody has heard of it
  std::optional<int> pedal_;                   ///< where a hand has put the pedal, until somebody else does
  bool pedal_came_ = false;                    ///< the audio thread has heard of it
  int pedal_waits_ = 0;                        ///< and if not yet, for how many looks
  bool untold_ = false;                        ///< the host doesn't know of a change yet
  double looked_ms_ = 0.0;                     ///< when the last look was
};

}  // namespace bdsm::plugin::piano
