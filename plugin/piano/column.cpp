// -- Plugin / Column: the rows of four parts ----------------------------------------------------------------
// OBJECT:    column.hpp's columns.
// INVARIANT: that header's.
// ENFORCED:  test: as column.hpp says.
// SEE:       piano_params.hpp (the parameters' ranges and what they do).

#include "column.hpp"

#include <utility>

#include "bdsm/engine/grand_piano.hpp"

#include "piano_drawing.hpp"

namespace bdsm::plugin::piano {

// ===========================================================================================================
// Rows of the host's
// ===========================================================================================================

/// In the order in which they come; resized() gives them their places.
void Column::add(juce::Component& row, int rows) {
  addAndMakeVisible(row);
  places_.push_back({&row, rows});
}
/// One below the other, without a gap: that is what puts every control on the same lines.
void Column::resized() {
  int y = 0;
  for (const Place& p : places_) {
    p.row->setBounds(0, y, getWidth(), p.rows * kRowHigh);
    y += p.rows * kRowHigh;
  }
}

/// The attachment brings the range, its scale and the usual value; the words are the row's own.
HostSlide::HostSlide(EngineProcessor& processor, const char* id, RowName name, const char* unit, int digits,
                     const char* tip, double times)
    : row(std::move(name), utf8(unit), digits, times) {
  row.setTooltip(utf8(tip));
  if (juce::RangedAudioParameter* const p = processor.host_param(id); p != nullptr)
    link = std::make_unique<juce::SliderParameterAttachment>(*p, row);
}
/// The choices first, since the attachment chooses among them at once.
HostMenu::HostMenu(EngineProcessor& processor, const char* id, RowName name, const char* tip)
    : row(std::move(name)) {
  row.setTooltip(utf8(tip));
  if (juce::RangedAudioParameter* const p = processor.host_param(id); p != nullptr) {
    row.addItemList(p->getAllValueStrings(), 1);
    link = std::make_unique<juce::ComboBoxParameterAttachment>(*p, row);
  }
}
/// The attachment sets the switch at once to what the host has.
HostFlag::HostFlag(EngineProcessor& processor, const char* id, RowName name, const char* tip)
    : row(std::move(name)) {
  row.setTooltip(utf8(tip));
  if (juce::RangedAudioParameter* const p = processor.host_param(id); p != nullptr)
    link = std::make_unique<juce::ButtonParameterAttachment>(*p, row);
}

// ===========================================================================================================
// Strings
// ===========================================================================================================

/// One switch, two numbers that only say something, and the partials of one key.
StringColumn::StringColumn(EngineProcessor& processor)
    : metal_(
          processor, "metal", {utf8("\xce\xb5"), "metal in the bass"},
          "The metal in the bass, on the full live soundboard only. On: every string also pulls along "
          "itself, and a string that is struck hard stretches. Off: neither, which leaves the computer more "
          "time. A change builds the piano anew, which takes some seconds of silence"),
      longest_({"L", "longest string"}),
      pull_({"T", "all of them pull with"}) {
  longest_.setTooltip("The part of A0 that sounds, from the front to its bridge");
  pull_.setTooltip("Their tensions, added up: what the iron frame has to hold");
  stems_.setTooltip("The partials of the key that was played last, or of the one that you point at");
  add(metal_.row), add(longest_), add(pull_), add(stems_, 7);
}
/// Both numbers stand in the drawing of this piano (piano_drawing.hpp).
void StringColumn::use(PianoModel model) {
  const PianoDrawing& piano = drawing_of(model);
  longest_.say(juce::String(piano.longest_mm / 1000.0, 2), "m");
  pull_.say(juce::String(juce::roundToInt(piano.pull_kn)), "kN");
}

// ===========================================================================================================
// Hammers and dampers
// ===========================================================================================================

/// Five numbers of the host's, from the stroke to the knocks.
HammerColumn::HammerColumn(EngineProcessor& processor)
    : softest_(processor, "hammer_speed_min_mps", {utf8("v\xe2\x82\x81"), "softest stroke"}, "m/s", 2,
               "How fast a hammer flies at the lowest velocity"),
      hardest_(processor, "hammer_speed_max_mps", {utf8("v\xe2\x82\x82"), "hardest stroke"}, "m/s", 2,
               "And at the highest one. A player at a real grand gets to about 6"),
      curve_(
          processor, "touch_gamma", {utf8("\xce\xb3"), "touch"}, {}, 2,
          "How the speeds between the two are spread over the velocities: above 1 the middle is softer, "
          "below it harder. The figure shows each key\xe2\x80\x99s push at the velocity that you point at"),
      felt_(processor, "una_corda_felt_scale", {"w", utf8("soft pedal\xe2\x80\x99s felt")}, "\xc3\x97", 2,
            "How stiff the felt is beside the worn grooves that the strings have made in it, where the soft "
            "pedal lets it strike. On the full soundboard a change is heard after the piano has been built "
            "anew"),
      knocks_(processor, "case_noise_level_db", {"k", "knocks of the case"}, "dB", 1,
              "Keys, hammers and pedals as they land, heard through the wood") {
  for (HostSlide* const s : {&softest_, &hardest_, &curve_, &felt_, &knocks_}) add(s->row);
}

/// The first row is the pedal itself. It is no parameter of the host's: a host has a player's pedal among its
/// notes.
DamperColumn::DamperColumn(EngineProcessor& processor, std::function<void(float)> pedal)
    : pedal_({"p", "sustain pedal"}, "%", 0, 100.0),
      strength_(processor, "damper_strength_scale", {"R", "strength"}, "\xc3\x97", 2,
                "How strongly a damper takes hold of its strings. On the full soundboard a change is heard "
                "after the piano has been built anew"),
      bite_(processor, "half_pedal_bite", {"b", "half pedal at"}, "%", 0,
            "Where on its way the pedal has the dampers half off the strings", 100.0),
      width_(processor, "half_pedal_width", {utf8("\xce\x94"), "over"}, "%", 0,
             "How much of the way it takes from the first touch to the last", 100.0),
      fastest_(processor, "damper_ramp_min_s", {utf8("\xcf\x84\xe2\x82\x81"), "fall, let go fast"}, "ms", 0,
               "How long a damper takes to come down when the key is let go at once", 1000.0),
      slowest_(processor, "damper_ramp_max_s", {utf8("\xcf\x84\xe2\x82\x82"), "fall, let go slowly"}, "ms", 0,
               "And when the hand lifts it as slowly as it can", 1000.0),
      sostenuto_(
          processor, "sostenuto_mode", {"s", "sostenuto"},
          "What the middle pedal holds. Mechanical: every damper that is off its strings when the pedal "
          "goes down, as in a grand. Keys down only: those of the keys that are down, not those that "
          "the sustain pedal has lifted") {
  pedal_.setTooltip("Down, every note goes on");
  pedal_.range(0.0, 1.0, 0.0);
  pedal_.onValueChange = [this, pedal = std::move(pedal)] { pedal(static_cast<float>(pedal_.getValue())); };
  add(pedal_), add(strength_.row), add(bite_.row), add(width_.row), add(fastest_.row), add(slowest_.row);
  add(sostenuto_.row);
}
/// A hand that has the handle knows better.
void DamperColumn::show_pedal(float down) {
  if (!pedal_.isMouseButtonDown()) pedal_.setValue(static_cast<double>(down), juce::dontSendNotification);
}

// ===========================================================================================================
// The soundboard
// ===========================================================================================================

/// Which board it plays on, what that one is made of, and the highs that only the simplified one has.
BoardColumn::BoardColumn(EngineProcessor& processor)
    : board_(
          processor, "soundboard", {{}, "played on"},
          "What the strings stand on. Simplified: a board that costs little. Live: every mode of a computed "
          "one up to 10 kHz, for seven fast cores. Full, live: all of them up to 16 kHz, for six. A change "
          "builds the piano anew, which takes some seconds of silence. On the full one the "
          "dampers\xe2\x80\x99 "
          "strength and the soft pedal\xe2\x80\x99s felt are built in as well"),
      high_(processor, "high_band_level_db", {"h", "highs"}, "dB", 1,
            "The simplified board\xe2\x80\x99s part above its last mode"),
      made_of_({utf8("\xcf\x81"), "made of"}),
      thickness_({"d", "thickness"}),
      ribs_({"n", "ribs"}) {
  made_of_.setTooltip("Other woods, and materials that no piano is made of, need a soundboard computed anew");
  thickness_.setTooltip("In its middle, and at its edge");
  ribs_.setTooltip("The bars under it, across the grain, that stiffen it");
  add(board_.row), add(made_of_), add(thickness_), add(ribs_), add(high_.row);
  // The attachment hears a change by itself, as a listener; this is for the words.
  board_.row.onChange = [this] { describe(); };
  describe();
}
/// The two pianos' boards differ in thickness and in the number of their ribs.
void BoardColumn::use(PianoModel model) {
  model_ = model;
  describe();
}
/// The simplified board is a plate without ribs, which stands for no real one.
void BoardColumn::describe() {
  const bool computed = chosen() != static_cast<int>(engine::piano::Soundboard::simplified);
  const PianoDrawing& piano = drawing_of(model_);
  if (computed) {
    made_of_.say("Sitka spruce");
    thickness_.say(juce::String(piano.board_middle_mm, 1) + utf8(" \xe2\x80\x93 ") +
                       juce::String(piano.board_edge_mm, 1),
                   "mm");
    ribs_.say(juce::String(static_cast<int>(piano.ribs.size())));
  } else {
    made_of_.say("a plain plate"), thickness_.say(utf8("\xe2\x80\x94")), ribs_.say("none");
  }
  for (WordRow* const row : {&made_of_, &thickness_, &ribs_}) row->setEnabled(computed);
  high_.row.setEnabled(!computed);
}

}  // namespace bdsm::plugin::piano
