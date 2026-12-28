// -- Tests / the live piano: the whole instrument on the live board, in blocks, on two groups of threads ----
// OBJECT:    Piano<T, LiveBodyAhead> (piano.hpp, "The live board"): that in blocks it plays what it plays
//            sample by sample, and through jobs what it plays on one thread; the chunks of ClusterBlocks and
//            ClusterChunksJob (junctions/cluster_blocks.hpp, "A body that solves"; cluster_chunks_job.hpp).
// INVARIANT: the references have nothing in common with the blocks but the board's table and the strings:
//            they are the same piano whose cluster stands on that board written out mode by mode for every
//            string, stepped sample by sample in the engine's own bank, and the exact step on it, in numbers
//            of 32 digits; the comparisons of threads are bit for bit.
// ENFORCED:  by construction.
// SEE:       test_live_body.cpp (the board alone, under strings that are two numbers each);
//            test_piano_jobs.cpp and piano_jobs_fixture.hpp (how a job path is checked); exact/gate.hpp (the
//            accuracy gate) and test_cluster_blocks.cpp (the same on the simplified board); ADR-0012 9 (tests
//            6 to 8).
//
// The board is made up (made_live_board.hpp): random weights, two bridges, 26 rows and 34 points for the 33
// strings of twelve keys. Nothing about it is a piano's but its shape, so no row, pattern or mode can stand
// in for another; and its strings swing as hard as the real one's.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "exact/dd.hpp"
#include "exact/exact_step.hpp"
#include "exact/gate.hpp"
#include "exact/in_blocks.hpp"
#include "job_fixture.hpp"
#include "live_piano_fixture.hpp"
#include "piano_jobs_fixture.hpp"
#include "rt_probe.hpp"
#include "t21/run_check.hpp"
#include "test_pool.hpp"
#include "turns.hpp"
#include "watchdog.hpp"

// How the gate's player finds a live piano's blocks (exact/gate.hpp), and a test its board.
namespace bdsmtest::exact {
struct LiveBlocksMember {
  friend constexpr auto reveal(LiveBlocksMember) noexcept;
};
template struct Reveal<LiveBlocksMember, &bdsm::Piano<double, bdsm::LiveBodyAhead>::blocks_>;
struct LiveBoardMember {
  friend constexpr auto reveal(LiveBoardMember) noexcept;
};
template struct Reveal<LiveBoardMember, &bdsm::Piano<double, bdsm::LiveBodyAhead>::board_blocks_>;
struct LiveStringsMember {
  friend constexpr auto reveal(LiveStringsMember) noexcept;
};
template struct Reveal<LiveStringsMember, &bdsm::ClusterBlocks<double, bdsm::LiveBodyAhead, 16>::member_>;
struct LiveCalmMember {
  friend constexpr auto reveal(LiveCalmMember) noexcept;
};
template struct Reveal<LiveCalmMember, &bdsm::ClusterBlocks<double, bdsm::LiveBodyAhead, 16>::calm_needed_>;
template <>
struct BlocksOf<bdsm::Piano<double, bdsm::LiveBodyAhead>> {
  using Tag = LiveBlocksMember;
};
}  // namespace bdsmtest::exact

namespace {

using namespace bdsmtest::live_piano;  // NOLINT(google-build-using-namespace): the fixture is this file's
using bdsmtest::turns::SeededOrder;
using bdsmtest::turns::TurnPool;
using bdsmtest::turns::TurnWait;

/// Whether the build is quick enough for some stretch of music in numbers of 32 digits: not the unoptimized
/// ones (no NDEBUG) and not the sanitizers', where a sample of that takes thirty times as long.
#ifdef NDEBUG
constexpr bool kQuick = !bdsm::t21::kSanitized;
#else
constexpr bool kQuick = false;
#endif

// ===========================================================================================================
// A live piano
// ===========================================================================================================

/// For the accuracy gate (exact/gate.hpp): the engine's piano sample by sample on the board written out ...
bdsmtest::exact::Player engine_for(const bdsm::PianoSpec& spec) {
  auto by_sample = std::make_unique<bdsm::PianoSpec>(spec);
  by_sample->blocks = false;
  const bdsm::LiveAtEveryString every(OnLiveBoard::board());
  bdsm::HeapArena memory(bdsm::FullBoard::required_bytes(every));
  bdsm::FullBoard full;
  REQUIRE(full.init_from(memory, every) == Status::ok);
  return OnLiveBoard::with_strings(*by_sample, [&](const auto& strings) {
    using Piano = bdsm::Piano<double>;
    return bdsmtest::exact::Player(
        Piano::required_bytes(*by_sample, strings, full),
        [&](Piano& piano, bdsm::Arena& arena) { return piano.init(arena, *by_sample, strings, full); });
  });
}
/// ... and the live piano.
bdsmtest::exact::PlayerOf<OnLiveBoard::Piano> candidate_for(const bdsm::PianoSpec& spec) {
  using Piano = OnLiveBoard::Piano;
  return {OnLiveBoard::required_bytes(spec),
          [&](Piano& piano, bdsm::Arena& arena) { return OnLiveBoard::init(piano, arena, spec); }};
}

/// What two pianos have played: the largest pressure of the first, and the largest difference, over it.
struct Apart {
  double most = 0.0, off = 0.0;
  template <class Twin>
  void take(const Twin& a, const Twin& b, std::size_t from, std::size_t to) {
    for (const std::size_t r : {std::size_t{kBoard0}, std::size_t{kBoard1}})
      for (std::size_t s = from; s < to; ++s) {
        const double x = a.records[r * a.length + s], y = b.records[r * b.length + s];
        most = std::max(most, std::fabs(x)), off = std::max(off, std::fabs(x - y));
      }
  }
  [[nodiscard]] double relative() const { return off / most; }
};
/// The boards' pressures in double.
Asked pressures() {
  Asked a;
  a.recordings = 1U << kBoard0 | 1U << kBoard1;
  return a;
}

}  // namespace

// ===========================================================================================================
// The blocks against the step sample by sample
// ===========================================================================================================

// Claim: in blocks, with its passes none, one or two blocks ahead, a live piano sounds as the same piano
// stepped sample by sample on the board written out, over a dense performance: hammers thrown at any sample,
// on strings that swing and on a hammer still in flight, both pedals, dampers that fall, all sound off, a
// start from rest. Its energy is the other one's too. The two are 1.3e-11 of the loudest pressure apart, and
// nearly all of that is the other one's rounding (the next two cases tell who is nearer to the truth).
// Method: calls of random lengths; after some the blocks are left, so that the piano goes on a while sample
// by sample and then in blocks again.
TEST_CASE("live piano: in blocks it plays what it plays sample by sample", "[piano][live]") {
  const int ahead = GENERATE(0, 1, 2);
  const bool leaves = GENERATE(false, true);
  auto spec = live_of(kTwelve, ahead);
  Live a(*spec, kPerformance);
  spec->blocks = false;
  Live by_sample(*spec, kPerformance);
  REQUIRE((a->blocks_ready() && !by_sample->blocks_ready()));
  const std::vector<At> script = performance();
  std::mt19937 rng(static_cast<unsigned>(ahead));
  Apart apart;
  double energy = 0.0, most = 0.0;
  int in_blocks = 0, calls = 0;
  for (std::size_t k = 0; k < kPerformance; ++calls) {
    const int n = static_cast<int>(std::min<std::size_t>(1 + rng() % 90, kPerformance - k));
    a.call<false>(script, k, n, pressures());
    by_sample.call<false>(script, k, n, pressures());
    apart.take(by_sample, a, k, k + static_cast<std::size_t>(n));
    k += static_cast<std::size_t>(n);
    in_blocks += a->in_blocks() ? 1 : 0;
    most = std::max(most, by_sample->energy());
    energy = std::max(energy, std::fabs(a->energy() - by_sample->energy()));
    if (leaves && calls % 7 == 3) a->leave_blocks();
  }
  CAPTURE(ahead, leaves, apart.most, apart.relative(), energy / most);
  CHECK(in_blocks > calls / 2);
  CHECK(apart.most > 0.0);
  CHECK(apart.relative() < 1e-10);
  CHECK(energy < 1e-12 * most);
  CHECK(a->solver_failures() == 0);
}

// Claim: whoever stops the blocks at an edge and lets them go on hears no difference: right after they have
// been entered, before any sample, and later, where the board's passes are ahead of the strings and have to
// come back. Method: as above, with a stop at one edge in three. (A stop inside a block is what leaving them
// begins with, above. The piano then enters them anew at one of its ticks, because its dampers move at ticks
// and the blocks have to begin there.) And the board looks ahead as far as the spec has it.
TEST_CASE("live piano: its blocks can stop at an edge and go on", "[piano][live]") {
  const int ahead = GENERATE(0, 1, 2);
  auto spec = live_of(kTwelve, ahead);
  Live a(*spec, kPerformance);
  spec->blocks = false;
  Live by_sample(*spec, kPerformance);
  auto& blocks = (*a.piano).*reveal(bdsmtest::exact::LiveBlocksMember{});
  CHECK(((*a.piano).*reveal(bdsmtest::exact::LiveBoardMember{})).ahead() == ahead);
  REQUIRE(blocks.enter());
  blocks.stop();
  const std::vector<At> script = performance();
  std::mt19937 rng(40U + static_cast<unsigned>(ahead));
  Apart apart;
  int stops = 0;
  for (std::size_t k = 0; k < kPerformance;) {
    const std::size_t to_edge = 16 - k % 16;
    const std::size_t n =
        std::min(rng() % 2 == 0 ? to_edge + 16 * (rng() % 4) : 1 + rng() % 90, kPerformance - k);
    a.call<false>(script, k, static_cast<int>(n), pressures());
    by_sample.call<false>(script, k, static_cast<int>(n), pressures());
    apart.take(by_sample, a, k, k + n);
    k += n;
    if (k % 16 == 0 && a->in_blocks() && rng() % 3 == 0) blocks.stop(), ++stops;
  }
  CAPTURE(ahead, stops, apart.most, apart.relative());
  CHECK((stops > 5 && apart.most > 0.0));
  CHECK(apart.relative() < 1e-10);
  CHECK(a->solver_failures() == 0);
}

// Claim: on the live board a damped string goes over to its own partials some blocks after its damper has
// come down, but not before a second has gone by without a pedal: the change of all strings would fall into
// the buffer in which the pedal goes down again (cluster_blocks.hpp, "Dampers at rest"; the piano on the
// simplified board, which has no such second, is test_own_in_blocks.cpp's). Method: a note, then the pedal
// down and up; the strings that go by their own partials are counted before the pedal, under it, just before
// that second is over and some blocks after it.
TEST_CASE("live piano: after a pedal its strings wait for a second", "[piano][live]") {
  const auto spec = live_of(kTwelve, 2);
  int damped = 0;  // the strings with a damper, each direction counted
  for (const bdsm::PianoKeySpec& key : spec->keys)
    if (key.present && key.key.damper.has_damper) damped += 2 * key.key.unison;
  REQUIRE(damped > 0);
  constexpr std::size_t kDown = 4800, kUp = 9600, kSecond = 48000, kEnd = kUp + kSecond + 4800;
  const int note = *kTwelve.begin();
  const std::vector<At> script{on(100, note, 90), off(1200, note), cc(kDown, kSustain, 127),
                               cc(kUp, kSustain, 0)};
  Live a(*spec, kEnd);
  const auto& blocks = (*a.piano).*reveal(bdsmtest::exact::LiveBlocksMember{});
  std::size_t at = 0;
  const auto own_at = [&](std::size_t until) {
    for (; at < until; at += 32) a.call<false>(script, at, 32, pressures());
    return blocks.own_strings();
  };
  CHECK(own_at(kDown) == damped);
  CHECK(own_at(kUp) == 0);
  CHECK(own_at(kUp + kSecond - 320) == 0);
  CHECK(own_at(kEnd) == damped);
}

// Claim: a live piano that is stilled between two of its control ticks has its blocks where they would stand
// if it had made every sample since the tick, its strings' and its board's: the notes after it have the same
// bits, whatever the look-ahead. A piano that a note wakes goes the same way. Method: two pianos, stilled at
// every place in a tick; the second one's blocks are entered once more, and make those samples.
TEST_CASE("live piano: samples at rest need not be made", "[piano][live]") {
  const int ahead = GENERATE(0, 1, 2);
  constexpr int kBefore = 320, kAfter = 480;
  const auto spec = live_of({48, 60}, ahead);
  Live passed(*spec, kBefore + bdsm::kControlPeriod + kAfter);
  Live made(*spec, kBefore + bdsm::kControlPeriod + kAfter);
  auto& blocks = (*made.piano).*reveal(bdsmtest::exact::LiveBlocksMember{});
  double loudest = 0.0;
  int differ = 0;
  for (int n = 0; n < bdsm::kControlPeriod; n += kQuick ? 1 : 7) {
    const int still = kBefore + n;
    const std::vector<At> script{on(0, 60, 100), on(still, 60, 90), on(still + 7, 48, 60),
                                 off(still + 300, 60)};
    for (Live* const p : {&passed, &made}) {
      (*p)->reset();
      p->call<false>(script, 0, still, pressures());
      (*p)->clear();
    }
    REQUIRE(blocks.enter());
    blocks.run(n, [](int) noexcept {});
    REQUIRE(blocks.position() == n % 16);
    for (Live* const p : {&passed, &made})
      p->call<false>(script, static_cast<std::size_t>(still), kAfter, pressures());
    for (const std::size_t r : {std::size_t{kBoard0}, std::size_t{kBoard1}})
      for (int s = still; s < still + kAfter; ++s) {
        const std::size_t i = r * passed.length + static_cast<std::size_t>(s);
        differ += passed.records[i] != made.records[i] ? 1 : 0;
        loudest = std::max(loudest, std::fabs(made.records[i]));
      }
  }
  CAPTURE(ahead, loudest);
  CHECK(loudest > 0.0);
  CHECK(differ == 0);
}

// Claim: the two directions of a string that has a damper are twins on a live board: whatever the order of
// the board's rows they change over in the same block, to their own partials when the damper has lain on them
// long enough, and back before a pedal lifts it. No block has more of them to change than its share, a tenth
// of the strings on the way back and one in 64 on the way over. And they sound as they do under computed
// dampers. Method: a chord, let go; 80 ms later the pedal, down and up while all strings ring; after every
// block every string's form beside its twin's. The second's wait after a pedal (the case above) is left out.
TEST_CASE("live piano: a string's two directions change over together", "[piano][live]") {
  constexpr int kBlock = 16, kPedal = 4800, kSamples = 12000;
  auto spec = live_of(kTwelve, 1);
  Live own(*spec, kSamples);
  spec->own_partials = false;
  Live computed(*spec, kSamples);
  auto& blocks = (*own.piano).*reveal(bdsmtest::exact::LiveBlocksMember{});
  blocks.*reveal(bdsmtest::exact::LiveCalmMember{}) = 0;
  const auto& strings = blocks.*reveal(bdsmtest::exact::LiveStringsMember{});
  int all = 0, pairs = 0;  // the piano's strings, and those of them that have a damper
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
    if (!spec->keys[k].present) continue;
    all += spec->keys[k].key.unison;
    if (spec->keys[k].key.damper.has_damper) pairs += spec->keys[k].key.unison;
  }
  CHECK((all == 33 && pairs == 24));
  CHECK(blocks.twins() == 2 * pairs);
  CHECK(((*computed.piano).*reveal(bdsmtest::exact::LiveBlocksMember{})).own_strings_built() == 0);
  const std::vector<At> script = {on(5, 36, 100),
                                  on(5, 60, 110),
                                  on(20, 84, 90),
                                  off(900, 36),
                                  off(900, 60),
                                  off(900, 84),
                                  cc(kPedal, kSustain, 127),
                                  cc(kPedal + 2400, kSustain, 0)};
  int apart = 0, compared = 0, before = 0, most_back = 0, most_over = 0, least = 2 * pairs;
  for (int k = 0; k < kSamples; k += kBlock) {
    own.call<false>(script, static_cast<std::size_t>(k), kBlock, pressures());
    computed.call<false>(script, static_cast<std::size_t>(k), kBlock, pressures());
    for (const auto& a : strings)
      for (const auto& b : strings)
        if (a.turn == b.turn && a.string < b.string) apart += a.form == b.form ? 0 : 1, ++compared;
    const int now = blocks.own_strings();
    if (k == kPedal) CHECK(before == 2 * pairs);
    if (k >= kPedal) {
      most_back = std::max(most_back, before - now), most_over = std::max(most_over, now - before);
      least = std::min(least, now);
    }
    before = now;
  }
  CHECK(apart == 0);
  CHECK(compared == all * (kSamples / kBlock));
  CHECK((least == 0 && before == 2 * pairs));
  CHECK((most_back > 0 && most_back <= 2 * ((pairs + 9) / 10)));
  CHECK((most_over > 0 && most_over <= 2 * ((pairs + 63) / 64)));
  Apart sound;
  sound.take(computed, own, 0, kSamples);
  CAPTURE(sound.most, sound.relative());
  CHECK(sound.most > 0.0);
  CHECK(sound.off > 0.0);
  CHECK(sound.relative() < 1e-12);
}

/// The live piano with dampers that press less across than up and down.
struct UnevenDampers {
  using T = OnLiveBoard::T;
  using Piano = OnLiveBoard::Piano;
  /// f(strings) with the strings' table of `spec`, so changed.
  template <class F>
  static auto with_strings(const bdsm::PianoSpec& spec, F&& f) {
    return OnLiveBoard::with_strings(spec, [&](bdsm::PianoStringTable& strings) {
      for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
        for (int i = 0; spec.keys[k].present && i < spec.keys[k].key.unison; ++i)
          strings.at(k, i, 1).damper_full_kg_s *= 0.7;
      return f(strings);
    });
  }
  static std::size_t required_bytes(const bdsm::PianoSpec& spec) {
    return with_strings(spec,
                        [&](const auto& s) { return Piano::required_bytes(spec, s, OnLiveBoard::board()); });
  }
  static Status init(Piano& piano, bdsm::Arena& arena, const bdsm::PianoSpec& spec) {
    return with_strings(spec,
                        [&](const auto& s) { return piano.init(arena, spec, s, OnLiveBoard::board()); });
  }
};

// Claim: two directions of a string whose dampers press differently are no twins, for each has partials of
// its own under its damper: they sound as they do under computed dampers. Method: the last test's music.
TEST_CASE("live piano: dampers that press less across than up and down", "[piano][live]") {
  constexpr int kBlock = 16, kSamples = 9600;
  auto spec = live_of(kTwelve, 1);
  TwinOn<UnevenDampers> own(*spec, kSamples);
  spec->own_partials = false;
  TwinOn<UnevenDampers> computed(*spec, kSamples);
  const auto& blocks = (*own.piano).*reveal(bdsmtest::exact::LiveBlocksMember{});
  CHECK((blocks.twins() == 0 && blocks.own_strings_built() == 48));
  const std::vector<At> script = {on(5, 36, 100), on(5, 60, 110),          off(900, 36),
                                  off(900, 60),   cc(4800, kSustain, 127), cc(7200, kSustain, 0)};
  int most = 0;
  for (int k = 0; k < kSamples; k += kBlock) {
    own.call<false>(script, static_cast<std::size_t>(k), kBlock, pressures());
    computed.call<false>(script, static_cast<std::size_t>(k), kBlock, pressures());
    most = std::max(most, blocks.own_strings());
  }
  CHECK(most == 48);
  Apart sound;
  sound.take(computed, own, 0, kSamples);
  CAPTURE(sound.most, sound.relative());
  CHECK(sound.most > 0.0);
  CHECK(sound.relative() < 1e-12);
}

/// The engine's piano on the board written out, and the live piano, against the exact step, which has 32
/// digits, over so many stretches of 20 ms: hammers and a pedal that moves. The engine's piano plays the
/// notes sample by sample and tells the exact step what its dampers and hammers do; the live piano plays the
/// same notes by itself. Checked: within 1e-11 in the bridge's speeds and in the sound, each over its largest
/// value, and within 1e-9 in the felts' forces.
void against_32_digits(int ahead, int stretches) {
  using namespace bdsmtest::exact;  // NOLINT(google-build-using-namespace)
  const auto spec = live_of({48, 60, 84, 108}, ahead);
  Player engine = engine_for(*spec);
  PianoInBlocks live(candidate_for(*spec));
  REQUIRE(engine.ready());
  // A blow every 40 ms on another key, some let go soon; the pedal goes down over 100 ms, and up again.
  constexpr int kStretch = 960;
  std::vector<Event> music;
  constexpr int kNotes[] = {60, 48, 84, 108};
  for (int i = 0; i < 25; ++i) {
    const int from = 7 + i * 1920 + i * 5 % 32, note = kNotes[i * 3 % 4];
    music.push_back(note_on(from, note, 30 + i * 41 % 98));
    music.push_back(note_off(from + 700 + i * 977 % 4800, note));
  }
  for (int k = 0; k <= 16; ++k) {
    music.push_back(pedal(3000 + 300 * k, std::min(127, 8 * k)));
    music.push_back(pedal(28800 + 300 * k, 127 - std::min(127, 8 * k)));
  }
  const std::vector<FeltId> felts = engine.felts_thrown(music);
  CoupledStep<dd> truth = take_over<dd>(engine.piano(), Order::as_listed, felts);
  REQUIRE(truth.refusal().empty());
  REQUIRE(live.begin(engine.piano(), felts));
  double peak[3] = {},
         off[2][3] = {};  // of the bridge, the forces, the sound; the engine's and the live one's
  for (int k = 0; k < stretches; ++k) {
    Inputs inputs;
    for (Event e : music)
      if (e.at >= k * kStretch && e.at < (k + 1) * kStretch) e.at -= k * kStretch, inputs.events.push_back(e);
    const Motion form[2] = {engine.record(inputs, kStretch, truth.felts()), live.go(inputs, kStretch)};
    const Motion is = follow(truth, inputs, kStretch);
    const std::vector<dd>* const of[3] = {&is.bridge, &is.force, &is.sound};
    for (std::size_t f = 0; f < 2; ++f) {
      const std::vector<dd>* const mine[3] = {&form[f].bridge, &form[f].force, &form[f].sound};
      for (std::size_t q = 0; q < 3; ++q) {
        REQUIRE(mine[q]->size() == of[q]->size());
        for (std::size_t i = 0; i < of[q]->size(); ++i) {
          peak[q] = std::max(peak[q], std::fabs(value((*of[q])[i])));
          off[f][q] = std::max(off[f][q], std::fabs(value((*mine[q])[i] - (*of[q])[i])));
        }
      }
    }
  }
  CAPTURE(ahead, off[0][0] / peak[0], off[0][1] / peak[1], off[0][2] / peak[2]);
  CAPTURE(off[1][0] / peak[0], off[1][1] / peak[1], off[1][2] / peak[2]);
  CHECK((peak[0] > 0.0 && peak[1] > 0.0 && peak[2] > 0.0));
  CHECK(off[1][0] < 1e-11 * peak[0]);
  CHECK(off[1][1] < 1e-9 * peak[1]);
  CHECK(off[1][2] < 1e-11 * peak[2]);
}

// Claim (ADR-0012's test 7): a live piano in blocks stays within 1e-11 of the exact step in the bridge's
// speeds and in the sound, and within 1e-9 in the felts' forces, whatever its look-ahead. Method:
// against_32_digits(), here a fifth of a second of it, below the whole second that the ADR asks for. Measured
// over that second on 2026-12-26, the largest of the three look-aheads: 3.5e-14, 3.0e-14 and 3.9e-14. (The
// engine's own step is 1.9e-10, 2.5e-10 and 9e-11 away: it keeps a resting hammer a metre from its strings,
// where a double's last digit is 1e-16 m.)
TEST_CASE("live piano: playing against 32 digits", "[piano][live][gate]") {
  against_32_digits(GENERATE(0, 1, 2), kQuick ? 10 : 1);
}
TEST_CASE("live piano: a second of playing against 32 digits", "[.gate]") {
  against_32_digits(GENERATE(0, 1, 2), 50);
}

/// From the engine's own state, `rule.starts` times in each scene of ADR-0017's LV1, a live piano in blocks
/// is nowhere farther from the exact step than the engine sample by sample on the same board written out
/// (exact/gate.hpp, run_gate). `length`: of the scenes [samples]; 0: as they are.
void through_the_gate(bdsmtest::exact::Rule rule, int length) {
  using namespace bdsmtest::exact;  // NOLINT(google-build-using-namespace)
  const std::vector<int> keys{48, 60, 84, 108};
  const auto spec = live_of({48, 60, 84, 108}, 1);
  const auto scene_of = GENERATE(&ringing, &held, &resting, &pedal_moves, &bdsmtest::exact::struck, &let_go,
                                 &struck_within, &three_blows);
  Scene scene = scene_of(keys, 48000.0);
  if (length > 0) scene.length = length;
  Player engine = engine_for(*spec);
  PianoInBlocks live(candidate_for(*spec));
  const Verdict v = run_gate(scene, engine, live, rule);
  INFO(v.text());
  CHECK(v.result == Result::passed);
}

// Claim (the accuracy gate, ADR-0015 7): the live piano passes it. Method: through_the_gate(), here with a
// few short runs, below with forty of 20 ms in each scene. Measured with those on 2026-12-26, its error over
// the engine's in the mean, with a fused multiply-add and without one: over 20 ms at most 0.35 at the bridge
// and 0.44 at the microphones, 0.20 in the state; and in the first millisecond, which hardly anything but
// rounding has shaped, at most 0.83 anywhere.
TEST_CASE("live piano: its blocks pass the gate", "[piano][live][gate]") {
  bdsmtest::exact::Rule rule;
  rule.starts = 8;
  // In a slow build two runs of a scene, however far apart they are: to be certain of runs as short as these
  // the rule takes up to 97 of them, and plays 60 ms or more before each.
  if (!kQuick) rule.starts = rule.most = 2, rule.spread = 1e9;
  through_the_gate(rule, kQuick ? 240 : 96);
}
TEST_CASE("live piano: its blocks pass the gate at full length", "[.gate]") { through_the_gate({}, 0); }

// Claim (ADR-0012's test 6): every sample of a live piano in blocks closes its energy balance, hammers,
// felts, dampers and board together, and over the performance the books say where every joule went. Method:
// process<true>().
TEST_CASE("live piano: every sample closes its energy balance", "[piano][live]") {
  const int ahead = GENERATE(0, 2);
  constexpr int kSamples = 2200;  // up to the stop of all sound, whose energy is booked at once
  Live a(*live_of(kTwelve, ahead), kSamples);
  const std::vector<At> script = performance();
  Asked asked;
  for (int k = 0; k < kSamples; k += 55) a.call<true>(script, static_cast<std::size_t>(k), 55, asked);
  const bdsm::PianoBooks& b = a->books();
  CAPTURE(ahead, b.max_step_error, a->energy(), b.expected_energy());
  CHECK((a->in_blocks() && b.thrown > 0.0 && b.contacts > 0.0 && b.dampers > 0.0));
  CHECK(b.max_step_error < 1e-13);
  CHECK(std::fabs(a->energy() - b.expected_energy()) < 1e-12 * b.turnover());
}

// ===========================================================================================================
// Threads against one
// ===========================================================================================================

// Claim (ADR-0012's test 8): through jobs a live piano has the bits that it has without them, one thread
// doing all the work, wherever a call cuts a block and wherever the piano goes into its blocks and out of
// them. Method: play_on(), both performances, SerialSync and an executor whose other threads never come.
// Exact.
TEST_CASE("live piano: a performance through jobs has the serial piano's bits, one thread",
          "[piano][live][job]") {
  using bdsm::rt::SerialSync;
  using bdsm::rt::SpinWait;
  const auto none = [] {};
  const auto no_group = [](Live&) {};
  bdsm::rt::SerialExecutor serial;
  bdsmtest::job::LoneExecutor lone(8);
  play_on<OnLiveBoard, SerialSync>(*live_of(kTwelve, 0, 1), serial, 1, 171, none, Music::dense, no_group);
  play_on<OnLiveBoard, SpinWait>(*live_of(kTwelve, 1, 8), lone, 8, 172, none, Music::with_rests, no_group);
  play_on<OnLiveBoard, SpinWait>(*live_of(kTwelve, 2, 8), lone, 8, 173, none, Music::dense, no_group);
}

// Claim: the same with threads in both groups, 2 to 5 for the strings and 1 to 4 for the board (together
// never more than the machine has cores), with every disturbance the test pools can make: workers late,
// absent, delayed inside units and between them. The workers took units of all three phases and of the
// passes, and none allocated or freed inside a block. No race (ThreadSanitizer), no hang (the watchdog).
// Exact.
TEST_CASE("live piano: a performance through jobs has the serial piano's bits, two groups of threads",
          "[piano][live][job][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int cores = bdsmtest::pool::max_spin_p();
  if (cores < 3) SKIP("fewer than three cores: no worker in either group beside the caller");
  std::uint64_t in_phase[3] = {}, passes = 0;
  for (int p = 2; p <= std::min(cores - 1, 5); ++p) {
    const int q = std::clamp(cores - p, 1, 4);  // the board's workers
    CAPTURE(p, q);
    bdsmtest::rt::Probe probe({.seccomp = false});  // the workers' allocations; joined before it ends
    {
      typename Pool::Options o;
      o.workers = p - 1;
      o.controls = bdsmtest::pool::all_controls(170U + static_cast<std::uint64_t>(p));
      o.probe = &probe;
      Pool strings(o);
      Pool board({.workers = q, .controls = bdsmtest::pool::all_controls(180U + static_cast<unsigned>(p))});
      bdsmtest::Watchdog wd("the live piano through jobs", [&strings](std::FILE* f) { strings.dump(f); });
      play_on<OnLiveBoard, typename Pool::Wait>(
          *live_of(kTwelve, 1 + p % 2, p, q + 1), strings, p, 190U + static_cast<std::uint64_t>(p),
          [&wd] { wd.tick(); }, p % 2 == 0 ? Music::dense : Music::with_rests,
          [&](Live& b) {
            REQUIRE(b->bind_board_executor<typename Pool::Wait>(board) == Status::ok);
            b->set_board_participants(q + 1);
            b.beside = &board;
          });
      CHECK((strings.quiesced() && board.quiesced()));  // the bound piano is gone
      for (int w = 1; w < p; ++w)
        for (std::size_t k = 0; k < 3; ++k)
          in_phase[k] += strings.counts(w).phase_units[k].load(std::memory_order_relaxed);
      for (int w = 1; w <= q; ++w) passes += board.counts(w).units.load(std::memory_order_relaxed);
    }
    for (int w = 1; w < p; ++w) {
      INFO(probe.describe(w));
      const bdsmtest::rt::ThreadCounts c = probe.counts(w);
      CHECK(c.regions > 0);
      if (bdsmtest::rt::Probe::counts_allocations()) CHECK((c.allocations == 0 && c.frees == 0));
    }
  }
  CHECK((in_phase[0] > 0 && in_phase[1] > 0 && in_phase[2] > 0));
  CHECK(passes > 0);
}

// Claim: a job on the live board leaves the serial piano's bits in every order in which its threads can share
// it. Method: every_order() of a few samples about a block's edge, two threads with two turns taken (one
// under a sanitizer): two struck keys whose strings close and open their blocks, a hammer that is caught just
// before the edge, a job of a single sample. Exact.
TEST_CASE("live piano: a few samples have the serial piano's bits in every order",
          "[piano][live][job][turns]") {
  constexpr int kTwo = bdsm::t21::kSanitized ? 1 : 2;
  const auto spec = live_of({48, 60, 84}, 1, 2);
  every_order<OnLiveBoard>("the live board, two blows across an edge", *spec, two_blows(), 15, 3, 2, kTwo);
  every_order<OnLiveBoard>("the live board, a block's first sample", *spec, two_blows(), 16, 1, 2, kTwo);
  const auto [script, at] = caught_before_an_edge<OnLiveBoard>(*spec);
  REQUIRE_FALSE(script.empty());
  every_order<OnLiveBoard>("the live board, a hammer caught before an edge", *spec, script, at - 1, 5, 2, 1);
}

// Claim: the same over whole performances, in orders that a seed draws, in which workers come late, or not at
// all, or hold a claimed unit until everybody else has finished. Method: play_on() on the turns pool at 2, 3
// and 5 threads, whatever the machine's cores.
TEST_CASE("live piano: a performance has the serial piano's bits in drawn orders",
          "[piano][live][job][turns]") {
  for (const int P : {2, 3, 5}) {
    INFO("P " << P);
    const auto seed = 750U + static_cast<std::uint64_t>(P);
    TurnPool pool(P, std::make_unique<SeededOrder>(seed));
    play_on<OnLiveBoard, TurnWait>(
        *live_of(kTwelve, P % 3, P), pool, P, seed, [] {}, P % 2 == 0 ? Music::dense : Music::with_rests,
        [](Live&) {});
    std::uint64_t by_workers = 0;
    for (int p = 1; p < P; ++p) by_workers += pool.units(p);
    CHECK(by_workers > 1000);
    CHECK(pool.straggler_units() == 0);
  }
}

// ===========================================================================================================
// What it is built from
// ===========================================================================================================

// Claim: a live piano refuses what it cannot be built on, by name: a board that is not ready, one for another
// sample rate, keys without a place on it, the high band and the network, a look-ahead out of range or
// missing where a group of threads is asked for; it needs no more memory than it asks for; a piano whose
// init() failed plays silence and holds no thread, and built again it plays as at first.
TEST_CASE("live piano: what it refuses, and its memory", "[piano][live]") {
  using Piano = OnLiveBoard::Piano;
  const bdsm::LiveBoard& board = OnLiveBoard::board();
  const auto name_of = [&](const bdsm::PianoSpec& s, const bdsm::LiveBoard& b) {
    const char* const f = Piano::invalid_field(s, b);
    return std::string(f == nullptr ? "" : f);
  };
  const auto spec = live_of(kTwelve, 1, 2, 3);
  CHECK(name_of(*spec, board).empty());
  CHECK(name_of(*spec, bdsm::LiveBoard()) == "board");
  {
    auto other = live_of({60, 61}, 0);
    CHECK(name_of(*other, board) == "segment");
    other = live_of({60}, 0);
    other->high_band = true;
    CHECK(name_of(*other, board) == "high_band");
    for (const auto& [ahead, beside, field] :
         {std::tuple{3, 0, "board_ahead"},
          {-1, 0, "board_ahead"},
          {0, 2, "board_ahead"},
          {0, 1, ""},
          {1, -1, "board_participants"},
          {1, bdsm::rt::JobPlan::kMaxParticipants + 1, "board_participants"}}) {
      other = live_of({60}, ahead, 0, beside);
      CAPTURE(ahead, beside);
      CHECK(name_of(*other, board) == field);
    }
  }
  bdsmtest::job::LoneExecutor lone(3);
  auto piano = std::make_unique<Piano>();
  CHECK(piano->bind_board_executor<bdsm::rt::SpinWait>(lone) == Status::not_ready);
  const std::size_t bytes = OnLiveBoard::required_bytes(*spec);
  const std::vector<At> script = {on(0, 60, 100), on(5, 84, 100)};
  std::vector<float> first;
  for (int built = 0; built < 2; ++built) {
    auto arena = std::make_unique<bdsm::HeapArena>(bytes);
    REQUIRE(OnLiveBoard::init(*piano, *arena, *spec) == Status::ok);
    CHECK(arena->used() <= bytes);
    CHECK(bytes - arena->used() < 262144);  // the job's units are counted as many as a phase may have
    REQUIRE(piano->bind_board_executor<bdsm::rt::SpinWait>(lone) == Status::ok);
    REQUIRE(lone.begin_block(1, 3) == Status::ok);
    bdsm::TimedMidi m{};
    m.size = 3, m.bytes[0] = 0x90, m.bytes[1] = 60, m.bytes[2] = 100;
    std::vector<float> out(300);
    piano->process(&m, 1, out.data(), nullptr, 300);
    lone.end_block();
    CHECK(std::any_of(out.begin(), out.end(), [](float x) { return x != 0.0F; }));
    if (built == 0) first = out;
    CHECK(out == first);
    for (const std::size_t room : {bytes / 2, arena->used() - 1}) {
      bdsm::HeapArena small(room);
      CHECK(OnLiveBoard::init(*piano, small, *spec) != Status::ok);
      CHECK_FALSE(piano->ready());
      CHECK(piano->bind_board_executor<bdsm::rt::SpinWait>(lone) == Status::not_ready);
    }
  }
}
