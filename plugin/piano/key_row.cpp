// -- Plugin / KeyRow: its keys, played and drawn ------------------------------------------------------------
// OBJECT:    KeyRow (key_row.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as key_row.hpp says.
// SEE:       key_row.hpp (whose keys are on which channel).

#include "key_row.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "look.hpp"
#include "pen.hpp"

namespace bdsm::plugin::piano {

namespace {

constexpr int kHand = 1, kHeard = 2;  // the channels (the overview)
constexpr int kLowest = 21;           // A0
constexpr float kLetter = 0.6F;       // how hard a letter strikes, 0 to 1

/// A velocity from 0 to 1 as MIDI has it: never 0, which would mean that the key is let go.
std::uint8_t midi_velocity(float velocity) {
  return static_cast<std::uint8_t>(std::clamp(juce::roundToInt(127.0F * velocity), 1, 127));
}
/// A key as MIDI numbers it, in a message.
std::uint8_t data(int note) { return static_cast<std::uint8_t>(note & 0x7F); }

}  // namespace

// ===========================================================================================================
// The keys
// ===========================================================================================================

/// All 88, without arrows at the sides. The letters come by way of the window, so that the focus never has to
/// leave it.
KeyRow::Keys::Keys(juce::MidiKeyboardState& pressed)
    : juce::MidiKeyboardComponent(pressed, juce::KeyboardComponentBase::horizontalKeyboard) {
  setAvailableRange(kLowest, kLowest + kKeys - 1);
  setScrollButtonsVisible(false);
  setBlackNoteLengthProportion(0.62F);
  setBlackNoteWidthProportion(0.60F);
  setKeyWidth(static_cast<float>(kWidth) / 52.0F);
  setOctaveForMiddleC(4);
  setMidiChannel(kHand);
  setMidiChannelsToDisplay((1 << (kHand - 1)) | (1 << (kHeard - 1)));
  setWantsKeyboardFocus(false);
}

/// JUCE asks for each key by itself. The line at its left is the last key's right one.
void KeyRow::Keys::drawWhiteNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool down,
                                 bool over, juce::Colour, juce::Colour) {
  const Pen pen(g, *this);
  if (down || over) {
    g.setColour(pen[down ? Ink::line : Ink::faint].withAlpha(down ? 1.0F : 0.45F));
    g.fillRect(area);
  }
  g.setColour(pen[Ink::mid]);
  g.drawRect(area.withTrimmedLeft(note == kLowest ? 0.0F : -Pen::kThin), Pen::kThin);
  if (note % 12 == 0)
    pen.words(getWhiteNoteText(note), area.withTrimmedBottom(2.0F), juce::Justification::centredBottom,
              pen[down ? Ink::ground : Ink::soft]);
}
/// Down, it is as light as a white one that is down, with a frame.
void KeyRow::Keys::drawBlackNote(int, juce::Graphics& g, juce::Rectangle<float> area, bool down, bool over,
                                 juce::Colour) {
  const Pen pen(g, *this);
  g.setColour(pen[down ? Ink::line : over ? Ink::soft : Ink::mid]);
  g.fillRect(area);
  g.setColour(pen[Ink::ground]);
  g.drawRect(area, down ? 1.5F : Pen::kThin);
}

/// JUCE multiplies this with how far down the key the pointer is.
bool KeyRow::Keys::mouseDownOnKey(int, const juce::MouseEvent&) {
  setVelocity(1.0F, true);
  return true;
}
/// Every key that it comes to is struck.
bool KeyRow::Keys::mouseDraggedToKey(int note, const juce::MouseEvent& e) { return mouseDownOnKey(note, e); }

// ===========================================================================================================
// The row
// ===========================================================================================================

/// It listens to the state that the keys write to. It has its size at once, so that a chart may ask where the
/// keys stand.
KeyRow::KeyRow(EngineProcessor& processor, bool letters) : processor_(processor), letters_(letters) {
  state_.addListener(this);
  addAndMakeVisible(keys_);
  pedal_.setTooltip("Down, every note goes on");
  pedal_.setClickingTogglesState(true);
  pedal_.onClick = [this] {
    pressed_ = pedal_.getToggleState();
    processor_.play({0xB0, 64, static_cast<std::uint8_t>(pressed_ ? 127 : 0)});
  };
  addAndMakeVisible(pedal_);
  setSize(kWidth, kHeight);
}
/// The pedal too, which nobody could lift any more. But not one that the host's player has their foot on.
KeyRow::~KeyRow() {
  let_go();
  if (pressed_) processor_.play({0xB0, 64, 0});
  state_.removeListener(this);
}

/// Only what has changed: the audio thread hears of a click some milliseconds after it.
void KeyRow::look() {
  if (const bool down = processor_.keys_down().pedal(); down != shown_pedal_) {
    shown_pedal_ = down;
    pressed_ = pressed_ && down;
    pedal_.setToggleState(down, juce::dontSendNotification);
  }
  const KeysDown::Bits now = processor_.keys_down().now();
  if (now == shown_) return;
  for (int note = kLowest; note < kLowest + kKeys; ++note) {
    const std::size_t word = static_cast<std::size_t>(note / 64);
    const std::uint64_t key = std::uint64_t{1} << (note % 64);
    if ((now[word] & key) == (shown_[word] & key)) continue;
    if ((now[word] & key) != 0) {
      state_.noteOn(kHeard, note, 1.0F);
      last_ = note - kLowest;
    } else {
      state_.noteOff(kHeard, note, 0.0F);
    }
  }
  shown_ = now;
}

/// A black key's middle lies near the edge between two white ones.
KeyMiddles KeyRow::middles() const {
  KeyMiddles at{};
  for (int k = 0; k < kKeys; ++k)
    at[static_cast<std::size_t>(k)] =
        static_cast<float>(keys_.getX()) + keys_.getRectangleForKey(kLowest + k).getCentreX();
  return at;
}

/// Z and X let go first: the letters that are down mean other keys afterwards.
bool KeyRow::letter(const juce::KeyPress& key) {
  if (!letters_) return false;
  const juce::juce_wchar c = juce::CharacterFunctions::toLowerCase(key.getTextCharacter());
  if (!key.getModifiers().isAnyModifierKeyDown() && (c == 'z' || c == 'x')) {
    let_go();
    octave_ = std::clamp(octave_ + (c == 'x' ? 1 : -1), 1, 7);
    repaint();
    return true;
  }
  keys_.setKeyPressBaseOctave(octave_ + 1);  // JUCE counts from MIDI's lowest C, an octave under C0
  return keys_.keyPressed(key);
}
/// JUCE asks the system which of its letters are down.
bool KeyRow::letters_changed() {
  if (!letters_) return false;
  keys_.setVelocity(kLetter, true);
  keys_.setKeyPressBaseOctave(octave_ + 1);
  return keys_.keyStateChanged(true);
}
/// What JUCE does when its component loses the focus.
void KeyRow::let_go() { keys_.focusLost(juce::Component::focusChangedDirectly); }

/// The channel says whose key it is.
void KeyRow::handleNoteOn(juce::MidiKeyboardState*, int channel, int note, float velocity) {
  if (channel == kHand) processor_.play({0x90, data(note), midi_velocity(velocity)});
}
/// Slowly: the engine doesn't hear how fast.
void KeyRow::handleNoteOff(juce::MidiKeyboardState*, int channel, int note, float) {
  if (channel == kHand) processor_.play({0x80, data(note), 64});
}

/// What one can do here, and by which letters.
void KeyRow::paint(juce::Graphics& g) {
  const Pen pen(g, *this);
  const juce::Rectangle<float> line = getLocalBounds().removeFromTop(16).toFloat();
  const float wide = Pen::width("KEYS", 13.0F, Weight::bold);
  pen.words("KEYS", line.withWidth(wide + 4.0F), juce::Justification::centredLeft, pen[Ink::text], 13.0F,
            Weight::bold);
  juce::String words = "click low on a key for a loud note";
  if (letters_)
    words << "; or the letters A to ; from C" << octave_ << " on, with Z and X an octave down and up";
  pen.words(words, line.withTrimmedLeft(wide + 9.0F), juce::Justification::centredLeft, pen[Ink::soft],
            12.0F);
}
/// The pedal stands at the right end of the words.
void KeyRow::resized() {
  juce::Rectangle<int> all = getLocalBounds();
  pedal_.setBounds(all.removeFromTop(16).removeFromRight(96));
  keys_.setBounds(all.withTrimmedTop(2));
}

}  // namespace bdsm::plugin::piano
