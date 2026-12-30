// -- Plugin / PartialMap: its scale and its marks -----------------------------------------------------------
// OBJECT:    PartialMap (partial_map.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as partial_map.hpp says.
// SEE:       partial_map.hpp (what one sees in it).

#include "partial_map.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "look.hpp"
#include "pen.hpp"

namespace bdsm::plugin::piano {

namespace {

using Area = juce::Rectangle<float>;
using Where = juce::Justification;

constexpr float kHead = 20.0F;   // the title's height [px]
constexpr float kRoom = 16.0F;   // from there to the upper edge line [px]
constexpr float kFoot = 6.0F;    // under the lower one [px]
constexpr float kWide = 5.0F;    // a mark's width: the keys' middles are 7.5 px apart [px]
constexpr float kHigh = 2.0F;    // and its height, lit [px]
constexpr float kAtRest = 1.0F;  // at rest it is a thin line [px]
constexpr float kHalo = 2.0F;    // how far a loud one shines beyond its edges [px]
constexpr int kShades = 24;      // as many brightnesses are told apart

/// The scale's lines [Hz].
constexpr std::array<double, 10> kLines{20.0,   50.0,   100.0,  200.0,   500.0,
                                        1000.0, 2000.0, 5000.0, 10000.0, 20000.0};
/// Up to this one their names stand at the right, where the short strings have no low partials; the others
/// at the left, where the long ones have no high ones [Hz].
constexpr double kNamedRight = 5000.0;

/// "200 Hz", "5 kHz".
juce::String in_hz(double hz) {
  return hz < 1000.0 ? juce::String(hz, 0) + " Hz" : juce::String(hz / 1000.0, 0) + " kHz";
}
/// "3.1 mJ", "31 mJ": two digits that count, in the unit that fits.
juce::String in_joule(float joule) {
  constexpr std::array<const char*, 4> kUnits{" J", " mJ", " \xc2\xb5J", " nJ"};
  std::size_t unit = 0;
  for (; unit + 1 < kUnits.size() && joule < 1.0F; ++unit) joule *= 1000.0F;
  return (joule < 9.95F ? juce::String(joule, 1) : juce::String(juce::roundToInt(joule))) +
         juce::String::fromUTF8(kUnits[unit]);
}

}  // namespace

// ===========================================================================================================
// What it shows
// ===========================================================================================================

/// The mouse is the map's, not the layers'.
PartialMap::PartialMap(const KeyMiddles& middles, const PartialTable& equal)
    : middles_(middles), equal_(equal), pitches_(equal) {
  for (juce::Component* const layer : std::initializer_list<juce::Component*>{&at_rest_, &lit_}) {
    layer->setInterceptsMouseClicks(false, false);
    addAndMakeVisible(*layer);
  }
  setMouseCursor(juce::MouseCursor::CrosshairCursor);
}
/// Both layers cover all of it, so that a place means the same in each.
void PartialMap::resized() { at_rest_.setBounds(getLocalBounds()), lit_.setBounds(getLocalBounds()); }

/// In the tuning that the keys have.
void PartialMap::string(const PartialTable& equal) {
  equal_ = equal;
  pitches_ = retuned(equal_, cents_);
  at_rest_.repaint(), lit_.repaint();
}
/// Drawn again only if there is something new, since the window asks thirty times a second.
void PartialMap::tune(const KeyCents& cents) {
  const auto same = [](double a, double b) { return a == b || (std::isnan(a) && std::isnan(b)); };
  if (std::equal(cents.begin(), cents.end(), cents_.begin(), same)) return;
  cents_ = cents;
  pitches_ = retuned(equal_, cents);
  at_rest_.repaint(), lit_.repaint();
}
/// While nothing is lit, and nothing was, there is nothing to draw.
void PartialMap::show(const PartialTable& energies, const LevelScale& scale) {
  const auto any_lit = [this] {
    return std::any_of(energies_.begin(), energies_.end(), [this](const auto& key) {
      return std::any_of(key.begin(), key.end(), [this](float e) { return scale_.brightness(e) > 0.0F; });
    });
  };
  const bool was = any_lit();
  energies_ = energies, scale_ = scale;
  if (was || any_lit()) lit_.repaint();
}
/// The nearest one.
void PartialMap::mouseMove(const juce::MouseEvent& e) {
  const float x = e.position.x;
  const auto nearer = [x](float a, float b) { return std::abs(a - x) < std::abs(b - x); };
  pointed_ = static_cast<int>(std::min_element(middles_.begin(), middles_.end(), nearer) - middles_.begin());
}

// ===========================================================================================================
// Where everything stands
// ===========================================================================================================

/// An octave is as high wherever it lies.
float PartialMap::level(double hz) const {
  const float top = kHead + kRoom, bottom = static_cast<float>(getHeight()) - kFoot;
  return bottom -
         (bottom - top) * static_cast<float>(std::log(hz / kLowestHz) / std::log(kHighestHz / kLowestHz));
}
/// As high as it is when it is lit.
Area PartialMap::mark(int key, int n) const {
  const auto k = static_cast<std::size_t>(key);
  const float hz = pitches_[k][static_cast<std::size_t>(n)];
  if (hz < static_cast<float>(kLowestHz) || hz > static_cast<float>(kHighestHz)) return {};
  return Area(kWide, kHigh).withCentre({middles_[k], level(static_cast<double>(hz))});
}

// ===========================================================================================================
// The two layers
// ===========================================================================================================

/// JUCE keeps the picture at the resolution of the screen that it is on.
PartialMap::AtRest::AtRest(const PartialMap& of) : map_(of) {
  setOpaque(true);  // nothing under it has to be drawn for every new picture of the levels
  setBufferedToImage(true);
}

/// The scale first, so that the marks go over it.
void PartialMap::AtRest::paint(juce::Graphics& g) {
  const Pen pen(g, *this);
  g.fillAll(pen[Ink::ground]);
  const auto right = static_cast<float>(getWidth());
  const Area head(0.0F, 0.0F, right, kHead);
  const float wide = Pen::width("STRINGS AND PARTIALS", 15.0F, Weight::bold);
  pen.words("STRINGS AND PARTIALS", head, Where::centredLeft, pen[Ink::text], 15.0F, Weight::bold);
  pen.words("a mark for each partial of each key, the brighter the louder", head.withTrimmedLeft(wide + 9.0F),
            Where::centredLeft, pen[Ink::soft], 12.0F);
  for (std::size_t key = 3; key < map_.middles_.size(); key += 12) {  // every C
    const float x = map_.middles_[key];
    pen.line({x, map_.level(kHighestHz)}, {x, map_.level(kLowestHz)}, pen[Ink::grid]);
  }
  for (const double hz : kLines) {
    const float y = map_.level(hz);
    pen.line({0.0F, y}, {right, y}, pen[Ink::faint], Pen::kThin);
    pen.words(in_hz(hz), {0.0F, y - 14.0F, right, 13.0F},
              hz <= kNamedRight ? Where::centredRight : Where::centredLeft, pen[Ink::soft]);
  }
  for (const int first : {1, 0}) {  // the lowest partials last, and stronger
    juce::RectangleList<float> marks;
    for (int key = 0; key < kKeys; ++key)
      for (int n = first; n < (first == 0 ? 1 : kPartials); ++n)
        if (const Area at = map_.mark(key, n); !at.isEmpty())
          marks.addWithoutMerging(at.withSizeKeepingCentre(kWide, kAtRest));
    g.setColour(pen[first == 0 ? Ink::mid : Ink::faint]);
    g.fillRectList(marks);
  }
}

/// It keeps nothing of its own: what sounds is in the map.
PartialMap::Lit::Lit(const PartialMap& of) : map_(of) {}

/// The marks in groups of one brightness each, which the system draws in one go.
void PartialMap::Lit::paint(juce::Graphics& g) {
  const Pen pen(g, *this);
  if (map_.pointed_) {
    const float x = map_.middles_[static_cast<std::size_t>(*map_.pointed_)];
    pen.dashed({x, map_.level(kHighestHz)}, {x, static_cast<float>(getHeight())}, Dashes::tie,
               pen[Ink::soft]);
  }
  std::array<juce::RectangleList<float>, kShades> marks;
  for (int key = 0; key < kKeys; ++key) {
    for (int n = 0; n < kPartials; ++n) {
      const float b =
          map_.scale_.brightness(map_.energies_[static_cast<std::size_t>(key)][static_cast<std::size_t>(n)]);
      if (b <= 0.0F) continue;
      const auto shade = static_cast<std::size_t>(std::min(b * kShades, kShades - 1.0F));
      if (const Area at = map_.mark(key, n); !at.isEmpty()) marks[shade].addWithoutMerging(at);
    }
  }
  bool any = false;
  for (std::size_t shade = 0; shade < marks.size(); ++shade) {
    if (marks[shade].isEmpty()) continue;
    any = true;
    const float b = (static_cast<float>(shade) + 0.5F) / kShades;
    if (b > 0.5F) {
      juce::RectangleList<float> halo;
      for (const Area& at : marks[shade]) halo.addWithoutMerging(at.expanded(kHalo));
      g.setColour(pen[Ink::sound].withAlpha(0.4F * (b - 0.5F)));
      g.fillRectList(halo);
    }
    g.setColour(pen[Ink::sound].withAlpha(b));
    g.fillRectList(marks[shade]);
  }
  if (any)
    pen.words("0 dB is " + in_joule(map_.scale_.zero_db_j()),
              {0.0F, 0.0F, static_cast<float>(getWidth()), kHead}, Where::centredRight, pen[Ink::text], 13.0F,
              Weight::medium);
}

}  // namespace bdsm::plugin::piano
