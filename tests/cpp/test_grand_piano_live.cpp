// -- Tests / GrandPiano on the live soundboard: against the live piano alone --------------------------------
// OBJECT:    GrandPiano::use_live_board (engine/grand_piano.hpp): that a host hears the live piano's own
//            samples through the facade, on one thread and on two groups of them; when the board changes and
//            when the piano is kept; what it says to a table that is none; how it tells whose table one is
//            (misfit); and what it asks of the memory.
// INVARIANT: the piano these cases compare with is built and played here, with no part of the facade in it
//            (grand_live_fixture.hpp); the board is made up for the strings of a few keys; every wait
//            for a thread is bounded, and a case that runs a pool does so under the watchdog.
// ENFORCED:  test (these cases); those with threads in the tsan label, RUN_SERIAL (tests/cpp/CMakeLists.txt).
// SEE:       grand_piano.hpp ("The live soundboard"); test_grand_piano.cpp (everything that does not depend
//            on the board: the levels, the parameters, sleep); test_piano_live.cpp (whether the live piano
//            itself is right); test_engine_jobs.cpp (the facade's second group).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numeric>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/piano_params.hpp"

#include "block_pool_fixture.hpp"
#include "engine_fixture.hpp"
#include "grand_full_fixture.hpp"
#include "grand_live_fixture.hpp"
#include "realtime_pool_fixture.hpp"
#include "rt_probe.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::Status;
using bdsm::engine::GrandPiano;
using bdsmtest::block_pool::guard;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::TimeBound;
using bdsmtest::engine::cc;
using bdsmtest::engine::first_difference;
using bdsmtest::engine::kFs;
using bdsmtest::engine::note_off;
using bdsmtest::engine::note_on;
using bdsmtest::engine::play;
using bdsmtest::engine::Stereo;
using bdsmtest::engine::Timed;
using bdsmtest::grand_live::Alone;
using bdsmtest::grand_live::board;
using bdsmtest::grand_live::board_for;
using bdsmtest::grand_live::check_same;
using bdsmtest::grand_live::few_keys;
using bdsmtest::grand_live::g_described;
using bdsmtest::grand_live::kNotes;
using bdsmtest::grand_live::kPerformance;
using bdsmtest::grand_live::messages;
using bdsmtest::grand_live::performance;
using bdsmtest::grand_live::render;
using bdsmtest::rt_pool::kBoundS;
using bdsmtest::rt_pool::rt_participants;
using bdsmtest::rt_pool::rt_timing;
using bdsmtest::rt_pool::RtPool;
namespace pp = bdsm::engine::piano::param;

/// The performance on the live piano alone, in one call: what the cases compare with.
Stereo alone(const std::vector<std::byte>& file) {
  const Alone by_itself(file);
  const std::vector<bdsm::TimedMidi> events = messages(performance());
  Stereo out{std::vector<float>(kPerformance), std::vector<float>(kPerformance)};
  by_itself.piano->process(events.data(), static_cast<int>(events.size()), out.l.data(), out.r.data(),
                           static_cast<int>(kPerformance));
  return out;
}

}  // namespace

// ===========================================================================================================
// The samples, and which board they come from
// ===========================================================================================================

// Claim: given a live board's table, the instrument plays the live piano: its own samples, bit for bit,
// whatever the host's blocks; the level of the high band, which this board doesn't have, moves nothing.
// Method: a performance through the facade in three block sizes, and through a live piano alone in one call.
TEST_CASE("GrandPiano, live: the live piano's own samples", "[grand_piano][live]") {
  GrandPiano grand(&few_keys);
  CHECK((grand.threads_ahead() == 0 && grand.threads_needed() == 1));
  grand.use_live_board(board());
  CHECK(grand.threads_ahead() == GrandPiano::kThreadsAhead);
  CHECK(grand.threads_needed() == GrandPiano::kThreadsNeeded);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  REQUIRE((grand.on_live_board() && grand.piano() == nullptr && grand.live_piano() != nullptr));
  const Stereo ref = alone(board());
  for (const int block : {512, 100, 7}) {
    INFO("blocks of " << block);
    check_same(render(grand, block), ref);
    grand.reset();
  }
  REQUIRE(grand.set_param(pp::high_band_level_db, 12.0F));
  check_same(render(grand), ref);
}

// Claim: the board is chosen at a prepare: another table, or none, is another piano from the next one on and
// not before; a prepare for the same board, rate and dampers keeps the piano, and one for stronger dampers
// builds another, since theirs are the partials of its damped strings. A table that is none, or one that has
// no place for some string, is refused, and the instrument is silent until a prepare succeeds. Method: the
// samples of each piano against a new instrument's, and how many descriptions were asked for.
TEST_CASE("GrandPiano, live: the board changes at a prepare", "[grand_piano][live]") {
  GrandPiano plain(&few_keys);
  REQUIRE(plain.prepare(kFs, 512) == Status::ok);
  const Stereo simplified = render(plain);
  const Stereo live = alone(board());
  const std::vector<std::byte> other_file = board_for(kNotes, 4);
  const Stereo other = alone(other_file);
  CHECK(first_difference(live.l, simplified.l) < live.l.size());
  CHECK(first_difference(live.l, other.l) < live.l.size());

  GrandPiano grand(&few_keys);
  g_described = 0;
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  grand.use_live_board(board());
  CHECK_FALSE(grand.on_live_board());  // the piano there is plays on
  check_same(render(grand), simplified);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  check_same(render(grand), live);
  REQUIRE(grand.prepare(kFs, 128) == Status::ok);
  CHECK(g_described == 2);  // kept
  check_same(render(grand), live);
  grand.use_dampers(2.0F);
  REQUIRE(grand.prepare(kFs, 128) == Status::ok);
  CHECK((g_described == 3 && grand.live_piano()->spec().own_partials_strength == 2.0));
  grand.use_dampers(1.0F);
  grand.use_live_board(other_file);
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  check_same(render(grand), other);
  // Tables that are none.
  std::vector<std::byte> damaged = board();
  damaged.resize(damaged.size() / 2);
  constexpr std::array<int, 3> kFewer{24, 36, 60};
  const std::vector<std::byte> fewer = board_for(kFewer, 3);
  const std::vector<std::byte> noise(1000, std::byte{7});
  for (const std::span<const std::byte> bad :
       {std::span<const std::byte>(damaged), std::span<const std::byte>(fewer),
        std::span<const std::byte>(noise)}) {
    grand.use_live_board(bad);
    CHECK(grand.prepare(kFs, 512) != Status::ok);
    CHECK_FALSE((grand.prepared() || grand.on_live_board()));
    std::array<float, 64> l{1.0F};
    std::array<float, 64> r{1.0F};
    grand.process(l.data(), r.data(), 64);
    CHECK((l[0] == 0.0F && r[0] == 0.0F));
  }
  grand.use_live_board({});
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  check_same(render(grand), simplified);
  g_described = 0;
  grand.use_live_board({});  // the simplified one it has
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK(g_described == 0);
}

// Claim: misfit() says which of the two pianos a live board's table is for. It has a place for each string of
// that one and for no other string, in the order of the keys; what is no such table, it names. Method: made
// boards with the places of either piano's 88 keys, one of them without the last key's; half a file, one with
// nothing in it, and a table in blocks.
TEST_CASE("GrandPiano, live: which piano a board is for", "[grand_piano][live]") {
  constexpr auto kSmaller = bdsm::PianoModel::grand_211, kLarger = bdsm::PianoModel::grand_274;
  std::array<int, bdsm::PianoSpec::kKeys> keys{};
  std::iota(keys.begin(), keys.end(), bdsm::PianoSpec::kLowestNote);
  const std::vector<std::byte> smaller = board_for(keys, 3), larger = board_for(keys, 3, kLarger);
  CHECK(GrandPiano::misfit(smaller, kSmaller) == nullptr);
  CHECK(GrandPiano::misfit(larger, kLarger) == nullptr);
  const auto named = [](std::span<const std::byte> file, bdsm::PianoModel model) {
    const char* const what = GrandPiano::misfit(file, model);
    return std::string(what != nullptr ? what : "nothing");
  };
  CHECK(named(smaller, kLarger) == "string.note");
  CHECK(named(larger, kSmaller) == "string.note");
  const std::vector<std::byte> shorter = board_for(std::span(keys).first(keys.size() - 1), 3);
  CHECK(named(shorter, kSmaller) == "string.note");
  CHECK(named(board(), kSmaller) == "string.note");  // four keys
  CHECK(named(std::span(smaller).first(smaller.size() / 2), kSmaller) == "the file");
  CHECK(named({}, kSmaller) == "the file");
  CHECK(named(bdsmtest::grand_full::full_board(), kSmaller) != "nothing");
}

// ===========================================================================================================
// Two groups of threads
// ===========================================================================================================

// Claim: with the strings on one pool and the board's passes on another the instrument gives the samples it
// gives alone, whatever the blocks and the numbers of threads in either, which may change with every block;
// workers of both did some of it. Asleep it wakes nobody in either. A piano on the simplified board does not
// take the second pool. Method: the performance on two real-time pools, blocks of 1 to 600 samples, against
// the serial render, until both groups' workers have come, for 10 s at most (five times that in a slow
// build); then silence until it sleeps.
TEST_CASE("GrandPiano, live: the same samples on two groups of threads",
          "[grand_piano][live][identity][tsan]") {
  const int cores = rt_participants(5);
  if (cores < 3) SKIP("fewer than three cores: no room for a worker in each group");
  const Stereo ref = alone(board());
  const int first = cores >= 4 ? 3 : 2, second = cores - first + 1;  // the caller is in both
  RtPool now(first, rt_timing());
  RtPool later(second, rt_timing());
  bool realtime = false;
  REQUIRE(bdsmtest::rt_pool::start_workers(now, first - 1, realtime));
  REQUIRE(bdsmtest::rt_pool::start_workers(later, second - 1, realtime));
  GrandPiano grand(&few_keys);
  REQUIRE(grand.prepare(kFs, 600, &now, &later) == Status::ok);
  REQUIRE(grand.bind_executor<RtPool::Wait>(now) == Status::ok);
  CHECK(grand.bind_ahead<RtPool::Wait>(later) == Status::not_ready);  // the simplified board
  grand.use_live_board(board());
  REQUIRE(grand.prepare(kFs, 600, &now, &later) == Status::ok);
  CHECK(grand.bind_ahead<RtPool::Wait>(now) == Status::invalid_argument);
  REQUIRE(grand.bind_executor<RtPool::Wait>(now) == Status::ok);
  REQUIRE(grand.bind_ahead<RtPool::Wait>(later) == Status::ok);
  bdsmtest::Watchdog wd = guard("the live board's threads", later);
  std::mt19937 rng(17);
  std::uint64_t by_first = 0, by_second = 0;
  const auto units = [](const RtPool& pool, int p) {
    std::uint64_t n = 0;
    for (std::size_t w = 1; w < static_cast<std::size_t>(p); ++w) n += pool.last_block().units[w];
    return n;
  };
  const TimeBound on(5.0 * kBoundS * kSlow);
  const Stereo side{std::vector<float>(kPerformance), std::vector<float>(kPerformance)};
  do {
    const Stereo got = play(
        grand, performance(), side, [&] { return 1 + static_cast<int>(rng() % 600); },
        [&](int /*n*/) {
          grand.set_participants(1 + static_cast<int>(rng() % static_cast<unsigned>(first)));
          grand.set_participants_ahead(1 + static_cast<int>(rng() % static_cast<unsigned>(second)));
        },
        [&](int /*n*/) {
          by_first += units(now, first), by_second += units(later, second);
          wd.tick();
        });
    check_same(got, ref);
    REQUIRE(grand.live_piano()->last_job_status() == Status::ok);
    REQUIRE((grand.refused_blocks() == 0 && grand.refused_blocks_ahead() == 0));
    grand.reset();
  } while ((by_first == 0 || by_second == 0) && on.left());
  CHECK(by_first > 0);
  CHECK(by_second > 0);
  // Asleep.
  std::array<float, 480> l{};
  std::array<float, 480> r{};
  grand.set_participants(first), grand.set_participants_ahead(second);
  for (int b = 0; b < 50 && !grand.live_piano()->asleep(); ++b)
    grand.process(l.data(), r.data(), 480), wd.tick();
  REQUIRE(grand.live_piano()->asleep());
  for (int b = 0; b < 10; ++b) {
    grand.process(l.data(), r.data(), 480);
    CHECK((now.last_block().participants == 1 && later.last_block().participants == 1));
    CHECK((now.last_block().wakes == 0 && later.last_block().wakes == 0));
  }
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);  // without either; the pools may go
  check_same(render(grand), ref);
}

// ===========================================================================================================
// Memory
// ===========================================================================================================

// Claim: nothing the audio thread calls allocates on the live board either. Method: T5's hook on operator
// new, over 60 blocks with notes, a pedal, a panic and a reset in them.
TEST_CASE("T5 GrandPiano, live: no allocation on the audio thread", "[grand_piano][live][rt][T5]") {
  GrandPiano grand(&few_keys);
  grand.use_live_board(board());
  REQUIRE(grand.prepare(kFs, 256) == Status::ok);
  std::array<float, 256> l{};
  std::array<float, 256> r{};
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  for (int b = 0; b < 60; ++b) {
    const std::array<std::uint8_t, 3> on{0x90,
                                         static_cast<std::uint8_t>(kNotes[static_cast<std::size_t>(b) % 4]),
                                         static_cast<std::uint8_t>(b % 3 == 2 ? 0 : 80)};
    const std::array<std::uint8_t, 3> control{0xB0, static_cast<std::uint8_t>(b % 20 == 19 ? 120 : 64),
                                              static_cast<std::uint8_t>(b % 2 * 127)};
    (void)grand.push_midi(on.data(), 3, (b * 37) % 256);
    (void)grand.push_midi(control.data(), 3, 11);
    (void)grand.set_param(pp::damper_strength_scale, static_cast<float>(b % 3), 60);
    grand.process(l.data(), r.data(), 256);
    if (b == 30) grand.reset();
  }
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
}
