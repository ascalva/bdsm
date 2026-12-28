#pragma once
// -- Tests / BDSM Piano's window: what its test files share -------------------------------------------------
// OBJECT:    Window, an instance of the whole piano with its window open; mouse(), what JUCE tells a
//            component of the pointer; Desk, on which a component lies as in a window of the system; and
//            picture_of() and color_at(), what a component looks like.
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

/// The pointer at `p` over `c`, with the left button, which went down at `down`.
inline juce::MouseEvent mouse(juce::Component& c, juce::Point<float> p, juce::Point<float> down) {
  const juce::Time now = juce::Time::getCurrentTime();
  return {juce::Desktop::getInstance().getMainMouseSource(),
          p,
          juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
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

/// A window of the system that is none: it shows nothing and asks no display, and no other window ever lies
/// over it. JUCE's keyboard takes a click only where the system says that its own window lies on top.
class PaperWindow final : public juce::ComponentPeer {
 public:
  /// Of this component, with JUCE's word for how a window looks.
  PaperWindow(juce::Component& c, int looks) : juce::ComponentPeer(c, looks) {}
  /// What it is made for: a point within its bounds is its own.
  bool contains(juce::Point<int> at, bool /*or_in_a_child*/) const override {
    return component.getLocalBounds().contains(at);
  }
  juce::Rectangle<int> getBounds() const override { return component.getBounds(); }  ///< the component's
  juce::Point<float> localToGlobal(juce::Point<float> p) override {
    return p + corner();
  }  ///< on the desktop
  juce::Point<float> globalToLocal(juce::Point<float> p) override { return p - corner(); }  ///< and back
  bool isShowing() const override { return true; }                                          ///< as if it were
  // The rest of what a system's window can do, of which nothing is wanted.
  void* getNativeHandle() const override { return nullptr; }                      ///< there is none
  void setVisible(bool) override {}                                               ///< -
  void setTitle(const juce::String&) override {}                                  ///< -
  void setBounds(const juce::Rectangle<int>&, bool) override {}                   ///< -
  void setMinimised(bool) override {}                                             ///< -
  bool isMinimised() const override { return false; }                             ///< -
  void setFullScreen(bool) override {}                                            ///< -
  bool isFullScreen() const override { return false; }                            ///< -
  void setIcon(const juce::Image&) override {}                                    ///< -
  OptionalBorderSize getFrameSizeIfPresent() const override { return {}; }        ///< no frame
  juce::BorderSize<int> getFrameSize() const override { return {}; }              ///< no frame
  bool setAlwaysOnTop(bool) override { return true; }                             ///< -
  void toFront(bool) override {}                                                  ///< -
  void toBehind(juce::ComponentPeer*) override {}                                 ///< -
  bool isFocused() const override { return false; }                               ///< -
  void grabFocus() override {}                                                    ///< -
  void repaint(const juce::Rectangle<int>&) override {}                           ///< -
  void performAnyPendingRepaintsNow() override {}                                 ///< -
  void setAlpha(float) override {}                                                ///< -
  juce::StringArray getAvailableRenderingEngines() override { return {"none"}; }  ///< -

 private:
  void textInputRequired(juce::Point<int>, juce::TextInputTarget&) override {}  ///< -
  /// Its upper left corner on the desktop.
  juce::Point<float> corner() const { return component.getPosition().toFloat(); }
};

/// A desktop with one component on it, in a window of paper.
class Desk final : public juce::Component {
 public:
  /// Lays it there; it may go before the desk does.
  explicit Desk(juce::Component& c) {
    setSize(c.getWidth(), c.getHeight());
    addAndMakeVisible(c);
    setVisible(true);
    addToDesktop(0);
  }
  /// The window goes first, while there is still a component that it belongs to.
  ~Desk() override { removeFromDesktop(); }

 private:
  /// JUCE owns what it gets.
  juce::ComponentPeer* createNewPeer(const juce::DesktopWindowOptions&) override {
    return new PaperWindow(*this, 0);
  }
};

/// A component as it would be on a screen with `scale` pixels to the point.
inline juce::Image picture_of(juce::Component& c, float scale) {
  return c.createComponentSnapshot(c.getLocalBounds(), true, scale);
}
/// The color of such a picture where the component has the place `p`.
inline juce::Colour color_at(const juce::Image& picture, float scale, juce::Point<float> p) {
  return picture.getPixelAt(static_cast<int>(p.x * scale), static_cast<int>(p.y * scale));
}

}  // namespace bdsm::plugin::test::grand
