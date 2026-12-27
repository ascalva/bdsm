// -- Tests / Plug-in, live: how much of its time a block takes while BDSM Piano plays a performance ---------
// OBJECT:    the processor as a host's audio thread runs it, in time: a performance from a MIDI file, block
//            after paced block on a real-time thread, with the threads that the plug-in would take; and what
//            each block took of its period.
// INVARIANT: it judges nothing: its one case is hidden ("[.live]") and reports; it reads no user's settings;
//            it plays with no more threads than a program of ours may have in real time, and beside no other
//            such program; blocks that are far behind end it (status 4, or 3 for one without an end).
// ENFORCED:  review: the numbers.
// SEE:       bench/bdsm_threads (the piano's jobs alone, without the plug-in around them);
//            test_plugin_pool.cpp (whether the pool decides as it should); host_fixture.hpp (the audio
//            thread); run_guard.hpp (the rules of a program with real-time threads, and what ends it);
//            worker_pool.hpp, "Late for good" (what the plug-in itself does then).
//
// Everything a player's block has in it is in these: JUCE's buffers and MIDI, the parameters, the pool's
// wake, the instrument, the limiter. What is not: the audio device, its driver, and whatever else the host
// does.
//
//   BDSM_LIVE_MIDI     the performance, a MIDI file (tests/python/data/t19_dense.mid)
//   BDSM_LIVE_S        how long [s] (20); a performance that is over begins again
//   BDSM_LIVE_BLOCK    the host's block [samples] (256), at 48 kHz
//   BDSM_LIVE_THREADS  the plug-in's thread setting ("auto"); more than six threads are refused, or more
//                      than seven with those of a second group (run_guard.hpp)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#if defined(__APPLE__)
#include <mach/mach_time.h>
#endif

#include "bdsm_threads/midi_file.hpp"
#include "engine_processor.hpp"
#include "host_fixture.hpp"
#include "plugin_test_util.hpp"
#include "run_guard.hpp"

namespace {

using bdsm::plugin::EngineProcessor;
using bdsm::plugin::test::make_piano;
using bdsm::plugin::test::SettingsFile;
using bdsmtest::host::AudioThread;
using bdsmtest::host::ThreadClass;
using Clock = std::chrono::steady_clock;

/// An environment variable, or what stands for it.
std::string setting(const char* name, const char* otherwise) {
  const char* const value = std::getenv(name);
  return value != nullptr ? value : otherwise;
}

/// Waits until `then`, as a device's callback would come. On macOS by the system's own clock call, which
/// wakes a real-time thread to some microseconds.
void wait_until(Clock::time_point then) {
#if defined(__APPLE__)
  mach_timebase_info_data_t base{};
  (void)mach_timebase_info(&base);
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(then - Clock::now()).count();
  if (ns > 0)
    (void)mach_wait_until(mach_absolute_time() + static_cast<std::uint64_t>(ns) * base.denom / base.numer);
#else
  std::this_thread::sleep_until(then);
#endif
}

}  // namespace

TEST_CASE("BDSM Piano plays live", "[.live]") {
  constexpr double kRate = 48000.0;
  const std::string file = setting("BDSM_LIVE_MIDI", "tests/python/data/t19_dense.mid");
  const int block = std::atoi(setting("BDSM_LIVE_BLOCK", "256").c_str());
  const double seconds = std::atof(setting("BDSM_LIVE_S", "20").c_str());
  const std::string threads = setting("BDSM_LIVE_THREADS", "auto");
  const std::vector<bdsmbench::TimedMessage> music = bdsmbench::read_midi_file(file, kRate);
  REQUIRE_FALSE(music.empty());
  REQUIRE(block > 0);

  SettingsFile settings;
  settings.write(threads);
  const std::unique_ptr<EngineProcessor> proc = make_piano();
  proc->set_settings_file(settings.file());
  bdsmtest::one_program_at_a_time("test_plugin [.live]");
  proc->prepareToPlay(kRate, block);  // the workers are there now, asleep until a block wakes them
  const bdsm::plugin::PoolPlan plan = proc->thread_report().plan;
  INFO("threads \"" << threads << "\": " << plan.participants << " and " << plan.ahead << " beside them");
  REQUIRE(bdsmtest::realtime_threads_fit(plan.participants + plan.ahead, plan.ahead > 0 ? 2 : 1));
  const auto blocks = static_cast<std::size_t>(seconds * kRate / block);
  const std::chrono::duration<double> period(block / kRate);
  std::vector<double> share(blocks);  // of its period that each block took
  float loudest = 0.0F;
  std::atomic<bool> over{false};

  bdsmtest::RunGuard guard("test_plugin [.live]", period.count());
  AudioThread host(ThreadClass::realtime, period.count());
  host.start([&] {
    juce::AudioBuffer<float> buffer(2, block);
    std::size_t next = 0;
    std::int64_t from = 0;  // the block's first sample in the performance
    Clock::time_point due = Clock::now();
    for (std::size_t b = 0; b < blocks; ++b) {
      buffer.clear();
      juce::MidiBuffer midi;
      for (; next < music.size() && music[next].sample < from + block; ++next)
        midi.addEvent(music[next].bytes, 3, static_cast<int>(music[next].sample - from));
      from += block;
      if (next == music.size()) next = 0, from = 0;
      const Clock::time_point start = Clock::now();
      proc->processBlock(buffer, midi);
      share[b] = std::chrono::duration<double>(Clock::now() - start) / period;
      loudest = std::max(loudest, buffer.getMagnitude(0, block));
      due += std::chrono::duration_cast<Clock::duration>(period);
      guard.block(std::chrono::duration<double>(Clock::now() - due).count());
      // Late: the next one after a moment's sleep, which a host would not take, but a program of ours has to.
      due = std::max(due, Clock::now() + std::chrono::microseconds(200));
      wait_until(due);
    }
    over = true;
  });
  while (!over) {  // what JUCE's timer does in a host
    (void)proc->watch_threads();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  host.wait();
  const std::string report = bdsm::plugin::json_line(proc->thread_report());
  proc->releaseResources();  // the workers end while the guard still looks (run_guard.hpp)

  std::vector<double> sorted(share.begin() + static_cast<std::ptrdiff_t>(blocks / 20), share.end());
  std::sort(sorted.begin(), sorted.end());
  const auto at = [&](double p) {
    return 100.0 * sorted[static_cast<std::size_t>(p * static_cast<double>(sorted.size() - 1))];
  };
  const auto late = std::count_if(sorted.begin(), sorted.end(), [](double x) { return x > 1.0; });
  std::printf(
      "%s, blocks of %d, threads \"%s\": of a block's period p50 %.1f%%, p90 %.1f%%, p99 %.1f%%, p99.9 "
      "%.1f%%, "
      "the longest %.1f%%; %td of %zu late; peak %.3f; %s\n",
      file.c_str(), block, threads.c_str(), at(0.5), at(0.9), at(0.99), at(0.999), at(1.0), late,
      sorted.size(), static_cast<double>(loudest), report.c_str());
  CHECK(loudest > 0.0F);
}
