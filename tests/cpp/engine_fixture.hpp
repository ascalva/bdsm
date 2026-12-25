#pragma once
// -- Tests / Engine fixture: a stream of events for an engine, and how a host splits it into blocks ---------
// OBJECT:    what test_engine.cpp and test_engine_jobs.cpp share: Timed, a MIDI message or a parameter change
//            at an absolute sample, and its short makers; push_block, which queues a block's events at their
//            offsets; two scores, one written by hand (score) and one drawn at random with many keys down
//            (busy_score); a noise sidechain; play, which renders a score in the blocks a test chooses;
//            first_difference, which compares two renders bit for bit; and null_test, a score and a sidechain
//            with which the stub piano's output shows the low bits of its sums, which it otherwise rounds
//            away.
// INVARIANT: a score is in time order and depends on its arguments only; play renders every sample once and
//            queues every event at its own sample, whatever the blocks; a refused event fails the test.
// ENFORCED:  test: the cases that use it, whose controls show that the comparison sees a note or a parameter
//            moved by one sample (test_engine.cpp's "B24 the output does not depend on ...").
// SEE:       engine.hpp (the timing rules); stub_piano.hpp (the instrument the scores are for).
//
// The null test: why comparing outputs is not enough. The stub's output is its keys' sum, a double, rounded
// to float. Two sums that differ in a double's last bits, as when two keys are added in another order, round
// to the same float nearly always. So a test that compares outputs cannot see the order of the chain, which
// is what a job must keep. The sidechain monitor makes it audible: it adds an input to the sum before the
// rounding. A first render of a score gives out = float(sum); a second one of the same score, with -out as
// its sidechain and the monitor at 1, gives sum - float(sum), exact in double and then rounded to float: the
// leading bits of what the first rounding dropped. Measured on a million samples of a busy score, a job's
// keys folded in another order (2026-12-22):
//
//   what is swapped             sums that differ    outputs    samples of the second render
//   two neighbouring keys                   1.3%       none                            0.4%
//   units 11 and 12                        10.9%       none                            3.6%
//   all the units, reversed                70.7%       none                           23.5%
//
// It is an audio engineer's null test, one take against the other's inverse, and what is left of two equal
// takes here is not silence but their common low bits. With one key at a time there would be no order to see,
// so null_test() asks for a score with many.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/engine/piano_params.hpp"
#include "bdsm/engine/stub_piano.hpp"

namespace bdsmtest::engine {

namespace pp = bdsm::engine::piano::param;

/// The streams' sample rate [Hz].
inline constexpr double kFs = 48000.0;

// ===========================================================================================================
// Events at absolute samples
// ===========================================================================================================

/// One event at an absolute sample: a MIDI message, or a parameter change when param >= 0.
struct Timed {
  std::uint64_t t = 0;              ///< its sample since prepare()
  std::array<std::uint8_t, 3> b{};  ///< a message's bytes
  int size = 3;                     ///< how many
  int param = -1;                   ///< the entry a change is for
  float value = 0.0F;               ///< its value
};

/// A three-byte message.
inline Timed msg(std::uint64_t t, int status, int d1, int d2) {
  Timed e;
  e.t = t;
  e.b = {static_cast<std::uint8_t>(status), static_cast<std::uint8_t>(d1), static_cast<std::uint8_t>(d2)};
  return e;
}
/// A key struck, on channel 1.
inline Timed note_on(std::uint64_t t, int key, int vel) { return msg(t, 0x90, key, vel); }
/// It is let go.
inline Timed note_off(std::uint64_t t, int key) { return msg(t, 0x80, key, 64); }
/// Controller `num` moved to `val`.
inline Timed cc(std::uint64_t t, int num, int val) { return msg(t, 0xB0, num, val); }
/// A message of `size` bytes, its data bytes 0.
inline Timed short_msg(std::uint64_t t, std::uint8_t status, int size) {
  Timed e = msg(t, status, 0, 0);
  e.size = size;
  return e;
}
/// A parameter change.
inline Timed set(std::uint64_t t, int index, float value) {
  Timed e;
  e.t = t;
  e.param = index;
  e.value = value;
  return e;
}

/// Pushes the events of `s` from index `e` that fall in [t0, t0 + n) with their offsets.
template <class E>
void push_block(E& eng, const std::vector<Timed>& s, std::size_t& e, std::uint64_t t0, int n) {
  for (; e < s.size() && s[e].t < t0 + static_cast<std::uint64_t>(n); ++e) {
    const auto offset = static_cast<int>(s[e].t - t0);
    if (s[e].param >= 0) {
      REQUIRE(eng.set_param(s[e].param, s[e].value, offset));
    } else {
      REQUIRE(eng.push_midi(s[e].b.data(), s[e].size, offset));
    }
  }
}

/// The events in time order, those at one sample in the order they were written.
inline void sort_score(std::vector<Timed>& s) {
  std::stable_sort(s.begin(), s.end(), [](const Timed& a, const Timed& b) { return a.t < b.t; });
}

// ===========================================================================================================
// Scores
// ===========================================================================================================

/// Two seconds of piano-like MIDI and parameter automation in time order: chords, restrikes,
/// sustain, a velocity-0 note-off, notes outside the keyboard, other channels, system and
/// program messages, CC120 and CC123, gain and monitor changes on and between control ticks,
/// and events around the edges of blocks of 7, 32, 128 and 1,024 samples (the last sample of
/// a block, the first of the next, the one after), several at one sample.
inline std::vector<Timed> score() {
  std::vector<Timed> s{
      set(0, pp::output_gain_db, -3.0F),
      set(0, pp::sidechain_monitor, 1.0F),
      note_on(0, 60, 100),
      note_on(0, 64, 90),
      note_on(31, 67, 80),
      note_on(32, 72, 70),  // a tick boundary
      cc(500, 64, 127),
      note_off(4096, 60),  // sustained
      note_off(4096, 64),
      note_on(7001, 60, 127),                 // restrike while sustained
      msg(7001, 0x95, 21, 64),                // A0 on channel 6
      note_on(9000, 20, 100),                 // below A0: ignored
      note_on(9000, 109, 100),                // above C8: ignored
      cc(12000, 64, 0),                       // pedal up: releases 60 and 64
      msg(12000, 0x90, 67, 0),                // velocity 0: note off
      set(15003, pp::output_gain_db, -9.0F),  // between ticks
      note_on(20000, 108, 64),
      set(25000, pp::sidechain_monitor, 0.0F),
      cc(30000, 123, 0),  // all notes off
      note_on(40000, 33, 50),
      note_on(40000, 45, 60),
      note_on(40001, 57, 70),
      short_msg(50000, 0xC0, 2),          // program change: ignored by the stub
      short_msg(50001, 0xF8, 1),          // timing clock: ignored
      set(55000, pp::touch_gamma, 2.0F),  // stored only
      set(58016, pp::sidechain_monitor, 1.0F),
      set(58016, pp::output_gain_db, 0.0F),
      cc(60000, 120, 0),  // all sound off
      note_on(70000, 69, 127),
      note_off(90000, 69),
  };
  int key = 74;
  for (const std::uint64_t edge : {21ULL, 350ULL, 5439ULL, 35000ULL,  // multiples of 7
                                   96ULL, 3200ULL, 32000ULL,          // of 32
                                   384ULL, 12800ULL, 64000ULL,        // of 128
                                   1024ULL, 10240ULL, 81920ULL,       // of 1024
                                   7168ULL, 14336ULL}) {              // of all four
    s.push_back(note_on(edge - 1, key, 90));
    s.push_back(note_on(edge, key + 1, 70));
    s.push_back(note_off(edge, key));
    s.push_back(set(edge, pp::output_gain_db, -1.0F - static_cast<float>(key % 5)));
    s.push_back(note_off(edge + 1, key + 1));
    s.push_back(set(edge + 1, pp::sidechain_monitor, static_cast<float>((key / 2) % 2)));
    key += 2;
  }
  sort_score(s);
  return s;
}

/// `total` samples of a busy keyboard drawn from `seed`: an event every 400 samples on average, mostly a
/// strike or a release, so that dozens of keys sound at once, from A0 to C8 and in every unit of a job; the
/// pedal held about half the time; the gain and the monitor moved; and now and then every key released, or
/// silenced.
/// About ten events fall in 4,096 samples, the longest block (an engine's queue takes 1,024 per block).
/// `keys_only`: no gain or monitor change, and no key struck harder than velocity 40, which keeps the sum
/// under the limiter's knee at 0 dB.
inline std::vector<Timed> busy_score(std::uint64_t seed, std::uint64_t total, bool keys_only = false) {
  std::mt19937_64 rng(seed);
  auto draw = [&rng](int k) { return static_cast<int>(rng() % static_cast<std::uint64_t>(k)); };
  const int hardest = keys_only ? 40 : 127;
  std::vector<Timed> s;
  if (!keys_only) s = {set(0, pp::output_gain_db, -20.0F), set(0, pp::sidechain_monitor, 1.0F)};
  for (int key = 21; key <= 108; key += 3)
    s.push_back(note_on(0, key, 1 + draw(hardest)));  // sounding at once
  for (std::uint64_t t = 0; t < total; t += static_cast<std::uint64_t>(1 + draw(800))) {
    const int op = draw(100);
    if (op < 55 || (keys_only && op >= 91 && op < 98)) {
      s.push_back(note_on(t, 21 + draw(88), 1 + draw(hardest)));
    } else if (op < 85) {
      s.push_back(note_off(t, 21 + draw(88)));
    } else if (op < 91) {
      s.push_back(cc(t, 64, draw(2) * 127));
    } else if (op < 95) {
      s.push_back(set(t, pp::output_gain_db, -26.0F + static_cast<float>(draw(12))));
    } else if (op < 98) {
      s.push_back(set(t, pp::sidechain_monitor, static_cast<float>(draw(2))));
    } else if (op < 99) {
      s.push_back(cc(t, 123, 0));
    } else {
      s.push_back(cc(t, 120, 0));
    }
  }
  return s;
}

// ===========================================================================================================
// Rendering a score, and comparing two renders
// ===========================================================================================================

/// Two channels of samples.
struct Stereo {
  std::vector<float> l;  ///< left
  std::vector<float> r;  ///< right
};

/// `total` samples of noise, different on each channel: a sidechain.
inline Stereo sidechain(std::uint64_t total) {
  Stereo side{std::vector<float>(total), std::vector<float>(total)};
  std::mt19937 noise(7);
  std::uniform_real_distribution<float> u(-0.1F, 0.1F);
  for (std::size_t i = 0; i < total; ++i) {
    side.l[i] = u(noise);
    side.r[i] = u(noise);
  }
  return side;
}

/// Renders the score `s` over side.l.size() samples through `eng`, a prepared engine at its first sample, in
/// blocks of the sizes `next_block()` gives (0 allowed; the last one is cut to the end). `before(n)` runs
/// before each block of n samples, `after(n)` after it.
template <class E, class NextBlock, class Before, class After>
Stereo play(E& eng, const std::vector<Timed>& s, const Stereo& side, NextBlock&& next_block, Before&& before,
            After&& after) {
  const std::uint64_t total = side.l.size();
  Stereo out{std::vector<float>(total, 99.0F), std::vector<float>(total, 99.0F)};
  std::uint64_t t0 = 0;
  std::size_t e = 0;
  while (t0 < total) {
    const auto n =
        static_cast<int>(std::min<std::uint64_t>(static_cast<std::uint64_t>(next_block()), total - t0));
    push_block(eng, s, e, t0, n);
    before(n);
    eng.process(side.l.data() + t0, side.r.data() + t0, out.l.data() + t0, out.r.data() + t0, n);
    after(n);
    t0 += static_cast<std::uint64_t>(n);
  }
  REQUIRE(e == s.size());
  REQUIRE(eng.dropped_events() == 0);
  return out;
}

/// A null test (the overview): `score` rendered with `side` as the sidechain gives `low`, the low bits of the
/// stub's sums, in a serial render; any other way of rendering it must give the same.
struct NullTest {
  std::vector<Timed> score;  ///< keys only, the monitor at 1 from the first sample
  Stereo side;               ///< the negated output of the same score without a sidechain
  Stereo low;                ///< what the serial render then leaves
};

/// A null test over `total` samples of a busy keyboard drawn from `seed`.
inline NullTest null_test(std::uint64_t seed, std::uint64_t total) {
  NullTest t;
  t.score = busy_score(seed, total, true);
  const auto nothing = [](int /*n*/) {};
  const auto serial = [&] {
    auto piano = std::make_unique<bdsm::engine::StubPiano>();
    REQUIRE(piano->prepare(kFs, 512) == bdsm::Status::ok);
    int most = 0;
    Stereo out = play(
        *piano, t.score, t.side, [] { return 512; }, nothing,
        [&](int /*n*/) { most = std::max(most, piano->sounding_keys()); });
    REQUIRE(most >= 30);                               // many keys at once: an order to see (the overview)
    REQUIRE(piano->limiter().stats().over_knee == 0);  // the output is the sum's rounding, nothing else
    return out;
  };
  t.side = Stereo{std::vector<float>(total, 0.0F), std::vector<float>(total, 0.0F)};
  t.side = serial();
  for (std::vector<float>* channel : {&t.side.l, &t.side.r}) {
    for (float& x : *channel) x = -x;
  }
  t.score.insert(t.score.begin(), set(0, pp::sidechain_monitor, 1.0F));
  t.low = serial();
  // The two takes cancelled: all that is left is smaller than half a float's last bit at full scale.
  REQUIRE(std::all_of(t.low.l.begin(), t.low.l.end(), [](float x) { return x > -3e-8F && x < 3e-8F; }));
  REQUIRE(std::any_of(t.low.l.begin(), t.low.l.end(), [](float x) { return x != 0.0F; }));
  return t;
}

/// The first sample whose bits differ; their length if none does.
inline std::size_t first_difference(const std::vector<float>& a, const std::vector<float>& b) {
  REQUIRE(a.size() == b.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::memcmp(&a[i], &b[i], sizeof(float)) != 0) return i;
  }
  return a.size();
}

}  // namespace bdsmtest::engine
