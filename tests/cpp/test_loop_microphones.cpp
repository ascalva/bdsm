// -- Tests / LoopMicrophones: the microphones' filters as the ears of a full piano --------------------------
// OBJECT:    assemblies/loop_microphones.hpp: the filters between a piano that goes in blocks of 32
//            samples and a host that reads the sound as soon as it can.
// INVARIANT: the references know nothing of the piano's blocks: the same filters fed sample by sample
//            (mic_filters_fixture.hpp's Filters), and the sum that defines their sound (its reference()).
// ENFORCED:  by construction. In every case the host reads what it can still read once more after each
//            block (Ears::read), so a sound that changes after it could be heard shows everywhere.
// SEE:       loop_microphones.hpp (the overview); test_mic_filters.cpp (the filters themselves);
//            test_full_player.cpp (the same ears on a whole piano, and on several threads).
//
// What could go wrong, and which case would show it:
//
//   a force put in at the wrong sample, twice or never; a      "the filters' own sound, a tick ahead"
//   step's units while the step before it is under way;
//   sound that is said to be there before it is
//   a rest that begins before everything has rung out; a       "pauses leave out nothing but zeros"
//   sound at the wrong sample after one
//   a first tick that lacks its beginning, because the piano   "awake in any block of a tick"
//   woke in its middle, or has too much of it
//   a clear that changes what can be heard already, or that    "a clear takes nothing back"
//   leaves something behind
//   a new table that nobody takes in, because nobody plays     "a table that comes at rest"
//   a plan that is none; memory; an allocation                 "refusals, memory, and nothing allocates"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <numeric>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/full_piano.hpp"
#include "bdsm/assemblies/loop_microphones.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/rt/arena.hpp"

#include "mic_filters_fixture.hpp"
#include "rt_probe.hpp"

namespace {

using bdsm::LoopMicrophones;
using bdsm::LoopRows;
using namespace mic_fixture;

static_assert(bdsm::EarsInLoop<LoopMicrophones>);

constexpr int kB = LoopMicrophones::kBlock;  ///< samples in a block

// ===========================================================================================================
// Ears, a piano that is only forces, and a host
// ===========================================================================================================

/// The microphones with their memory, and all that a host has read from them.
struct Ears {
  /// Samples that stay to be read. With a tick of 64 they fill the store to its last place.
  static constexpr int kKept = 192;
  HeapArena memory;
  LoopMicrophones mics;
  int inputs;
  std::vector<std::vector<double>> heard;  ///< [microphone][sample]
  std::int64_t blocks = 0;                 ///< since the reset
  int changed = 0;                         ///< samples that were not the same when they were read again
  std::mt19937 rng{11};

  explicit Ears(const MicFilters::Spec& s)
      : memory(LoopMicrophones::required_bytes(s, kKept)), inputs(s.inputs), heard(at(s.mics)) {
    REQUIRE(mics.init(memory, s, kKept) == Status::ok);
    read();
  }
  /// The next block as a piano has it done: list after list, the units of each in any order. forces
  /// [input][32], or nullptr from a piano that sleeps.
  void block(const double* forces) {
    mics.hear(blocks * kB, forces);
    for (int step = 0; step < mics.steps(); ++step) {
      std::vector<int> order(at(mics.open(step)));
      std::iota(order.begin(), order.end(), 0);
      std::shuffle(order.begin(), order.end(), rng);
      for (const int unit : order) mics.run(step, unit);
    }
    ++blocks;
    read();
  }
  /// What can be read since the last block; and once more all that a host might have been reading while
  /// that was under way.
  void read() {
    const std::int64_t to = mics.heard_after(blocks);
    for (std::size_t m = 0; m < heard.size(); ++m) {
      const auto old = static_cast<std::int64_t>(heard[m].size()),
                 from = std::max<std::int64_t>(0, old - kKept);
      std::vector<double> now(at(to - from));
      mics.sound(static_cast<int>(m), from, static_cast<int>(to - from), now.data());
      heard[m].resize(at(to));
      for (std::int64_t t = from; t < to; ++t) {
        const double x = now[at(t - from)];
        if (t < old) changed += x != heard[m][at(t)];
        heard[m][at(t)] = x;
      }
    }
  }
  /// The next n blocks under pushes, whose time counts from sample `start` of the ears'. Asleep, that is
  /// without forces, wherever a block has no push in it; or awake throughout. `before` is called ahead of
  /// every block.
  void play(const Pushes& p, int n, bool sleeps, std::int64_t start = 0,
            const std::function<void(std::int64_t)>& before = {}) {
    std::vector<double> x(at(inputs)), forces(at(inputs * kB));
    for (int k = 0; k < n; ++k) {
      if (before) before(blocks);
      const std::int64_t first = blocks * kB - start;
      const bool any = std::any_of(p.all.begin(), p.all.end(), [&](const Pushes::Push& push) {
        return push.when >= first && push.when < first + kB;
      });
      if (sleeps && !any) {
        block(nullptr);
        continue;
      }
      for (int m = 0; m < kB; ++m) {
        p.at_sample(first + m, x);
        for (int i = 0; i < inputs; ++i) forces[at(i * kB + m)] = x[at(i)];
      }
      block(forces.data());
    }
  }
  /// A table for a microphone.
  void use(const std::vector<double>& numbers, int mic, double delay, std::int64_t from) {
    MicFilters& f = mics.filters();
    const int t = f.borrow();
    REQUIRE(t != MicFilters::kNone);
    std::copy(numbers.begin(), numbers.end(), f.numbers(t));
    f.hand_over(t, mic, delay, from);
  }
  /// A new beginning, for the ears and for the host.
  void reset() {
    mics.reset();
    blocks = 0;
    for (std::vector<double>& x : heard) x.clear();
    read();
  }
};

/// Pushes in some blocks only, a few in each, at any of its samples.
Pushes in_blocks(const Bridges& b, std::initializer_list<int> blocks, unsigned seed) {
  Pushes p(b, 0, 0, 1);
  std::mt19937_64 g(seed);
  std::normal_distribution<double> d;
  for (const int k : blocks)
    for (int i = 0; i < 6; ++i)
      p.all.push_back({static_cast<int>(g() % at(b.inputs)),
                       std::int64_t{k} * kB + static_cast<std::int64_t>(g() % kB), d(g)});
  return p;
}

/// The largest of |x|.
double largest(std::span<const double> x) {
  double most = 0.0;
  for (const double a : x) most = std::fmax(most, std::fabs(a));
  return most;
}
/// The largest of |x - y| over as many as both have, relative to the largest of the second.
double apart(std::span<const double> x, std::span<const double> y) {
  double most = 0.0;
  for (std::size_t i = 0; i < std::min(x.size(), y.size()); ++i)
    most = std::fmax(most, std::fabs(x[i] - y[i]));
  return most / largest(y);
}

// ===========================================================================================================
// The sound
// ===========================================================================================================

// Claim: each microphone hears what the filters make of the same forces, to the last bit, and hears it a
// tick earlier than a host could take it that puts in as many samples as it takes out: when b blocks are
// done, all samples before heard_after(b) are there. Method: the same filters fed by hand, sample by
// sample; ticks of two blocks and, at twice the rate, of four; tables of random numbers; one microphone
// whose way never rests, and one that moves in the middle.
TEST_CASE("loop microphones: the filters' own sound, a tick ahead", "[loop_microphones]") {
  const double rate = GENERATE(44100.0, 96000.0);
  const Bridges b(true);
  MicPlan::Spec cut = whole();
  cut.sample_rate = rate;
  Filters by_hand(b, 3, 7, 5.0, cut);
  const int tick = by_hand.plan.tick();
  CHECK(tick == (rate > 50000.0 ? 128 : 64));
  Ears ears(by_hand.spec);
  CHECK(ears.mics.fits(LoopRows{b.inputs, 1}));

  std::vector<std::vector<double>> tables;
  std::mt19937_64 g(5);
  std::normal_distribution<double> d;
  for (int m = 0; m < 4; ++m) {
    tables.emplace_back(by_hand.plan.numbers());
    for (double& x : tables.back()) x = d(g);
  }
  for (int m = 0; m < 3; ++m) {
    by_hand.use_table(tables[at(m)], m, 3.3 * m, 100 * m);
    ears.use(tables[at(m)], m, 3.3 * m, 100 * m);
  }
  constexpr std::int64_t kSamples = 16384, kMoves = 5120;  // whole ticks of either length
  const Pushes pushes(b, kSamples, 1000, 7);
  by_hand.drifts = true;
  const auto want = by_hand.play(pushes, [&](std::int64_t t) {
    if (t == kMoves) by_hand.use_table(tables[3], 1, 9.75, 6000);
  });
  int rounds = 0;
  ears.play(pushes, static_cast<int>(kSamples / kB), false, 0, [&](std::int64_t k) {
    CHECK(ears.mics.heard_after(k) == k * kB / tick * tick + tick);
    if (k * kB == kMoves) ears.use(tables[3], 1, 9.75, 6000);
    if ((k + 1) * kB % tick == 0) ears.mics.filters().set_offset(2, 8.0 + 8.0 * std::sin(++rounds));
  });
  for (std::size_t m = 0; m < 3; ++m) {
    CAPTURE(m);
    CHECK(largest(want[m]) > 0.0);
    CHECK(ears.heard[m].size() == at(kSamples + tick));
    CHECK(std::equal(want[m].begin(), want[m].end(), ears.heard[m].begin()));
  }
  CHECK(ears.changed == 0);
}

// ===========================================================================================================
// Rest
// ===========================================================================================================

// Claim: a piano that sleeps sends its ears to rest, and nobody hears it. They rest when nothing can
// sound any more, and not before; the note that wakes them sounds at its own sample, in whichever block
// of a tick it comes. Method: pushes with pauses between them, short ones and ones that are longer than
// the response, against the sum that defines the sound, from the very first sample on (settle() has put
// the tables in their places). A twin that must not rest shows what the others leave out: zeros.
TEST_CASE("loop microphones: pauses leave out nothing but zeros", "[loop_microphones]") {
  const Bridges b(true);
  Filters made(b, 2, 6);
  const std::array<std::vector<double>, 2> h{response(made.plan, 31), response(made.plan, 32)};
  Ears ears(made.spec), awake(made.spec);
  for (Ears* const e : {&ears, &awake}) {
    for (int m = 0; m < 2; ++m) e->use(table(made.plan, h[at(m)]), m, 5 * m, 0);
    e->mics.settle();
  }
  // Behind each of the long pauses comes the first block of a tick or the second one; and the time after
  // which they rest ends with a tick, or in its middle.
  constexpr int kBlocks = 6600;
  Pushes pushes = in_blocks(b, {2, 3, 40, 401, 700, 2400, 2403, 4401, 6000}, 9);
  pushes.samples = kBlocks * kB;

  std::vector<int> rests;  // the blocks at rest
  ears.play(pushes, kBlocks, true, 0, [&](std::int64_t k) {
    if (k == 0) return;
    if (!ears.mics.rests()) return;
    rests.push_back(static_cast<int>(k - 1));
    // The second block of a tick writes silence; the first has nothing to do at all.
    CHECK(ears.mics.steps() == (k - 1) % 2);
  });
  awake.play(pushes, kBlocks, true, 0, [&](std::int64_t) { awake.mics.listen_for(2 * kB); });

  // 1. When: until the first push, and from some time after the last one of each group.
  const auto resting_in = [&](int from, int to) {
    return std::count_if(rests.begin(), rests.end(), [&](int k) { return k >= from && k < to; });
  };
  const int response_blocks = (made.plan.end() + 200) / kB + 1;
  CHECK(resting_in(0, 2) == 2);
  CHECK(resting_in(2, 700 + response_blocks) == 0);
  CHECK(resting_in(2200, 2400) == 200);
  CHECK(resting_in(2400, 2403 + response_blocks) == 0);
  CHECK(resting_in(3900, 4401) == 501);
  CHECK(resting_in(4401, 4401 + response_blocks) == 0);
  CHECK(resting_in(5900, 6000) == 100);
  CHECK(resting_in(6000, 6000 + response_blocks) == 0);
  CHECK_FALSE(awake.mics.rests());

  // 2. What is heard.
  double off = 0.0, twin = 0.0, nothing = 0.0;
  for (int m = 0; m < 2; ++m) {
    const std::vector<double> want = reference(made.plan, b, pushes, h[at(m)], 5 * m);
    off = std::fmax(off, apart(ears.heard[at(m)], want));
    twin = std::fmax(twin, apart(awake.heard[at(m)], want));
    for (const int k : rests)
      nothing = std::fmax(nothing, largest(std::span(awake.heard[at(m)]).subspan(at(k * kB), kB)));
  }
  std::printf("[ears] with pauses off by %.2g, without by %.2g; asleep %zu blocks of %d\n", off, twin,
              rests.size(), kBlocks);
  CHECK(off < 1e-13);
  CHECK(twin < 1e-13);
  CHECK(nothing == 0.0);
  CHECK(ears.changed + awake.changed == 0);
}

// Claim: the forces that wake the ears are heard at their own sample in whichever block of a tick they come,
// and so are those of the next blocks. At twice the rate a tick has four blocks, so up to three of them may
// have gone by without the ears. Method: against the sum that defines the sound. The response ends where the
// filters begin to leave out what is above 22.5 kHz, so that it is all in the table.
TEST_CASE("loop microphones: awake in any block of a tick", "[loop_microphones]") {
  const int first = 8 + GENERATE(0, 1, 2, 3), blocks = 300;
  CAPTURE(first);
  const Bridges b(true);
  MicPlan::Spec cut = whole();
  cut.sample_rate = 96000.0;
  Filters made(b, 1, 5, 5.0, cut);
  REQUIRE((made.plan.tick() == 4 * kB && made.plan.layer(2).start > 4 * kB));
  std::vector<double> h = response(made.plan, 61);
  std::fill(h.begin() + made.plan.layer(2).start * kPatterns[0], h.end(), 0.0);
  Ears ears(made.spec);
  ears.use(table(made.plan, h), 0, 6.0, 0);
  ears.mics.settle();

  Pushes pushes = in_blocks(b, {first, first + 1, first + 2, first + 3, first + 4, first + 50}, 62);
  pushes.samples = blocks * kB;
  ears.play(pushes, blocks, true, 0, [&](std::int64_t k) { CHECK((k > first || ears.mics.rests())); });
  CHECK_FALSE(ears.mics.rests());
  const std::vector<double> want = reference(made.plan, b, pushes, h, 6);
  CHECK(largest(want) > 0.0);
  CHECK(apart(ears.heard[0], want) < 1e-13);
  CHECK(ears.changed == 0);
}

// Claim: a table that is handed over while the ears rest waits until they work again; listen_for() makes
// them work, and after a second the table is all that is heard, from the first note on. Method: against
// the sum.
TEST_CASE("loop microphones: a table that comes at rest", "[loop_microphones]") {
  const Bridges b(false);
  Filters made(b, 1, 5);
  const std::vector<double> old = response(made.plan, 41), fresh = response(made.plan, 42);
  Ears ears(made.spec);
  const Pushes none = in_blocks(b, {}, 1);
  ears.use(table(made.plan, old), 0, 3.0, 0);
  ears.play(none, 9, true);
  CHECK(ears.mics.rests());
  CHECK_FALSE(ears.mics.filters().has_table(0));
  // From the middle of a tick on: its end is the first round, which takes the table.
  ears.mics.listen_for(1);
  ears.play(none, 1, true);
  CHECK_FALSE(ears.mics.rests());
  CHECK(ears.mics.filters().has_table(0));

  ears.use(table(made.plan, fresh), 0, 4.0, 0);
  ears.mics.listen_for(44100);
  ears.play(none, 44100 / kB + 1, true);
  CHECK_FALSE(ears.mics.rests());
  ears.play(none, 2, true);
  CHECK(ears.mics.rests());

  Pushes pushes = in_blocks(b, {0, 1, 2, 30}, 43);
  pushes.samples = 20000;
  const std::int64_t start = ears.blocks * kB;
  ears.play(pushes, static_cast<int>(pushes.samples / kB) + 1, true, start);
  const std::vector<double> want = reference(made.plan, b, pushes, fresh, 4);
  CHECK(apart(std::span(ears.heard[0]).subspan(at(start)), want) < 1e-13);
  CHECK(largest(std::span(ears.heard[0]).first(at(start))) == 0.0);
  CHECK(ears.changed == 0);
}

// ===========================================================================================================
// Clear and reset
// ===========================================================================================================

// Claim: after a clear() no force from before it sounds any more, but the samples that could be heard
// already are what they were; from there on the ears are as new ones. After a reset() everything begins
// again, to the bit. Method: a clear between any two blocks of a tick, new forces at once or later,
// against ears that have heard nothing before.
TEST_CASE("loop microphones: a clear takes nothing back", "[loop_microphones]") {
  const Bridges b(true);
  Filters made(b, 2, 6);
  const std::array<std::vector<double>, 2> h{table(made.plan, response(made.plan, 51)),
                                             table(made.plan, response(made.plan, 52))};
  const int clears_at = GENERATE(120, 121);
  const int goes_on_at = clears_at + GENERATE(0, 1, 7);
  CAPTURE(clears_at, goes_on_at);
  Ears ears(made.spec), fresh(made.spec);
  for (Ears* const e : {&ears, &fresh}) {
    for (int m = 0; m < 2; ++m) e->use(h[at(m)], m, 7 * m, 0);
    e->mics.settle();
  }
  Pushes before(b, 120 * kB, 300, 53);
  before.all.push_back({3, clears_at * kB - 1, 5.0});  // so that the last sample has a force, too
  const Pushes after = in_blocks(b, {goes_on_at, goes_on_at + 1, goes_on_at + 60}, 54);

  ears.play(before, clears_at, false);
  const std::vector<std::vector<double>> first = ears.heard;
  ears.mics.clear();
  ears.read();  // the same samples again
  CHECK(ears.changed == 0);
  CHECK(ears.mics.rests());
  if (goes_on_at % 2 == 0) ears.mics.clear();  // once more makes no difference
  ears.play(after, 600, true);
  fresh.play(after, clears_at + 600, true);

  const std::int64_t from = ears.mics.heard_after(clears_at);
  // The first sample at which any of the new forces can be heard.
  const std::int64_t next = goes_on_at * kB + made.plan.start() + GlidingDelay::kBehind;
  for (std::size_t m = 0; m < 2; ++m) {
    CHECK(largest(std::span(first[m]).last(kB)) > 0.0);
    const std::span<const double> now = std::span(ears.heard[m]).subspan(at(from));
    CHECK(largest(now) > 0.0);
    CHECK(std::equal(now.begin(), now.end(), fresh.heard[m].begin() + from));
    CHECK(largest(now.first(at(next - from))) <
          1e-14 * largest(now));  // the rounding of the next one's transforms
  }
  CHECK(ears.changed == 0);

  // A new beginning, in the middle of the sound: all that the ears have kept is loud.
  ears.play(Pushes(b, 40 * kB, 100, 55), 40, false, ears.blocks * kB);
  CHECK(largest(std::span(ears.heard[0]).last(Ears::kKept)) > 0.0);
  ears.reset();
  CHECK(largest(ears.heard[0]) == 0.0);
  ears.play(before, clears_at, false);
  CHECK((ears.heard == first));
}

// ===========================================================================================================
// What cannot be
// ===========================================================================================================

// Claim: what the filters refuse the ears refuse, and a store of a wrong length; they take the memory
// that they say; before a good init() they do nothing; and hearing allocates nothing, at rest and at
// work.
TEST_CASE("loop microphones: refusals, memory, and nothing allocates", "[loop_microphones][rt]") {
  const Bridges b(true);
  Filters made(b, 2, 6);
  const MicFilters::Spec good = made.spec;
  constexpr int kKept = 256;

  // 1. Before init().
  LoopMicrophones mics;
  CHECK_FALSE(mics.ready());
  CHECK_FALSE(mics.fits(LoopRows{0, 1}));
  mics.clear(), mics.reset(), mics.settle();
  CHECK((mics.steps() == 0 && mics.rests()));

  // 2. What it refuses.
  const std::size_t bytes = LoopMicrophones::required_bytes(good, kKept);
  HeapArena enough(bytes), little(bytes - bdsm::Arena::kMaxAlign);
  const auto refused = [&](auto&& change, int kept) {
    HeapArena memory(bytes);
    REQUIRE(mics.init(memory, good, kKept) == Status::ok);
    MicFilters::Spec bad = good;
    change(bad);
    CHECK(LoopMicrophones::required_bytes(bad, kept) == 0);
    CHECK(mics.init(memory, bad, kept) == Status::invalid_argument);
    CHECK_FALSE(mics.ready());
    CHECK_FALSE(mics.fits(LoopRows{b.inputs, 1}));
  };
  refused([](MicFilters::Spec&) {}, kB - 1);
  refused([](MicFilters::Spec&) {}, LoopMicrophones::kMostKept + 1);
  refused([](MicFilters::Spec& s) { s.plan = nullptr; }, kKept);
  const MicPlan nothing;
  refused([&](MicFilters::Spec& s) { s.plan = &nothing; }, kKept);
  refused([](MicFilters::Spec& s) { s.mics = 0; }, kKept);
  refused([](MicFilters::Spec& s) { s.pattern = s.pattern.first(1); }, kKept);

  // 3. Its memory. How many samples a host may ask for at once is no business of the spec's.
  CHECK(mics.init(little, good, kKept) == Status::out_of_memory);
  CHECK_FALSE(mics.ready());
  MicFilters::Spec any = good;
  any.most_block = -5;
  CHECK(LoopMicrophones::required_bytes(any, kKept) == bytes);
  REQUIRE(mics.init(enough, any, kKept) == Status::ok);
  CHECK(enough.used() == bytes);
  CHECK((mics.ready() && mics.fits(LoopRows{b.inputs, 1}) && mics.fits(LoopRows{b.inputs / 3, 3})));
  CHECK_FALSE(mics.fits(LoopRows{b.inputs - 1, 1}));
  // Made for the first two directions of six strings they also listen to a piano that has the third; but not
  // to one with other strings.
  const Bridges six(false);
  Filters for_six(six, 1, 4);
  const Ears ears(for_six.spec);
  CHECK((ears.mics.fits(LoopRows{6, 2}) && ears.mics.fits(LoopRows{6, 3})));
  CHECK_FALSE((ears.mics.fits(LoopRows{12, 2}) || ears.mics.fits(LoopRows{5, 3})));

  // 4. Nothing allocates.
  std::vector<double> forces(at(b.inputs * kB), 1.0);
  std::array<double, 64> out{};
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  for (std::int64_t k = 0; k < 300; ++k) {
    mics.hear(k * kB, k > 20 && k < 200 ? forces.data() : nullptr);
    for (int step = 0; step < mics.steps(); ++step)
      for (int u = 0, units = mics.open(step); u < units; ++u) mics.run(step, u);
    mics.sound(1, k * kB, kB, out.data());
    if (k == 100) mics.clear();
    if (k == 250) mics.listen_for(64);
  }
  mics.reset();
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
}

}  // namespace
