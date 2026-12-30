#pragma once
// -- Plugin / KeyBand: the keys, and one value over them ----------------------------------------------------
// OBJECT:    KeyBand, the row of 88 keys at the window's foot, which the mouse and in the stand-alone app the
//            computer's letters play; over each key a stem that shows one value of it; OverKeys, that value;
//            and HandKeys, which keys the hands in this window have down, all of them together.
// INVARIANT: a key that is pressed here is let go when the hand slides on to the next one, when the hand lets
//            go, when the window loses the letters, and at the latest when the window goes; a key that two
//            hands have down, the mouse and a letter, sounds until both have let go; the stem over a key
//            stands over its middle.
// ENFORCED:  test: test_plugin_window.cpp ("... the row of keys", "... a stem over every key").
// SEE:       scene.hpp (what is down and what lights up); stage.hpp (the other place where a hand plays);
//            piano_editor.hpp (which value it is); hand_notes.hpp (how the notes get to the audio thread).
//
//    energy of each key                                              A4   0.42 mJ     the value, and one
//    key's
//          o                          o
//      o   |   o                      |       o                                        stems, one over each
//      key
//    --|---|---|----------------------|-------|-----------------------------------
//    |  |#| |#|  |  |#| |#| |#|  |  |#| |#|  |                                         the keys
//
// The keys are drawn the other way round than on a piano: the white ones are as dark as the window, the black
// ones gray, and what is down or has just been struck is bright.
//
// How hard. The nearer to its front edge a key is clicked, the harder it is struck, from a velocity of 0.3 to
// 1. A letter strikes with 0.6.
//
// Letters, as on most such keyboards:  A W S E D F T G Y H U J K O L P ;  are C, C sharp and so on, and Z and
// X go down and up an octave; the space bar is the sustain pedal.

#include <array>
#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "key_tables.hpp"
#include "scene.hpp"

namespace bdsm::plugin::piano {

/// One value of every key.
struct OverKeys {
  juce::String name;                     ///< what it is
  juce::String hint;                     ///< and what one may want to know of it
  float base = 0.0F;                     ///< where a stem begins, from the band's foot (0) to its top (1)
  std::array<float, kKeys> part{};       ///< where each key's ends, likewise; not a number: it has none
  std::function<juce::String(int)> say;  ///< a key's value in words; may be empty

  /// Whether the stems would be the same.
  [[nodiscard]] bool looks_like(const OverKeys& other) const;
};

/// The keys that hands have down in the window (the overview).
class HandKeys {
 public:
  /// Where the notes go: a key goes down, 0 to 1 hard, or up.
  struct Notes {
    std::function<void(int key, float velocity)> on;  ///< down
    std::function<void(int key)> off;                 ///< up
  };
  /// Neither may be empty.
  explicit HandKeys(Notes notes) : notes_(std::move(notes)) {}
  /// All are let go.
  ~HandKeys() { let_go(); }
  HandKeys(const HandKeys&) = delete;
  HandKeys& operator=(const HandKeys&) = delete;

  /// A hand strikes a key: a new stroke, even if another hand has it down.
  void press(int key, float velocity);
  /// It lets go of it.
  void release(int key);
  /// Every hand lets go of everything.
  void let_go();

 private:
  Notes notes_;                  ///< the constructor's
  std::array<int, kKeys> by_{};  ///< how many hands have each key down
};

/// The keys and the stems (the overview). For the message thread.
class KeyBand final : public juce::Component {
 public:
  static constexpr int kHeight = 168;  ///< as high as it should be [px]
  /// The hands on the keys go here; `scene` says what is down and what lights up. Both must outlive it.
  /// `pedal`: a letter has moved the sustain pedal, 0 up, 1 down. `letters`: the computer's keyboard plays.
  KeyBand(HandKeys& hands, const Scene& scene, std::function<void(float)> pedal, bool letters);
  /// What a hand still has down here goes up.
  ~KeyBand() override { let_go(); }

  /// This value over the keys from now on.
  void show(OverKeys value);
  /// Draws anew what has changed in the scene. For the window's timer.
  void look();
  /// The key that the pointer is over, or whose stem; else the one that went down last.
  [[nodiscard]] int key() const noexcept { return over_ >= 0 ? over_ : last_; }
  /// This key went down, whoever has played it.
  void struck(int key) noexcept { last_ = key; }
  /// The key at a place, or -1.
  [[nodiscard]] int key_at(juce::Point<float> p) const;
  /// The middle of a key from left to right [px].
  [[nodiscard]] float middle_of(int key) const;

  /// Whether letters play.
  [[nodiscard]] bool letters() const noexcept { return letters_; }
  /// A letter has been pressed: true if it plays or moves the octave. For the window, which has the focus.
  bool letter(const juce::KeyPress& key);
  /// Some key of the computer's went down or up: true if a note or the pedal has come of it. `down(code)`
  /// says whether the key with this code is.
  bool letters_changed(const std::function<bool(int)>& down);
  /// Every key and the pedal that a hand has down here are let go.
  void let_go();

  void paint(juce::Graphics& g) override;              ///< the words, the stems, the keys
  void mouseMove(const juce::MouseEvent& e) override;  ///< points at a key
  void mouseExit(const juce::MouseEvent& e) override;  ///< points at none any more
  void mouseDown(const juce::MouseEvent& e) override;  ///< strikes a key
  void mouseDrag(const juce::MouseEvent& e) override;  ///< strikes the next one that the hand comes to
  void mouseUp(const juce::MouseEvent& e) override;    ///< lets go of the last

 private:
  static constexpr int kLetters = 17;  ///< the letters that are keys
  /// What a picture shows of the scene.
  struct Lights {
    std::array<bool, kKeys> held{};    ///< the keys that are down
    std::array<float, kKeys> flash{};  ///< and how bright the last stroke still is
    friend bool operator==(const Lights&, const Lights&) = default;
  };

  /// How wide a white key is [px].
  [[nodiscard]] float wide() const { return static_cast<float>(getWidth()) / 52.0F; }
  /// How bright a key is by itself: 1 while it is down.
  [[nodiscard]] float light(int key) const;
  /// The mouse has this key down, struck there; -1: none.
  void take(int key, float y);
  /// The pointer is over this key; -1: over none.
  void point_at(int key);
  /// What the words say of key(), after its name.
  [[nodiscard]] juce::String says() const;
  void draw_words(juce::Graphics& g) const;  ///< paint(): what the value is, and one key's
  void draw_stems(juce::Graphics& g) const;  ///< likewise: the value of every key
  void draw_keys(juce::Graphics& g) const;   ///< likewise: the keys with their light

  HandKeys& hands_;                   ///< who sends the notes
  const Scene& scene_;                ///< what is down
  std::function<void(float)> pedal_;  ///< the constructor's
  const bool letters_;                ///< likewise
  OverKeys value_;                    ///< show()'s
  juce::String said_;                 ///< says(), as it was last
  Lights lights_;                     ///< the last picture's
  int over_ = -1;                     ///< the pointer's key
  int last_ = kKeyA4;                 ///< the last one that was played
  int mouse_ = -1;                    ///< the key that the mouse has down
  int octave_ = 4;                    ///< of the C that A plays, as its name has it
  std::array<int, kLetters> letter_;  ///< the key that each letter has down; -1: none
  bool foot_ = false;                 ///< the space bar is down
};

}  // namespace bdsm::plugin::piano
