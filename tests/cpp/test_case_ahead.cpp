// -- Tests / the case a block ahead: the knocks on it, held against the engine's piano ----------------------
// OBJECT:    the tests of assemblies/case_ahead.hpp: the case of a piano that goes in blocks, made before
//            anybody hears it.
// INVARIANT: the reference is the engine's own piano with the same messages, or its CaseNoise told by
//            hand. Both have the case that is tested here, so equal means equal in every bit.
// ENFORCED:  by construction.
// SEE:       assemblies/case_ahead.hpp (which knock when, and the least delay); full_piano_rig.hpp (the
//            score and the engine's piano); test_case_noise.cpp (the case itself).
//
// What could go wrong, and which case would show it.
//
//   a knock at the wrong sample, with the wrong      "keys and pedals knock as in the engine's piano"
//   speed or from the wrong key; a pedal that lands
//   twice or never; a sound that comes too early
//   or too late
//   a hammer that lands with the wrong energy, in    "hammers that fall back"
//   the wrong block, or though it has none
//   a sound read before it is made, or when it is    "microphones near and far"
//   gone; one microphone only
//   a unit that works on when it might stop, stops   "many keys at once"
//   when it must not, or changes a sample by it
//   something left over                              "clear and reset"
//   a case out of nonsense; an allocation            "no case, refusals, and nothing allocates"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/case_ahead.hpp"
#include "bdsm/assemblies/case_noise.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/rt/arena.hpp"

#include "full_piano_rig.hpp"
#include "rt_probe.hpp"

namespace {

using namespace fullrig;
using bdsm::CaseAhead;
using bdsm::VirtualMicSpec;

/// The two microphones that a spec has for the board that comes with it.
std::span<const VirtualMicSpec> its_mics(const PianoSpec& spec) {
  return std::span(spec.board.mics).first(2);
}

/// A case with the player that knocks on it, and what is heard of it, block by block.
struct Knocking {
  bdsm::HeapArena arena;
  CaseAhead knocks;
  bdsm::ControlLayer control;
  std::array<std::vector<double>, 2> heard;  ///< [Pa]

  Knocking(const PianoSpec& spec, std::span<const VirtualMicSpec> mics, int least = kB, int spare = 0)
      : arena(CaseAhead::required_bytes(spec, mics, least, kB, spare)) {
    REQUIRE(knocks.init(arena, spec, mics, least, kB, spare) == Status::ok);
    REQUIRE(arena.used() == CaseAhead::required_bytes(spec, mics, least, kB, spare));
    REQUIRE(control.configure(spec.control, spec.fs) == Status::ok);
  }
  /// The control layer's calls, as the piano would take them.
  struct Player : bdsm::ControlSink {
    explicit Player(Knocking& k) noexcept : to(k), start(k.control.now()) {}
    void on_throw(const bdsm::HammerThrow& t) noexcept BDSM_NONBLOCKING {
      to.knocks.key_landed(t.key, t.speed_mps, static_cast<int>(t.time - start));
    }
    void on_tick(const bdsm::ControlFrame& f) noexcept BDSM_NONBLOCKING { to.knocks.pedals(f); }
    Knocking& to;
    std::int64_t start;
  };
  /// A block of the score. It is heard before it is played, as in the piano: nothing of it is in its
  /// sound.
  void block(const Score& score) {
    const std::int64_t start = control.now();
    for (int j = 0; j < 2; ++j) {
      std::vector<double>& x = heard[at(j)];
      x.resize(x.size() + at(kB));
      knocks.sound(j, start, kB, x.data() + x.size() - kB);
    }
    const std::vector<bdsm::TimedMidi> now = score.in(start, kB);
    Player player(*this);
    control.process(now.data(), static_cast<int>(now.size()), kB, player);
    knocks.run();
    CHECK(knocks.time() == start + kB);
  }
  /// 88 keys land at once in the coming block, each a little faster than the one below it.
  void all_keys(int sample) {
    for (int k = 0; k < 88; ++k) knocks.key_landed(21 + k, 4.0 + 0.01 * k, sample);
  }
};

/// Some keys, a chord, and all three pedals, one of them slowly.
Score knocks_of_all_kinds() {
  std::vector<Message> all = {on(5, 45, 100),    on(32, 60, 70),   on(63, 76, 110),   on(1000, 45, 60),
                              on(1000, 60, 60),  on(1000, 76, 60), on(1000, 93, 60),  off(1500, 45),
                              cc(2000, 64, 127), cc(3500, 66, 90), cc(3700, 67, 127), on(3800, 45, 127),
                              cc(5000, 66, 0),   cc(5000, 67, 0),  off(5200, 60),     on(5200, 60, 30)};
  for (int i = 0; i <= 127; ++i) all.push_back(cc(6000 + 20 * i, 64, 127 - i));
  return Score(all);
}

// Claim: what is heard of keys and pedals is the engine's to the last bit, at the engine's distance; and
// with a longer least delay the same, as much later. Method: the engine's piano, hammers that fall back
// switched off, for they need strings; the board that comes with the spec has the two microphones 60 and
// 40 samples farther from the case than from the board.
TEST_CASE("case ahead: keys and pedals knock as in the engine's piano", "[case_ahead]") {
  const double fs = 48000.0;
  const auto spec = piano_of({45, 60, 76, 93}, fs);
  spec->hammer_return = false;
  const Score score = knocks_of_all_kinds();
  EnginePiano engine(*spec);
  Knocking near_by(*spec, its_mics(*spec)), later(*spec, its_mics(*spec), 64);
  for (int k = 0; k < 400; ++k) {
    engine.play(score, kB);
    near_by.block(score);
    later.block(score);
  }
  for (int j = 0; j < 2; ++j) {
    INFO("microphone " << j);
    const std::vector<double>&theirs = engine.knocks[at(j)], &ours = near_by.heard[at(j)];
    CHECK(largest(theirs) > 1e-3);
    CHECK(near_by.knocks.delay(j) == engine.piano->case_delay(j));
    CHECK(ours == theirs);
    // The same, and only as much later as the least delay is longer than the way.
    REQUIRE(later.knocks.delay(j) == 64);
    const int behind = 64 - near_by.knocks.delay(j);
    REQUIRE(behind > 0);
    const std::vector<double>& late = later.heard[at(j)];
    CHECK(largest(std::span(late).first(at(behind))) == 0.0);
    CHECK(std::equal(late.begin() + behind, late.end(), ours.begin()));
  }
  CHECK(near_by.knocks.noise().dropped_events() == 0);
}

// Claim: a hammer that was caught lands a sample later with the speed that belongs to its energy and its
// mass, also if that is in the next block; the hammer of a key with small steps does not land, nor that
// of a key which the piano has not. Method: the engine's case, told by hand.
TEST_CASE("case ahead: hammers that fall back", "[case_ahead]") {
  const auto spec = piano_of({45, 60, 76, 93}, 48000.0);
  spec->keys[60 - 21].key.substeps = 0;
  spec->keys[76 - 21].key.substeps = 2;
  const std::span<const VirtualMicSpec> mics = its_mics(*spec);
  Knocking knocking(*spec, mics);
  const bdsm::CaseNoiseSpec told = CaseAhead::noise_of(*spec, mics);
  bdsm::HeapArena arena(CaseAhead::Noise::required_bytes(told));
  CaseAhead::Noise by_hand;
  REQUIRE(by_hand.init(arena, told) == Status::ok);
  const double mass = spec->keys[60 - 21].key.hammer.mass_kg;
  struct Landing {
    int block, note, sample;
    double speed;
  };
  // C4 at three places, once in a block's last sample. Then E5, whose key has small steps, and a key that
  // is not there.
  const Landing landings[] = {
      {1, 60, 0, 2.0}, {3, 60, 17, 1.0}, {6, 60, 31, 3.0}, {9, 76, 5, 2.0}, {9, 61, 5, 2.0}};
  std::vector<double> theirs;
  for (int k = 0; k < 60; ++k) {
    for (const Landing& l : landings) {
      if (l.block != k) continue;
      knocking.knocks.hammer_landed(l.note - 21, 0.5 * mass * l.speed * l.speed, l.sample);
      if (l.note == 60) REQUIRE(by_hand.hammer_return(60, mass, l.speed, l.sample + 1));
    }
    knocking.block(Score({}));
    std::array<float, kB> p{};
    float* const out[CaseAhead::Noise::kMaxMics] = {p.data(), nullptr};
    by_hand.process(out, kB);
    theirs.insert(theirs.end(), p.begin(), p.end());
  }
  const int delay = knocking.knocks.delay(0);
  const std::vector<double>& ours = knocking.heard[0];
  CHECK(largest(theirs) > 1e-4);
  // The speed comes back out of the energy: a rounding or two.
  CHECK(apart(std::span(ours).subspan(at(delay)), std::span(theirs).first(theirs.size() - at(delay))) <
        1e-6 * largest(theirs));
  CHECK(largest(std::span(ours).first(at(delay))) == 0.0);
}

// Claim: a microphone hears the case as much later than the board as it is farther from it, but never
// before the least delay; a single one is heard on both channels; the newest sample that is made can be
// read, and what is older than the longest delay by a block is still there. Method: microphones at known
// places.
TEST_CASE("case ahead: microphones near and far", "[case_ahead]") {
  const auto spec = piano_of({60}, 48000.0);
  const double c = CaseAhead::noise_of(*spec, its_mics(*spec)).bank.sound_speed_m_s;
  const bdsm::CaseBankSpec& bank = spec->case_spec.bank;
  // On the board's own line through its middle, and straight behind the case's middle.
  const VirtualMicSpec at_the_case = {bank.centre_dx_m, bank.centre_dy_m, bank.centre_z_m + 0.01};
  const VirtualMicSpec far = {0.0, 0.0, -3.0};
  const VirtualMicSpec both[] = {at_the_case, far};
  Knocking two(*spec, both);
  CHECK(two.knocks.delay(0) == kB);  // it is nearer than a block, and than the board
  const double way = std::hypot(bank.centre_dx_m, bank.centre_dy_m, -3.0 - bank.centre_z_m) - 3.0;
  CHECK(two.knocks.delay(1) == std::max(static_cast<int>(std::lround(way / c * 48000.0)), kB));
  Knocking one(*spec, std::span(both).first(1), 96);
  CHECK(one.knocks.delay(0) == 96);
  CHECK(one.knocks.delay(1) == 96);
  const Score score({on(3, 60, 100)});
  for (int k = 0; k < 40; ++k) one.block(score), two.block(score);
  CHECK(largest(one.heard[0]) > 0.0);
  CHECK(one.heard[0] == one.heard[1]);

  // Whoever asks for a long buffer at once still finds its first samples.
  constexpr int kKept = 40 * kB;
  bdsm::HeapArena arena(CaseAhead::required_bytes(*spec, both, kB, kKept));
  CaseAhead long_line;
  REQUIRE(long_line.init(arena, *spec, both, kB, kKept) == Status::ok);
  bdsm::ControlFrame up;
  up.num_pedals = spec->control.num_pedals;
  for (int k = 0; k < 90; ++k) {
    if (k == 50) long_line.key_landed(60, 4.0, 3);
    long_line.pedals(up);
    long_line.run();
  }
  std::vector<double> at_once(kKept), in_blocks;
  long_line.sound(1, long_line.time() - kKept, kKept, at_once.data());
  bdsm::HeapArena short_arena(CaseAhead::required_bytes(*spec, both));
  CaseAhead short_line;
  REQUIRE(short_line.init(short_arena, *spec, both) == Status::ok);
  for (int k = 0; k < 90; ++k) {
    std::vector<double> block(kB);
    short_line.sound(1, k * kB, kB, block.data());
    in_blocks.insert(in_blocks.end(), block.begin(), block.end());
    if (k == 50) short_line.key_landed(60, 4.0, 3);
    short_line.pedals(up);
    short_line.run();
  }
  CHECK(std::equal(at_once.begin(), at_once.end(), in_blocks.end() - kKept));
  CHECK(largest(at_once) > 0.0);

  // All that is made: the newest 96 samples, which are yet to be heard, and the block before them.
  std::vector<double> ahead(96 + kB), again(kB);
  one.knocks.sound(0, one.knocks.time() - kB, 96 + kB, ahead.data());
  CHECK(std::equal(ahead.begin(), ahead.begin() + kB, one.heard[0].end() - kB));
  one.block(score), one.block(score), one.block(score);
  CHECK(std::equal(ahead.begin() + kB, ahead.end(), one.heard[0].end() - 96));
}

// Claim: many keys at once let a unit stop before the end of its block, and nobody hears it. The sound is
// that of a case that makes all of every block, to the last bit; every sample that may be read when a
// block is over is there, and stays as it is; there are never more missing than may be; and a unit goes on
// behind kAtOnce only if it has to. When the keys are up again nothing is missing. Method: 88 keys at
// once and their hammers half a block and five blocks later, twice, the second time into a case that
// rings; after every block all is read that may be.
TEST_CASE("case ahead: many keys at once", "[case_ahead]") {
  const auto spec = std::make_unique<PianoSpec>(bdsm::default_piano_spec(48000.0));
  constexpr int kLeast = 64, kOneSample = 1000;  // in one sample a felt's law is worked out less often
  const int spare = GENERATE(1, 33, CaseAhead::kUsualSpare);
  INFO("room for " << spare << " samples");
  Knocking all(*spec, its_mics(*spec), kLeast + spare), some(*spec, its_mics(*spec), kLeast, spare);
  for (int j = 0; j < 2; ++j) REQUIRE(some.knocks.delay(j) == all.knocks.delay(j));
  REQUIRE((all.knocks.spare() == 0 && some.knocks.spare() == spare));
  std::array<std::vector<double>, 2> early;  // read when they may first be read
  int most_behind = 0, forced = 0, stopped = 0;
  for (int k = 0; k < 200; ++k) {
    const int since = k % 50 - 10;  // blocks since the keys landed
    for (Knocking* c : {&all, &some}) {
      if (k >= 100) break;
      if (since == 0) c->all_keys(7);
      for (int key = 0; key < 88; ++key)  // the light hammers are back first
        if (since == (key < 60 ? 5 : 0)) c->knocks.hammer_landed(key, 0.02, 25);
    }
    const std::uint64_t before = some.knocks.noise().law_evaluations();
    all.block(Score({})), some.block(Score({}));
    const std::uint64_t worked = some.knocks.noise().law_evaluations() - before;
    const int behind = some.knocks.behind();
    CHECK(all.knocks.behind() == 0);
    CHECK((behind >= 0 && behind <= spare));
    if (worked > CaseAhead::kAtOnce + kOneSample) {
      CHECK(behind == spare);
      ++forced;
    }
    if (behind > 0) CHECK(worked >= std::uint64_t{CaseAhead::kAtOnce});
    stopped += behind > 0 ? 1 : 0;
    most_behind = std::max(most_behind, behind);
    for (int j = 0; j < 2; ++j) {
      std::vector<double>& x = early[at(j)];
      const auto from = static_cast<std::int64_t>(x.size());
      const auto n = static_cast<int>(some.knocks.time() + kLeast - from);
      x.resize(x.size() + at(n));
      some.knocks.sound(j, from, n, x.data() + from);
    }
  }
  CHECK((stopped > 4 && most_behind == spare));
  if (spare < CaseAhead::kUsualSpare) CHECK(forced > 0);
  CHECK(some.knocks.behind() == 0);
  CHECK((all.knocks.dropped() == 0 && some.knocks.dropped() == 0));
  CHECK(some.knocks.noise().steals() > 0);  // a case holds 24 impacts: also who gives way is the same
  for (std::size_t j = 0; j < 2; ++j) {
    CHECK(largest(all.heard[j]) > 1e-3);
    CHECK(some.heard[j] == all.heard[j]);
    CHECK(std::equal(all.heard[j].begin(), all.heard[j].end(), early[j].begin()));
  }
}

// Claim: clear() ends all that sounds, in the case and on its way, but for the samples that can be heard
// already: as many as the least delay. A pedal that is down does not land again. reset() is a new
// beginning: the same music sounds the same to the bit. The same if the case is behind with its work.
// Method: a twin that goes on; the same score before and after; all keys land in the last block before it.
TEST_CASE("case ahead: clear and reset", "[case_ahead]") {
  const auto spec = piano_of({45, 60, 76, 93}, 48000.0);
  const Score score({on(5, 45, 100), cc(100, 64, 127), on(700, 60, 100)});
  const int least = GENERATE(kB, 64), spare = GENERATE(0, CaseAhead::kUsualSpare);
  Knocking first(*spec, its_mics(*spec), least, spare), goes_on(*spec, its_mics(*spec), least, spare);
  const auto play = [&](Knocking& c, int k) {
    if (k == 99) c.all_keys(3);
    c.block(score);
  };
  for (int k = 0; k < 100; ++k) play(first, k), play(goes_on, k);
  const std::array<std::vector<double>, 2> heard = first.heard;
  CHECK(largest(std::span(heard[0]).last(kB)) > 0.0);
  // Where the microphones are farther away than the least delay there is some room without asking for any.
  CHECK(first.knocks.spare() == std::max(least + spare, 40) - least);
  CHECK((first.knocks.behind() > 0) == (first.knocks.spare() > 0));
  first.knocks.clear();
  CHECK((first.knocks.time() == 100 * kB && first.knocks.behind() == 0));
  for (int k = 0; k < 50; ++k) first.block(Score({})), goes_on.block(score);  // the pedal is still down
  for (std::size_t j = 0; j < 2; ++j) {
    const std::span<const double> cut = std::span(first.heard[j]).last(at(50 * kB));
    const std::span<const double> whole = std::span(goes_on.heard[j]).last(at(50 * kB));
    CHECK(std::equal(cut.begin(), cut.begin() + least, whole.begin()));
    CHECK(largest(cut.first(at(least))) > 0.0);
    CHECK(largest(cut.subspan(at(least))) == 0.0);
    CHECK(largest(whole.subspan(at(least))) > 0.0);
  }
  first.knocks.reset();
  first.control.reset();
  first.heard = {};
  CHECK(first.knocks.time() == 0);
  for (int k = 0; k < 100; ++k) play(first, k);
  CHECK(first.heard == heard);
  first.knocks.reset();  // in the middle of its work
  first.control.reset();
  first.heard = {};
  CHECK(first.knocks.behind() == 0);
  for (int k = 0; k < 100; ++k) play(first, k);
  CHECK(first.heard == heard);
}

// Claim: without a case there is silence, and time goes on; what cannot be is refused, the arena
// untouched; too little memory is found; and while it is played nothing allocates.
TEST_CASE("case ahead: no case, refusals, and nothing allocates", "[case_ahead][rt]") {
  const auto spec = piano_of({45, 60}, 48000.0);
  const std::span<const VirtualMicSpec> mics = its_mics(*spec);
  const Score score({on(5, 45, 100)});

  // 1. No case.
  const auto silent = piano_of({45, 60}, 48000.0);
  silent->case_noise = false;
  CHECK(CaseAhead::required_bytes(*silent, mics) == 0);
  Knocking none(*silent, mics);
  for (int k = 0; k < 10; ++k) none.block(score);
  none.knocks.hammer_landed(0, 1.0, 3);
  CHECK(largest(none.heard[0]) == 0.0);
  CHECK(none.knocks.time() == 10 * kB);
  CHECK(none.knocks.delay(0) == kB);

  // 2. What cannot be.
  bdsm::HeapArena arena(CaseAhead::required_bytes(*spec, mics));
  CaseAhead knocks;
  const auto refused = [&](const PianoSpec& s, std::span<const VirtualMicSpec> m, int least) {
    CHECK(CaseAhead::required_bytes(s, m, least) == 0);
    CHECK(knocks.init(arena, s, m, least) == Status::invalid_argument);
    CHECK(arena.used() == 0);
  };
  refused(*spec, {}, kB);
  refused(*spec, std::span(spec->board.mics).first(3), kB);
  refused(*spec, mics, kB - 1);
  refused(*spec, mics, CaseAhead::kMostLeast + 1);
  for (const int kept : {kB - 1, CaseAhead::kMostKept + 1}) {
    CHECK(CaseAhead::required_bytes(*spec, mics, kB, kept) == 0);
    CHECK(knocks.init(arena, *spec, mics, kB, kept) == Status::invalid_argument);
  }
  for (const int spare : {-1, CaseAhead::kMostSpare + 1}) {
    CHECK(CaseAhead::required_bytes(*spec, mics, kB, kB, spare) == 0);
    CHECK(knocks.init(arena, *spec, mics, kB, kB, spare) == Status::invalid_argument);
  }
  const VirtualMicSpec next_village[] = {{400.0, 0.0, 2.0}};  // so far off that the case is a second behind
  auto wide = piano_of({45}, 48000.0);
  wide->case_spec.bank.centre_dx_m = -400.0;
  refused(*wide, next_village, kB);
  wide = piano_of({45}, 48000.0);
  wide->case_spec.slots = 0;
  refused(*wide, mics, kB);
  bdsm::HeapArena small(CaseAhead::required_bytes(*spec, mics) - 1);
  CHECK(knocks.init(small, *spec, mics) == Status::out_of_memory);

  // 3. Nothing allocates.
  REQUIRE(knocks.init(arena, *spec, mics) == Status::ok);
  bdsm::ControlFrame frame;
  frame.num_pedals = spec->control.num_pedals;
  std::array<double, kB> out{};
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  for (int k = 0; k < 20; ++k) {
    frame.pedal_position[0] = k % 2;
    knocks.key_landed(45, 3.0, k);
    knocks.hammer_landed(60 - 21, 0.01, k);
    knocks.pedals(frame);
    knocks.run();
    knocks.sound(1, knocks.time(), kB, out.data());
    if (k == 10) knocks.clear();
    if (k == 15) knocks.reset();
  }
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
  CHECK(largest(out) >= 0.0);
}

}  // namespace
