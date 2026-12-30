// -- Plugin / PartialStems: the stems and the numbers -------------------------------------------------------
// OBJECT:    PartialStems (partial_stems.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as partial_stems.hpp says.
// SEE:       partial_stems.hpp (what the numbers say).

#include "partial_stems.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "look.hpp"
#include "rows.hpp"
#include "state.hpp"
#include "tuning_setup.hpp"

namespace bdsm::plugin::piano {

namespace {

constexpr float kSecondLine = kRowBase + 20.0F;  ///< what the second line of words stands on [px]
constexpr float kTop = 72.0F;                    ///< the line at 0 dB [px]
constexpr float kFoot = 24.0F;                   ///< under the lowest one, for the partials' numbers [px]
constexpr float kWidestStep = 14.0F;  ///< a short string's few partials stand no farther apart [px]
constexpr float kDisc = 1.8F;         ///< the radius of the disc on a stem [px]

}  // namespace

/// Painted again only if there is something new.
void PartialStems::show(int key, const Row& pitches, const Row& energies, const LevelScale& scale) {
  const bool same_key = key == key_ && pitches == pitches_;
  if (same_key && energies == energies_ && scale.zero_db_j() == scale_.zero_db_j()) return;
  key_ = key, pitches_ = pitches, energies_ = energies, scale_ = scale;
  if (pointed_ >= partials()) pointed_ = 0;
  repaint();
}

/// Drawn again only for another one: a pointer on its way tells its place over and over.
void PartialStems::point_at(int n) {
  if (n == pointed_) return;
  pointed_ = n;
  repaint();
}
/// The nearest one.
void PartialStems::mouseMove(const juce::MouseEvent& e) {
  const int n = juce::roundToInt((e.position.x - stem(0).getStartX()) / step());
  point_at(std::clamp(n, 0, std::max(partials() - 1, 0)));
}

/// The table has zeros after the last one.
int PartialStems::partials() const {
  return static_cast<int>(std::find(pitches_.begin(), pitches_.end(), 0.0F) - pitches_.begin());
}
/// All of a long string's have to fit in.
float PartialStems::step() const {
  const float room = static_cast<float>(getWidth()) - kRowName;
  return std::min(room / static_cast<float>(std::max(partials(), 1)), kWidestStep);
}
/// 0 dB is at the top.
float PartialStems::level(float db) const {
  const float bottom = static_cast<float>(getHeight()) - kFoot;
  return kTop + (bottom - kTop) * std::clamp(-db / LevelScale::kDepthDb, 0.0F, 1.0F);
}
/// Each stands in the middle of its step.
juce::Line<float> PartialStems::stem(int n) const {
  const float x = kRowName + (static_cast<float>(n) + 0.5F) * step();
  const float energy = n < kPartials ? energies_[static_cast<std::size_t>(n)] : 0.0F;
  return {x, level(-LevelScale::kDepthDb), x, level(scale_.db(energy))};
}

/// "3  330.4 Hz  +0.6 over 3 x 110.0", in cents. No digits that nobody reads: the line has room for 36
/// letters.
juce::String PartialStems::in_numbers(int n) const {
  if (n >= partials()) return utf8("doesn\xe2\x80\x99t play");
  const auto first = static_cast<double>(pitches_[0]),
             hz = static_cast<double>(pitches_[static_cast<std::size_t>(n)]);
  juce::String text = juce::String(n + 1) + "  " + decimal(hz, hz < 1000.0 ? 1 : 0) + " Hz";
  if (n > 0) {
    const double over = 1200.0 * std::log2(hz / ((n + 1) * first));
    text << "  +" << decimal(over, over < 99.95 ? 1 : 0) << utf8("\xc2\xa2 over ") << (n + 1)
         << utf8("\xc3\x97") << decimal(first, first < 1000.0 ? 1 : 0);
  }
  return text;
}
/// The number belongs to the stem: one that has no length has no number.
juce::String PartialStems::level_of(int n) const {
  if (n >= partials()) return {};
  const float db = scale_.db(energies_[static_cast<std::size_t>(n)]);
  if (db <= -LevelScale::kDepthDb) return {};
  return decimal(static_cast<double>(db), 0);
}

/// The lines first, so that the stems stand on them.
void PartialStems::paint(juce::Graphics& g) {
  const auto right = static_cast<float>(getWidth());
  RowName{{}, "partials of " + to_juce(key_name(kLowestNote + key_))}.draw(g, *this);
  if (const juce::String loud = level_of(pointed_); loud.isNotEmpty())
    RowName::draw_value(g, *this, loud, "dB", right);
  write(g, in_numbers(pointed_), kRowName, kSecondLine, mono(), color_of(*this, Ink::soft));

  for (const int db : {0, -20, -40, -60}) {
    const auto at = static_cast<float>(db);
    const float y = level(at);
    g.setColour(color_of(*this, at <= -LevelScale::kDepthDb ? Ink::hair : Ink::dim));
    g.fillRect(kRowName, y - 0.5F, right - kRowName, 1.0F);
    write(g, decimal(db, 0), kRowName - 5.0F, y + 4.5F, mono(), color_of(*this, Ink::soft),
          juce::Justification::right);
  }
  const float foot = static_cast<float>(getHeight()) - 5.0F;
  for (int n = 0; n < partials(); ++n) {
    const juce::Line<float> at = stem(n);
    const bool here = n == pointed_;
    if (at.getLength() > 0.0F) {
      g.setColour(color_of(*this, here ? Ink::line : Ink::soft));
      g.fillRect(at.getStartX() - 0.5F, at.getEndY(), 1.0F, at.getLength());
      g.setColour(color_of(*this, Ink::line));
      const float r = here ? kDisc + 1.4F : kDisc;
      g.fillEllipse(juce::Rectangle<float>(2.0F * r, 2.0F * r).withCentre(at.getEnd()));
    }
    if (n == 0 || (n + 1) % 10 == 0)
      write(g, juce::String(n + 1), at.getStartX(), foot, mono(), color_of(*this, Ink::soft),
            juce::Justification::horizontallyCentred);
  }
}

}  // namespace bdsm::plugin::piano
