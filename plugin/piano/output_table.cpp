// -- Plugin / OutputTable: its lines, its dots, and what a click does ---------------------------------------
// OBJECT:    OutputTable (output_table.hpp).
// INVARIANT: that header's. A crossing is set by show() without a notification, so only a hand gives
//            anything.
// ENFORCED:  test: as output_table.hpp says.
// SEE:       output_table.hpp (what a dot means).

#include "output_table.hpp"

#include <cstddef>
#include <utility>

#include "pen.hpp"
#include "state.hpp"

namespace bdsm::plugin::piano {

namespace {

using Point = juce::Point<float>;
using Where = juce::Justification;

// Where everything stands [px].
constexpr float kHead = 26.0F;       // the outputs' names begin here
constexpr float kFirstRow = 56.0F;   // the first microphone's line
constexpr float kRowHigh = 22.0F;    // from one microphone's line to the next one's
constexpr float kFirstOut = 104.0F;  // the first output's line
constexpr float kOutWide = 76.0F;    // from one output's line to the next one's
constexpr float kTip = 142.0F;       // where the outputs' arrows end
constexpr float kDot = 4.0F;         // a dot's radius
constexpr float kRing = 7.0F;        // and that of the ring around it

/// Where the lines of microphone `mic` and of output `out` cross.
constexpr Point crossing_at(int mic, int out) {
  return {kFirstOut + static_cast<float>(out) * kOutWide, kFirstRow + static_cast<float>(mic) * kRowHigh};
}

}  // namespace

/// Every crossing knows whose it is.
OutputTable::OutputTable(std::function<void(const MicSetup&)> give) : give_(std::move(give)) {
  for (int m = 0; m < engine::MicRig::kMics; ++m)
    for (int o = 0; o < engine::kMicOutputs; ++o) {
      Crossing& c = crossings_[static_cast<std::size_t>(m)][static_cast<std::size_t>(o)];
      c.ink = pair_ink(m);
      c.setTooltip(
          juce::String(kMicSigns[static_cast<std::size_t>(m)]) + " to output " +
          to_juce(kMicOutputNames[static_cast<std::size_t>(o)]) +
          (o == 0 ? ": the mix, with its level and pan" : ": by itself, before level, pan, mute and solo"));
      c.onClick = [this, &c, m, o] { join(m, o, c.getToggleState()); };
      addAndMakeVisible(c);
    }
}

/// Of a linked pair both do what the clicked one does.
void OutputTable::join(int mic, int out, bool on) {
  MicSetup to = setup_;
  to.both(mic, [&](engine::MicStand& s, int) { s.to[static_cast<std::size_t>(out)] = on; });
  if (!(to == setup_)) give_(to);
}

/// The crossings follow, without saying so to anybody.
void OutputTable::show(const MicSetup& setup) {
  setup_ = setup;
  for (int m = 0; m < engine::MicRig::kMics; ++m)
    for (std::size_t o = 0; o < engine::kMicOutputs; ++o)
      crossings_[static_cast<std::size_t>(m)][o].setToggleState(setup.stand(m).to[o],
                                                                juce::dontSendNotification);
  repaint();  // a microphone that is off has an empty sign
}

/// The arrows say it.
void OutputTable::show_used(const Outputs& used) {
  if (std::exchange(used_, used) != used) repaint();
}

/// As the overview draws it.
void OutputTable::paint(juce::Graphics& g) {
  const Pen pen(g, *this);
  const juce::Rectangle<float> title(0.0F, 0.0F, static_cast<float>(kWidth), 20.0F);
  const float wide = Pen::width("OUTPUTS", 15.0F, Weight::bold);
  pen.words("OUTPUTS", title, Where::centredLeft, pen[Ink::text], 15.0F, Weight::bold);
  pen.words("a dot joins two lines. 3-4 and on: before level, pan, mute", title.withTrimmedLeft(wide + 9.0F),
            Where::centredLeft, pen[Ink::soft], 12.0F);
  for (int o = 0; o < engine::kMicOutputs; ++o) {
    const Point top = crossing_at(0, o).withY(kHead + 15.0F), tip = top.withY(kTip);
    const bool used = used_[static_cast<std::size_t>(o)];
    pen.words(to_juce(kMicOutputNames[static_cast<std::size_t>(o)]),
              juce::Rectangle<float>(kOutWide, 14.0F).withCentre(top.translated(0.0F, -8.0F)), Where::centred,
              pen[used ? Ink::text : Ink::soft], 12.0F, Weight::medium);
    pen.line(top, tip, pen[used ? Ink::line : Ink::mid], used ? Pen::kMiddle : Pen::kThin);
    if (used) {
      pen.arrow(tip, {0.0F, 1.0F}, pen[Ink::line]);
    } else {  // an open arrow: nobody takes it
      pen.line(tip, tip.translated(-3.0F, -7.0F), pen[Ink::mid]);
      pen.line(tip, tip.translated(3.0F, -7.0F), pen[Ink::mid]);
    }
  }
  for (int m = 0; m < engine::MicRig::kMics; ++m) {
    const float y = crossing_at(m, 0).y;
    const juce::Colour pair = pen[pair_ink(m)];
    const auto sign = juce::Rectangle<float>(19.0F, 19.0F).withCentre({15.0F, y});
    const bool on = setup_.stand(m).on;
    pen.line({sign.getRight(), y}, {static_cast<float>(kWidth) - 8.0F, y}, pair, Pen::kThin);
    g.setColour(pair);
    if (on) g.fillEllipse(sign);
    g.drawEllipse(sign, 1.0F);
    pen.words(kMicSigns[static_cast<std::size_t>(m)], sign.expanded(2.0F, 0.0F), Where::centred,
              on ? pen[Ink::ground] : pair, 11.0F, Weight::bold);
  }
}

/// Buttons as large as they can be without touching.
void OutputTable::resized() {
  for (int m = 0; m < engine::MicRig::kMics; ++m)
    for (int o = 0; o < engine::kMicOutputs; ++o)
      crossing(m, o).setBounds(
          juce::Rectangle<int>(static_cast<int>(kOutWide) - 4, static_cast<int>(kRowHigh))
              .withCentre(crossing_at(m, o).toInt()));
}

/// The ring is there before the click, to say where it will land.
void OutputTable::Crossing::paintButton(juce::Graphics& g, bool over, bool down) {
  const Pen pen(g, *this);
  const Point middle = getLocalBounds().toFloat().getCentre();
  const auto disc = [middle](float r) {
    return juce::Rectangle<float>(2.0F * r, 2.0F * r).withCentre(middle);
  };
  g.setColour(pen[ink]);
  if (getToggleState()) g.fillEllipse(disc(kDot));
  if (over || down) g.drawEllipse(disc(kRing), down ? Pen::kThick : Pen::kThin);
}

}  // namespace bdsm::plugin::piano
