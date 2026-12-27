// -- Plugin / Pattern: names, numbers and the closed line ---------------------------------------------------
// OBJECT:    pattern.hpp's functions and PatternKnob.
// INVARIANT: that header's.
// ENFORCED:  test: as pattern.hpp says.
// SEE:       pattern.hpp (p + (1 - p) cos t).

#include "pattern.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "pen.hpp"

namespace bdsm::plugin::piano {

/// What such a microphone does at 1 kHz.
double pressure_of(const output::MicSetting& s) noexcept {
  switch (s.kind) {
    case output::MicKind::ideal:
      return s.pressure;
    case output::MicKind::small_omni:
    case output::MicKind::large_omni:
      return 1.0;
    case output::MicKind::wide_cardioid:
      return 0.7;
    case output::MicKind::small_cardioid:
    case output::MicKind::large_cardioid:
      return 0.5;
    case output::MicKind::moving_coil:
      return 0.53;
    case output::MicKind::large_figure_8:
    case output::MicKind::ribbon:
      return 0.0;
  }
  return 1.0;
}

/// Six mixtures have names.
juce::String pattern_name(double pressure) {
  struct Named {
    double pressure;
    const char* name;
  };
  constexpr std::array<Named, 6> kNamed{{{1.0, "omni"},
                                         {0.7, "wide cardioid"},
                                         {0.5, "cardioid"},
                                         {0.37, "supercardioid"},
                                         {0.25, "hypercardioid"},
                                         {0.0, "figure-8"}}};
  return std::min_element(kNamed.begin(), kNamed.end(),
                          [pressure](const Named& a, const Named& b) {
                            return std::abs(a.pressure - pressure) < std::abs(b.pressure - pressure);
                          })
      ->name;
}

/// 72 corners, 5 degrees apart. In a plane that the axis leans out of, the cosine of a direction's angle to
/// it is the product of the direction with the part of the axis that lies in the plane.
juce::Path pattern_path(juce::Point<float> center, double reach, double pressure, juce::Point<double> aim) {
  constexpr int kCorners = 72;
  juce::Path path;
  for (int i = 0; i < kCorners; ++i) {
    const double angle = 2.0 * std::numbers::pi * i / kCorners;
    const juce::Point<double> way(std::cos(angle), std::sin(angle));
    const double much = std::abs(pressure + (1.0 - pressure) * way.getDotProduct(aim));
    const juce::Point<float> at = center + (way * (reach * much)).toFloat();
    if (i == 0)
      path.startNewSubPath(at);
    else
      path.lineTo(at);
  }
  path.closeSubPath();
  return path;
}

/// JUCE's rotary slider without its picture and without words.
PatternKnob::PatternKnob() : juce::Slider(juce::Slider::RotaryVerticalDrag, juce::Slider::NoTextBox) {
  setRange(0.0, 1.0, 0.01);
  setValue(1.0, juce::dontSendNotification);
}
/// For the next picture.
void PatternKnob::use(Ink ink) {
  ink_ = ink;
  repaint();
}
/// With a cross where the microphone is, as on a data sheet. Lighter if it can't be changed.
void PatternKnob::paint(juce::Graphics& g) {
  const Pen pen(g, *this);
  const juce::Point<float> middle = getLocalBounds().toFloat().getCentre();
  const double reach = 0.5 * std::min(getWidth(), getHeight()) - 2.0;
  const float far = static_cast<float>(reach);
  for (const juce::Point<float> way : {juce::Point<float>(far, 0.0F), juce::Point<float>(0.0F, far)})
    pen.line(middle - way, middle + way, pen[Ink::faint]);
  const juce::Path path = pattern_path(middle, reach, getValue(), {0.0, -1.0});
  const juce::Colour ink = pen[ink_];
  g.setColour(ink.withAlpha(isMouseOverOrDragging() && isEnabled() ? 0.35F : 0.15F));
  g.fillPath(path);
  pen.stroke(path, ink.withAlpha(isEnabled() ? 1.0F : 0.75F), 1.1F);
}

}  // namespace bdsm::plugin::piano
