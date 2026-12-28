// -- Plugin / PitchChart: its lines, its scale and its numbers ----------------------------------------------
// OBJECT:    PitchChart (pitch_chart.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as pitch_chart.hpp says.
// SEE:       pitch_chart.hpp (what one sees in it).

#include "pitch_chart.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <juce_audio_basics/juce_audio_basics.h>

#include "look.hpp"
#include "pen.hpp"

namespace bdsm::plugin::piano {

namespace {

using Point = juce::Point<float>;
using Where = juce::Justification;

constexpr int kLowest = 21;       // A0 as MIDI numbers it
constexpr float kHead = 20.0F;    // the title's height [px]
constexpr float kRoom = 14.0F;    // from there to the upper edge line, and under the lower one [px]
constexpr float kCross = 3.0F;    // half a cross [px]
constexpr float kHalfTip = 2.5F;  // half the short line at a line's end [px]

/// What the edges may stand for [cent]. The last one is an octave for every key and more.
constexpr std::array<double, 10> kScales{20.0,   50.0,   100.0,  200.0,   500.0,
                                         1000.0, 2000.0, 5000.0, 10000.0, 20000.0};

/// The key's name with its octave, middle C being C4.
juce::String name_of(int key) { return juce::MidiMessage::getMidiNoteName(kLowest + key, true, true, 4); }
/// It is one of the short, black ones.
bool is_black(int key) { return juce::MidiMessage::isMidiNoteBlack(kLowest + key); }
/// With its sign, also for more than nothing.
juce::String signed_number(double x, int places) {
  return (x < 0.0 ? "-" : "+") + juce::String(std::abs(x), places);
}
/// One number and the same, or none and none.
bool same(double a, double b) { return a == b || (std::isnan(a) && std::isnan(b)); }

}  // namespace

/// In equal temperament until show() says otherwise.
PitchChart::PitchChart(const KeyMiddles& middles) : middles_(middles), scale_(kScales.front()) {
  setMouseCursor(juce::MouseCursor::CrosshairCursor);
}

/// Painted again only if there is something new: the window calls this thirty times a second.
void PitchChart::show(const KeyCents& cents) {
  if (std::equal(cents.begin(), cents.end(), cents_.begin(), same)) return;
  cents_ = cents;
  double farthest = 0.0;
  for (const double c : cents_)
    if (std::isfinite(c)) farthest = std::max(farthest, std::abs(c));
  const auto fits = std::find_if(kScales.begin(), kScales.end(), [&](double s) { return s >= farthest; });
  scale_ = fits == kScales.end() ? farthest : *fits;
  repaint();
}

/// Drawn again only for another one: a mouse on its way tells its place over and over.
void PitchChart::point_at(int key) {
  if (key == pointed_) return;
  pointed_ = key;
  repaint();
}

/// Zero is in the middle under the title.
float PitchChart::level(double cents) const {
  const float top = kHead + kRoom, bottom = static_cast<float>(getHeight()) - kRoom;
  return 0.5F * (top + bottom) - 0.5F * (bottom - top) * static_cast<float>(cents / scale_);
}
/// A key that doesn't play has its cross on the zero line.
Point PitchChart::tip(int key) const {
  const auto k = static_cast<std::size_t>(key);
  return {middles_[k], level(std::isfinite(cents_[k]) ? cents_[k] : 0.0)};
}
/// The keys' middles go up with the keys.
int PitchChart::key_at(float x) const {
  const auto nearer = [x](float a, float b) { return std::abs(a - x) < std::abs(b - x); };
  return static_cast<int>(std::min_element(middles_.begin(), middles_.end(), nearer) - middles_.begin());
}

/// "E4   329.6 Hz   +0.0 cent   100.0 over D#4".
juce::String PitchChart::in_numbers(int key) const {
  const auto k = static_cast<std::size_t>(key);
  const double c = cents_[k];
  if (!std::isfinite(c)) return name_of(key) + "   doesn't play";
  const double hz = 440.0 * std::exp2((key - kKeyA4) / 12.0 + c / 1200.0);
  juce::String text =
      name_of(key) + "   " + juce::String(hz, hz < 100.0 ? 2 : 1) + " Hz   " + signed_number(c, 1) + " cent";
  if (key > 0 && std::isfinite(cents_[k - 1])) {
    const double step = 100.0 + c - cents_[k - 1];
    text << "   " << juce::String(std::abs(step), 1) << (step < 0.0 ? " under " : " over ")
         << name_of(key - 1);
  }
  return text;
}

/// The scale first, so that the keys' lines go over it.
void PitchChart::paint(juce::Graphics& g) {
  const Pen pen(g, *this);
  const auto right = static_cast<float>(getWidth());
  const juce::Rectangle<float> head(0.0F, 0.0F, right, kHead);
  const float wide = Pen::width("PITCHES", 15.0F, Weight::bold);
  pen.words("PITCHES", head, Where::centredLeft, pen[Ink::text], 15.0F, Weight::bold);
  pen.words("in cents from equal temperament with A4 at 440 Hz", head.withTrimmedLeft(wide + 9.0F),
            Where::centredLeft, pen[Ink::soft], 12.0F);
  pen.words(in_numbers(pointed_), head, Where::centredRight, pen[Ink::text], 13.0F, Weight::medium);

  for (int key = 3; key < kKeys; key += 12) {  // every C
    const float x = middles_[static_cast<std::size_t>(key)];
    pen.line({x, level(scale_)}, {x, level(-scale_)}, pen[Ink::grid]);
  }
  for (const int quarter : {2, 1, 0, -1, -2}) {
    const double cents = 0.5 * quarter * scale_;
    const float y = level(cents);
    pen.line({0.0F, y}, {right, y}, pen[quarter == 0 ? Ink::mid : Ink::faint],
             quarter == 0 ? Pen::kMiddle : Pen::kThin);
    pen.words(quarter == 0 ? juce::String("0") : signed_number(cents, 0), {0.0F, y - 14.0F, 60.0F, 13.0F},
              Where::centredLeft, pen[Ink::soft]);
  }

  const Point at = tip(pointed_);
  pen.dashed({at.x, at.y}, {at.x, static_cast<float>(getHeight())}, Dashes::tie, pen[Ink::soft]);
  for (int key = 0; key < kKeys; ++key) {
    const Point p = tip(key), zero = p.withY(level(0.0));
    const juce::Colour ink = pen[key == pointed_ ? Ink::text : Ink::line];
    if (!std::isfinite(cents_[static_cast<std::size_t>(key)])) {
      pen.line(p.translated(-kCross, -kCross), p.translated(kCross, kCross), pen[Ink::soft]);
      pen.line(p.translated(-kCross, kCross), p.translated(kCross, -kCross), pen[Ink::soft]);
      continue;
    }
    const float thick = is_black(key) ? Pen::kThin : Pen::kThick;
    pen.line(zero, p, ink, thick);
    pen.line(p.translated(-kHalfTip, 0.0F), p.translated(kHalfTip, 0.0F), ink, Pen::kMiddle);
  }
}

}  // namespace bdsm::plugin::piano
