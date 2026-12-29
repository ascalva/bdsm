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
#include "bdsm/pools/page_rounds.hpp"
#include "bdsm/pools/page_touch.hpp"
#include "bdsm/pools/thread_class.hpp"

#include "block_pool_fixture.hpp"
#include "engine_processor.hpp"
#include "host_fixture.hpp"
#include "piano_plugin.hpp"
#include "plugin_grand_fixture.hpp"
#include "plugin_test_util.hpp"
#include "watchdog.hpp"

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
using bdsm::plugin::test::grand::Transport;
using bdsm::pools::ThreadClass;
using bdsmtest::host::AudioThread;

namespace pp = bdsm::engine::piano::param;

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

// Claim: the piano is built for the project's dampers, so that they cost no more than the usual ones: from
// the next prepare on once a host has turned them, and at once in a project that is loaded before it. Method:
// the strength that the piano was built for, and the samples against the engine alone.
TEST_CASE("BDSM Piano with the whole piano: the project's dampers", "[plugin][grand][B31]") {
  SettingsFile file;
  file.write("off");
  const auto p = make_grand(file);
  p->prepareToPlay(kRate, kBlock);
  set_plain(param(*p, "damper_strength_scale"), 2.0F);
  (void)played(*p);
  CHECK(p->concrete_engine().piano()->spec().own_partials_strength == 1.0);
  p->prepareToPlay(kRate, kBlock);
  CHECK(p->concrete_engine().piano()->spec().own_partials_strength == 2.0);
  const std::vector<float> want = alone(kRate, {{pp::damper_strength_scale, 2.0F}});
  CHECK(same_sound(played(*p), want));

  juce::MemoryBlock state;
  p->getStateInformation(state);
  const auto loaded = make_grand(file);
  loaded->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
  loaded->prepareToPlay(kRate, kBlock);
  CHECK(loaded->concrete_engine().piano()->spec().own_partials_strength == 2.0);
  CHECK(same_sound(played(*loaded), want));
}

// Claim: while a host plays live the memory that the piano plays from is kept in place, from the prepare on
// and for a piano built later too; not after the release, nor while the host renders to a file. Method: what
// the pool's keeper holds after each of the host's calls: beside the program's own code the piano's two
// blocks.
TEST_CASE("BDSM Piano with the whole piano: its memory is kept in place", "[plugin][grand][B31]") {
  SettingsFile file;
  file.write("off");
  const auto p = make_grand(file);
  const auto kept = [&] { return p->pool().report().kept; };
  std::size_t stretches = 0, code = 0;
  bdsm::pools::each_constant_range(reinterpret_cast<const void*>(&make_grand),
                                   [&](const std::uint8_t* /*begin*/, std::size_t bytes) {
                                     ++stretches;
                                     code += bytes;
                                   });
  p->prepareToPlay(kRate, kBlock);
  const bdsm::pools::RoundsReport live = kept();
  CHECK((live.blocks == stretches + 2 && live.refused == 0));
  CHECK(live.bytes > code + sizeof(bdsm::Piano<bdsm::sample_t>));
  const auto as_at_first = [&] { return kept().blocks == live.blocks && kept().bytes == live.bytes; };
  p->prepareToPlay(kRate, 2 * kBlock);  // the same piano
  CHECK(as_at_first());
  p->releaseResources();
  CHECK((kept().blocks == 0 && kept().bytes == 0));
  p->prepareToPlay(kRate, kBlock);
  CHECK(as_at_first());
  p->setNonRealtime(true);
  p->prepareToPlay(kRate, kBlock);
  CHECK((kept().blocks == 0 && kept().bytes == 0));
  p->setNonRealtime(false);
  p->prepareToPlay(44100.0, kBlock);  // another piano
  CHECK(kept().blocks == live.blocks);
  p->prepareToPlay(kRate, kBlock);
  CHECK(as_at_first());
}

// Claim: on the plug-in's own threads the piano gives the samples it gives alone, for a render to a file and
// in the test mode of the live pool, and its workers take part; so it does on the live board, which has a
// second group of threads besides, where every block is opened too. Method: three participants on the offline
// pool, two on the real-time one with workers of the ordinary class, each block opened for all of them (if
// none came a tenth of a second too late, after which the live pool plays on without its workers).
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
      if (r.too_late == 0) {
        CHECK(r.full == r.blocks);
        CHECK(r.ahead_blocks == (live ? r.blocks : 0));
      }
      CHECK(r.blocks >= static_cast<std::uint64_t>(kBlocks));
      CHECK(r.plan.ahead == (live ? r.plan.participants - 1 : 0));
      CHECK(r.ahead_workers == r.plan.ahead);
      CHECK((p->engine().refused_blocks() == 0 && p->engine().refused_blocks_ahead() == 0));
      CHECK((live ? p->concrete_engine().live_piano()->last_job_status()
                  : p->concrete_engine().piano()->last_job_status()) == bdsm::Status::ok);
    }
  }
}

// Claim: on the live board the piano is to stay awake while the host's transport runs, and for two minutes of
// silence when it stands or when the host says nothing of it; in a render, not at all. After a prepare the
// transport counts once the threads have come, a tenth of a second later, and for a tenth more it is as if
// one ran (which wakes the piano on the full board: test_plugin_boards.cpp). Method: what the engine has been
// told after a block of each kind; and a piano that sleeps is awake after the block in which the transport
// has started.
TEST_CASE("BDSM Piano with the whole piano: awake while the transport runs", "[plugin][grand][board]") {
  constexpr double kForEver = std::numeric_limits<double>::infinity();
  SettingsFile file;
  file.write("off");
  const BoardFile board;
  Transport transport;  // it outlives the processor
  const auto p = make_grand(file);
  p->set_live_board_file(board.file());
  set_plain(param(*p, "soundboard"), 1.0F);
  p->prepareToPlay(kRate, kBlock);
  REQUIRE(p->concrete_engine().on_live_board());
  juce::AudioBuffer<float> buffer(2, kBlock);
  juce::MidiBuffer none;
  const auto told = [&] {
    p->processBlock(buffer, none);
    return p->concrete_engine().lingers_for();
  };
  const auto told_after = [&](double seconds) {
    for (int b = 0; b < static_cast<int>(seconds * kRate) / kBlock; ++b) (void)told();
    return told();
  };
  p->setPlayHead(&transport);
  transport.runs = true;
  CHECK(told_after(0.5 * Grand::kThreadsS) == Grand::kLingerS);
  transport.runs = false;
  CHECK(told_after(Grand::kThreadsS) == kForEver);
  p->setPlayHead(nullptr);
  CHECK(told_after(Grand::kThreadsS) == Grand::kLingerS);
  p->setPlayHead(&transport);
  CHECK(told() == Grand::kLingerS);
  transport.runs = true;
  CHECK(told() == kForEver);
  transport.runs = false;
  CHECK(told() == Grand::kLingerS);
  p->setNonRealtime(true);
  transport.runs = true;
  CHECK(told_after(1.0) == 0.0);
  CHECK(p->concrete_engine().live_piano()->asleep());
  p->setNonRealtime(false);
  CHECK(told() == kForEver);
  CHECK_FALSE(p->concrete_engine().live_piano()->asleep());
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
  CHECK(heard("BDSM Piano: the live soundboard; no microphones to move"));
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
// those after are on the other board, with both groups of threads; nothing is read while it is written, not
// by a reset either. Method: an audio thread that calls as JUCE's wrappers do, with a reset now and then,
// under 6 changes, each made by the timer's look; then a performance against the engine alone.
// ThreadSanitizer sees it in the tests' builds with it.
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
      if (b % 16 == 7) p->reset();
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
  CHECK_FALSE(p->keeps_blocks_out());
  set_plain(param(*p, "soundboard"), 1.0F);
  p->watch_threads();
  CHECK(same_sound(played(*p), alone(kRate, {}, made_board())));
}

// Claim: a host that turns to rendering offline, on which JUCE's wrapper for Audio Units prepares the
// instance with its own lock in hand, may do so while the timer prepares it: one comes after the other, and
// neither waits for what the other has. Method: such a thread, which begins in the middle of the timer's
// prepare, at four changes of the soundboard; a watchdog ends the test if the two wait for each other.
TEST_CASE("BDSM Piano with the whole piano: a prepare with JUCE's lock in hand",
          "[plugin][pool][grand][board]") {
  SettingsFile file;
  file.write("off");
  const BoardFile board;
  const auto p = make_grand(file);
  p->set_live_board_file(board.file());
  p->prepareToPlay(kRate, kBlock);
  bdsmtest::Watchdog wd("a prepare with JUCE's lock in hand", [](std::FILE*) {});
  constexpr double kLongest = 10.0 * bdsmtest::block_pool::kSlow;
  for (int change = 1; change <= 4; ++change) {
    std::atomic<bool> has_it{false}, in_the_middle{false};
    std::thread wrapper([&] {
      const juce::ScopedLock in_hand(p->getCallbackLock());
      has_it = true;
      in_the_middle = bdsmtest::block_pool::wait_until([&] { return p->keeps_blocks_out(); }, kLongest);
      p->prepareToPlay(kRate, kBlock);
    });
    CHECK(bdsmtest::block_pool::wait_until([&] { return has_it.load(); }, kLongest));
    set_plain(param(*p, "soundboard"), static_cast<float>(change % 2));
    p->watch_threads();  // the timer's look, which prepares
    wrapper.join();
    CHECK((in_the_middle && !p->keeps_blocks_out()));
    CHECK(p->concrete_engine().on_live_board() == (change % 2 == 1));
    wd.tick();
  }
  CHECK(same_sound(played(*p), alone(kRate, {})));
}

// Claim: an instance that is released while another thread prepares it, as the timer may, plays after the
// next prepare as ever. Method: a release that begins in the middle of a prepare.
TEST_CASE("BDSM Piano with the whole piano: a release during a prepare", "[plugin][pool][grand][B31]") {
  SettingsFile file;
  file.write("off");
  const auto p = make_grand(file);
  std::thread other([&] { p->prepareToPlay(kRate, kBlock); });
  CHECK(bdsmtest::block_pool::wait_until([&] { return p->keeps_blocks_out(); },
                                         10.0 * bdsmtest::block_pool::kSlow));
  p->releaseResources();
  other.join();
  CHECK_FALSE(p->keeps_blocks_out());
  p->prepareToPlay(kRate, kBlock);
  CHECK(same_sound(played(*p), alone(kRate, {})));
}

// Claim: a prepare on a real-time thread reads no file and builds nothing, neither another board nor a piano
// for other dampers: the one it has plays on, and the timer's next look gives the project what it asks for.
// Method: an audio thread that prepares.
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
  set_plain(param(*p, "damper_strength_scale"), 2.0F);
  AudioThread host(ThreadClass::realtime);
  host.run([&] { p->prepareToPlay(kRate, kBlock); });
  REQUIRE((engine.prepared() && engine.piano() == piano));
  CHECK(engine.piano()->spec().own_partials_strength == 1.0);
  p->watch_threads();
  REQUIRE(engine.on_live_board());
  CHECK(engine.live_piano()->spec().own_partials_strength == 2.0);
  CHECK(same_sound(played(*p), alone(kRate, {{pp::damper_strength_scale, 2.0F}}, made_board())));
}
