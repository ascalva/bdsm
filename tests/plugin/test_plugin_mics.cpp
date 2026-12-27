// -- Tests / The movable microphones in the plug-in: their files, their helpers, the project ---------------
// OBJECT:    what BDSM Piano adds to the engine's microphones (engine/grand_microphones.hpp): which files it
//            takes and what it says when there are none (mic_files.hpp); that every prepare has the project's
//            microphones ready; that one which is moved while the piano plays is heard at its new place, by
//            the work of threads of the instance's own (mic_helpers.hpp); and what a project keeps of them
//            (mic_setup.hpp).
// INVARIANT: what these cases compare with is the engine alone, without JUCE, threads or files; the board and
//            the files are made up; nothing outside a temporary folder is read or written.
// ENFORCED:  test (these cases), each with a TIMEOUT (tests/plugin/CMakeLists.txt); every wait is bounded.
// SEE:       test_grand_microphones.cpp (the engine's side: whether the sound is right);
//            test_plugin_grand.cpp (the soundboards); piano_plugin.hpp ("The microphones").

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include "bdsm/engine/grand_microphones.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/piano_params.hpp"

#include "block_pool_fixture.hpp"
#include "host_fixture.hpp"
#include "mic_bytes_fixture.hpp"
#include "mic_setup.hpp"
#include "piano_plugin.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_test_util.hpp"

namespace {

using bdsm::Status;
using bdsm::engine::GrandPiano;
using bdsm::engine::MicRig;
using bdsm::engine::MicTravel;
using bdsm::engine::usual_rig;
using bdsm::output::MicHeard;
using bdsm::output::MicKind;
using bdsm::output::Vec3;
using bdsm::plugin::piano::MicSetup;
using bdsm::plugin::test::Environment;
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
using bdsm::plugin::test::grand::make_grand;
using bdsm::plugin::test::grand::midi_of;
using bdsm::plugin::test::grand::played;
using bdsm::plugin::test::grand::same_sound;
using bdsm::pools::ThreadClass;
using bdsmtest::MicBytes;
using bdsmtest::host::AudioThread;
namespace pp = bdsm::engine::piano::param;

/// The output's level in these cases [dB]: made-up filters are loud.
constexpr float kQuietDb = -24.0F;

/// The microphones' files for the made-up board.
const MicBytes& files() {
  static const MicBytes made(made_board());
  return made;
}

/// A folder of the test's own, gone at the end.
class Folder {
 public:
  Folder() { REQUIRE(folder_.createDirectory().wasOk()); }
  ~Folder() { folder_.deleteRecursively(); }
  Folder(const Folder&) = delete;
  Folder& operator=(const Folder&) = delete;
  /// A file with these bytes in it, in the place of one of that name.
  void write(const char* name, std::span<const std::byte> bytes) const {
    REQUIRE(folder_.getChildFile(name).replaceWithData(bytes.data(), bytes.size()));
  }
  /// The pair for a soundboard, under a name of its own.
  void write_pair(const std::string& name, const MicBytes& pair) const {
    write((name + "-microphones.bdsmt").c_str(), pair.board);
    write((name + "-microphones-open.bdsmt").c_str(), pair.air);
  }
  /// Where it is.
  [[nodiscard]] const juce::File& path() const noexcept { return folder_; }

 private:
  const juce::File folder_ = juce::File::createTempFile("microphones");
};

/// An instance on the made-up live board that looks for microphones in `folder`, not prepared yet. The board
/// must outlive its prepares.
std::unique_ptr<Grand> with_folder(const SettingsFile& settings, const BoardFile& board,
                                   const Folder& folder) {
  auto p = make_grand(settings);
  p->set_live_board_file(board.file());
  p->set_mic_folder(folder.path());
  set_plain(param(*p, "soundboard"), 1.0F);
  set_plain(param(*p, "output_gain_db"), kQuietDb);
  return p;
}

/// The performance from the engine alone, heard by these microphones: the main output's two channels in each
/// block, then those of the microphones' own outputs `further`, 0 the first.
std::vector<float> alone_with(const MicRig& rig, std::initializer_list<std::size_t> further = {}) {
  GrandPiano engine;
  engine.use_live_board(made_board());
  engine.use_microphones(files().board, files().air);
  engine.set_mic_rig(rig);
  REQUIRE(engine.set_param(pp::output_gain_db, kQuietDb));
  REQUIRE(engine.prepare(kRate, kBlock) == Status::ok);
  REQUIRE(engine.microphones()->settle() == Status::ok);
  std::vector<float> out;
  std::vector<std::array<float, kBlock>> channel(2 + 2 * further.size());
  bdsm::engine::BlockBuffers io{.out_l = channel[0].data(), .out_r = channel[1].data()};
  std::size_t next = 2;
  for (const std::size_t j : further)
    io.further[j] = {channel[next].data(), channel[next + 1].data()}, next += 2;
  for (int b = 0; b < kBlocks; ++b) {
    for (const juce::MidiMessageMetadata m : midi_of(b))
      REQUIRE(engine.push_midi(m.data, m.numBytes, m.samplePosition));
    engine.process(io, kBlock);
    for (const std::array<float, kBlock>& c : channel) out.insert(out.end(), c.begin(), c.end());
  }
  return out;
}

/// Microphones that are not the usual ones in any of the things a project keeps.
MicSetup other_setup() {
  MicSetup s;
  s.rig.travel = MicTravel::aligned;
  s.rig.stand[0].at.place = {1.25, 0.5, 0.375};
  s.rig.stand[0].at.aim = {0.5, -0.25, -1.0};
  s.rig.stand[1].at.kind = MicKind::small_cardioid;
  s.rig.stand[1].flipped = true;
  s.rig.stand[2].on = false;
  s.rig.stand[2].at.kind = MicKind::ideal, s.rig.stand[2].at.pressure = 0.5;
  s.rig.stand[3].at.even = false, s.rig.stand[3].solo = true;
  s.rig.stand[0].to = {false, true, false, false, true}, s.rig.stand[1].to = {};
  s.linked = {false, true};
  return s;
}

}  // namespace

// Claim: on the live board, with the files for it at hand, a host hears four microphones, which stand where
// the project has them, from the first sample after a prepare on; the files for another soundboard beside
// them are not taken. Changed between two prepares, as before a render, they are right again from the first
// sample on, and the piano has not been built anew. Method: the samples, against the engine alone.
TEST_CASE("BDSM Piano's microphones: a host hears them", "[plugin][grand][mics]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  const std::vector<std::byte> other_board = [] {
    std::vector<std::byte> bytes = made_board();
    bytes.back() ^= std::byte{1};  // one bit of one number is another soundboard
    return bytes;
  }();
  folder.write_pair("a board of somebody else", MicBytes(other_board));
  folder.write_pair("ours", files());
  Log log;
  const auto p = with_folder(settings, board, folder);
  CHECK_FALSE(p->has_mics());
  p->prepareToPlay(kRate, kBlock);
  CHECK(log.take().find("the live soundboard, four microphones") != std::string::npos);
  REQUIRE(p->has_mics());
  CHECK(same_sound(played(*p), alone_with(usual_rig())));
  const void* const piano = p->concrete_engine().live_piano();
  p->set_mics(other_setup());
  p->prepareToPlay(kRate, kBlock);
  CHECK(p->concrete_engine().live_piano() == piano);
  CHECK(same_sound(played(*p), alone_with(other_setup().rig)));
  // Without the live board there are none, and the project keeps them.
  set_plain(param(*p, "soundboard"), 0.0F);
  p->prepareToPlay(kRate, kBlock);
  CHECK_FALSE(p->has_mics());
  CHECK(p->mics() == other_setup());
  set_plain(param(*p, "soundboard"), 1.0F);
  p->prepareToPlay(kRate, kBlock);
  CHECK(same_sound(played(*p), alone_with(other_setup().rig)));
}

// Claim: a host that switches on some of the microphones' own outputs has in each of them the very samples of
// the engine's, in the channels that JUCE keeps for it; the main output is what it was; and what is off takes
// no channel. That holds with a sidechain too, whose channels lie in the main output's. Method: two of the
// four on, in the second one a microphone more than usual; against the engine alone.
TEST_CASE("BDSM Piano's microphones: outputs of their own", "[plugin][grand][mics]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  folder.write_pair("mine", files());
  const auto p = with_folder(settings, board, folder);
  MicSetup setup;
  setup.rig.stand[1].to[4] = true;
  p->set_mics(setup);
  for (const int bus : {2, 4}) REQUIRE(p->getBus(false, bus)->enable(true));  // "Output 5-6", "Output 9-10"
  p->prepareToPlay(kRate, kBlock);
  REQUIRE((p->has_mics() && p->getTotalNumOutputChannels() == 6));
  const std::vector<float> want = alone_with(setup.rig, {1, 3});
  CHECK(same_sound(played(*p), want));
  REQUIRE(p->getBus(true, 0)->enable(true));
  p->prepareToPlay(kRate, kBlock);
  CHECK(same_sound(played(*p), want));  // it is not heard: its parameter is at 0
  for (const int bus : {2, 4}) REQUIRE(p->getBus(false, bus)->enable(false));
  p->prepareToPlay(kRate, kBlock);
  CHECK(same_sound(played(*p), alone_with(setup.rig)));
}

// Claim: a window learns the outline and the measures of the board that the microphones hear, corner by
// corner, and goes back to the usual piano when there are no microphones. Method: files of the small piano
// whose board has a bent side.
TEST_CASE("BDSM Piano's microphones: the board's shape for a window", "[plugin][grand][mics]") {
  using bdsm::plugin::piano::BoardShape;
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  const mic_fixture::MadeWalls bent = mic_fixture::bent_piano();
  folder.write_pair("bent", MicBytes(made_board(), true));
  const auto p = with_folder(settings, board, folder);
  // (Part by part: of a comparison with an empty outline GCC says that it might follow a null pointer.)
  const auto usual = [&p] {
    const std::optional<BoardShape> is = p->shape();
    return is.has_value() && is->outline.empty() && is->plan == BoardShape{}.plan;
  };
  CHECK(usual());
  p->prepareToPlay(kRate, kBlock);
  REQUIRE(p->has_mics());
  const std::optional<BoardShape> shape = p->shape();
  REQUIRE(shape.has_value());
  REQUIRE(2 * shape->outline.size() == bent.line.size());
  for (std::size_t i = 0; i < shape->outline.size(); ++i)
    CHECK((shape->outline[i].x == bent.line[2 * i] && shape->outline[i].y == bent.line[2 * i + 1]));
  CHECK((shape->plan.long_m == 2.10 && shape->plan.strike_m == bdsm::engine::kSteinwayB.strike_m));
  set_plain(param(*p, "soundboard"), 0.0F);
  p->prepareToPlay(kRate, kBlock);
  CHECK(usual());
}

// Claim: where the files cannot be had the live board's own two microphones play, and the log says what is
// missing, once; a later prepare finds files that have come. Method: no folder, an empty one, one file
// without the other, a pair for another board, the right ones; the environment's folder.
TEST_CASE("BDSM Piano's microphones: files that cannot be had", "[plugin][grand][mics]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  Log log;
  const auto heard = [&log](const char* what) { return log.take().find(what) != std::string::npos; };
  const std::vector<float> own_two = alone(kRate, {{pp::output_gain_db, kQuietDb}}, made_board());
  {
    const auto p = with_folder(settings, board, folder);
    p->set_mic_folder(folder.path().getChildFile("not there"));
    p->prepareToPlay(kRate, kBlock);
    CHECK((heard("there is no folder") && p->concrete_engine().on_live_board() && !p->has_mics()));
    CHECK(same_sound(played(*p), own_two));
    p->prepareToPlay(kRate, kBlock);
    CHECK_FALSE(heard("microphones"));
  }
  const auto says = [&](const char* what) {
    const auto p = with_folder(settings, board, folder);
    p->prepareToPlay(kRate, kBlock);
    CHECK((heard(what) && p->concrete_engine().on_live_board() && !p->has_mics()));
  };
  says("no files in");
  folder.write("mine-microphones.bdsmt", files().board);
  says("mine-microphones-open.bdsmt is missing");
  std::vector<std::byte> half = files().air;
  half.resize(half.size() / 2);
  folder.write("mine-microphones-open.bdsmt", half);
  const auto p = with_folder(settings, board, folder);
  p->prepareToPlay(kRate, kBlock);
  CHECK((heard("does not belong to this soundboard (the air's file)") && !p->has_mics()));
  folder.write_pair("mine", files());
  p->prepareToPlay(kRate, kBlock);
  CHECK((heard("the live soundboard, four microphones") && p->has_mics()));
  const Environment path("BDSM_PIANO_MIC_FILES", folder.path().getFullPathName().toRawUTF8());
  const auto q = with_folder(settings, board, folder);
  q->set_mic_folder({});
  q->prepareToPlay(kRate, kBlock);
  CHECK(q->has_mics());
}

// Claim: the folder in a bundle lies in its Resources, on either system. Method: the two layouts of a VST3.
TEST_CASE("BDSM Piano's microphones: the folder in a bundle", "[plugin][grand][mics]") {
  const juce::File contents =
      juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Piano.vst3/Contents");
  const juce::File there = contents.getChildFile("Resources/Microphones");
  using bdsm::plugin::piano::mic_folder_in_bundle;
  CHECK(mic_folder_in_bundle(contents.getChildFile("MacOS/Piano")) == there);
  CHECK(mic_folder_in_bundle(contents.getChildFile("x86_64-linux/Piano.so")) == there);
}

// Claim: a microphone that is moved while the piano plays is heard at its new place soon after, by the work
// of the instance's helpers alone; so is the last of many places that come as quickly as a mouse gives them;
// and a change that finds a prepare under way reaches the engine with the timer's next look. Method: blocks
// at their own pace, a hundred places in a third of a second, and shown() until it says the last one, for
// 20 s at most; then changes from one thread while another prepares.
TEST_CASE("BDSM Piano's microphones: a microphone that is moved", "[plugin][pool][grand][mics]") {
  using Clock = std::chrono::steady_clock;
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  folder.write_pair("mine", files());
  const auto p = with_folder(settings, board, folder);
  p->prepareToPlay(kRate, kBlock);
  REQUIRE(p->has_mics());
  MicSetup setup;
  juce::AudioBuffer<float> buffer(2, kBlock);
  const auto play_block = [&] {
    juce::MidiBuffer none;
    p->processBlock(buffer, none);
  };
  MicHeard heard;
  for (int m = 0; m < MicRig::kMics; ++m) (void)p->concrete_engine().microphones()->shown(m, heard);
  for (int k = 1; k <= 100; ++k) {
    setup.rig.stand[2].at.place.x = 0.7 + 0.01 * k;
    p->set_mics(setup);
    if (k % 2 == 0) play_block();
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
  }
  const auto until = Clock::now() + std::chrono::seconds(20) * bdsmtest::block_pool::kSlow;
  heard = {};
  while (!(heard.best && heard.setting == setup.rig.stand[2].at) && Clock::now() < until) {
    play_block();
    (void)p->concrete_engine().microphones()->shown(2, heard);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  CHECK((heard.best && heard.setting == setup.rig.stand[2].at));

  // Prepares on another thread, as a host makes them, and changes meanwhile.
  std::atomic<bool> over{false};
  std::thread host([&] {
    for (int k = 0; k < 6; ++k) p->prepareToPlay(kRate, kBlock);
    over = true;
  });
  int changes = 0;
  while (!over) {
    setup.rig.stand[1].at.place.y = 0.8 + 0.001 * (++changes % 200);
    p->set_mics(setup);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  host.join();
  CHECK(changes > 0);
  p->watch_threads();
  CHECK(p->concrete_engine().mic_rig() == setup.rig);
  CHECK(p->mics() == setup);
  p->prepareToPlay(kRate, kBlock);
  CHECK(same_sound(played(*p), alone_with(setup.rig)));
}

// Claim: a sample rate that no engine takes silences the instance and costs it nothing else. The engine then
// keeps its microphones, which read their files at any time, so the files stay; and the next prepare plays as
// ever. Method: 0 Hz and a gigahertz after a good prepare; the board's outline, which is read from its file;
// a microphone at another place, for which the helpers read both files from the timer's next look on; then a
// good prepare, against an instance that has never had another.
TEST_CASE("BDSM Piano's microphones: a sample rate that nobody takes", "[plugin][grand][mics]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  folder.write_pair("bent", MicBytes(made_board(), true));
  const auto p = with_folder(settings, board, folder);
  p->prepareToPlay(kRate, kBlock);
  REQUIRE(p->has_mics());
  const auto corners = [&p] {
    const auto shape = p->shape();
    return shape ? shape->outline.size() : 0;
  };
  const std::size_t want = corners();
  REQUIRE(want > 0);
  MicSetup moved;
  for (const double rate : {0.0, 1e9}) {
    p->prepareToPlay(rate, kBlock);
    CHECK_FALSE(p->concrete_engine().prepared());
    CHECK((p->has_mics() && corners() == want));
    moved.rig.stand[0].at.place.x += 0.05;
    p->set_mics(moved);
    p->watch_threads();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));  // the helpers at work
  }
  p->prepareToPlay(kRate, kBlock);
  const auto other = with_folder(settings, board, folder);
  other->set_mics(moved);
  other->prepareToPlay(kRate, kBlock);
  CHECK(same_sound(played(*p), played(*other)));
}

// Claim: a prepare on a real-time thread, which JUCE's AU wrapper may make, keeps the microphones and their
// filters, makes nothing, and the instance goes on working afterwards. Method: such a prepare; the samples;
// a change after it.
TEST_CASE("BDSM Piano's microphones: a prepare on the audio thread", "[plugin][pool][grand][mics]") {
  SettingsFile settings;
  settings.write("off");
  const BoardFile board;
  const Folder folder;
  folder.write_pair("mine", files());
  const auto p = with_folder(settings, board, folder);
  p->set_mics(other_setup());
  p->prepareToPlay(kRate, kBlock);
  const std::vector<float> ref = played(*p);
  AudioThread host(ThreadClass::realtime, kBlock / kRate);
  host.run([] {});  // it has its class once it has done something
  if (!host.realtime()) SKIP("no real-time thread here");
  std::vector<float> got;
  host.run([&] {
    p->prepareToPlay(kRate, kBlock);
    got = played(*p);
  });
  CHECK(p->has_mics());
  CHECK(same_sound(got, ref));
  p->watch_threads();
  p->set_mics({});
  p->prepareToPlay(kRate, kBlock);
  CHECK(same_sound(played(*p), alone_with(usual_rig())));
}

// Claim: a project keeps its microphones, every number of them, also on a machine that cannot play them; one
// from before there were any has the usual ones; what cannot be read of one is as usual, and the rest as it
// says. Method: states saved and loaded, and states written by hand.
TEST_CASE("BDSM Piano's microphones: in a project", "[plugin][grand][mics][B27]") {
  SettingsFile settings;
  settings.write("off");
  const auto a = make_grand(settings);
  CHECK(a->mics() == MicSetup{});
  a->set_mics(other_setup());
  juce::MemoryBlock state;
  a->getStateInformation(state);
  const auto b = make_grand(settings);
  b->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
  CHECK(b->mics() == other_setup());
  CHECK(b->state_json() == a->state_json());
  REQUIRE(b->load_state_json(R"({"schema": "bdsm-piano-state/1", "params": {}})"));
  CHECK(b->mics() == MicSetup{});
  REQUIRE(b->load_state_json(R"({"schema": "bdsm-piano-state/1", "microphones": {
      "travel": "real", "linked": [false], "c7": {},
      "a1": {"place_m": [1, 2.5, "high"], "aim": [0, 0, 0], "kind": "tin can", "pressure": 7, "solo": 1,
             "outputs": "main"},
      "a2": {"outputs": ["7-8", "main", "11-12", 3]},
      "b2": {"place_m": [2, 0.25, 1], "kind": "ribbon", "on": false}}})"));
  MicSetup want;
  want.rig.travel = MicTravel::real;
  want.linked = {false, true};
  want.rig.stand[3].at.place = {2.0, 0.25, 1.0}, want.rig.stand[3].at.kind = MicKind::ribbon;
  want.rig.stand[3].on = false;
  want.rig.stand[1].to = {true, false, false, true, false};
  CHECK(b->mics() == want);
  REQUIRE(b->load_state_json(R"({"schema": "bdsm-piano-state/1", "microphones": 3})"));
  CHECK(b->mics() == MicSetup{});
}
