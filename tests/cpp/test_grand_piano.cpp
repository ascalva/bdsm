// -- Tests / GrandPiano: the piano behind the facade, against the piano alone -------------------------------
// OBJECT:    GrandPiano (engine/grand_piano.hpp), the instrument BDSM Piano is made for: that a host hears
//            the piano's own samples through it; that its levels and its other parameters do what they say;
//            when it builds a piano and when it keeps the one it has; its sleep; its threads; and what it
//            asks of the memory.
// INVARIANT: the piano these cases compare with is built and played here, with no part of the facade in it
//            (Alone); every wait for a thread is bounded, and a case that runs a pool does so under the
//            watchdog.
// ENFORCED:  test (these cases); those with threads in the tsan label, RUN_SERIAL, each with a TIMEOUT
//            (tests/cpp/CMakeLists.txt), under ThreadSanitizer and RealtimeSanitizer too in CI's jobs of
//            those names.
// SEE:       grand_piano.hpp (the mix, the levels, sleep and threads); test_piano*.cpp (whether the piano
//            itself is right, serially and through jobs); test_engine.cpp and test_engine_jobs.cpp (the
//            facade); engine_fixture.hpp (scores, play).
//
// What can go wrong between a piano that is right and a facade that is right:
// - a message is handed over at the wrong sample, or twice, or not at all; or the two clocks drift apart, so
//   that a control tick falls elsewhere. The samples then differ from the piano's own;
// - the last sum is done here and not in the piano: another order, a level on the wrong part, a level that
//   depends on where a block ended. Comparing bits at the default levels finds the first, and at others a
//   sum written down a second time, from a closed formula, the rest;
// - a parameter goes to the wrong number of the piano, or arrives as the float's 0.0299999993 where 0.03 was
//   meant: held against a piano that was described with the numbers;
// - a piano is built when it need not be, which costs a host a quarter of a second at every change of its
//   buffer; or it is kept when it must not be, and plays at the wrong rate;
// - the piano falls asleep by the levels of the moment, and turning one up uncovers the cut;
// - the workers of a pool that is gone still look at a piano, or a sleeping piano wakes them.
//
// Most cases play a piano of six keys, which costs a fraction of the whole one: single strings, pairs and
// triples, at the host rate and in sub-steps, with dampers and without. The first case plays all 88 too.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <pthread.h>
#include <random>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"

#include "block_pool_fixture.hpp"
#include "engine_fixture.hpp"
#include "memory_keeper_fixture.hpp"
#include "realtime_pool_fixture.hpp"
#include "rt_probe.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::PianoModel;
using bdsm::PianoSpec;
using bdsm::sample_t;
using bdsm::Status;
using bdsm::engine::Engine;
using bdsm::engine::GrandPiano;
using bdsm::pools::OfflinePool;
using bdsmtest::block_pool::guard;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::kTsan;
using bdsmtest::block_pool::TimeBound;
using bdsmtest::engine::cc;
using bdsmtest::engine::first_difference;
using bdsmtest::engine::kFs;
using bdsmtest::engine::msg;
using bdsmtest::engine::note_off;
using bdsmtest::engine::note_on;
using bdsmtest::engine::play;
using bdsmtest::engine::set;
using bdsmtest::engine::short_msg;
using bdsmtest::engine::sidechain;
using bdsmtest::engine::sort_score;
using bdsmtest::engine::Stereo;
using bdsmtest::engine::Timed;
using bdsmtest::rt_pool::kBoundS;
using bdsmtest::rt_pool::rt_participants;
using bdsmtest::rt_pool::rt_timing;
using bdsmtest::rt_pool::RtPool;

namespace pp = bdsm::engine::piano::param;

// ===========================================================================================================
// The small piano, and what is played on it
// ===========================================================================================================

/// The six keys. At 48 kHz 60, 72 and 100 run in sub-steps; 100 has no damper; 21 has one string, 36 two.
constexpr std::array<int, 6> kNotes{21, 36, 48, 60, 72, 100};

/// How many descriptions few_keys() has given: how many pianos were built from it.
int g_described = 0;

/// The default piano with those keys only.
PianoSpec few_keys(double fs) noexcept {
  ++g_described;
  PianoSpec spec = bdsm::default_piano_spec(fs);
  spec.blocks = true;
  for (int k = 0; k < PianoSpec::kKeys; ++k)
    spec.keys[k].present =
        std::find(kNotes.begin(), kNotes.end(), PianoSpec::kLowestNote + k) != kNotes.end();
  return spec;
}

/// How long performance() is [samples].
constexpr std::uint64_t kPerformance = 6000;

/// A short and busy performance on the six keys: a chord, all three pedals, strikes on a hammer still in
/// flight, keys let go under the pedal, everything still at once and a start from rest; and messages that
/// mean nothing to a piano, or are for notes it does not have. No level is moved. Quiet enough to stay below
/// the limiter's knee.
std::vector<Timed> performance() {
  std::vector<Timed> s{
      note_on(0, 36, 90),      note_on(0, 60, 80),
      note_on(3, 48, 70),      note_on(31, 100, 100),
      note_on(32, 72, 60),  // at a control tick
      short_msg(40, 0xC0, 2),  short_msg(41, 0xF8, 1),
      cc(300, 64, 127),  // the sustain pedal: every damper lifts
      note_off(420, 60),       note_off(421, 36),
      note_on(500, 61, 100),  // a key the small piano does not have
      cc(700, 67, 127),       // una corda
      note_on(760, 60, 70),    note_on(761, 72, 90),
      cc(900, 67, 0),          note_on(1000, 60, 90),    // the hammer thrown again before it is caught
      note_on(1100, 60, 90),   msg(1190, 0x95, 60, 90),  // on another channel
      cc(1300, 64, 0),         note_off(1400, 72),
      note_on(1500, 21, 100),  cc(2200, 120, 0),  // all sound off
      note_on(2300, 48, 100),  note_on(2301, 36, 30),
      cc(2500, 66, 127),  // sostenuto
      note_off(2600, 48),      cc(2900, 66, 0),
      note_on(3000, 100, 110), note_on(3010, 72, 110),
      note_off(3300, 72),      cc(4000, 123, 0),  // all notes off
      note_on(4500, 21, 40),
  };
  sort_score(s);
  return s;
}

/// Two channels of silence.
Stereo silence(std::uint64_t total) { return {std::vector<float>(total), std::vector<float>(total)}; }

/// The largest sample of either channel.
float peak(const Stereo& x) {
  float m = 0.0F;
  for (const std::vector<float>* channel : {&x.l, &x.r})
    for (const float v : *channel) m = std::max(m, std::fabs(v));
  return m;
}

/// The same samples, bit for bit, on both channels.
void check_same(const Stereo& a, const Stereo& b) {
  CHECK(first_difference(a.l, b.l) == b.l.size());
  CHECK(first_difference(a.r, b.r) == b.r.size());
}

// ===========================================================================================================
// The piano alone, and the same played through the facade
// ===========================================================================================================

/// A piano with nothing around it: what the cases compare with.
struct Alone {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::Piano<sample_t>> piano = std::make_unique<bdsm::Piano<sample_t>>();

  explicit Alone(const PianoSpec& spec)
      : arena(std::make_unique<bdsm::HeapArena>(bdsm::Piano<sample_t>::required_bytes(spec))) {
    REQUIRE(piano->init(*arena, spec) == Status::ok);
  }
  /// Plays the messages of `score` (its changes of parameters are passed over) for `total` samples in one
  /// call, with the recordings that `record` asks for.
  Stereo play(const std::vector<Timed>& score, std::uint64_t total,
              const bdsm::PianoTelemetry* record = nullptr) {
    std::vector<bdsm::TimedMidi> events;
    for (const Timed& t : score) {
      if (t.param >= 0) continue;
      bdsm::TimedMidi m;
      m.offset = static_cast<std::int32_t>(t.t);
      m.size = static_cast<std::uint8_t>(t.size);
      std::copy(t.b.begin(), t.b.end(), m.bytes);
      events.push_back(m);
    }
    Stereo out = silence(total);
    piano->process(events.data(), static_cast<int>(events.size()), out.l.data(), out.r.data(),
                   static_cast<int>(total), record);
    return out;
  }
};

/// A GrandPiano of the six keys, prepared at `fs`.
std::unique_ptr<GrandPiano> small_grand(double fs = kFs) {
  auto grand = std::make_unique<GrandPiano>(&few_keys);
  REQUIRE(grand->prepare(fs, 512) == Status::ok);
  return grand;
}

/// `score` through a prepared instrument in blocks of `block` samples.
Stereo render(GrandPiano& grand, const std::vector<Timed>& score, const Stereo& side, int block = 512) {
  const auto nothing = [](int /*n*/) {};
  return play(grand, score, side, [block] { return block; }, nothing, nothing);
}

}  // namespace

// ===========================================================================================================
// The samples
// ===========================================================================================================

// Claim: a host hears the piano's own samples: the same messages at the same samples give, at the default
// levels, the bits of Piano::process() on both channels. Method: a performance through the facade in blocks
// of 512, and through a piano alone in one call, for the small piano and for the two whole ones; the limiter
// stayed out of it, so the comparison is the piano's.
TEST_CASE("GrandPiano: the piano's own samples", "[grand_piano][B24]") {
  const std::vector<Timed> score = performance();
  for (const GrandPiano::SpecOf spec_of :
       {&few_keys, &GrandPiano::standard_piano, &GrandPiano::concert_piano}) {
    const Stereo want = Alone(spec_of(kFs)).play(score, kPerformance);
    auto grand = std::make_unique<GrandPiano>(spec_of);
    REQUIRE(grand->prepare(kFs, 512) == Status::ok);
    const Stereo got = render(*grand, score, silence(kPerformance));
    check_same(got, want);
    CHECK(grand->limiter().stats().over_knee == 0);
    CHECK(peak(want) > 0.01F);  // it played
  }
}

/// `changes` and then performance(), so that a change at sample 0 comes before the first notes. Both scores
/// below say where each of their parameters begins, so that an instrument may play them a second time: a
/// prepare() or a reset() keeps what was set.
std::vector<Timed> performance_with(std::vector<Timed> changes) {
  const std::vector<Timed> notes = performance();
  changes.insert(changes.end(), notes.begin(), notes.end());
  sort_score(changes);
  return changes;
}
/// The changes of the four levels, on control ticks and between them.
std::vector<Timed> level_changes() {
  return {set(0, pp::output_gain_db, 0.0F),          set(0, pp::high_band_level_db, -6.0F),
          set(0, pp::case_noise_level_db, 0.0F),     set(0, pp::sidechain_monitor, 0.0F),
          set(333, pp::output_gain_db, -12.0F),      set(1000, pp::sidechain_monitor, 1.0F),
          set(1501, pp::case_noise_level_db, 12.0F), set(2112, pp::high_band_level_db, -60.0F),
          set(2300, pp::output_gain_db, 3.0F),       set(2350, pp::output_gain_db, -3.0F),
          set(3000, pp::sidechain_monitor, 0.0F),    set(3001, pp::case_noise_level_db, -40.0F),
          set(4001, pp::high_band_level_db, 6.0F)};
}
/// The performance with every parameter moved in it: the levels, and what the keys, hammers, dampers and
/// pedals do.
std::vector<Timed> moving_performance() {
  std::vector<Timed> changes = level_changes();
  for (const Timed& change : {set(0, pp::touch_gamma, 1.0F),
                              set(0, pp::hammer_speed_min_mps, 0.5F),
                              set(0, pp::hammer_speed_max_mps, 6.0F),
                              set(0, pp::damper_strength_scale, 1.0F),
                              set(0, pp::damper_ramp_min_s, 0.03F),
                              set(0, pp::damper_ramp_max_s, 0.1F),
                              set(0, pp::half_pedal_bite, 0.5F),
                              set(0, pp::half_pedal_width, 0.25F),
                              set(0, pp::una_corda_felt_scale, 0.6F),
                              set(0, pp::sostenuto_mode, 0.0F),
                              set(310, pp::half_pedal_bite, 0.9F),
                              set(350, pp::half_pedal_width, 0.8F),  // under a moving pedal
                              set(400, pp::damper_ramp_max_s, 0.02F),
                              set(750, pp::una_corda_felt_scale, 0.3F),
                              set(755, pp::touch_gamma, 0.7F),
                              set(1408, pp::damper_strength_scale, 2.7F),  // as a damper falls
                              set(2250, pp::hammer_speed_max_mps, 7.5F),
                              set(2260, pp::hammer_speed_min_mps, 0.2F),
                              set(2480, pp::sostenuto_mode, 1.0F),
                              set(3290, pp::damper_ramp_min_s, 0.005F),
                              set(3500, pp::damper_strength_scale, 0.1F)})
    changes.push_back(change);
  return performance_with(std::move(changes));
}

// Claim: the samples depend on where in time an event sits and not on how the host cuts its blocks, with
// parameters that move as well. Method: one block, blocks of 7, 32, 100 and 1,024 samples, and blocks drawn
// from 0 to 200, bit for bit; the control, one message moved by a sample, differs.
TEST_CASE("GrandPiano: the same samples whatever the blocks", "[grand_piano][B24]") {
  const std::vector<Timed> score = moving_performance();
  const Stereo side = sidechain(kPerformance);
  const Stereo ref = render(*small_grand(), score, side, static_cast<int>(kPerformance));
  for (const int block : {7, 32, 100, 1024}) {
    INFO("blocks of " << block);
    check_same(render(*small_grand(), score, side, block), ref);
  }
  {
    std::mt19937 rng(9);
    const auto nothing = [](int /*n*/) {};
    const auto grand = small_grand();
    check_same(
        play(*grand, score, side, [&rng] { return static_cast<int>(rng() % 201); }, nothing, nothing), ref);
  }
  std::vector<Timed> moved = score;
  const auto strike = std::find_if(moved.begin(), moved.end(), [](const Timed& e) { return e.t == 4500; });
  REQUIRE(strike != moved.end());
  ++strike->t;
  const Stereo other = render(*small_grand(), moved, side);
  CHECK(first_difference(other.l, ref.l) < kPerformance);
}

// ===========================================================================================================
// The levels
// ===========================================================================================================

/// A level's course in closed form: it glides from where it is towards its last target t0 at
/// t0 + (y0 - t0) e^(-n / tau), n samples after the change's own.
struct Course {
  double target = 1.0;   ///< where it goes
  double from = 1.0;     ///< where it was as it set out
  std::uint64_t at = 0;  ///< the first sample of the glide
  /// Its value at sample i.
  [[nodiscard]] double value(std::uint64_t i) const {
    const double n = static_cast<double>(i - at) + 1.0;
    return target + (from - target) * std::exp(-n / (GrandPiano::kSmoothingS * kFs));
  }
  /// A new target from sample i on.
  void go(std::uint64_t i, double to) {
    from = i > 0 ? value(i - 1) : to;  // before the first sample: at once
    target = to;
    at = i;
  }
};

// Claim: each of the four levels acts on its own part of the sound (the output's on everything, the high
// band's on the network's part, the case's on the knocks, the monitor's on the sidechain); a change before
// the first sample applies at once, and a later one glides from its own sample on. Method: the parts,
// recorded from a piano alone, summed here with each level's course from its closed form. The two sums are
// made of other operations: the tolerance is the last bit of the float they are rounded to, twice, plus
// 1e-12 for thousands of rounded steps of a level against one exponential.
TEST_CASE("GrandPiano: a level glides, on its own part of the sound", "[grand_piano]") {
  const std::vector<Timed> score = performance_with(level_changes());
  const Stereo side = sidechain(kPerformance);
  const Stereo got = render(*small_grand(), score, side);

  std::array<std::array<std::vector<double>, 2>, 3> part;  // the board's, the network's, the case's
  for (auto& stereo : part) stereo.fill(std::vector<double>(kPerformance));
  bdsm::PianoTelemetry record;
  for (std::size_t j = 0; j < 2; ++j) {
    record.board[j] = part[0][j].data();
    record.fdn[j] = part[1][j].data();
    record.case_noise[j] = part[2][j].data();
  }
  (void)Alone(few_keys(kFs)).play(score, kPerformance, &record);

  Course gain, high, knocks, monitor{0.0, 0.0, 0};
  std::size_t e = 0;
  double worst = 0.0;  // of the tolerance
  std::array<double, 4> least{9.0, 9.0, 9.0, 9.0};
  std::array<double, 4> most{};
  for (std::uint64_t i = 0; i < kPerformance; ++i) {
    for (; e < score.size() && score[e].t == i; ++e) {
      const double db = std::pow(10.0, static_cast<double>(score[e].value) / 20.0);
      if (score[e].param == pp::output_gain_db) gain.go(i, db);
      if (score[e].param == pp::high_band_level_db) high.go(i, db);
      if (score[e].param == pp::case_noise_level_db) knocks.go(i, db);
      if (score[e].param == pp::sidechain_monitor) monitor.go(i, static_cast<double>(score[e].value));
    }
    const std::array<double, 4> level{gain.value(i), high.value(i), knocks.value(i), monitor.value(i)};
    for (std::size_t j = 0; j < 4; ++j) {
      least[j] = std::min(least[j], level[j]);
      most[j] = std::max(most[j], level[j]);
    }
    for (std::size_t j = 0; j < 2; ++j) {
      const double in = static_cast<double>(j == 0 ? side.l[i] : side.r[i]);
      const double pa = part[0][j][i] + level[1] * part[1][j][i] + level[2] * part[2][j][i];
      const double want = level[0] * (bdsm::kPianoMicGainPerPa * pa + level[3] * in);
      const double is = static_cast<double>(j == 0 ? got.l[i] : got.r[i]);
      worst = std::max(worst, std::fabs(is - want) / (1.2e-7 * std::fabs(want) + 1.0e-12));
    }
  }
  INFO("the worst difference, of what is allowed: " << worst);
  CHECK(worst <= 1.0);
  for (std::size_t j = 0; j < 4; ++j) CHECK(most[j] > 1.9 * least[j]);  // each of them went somewhere
}

// Claim: a level that has settled is exactly what was asked for, so that a piano whose level was turned down
// long ago gives the bits of one that began with it. Method: the output's gain at -12 dB from the start, and
// turned there at sample 100; a note struck after 28 time constants, when the glide is over.
TEST_CASE("GrandPiano: a level arrives", "[grand_piano]") {
  const auto settled = static_cast<std::uint64_t>(29.0 * GrandPiano::kSmoothingS * kFs);
  const std::uint64_t total = settled + 3000;
  const Stereo a =
      render(*small_grand(), {set(0, pp::output_gain_db, -12.0F), note_on(settled, 48, 90)}, silence(total));
  const Stereo b = render(*small_grand(), {set(100, pp::output_gain_db, -12.0F), note_on(settled, 48, 90)},
                          silence(total));
  check_same(a, b);
  CHECK(peak(a) > 1.0e-3F);
}

// Claim: a sidechain that is not heard cannot do harm, whatever is in it. Method: a channel that is not a
// number, with the monitor off, gives the samples of a piano without a sidechain.
TEST_CASE("GrandPiano: what is in a sidechain that is off stays there", "[grand_piano]") {
  Stereo side = silence(2000);
  std::fill(side.l.begin(), side.l.end(), std::numeric_limits<float>::quiet_NaN());
  const std::vector<Timed> score{note_on(10, 48, 90)};
  check_same(render(*small_grand(), score, side), render(*small_grand(), score, silence(2000)));
}

// ===========================================================================================================
// What a player turns on the piano itself
// ===========================================================================================================

namespace {

/// Six keys and other numbers for all that a host may turn on the piano: the ones that kTurned sets.
PianoSpec few_keys_turned(double fs) noexcept {
  PianoSpec spec = few_keys(fs);
  spec.control.params.touch = {.v_min_mps = 0.2, .v_max_mps = 7.5, .gamma = 1.3};
  spec.control.params.release = {.slow_s = 0.07, .fast_s = 0.011};
  spec.control.params.sostenuto_mode = bdsm::SostenutoMode::keys_down;
  for (bdsm::PedalSpec& pedal : spec.control.pedals)
    if (pedal.role == bdsm::PedalRole::lift) pedal.curve = {.bite = 0.35, .width = 0.6};
  spec.una_corda_felt_scale = 0.35;
  spec.damper_strength = 1.7;
  return spec;
}
/// A parameter and its value, as a host has it.
struct Setting {
  int index;    ///< its place in the table
  float value;  ///< in the entry's unit
};
/// The ten parameters that belong to the piano, each away from its default.
constexpr std::array<Setting, 10> kTurned{{{pp::touch_gamma, 1.3F},
                                           {pp::hammer_speed_min_mps, 0.2F},
                                           {pp::hammer_speed_max_mps, 7.5F},
                                           {pp::damper_strength_scale, 1.7F},
                                           {pp::damper_ramp_min_s, 0.011F},
                                           {pp::damper_ramp_max_s, 0.07F},
                                           {pp::half_pedal_bite, 0.35F},
                                           {pp::half_pedal_width, 0.6F},
                                           {pp::una_corda_felt_scale, 0.35F},
                                           {pp::sostenuto_mode, 1.0F}}};

}  // namespace

// Claim: each of the ten parameters that belong to the piano reaches it, with the number that the host's
// float stands for: an instrument with other values plays the samples of a piano described with those
// numbers. It does so whether they are set before prepare(), or at the first sample, or have been there since
// the last prepare() of the same piano. Method: the performance, bit for bit, against a piano alone; and with
// one of the ten left out, which has to differ.
TEST_CASE("GrandPiano: what a host turns is what the piano is described with", "[grand_piano][B26]") {
  // The performance, and a sostenuto that goes down while a key is only held by the other pedal; then a pedal
  // that stops on the way, and a key let go under it.
  std::vector<Timed> score = performance();
  for (const Timed& e : {cc(4100, 64, 127), note_on(4150, 36, 90), note_off(4400, 36), cc(4410, 66, 127),
                         cc(4420, 64, 0), cc(5000, 66, 0), cc(5010, 64, 58), note_off(5100, 21)})
    score.push_back(e);
  sort_score(score);
  const Stereo want = Alone(few_keys_turned(kFs)).play(score, kPerformance);

  GrandPiano before(&few_keys);
  for (const Setting& s : kTurned) CHECK(before.set_param(s.index, s.value));
  REQUIRE(before.prepare(kFs, 512) == Status::ok);
  check_same(render(before, score, silence(kPerformance)), want);
  REQUIRE(before.prepare(kFs, 512) == Status::ok);
  check_same(render(before, score, silence(kPerformance)), want);

  std::vector<Timed> set_first;
  for (const Setting& s : kTurned) set_first.push_back(set(0, s.index, s.value));
  set_first.insert(set_first.end(), score.begin(), score.end());
  check_same(render(*small_grand(), set_first, silence(kPerformance)), want);

  for (std::size_t left_out = 0; left_out < kTurned.size(); ++left_out) {
    INFO("without " << bdsm::engine::piano::kParams[static_cast<std::size_t>(kTurned[left_out].index)].id);
    std::vector<Timed> nine = set_first;
    nine.erase(nine.begin() + static_cast<std::ptrdiff_t>(left_out));
    const Stereo other = render(*small_grand(), nine, silence(kPerformance));
    CHECK(first_difference(other.l, want.l) < kPerformance);
  }
}

// Claim: whatever the two parameters of the half pedal say, every damper rests on its strings with the pedal
// up, is clear of them with it down, and is half lifted where the bite says, or as near to it as the travel
// allows. Method: the dampers' engagement, a second after the pedal has come to each place.
TEST_CASE("GrandPiano: the half pedal stays inside the pedal's travel", "[grand_piano][B12]") {
  const auto grand = small_grand();
  const auto engaged = [&grand](int pedal) {  // the engagement of C2's damper there
    render(*grand, {cc(0, 64, pedal)}, silence(static_cast<std::uint64_t>(kFs)));
    return grand->piano()->dampers().engagement(grand->piano()->control().damper_of(36));
  };
  for (const float width : {0.01F, 0.25F, 1.0F})
    for (const float bite : {0.0F, 0.3F, 0.5F, 1.0F}) {
      INFO("bite " << bite << ", width " << width);
      CHECK(grand->set_param(pp::half_pedal_bite, bite));
      CHECK(grand->set_param(pp::half_pedal_width, width));
      CHECK(engaged(0) == 1.0);
      CHECK(engaged(127) == 0.0);
      const double half = 0.5 * static_cast<double>(width);
      const double middle = std::clamp(static_cast<double>(bite), half, 1.0 - half);
      const int below = static_cast<int>(std::floor(middle * 127.0));
      CHECK(engaged(below) >= 0.5 - 1e-6);
      CHECK(engaged(below + 1) <= 0.5 + 1e-6);
    }
}

// ===========================================================================================================
// Prepare, reset and sleep
// ===========================================================================================================

// Claim: a prepare() at the rate it has keeps the piano, one at another rate builds a new one, and either way
// the instrument then plays as a new one does; so does a reset(). Method: the descriptions asked for are
// counted, and the performance after each compared with a new instrument's, bit for bit.
TEST_CASE("GrandPiano: kept at the same rate, built anew at another", "[grand_piano][B31]") {
  const std::vector<Timed> score = performance();
  const auto fresh_at = [&](double fs) { return render(*small_grand(fs), score, silence(kPerformance)); };
  const Stereo at_48 = fresh_at(48000.0);
  const Stereo at_44 = fresh_at(44100.0);

  GrandPiano grand(&few_keys);
  g_described = 0;
  REQUIRE(grand.prepare(48000.0, 512) == Status::ok);
  CHECK(g_described == 1);
  check_same(render(grand, score, silence(kPerformance)), at_48);
  REQUIRE(grand.prepare(48000.0, 64) == Status::ok);  // in the middle of its sound
  CHECK(g_described == 1);
  check_same(render(grand, score, silence(kPerformance)), at_48);
  grand.reset();
  check_same(render(grand, score, silence(kPerformance)), at_48);
  REQUIRE(grand.prepare(44100.0, 512) == Status::ok);
  CHECK(g_described == 2);
  CHECK(grand.piano()->spec().fs == 44100.0);
  check_same(render(grand, score, silence(kPerformance)), at_44);
}

// Claim: a player may take the other piano: from the next prepare() on, and not before, the concert grand
// plays, and later the first one again, each with the bits of an instrument that was made for it; asked for
// the one that it has, a prepare() keeps it. Method: the performance before and after each change; how many
// strings a key has that has a third one only on the concert grand; and whether something was built, by how
// often a keeper of the memory was given any.
TEST_CASE("GrandPiano: the other piano from the next prepare on", "[grand_piano][B31]") {
  const std::vector<Timed> score = performance();
  constexpr std::size_t kC2 = 36 - PianoSpec::kLowestNote;
  bdsmtest::NotingKeeper keeper;  // before the instrument, so it goes after it
  GrandPiano grand;
  grand.keep_memory(&keeper);
  const auto heard = [&] {
    grand.reset();
    return render(grand, score, silence(kPerformance));
  };
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK(grand.piano()->spec().keys[kC2].key.unison == 2);
  const Stereo first = heard();

  grand.use_piano(PianoModel::grand_274);
  check_same(heard(), first);  // the piano there is plays on
  int built = keeper.asked;
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK(keeper.asked > built);
  CHECK(grand.piano()->spec().model == PianoModel::grand_274);
  CHECK(grand.piano()->spec().keys[kC2].key.unison == 3);
  const Stereo second = heard();
  CHECK(first_difference(second.l, first.l) < kPerformance);
  GrandPiano made_for_it(&GrandPiano::concert_piano);
  REQUIRE(made_for_it.prepare(kFs, 512) == Status::ok);
  check_same(render(made_for_it, score, silence(kPerformance)), second);

  built = keeper.asked;
  grand.use_piano(PianoModel::grand_274);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK(keeper.asked == built);  // kept
  grand.use_piano(PianoModel::grand_211);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK(keeper.asked > built);
  check_same(heard(), first);
}

// Claim: a piano prepared for the dampers that the project has (use_dampers) lets every string go by its own
// partials under them, and sounds as the piano described with those dampers; it is built anew only for
// another strength. Method: the strength that the piano was built for, how many descriptions were asked for,
// and the performance with dampers of 2.3 times the usual strength, bit for bit beside Piano::process() on a
// piano described so; the control, the usual dampers, sounds otherwise.
TEST_CASE("GrandPiano: built for the dampers it is to have", "[grand_piano][B31]") {
  const std::vector<Timed> score = performance();
  const Stereo usual = render(*small_grand(), score, silence(kPerformance));
  const auto strong = std::make_unique<PianoSpec>(few_keys(kFs));
  strong->damper_strength = 2.3;

  GrandPiano grand(&few_keys);
  g_described = 0;
  REQUIRE(grand.set_param(pp::damper_strength_scale, 2.3F));
  grand.use_dampers(2.3F);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK(grand.piano()->spec().own_partials_strength == 2.3);
  const Stereo got = render(grand, score, silence(kPerformance));
  check_same(got, Alone(*strong).play(score, kPerformance));
  CHECK(first_difference(got.l, usual.l) < kPerformance);

  REQUIRE(grand.set_param(pp::damper_strength_scale, 1.0F));
  grand.use_dampers(2.3F);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK(g_described == 1);  // the parameter alone builds nothing
  grand.use_dampers(1.0F);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK(g_described == 2);
  CHECK(grand.piano()->spec().own_partials_strength == 1.0);
  check_same(render(grand, score, silence(kPerformance)), usual);
}

// Claim: a host may prepare the instrument on a small thread of its own: 512 KB of stack, what macOS gives a
// thread unless more is asked for, hold the building of the whole piano, whose description alone is a value
// of 69 KB, and its tuning. Method: such a thread prepares it; a stack that ran over would end the test here.
// (It takes 205 KB in an optimized build with Apple's clang, 2026-12-25; a slow build's frames are larger, so
// it is left out.)
TEST_CASE("GrandPiano: a small thread can prepare it", "[grand_piano][B31]") {
  if (kSlow > 1.0) SKIP("a sanitizer or a debug build: its frames say nothing about a host's");
  bdsm::PianoTuning tuning;
  REQUIRE(bdsm::key_pitches(bdsm::ReferenceTuning{}, tuning.pitches) == Status::ok);
  GrandPiano grand;
  grand.use_tuning(&tuning);
  pthread_attr_t attributes;
  REQUIRE(pthread_attr_init(&attributes) == 0);
  REQUIRE(pthread_attr_setstacksize(&attributes, 512U * 1024U) == 0);
  pthread_t thread{};
  const int made = pthread_create(
      &thread, &attributes,
      [](void* instrument) -> void* {
        (void)static_cast<GrandPiano*>(instrument)->prepare(kFs, 512);
        return nullptr;
      },
      &grand);
  (void)pthread_attr_destroy(&attributes);
  REQUIRE(made == 0);
  REQUIRE(pthread_join(thread, nullptr) == 0);
  CHECK(grand.prepared());
}

// Claim: an instrument that could not be prepared is silent and harmless, before its first prepare() and
// after a refused one, and a good prepare() cures it. Method: a rate at which the piano's description is not
// one that can be built (the case's modes would lie above what the rate can hold), as well as none at all.
TEST_CASE("GrandPiano: silent until a prepare succeeds", "[grand_piano][B31]") {
  GrandPiano grand(&few_keys);
  const auto is_silent = [&grand] {
    std::array<float, 64> l{};
    std::array<float, 64> r{};
    l.fill(1.0F);
    r.fill(1.0F);
    const std::array<std::uint8_t, 3> on{0x90, 60, 100};
    (void)grand.push_midi(on.data(), 3, 0);
    grand.reset();
    grand.process(l.data(), r.data(), 64);
    return std::all_of(l.begin(), l.end(), [](float x) { return x == 0.0F; }) &&
           std::all_of(r.begin(), r.end(), [](float x) { return x == 0.0F; });
  };
  CHECK(grand.piano() == nullptr);
  CHECK(is_silent());
  CHECK(grand.prepare(1000.0, 64) == Status::invalid_argument);
  CHECK_FALSE(grand.prepared());
  CHECK(is_silent());
  REQUIRE(grand.prepare(kFs, 64) == Status::ok);
  CHECK(peak(render(grand, {note_on(0, 60, 100)}, silence(2000))) > 0.01F);
  CHECK(grand.prepare(1000.0, 64) == Status::invalid_argument);  // the piano it had is gone
  CHECK(is_silent());
}

namespace {

/// A piano of one treble key that takes -40 dB of full scale for silence already, so that it falls asleep
/// within a few seconds.
PianoSpec drowsy(double fs) noexcept {
  PianoSpec spec = bdsm::default_piano_spec(fs);
  for (int k = 0; k < PianoSpec::kKeys; ++k) spec.keys[k].present = PianoSpec::kLowestNote + k == 84;
  spec.sleep_bound_dbfs = -40.0;
  return spec;
}
/// The same piano, which never sleeps.
PianoSpec sleepless(double fs) noexcept {
  PianoSpec spec = drowsy(fs);
  spec.sleep = false;
  return spec;
}

}  // namespace

// Claim: when the piano falls asleep does not depend on the levels of the moment, and what it leaves out by
// sleeping stays below its bound even at the largest levels a host can set. Method: a short note at the
// smallest levels and at the largest, and the sample (to a block of 480) at which each sleeps; then, at the
// largest, a second of what the same piano plays from there on when it may not sleep. The bound is -40 dB
// here and the rate 22.05 kHz, for speed: nothing in the rule depends on either.
TEST_CASE("GrandPiano: it sleeps by the largest levels", "[grand_piano]") {
  constexpr double kRate = 22050.0;
  constexpr int kBlock = 480;
  constexpr int kMostBlocks = 1000;
  std::array<float, kBlock> l{};
  std::array<float, kBlock> r{};
  // Plays the note at levels of `db` until the piano sleeps, or for `blocks` blocks if that is given.
  const auto play_on = [&](GrandPiano& grand, float db, int blocks) {
    REQUIRE(grand.prepare(kRate, kBlock) == Status::ok);
    const std::vector<Timed> score{set(0, pp::output_gain_db, db), set(0, pp::high_band_level_db, db),
                                   set(0, pp::case_noise_level_db, db), note_on(0, 84, 30),
                                   note_off(1100, 84)};
    std::size_t e = 0;
    int b = 0;
    for (; b < kMostBlocks && (blocks > 0 ? b < blocks : !grand.piano()->asleep()); ++b) {
      bdsmtest::engine::push_block(grand, score, e, static_cast<std::uint64_t>(b) * kBlock, kBlock);
      grand.process(l.data(), r.data(), kBlock);
    }
    return b;
  };
  GrandPiano grand(&drowsy);
  const int quiet = play_on(grand, -60.0F, 0);
  const int loud = play_on(grand, 12.0F, 0);
  INFO("asleep after " << loud * kBlock / kRate << " s");
  const auto most_db = [&](int index) {  // the largest value a host can give a level, from the table
    return static_cast<double>(grand.params()[static_cast<std::size_t>(index)].max);
  };
  const PianoSpec& spec = grand.piano()->spec();
  CHECK(spec.output_gain == std::pow(10.0, most_db(pp::output_gain_db) / 20.0));
  CHECK(spec.case_gain == std::pow(10.0, most_db(pp::case_noise_level_db) / 20.0));
  CHECK(spec.sleep_bound_dbfs == -40.0 - most_db(pp::high_band_level_db));
  CHECK(quiet == loud);
  CHECK((loud > 1 && loud < kMostBlocks));

  GrandPiano awake(&sleepless);
  REQUIRE(play_on(awake, 12.0F, loud) == loud);
  float loudest = 0.0F;
  for (int b = 0; b < 46; ++b) {  // a second of what the other one no longer plays
    awake.process(l.data(), r.data(), kBlock);
    for (const float x : l) loudest = std::max(loudest, std::fabs(x));
    for (const float x : r) loudest = std::max(loudest, std::fabs(x));
  }
  INFO("the loudest sample it left out: " << 20.0 * std::log10(static_cast<double>(loudest)) << " dB");
  CHECK(loudest < 0.01F);  // -40 dB
  CHECK(loudest > 0.0F);   // there was something
}

// Claim: the facade passes on what its piano says of a key's partials, and says that there is nothing while
// it has no piano and while the piano sleeps. Method: asked before a prepare, before the first note and after
// one, beside the piano itself.
TEST_CASE("GrandPiano: what each partial holds", "[grand_piano]") {
  constexpr int kC4 = 60 - PianoSpec::kLowestNote;
  std::array<double, 96> said{}, own{};
  const auto nothing = [&said](const GrandPiano& grand) {
    said.fill(1.0);
    return grand.partial_energies(kC4, said) == 0 &&
           std::all_of(said.begin(), said.end(), [](double e) { return e == 0.0; });
  };
  CHECK(nothing(GrandPiano(&few_keys)));
  const auto grand = small_grand();
  (void)render(*grand, {}, silence(static_cast<std::uint64_t>(kFs)));
  REQUIRE(grand->piano()->asleep());
  CHECK(nothing(*grand));
  (void)render(*grand, {note_on(0, 60, 90)}, silence(1000));
  const int partials = grand->partial_energies(kC4, said);
  CHECK(partials >= bdsm::string_mode_count(grand->piano()->spec().keys[kC4].key.strings[0], kFs));
  CHECK(partials == grand->piano()->partial_energies(kC4, own));
  CHECK((said == own && said[0] > 0.0));
}

// ===========================================================================================================
// Threads
// ===========================================================================================================

namespace {

/// Starts `workers` workers on either pool (as test_engine_jobs.cpp does).
bool start(RtPool& pool, int workers) {
  bool realtime = false;
  return bdsmtest::rt_pool::start_workers(pool, workers, realtime);
}
bool start(OfflinePool& pool, int workers) {
  return pool.start(bdsm::pools::WorkerSetup{}, workers) == Status::ok && pool.ready_workers() == workers;
}

/// A prepare for `pool`, and the piano's jobs bound to it.
template <class Pool>
void prepare_on(GrandPiano& grand, Pool& pool) {
  REQUIRE(grand.prepare(kFs, 512, &pool) == Status::ok);
  REQUIRE(grand.bind_executor<typename Pool::Wait>(pool) == Status::ok);
}

/// The moving performance on a pool of `p` participants against `ref`, in blocks of 1 to 700 samples with a
/// new choice of participants before each; again until the workers have played a part of it, for up to 10 s
/// (five times that in a slow build).
template <class Pool>
void same_bits(Pool& pool, int p, const Stereo& side, const Stereo& ref) {
  INFO("P = " << p);
  GrandPiano grand(&few_keys);
  bdsmtest::Watchdog wd = guard("the piano on a pool against itself alone", pool);
  const TimeBound on(5.0 * kBoundS * kSlow);
  std::mt19937 rng(static_cast<std::uint32_t>(90 + p));
  std::uint64_t by_workers = 0;
  do {
    prepare_on(grand, pool);
    const std::uint64_t jobs = pool.published();
    const Stereo got = play(
        grand, moving_performance(), side, [&rng] { return 1 + static_cast<int>(rng() % 700); },
        [&](int /*n*/) {
          grand.set_participants(1 + static_cast<int>(rng() % static_cast<unsigned>(p)),
                                 rng() % 4 == 0 ? Engine::Count::at_most : Engine::Count::exactly);
        },
        [&](int /*n*/) {
          for (std::size_t w = 1; w < static_cast<std::size_t>(p); ++w)
            by_workers += pool.last_block().units[w];
          wd.tick();
        });
    check_same(got, ref);
    REQUIRE(grand.refused_blocks() == 0);
    REQUIRE(grand.piano()->last_job_status() == Status::ok);
    REQUIRE(pool.published() - jobs >= kPerformance / 32);  // every stretch of samples was a job
  } while (p > 1 && by_workers == 0 && on.left());
  if (p > 1) CHECK(by_workers > 0);
}

}  // namespace

// Claim: on a pool's threads the instrument gives the samples it gives alone, whatever the blocks and the
// number of threads, which may change with every block. Method: same_bits on the real-time pool with up to
// four participants and on the offline pool with up to three, against the serial render.
TEST_CASE("GrandPiano: the same samples on a pool's threads", "[grand_piano][identity][tsan]") {
  const Stereo side = sidechain(kPerformance);
  const Stereo ref = render(*small_grand(), moving_performance(), side);
  const int top = rt_participants(4);
  for (int p = 1; p <= top; p += p < 2 ? 1 : 2) {
    RtPool pool(p, rt_timing());
    REQUIRE(start(pool, p - 1));
    same_bits(pool, p, side, ref);
  }
  OfflinePool pool(3);
  REQUIRE(start(pool, 2));
  same_bits(pool, 3, side, ref);
}

// Claim: a piano at rest gets one participant, so nobody is woken for it, and all that the front end allows
// from the block on that brings it a note. Method: half a second without a note, after which it sleeps; then
// 20 blocks of silence whose participants and wakes are read from the pool; then a note.
TEST_CASE("GrandPiano: asleep it wakes nobody", "[grand_piano][tsan]") {
  const int p = rt_participants(2);
  if (p < 2) SKIP("one core: no worker can run beside the caller");
  RtPool pool(p, rt_timing());
  REQUIRE(start(pool, p - 1));
  GrandPiano grand(&few_keys);
  prepare_on(grand, pool);
  bdsmtest::Watchdog wd = guard("a sleeping piano", pool);
  std::array<float, 480> l{};
  std::array<float, 480> r{};
  for (int b = 0; b < 50 && !grand.piano()->asleep(); ++b) {
    grand.process(l.data(), r.data(), 480);
    wd.tick();
  }
  REQUIRE(grand.piano()->asleep());
  const std::uint64_t jobs = pool.published();
  for (int b = 0; b < 20; ++b) {
    grand.process(l.data(), r.data(), 480);
    CHECK(pool.last_block().participants == 1);
    CHECK(pool.last_block().wakes == 0);
    wd.tick();
  }
  CHECK(pool.published() == jobs);  // a sleeping piano has no jobs at all
  const std::array<std::uint8_t, 3> on{0x90, 60, 100};
  REQUIRE(grand.push_midi(on.data(), 3, 100));
  grand.process(l.data(), r.data(), 480);
  CHECK(pool.last_block().participants == p);
  CHECK(pool.published() > jobs);
  CHECK(grand.refused_blocks() == 0);
}

// Claim: the instrument outlives the pools it is given in turn, if a prepare() without each comes before that
// pool goes, and keeps its piano over them while that has room for their threads. Method: two participants,
// then one, then none, then three (a piano with room for two is built anew), each pool destroyed after the
// next prepare; the serial render's bits each time.
TEST_CASE("GrandPiano: one instrument on pools that come and go", "[grand_piano][lifecycle][tsan]") {
  const Stereo side = sidechain(kPerformance);
  const Stereo ref = render(*small_grand(), moving_performance(), side);
  const auto played = [&](GrandPiano& grand) { check_same(render(grand, moving_performance(), side), ref); };
  GrandPiano grand(&few_keys);
  g_described = 0;
  auto two = std::make_unique<OfflinePool>(2);
  REQUIRE(start(*two, 1));
  prepare_on(grand, *two);
  played(grand);
  auto one = std::make_unique<OfflinePool>(1);
  REQUIRE(start(*one, 0));
  prepare_on(grand, *one);
  two.reset();
  played(grand);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  one.reset();
  played(grand);
  CHECK(g_described == 1);
  auto three = std::make_unique<OfflinePool>(3);
  REQUIRE(start(*three, 2));
  prepare_on(grand, *three);
  CHECK(g_described == 2);
  played(grand);
  // Who may bind: the executor of the last prepare(), and nobody without one.
  OfflinePool stranger(1);
  CHECK(grand.bind_executor<OfflinePool::Wait>(stranger) == Status::invalid_argument);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK(grand.bind_executor<OfflinePool::Wait>(*three) == Status::not_ready);
  played(grand);
}

// ===========================================================================================================
// Memory
// ===========================================================================================================

// Claim: nothing the audio thread calls allocates: blocks of every kind with messages in them and parameters
// that move, a panic, a reset, falling asleep and waking. Method: T5's hook on operator new, over 200 blocks.
TEST_CASE("T5 GrandPiano: no allocation on the audio thread", "[grand_piano][rt][T5]") {
  const auto grand = small_grand();
  std::array<float, 256> l{};
  std::array<float, 256> r{};
  const std::array<std::uint8_t, 3> pedal{0xB0, 64, 127};
  const std::array<std::uint8_t, 3> panic{0xB0, 120, 0};
  float loudest = 0.0F;
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  for (int b = 0; b < 200; ++b) {
    const int n = b % 7 == 3 ? 0 : 256;
    const std::array<std::uint8_t, 3> on{
        0x90, static_cast<std::uint8_t>(kNotes[static_cast<std::size_t>(b) % kNotes.size()]),
        static_cast<std::uint8_t>(b % 3 == 2 ? 0 : 80)};
    (void)grand->push_midi(on.data(), 3, (b * 37) % 256);
    if (b % 20 == 5) (void)grand->push_midi(pedal.data(), 3, 11);
    if (b % 50 == 49) (void)grand->push_midi(panic.data(), 3, 100);
    (void)grand->set_param(pp::output_gain_db, static_cast<float>(-(b % 12)), b % 256);
    (void)grand->set_param(pp::high_band_level_db, static_cast<float>(-(b % 5)), 3);
    (void)grand->set_param(pp::sidechain_monitor, static_cast<float>(b % 2));
    const Setting& turn = kTurned[static_cast<std::size_t>(b) % kTurned.size()];
    (void)grand->set_param(turn.index, turn.value * (1.0F - 0.1F * static_cast<float>(b % 3)), 60);
    grand->process(l.data(), r.data(), l.data(), r.data(), n);  // the sidechain in place
    for (int i = 0; i < n; ++i) loudest = std::max(loudest, std::fabs(l[static_cast<std::size_t>(i)]));
    if (b == 120) grand->reset();
  }
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
  CHECK(loudest > 0.01F);
}
