// -- Tests / The tuning in the plug-in: what a setup means, a project, a piano that plays, the column -------
// OBJECT:    what BDSM Piano adds to the engine's tunings: what a project's setup means for the keys, or why
//            the strings cannot have it, and its form in a state (tuning_setup.hpp); that every prepare has
//            it ready, and that a piano which plays gets another one from a thread of the instance's own
//            (tuning_maker.hpp); and the controls for it (tuning_column.hpp).
// INVARIANT: what these cases compare with is the engine alone, without JUCE, threads or files, or an
//            instance that was prepared in the tuning; the scales are made up or facts of history; nothing
//            outside a temporary folder is read or written.
// ENFORCED:  test (these cases), each with a TIMEOUT (tests/plugin/CMakeLists.txt); every wait is bounded.
// SEE:       test_tuning.cpp, test_scale_files.cpp and test_piano_tuning.cpp (whether the pitches and the
//            strings are right); test_grand_change.cpp (the change itself: no click, nothing lost);
//            test_plugin_mics.cpp (the other threads of an instance).

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_tuning.hpp"
#include "bdsm/control/tuning.hpp"
#include "bdsm/engine/piano_params.hpp"

#include "block_pool_fixture.hpp"
#include "host_fixture.hpp"
#include "mic_bytes_fixture.hpp"
#include "piano_plugin.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_test_util.hpp"
#include "rows.hpp"
#include "tuning_column.hpp"
#include "tuning_maker.hpp"
#include "tuning_setup.hpp"

namespace {

using bdsm::PianoSpec;
using bdsm::PianoTuning;
using bdsm::Temperament;
using bdsm::engine::piano::Soundboard;
using bdsm::plugin::piano::FileRow;
using bdsm::plugin::piano::key_name;
using bdsm::plugin::piano::read_file;
using bdsm::plugin::piano::SlideRow;
using bdsm::plugin::piano::to_state;
using bdsm::plugin::piano::Tuned;
using bdsm::plugin::piano::tuned_as;
using bdsm::plugin::piano::tuning_from_state;
using bdsm::plugin::piano::TuningColumn;
using bdsm::plugin::piano::TuningMaker;
using bdsm::plugin::piano::TuningSetup;
using bdsm::plugin::piano::TuningText;
using bdsm::plugin::test::child;
using bdsm::plugin::test::Log;
using bdsm::plugin::test::param;
using bdsm::plugin::test::set_plain;
using bdsm::plugin::test::SettingsFile;
using bdsm::plugin::test::grand::alone;
using bdsm::plugin::test::grand::BoardFile;
using bdsm::plugin::test::grand::Grand;
using bdsm::plugin::test::grand::kBlock;
using bdsm::plugin::test::grand::kBlocks;
using bdsm::plugin::test::grand::kRate;
using bdsm::plugin::test::grand::made_board;
using bdsm::plugin::test::grand::made_full_board;
using bdsm::plugin::test::grand::make_grand;
using bdsm::plugin::test::grand::midi_of;
using bdsm::plugin::test::grand::played;
using bdsm::plugin::test::grand::same_sound;
using bdsm::pools::ThreadClass;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::wait_until;
using bdsmtest::host::AudioThread;
using Cents = std::array<double, PianoSpec::kKeys>;
using Clock = std::chrono::steady_clock;

/// What a test waits at most for a piano to be made and put in its place [s]: it takes less than two.
constexpr double kLongest = 60.0 * kSlow;

// ===========================================================================================================
// Setups and scales
// ===========================================================================================================

/// Equal temperament with this A4 [Hz].
TuningSetup at(double a4_hz) {
  TuningSetup s;
  s.a4_hz = a4_hz;
  return s;
}
/// Quarter-comma meantone on this key, at 440 Hz.
TuningSetup meantone(int tonic = 0) {
  TuningSetup s;
  s.temperament = Temperament::quarter_comma_meantone, s.tonic = tonic;
  return s;
}
/// The same twelve notes as a file has them [cent, or a ratio].
constexpr const char* kMeantoneText =
    "! meanquar.scl\n!\n1/4-comma meantone scale\n 12\n!\n 76.04900\n 193.15686\n 310.26471\n 5/4\n"
    " 503.42157\n 579.47057\n 696.57843\n 25/16\n 889.73529\n 1006.84314\n 1082.89214\n 2/1\n";

/// An octave of so many equal steps, as a file has it.
std::string equal_steps(int steps) {
  std::string text = "! made up\n" + std::to_string(steps) + " equal steps\n " + std::to_string(steps) + "\n";
  for (int i = 1; i < steps; ++i) text += " " + std::to_string(1200.0 * i / steps) + "\n";
  return text + " 2/1\n";
}
/// A map in which only the white keys play, each its own note, with this A4 [Hz].
std::string white_keys(double a4_hz) {
  return "! white keys\n12\n0\n127\n60\n69\n" + std::to_string(a4_hz) +
         "\n12\n0\nx\n2\nx\n4\n5\nx\n7\nx\n9\nx\n11\n";
}

/// A setup that is not a new project's in any of its parts, and that the strings can have.
TuningSetup every_part() {
  TuningSetup s;
  s.a4_hz = 415.5, s.temperament = Temperament::kirnberger_iii, s.tonic = 10, s.stretch = 0.625;
  s.scale = {juce::String::fromUTF8("\xc3\xa9gal \"12\".scl"), equal_steps(12) + "! \\ \t\n"};
  s.key_map = {"white.kbm", white_keys(432.0)};
  s.keep_strings = true;
  return s;
}

/// The key for a note of MIDI's.
constexpr std::size_t key_of(int note) { return static_cast<std::size_t>(note - PianoSpec::kLowestNote); }
/// Bit for bit, keys that don't play among them.
bool same_cents(const Cents& a, const Cents& b) { return std::memcmp(a.data(), b.data(), sizeof a) == 0; }
/// The largest difference between two tunings that sound every key [cent].
double farthest(const Cents& a, const Cents& b) {
  double most = 0.0;
  for (std::size_t k = 0; k < a.size(); ++k) most = std::max(most, std::fabs(a[k] - b[k]));
  return most;
}

/// A folder of the test's own, gone at the end.
class Folder {
 public:
  Folder() { REQUIRE(folder_.createDirectory().wasOk()); }
  ~Folder() { folder_.deleteRecursively(); }
  Folder(const Folder&) = delete;
  Folder& operator=(const Folder&) = delete;
  /// A file with these bytes in it.
  [[nodiscard]] juce::File write(const char* name, std::string_view bytes) const {
    const juce::File file = folder_.getChildFile(name);
    REQUIRE(file.create().wasOk());  // JUCE takes a file away that is replaced with nothing
    if (!bytes.empty()) REQUIRE(file.replaceWithData(bytes.data(), bytes.size()));
    return file;
  }
  /// Where it is.
  [[nodiscard]] const juce::File& path() const noexcept { return folder_; }

 private:
  const juce::File folder_ = juce::File::createTempFile("tunings");
};

// ===========================================================================================================
// Instances
// ===========================================================================================================

/// What a piano stands on, and who hears it.
enum class Stage { simplified, live, live_with_microphones, full };
/// Movable microphones hear it.
constexpr bool has_microphones(Stage s) { return s == Stage::live_with_microphones || s == Stage::full; }

/// The files of an instance on any of them. They must outlive its prepares.
class Files {
 public:
  Files() {
    const bdsmtest::MicBytes pair(made_board());
    const auto write = [this](const char* name, std::span<const std::byte> bytes) {
      REQUIRE(folder_.path().getChildFile(name).replaceWithData(bytes.data(), bytes.size()));
    };
    write("mine-microphones.bdsmt", pair.board);
    write("mine-microphones-open.bdsmt", pair.air);
    write("mine-blocks.bdsmt", made_full_board());
  }
  /// One that is not prepared yet.
  [[nodiscard]] std::unique_ptr<Grand> make(Stage stage, const SettingsFile& settings) const {
    auto p = make_grand(settings);
    p->set_live_board_file(board_.file());
    p->set_board_folder(folder_.path());
    p->set_mic_folder(has_microphones(stage) ? folder_.path() : folder_.path().getChildFile("not there"));
    const Soundboard board = stage == Stage::simplified ? Soundboard::simplified
                             : stage == Stage::full     ? Soundboard::full
                                                        : Soundboard::live;
    set_plain(param(*p, "soundboard"), static_cast<float>(board));
    if (stage != Stage::simplified)
      set_plain(param(*p, "output_gain_db"), -24.0F);  // what is made up is loud
    return p;
  }

 private:
  const BoardFile board_;
  const Folder folder_;
};

/// The strings of the piano that plays have this setup's tuning.
bool has(Grand& p, const TuningSetup& setup) {
  const Tuned tuned = tuned_as(setup, kRate);
  return p.concrete_engine().has_tuning(tuned.tuning ? &*tuned.tuning : nullptr);
}
/// Another piano is on its way.
bool is_tuning(const Grand& p) { return p.tuning_says().find("being tuned") != std::string::npos; }

/// Block b of a performance as JUCE's wrappers have it played: under JUCE's lock, and none while the instance
/// is suspended.
void play_block(Grand& p, juce::AudioBuffer<float>& buffer, int b) {
  juce::MidiBuffer midi = midi_of(b % kBlocks);
  const juce::ScopedLock as_a_wrapper(p.getCallbackLock());
  if (!p.isSuspended()) p.processBlock(buffer, midi);
}
/// So, block after block, until the strings are tuned; whether they are, in time.
bool play_until_tuned(Grand& p) {
  juce::AudioBuffer<float> buffer(2, kBlock);
  int b = 0;
  return wait_until(
      [&] {
        play_block(p, buffer, b++);
        return !is_tuning(p);
      },
      kLongest);
}

}  // namespace

// ===========================================================================================================
// What a setup means
// ===========================================================================================================

// Claim: a setup gives every key the pitch that its words mean: A4, a temperament on a key, a player's scale
// on that key, a map of the keys. Method: intervals worked out by hand, and a temperament against the same
// notes from a file.
TEST_CASE("BDSM Piano's tuning: what a setup means", "[plugin][grand][tuning]") {
  const Tuned plain = tuned_as({}, kRate);
  CHECK((!plain.tuning && plain.fault.empty() && plain.note.empty() && same_cents(plain.cents, Cents{})));
  CHECK((key_name(21) == "A0" && key_name(60) == "C4" && key_name(63) == "Eb4" && key_name(108) == "C8"));

  Cents down;
  down.fill(1200.0 * std::log2(432.0 / 440.0));
  CHECK(farthest(tuned_as(at(432.0), kRate).cents, down) < 1e-9);

  // Four fifths make a pure third and two octaves. Eb on C and D# on D lie a diesis apart, 128/125.
  const double fifth = 300.0 * std::log2(5.0), third = 1200.0 * std::log2(1.25);
  const Cents on_c = tuned_as(meantone(0), kRate).cents, on_d = tuned_as(meantone(2), kRate).cents;
  const auto lies = [](const Cents& c, int note, double cent) {
    return std::fabs(c[key_of(note)] - cent) < 1e-9 && std::fabs(c[key_of(note - 24)] - cent) < 1e-9;
  };
  const double c4 = 900.0 - (3.0 * fifth - 1200.0);
  CHECK((lies(on_c, 69, 0.0) && lies(on_c, 60, c4) && lies(on_c, 64, c4 + third - 400.0)));
  CHECK((lies(on_d, 69, 0.0) && lies(on_d, 62, 700.0 - fifth)));
  CHECK(std::fabs(on_c[key_of(63)] - on_d[key_of(63)] - 1200.0 * std::log2(128.0 / 125.0)) < 1e-9);
  for (const int tonic : {0, 2}) {
    TuningSetup from_a_file;
    from_a_file.scale = {"meanquar.scl", kMeantoneText}, from_a_file.tonic = tonic;
    CHECK(farthest(tuned_as(from_a_file, kRate).cents, tonic == 0 ? on_c : on_d) < 2e-5);  // its digits
  }

  // The stretch leaves A4 alone, and draws the ends apart.
  TuningSetup stretched;
  stretched.stretch = 1.0;
  const Cents drawn = tuned_as(stretched, kRate).cents;
  CHECK((std::fabs(drawn[key_of(69)]) < 1e-9 && drawn.front() < -1.0 && drawn.back() > 1.0));

  // A map says A4 by itself, and leaves keys out.
  TuningSetup white = at(415.0);
  white.key_map = {"white.kbm", white_keys(432.0)};
  const Tuned mapped = tuned_as(white, kRate);
  int silent = 0;
  for (std::size_t k = 0; k < mapped.cents.size(); ++k) {
    if (std::isnan(mapped.cents[k]))
      ++silent;
    else
      CHECK(std::fabs(mapped.cents[k] - down[k]) < 1e-9);
  }
  CHECK((silent == 36 && mapped.fault.empty()));
  CHECK(mapped.note.find("silent: 36 keys") != std::string::npos);
}

// Claim: what the strings cannot have is refused with the reason in plain words, and a text that is no scale
// with its name and its line; if they are to be pulled as far as it takes, they have it, and the player hears
// what real ones would do.
TEST_CASE("BDSM Piano's tuning: what the strings cannot have", "[plugin][grand][tuning]") {
  TuningSetup s;
  s.scale = {"nineteen.scl", equal_steps(19)};
  const Tuned far = tuned_as(s, kRate);
  CHECK(!far.tuning);
  // Forty-eight keys below A4, each 63.16 cents away from the next and not 100.
  CHECK(far.fault == "A0 would lie 1768 cents above the pitch that its strings are made for; they reach 300");
  s.keep_strings = true;
  const Tuned pulled = tuned_as(s, kRate);
  REQUIRE((pulled.tuning && pulled.fault.empty()));
  CHECK(std::fabs(pulled.cents.front() - 48.0 * (100.0 - 1200.0 / 19.0)) < 1e-3);
  CHECK(pulled.note.find("Real strings would soon break at") != std::string::npos);

  s.scale = {"broken.scl", "! made up\ntwo steps\n 2\n 700.0\n seven\n"};
  CHECK(tuned_as(s, kRate).fault.starts_with("broken.scl, line 5: "));
  s.scale = {}, s.key_map = {"broken.kbm", "! made up\n12\n0\n"};
  CHECK(tuned_as(s, kRate).fault.starts_with("broken.kbm, line 3: "));
}

// ===========================================================================================================
// In a project
// ===========================================================================================================

// Claim: a setup that is saved and loaded is the same in every part; what is missing or cannot be read is a
// new project's, and a number beyond its range the nearest one in it.
TEST_CASE("BDSM Piano's tuning: a setup in a state", "[plugin][grand][tuning][B27]") {
  const auto there_and_back = [](const TuningSetup& s) { return tuning_from_state(to_state(s)) == s; };
  CHECK((there_and_back({}) && there_and_back(every_part())));
  for (int t = 0; t < 12; ++t) {
    TuningSetup s = meantone(t);
    s.temperament = static_cast<Temperament>(t % bdsm::kTemperaments);
    CHECK(there_and_back(s));
  }
  const auto from = [](const char* json) { return tuning_from_state(juce::JSON::parse(juce::String(json))); };
  CHECK((tuning_from_state({}) == TuningSetup{} && from("{}") == TuningSetup{} &&
         from("[1]") == TuningSetup{}));
  TuningSetup expected = at(480.0);
  expected.temperament = Temperament::vallotti, expected.tonic = 9;
  CHECK(from(R"({"a4_hz": 1000, "temperament": "vallotti", "tonic": "A", "stretch": -3,
                 "scale": {"name": "x.scl", "text": ""}, "key_map": 5, "keep_strings": "yes"})") == expected);
  expected = {};
  expected.scale = {"a scale", "nonsense"}, expected.keep_strings = true;
  CHECK(from(R"({"a4_hz": "432", "temperament": "well", "tonic": 3, "scale": {"text": "nonsense"},
                 "keep_strings": true})") == expected);
}

// Claim: a file becomes the project's as it is: UTF-8 with or without its mark, and Latin-1; one that is
// empty, too long or not there is refused, and what was there before stays.
TEST_CASE("BDSM Piano's tuning: a file of the player's", "[plugin][grand][tuning]") {
  const Folder folder;
  const juce::String words = juce::String::fromUTF8("! g\xc3\xa9n\xc3\xa9rateur\nx\n1\n2/1\n");
  TuningText text;
  for (const std::string_view bytes :
       {"! g\xc3\xa9n\xc3\xa9rateur\nx\n1\n2/1\n", "! g\xe9n\xe9rateur\nx\n1\n2/1\n",
        "\xef\xbb\xbf! g\xc3\xa9n\xc3\xa9rateur\nx\n1\n2/1\n"}) {
    text = {};
    CHECK(read_file(folder.write("octave.scl", bytes), text).empty());
    CHECK((text.name == "octave.scl" && text.text == words));
  }
  const TuningText before = text;
  CHECK(read_file(folder.write("empty.scl", ""), text) == "empty.scl is empty");
  CHECK(read_file(folder.path().getChildFile("gone.scl"), text) == "gone.scl cannot be read");
  CHECK(read_file(folder.write("novel.scl", std::string(1'000'001, 'a')), text) ==
        "novel.scl is too long for a scale");
  CHECK(text == before);
}

// Claim: a project keeps its tuning, all of it and to the last bit, and gives it to the next instance; one
// from before there were tunings has the piano's own; a text that is no scale stays in the project, and the
// log says once why it is not heard.
TEST_CASE("BDSM Piano's tuning: in a project", "[plugin][grand][tuning][B27]") {
  SettingsFile settings;
  settings.write("off");
  Log log;
  const auto a = make_grand(settings), b = make_grand(settings);
  CHECK((a->tuning() == TuningSetup{} && a->tuning_says().empty()));
  REQUIRE(a->set_tuning(every_part()).empty());
  juce::MemoryBlock project;
  a->getStateInformation(project);
  const auto load = [&b](const juce::MemoryBlock& state) {
    b->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
  };
  load(project);
  CHECK((b->tuning() == every_part() && same_cents(b->cents(), a->cents())));
  int kept = 0;
  for (int percent = 0; percent <= 200; ++percent) {  // as the strip gives them, each a double of its own
    TuningSetup s = at(380.0 + 0.1 * (5 * percent));
    s.stretch = 0.01 * percent;
    REQUIRE(a->set_tuning(s).empty());
    a->getStateInformation(project);
    load(project);
    if (b->tuning() == s) ++kept;
  }
  CHECK(kept == 201);
  REQUIRE(a->set_tuning(every_part()).empty());
  a->getStateInformation(project);

  juce::var root = juce::JSON::parse(project.toString());
  const auto give = [&](const juce::var& tuning) {
    if (tuning.isVoid())
      root.getDynamicObject()->removeProperty("tuning");
    else
      root.getDynamicObject()->setProperty("tuning", tuning);
    const juce::String json = juce::JSON::toString(root);
    load({json.toRawUTF8(), json.getNumBytesAsUTF8()});
  };
  give({});
  CHECK((b->tuning() == TuningSetup{} && same_cents(b->cents(), Cents{})));

  TuningSetup broken = at(432.0);
  broken.scale = {"letter.scl", "Dear Sir,\n"};
  give(to_state(broken));
  CHECK((b->tuning() == broken && same_cents(b->cents(), Cents{})));
  const std::string why = "tuning cannot be had, the strings keep their usual one: letter.scl, line ";
  CHECK(b->tuning_says().starts_with("The project's " + why));
  b->prepareToPlay(kRate, kBlock);
  CHECK(log.take().find("the project's " + why) != std::string::npos);
  b->prepareToPlay(kRate, kBlock);
  CHECK(log.take().find("tuning") == std::string::npos);
  CHECK((b->concrete_engine().has_tuning(nullptr) && b->tuning() == broken));
}

// ===========================================================================================================
// Heard
// ===========================================================================================================

// Claim: a host hears the project's tuning from the first sample after a prepare on, on either board; a
// project that is loaded into an instance which is prepared is heard at once, so that a render may follow; a
// tuning that the strings cannot have changes nothing; and a board that is refused takes no tuning with it.
// Method: the samples, against the engine alone.
TEST_CASE("BDSM Piano's tuning: a host hears it", "[plugin][grand][tuning]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Tuned first = tuned_as(meantone(), kRate), second = tuned_as(at(415.0), kRate);
  REQUIRE((first.tuning && second.tuning));
  const auto other = make_grand(settings);
  REQUIRE(other->set_tuning(at(415.0)).empty());
  juce::MemoryBlock project;
  for (const bool live : {false, true}) {
    CAPTURE(live);
    const std::span<const std::byte> table =
        live ? std::span<const std::byte>(made_board()) : std::span<const std::byte>();
    const auto p = make_grand(settings);
    p->set_live_board_file(board.file());
    set_plain(param(*p, "soundboard"), live ? 1.0F : 0.0F);
    REQUIRE(p->set_tuning(meantone()).empty());
    p->prepareToPlay(kRate, kBlock);
    CHECK(p->tuning_says().empty());
    const std::vector<float> heard = played(*p);
    CHECK(same_sound(heard, alone(kRate, {}, table, &*first.tuning)));
    CHECK_FALSE(same_sound(heard, alone(kRate, {}, table)));

    TuningSetup nineteen;
    nineteen.scale = {"nineteen.scl", equal_steps(19)};
    CHECK(p->set_tuning(nineteen).starts_with("A0 would lie 1768 cents above"));
    CHECK((p->tuning() == meantone() && p->tuning_says().empty() && has(*p, meantone())));

    set_plain(param(*other, "soundboard"), live ? 1.0F : 0.0F);
    other->getStateInformation(project);
    p->setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    REQUIRE(has(*p, at(415.0)));
    CHECK(same_sound(played(*p), alone(kRate, {}, table, &*second.tuning)));
  }
  board.write(std::span<const std::byte>(made_board()).first(made_board().size() / 2));
  const auto p = make_grand(settings);
  p->set_live_board_file(board.file());
  set_plain(param(*p, "soundboard"), 1.0F);
  REQUIRE(p->set_tuning(meantone()).empty());
  p->prepareToPlay(kRate, kBlock);
  CHECK((!p->concrete_engine().on_live_board() && has(*p, meantone()) && p->tuning_says().empty()));
  CHECK(same_sound(played(*p), alone(kRate, {}, {}, &*first.tuning)));
}

// Claim: a scale that pulls some strings farther than the engine can build them leaves those keys silent and
// says which; all the others play, whether the piano is made while the old one plays or by a prepare. Method:
// 53 steps to the octave at 44.1 kHz, by which every key goes nearer to A4, and A0 by 3,713 cents.
TEST_CASE("BDSM Piano's tuning: a scale too far for some strings", "[plugin][pool][grand][tuning]") {
  SettingsFile settings;
  settings.write("off");
  const auto p = make_grand(settings);
  p->prepareToPlay(44100.0, kBlock);
  TuningSetup s;
  s.scale = {"fifty-three.scl", equal_steps(53)}, s.keep_strings = true;
  REQUIRE(p->set_tuning(s).empty());
  for (const bool by_a_prepare : {false, true}) {
    CAPTURE(by_a_prepare);
    if (by_a_prepare)
      p->prepareToPlay(44100.0, kBlock);
    else
      REQUIRE(play_until_tuned(*p));
    REQUIRE((p->engine().prepared() && !p->concrete_engine().has_tuning(nullptr)));
    CHECK(p->tuning_says().starts_with("Farther than any string can be pulled or let go, and silent: "));
    const Cents cents = p->cents();
    const auto out = std::count_if(cents.begin(), cents.end(), [](double c) { return std::isnan(c); });
    CHECK((out > 0 && out < 24 && !std::isnan(cents[key_of(60)])));
    const std::vector<float> heard = played(*p);
    CHECK(*std::max_element(heard.begin(), heard.end()) > 0.001F);
  }
}

// ===========================================================================================================
// Another tuning while it plays
// ===========================================================================================================

// Claim: an instance that plays takes another tuning without a prepare; its piano is then the one that a
// prepare would have made, on every board and with microphones, and its threads play it. Method: blocks as a
// host has them; then a reset, and the samples against an instance that was prepared in the tuning.
TEST_CASE("BDSM Piano's tuning: another tuning while it plays", "[plugin][pool][grand][tuning]") {
  SettingsFile settings;
  settings.write("", "offline:3");
  const Files files;
  for (const Stage stage : {Stage::simplified, Stage::live, Stage::live_with_microphones, Stage::full}) {
    CAPTURE(static_cast<int>(stage));
    const auto p = files.make(stage, settings), q = files.make(stage, settings);
    p->prepareToPlay(kRate, kBlock);
    REQUIRE(p->has_mics() == has_microphones(stage));
    REQUIRE(p->concrete_engine().on_full_board() == (stage == Stage::full));
    const auto prepares = p->thread_report().prepares;
    REQUIRE(p->set_tuning(at(415.0)).empty());
    REQUIRE(p->set_tuning(meantone()).empty());  // it takes the first one's place
    CHECK(is_tuning(*p));
    REQUIRE(play_until_tuned(*p));
    CHECK((has(*p, meantone()) && p->thread_report().prepares == prepares));
    CHECK(p->has_mics() == has_microphones(stage));
    CHECK(p->concrete_engine().on_full_board() == (stage == Stage::full));
    p->reset();
    REQUIRE(q->set_tuning(meantone()).empty());
    q->prepareToPlay(kRate, kBlock);
    CHECK(same_sound(played(*p), played(*q)));
  }
}

// Claim: where a host plays no blocks the strings are tuned all the same, after TuningMaker::kPatience, and
// once more before any block has come, whatever resets the host makes meanwhile; and a prepare by a thread
// that has JUCE's lock in hand, as its AU wrapper makes them, gets through while the maker waits for that
// lock, and does the maker's work.
TEST_CASE("BDSM Piano's tuning: where no blocks come", "[plugin][pool][grand][tuning]") {
  SettingsFile settings;
  settings.write("off");
  const auto p = make_grand(settings);
  p->prepareToPlay(kRate, kBlock);
  const auto tuned = [&] { return !is_tuning(*p); };
  for (const TuningSetup& setup : {meantone(), at(432.0)}) {
    const Clock::time_point begun = Clock::now();
    REQUIRE(p->set_tuning(setup).empty());
    REQUIRE(wait_until([&] { return p->reset(), tuned(); }, kLongest));
    CHECK(Clock::now() - begun >= TuningMaker::kPatience);
    CHECK(has(*p, setup));
  }
  const Tuned last = tuned_as(at(432.0), kRate);
  p->reset();
  CHECK(same_sound(played(*p), alone(kRate, {}, {}, &*last.tuning)));

  REQUIRE(p->set_tuning(meantone()).empty());
  std::thread wrapper([&] {
    const juce::ScopedLock in_hand(p->getCallbackLock());
    std::this_thread::sleep_for(TuningMaker::kPatience + std::chrono::milliseconds(800));
    p->prepareToPlay(kRate, kBlock);
  });
  wrapper.join();
  CHECK((tuned() && has(*p, meantone())));
}

// Claim: of many wishes the last one counts, whenever prepares come between them, of a host's thread or with
// JUCE's lock in hand; the blocks go on, and nothing is read while it is written. Method: an audio thread
// that calls as JUCE's wrappers do, under 24 wishes and 4 prepares; ThreadSanitizer sees it in the tests'
// builds with it.
TEST_CASE("BDSM Piano's tuning: many wishes, and prepares between them", "[plugin][pool][grand][tuning]") {
  SettingsFile settings;
  settings.write("", "offline:3");
  const Files files;
  const auto p = files.make(Stage::live, settings);
  p->prepareToPlay(kRate, kBlock);
  AudioThread host(ThreadClass::interactive);
  std::atomic<bool> playing{true};
  std::atomic<int> blocks{0};
  host.start([&] {
    juce::AudioBuffer<float> buffer(2, kBlock);
    while (playing.load()) {
      play_block(*p, buffer, blocks++);
      std::this_thread::sleep_for(std::chrono::microseconds(500));  // the lock is free for the other side
    }
  });
  TuningSetup wish;
  for (int k = 0; k < 24; ++k) {
    wish = k % 3 == 0 ? meantone(k % 12) : at(425.0 + k);
    REQUIRE(p->set_tuning(wish).empty());
    // Some wishes last a moment, some long enough for the piano to be made, or to be waited for.
    std::this_thread::sleep_for(std::chrono::milliseconds(k % 4 == 3 ? 900 : 11 * k));
    if (k % 6 == 5) {
      const std::optional<juce::ScopedLock> in_hand =
          k % 12 == 5 ? std::optional<juce::ScopedLock>(std::in_place, p->getCallbackLock()) : std::nullopt;
      p->prepareToPlay(kRate, kBlock);
      CHECK(has(*p, wish));
    }
  }
  REQUIRE(p->set_tuning(wish = at(437.0)).empty());
  CHECK(wait_until([&] { return !is_tuning(*p); }, kLongest));
  const int before = blocks.load();
  CHECK(wait_until([&] { return blocks.load() > before + 3; }, 10.0 * kSlow));
  playing = false;
  host.wait();
  CHECK((has(*p, wish) && !p->keeps_blocks_out()));
  const auto q = files.make(Stage::live, settings);
  REQUIRE(q->set_tuning(wish).empty());
  q->prepareToPlay(kRate, kBlock);
  p->reset();
  CHECK(same_sound(played(*p), played(*q)));
}

// Claim: a prepare on a real-time thread, which chooses nothing, does not keep the strings from being tuned:
// a piano that is on its way takes its place all the same, and an instance that has never had another prepare
// has its project's tuning after the timer's next look. Method: such prepares, and blocks.
TEST_CASE("BDSM Piano's tuning: a prepare on the audio thread", "[plugin][pool][grand][tuning]") {
  if (!bdsmtest::block_pool::realtime_granted()) SKIP("the system gives this process no real-time class");
  SettingsFile settings;
  settings.write("off");
  const auto p = make_grand(settings), q = make_grand(settings);
  p->prepareToPlay(kRate, kBlock);
  REQUIRE(p->set_tuning(meantone()).empty());
  AudioThread host(ThreadClass::realtime);
  host.run([&] { p->prepareToPlay(kRate, kBlock); });
  REQUIRE(play_until_tuned(*p));
  CHECK(has(*p, meantone()));

  REQUIRE(q->set_tuning(meantone()).empty());
  REQUIRE(wait_until([&] { return !is_tuning(*q); }, kLongest));  // there is nothing to tune yet
  host.run([&] { q->prepareToPlay(kRate, kBlock); });
  CHECK(has(*q, {}));
  q->watch_threads();
  REQUIRE(play_until_tuned(*q));
  CHECK(has(*q, meantone()));
}

// Claim: an instance may be stopped or deleted at any moment of the maker's work, and is prepared again as
// ever. Method: at three moments of it, for a piano that takes some 0.3 s to make.
TEST_CASE("BDSM Piano's tuning: an instance that stops or goes meanwhile", "[plugin][pool][grand][tuning]") {
  SettingsFile settings;
  settings.write("off");
  const Tuned tuned = tuned_as(meantone(), kRate);
  for (const std::chrono::milliseconds moment :
       {std::chrono::milliseconds(0), std::chrono::milliseconds(120), std::chrono::milliseconds(700)}) {
    CAPTURE(moment.count());
    auto p = make_grand(settings);
    p->prepareToPlay(kRate, kBlock);
    REQUIRE(p->set_tuning(meantone()).empty());
    std::this_thread::sleep_for(moment);
    p->releaseResources();
    std::this_thread::sleep_for(moment);
    CHECK_FALSE(p->keeps_blocks_out());
    p->prepareToPlay(kRate, kBlock);
    REQUIRE(has(*p, meantone()));
    CHECK(same_sound(played(*p), alone(kRate, {}, {}, &*tuned.tuning)));
    REQUIRE(p->set_tuning(at(432.0)).empty());
    std::this_thread::sleep_for(moment);
    p.reset();
  }
}

// ===========================================================================================================
// The column
// ===========================================================================================================

// Claim: every control gives the processor what it says, and shows what the project has; what has no say
// cannot be moved; what the strings cannot have changes nothing and is explained, and the switch tries it
// again. Method: an instance that nobody has prepared, whose controls are moved as a hand moves them.
TEST_CASE("BDSM Piano's tuning: the column", "[plugin][grand][tuning][window]") {
  using Kind = TuningColumn::Kind;
  constexpr auto kByHand = juce::sendNotificationSync;
  SettingsFile settings;
  const auto p = make_grand(settings);
  TuningColumn column(*p);
  auto& a4 = child<SlideRow>(column, "The pitch of the A");
  auto& usual = child<juce::ComboBox>(column, "Pitches that many");
  auto& temperament = child<juce::ComboBox>(column, "How the octave is divided");
  auto& tonic = child<juce::ComboBox>(column, "The key that the temperament");
  auto& stretch = child<SlideRow>(column, "How the octaves are widened");
  auto& keep = child<juce::ToggleButton>(column, "The strings reach 300 cents");
  CHECK((a4.getValue() == 440.0 && usual.getText().startsWith("440") && temperament.getText() == "equal"));
  CHECK((tonic.getText() == "C" && stretch.getValue() == 0.0 && !keep.getToggleState()));

  TuningSetup expected = at(431.5);
  a4.setValue(431.5, kByHand);
  CHECK((p->tuning() == expected && usual.getSelectedId() == 0 && a4.text() == "431.5"));
  usual.setSelectedItemIndex(1, kByHand), expected.a4_hz = 415.0;
  CHECK((p->tuning() == expected && a4.getValue() == 415.0));
  CHECK((!a4.type("high") && p->tuning() == expected));
  CHECK((a4.type("440,5 Hz") && (expected.a4_hz = 440.5, p->tuning() == expected)));
  CHECK((a4.type("442") && (expected.a4_hz = 442.0, p->tuning() == expected)));
  CHECK(
      (stretch.type("12 %") && (expected.stretch = 0.12, p->tuning() == expected) && stretch.text() == "12"));
  CHECK((!a4.isScrollWheelEnabled() && !stretch.isScrollWheelEnabled()));  // a piano for every step
  temperament.setSelectedItemIndex(3, kByHand), expected.temperament = Temperament::werckmeister_iii;
  CHECK(p->tuning() == expected);
  tonic.setSelectedItemIndex(7, kByHand), expected.tonic = 7;
  CHECK((p->tuning() == expected && tonic.getText() == "G"));
  stretch.setValue(0.75, kByHand), expected.stretch = 0.75;
  CHECK(p->tuning() == expected);

  // A scale that lies too far away, and then all the same.
  const Folder folder;
  column.open(Kind::scale, folder.write("nineteen.scl", equal_steps(19)));
  CHECK((p->tuning() == expected && column.says().starts_with("A0 would lie ")));
  CHECK(column.says().find("With the switch above") != std::string::npos);
  column.look();
  CHECK(column.says().starts_with("A0 would lie "));  // until something else happens
  keep.setToggleState(true, kByHand);
  expected.scale = {"nineteen.scl", equal_steps(19)}, expected.keep_strings = true;
  CHECK((p->tuning() == expected && keep.getToggleState() && !column.says().starts_with("A0")));
  CHECK((!temperament.isEnabled() && tonic.isEnabled() && a4.isEnabled() && usual.isEnabled()));
  keep.setToggleState(false, kByHand);
  CHECK((p->tuning() == expected && keep.getToggleState() && column.says().starts_with("A0 would lie ")));

  // A map of the keys, and both away again.
  column.open(Kind::key_map, folder.write("white.kbm", white_keys(432.0)));
  expected.key_map = {"white.kbm", white_keys(432.0)};
  CHECK((p->tuning() == expected && !tonic.isEnabled() && !a4.isEnabled() && !usual.isEnabled()));
  child<FileRow>(column, "Your own scale instead").remover().onClick(), expected.scale = {};
  CHECK((p->tuning() == expected && !temperament.isEnabled()));
  child<FileRow>(column, "Which key plays which").remover().onClick(), expected.key_map = {};
  CHECK((p->tuning() == expected && temperament.isEnabled() && a4.isEnabled() && a4.getValue() == 442.0));

  column.open(Kind::scale, folder.write("letter.scl", "Dear Sir,\n"));
  CHECK((p->tuning() == expected && column.says().starts_with("letter.scl, line ")));
  column.open(Kind::scale, folder.path().getChildFile("gone.scl"));
  CHECK(column.says() == "gone.scl cannot be read");

  // Changed elsewhere: another project.
  REQUIRE(p->set_tuning(at(430.0)).empty());
  column.look();
  CHECK((a4.getValue() == 430.0 && usual.getText().startsWith("430") && stretch.getValue() == 0.0));
  CHECK(wait_until([&] { return column.look(), column.says().empty(); }, kLongest));
}

// Claim: a note that a hand moves becomes part of a scale of twelve notes, called "by hand": every key of
// that note goes by as many cents, on top of the stretch, and no other one does; A4 keeps its pitch, so that
// whoever moves the A moves all others the other way. A second note joins the first. A scale or a map from a
// file is left as it is, and the line says why. Method: where the project's setup has all keys, before and
// after.
TEST_CASE("BDSM Piano's tuning: a note moved by hand", "[plugin][grand][tuning][window]") {
  constexpr int kNoteA = 9;
  SettingsFile settings;
  const auto p = make_grand(settings);
  TuningColumn column(*p);
  const auto lies = [&p] { return tuned_as(p->tuning(), kRate).cents; };
  for (const int tonic : {0, 7}) {
    TuningSetup setup = at(431.5);
    setup.temperament = Temperament::werckmeister_iii, setup.tonic = tonic, setup.stretch = 0.5;
    REQUIRE(p->set_tuning(setup).empty());
    column.look();
    for (const auto& [note, by] : {std::pair(2, 12.5), std::pair(tonic, -7.0), std::pair(kNoteA, 5.0)}) {
      CAPTURE(tonic, note, by);
      const Cents before = lies();
      column.move_note(note, by);
      CHECK((column.says().empty() || column.says().starts_with("The strings are being tuned")));
      CHECK(
          (p->tuning().scale.name == "by hand" && p->tuning().stretch == 0.5 && p->tuning().tonic == tonic));
      const Cents after = lies();
      double off = 0.0;
      for (std::size_t k = 0; k < after.size(); ++k) {
        const bool it = (k + 9) % 12 == static_cast<std::size_t>(note);
        const double goes = note == kNoteA ? (it ? 0.0 : -by) : it ? by : 0.0;
        off = std::max(off, std::fabs(after[k] - before[k] - goes));
      }
      // The scale's text has three decimals. And a string that is pulled more sounds less stiff, so the half
      // of the stretch that the setup asks for is another one by a hundredth of the way.
      CHECK(off < 0.002 + 0.012 * std::fabs(by));
    }
  }

  const Folder folder;
  column.open(TuningColumn::Kind::scale, folder.write("meantone.scl", kMeantoneText));
  REQUIRE(p->tuning().scale.name == "meantone.scl");
  const TuningSetup from_file = p->tuning();
  column.move_note(2, 5.0);
  CHECK((p->tuning() == from_file && column.says().starts_with("The notes come from a file")));
  child<FileRow>(column, "Your own scale instead").remover().onClick();
  column.open(TuningColumn::Kind::key_map, folder.write("white.kbm", white_keys(432.0)));
  const TuningSetup with_map = p->tuning();
  REQUIRE(with_map.key_map.is_there());
  column.move_note(2, 5.0);
  CHECK((p->tuning() == with_map && column.says().starts_with("The notes come from a file")));
}
