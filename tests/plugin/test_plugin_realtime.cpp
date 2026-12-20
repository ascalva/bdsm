// T5 for the plugin layer (spec map B34): PM Piano's processBlock() allocates nothing,
// checked with a global operator new hook: a copy of tests/cpp/rt_probe.cpp's T5 watch
// (g_watch, counting on the watching thread only), without the probe's per-thread regions;
// P6 links the probe once the plugin has workers. In the plugins-rtsan build processBlock()
// runs inside a [[clang::nonblocking]] function, where RealtimeSanitizer aborts on any
// allocation, lock or system call, in our code or in JUCE's.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <vector>
#if defined(_WIN32)
#include <malloc.h>  // _aligned_malloc, _aligned_free
#endif

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include "pm/config.hpp"

#include "plugin_test_util.hpp"

namespace {
thread_local bool g_watch = false;
std::atomic<long> g_allocs{0};

void count_allocation() noexcept {
  if (g_watch) g_allocs.fetch_add(1, std::memory_order_relaxed);
}

void* counted_alloc(std::size_t n) {
  count_allocation();
  if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
  throw std::bad_alloc();
}

void* aligned_acquire(std::size_t n, std::align_val_t al) noexcept {
  count_allocation();
  const std::size_t a = std::max(static_cast<std::size_t>(al), sizeof(void*));
  const std::size_t bytes = n == 0 ? a : n;
#if defined(_WIN32)
  return _aligned_malloc(bytes, a);
#else
  void* p = nullptr;
  return posix_memalign(&p, a, bytes) == 0 ? p : nullptr;
#endif
}

void aligned_release(void* p) noexcept {
#if defined(_WIN32)
  _aligned_free(p);
#else
  std::free(p);
#endif
}

void* aligned_alloc_or_throw(std::size_t n, std::align_val_t al) {
  if (void* p = aligned_acquire(n, al)) return p;
  throw std::bad_alloc();
}
}  // namespace

void* operator new(std::size_t n) { return counted_alloc(n); }
void* operator new[](std::size_t n) { return counted_alloc(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
  count_allocation();
  return std::malloc(n == 0 ? 1 : n);
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept {
  count_allocation();
  return std::malloc(n == 0 ? 1 : n);
}
void* operator new(std::size_t n, std::align_val_t al) { return aligned_alloc_or_throw(n, al); }
void* operator new[](std::size_t n, std::align_val_t al) { return aligned_alloc_or_throw(n, al); }
void* operator new(std::size_t n, std::align_val_t al, const std::nothrow_t&) noexcept {
  return aligned_acquire(n, al);
}
void* operator new[](std::size_t n, std::align_val_t al, const std::nothrow_t&) noexcept {
  return aligned_acquire(n, al);
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { aligned_release(p); }
void operator delete[](void* p, std::align_val_t) noexcept { aligned_release(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { aligned_release(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { aligned_release(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept { aligned_release(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept { aligned_release(p); }

namespace {

// The host's audio callback, as RealtimeSanitizer sees it: everything processBlock() calls,
// JUCE included, runs in a real-time context. The calls themselves are not nonblocking-typed
// (JUCE's virtual API), so the compile-time check (-Wfunction-effects) is off here only; the
// run-time check covers them.
#if defined(__clang__) && defined(__has_warning)
#if __has_warning("-Wfunction-effects")
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wfunction-effects"
#define PM_TEST_EFFECTS_OFF 1
#endif
#endif
void host_callback(juce::AudioProcessor& p, juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi,
                   bool bypassed) noexcept PM_NONBLOCKING {
  if (bypassed) {
    p.processBlockBypassed(buffer, midi);
  } else {
    p.processBlock(buffer, midi);
  }
}

void* volatile g_sink = nullptr;  // a direct operator new call cannot be elided
void allocate_once() {
  g_sink = ::operator new(16);
  ::operator delete(g_sink);
}
void realtime_call(void (*f)()) noexcept PM_NONBLOCKING { f(); }
#if defined(PM_TEST_EFFECTS_OFF)
#pragma clang diagnostic pop
#endif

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

TEST_CASE("T5 PM Piano's processBlock allocates nothing", "[plugin][rt][T5]") {
  using pm::plugin::test::param;
  using pm::plugin::test::set_plain;
  const auto proc = pm::plugin::test::make_piano();
  REQUIRE(proc->getBus(true, 0)->enable(true));  // with the sidechain: the in-place path
  constexpr int kMax = 512;
  proc->prepareToPlay(48000.0, kMax);

  // Everything that allocates happens before the watch: buffers, MIDI, parameter changes.
  juce::AudioBuffer<float> buffer(2, 2 * kMax);
  juce::MidiBuffer notes;
  for (int i = 0; i < 24; ++i) {
    notes.addEvent(juce::MidiMessage::noteOn(1 + (i % 16), 21 + 3 * i, static_cast<juce::uint8>(20 + 4 * i)),
                   i * 9);
    notes.addEvent(juce::MidiMessage::controllerEvent(1, 64, (i * 37) % 128), i * 9 + 3);
  }
  const std::array<juce::uint8, 4> sysex{0xF0, 0x7E, 0x01, 0xF7};
  notes.addEvent(sysex.data(), static_cast<int>(sysex.size()), 100);
  juce::MidiBuffer offs;
  for (int i = 0; i < 24; ++i) offs.addEvent(juce::MidiMessage::noteOff(1 + (i % 16), 21 + 3 * i), i);
  offs.addEvent(juce::MidiMessage::allNotesOff(1), 300);
  juce::MidiBuffer flood;  // more events than the engine's queue: the flush path
  for (int i = 0; i < 2 * pm::engine::Engine::kMaxEventsPerBlock + 5; ++i) {
    flood.addEvent(juce::MidiMessage::controllerEvent(1, 64, i % 128), (i * kMax) / 2053);
  }
  const juce::MidiBuffer none;
  set_plain(param(*proc, "sidechain_monitor"), 1.0F);
  for (int ch = 0; ch < 2; ++ch) {
    for (int i = 0; i < buffer.getNumSamples(); ++i)
      buffer.setSample(ch, i, 0.01F * static_cast<float>(i % 7));
  }

  struct Block {
    juce::MidiBuffer midi;
    int n;
    bool bypassed;
  };
  std::array<Block, 7> blocks{{
      {notes, kMax, false},
      {none, kMax, false},
      {flood, kMax, false},
      {offs, kMax / 2, false},
      {notes, 2 * kMax, false},  // longer than prepareToPlay's estimate
      {offs, 1, true},
      {none, 0, false},
  }};
  std::vector<juce::AudioBuffer<float>> views;
  views.reserve(blocks.size());
  for (const Block& b : blocks) views.emplace_back(buffer.getArrayOfWritePointers(), 2, b.n);
  juce::RangedAudioParameter& gain = param(*proc, "output_gain_db");

  g_allocs = 0;
  for (int round = 0; round < 3; ++round) {
    for (std::size_t i = 0; i < blocks.size(); ++i) {
      g_watch = true;
      host_callback(*proc, views[i], blocks[i].midi, blocks[i].bypassed);
      g_watch = false;
      set_plain(gain, -0.5F * static_cast<float>(
                                  i + 3 * static_cast<std::size_t>(round)));  // the next block pushes it
    }
  }
  CHECK(g_allocs.load() == 0);
  CHECK(proc->engine().dropped_events() == 0);
}
