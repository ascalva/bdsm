// -- Tests / BDSM Piano's window: the sheet of the strings, their pitches and their partials ----------------
// OBJECT:    what the sheet "strings and tuning" shows: how far each key lies from equal temperament; where
//            a piano's partials lie, and how bright each of them is; the map of all of them, and one key's as
//            bars; the way of their energies from the audio thread to the window; and a piano that is played
//            under the open sheet.
// INVARIANT: no display is needed, and no thread but the test's: the blocks are played on it, between the
//            window's looks. The controls of the tuning are another file's matter (test_plugin_tuning.cpp).
// ENFORCED:  test (these cases).
// SEE:       plugin/piano/pitch_chart.hpp, key_tables.hpp, partial_map.hpp, partial_bars.hpp and
//            partial_watch.hpp (what is tested, and the rules); piano_editor.hpp (the sheet);
//            test_plugin_realtime.cpp (that the audio thread neither allocates nor calls the system).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/engine/grand_piano.hpp"

#include "key_tables.hpp"
#include "look.hpp"
#include "partial_bars.hpp"
#include "partial_map.hpp"
#include "partial_watch.hpp"
#include "piano_editor.hpp"
#include "pitch_chart.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_window_fixture.hpp"

namespace {

using bdsm::plugin::piano::color_of;
using bdsm::plugin::piano::Ink;
using bdsm::plugin::piano::KeyCents;
using bdsm::plugin::piano::KeyMiddles;
using bdsm::plugin::piano::kKeyA4;
using bdsm::plugin::piano::kKeys;
using bdsm::plugin::piano::kPartials;
using bdsm::plugin::piano::LevelScale;
using bdsm::plugin::piano::Look;
using bdsm::plugin::piano::partial_pitches;
using bdsm::plugin::piano::PartialBars;
using bdsm::plugin::piano::PartialMap;
using bdsm::plugin::piano::PartialTable;
using bdsm::plugin::piano::PartialWatch;
using bdsm::plugin::piano::PianoEditor;
using bdsm::plugin::piano::PitchChart;
using bdsm::plugin::piano::retuned;
using bdsm::plugin::test::grand::color_at;
using bdsm::plugin::test::grand::kRate;
using bdsm::plugin::test::grand::mouse;
using bdsm::plugin::test::grand::picture_of;
using bdsm::plugin::test::grand::Window;
using Point = juce::Point<float>;

constexpr float kFine = 4.0F;  // pixels to the point, where a color is looked at

/// An array's element by a number as the tables have it.
template <class A>
auto& at(A& table, int i) {
  return table[static_cast<std::size_t>(i)];
}
/// The piano of the plug-in, as equal temperament has it.
const PartialTable& pitches() {
  static const PartialTable kHz = partial_pitches(bdsm::engine::GrandPiano::standard_piano(kRate));
  return kHz;
}
/// The energy that lies `db` under `zero_j`.
float under(float zero_j, float db) { return zero_j * std::pow(10.0F, -0.1F * db); }

// ===========================================================================================================
// The pitches
// ===========================================================================================================

// Claim: every line stands over its own key and is as long as its cents, on the smallest scale of ten that
// all of them fit into; a key that doesn't play has none; and the key under the mouse is told in numbers.
TEST_CASE("strings: the chart of the pitches", "[grand][window]") {
  Window w;
  const KeyMiddles middles = w.editor.keys().middles();
  int white = 0;
  for (int k = 0; k < kKeys; ++k) {
    CAPTURE(k);
    if (!juce::MidiMessage::isMidiNoteBlack(21 + k))
      CHECK(std::abs(at(middles, k) - (7.5F + 15.0F * static_cast<float>(white++))) < 0.01F);
    else
      CHECK((at(middles, k) > at(middles, k - 1) + 3.0F && at(middles, k) < at(middles, k + 1) - 3.0F));
  }
  CHECK(white == 52);
  PitchChart chart(middles);
  chart.setSize(780, 232);
  KeyCents cents{};
  chart.show(cents);
  const float zero = chart.tip(0).y;
  CHECK(chart.scale_cents() == 20.0);
  CHECK(chart.in_numbers(48) == "A4   440.0 Hz   +0.0 cent   100.0 over G#4");
  CHECK(chart.in_numbers(0) == "A0   27.50 Hz   +0.0 cent");

  for (const double farthest : {4.0, 20.0, 20.1, 77.0, 1'234.0, 19'000.0, 55'000.0}) {
    CAPTURE(farthest);
    for (int k = 0; k < kKeys; ++k)  // from the farthest below to the farthest above
      at(cents, k) = farthest * (2.0 * k / (kKeys - 1) - 1.0);
    chart.show(cents);
    CHECK((chart.scale_cents() >= farthest && (farthest <= 20.0 || chart.scale_cents() <= 2.6 * farthest)));
    const float edge = zero - chart.tip(kKeys - 1).y;
    CHECK((edge > 0.0F && chart.tip(kKeys - 1).y >= 20.0F && chart.tip(0).y <= 232.0F));
    for (int k = 0; k < kKeys; ++k) {
      const auto want = static_cast<float>(at(cents, k) / farthest) * edge;
      CHECK(std::abs(zero - chart.tip(k).y - want) < 0.01F);
      CHECK((chart.tip(k).x == at(middles, k) && chart.key_at(chart.tip(k).x) == k));
    }
  }

  cents = {};
  cents[47] = std::numeric_limits<double>::quiet_NaN();
  cents[60] = -12.0;
  chart.show(cents);
  CHECK((chart.tip(47).y == zero && chart.in_numbers(47) == "G#4   doesn't play"));
  CHECK(chart.in_numbers(48) == "A4   440.0 Hz   +0.0 cent");
  CHECK(chart.in_numbers(60) == "A5   873.9 Hz   -12.0 cent   88.0 over G#5");
}

// Claim: the table has the partials of every key that the engine plays, each higher than the one before and,
// since strings are stiff, higher than the multiple of the first; a tuning moves all of a key's by the same
// step, and a key that doesn't play has none.
TEST_CASE("strings: where the partials lie", "[grand][window]") {
  const PartialTable& hz = pitches();
  for (int k = 0; k < kKeys; ++k) {
    CAPTURE(k);
    const auto& of = at(hz, k);
    const auto count = std::find(of.begin(), of.end(), 0.0F) - of.begin();
    CHECK(count >= 2);
    CHECK(std::all_of(of.begin() + count, of.end(), [](float f) { return f == 0.0F; }));
    const float equal = 440.0F * std::exp2(static_cast<float>(k - kKeyA4) / 12.0F);
    CHECK(std::abs(1200.0F * std::log2(of[0] / equal)) < 60.0F);
    for (int n = 1; n < count; ++n) CHECK(at(of, n) > static_cast<float>(n + 1) * of[0]);
  }
  KeyCents cents{};
  cents[10] = 1200.0, cents[20] = -100.0, cents[30] = std::numeric_limits<double>::quiet_NaN();
  const PartialTable other = retuned(hz, cents);
  CHECK(other[11] == hz[11]);
  for (std::size_t n = 0; n < hz[10].size(); ++n) CHECK(other[10][n] == 2.0F * hz[10][n]);
  CHECK(std::abs(other[20][3] / hz[20][3] - 0.943874F) < 1e-6F);
  CHECK(other[30] == PartialTable::value_type{});
}

// ===========================================================================================================
// How bright
// ===========================================================================================================

// Claim: the loudest partial stands at 0 dB; one that is 30 dB softer is half as bright, one 60 dB softer
// dark. When the loudest one ends, the scale falls by 12 dB in a second and no farther than to what is
// loudest then; it never falls below a billionth of a joule.
TEST_CASE("strings: the scale of the levels", "[grand][window]") {
  LevelScale scale;
  CHECK(scale.brightness(0.0F) == 0.0F);
  PartialTable energies{};
  energies[40][2] = 3e-3F, energies[41][0] = 1e-3F;
  scale.follow(energies, 0.033F);
  CHECK(scale.zero_db_j() == 3e-3F);
  CHECK(scale.brightness(3e-3F) == 1.0F);
  CHECK(std::abs(scale.brightness(under(3e-3F, 30.0F)) - 0.5F) < 1e-3F);
  CHECK(std::abs(scale.db(under(3e-3F, 45.0F)) + 45.0F) < 1e-3F);
  CHECK(scale.brightness(under(3e-3F, 60.1F)) == 0.0F);
  CHECK(scale.brightness(0.0F) == 0.0F);

  energies[40][2] = 0.0F;
  scale.follow(energies, 0.25F);
  CHECK(std::abs(scale.zero_db_j() / under(3e-3F, 3.0F) - 1.0F) < 1e-3F);
  for (int i = 0; i < 4; ++i) scale.follow(energies, 0.25F);
  CHECK(scale.zero_db_j() == 1e-3F);
  energies[41][0] = 2.0F;
  scale.follow(energies, 0.033F);
  CHECK(scale.zero_db_j() == 2.0F);
  for (int i = 0; i < 100; ++i) scale.follow({}, 1.0F);
  CHECK(scale.zero_db_j() == LevelScale::kLeastJ);
}

// Claim: every partial between 20 Hz and 20 kHz has a mark over its key, an octave as high everywhere. At
// rest the mark is faint; the loudest partial has the color of sound, a soft one less of it, and one that is
// 70 dB softer none. A tuning moves the marks. The mouse points at the nearest key.
TEST_CASE("strings: the map of the partials", "[grand][window]") {
  Window w;
  Look look;
  const KeyMiddles middles = w.editor.keys().middles();
  PartialMap map(middles, pitches());
  map.setLookAndFeel(&look);
  map.setSize(780, 436);
  const float octave = map.level(100.0) - map.level(200.0);
  CHECK(octave > 30.0F);
  CHECK(std::abs(map.level(5000.0) - map.level(10000.0) - octave) < 0.01F);
  for (int k = 0; k < kKeys; ++k) {
    CAPTURE(k);
    for (int n = 0; n < kPartials; ++n) {
      const float hz = at(at(map.pitches(), k), n);
      const juce::Rectangle<float> mark = map.mark(k, n);
      CHECK(mark.isEmpty() == (hz < 20.0F || hz > 20000.0F));
      if (mark.isEmpty()) continue;
      CHECK(std::abs(mark.getCentreX() - at(middles, k)) < 0.01F);
      CHECK(std::abs(mark.getCentreY() - map.level(static_cast<double>(hz))) < 0.01F);
      CHECK((mark.getY() > 20.0F && mark.getBottom() < 436.0F));
    }
  }

  const auto color = [&](int k, int n) {
    return color_at(picture_of(map, kFine), kFine, map.mark(k, n).getCentre());
  };
  const juce::Colour loud_before = color(39, 0), soft_before = color(39, 3), dark_before = color(39, 4);
  PartialTable energies{};
  energies[39][0] = 2e-3F, energies[39][3] = under(2e-3F, 40.0F), energies[39][4] = under(2e-3F, 70.0F);
  LevelScale scale;
  scale.follow(energies, 0.033F);
  map.show(energies, scale);
  const juce::Colour sound = color_of(map, Ink::sound), loud = color(39, 0), soft = color(39, 3);
  const auto apart = [](juce::Colour a, juce::Colour b) {
    return std::max({std::abs(a.getRed() - b.getRed()), std::abs(a.getGreen() - b.getGreen()),
                     std::abs(a.getBlue() - b.getBlue())});
  };
  CHECK(apart(loud, sound) < 8);
  CHECK(apart(loud, loud_before) > 40);
  CHECK(soft != soft_before);
  CHECK(apart(soft, sound) > 40);
  CHECK(color(39, 4) == dark_before);
  map.show({}, scale);
  CHECK((color(39, 0) == loud_before && color(39, 3) == soft_before));

  KeyCents cents{};
  cents[39] = 1200.0;
  map.tune(cents);
  CHECK(std::abs(map.mark(39, 0).getCentreY() - map.level(static_cast<double>(2.0F * pitches()[39][0]))) <
        0.01F);

  CHECK_FALSE(map.pointed().has_value());
  const Point over(middles[50] + 1.0F, 100.0F);
  map.mouseMove(mouse(map, over, over));
  CHECK(map.pointed() == 50);
  map.mouseExit(mouse(map, over, over));
  CHECK_FALSE(map.pointed().has_value());
  map.setLookAndFeel(nullptr);
}

// Claim: a key has a bar for each partial that it has, one beside the other inside the chart, as high as its
// level; and the partial under the mouse is told in numbers, by how much it lies over its multiple of the
// first.
TEST_CASE("strings: the bars of one key", "[grand][window]") {
  PartialBars bars;
  bars.setSize(PartialBars::kWidth, PartialBars::kHeight);
  PartialBars::Row hz{100.0F, 201.0F, 303.0F}, energy{under(1.0F, 30.0F), 1.0F, under(1.0F, 61.0F)};
  LevelScale scale;
  PartialTable all{};
  all[7] = energy;
  scale.follow(all, 0.033F);
  bars.show(7, hz, energy, scale);
  CHECK((bars.key() == 7 && bars.partials() == 3));
  CHECK(std::abs(bars.bar(0).getHeight() - 0.5F * bars.bar(1).getHeight()) < 0.05F);
  CHECK((bars.bar(1).getHeight() > 100.0F && bars.bar(2).getHeight() == 0.0F));
  CHECK((bars.bar(0).getRight() < bars.bar(1).getX() && bars.bar(0).getBottom() == bars.bar(1).getBottom()));
  CHECK(bars.in_numbers(0) == "no. 1   100.0 Hz   -30 dB");
  CHECK(bars.in_numbers(1) == "no. 2   201.0 Hz   +8.6 cent over 2 x 100.0   0 dB");
  CHECK(bars.in_numbers(2) == "no. 3   303.0 Hz   +17.2 cent over 3 x 100.0");

  for (int k = 0; k < kKeys; ++k) {
    CAPTURE(k);
    bars.show(k, at(pitches(), k), {}, scale);
    const int last = bars.partials() - 1;
    CHECK((last >= 1 && bars.bar(last).getRight() < static_cast<float>(PartialBars::kWidth)));
  }
  bars.show(3, {}, {}, scale);
  CHECK((bars.partials() == 0 && bars.in_numbers(0) == "doesn't play"));
}

// ===========================================================================================================
// From the audio thread to the window
// ===========================================================================================================

/// A piano that is asked for its partials: key k's partial n holds (k + 1) x 0.001 J / (n + 1) times `loud`.
struct Asked {
  float loud = 1.0F;      ///< all of it
  std::vector<int> keys;  ///< who has been asked
  /// GrandPiano::partial_energies() of it.
  void operator()(int key, std::span<double> to) {
    keys.push_back(key);
    for (std::size_t n = 0; n < to.size(); ++n) to[n] = static_cast<double>(energy(key, static_cast<int>(n)));
  }
  /// One number of it.
  [[nodiscard]] float energy(int key, int n) const {
    return loud * 1e-3F * static_cast<float>(key + 1) / static_cast<float>(n + 1);
  }
};

// Claim: while nobody looks the piano is asked for nothing. A look buys one round over all keys, each once, a
// fifteenth of a second long, whether the blocks are short or long. When no block comes any more, the table
// is dark after 15 looks, and lit again as soon as one does.
TEST_CASE("strings: the watch over the partials", "[grand][window]") {
  constexpr int kRound = 3200;  // samples at 48 kHz
  for (const int block : {16, 100, 480, 4096}) {
    CAPTURE(block);
    PartialWatch watch;
    Asked piano;
    PartialTable table{};
    const auto play = [&](int samples) {
      for (int done = 0; done < samples; done += block) watch.after_block(block, kRate, std::ref(piano));
    };
    play(48000);
    CHECK(piano.keys.empty());
    watch.look(table);
    CHECK(table == PartialTable{});
    const auto once_each = [&] {
      std::sort(piano.keys.begin(), piano.keys.end());
      bool once = piano.keys.size() == static_cast<std::size_t>(kKeys);
      for (int k = 0; once && k < kKeys; ++k) once = at(piano.keys, k) == k;
      return once;
    };
    play(kRound / 2);
    CHECK(std::abs(static_cast<int>(piano.keys.size()) - kKeys / 2) <= 1 + kKeys * block / kRound);
    play(kRound / 2 + block);
    CHECK(once_each());
    play(48000);  // nobody has looked again
    CHECK(piano.keys.size() == static_cast<std::size_t>(kKeys));

    watch.look(table);
    bool right = true;
    for (int k = 0; k < kKeys; ++k)
      for (int n = 0; n < kPartials; ++n) right = right && at(at(table, k), n) == piano.energy(k, n);
    CHECK(right);
    piano.loud = 0.25F, piano.keys.clear();
    play(kRound + block);
    CHECK(once_each());
    for (int i = 0; i <= PartialWatch::kPatience; ++i) {
      watch.look(table);
      CHECK(table[87][0] == piano.energy(87, 0));
    }
    watch.look(table);
    CHECK(table == PartialTable{});
    play(480);  // the round that was asked for begins
    watch.look(table);
    CHECK(table[87][0] == piano.energy(87, 0));
    watch.clear();
    watch.look(table);
    CHECK(table == PartialTable{});
  }
}

// Claim: with the sheet open, the map shows of a piano that is played exactly what the engine says each
// partial holds, and the two keys that were struck have more than any other; the bars are those of the last
// one, or of the one under the mouse. When all sound is cut off the picture is dark, and so it is when no
// block comes any more. On another sheet nobody asks.
TEST_CASE("strings: they light up as the piano plays", "[grand][window]") {
  constexpr int kLong = 4800;  // more than a round, so that a whole one comes after the block's end
  Window w;
  w.grand->prepareToPlay(kRate, kLong);
  PianoEditor& editor = w.editor;
  juce::AudioBuffer<float> buffer(2, kLong);
  const auto play = [&](juce::MidiMessage message) {
    juce::MidiBuffer midi;
    midi.addEvent(message, 0);
    w.grand->processBlock(buffer, midi);
  };
  const auto energy = [&](int key) {
    const auto& of = at(editor.energies(), key);
    return std::accumulate(of.begin(), of.end(), 0.0F);
  };
  const auto dark = [&] { return editor.energies() == PartialTable{}; };
  constexpr int kE2 = 40 - 21, kE5 = 76 - 21;

  editor.look();
  play(juce::MidiMessage::noteOn(1, 76, static_cast<juce::uint8>(90)));
  editor.look();
  CHECK(dark());  // the first sheet is open

  editor.show_sheet(PianoEditor::Sheet::strings);
  editor.look();
  play(juce::MidiMessage::noteOn(1, 40, static_cast<juce::uint8>(30)));
  editor.look();
  bool same = true;
  for (int k = 0; k < kKeys; ++k) {
    std::array<double, kPartials> held{};
    (void)w.grand->concrete_engine().partial_energies(k, held);
    for (int n = 0; n < kPartials; ++n)
      same = same && at(at(editor.energies(), k), n) == static_cast<float>(at(held, n));
  }
  CHECK(same);
  CHECK(energy(kE5) > 1e-6F);
  for (int k = 0; k < kKeys; ++k)
    CHECK((k == kE2 || k == kE5 || energy(k) < 0.1F * std::min(energy(kE2), energy(kE5))));
  CHECK(editor.bars().key() == kE2);  // the key that went down last
  editor.map().mouseMove(mouse(editor.map(), {editor.keys().middles()[3], 50.0F}, {}));
  editor.look();
  CHECK(editor.bars().key() == 3);
  editor.map().mouseExit(mouse(editor.map(), {}, {}));

  play(juce::MidiMessage::allSoundOff(1));
  play(juce::MidiMessage::allSoundOff(1));
  editor.look();
  CHECK(dark());

  play(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(90)));
  editor.look();
  CHECK(energy(60 - 21) > 1e-6F);
  for (int i = 0; i <= PartialWatch::kPatience; ++i) editor.look();
  CHECK(dark());
}

}  // namespace
