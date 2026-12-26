// -- Tests / the microphones of a live piano: the forces that they are told, and the threads they share -----
// OBJECT:    Piano::set_listener (piano.hpp) and LiveMicrophones (live_microphones.hpp).
// INVARIANT: what a listener is told is judged by what it does: the board, written out mode by mode in the
//            engine's own bank and pushed with those forces, has to sound as the piano did; the microphones
//            are held against filters that take each string's end by itself, on one thread.
// ENFORCED:  by construction.
// SEE:       live_piano_fixture.hpp (the piano and its board); mic_filters_fixture.hpp (made-up tables);
//            test_mic_filters.cpp (that the filters are right); test_mic_rounds.cpp (their rounds beside the
//            passes); test_piano_live.cpp (the piano).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/live_microphones.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/sync.hpp"

#include "job_fixture.hpp"
#include "live_piano_fixture.hpp"
#include "mic_filters_fixture.hpp"
#include "test_pool.hpp"
#include "watchdog.hpp"

namespace {

using namespace bdsmtest::live_piano;  // NOLINT(google-build-using-namespace): the fixture is this file's
using bdsm::LiveMicrophones;
using bdsm::output::MicFilters;
using bdsm::output::MicPlan;
using bdsmtest::pool::kTsan;

/// i as an index.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

/// Two hands' worth of notes, the pedal down and up again, and dampers that fall: 3,000 samples.
std::vector<At> some_music() {
  return {on(0, 48, 90),     on(5, 84, 110),    on(400, 60, 70),       cc(700, kSustain, 127),
          off(900, 48),      on(1100, 64, 127), cc(1500, kSustain, 0), off(1600, 60),
          on(1777, 60, 100), on(2300, 108, 120)};
}

/// Whoever listens and keeps everything: [sample][seat].
struct Told {
  int seats = 0;
  std::vector<double> forces;
  static void hear(void* self, const double* x) noexcept BDSM_NONBLOCKING {
    auto& told = *static_cast<Told*>(self);
    if (told.next + at(told.seats) <= told.forces.size())
      std::copy_n(x, told.seats, told.forces.begin() + static_cast<std::ptrdiff_t>(told.next));
    told.next += at(told.seats);
  }
  /// To `piano`, for so many samples.
  void listen(Live& piano, int samples) {
    seats = piano->listener_inputs();
    forces.assign(at(seats) * at(samples), std::nan(""));
    next = 0;
    piano->set_listener(&Told::hear, this);
  }
  [[nodiscard]] double of(int sample, int seat) const { return forces[at(sample) * at(seats) + at(seat)]; }
  std::size_t next = 0;  ///< where the next sample's numbers go
};

/// The live board written out mode by mode, at rest, and what its microphones hear of a push at every end.
struct WrittenOut {
  explicit WrittenOut(const bdsm::LiveBoard& b)
      : all(b),
        board(b),
        ends(2 * b.strings()),
        memory(bdsm::ModalBank<double>::required_bytes(all.modes(), ends, 0)) {
    REQUIRE(bank.init(memory, all.modes(), ends, b.fs(), 0) == Status::ok);
    for (int n = 0; n < all.modes(); ++n)
      bank.set_mode(n, n < b.modes() ? b.mode(n) : b.own_mode((n - b.modes()) % b.own_modes()));
    std::vector<double> w(at(all.modes()));
    for (int i = 0; i < ends; ++i) {
      all.weights(i, w.data());
      for (int n = 0; n < all.modes(); ++n) bank.set_weight(i, n, w[at(n)]);
    }
    bank.prepare();
  }
  /// The pressure at microphone `mic` in the sample in which the ends are pushed with e [N].
  double push(const std::vector<double>& e, int mic) {
    std::vector<double> before(at(bank.modes()));
    for (int n = 0; n < bank.modes(); ++n) before[at(n)] = bank.velocity(n);
    bank.free_pass(nullptr);
    bank.apply(e.data());
    double p = 0.0;
    for (int n = 0; n < bank.modes(); ++n)
      p += all.mic_acceleration(mic, n) * (bank.velocity(n) - before[at(n)]) * board.fs() +
           0.5 * all.mic_velocity(mic, n) * (bank.velocity(n) + before[at(n)]);
    return p;
  }
  bdsm::LiveAtEveryString all;
  const bdsm::LiveBoard& board;
  int ends;
  bdsm::HeapArena memory;
  bdsm::ModalBank<double> bank;
};

/// The board's pressure at the first microphone, recorded.
Asked first_pressure() {
  Asked a;
  a.recordings = 1U << kBoard0;
  return a;
}

/// A table of made-up responses for a live piano's microphones: the patterns of the bridges (a pattern moves
/// one run of points), what the filters are made from, and a table for each microphone.
struct MadeMicrophones {
  explicit MadeMicrophones(const bdsm::LiveBoard& b, int mics)
      : plan_memory(MicPlan::required_bytes(mic_fixture::whole())) {
    REQUIRE(plan.init(plan_memory, mic_fixture::whole()) == Status::ok);
    std::mt19937 g(5);
    std::normal_distribution<double> d;
    run.push_back(0);
    for (int k = 0; k < bdsm::LiveBoard::kRuns; ++k)
      if (b.run(k).points > 0) run.push_back(b.run(k).point + b.run(k).points);
    const int patterns = mic_fixture::kPatterns[0], runs = static_cast<int>(run.size()) - 1;
    pattern.assign(at(b.points() * patterns), 0.0);
    for (int q = 0; q < patterns; ++q)
      for (int p = run[at(q % runs)]; p < run[at(q % runs + 1)]; ++p) pattern[at(p * patterns + q)] = d(g);
    spec.plan = &plan, spec.pattern = pattern, spec.run = run;
    spec.mics = mics, spec.tables = mics + 4, spec.most_block = 128;
    for (int m = 0; m < mics; ++m)
      tables.push_back(mic_fixture::table(plan, mic_fixture::response(plan, 40U + static_cast<unsigned>(m))));
  }
  /// Every microphone gets its table, each some samples later than the one before.
  void hand_over(MicFilters& f) const {
    for (int m = 0; m < spec.mics; ++m) {
      const int t = f.borrow();
      REQUIRE(t != MicFilters::kNone);
      std::copy(tables[at(m)].begin(), tables[at(m)].end(), f.numbers(t));
      f.hand_over(t, m, 3.5 * m, 0);
    }
  }
  bdsm::HeapArena plan_memory;
  MicPlan plan;
  std::vector<int> run;
  std::vector<double> pattern;
  MicFilters::Spec spec;  ///< without its inputs and points
  std::vector<std::vector<double>> tables;
};

}  // namespace

// ===========================================================================================================
// What a listener is told
// ===========================================================================================================

// Claim: a listener gets the force of every string's end on the live board after every sample, in the
// samples' order and without a gap, while the piano goes in blocks, while it goes sample by sample, and while
// it sleeps (then zeros). Method: the board written out is pushed with what was told; its sound is the
// piano's own, to 1e-11 of the loudest. Calls of any length; in the second half of the runs the blocks are
// left after every fifth.
TEST_CASE("live microphones: a listener is told the forces of every sample", "[piano][live][mics]") {
  constexpr int kSamples = 3000;
  const bool leaves = GENERATE(false, true);
  Live piano(*live_of(kTwelve, 1), kSamples);
  Told told;
  told.listen(piano, kSamples);
  const std::vector<At> music = some_music();
  std::mt19937 rng(9);
  for (int k = 0, calls = 0; k < kSamples; ++calls) {
    const int n = std::min(kSamples - k, 1 + static_cast<int>(rng() % 90));
    piano.call<false>(music, at(k), n, first_pressure());
    k += n;
    CHECK(told.next == at(k) * at(told.seats));
    if (leaves && calls % 5 == 4) piano->leave_blocks();
  }
  WrittenOut board(OnLiveBoard::board());
  REQUIRE(piano->listener_inputs() >= board.ends);
  std::vector<double> e(at(board.ends));
  double most = 0.0, off = 0.0;
  for (int k = 0; k < kSamples; ++k) {
    for (int i = 0; i < board.ends; ++i) e[at(i)] = told.of(k, piano->seat_of_end(i));
    const double p = board.push(e, 0), q = piano.records[kBoard0 * piano.length + at(k)];
    most = std::max(most, std::fabs(q)), off = std::max(off, std::fabs(p - q));
  }
  CAPTURE(leaves, most, off / most);
  CHECK(most > 0.0);
  CHECK(off < 1e-11 * most);
  // Asleep: still a call for every sample, and nothing in it.
  piano->clear();
  std::vector<float> out(128);
  for (int k = 0; k < 4000 && !piano->asleep(); ++k) piano->process(nullptr, 0, out.data(), nullptr, 128);
  REQUIRE(piano->asleep());
  told.listen(piano, 128);
  piano->process(nullptr, 0, out.data(), nullptr, 128);
  CHECK(told.next == told.forces.size());
  CHECK(std::all_of(told.forces.begin(), told.forces.end(), [](double x) { return x == 0.0; }));
  // Nobody any more.
  piano->set_listener(nullptr, nullptr);
  piano->process(nullptr, 0, out.data(), nullptr, 128);
  CHECK(told.next == told.forces.size());
}

// ===========================================================================================================
// The microphones
// ===========================================================================================================

// Claim: the microphones of a live piano sound as the same filters that take each string's end by itself, at
// the points where it stands on the bridge, worked out at once on one thread: to 1e-12 of the loudest.
TEST_CASE("live microphones: the sound is that of the forces at the strings' ends", "[piano][live][mics]") {
  constexpr int kSamples = 3000, kMics = 3;
  const bdsm::LiveBoard& b = OnLiveBoard::board();
  Live piano(*live_of(kTwelve, 1), kSamples), twin(*live_of(kTwelve, 1), kSamples);
  const MadeMicrophones made(b, kMics);
  // 1. The microphones, on the caller's thread alone.
  bdsm::HeapArena memory(LiveMicrophones::required_bytes(b, made.spec, 1));
  LiveMicrophones mics;
  REQUIRE(mics.init(memory, *piano.piano, b, made.spec, 1) == Status::ok);
  CHECK(memory.used() <= memory.capacity());
  made.hand_over(mics.filters());
  mics.listen_to(*piano.piano);
  // 2. The same filters with the ends themselves as inputs.
  std::vector<int> point;
  std::vector<double> weight;
  for (int i = 0; i < 2 * b.strings(); ++i)
    for (std::size_t k = 0; k < 4; ++k)
      point.push_back(b.reads(i).at[k]), weight.push_back(b.reads(i).weight[k]);
  MicFilters::Spec plain = made.spec;
  plain.inputs = 2 * b.strings(), plain.points = b.points(), plain.point = point, plain.point_weight = weight;
  bdsm::HeapArena of_plain(MicFilters::required_bytes(plain));
  MicFilters filters;
  REQUIRE(filters.init(of_plain, plain) == Status::ok);
  made.hand_over(filters);
  Told told;
  told.listen(twin, kSamples);

  const std::vector<At> music = some_music();
  std::mt19937 rng(10);
  std::vector<double> x(at(plain.inputs));
  std::array<std::vector<double>, kMics> a, c;
  double most = 0.0, off = 0.0;
  for (int k = 0; k < kSamples;) {
    const int n = std::min(kSamples - k, 1 + static_cast<int>(rng() % 120));
    mics.begin_buffer(1);
    piano.call<false>(music, at(k), n, {});
    twin.call<false>(music, at(k), n, {});
    double* to_a[kMics];
    double* to_c[kMics];
    for (std::size_t m = 0; m < kMics; ++m)
      a[m].assign(at(n), 0.0), c[m].assign(at(n), 0.0), to_a[m] = a[m].data(), to_c[m] = c[m].data();
    mics.take(to_a, n);
    for (int s = 0; s < n; ++s) {
      for (int i = 0; i < plain.inputs; ++i) x[at(i)] = told.of(k + s, twin->seat_of_end(i));
      filters.put(x.data());
      if (filters.full()) filters.begin(), filters.run();
    }
    filters.take(to_c, n);
    for (std::size_t m = 0; m < kMics; ++m)
      for (std::size_t s = 0; s < at(n); ++s)
        most = std::max(most, std::fabs(c[m][s])), off = std::max(off, std::fabs(a[m][s] - c[m][s]));
    k += n;
  }
  CAPTURE(most, off / most);
  CHECK(most > 0.0);
  CHECK(off < 1e-12 * most);
  mics.leave(*piano.piano);
}

// Claim: with threads in both groups, the board's sharing its passes and the microphones' rounds, piano and
// microphones have the bits of one thread, with workers late, absent and stopped at random; no race
// (ThreadSanitizer), no hang (the watchdog).
TEST_CASE("live microphones: two groups of threads leave the bits of one", "[piano][live][mics][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  constexpr int kSamples = kTsan ? 1000 : 6000, kMics = 2;
  const int cores = bdsmtest::pool::max_spin_p();
  if (cores < 4) SKIP("fewer than four cores: no worker in either group beside the caller");
  const int p = std::min(cores - 2, 4), q = std::clamp(cores - p, 1, 4);  // threads for the strings; workers
  const bdsm::LiveBoard& b = OnLiveBoard::board();
  const MadeMicrophones made(b, kMics);
  Live shared(*live_of(kTwelve, 1, p, q + 1), kSamples), alone(*live_of(kTwelve, 1), kSamples);
  bdsm::HeapArena of_shared(LiveMicrophones::required_bytes(b, made.spec, q + 1));
  bdsm::HeapArena of_alone(LiveMicrophones::required_bytes(b, made.spec, 1));
  LiveMicrophones by_group, by_caller;
  REQUIRE(by_group.init(of_shared, *shared.piano, b, made.spec, q + 1) == Status::ok);
  REQUIRE(by_caller.init(of_alone, *alone.piano, b, made.spec, 1) == Status::ok);
  made.hand_over(by_group.filters()), made.hand_over(by_caller.filters());
  by_group.listen_to(*shared.piano), by_caller.listen_to(*alone.piano);
  CHECK(by_group.share_threads(*shared.piano) == Status::not_ready);  // no threads yet
  Pool strings({.workers = p - 1, .controls = bdsmtest::pool::all_controls(301)});
  Pool board({.workers = q, .controls = bdsmtest::pool::all_controls(302)});
  REQUIRE(shared->bind_executor<Pool::Wait>(strings) == Status::ok);
  REQUIRE(shared->bind_board_executor<Pool::Wait>(board) == Status::ok);
  REQUIRE(by_group.share_threads(*shared.piano) == Status::ok);
  bdsmtest::Watchdog dog("live microphones", [&](std::FILE* f) { strings.dump(f), board.dump(f); });
  const std::vector<At> music = performance();
  std::mt19937 rng(11);
  std::uint64_t buffer = 0;
  double most = 0.0;
  for (int k = 0; k < kSamples;) {
    dog.tick();
    const int n = std::min(kSamples - k, 1 + static_cast<int>(rng() % 120));
    ++buffer;
    REQUIRE((strings.begin_block(buffer, p) == Status::ok && board.begin_block(buffer, q + 1) == Status::ok));
    const int cap = 1 + static_cast<int>(rng() % static_cast<unsigned>(q + 1));
    shared->set_board_participants(cap);
    by_group.begin_buffer(cap), by_caller.begin_buffer(1);
    shared.call<false>(music, at(k), n, {});
    std::array<std::vector<double>, kMics> x, y;
    double* to_x[kMics];
    double* to_y[kMics];
    for (std::size_t m = 0; m < kMics; ++m)
      x[m].assign(at(n), 0.0), y[m].assign(at(n), 0.0), to_x[m] = x[m].data(), to_y[m] = y[m].data();
    by_group.take(to_x, n);
    board.end_block(), strings.end_block();
    alone.call<false>(music, at(k), n, {});
    by_caller.take(to_y, n);
    REQUIRE(x == y);
    for (const double v : y[0]) most = std::max(most, std::fabs(v));
    k += n;
  }
  CHECK(most > 0.0);
  CHECK(first_difference(shared, alone).empty());
  by_group.leave(*shared.piano), by_caller.leave(*alone.piano);
  shared->unbind_board_executor(), shared->unbind_executor();
}

// Claim: what cannot be is refused, and leaves nothing that could be called.
TEST_CASE("live microphones: what is refused", "[piano][live][mics]") {
  const bdsm::LiveBoard& b = OnLiveBoard::board();
  Live piano(*live_of(kTwelve, 0), 64);
  const MadeMicrophones made(b, 1);
  CHECK(LiveMicrophones::required_bytes(bdsm::LiveBoard(), made.spec, 1) == 0);
  CHECK(LiveMicrophones::required_bytes(b, made.spec, 0) == 0);
  MicFilters::Spec wrong = made.spec;
  wrong.tables = 1;
  CHECK(LiveMicrophones::required_bytes(b, wrong, 1) == 0);
  bdsm::HeapArena memory(LiveMicrophones::required_bytes(b, made.spec, 3)), small(4096);
  LiveMicrophones mics;
  CHECK_FALSE(mics.ready());
  CHECK(mics.init(memory, *piano.piano, bdsm::LiveBoard(), made.spec, 3) == Status::invalid_argument);
  CHECK(mics.init(memory, *piano.piano, b, wrong, 3) == Status::invalid_argument);
  CHECK(mics.init(small, *piano.piano, b, made.spec, 3) == Status::out_of_memory);
  CHECK_FALSE(mics.ready());
  CHECK(mics.init(memory, *piano.piano, b, made.spec, 3) == Status::ok);
  CHECK(mics.ready());
  CHECK(mics.share_threads(*piano.piano) == Status::not_ready);  // the piano has none
}
