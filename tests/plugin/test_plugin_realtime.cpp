// -- Tests / Plug-in, real time: what a block of BDSM Piano's may do, on the host's thread and on its own ---
// OBJECT:    the real-time checks of processBlock(), JUCE's part of it included: no allocation, whatever the
//            events and the thread settings; and, with workers on the block, per thread and per block: no
//            allocation, no system call but the wakes on the host's thread, no page fault, and one park
//            outside its region on each worker. All of it while a window looks at the strings, so that the
//            blocks read the partials' energies too. In the plugins-rtsan build the calls are made from a
//            nonblocking function, where RealtimeSanitizer stops at the first lock, allocation or system
//            call.
// INVARIANT: what allocates in a test happens before the watch or on a thread that is not watched; the probe
//            and the settings file both outlive the instance that uses them. (The watch counts operator new
//            and delete; a malloc of JUCE's own, as in its HeapBlock, only RealtimeSanitizer would see.)
// ENFORCED:  test (these cases); the canary shows that RealtimeSanitizer is live in its build (ctest's
//            rtsan_canary expects its report), and the hook's own case that allocations are counted.
// SEE:       rt_probe.hpp (the counts, and how each system gives them); test_engine_jobs.cpp (the same checks
//            over the engine's blocks alone, on macOS with windows around the shared part); ADR-0003 5.8 (the
//            calls the audio path may make); worker_pool.hpp; partial_watch.hpp (the window's look).
//
// Where the system calls are counted. On Linux the probe sees each thread's own, so the whole of
// processBlock() is one region of the host's thread: the wake of the workers is the only call in it, and it
// is counted as a wake too. macOS counts the whole process's calls, and a worker that parks makes one at a
// time of its own; so there the calls are counted with an instance that has a pool but no worker, and with
// workers only the allocations, the wakes and the parks (RealtimeSanitizer covers the rest,
// scripts/ci_local.sh plugins-rtsan).

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include "bdsm/config.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/pools/thread_class.hpp"

#include "block_pool_fixture.hpp"
#include "key_tables.hpp"
#include "piano_plugin.hpp"
#include "plugin_test_util.hpp"
#include "realtime_pool_fixture.hpp"
#include "rt_probe.hpp"
#include "worker_pool.hpp"

namespace {

using bdsm::plugin::EngineProcessor;
using bdsm::plugin::PoolReport;
using bdsm::plugin::piano::PartialTable;
using bdsm::plugin::piano::PianoProcessor;
using bdsm::plugin::test::make_piano;
using bdsm::plugin::test::param;
using bdsm::plugin::test::set_plain;
using bdsm::plugin::test::SettingsFile;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::realtime_granted;
using bdsmtest::block_pool::TimeBound;
using bdsmtest::rt::g_allocs;
using bdsmtest::rt::g_watch;
using bdsmtest::rt::Probe;
using bdsmtest::rt::ThreadCounts;

// The host's audio callback, as RealtimeSanitizer sees it: everything processBlock() calls, JUCE included,
// runs in a real-time context. The calls themselves are not nonblocking-typed (JUCE's virtual API), so the
// compile-time check (-Wfunction-effects) is off here only; the run-time check covers them.
#if defined(__clang__) && defined(__has_warning)
#if __has_warning("-Wfunction-effects")
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wfunction-effects"
#define BDSM_TEST_EFFECTS_OFF 1
#endif
#endif
/// One block of the host's, as its audio thread calls it.
void host_callback(juce::AudioProcessor& p, juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi,
                   bool bypassed) noexcept BDSM_NONBLOCKING {
  if (bypassed) {
    p.processBlockBypassed(buffer, midi);
  } else {
    p.processBlock(buffer, midi);
  }
}

void* volatile g_sink = nullptr;  ///< where a direct operator new call goes, so that it cannot be elided
/// The canary's crime.
void allocate_once() {
  g_sink = ::operator new(16);
  ::operator delete(g_sink);
}
/// `f`, called from a real-time context.
void realtime_call(void (*f)()) noexcept BDSM_NONBLOCKING { f(); }
#if defined(BDSM_TEST_EFFECTS_OFF)
#pragma clang diagnostic pop
#endif

/// A host's blocks, made beforehand: notes, a flood of events (more than the engine's queue holds, so that
/// the block is played in parts), releases, a system message, a block longer than prepared for, a bypassed
/// one, an empty one.
class Scenes {
 public:
  static constexpr int kMax = 512;  ///< the prepared length

  Scenes() : buffer_(2, 2 * kMax) {
    juce::MidiBuffer notes;
    for (int i = 0; i < 24; ++i) {
      notes.addEvent(
          juce::MidiMessage::noteOn(1 + (i % 16), 21 + 3 * i, static_cast<juce::uint8>(20 + 4 * i)), i * 9);
      notes.addEvent(juce::MidiMessage::controllerEvent(1, 64, (i * 37) % 128), i * 9 + 3);
    }
    const std::array<juce::uint8, 4> sysex{0xF0, 0x7E, 0x01, 0xF7};
    notes.addEvent(sysex.data(), static_cast<int>(sysex.size()), 100);
    juce::MidiBuffer offs;
    for (int i = 0; i < 24; ++i) offs.addEvent(juce::MidiMessage::noteOff(1 + (i % 16), 21 + 3 * i), i);
    offs.addEvent(juce::MidiMessage::allNotesOff(1), 300);
    juce::MidiBuffer flood;
    for (int i = 0; i < 2 * bdsm::engine::Engine::kMaxEventsPerBlock + 5; ++i) {
      flood.addEvent(juce::MidiMessage::controllerEvent(1, 64, i % 128), (i * kMax) / 2053);
    }
    const juce::MidiBuffer none;
    blocks_ = {{{notes, kMax, false},
                {none, kMax, false},
                {flood, kMax, false},
                {offs, kMax / 2, false},
                {notes, 2 * kMax, false},
                {offs, 1, true},
                {none, 0, false}}};
    for (int ch = 0; ch < 2; ++ch) {
      for (int i = 0; i < buffer_.getNumSamples(); ++i)
        buffer_.setSample(ch, i, 0.01F * static_cast<float>(i % 7));
    }
    views_.reserve(blocks_.size());
    for (const Block& b : blocks_) views_.emplace_back(buffer_.getArrayOfWritePointers(), 2, b.n);
  }

  /// How many there are.
  [[nodiscard]] std::size_t size() const noexcept { return blocks_.size(); }
  /// The host's callback with block i.
  void play(EngineProcessor& p, std::size_t i) noexcept {
    host_callback(p, views_[i], blocks_[i].midi, blocks_[i].bypassed);
  }

 private:
  /// One of them.
  struct Block {
    juce::MidiBuffer midi;
    int n = 0;
    bool bypassed = false;
  };
  juce::AudioBuffer<float> buffer_;              ///< the samples, in place: the sidechain's and the output's
  std::array<Block, 7> blocks_;                  ///< the blocks
  std::vector<juce::AudioBuffer<float>> views_;  ///< each one's part of buffer_
};

/// An instance with its sidechain open and monitored (the in-place path), under the settings in `file`.
std::unique_ptr<EngineProcessor> instance(const SettingsFile& file) {
  auto proc = make_piano();
  proc->set_settings_file(file.file());
  REQUIRE(proc->getBus(true, 0)->enable(true));
  set_plain(param(*proc, "sidechain_monitor"), 1.0F);
  return proc;
}

}  // namespace

// Hidden (not run by default). In the rtsan build, ctest's rtsan_canary runs it and passes
// only if RealtimeSanitizer reports the allocation: proof that the checks above are live.
TEST_CASE("RTSan canary: an allocation in a real-time context is reported", "[.rtsan-canary]") {
  realtime_call(allocate_once);
  SUCCEED("not reported: RealtimeSanitizer is not active in this build");
}

TEST_CASE("T5 the allocation hook sees allocations in this binary", "[plugin][rt][T5]") {
  static void* volatile sink = nullptr;  // a direct operator new call cannot be elided
  g_allocs = 0;
  g_watch = true;
  sink = ::operator new(64);
  g_watch = false;
  ::operator delete(sink);
  CHECK(g_allocs.load() == 1);
}

// Claim: processBlock() allocates nothing on the thread that calls it, for every kind of block, without
// threads, at the automatic setting, and with one, two or four participants. Method: the allocation hook
// around each call; parameters moved in between, so that every block has some to push, and a window's look
// at the strings, so that every block has partials to read.
TEST_CASE("T5 BDSM Piano's processBlock allocates nothing", "[plugin][pool][rt][T5]") {
  Scenes scenes;
  SettingsFile file;
  struct Setting {
    const char* threads;
    const char* test_pool;
  };
  for (const Setting& s : {Setting{"off", ""}, Setting{"auto", ""}, Setting{"", "realtime-normal:1"},
                           Setting{"", "realtime-normal:2"}, Setting{"", "offline:4"}}) {
    INFO("threads \"" << s.threads << "\", test pool \"" << s.test_pool << '"');
    file.write(s.threads, s.test_pool);
    const auto proc = instance(file);
    proc->prepareToPlay(48000.0, Scenes::kMax);
    juce::RangedAudioParameter& gain = param(*proc, "output_gain_db");
    const auto partials = std::make_unique<PartialTable>();
    g_allocs = 0;
    for (int round = 0; round < 3; ++round) {
      for (std::size_t i = 0; i < scenes.size(); ++i) {
        dynamic_cast<PianoProcessor&>(*proc).look_at_partials(*partials);
        g_watch = true;
        scenes.play(*proc, i);
        g_watch = false;
        set_plain(gain, -0.5F * static_cast<float>(i + 3 * static_cast<std::size_t>(round)));
      }
    }
    CHECK(g_allocs.load() == 0);
    CHECK(proc->engine().dropped_events() == 0);
  }
}

namespace {

using bdsmtest::rt_pool::RtRun;

/// A fresh instance in the test mode `mode`, its blocks called by the probe's thread from the first one on,
/// each within a region of its own and after a window's look at the strings: what each thread did, and in
/// `report` what the pool counted. `windows`: macOS's task-wide counts too, which want an instance without
/// workers (the overview).
RtRun count_threads(const std::string& mode, int participants, bool windows, PoolReport& report) {
  RtRun out;
  Scenes scenes;
  SettingsFile file;
  file.write("", juce::String(mode));
  Probe probe;
#if defined(__linux__)
  if (Probe::exact_syscalls()) REQUIRE(probe.supervisor_running());
#endif
  {
    bdsmtest::rt_pool::ProbeObserver obs(probe);
    const auto proc = instance(file);  // after the probe: its workers are gone before it is
    auto* const piano = dynamic_cast<PianoProcessor*>(proc.get());
    REQUIRE(piano != nullptr);
    piano->pool().realtime().set_observer(&obs);
    // From this thread, which never attached to the probe: on Linux the workers would inherit its filter.
    proc->prepareToPlay(48000.0, Scenes::kMax);
    for (int w = 1; w < participants; ++w) REQUIRE(obs.attached(w));
    // The workers park, their first calls made. Each instance begins at another moment of JUCE's timers.
    static int instances = 0;
    std::this_thread::sleep_for(std::chrono::milliseconds(20 + 13 * (instances++ % 7)));
    const auto partials = std::make_unique<PartialTable>();
    std::atomic<int> blocks{0};
    REQUIRE(probe.spawn(0, [&] {
      // A host's audio thread is never one of default priority. Left at it, this one is held for a tenth of a
      // second in a block when the Mac has much else to compute, and the workers then give up their class, as
      // they should. No region has begun yet, so the call counts for nothing.
      const bdsm::pools::ScopedInteractiveQos raised;
      const auto all_worked = [&] {
        const PoolReport r = proc->thread_report();
        for (int w = 1; w < participants; ++w) {
          if (r.worker[static_cast<std::size_t>(w)].jobs == 0) return false;
        }
        return true;
      };
      const TimeBound on(5.0 * kSlow);
      for (int round = 0; round < 6 || (!all_worked() && on.left()); ++round) {
        for (std::size_t i = 0; i < scenes.size(); ++i) {
          const long b = blocks.load();
          piano->look_at_partials(*partials);
          if (windows) probe.begin_window();
          {
            const Probe::Region region(b);
            scenes.play(*proc, i);
          }
          if (windows) probe.end_window(b);
          blocks.store(static_cast<int>(b) + 1);
        }
      }
    }));
    probe.join_all();
    const auto sounds = [](const auto& key) { return *std::max_element(key.begin(), key.end()) > 0.0F; };
    CHECK(std::any_of(partials->begin(), partials->end(), sounds));  // the blocks did read them
    out.blocks = blocks.load();
    out.refused = static_cast<int>(proc->engine().refused_blocks());
    report = proc->thread_report();
    proc->releaseResources();
    piano->pool().realtime().set_observer(nullptr);
  }
  for (int p = 0; p < participants; ++p) {
    out.threads.push_back(probe.counts(p));
    out.text.push_back(probe.describe(p));
  }
  out.window = probe.window();
  return out;
}

/// count_threads, and in its place that of another fresh instance if a block came a tenth of a second too
/// late: then the workers give up their class and stay away, as they should (worker_pool.hpp's late watch),
/// and nobody in this test gives it to them again. GitHub's Macs, which are not alone on their hardware, hold
/// a thread for so long now and then. If it is the piano that is so late, it is so every time, and the last
/// one is judged as it is.
RtRun count_threads_in_time(const std::string& mode, int participants, bool windows, PoolReport& report) {
  constexpr int kMost = 6;
  for (int go = 1;; ++go) {
    RtRun run = count_threads(mode, participants, windows, report);
    if (report.too_late + report.gave_up == 0 || go == kMost) return run;
    WARN(mode << ": a block came far too late, another instance in its place");
  }
}

}  // namespace

// Claim: in every block of a fresh instance with one, two or min(4, cores) participants: no thread allocates
// or frees; the host's thread makes no system call but at most one wake of the workers per block of the
// engine, and takes no page fault; each worker joins, and in its region makes no call and takes no fault, and
// parks at most once per block, outside it. Method: the probe around each call of processBlock() and, through
// the pool's observer, around each worker's block. On macOS the calls and faults are the process's, counted
// where there is no worker; one that recurs in its block in every fresh instance is the block's own
// (realtime_pool_fixture.hpp's run_rt_instances), any other is another thread's, such as JUCE's timers'. (A
// block of the whole piano takes milliseconds on one thread, so the timers wake in three or four of the 42
// blocks of every instance, and in most of them if the machine has a lot else to do. So six are compared, and
// more until chance would have left no block; no two begin at the same moment of the timers. Linux counts by
// thread and needs none of this.) The first instance of all, whose code has run
// nowhere in this process yet, takes no fault either, since its prepare has read the binary's pages: checked
// where faults are counted by thread, if the kernel left the memory alone meanwhile (rt_probe.hpp), and
// printed on macOS, where another thread's could be among them (none so far, here and in CI).
TEST_CASE("T5 every thread of BDSM Piano's blocks", "[plugin][pool][rt][T5]") {
  std::vector<std::string> modes{"realtime-normal"};
  if (realtime_granted()) modes.push_back("realtime");
  const int top = bdsmtest::rt_pool::rt_participants(4);
  for (const std::string& mode : modes) {
    for (int p = 1; p <= top; p = p == 2 && top > 2 ? top : p + 1) {
      const std::string text = mode + ":" + std::to_string(p);
      INFO(text);
      PoolReport report;
      const bdsmtest::rt_pool::RtRuns all = bdsmtest::rt_pool::run_rt_instances(
          [&] {
            const RtRun run = count_threads_in_time(text, p, p == 1, report);
            INFO(bdsm::plugin::json_line(report));
            CHECK(run.refused == 0);
            CHECK(report.full == report.blocks);
            CHECK(report.blocks > static_cast<std::uint64_t>(run.blocks));  // the flooded blocks have parts
            CHECK(report.pages > 0);  // of this binary, read before the first block
            for (int q = 0; q < p; ++q) {
              const ThreadCounts& t = run.threads[static_cast<std::size_t>(q)];
              INFO(run.text[static_cast<std::size_t>(q)]);
              CHECK(t.attached);
              if (Probe::counts_allocations()) CHECK((t.allocations == 0 && t.frees == 0));
              CHECK(t.extra_wakes + t.extra_parks + t.parks_in_region == 0);
              if (q == 0) {
                CHECK(t.regions == run.blocks);
                CHECK(t.wakes == static_cast<long>(report.wakes));
                CHECK((t.wakes > 0) == (p > 1));
              } else {
                CHECK((t.regions > 0 && t.wakes == 0));
              }
              // A wake is one system call on Linux; the workers' parks are outside their regions.
              if (Probe::exact_syscalls() && t.syscalls >= 0) CHECK(t.syscalls <= t.wakes_in_region);
            }
            return run;
          },
          5);
      for (std::size_t q = 0; q < all.fresh().threads.size(); ++q) {
        const ThreadCounts& t = all.fresh().threads[q];
        INFO(all.fresh().text[q] << "; pages that the kernel moved meanwhile: " << all.fresh().moved);
        if (Probe::exact_faults() && t.faults >= 0) CHECK(t.faults == 0);
      }
      if (Probe::task_wide_counts() && all.fresh().window.measured) {
        if (Probe::exact_syscalls() && all.calls_recur) CHECK(all.fresh().window.syscalls == 0);
        if (Probe::exact_faults() && all.faults_recur) CHECK(all.fresh().window.faults == 0);
      }
      const RtRun& first = all.runs.front();
      const bool in_windows = Probe::task_wide_counts();
      if (Probe::exact_faults() && (!in_windows || first.window.windows > 0)) {
        const long faults = in_windows ? first.window.faults : first.faults();
        const bool ours = faults == 0 || first.moved == 0;  // else they may be the kernel's
        WARN(text << ": " << faults << " page faults in the first instance's " << first.blocks << " blocks"
                  << (ours ? "" : ", not judged: the kernel moved pages of memory meanwhile"));
        if (!in_windows && ours) CHECK(faults == 0);
      }
    }
  }
}
