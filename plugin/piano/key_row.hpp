#pragma once
// -- Plugin / KeyRow: a row of keys to play with the mouse --------------------------------------------------
// OBJECT:    KeyRow, the piano's 88 keys at the foot of the window with a sustain pedal beside them, played
//            with the mouse, in the stand-alone app with the computer's letters too; it shows every key that
//            is down, whoever plays it.
// INVARIANT: every key that a hand strikes here is let go: when the mouse or the letter is, when the window
//            loses the keyboard's focus, and when the row goes, and then the pedal is too, if it was pressed
//            here; what the row shows is never sent as a note.
// ENFORCED:  test: test_plugin_window.cpp ("... the row of keys").
// SEE:       hand_notes.hpp (the way to the audio thread and back); piano_editor.hpp (who passes on the
//            letters).
//
// For a piano that is to be tried where there is no keyboard to plug in. It is JUCE's own component in this
// window's look. The lower on a key one clicks, the louder it is; and one may slide over the keys.
//
// The letters, in the stand-alone app. In a host they stay the host's, which has keys of its own by them.
//
//     w e   t y u   o p          A to ; are the white keys from a C on, and the row above them the black
//    a s d f g h j k l ;         ones. Z and X go an octave down and up.
//
// Whose keys. JUCE keeps what is down in one state with sixteen channels. The hand's notes are on channel 1,
// and only those are sent. What the audio thread has heard, from the host or from here, comes back as channel
// 2 and is only drawn. So the two never answer each other.

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "engine_processor.hpp"
#include "hand_notes.hpp"
#include "key_tables.hpp"

namespace bdsm::plugin::piano {

/// The keys and the pedal (the overview). For the message thread.
class KeyRow final : public juce::Component, private juce::MidiKeyboardState::Listener {
 public:
  static constexpr int kWidth = 780, kHeight = 74;  ///< its size: 52 white keys of 15 px [px]

  /// Plays `processor`, which must outlive it; `letters`: with the computer's keyboard too.
  KeyRow(EngineProcessor& processor, bool letters);
  /// Lets go of everything.
  ~KeyRow() override;

  /// Shows which keys are down now, by whoever has played them.
  void look();
  /// Where the middles of the keys lie from the row's left edge: for a chart that stands over them.
  [[nodiscard]] KeyMiddles middles() const;
  /// The key that went down last, 0 for A0; A4 before any has.
  [[nodiscard]] int last() const noexcept { return last_; }
  /// Whether letters play.
  [[nodiscard]] bool letters() const noexcept { return letters_; }
  /// A letter has been pressed: true if it plays or moves the octave. For the window, which has the focus.
  bool letter(const juce::KeyPress& key);
  /// Some key of the computer's went down or up: true if a note has come of it.
  bool letters_changed();
  /// Every key that a hand has down is let go.
  void let_go();
  /// What a click on a key writes to, for tests.
  [[nodiscard]] juce::MidiKeyboardState& state() noexcept { return state_; }

  void paint(juce::Graphics& g) override;  ///< the words beside the pedal
  void resized() override;                 ///< words above, keys below

 private:
  /// JUCE's component with keys as a drawing has them.
  class Keys final : public juce::MidiKeyboardComponent {
   public:
    /// Over this state.
    explicit Keys(juce::MidiKeyboardState& pressed);
    /// A frame, full if the key is down, and the name of each C.
    void drawWhiteNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool down, bool over,
                       juce::Colour line, juce::Colour text) override;
    /// Full of the drawing's lines' color, or if it is down of the words'.
    void drawBlackNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool down, bool over,
                       juce::Colour fill) override;
    /// The mouse plays by where it is on the key.
    bool mouseDownOnKey(int note, const juce::MouseEvent& e) override;
    /// The same way as it slides on.
    bool mouseDraggedToKey(int note, const juce::MouseEvent& e) override;
  };

  /// A key went down in the state: sent, if it is a hand's.
  void handleNoteOn(juce::MidiKeyboardState*, int channel, int note, float velocity) override;
  /// And up.
  void handleNoteOff(juce::MidiKeyboardState*, int channel, int note, float velocity) override;

  EngineProcessor& processor_;                 ///< who plays
  const bool letters_;                         ///< the constructor's
  int octave_ = 4;                             ///< of the C that A plays, as its name has it
  juce::MidiKeyboardState state_;              ///< what is down: the hand's keys, and what the engine heard
  Keys keys_{state_};                          ///< the keys
  juce::ToggleButton pedal_{"sustain pedal"};  ///< down, or up
  bool pressed_ = false;                       ///< the pedal, by this row
  KeysDown::Bits shown_{};                     ///< the keys at look()'s last
  bool shown_pedal_ = false;                   ///< and the pedal
  int last_ = kKeyA4;                          ///< last()
};

}  // namespace bdsm::plugin::piano
