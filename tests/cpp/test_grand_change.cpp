// -- Tests / GrandPiano: its tuning, and another tuning while it plays --------------------------------------
// OBJECT:    a piano that is tuned before it is built (GrandPiano::use_tuning), and one that is made beside
//            the one that plays and takes its place (order, make, ask_for, change; change_over.hpp): what is
//            heard before, in and after the change, what becomes of the player's notes, pedals and parameters
//            meanwhile, what a reset or a prepare does to a change under way, what is refused, two real
//            threads at it, and the memory: that none is asked for on the audio thread, and that the piano
//            which plays has all of its own in a keeper's hands (keep_memory).
// INVARIANT: the pianos these cases compare with are never changed: one that is alone (tuned here, by
//            tune_piano), or an instrument that was prepared with the tuning; every wait for a thread is
//            bounded.
// ENFORCED:  test (these cases); the one with threads in the tsan label, RUN_SERIAL, with a TIMEOUT
//            (tests/cpp/CMakeLists.txt).
// SEE:       grand_piano.hpp ("Another piano while it plays"); change_over.hpp (the fade, and what waits);
//            grand_change_fixture.hpp (a change between two blocks); test_piano_tuning.cpp (whether a tuning
//            is right); test_grand_microphones.cpp (a change on the live board, with its microphones and two
//            groups of threads).
//
// What can go wrong when a piano is replaced while it plays:
// - a click: the old sound is cut off, or the fade has a corner, or something of the new piano's first sample
//   is the old one's;
// - the new piano is not the one that a prepare would have built: a gain, the touch, a pedal, its clock. It
//   would then sound otherwise until the next prepare, and nobody would know why;
// - a note is lost or struck twice, or a key or a pedal hangs for ever;
// - one thread touches what the other one has: the audio thread in a piano that is being freed, or the other
//   one in a piano whose jobs still run;
// - the new piano is played before a block of the executors is open for it, and does all its work alone;
// - its memory is in nobody's hands, or the old one's is freed while somebody still has it.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_tuning.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/curves.hpp"
#include "bdsm/engine/change_over.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/rt/arena.hpp"

#include "block_pool_fixture.hpp"
#include "engine_fixture.hpp"
#include "grand_change_fixture.hpp"
#include "memory_keeper_fixture.hpp"
#include "realtime_pool_fixture.hpp"
#include "rt_probe.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::PianoSpec;
using bdsm::PianoTuning;
using bdsm::sample_t;
using bdsm::Status;
using bdsm::engine::ChangeOver;
using bdsm::engine::GrandPiano;
using bdsm::pools::OfflinePool;
using bdsmtest::block_pool::guard;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::TimeBound;
using bdsmtest::engine::cc;
using bdsmtest::engine::first_difference;
using bdsmtest::engine::kFs;
using bdsmtest::engine::note_off;
using bdsmtest::engine::note_on;
using bdsmtest::engine::play;
using bdsmtest::engine::set;
using bdsmtest::engine::sidechain;
using bdsmtest::engine::sort_score;
using bdsmtest::engine::Stereo;
using bdsmtest::engine::Timed;
using bdsmtest::grand_change::clock_of;
using bdsmtest::grand_change::first_at;
using bdsmtest::grand_change::heard_by_the_new;
using bdsmtest::grand_change::kFade;
using bdsmtest::grand_change::meantone;
using bdsmtest::grand_change::part;
using bdsmtest::grand_change::play_change;
using bdsmtest::grand_change::Played;
using bdsmtest::rt_pool::kBoundS;
using bdsmtest::rt_pool::rt_participants;
using bdsmtest::rt_pool::rt_timing;
using bdsmtest::rt_pool::RtPool;

namespace pp = bdsm::engine::piano::param;

// ===========================================================================================================
// The small piano, and how it is played
// ===========================================================================================================

/// Its keys: two strings, three (at the host rate and in sub-steps), and one key without a damper.
constexpr std::array<int, 5> kNotes{36, 48, 60, 72, 100};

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

/// The small piano behind the facade, prepared in a tuning (null: the tables').
std::unique_ptr<GrandPiano> grand_in(const PianoTuning* tuning) {
  auto grand = std::make_unique<GrandPiano>(&few_keys);
  grand->use_tuning(tuning);
  REQUIRE(grand->prepare(kFs, 512) == Status::ok);
  return grand;
}

/// Two channels of silence.
Stereo silence(std::uint64_t total) { return {std::vector<float>(total), std::vector<float>(total)}; }

/// `score` through a prepared instrument in blocks of 512 samples.
Stereo render(GrandPiano& grand, const std::vector<Timed>& score, const Stereo& side) {
  const auto nothing = [](int /*n*/) {};
  return play(grand, score, side, [] { return 512; }, nothing, nothing);
}

/// The same samples, bit for bit, on both channels.
void check_same(const Stereo& a, const Stereo& b) {
  CHECK(first_difference(a.l, b.l) == b.l.size());
  CHECK(first_difference(a.r, b.r) == b.r.size());
}
/// The largest sample of either channel.
float peak(const Stereo& x) {
  float m = 0.0F;
  for (const std::vector<float>* channel : {&x.l, &x.r})
    for (const float v : *channel) m = std::max(m, std::fabs(v));
  return m;
}

/// A score around a change that is asked for at sample 1,000: a chord under all three pedals before it;
/// notes, releases, a pedal and parameters that move while it is under way, the first of them on the very
/// tick at which the fade begins (1,024); and notes after it. It says where each of its parameters begins, so
/// that an instrument may play it a second time.
std::vector<Timed> around_a_change() {
  std::vector<Timed> s{
      set(0, pp::output_gain_db, -3.0F), set(0, pp::sidechain_monitor, 1.0F),
      set(0, pp::una_corda_felt_scale, 0.4F), set(0, pp::damper_strength_scale, 1.7F),
      set(0, pp::touch_gamma, 1.0F), set(0, pp::damper_ramp_max_s, 0.1F), set(0, pp::half_pedal_bite, 0.5F),
      note_on(0, 36, 90), note_on(5, 60, 80), cc(100, 64, 127), note_off(180, 60), cc(200, 67, 127),
      note_on(300, 72, 70), cc(350, 66, 100), set(700, pp::touch_gamma, 1.3F),
      // The change begins.
      note_on(1024, 48, 85), set(1030, pp::damper_ramp_max_s, 0.05F), note_off(1100, 72),
      note_on(1500, 60, 75), set(1501, pp::touch_gamma, 0.8F), note_off(1900, 60), note_on(2000, 100, 90),
      cc(2400, 67, 0), note_on(2464, 72, 60), set(2470, pp::half_pedal_bite, 0.4F), note_on(2471, 72, 65),
      // It is over: at 3,072 with the longest blocks.
      note_on(3500, 60, 90), cc(3800, 64, 0), note_off(4000, 36), note_off(4100, 48), note_on(4500, 36, 60)};
  sort_score(s);
  return s;
}
constexpr std::uint64_t kAskAt = 1000;  ///< when it is asked for
constexpr std::uint64_t kTotal = 7000;  ///< how long it is [samples]

/// Checks a render with a change in it against instruments that were never changed: `was`, in which only the
/// old piano played what it has heard; the new piano's own, `is`, from the change on, in the tuning `to`; and
/// a piano that nobody plays, for what is left in the silence, which is the sidechain.
void check_change(const Played& p, const std::vector<Timed>& score, const Stereo& side,
                  const PianoTuning* from, const PianoTuning* to) {
  INFO("asked at " << p.asked << ", silent from " << p.silent << ", taken up at " << p.taken);
  const std::size_t waiting = first_at(score, p.asked);
  const std::vector<Timed> heard(score.begin(), score.begin() + static_cast<std::ptrdiff_t>(waiting));
  const Stereo was = render(*grand_in(from), heard, side);
  std::vector<Timed> only_set = heard;
  std::erase_if(only_set, [](const Timed& e) { return e.param < 0; });
  const Stereo idle = render(*grand_in(from), only_set, side);

  check_same(part(p.out, 0, p.fades), part(was, 0, p.fades));
  double worst = 0.0;  // of the tolerance: the last bit of three floats, and 1e-9
  for (std::uint64_t i = p.fades; i < p.silent; ++i) {
    const double w =
        1.0 - bdsm::smoothstep(static_cast<double>(i - p.fades + 1) / static_cast<double>(kFade));
    for (const auto channel : {&Stereo::l, &Stereo::r}) {
      const double full = static_cast<double>((was.*channel)[i]),
                   left = static_cast<double>((idle.*channel)[i]);
      const double want = left + w * (full - left);
      const double allowed = 1.2e-7 * (std::fabs(full) + std::fabs(left)) + 1.0e-9;
      worst = std::max(worst, std::fabs(static_cast<double>((p.out.*channel)[i]) - want) / allowed);
    }
  }
  INFO("the fade's worst sample, of what is allowed: " << worst);
  CHECK(worst <= 1.0);
  check_same(part(p.out, p.silent, p.taken), part(idle, p.silent, p.taken));

  const std::uint64_t total = p.out.l.size();
  const Stereo is =
      render(*grand_in(to), heard_by_the_new(score, waiting, p.taken), part(side, p.taken, total));
  check_same(part(p.out, p.taken, total), is);
  CHECK(peak(is) > 0.01F);  // it played
}

}  // namespace

// ===========================================================================================================
// Tuned before it is built
// ===========================================================================================================

// Claim: a tuning that is given before a prepare() is the piano's from its first sample on: it plays the bits
// of a piano whose description was tuned. The piano is kept while the tuning stays what it is, built anew for
// another one, and without one it is the piano that it was. A tuning that the strings cannot have makes the
// prepare() refuse, and a good one cures it. Method: the descriptions asked for are counted, and the score
// compared with a piano alone that tune_piano() has tuned here.
TEST_CASE("GrandPiano: tuned as it is told to be", "[grand_piano][tuning]") {
  std::vector<Timed> score = around_a_change();
  std::erase_if(score, [](const Timed& e) { return e.param >= 0; });
  const PianoTuning low = meantone(415.0);
  const Stereo plain = render(*grand_in(nullptr), score, silence(kTotal));

  auto spec = std::make_unique<PianoSpec>(few_keys(kFs));
  bdsm::TunedPiano tuned;
  REQUIRE(tune_piano(*spec, low, tuned) == Status::ok);
  bdsm::HeapArena memory(bdsm::Piano<sample_t>::required_bytes(*spec));
  const auto alone = std::make_unique<bdsm::Piano<sample_t>>();
  REQUIRE(alone->init(memory, *spec) == Status::ok);
  std::vector<bdsm::TimedMidi> events;
  for (const Timed& t : score) {
    bdsm::TimedMidi m;
    m.offset = static_cast<std::int32_t>(t.t), m.size = 3;
    std::copy(t.b.begin(), t.b.end(), m.bytes);
    events.push_back(m);
  }
  Stereo want = silence(kTotal);
  alone->process(events.data(), static_cast<int>(events.size()), want.l.data(), want.r.data(), kTotal);

  GrandPiano grand(&few_keys);
  CHECK_FALSE(grand.has_tuning(nullptr));  // there is no piano
  g_described = 0;
  grand.use_tuning(&low);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK((grand.has_tuning(&low) && !grand.has_tuning(nullptr)));
  check_same(render(grand, score, silence(kTotal)), want);
  CHECK(first_difference(want.l, plain.l) < kTotal);
  const PianoTuning again = meantone(415.0);
  grand.use_tuning(&again);
  REQUIRE(grand.prepare(kFs, 64) == Status::ok);
  CHECK(g_described == 1);  // the same tuning, wherever it lies
  check_same(render(grand, score, silence(kTotal)), want);

  PianoTuning other = low;
  other.key_cents[48 - PianoSpec::kLowestNote] = 1.0;  // one cent on one key
  grand.use_tuning(&other);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK(g_described == 2);
  CHECK((grand.has_tuning(&other) && !grand.has_tuning(&low)));
  grand.use_tuning(nullptr);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK((g_described == 3 && grand.has_tuning(nullptr)));
  check_same(render(grand, score, silence(kTotal)), plain);

  PianoTuning far = low;
  for (double& hz : far.pitches.hz) hz *= 1.5;  // a fifth higher: not with these strings
  grand.use_tuning(&far);
  CHECK(grand.prepare(kFs, 512) == Status::invalid_argument);
  CHECK((!grand.prepared() && !grand.has_tuning(&far)));
  grand.use_tuning(&low);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  check_same(render(grand, score, silence(kTotal)), want);
}

// Claim: the engine can build the piano in every tuning that tune_piano() accepts, also where a scale pulls
// the strings as far as they go: the keys whose strings cannot be built at such pitches are left out, and the
// others play. Method: the whole piano in many equal steps to the octave, by which A0 goes up by three
// octaves and more, and a key in the middle that is struck.
TEST_CASE("GrandPiano: a scale that pulls the strings far", "[grand_piano][tuning]") {
  for (const auto& [steps, fs] : {std::pair(53, 44100.0), {72, 48000.0}}) {
    INFO(steps << " steps to the octave at " << fs << " Hz");
    PianoTuning tuning;
    for (int note = 0; note < bdsm::KeyPitches::kKeys; ++note)
      tuning.pitches.hz[note] = 440.0 * std::exp2((note - 69.0) / steps);
    tuning.pitches.fixed_hz = 440.0;
    tuning.stretch = 0.0, tuning.keep_strings = true;
    GrandPiano grand;
    grand.use_tuning(&tuning);
    REQUIRE(grand.prepare(fs, 512) == Status::ok);
    const Stereo is = render(grand, {note_on(0, 60, 100)}, silence(4096));
    CHECK(peak(is) > 0.001F);
  }
}

// ===========================================================================================================
// Another tuning while it plays
// ===========================================================================================================

// Claim: up to the control tick at which the change begins every sample is the old piano's; from there it
// fades in 30 ms, as the overview of change_over.hpp has it; then there is only the sidechain; and from the
// first tick of the block after the change on every sample is that of an instrument prepared with the new
// tuning, to which the pedals, the parameters as they stand by then, and every message since the change began
// were given at its first sample. So no note is lost, and none is struck twice. This holds whatever the
// blocks, for a change from and to the tables' own tuning too, and again after a change. Method: bit for bit
// against instruments that were never changed; in the fade, whose terms are rounded in another order, to the
// last bit of the floats.
TEST_CASE("GrandPiano, a change: before, in and after it", "[grand_piano][change]") {
  const std::vector<Timed> score = around_a_change();
  const Stereo side = sidechain(kTotal);
  const PianoTuning low = meantone(415.0), high = meantone(444.0);
  for (const int block : {7, 32, 100, 1024}) {
    INFO("blocks of " << block);
    const auto grand = grand_in(nullptr);
    const Played p = play_change(*grand, score, side, &low, kAskAt, [block] { return block; });
    CHECK(grand->has_tuning(&low));
    CHECK((p.fades == 1024 && p.taken >= p.silent && p.taken <= p.silent + 32 + 2 * 1024));
    check_change(p, score, side, nullptr, &low);
  }
  std::mt19937 rng(17);
  const auto by_chance = [&rng] { return static_cast<int>(rng() % 300); };
  const auto grand = grand_in(&low);
  const PianoTuning* from = &low;
  for (const PianoTuning* const to : {&high, static_cast<const PianoTuning*>(nullptr), &low}) {
    const Played p = play_change(*grand, score, side, to, kAskAt, by_chance);
    CHECK(grand->has_tuning(to));
    check_change(p, score, side, from, to);
    from = to;
    grand->reset();
  }
  // A prepare() after a change is for the tuning that plays.
  g_described = 0;
  REQUIRE(grand->prepare(kFs, 512) == Status::ok);
  CHECK((g_described == 0 && grand->has_tuning(&low)));
}

// Claim: a level goes on through a change, on what there is to hear. Method: no notes, a sidechain, and the
// output's gain and the monitor moved in the fade and in the silence: the samples of a piano without a
// change.
TEST_CASE("GrandPiano, a change: the levels go on", "[grand_piano][change]") {
  const std::vector<Timed> score{set(0, pp::sidechain_monitor, 1.0F), set(1400, pp::output_gain_db, -9.0F),
                                 set(2470, pp::output_gain_db, 2.0F), set(2480, pp::sidechain_monitor, 0.0F),
                                 set(2900, pp::sidechain_monitor, 1.0F)};
  const Stereo side = sidechain(kTotal);
  const PianoTuning low = meantone(415.0);
  const auto grand = grand_in(nullptr);
  const Played p = play_change(*grand, score, side, &low, kAskAt, [] { return 100; });
  CHECK((p.fades < 1400 && p.silent < 2470 && p.taken > 2480));
  check_same(p.out, render(*grand_in(nullptr), score, side));
  CHECK(peak(p.out) > 0.05F);
}

namespace {

/// A piano of one treble key that takes -40 dB of full scale for silence, so that it soon falls asleep.
PianoSpec drowsy(double fs) noexcept {
  PianoSpec spec = bdsm::default_piano_spec(fs);
  for (int k = 0; k < PianoSpec::kKeys; ++k) spec.keys[k].present = PianoSpec::kLowestNote + k == 84;
  spec.sleep_bound_dbfs = -40.0;
  return spec;
}

}  // namespace

// Claim: a piano that sleeps has nothing to fade, so the audio thread leaves it at its next tick. Method: one
// block of 32 samples after the piano has fallen asleep.
TEST_CASE("GrandPiano, a change: asleep it goes at once", "[grand_piano][change]") {
  GrandPiano grand(&drowsy);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  std::array<float, 480> l{}, r{};
  int blocks = 0;
  for (; blocks < 3000 && !grand.piano()->asleep(); ++blocks) grand.process(l.data(), r.data(), 480);
  REQUIRE(grand.piano()->asleep());
  const PianoTuning low = meantone(415.0);
  GrandPiano::Made made;
  REQUIRE(GrandPiano::make(grand.order(&low), made) == Status::ok);
  CHECK(made.simple->in_blocks());  // that work is not left to the audio thread's first block with it
  REQUIRE(grand.ask_for(made) == Status::ok);
  CHECK_FALSE(grand.has_left());
  grand.process(l.data(), r.data(), 32);
  CHECK(grand.has_left());
  REQUIRE(grand.change(made) == Status::ok);
  CHECK((made.ready() && !grand.has_left()));  // the old one, to be dropped
  grand.process(l.data(), r.data(), 32);
  CHECK((clock_of(grand) == 32 && grand.has_tuning(&low)));
}

// Claim: if more messages come than can wait, no key and no pedal stays down for it. Method: a pedal and a
// key that are pressed as the first of the waiting messages, 600 strikes and releases of another one, and the
// two releases at the very end, behind all that there is room for; the control, without the 600, has both
// releases, and with them left out both stay down.
TEST_CASE("GrandPiano, a change: more messages than can wait", "[grand_piano][change]") {
  const PianoTuning low = meantone(415.0);
  // The keys and pedals that are down in the end, with so many messages in the middle, and with the releases
  // or without them.
  const auto down = [&](int in_between, bool released) {
    const auto grand = grand_in(nullptr);
    std::vector<Timed> score{cc(1100, 64, 127), note_on(1100, 48, 60)};
    for (int i = 0; i < in_between; ++i)
      score.push_back(i % 2 == 0 ? note_on(1200 + static_cast<std::uint64_t>(i), 72, 5)
                                 : note_off(1200 + static_cast<std::uint64_t>(i), 72));
    if (released) score.push_back(note_off(2000, 48)), score.push_back(cc(2000, 64, 0));
    (void)play_change(*grand, score, silence(kTotal), &low, kAskAt, [] { return 256; });
    const bdsm::ControlLayer& control = grand->piano()->control();
    return std::pair{control.key_down(48), control.pedal_value(0) > 0};
  };
  CHECK(down(100, true) == std::pair{false, false});
  CHECK(down(100, false) == std::pair{true, true});
  static_assert(ChangeOver::kMostMessages < 600);
  CHECK(down(600, true) == std::pair{false, false});
}

// Claim: a reset() silences the instrument at every stage of a change, and the change goes on: what is played
// after it sounds in the new tuning, with the pedals up, and nothing of what waited before the reset is
// heard. A prepare() ends the change: the piano that was asked for before is not there, the one that it finds
// plays, or the one that use_tuning() asked for, and another change can be made. Method: at each stage (asked
// for, in the middle of the fade, without a piano, with a new one that is not taken up yet) either of them,
// then a score, against an instrument that was never changed.
TEST_CASE("GrandPiano, a change: a reset or a prepare in the middle", "[grand_piano][change]") {
  const PianoTuning low = meantone(415.0);
  const std::vector<Timed> score{note_on(3200, 60, 90), note_on(3300, 36, 70), note_off(4000, 60)};
  const Stereo in_low = render(*grand_in(&low), score, silence(kTotal));
  const Stereo in_plain = render(*grand_in(nullptr), score, silence(kTotal));
  enum class Stage : std::uint8_t { asked, fading, gone, back };
  for (const Stage stage : {Stage::asked, Stage::fading, Stage::gone, Stage::back})
    for (const bool prepared : {false, true}) {
      INFO("stage " << static_cast<int>(stage) << (prepared ? ", a prepare" : ", a reset"));
      const auto grand = grand_in(nullptr);
      std::array<float, 480> l{}, r{};
      const auto push = [&](std::array<std::uint8_t, 3> m) { REQUIRE(grand->push_midi(m.data(), 3, 0)); };
      push({0xB0, 64, 127}), push({0x90, 48, 100});
      grand->process(l.data(), r.data(), 480);
      GrandPiano::Made made;
      REQUIRE(GrandPiano::make(grand->order(&low), made) == Status::ok);
      REQUIRE(grand->ask_for(made) == Status::ok);
      if (stage >= Stage::fading) grand->process(l.data(), r.data(), 480);
      push({0x90, 72, 100});  // it waits, and nobody will hear it
      if (stage >= Stage::gone) {
        for (int b = 0; b < 3; ++b) grand->process(l.data(), r.data(), 480);
        REQUIRE(grand->has_left());
      }
      if (stage >= Stage::back) REQUIRE(grand->change(made) == Status::ok);
      if (prepared) {
        REQUIRE(grand->prepare(kFs, 512) == Status::ok);
        CHECK_FALSE(grand->has_left());
        CHECK(grand->change(made) == Status::not_ready);
        const bool changed = stage == Stage::back;
        check_same(render(*grand, score, silence(kTotal)), changed ? in_low : in_plain);
        if (changed) continue;
        grand->reset();
        const Played p = play_change(*grand, score, silence(kTotal), &low, 0, [] { return 480; });
        CHECK(p.taken < 3200);
        check_same(part(p.out, 3200, kTotal), part(in_low, 3200, kTotal));
      } else {
        grand->reset();
        const Stereo nothing = silence(kTotal);
        const Stereo out = play(
            *grand, score, nothing, [] { return 480; }, [](int /*n*/) {},
            [&](int /*n*/) {
              if (grand->has_left()) REQUIRE(grand->change(made) == Status::ok);
            });
        CHECK(grand->has_tuning(&low));
        check_same(out, in_low);
      }
    }
}

// Claim: what cannot be is refused and changes nothing: a change of a piano that there is not, one that is
// not asked for or not yet left, a second one at the same time, a piano that could not be made, and one that
// was made for another rate, for a board that is no longer there, for other dampers or for other threads.
TEST_CASE("GrandPiano, a change: refusals", "[grand_piano][change]") {
  const PianoTuning low = meantone(415.0);
  PianoTuning far = low;
  for (double& hz : far.pitches.hz) hz *= 1.5;
  GrandPiano::Made made, second;
  GrandPiano unprepared(&few_keys);
  CHECK(GrandPiano::make(unprepared.order(&low), made) == Status::invalid_argument);  // for no rate at all
  CHECK_FALSE(made.ready());
  CHECK(unprepared.ask_for(made) == Status::not_ready);
  CHECK(unprepared.change_now(made) == Status::not_ready);

  const auto grand = grand_in(nullptr);
  CHECK(grand->ask_for(made) == Status::invalid_argument);  // there is none in it
  CHECK(grand->change_now(made) == Status::invalid_argument);
  CHECK(GrandPiano::make(grand->order(&far), made) == Status::invalid_argument);
  CHECK_FALSE(made.ready());
  REQUIRE(GrandPiano::make(grand->order(&low), made) == Status::ok);
  CHECK(grand->change(made) == Status::not_ready);  // nobody asked
  CHECK(made.ready());
  CHECK_FALSE(grand->is_asked());

  GrandPiano::Order order = grand->order(&low);
  const auto refuses = [&] {
    REQUIRE(GrandPiano::make(order, second) == Status::ok);
    const bool refused = grand->ask_for(second) == Status::invalid_argument;
    if (refused) CHECK(grand->change_now(second) == Status::invalid_argument);
    order = grand->order(&low);
    return refused;
  };
  order.fs = 44100.0;
  CHECK(refuses());
  order.dampers = 1.5;
  CHECK(refuses());
  order.threads = 2;
  CHECK(refuses());
  ++order.ground;
  CHECK(refuses());
  CHECK_FALSE(refuses());  // the one that fits: asked for
  CHECK(grand->ask_for(made) == Status::not_ready);
  REQUIRE(grand->change_now(made) == Status::ok);  // no process() runs here
  CHECK(grand->change(second) == Status::not_ready);
  CHECK(grand->ask_for(second) == Status::not_ready);  // not taken up yet
  check_same(render(*grand, around_a_change(), silence(kTotal)),
             render(*grand_in(&low), around_a_change(), silence(kTotal)));
  CHECK(grand->ask_for(second) == Status::ok);  // now it is over
}

// Claim: a front end whose host sends no blocks can make the change itself, wherever the host has stopped:
// while the piano plays, with a change asked for, in the middle of the fade, once the piano has been left,
// and with a new one that no block has taken up. The pedal that was down is down for the piano that plays in
// the end, and that one has the bits of an instrument that was prepared with its tuning. Method: a pedal and
// a note, the host's stop at each stage, two changes one after the other, then a score.
TEST_CASE("GrandPiano, a change: a host that has stopped", "[grand_piano][change]") {
  const PianoTuning low = meantone(415.0), high = meantone(443.0);
  const std::vector<Timed> score{note_on(0, 60, 90), note_on(100, 36, 70), note_off(4000, 60)};
  std::vector<Timed> with_pedal = score;
  with_pedal.insert(with_pedal.begin(), cc(0, 64, 127));
  const Stereo in_high = render(*grand_in(&high), with_pedal, silence(kTotal));
  enum class Stage : std::uint8_t { plays, asked, fading, gone, back };
  for (const Stage stage : {Stage::plays, Stage::asked, Stage::fading, Stage::gone, Stage::back}) {
    INFO("stage " << static_cast<int>(stage));
    const auto grand = grand_in(nullptr);
    std::array<float, 480> l{}, r{};
    const auto blocks = [&](int n) {
      for (int b = 0; b < n; ++b) grand->process(l.data(), r.data(), 480);
    };
    const auto push = [&](std::array<std::uint8_t, 3> m) { REQUIRE(grand->push_midi(m.data(), 3, 0)); };
    push({0xB0, 64, 127}), push({0x90, 48, 100});
    blocks(1);
    GrandPiano::Made first, second;
    REQUIRE(GrandPiano::make(grand->order(&low), first) == Status::ok);
    REQUIRE(GrandPiano::make(grand->order(&high), second) == Status::ok);
    if (stage != Stage::plays) REQUIRE(grand->ask_for(first) == Status::ok);
    if (stage == Stage::fading) blocks(1);
    if (stage >= Stage::gone) blocks(4);
    if (stage == Stage::back) REQUIRE(grand->change(first) == Status::ok);
    CHECK(grand->is_asked() == (stage == Stage::asked || stage == Stage::fading || stage == Stage::gone));
    if (stage != Stage::back) REQUIRE(grand->change_now(first) == Status::ok);
    CHECK(grand->has_tuning(&low));
    REQUIRE(grand->change_now(second) == Status::ok);
    CHECK(grand->has_tuning(&high));
    CHECK_FALSE(grand->is_asked());
    check_same(render(*grand, score, silence(kTotal)), in_high);
  }
}

// ===========================================================================================================
// Two threads, and the memory
// ===========================================================================================================

namespace {

/// Starts `workers` workers on either pool (as test_grand_piano.cpp does).
bool start(RtPool& pool, int workers) {
  bool realtime = false;
  return bdsmtest::rt_pool::start_workers(pool, workers, realtime);
}
bool start(OfflinePool& pool, int workers) {
  return pool.start(bdsm::pools::WorkerSetup{}, workers) == Status::ok && pool.ready_workers() == workers;
}

/// A thread that goes with its scope: it is told to stop and waited for, whatever the scope ends by.
struct Helper {
  std::atomic<bool>& stop;
  std::thread thread;
  ~Helper() {
    stop = true;
    if (thread.joinable()) thread.join();
  }
};

/// Three changes made by a thread of its own while this one plays blocks of 1 to 700 samples on `pool`, with
/// as many participants as chance gives it, and notes all the time; then a second more. The samples from the
/// last change on have to be those of an instrument that was prepared with that tuning.
template <class Pool>
void changed_by_another_thread(Pool& pool, int p, unsigned seed) {
  INFO("P = " << p);
  const std::array<PianoTuning, 2> tunings{meantone(415.0), meantone(443.0)};
  GrandPiano grand(&few_keys);
  REQUIRE(grand.prepare(kFs, 700, &pool) == Status::ok);
  REQUIRE(grand.template bind_executor<typename Pool::Wait>(pool) == Status::ok);
  bdsmtest::Watchdog wd = guard("a piano that is changed by another thread", pool);
  const TimeBound on(5.0 * kBoundS * kSlow);

  // 1. The front end's thread. It asks only while something sounds, so that the end of the fade can be found
  // in the samples.
  std::atomic<bool> stop{false}, done{false}, sounds{false};
  std::atomic<int> failed{0};
  Helper front_end{stop, std::thread([&] {
                     const auto until = [&stop](auto&& it_is_so) {
                       while (!it_is_so() && !stop.load())
                         std::this_thread::sleep_for(std::chrono::milliseconds(1));
                     };
                     for (const std::size_t to : {0U, 1U, 0U}) {
                       GrandPiano::Made made;
                       if (GrandPiano::make(grand.order(&tunings[to]), made) != Status::ok) ++failed;
                       until([&] { return sounds.load() && grand.ask_for(made) == Status::ok; });
                       until([&] { return grand.has_left(); });
                       if (stop.load()) return;
                       if (grand.change(made) != Status::ok) ++failed;
                       sounds = false;
                     }
                     done = true;
                   })};

  // 2. The audio thread: the pedal down for good, so that whatever is struck rings on. While it has no piano
  // a block costs nothing, and without a host's pace minutes of the score would go by before the other thread
  // has had its turn. No more messages come than can wait: what happens to the rest is another case's.
  constexpr int kMayWait = ChangeOver::kMostMessages - 8;
  int waiting_now = 0;
  std::mt19937 rng(seed);
  std::vector<Timed> score;
  Stereo out;
  std::array<float, 700> l{}, r{};
  std::uint64_t t = 0, last = 0;
  while (last == 0 || t < last + 48000) {
    if (last == 0 && t > 0 && (done.load() || !on.left())) last = t;
    const int n = 1 + static_cast<int>(rng() % 700);
    const auto play_at = [&](const Timed& e) {
      REQUIRE(grand.push_midi(e.b.data(), 3, static_cast<int>(e.t - t)));
      score.push_back(e);
    };
    if (t == 0) play_at(cc(0, 64, 127));
    if (grand.has_left()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if (!grand.is_asked()) waiting_now = 0;
    if (rng() % 4 == 0 && waiting_now < kMayWait) {
      ++waiting_now;
      const std::uint64_t when = t + rng() % static_cast<unsigned>(n);
      const int note = kNotes[rng() % kNotes.size()];
      play_at(rng() % 3 == 0 ? note_off(when, note) : note_on(when, note, 20 + static_cast<int>(rng() % 50)));
    }
    grand.set_participants(1 + static_cast<int>(rng() % static_cast<unsigned>(p)));
    grand.process(l.data(), r.data(), n);
    out.l.insert(out.l.end(), l.begin(), l.begin() + n);
    out.r.insert(out.r.end(), r.begin(), r.begin() + n);
    t += static_cast<std::uint64_t>(n);
    if (out.l.back() != 0.0F) sounds = true;
    wd.tick();
  }
  REQUIRE((done.load() && failed.load() == 0));
  CHECK(grand.has_tuning(tunings.data()));
  CHECK(grand.refused_blocks() == 0);
  CHECK(grand.piano()->last_job_status() == Status::ok);

  // 3. When the last change was: the new piano has its own clock; before it there is silence, and before that
  // the fade, whose last sample is 0 too.
  const std::uint64_t total = out.l.size(), taken = t - clock_of(grand);
  REQUIRE(taken <= last + 700 + 32);  // at the first tick of the block after the change
  std::uint64_t silent = taken;
  while (silent > 0 && out.l[silent - 1] == 0.0F && out.r[silent - 1] == 0.0F) --silent;
  const std::uint64_t fades = bdsmtest::grand_change::tick_at(silent) - kFade;
  // The audio thread was asked at some moment of the 32 samples before the fade. Which of the messages in
  // them waited is a matter of chance: that all did from one of them on is not.
  bool same = false;
  for (std::size_t waiting = first_at(score, fades - 31); waiting <= first_at(score, fades + 1); ++waiting) {
    const Stereo want =
        render(*grand_in(tunings.data()), heard_by_the_new(score, waiting, taken), silence(total - taken));
    same = same || (first_difference(part(out, taken, total).l, want.l) == want.l.size() &&
                    first_difference(part(out, taken, total).r, want.r) == want.r.size());
  }
  INFO("the last change: faded from " << fades << ", taken up at " << taken << ", of " << total);
  CHECK(same);
}

}  // namespace

// Claim: while a front end's thread makes pianos and changes them, and the audio thread plays with a pool's
// workers, a piano is touched only by who has it, and played only in blocks that are open for its jobs; and
// the samples from the last change on are those of an instrument prepared with that tuning. Method:
// changed_by_another_thread on either pool, under ThreadSanitizer too in CI's job of that name.
TEST_CASE("GrandPiano, a change: two threads", "[grand_piano][change][tsan]") {
  const int p = rt_participants(3);
  {
    RtPool pool(p, rt_timing());
    REQUIRE(start(pool, p - 1));
    changed_by_another_thread(pool, p, 5);
  }
  OfflinePool pool(3);
  REQUIRE(start(pool, 2));
  changed_by_another_thread(pool, 3, 6);
}

// Claim: from keep_memory() on the keeper has the memory that the piano plays from and the piano's own
// object, and nothing else: of the piano there is at once, of one that a prepare() keeps or builds, and of
// one that is made for a change from before it takes the place until it is dropped; whoever is named last has
// them; null gives them back, and so does the end of the engine. Without a keeper none is asked. Method: a
// keeper that writes down what it has. Each piano's object is known by its address, its memory by its size.
TEST_CASE("GrandPiano: what it plays from is kept in place", "[grand_piano][change][kept]") {
  const PianoTuning low = meantone(415.0);
  bdsmtest::NotingKeeper keeper, next;
  {
    const auto grand = grand_in(nullptr);
    const std::size_t size =
        bdsm::Piano<sample_t>::required_bytes(grand->piano()->spec());  // of the memory it is built in
    /// `k` has this piano, whole, and `more` blocks besides.
    const auto has = [&](const bdsmtest::NotingKeeper& k, const bdsm::Piano<sample_t>* piano,
                         std::size_t more) {
      const auto it = k.holds.find(piano);
      return it != k.holds.end() && it->second == sizeof(*piano) && k.holds.size() == 2 + more;
    };
    grand->keep_memory(&keeper);
    CHECK(has(keeper, grand->piano(), 0));
    CHECK(keeper.bytes() >= sizeof(*grand->piano()) + size / 2);
    // The same piano, prepared again; then another one, for another rate.
    const int asked = keeper.asked;
    REQUIRE(grand->prepare(kFs, 64) == Status::ok);
    CHECK((has(keeper, grand->piano(), 0) && keeper.asked == asked));
    REQUIRE(grand->prepare(44100.0, 64) == Status::ok);
    CHECK((has(keeper, grand->piano(), 0) && keeper.wrong == 0));
    REQUIRE(grand->prepare(kFs, 512) == Status::ok);
    // One that is made for a change.
    GrandPiano::Made made;
    REQUIRE(GrandPiano::make(grand->order(&low), made) == Status::ok);
    CHECK(has(keeper, grand->piano(), 2));
    CHECK(has(keeper, made.simple.get(), 2));
    const auto* const coming = made.simple.get();
    REQUIRE(grand->change_now(made) == Status::ok);
    CHECK((grand->piano() == coming && has(keeper, coming, 2)));
    made.drop();
    CHECK(has(keeper, coming, 0));
    // Another keeper, while one is on its way to the last one's.
    REQUIRE(GrandPiano::make(grand->order(nullptr), made) == Status::ok);
    grand->keep_memory(&next);
    CHECK(has(next, coming, 0));
    CHECK(has(keeper, made.simple.get(), 0));
    REQUIRE(grand->change_now(made) == Status::ok);
    CHECK(has(next, grand->piano(), 2));  // the old one as well, until it is dropped
    CHECK(keeper.holds.empty());
    made.drop();
    CHECK(has(next, grand->piano(), 0));
    // Nobody; and one again, who keeps it to the engine's end.
    grand->keep_memory(nullptr);
    CHECK(next.holds.empty());
    REQUIRE(GrandPiano::make(grand->order(&low), made) == Status::ok);
    CHECK((keeper.holds.empty() && next.holds.empty()));
    grand->keep_memory(&keeper);
    CHECK(has(keeper, grand->piano(), 0));
  }
  CHECK((keeper.holds.empty() && next.holds.empty() && keeper.wrong == 0 && next.wrong == 0));
}

// Claim: the audio thread's part in a change allocates nothing: the fade, the silence, the new piano's first
// block with what has waited for it, and a flood of messages. Method: T5's hook on operator new, around every
// process() of three changes.
TEST_CASE("T5 a change: no allocation on the audio thread", "[grand_piano][change][rt][T5]") {
  const auto grand = grand_in(nullptr);
  const std::array<PianoTuning, 3> tunings{meantone(415.0), meantone(444.0), meantone(430.0)};
  std::array<float, 256> l{}, r{};
  const auto play_a_block = [&](int b) {
    bdsmtest::rt::g_watch = true;
    const std::array<std::uint8_t, 3> on{
        0x90, static_cast<std::uint8_t>(kNotes[static_cast<std::size_t>(b) % kNotes.size()]), 70};
    const std::array<std::uint8_t, 3> pedal{0xB0, 64, static_cast<std::uint8_t>(b % 128)};
    for (int i = 0; i < 40; ++i) (void)grand->push_midi(i % 2 == 0 ? on.data() : pedal.data(), 3, 5 * i);
    (void)grand->set_param(pp::touch_gamma, 1.0F + 0.01F * static_cast<float>(b % 10), 9);
    grand->process(l.data(), r.data(), 256);
    bdsmtest::rt::g_watch = false;
  };
  bdsmtest::rt::g_allocs = 0;
  int b = 0;
  for (const PianoTuning& tuning : tunings) {
    GrandPiano::Made made;
    REQUIRE(GrandPiano::make(grand->order(&tuning), made) == Status::ok);
    REQUIRE(grand->ask_for(made) == Status::ok);
    for (int i = 0; i < 20 && !grand->has_left(); ++i) play_a_block(b++);
    REQUIRE(grand->has_left());
    for (int i = 0; i < 10; ++i) play_a_block(b++);  // the front end is slow
    REQUIRE(grand->change(made) == Status::ok);
    for (int i = 0; i < 10; ++i) play_a_block(b++);
    CHECK(clock_of(*grand) == 10 * 256);
  }
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
}
