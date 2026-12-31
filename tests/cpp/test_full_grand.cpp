// -- Tests / FullGrand: the piano on the full soundboard, played by the instrument --------------------------
// OBJECT:    engine/full_grand.hpp and engine/mics_in_loop.hpp, through GrandPiano (use_full_board): a small
//            grand of four keys, its movable microphones, a host with buffers of any length, threads that
//            come and go, and another piano in the place of the one that plays.
// INVARIANT: the sound that these cases compare with is made here (ByHand): the full piano without a facade
//            (FullPlayer) under filters that are its ears, and the desk by hand (grand_mics_fixture.hpp).
//            Nothing is read from the disk.
// ENFORCED:  test (these cases); those with threads in the tsan label, RUN_SERIAL (tests/cpp/CMakeLists.txt).
// SEE:       full_grand.hpp and mics_in_loop.hpp (the overviews); grand_full_fixture.hpp (the board);
//            test_grand_microphones.cpp (the same instrument on the small live board, and everything about
//            the desk and the outputs that both have in common); test_full_player.cpp (blocks and buffers).
//
// What could go wrong, and which case would show it:
//
//   a table's rows and the filters' inputs in another order;    "the ears' half and the desk's half agree"
//   the case at another moment than the board, or not as loud
//   the filters in their usual places in the first moments      "the first sample has the right filters"
//   a table that has arrived, and the ears' half that does      "a microphone that moves"
//   not hear of it
//   sound or a parameter that hangs on the host's buffers       "the same bits whatever the blocks"
//   the audio thread and a worker at the same place             "... whatever the threads"
//   a buffer in pieces, for each of which the audio thread      "a buffer is played at once"
//   waits until the workers have come over
//   a parameter that overtakes a note, or the other way round   "a parameter that moves"
//   a player who turns the dampers and never hears it           "dampers and felt are built in"
//   threads that are called for silence; a chord after a        "asleep it wakes nobody"
//   rest, and one thread alone to play it
//   a picture that shows nothing, or that can be heard          "what each partial holds"
//   a click or a wrong first sample when another piano comes    "another piano while it plays"
//   a key that both pianos strike                               "a change in the middle of a buffer"
//   a key that stays down for ever, for its release was lost    "one that is left in the middle of a
//                                                               block", "more messages than there is room
//                                                               for"
//   a piano without ears, on a wrong table, at a wrong rate     "refusals"
//   the table of another soundboard taken for the right one     "which table is whose"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/case_ahead.hpp"
#include "bdsm/assemblies/full_player.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/loop_microphones.hpp"
#include "bdsm/assemblies/loop_sources.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/engine/full_grand.hpp"
#include "bdsm/engine/grand_microphones.hpp"
#include "bdsm/engine/grand_piano.hpp"
#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/junctions/loop_board.hpp"
#include "bdsm/junctions/loop_string.hpp"
#include "bdsm/junctions/loop_strings.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"
#include "bdsm/tables/loop_table.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "block_pool_fixture.hpp"
#include "engine_fixture.hpp"
#include "grand_change_fixture.hpp"
#include "grand_full_fixture.hpp"
#include "grand_live_fixture.hpp"
#include "grand_mics_fixture.hpp"
#include "memory_keeper_fixture.hpp"
#include "realtime_pool_fixture.hpp"
#include "rt_probe.hpp"
#include "watchdog.hpp"

namespace {

using namespace bdsmtest::grand_mics;
using bdsm::engine::FullGrand;
using bdsmtest::engine::cc;
using bdsmtest::engine::note_off;
using bdsmtest::engine::set;
using bdsmtest::grand_change::meantone;
using bdsmtest::grand_change::part;
using bdsmtest::grand_full::full_board;
using bdsmtest::grand_full::full_board_for;
using bdsmtest::grand_full::metal_board;
using bdsmtest::grand_full::of_one_board;
using bdsmtest::grand_live::Alone;
using bdsmtest::grand_live::g_described;
using bdsmtest::grand_live::messages;
using bdsmtest::grand_live::render;
using bdsmtest::rt_pool::rt_participants;
using bdsmtest::rt_pool::rt_timing;

/// The small grand on the full board, with its microphones, ready to play its first sample; with a pool it
/// can be bound to that, and is not yet. In a tuning, or (null) as its tables are.
std::unique_ptr<GrandPiano> on_full(const MicRig& rig = usual_rig(), GrandPiano::SpecOf its_spec = &few_keys,
                                    const bdsm::PianoTuning* tuning = nullptr, RtPool* now = nullptr) {
  return with_microphones(rig, files(), its_spec, tuning, now, nullptr, full_board());
}

/// The same piano without a facade, its four microphones set up by hand. `metal`: with the metal in the bass.
class ByHand : public MicsByHand {
 public:
  ByHand(const MicRig& rig, const Desk& desk, bool metal = false)
      : MicsByHand(rig, desk, metal), small_(board()) {
    // 1. The board; and the strings, tuned as the small live board pulls them.
    const bdsm::PianoSpec& spec = small_.spec;
    REQUIRE(
        (file_.open(metal ? metal_board() : full_board()) == Status::ok && table_.open(file_) == Status::ok));
    room(bdsm::LoopBoard::required_bytes(table_), [&](bdsm::Arena& a) { return board_.init(a, table_); });
    bdsm::HeapArena of_strings(bdsm::PianoStringTable::required_bytes(spec));
    bdsm::PianoStringTable strings;
    REQUIRE(bdsm::make_piano_strings(spec, of_strings, strings) == Status::ok);
    // 2. The filters. A row of the loop is a string's end up and down, or across; it pushes the points that
    //    the string of the same name reads on the small board. With the metal there are rows along the
    //    strings too, and the microphones' own file has the points for all three.
    const int S = table_.counts().strings;
    std::vector<int> point;
    std::vector<double> weight;
    for (int row = 0; row < 2 * S; ++row) {
      const int there = small_.live.string_of(table_.note(row % S), table_.unison(row % S));
      const bdsm::ReadsFour& reads = small_.live.reads(there + row / S * small_.live.strings());
      for (std::size_t k = 0; k < 4; ++k) point.push_back(reads.at[k]), weight.push_back(reads.weight[k]);
    }
    MicFilters::Spec cut = filters();
    if (!metal)
      cut.inputs = 2 * S, cut.points = small_.live.points(), cut.point = point, cut.point_weight = weight;
    REQUIRE(cut.inputs == board_.rows().count());
    room(bdsm::LoopMicrophones::required_bytes(cut, Player::kKept),
         [&](bdsm::Arena& a) { return ears_.init(a, cut, Player::kKept); });
    set_up(ears_.filters(), [&] { ears_.settle(); });
    ears_.settle();  // and now with their delays
    // 3. The piano, whose case is heard where the small board's own microphones stand.
    std::array<bdsm::VirtualMicSpec, 2> places;
    for (int j = 0; j < 2; ++j) {
      const double* const place = small_.live.mic_place_m(std::min(j, small_.live.mics() - 1));
      places[at(j)] = {place[0], place[1], place[2]};
    }
    bdsm::FullPlayerPlan plan;
    plan.piano.piano = &spec, plan.piano.table = &strings, plan.piano.mics = places;
    plan.piano.case_spare = bdsm::CaseAhead::kUsualSpare;
    plan.piano.along = plan.piano.metal = metal;
    // It sleeps when the instrument does. With the metal the sound depends on that, at -78 dB: a string
    // without a pass looks at its stretch in one block of eight, and they are counted only while the piano is
    // awake.
    plan.piano.silent_j = bdsm::LoopSources::silent_energy(spec, table_, spec.output_gain);
    REQUIRE(player_.init(plan, board_, ears_) == Status::ok);
    REQUIRE(player_.delay() == 0);
  }

  /// `samples` samples of `score`.
  Stereo play(const std::vector<Timed>& score, std::uint64_t samples) {
    Heard heard(samples);
    const std::vector<bdsm::TimedMidi> all = messages(score);
    std::size_t next = 0;
    for (std::uint64_t t = 0; t < samples; t += 64) {
      const int n = static_cast<int>(std::min<std::uint64_t>(64, samples - t));
      for (; next < all.size() && static_cast<std::uint64_t>(all[next].offset) < t + 64; ++next) {
        bdsm::TimedMidi m = all[next];
        m.offset -= static_cast<std::int32_t>(t);
        REQUIRE(player_.send(m));
      }
      player_.play(n, 1);
      const std::int64_t first = player_.heard() - n;
      for (int m = 0; m < kMics; ++m) ears_.sound(m, first, n, &heard.board[at(m)][t]);
      for (int j = 0; j < 2; ++j) player_.knocks().sound(j, first, n, &heard.knocks[at(j)][t]);
    }
    CaseHeardAt there;
    for (int j = 0; j < 2; ++j)
      there.distance_m[at(j)] = player_.knocks().noise().description().mic_distance_m[j],
      there.delay[at(j)] = player_.knocks().delay(j);
    return mix(heard, there, small_.spec.mic_gain_per_pa);
  }

 private:
  using Player = bdsm::FullPlayer<bdsm::LoopBoard, bdsm::LoopMicrophones>;

  Alone small_;           ///< the small live board, and the piano's description on it
  bdsm::ModeTable file_;  ///< the full board's table,
  bdsm::LoopTable table_;
  bdsm::LoopBoard board_;       ///< and the board
  bdsm::LoopMicrophones ears_;  ///< the filters
  Player player_;               ///< the piano. The last one, since it uses all the others
};

/// An executor without workers. It writes down for how many threads the last block was opened, and how often
/// work was offered.
struct NoWorkers final : bdsm::rt::Executor {
  int opened = 0;                    ///< of the last block
  int offers = 0;                    ///< since this was set to 0
  std::function<void()> at_offer{};  ///< what a test wants to happen at an offer
  bool at_next = false;              ///< at the next one it does, once
  /// As many as the full piano can use.
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override {
    return FullGrand::kMostThreads;
  }
  /// Every block is opened.
  [[nodiscard]] Status begin_block(std::uint64_t, int participants) noexcept BDSM_NONBLOCKING override {
    opened = participants;
    return Status::ok;
  }
  /// Nothing.
  void end_block() noexcept BDSM_NONBLOCKING override {}
  /// Nobody comes, so the caller does the work.
  [[nodiscard]] Status run(const bdsm::rt::Job& /*j*/, int) noexcept BDSM_NONBLOCKING override {
    ++offers;
    BDSM_POOLS_ESCAPE_BEGIN  // the test's own doing. It is not let go of here, for that may free memory
        if (std::exchange(at_next, false)) at_offer();
    BDSM_POOLS_ESCAPE_END
    return Status::ok;
  }
  /// Nobody is there.
  void quiesce() noexcept override {}
};

/// A message for the coming process().
void push(GrandPiano& grand, std::array<std::uint8_t, 3> m, int offset = 0) {
  REQUIRE(grand.push_midi(m.data(), 3, offset));
}

/// The value of the pedal with this controller, as the piano's keyboard has it; -1: there is none.
int pedal_of(const FullGrand& piano, int controller) {
  const bdsm::ControlSpec& control = piano.spec().control;
  for (int i = 0; i < control.num_pedals; ++i)
    if (control.pedals[i].controller == controller) return piano.control().pedal_value(i);
  return -1;
}

}  // namespace

// ===========================================================================================================
// The sound
// ===========================================================================================================

// Claim: what comes out is the full piano's sound at four microphones, each as loud and as late as the rig,
// the trims and the desk say, and the case with it, by its own ways. The delay of the board's sound is set by
// the ears' half, on whatever thread begins a block, that of the case by the desk's half, on the audio
// thread; so the sum says that the two agree. Method: three settings that between them use each rule for the
// travel times, trims either way, a polarity, one that is off and one that stands elsewhere, against ByHand,
// to a millionth of the loudest sample (the instrument's output is a float).
TEST_CASE("full grand: the ears' half and the desk's half agree", "[grand_piano][full]") {
  MicRig rig = usual_rig();
  Desk desk;
  const int which = GENERATE(0, 1, 2);
  if (which == 1) {  // as far as they stand
    rig.travel = MicTravel::real;
    desk.level_db = {-6.0, 3.5, 0.0, -12.0}, desk.pan = {-0.4, 0.3, 0.0, 1.0};
    desk.trim_ms = {0.0, 0.5, 3.0, 0.0}, rig.stand[0].flipped = true;
  } else if (which == 2) {  // all at once; one would have to come before its string; the case is loud
    rig.travel = MicTravel::aligned;
    rig.stand[2].on = false, rig.stand[1].at.place = {1.2, 0.5, 0.35};
    desk.trim_ms = {0.0, -2.0, 0.0, 7.0}, desk.case_db = 9.0;
  }
  CAPTURE(which);
  const Stereo ref = ByHand(rig, desk).play(performance(), kPerformance);
  const double most = loudest(ref);
  CAPTURE(most);
  REQUIRE((most > 1e-3 && most < 0.8));
  const std::unique_ptr<GrandPiano> grand = on_full(rig);
  CHECK((grand->on_full_board() && !grand->on_live_board() && grand->piano() == nullptr));
  desk.give(*grand);
  CHECK(apart(render(*grand), ref) < 1e-6 * most);
}

/// Hard blows on all four keys, twice, with the pedal, so that the strings stretch. Not so hard that the
/// limiter has to work.
std::vector<Timed> blows() {
  std::vector<Timed> score{cc(0, 64, 127)};
  for (const int round : {0, 1})
    for (std::size_t k = 0; k < kNotes.size(); ++k)
      score.push_back(note_on(40 + 2400 * round + 300 * static_cast<int>(k), kNotes[k], 108));
  return score;
}

/// As long as performance(), but this score.
Stereo render_of(GrandPiano& grand, const std::vector<Timed>& score) {
  const Stereo side{std::vector<float>(kPerformance), std::vector<float>(kPerformance)};
  const auto nothing = [](int /*n*/) {};
  return play(grand, score, side, [] { return 256; }, nothing, nothing);
}

// Claim: a table whose strings' ends have three directions gives the piano the metal in the bass: its strings
// pull along themselves as well, stretch when they are struck hard, and the microphones hear it, whose files
// have to know of it. The sound is that of the parts put together by hand, for hard blows and soft ones, and
// it is another one than without the metal. Method: ByHand with the metal, as above; then the same piano
// without it, whose microphones' files know of it all the same: bit for bit as with files that do not. The
// microphones are 12 dB softer here, so that the limiter stays out of it: with the metal hard blows are loud,
// and made-up microphones are not equally loud everywhere (std::normal_distribution draws other numbers in
// each standard library): the loudest sample was 0.61 with LLVM's and 1.30 with GCC's.
TEST_CASE("full grand: the metal in the bass", "[grand_piano][full]") {
  CHECK((FullGrand::brings_metal(metal_board()) && !FullGrand::brings_metal(full_board())));
  CHECK_FALSE(FullGrand::brings_metal(board()));
  CHECK_FALSE(FullGrand::brings_metal({}));
  Desk desk;
  for (double& level : desk.level_db) level -= 12.0;
  const auto on = [&desk](const std::vector<std::byte>& full, const bdsmtest::MicBytes& its_files) {
    std::unique_ptr<GrandPiano> grand =
        with_microphones(usual_rig(), its_files, &few_keys, nullptr, nullptr, nullptr, full);
    desk.give(*grand);
    return grand;
  };
  for (const std::vector<Timed>& score : {performance(), blows()}) {
    const Stereo ref = ByHand(usual_rig(), desk, true).play(score, kPerformance);
    const double most = loudest(ref);
    CAPTURE(most);
    REQUIRE((most > 1e-3 && most < 0.8));
    const std::unique_ptr<GrandPiano> grand = on(metal_board(), files_with_three());
    REQUIRE((grand->on_full_board() && grand->has_metal() && grand->full_piano()->has_metal()));
    const Stereo metal = render_of(*grand, score);
    CHECK(apart(metal, ref) < 1e-6 * loudest(ref));

    const std::unique_ptr<GrandPiano> without = on(full_board(), files_with_three());
    REQUIRE((without->on_full_board() && !without->has_metal()));
    const Stereo plain = render_of(*without, score);
    check_same(plain, render_of(*on(full_board(), files()), score));
    CHECK(apart(metal, plain) > 1e-3 * loudest(ref));
  }
}

// Claim: a prepare() keeps the piano and its microphones, and a settle() after it makes what a project has
// changed since, in the ears' half as well: a render has the rig from its first sample on. Method: a rig that
// is set between two renders, against an instrument that had it from the beginning, bit for bit.
TEST_CASE("full grand: the first sample has the right filters", "[grand_piano][full]") {
  MicRig rig = usual_rig();
  rig.stand[1].at.place = {1.6, 1.0, 0.3}, rig.stand[2].on = false, rig.travel = MicTravel::real;
  const Stereo ref = render(*on_full(rig));
  const std::unique_ptr<GrandPiano> grand = on_full();
  const FullGrand* const piano = grand->full_piano();
  CHECK(apart(render(*grand), ref) > 1e-3 * loudest(ref));
  grand->set_mic_rig(rig);
  REQUIRE(grand->prepare(kFs, 128) == Status::ok);
  CHECK(grand->full_piano() == piano);  // kept
  REQUIRE(grand->microphones()->settle() == Status::ok);
  check_same(render(*grand), ref);
}

// Claim: a microphone that moves while notes ring is heard at its new place soon after, by a table that the
// ears' half finds in its filters and delays by the rule; then the sound is the one that it would have had
// from the start. Method: a chord that is held; the rig changes after 1/6 s, a helper works between two
// blocks; from 0.3 s later on against ByHand with the new rig from the first sample on.
TEST_CASE("full grand: a microphone that moves", "[grand_piano][full]") {
  const std::vector<Timed> chord{note_on(0, 36, 90), note_on(10, 60, 100), note_on(20, 24, 80)};
  constexpr std::uint64_t kSamples = 30000;
  constexpr std::size_t kChange = 8192, kThere = kChange + 14400;
  MicRig then = usual_rig();
  then.stand[0].at.place = {1.2, 0.5, 0.35};
  then.stand[1].at.aim = {0.3, -1.0, 0.2}, then.stand[1].at.kind = bdsm::output::MicKind::small_cardioid;
  then.stand[2].on = false, then.stand[3].flipped = true;
  const Stereo ref = ByHand(then, Desk{}).play(chord, kSamples);
  const std::unique_ptr<GrandPiano> grand = on_full();
  MicHeard heard;
  for (int m = 0; m < kMics; ++m) (void)grand->microphones()->shown(m, heard);
  const Stereo side{std::vector<float>(kSamples), std::vector<float>(kSamples)};
  std::uint64_t t = 0;
  const Stereo got = play(
      *grand, chord, side, [] { return 256; },
      [&](int n) {
        if (t == kChange) grand->set_mic_rig(then), help(*grand->microphones());
        t += static_cast<std::uint64_t>(n);
      },
      [](int /*n*/) {});
  CHECK(loudest(ref, kThere) > 1e-4);
  CHECK(apart(got, ref, kThere) < 1e-6 * loudest(ref));
  REQUIRE(grand->microphones()->shown(0, heard));
  CHECK((heard.setting.place == then.stand[0].at.place && heard.best));
}

// ===========================================================================================================
// Buffers, threads and the player's parameters
// ===========================================================================================================

/// The performance, and everything that a player can turn while it goes on: at the desk, in the ears' half,
/// in the touch, in the dampers' times and in the pedal, whose curve moves while it is half down.
std::vector<Timed> turned_performance() {
  std::vector<Timed> score = performance();
  score.push_back(set(500, pp::touch_gamma, 1.5F));
  score.push_back(set(777, pp::damper_ramp_max_s, 0.03F));
  score.push_back(set(1000, pp::mic_a1_level_db, -9.0F));
  score.push_back(set(1111, pp::mic_b1_trim_ms, 2.5F));
  score.push_back(cc(1450, 64, 62));
  score.push_back(set(1717, pp::mic_a2_pan, -0.5F));
  score.push_back(set(1900, pp::half_pedal_bite, 0.6F));
  score.push_back(cc(2500, 64, 0));
  score.push_back(set(2801, pp::hammer_speed_max_mps, 5.0F));
  score.push_back(set(3003, pp::mic_b2_mute, 1.0F));
  score.push_back(set(3300, pp::case_noise_level_db, 6.0F));
  bdsmtest::engine::sort_score(score);
  return score;
}

// Claim: the samples do not depend on the host's blocks: the piano's own blocks of 32 begin where its samples
// have all come, and everything that is turned is taken at its sample, also where the piano plays many
// samples at once. Method: turned_performance() in blocks of 512, 2048, 100, 7 and lengths by chance, on the
// main output and the pairs' own.
TEST_CASE("full grand: the same bits whatever the blocks", "[grand_piano][full][identity]") {
  const std::vector<Timed> score = turned_performance();
  const auto in_blocks = [&](auto&& length) {
    const std::unique_ptr<GrandPiano> grand = on_full(usual_rig(), &soft_keys);
    return play_out(*grand, score, kPerformance, kEvery, length, [](std::uint64_t /*t*/) {});
  };
  const Outputs ref = in_blocks([] { return 512; });
  const auto check = [&](const Outputs& got) {
    check_same(got.main, ref.main), check_same(got.own[0], ref.own[0]), check_same(got.own[1], ref.own[1]);
  };
  std::mt19937 rng(3);
  check(in_blocks([] { return 2048; }));
  check(in_blocks([] { return 100; }));
  check(in_blocks([] { return 7; }));
  check(in_blocks([&] { return static_cast<int>(rng() % 300); }));
}

// Claim: nor on the threads: with its blocks on a pool the samples are those of one thread, however many
// threads each buffer has, and workers did some of it; also if somebody looks at the strings between two
// buffers. And a piano that is woken there goes on so in the very next buffer, which has all the threads that
// it may have. Method: the performance in buffers and with numbers of threads by chance, a question behind
// one buffer in three, until a worker has been seen at work; then roused(), against one thread.
TEST_CASE("full grand: the same bits whatever the threads", "[grand_piano][full][identity][tsan]") {
  const int most = rt_participants(FullGrand::kMostThreads);
  if (most < 2) SKIP("one core: no room for a worker");
  const Stereo ref = render(*on_full());
  RtPool pool(most, rt_timing());
  bool realtime = false;
  REQUIRE(bdsmtest::rt_pool::start_workers(pool, most - 1, realtime));
  const std::unique_ptr<GrandPiano> grand = on_full();
  REQUIRE(grand->prepare(kFs, 600, &pool) == Status::ok);
  REQUIRE(grand->bind_executor<RtPool::Wait>(pool) == Status::ok);
  REQUIRE(grand->microphones()->settle() == Status::ok);
  bdsmtest::Watchdog wd = guard("the full piano's threads", pool);
  std::mt19937 rng(29);
  std::array<double, 128> partials{};
  std::uint64_t by_workers = 0;
  const TimeBound on(5.0 * kBoundS * kSlow);
  const Stereo side{std::vector<float>(kPerformance), std::vector<float>(kPerformance)};
  do {
    const Stereo got = play(
        *grand, performance(), side, [&] { return 1 + static_cast<int>(rng() % 600); },
        [&](int /*n*/) {
          grand->set_participants(1 + static_cast<int>(rng() % static_cast<unsigned>(most)));
        },
        [&](int /*n*/) {
          for (std::size_t w = 1; w < at(most); ++w) by_workers += pool.last_block().units[w];
          if (rng() % 3 == 0) (void)grand->partial_energies(60 - bdsm::PianoSpec::kLowestNote, partials);
          wd.tick();
        });
    check_same(got, ref);
    grand->reset();
  } while (by_workers == 0 && on.left());
  CHECK(by_workers > 0);

  grand->set_participants(most);
  const Stereo woken = roused(*grand, [&] {
    CHECK(pool.last_block().participants == most);
    wd.tick();
  });
  CHECK(grand->refused_blocks() == 0);
  grand->linger_for(0.0);
  REQUIRE(grand->prepare(kFs, 512) == Status::ok);  // without it; the pool may go
  check_same(render(*grand), ref);
  const Stereo alone = roused(*on_full(), [] {});
  CHECK(loudest(alone) > 1e-3);
  check_same(woken, alone);
}

// Claim: the piano plays as much of a host's buffer at once as holds nothing but messages. So its threads are
// called once, and the audio thread never waits in between until they have come over. A level of the mix cuts
// the buffer in two; what the piano or its microphones' filters go by also cuts it at the tick behind that.
// More than play_ahead() takes goes in several pieces. Method: how often work is offered to an executor, in
// buffers that begin on a tick and in others.
TEST_CASE("full grand: a buffer is played at once", "[grand_piano][full]") {
  NoWorkers nobody;
  const std::unique_ptr<GrandPiano> grand = on_full();
  REQUIRE(grand->prepare(kFs, 2048, &nobody) == Status::ok);
  REQUIRE(grand->bind_executor<bdsm::rt::SpinWait>(nobody) == Status::ok);
  REQUIRE(grand->microphones()->settle() == Status::ok);
  grand->set_participants(FullGrand::kMostThreads);
  std::vector<float> l(2048), r(2048);
  const auto offers = [&](int n) {
    nobody.offers = 0;
    grand->process(l.data(), r.data(), n);
    return nobody.offers;
  };
  push(*grand, {0x90, 60, 80}, 3), push(*grand, {0x90, 36, 60}, 77), push(*grand, {0x80, 60, 64}, 200);
  CHECK(offers(256) == 1);
  REQUIRE(grand->set_param(pp::output_gain_db, -3.0F, 100));
  CHECK(offers(256) == 2);  // as far as 100, and the rest
  REQUIRE(grand->set_param(pp::touch_gamma, 1.5F, 100));
  CHECK(offers(256) == 3);  // as far as 100, as far as 128, and the rest
  REQUIRE(grand->set_param(pp::mic_a1_trim_ms, 1.0F, 0));
  CHECK(offers(256) == 1);
  CHECK((offers(2048) == 4 && offers(100) == 1 && offers(100) == 1));
  CHECK(grand->sample_time() == 4 * 256 + 2048 + 200);
  CHECK(grand->full_piano()->sample_time() == 4 * 256 + 2048 + 200);
  REQUIRE(grand->prepare(kFs, 512) == Status::ok);  // the executor goes before the instrument
}

// Claim: a parameter acts from its sample on, on the notes behind it and on none before, also if all three
// fall into one block of the piano. Method: the touch curve is changed between two notes. A key struck as
// hard as it goes has the same speed on every curve; so it does not matter when the curve changes before such
// a note or behind it, but it does for the other one. Bit for bit, in buffers of 256 and of 7 samples.
TEST_CASE("full grand: a parameter that moves", "[grand_piano][full]") {
  const auto played = [](std::vector<Timed> score, int block) {
    bdsmtest::engine::sort_score(score);
    const std::unique_ptr<GrandPiano> grand = on_full();
    const Stereo side{std::vector<float>(kPerformance), std::vector<float>(kPerformance)};
    const auto nothing = [](int /*n*/) {};
    return play(*grand, score, side, [block] { return block; }, nothing, nothing);
  };
  // All three lie in the piano's block from 992 to 1023.
  const Timed hard = note_on(1003, 60, 127), soft = note_on(1017, 36, 60);
  const Timed soft_first = note_on(1003, 36, 60), then_hard = note_on(1017, 60, 127);
  const Timed turned = set(1010, pp::touch_gamma, 2.0F), at_once = set(0, pp::touch_gamma, 2.0F);
  for (const int block : {256, 7}) {
    CAPTURE(block);
    const Stereo between = played({hard, turned, soft}, block);
    check_same(between, played({at_once, hard, soft}, block));                     // it is there in time,
    CHECK(apart(between, played({hard, soft}, block)) > 1e-3 * loudest(between));  // it does something,
    check_same(played({soft_first, turned, then_hard}, block),
               played({soft_first, then_hard}, block));  // but not to what was struck before it
  }
}

// Claim: how strong the dampers are and how soft the shifted hammer's felt is are the numbers that a front
// end gives before a prepare(): that one builds the piano anew if one of them has changed, and only then. The
// two parameters by themselves change no bit. Method: how many descriptions were asked for, the numbers in
// the piano's own description, and the performance, in which dampers fall and the left pedal goes down.
TEST_CASE("full grand: dampers and felt are built in", "[grand_piano][full]") {
  const std::unique_ptr<GrandPiano> grand = on_full();
  const Stereo usual = render(*grand);
  const double strength = grand->full_piano()->spec().damper_strength;
  const auto again = [&] {
    g_described = 0;
    REQUIRE(grand->prepare(kFs, 512) == Status::ok);
    REQUIRE(grand->microphones()->settle() == Status::ok);
    return g_described;
  };
  REQUIRE(grand->set_param(pp::damper_strength_scale, 3.0F));
  REQUIRE(grand->set_param(pp::una_corda_felt_scale, 0.3F));
  CHECK(again() == 0);
  check_same(render(*grand), usual);

  grand->use_dampers(3.0F);
  CHECK((again() == 1 && again() == 0));
  CHECK(grand->full_piano()->spec().damper_strength == 3.0 * strength);
  const Stereo damped = render(*grand);
  CHECK(apart(damped, usual) > 1e-4 * loudest(usual));
  grand->use_una_corda(0.3F);
  CHECK((again() == 1 && again() == 0));
  CHECK(grand->full_piano()->spec().una_corda_felt_scale == 0.3);
  CHECK(apart(render(*grand), damped) > 1e-4 * loudest(usual));
  grand->use_dampers(1.0F), grand->use_una_corda(0.6F);
  CHECK(again() == 1);
  check_same(render(*grand), usual);
}

// ===========================================================================================================
// Sleep
// ===========================================================================================================

// Claim: a piano that has fallen silent asks for the audio thread alone, while its microphones ring on and
// afterwards; the buffer in which the next note comes has all its threads; one that is told to stay awake has
// them from the next buffer on, and for as long as that holds; after "all sound off" nothing rings on, not
// even in the microphones. Method: an executor that writes down what each buffer was opened for; a soft,
// short note that dies by its damper, and one that is silenced.
TEST_CASE("full grand: asleep it wakes nobody", "[grand_piano][full]") {
  constexpr int kAll = FullGrand::kMostThreads;
  NoWorkers nobody;
  const std::unique_ptr<GrandPiano> grand = on_full();
  REQUIRE(grand->prepare(kFs, 512, &nobody) == Status::ok);
  REQUIRE(grand->bind_executor<bdsm::rt::SpinWait>(nobody) == Status::ok);
  REQUIRE(grand->microphones()->settle() == Status::ok);
  grand->set_participants(kAll);
  const GrandMicrophones& mics = *grand->microphones();
  std::array<float, 480> l{}, r{};
  const auto next = [&] {
    grand->process(l.data(), r.data(), 480);
    return nobody.opened;
  };
  CHECK((next() == 1 && !mics.awake()));
  push(*grand, {0x90, 60, 20}, 5);
  CHECK((next() == kAll && mics.awake()));
  CHECK(next() == kAll);

  push(*grand, {0x80, 60, 64});
  int blocks = 0, alone = 0;
  while (mics.awake() && blocks < 3000) {
    const bool rested = at_rest(*grand);  // before the block, as the instrument decides it
    const int threads = next();
    REQUIRE((!rested || threads == 1));
    if (rested) ++alone;
    ++blocks;
  }
  CAPTURE(blocks, alone);
  REQUIRE_FALSE(mics.awake());
  CHECK((alone >= 300 && alone <= 400));  // the filters' three seconds and what lies behind them, by 10 ms
  CHECK(next() == 1);
  CHECK(std::all_of(l.begin(), l.end(), [](float x) { return x == 0.0F; }));

  grand->linger_for(std::numeric_limits<double>::infinity());
  CHECK((next() == kAll && !at_rest(*grand)));
  for (int b = 0; b < 15; ++b) REQUIRE(next() == kAll);
  grand->linger_for(0.0);
  int more = 0;
  while (!at_rest(*grand) && more < 15) (void)next(), ++more;
  CHECK((more < 15 && next() == 1));
  push(*grand, {0x90, 36, 80}, 400);
  CHECK(next() == kAll);

  push(*grand, {0xB0, 120, 0});
  CHECK((next() == kAll && at_rest(*grand) && !mics.awake()));  // it falls into this buffer's first block
  CHECK(next() == 1);
  CHECK(std::all_of(l.begin(), l.end(), [](float x) { return x == 0.0F; }));
  REQUIRE(grand->prepare(kFs, 512) == Status::ok);  // the executor goes before the instrument
}

// ===========================================================================================================
// A look at the strings
// ===========================================================================================================

// Claim: a window may ask between two buffers what each partial of a key holds, as on the other boards, also
// in the middle of one of the piano's blocks. It is told of nothing before the first note, nor of a key that
// is not there; afterwards of all that the key's strings hold. And no sample changes by it. Method: a note a
// tenth of a second after its blow, the partials' sum beside the strings' own energy (the strings' ends,
// which have a part in that, hardly move on this board); the performance with a question behind every buffer.
TEST_CASE("full grand: what each partial holds", "[grand_piano][full]") {
  constexpr int kC4 = 60 - bdsm::PianoSpec::kLowestNote;
  std::array<double, 128> said{};
  const auto nothing = [&said](const GrandPiano& grand, int key) {
    said.fill(1.0);
    return grand.partial_energies(key, said) == 0 &&
           std::all_of(said.begin(), said.end(), [](double e) { return e == 0.0; });
  };
  const std::unique_ptr<GrandPiano> grand = on_full();
  CHECK(nothing(*grand, kC4));
  std::array<float, 470> l{}, r{};
  push(*grand, {0x90, 60, 90});
  for (int b = 0; b < 10; ++b) grand->process(l.data(), r.data(), 470);
  const int partials = grand->partial_energies(kC4, said);
  const bdsm::LoopStrings& strings = grand->full_piano()->player().piano().strings();
  const int key = grand->full_piano()->player().piano().key_of(60);
  REQUIRE((key >= 0 && !strings.struck(key) && strings.strings_of(key) == 3));
  double all = 0.0, own = 0.0;
  for (const double e : said) all += e;
  for (int i = 0; i < 3; ++i) {
    const bdsm::LoopString& string = strings.string(strings.first_string(key) + i);
    CHECK((string.partials() == partials && !string.asleep()));
    own += string.energy(0) + string.energy(1);
  }
  INFO("the partials hold " << all << " J, the strings " << own << " J");
  CHECK((own > 1e-6 && std::fabs(all - own) < 0.01 * own));
  CHECK((said[0] > 0.0 && said[at(partials)] == 0.0));
  CHECK(nothing(*grand, kC4 + 2));

  const std::unique_ptr<GrandPiano> asked = on_full();
  const Stereo side{std::vector<float>(kPerformance), std::vector<float>(kPerformance)};
  check_same(play(
                 *asked, performance(), side, [] { return 100; }, [](int /*n*/) {},
                 [&](int /*n*/) { (void)asked->partial_energies(kC4, said); }),
             render(*on_full()));
}

// ===========================================================================================================
// Another piano, and messages that must not be lost
// ===========================================================================================================

/// The usual microphones on an instrument that was built in this tuning (null: as its tables are).
std::unique_ptr<GrandPiano> in_tuning(const bdsm::PianoTuning* tuning) {
  return on_full(usual_rig(), &few_keys, tuning);
}

// Claim: when another piano takes the place of the one that plays, the old one fades with all that its
// microphones still hear, and the new one has from its first sample on the bits of an instrument that was
// prepared with that tuning. Method: change_and_compare(), in blocks of 100 and of lengths by chance.
TEST_CASE("full grand: another piano while it plays", "[grand_piano][full][change]") {
  std::mt19937 rng(41);
  const bool by_chance = GENERATE(false, true);
  CAPTURE(by_chance);
  change_and_compare([](const bdsm::PianoTuning* tuning) { return in_tuning(tuning); },
                     [&] { return by_chance ? 1 + static_cast<int>(rng() % 300) : 100; });
}

// Claim: a change that is asked for while the piano plays a buffer at once begins when that buffer is out, as
// if it had been asked for behind it; and a key that has gone down in the buffer is not struck a second time
// on the new piano. Method: a front end that asks at the moment when the buffer's messages have been sent and
// the threads are called, and one that asks after the buffer: the same bits.
TEST_CASE("full grand: a change in the middle of a buffer", "[grand_piano][full][change]") {
  const bdsm::PianoTuning low = bdsmtest::grand_change::meantone(415.0);
  const auto played = [&](bool within) {
    NoWorkers nobody;
    const std::unique_ptr<GrandPiano> grand = on_full();
    REQUIRE(grand->prepare(kFs, 512, &nobody) == Status::ok);
    REQUIRE(grand->bind_executor<bdsm::rt::SpinWait>(nobody) == Status::ok);
    REQUIRE(grand->microphones()->settle() == Status::ok);
    grand->set_participants(FullGrand::kMostThreads);
    GrandPiano::Made made;
    REQUIRE(GrandPiano::make(grand->order(&low), made) == Status::ok);
    Stereo out;
    std::array<float, 512> l{}, r{};
    const auto run = [&](int buffers) {
      for (int b = 0; b < buffers; ++b) {
        grand->process(l.data(), r.data(), 512);
        out.l.insert(out.l.end(), l.begin(), l.end()), out.r.insert(out.r.end(), r.begin(), r.end());
      }
    };
    push(*grand, {0x90, 36, 90}, 10);
    run(1);
    Status asked = Status::not_ready;
    nobody.at_offer = [&] { asked = grand->ask_for(made); };
    nobody.at_next = within;
    push(*grand, {0x90, 60, 100}, 300);
    run(1);
    if (!within) asked = grand->ask_for(made);
    REQUIRE((asked == Status::ok && !grand->has_left()));
    int waited = 0;
    while (!grand->has_left() && waited < 10) run(1), ++waited;
    CHECK(waited == 3);  // the fade's 1,440 samples, and the tick behind them
    REQUIRE(grand->change(made) == Status::ok);
    made.drop();
    push(*grand, {0x90, 100, 90}, 5);
    run(4);
    REQUIRE(grand->prepare(kFs, 512) == Status::ok);  // the executor goes before the instrument
    return out;
  };
  check_same(played(true), played(false));
}

// Claim: a front end's thread may change the piano while a pool's threads play it and another thread makes
// tables for a microphone that moves; in the end the instrument is one that was prepared with the last
// tuning. Method: changed_beside_threads(), three changes; the two notes at its end sound as on an instrument
// that has never been changed.
TEST_CASE("full grand: another piano while threads play", "[grand_piano][full][change][tsan]") {
  const int most = rt_participants(FullGrand::kMostThreads);
  if (most < 2) SKIP("one core: no room for a worker");
  RtPool pool(most, rt_timing());
  bool realtime = false;
  REQUIRE(bdsmtest::rt_pool::start_workers(pool, most - 1, realtime));
  const std::unique_ptr<GrandPiano> grand = on_full(usual_rig(), &few_keys, nullptr, &pool);
  REQUIRE(grand->bind_executor<RtPool::Wait>(pool) == Status::ok);
  const bdsm::PianoTuning low = meantone(415.0), high = meantone(443.0);
  const std::array<const bdsm::PianoTuning*, 3> tunings{&low, &high, &low};
  const ChangedLive got = changed_beside_threads(*grand, pool, most, 1, tunings);
  REQUIRE((got.done && got.failed == 0));
  CHECK((grand->has_tuning(&low) && grand->refused_blocks() == 0));

  const Stereo side{std::vector<float>(kTwoNotes), std::vector<float>(kTwoNotes)};
  const Stereo want = play(
      *in_tuning(&low), {note_on(0, 60, 70), note_on(0, 24, 80)}, side, [] { return 512; }, [](int /*n*/) {},
      [](int /*n*/) {});
  const Stereo heard = part(got.out, got.strike, got.strike + kTwoNotes);
  INFO("the loudest sample " << loudest(want) << ", the largest difference " << apart(heard, want));
  CHECK(loudest(want) > 1e-3);
  CHECK(apart(heard, want) < 1e-4 * loudest(want));
  REQUIRE(grand->prepare(kFs, 512) == Status::ok);  // without it; the pool may go
}

// Claim: a piano that is left in the middle of one of its blocks gives back what a host has sent it and it
// has not come to, and the next piano gets that before whatever has come since: a key's strike before its
// release. Method: a pedal and a note at samples 3 and 5 of a block of 32, of which only 30 have come when
// the change is made; in between it was asked for, and the key let go or not. Which keys and pedals are down
// in the new piano says who came first.
TEST_CASE("full grand: one that is left in the middle of a block", "[grand_piano][full][change]") {
  const bool released = GENERATE(false, true);
  CAPTURE(released);
  const std::unique_ptr<GrandPiano> grand = on_full();
  const bdsm::PianoTuning low = meantone(415.0);
  GrandPiano::Made made;
  REQUIRE(GrandPiano::make(grand->order(&low), made) == Status::ok);
  std::array<float, 480> l{}, r{};
  push(*grand, {0xB0, 64, 90}, 3), push(*grand, {0x90, 60, 80}, 5);
  grand->process(l.data(), r.data(), 20);
  REQUIRE(grand->ask_for(made) == Status::ok);
  if (released) push(*grand, {0x80, 60, 64});
  grand->process(l.data(), r.data(), 10);
  REQUIRE_FALSE(grand->has_left());
  REQUIRE(grand->change_now(made) == Status::ok);
  double most = 0.0;
  for (int b = 0; b < 10; ++b) {
    grand->process(l.data(), r.data(), 480);
    for (const float x : l) most = std::max(most, std::fabs(static_cast<double>(x)));
  }
  FullGrand& piano = *grand->full_piano();
  piano.finish();
  CHECK((grand->has_tuning(&low) && most > 1e-4));
  CHECK(piano.control().key_down(60) == !released);
  CHECK(pedal_of(piano, 64) == 90);
}

// Claim: if more comes at once than the piano's ring holds, nothing hangs: every key and pedal goes up as
// soon as there is room, for a release may have been among it; and the player's numbers are said again.
// Method: a key and a pedal that are down, 5,000 messages that nobody listens to for the same sample, behind
// them the key's release and a new touch, which find no room; a second later a note as on any piano.
TEST_CASE("full grand: more messages than there is room for", "[grand_piano][full]") {
  const std::unique_ptr<GrandPiano> grand = on_full();
  FullGrand& piano = *grand->full_piano();
  std::array<float, 480> l{}, r{};
  push(*grand, {0xB0, 64, 127}), push(*grand, {0x90, 60, 80}, 5);
  grand->process(l.data(), r.data(), 480);
  piano.finish();
  REQUIRE((piano.control().key_down(60) && pedal_of(piano, 64) == 127));
  bdsm::TimedMidi wheel;
  wheel.size = 3, wheel.bytes[0] = 0xB0, wheel.bytes[1] = 1;
  static_assert(5000 > FullGrand::Player::kMostWaiting);
  for (int i = 0; i < 5000; ++i) piano.process(&wheel, 1, nullptr, nullptr, 0);
  push(*grand, {0x80, 60, 64});
  REQUIRE(grand->set_param(pp::touch_gamma, 2.0F));
  for (int b = 0; b < 3; ++b) grand->process(l.data(), r.data(), 480);
  piano.finish();
  CHECK(piano.player().lost() > 5000 - FullGrand::Player::kMostWaiting);
  CHECK((!piano.control().key_down(60) && pedal_of(piano, 64) == 0));
  CHECK(piano.control().params().touch.gamma == 2.0);
  push(*grand, {0x90, 36, 80});
  grand->process(l.data(), r.data(), 480);
  piano.finish();
  CHECK(piano.control().key_down(36));
}

// ===========================================================================================================
// Which files, and the memory
// ===========================================================================================================

// Claim: a keeper has all that the audio thread reads: the board, the piano, the player's ring and the object
// with the keys' states, and the three blocks of the microphones. A prepare that keeps the piano leaves them
// there; another piano brings four new ones; and on the small live board there are its five. Method: a keeper
// that writes down what it has.
TEST_CASE("full grand: what it plays with is kept in place", "[grand_piano][full][change][kept]") {
  bdsmtest::NotingKeeper keeper;
  {
    const std::unique_ptr<GrandPiano> grand = on_full();
    grand->keep_memory(&keeper);
    REQUIRE(keeper.holds.size() == 7);
    CHECK((keeper.holds.contains(grand->full_piano()) && keeper.holds.contains(grand->microphones())));
    const std::map<const void*, std::size_t> before = keeper.holds;
    REQUIRE(grand->prepare(kFs, 64) == Status::ok);
    CHECK(keeper.holds == before);
    const bdsm::PianoTuning low = meantone(415.0);
    GrandPiano::Made made;
    REQUIRE(GrandPiano::make(grand->order(&low), made) == Status::ok);
    REQUIRE(grand->change_now(made) == Status::ok);
    made.drop();
    CHECK((keeper.holds.size() == 7 && keeper.holds.contains(grand->full_piano())));
    int stayed = 0;
    for (const auto& block : keeper.holds) stayed += before.contains(block.first) ? 1 : 0;
    CHECK(stayed == 3);  // the new piano was made beside the old one, so it lies elsewhere

    grand->use_full_board({});
    REQUIRE(grand->prepare(kFs, 512) == Status::ok);
    CHECK((grand->on_live_board() && keeper.holds.size() == 5));
  }
  CHECK((keeper.holds.empty() && keeper.wrong == 0));
}

// Claim: the full board is refused without the small live board, from which it has its pitch, and without the
// microphones' files, since nobody would hear it; half a file, a table for another sample rate and one for
// other strings are refused as well. With what it needs it plays, at its own rate; and without its table the
// small live board does, as ever. How many threads each of them wants is known before the prepare(). Method:
// one instrument that is given one thing after the other.
TEST_CASE("full grand: refusals", "[grand_piano][full]") {
  const std::vector<std::byte>& good = full_board();
  GrandPiano grand(&few_keys);
  CHECK((grand.threads_ahead() == 0 && grand.threads_needed() == 1 && grand.threads_best() == 0));
  grand.use_full_board(good);
  CHECK((grand.threads_ahead() == 0 && grand.threads_needed() == 5 && grand.threads_best() == 6));
  CHECK(grand.prepare(kFs, 512) == Status::invalid_argument);  // no small board
  grand.use_live_board(board());
  CHECK((grand.threads_ahead() == 0 && grand.threads_needed() == 5 && grand.threads_best() == 6));
  CHECK(grand.prepare(kFs, 512) == Status::invalid_argument);  // no microphones
  CHECK_FALSE(grand.prepared());
  grand.use_microphones(files().board, files().air);
  CHECK(grand.prepare(44100.0, 512) == Status::invalid_argument);  // another rate
  grand.use_full_board(std::span(good).first(good.size() / 2));
  CHECK(grand.prepare(kFs, 512) == Status::invalid_argument);
  const std::vector<std::byte> three_keys = full_board_for(std::array{24, 36, 60});
  grand.use_full_board(three_keys);
  CHECK(grand.prepare(kFs, 512) == Status::invalid_argument);
  grand.use_full_board(metal_board());  // whose metal these microphones' files do not know
  CHECK((grand.prepare(kFs, 512) == Status::invalid_argument && !grand.has_metal()));

  std::array<float, 480> l{}, r{};
  const auto sounds = [&](double rate) {
    if (grand.prepare(rate, 512) != Status::ok || grand.microphones()->settle() != Status::ok) return false;
    REQUIRE(grand.set_param(pp::output_gain_db, static_cast<float>(kOutputDb)));
    push(grand, {0x90, 60, 80});
    double most = 0.0;
    for (int b = 0; b < 5; ++b) {
      grand.process(l.data(), r.data(), 480);
      for (const float x : l) most = std::max(most, std::fabs(static_cast<double>(x)));
    }
    return most > 1e-4;
  };
  const std::vector<std::byte> slower = full_board_for(kNotes, 44100.0);
  grand.use_full_board(slower);
  CHECK((sounds(44100.0) && grand.on_full_board()));
  grand.use_full_board(good);
  CHECK((sounds(kFs) && grand.on_full_board()));

  grand.use_full_board({});
  CHECK((grand.threads_ahead() == GrandPiano::kThreadsAhead && grand.threads_best() == 0));
  REQUIRE(grand.prepare(kFs, 512) == Status::ok);
  CHECK((grand.on_live_board() && !grand.on_full_board() && grand.full_piano() == nullptr));
  REQUIRE(grand.microphones()->settle() == Status::ok);
  grand.reset();
  check_same(render(grand), render(*with_microphones()));
}

// Claim: a table in blocks is known by its numbers for the one of a given small live board and a given
// sample rate, and of any other it is said what is wrong. Method: a made pair of one board; then the same for
// another rate, with another soundboard, the last of whose modes is off by one bit, with the small board's
// own table in its place, half of it, nothing, one with a number that cannot be; and no small board.
TEST_CASE("full grand: which table is whose", "[grand_piano][full]") {
  const std::vector<std::byte> ours = of_one_board(full_board(), board());
  const auto wrong = [](std::span<const std::byte> full, std::span<const std::byte> live, double rate_hz) {
    const char* const what = FullGrand::misfit(full, live, rate_hz);
    return std::string(what == nullptr ? "nothing" : what);
  };
  /// Where the file's numbers of that name begin.
  const auto place_of = [](std::span<const std::byte> file, const char* name) {
    bdsm::ModeTable table;
    REQUIRE(table.open(file) == Status::ok);
    return static_cast<std::size_t>(table.find(name).first - file.data());
  };
  CHECK(wrong(ours, board(), kFs) == "nothing");
  CHECK(wrong(ours, board(), 44100.0) == "block.rate_hz");
  CHECK(wrong(full_board(), board(), kFs) == "mode.freq_hz");
  std::vector<std::byte> near = board();
  bdsm::ModeTable small;
  REQUIRE(small.open(near) == Status::ok);
  const std::size_t modes = small.find("mode.freq_hz").rows;
  near[place_of(near, "mode.freq_hz") + (modes - 1) * sizeof(double)] ^= std::byte{1};
  CHECK(wrong(ours, near, kFs) == "mode.freq_hz");
  CHECK(wrong(board(), board(), kFs) == "block.samples");
  CHECK(wrong(std::span(ours).first(ours.size() / 2), board(), kFs) == "the file");
  CHECK((wrong({}, board(), kFs) == "the file" && wrong(ours, {}, kFs) == "mode.freq_hz"));
  std::vector<std::byte> bad = ours;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  std::memcpy(bad.data() + place_of(bad, "mode.decay_per_s"), &nan, sizeof nan);
  CHECK(wrong(bad, board(), kFs) == "mode.decay_per_s");
}

// Claim: nothing that the audio thread calls allocates: notes, everything that can be turned, a rig that
// changes with new tables, a look at the strings, a reset, another piano that is taken up. Method: T5's hook
// on operator new; the helper and the front end work while the hook doesn't watch.
TEST_CASE("T5 full grand: no allocation on the audio thread", "[grand_piano][full][rt][T5]") {
  const std::unique_ptr<GrandPiano> grand = on_full();
  const bdsm::PianoTuning low = meantone(415.0);
  GrandPiano::Made made;
  REQUIRE(GrandPiano::make(grand->order(&low), made) == Status::ok);
  std::array<std::array<float, 256>, 2 + 2 * std::size_t{kOwn}> room{};
  bdsm::engine::BlockBuffers io{.out_l = room[0].data(), .out_r = room[1].data()};
  for (std::size_t j = 0; j < std::size_t{kOwn}; ++j)
    io.further[j] = {room[2 + 2 * j].data(), room[3 + 2 * j].data()};
  MicRig rig = usual_rig();
  std::array<double, 128> partials{};
  bool changed = false;
  bdsmtest::rt::g_allocs = 0;
  for (int b = 0; b < 90; ++b) {
    if (b % 20 == 7) {
      rig.stand[at(b / 20 % kMics)].at.place.z += 0.1, rig.stand[3].on = !rig.stand[3].on;
      grand->set_mic_rig(rig);
      help(*grand->microphones());
    }
    if (b == 50) REQUIRE(grand->ask_for(made) == Status::ok);
    if (!changed && grand->has_left()) {
      REQUIRE(grand->change(made) == Status::ok);
      changed = true;
    }
    bdsmtest::rt::g_watch = true;
    const std::array<std::uint8_t, 3> on{0x90, static_cast<std::uint8_t>(kNotes[at(b % 4)]),
                                         static_cast<std::uint8_t>(b % 3 == 2 ? 0 : 80)};
    (void)grand->push_midi(on.data(), 3, (b * 37) % 256);
    const int index = b % pp::count;
    (void)grand->set_param(index, bdsm::engine::piano::kParams[at(index)].def * 0.9F, 60);
    if (b % 16 == 3) grand->linger_for(b % 32 == 3 ? 1.0 : 0.0);
    grand->process(io, 256);
    (void)grand->partial_energies(kNotes[at(b % 4)] - bdsm::PianoSpec::kLowestNote, partials);
    if (b == 30) grand->reset();
    bdsmtest::rt::g_watch = false;
  }
  CHECK((bdsmtest::rt::g_allocs.load() == 0 && changed && grand->has_tuning(&low)));
}
