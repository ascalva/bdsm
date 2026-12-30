// -- Tests / Window pictures: BDSM Piano's window as images, to look at -------------------------------------
// OBJECT:    a hidden case ("test_plugin [.window-image]") that plays the piano, opens each part of its
//            window and writes what one sees into files, and says how long the pictures took.
// INVARIANT: no display is needed, nothing is heard and no number is judged: this is for the eye. The claims
//            about the window are other files' (test_plugin_window.cpp, test_plugin_figures.cpp).
// ENFORCED:  by construction.
// SEE:       plugin/piano/piano_editor.hpp (the window); plugin_window_fixture.hpp (the instance).
//
//   BDSM_WINDOW_PNG=/somewhere/w  test_plugin "[.window-image]"        /somewhere/w-strings.png and so on
//
// With BDSM_PIANO_LIVE_BOARD and BDSM_PIANO_MIC_FILES in the environment the piano stands on the computed
// board and its microphones are heard; with BDSM_PIANO_BOARD_FILES too the second piano comes at the end, and
// after it the first one on the full board, with the metal in the bass if the folders know of it. All of it
// is played as a render, without real-time threads.

#include <array>
#include <cstdlib>
#include <initializer_list>
#include <iostream>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "parts.hpp"
#include "piano_editor.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_test_util.hpp"
#include "plugin_window_fixture.hpp"

namespace {

using bdsm::plugin::piano::kPartCount;
using bdsm::plugin::piano::kParts;
using bdsm::plugin::piano::Part;
using bdsm::plugin::piano::Style;
using bdsm::plugin::test::param;
using bdsm::plugin::test::set_plain;
using bdsm::plugin::test::grand::kBlock;
using bdsm::plugin::test::grand::kRate;
using bdsm::plugin::test::grand::mouse;
using bdsm::plugin::test::grand::picture_of;
using bdsm::plugin::test::grand::Window;
using Point = juce::Point<float>;

/// The window and a player at its piano.
struct Session {
  Window w;                                                   ///< the window
  juce::AudioBuffer<float> buffer{2, kBlock};                 ///< what a host would hear
  const juce::String prefix{std::getenv("BDSM_WINDOW_PNG")};  ///< where the files go

  /// The piano on that soundboard, as a render.
  explicit Session(float board) {
    w.grand->setNonRealtime(true);
    set_plain(param(*w.grand, "soundboard"), board);
    w.grand->prepareToPlay(kRate, kBlock);
  }
  /// So many blocks, the messages in the first one, and after every sixth, 32 ms, a look: the timer's.
  void play(std::initializer_list<juce::MidiMessage> messages, int blocks) {
    for (int b = 0; b < blocks; ++b) {
      juce::MidiBuffer midi;
      if (b == 0)
        for (const juce::MidiMessage& m : messages) midi.addEvent(m, 0);
      w.grand->processBlock(buffer, midi);
      if (b % 6 == 5) w.editor.look(), (void)picture_of(w.editor.stage(), 1.0F);
    }
  }
  /// The whole window, two pixels to the point, and how long its figure takes: the mean of ten.
  void save(const juce::String& name) {
    double ms = 0.0;
    for (int i = 0; i < 10; ++i) {
      play({}, 6);
      (void)picture_of(w.editor.stage(), 2.0F);
      ms += 0.1 * w.editor.stage().picture_ms();
    }
    juce::FileOutputStream out{juce::File(prefix + "-" + name + ".png")};
    REQUIRE(out.openedOk());
    out.setPosition(0), (void)out.truncate();
    std::cout << name << ": the figure takes " << ms << " ms\n";
    REQUIRE(juce::PNGImageFormat().writeImageToStream(picture_of(w.editor, 2.0F), out));
  }
  /// The piano from that side, by a click on its name.
  void look_from(const juce::String& side) {
    for (juce::Component* const c : w.editor.getChildren())
      if (auto* const b = dynamic_cast<juce::Button*>(c);
          b != nullptr && b->getTitle() == "seen from " + side)
        b->onClick();
  }
};
/// A key goes down.
juce::MidiMessage down(int note, int velocity) {
  return juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(velocity));
}

// Not a test (the header above).
TEST_CASE("window: as images", "[.window-image]") {
  REQUIRE(std::getenv("BDSM_WINDOW_PNG") != nullptr);
  Session s(1.0F);
  bdsm::plugin::piano::PianoEditor& editor = s.w.editor;
  const auto chord = [&](int blocks) {
    s.play({juce::MidiMessage::allNotesOff(1)}, 12);
    s.play({down(33, 90), down(45, 80), down(52, 76), down(57, 80), down(61, 88), down(64, 84)}, blocks);
  };
  for (int p = 0; p < kPartCount; ++p) {
    editor.open(static_cast<Part>(p));
    chord(150);
    s.save(kParts[static_cast<std::size_t>(p)].name);
  }
  // The other look, the other sides, and a hand on the figures.
  editor.open(Part::board);
  s.w.grand->set_style(Style::white);
  chord(150);
  s.save("white");
  s.w.grand->set_style(Style::black);
  s.look_from("front");
  chord(200);
  s.save("front");
  s.look_from("above");
  chord(200);
  s.save("above");
  s.look_from("side");
  chord(200);
  s.save("side");
  s.look_from("slant");
  editor.open(Part::dampers);
  const Point from(240.0F, 250.0F), to(400.0F, 250.0F);
  editor.stage().mouseDown(mouse(editor.stage(), from, from));
  editor.stage().mouseDrag(mouse(editor.stage(), to, from));
  chord(60);
  s.save("pedal");
  editor.stage().mouseUp(mouse(editor.stage(), to, from));

  set_plain(param(*s.w.grand, "piano"), 1.0F);
  s.w.grand->prepareToPlay(kRate, kBlock);
  editor.open(Part::board);
  chord(200);
  s.save("second");

  set_plain(param(*s.w.grand, "piano"), 0.0F);
  set_plain(param(*s.w.grand, "soundboard"), 2.0F);
  s.w.grand->prepareToPlay(kRate, kBlock);
  editor.open(Part::strings);
  chord(200);
  s.save("full");
  std::cout << s.w.grand->what_plays() << "\n";
}

}  // namespace
