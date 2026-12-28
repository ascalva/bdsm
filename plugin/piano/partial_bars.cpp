// -- Plugin / PartialBars: its bars and its numbers ---------------------------------------------------------
// OBJECT:    PartialBars (partial_bars.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as partial_bars.hpp says.
// SEE:       partial_bars.hpp (what the numbers say).

#include "partial_bars.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <juce_audio_basics/juce_audio_basics.h>

#include "look.hpp"
#include "pen.hpp"

namespace bdsm::plugin::piano {

namespace {

using Area = juce::Rectangle<float>;
using Where = juce::Justification;

constexpr int kLowest = 21;          // A0 as MIDI numbers it
constexpr float kHead = 20.0F;       // the title's height [px]
constexpr float kRoom = 16.0F;       // from there to the line at 0 dB [px]
constexpr float kFoot = 16.0F;       // under the lowest one, for the partials' numbers [px]
constexpr float kLeft = 42.0F;       // the levels' names [px]
constexpr float kWidestStep = 9.0F;  // the bars of a short string, which has few, stand no farther apart [px]
constexpr float kFull = 0.62F;       // a bar's part of the way to the next one

}  // namespace

/// Painted again only if there is something new.
void PartialBars::show(int key, const Row& pitches, const Row& energies, const LevelScale& scale) {
  const bool same_key = key == key_ && pitches == pitches_;
  if (same_key && energies == energies_ && scale.zero_db_j() == scale_.zero_db_j()) return;
  key_ = key, pitches_ = pitches, energies_ = energies, scale_ = scale;
  if (pointed_ >= partials()) pointed_ = 0;
  repaint();
}

/// Drawn again only for another one: a mouse on its way tells its place over and over.
void PartialBars::point_at(int n) {
  if (n == pointed_) return;
  pointed_ = n;
  repaint();
}
/// The nearest one.
void PartialBars::mouseMove(const juce::MouseEvent& e) {
  const int n = static_cast<int>(std::floor((e.position.x - kLeft) / step()));
  point_at(std::clamp(n, 0, std::max(partials() - 1, 0)));
}

/// The table has zeros after the last one.
int PartialBars::partials() const {
  return static_cast<int>(std::find(pitches_.begin(), pitches_.end(), 0.0F) - pitches_.begin());
}
/// All of a long string's have to fit in.
float PartialBars::step() const {
  return std::min((static_cast<float>(getWidth()) - kLeft) / static_cast<float>(std::max(partials(), 1)),
                  kWidestStep);
}
/// 0 dB is at the top.
float PartialBars::level(float db) const {
  const float top = kHead + kRoom, bottom = static_cast<float>(getHeight()) - kFoot;
  return top + (bottom - top) * std::clamp(-db / LevelScale::kDepthDb, 0.0F, 1.0F);
}
/// From the lowest line up.
Area PartialBars::bar(int n) const {
  const float bottom = level(-LevelScale::kDepthDb);
  const float top = level(scale_.db(energies_[static_cast<std::size_t>(n)]));
  return {kLeft + (static_cast<float>(n) + 0.5F * (1.0F - kFull)) * step(), top, kFull * step(),
          bottom - top};
}

/// "no. 3   330.4 Hz   +0.6 cent over 3 x 110.0   -12 dB".
juce::String PartialBars::in_numbers(int n) const {
  if (n >= partials()) return "doesn't play";
  const float first = pitches_[0], hz = pitches_[static_cast<std::size_t>(n)];
  juce::String text = "no. " + juce::String(n + 1) + "   " + juce::String(hz, 1) + " Hz";
  if (n > 0) {
    const float over = 1200.0F * std::log2(hz / (static_cast<float>(n + 1) * first));
    text << "   +" << juce::String(over, 1) << " cent over " << (n + 1) << " x " << juce::String(first, 1);
  }
  const float db = scale_.db(energies_[static_cast<std::size_t>(n)]);
  if (db > -LevelScale::kDepthDb) text << "   " << juce::roundToInt(db) << " dB";
  return text;
}

/// The lines first, so that the bars go over them.
void PartialBars::paint(juce::Graphics& g) {
  const Pen pen(g, *this);
  const auto right = static_cast<float>(getWidth());
  const Area head(0.0F, 0.0F, right, kHead);
  const juce::String whose =
      "PARTIALS OF " + juce::MidiMessage::getMidiNoteName(kLowest + key_, true, true, 4).toUpperCase();
  pen.words(whose, head, Where::centredLeft, pen[Ink::text], 15.0F, Weight::bold);
  pen.words(in_numbers(pointed_), head, Where::centredRight, pen[Ink::text], 13.0F, Weight::medium);
  for (const int db : {0, -20, -40, -60}) {
    const auto at = static_cast<float>(db);
    const bool lowest = at <= -LevelScale::kDepthDb;
    const float y = level(at);
    pen.line({kLeft, y}, {right, y}, pen[lowest ? Ink::mid : Ink::faint], lowest ? Pen::kMiddle : Pen::kThin);
    pen.words(juce::String(db) + " dB", {0.0F, y - 7.0F, kLeft - 5.0F, 14.0F}, Where::centredRight,
              pen[Ink::soft]);
  }
  const float foot = level(-LevelScale::kDepthDb);
  juce::RectangleList<float> bars;
  for (int n = 0; n < partials(); ++n) {
    const Area at = bar(n);
    if (!at.isEmpty()) bars.addWithoutMerging(at);
    const bool named = n == 0 || (n + 1) % 10 == 0;
    pen.line({at.getCentreX(), foot}, {at.getCentreX(), foot + (named ? 4.0F : 2.0F)}, pen[Ink::mid]);
    if (named)
      pen.words(juce::String(n + 1), Area(24.0F, 12.0F).withCentre({at.getCentreX(), foot + 10.0F}),
                Where::centred, pen[Ink::soft]);
  }
  g.setColour(pen[Ink::sound]);
  g.fillRectList(bars);
  if (pointed_ > 0 && pointed_ < partials()) {
    const float x = bar(pointed_).getCentreX();
    pen.dashed({x, kHead}, {x, foot}, Dashes::tie, pen[Ink::soft]);
  }
}

}  // namespace bdsm::plugin::piano
