#pragma once
// -- Tests / BDSM Piano's window: what its test files share -------------------------------------------------
// OBJECT:    Window, an instance of the whole piano with its window open; mouse(), what JUCE tells a
//            component of the pointer; and picture_of() and color_at(), what a component looks like.
// INVARIANT: no display is needed: nothing is put on a screen, and no user's settings are read.
// ENFORCED:  by construction.
// SEE:       test_plugin_window.cpp and test_plugin_strings.cpp (the users); plugin_grand_fixture.hpp (the
//            instance); plugin/piano/piano_editor.hpp (the window).

#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "piano_editor.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_test_util.hpp"

namespace bdsm::plugin::test::grand {

/// The window of an instance that nobody has prepared.
struct Window {
  SettingsFile settings;                                                     ///< none
  std::unique_ptr<Grand> grand = make_grand(settings);                       ///< the instance
  std::unique_ptr<juce::AudioProcessorEditor> owned{grand->createEditor()};  ///< its window
  piano::PianoEditor& editor = dynamic_cast<piano::PianoEditor&>(*owned);    ///< the same
};

/// The pointer at `p` over `c`, with the left button, which went down at `down`; `held`: JUCE's numbers for
/// the buttons and the keys that are down with it.
inline juce::MouseEvent mouse(juce::Component& c, juce::Point<float> p, juce::Point<float> down,
                              int held = juce::ModifierKeys::leftButtonModifier) {
  const juce::Time now = juce::Time::getCurrentTime();
  return {juce::Desktop::getInstance().getMainMouseSource(),
          p,
          juce::ModifierKeys(held),
          0.0F,
          0.0F,
          0.0F,
          0.0F,
          0.0F,
          &c,
          &c,
          now,
          down,
          now,
          1,
          p != down};
}

/// A component as it would be on a screen with `scale` pixels to the point.
inline juce::Image picture_of(juce::Component& c, float scale) {
  return c.createComponentSnapshot(c.getLocalBounds(), true, scale);
}
/// The color of such a picture where the component has the place `p`.
inline juce::Colour color_at(const juce::Image& picture, float scale, juce::Point<float> p) {
  return picture.getPixelAt(static_cast<int>(p.x * scale), static_cast<int>(p.y * scale));
}

}  // namespace bdsm::plugin::test::grand
