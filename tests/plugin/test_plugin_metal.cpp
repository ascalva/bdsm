// -- Tests / BDSM Piano: the metal in the bass and its switch -----------------------------------------------
// OBJECT:    the parameter `metal` in the plug-in: which of the full board's tables plays and which pair of
//            the microphones' files hears it, where either is missing or refused, a saved project, a render,
//            and the window's switch.
// INVARIANT: the files are made up, for the strings of the real pianos, in folders of the tests' own. No test
//            has threads of its own or reads a table of record.
// ENFORCED:  by construction.
// SEE:       board_files.hpp and mic_files.hpp (which file is the right one); piano_plugin.hpp (the overview:
//            when the choice acts); plugin_grand_fixture.hpp (the instances and the files);
//            test_full_grand.cpp (the metal in the engine).
//
// What is held against what. As in the full board's own cases: the plug-in's samples are held against the
// same engine alone, bit for bit. The full board has two tables here, one that brings the metal and one that
// doesn't, and the microphones two pairs of files, one that knows of it and one that doesn't.

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/piano_params.hpp"

#include "engine_processor.hpp"
#include "grand_full_fixture.hpp"
#include "parts.hpp"
#include "piano_editor.hpp"
#include "piano_plugin.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_test_util.hpp"
#include "plugin_window_fixture.hpp"

namespace {

using bdsm::PianoModel;
using bdsm::engine::plan_of;
using bdsm::engine::usual_rig;
using bdsm::engine::piano::Soundboard;
using bdsm::plugin::piano::Part;
using bdsm::plugin::test::child;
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
using bdsm::plugin::test::grand::kRate;
using bdsm::plugin::test::grand::made_board;
using bdsm::plugin::test::grand::made_full_board;
using bdsm::plugin::test::grand::made_mics;
using bdsm::plugin::test::grand::make_grand;
using bdsm::plugin::test::grand::played;
using bdsm::plugin::test::grand::same_sound;
using bdsm::plugin::test::grand::Window;
using bdsm::plugin::test::grand::with_folder;

constexpr PianoModel kFirst = PianoModel::grand_211, kSecond = PianoModel::grand_274;

/// The full board's table of this piano for kRate, with the metal in the bass or without it.
std::vector<std::byte> table(bool metal, PianoModel model = kFirst) {
  return made_full_board(kRate, true, model, metal);
}

/// The lines that tell which of the two plays.
constexpr const char* kWith = "the full soundboard with the metal in the bass, four microphones";
constexpr const char* kWithout = "the full soundboard, four microphones";

/// All files of the first piano, the ones that know nothing of the metal first, by their names.
struct Files {
  Files() {
    folder.write_pair("a-old", made_mics());
    folder.write_pair("b-new", made_mics(kFirst, true));
    folder.write("c-old-blocks.bdsmt", table(false));
    folder.write("d-new-blocks.bdsmt", table(true));
  }
  /// An instance that is not prepared yet, whose project asks for the full board, with the metal or not.
  [[nodiscard]] std::unique_ptr<Grand> make(const SettingsFile& settings, bool metal) const {
    auto p = with_folder(settings, board, folder, Soundboard::full);
    set_plain(param(*p, "metal"), metal ? 1.0F : 0.0F);
    return p;
  }
  const BoardFile board;  ///< the live board
  const Folder folder;    ///< the others
};

/// The project of `p` asks for the metal, or not, as if a hand had chosen it, and the timer has seen it.
void change_to(Grand& p, bool metal) {
  set_plain(param(p, "metal"), metal ? 1.0F : 0.0F);
  p.watch_threads();
}
/// It asks for it, whatever plays.
bool asks_for_metal(Grand& p) { return plain(param(p, "metal")) == 1.0F; }

/// `text` has these words in it.
bool has(std::string_view text, std::string_view words) { return text.find(words) != std::string_view::npos; }

}  // namespace

// ===========================================================================================================
// What plays
// ===========================================================================================================

// Claim: a new project asks for the metal, and has it on the full board if the files are there; the log says
// so once, and a host that prepares again keeps the piano. Without it the piano sounds as it did before
// there was the choice, to the last bit, though the microphones' newer files stay in use; and with it again
// as before. Method: the samples against the engine alone, which has the older files where the metal is off.
TEST_CASE("BDSM Piano's metal in the bass: a host hears it", "[plugin][grand][board][full][metal]") {
  SettingsFile settings;
  settings.write("off");
  CHECK(asks_for_metal(*make_grand(settings)));
  const Files files;
  Log log;
  const auto p = files.make(settings, true);
  p->prepareToPlay(kRate, kBlock);
  CHECK(has(log.take(), std::string("BDSM Piano: ") + kWith));
  REQUIRE((p->concrete_engine().on_full_board() && p->concrete_engine().has_metal() && p->has_mics()));
  const std::vector<float> with = alone_heard(usual_rig(), {}, table(true)),
                           without = alone_heard(usual_rig(), {}, table(false));
  CHECK_FALSE(same_sound(with, without));
  CHECK(same_sound(played(*p), with));
  const void* const piano = p->concrete_engine().full_piano();
  p->prepareToPlay(kRate, 2 * kBlock);
  CHECK((p->concrete_engine().full_piano() == piano && !has(log.take(), "soundboard")));
  CHECK(same_sound(played(*p), with));

  change_to(*p, false);
  CHECK((p->what_plays() == kWithout && has(log.take(), std::string("BDSM Piano: ") + kWithout)));
  CHECK((p->concrete_engine().on_full_board() && !p->concrete_engine().has_metal()));
  CHECK(same_sound(played(*p), without));
  change_to(*p, true);
  CHECK(p->what_plays() == kWith);
  CHECK(same_sound(played(*p), with));
}

// Claim: the second piano has it as well, from files of its own. Method: both pianos' files in one folder;
// the samples on the second one, with the metal and without, against the engine alone.
TEST_CASE("BDSM Piano's metal in the bass: on the second piano",
          "[plugin][grand][second][board][full][metal]") {
  SettingsFile settings;
  settings.write("off");
  const Files files;
  files.folder.write("e-274-live.bdsmt", made_board(kSecond));
  files.folder.write_pair("f-274-new", made_mics(kSecond, true));
  files.folder.write("g-274-old-blocks.bdsmt", table(false, kSecond));
  files.folder.write("h-274-new-blocks.bdsmt", table(true, kSecond));
  const auto p = files.make(settings, true);
  set_plain(param(*p, "piano"), 1.0F);
  p->prepareToPlay(kRate, kBlock);
  for (const bool metal : {true, false}) {
    CAPTURE(metal);
    if (!metal) change_to(*p, false);
    REQUIRE((p->model() == kSecond && p->concrete_engine().has_metal() == metal));
    CHECK(p->what_plays() == std::string("the grand of 274 cm, ") + (metal ? kWith : kWithout));
    CHECK(same_sound(played(*p), alone_heard(usual_rig(plan_of(kSecond)), {}, table(metal, kSecond), kRate,
                                             nullptr, kSecond)));
  }
}

// Claim: where the metal cannot be had the full board plays without it, the window and the log say why, and a
// host that prepares again keeps the piano; a later prepare finds the files that have come. The project keeps
// its choice. Without its wish nobody hears of the metal. Method: the files that a user of an earlier build
// has; then the microphones' newer ones, and then the newer table.
TEST_CASE("BDSM Piano's metal in the bass: what is missing", "[plugin][grand][board][full][metal]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  folder.write_pair("a-old", made_mics());
  folder.write("c-old-blocks.bdsmt", table(false));
  const std::string where = folder.path().getFullPathName().toStdString();
  Log log;
  const auto p = with_folder(settings, board, folder, Soundboard::full);
  p->prepareToPlay(kRate, kBlock);
  CHECK(p->what_plays() == kWithout);
  const std::vector<float> without = alone_heard(usual_rig(), {}, table(false));
  (void)log.take();
  set_plain(param(*p, "metal"), 1.0F);
  for (const std::string& why : {std::string("the microphones' files know nothing of it"),
                                 "no table with it for 48 kHz in " + where}) {
    INFO(why);
    p->prepareToPlay(kRate, kBlock);
    CHECK(p->what_plays() == std::string(kWithout) + "; without the metal in the bass, " + why);
    CHECK(has(log.take(), "BDSM Piano: " + p->what_plays()));
    CHECK((p->concrete_engine().on_full_board() && asks_for_metal(*p)));
    CHECK(same_sound(played(*p), without));
    const void* const piano = p->concrete_engine().full_piano();
    p->prepareToPlay(kRate, 2 * kBlock);
    CHECK((p->concrete_engine().full_piano() == piano && !has(log.take(), "soundboard")));
    folder.write_pair("b-new", made_mics(kFirst, true));
  }
  folder.write("d-new-blocks.bdsmt", table(true));
  p->prepareToPlay(kRate, kBlock);
  CHECK((p->what_plays() == kWith && has(log.take(), std::string("BDSM Piano: ") + kWith)));
  CHECK(same_sound(played(*p), alone_heard(usual_rig(), {}, table(true))));
}

// Claim: a table with the metal on which the engine cannot build this piano costs the metal only: the full
// board plays without it, and the log says it. Method: a table without places for most of the strings.
TEST_CASE("BDSM Piano's metal in the bass: a table that the engine refuses",
          "[plugin][grand][board][full][metal]") {
  SettingsFile settings;
  settings.write("off");
  const Files files;
  files.folder.write("d-new-blocks.bdsmt",
                     bdsmtest::grand_full::of_one_board(
                         bdsmtest::grand_full::full_board_for(std::array{24, 36, 60}, kRate, 5, kFirst, true),
                         made_board()));
  Log log;
  const auto p = files.make(settings, true);
  p->prepareToPlay(kRate, kBlock);
  CHECK((p->concrete_engine().on_full_board() && !p->concrete_engine().has_metal()));
  CHECK(p->what_plays() == std::string(kWithout) + "; its table with the metal in the bass is refused");
  CHECK(has(log.take(), "BDSM Piano: " + p->what_plays()));
  CHECK(same_sound(played(*p), alone_heard(usual_rig(), {}, table(false))));
}

// Claim: a render plays what is played: with the metal if the project has it, and without it if not, and in
// the same piano. Method: a performance for a live host, and the same one after a prepare for a render.
TEST_CASE("BDSM Piano's metal in the bass: a render has what is played",
          "[plugin][grand][board][full][metal]") {
  SettingsFile settings;
  settings.write("off");
  const Files files;
  for (const bool metal : {true, false}) {
    CAPTURE(metal);
    const auto p = files.make(settings, metal);
    p->prepareToPlay(kRate, kBlock);
    const std::vector<float> live = played(*p);
    const void* const piano = p->concrete_engine().full_piano();
    p->setNonRealtime(true);
    p->prepareToPlay(kRate, kBlock);
    CHECK((p->concrete_engine().full_piano() == piano && p->concrete_engine().has_metal() == metal));
    CHECK(same_sound(played(*p), live));
  }
}

// ===========================================================================================================
// What a project keeps
// ===========================================================================================================

// Claim: a project from before there was the choice opens without the metal, on whatever an instance has
// played before, and sounds as it did, to the last bit; saved again it says so. One that was saved with the
// metal has it at once. Method: the state of an instance, once as it is and once without a word of the metal,
// loaded into one that plays the other; the samples against the engine alone.
TEST_CASE("BDSM Piano's metal in the bass: in a project", "[plugin][grand][board][full][metal][B27]") {
  SettingsFile settings;
  settings.write("off");
  const Files files;
  const auto from = files.make(settings, true);
  const juce::String now = from->state_json();
  juce::var before = juce::JSON::parse(now);
  REQUIRE(before["params"].hasProperty("metal"));
  before["params"].getDynamicObject()->removeProperty("metal");

  const auto p = files.make(settings, true);
  p->prepareToPlay(kRate, kBlock);
  (void)played(*p);
  REQUIRE(p->load_state_json(juce::JSON::toString(before).toStdString()));
  CHECK((!asks_for_metal(*p) && p->what_plays() == kWithout));
  CHECK(same_sound(played(*p), alone_heard(usual_rig(), {}, table(false))));
  const juce::var again = juce::JSON::parse(p->state_json());
  CHECK((again["params"].hasProperty("metal") && static_cast<double>(again["params"]["metal"]) == 0.0));

  REQUIRE(p->load_state_json(now));
  CHECK((asks_for_metal(*p) && p->what_plays() == kWith));
  CHECK(same_sound(played(*p), alone_heard(usual_rig(), {}, table(true))));
}

// ===========================================================================================================
// The window
// ===========================================================================================================

// Claim: the switch among the strings' controls is the host's parameter, both ways, and lies there to be used
// only where the project asks for the full board; on the two others it is grey, and keeps its position.
// Method: the menu among the soundboard's controls, by hand, and the parameter.
TEST_CASE("BDSM Piano's metal in the bass: in the window", "[plugin][grand][window][metal]") {
  Window w;
  auto& metal = child<juce::ToggleButton>(w.editor.strings(), "The metal in the bass");
  auto& board = child<juce::ComboBox>(w.editor.column(Part::board), "What the strings stand on");
  for (const Soundboard which : {Soundboard::simplified, Soundboard::live, Soundboard::full}) {
    CAPTURE(static_cast<int>(which));
    board.setSelectedItemIndex(static_cast<int>(which), juce::sendNotificationSync);
    w.editor.look();
    CHECK((metal.isEnabled() == (which == Soundboard::full) && metal.getToggleState()));
  }
  metal.setToggleState(false, juce::sendNotificationSync);
  CHECK_FALSE(asks_for_metal(*w.grand));
  set_plain(param(*w.grand, "metal"), 1.0F);
  CHECK(metal.getToggleState());
}
