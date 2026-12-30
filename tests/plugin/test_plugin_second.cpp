// -- Tests / The second piano in the plug-in: its sound, its files, its microphones, its window -------------
// OBJECT:    what BDSM Piano makes of a project that asks for the concert grand (piano_plugin.hpp, "The
//            piano"): its sound on each of the three soundboards; which files it takes from a folder with
//            both pianos' (board_files.hpp); what plays where some are missing, or at a high sample rate;
//            where the microphones stand at either piano (mic_setup.hpp); how its strings are tuned; what a
//            project keeps of all this, and what one means from before there was a choice; what the window
//            shows.
// INVARIANT: what these cases compare with is the engine alone, without JUCE, threads or files; the boards
//            and the files are made up, each piano's its own; nothing outside a temporary folder is read or
//            written.
// ENFORCED:  test (these cases), each with a TIMEOUT, those with threads RUN_SERIAL
//            (tests/plugin/CMakeLists.txt).
// SEE:       test_grand_piano.cpp and test_grand_piano_live.cpp (the engine's side: which piano it builds);
//            test_grand_microphones.cpp (both pianos' listed places); test_plugin_boards.cpp (the first
//            piano's full soundboard); test_plugin_window.cpp (both drawings); plugin_grand_fixture.hpp (the
//            boards, and what the cases compare with).

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/piano_params.hpp"

#include "key_tables.hpp"
#include "mic_setup.hpp"
#include "partial_stems.hpp"
#include "parts.hpp"
#include "piano_editor.hpp"
#include "piano_plugin.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_test_util.hpp"
#include "plugin_window_fixture.hpp"
#include "tuning_setup.hpp"

namespace {

namespace pp = bdsm::engine::piano::param;
using bdsm::kPianoModels;
using bdsm::PianoModel;
using bdsm::engine::GrandPiano;
using bdsm::engine::kConcertGrand;
using bdsm::engine::kSteinwayB;
using bdsm::engine::MicSpot;
using bdsm::engine::place_at;
using bdsm::engine::plan_of;
using bdsm::engine::usual_rig;
using bdsm::engine::piano::Soundboard;
using bdsm::plugin::PoolReport;
using bdsm::plugin::piano::kKeyA4;
using bdsm::plugin::piano::MicSetup;
using bdsm::plugin::piano::Part;
using bdsm::plugin::piano::partial_pitches;
using bdsm::plugin::piano::PartialStems;
using bdsm::plugin::piano::PartialTable;
using bdsm::plugin::piano::PianoEditor;
using bdsm::plugin::piano::Tuned;
using bdsm::plugin::piano::tuned_as;
using bdsm::plugin::piano::TuningSetup;
using bdsm::plugin::test::child;
using bdsm::plugin::test::Log;
using bdsm::plugin::test::param;
using bdsm::plugin::test::plain;
using bdsm::plugin::test::set_plain;
using bdsm::plugin::test::SettingsFile;
using bdsm::plugin::test::grand::alone;
using bdsm::plugin::test::grand::alone_heard;
using bdsm::plugin::test::grand::BoardFile;
using bdsm::plugin::test::grand::Folder;
using bdsm::plugin::test::grand::Grand;
using bdsm::plugin::test::grand::kBlock;
using bdsm::plugin::test::grand::kBlocks;
using bdsm::plugin::test::grand::kQuietDb;
using bdsm::plugin::test::grand::kRate;
using bdsm::plugin::test::grand::made_board;
using bdsm::plugin::test::grand::made_full_board;
using bdsm::plugin::test::grand::made_mics;
using bdsm::plugin::test::grand::make_grand;
using bdsm::plugin::test::grand::played;
using bdsm::plugin::test::grand::same_sound;
using bdsm::plugin::test::grand::Window;
using bdsm::plugin::test::grand::with_folder;

/// The grand of 211 cm, which a new project has, and the concert grand of 274 cm.
constexpr PianoModel kFirst = PianoModel::grand_211, kSecond = PianoModel::grand_274;

/// The full board's table of this piano for kRate, made once.
const std::vector<std::byte>& full(PianoModel model) {
  static std::array<std::vector<std::byte>, kPianoModels> files;
  std::vector<std::byte>& file = files[static_cast<std::size_t>(model)];
  if (file.empty()) file = made_full_board(kRate, true, model);
  return file;
}

/// Both pianos' files as a user has them: the first one's live board by itself, since a build may hold it,
/// and all the others in one folder.
struct Files {
  Files() {
    for (const PianoModel model : {kFirst, kSecond}) {
      const std::string name = model == kFirst ? "a-211" : "b-274";
      folder.write((name + "-live.bdsmt").c_str(), made_board(model));
      folder.write((name + "-blocks.bdsmt").c_str(), full(model));
      folder.write_pair(name, made_mics(model));
    }
  }
  /// An instance with all of them that is not prepared yet, whose project asks for these two.
  [[nodiscard]] std::unique_ptr<Grand> make(const SettingsFile& settings, PianoModel model,
                                            Soundboard soundboard) const {
    auto p = with_folder(settings, board, folder, soundboard);
    set_plain(param(*p, "piano"), static_cast<float>(model));
    return p;
  }
  const BoardFile board;  ///< the first piano's live board
  const Folder folder;    ///< the others
};

/// The project of `p` asks for this piano, as if a hand had chosen it, and the timer has seen it: so it is
/// built.
void change_to(Grand& p, PianoModel which) {
  set_plain(param(p, "piano"), static_cast<float>(which));
  p.watch_threads();
}
/// For this soundboard, likewise.
void change_to(Grand& p, Soundboard which) {
  set_plain(param(p, "soundboard"), static_cast<float>(which));
  p.watch_threads();
}
/// It asks for the second piano, whatever plays.
bool asks_for_second(Grand& p) { return plain(param(p, "piano")) == 1.0F; }

/// The performance from the engine alone on this piano, heard by the usual microphones at it, on its live
/// board or on its full one.
std::vector<float> heard_on(PianoModel model, Soundboard board) {
  std::span<const std::byte> table;
  if (board == Soundboard::full) table = full(model);
  return alone_heard(usual_rig(plan_of(model)), {}, table, kRate, nullptr, model);
}

/// `text` has these words in it.
bool has(std::string_view text, std::string_view words) { return text.find(words) != std::string_view::npos; }

/// The state of an instance, to look into.
juce::var state_of(const Grand& p) { return juce::JSON::parse(p.state_json()); }
/// What a state says of its microphones, as text.
juce::String mics_in(const juce::var& state) { return juce::JSON::toString(state["microphones"]); }

}  // namespace

// ===========================================================================================================
// What plays
// ===========================================================================================================

// Claim: a new project has the first piano. One that asks for the second has it once the timer has looked,
// on the simplified board without a file of its own; after it the first one sounds as if nothing had been.
// The window's line names the piano only if it is the second. Method: the samples against the engine alone,
// bit for bit.
TEST_CASE("BDSM Piano's second piano: on the simplified board", "[plugin][grand][second]") {
  SettingsFile settings;
  settings.write("off");
  const auto p = make_grand(settings);
  p->prepareToPlay(kRate, kBlock);
  const std::vector<float> first = alone(kRate, {}), second = alone(kRate, {{pp::piano, 1.0F}});
  CHECK_FALSE(same_sound(first, second));
  CHECK((p->model() == kFirst && !asks_for_second(*p)));
  CHECK(p->what_plays() == "the simplified soundboard");
  CHECK(same_sound(played(*p), first));
  change_to(*p, kSecond);
  CHECK(p->model() == kSecond);
  CHECK(p->what_plays() == "the grand of 274 cm, the simplified soundboard");
  CHECK(same_sound(played(*p), second));
  change_to(*p, kFirst);
  CHECK(p->model() == kFirst);
  CHECK(p->what_plays() == "the simplified soundboard");
  CHECK(same_sound(played(*p), first));
}

// Claim: on the computed boards the second piano has its own live board, its own full one and its own
// microphones' files, out of a folder with both pianos', by their content; the log names it, once, and a
// host that prepares again keeps it. After it the first piano sounds as if nothing had been. Method: the
// samples against the engine alone, bit for bit, on both boards of both pianos.
TEST_CASE("BDSM Piano's second piano: on its own soundboards", "[plugin][grand][second][board][full]") {
  SettingsFile settings;
  settings.write("off");
  const Files files;
  Log log;
  const auto p = files.make(settings, kFirst, Soundboard::live);
  p->prepareToPlay(kRate, kBlock);
  CHECK(has(log.take(), "BDSM Piano: the live soundboard, four microphones"));
  const std::vector<float> first = heard_on(kFirst, Soundboard::live);
  CHECK(same_sound(played(*p), first));

  change_to(*p, kSecond);
  CHECK(has(log.take(), "BDSM Piano: the grand of 274 cm, the live soundboard, four microphones"));
  REQUIRE((p->concrete_engine().on_live_board() && p->has_mics()));
  const std::vector<float> second = heard_on(kSecond, Soundboard::live);
  CHECK_FALSE(same_sound(first, second));
  CHECK(same_sound(played(*p), second));

  change_to(*p, Soundboard::full);
  CHECK(has(log.take(), "BDSM Piano: the grand of 274 cm, the full soundboard, four microphones"));
  REQUIRE(p->concrete_engine().on_full_board());
  const std::vector<float> all_of_it = heard_on(kSecond, Soundboard::full);
  CHECK_FALSE(same_sound(second, all_of_it));
  CHECK(same_sound(played(*p), all_of_it));
  const void* const piano = p->concrete_engine().full_piano();
  p->prepareToPlay(kRate, 2 * kBlock);
  CHECK((p->concrete_engine().full_piano() == piano && !has(log.take(), "soundboard")));
  CHECK(same_sound(played(*p), all_of_it));

  change_to(*p, kFirst);
  CHECK(has(log.take(), "BDSM Piano: the full soundboard, four microphones"));
  CHECK(same_sound(played(*p), heard_on(kFirst, Soundboard::full)));
  change_to(*p, Soundboard::live);
  CHECK(same_sound(played(*p), first));
}

// Claim: where the second piano's live board cannot be had the first one plays on, on the board that was
// asked for, as if nobody had asked; the window says which one plays and what is missing, and so does the
// log, once. Where its microphones' files or its full board's are missing, it plays on its live board, and no
// file of the other piano is blamed. A later prepare finds files that have come. The project keeps its
// choice all the while, and on the simplified board there is nothing to miss. Method: no folder; one with the
// first piano's files; then half of the second one's live board, all of it, its microphones' files and its
// full board, one after the other.
TEST_CASE("BDSM Piano's second piano: what is missing", "[plugin][grand][second][board][full]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  folder.write("a-211-live.bdsmt", made_board());
  folder.write("a-211-blocks.bdsmt", full(kFirst));
  folder.write_pair("a-211", made_mics());
  Log log;
  const auto p = with_folder(settings, board, folder, Soundboard::full);
  set_plain(param(*p, "piano"), 1.0F);
  const std::string where = folder.path().getFullPathName().toStdString();
  const auto prepared_says = [&](const std::string& line) {
    p->prepareToPlay(kRate, kBlock);
    CHECK(p->what_plays() == line);
    CHECK(has(log.take(), "BDSM Piano: " + line));
    CHECK(asks_for_second(*p));
  };

  p->set_board_folder(folder.path().getChildFile("none"));
  prepared_says(
      "the grand of 211 cm, the live soundboard, four microphones; no table of the full one, there is no "
      "folder " +
      where + "/none; no soundboard of the grand of 274 cm, there is no folder " + where + "/none");
  CHECK(same_sound(played(*p), heard_on(kFirst, Soundboard::live)));
  p->set_board_folder(folder.path());
  prepared_says(
      "the grand of 211 cm, the full soundboard, four microphones; no soundboard of the grand of "
      "274 cm in " +
      where);
  CHECK((p->model() == kFirst && p->mics() == MicSetup{}));
  CHECK(same_sound(played(*p), heard_on(kFirst, Soundboard::full)));
  p->prepareToPlay(kRate, kBlock);
  CHECK_FALSE(has(log.take(), "soundboard"));
  change_to(*p, Soundboard::simplified);
  CHECK((p->model() == kSecond && p->what_plays() == "the grand of 274 cm, the simplified soundboard"));
  set_plain(param(*p, "soundboard"), static_cast<float>(Soundboard::full));

  folder.write("b-274-live.bdsmt", std::span(made_board(kSecond)).first(made_board(kSecond).size() / 2));
  prepared_says(
      "the grand of 211 cm, the full soundboard, four microphones; no soundboard of the grand of "
      "274 cm, " +
      where + "/b-274-live.bdsmt cannot be read");
  folder.write("b-274-live.bdsmt", made_board(kSecond));
  prepared_says(
      "the grand of 274 cm, the live soundboard; no microphones to move, only other soundboards' "
      "files in " +
      where + ", and nothing else hears the full one");
  CHECK((p->model() == kSecond && !p->has_mics()));
  CHECK(same_sound(played(*p),
                   alone(kRate, {{pp::piano, 1.0F}, {pp::output_gain_db, kQuietDb}}, made_board(kSecond))));
  folder.write_pair("b-274", made_mics(kSecond));
  prepared_says(
      "the grand of 274 cm, the live soundboard, four microphones; no table of the full one for 48 "
      "kHz, only other soundboards' in " +
      where);
  CHECK(same_sound(played(*p), heard_on(kSecond, Soundboard::live)));
  folder.write("b-274-blocks.bdsmt", full(kSecond));
  prepared_says("the grand of 274 cm, the full soundboard, four microphones");
  CHECK(same_sound(played(*p), heard_on(kSecond, Soundboard::full)));
}

// Claim: above 48 kHz a live host hears the second piano too, on the simplified board, for which its files
// need not be there; a render has it on its own live board; and back at 48 kHz the project has all of what it
// asks for. Method: 96 kHz without a folder, then with both pianos' files.
TEST_CASE("BDSM Piano's second piano: at a high sample rate", "[plugin][grand][second][board][full]") {
  constexpr double kFast = 96000.0;
  SettingsFile settings;
  settings.write("off");
  const Files files;
  const auto p = files.make(settings, kSecond, Soundboard::full);
  p->set_board_folder(files.folder.path().getChildFile("none"));
  set_plain(param(*p, "output_gain_db"), 0.0F);
  p->prepareToPlay(kFast, kBlock);
  CHECK(p->what_plays() ==
        "the grand of 274 cm, the simplified soundboard: above 48 kHz the others are for renders only");
  CHECK(same_sound(played(*p), alone(kFast, {{pp::piano, 1.0F}})));
  p->set_board_folder(files.folder.path());
  p->setNonRealtime(true);
  p->prepareToPlay(kFast, kBlock);
  CHECK((p->model() == kSecond && p->concrete_engine().on_live_board() && p->has_mics()));
  CHECK(has(p->what_plays(),
            "the grand of 274 cm, the live soundboard, four microphones; no table of the "
            "full one for 96 kHz in "));
  p->setNonRealtime(false);
  p->prepareToPlay(kRate, kBlock);
  CHECK((p->model() == kSecond && p->concrete_engine().on_full_board()));
}

// Claim: on the plug-in's own threads the second piano gives the samples that it gives alone, on both
// computed boards, in a render and in the test mode of the live pool. Method: as for the first piano
// (test_plugin_boards.cpp): three participants on the offline pool, two on the real-time one with workers of
// the ordinary class.
TEST_CASE("BDSM Piano's second piano: on the plug-in's threads",
          "[plugin][pool][grand][second][board][full]") {
  const Files files;
  for (const Soundboard board : {Soundboard::live, Soundboard::full}) {
    const std::vector<float> want = heard_on(kSecond, board);
    for (const char* const mode : {"offline:3", "realtime-normal:2"}) {
      INFO(mode << ", soundboard " << static_cast<int>(board));
      SettingsFile settings;
      settings.write("", mode);
      const auto p = files.make(settings, kSecond, board);
      p->setNonRealtime(juce::String(mode).startsWith("offline"));
      p->prepareToPlay(kRate, kBlock);
      REQUIRE(p->concrete_engine().on_full_board() == (board == Soundboard::full));
      CHECK(same_sound(played(*p), want));
      const PoolReport r = p->thread_report();
      CHECK((r.blocks >= static_cast<std::uint64_t>(kBlocks) && p->engine().refused_blocks() == 0));
    }
  }
}

// ===========================================================================================================
// What a project keeps
// ===========================================================================================================

// Claim: at the second piano the microphones stand at its own listed places; one that a hand has put where
// no listed place is stays there. The project keeps them as a hand has left them: what it saves is the same
// whichever piano plays, and back at the first piano every number is the old one. What a hand does at the
// second piano is the project's from then on, and at the first one those at listed places are at its own.
// Method: the setup against the listed places of either piano, and the saved state.
TEST_CASE("BDSM Piano's second piano: its microphones", "[plugin][grand][second][mics]") {
  SettingsFile settings;
  settings.write("off");
  const auto p = make_grand(settings);
  MicSetup setup;
  setup.stand(2).at.place = {0.611, 0.5, 0.4};
  p->set_mics(setup);
  p->prepareToPlay(kRate, kBlock);
  CHECK(p->mics() == setup);
  const juce::String saved = mics_in(state_of(*p));
  change_to(*p, kSecond);
  MicSetup there = p->mics();
  CHECK((there == setup.at(kSecond) && there.piano == kSecond));
  CHECK(there.stand(0).at.place == place_at(MicSpot::hammers, -1, kConcertGrand).place);
  CHECK(there.stand(3).at.place == place_at(MicSpot::audience, 1, kConcertGrand).place);
  CHECK(there.stand(2) == setup.stand(2));
  CHECK((p->shape()->plan == kConcertGrand && mics_in(state_of(*p)) == saved));
  change_to(*p, kFirst);
  CHECK((p->mics() == setup && p->shape()->plan == kSteinwayB && mics_in(state_of(*p)) == saved));

  change_to(*p, kSecond);
  there.stand(0).at.place = {0.70, 0.45, 0.25};
  p->set_mics(there);
  CHECK((p->mics() == there && state_of(*p)["microphones"]["piano"].toString() == "274 cm"));
  change_to(*p, kFirst);
  CHECK(p->mics().stand(0).at.place == there.stand(0).at.place);
  CHECK(p->mics().stand(1).at.place == place_at(MicSpot::hammers, 1, kSteinwayB).place);
}

// Claim: a project from before there was a second piano is the first one's, on whatever an instance has
// played before, and sounds as it did; one that was saved with the second piano has it at once, with its
// microphones; and where the files are missing it is saved again as it came. Method: a state without a word
// of a piano; one of an instance that no host has prepared; the samples against the engine alone.
TEST_CASE("BDSM Piano's second piano: in a project", "[plugin][grand][second][board][B27]") {
  SettingsFile settings;
  settings.write("off");
  const Files files;
  const auto old = files.make(settings, kFirst, Soundboard::live);
  juce::var before = state_of(*old);
  for (const char* const part : {"params", "microphones"}) {
    REQUIRE(before[part].hasProperty("piano"));
    before[part].getDynamicObject()->removeProperty("piano");
  }
  const auto p = files.make(settings, kSecond, Soundboard::live);
  p->prepareToPlay(kRate, kBlock);
  REQUIRE(p->model() == kSecond);
  (void)played(*p);
  REQUIRE(p->load_state_json(juce::JSON::toString(before).toStdString()));
  CHECK((p->model() == kFirst && !asks_for_second(*p) && p->mics() == MicSetup{}));
  CHECK(same_sound(played(*p), heard_on(kFirst, Soundboard::live)));

  const auto from = files.make(settings, kSecond, Soundboard::live);
  juce::MemoryBlock state;
  from->getStateInformation(state);
  p->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
  CHECK((p->model() == kSecond && asks_for_second(*p)));
  CHECK(same_sound(played(*p), heard_on(kSecond, Soundboard::live)));

  const auto without = with_folder(settings, files.board, files.folder);
  without->set_board_folder(files.folder.path().getChildFile("none"));
  without->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
  without->prepareToPlay(kRate, kBlock);
  CHECK((without->model() == kFirst && without->concrete_engine().on_live_board()));
  CHECK(without->state_json() == from->state_json());
}

// Claim: the project's tuning is worked out on the strings of the piano that plays, whose octaves are
// stretched by as much as these strings need; the piano sounds so, and the window's chart hears it; and the
// other piano has the same tuning on its own strings. Method: an A4 of 432 Hz with stretched octaves, asked
// for before the first prepare; the samples against the engine alone.
TEST_CASE("BDSM Piano's second piano: its tuning", "[plugin][grand][second][tuning]") {
  SettingsFile settings;
  settings.write("off");
  TuningSetup setup;
  setup.a4_hz = 432.0, setup.stretch = 1.0;
  const Tuned first = tuned_as(setup, kRate), second = tuned_as(setup, kRate, kSecond);
  REQUIRE((first.tuning.has_value() && second.tuning.has_value()));
  CHECK(std::abs(first.cents[0] - second.cents[0]) > 1.0);
  const auto p = make_grand(settings);
  set_plain(param(*p, "piano"), 1.0F);
  REQUIRE(p->set_tuning(setup).empty());
  p->prepareToPlay(kRate, kBlock);
  CHECK((p->tuning() == setup && p->cents() == second.cents));
  CHECK(same_sound(played(*p), alone(kRate, {{pp::piano, 1.0F}}, {}, &*second.tuning)));
  change_to(*p, kFirst);
  CHECK((p->tuning() == setup && p->cents() == first.cents));
  CHECK(same_sound(played(*p), alone(kRate, {}, {}, &*first.tuning)));
}

// ===========================================================================================================
// The window
// ===========================================================================================================

// Claim: the menu at the top is the host's parameter, both ways. What the window shows is the piano that
// plays, not the one that is asked for: its shape, its listed places, how many strings it has and where their
// partials lie come once it is built. A window that is opened later has them from the start.
TEST_CASE("BDSM Piano's second piano: in the window", "[plugin][grand][second][window]") {
  Window w;
  /// The partials of A4 as the window has them, in words: they are as stiff as this piano's string is.
  const auto partials = [](const PartialStems& stems) {
    juce::StringArray all;
    for (int n = 0; n < stems.partials(); ++n) all.add(stems.in_numbers(n));
    return all;
  };
  const auto right = [&](const bdsm::PianoSpec& spec) {
    const PartialTable table = partial_pitches(spec);
    PartialStems stems;
    stems.show(kKeyA4, table[kKeyA4], {}, {});
    return partials(stems);
  };
  const juce::StringArray first = right(GrandPiano::standard_piano(kRate)),
                          second = right(GrandPiano::concert_piano(kRate));
  REQUIRE((first.size() > 10 && second.size() > 10 && first != second));
  auto& menu = child<juce::ComboBox>(w.editor, "Which piano it is");
  const auto shows = [&](PianoEditor& window, PianoModel model) {
    window.open(Part::strings);
    window.look();
    auto& spot = child<juce::ComboBox>(window.mics(), "A listed place");
    return window.stage().scene().piano->model == model && spot.getText() == "hammers" &&
           w.grand->mics().piano == model &&
           partials(window.strings().stems()) == (model == kFirst ? first : second) &&
           window.foot()[1].endsWith(model == kFirst ? " of 236" : " of 243");
  };
  w.grand->prepareToPlay(kRate, kBlock);
  CHECK((menu.getText() == "Grand, 211 cm" && shows(w.editor, kFirst)));
  menu.setSelectedItemIndex(1, juce::sendNotificationSync);
  CHECK((asks_for_second(*w.grand) && shows(w.editor, kFirst)));
  w.grand->watch_threads();
  CHECK(shows(w.editor, kSecond));
  const std::unique_ptr<juce::AudioProcessorEditor> later{w.grand->createEditor()};
  CHECK(shows(dynamic_cast<PianoEditor&>(*later), kSecond));
  set_plain(param(*w.grand, "piano"), 0.0F);
  CHECK(menu.getText() == "Grand, 211 cm");
  w.grand->watch_threads();
  CHECK(shows(w.editor, kFirst));
}
