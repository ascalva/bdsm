// -- Tests / BDSM Piano's window: the strings' partials -----------------------------------------------------
// OBJECT:    what the window shows of the partials: where they lie, and how loud each of them is; one key's,
//            as stems; the way of their energies from the audio thread to the window; and a piano that is
//            played under the open window.
// INVARIANT: no display is needed, and no thread but the test's: the blocks are played on it, between the
//            window's looks. The controls of the tuning are another file's matter (test_plugin_tuning.cpp),
//            and so are the figures (test_plugin_figures.cpp).
// ENFORCED:  test (these cases).
// SEE:       plugin/piano/key_tables.hpp, partial_stems.hpp and partial_watch.hpp (what is tested, and the
//            rules); piano_editor.hpp (the window); test_plugin_realtime.cpp (that the audio thread neither
//            allocates nor calls the system).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <numeric>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/engine/grand_piano.hpp"

#include "column.hpp"
#include "key_tables.hpp"
#include "look.hpp"
#include "partial_stems.hpp"
#include "partial_watch.hpp"
#include "parts.hpp"
#include "piano_editor.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_window_fixture.hpp"
#include "rows.hpp"

namespace {

using bdsm::plugin::piano::Column;
using bdsm::plugin::piano::key_energies;
using bdsm::plugin::piano::KeyCents;
using bdsm::plugin::piano::KeyLevels;
using bdsm::plugin::piano::kKeyA4;
using bdsm::plugin::piano::kKeys;
using bdsm::plugin::piano::kPartCount;
using bdsm::plugin::piano::kPartials;
using bdsm::plugin::piano::kRowHigh;
using bdsm::plugin::piano::kRowName;
using bdsm::plugin::piano::LevelScale;
using bdsm::plugin::piano::mono;
using bdsm::plugin::piano::Part;
using bdsm::plugin::piano::partial_pitches;
using bdsm::plugin::piano::PartialStems;
using bdsm::plugin::piano::PartialTable;
using bdsm::plugin::piano::PartialWatch;
using bdsm::plugin::piano::PianoEditor;
using bdsm::plugin::piano::retuned;
using bdsm::plugin::piano::utf8;
using bdsm::plugin::test::SettingsFile;
using bdsm::plugin::test::grand::Grand;
using bdsm::plugin::test::grand::kRate;
using bdsm::plugin::test::grand::make_grand;
using bdsm::plugin::test::grand::mouse;
using bdsm::plugin::test::grand::Window;
using Point = juce::Point<float>;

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
// Where they lie, and how loud they are
// ===========================================================================================================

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
  for (int i = 0; i < 100; ++i) scale.follow(PartialTable{}, 1.0F);
  CHECK(scale.zero_db_j() == LevelScale::kLeastJ);

  // A key's partials taken together: there the loudest key is 0 dB.
  energies = {};
  energies[40][2] = 3e-3F, energies[40][5] = 1e-3F, energies[87][0] = 4e-4F;
  const KeyLevels keys = key_energies(energies);
  CHECK((std::abs(keys[40] / 4e-3F - 1.0F) < 1e-6F && keys[87] == 4e-4F && keys[41] == 0.0F));
  scale.follow(keys, 0.033F);
  CHECK(scale.zero_db_j() == keys[40]);
  CHECK(std::abs(scale.db(keys[87]) + 10.0F) < 1e-3F);
}

// Claim: a key has a stem for each partial that it has, one beside the other and all on one line, as high as
// its level; the one under the pointer is told in numbers, by how much it lies over its multiple of the
// first, and without a pointer the first one is. The words of all of them have room in the column.
TEST_CASE("strings: the stems of one key", "[grand][window]") {
  PartialStems stems;
  stems.setSize(Column::kWidth, 7 * kRowHigh);
  LevelScale scale;
  PartialTable all{};
  all[7][0] = under(1.0F, 30.0F), all[7][1] = 1.0F, all[7][2] = under(1.0F, 61.0F);
  scale.follow(all, 0.033F);
  stems.show(7, {100.0F, 201.0F, 303.0F}, all[7], scale);
  CHECK((stems.key() == 7 && stems.partials() == 3));
  CHECK(std::abs(stems.stem(0).getLength() - 0.5F * stems.stem(1).getLength()) < 0.05F);
  CHECK((stems.stem(1).getLength() > 200.0F && stems.stem(2).getLength() == 0.0F));
  CHECK((stems.stem(0).getStartX() < stems.stem(1).getStartX() && stems.stem(0).getStartX() > kRowName));
  CHECK(stems.stem(0).getStartY() == stems.stem(1).getStartY());
  CHECK((stems.in_numbers(0) == "1  100.0 Hz" && stems.level_of(0) == utf8("\xe2\x88\x92") + "30"));
  CHECK((stems.in_numbers(1) == utf8("2  201.0 Hz  +8.6\xc2\xa2 over 2\xc3\x97") + "100.0" &&
         stems.level_of(1) == "0"));
  CHECK((stems.in_numbers(2) == utf8("3  303.0 Hz  +17.2\xc2\xa2 over 3\xc3\x97") + "100.0" &&
         stems.level_of(2).isEmpty()));

  for (int k = 0; k < kKeys; ++k) {
    CAPTURE(k);
    stems.show(k, at(pitches(), k), {}, scale);
    const int last = stems.partials() - 1;
    CHECK((last >= 1 && stems.stem(last).getStartX() < static_cast<float>(Column::kWidth)));
    float widest = 0.0F;
    for (int n = 0; n <= last; ++n)
      widest = std::max(widest, juce::GlyphArrangement::getStringWidth(mono(), stems.in_numbers(n)));
    CHECK(widest <= static_cast<float>(Column::kWidth) - kRowName);
  }
  stems.show(3, {}, {}, scale);
  CHECK((stems.partials() == 0 && stems.in_numbers(0) == utf8("doesn\xe2\x80\x99t play")));
}

// ===========================================================================================================
// From the audio thread to the window
// ===========================================================================================================

/// A piano that is asked for its partials: key k's partial n holds (k + 1) x 0.001 J / (n + 1) times `loud`.
/// And the clock of the block after which it is asked.
struct Asked {
  float loud = 1.0F;      ///< all of it
  std::vector<int> keys;  ///< who has been asked
  int stops = 0;          ///< how often it was told that somebody is going to ask
  double gone = 0.0;      ///< how much of the block's time is gone
  double each = 0.0;      ///< and how much of it a key takes
  /// GrandPiano::partial_energies() of it.
  void operator()(int key, std::span<double> to) {
    keys.push_back(key), gone += each;
    for (std::size_t n = 0; n < to.size(); ++n) to[n] = static_cast<double>(energy(key, static_cast<int>(n)));
  }
  /// One number of it.
  [[nodiscard]] float energy(int key, int n) const {
    return loud * 1e-3F * static_cast<float>(key + 1) / static_cast<float>(n + 1);
  }
  /// The keys asked since the last call are all 88, each once.
  [[nodiscard]] bool once_each() {
    std::sort(keys.begin(), keys.end());
    bool once = keys.size() == static_cast<std::size_t>(kKeys);
    for (int k = 0; once && k < kKeys; ++k) once = at(keys, k) == k;
    keys.clear();
    return once;
  }
};

// Claim: while nobody looks the piano is asked for nothing. A look buys one round over all keys, each once, a
// fifteenth of a second long, whether the blocks are short or long. When no block comes any more, the table
// is dark after 15 looks, and lit again as soon as one does. Without a sample rate nothing is asked. The
// piano is told before it is asked, and only then.
TEST_CASE("strings: the watch over the partials", "[grand][window]") {
  constexpr int kRound = 3200;  // samples at 48 kHz
  for (const int block : {16, 100, 480, 4096}) {
    CAPTURE(block);
    PartialWatch watch;
    Asked piano;
    PartialTable table{};
    const auto clock = [&piano] { return piano.gone; };  // it stands still
    const auto play = [&](int samples) {
      for (int done = 0; done < samples; done += block)
        watch.after_block(block, kRate, clock, [&piano] { ++piano.stops; }, std::ref(piano));
    };
    play(48000);
    CHECK((piano.keys.empty() && piano.stops == 0));
    watch.look(table);
    CHECK(table == PartialTable{});
    // A block at no rate has no length.
    watch.after_block(block, 0.0, clock, [&piano] { ++piano.stops; }, std::ref(piano));
    CHECK((piano.keys.empty() && piano.stops == 0));
    play(kRound / 2);
    CHECK(std::abs(static_cast<int>(piano.keys.size()) - kKeys / 2) <= 1 + kKeys * block / kRound);
    play(kRound / 2 + block);
    CHECK(piano.once_each());
    play(48000);  // nobody has looked again
    CHECK(piano.keys.empty());

    watch.look(table);
    bool right = true;
    for (int k = 0; k < kKeys; ++k)
      for (int n = 0; n < kPartials; ++n) right = right && at(at(table, k), n) == piano.energy(k, n);
    CHECK(right);
    piano.loud = 0.25F;
    play(kRound + block);
    CHECK(piano.once_each());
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

// Claim: no key is read after a block that has a quarter of its time left or less, and none after one whose
// reading has taken 3 % of that time. What is due comes later, each key once in a round, and never more than
// one round of it. A window that gets its keys slowly stays lit; one that gets none is dark after 15 looks,
// and lit again with the first key. The piano is told once before a block's keys, and not where none is read
// for want of time. Method: a clock of our own, on which a key takes what the case says, and
// a look before each block of 128 samples, after which 3.52 keys are due.
TEST_CASE("strings: the watch leaves a block its time", "[grand][window]") {
  PartialWatch watch;
  Asked piano;
  PartialTable table{};
  // How many keys are read after a block that has needed `gone` of its time, when a key takes `each`.
  const auto block = [&](double gone, double each) {
    const std::size_t before = piano.keys.size();
    piano.gone = gone, piano.each = each;
    watch.look(table);
    watch.after_block(
        128, kRate, [&piano] { return piano.gone; }, [&piano] { ++piano.stops; }, std::ref(piano));
    return static_cast<int>(piano.keys.size() - before);
  };
  CHECK(block(0.5, 0.0) == 3);
  CHECK(block(0.5, 0.0) == 4);
  CHECK(piano.stops == 2);
  CHECK(block(0.75, 0.0) == 0);
  CHECK(block(1.3, 0.0) == 0);
  CHECK(piano.stops == 2);
  CHECK(block(0.74, 0.004) == 3);  // at 0.740, 0.744 and 0.748
  CHECK(block(0.5, 0.02) == 2);    // at 0.50 and 0.52
  CHECK(block(0.5, 0.2) == 1);
  CHECK(block(0.0, 0.2) == 1);
  for (int i = 0; i < 100; ++i) CHECK(block(0.9, 0.0) == 0);
  CHECK(table == PartialTable{});
  CHECK(block(0.5, 0.0) == kKeys);  // of the 352 that were due
  CHECK(block(0.5, 0.0) == 3);
  CHECK(table != PartialTable{});

  watch.clear(), piano.keys.clear();
  (void)block(0.5, 0.05), (void)block(0.5, 0.05);
  bool lit = true;
  for (int i = 2; i < kKeys; ++i) lit = block(0.5, 0.05) == 1 && table != PartialTable{} && lit;
  CHECK(lit);
  CHECK(piano.once_each());
}

/// A piano that sounds on every key, in blocks of 128 samples, and no window but the test itself.
struct Chord {
  SettingsFile settings;                                ///< none
  std::unique_ptr<Grand> grand = make_grand(settings);  ///< the instance
  juce::AudioBuffer<float> buffer{2, 128};              ///< the block
  PartialTable table{};                                 ///< the last look's

  /// `render`: nobody waits for its blocks. Prepared as the tests do it, without JUCE's
  /// setRateAndBufferSizeDetails(), and every key struck, a tenth of a second ago.
  explicit Chord(bool render) {
    grand->setNonRealtime(render);
    grand->prepareToPlay(kRate, 128);
    juce::MidiBuffer all;
    for (int note = 21; note < 21 + kKeys; ++note)
      all.addEvent(juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(100)), note);
    play(all);
    for (int i = 0; i < 40; ++i) play({});
  }
  /// A block with these messages.
  void play(juce::MidiBuffer midi) { grand->processBlock(buffer, midi); }
  /// A look: how many keys are lit.
  int lit() {
    grand->look_at_partials(table);
    return static_cast<int>(std::count_if(table.begin(), table.end(), [](const auto& key) {
      return std::any_of(key.begin(), key.end(), [](float e) { return e > 0.0F; });
    }));
  }
};

// Claim: a look costs no block much: after one of 128 samples three keys are read or four, and all 88 only
// after a fifteenth of a second, also in a host that has not told JUCE its sample rate. Method: a piano that
// sounds on every key, in a render, so that the machine's speed does not count; how many keys are lit after
// each block that follows a look. (On 27 December 2026 all 88 were, in one block, and in the live runs every
// such block was late.)
TEST_CASE("strings: a few keys after each block", "[grand][window]") {
  Chord piano(true);
  CHECK(piano.lit() == 0);  // this is the first look
  int before = 0;
  int most = 0;
  int blocks = 0;
  for (; before < kKeys && blocks < 100; ++blocks) {
    piano.play({});
    const int now = piano.lit();
    most = std::max(most, now - before), before = now;
  }
  CHECK((most == 3 || most == 4));
  CHECK((blocks == 25 || blocks == 26));  // 88 keys, 3.52 a block
}

// Claim: after a block whose time is gone no key is read if somebody waits for it, and in a render they are.
// Method: blocks that are late on every machine, however quick or busy: of one sample, which plays 21 us,
// with a flood of controller messages that takes thirty times as long (M2 Pro). Four hundred of these
// after a look, and then one more with the host rendering. (The first form of this test looked for a flood
// that makes a block of 128 samples late. Where other programs held up three blocks in a row it was content
// with too small a one: seen on one of GitHub's Macs, 28 December 2026.)
TEST_CASE("strings: a late block reads no key", "[grand][window]") {
  Chord piano(false);
  juce::AudioBuffer<float> sample(2, 1);
  juce::MidiBuffer flood;
  flood.addEvent(juce::MidiMessage::controllerEvent(1, 3, 0), 0);
  for (int i = 0; i < 15; ++i) flood.data.addArray(juce::Array<juce::uint8>(flood.data));  // 32,768
  const auto play = [&] {
    juce::MidiBuffer midi = flood;
    piano.grand->processBlock(sample, midi);
  };
  CHECK(piano.lit() == 0);  // the first look
  for (int i = 0; i < 400; ++i) play();
  CHECK(piano.lit() == 0);
  piano.grand->setNonRealtime(true);
  play();
  CHECK(piano.lit() == 11);  // 401 blocks' worth: 88 keys fifteen times a second
}

// Claim: whichever part is open, the window has of a piano that is played exactly what the engine says each
// partial holds, and the two keys that were struck have more than any other; the stems are those of the key
// that was struck last, or of the one that the pointer is on, over the keys or in the figure. When all sound
// is cut off the window is dark, and so it is when no block comes any more.
TEST_CASE("strings: they light up as the piano plays", "[grand][window]") {
  constexpr int kLong = 4800;  // more than a round, so that a whole one comes after the block's end
  Window w;
  w.grand->setNonRealtime(true);  // a slow machine is to read them too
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
  for (int p = 0; p < kPartCount; ++p) {
    CAPTURE(p);
    editor.open(static_cast<Part>(p));
    editor.look();
    CHECK(energy(kE5) > 1e-6F);
    play(juce::MidiMessage::controllerEvent(1, 64, 0));
  }

  editor.open(Part::strings);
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

  const PartialStems& stems = editor.strings().stems();
  CHECK((stems.key() == kE2 && stems.stem(0).getLength() > 100.0F));
  const Point over(editor.keys().middle_of(3), static_cast<float>(editor.keys().getHeight()) - 60.0F);
  editor.keys().mouseMove(mouse(editor.keys(), over, over, 0));
  editor.look();
  CHECK(stems.key() == 3);
  editor.keys().mouseExit(mouse(editor.keys(), over, over, 0));
  editor.look();
  CHECK(stems.key() == kE2);

  play(juce::MidiMessage::allSoundOff(1));
  play(juce::MidiMessage::allSoundOff(1));
  editor.look();
  CHECK((dark() && stems.stem(0).getLength() == 0.0F));

  play(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(90)));
  editor.look();
  CHECK(energy(60 - 21) > 1e-6F);
  for (int i = 0; i <= PartialWatch::kPatience; ++i) editor.look();
  CHECK(dark());
}

}  // namespace
