// -- Plugin / TuningColumn: its rows, and what they ask for -------------------------------------------------
// OBJECT:    TuningColumn (tuning_column.hpp).
// INVARIANT: that header's.
// ENFORCED:  test: as tuning_column.hpp says.
// SEE:       tuning_column.hpp (when it speaks, and what it does with a refusal).

#include "tuning_column.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "bdsm/control/tuning.hpp"

#include "key_tables.hpp"
#include "piano_plugin.hpp"
#include "state.hpp"

namespace bdsm::plugin::piano {

namespace {

constexpr auto kQuiet = juce::dontSendNotification;
constexpr const char* kByHand = "by hand";  ///< the name of a scale whose notes a hand has moved
constexpr int kMiddleC = 39;                ///< C4 among the keys

/// The temperaments as a player calls them, in Temperament's order.
constexpr std::array<const char*, kTemperaments> kTemperamentWords{"equal",
                                                                   "Pythagorean",
                                                                   "quarter-comma meantone",
                                                                   "Werckmeister III",
                                                                   "Kirnberger II",
                                                                   "Kirnberger III",
                                                                   "Vallotti",
                                                                   "Young II"};

/// A pitch of A4 that many have tuned to.
struct UsualPitch {
  int hz;            ///< [Hz]
  const char* what;  ///< whose
};
/// The menu under the first row.
constexpr std::array<UsualPitch, 8> kUsual{{{392, "French baroque"},
                                            {415, "baroque"},
                                            {430, "classical"},
                                            {435, "France from 1859 on"},
                                            {440, "today\xe2\x80\x99s standard"},
                                            {442, "many orchestras"},
                                            {443, "Germany and Austria"},
                                            {466, "baroque organs"}}};

}  // namespace

// ===========================================================================================================
// What a hand does
// ===========================================================================================================

/// The setup that show() had last is the one that the project has.
template <class F>
void TuningColumn::change(F&& f) {
  TuningSetup to = setup_;
  f(to);
  if (to == setup_)
    show(setup_);  // a menu may have been moved to where nothing is
  else
    give(to);
}

/// The host hears that the project is another one now: no parameter of its own has told it.
void TuningColumn::give(const TuningSetup& setup) {
  why_not_ = processor_.set_tuning(setup);
  if (why_not_.empty()) {
    refused_.reset();
    show(setup);
    processor_.updateHostDisplay(
        juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
  } else {
    refused_ = setup;
    TuningSetup pulled = setup;
    pulled.keep_strings = true;
    if (!setup.keep_strings && tuned_as(pulled, 48000.0, processor_.model()).fault.empty())
      why_not_ += ". With the switch above they are pulled there all the same";
    show(setup_);
  }
  look();
}

/// A text that is no scale is refused like a tuning that the strings cannot have.
void TuningColumn::open(Kind kind, const juce::File& file) {
  TuningSetup to = setup_;
  if (why_not_ = read_file(file, kind == Kind::scale ? to.scale : to.key_map); why_not_.empty())
    give(to);
  else
    refused_.reset(), look();
}

/// It lives as long as it is open: another one, or the column's end, closes it.
void TuningColumn::choose(Kind kind) {
  const bool scale = kind == Kind::scale;
  chooser_ = std::make_unique<juce::FileChooser>(scale ? "A scale (.scl)" : "A map of the keys (.kbm)",
                                                 juce::File(), scale ? "*.scl" : "*.kbm");
  chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                        [this, kind](const juce::FileChooser& chosen) {
                          if (const juce::File file = chosen.getResult(); file != juce::File())
                            open(kind, file);
                        });
}

/// The overview's scale: degrees from the first note up, in cents with three decimals, and the octave. A way
/// that these decimals don't show is none.
void TuningColumn::move_note(int note, double cents) {
  if (std::abs(cents) < 0.0005) return;
  if (setup_.key_map.is_there() || (setup_.scale.is_there() && setup_.scale.name != kByHand)) {
    why_not_ = "The notes come from a file. Remove it, and you can move them by hand";
    refused_.reset(), look();
    return;
  }
  TuningSetup bare = setup_;
  bare.stretch = 0.0;
  const auto lies = tuned_as(bare, 48000.0, processor_.model()).cents;
  std::array<double, 12> above{};  // C to B, over equal steps from the C
  for (std::size_t n = 0; n < above.size(); ++n) above[n] = lies[static_cast<std::size_t>(kMiddleC) + n];
  if (std::any_of(above.begin(), above.end(), [](double c) { return !std::isfinite(c); })) return;
  above[static_cast<std::size_t>(note)] += cents;

  const auto tonic = static_cast<std::size_t>(setup_.tonic);
  juce::String text = "! by hand.scl\n!\nmoved by hand\n 12\n!\n";
  for (std::size_t step = 1; step < above.size(); ++step)
    text << " "
         << juce::String(100.0 * static_cast<double>(step) + above[(tonic + step) % 12] - above[tonic], 3)
         << "\n";
  text << " 2/1\n";
  change([&](TuningSetup& s) { s.scale = {kByHand, text}; });
}

// ===========================================================================================================
// Made
// ===========================================================================================================

/// Everything at once, as the project has it.
TuningColumn::TuningColumn(GrandProcessor& processor)
    : processor_(processor),
      a4_({"A", "above middle C"}, "Hz", 1),
      usual_({{}, "as"}),
      temperament_({{}, "temperament"}),
      tonic_({{}, "its key"}),
      stretch_({"S", "stretch"}, "%", 0, 100.0),
      scale_({{}, "own scale"}, "none"),
      key_map_({{}, "key map"}, "none"),
      keep_({{}, "pull as far as it takes"}) {
  make_reference();
  make_files();
  for (juce::Component* const row : std::initializer_list<juce::Component*>{
           &a4_, &usual_, &temperament_, &tonic_, &stretch_, &scale_, &key_map_, &keep_})
    add(*row);
  add(line_, 3);
  show(processor.tuning());
  look();
}

/// The rows that need no file: the pitch, the widened octaves, the temperament and its key.
void TuningColumn::make_reference() {
  for (SlideRow* const row : {&a4_, &stretch_})
    row->setChangeNotificationOnlyOnRelease(true);  // one piano for one change
  a4_.range(ReferenceTuning::kLowestA4Hz, ReferenceTuning::kHighestA4Hz, 440.0);
  a4_.setTooltip("The pitch of the A above middle C. A double click on the number, and you can type one");
  a4_.onValueChange = [this] {
    change([this](TuningSetup& s) { s.a4_hz = 0.1 * std::round(10.0 * a4_.getValue()); });
  };
  stretch_.range(0.0, PianoTuning::kMaxStretch, 0.0);
  stretch_.setTooltip(utf8(
      "How the octaves are widened. A string\xe2\x80\x99s partials lie a little higher than whole multiples, "
      "so a tuner widens the octaves until they agree, in the bass and in the treble most. At 100 % as far "
      "as these strings ask for it"));
  stretch_.onValueChange = [this] {
    change([this](TuningSetup& s) { s.stretch = 0.01 * std::round(100.0 * stretch_.getValue()); });
  };

  for (std::size_t i = 0; i < kUsual.size(); ++i)
    usual_.addItem(juce::String(kUsual[i].hz) + "  " + utf8(kUsual[i].what), static_cast<int>(i) + 1);
  usual_.setTextWhenNothingSelected("by hand");
  usual_.setTooltip("Pitches that many have tuned to");
  usual_.onChange = [this] {
    if (const int i = usual_.getSelectedItemIndex(); i >= 0)
      change([i](TuningSetup& s) { s.a4_hz = kUsual[static_cast<std::size_t>(i)].hz; });
  };
  for (std::size_t t = 0; t < kTemperamentWords.size(); ++t)
    temperament_.addItem(kTemperamentWords[t], static_cast<int>(t) + 1);
  temperament_.setTooltip("How the octave is divided into its twelve notes");
  temperament_.onChange = [this] {
    change([this](TuningSetup& s) {
      s.temperament = static_cast<Temperament>(temperament_.getSelectedItemIndex());
    });
  };
  for (std::size_t t = 0; t < kTonicNames.size(); ++t)
    tonic_.addItem(to_juce(kTonicNames[t]), static_cast<int>(t) + 1);
  tonic_.setTooltip("The key that the temperament is purest in, or on which your scale begins");
  tonic_.onChange = [this] { change([this](TuningSetup& s) { s.tonic = tonic_.getSelectedItemIndex(); }); };
}

/// Two rows alike, and the switch.
void TuningColumn::make_files() {
  for (const Kind kind : {Kind::scale, Kind::key_map}) {
    const bool scale = kind == Kind::scale;
    FileRow& r = row(kind);
    r.setTooltip(scale ? "Your own scale instead of a temperament, from a file as the Scala program has them "
                         "(.scl). The project keeps its text, so the file may go afterwards"
                       : "Which key plays which note of the scale, and which one has which frequency (.kbm). "
                         "The project keeps the text");
    r.onClick = [this, kind] { choose(kind); };
    r.remover().setTooltip(scale ? "The temperament again" : "Key by key again, with A4 as set above");
    r.remover().onClick = [this, kind] {
      change([kind](TuningSetup& s) {
        // Not (a ? b : c) = {}: GCC, up to 16.2 at least, makes the empty text only when it takes b.
        TuningText& it = kind == Kind::scale ? s.scale : s.key_map;
        it = {};
      });
    };
  }
  keep_.setTooltip(
      "The strings reach 300 cents to either side of the pitch that they are made for. Farther away a real "
      "piano would have other strings; these are only pulled, or let go, and sound like it");
  keep_.onClick = [this] {
    const bool on = keep_.getToggleState();
    TuningSetup to = on && refused_ ? *refused_ : setup_;
    to.keep_strings = on;
    give(to);
  };
}

// ===========================================================================================================
// What it shows
// ===========================================================================================================

/// Another setup than the one that is shown makes an old refusal pointless.
void TuningColumn::look() {
  if (const TuningSetup now = processor_.tuning(); !(now == setup_)) {
    refused_.reset(), why_not_.clear();
    show(now);
  }
  says_ = why_not_.empty() ? processor_.tuning_says() : why_not_;
  line_.say(says_.empty() ? juce::String() : to_juce(says_ + "."));
}

/// Who has a say is in tuning_setup.hpp's overview.
void TuningColumn::show(const TuningSetup& setup) {
  setup_ = setup;
  const bool scale = setup.scale.is_there(), map = setup.key_map.is_there();
  a4_.setValue(setup.a4_hz, kQuiet);
  stretch_.setValue(setup.stretch, kQuiet);
  int usual = 0;  // JUCE's number for none
  for (std::size_t i = 0; i < kUsual.size(); ++i)
    if (setup.a4_hz == kUsual[i].hz) usual = static_cast<int>(i) + 1;
  usual_.setSelectedId(usual, kQuiet);
  temperament_.setSelectedItemIndex(static_cast<int>(setup.temperament), kQuiet);
  tonic_.setSelectedItemIndex(setup.tonic, kQuiet);
  keep_.setToggleState(setup.keep_strings, kQuiet);
  temperament_.setEnabled(!scale && !map);
  for (juce::Component* const c : std::initializer_list<juce::Component*>{&a4_, &usual_, &tonic_})
    c->setEnabled(!map);
  scale_.show(setup.scale.name), key_map_.show(setup.key_map.name);
}

}  // namespace bdsm::plugin::piano
