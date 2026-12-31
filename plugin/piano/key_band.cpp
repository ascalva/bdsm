// -- Plugin / KeyBand: stems, keys and letters --------------------------------------------------------------
// OBJECT:    KeyBand and HandKeys (key_band.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as key_band.hpp says.
// SEE:       key_band.hpp (how hard a key is struck, and which letters play).

#include "key_band.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "look.hpp"
#include "state.hpp"
#include "tuning_setup.hpp"

namespace bdsm::plugin::piano {

namespace {

// From the top down [px].
constexpr float kWords = 14.0F;                   ///< what the words stand on
constexpr float kTop = 32.0F, kFoot = 88.0F;      ///< where the stems end and begin
constexpr float kKeysFrom = 104.0F;               ///< the keys' upper edge
constexpr float kLong = 62.0F, kShort = 37.0F;    ///< how long a white and a black key are
constexpr float kBlackWide = 0.66F;               ///< a black one's part of a white one's width
constexpr float kSoftest = 0.3F, kLetter = 0.6F;  ///< how hard the farthest click, and a letter, strikes

/// Where the keys stand, in white keys from the left edge: a black one's middle lies on the line between two.
struct Row {
  std::array<float, kKeys> middle{};  ///< each key's middle
  std::array<bool, kKeys> black{};    ///< and its kind
  std::array<int, 52> white{};        ///< the white keys from left to right
};
constexpr Row kRow = [] {
  constexpr std::array<bool, 12> kBlack{false, true,  false, false, true,  false,
                                        true,  false, false, true,  false, true};  // from the A on
  Row row;
  int whites = 0;
  for (std::size_t k = 0; k < row.middle.size(); ++k) {
    row.black[k] = kBlack[k % 12];
    row.middle[k] = static_cast<float>(whites) + (row.black[k] ? 0.0F : 0.5F);
    if (!row.black[k]) row.white[static_cast<std::size_t>(whites++)] = static_cast<int>(k);
  }
  return row;
}();
/// An index as C++'s arrays want it.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

/// The letters that are keys, from a C on.
constexpr const char* kLetterRow = "awsedftgyhujkolp;";

}  // namespace

// ===========================================================================================================
// All hands together
// ===========================================================================================================

/// The hands are only counted, and every stroke goes out: a string that already sounds is struck again.
void HandKeys::press(int key, float velocity) {
  ++by_[at(key)];
  notes_.on(key, velocity);
}
/// The note ends with the last hand. One that let_go() has taken away finds nothing to do here.
void HandKeys::release(int key) {
  if (by_[at(key)] == 0) return;
  if (--by_[at(key)] == 0) notes_.off(key);
}
/// One note's end for each key, however many hands had it.
void HandKeys::let_go() {
  for (int k = 0; k < kKeys; ++k)
    if (std::exchange(by_[at(k)], 0) > 0) notes_.off(k);
}

// ===========================================================================================================
// What it shows
// ===========================================================================================================

/// No letter has a key down. The band paints every pixel of its own, so nothing behind it has to be drawn.
KeyBand::KeyBand(HandKeys& hands, const Scene& scene, std::function<void(float)> pedal, bool letters)
    : hands_(hands), scene_(scene), pedal_(std::move(pedal)), letters_(letters) {
  letter_.fill(-1);
  setOpaque(true);
  setTitle("The keys");
}

/// Not a number is like itself here, else a key that doesn't play would have all of it drawn again and again.
bool OverKeys::looks_like(const OverKeys& other) const {
  const auto same = [](float a, float b) { return a == b || (std::isnan(a) && std::isnan(b)); };
  return name == other.name && hint == other.hint && base == other.base &&
         std::equal(part.begin(), part.end(), other.part.begin(), same);
}

/// Only what has changed is painted again: thirty times a second nothing has, as long as nobody plays.
void KeyBand::show(OverKeys value) {
  const bool same = value.looks_like(value_);
  value_ = std::move(value);
  const juce::String now = says();
  if (!same) repaint(0, 0, getWidth(), juce::roundToInt(kFoot) + 8);
  if (std::exchange(said_, now) != now) repaint(0, 0, getWidth(), juce::roundToInt(kTop) - 8);
}
/// "A4   0.42 mJ"; the name alone if the value has no words.
juce::String KeyBand::says() const {
  const juce::String name = to_juce(key_name(kLowestNote + key()));
  return value_.say ? name + "   " + value_.say(key()) : name;
}

/// Full while it is down; after that what is left of its stroke's flash.
float KeyBand::light(int key) const { return lights_.held[at(key)] ? 1.0F : 0.7F * lights_.flash[at(key)]; }

/// Only another picture is painted: the window asks thirty times a second, and most of the time nothing has
/// changed.
void KeyBand::look() {
  Lights now{scene_.held, {}};
  // What is too faint to be seen counts as nothing, so that the picture comes to rest.
  for (int k = 0; k < kKeys; ++k)
    if (const float f = scene_.strings->flash(k); f > 0.01F) now.flash[at(k)] = f;
  if (now == lights_) return;
  lights_ = now;
  repaint();
}

/// kRow counts in white keys.
float KeyBand::middle_of(int key) const { return kRow.middle[at(key)] * wide(); }

/// Over the stems the nearest key; on the keys the one that is there.
int KeyBand::key_at(juce::Point<float> p) const {
  const float x = p.x / wide();
  if (x < 0.0F || x >= 52.0F || p.y < kTop - 8.0F || p.y > kKeysFrom + kLong) return -1;
  const auto nearest = [&](auto&& may) {
    int best = -1;
    for (int k = 0; k < kKeys; ++k)
      if (may(k) && (best < 0 || std::abs(kRow.middle[at(k)] - x) < std::abs(kRow.middle[at(best)] - x)))
        best = k;
    return best;
  };
  if (p.y < kKeysFrom - 6.0F) return nearest([](int) { return true; });
  if (p.y < kKeysFrom + kShort) {
    const int black = nearest([](int k) { return kRow.black[at(k)]; });
    if (std::abs(kRow.middle[at(black)] - x) < 0.5F * kBlackWide) return black;
  }
  return kRow.white[at(static_cast<int>(x))];
}

/// From the top down. No two of them overlap.
void KeyBand::paint(juce::Graphics& g) {
  g.fillAll(color_of(*this, Ink::ground));
  draw_words(g), draw_stems(g), draw_keys(g);
}

/// The value's name at the left, and one key's at the right.
void KeyBand::draw_words(juce::Graphics& g) const {
  const juce::Font font = mono();
  write(g, value_.name, 0.0F, kWords, font, color_of(*this, Ink::line));
  const float hint = juce::GlyphArrangement::getStringWidth(font, value_.name) + 8.0F;
  write(g, value_.hint, hint, kWords, font, color_of(*this, Ink::soft));
  write(g, says(), static_cast<float>(getWidth()), kWords, font, color_of(*this, Ink::line),
        juce::Justification::right);
}

/// A thin line up to a disc. The one that the words are about is the brightest.
void KeyBand::draw_stems(juce::Graphics& g) const {
  const auto y_of = [](float part) { return kFoot - (kFoot - kTop) * std::clamp(part, 0.0F, 1.0F); };
  const float base = y_of(value_.base);
  g.setColour(tone_of(*this, 0.24F));
  g.fillRect(0.0F, base - 0.5F, static_cast<float>(getWidth()), 1.0F);
  for (int k = 0; k < kKeys; ++k) {
    const float part = value_.part[at(k)];
    if (!std::isfinite(part)) continue;
    const float x = middle_of(k), y = y_of(part), flash = lights_.flash[at(k)];
    const bool here = k == key();
    g.setColour(tone_of(*this, here ? 1.0F : 0.3F + 0.5F * flash));
    g.fillRect(x - 0.5F, std::min(y, base), 1.0F, std::abs(y - base));
    const float r = here ? 3.4F : 2.0F + flash;
    g.setColour(tone_of(*this, here ? 1.0F : 0.86F));
    g.fillEllipse(x - r, y - r, 2.0F * r, 2.0F * r);
  }
}

/// The white keys first, then the black ones on a little ground of their own.
void KeyBand::draw_keys(juce::Graphics& g) const {
  const float w = wide();
  for (const int k : kRow.white) {
    g.setColour(tone_of(*this, 0.055F + 0.945F * light(k)));
    g.fillRect((kRow.middle[at(k)] - 0.5F) * w + 0.5F, kKeysFrom, w - 1.0F, kLong);
  }
  for (int k = 0; k < kKeys; ++k) {
    if (!kRow.black[at(k)]) continue;
    const juce::Rectangle<float> key(middle_of(k) - 0.5F * kBlackWide * w, kKeysFrom, kBlackWide * w, kShort);
    g.setColour(color_of(*this, Ink::ground));
    g.fillRect(key.expanded(1.5F, 1.5F));
    g.setColour(tone_of(*this, 0.52F + 0.48F * light(k)));
    g.fillRect(key);
  }
}

// ===========================================================================================================
// The mouse
// ===========================================================================================================

/// The words and the bright stem are the pointed key's, so a new one is a new picture.
void KeyBand::point_at(int key) {
  if (std::exchange(over_, key) != key) repaint();
}
/// Pointing plays nothing.
void KeyBand::mouseMove(const juce::MouseEvent& e) { point_at(key_at(e.position)); }
/// The words go back to the key that was played last.
void KeyBand::mouseExit(const juce::MouseEvent&) { point_at(-1); }

/// One key at a time. How deep on it the hand is says how hard: at the far end kSoftest, at the front edge 1.
void KeyBand::take(int key, float y) {
  if (key == mouse_) return;
  if (mouse_ >= 0) hands_.release(mouse_);
  mouse_ = key;
  if (key < 0) return;
  const float deep = std::clamp((y - kKeysFrom) / (kRow.black[at(key)] ? kShort : kLong), 0.0F, 1.0F);
  hands_.press(key, kSoftest + (1.0F - kSoftest) * deep);
}
/// The stems are only to look at.
void KeyBand::mouseDown(const juce::MouseEvent& e) {
  if (!e.mods.isLeftButtonDown() || e.position.y < kKeysFrom - 6.0F) return;
  const int key = key_at(e.position);
  point_at(key), take(key, e.position.y);
}
/// Every key that the hand comes to is struck, also when it slides a little over their edge. Beyond the first
/// or the last one there is no next: it keeps that.
void KeyBand::mouseDrag(const juce::MouseEvent& e) {
  if (mouse_ < 0) return;
  const float y = std::clamp(e.position.y, kKeysFrom, kKeysFrom + kLong - 1.0F);
  const int key = key_at({e.position.x, y});
  if (key < 0) return;
  point_at(key), take(key, y);
}
/// Wherever the pointer is by now.
void KeyBand::mouseUp(const juce::MouseEvent&) { take(-1, 0.0F); }

// ===========================================================================================================
// Letters
// ===========================================================================================================

/// Z and X let go first: the letters that are down mean other keys afterwards.
bool KeyBand::letter(const juce::KeyPress& key) {
  if (!letters_ || key.getModifiers().isAnyModifierKeyDown()) return false;
  const juce::juce_wchar c = juce::CharacterFunctions::toLowerCase(key.getTextCharacter());
  if (c == 'z' || c == 'x') {
    let_go();
    octave_ = std::clamp(octave_ + (c == 'x' ? 1 : -1), 1, 7);
    return true;
  }
  return c == ' ' || (c != 0 && juce::String(kLetterRow).containsChar(c));
}

/// Each letter remembers its key, so it lets go of the one that it has struck.
bool KeyBand::letters_changed(const std::function<bool(int)>& down) {
  if (!letters_) return false;
  bool used = false;
  for (int i = 0; i < kLetters; ++i) {
    const bool is = down(static_cast<int>(kLetterRow[i]));
    int& has = letter_[at(i)];
    if (is == (has >= 0)) continue;
    used = true;
    if (is) {
      const int key = 12 * (octave_ + 1) + i - kLowestNote;  // MIDI counts from the C an octave under C0
      if (key >= kKeys) continue;
      has = key;
      hands_.press(key, kLetter);
    } else {
      hands_.release(std::exchange(has, -1));
    }
  }
  if (const bool foot = down(juce::KeyPress::spaceKey); foot != foot_) {
    foot_ = foot, used = true;
    pedal_(foot ? 1.0F : 0.0F);
  }
  return used;
}

/// The pedal too, but only if the space bar has it: one that the mouse has put down stays.
void KeyBand::let_go() {
  take(-1, 0.0F);
  for (int& key : letter_)
    if (key >= 0) hands_.release(std::exchange(key, -1));
  if (std::exchange(foot_, false)) pedal_(0.0F);
}

}  // namespace bdsm::plugin::piano
