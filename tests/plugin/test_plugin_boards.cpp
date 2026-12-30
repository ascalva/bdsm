// -- Tests / The full soundboard in the plug-in: its tables, what plays without them, what helps ------------
// OBJECT:    what BDSM Piano makes of a project that asks for the full soundboard (piano_plugin.hpp, "The
//            soundboard"): which table it takes from a folder of many (board_files.hpp); what plays where the
//            table or the microphones' files are missing, or where the sample rate is too high; what a
//            project keeps of it; what the window sees of its strings; and what it is told that could be
//            better (advice()).
// INVARIANT: what these cases compare with is the engine alone, without JUCE, threads or files; the boards
//            and the files are made up; nothing outside a temporary folder is read or written.
// ENFORCED:  test (these cases), each with a TIMEOUT, those with threads RUN_SERIAL
//            (tests/plugin/CMakeLists.txt).
// SEE:       test_full_grand.cpp (the engine's side: whether the sound is right); test_plugin_grand.cpp (the
//            two smaller soundboards); test_plugin_tuning.cpp (another tuning while it plays);
//            plugin_grand_fixture.hpp (the boards, and what the cases compare with).

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numeric>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/engine/full_grand.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/piano_params.hpp"

#include "board_files.hpp"
#include "grand_full_fixture.hpp"
#include "key_tables.hpp"
#include "look.hpp"
#include "piano_editor.hpp"
#include "piano_plugin.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_test_util.hpp"

namespace {

using bdsm::engine::usual_rig;
using bdsm::engine::piano::Soundboard;
using bdsm::plugin::PoolReport;
using bdsm::plugin::piano::mono;
using bdsm::plugin::piano::PartialTable;
using bdsm::plugin::piano::PianoEditor;
using bdsm::plugin::test::Environment;
using bdsm::plugin::test::Log;
using bdsm::plugin::test::param;
using bdsm::plugin::test::plain;
using bdsm::plugin::test::set_plain;
using bdsm::plugin::test::SettingsFile;
using bdsm::plugin::test::grand::alone_heard;
using bdsm::plugin::test::grand::BoardFile;
using bdsm::plugin::test::grand::Folder;
using bdsm::plugin::test::grand::Grand;
using bdsm::plugin::test::grand::kBlock;
using bdsm::plugin::test::grand::kBlocks;
using bdsm::plugin::test::grand::kRate;
using bdsm::plugin::test::grand::made_board;
using bdsm::plugin::test::grand::made_full_board;
using bdsm::plugin::test::grand::made_mics;
using bdsm::plugin::test::grand::played;
using bdsm::plugin::test::grand::same_sound;
using bdsm::plugin::test::grand::Transport;
using bdsm::plugin::test::grand::with_folder;

/// The full board's table for kRate, made once.
const std::vector<std::byte>& ours() {
  static const std::vector<std::byte> file = made_full_board();
  return file;
}

/// The project of `p` asks for this board, as if a hand had chosen it.
void ask_for(Grand& p, Soundboard which) { set_plain(param(p, "soundboard"), static_cast<float>(which)); }
/// It asks for the full one.
bool asks_for_full(Grand& p) { return plain(param(p, "soundboard")) == static_cast<float>(Soundboard::full); }

/// `text` has these words in it.
bool has(std::string_view text, std::string_view words) { return text.find(words) != std::string_view::npos; }

}  // namespace

// ===========================================================================================================
// What plays
// ===========================================================================================================

// Claim: a project that asks for the full soundboard has it, heard by the project's four microphones, if its
// table for the host's sample rate lies in the folder, whatever else lies there; the log says so once, and a
// host that prepares again keeps the piano. The live board after it sounds as if nothing had been, and so
// does the full one after that. Method: the samples against the engine alone, bit for bit; before the right
// table in the folder, by their names, a file that is no table, the live board's, the same soundboard's for
// another sample rate, and one of another soundboard.
TEST_CASE("BDSM Piano's full soundboard: a host hears it", "[plugin][grand][board][full]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  folder.write_pair("mine", made_mics());
  folder.write("a.bdsmt", std::as_bytes(std::span("no table")));
  folder.write("b.bdsmt", made_board());
  folder.write("c.bdsmt", made_full_board(44100.0));
  folder.write("d.bdsmt", made_full_board(kRate, false));
  folder.write("e.bdsmt", ours());
  Log log;
  const auto p = with_folder(settings, board, folder, Soundboard::full);
  p->prepareToPlay(kRate, kBlock);
  CHECK(has(log.take(), "BDSM Piano: the full soundboard, four microphones"));
  REQUIRE((p->concrete_engine().on_full_board() && !p->concrete_engine().on_live_board() && p->has_mics()));
  const std::vector<float> full = alone_heard(usual_rig(), {}, ours());
  const std::vector<float> live = alone_heard(usual_rig());
  CHECK_FALSE(same_sound(full, live));
  CHECK(same_sound(played(*p), full));

  const void* const piano = p->concrete_engine().full_piano();
  p->prepareToPlay(kRate, 2 * kBlock);
  CHECK((p->concrete_engine().full_piano() == piano && !has(log.take(), "soundboard")));
  CHECK(same_sound(played(*p), full));

  ask_for(*p, Soundboard::live);
  p->watch_threads();
  CHECK((p->concrete_engine().on_live_board() && !p->concrete_engine().on_full_board()));
  CHECK(has(log.take(), "BDSM Piano: the live soundboard, four microphones"));
  CHECK(same_sound(played(*p), live));
  ask_for(*p, Soundboard::full);
  p->watch_threads();
  CHECK(same_sound(played(*p), full));
}

// Claim: the window's picture of the partials lives on the full soundboard as on the others: the two keys
// that were struck are lit, and no other has a hundredth of what the weaker of them holds. Method: a render,
// whose blocks have time for every key, for a round after the look.
TEST_CASE("BDSM Piano's full soundboard: the window sees its partials", "[plugin][grand][board][full]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  folder.write_pair("mine", made_mics());
  folder.write("mine-48k.bdsmt", ours());
  const auto p = with_folder(settings, board, folder, Soundboard::full);
  p->setNonRealtime(true);
  p->prepareToPlay(kRate, kBlock);
  REQUIRE(p->concrete_engine().on_full_board());
  juce::AudioBuffer<float> buffer(2, kBlock);
  juce::MidiBuffer chord;
  for (const int note : {40, 76}) chord.addEvent(juce::MidiMessage::noteOn(1, note, 0.7F), 0);
  auto table = std::make_unique<PartialTable>();
  p->processBlock(buffer, chord);
  p->look_at_partials(*table);
  CHECK(*table == PartialTable{});
  juce::MidiBuffer nothing;
  for (int b = 0; b < 30; ++b) p->processBlock(buffer, nothing);
  p->look_at_partials(*table);
  const auto held = [&](int note) {
    const auto& key = (*table)[static_cast<std::size_t>(note - bdsm::PianoSpec::kLowestNote)];
    return std::accumulate(key.begin(), key.end(), 0.0F);
  };
  CHECK((held(40) > 1e-6F && held(76) > 1e-6F));
  for (int note = 21; note <= 108; ++note) {
    CAPTURE(note);
    CHECK((note == 40 || note == 76 || held(note) < 0.01F * std::min(held(40), held(76))));
  }
}

// Claim: every sample rate has a table of its own, and the piano the right one after each prepare. Above
// 48 kHz a live host hears the simplified board, and a render the largest that there is at its rate; what
// plays and why is said, and the project keeps its choice. Method: tables for 44.1 and 48 kHz, and four
// prepares; the samples at 44.1 kHz against the engine alone.
TEST_CASE("BDSM Piano's full soundboard: at other sample rates", "[plugin][grand][board][full]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  folder.write_pair("mine", made_mics());
  const std::vector<std::byte> slower = made_full_board(44100.0);
  folder.write("mine-44.1k.bdsmt", slower);
  folder.write("mine-48k.bdsmt", ours());
  const auto p = with_folder(settings, board, folder, Soundboard::full);
  p->prepareToPlay(44100.0, kBlock);
  REQUIRE(p->concrete_engine().on_full_board());
  CHECK(same_sound(played(*p), alone_heard(usual_rig(), {}, slower, 44100.0)));

  p->prepareToPlay(96000.0, kBlock);
  CHECK((!p->concrete_engine().on_full_board() && !p->concrete_engine().on_live_board() && !p->has_mics()));
  CHECK(has(p->what_plays(), "the simplified soundboard: above 48 kHz"));
  p->setNonRealtime(true);
  p->prepareToPlay(96000.0, kBlock);
  CHECK((p->concrete_engine().on_live_board() && p->has_mics()));
  CHECK(
      has(p->what_plays(), "the live soundboard, four microphones; no table of the full one for 96 kHz in "));
  p->setNonRealtime(false);
  p->prepareToPlay(kRate, kBlock);
  CHECK((p->concrete_engine().on_full_board() && asks_for_full(*p)));
  CHECK(p->what_plays() == "the full soundboard, four microphones");
}

// Claim: where the full board's table cannot be had the live board plays, with its four microphones, and the
// log says once what is missing; where the microphones' files cannot, the live board plays with its own two.
// A later prepare finds files that have come. The project keeps its choice. Method: no folder, one with
// nothing but the microphones' files, with another soundboard's table, with half of one, with the right one;
// then the environment's folder, and no microphones.
TEST_CASE("BDSM Piano's full soundboard: what is missing", "[plugin][grand][board][full]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  folder.write_pair("mine", made_mics());
  Log log;
  const auto p = with_folder(settings, board, folder, Soundboard::full);
  const auto live_plays_and_says = [&](std::string_view what) {
    p->prepareToPlay(kRate, kBlock);
    const std::string line = log.take();
    INFO(line);
    CHECK((has(line, "the live soundboard, four microphones; no table of the full one") && has(line, what)));
    CHECK((has(p->what_plays(), what) && p->concrete_engine().on_live_board() && p->has_mics()));
    CHECK(asks_for_full(*p));
  };
  p->set_board_folder(folder.path().getChildFile("not there"));
  live_plays_and_says(", there is no folder ");
  CHECK(same_sound(played(*p), alone_heard(usual_rig())));
  p->prepareToPlay(kRate, kBlock);
  CHECK_FALSE(has(log.take(), "soundboard"));
  p->set_board_folder(folder.path());
  live_plays_and_says(" for 48 kHz in ");
  folder.write("another.bdsmt", made_full_board(kRate, false));
  live_plays_and_says(" for 48 kHz, only other soundboards' in ");
  folder.write("half.bdsmt", std::span(ours()).first(ours().size() / 2));
  live_plays_and_says("half.bdsmt cannot be read (the file)");
  folder.write("mine.bdsmt", ours());
  p->prepareToPlay(kRate, kBlock);
  CHECK((p->concrete_engine().on_full_board() && has(log.take(), "the full soundboard, four microphones")));

  const Environment path("BDSM_PIANO_BOARD_FILES", folder.path().getFullPathName().toRawUTF8());
  const auto q = with_folder(settings, board, folder, Soundboard::full);
  q->set_board_folder({});
  q->prepareToPlay(kRate, kBlock);
  CHECK(q->concrete_engine().on_full_board());
  q->releaseResources();

  const auto r = with_folder(settings, board, folder, Soundboard::full);
  r->set_mic_folder(folder.path().getChildFile("not there"));
  (void)log.take();
  r->prepareToPlay(kRate, kBlock);
  CHECK((r->concrete_engine().on_live_board() && !r->has_mics() && asks_for_full(*r)));
  const std::string line = log.take();
  CHECK(has(line, "BDSM Piano: the live soundboard; no microphones to move, there is no folder "));
  CHECK(has(line, ", and nothing else hears the full one"));
}

// Claim: a table that is the soundboard's, but on which the engine cannot build this piano, costs the full
// board only: the live one plays with its four microphones, and the log says it. Method: a table without
// places for most of the strings.
TEST_CASE("BDSM Piano's full soundboard: a table that the engine refuses", "[plugin][grand][board][full]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  folder.write_pair("mine", made_mics());
  folder.write("three-keys.bdsmt",
               bdsmtest::grand_full::of_one_board(
                   bdsmtest::grand_full::full_board_for(std::array{24, 36, 60}, kRate), made_board()));
  Log log;
  const auto p = with_folder(settings, board, folder, Soundboard::full);
  p->prepareToPlay(kRate, kBlock);
  CHECK((p->concrete_engine().prepared() && p->concrete_engine().on_live_board() && p->has_mics()));
  CHECK(has(log.take(), "the live soundboard, four microphones; the full one's table is refused"));
  CHECK(same_sound(played(*p), alone_heard(usual_rig())));
}

// Claim: a project that asks for the full board is saved with that, and an instance that plays another one
// has it as soon as it has loaded the project: a render that begins right after is on it from its first
// sample on. Method: the state of an instance that no host has prepared, loaded into one that plays; the
// samples, as above.
TEST_CASE("BDSM Piano's full soundboard: a saved project", "[plugin][grand][board][full][B27]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  folder.write_pair("mine", made_mics());
  folder.write("mine.bdsmt", ours());
  const auto a = with_folder(settings, board, folder, Soundboard::full);
  juce::MemoryBlock state;
  a->getStateInformation(state);
  const auto b = with_folder(settings, board, folder, Soundboard::live);
  b->prepareToPlay(kRate, kBlock);
  (void)played(*b);
  b->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
  CHECK((asks_for_full(*b) && b->concrete_engine().on_full_board()));
  CHECK(same_sound(played(*b), alone_heard(usual_rig(), {}, ours())));
}

// Claim: on the plug-in's own threads the piano gives the samples that it gives alone, for a render to a file
// and in the test mode of the live pool, in one group of threads, of which every block gets all. Method:
// three participants on the offline pool, two on the real-time one with workers of the ordinary class (if
// none came a tenth of a second too late, after which the live pool plays on without its workers).
TEST_CASE("BDSM Piano's full soundboard: on the plug-in's threads", "[plugin][pool][grand][board][full]") {
  const BoardFile board;
  const Folder folder;
  folder.write_pair("mine", made_mics());
  folder.write("mine.bdsmt", ours());
  const std::vector<float> want = alone_heard(usual_rig(), {}, ours());
  for (const char* const mode : {"offline:3", "realtime-normal:2"}) {
    INFO(mode);
    SettingsFile settings;
    settings.write("", mode);
    const auto p = with_folder(settings, board, folder, Soundboard::full);
    p->setNonRealtime(juce::String(mode).startsWith("offline"));
    p->prepareToPlay(kRate, kBlock);
    REQUIRE(p->concrete_engine().on_full_board());
    CHECK(same_sound(played(*p), want));
    const PoolReport r = p->thread_report();
    if (r.too_late == 0) CHECK(r.full == r.blocks);
    CHECK(r.blocks >= static_cast<std::uint64_t>(kBlocks));
    CHECK((r.plan.ahead == 0 && r.ahead_blocks == 0 && p->engine().refused_blocks() == 0));
  }
}

// ===========================================================================================================
// What the window is told beside it
// ===========================================================================================================

/// The line at the top of a new window of this instance's.
struct TopLine {
  juce::String says;  ///< its words
  juce::String tip;   ///< and all that there is to say
};
/// It has to have room for its words: checked where the window's letters are the system's own, on macOS; a
/// test machine with Linux may have wider ones.
TopLine top_line(Grand& p) {
  const std::unique_ptr<juce::AudioProcessorEditor> window{p.createEditor()};
  auto& editor = dynamic_cast<PianoEditor&>(*window);
  editor.look();
  for (juce::Component* const child : editor.getChildren()) {
    auto* const line = dynamic_cast<juce::SettableTooltipClient*>(child);
    if (line == nullptr || !line->getTooltip().startsWith("Plays: ")) continue;
#if JUCE_MAC
    INFO(editor.says().toStdString() << ", in " << child->getWidth() << " points");
    CHECK(juce::GlyphArrangement::getStringWidth(mono(), editor.says()) <=
          static_cast<float>(child->getWidth()));
#endif
    return {editor.says(), line->getTooltip()};
  }
  return {};
}

// Claim: on the full board the piano sleeps after a prepare for the tenth of a second in which its threads
// come, even if the transport runs, so that the audio thread is not alone with an awake one; then it wakes by
// itself, even if the transport stands, so that the first chord finds it awake. That holds for a new piano
// and for one that a later prepare keeps. In a render it sleeps on. Method: blocks of silence after a
// prepare, and whether the piano sleeps in the middle of that time, a tenth of a second later and another one
// later.
TEST_CASE("BDSM Piano's full soundboard: awake before the first chord", "[plugin][grand][board][full]") {
  const BoardFile board;
  const Folder folder;
  folder.write_pair("mine", made_mics());
  folder.write("mine.bdsmt", ours());
  SettingsFile settings;
  settings.write("off");
  Transport transport;  // it outlives the instance
  const auto p = with_folder(settings, board, folder, Soundboard::full);
  p->setPlayHead(&transport);
  juce::AudioBuffer<float> buffer(2, kBlock);
  juce::MidiBuffer none;
  const auto asleep_after = [&](double seconds) {
    for (int b = 0; b < static_cast<int>(seconds * kRate) / kBlock; ++b) p->processBlock(buffer, none);
    return p->concrete_engine().full_piano()->asleep();
  };
  for (const bool runs : {true, false}) {
    transport.runs = runs;
    p->prepareToPlay(kRate, kBlock);
    REQUIRE(p->concrete_engine().on_full_board());
    CHECK(asleep_after(0.5 * Grand::kThreadsS));
    CHECK_FALSE(asleep_after(Grand::kThreadsS));
    CHECK_FALSE(asleep_after(Grand::kThreadsS));
  }
  p->setNonRealtime(true);
  p->prepareToPlay(kRate, kBlock);
  CHECK(asleep_after(3.0 * Grand::kThreadsS));
}

// Claim: the window hears that the board needs more threads than it has, and if it has them that the host's
// buffers are short for it; on the full board also that the dampers or the felt have been turned since it was
// built; of all this only the gravest, nothing on the simplified board or in a render, and nothing once it is
// mended. The board stays what it is. The window's line at the top says it instead of what plays, and has
// room for the longest of them; its tip says both. Method: the timer's look after blocks of several lengths,
// with one thread, and with five from the test mode; a window each time.
TEST_CASE("BDSM Piano's full soundboard: what could be better", "[plugin][pool][grand][board][full]") {
  const BoardFile board;
  const Folder folder;
  folder.write_pair("mine", made_mics());
  folder.write("mine.bdsmt", ours());
  const auto advice_after = [](Grand& p, int samples) {
    juce::AudioBuffer<float> buffer(2, samples);
    juce::MidiBuffer none;
    for (int b = 0; b < 4; ++b) p.processBlock(buffer, none);
    p.watch_threads();
    const std::string advice = p.advice();
    const TopLine line = top_line(p);
    CAPTURE(advice, line.says.toStdString(), line.tip.toStdString());
    if (advice.empty())
      CHECK((line.says.isNotEmpty() && line.tip.endsWith(line.says)));
    else
      CHECK((line.says == juce::String(advice) && line.tip.endsWith(". " + line.says)));
    return advice;
  };
  {
    SettingsFile settings;
    settings.write("off");
    const auto p = with_folder(settings, board, folder, Soundboard::full);
    CHECK(p->advice().empty());
    p->prepareToPlay(kRate, kBlock);
    CHECK(advice_after(*p, 16) == "It needs 5 threads and has 1");
    CHECK(p->concrete_engine().on_full_board());
    p->setNonRealtime(true);
    CHECK(advice_after(*p, 16).empty());
    p->setNonRealtime(false);
    ask_for(*p, Soundboard::simplified);
    p->watch_threads();  // prepares it
    CHECK(advice_after(*p, 16).empty());
  }
  SettingsFile settings;
  settings.write("", "offline:5");
  const auto p = with_folder(settings, board, folder, Soundboard::full);
  p->prepareToPlay(kRate, kBlock);
  CHECK(advice_after(*p, 16) == "Buffers of 16 samples are short for it: better 32");
  p->watch_threads();
  CHECK_FALSE(p->advice().empty());  // no block came since
  CHECK(advice_after(*p, 32).empty());
  set_plain(param(*p, "una_corda_felt_scale"), 0.8F);
  CHECK(advice_after(*p, 128) == "A new felt is heard after the next change of soundboard");
  set_plain(param(*p, "damper_strength_scale"), 2.0F);
  CHECK(advice_after(*p, 128) == "New dampers are heard after the next change of soundboard");
  const auto strength = [&p] { return p->concrete_engine().full_piano()->spec().damper_strength; };
  const double before = strength();
  p->prepareToPlay(kRate, kBlock);
  CHECK((advice_after(*p, 128).empty() && strength() == 2.0 * before));
  ask_for(*p, Soundboard::live);
  p->watch_threads();
  CHECK(advice_after(*p, 128) == "Buffers of 128 samples are short for it: better 256");
  CHECK(advice_after(*p, 256).empty());
}

// ===========================================================================================================
// Where the files lie
// ===========================================================================================================

// Claim: the folders in a bundle lie in its Resources, on either system. Method: the two layouts of a VST3.
TEST_CASE("BDSM Piano's full soundboard: the folders in a bundle", "[plugin][grand][board][full]") {
  using bdsm::plugin::piano::folder_in_bundle;
  using bdsm::plugin::piano::kBoardFolder;
  using bdsm::plugin::piano::kMicFolder;
  const juce::File contents =
      juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Piano.vst3/Contents");
  for (const char* const code : {"MacOS/Piano", "x86_64-linux/Piano.so"}) {
    CHECK(folder_in_bundle(contents.getChildFile(code), kBoardFolder) ==
          contents.getChildFile("Resources/Soundboards"));
    CHECK(folder_in_bundle(contents.getChildFile(code), kMicFolder) ==
          contents.getChildFile("Resources/Microphones"));
  }
}
