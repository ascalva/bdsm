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
//   BDSM_LIVE_MIDI        the performance, a MIDI file (tests/python/data/t19_dense.mid)
//   BDSM_LIVE_S           how long [s] (20); a performance that is over begins again
//   BDSM_LIVE_BLOCK       the device's buffer [samples] (256), at 48 kHz
//   BDSM_LIVE_CUT         the host cuts it into pieces for the plug-in, as some do where an automation or a
//                         loop asks for it: 1 to so many samples each, by chance (0: it does not). All times
//                         are the whole buffer's
//   BDSM_LIVE_THREADS     the plug-in's thread setting ("auto"); more than six threads are refused, or more
//                         than seven with those of a second group (run_guard.hpp)
//   BDSM_LIVE_SOUNDBOARD  the project's (0: the simplified one; 1: the live one, whose table the plug-in has
//                         built in or finds by BDSM_PIANO_LIVE_BOARD; 2: the full one, live, whose table it
//                         finds in the folder BDSM_PIANO_BOARD_FILES, and which has to have the microphones'
//                         files, in BDSM_PIANO_MIC_FILES). The first line says which one it plays
//   BDSM_LIVE_METAL       the project's (1: the metal in the bass, for which both folders have to have the
//                         files that know of it; 0). Only on the full one
//   BDSM_LIVE_PIANO       the project's (0: the grand of 211 cm; 1: the one of 274 cm, whose live table too
//   is
//                         found in the folder BDSM_PIANO_BOARD_FILES)
//   BDSM_LIVE_HOST        what the audio thread is to macOS, whose scheduler this decides much for: "vst3",
//                         the usual one (in its audio device's workgroup, as every host's is, and the plug-in
//                         is not told: it has no way to be), "au" (and it is told), "none" (a real-time
//                         thread alone)
//   BDSM_LIVE_BESIDE      how many other tracks the host plays at the same time (0): each one a real-time
//                         thread that begins with the piano's block and computes for a share of the period,
//                         BDSM_LIVE_BESIDE_SHARE (0.5). They count among the program's real-time threads
//   BDSM_LIVE_CHAIN       set: some 3 us of steady work after each block, which tell the core's clock
//   BDSM_LIVE_CORES       set: on which cores each group of threads was as its blocks began, counted by four:
//                         on an M2 Pro 0 to 3 are the slow ones, 4 to 7 and 8 to 11 the two fast clusters
//   BDSM_LIVE_TUNINGS     another tuning every so many seconds (0: none), as a hand at the window's column
//                         asks for it: the blocks beside a thread that makes a piano. A line for each says
//                         when it was asked for and when it was there, on the trace's clock
//   BDSM_LIVE_LOOKS       set: a window looks at the strings some 30 times a second, as BDSM Piano's does
//   while
//                         it is open, and the audio thread reads partials after its blocks
//                         (partial_watch.hpp)
//   BDSM_LIVE_TRACE       a file for a line per block: when it began [s], its messages, what it took of its
//                         period, read at its end the audio thread's core and that core's clock [MHz], and
//                         the time of day at which it began. A performance's late blocks come in patterns,
//                         and the pattern names the cause; for one that stands alone, look up in the system's
//                         log what else the machine did at that time

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#if defined(__APPLE__)
#include <AudioToolbox/AudioWorkInterval.h>
#include <mach/mach_time.h>
#include <os/workgroup.h>
#endif

#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/escape.hpp"

#include "bdsm_threads/machine.hpp"
#include "bdsm_threads/midi_file.hpp"
#include "engine_processor.hpp"
#include "host_fixture.hpp"
#include "key_tables.hpp"
#include "piano_plugin.hpp"
#include "plugin_test_util.hpp"
#include "run_guard.hpp"
#if defined(__APPLE__)
#include "juce_workgroup_mac.hpp"
#endif

namespace {

using bdsm::plugin::EngineProcessor;
using bdsm::plugin::test::make_piano;
using bdsm::plugin::test::param;
using bdsm::plugin::test::set_plain;
using bdsm::plugin::test::SettingsFile;
using bdsmtest::host::AudioThread;
using bdsmtest::host::ThreadClass;
using Clock = std::chrono::steady_clock;

/// An environment variable, or what stands for it.
std::string setting(const char* name, const char* otherwise) {
  const char* const value = std::getenv(name);
  return value != nullptr ? value : otherwise;
}

/// The local time `after_s` after `from`, "21:49:20.934".
std::string time_of_day(std::chrono::system_clock::time_point from, double after_s) {
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(from.time_since_epoch()).count() +
                  std::llround(1e3 * after_s);
  const auto s = static_cast<std::time_t>(ms / 1000);
  std::tm day{};
  (void)localtime_r(&s, &day);
  std::array<char, 16> text{};
  (void)std::snprintf(text.data(), text.size(), "%02d:%02d:%02d.%03d", day.tm_hour, day.tm_min, day.tm_sec,
                      static_cast<int>(ms % 1000));
  return text.data();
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

/// Counts on which cores threads are: of a pool's workers, as each begins a block, or whoever calls here().
/// By fours, as the clusters of Apple's processors have them.
class Cores final : public bdsm::pools::PoolObserver {
 public:
  BDSM_POOLS_ESCAPE_BEGIN
  /// The calling thread's core counts.
  void here() noexcept BDSM_NONBLOCKING {
    const int cpu = bdsmbench::cpu_now();
    const auto four = static_cast<std::size_t>(std::clamp(cpu / 4, 0, kFours - 1));
    if (cpu >= 0) count_[four].fetch_add(1, std::memory_order_relaxed);
  }
  BDSM_POOLS_ESCAPE_END
  void attach(int) noexcept override {}
  void region_open(int, const bdsm::pools::BlockInfo&) noexcept BDSM_NONBLOCKING override { here(); }
  void region_close(int, const bdsm::pools::BlockInfo&) noexcept BDSM_NONBLOCKING override {}
  void note_park(int, std::uint64_t) noexcept BDSM_NONBLOCKING override {}
  void note_wake(std::uint64_t) noexcept BDSM_NONBLOCKING override {}
  /// "0/12/88": per cent on the first four cores, the next four, and so on; "-" for a thread that never was.
  [[nodiscard]] std::string text() const {
    double all = 0.0;
    for (const auto& c : count_) all += static_cast<double>(c.load());
    if (all == 0.0) return "-";
    std::string t;
    for (const auto& c : count_)
      t += (t.empty() ? "" : "/") + std::to_string(std::lround(100.0 * static_cast<double>(c.load()) / all));
    return t;
  }

 private:
  static constexpr int kFours = 3;  ///< clusters that are told apart; the last has all beyond, too
  std::array<std::atomic<std::uint64_t>, kFours> count_{};  ///< by cluster
};

#if defined(__APPLE__)
/// What an audio device does for its callback's thread: a workgroup interval that the thread is in, begun as
/// each callback comes, due a block later, and finished as the callback goes.
class Device {
 public:
  Device() : interval_(AudioWorkIntervalCreate("BDSM live test", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr)) {
    (void)mach_timebase_info(&base_);
  }
  ~Device() { os_release(interval_); }
  Device(const Device&) = delete;
  Device& operator=(const Device&) = delete;
  /// The workgroup, as JUCE hands it to a plug-in.
  [[nodiscard]] juce::AudioWorkgroup group() const { return bdsm::plugin::test::juce_workgroup(interval_); }
  /// The audio thread's: it goes in before its first callback, and out after its last.
  void enter() { in_ = join(token_); }
  void leave() {
    if (in_) part(token_);
  }
  /// The same for another thread of the host's, with a token of its own. True: it is in.
  bool join(os_workgroup_join_token_s& token) { return os_workgroup_join(interval_, &token) == 0; }
  void part(os_workgroup_join_token_s& token) { os_workgroup_leave(interval_, &token); }
  /// A callback comes, due in `period_s`; and goes.
  void begin(double period_s) {
    const std::uint64_t now = mach_absolute_time();
    open_ = in_ &&
            os_workgroup_interval_start(
                interval_, now, now + static_cast<std::uint64_t>(1e9 * period_s * base_.denom / base_.numer),
                nullptr) == 0;
  }
  void end() {
    if (open_) (void)os_workgroup_interval_finish(interval_, nullptr);
    open_ = false;
  }

 private:
  os_workgroup_interval_t interval_;   ///< the device's
  os_workgroup_join_token_s token_{};  ///< the audio thread's
  mach_timebase_info_data_t base_{};   ///< of the stamps
  bool in_ = false;                    ///< the audio thread is a member
  bool open_ = false;                  ///< a callback runs
};
#endif

/// The calling thread's processor time [s].
double processor_s() {
  timespec t{};
  (void)clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return static_cast<double>(t.tv_sec) + 1e-9 * static_cast<double>(t.tv_nsec);
}

/// Another track of the host's. A host that has several shares them among audio threads of its own, which all
/// begin when the device asks for the next block. This is one of those: a real-time thread that computes for
/// a share of every period and then sleeps until the next one begins. Its share is processor time, so a
/// thread that loses its core for a while is done later, and may be late as the piano may.
class Track {
 public:
  Track(double period_s, double share)
      : period_s_(period_s), busy_s_(share * period_s), thread_(ThreadClass::realtime, period_s) {}
  /// One that nobody has stopped ends too.
  ~Track() { over_ = true; }
  Track(const Track&) = delete;
  Track& operator=(const Track&) = delete;
  /// It plays, block after block from `begin` on, until stop(). `in` and `out`: what the thread does first,
  /// and last.
  void start(Clock::time_point begin, std::function<void()> in, std::function<void()> out) {
    thread_.start([this, begin, in = std::move(in), out = std::move(out)] {
      if (in) in();
      const auto period =
          std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(period_s_));
      Clock::time_point due = begin;  // the block's beginning, and then its end
      while (!over_.load(std::memory_order_relaxed)) {
        for (const double from = processor_s(); processor_s() - from < busy_s_;) {
        }
        due += period;
        ++blocks_;
        if (Clock::now() > due) ++late_;
        due = std::max(due, Clock::now() + std::chrono::microseconds(200));  // late: as the piano's thread
        wait_until(due);
      }
      if (out) out();
    });
  }
  /// No further block; returns when the thread is done.
  void stop() {
    over_ = true;
    thread_.wait();
  }
  /// After stop(): its blocks, and those that were not done when the next one was due.
  [[nodiscard]] long blocks() const { return blocks_; }
  [[nodiscard]] long late() const { return late_; }

 private:
  double period_s_;                ///< a block's length [s]
  double busy_s_;                  ///< its work in each [s]
  long blocks_ = 0;                ///< the thread's, until stop()
  long late_ = 0;                  ///< likewise
  std::atomic<bool> over_{false};  ///< stop() was called
  AudioThread thread_;             ///< the last member: it goes first
};

/// A hand at the tuning's controls: every so many seconds it asks for another tuning.
class Hand {
 public:
  /// On this instance's, if it asks for any.
  Hand(EngineProcessor& p, double every_s)
      : grand_(dynamic_cast<bdsm::plugin::piano::GrandProcessor*>(&p)), every_s_(every_s) {
    REQUIRE((every_s == 0.0 || grand_ != nullptr));
  }
  /// `at_s` of the performance is over: it asks, or notes that the strings are tuned.
  void look(double at_s) {
    if (every_s_ == 0.0) return;
    const bool busy = grand_->tuning_says().find("being tuned") != std::string::npos;
    if (asked_s_ >= 0.0 && !busy) {
      std::printf("tuning: asked for at %.3f s, there at %.3f\n", asked_s_, at_s);
      asked_s_ = -1.0;
    }
    if (asked_s_ >= 0.0 || at_s < every_s_ * (count_ + 1)) return;
    bdsm::plugin::piano::TuningSetup setup;
    setup.a4_hz = ++count_ % 2 == 0 ? 440.0 : 442.0;
    REQUIRE(grand_->set_tuning(setup).empty());
    asked_s_ = at_s;
  }

 private:
  bdsm::plugin::piano::GrandProcessor* grand_;  ///< whose
  double every_s_;                              ///< between two; 0: it does nothing
  double asked_s_ = -1.0;                       ///< when it asked for what isn't there yet; negative: nothing
  int count_ = 0;                               ///< how often it has asked
};

}  // namespace

TEST_CASE("BDSM Piano plays live", "[.live]") {
  constexpr double kRate = 48000.0;
  const std::string file = setting("BDSM_LIVE_MIDI", "tests/python/data/t19_dense.mid");
  const int block = std::atoi(setting("BDSM_LIVE_BLOCK", "256").c_str());
  const int cut = std::atoi(setting("BDSM_LIVE_CUT", "0").c_str());
  const double seconds = std::atof(setting("BDSM_LIVE_S", "20").c_str());
  const std::string threads = setting("BDSM_LIVE_THREADS", "auto");
  const double soundboard = std::atof(setting("BDSM_LIVE_SOUNDBOARD", "0").c_str());
  const double piano = std::atof(setting("BDSM_LIVE_PIANO", "0").c_str());
  const double metal = std::atof(setting("BDSM_LIVE_METAL", "1").c_str());
  const int beside = std::atoi(setting("BDSM_LIVE_BESIDE", "0").c_str());
  const double beside_share = std::atof(setting("BDSM_LIVE_BESIDE_SHARE", "0.5").c_str());
  const std::vector<bdsmbench::TimedMessage> music = bdsmbench::read_midi_file(file, kRate);
  REQUIRE_FALSE(music.empty());
  REQUIRE((block > 0 && cut >= 0));
  REQUIRE((beside >= 0 && beside_share >= 0.0 && beside_share < 1.0));

  SettingsFile settings;
  settings.write(threads);
  const std::unique_ptr<EngineProcessor> proc = make_piano();
  proc->set_settings_file(settings.file());
  set_plain(param(*proc, "soundboard"), static_cast<float>(soundboard));
  set_plain(param(*proc, "piano"), static_cast<float>(piano));
  set_plain(param(*proc, "metal"), static_cast<float>(metal));
  Cores caller, first, ahead;  // the audio thread, and the workers of the two groups
  if (std::getenv("BDSM_LIVE_CORES") != nullptr) {
    auto& pool = dynamic_cast<bdsm::plugin::piano::PianoProcessor&>(*proc).pool();
    pool.realtime().set_observer(&first), pool.realtime_ahead().set_observer(&ahead);
  }
  bdsmtest::one_program_at_a_time("test_plugin [.live]");
  proc->prepareToPlay(kRate, block);  // the workers are there now, asleep until a block wakes them
  const bdsm::plugin::PoolPlan plan = proc->thread_report().plan;
  INFO("threads \"" << threads << "\": " << plan.participants << " and " << plan.ahead << " ahead, and "
                    << beside << " of other tracks");
  REQUIRE(bdsmtest::realtime_threads_fit(plan.participants + plan.ahead + beside, plan.ahead > 0 ? 2 : 1));
  const auto blocks = static_cast<std::size_t>(seconds * kRate / block);
  const std::chrono::duration<double> period(block / kRate);
  std::vector<double> share(blocks);  // of its period that each block took
  struct Trace {
    double at = 0.0, mhz = 0.0;  // when it began [s]; the core's clock at its end
    int messages = 0, cpu = -1;  // that came in it; the core it ended on
  };
  std::vector<Trace> trace(blocks);
  float loudest = 0.0F;
  std::atomic<bool> over{false};

  const bool chain = std::getenv("BDSM_LIVE_CHAIN") != nullptr;
#if defined(__APPLE__)
  const std::string kind = setting("BDSM_LIVE_HOST", "vst3");
  Device device;
  if (kind == "au") proc->audioWorkgroupContextChanged(device.group());
#endif
  bdsmtest::RunGuard guard("test_plugin [.live]", period.count());
  AudioThread host(ThreadClass::realtime, period.count());
  std::vector<std::unique_ptr<Track>> tracks;
  for (int k = 0; k < beside; ++k) tracks.push_back(std::make_unique<Track>(period.count(), beside_share));
#if defined(__APPLE__)
  std::vector<os_workgroup_join_token_s> tokens(tracks.size());
#endif
  // All of them begin together, a moment from now.
  const Clock::time_point begin = Clock::now() + std::chrono::milliseconds(20);
  const auto begin_of_day = std::chrono::system_clock::now() + std::chrono::milliseconds(20);
  for (std::size_t k = 0; k < tracks.size(); ++k) {
    std::function<void()> in = [begin] { wait_until(begin); };
    std::function<void()> out;
#if defined(__APPLE__)
    if (kind != "none") {
      in = [&device, &token = tokens[k], begin] { (void)device.join(token), wait_until(begin); };
      out = [&device, &token = tokens[k]] { device.part(token); };
    }
#endif
    tracks[k]->start(begin, std::move(in), std::move(out));
  }
  host.start([&] {
#if defined(__APPLE__)
    if (kind != "none") device.enter();
#endif
    juce::AudioBuffer<float> buffer(2, block);
    std::mt19937 rng(5);
    std::size_t next = 0;
    std::int64_t from = 0;  // the block's first sample in the performance
    const bdsmbench::Stopwatch& watch = bdsmbench::stopwatch();
    wait_until(begin);
    Clock::time_point due = begin;
    for (std::size_t b = 0; b < blocks; ++b) {
      buffer.clear();
      int messages = 0;
      const Clock::time_point start = Clock::now();
      caller.here();
#if defined(__APPLE__)
      device.begin(period.count());
#endif
      for (int at = 0; at < block;) {
        const int n =
            cut > 0 ? std::min(block - at, 1 + static_cast<int>(rng() % static_cast<unsigned>(cut))) : block;
        juce::AudioBuffer<float> piece(buffer.getArrayOfWritePointers(), 2, at, n);  // the same samples
        juce::MidiBuffer midi;
        for (; next < music.size() && music[next].sample < from + n; ++next, ++messages)
          midi.addEvent(music[next].bytes, 3, static_cast<int>(music[next].sample - from));
        from += n, at += n;
        if (next == music.size()) next = 0, from = 0;
        proc->processBlock(piece, midi);
      }
#if defined(__APPLE__)
      device.end();
#endif
      share[b] = std::chrono::duration<double>(Clock::now() - start) / period;
      const double chain_us = chain ? bdsmbench::core_clock_us(watch) : 0.0;  // some 3 us, outside its time
      trace[b] = {std::chrono::duration<double>(start - begin).count(),
                  chain_us > 0.0 ? bdsmbench::kClockChain / chain_us : 0.0, messages, bdsmbench::cpu_now()};
      loudest = std::max(loudest, buffer.getMagnitude(0, block));
      due += std::chrono::duration_cast<Clock::duration>(period);
      guard.block(std::chrono::duration<double>(Clock::now() - due).count());
      // Late: the next one after a moment's sleep, which a host would not take, but a program of ours has to.
      due = std::max(due, Clock::now() + std::chrono::microseconds(200));
      wait_until(due);
    }
#if defined(__APPLE__)
    if (kind != "none") device.leave();
#endif
    over = true;
  });
  Hand hand(*proc, std::atof(setting("BDSM_LIVE_TUNINGS", "0").c_str()));
  // What JUCE's timer does in a host: it looks often until the plug-in has seen who calls it, then less so.
  // Until then the workers join no block (worker_pool.hpp), and a chord in the very first ones is late.
  bool seen = false;
  const bool looks = std::getenv("BDSM_LIVE_LOOKS") != nullptr;
  using bdsm::plugin::piano::PartialTable;
  const auto partials = std::make_unique<PartialTable>(), last = std::make_unique<PartialTable>();
  int looked = 0, news = 0, dark = 0;  // how often, and what there was to see
  for (int look = 0; !over; ++look) {
    if (look % (seen ? 20 : 4) == 0) seen = proc->watch_threads();
    if (looks && look % 6 == 0) {
      dynamic_cast<bdsm::plugin::piano::PianoProcessor&>(*proc).look_at_partials(*partials);
      ++looked, news += *partials != *last ? 1 : 0, dark += *partials == PartialTable{} ? 1 : 0;
      *last = *partials;
    }
    hand.look(std::chrono::duration<double>(Clock::now() - begin).count());
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  host.wait();
  for (const auto& t : tracks) t->stop();
  const std::string report = bdsm::plugin::json_line(proc->thread_report());
  proc->releaseResources();  // the workers end while the guard still looks (run_guard.hpp)

  if (const std::string to = setting("BDSM_LIVE_TRACE", ""); !to.empty()) {
    std::FILE* const f = std::fopen(to.c_str(), "w");
    REQUIRE(f != nullptr);
    std::fprintf(f, "at_s,messages,share,cpu,mhz,time_of_day\n");
    for (std::size_t b = 0; b < blocks; ++b)
      std::fprintf(f, "%.6f,%d,%.4f,%d,%.0f,%s\n", trace[b].at, trace[b].messages, share[b], trace[b].cpu,
                   trace[b].mhz, time_of_day(begin_of_day, trace[b].at).c_str());
    std::fclose(f);
  }
  std::vector<double> sorted(share.begin() + static_cast<std::ptrdiff_t>(blocks / 20), share.end());
  std::sort(sorted.begin(), sorted.end());
  const auto at = [&](double p) {
    return 100.0 * sorted[static_cast<std::size_t>(p * static_cast<double>(sorted.size() - 1))];
  };
  const auto over_time = [](double x) { return x > 1.0; };
  const auto late = std::count_if(sorted.begin(), sorted.end(), over_time);
  const auto start_end =
      share.begin() + static_cast<std::ptrdiff_t>(blocks / 20);  // what `sorted` leaves out
  const auto late_at_first = std::count_if(share.begin(), start_end, over_time);
  std::printf(
      "%s, host %s, soundboard %g, blocks of %d%s, threads \"%s\": of a block's period p50 %.1f%%, p90 "
      "%.1f%%, "
      "p99 %.1f%%, p99.9 %.1f%%, the longest %.1f%%; %td of %zu late; of the first %td blocks %td late, the "
      "longest %.1f%%; peak %.3f; %s\n",
      file.c_str(), setting("BDSM_LIVE_HOST", "vst3").c_str(), soundboard, block,
      cut > 0 ? (" in pieces of 1 to " + std::to_string(cut)).c_str() : "", threads.c_str(), at(0.5), at(0.9),
      at(0.99), at(0.999), at(1.0), late, sorted.size(), start_end - share.begin(), late_at_first,
      100.0 * *std::max_element(share.begin(), start_end), static_cast<double>(loudest), report.c_str());
  if (looks)
    std::printf("a window's looks at the strings: %d, %d of them with something new, %d dark\n", looked, news,
                dark);
  for (const auto& t : tracks)
    std::printf("beside it a track that computes for %.0f%% of each period: %ld of its %ld blocks late\n",
                100.0 * beside_share, t->late(), t->blocks());
  if (std::getenv("BDSM_LIVE_CORES") != nullptr)
    std::printf(
        "cores by fours, per cent of the blocks: the audio thread %s, its group %s, the group ahead %s\n",
        caller.text().c_str(), first.text().c_str(), ahead.text().c_str());
  CHECK(loudest > 0.0F);
}
