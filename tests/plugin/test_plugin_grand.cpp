// -- Tests / The whole piano in the plug-in: BDSM Piano's processor over GrandPiano -------------------------
// OBJECT:    what BDSM Piano is once it plays the whole piano (BDSM_PIANO_ENGINE at grand): the processor
//            over GrandPiano, played, prepared, saved and loaded as a host does it, with threads and without,
//            on the simplified soundboard and on a live one.
// INVARIANT: these cases name the processor themselves (GrandProcessor), so they run in every build,
//            whichever engine the plug-in was built with; what they compare with is the engine alone, without
//            JUCE and without threads; the live board is made up (made_live_board.hpp), so no computed table
//            is needed.
// ENFORCED:  test (these cases), each with a TIMEOUT, those with threads RUN_SERIAL
//            (tests/plugin/CMakeLists.txt), on macOS, on Linux and under RealtimeSanitizer.
// SEE:       test_grand_piano.cpp (the engine against the piano alone); test_plugin*.cpp (everything else a
//            processor does, over the engine the build chose: all of it runs over the whole piano in a build
//            with BDSM_PIANO_ENGINE=grand); piano_plugin.hpp (the switch).
//
// Why these few are enough here. The processor does not know what it plays: parameters, buses, state and
// threads go through Engine, and their tests run over whichever engine is built in. What can differ is what
// an engine does behind that: how long a prepare takes and whether it keeps anything, whether every message
// finds its way, whether its jobs run on the pools the plug-in makes, and how long it rings on. And the
// soundboard is the piano's alone: a parameter that is a choice of what to build.

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/pools/thread_class.hpp"

#include "block_pool_fixture.hpp"
#include "engine_processor.hpp"
#include "host_fixture.hpp"
#include "made_live_board.hpp"
#include "piano_plugin.hpp"
#include "plugin_test_util.hpp"

namespace {

using bdsm::PianoSpec;
using bdsm::engine::GrandPiano;
using bdsm::plugin::EngineProcessor;
using bdsm::plugin::PluginInfo;
using bdsm::plugin::PoolReport;
using bdsm::plugin::test::Environment;
using bdsm::plugin::test::Log;
using bdsm::plugin::test::param;
using bdsm::plugin::test::plain;
using bdsm::plugin::test::set_plain;
using bdsm::plugin::test::SettingsFile;
using bdsm::pools::ThreadClass;
using bdsmtest::host::AudioThread;

namespace pp = bdsm::engine::piano::param;

/// The processor under test.
using Grand = bdsm::plugin::piano::GrandProcessor;

constexpr double kRate = 48000.0;
constexpr int kBlock = 256;
constexpr int kBlocks = 24;  ///< the length of a performance

/// BDSM Piano's description of itself in a build that plays the whole piano.
const PluginInfo& grand_info() {
  static const PluginInfo kInfo = [] {
    PluginInfo i = bdsm::plugin::piano::info();
    i.tail_s = std::numeric_limits<double>::infinity();
    return i;
  }();
  return kInfo;
}

/// An instance under the settings in `file`: those of a file that is not there unless it has been written.
std::unique_ptr<Grand> make_grand(const SettingsFile& file) {
  auto p = std::make_unique<Grand>(grand_info());
  p->set_settings_file(file.file());
  return p;
}

/// Block b of a performance: a chord, the pedal, a key let go under it, single notes, the pedal up.
juce::MidiBuffer midi_of(int b) {
  juce::MidiBuffer m;
  const auto on = [&m](int note, int velocity, int at) {
    m.addEvent(juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(velocity)), at);
  };
  if (b == 0) {
    on(36, 80, 0);
    on(55, 70, 17);
    on(64, 70, 17);
    on(96, 60, 255);
  }
  if (b == 3) m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 40);
  if (b == 5) m.addEvent(juce::MidiMessage::noteOff(1, 55), 100);
  if (b % 4 == 2) on(48 + 5 * (b % 7), 50 + b, (37 * b) % kBlock);
  if (b == 20) m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 9);
  return m;
}

/// The table of a made-up live board with a place for every string of the default piano. It is no soundboard
/// that anybody would play, but every number of it is heard.
const std::vector<std::byte>& made_board() {
  static const std::vector<std::byte> file = [] {
    const PianoSpec spec = bdsm::default_piano_spec(kRate);
    bdsmtest::MadeLive::Size size;
    size.note.clear(), size.unison.clear();
    for (int k = 0; k < PianoSpec::kKeys; ++k)
      for (int i = 0; i < spec.keys[k].key.unison; ++i) {
        size.note.push_back(static_cast<std::uint8_t>(PianoSpec::kLowestNote + k));
        size.unison.push_back(static_cast<std::uint8_t>(i));
      }
    return bdsmtest::MadeLive(5, size).table().file();
  }();
  return file;
}

/// It in a file, removed at the end.
class BoardFile {
 public:
  BoardFile() { write(made_board()); }
  ~BoardFile() { file_.deleteFile(); }
  BoardFile(const BoardFile&) = delete;
  BoardFile& operator=(const BoardFile&) = delete;
  /// These bytes in place of what is there.
  void write(std::span<const std::byte> bytes) const {
    REQUIRE(file_.replaceWithData(bytes.data(), bytes.size()));
  }
  /// Where it is.
  [[nodiscard]] const juce::File& file() const noexcept { return file_; }

 private:
  /// A name no other file has.
  const juce::File file_ = juce::File::createTempFile("bdsmt");
};

/// The performance through a prepared instance, both channels, one after the other in each block.
std::vector<float> played(EngineProcessor& p) {
  std::vector<float> out;
  juce::AudioBuffer<float> buffer(2, kBlock);
  for (int b = 0; b < kBlocks; ++b) {
    juce::MidiBuffer midi = midi_of(b);
    buffer.clear();
    p.processBlock(buffer, midi);
    for (int c = 0; c < 2; ++c)
      out.insert(out.end(), buffer.getReadPointer(c), buffer.getReadPointer(c) + kBlock);
  }
  return out;
}

/// The same from the engine alone, at `rate`, with these values of its parameters from the start, on the live
/// board whose table is in `board`, or on the simplified one if that is empty.
std::vector<float> alone(double rate, const std::vector<std::pair<int, float>>& values,
                         std::span<const std::byte> board = {}) {
  GrandPiano engine;
  engine.use_live_board(board);
  for (const auto& [index, value] : values) REQUIRE(engine.set_param(index, value));
  REQUIRE(engine.prepare(rate, kBlock) == bdsm::Status::ok);
  std::vector<float> out;
  std::array<float, kBlock> l{};
  std::array<float, kBlock> r{};
  for (int b = 0; b < kBlocks; ++b) {
    for (const juce::MidiMessageMetadata m : midi_of(b))
      REQUIRE(engine.push_midi(m.data, m.numBytes, m.samplePosition));
    engine.process(l.data(), r.data(), kBlock);
    out.insert(out.end(), l.begin(), l.end());
    out.insert(out.end(), r.begin(), r.end());
  }
  return out;
}

/// The same samples, bit for bit, and not silence.
bool same_sound(const std::vector<float>& a, const std::vector<float>& b) {
  float loudest = 0.0F;
  for (const float x : a) loudest = std::max(loudest, std::fabs(x));
  return loudest > 0.01F && a.size() == b.size() &&
         std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}

}  // namespace

// Claim: through the plug-in a host hears the piano, and is told that it rings on without end. Method: a
// performance through the processor without threads, against the engine alone, bit for bit.
TEST_CASE("BDSM Piano with the whole piano: a host hears it", "[plugin][grand][B24]") {
  SettingsFile file;
  file.write("off");
  const auto p = make_grand(file);
  p->prepareToPlay(kRate, kBlock);
  CHECK(same_sound(played(*p), alone(kRate, {})));
  CHECK(std::isinf(p->getTailLengthSeconds()));
}

// Claim: what a host sets reaches the piano, before a prepare and while it plays, and a saved state gives
// another instance the same sound. Method: three levels set before the prepare, against the engine alone with
// the same three; the state of that instance loaded into a new one that has been prepared already, which then
// is prepared again, as a host does that opens a project.
TEST_CASE("BDSM Piano with the whole piano: parameters and state", "[plugin][grand][B27]") {
  SettingsFile file;
  file.write("off");
  const auto a = make_grand(file);
  set_plain(param(*a, "output_gain_db"), -6.0F);
  set_plain(param(*a, "high_band_level_db"), -20.0F);
  set_plain(param(*a, "case_noise_level_db"), 6.0F);
  a->prepareToPlay(kRate, kBlock);
  const std::vector<float> want =
      alone(kRate,
            {{pp::output_gain_db, -6.0F}, {pp::high_band_level_db, -20.0F}, {pp::case_noise_level_db, 6.0F}});
  CHECK(same_sound(played(*a), want));
  CHECK_FALSE(same_sound(alone(kRate, {}), want));  // the levels are heard

  juce::MemoryBlock state;
  a->getStateInformation(state);
  const auto b = make_grand(file);
  b->prepareToPlay(kRate, kBlock);
  b->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
  b->prepareToPlay(kRate, kBlock);
  CHECK(same_sound(played(*b), want));
}

// Claim: a host that prepares again at the same rate, as it does when its buffer changes, keeps the piano,
// and one that changes the rate gets a new one; both then play from rest. Method: the piano's address and its
// rate, and the samples against the engine alone at each rate.
TEST_CASE("BDSM Piano with the whole piano: prepared again", "[plugin][grand][B31]") {
  SettingsFile file;
  file.write("off");
  const auto p = make_grand(file);
  p->prepareToPlay(kRate, kBlock);
  const auto* const piano = p->concrete_engine().piano();
  REQUIRE(piano != nullptr);
  (void)played(*p);  // and in the middle of its sound:
  p->prepareToPlay(kRate, 2 * kBlock);
  CHECK(p->concrete_engine().piano() == piano);
  CHECK(same_sound(played(*p), alone(kRate, {})));
  p->prepareToPlay(44100.0, kBlock);
  REQUIRE(p->concrete_engine().piano() != nullptr);
  CHECK(p->concrete_engine().piano()->spec().fs == 44100.0);
  CHECK(same_sound(played(*p), alone(44100.0, {})));
}

// Claim: on the plug-in's own threads the piano gives the samples it gives alone, for a render to a file and
// in the test mode of the live pool, and its workers take part; so it does on the live board, which has a
// second group of threads besides, where every block is opened too. Method: three participants on the offline
// pool, two on the real-time one with workers of the ordinary class, each block opened for all of them.
TEST_CASE("BDSM Piano with the whole piano: on the plug-in's threads", "[plugin][pool][grand]") {
  const BoardFile board;
  for (const bool live : {false, true}) {
    const std::vector<float> want = live ? alone(kRate, {}, made_board()) : alone(kRate, {});
    for (const char* const mode : {"offline:3", "realtime-normal:2"}) {
      INFO(mode << (live ? ", the live board" : ", the simplified board"));
      SettingsFile file;
      file.write("", mode);
      const auto p = make_grand(file);
      p->set_live_board_file(board.file());
      set_plain(param(*p, "soundboard"), live ? 1.0F : 0.0F);
      p->setNonRealtime(juce::String(mode).startsWith("offline"));
      p->prepareToPlay(kRate, kBlock);
      CHECK(same_sound(played(*p), want));
      const PoolReport r = p->thread_report();
      CHECK(r.full == r.blocks);
      CHECK(r.blocks >= static_cast<std::uint64_t>(kBlocks));
      CHECK(r.plan.ahead == (live ? r.plan.participants - 1 : 0));
      CHECK(r.ahead_workers == r.plan.ahead);
      CHECK(r.ahead_blocks == (live ? r.blocks : 0));
      CHECK((p->engine().refused_blocks() == 0 && p->engine().refused_blocks_ahead() == 0));
      CHECK((live ? p->concrete_engine().live_piano()->last_job_status()
                  : p->concrete_engine().piano()->last_job_status()) == bdsm::Status::ok);
    }
  }
}

// ===========================================================================================================
// The soundboard, a choice that the project keeps
// ===========================================================================================================

// Claim: a host hears the piano on the board that the project asks for: the live one from the next prepare
// on, the simplified one again once the timer has looked, which prepares the instance by itself and once
// only. After a release it prepares nothing. Method: the samples against the engine alone on the same board,
// bit for bit, and the prepares counted.
TEST_CASE("BDSM Piano with the whole piano: the project's soundboard", "[plugin][grand][board]") {
  SettingsFile file;
  file.write("off");
  const BoardFile board;
  const std::vector<float> simplified = alone(kRate, {});
  const std::vector<float> live = alone(kRate, {}, made_board());
  CHECK_FALSE(same_sound(simplified, live));
  const auto p = make_grand(file);
  p->set_live_board_file(board.file());
  juce::RangedAudioParameter& soundboard = param(*p, "soundboard");
  CHECK(plain(soundboard) == 0.0F);  // a new project's
  set_plain(soundboard, 1.0F);
  p->prepareToPlay(kRate, kBlock);
  CHECK(same_sound(played(*p), live));
  set_plain(soundboard, 0.0F);
  (void)played(*p);
  CHECK(p->concrete_engine().on_live_board());  // it plays on until the timer looks
  const std::uint64_t prepares = p->thread_report().prepares;
  for (int look = 0; look < 3; ++look) p->watch_threads();
  CHECK(p->thread_report().prepares == prepares + 1);
  CHECK(same_sound(played(*p), simplified));
  set_plain(soundboard, 1.0F);
  p->watch_threads();
  CHECK(same_sound(played(*p), live));
  p->releaseResources();
  set_plain(soundboard, 0.0F);
  p->watch_threads();
  CHECK(p->thread_report().prepares == prepares + 2);
}

// Claim: the choice is saved with the project, and loading a project that asks for another board gives it at
// once: a render that begins right after, with no prepare and no timer in between, is on that board from its
// first sample on. A state from before there was a choice asks for the simplified one. An instance that no
// host has prepared yet builds nothing. Method: the samples, as above.
TEST_CASE("BDSM Piano with the whole piano: a saved soundboard", "[plugin][grand][board][B27]") {
  SettingsFile file;
  file.write("off");
  const BoardFile board;
  const auto a = make_grand(file);
  set_plain(param(*a, "soundboard"), 1.0F);
  juce::MemoryBlock state;
  a->getStateInformation(state);
  const auto b = make_grand(file);
  b->set_live_board_file(board.file());
  b->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
  CHECK((plain(param(*b, "soundboard")) == 1.0F && b->thread_report().prepares == 0));
  REQUIRE(b->load_state_json(R"({"schema": "bdsm-piano-state/1", "params": {}})"));
  CHECK(plain(param(*b, "soundboard")) == 0.0F);
  b->prepareToPlay(kRate, kBlock);
  (void)played(*b);
  CHECK_FALSE(b->concrete_engine().on_live_board());
  b->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
  CHECK(same_sound(played(*b), alone(kRate, {}, made_board())));
  REQUIRE(b->load_state_json(R"({"schema": "bdsm-piano-state/1", "params": {}})"));
  CHECK(same_sound(played(*b), alone(kRate, {})));
}

// Claim: where the live board cannot be had the simplified one plays, the log says why, and the project keeps
// its choice; nothing is tried again before the next prepare, and that one has the live board if its table is
// there by then. A prepare that fails for another reason says nothing of a board. Method: no table at all, a
// path that is none, a file that is not there, half of one, and the whole; the log, and the samples.
TEST_CASE("BDSM Piano with the whole piano: a live soundboard that cannot be had", "[plugin][grand][board]") {
  SettingsFile file;
  file.write("off");
  const BoardFile board;
  Log log;
  const auto p = make_grand(file);
  const auto heard = [&log](const char* what) { return log.take().find(what) != std::string::npos; };
  const auto simplified_plays = [&p] {
    return p->engine().prepared() && !p->concrete_engine().on_live_board() &&
           plain(param(*p, "soundboard")) == 1.0F;
  };
  set_plain(param(*p, "soundboard"), 1.0F);
  {
    const Environment path("BDSM_PIANO_LIVE_BOARD", "boards/mine.bdsmt");
    p->prepareToPlay(kRate, kBlock);
    CHECK((heard("BDSM_PIANO_LIVE_BOARD is no absolute path") && simplified_plays()));
  }
  p->set_live_board_file(board.file().getSiblingFile("bdsm-tests-no-such-table.bdsmt"));
  p->prepareToPlay(kRate, kBlock);
  CHECK((heard("the live soundboard's table cannot be read") && simplified_plays()));
  p->set_live_board_file(board.file());
  board.write(std::span<const std::byte>(made_board()).first(made_board().size() / 2));
  p->prepareToPlay(kRate, kBlock);
  CHECK((heard("the live soundboard's table is refused") && simplified_plays()));
  CHECK(same_sound(played(*p), alone(kRate, {})));
  const std::uint64_t prepares = p->thread_report().prepares;
  for (int look = 0; look < 3; ++look) p->watch_threads();
  CHECK(p->thread_report().prepares == prepares);
  board.write(made_board());
  p->prepareToPlay(kRate, kBlock);
  CHECK(heard("BDSM Piano: the live soundboard\n"));
  CHECK(same_sound(played(*p), alone(kRate, {}, made_board())));
  p->prepareToPlay(0.0, kBlock);
  CHECK_FALSE(p->engine().prepared());
  CHECK_FALSE(heard("soundboard"));
  const Environment path("BDSM_PIANO_LIVE_BOARD", board.file().getFullPathName().toRawUTF8());
  p->set_live_board_file({});
  p->prepareToPlay(kRate, kBlock);
  CHECK(p->concrete_engine().on_live_board());
}

// Claim: the board may change while a host plays: its blocks go on, silent while the piano is built, and
// those after are on the other board, with both groups of threads; nothing is read while it is written.
// Method: an audio thread that calls as JUCE's wrappers do, under 6 changes, each made by the timer's look;
// then a performance against the engine alone. ThreadSanitizer sees it in the tests' builds with it.
TEST_CASE("BDSM Piano with the whole piano: another soundboard while a host plays",
          "[plugin][pool][grand][board]") {
  SettingsFile file;
  file.write("", "offline:3");
  const BoardFile board;
  const auto p = make_grand(file);
  p->set_live_board_file(board.file());
  p->prepareToPlay(kRate, kBlock);
  AudioThread host(ThreadClass::interactive);
  std::atomic<bool> playing{true};
  std::atomic<int> blocks{0};
  host.start([&] {
    juce::AudioBuffer<float> buffer(2, kBlock);
    for (int b = 0; playing.load(); ++b) {
      juce::MidiBuffer midi = midi_of(b % kBlocks);
      {
        const juce::ScopedLock as_a_wrapper(p->getCallbackLock());
        if (!p->isSuspended()) p->processBlock(buffer, midi);
      }
      ++blocks;
      std::this_thread::sleep_for(std::chrono::microseconds(100));  // the lock is free for the other side
    }
  });
  for (int change = 1; change <= 6; ++change) {
    set_plain(param(*p, "soundboard"), static_cast<float>(change % 2));
    p->watch_threads();
    CHECK(p->concrete_engine().on_live_board() == (change % 2 == 1));
    const int before = blocks.load();
    CHECK(bdsmtest::block_pool::wait_until([&] { return blocks.load() > before + 3; },
                                           10.0 * bdsmtest::block_pool::kSlow));
  }
  playing = false;
  host.wait();
  CHECK_FALSE(p->isSuspended());
  set_plain(param(*p, "soundboard"), 1.0F);
  p->watch_threads();
  CHECK(same_sound(played(*p), alone(kRate, {}, made_board())));
}

// Claim: a prepare on a real-time thread reads no file and builds no other board: the piano plays on, on the
// one it has, and the timer's next look gives the project what it asks for. Method: an audio thread that
// prepares.
TEST_CASE("BDSM Piano with the whole piano: a soundboard and a prepare on the audio thread",
          "[plugin][pool][grand][board]") {
  if (!bdsmtest::block_pool::realtime_granted()) SKIP("the system gives this process no real-time class");
  SettingsFile file;
  file.write("off");
  const BoardFile board;
  const auto p = make_grand(file);
  p->set_live_board_file(board.file());
  p->prepareToPlay(kRate, kBlock);
  const GrandPiano& engine = p->concrete_engine();
  const auto* const piano = engine.piano();
  set_plain(param(*p, "soundboard"), 1.0F);
  AudioThread host(ThreadClass::realtime);
  host.run([&] { p->prepareToPlay(kRate, kBlock); });
  CHECK((engine.prepared() && engine.piano() == piano));
  p->watch_threads();
  CHECK(engine.on_live_board());
  CHECK(same_sound(played(*p), alone(kRate, {}, made_board())));
}
