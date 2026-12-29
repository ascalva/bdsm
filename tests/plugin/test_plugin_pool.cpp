// -- Tests / Plug-in pool: BDSM Piano's threads, behind JUCE's processor ------------------------------------
// OBJECT:    what engine_processor.cpp adds around a WorkerPool (worker_pool.hpp): the thread settings, from
//            the user's file and the environment; the engine's jobs bound to the pool of each prepare; each
//            block, and each part of a block that a flood of events splits, given to the pool; the timer's
//            watch and the log's lines; the host's workgroups as JUCE delivers them (macOS); a host that
//            breaks the rules about its threads; and the instance's end.
// INVARIANT: whatever a case does with threads, the samples are those of an instance that has none
//            (Hosted::same_without_threads); every wait is bounded, and every case that makes threads runs
//            under the watchdog; no case reads the settings of whoever runs it.
// ENFORCED:  test (these cases), each with a TIMEOUT, RUN_SERIAL (tests/plugin/CMakeLists.txt), on macOS, on
//            Linux and under RealtimeSanitizer.
// SEE:       test_worker_pool.cpp (the pool itself, without JUCE: every rule it decides by);
//            test_plugin_realtime.cpp (what a block may do on each thread); engine_processor.hpp (whose
//            thread is whose); host_fixture.hpp (AudioThread).
//
// The rules that say how many threads a block gets are tested without JUCE, block by block. Here it is enough
// that the processor asks them, and does as they say. So most cases use the test mode, whose count every
// block must have, whatever the machine and whoever calls; and the few that want a live host's pool use a
// real-time thread, where the system grants one.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

#if defined(__APPLE__)
#include <AudioToolbox/AudioWorkInterval.h>
#include <cerrno>
#include <os/workgroup.h>
#endif

#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/stub_piano.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/topology.hpp"
#include "bdsm/rt/executor.hpp"

#include "block_pool_fixture.hpp"
#include "host_fixture.hpp"
#include "juce_workgroup_traits.hpp"
#include "piano_plugin.hpp"
#include "plugin_test_util.hpp"
#include "thread_settings.hpp"
#include "watchdog.hpp"
#include "worker_pool.hpp"
#if defined(__APPLE__)
#include "juce_workgroup_mac.hpp"
#endif

namespace {

using bdsm::plugin::EngineProcessor;
using bdsm::plugin::parse_threads;
using bdsm::plugin::plan_for;
using bdsm::plugin::PoolKind;
using bdsm::plugin::PoolPlan;
using bdsm::plugin::PoolReport;
using bdsm::plugin::ThreadSettings;
using bdsm::plugin::test::Environment;
using bdsm::plugin::test::Log;
using bdsm::plugin::test::make_piano;
using bdsm::plugin::test::SettingsFile;
using bdsm::pools::ThreadClass;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::realtime_granted;
using bdsmtest::block_pool::TimeBound;
using bdsmtest::block_pool::wait_until;
using bdsmtest::host::AudioThread;
using bdsmtest::host::field;
using bdsmtest::host::Folder;
using bdsmtest::host::report_lines;

constexpr double kRate = 48000.0;
/// The bound of a wait for a thread or a timer [s]: a margin, never waited out by a pass, and long enough for
/// a machine whose other programs leave this one little.
constexpr double kBoundS = 10.0 * kSlow;

// ===========================================================================================================
// An instance in a host's hands
// ===========================================================================================================

/// One of the host's blocks: its length, and the number and the seed of its events; or a reset in its place.
struct Block {
  int n = 0;
  int events = 0;
  std::uint32_t seed = 0;
  bool reset = false;
};

/// The block's events: notes struck and let go, and now and then the pedal, anywhere in it.
juce::MidiBuffer midi_of(const Block& b) {
  juce::MidiBuffer midi;
  std::mt19937 rng(b.seed);
  const auto draw = [&rng](int k) { return static_cast<int>(rng() % static_cast<unsigned>(k)); };
  for (int i = 0; i < b.events && b.n > 0; ++i) {
    const int at = draw(b.n);
    const int note = 21 + draw(88);
    const int what = draw(8);
    if (what == 0) {
      midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, draw(2) * 127), at);
    } else if (what < 3) {
      midi.addEvent(juce::MidiMessage::noteOff(1, note), at);
    } else {
      midi.addEvent(juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(1 + draw(60))), at);
    }
  }
  return midi;
}

/// A BDSM Piano with a settings file of the test's own. The test's thread prepares it and is its message
/// thread; its blocks run on whichever thread calls block(). It keeps them, for same_without_threads().
class Hosted {
 public:
  SettingsFile settings;                                 ///< its settings; no file until one is written
  std::unique_ptr<EngineProcessor> proc = make_piano();  ///< the instance

  Hosted() { proc->set_settings_file(settings.file()); }

  /// The host prepares it.
  void prepare(int max_block = 512) {
    blocks_.clear();
    out_.clear();
    max_block_ = max_block;
    proc->prepareToPlay(kRate, max_block);
  }
  /// The host's next block, on the calling thread.
  void block(int n = 128, int events = 4) {
    blocks_.push_back({n, events, static_cast<std::uint32_t>(rng_())});
    out_.push_back(play(*proc, blocks_.back()));
  }
  /// `count` of them.
  void blocks(int count, int n = 128) {
    for (int b = 0; b < count; ++b) block(n);
  }
  /// The host resets it, between two blocks, on the calling thread.
  void reset() {
    blocks_.push_back({0, 0, 0, true});
    out_.push_back(play(*proc, blocks_.back()));
  }
  /// Its last block was silence.
  [[nodiscard]] bool silent() const {
    const juce::AudioBuffer<float>& b = out_.back();
    for (int c = 0; c < b.getNumChannels(); ++c) {
      for (int i = 0; i < b.getNumSamples(); ++i) {
        if (b.getSample(c, i) != 0.0F) return false;
      }
    }
    return true;
  }
  /// What it played since the prepare is, bit for bit, what an instance without threads plays of the same
  /// events in the same blocks.
  [[nodiscard]] bool same_without_threads() const {
    Hosted other;
    other.settings.write("off");
    other.prepare(max_block_);
    for (std::size_t b = 0; b < blocks_.size(); ++b) {
      const juce::AudioBuffer<float> want = play(*other.proc, blocks_[b]);
      for (int c = 0; c < 2 && blocks_[b].n > 0; ++c) {
        const auto bytes = static_cast<std::size_t>(blocks_[b].n) * sizeof(float);
        if (std::memcmp(want.getReadPointer(c), out_[b].getReadPointer(c), bytes) != 0) return false;
      }
    }
    return true;
  }
  /// Its threads.
  [[nodiscard]] PoolReport report() const { return proc->thread_report(); }

 private:
  static juce::AudioBuffer<float> play(EngineProcessor& p, const Block& b) {
    juce::AudioBuffer<float> buffer(2, b.n);
    buffer.clear();
    if (b.reset) {
      p.reset();
      return buffer;
    }
    juce::MidiBuffer midi = midi_of(b);
    p.processBlock(buffer, midi);
    return buffer;
  }

  std::mt19937 rng_{65};                       ///< the blocks' seeds
  int max_block_ = 512;                        ///< the last prepare's
  std::vector<Block> blocks_;                  ///< the blocks since then
  std::vector<juce::AudioBuffer<float>> out_;  ///< and their samples
};

/// A watchdog that prints the instance's report.
bdsmtest::Watchdog watch(const char* what, const Hosted& h) {
  return bdsmtest::Watchdog(
      what, [&h](std::FILE* f) { std::fputs(bdsm::plugin::json_line(h.report()).c_str(), f); });
}

/// The plan of a preference on this machine, for a live host or a render to a file.
PoolPlan plan_of(const char* threads, bool rendering = false) {
  ThreadSettings s;
  s.threads = *parse_threads(threads);
  return plan_for(s, bdsm::pools::read_topology(), rendering);
}

/// The kind of thread a live host's callback runs on, as far as this system gives one.
ThreadClass live_class() { return realtime_granted() ? ThreadClass::realtime : ThreadClass::interactive; }

/// This machine gives a live host with the preference `threads` a pool that its thread can use.
bool live_pool(const char* threads) {
  return realtime_granted() && plan_of(threads).pool == PoolKind::realtime;
}

/// Waits until the instance's report says `what`, with JUCE's due timers run meanwhile, as this program has
/// no message loop.
template <class What>
bool timers_until(const Hosted& h, What&& what) {
  return wait_until(
      [&] {
        juce::Timer::callPendingTimersSynchronously();
        return what(h.report());
      },
      kBoundS);
}

}  // namespace

// ===========================================================================================================
// The settings
// ===========================================================================================================

// Claim: each prepare reads the user's file, and the environment goes before it; without either the number of
// threads is automatic; a text that is no setting is passed over, and the log names it, and so it does an
// entry nobody reads and a file that is no settings file; the test mode is announced in the log; and the
// plug-in never writes the file. Method: a file of the test's own, rewritten between prepares, as JUCE writes
// it and as the README tells a user to.
TEST_CASE("BDSM Piano's threads: the user's file, and the environment before it", "[plugin][pool]") {
  Log log;
  Hosted h;
  bdsmtest::Watchdog wd = watch("the settings", h);
  h.prepare();
  CHECK(h.report().plan == plan_of("auto"));
  CHECK_FALSE(h.settings.file().existsAsFile());  // read, not made
  for (const char* threads : {"off", "2", "3", "8", "auto"}) {
    INFO("threads = " << threads);
    h.settings.write(threads);
    h.prepare();
    CHECK(h.report().plan == plan_of(threads));
    wd.tick();
  }
  h.settings.write("off", "offline:3");
  h.prepare();
  const PoolPlan mode = h.report().plan;
  CHECK((mode.pool == PoolKind::offline && mode.participants == 3 && mode.exactly && !mode.rules));
  (void)log.take();
  (void)h.proc->watch_threads();
  CHECK(log.take().find("TEST MODE offline:3") != std::string::npos);
  {
    const Environment threads("BDSM_PIANO_THREADS", "2");
    const Environment no_mode("BDSM_PIANO_TEST_POOL", "off");
    h.prepare();
    CHECK(h.report().plan == plan_of("2"));
  }
  const auto by_hand = [&](const char* text) {
    REQUIRE(h.settings.file().replaceWithText(text));
    h.prepare();
    (void)h.proc->watch_threads();
    return log.take();
  };
  (void)log.take();
  CHECK(by_hand("<PROPERTIES><VALUE name=\"threads\" val=\"off\"/></PROPERTIES>") ==
        "BDSM Piano: threads: 1\n");
  CHECK(h.report().plan == plan_of("off"));
  CHECK(by_hand("<PROPERTIES><VALUE name=\"Threads\" val=\"off\"/></PROPERTIES>").empty());  // any case
  CHECK(h.report().plan == plan_of("off"));
  CHECK(by_hand("<PROPERTIES><VALUE name=\"thread\" val=\"off\"/></PROPERTIES>")
            .find("an entry nobody reads: \"thread\"") != std::string::npos);
  CHECK(h.report().plan == plan_of("auto"));
  CHECK(by_hand("threads = off").find("the settings cannot be read: ") != std::string::npos);
  CHECK(h.report().plan == plan_of("auto"));
  h.settings.write("many");
  const juce::String before = h.settings.file().loadFileAsString();
  h.prepare();
  CHECK(h.report().plan == plan_of("auto"));
  (void)h.proc->watch_threads();
  CHECK(log.take().find("the settings' threads \"many\" is passed over") != std::string::npos);
  (void)h.proc->watch_threads();
  CHECK(log.take().empty());  // said once
  h.block();
  h.proc->releaseResources();
  h.proc.reset();
  CHECK(h.settings.file().loadFileAsString() == before);
}

// Claim: with threads_read = live the timer looks at the user's file while the instance plays, and a change
// of `threads` holds from the next block on, with no prepare: fewer threads, one, as many as before; more
// than the last prepare made wait for the next. Without the entry, or with "start", a change waits for the
// next prepare. Read live, nothing else in the file counts before then, not even threads_read; a file that is
// gone means "auto"; one that cannot be read changes nothing, and the log names it once, if it is still there
// at a second look; a text that is no setting counts as at a prepare. A choice in the environment stays. The
// samples are the same throughout. Method: a render to a file, whose pool every caller may use and no rule
// lowers; a look at the file half a second after each change, and once JUCE's own timer.
TEST_CASE("BDSM Piano's threads: a setting read while it plays", "[plugin][pool]") {
  const int most = plan_of("8", true).participants;
  if (most < 2) SKIP("too few performance cores for two threads");
  const int high = std::min(3, most);  // two settings, one thread apart, and their texts
  const int low = high - 1;
  const char* const high_text = high == 3 ? "3" : "2";
  const char* const low_text = high == 3 ? "2" : "off";
  const int automatic = std::min(high, plan_of("auto", true).participants);
  Log log;
  Hosted h;
  h.proc->setNonRealtime(true);
  bdsmtest::Watchdog wd = watch("a setting read live", h);
  // A look, once the last one is long enough ago, and a block; the participants allowed then.
  const auto look = [&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    wd.tick();
    (void)h.proc->watch_threads();
    h.block();
    return h.report().allowed;
  };
  const auto live = [&](const char* threads) { h.settings.write(threads, {}, {}, "live"); };
  const auto by_hand = [&](const juce::String& text) { REQUIRE(h.settings.file().replaceWithText(text)); };
  const auto entry = [](const char* name, const char* text) {
    return juce::String("<VALUE name=\"") + name + "\" val=\"" + text + "\"/>";
  };
  const auto file = [&](const juce::String& entries) { by_hand("<PROPERTIES>" + entries + "</PROPERTIES>"); };

  for (const char* when : {"", "start"}) {
    INFO("threads_read = " << when);
    h.settings.write(high_text, {}, {}, when);
    h.prepare();
    live("off");
    CHECK(look() == high);
    CHECK(h.report().changes == 0);
  }
  h.prepare();  // "off", read live
  CHECK(h.report().plan == plan_of("off", true));
  live(high_text);
  CHECK(look() == 1);  // there is no pool: more threads need a prepare
  CHECK((h.report().wanted == high && h.report().workers == 0));
  h.prepare();
  CHECK(h.report().plan == plan_of(high_text, true));
  (void)h.proc->watch_threads();
  CHECK(log.take().find("nobody reads") == std::string::npos);  // threads_read is an entry like the others
  h.block();
  CHECK((h.report().full == 1 && h.report().blocks == 1));
  live(low_text);
  CHECK(look() == low);
  CHECK((h.report().full == 1 && h.report().blocks == 2));  // that block had one thread fewer
  CHECK(log.take() ==
        "BDSM Piano: threads: " + std::to_string(low) + " from now on, as the settings have changed\n");
  CHECK((h.report().workers == high - 1 && h.report().prepares == 4));
  live("off");
  CHECK(look() == 1);
  file(entry("threads", "8"));  // more than there are; and no threads_read any more: read live all the same
  CHECK(look() == high);
  CHECK(h.report().full == 2);
  CHECK((h.report().wanted == most && h.report().plan.participants == high));
  CHECK((log.take().find("(" + std::to_string(most) + " after the next prepare)") != std::string::npos) ==
        (most > high));
  file(entry("threads", low_text) + entry("test_pool", "offline:2") + entry("nobody", "reads this"));
  CHECK(look() == low);
  CHECK(h.report().test == bdsm::plugin::TestPool::Mode::none);

  // Files that are no settings, whole or half written.
  (void)log.take();
  for (const char* odd : {"threads = 3", ""}) {
    INFO("the file: " << odd);
    by_hand(odd);
    CHECK(look() == low);
    CHECK(log.take().empty());
    CHECK(look() == low);
    CHECK(log.take().find("the settings cannot be read: ") != std::string::npos);
    CHECK(look() == low);
    CHECK(log.take().empty());  // said once
  }
  const char* const half = "<PROPERTIES><VALUE name=\"threads\" va";
  by_hand(half);
  CHECK(look() == low);
  file(entry("threads", high_text));  // and now it is whole
  CHECK(look() == high);
  CHECK(log.take().find("cannot be read") == std::string::npos);
  by_hand(half);  // seen before, but a whole one has come since: this is a new one, half written
  CHECK(look() == high);
  CHECK(log.take().empty());
  file(entry("threads", "off"));
  CHECK(look() == 1);
  (void)log.take();
  file(entry("threads", "many"));  // passed over: "auto"
  CHECK(look() == automatic);
  CHECK(log.take().find("the settings' threads \"many\" is passed over") != std::string::npos);
  CHECK(look() == automatic);
  CHECK(log.take().empty());
  file(entry("threads", "off"));
  CHECK(look() == 1);
  h.settings.file().deleteFile();
  CHECK(look() == automatic);
  live("many");  // what a prepare has named, no look names again
  h.prepare();
  (void)h.proc->watch_threads();
  CHECK(log.take().find("the settings' threads \"many\" is passed over") != std::string::npos);
  (void)look();
  CHECK(log.take().empty());

  // The environment wins; and JUCE's timer looks by itself, about twice a second.
  live(high_text);
  {
    const Environment threads("BDSM_PIANO_THREADS", low_text);
    h.prepare();
    const std::uint64_t changes = h.report().changes;
    live(low == 1 ? high_text : "off");
    CHECK(look() == low);
    CHECK((h.report().plan == plan_of(low_text, true) && h.report().changes == changes));
  }
  live(high_text);
  {
    const Environment read("BDSM_PIANO_THREADS_READ", "start");
    h.prepare();
    live(low_text);
    CHECK(look() == high);
  }
  live(high_text);
  h.prepare();
  h.block();
  live(low_text);
  CHECK(timers_until(h, [low](const PoolReport& r) { return r.allowed == low; }));
  const auto looked = std::chrono::steady_clock::now();
  live(high_text);
  (void)h.proc->watch_threads();
  const bool at_once = h.report().allowed == high;
  if (std::chrono::steady_clock::now() - looked < std::chrono::milliseconds(300)) CHECK_FALSE(at_once);
  h.block();
  CHECK(h.same_without_threads());
}

// Claim: a plug-in that names no prefix for its environment reads none. Method: the variable that an empty
// prefix would give.
TEST_CASE("BDSM Piano's threads: no prefix, no environment", "[plugin][pool]") {
  static constexpr bdsm::plugin::PluginInfo kInfo{.state_schema = "x/1", .scene = "x"};
  const Environment threads("_THREADS", "off");
  const SettingsFile none;
  bdsm::plugin::Processor<bdsm::engine::StubPiano> p(kInfo);
  p.set_settings_file(none.file());
  p.prepareToPlay(kRate, 128);
  CHECK(p.thread_report().plan == plan_of("auto"));
}

// Claim: the user's file is where engine_processor.hpp says it is. Method: the path the options give.
TEST_CASE("BDSM Piano's threads: where the settings file is", "[plugin][pool]") {
  const juce::File file = EngineProcessor::settings_options().getDefaultFile();
#if defined(__APPLE__)
  CHECK(file == juce::File("~/Library/Application Support/BDSM/BDSM Piano.settings"));
#else
  CHECK(file == juce::File("~/.config/BDSM/BDSM Piano.settings"));
#endif
}

// ===========================================================================================================
// The samples
// ===========================================================================================================

// Claim: at every preference, playing live and rendering to a file, the samples are those of an instance
// without threads, for blocks of 1 to 4,096 samples (beyond the length the host prepared for); and under a
// count the workers were let in: to every block of a render, and to some of a live host's (whose safety rules
// may keep them out for a while on a loaded machine). Method: 36 blocks of twelve lengths, after one that
// shows the timer's watch who calls.
TEST_CASE("BDSM Piano's threads: the same samples at every setting", "[plugin][pool]") {
  constexpr std::array<int, 12> kLengths{1, 2, 31, 32, 33, 64, 127, 128, 500, 512, 1000, 4096};
  for (const bool rendering : {false, true}) {
    AudioThread host(rendering ? ThreadClass::interactive : live_class());
    for (const char* threads : {"auto", "2", "3", "4"}) {
      INFO((rendering ? "rendering" : "live") << ", threads = " << threads);
      Hosted h;
      h.settings.write(threads);
      h.proc->setNonRealtime(rendering);
      bdsmtest::Watchdog wd = watch("every setting", h);
      h.prepare();
      const PoolPlan plan = h.report().plan;
      CHECK(plan == plan_of(threads, rendering));
      host.run([&] { h.block(); });
      CHECK(h.proc->watch_threads());
      for (int round = 0; round < 3; ++round) {
        for (const int n : kLengths) host.run([&] { h.block(n); });
        wd.tick();
      }
      const PoolReport r = h.report();
      CHECK(r.host_blocks == 37);
      // Without the real-time class to give, this "live" host is an ordinary caller: the wrong one for its
      // pool.
      CHECK(r.mismatch == (plan.pool == PoolKind::realtime && !realtime_granted()));
      if (plan.exactly && rendering) CHECK(r.full == r.blocks);
      if (plan.exactly && !rendering && realtime_granted()) CHECK(r.full > 0);
      CHECK(h.same_without_threads());
    }
  }
}

// Claim: a block with more events than the engine's queue holds is played in parts, and each part is a block
// of the pool's, with all its threads, and with the stamps that the workers' interval needs (macOS: none was
// missing in the blocks its driver joined); the samples are those of the same parts without threads. Method:
// blocks with three queues full of events, each after one with a single event, in the test mode. (After a
// block that came a tenth of a second too late the live pool plays on without its workers, as it should; then
// only the samples are judged.)
TEST_CASE("BDSM Piano's threads: each part of a flooded block has them", "[plugin][pool]") {
  for (const char* mode : {"offline:2", "realtime:2"}) {
    if (std::strcmp(mode, "realtime:2") == 0 && !realtime_granted()) continue;
    INFO(mode);
    Hosted h;
    h.settings.write("", mode);
    bdsmtest::Watchdog wd = watch("a flood", h);
    h.prepare();
    const bool driven = h.report().groups.driver > 0;  // the interval's driver: wait for it to have come
    const TimeBound on(kBoundS);
    for (int i = 0; i < 10 || (driven && h.report().groups.started == 0 && on.left()); ++i) {
      h.block(512, 1);
      h.block(512, 3 * bdsm::engine::Engine::kMaxEventsPerBlock);
    }
    const PoolReport r = h.report();
    CHECK(r.blocks == 2 * r.host_blocks);  // one part and three
    if (r.too_late == 0) CHECK(r.full == r.blocks);
    CHECK((r.groups.started > 0) == driven);
    CHECK(r.groups.unstamped == 0);
    CHECK(h.proc->engine().dropped_events() == 0);
    CHECK(h.same_without_threads());
  }
}

// Claim: a prepare that the engine refuses leaves the instance without threads, and silent; the next one is
// like any other. Method: a sample rate of 0.
TEST_CASE("BDSM Piano's threads: a refused prepare leaves none", "[plugin][pool]") {
  Hosted h;
  h.settings.write("", "offline:2");
  bdsmtest::Watchdog wd = watch("a refused prepare", h);
  h.proc->prepareToPlay(0.0, 512);
  CHECK((h.report().workers == 0 && h.report().serial && h.report().refused));
  h.block();
  CHECK(h.silent());
  h.prepare();
  h.blocks(3);
  CHECK(h.report().full == 3);
  CHECK(h.same_without_threads());
}

namespace {

/// An engine without a sound, that may refuse its pool and that says how many reports were written when it
/// went.
class QuietEngine final : public bdsm::engine::Engine {
 public:
  static inline bool refuse = false;       ///< bind_executor fails
  static inline std::string reports;       ///< the report folder; empty: nobody asks
  static inline std::size_t lines_at_end;  ///< the lines in it as the last engine went
  QuietEngine() noexcept : Engine({}) {}
  ~QuietEngine() {
    if (!reports.empty()) lines_at_end = report_lines(reports).size();
  }
  template <bdsm::rt::WaitPolicy Wait>
  bdsm::Status bind_executor(bdsm::rt::Executor& /*pool*/) noexcept {
    return refuse ? bdsm::Status::not_ready : bdsm::Status::ok;
  }

 private:
  bdsm::Status on_prepare(double /*fs*/, int /*max_block*/) noexcept override { return bdsm::Status::ok; }
  void on_reset() noexcept BDSM_NONBLOCKING override {}
  void on_midi(const bdsm::engine::MidiMessage& /*m*/) noexcept BDSM_NONBLOCKING override {}
  void on_param(int /*index*/, float /*value*/) noexcept BDSM_NONBLOCKING override {}
  void render(const float* /*in_l*/, const float* /*in_r*/, float* l, float* r,
              int n) noexcept BDSM_NONBLOCKING override {
    std::fill(l, l + n, 0.0F);
    std::fill(r, r + n, 0.0F);
  }
};
constexpr bdsm::plugin::PluginInfo kQuiet{.state_schema = "x/1", .scene = "x"};  ///< its plug-in

}  // namespace

// Claim: an engine that refuses the pool it was prepared for gets none, and the report says so. Method: an
// engine that refuses.
TEST_CASE("BDSM Piano's threads: an engine that refuses its pool", "[plugin][pool]") {
  SettingsFile settings;
  settings.write("", "offline:2");
  bdsm::plugin::Processor<QuietEngine> p(kQuiet);
  p.set_settings_file(settings.file());
  QuietEngine::refuse = true;
  p.prepareToPlay(kRate, 128);
  QuietEngine::refuse = false;
  PoolReport r = p.thread_report();
  CHECK((r.refused && r.serial && r.workers == 0));
  p.prepareToPlay(kRate, 128);
  r = p.thread_report();
  CHECK((!r.refused && !r.serial && r.workers == 1));
}

// ===========================================================================================================
// The host's threads, and the watch over them
// ===========================================================================================================

// Claim: a host that prepares, plays and pumps its messages on one ordinary thread, as the validators do, is
// given the real-time pool first, whose workers stay out of its blocks, and from the next prepare on the
// offline one, with workers in every block; so it goes on, prepare after prepare. And a host that calls every
// block from another thread is served too. Method: both hosts, against the reports.
TEST_CASE("BDSM Piano's threads: a host on one ordinary thread, and one on many", "[plugin][pool]") {
  if (plan_of("2").pool == PoolKind::none) SKIP("too few performance cores for a pool");
  Hosted h;
  h.settings.write("2");
  bdsmtest::Watchdog wd = watch("one ordinary thread", h);
  for (int round = 0; round < 4; ++round) {
    INFO("round " << round);
    h.prepare();
    CHECK(h.report().plan.pool == (round == 0 ? PoolKind::realtime : PoolKind::offline));
    h.blocks(4);
    CHECK(h.proc->watch_threads());
    const PoolReport r = h.report();
    CHECK(r.full == (round == 0 ? 0U : 4U));
    CHECK((r.mismatch == (round == 0) && r.realtime_prepares == 0));
    CHECK(h.same_without_threads());
    wd.tick();
  }
  h.prepare();
  for (int b = 0; b < 12; ++b) std::thread([&] { h.block(); }).join();
  (void)h.proc->watch_threads();  // the last caller is gone: nobody to match
  CHECK(h.report().full == 12);
  CHECK(h.same_without_threads());
}

// Claim: after a prepare the timer watches for a caller, by itself, on the message thread; it finds a live
// host's class, and the workers get it and join its blocks; after the release no timer runs. Method: JUCE's
// pending timers run by hand, as this test has no message loop.
TEST_CASE("BDSM Piano's threads: the timer finds the caller", "[plugin][pool]") {
  Hosted h;
  h.settings.write("2");
  AudioThread host(live_class());
  bdsmtest::Watchdog wd = watch("the timer", h);
  const auto pump = [&] {
    juce::Timer::callPendingTimersSynchronously();
    return h.report().caller_seen;
  };
  h.prepare();
  host.run([&] { h.block(); });
  CHECK_FALSE(h.report().caller_seen);
  CHECK(wait_until(pump, kBoundS));
  PoolReport r = h.report();
  CHECK(r.caller_realtime == host.realtime());
  if (host.realtime() && r.plan.pool == PoolKind::realtime) {
    CHECK((r.ready == 1 && !r.mismatch));
    host.run([&] { h.blocks(5); });
    r = h.report();
    CHECK(r.full > 0);
  }
  CHECK(h.same_without_threads());
  h.proc->releaseResources();
  h.prepare();  // forgets the caller
  h.proc->releaseResources();
  host.run([&] { h.block(); });
  CHECK_FALSE(wait_until(pump, 0.1));  // five of its periods: nobody looks
}

// Claim: the timer runs 50 times a second from a prepare until a watch has seen a caller, and twice a second
// after; a prepare on a real-time thread leaves it as it was; a release stops it, and no watch starts it
// again. Method: its period after each.
TEST_CASE("BDSM Piano's threads: the timer's rates", "[plugin][pool]") {
  Hosted h;
  h.settings.write("2");
  AudioThread host(live_class());
  bdsmtest::Watchdog wd = watch("the timer's rates", h);
  CHECK(h.proc->watch_period_ms() == 0);
  h.prepare();
  CHECK(h.proc->watch_period_ms() == 20);
  CHECK_FALSE(h.proc->watch_threads());  // nobody has called
  CHECK(h.proc->watch_period_ms() == 20);
  host.run([&] { h.block(); });
  CHECK(h.proc->watch_threads());
  CHECK(h.proc->watch_period_ms() == 500);
  if (host.realtime()) {
    host.run([&] { h.prepare(); });
    CHECK(h.proc->watch_period_ms() == 500);
  }
  h.proc->releaseResources();
  CHECK(h.proc->watch_period_ms() == 0);
  (void)h.proc->watch_threads();
  CHECK(h.proc->watch_period_ms() == 0);
  if (host.realtime()) {
    host.run([&] { h.prepare(); });
    CHECK(h.proc->watch_period_ms() == 0);
  }
}

// Claim: the timer goes on watching once it has seen a caller: a host whose blocks then come from another
// kind of thread is noticed. Method: a real-time caller, then an ordinary one, and JUCE's timers.
TEST_CASE("BDSM Piano's threads: the timer goes on watching", "[plugin][pool]") {
  if (!live_pool("2")) SKIP("no real-time pool on this machine");
  Hosted h;
  h.settings.write("2");
  AudioThread live(ThreadClass::realtime);
  AudioThread other(ThreadClass::interactive);
  bdsmtest::Watchdog wd = watch("another caller", h);
  h.prepare();
  live.run([&] { h.block(); });
  CHECK(timers_until(h, [](const PoolReport& r) { return r.ready == 1; }));
  other.run([&] { h.block(); });
  CHECK(timers_until(h, [](const PoolReport& r) { return r.mismatch; }));
}

// Claim: a host may call nothing for a while and then go on, as one does whose device is switched off and on
// or whose sound settings are open. The piano goes on from where it was: the notes that rang ring on, sample
// for sample as in an instance that has no threads and knows of no pause; and after each pause the workers
// take part again, whether the host's old thread calls or a new one. They need no message loop for that, if
// there was one when the blocks began. In a host that never has one there are no workers, before the pauses
// and after them. And a pause is not taken for lateness. Method: three instances that one real-time thread
// calls in turn, block by block, like the tracks of a song; the test is the message loop of the first all the
// time, of the second until its worker is ready, and of the third never. Pauses of 0.05, 0.2, 2 and 10 s with
// notes ringing; after each, blocks until the first and the second have each had ten in a row with all their
// threads. (That is for a machine that has time. Where another program or a hypervisor takes a worker's core
// away now and then, the pool sends its worker away, and if that happens again soon for twice as long, 44 s
// at most. An instance that has done so has shown enough with one such block, and plays no more until the
// next pause, or its waits would only grow. And where a block takes a tenth of a second too long, its worker
// gives its class up and has it back only from the message loop: the second instance gets one for a moment
// then.)
TEST_CASE("BDSM Piano's threads: a host that calls nothing for a while", "[plugin][pool]") {
  if (!live_pool("2")) SKIP("no real-time pool on this machine");
  struct Pause {
    double seconds;   ///< the host calls nothing for so long,
    bool new_thread;  ///< and then from another thread than before
  };
  constexpr int kInARow = 10;
  constexpr double kPatienceS = 6.0 * kBoundS;
  std::array<Hosted, 3> h;
  Hosted& looked_after = h[0];
  Hosted& left_alone = h[1];
  Hosted& never_seen = h[2];
  auto host = std::make_unique<AudioThread>(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("a host that calls nothing for a while", looked_after);
  for (Hosted& x : h) {
    x.settings.write("2");
    x.prepare();
  }
  // A block of each instance, or of those that have not shown yet what they are to show; how long it took
  // [s].
  std::array<bool, 3> shown{};
  const auto round = [&](int events) {
    double took_s = 0.0;
    host->run([&] {
      const auto begin = std::chrono::steady_clock::now();
      for (std::size_t i = 0; i < h.size(); ++i) {
        if (!shown[i]) h[i].block(128, events);
      }
      took_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    });
    (void)looked_after.proc->watch_threads();
    if (left_alone.report().out_of_class > 0) (void)left_alone.proc->watch_threads();
    wd.tick();
    return took_s;
  };
  // Rounds until the first two have shown that their workers are there, or the time is over; how many it
  // took, or 0.
  const auto all_there = [&] {
    std::array<int, 2> in_a_row{};
    int rounds = 0;
    for (const TimeBound on(kPatienceS); !(shown[0] && shown[1]) && on.left(); ++rounds) {
      const std::uint64_t before[2] = {h[0].report().together, h[1].report().together};
      (void)round(4);
      for (std::size_t i = 0; i < in_a_row.size(); ++i) {
        if (shown[i]) continue;
        const PoolReport r = h[i].report();
        in_a_row[i] = r.together > before[i] ? in_a_row[i] + 1 : 0;
        const bool disturbed = r.stalls + r.lowered + r.too_late + r.no_pause > 0;
        shown[i] = in_a_row[i] >= (disturbed ? 1 : kInARow);
      }
    }
    return std::exchange(shown, {}) == std::array{true, true, false} ? rounds : 0;
  };
  // How often the pools of the first two have found their host a tenth of a second behind.
  const auto found_behind = [&] { return h[0].report().too_late + h[1].report().too_late; };

  (void)round(4);
  (void)left_alone.proc->watch_threads();
  REQUIRE((looked_after.report().ready == 1 && left_alone.report().ready == 1));
  REQUIRE(all_there() > 0);
  for (const Pause& pause : {Pause{0.05, false}, {0.2, false}, {0.2, true}, {2.0, true}, {10.0, false}}) {
    INFO("after " << pause.seconds << " s, on " << (pause.new_thread ? "a new" : "the old") << " thread");
    if (pause.new_thread) host.reset();
    for (const TimeBound on(pause.seconds); on.left();) {
      (void)looked_after.proc->watch_threads();
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (pause.new_thread) host = std::make_unique<AudioThread>(ThreadClass::realtime);
    const std::uint64_t behind = found_behind();
    if (round(0) < 0.1) CHECK(found_behind() == behind);  // else the machine itself was late
    for (const Hosted& x : h) CHECK_FALSE(x.silent());
    const int rounds = all_there();
    INFO("their threads were there after " << rounds << " rounds");
    REQUIRE(rounds > 0);
  }
  const PoolReport r = never_seen.report();
  CHECK((r.pending && r.ready == 0 && r.full == 0));
  for (const Hosted& x : h) {
    CHECK(x.same_without_threads());
    wd.tick();
  }
}

// Claim: the preference reaches each block as it was meant: under "auto" silence wakes nobody, although the
// workers are ready. (test_worker_pool.cpp has the rest.) Method: blocks without a note, on the matched pool,
// once the instrument has had a quarter of a second to see that nothing sounds: the whole piano looks every
// 50 ms, and believes it when two looks agree.
TEST_CASE("BDSM Piano's threads: under auto silence wakes nobody", "[plugin][pool]") {
  if (!live_pool("auto")) SKIP("no real-time pool on this machine");
  Hosted h;
  h.settings.write("auto");
  AudioThread host(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("silence", h);
  h.prepare();
  host.run([&] { h.block(128, 0); });
  CHECK(h.proc->watch_threads());
  CHECK(h.report().ready > 0);
  host.run([&] {
    for (int b = 0; b < 100; ++b) h.block(128, 0);
  });
  const PoolReport before = h.report();
  host.run([&] {
    for (int b = 0; b < 20; ++b) h.block(128, 0);
  });
  const PoolReport after = h.report();
  CHECK((after.blocks == before.blocks + 20 && after.wakes == before.wakes));
}

// Claim: a host that turns to rendering without a prepare, as JUCE's VST3 wrapper may at any block, has one
// participant from the next block on. Method: a live host, its word changed between two blocks.
TEST_CASE("BDSM Piano's threads: a host that turns to rendering", "[plugin][pool]") {
  if (!live_pool("2")) SKIP("no real-time pool on this machine");
  Hosted h;
  h.settings.write("2");
  AudioThread host(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("a host that turns", h);
  h.prepare();
  host.run([&] { h.block(); });
  CHECK(h.proc->watch_threads());
  host.run([&] { h.blocks(3); });
  const std::uint64_t full = h.report().full;
  CHECK(full > 0);
  h.proc->setNonRealtime(true);
  host.run([&] { h.blocks(3); });
  CHECK((h.report().full == full && h.report().turned == 3));
  CHECK(h.same_without_threads());
}

// Claim: a prepare on the host's real-time thread, as JUCE's AU wrapper may make one from its reset, gives
// the instance no threads and stops none; its blocks have the right samples; and the next prepare on an
// ordinary thread gives it threads again. Method: a live host whose audio thread prepares.
TEST_CASE("BDSM Piano's threads: a prepare on the audio thread", "[plugin][pool]") {
  if (!realtime_granted()) SKIP("the system gives this process no real-time class");
  if (plan_of("2").pool == PoolKind::none) SKIP("too few performance cores for a pool");
  Hosted h;
  h.settings.write("2");
  AudioThread host(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("a prepare on the audio thread", h);
  h.prepare();
  host.run([&] { h.block(); });
  CHECK(h.proc->watch_threads());
  host.run([&] {
    h.prepare();
    h.blocks(5);
  });
  PoolReport r = h.report();
  CHECK((r.serial && r.realtime_prepares == 1 && r.prepares == 2 && r.workers == 1));
  CHECK(h.same_without_threads());
  h.prepare();
  host.run([&] { h.block(); });
  CHECK(h.proc->watch_threads());
  host.run([&] { h.blocks(5); });
  r = h.report();
  CHECK((!r.serial && r.full > 0));
  CHECK(h.same_without_threads());
}

#if defined(__APPLE__)

namespace {
/// The calling thread is in a workgroup: the system refuses it `another` with EALREADY.
bool in_a_workgroup(os_workgroup_t another) {
  os_workgroup_join_token_s token{};
  const int error = os_workgroup_join(another, &token);
  if (error == 0) os_workgroup_leave(another, &token);
  return error == EALREADY;
}
}  // namespace

// Claim: JUCE's workgroups do what the ring asks of them: a slot's copy is that workgroup and no other, a
// thread that joins through it is inside until it leaves, and a slot that was cleared holds none. (No report
// can show this, since JUCE does not say whether a join worked.) Method: two real workgroups, and a thread
// that tries the second while it should be in the first.
TEST_CASE("BDSM Piano's threads: JUCE's workgroups through the ring's calls", "[plugin][pool]") {
  using Traits = bdsm::plugin::JuceGroupTraits;
  os_workgroup_interval_t a = AudioWorkIntervalCreate("BDSM test a", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
  os_workgroup_interval_t b = AudioWorkIntervalCreate("BDSM test b", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
  REQUIRE((a != nullptr && b != nullptr));
  const juce::AudioWorkgroup first = bdsm::plugin::test::juce_workgroup(a);
  const juce::AudioWorkgroup second = bdsm::plugin::test::juce_workgroup(b);
  CHECK((Traits::null(juce::AudioWorkgroup{}) && !Traits::null(first)));
  Traits::Stored slot;
  Traits::store(slot, first);
  CHECK((Traits::same(slot, first) && !Traits::same(slot, second)));
  AudioThread worker(ThreadClass::realtime);
  std::array<bool, 3> inside{};
  worker.run([&] {
    Traits::Token token;
    inside[0] = in_a_workgroup(b);
    (void)Traits::join(slot, token);
    inside[1] = in_a_workgroup(b);
    Traits::leave(slot, token);
    inside[2] = in_a_workgroup(b);
  });
  CHECK((!inside[0] && inside[1] && !inside[2]));
  Traits::clear(slot);
  CHECK(Traits::null(slot));
  os_release(a);
  os_release(b);
}

// Claim: the workgroup a host delivers through JUCE reaches the workers, who leave the private interval for
// it and come back when the host takes it away; the instance holds its own reference, so the host's may go
// while the workers are inside. Method: a real workgroup, wrapped as JUCE's device and AU code wrap one,
// delivered on the audio thread; the test mode, whose workers are real time whoever calls.
TEST_CASE("BDSM Piano's threads: they follow the host's workgroup", "[plugin][pool]") {
  Hosted h;
  h.settings.write("", "realtime:3");
  AudioThread host(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("the host's workgroup", h);
  h.prepare();
  host.run([&] { h.blocks(5); });
  // A worker moves at a block it wakes for, and on a busy machine it may sleep through several: so a block at
  // each look.
  const auto where = [&](int in_interval, int in_host) {
    const bool there = wait_until(
        [&] {
          host.run([&] { h.block(); });
          const bdsm::plugin::WorkgroupReport g = h.report().groups;
          return g.in_interval == in_interval && g.in_host == in_host;
        },
        kBoundS);
    if (!there) UNSCOPED_INFO(bdsm::plugin::json_line(h.report()));
    return there;
  };
  CHECK(where(2, 0));
  os_workgroup_interval_t own =
      AudioWorkIntervalCreate("BDSM test host", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
  REQUIRE(own != nullptr);
  juce::AudioWorkgroup group = bdsm::plugin::test::juce_workgroup(own);
  os_release(own);
  REQUIRE(static_cast<bool>(group));
  host.run([&] {
    h.proc->audioWorkgroupContextChanged(group);
    h.blocks(5);
  });
  CHECK(where(0, 2));
  group.reset();  // the host lets go of it; the workers are still inside
  host.run([&] { h.blocks(5); });
  host.run([&] {
    h.proc->audioWorkgroupContextChanged(juce::AudioWorkgroup{});
    h.blocks(5);
  });
  CHECK(where(2, 0));
  CHECK(h.proc->watch_threads());  // and lets go of the instance's own reference
  const bdsm::plugin::WorkgroupReport g = h.report().groups;
  CHECK((g.ring_changes == 2 && g.ring_gave_up == 0 && g.failures == 0 && g.started > 0));
  CHECK(h.same_without_threads());
}

namespace {
/// Keeps the time between a block's start and its deadline as a worker is told them [ticks].
struct Deadlines final : bdsm::pools::PoolObserver {
  std::atomic<std::uint64_t> ticks{0};  ///< the last block's
  void attach(int /*worker*/) noexcept override {}
  void region_open(int /*worker*/, const bdsm::pools::BlockInfo& b) noexcept BDSM_NONBLOCKING override {
    ticks.store(b.timing.deadline_abs - b.timing.start_abs, std::memory_order_relaxed);
  }
  void region_close(int /*worker*/, const bdsm::pools::BlockInfo& /*b*/) noexcept BDSM_NONBLOCKING override {}
  void note_park(int /*worker*/, std::uint64_t /*block*/) noexcept BDSM_NONBLOCKING override {}
  void note_wake(std::uint64_t /*block*/) noexcept BDSM_NONBLOCKING override {}
};
}  // namespace

// Claim: the workers' deadline is the block's own length after its start, at the host's sample rate, whatever
// length the host prepared for. Method: blocks of 256 samples after a prepare for 512, seen from a worker.
TEST_CASE("BDSM Piano's threads: a block's deadline", "[plugin][pool]") {
  Deadlines seen;  // before the instance: its workers are gone before it is
  Hosted h;
  h.settings.write("", "realtime:2");
  bdsmtest::Watchdog wd = watch("a deadline", h);
  auto* const piano = dynamic_cast<bdsm::plugin::piano::PianoProcessor*>(h.proc.get());
  REQUIRE(piano != nullptr);
  piano->pool().realtime().set_observer(&seen);
  h.prepare(512);
  const TimeBound on(kBoundS);
  while (seen.ticks.load() == 0 && on.left()) h.block(256);
  const bdsm::pools::MachTimebase tb = bdsm::pools::mach_timebase();
  const double seconds =
      1e-9 * static_cast<double>(seen.ticks.load()) * static_cast<double>(tb.numer) / tb.denom;
  CHECK(std::fabs(seconds - 256.0 / kRate) < 1e-6);
}

#endif

// ===========================================================================================================
// A host that breaks the rules
// ===========================================================================================================

// Claim: a host that prepares and releases while its audio thread goes on calling, which JUCE's wrappers pass
// on, breaks nothing: each waits for the block that runs, and silence is played meanwhile; the next prepare
// is like any other. Method: an audio thread that calls as the wrappers do (JUCE's callback lock held, no
// block while the processing is suspended), and one that doesn't know of that lock, each under 100 prepares,
// with a release before every other one.
TEST_CASE("BDSM Piano's threads: a host that prepares while its blocks run", "[plugin][pool]") {
  const bool as_a_wrapper = GENERATE(true, false);
  CAPTURE(as_a_wrapper);
  Hosted h;
  h.settings.write("", "offline:3");
  bdsmtest::Watchdog wd = watch("prepares among blocks", h);
  h.prepare();
  AudioThread host(ThreadClass::interactive);
  std::atomic<bool> playing{true};
  std::atomic<int> blocks{0};
  host.start([&] {
    juce::AudioBuffer<float> buffer(2, 256);
    for (std::uint32_t b = 0; playing.load(); ++b) {
      juce::MidiBuffer midi = midi_of({256, 4, b});
      if (as_a_wrapper) {
        const juce::ScopedLock wrappers(h.proc->getCallbackLock());
        if (!h.proc->isSuspended()) h.proc->processBlock(buffer, midi);
      } else {
        h.proc->processBlock(buffer, midi);
      }
      ++blocks;
      std::this_thread::sleep_for(std::chrono::microseconds(100));  // the lock is free for the other side
    }
  });
  for (int p = 0; p < 100; ++p) {
    if (p % 2 == 0) h.proc->releaseResources();
    h.proc->prepareToPlay(kRate, 64 << (p % 5));
    const int before = blocks.load();
    (void)wait_until([&] { return blocks.load() > before + p % 3; }, kBoundS);
    wd.tick();
  }
  playing = false;
  host.wait();
  CHECK_FALSE(h.proc->keeps_blocks_out());
  h.prepare();
  h.blocks(5);
  CHECK(h.report().full == 5);
  CHECK(h.same_without_threads());
}

// Claim: an instance may be made and deleted on another thread than the message thread, whose timer goes on
// meanwhile: no callback meets an instance that has gone. Method: 20 instances, each made, prepared, played,
// seen by the timer and deleted on a thread of the host's, while this one, the message thread, runs the
// timers that are due.
TEST_CASE("BDSM Piano's threads: an instance deleted on another thread", "[plugin][pool]") {
  AudioThread host(ThreadClass::interactive);
  std::atomic<int> gone{0};
  std::atomic<int> seen{0};
  host.start([&] {
    for (int i = 0; i < 20; ++i) {
      Hosted h;
      h.settings.write("2");
      h.prepare();
      h.block();
      if (wait_until([&] { return h.report().caller_seen; }, kBoundS)) ++seen;
      h.proc.reset();
      ++gone;
    }
  });
  while (gone.load() < 20) {
    juce::Timer::callPendingTimersSynchronously();
    std::this_thread::sleep_for(std::chrono::microseconds(200));
  }
  host.wait();
  CHECK(seen.load() == 20);
}

// ===========================================================================================================
// The instance's end, and its report
// ===========================================================================================================

// Claim: a release stops the workers, and the instance's end does too if no release came; a host that calls
// on after a release gets the right samples; and with a report folder set, each span between prepares leaves
// one line, which says that every block had the mode's threads. Method: the ends of an instance in turn.
TEST_CASE("BDSM Piano's threads: they end with a release, or with the instance", "[plugin][pool]") {
  Folder folder;
  Hosted h;
  h.settings.write("", "offline:3", folder.path);
  bdsmtest::Watchdog wd = watch("the end of an instance", h);
  h.prepare();
  CHECK(h.report().workers == 2);
  h.blocks(5);
  h.proc->releaseResources();
  CHECK(h.report().workers == 0);
  CHECK(report_lines(folder.path).size() == 1);
  h.blocks(2);
  CHECK(h.same_without_threads());
  h.proc->releaseResources();
  h.prepare();
  h.reset();
  h.blocks(6);
  CHECK(h.same_without_threads());
  h.prepare();
  h.blocks(7);
  h.proc.reset();  // the watchdog's report goes with it, so nothing below may hang
  const std::vector<std::string> lines = report_lines(folder.path);
  REQUIRE(lines.size() == 3);
  constexpr std::array<long, 3> kBlocks{5, 6, 7};
  for (std::size_t i = 0; i < lines.size(); ++i) {
    INFO(lines[i]);
    CHECK(lines[i].find("\"mode\": \"offline\"") != std::string::npos);
    CHECK(lines[i].find("\"format\": \"Undefined\"") !=
          std::string::npos);  // made without a format's wrapper
    CHECK(field(lines[i], "participants") == 3);
    CHECK(field(lines[i], "blocks") == kBlocks[i]);
    CHECK(field(lines[i], "full") == kBlocks[i]);
  }
}

// Claim: an instance's engine goes before its pool, whose workers its jobs may still have. Method: the pool
// writes the last span's line as it goes, and the engine looks for it as it goes.
TEST_CASE("BDSM Piano's threads: the engine goes before the pool", "[plugin][pool]") {
  const Folder folder;
  SettingsFile settings;
  settings.write("", "offline:2", folder.path);
  QuietEngine::reports = folder.path;
  QuietEngine::lines_at_end = 99;
  {
    bdsm::plugin::Processor<QuietEngine> p(kQuiet);
    p.set_settings_file(settings.file());
    p.prepareToPlay(kRate, 128);
    juce::AudioBuffer<float> buffer(2, 128);
    juce::MidiBuffer none;
    p.processBlock(buffer, none);
  }
  QuietEngine::reports.clear();
  CHECK(QuietEngine::lines_at_end == 0);
  CHECK(report_lines(folder.path).size() == 1);
}

// Claim: the report names the plug-in format JUCE made the instance for. Method: JUCE's own word for the next
// one.
TEST_CASE("BDSM Piano's threads: the report names the format", "[plugin][pool]") {
  juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_VST3);
  const std::unique_ptr<EngineProcessor> p = make_piano();
  juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
  CHECK(p->thread_report().format == "VST3");
}

// Claim: several instances play at once, each with its own threads and its own right samples. Method: three
// instances, each on an audio thread of its own, with one worker: six real-time threads together, the most
// that a program of ours has on a Mac (run_guard.hpp).
TEST_CASE("BDSM Piano's threads: three instances at once", "[plugin][pool]") {
  std::array<Hosted, 3> h;
  std::vector<std::unique_ptr<AudioThread>> hosts;
  bdsmtest::Watchdog wd = watch("three instances", h[0]);
  for (Hosted& x : h) {
    hosts.push_back(std::make_unique<AudioThread>(live_class()));
    x.settings.write("2");
    x.prepare();
  }
  for (std::size_t i = 0; i < h.size(); ++i) hosts[i]->run([&, i] { h[i].block(); });
  for (Hosted& x : h) CHECK(x.proc->watch_threads());
  for (std::size_t i = 0; i < h.size(); ++i) hosts[i]->start([&, i] { h[i].blocks(200, 64); });
  for (const auto& host : hosts) host->wait();
  for (const Hosted& x : h) {
    CHECK(x.report().host_blocks == 201);
    CHECK(x.same_without_threads());
    wd.tick();
  }
}

// Claim: an instance driven in any order a host may choose never hangs and always plays the right samples.
// Method: for two seconds (BDSM_POOL_FUZZ_S), on random draws: the preference or a test mode, the former read
// live or not, a live host or one that renders, a real-time or an ordinary caller, a prepare on the message
// thread or on the caller's, a release; and while the caller plays blocks of 0 to 600 samples (now and then
// flooded, now and then with a reset between two), the message thread watches, now and then writes the
// preference anew, saves the state and loads it again. A setting read live is looked for at every watch.
TEST_CASE("BDSM Piano's threads: a random life in a host", "[plugin][pool][fuzz]") {
  const char* const env = std::getenv("BDSM_POOL_FUZZ_S");
  const TimeBound on(env != nullptr ? std::atof(env) : 2.0);
  std::mt19937 rng(20261222);
  const auto draw = [&rng](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
  Hosted h;
  AudioThread ordinary(ThreadClass::interactive);
  std::unique_ptr<AudioThread> live;
  if (realtime_granted()) live = std::make_unique<AudioThread>(ThreadClass::realtime);
  bdsmtest::Watchdog wd = watch("a random life in a host", h);
  h.proc->set_settings_file(h.settings.file(), 0);
#if defined(__APPLE__)
  std::vector<juce::AudioWorkgroup> groups(1);  // the first is none
  for (int i = 0; i < 2; ++i) {
    os_workgroup_interval_t own =
        AudioWorkIntervalCreate("BDSM test host", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
    groups.push_back(bdsm::plugin::test::juce_workgroup(own));
    os_release(own);
  }
#endif
  const char* const threads[] = {"off", "auto", "2", "3", "4"};
  int rounds = 0;
  std::uint64_t full = 0;
  // On a machine that leaves this program little, the time may go on a round or two without threads, or
  // without a change of them: then until a block had every one, and until there was a change.
  while (on.left() || ((full == 0 || h.report().changes == 0) && rounds < 200)) {
    ++rounds;
    AudioThread& host = live && draw(2) == 0 ? *live : ordinary;
    if (draw(2) == 0) h.proc->setNonRealtime(draw(3) == 0);
    if (draw(3) == 0) {
      const char* const modes[] = {"offline", "realtime-normal", live ? "realtime" : "offline"};
      h.settings.write("", juce::String(modes[draw(3)]) + ":" + juce::String(1 + draw(3)));
    } else {
      h.settings.write(threads[draw(5)], {}, {}, draw(3) == 0 ? "" : "live");
    }
    if (draw(4) == 0) h.proc->releaseResources();
    const int max_block = 1 << (5 + draw(6));
    if (draw(4) == 0) {
      host.run([&] { h.prepare(max_block); });
    } else {
      h.prepare(max_block);
    }
    const std::uint32_t seed = rng();
    const int blocks = draw(80);
    std::atomic<bool> playing{true};
    host.start([&] {
      std::mt19937 mine(seed);
      for (int b = 0; b < blocks; ++b) {
#if defined(__APPLE__)
        if (mine() % 20 == 0) h.proc->audioWorkgroupContextChanged(groups[mine() % groups.size()]);
#endif
        if (mine() % 20 == 0) h.reset();
        h.block(static_cast<int>(mine() % 601), mine() % 40 == 0 ? 2500 : 4);
      }
      playing = false;
    });
    while (playing.load()) {
      if (draw(20) == 0) h.settings.write(threads[draw(5)], {}, {}, "live");
      (void)h.proc->watch_threads();
      const juce::String state = h.proc->state_json();
      REQUIRE(h.proc->load_state_json(state));  // what it holds already: no parameter moves
      std::this_thread::sleep_for(std::chrono::microseconds(500));
    }
    host.wait();
    full += h.report().full;
    REQUIRE(h.same_without_threads());
    REQUIRE(h.proc->engine().refused_blocks() == 0);
    wd.tick();
  }
  WARN(rounds << " rounds, " << full << " blocks with every thread, " << h.report().changes
              << " changes while it played");
  CHECK(full > 0);
  CHECK(h.report().changes > 0);
}

// Hidden: run by ctest's plugin_pool_report, which sets the environment variables of a validator's run
// (BDSM_PIANO_TEST_POOL, BDSM_PIANO_POOL_REPORT) and then has scripts/check_pool_report.py read what this
// instance reported. Method: three spans of blocks long enough for every worker to come.
TEST_CASE("BDSM Piano's threads: a run for the report's checker", "[.pool-report]") {
  REQUIRE(std::getenv("BDSM_PIANO_TEST_POOL") != nullptr);
  REQUIRE(std::getenv("BDSM_PIANO_POOL_REPORT") != nullptr);
  Hosted h;
  bdsmtest::Watchdog wd = watch("a run for the checker", h);
  for (int span = 0; span < 3; ++span) {
    h.prepare(4096);
    CHECK(h.report().plan.exactly);
    const TimeBound on(kBoundS);
    const auto all_worked = [&] {
      const PoolReport r = h.report();
      for (int w = 1; w < r.plan.participants; ++w) {
        if (r.worker[static_cast<std::size_t>(w)].units == 0) return false;
      }
      return true;
    };
    for (int b = 0; b < 20 || (!all_worked() && on.left()); ++b) h.block(4096);
    h.proc->releaseResources();
    wd.tick();
  }
}
